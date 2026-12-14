#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "fx/FXTypes.h"
#if ! MAJONEZ_HEADLESS
 #include "PluginEditor.h"
#endif

namespace mz
{
// ---------------------------------------------------------------- parameters
juce::String MajonezProcessor::slotParamText (int slot, int k, float n) const
{
    const auto& defs = chimera::fxTypeParams (slotType (slot));
    if (k < 0 || k >= (int) defs.size()) return juce::String (n, 2);
    const auto& d = defs[(size_t) k];
    const float v = d.fromNorm (n);
    const auto& u = d.def.unit;
    if (d.def.type == chimera::PType::Choice) return d.def.choices[juce::jlimit (0, d.def.choices.size() - 1, (int) v)];
    if (d.def.type == chimera::PType::Bool) return v > 0.5f ? "on" : "off";
    if (u == "%") return pctText (v);
    if (u == "bipolar%") return (v > 0.005f ? "+" : "") + juce::String (juce::roundToInt (v * 100.f)) + "%";
    if (u == "dB") return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB";
    if (u == "Hz") return hzText (v);
    if (u == "ms") return v >= 1000.f ? timeText (v * 0.001f) : juce::String (juce::roundToInt (v)) + " ms";
    if (u == "s") return timeText (v);
    if (d.def.integer) return juce::String (juce::roundToInt (v)) + (u.isNotEmpty() ? " " + u : juce::String());
    return juce::String (v, 2) + (u.isNotEmpty() && u != "dial" ? " " + u : juce::String());
}

juce::AudioProcessorValueTreeState::ParameterLayout MajonezProcessor::layout (MajonezProcessor& self)
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int p = 0; p < P::NumSynth; ++p)
    {
        const auto& d = synthParam (p);
        const juce::ParameterID id { d.id, 1 };
        auto text = [p] (float v, int) { return synthParam (p).format (v); };
        switch (d.kind)
        {
            case PKind::Float:
                l.add (std::make_unique<juce::AudioParameterFloat> (id, d.name, juce::NormalisableRange<float> (d.min, d.max), d.def,
                         juce::AudioParameterFloatAttributes().withStringFromValueFunction (text).withAutomatable (d.automatable)));
                break;
            case PKind::Int:
                l.add (std::make_unique<juce::AudioParameterInt> (id, d.name, (int) d.min, (int) d.max, (int) d.def,
                         juce::AudioParameterIntAttributes().withStringFromValueFunction ([p] (int v, int) { return synthParam (p).format ((float) v); })
                                                            .withAutomatable (d.automatable)));
                break;
            case PKind::Choice:
                l.add (std::make_unique<juce::AudioParameterChoice> (id, d.name, d.choices, (int) d.def,
                         juce::AudioParameterChoiceAttributes().withAutomatable (d.automatable)));
                break;
            case PKind::Bool:
                l.add (std::make_unique<juce::AudioParameterBool> (id, d.name, d.def > 0.5f, juce::AudioParameterBoolAttributes().withAutomatable (d.automatable)));
                break;
        }
    }
    for (int s = 0; s < kNumSlots; ++s)
    {
        const int c = chainOfSlot (s);
        const juce::String where = juce::String (c == 0 ? "main " : (c == 1 ? "send A " : "send B ")) + juce::String (s - chainFirstSlot (c) + 1);
        l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { paramId (pSlot (s, 0)), 1 }, where + " effect", 0, chimera::NumFXTypes - 1, 0,
                 juce::AudioParameterIntAttributes().withAutomatable (false)
                     .withStringFromValueFunction ([] (int v, int) { return chimera::fxDisplayName (v); })));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { paramId (pSlot (s, 1)), 1 }, where + " on", true));
        for (int k = 0; k < kSlotParams; ++k)
        {
            auto* me = &self;
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { paramId (pSlotP (s, k)), 1 }, where + " p" + juce::String (k + 1),
                     juce::NormalisableRange<float> (0.f, 1.f), 0.5f,
                     juce::AudioParameterFloatAttributes().withStringFromValueFunction ([me, s, k] (float v, int) { return me->slotParamText (s, k, v); })));
        }
    }
    return l;
}

MajonezProcessor::MajonezProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", layout (*this))
{
    for (int p = 0; p < kNumParams; ++p)
    {
        params[(size_t) p] = apvts.getParameter (paramId (p));
        raw[(size_t) p] = apvts.getRawParameterValue (paramId (p));
        jassert (params[(size_t) p] != nullptr && raw[(size_t) p] != nullptr);
    }
    for (auto& c : ccMap) c.store (-1);
    engine.attach (raw);
    engine.setQuality (quality);
    scanPresets();
    loadPreset (1);            // mayo cloud
    undoStack.clear(); redoStack.clear();
    current = captureSound(); currentSig = signature (current);
    startTimerHz (20);
}

MajonezProcessor::~MajonezProcessor()
{
    stopTimer();
    engine.userTable.store (nullptr);
}

// ---------------------------------------------------------------- a wavetable of your own
bool MajonezProcessor::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;aif;aiff;flac;ogg;mp3");
}

const WaveTable& MajonezProcessor::tableNow() const
{
    const auto& tables = Wavetables::get();
    const int ti = (int) value (P::Table);
    if (ti >= tables.count()) return userTable != nullptr ? *userTable : tables[0];
    return tables[juce::jlimit (0, tables.count() - 1, ti)];
}

juce::String MajonezProcessor::frameName (float pos01) const
{
    const auto& t = tableNow();
    const int n = t.frames();
    const float fp = juce::jlimit (0.f, 1.f, pos01) * (float) (n - 1);
    const int a = juce::jlimit (0, n - 1, (int) std::lround (fp));
    if (! t.frameNames.isEmpty())
    {
        const int lo = juce::jlimit (0, n - 1, (int) fp);
        juce::String nm = t.frameNames[lo];
        if (fp - (float) lo > 0.04f && lo < n - 1) nm += juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + t.frameNames[lo + 1];
        return nm;
    }
    return juce::String (a + 1) + " / " + juce::String (n);
}

void MajonezProcessor::retire (std::shared_ptr<const WaveTable> t)
{
    if (t == nullptr) return;
    retiredTables.push_back ({ std::move (t), engine.blocksDone.load() });
}

void MajonezProcessor::freeRetired (bool all)
{
    const uint64_t now = engine.blocksDone.load();
    const auto* live = engine.userTable.load();
    retiredTables.erase (std::remove_if (retiredTables.begin(), retiredTables.end(), [&] (const Retired& r) {
        // a table swapped out while block k+1 was running is read by no block after it: every atomic here is
        // seq_cst, so a block that begins after k+1 ended sees the new table. Two blocks ended since: let it go
        // (unless it is the live one again)
        return r.t.get() != live && (all || now >= r.at + 2);
    }), retiredTables.end());
}

void MajonezProcessor::setUserTable (std::shared_ptr<const WaveTable> t, const juce::String& path)
{
    if (t == userTable) return;
    auto old = userTable;
    userTable = t;
    userTablePath = t != nullptr ? path : juce::String();
    engine.userTable.store (t.get());     // (seq_cst: see freeRetired)
    if (t != nullptr)
    {
        // into the cache (the newest last); what falls out waits for the audio thread
        tableCache.erase (std::remove (tableCache.begin(), tableCache.end(), t), tableCache.end());
        tableCache.push_back (t);
        while (tableCache.size() > 8) { retire (tableCache.front()); tableCache.erase (tableCache.begin()); }
    }
    retire (old);
}

bool MajonezProcessor::loadTable (const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) { error = "majonez can't read " + file.getFileName(); return false; }
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, 1 << 21);
    if (n < 8) { error = file.getFileName() + " is empty"; return false; }
    juce::AudioBuffer<float> buf ((int) r->numChannels, n);
    r->read (&buf, 0, n, 0, true, true);
    std::vector<float> mono ((size_t) n, 0.f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < n; ++i) mono[(size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
    // a Serum table says how long its frames are, in a "clm " chunk: "<!>2048 ..."
    int frameLen = 0;
    if (file.hasFileExtension ("wav;wave"))
    {
        juce::MemoryBlock head;
        if (file.loadFileAsData (head))
        {
            const auto* d = (const char*) head.getData();
            const size_t sz = std::min<size_t> (head.getSize(), 1 << 16);
            for (size_t i = 0; i + 16 < sz; ++i)
                if (d[i] == 'c' && d[i + 1] == 'l' && d[i + 2] == 'm' && d[i + 3] == ' ')
                {
                    const juce::String text (juce::CharPointer_ASCII (d + i + 8), 12);
                    if (text.startsWith ("<!>")) frameLen = text.substring (3).getIntValue();
                    break;
                }
        }
        if (frameLen < 16 || frameLen > 8192) frameLen = 0;
    }
    auto t = WaveTable::fromAudio (file.getFileNameWithoutExtension(), mono.data(), n, frameLen);
    if (t == nullptr) { error = "no wavetable in " + file.getFileName(); return false; }
    setUserTable (std::shared_ptr<const WaveTable> (std::move (t)), file.getFullPathName());
    setValue (P::Table, (float) Wavetables::userIndex());
    return true;
}

bool MajonezProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MajonezProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, juce::jmin (samplesPerBlock, 2048));
    setCores (cores);
    chunkMidi.ensureSize (4096);
    keyboard.reset();
}

void MajonezProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    // MIDI learn, and controllers that move parameters
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (! m.isController()) continue;
        const int cc = m.getControllerNumber();
        const int lp = learning.load (std::memory_order_relaxed);
        if (lp >= 0 && cc != 64 && cc < 120)
        {
            for (auto& x : ccMap) if (x.load() == lp) x.store (-1);
            ccMap[(size_t) cc].store (lp);
            learning.store (-1);
            learnedCc.store (cc);
        }
        const int sl = ccSourceLearn.load (std::memory_order_relaxed);
        if (sl != 0 && cc < 120)
        {
            auto* prm = params[(size_t) (sl == 1 ? P::CcA : P::CcB)];
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) cc));
            ccSourceLearn.store (0);
            learnedCc.store (cc);
        }
        const int p = ccMap[(size_t) cc].load (std::memory_order_relaxed);
        if (p >= 0 && p < kNumParams) params[(size_t) p]->setValueNotifyingHost ((float) m.getControllerValue() / 127.f);
    }
    keyboard.processNextMidiBuffer (midi, 0, n, true);
    const float w = stripWheel.load (std::memory_order_relaxed), b = stripBend.load (std::memory_order_relaxed);
    if (w >= 0.f && w != lastWheel) { midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, juce::jlimit (0, 127, juce::roundToInt (w * 127.f))), 0); lastWheel = w; }
    if (b >= 0.f && b != lastBend) { midi.addEvent (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, juce::roundToInt (b * 16383.f))), 0); lastBend = b; }

    HostInfo h;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            h.bpm = pos->getBpm().orFallback (120.0);
            h.ppq = pos->getPpqPosition().orFallback (0.0);
            h.playing = pos->getIsPlaying();
        }
    engine.setOffline (isNonRealtime());
    for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
    if (buffer.getNumChannels() < 2) return;
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);
    for (int pos = 0; pos < n; pos += 2048)
    {
        const int len = juce::jmin (2048, n - pos);
        chunkMidi.clear();
        chunkMidi.addEvents (midi, pos, len, -pos);
        HostInfo hc = h;
        hc.ppq = h.ppq + (double) pos / getSampleRate() * h.bpm / 60.0;
        engine.process (L + pos, R + pos, len, chunkMidi, hc);
    }
    midi.clear();
}

void MajonezProcessor::setCores (int c)
{
    cores = juce::jlimit (0, Workers::kMaxWorkers + 1, c);
    engine.workers.setHelpers (cores == 0 ? Workers::autoHelpers() : cores - 1);
}

// ---------------------------------------------------------------- editing from the editor
void MajonezProcessor::setValue (int p, float v)
{
    auto* prm = params[(size_t) p];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    prm->endChangeGesture();
}

void MajonezProcessor::setNorm (int p, float n)
{
    auto* prm = params[(size_t) p];
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (juce::jlimit (0.f, 1.f, n));
    prm->endChangeGesture();
}

int MajonezProcessor::rainSlot() const
{
    for (int s = 0; s < kNumSlots; ++s) if (slotType (s) == chimera::FXRain) return s;
    return -1;
}

void MajonezProcessor::clearSlot (int slot)
{
    setValue (pSlot (slot, 0), 0.f);
    setValue (pSlot (slot, 1), 1.f);
    engine.syncSlots();
}

void MajonezProcessor::setSlotType (int slot, int type)
{
    if (type == chimera::FXRain)
    {
        const int r = rainSlot();
        if (r >= 0 && r != slot) clearSlot (r);
    }
    setValue (pSlot (slot, 0), (float) type);
    setValue (pSlot (slot, 1), 1.f);
    const auto& d = chimera::fxTypeParams (type);
    for (int k = 0; k < kSlotParams; ++k)
        setNorm (pSlotP (slot, k), k < (int) d.size() ? d[(size_t) k].toNorm (d[(size_t) k].def.def) : 0.5f);
    engine.syncSlots();
    const int first = chainFirstSlot (chainOfSlot (slot));
    if (type == chimera::FXRain && slot != first) moveSlot (slot, first);
}

void MajonezProcessor::moveSlot (int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= kNumSlots || to >= kNumSlots) return;
    std::array<int, kNumSlots> perm;
    for (int i = 0; i < kNumSlots; ++i) perm[(size_t) i] = i;
    const int cf = chainOfSlot (from), ct = chainOfSlot (to);
    // rain stays first in its chain: nothing goes in front of it
    if (slotType (from) != chimera::FXRain && to == chainFirstSlot (ct) && slotType (to) == chimera::FXRain) ++to;
    if (slotType (from) == chimera::FXRain) to = chainFirstSlot (ct);
    if (from == to) return;
    if (cf == ct)
    {
        // within a chain: the slots in between shuffle along
        if (from < to) { for (int i = from; i < to; ++i) perm[(size_t) i] = i + 1; perm[(size_t) to] = from; }
        else { for (int i = to + 1; i <= from; ++i) perm[(size_t) i] = i - 1; perm[(size_t) to] = from; }
    }
    else { perm[(size_t) to] = from; perm[(size_t) from] = to; }
    // the settings move with the effects
    std::array<std::array<float, kSlotStride>, kNumSlots> old;
    for (int s = 0; s < kNumSlots; ++s)
        for (int f = 0; f < kSlotStride; ++f) old[(size_t) s][(size_t) f] = params[(size_t) pSlot (s, f)]->getValue();
    // links on effect settings move too
    for (auto& lk : links)
        if (isSlotParam (lk.target))
        {
            const int s = slotOfParam (lk.target), f = fieldOfParam (lk.target);
            for (int i = 0; i < kNumSlots; ++i) if (perm[(size_t) i] == s) { lk.target = pSlot (i, f); break; }
        }
    engine.permuteSlots (perm);
    for (int s = 0; s < kNumSlots; ++s)
    {
        if (perm[(size_t) s] == s) continue;
        for (int f = 0; f < kSlotStride; ++f) setNorm (pSlot (s, f), old[(size_t) perm[(size_t) s]][(size_t) f]);
    }
    linksChanged();
    engine.syncSlots();
}

// ---------------------------------------------------------------- links
int MajonezProcessor::findLink (int src, int target) const
{
    for (int i = 0; i < (int) links.size(); ++i) if (links[(size_t) i].src == src && links[(size_t) i].target == target) return i;
    return -1;
}

int MajonezProcessor::addLink (int src, int target)
{
    const int e = findLink (src, target);
    if (e >= 0) return e;
    if (! canLink (src, targetScope (target)) || (int) links.size() >= kMaxLinks) return -1;
    Link l;
    l.src = src; l.target = target;
    if (srcBipolar (src)) { l.lo = -0.2f; l.hi = 0.2f; } else { l.lo = 0.f; l.hi = 0.3f; }
    l.setCurve (CurveKind::Linear);
    links.push_back (l);
    linksChanged();
    return (int) links.size() - 1;
}

void MajonezProcessor::removeLink (int i)
{
    if (i < 0 || i >= (int) links.size()) return;
    links.erase (links.begin() + i);
    linksChanged();
}

void MajonezProcessor::linksChanged()
{
    auto& ls = engine.links.back();
    ls.count = (int) std::min (links.size(), (size_t) kMaxLinks);
    for (int i = 0; i < ls.count; ++i) ls.links[(size_t) i] = links[(size_t) i];
    ls.lanes = lanes;
    for (int i = 0; i < kSeqSteps; ++i) ls.seq[(size_t) i] = std::isfinite (seqSteps[(size_t) i]) ? juce::jlimit (-1.f, 1.f, seqSteps[(size_t) i]) : 0.f;
    ls.prepare();
    engine.links.publish();
    ++linksVersion;
}

juce::ValueTree MajonezProcessor::linksToTree() const
{
    juce::ValueTree t ("links");
    for (const auto& l : links)
    {
        juce::ValueTree e ("link");
        e.setProperty ("src", srcId (l.src), nullptr);
        e.setProperty ("target", paramId (l.target), nullptr);
        e.setProperty ("lo", l.lo, nullptr);
        e.setProperty ("hi", l.hi, nullptr);
        e.setProperty ("curve", curveName (l.kind), nullptr);
        e.setProperty ("bypass", l.bypass, nullptr);
        if (l.quad) e.setProperty ("quad", true, nullptr);
        if (l.kind == CurveKind::Custom)
        {
            juce::StringArray pts;
            for (float y : l.curve) pts.add (juce::String (y, 4));
            e.setProperty ("points", pts.joinIntoString (" "), nullptr);
        }
        t.appendChild (e, nullptr);
    }
    return t;
}

void MajonezProcessor::linksFromTree (const juce::ValueTree& t)
{
    links.clear();
    for (const auto& e : t)
    {
        Link l;
        l.src = srcFromId (e["src"].toString());
        l.target = paramIndex (e["target"].toString());
        if (l.src < 0 || l.target < 0 || ! canLink (l.src, targetScope (l.target))) continue;
        l.lo = juce::jlimit (-1.f, 1.f, (float) e.getProperty ("lo", 0.f));
        l.hi = juce::jlimit (-1.f, 1.f, (float) e.getProperty ("hi", 0.25f));
        l.bypass = (bool) e.getProperty ("bypass", false);
        l.quad = (bool) e.getProperty ("quad", false);
        const auto cn = e["curve"].toString();
        CurveKind k = CurveKind::Linear;
        for (auto c : { CurveKind::Linear, CurveKind::Exp, CurveKind::Log, CurveKind::S, CurveKind::Steps, CurveKind::Custom })
            if (cn == curveName (c)) k = c;
        l.setCurve (k == CurveKind::Custom ? CurveKind::Linear : k);
        if (k == CurveKind::Custom)
        {
            auto pts = juce::StringArray::fromTokens (e["points"].toString(), " ", "");
            if (pts.size() == kCurvePts) for (int i = 0; i < kCurvePts; ++i) l.curve[(size_t) i] = juce::jlimit (0.f, 1.f, pts[i].getFloatValue());
            l.kind = CurveKind::Custom;
        }
        links.push_back (l);
        if ((int) links.size() >= kMaxLinks) break;
    }
    linksChanged();
}

std::array<float, kSeqSteps> MajonezProcessor::defaultSeq() noexcept
{
    return { 1.f, -0.25f, 0.5f, -1.f, 0.75f, 0.f, -0.5f, 0.25f, 1.f, -0.75f, 0.25f, -0.25f, 0.5f, -1.f, 0.f, 0.75f };
}

namespace
{
juce::String floatsText (const float* v, int n)
{
    juce::StringArray a;
    for (int i = 0; i < n; ++i) a.add (juce::String (v[i], 4));
    return a.joinIntoString (" ");
}
void floatsFrom (const juce::String& s, float* v, int n, float lo, float hi)
{
    auto a = juce::StringArray::fromTokens (s, " ", "");
    for (int i = 0; i < n && i < a.size(); ++i)
    {
        const float x = a[i].getFloatValue();
        v[i] = std::isfinite (x) ? juce::jlimit (lo, hi, x) : 0.f;
    }
}
}

juce::ValueTree MajonezProcessor::lanesToTree() const
{
    juce::ValueTree t ("lanes");
    for (int k = 0; k < kNodeTargets; ++k)
    {
        const auto& ln = lanes[(size_t) k];
        if (ln.isFlat()) continue;
        juce::ValueTree e ("lane");
        e.setProperty ("target", paramId (kNodeTarget[k]), nullptr);
        e.setProperty ("offset", floatsText (ln.offset.data(), kMaxNodes), nullptr);
        e.setProperty ("depth", floatsText (ln.depth.data(), kMaxNodes), nullptr);
        t.appendChild (e, nullptr);
    }
    return t;
}

void MajonezProcessor::lanesFromTree (const juce::ValueTree& lt, const juce::ValueTree& st)
{
    for (auto& ln : lanes) ln = NodeLane();
    for (const auto& e : lt)
    {
        const int k = nodeTargetOf (paramIndex (e["target"].toString()));
        if (k < 0) continue;
        auto& ln = lanes[(size_t) k];
        floatsFrom (e["offset"].toString(), ln.offset.data(), kMaxNodes, -1.f, 1.f);
        if (e.hasProperty ("depth")) floatsFrom (e["depth"].toString(), ln.depth.data(), kMaxNodes, 0.f, 1.f);
    }
    seqSteps = defaultSeq();
    if (st.isValid() && st.hasProperty ("steps")) floatsFrom (st["steps"].toString(), seqSteps.data(), kSeqSteps, -1.f, 1.f);
}

// ---------------------------------------------------------------- the sound as a tree
// version 2: node lanes, the sequencer, detune of its own (it followed chaos), trigger hits as loud as notes
juce::ValueTree MajonezProcessor::captureSound (bool withData) const
{
    juce::ValueTree t ("sound");
    t.setProperty ("version", 2, nullptr);
    juce::ValueTree p ("params");
    for (int i = 0; i < kNumParams; ++i) p.setProperty (paramId (i), value (i), nullptr);
    t.appendChild (p, nullptr);
    t.appendChild (linksToTree(), nullptr);
    t.appendChild (lanesToTree(), nullptr);
    juce::ValueTree s ("seq");
    s.setProperty ("steps", floatsText (seqSteps.data(), kSeqSteps), nullptr);
    t.appendChild (s, nullptr);
    if (userTable != nullptr)
    {
        juce::ValueTree w ("wavetable");
        w.setProperty ("name", userTable->name, nullptr);
        w.setProperty ("hash", juce::String::toHexString ((juce::int64) userTable->hash), nullptr);
        w.setProperty ("frames", userTable->frames(), nullptr);
        if (userTablePath.isNotEmpty()) w.setProperty ("path", userTablePath, nullptr);
        if (withData)
        {
            // the frames, 16-bit
            const auto f = userTable->fullFrames();
            juce::MemoryBlock mb (f.size() * 2);
            auto* q = (int16_t*) mb.getData();
            for (size_t i = 0; i < f.size(); ++i) q[i] = (int16_t) juce::jlimit (-32767, 32767, (int) std::lround (f[i] * 32767.f));
            w.setProperty ("data", mb, nullptr);
        }
        t.appendChild (w, nullptr);
    }
    return t;
}

void MajonezProcessor::applySound (const juce::ValueTree& t)
{
    const auto p = t.getChildWithName ("params");
    const bool old = (int) t.getProperty ("version", 1) < 2;
    auto stored = [&] (int i, float def) { const float v = p.hasProperty (paramId (i)) ? (float) p.getProperty (paramId (i)) : def; return std::isfinite (v) ? v : def; };
    for (int i = 0; i < kNumParams; ++i)
    {
        auto* prm = params[(size_t) i];
        const auto id = paramId (i);
        float v;
        if (p.hasProperty (id)) v = (float) p.getProperty (id);
        else if (i < P::NumSynth) v = synthParam (i).def;
        else v = fieldOfParam (i) == 1 ? 1.f : (fieldOfParam (i) == 0 ? 0.f : 0.5f);
        if (old)
        {
            // sounds from before version 2: the detune each node had came from chaos; trigger hits were quieter
            if (i == P::Detune) v = (1.5f + 8.f * juce::jlimit (0.f, 1.f, stored (P::Chaos, 0.26f))) / 60.f;
            if (i == P::Master && stored (P::Trig, 0.f) > 0.5f)
            {
                const float n = juce::jlimit (1.f, 48.f, stored (P::Nodes, 32.f)), sus = juce::jlimit (0.f, 1.f, stored (P::Sus, 0.68f));
                v -= juce::jlimit (0.f, 12.f, 20.f * std::log10 (0.65f * std::sqrt (n))) * (1.f - sus);
            }
        }
        if (! std::isfinite (v)) continue;
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
    }
    lanesFromTree (t.getChildWithName ("lanes"), t.getChildWithName ("seq"));
    {
        // the table of your own: the one in use, one seen lately, the frames it brings, or the file it came from
        const auto w = t.getChildWithName ("wavetable");
        if (! w.isValid()) setUserTable (nullptr);
        else
        {
            const auto hash = (uint64_t) w["hash"].toString().getHexValue64();
            std::shared_ptr<const WaveTable> found;
            for (const auto& c : tableCache) if (c->hash == hash) found = c;
            if (found == nullptr && w.hasProperty ("data"))
            {
                if (const auto* mb = w["data"].getBinaryData())
                {
                    const int count = (int) (mb->getSize() / 2 / WaveTable::kSize);
                    const auto* q = (const int16_t*) mb->getData();
                    std::vector<std::vector<float>> cycles;
                    for (int k = 0; k < count && k < WaveTable::kMaxFrames; ++k)
                    {
                        std::vector<float> c ((size_t) WaveTable::kSize);
                        for (int i = 0; i < WaveTable::kSize; ++i) c[(size_t) i] = (float) q[(size_t) k * WaveTable::kSize + (size_t) i] / 32767.f;
                        cycles.push_back (std::move (c));
                    }
                    if (auto tb = WaveTable::fromCycles (w["name"].toString(), cycles, false))
                    {
                        tb->hash = hash;
                        found = std::shared_ptr<const WaveTable> (std::move (tb));
                    }
                }
            }
            if (found != nullptr) setUserTable (found, w["path"].toString());
            else
            {
                const juce::File file (w["path"].toString());
                juce::String err;
                const float tableNow = value (P::Table);
                if (! (file.existsAsFile() && loadTable (file, err))) setUserTable (nullptr);
                setValue (P::Table, tableNow);
            }
        }
    }
    linksFromTree (t.getChildWithName ("links"));
    engine.syncSlots();
}

juce::String MajonezProcessor::signature (const juce::ValueTree& t) const
{
    return t.toXmlString (juce::XmlElement::TextFormat().singleLine());
}

// ---------------------------------------------------------------- undo, A / B
void MajonezProcessor::timerCallback()
{
    engine.syncSlots();
    freeRetired();
    if (applying || (++undoTick % 6) != 0) return;
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;      // a gesture is still going
    auto snap = captureSound();
    auto sig = signature (snap);
    if (sig == currentSig) return;
    undoStack.push_back (current);
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
    redoStack.clear();
    current = snap; currentSig = sig;
}

void MajonezProcessor::undo()
{
    undoTick = 5;
    timerCallback();
    if (undoStack.empty()) return;
    redoStack.push_back (current);
    auto t = undoStack.back(); undoStack.pop_back();
    applying = true; applySound (t); applying = false;
    current = captureSound(); currentSig = signature (current);
}

void MajonezProcessor::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back (current);
    auto t = redoStack.back(); redoStack.pop_back();
    applying = true; applySound (t); applying = false;
    current = captureSound(); currentSig = signature (current);
}

void MajonezProcessor::selectAB (int which)
{
    which = juce::jlimit (0, 1, which);
    if (which == abNow) return;
    ab[(size_t) abNow] = captureSound();
    if (ab[(size_t) which].isValid()) applySound (ab[(size_t) which]);
    abNow = which;
}

// ---------------------------------------------------------------- MIDI learn
int MajonezProcessor::ccFor (int p) const
{
    for (int c = 0; c < 128; ++c) if (ccMap[(size_t) c].load() == p) return c;
    return -1;
}
void MajonezProcessor::forgetCc (int p)
{
    for (auto& c : ccMap) if (c.load() == p) c.store (-1);
}

// ---------------------------------------------------------------- state
void MajonezProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree st ("majonez");
    st.setProperty ("version", 1, nullptr);
    st.appendChild (captureSound (true), nullptr);
    juce::ValueTree midi ("midi");
    for (int c = 0; c < 128; ++c)
    {
        const int p = ccMap[(size_t) c].load();
        if (p < 0) continue;
        juce::ValueTree m ("cc");
        m.setProperty ("cc", c, nullptr);
        m.setProperty ("param", paramId (p), nullptr);
        midi.appendChild (m, nullptr);
    }
    st.appendChild (midi, nullptr);
    juce::ValueTree s ("settings");
    s.setProperty ("quality", quality, nullptr);
    s.setProperty ("cores", cores, nullptr);
    s.setProperty ("scale", uiScale, nullptr);
    s.setProperty ("layout", compactLayout ? "compact" : "full", nullptr);
    s.setProperty ("seed", (int) seed, nullptr);
    s.setProperty ("preset", presetName, nullptr);
    st.appendChild (s, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void MajonezProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("majonez")) return;
    const auto st = juce::ValueTree::fromXml (*xml);
    applying = true;
    applySound (st.getChildWithName ("sound"));
    for (auto& c : ccMap) c.store (-1);
    for (const auto& m : st.getChildWithName ("midi"))
    {
        const int c = (int) m.getProperty ("cc", -1), p = paramIndex (m["param"].toString());
        if (c >= 0 && c < 128 && p >= 0) ccMap[(size_t) c].store (p);
    }
    const auto s = st.getChildWithName ("settings");
    setQuality ((int) s.getProperty ("quality", 1));
    const int c = (int) s.getProperty ("cores", 0);
    if (c != cores) setCores (c);
    uiScale = juce::jlimit (0.75f, 2.f, (float) s.getProperty ("scale", 1.f));
    compactLayout = s.getProperty ("layout", "full").toString() == "compact";
    seed = (uint32_t) (int) s.getProperty ("seed", 427);
    presetName = s.getProperty ("preset", "init").toString();
    applying = false;
    undoStack.clear(); redoStack.clear();
    current = captureSound(); currentSig = signature (current);
}

juce::AudioProcessorEditor* MajonezProcessor::createEditor()
{
#if MAJONEZ_HEADLESS
    return nullptr;
#else
    return new MajonezEditor (*this);
#endif
}
} // namespace mz

#if ! MAJONEZ_HEADLESS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new mz::MajonezProcessor(); }
#endif
