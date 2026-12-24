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
    // the host's list has no sections: a name several controls share says which it is ("filter attack", "sample tune")
    auto hostName = [] (int p) {
        const auto& d = synthParam (p);
        int same = 0;
        for (const auto& o : synthParams()) same += o.name == d.name ? 1 : 0;
        return same > 1 && d.group != d.name ? d.group + " " + d.name : d.name;
    };
    for (int p = 0; p < P::NumSynth; ++p)
    {
        const auto& d = synthParam (p);
        const auto name = hostName (p);
        const juce::ParameterID id { d.id, 1 };
        auto text = [p] (float v, int) { return synthParam (p).format (v); };
        switch (d.kind)
        {
            case PKind::Float:
                l.add (std::make_unique<juce::AudioParameterFloat> (id, name, juce::NormalisableRange<float> (d.min, d.max), d.def,
                         juce::AudioParameterFloatAttributes().withStringFromValueFunction (text).withAutomatable (d.automatable)));
                break;
            case PKind::Int:
                l.add (std::make_unique<juce::AudioParameterInt> (id, name, (int) d.min, (int) d.max, (int) d.def,
                         juce::AudioParameterIntAttributes().withStringFromValueFunction ([p] (int v, int) { return synthParam (p).format ((float) v); })
                                                            .withAutomatable (d.automatable)));
                break;
            case PKind::Choice:
                l.add (std::make_unique<juce::AudioParameterChoice> (id, name, d.choices, (int) d.def,
                         juce::AudioParameterChoiceAttributes().withAutomatable (d.automatable)));
                break;
            case PKind::Bool:
                l.add (std::make_unique<juce::AudioParameterBool> (id, name, d.def > 0.5f, juce::AudioParameterBoolAttributes().withAutomatable (d.automatable)));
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
    loadPreset (hasUserInit() ? 0 : 1);            // your init, else mayo cloud
    undoStack.clear(); redoStack.clear();
    current = captureSound(); currentSig = signature (current);
    startTimerHz (20);
}

MajonezProcessor::~MajonezProcessor()
{
    stopTimer();
    alive->store (false);
    libPool.removeAllJobs (true, 4000);
    samplePool.removeAllJobs (true, 8000);
    engine.userTable.store (nullptr); engine.userTable2.store (nullptr);
    engine.sample.store (nullptr);
}

// ---------------------------------------------------------------- a wavetable of your own
bool MajonezProcessor::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;wave;aif;aiff;flac;ogg;mp3");
}

const WaveTable& MajonezProcessor::tableNow (int which) const
{
    const auto& tables = Wavetables::get();
    const int ti = (int) value (tableParam (which));
    if (ti >= tables.count()) return userTables[(size_t) which] != nullptr ? *userTables[(size_t) which] : which == 1 ? tableNow (0) : tables[0];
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

void MajonezProcessor::retire (std::shared_ptr<const void> t)
{
    if (t == nullptr) return;
    retiredTables.push_back ({ std::move (t), engine.blocksDone.load() });
}

void MajonezProcessor::freeRetired (bool all)
{
    const uint64_t now = engine.blocksDone.load();
    const void* live = engine.userTable.load();
    const void* live2 = engine.userTable2.load();
    const void* rec = engine.sample.load();
    retiredTables.erase (std::remove_if (retiredTables.begin(), retiredTables.end(), [&] (const Retired& r) {
        // a table swapped out while block k+1 was running is read by no block after it: every atomic here is
        // seq_cst, so a block that begins after k+1 ended sees the new table. Two blocks ended since: let it go
        // (unless it is the live one again)
        return r.t.get() != live && r.t.get() != live2 && r.t.get() != rec && (all || now >= r.at + 2);
    }), retiredTables.end());
}

void MajonezProcessor::setUserTable (std::shared_ptr<const WaveTable> t, const juce::String& path, int which)
{
    auto& mine = userTables[(size_t) which];
    if (t == mine) return;
    auto old = mine;
    mine = t;
    userTablePaths[(size_t) which] = t != nullptr ? path : juce::String();
    (which == 1 ? engine.userTable2 : engine.userTable).store (t.get());     // (seq_cst: see freeRetired)
    if (t != nullptr)
    {
        // into the cache (the newest last); what falls out waits for the audio thread
        tableCache.erase (std::remove (tableCache.begin(), tableCache.end(), t), tableCache.end());
        tableCache.push_back (t);
        while (tableCache.size() > 8) { retire (tableCache.front()); tableCache.erase (tableCache.begin()); }
    }
    retire (old);
}

void MajonezProcessor::chooseLibraryTable (const LibEntry& e, std::function<void (bool, const juce::String&)> onDone, int which)
{
    libraryChoice[(size_t) which] = e.id;
    if (e.factory >= 0)
    {
        setValue (tableParam (which), (float) e.factory);
        if (which == 1) hearSecond();
        if (onDone) onDone (true, {});
        return;
    }
    // the newest choice wins: one still being built when another comes is dropped
    libPool.removeAllJobs (false, 0);
    auto token = alive;
    const LibEntry entry = e;
    libPool.addJob ([this, token, entry, onDone, which] {
        juce::String err;
        auto t = TableLibrary::build (entry, err);
        std::shared_ptr<const WaveTable> sp (std::move (t));
        juce::MessageManager::callAsync ([this, token, entry, sp, err, onDone, which] {
            if (! token->load() || libraryChoice[(size_t) which] != entry.id) return;
            useLibraryTable (entry, sp, which);
            if (onDone) onDone (sp != nullptr, err);
        });
    });
}

bool MajonezProcessor::useLibraryTable (const LibEntry& e, std::shared_ptr<const WaveTable> t, int which)
{
    if (t == nullptr) return false;
    setUserTable (t, e.merged >= 0 ? "majonez:" + e.name : e.file.getFullPathName(), which);
    setValue (tableParam (which), (float) Wavetables::userIndex());
    if (which == 1) hearSecond();
    return true;
}

bool MajonezProcessor::useLibraryTableNow (const LibEntry& e, juce::String& error, int which)
{
    libraryChoice[(size_t) which] = e.id;
    if (e.factory >= 0) { setValue (tableParam (which), (float) e.factory); if (which == 1) hearSecond(); return true; }
    return useLibraryTable (e, std::shared_ptr<const WaveTable> (TableLibrary::build (e, error)), which);
}

void MajonezProcessor::hearSecond()
{
    if (! uses (P::Lean)) setValue (P::Lean, 0.5f);
}

namespace
{
// a sound file as one channel; what the file says of itself in meta. false and why, if it can't be read
bool readMono (const juce::File& file, double maxSeconds, juce::int64 maxSamples, std::vector<float>& mono, double& rate, juce::StringPairArray& meta, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) { error = "majonez can't read " + file.getFileName(); return false; }
    rate = r->sampleRate;
    juce::int64 most = maxSamples;
    if (maxSeconds > 0.0) most = std::min (most, (juce::int64) (rate * maxSeconds));
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, most);
    if (n < 8 || r->numChannels < 1) { error = file.getFileName() + " is empty"; return false; }
    juce::AudioBuffer<float> buf ((int) r->numChannels, n);
    r->read (&buf, 0, n, 0, true, true);
    mono.assign ((size_t) n, 0.f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < n; ++i) mono[(size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
    meta = r->metadataValues;
    return true;
}
}

// ---------------------------------------------------------------- a recording of your own
std::shared_ptr<const Sample> MajonezProcessor::readSample (const juce::File& file, juce::String& error)
{
    std::vector<float> mono;
    double rate = 48000.0;
    juce::StringPairArray meta;
    if (! readMono (file, Sample::kMaxSeconds, (juce::int64) 1 << 24, mono, rate, meta, error)) return nullptr;
    // a loop the file brings (a sampler's own files do)
    float la = -1.f, lb = -1.f;
    if (meta.getValue ("NumSampleLoops", "0").getIntValue() > 0 && meta.containsKey ("Loop0Start"))
    {
        la = (float) (meta["Loop0Start"].getDoubleValue() / (double) mono.size());
        lb = (float) ((meta["Loop0End"].getDoubleValue() + 1.0) / (double) mono.size());
    }
    juce::String why;
    auto s = Sample::make (file.getFileNameWithoutExtension(), mono.data(), (int) mono.size(), rate, &why, la, lb);
    if (s == nullptr) error = file.getFileName() + ": " + why;
    return s;
}

void MajonezProcessor::setSample (std::shared_ptr<const Sample> s, const juce::String& path)
{
    if (s == sample) { if (s != nullptr && path.isNotEmpty()) samplePath = path; return; }
    auto old = sample;
    sample = s;
    samplePath = s != nullptr ? path : juce::String();
    engine.sample.store (s.get());        // (seq_cst: see freeRetired)
    if (s != nullptr)
    {
        // kept for undo and A / B: a few, and not more than a few minutes of them
        sampleCache.erase (std::remove (sampleCache.begin(), sampleCache.end(), s), sampleCache.end());
        sampleCache.push_back (s);
        auto minutes = [this] { double t = 0.0; for (const auto& c : sampleCache) t += c->seconds(); return t / 60.0; };
        while (sampleCache.size() > 1 && (sampleCache.size() > 12 || minutes() > 3.0)) { retire (sampleCache.front()); sampleCache.erase (sampleCache.begin()); }
    }
    retire (old);
}

void MajonezProcessor::fitSample()
{
    if (sample == nullptr) return;
    const int note = juce::jlimit (0, 127, juce::roundToInt (sample->rootMidi));
    setValue (P::SmpRoot, (float) note);
    setValue (P::SmpFine, juce::jlimit (-100.f, 100.f, ((float) note - sample->rootMidi) * 100.f));      // onto the note
    setValue (P::SmpTune, 0.f);
    setValue (P::SmpStart, sample->startAt);
    setValue (P::SmpEnd, sample->endAt);
    setValue (P::SmpLoopA, sample->loopA);
    setValue (P::SmpLoopB, sample->loopB);
    setValue (P::SmpLoop, sample->loops ? 1.f : 0.f);
    if (value (P::SmpMix) < 0.005f && lanes[NT::SmpMix].isFlat()) setValue (P::SmpMix, 1.f);
}

bool MajonezProcessor::loadSample (const juce::File& file, juce::String& error)
{
    auto s = readSample (file, error);
    if (s == nullptr) return false;
    setSample (s, file.getFullPathName());
    fitSample();
    return true;
}

void MajonezProcessor::chooseSample (const juce::File& file, std::function<void (bool, const juce::String&)> onDone)
{
    // the newest choice wins
    sampleWanted = file.getFullPathName();
    samplePending = true;
    samplePool.removeAllJobs (false, 0);
    auto token = alive;
    samplePool.addJob ([this, token, file, onDone] {
        juce::String err;
        auto s = readSample (file, err);
        juce::MessageManager::callAsync ([this, token, file, s, err, onDone] {
            if (! token->load()) return;
            if (sampleWanted != file.getFullPathName()) return;
            samplePending = false;
            if (s != nullptr) { setSample (s, file.getFullPathName()); fitSample(); }
            if (onDone) onDone (s != nullptr, err);
        });
    });
}

void MajonezProcessor::stepSample (int by, std::function<void (bool, const juce::String&)> onDone)
{
    const juce::File now (samplePending ? sampleWanted : samplePath);
    if (! now.getParentDirectory().isDirectory()) { if (onDone) onDone (false, "its folder is not here any more"); return; }
    juce::Array<juce::File> files;
    for (const auto& f : now.getParentDirectory().findChildFiles (juce::File::findFiles, false)) if (isAudioFile (f)) files.add (f);
    if (files.isEmpty()) { if (onDone) onDone (false, "no other sounds in its folder"); return; }
    files.sort();
    const int at = std::max (0, files.indexOf (now));
    chooseSample (files[((at + by) % files.size() + files.size()) % files.size()], std::move (onDone));
}

juce::String MajonezProcessor::secondsText (int p) const
{
    if (sample == nullptr) return synthParam (p).format (value (p));
    const double s = (double) value (p) * sample->seconds();
    return juce::String (s, s < 10.0 ? 3 : 2) + " s";
}

bool MajonezProcessor::loadTable (const juce::File& file, juce::String& error, int which)
{
    std::vector<float> mono;
    double rate = 48000.0;
    juce::StringPairArray meta;
    if (! readMono (file, 0.0, 1 << 21, mono, rate, meta, error)) return false;
    const int n = (int) mono.size();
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
    setUserTable (std::shared_ptr<const WaveTable> (std::move (t)), file.getFullPathName(), which);
    setValue (tableParam (which), (float) Wavetables::userIndex());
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
    fxTags[(size_t) slot] = {};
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
    fxTags[(size_t) slot] = {};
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
    const auto oldTags = fxTags;
    for (int s = 0; s < kNumSlots; ++s)
    {
        if (perm[(size_t) s] == s) continue;
        for (int f = 0; f < kSlotStride; ++f) setNorm (pSlot (s, f), old[(size_t) perm[(size_t) s]][(size_t) f]);
        fxTags[(size_t) s] = oldTags[(size_t) perm[(size_t) s]];
    }
    linksChanged();
    engine.syncSlots();
}

// ---------------------------------------------------------------- effect presets
int MajonezProcessor::applyFXPreset (int slot, const chimera::FXPreset& p)
{
    if (slot < 0 || slot >= kNumSlots || p.type <= chimera::FXEmpty || p.type >= chimera::NumFXTypes) return slot;
    if (slotType (slot) != p.type)
    {
        setSlotType (slot, p.type);                      // a new effect: its in / out / link at their defaults
        if (p.type == chimera::FXRain) slot = rainSlot();
        if (slot < 0) return slot;
    }
    const auto& defs = chimera::fxTypeParams (p.type);
    for (int k = 0; k < (int) defs.size() && k < kSlotParams; ++k)
    {
        const auto& d = defs[(size_t) k];
        if (chimera::isTrimParam (d)) continue;
        float v = chimera::isPresetParam (p.type, d) ? chimera::fxPresetValue (p, k) : d.def.def;
        if (p.type == chimera::FXIR && d.def.id == "ir" && p.irName.isNotEmpty())
        {
            // your IRs have other numbers on other machines: the name decides
            chimera::IRInfo info;
            if (! (chimera::IRLibrary::get().find ((int) std::lround (v), info) && info.name == p.irName))
                for (auto& i : chimera::IRLibrary::get().all()) if (i.name == p.irName) { v = (float) i.id; break; }
        }
        setNorm (pSlotP (slot, k), d.toNorm (v));
    }
    fxTags[(size_t) slot] = { p.name, p.factory };
    engine.syncSlots();
    return slot;
}

chimera::FXPreset MajonezProcessor::captureFXPreset (int slot) const
{
    chimera::FXPreset p;
    p.type = slotType (slot);
    p.name = fxTags[(size_t) slot].name;
    const auto& defs = chimera::fxTypeParams (p.type);
    for (int k = 0; k < (int) defs.size() && k < kSlotParams; ++k)
    {
        const auto& d = defs[(size_t) k];
        if (! chimera::isPresetParam (p.type, d)) continue;
        const float v = d.fromNorm (norm (pSlotP (slot, k)));
        p.values.emplace_back (d.def.id, v);
        if (p.type == chimera::FXIR && d.def.id == "ir")
        {
            chimera::IRInfo info;
            if (chimera::IRLibrary::get().find ((int) std::lround (v), info)) p.irName = info.name;
        }
    }
    return p;
}

std::vector<float> MajonezProcessor::slotRealValues (int slot) const
{
    std::vector<float> r;
    const auto& defs = chimera::fxTypeParams (slotType (slot));
    for (int k = 0; k < (int) defs.size(); ++k) r.push_back (k < kSlotParams ? defs[(size_t) k].fromNorm (norm (pSlotP (slot, k))) : defs[(size_t) k].def.def);
    return r;
}

// ---------------------------------------------------------------- copy, paste, duplicate
void MajonezProcessor::removeSlot (int slot)
{
    if (slot < 0 || slot >= kNumSlots) return;
    const int c = chainOfSlot (slot), last = chainFirstSlot (c) + chainSlots (c) - 1;
    for (int i = (int) links.size(); --i >= 0;)
        if (isSlotParam (links[(size_t) i].target) && slotOfParam (links[(size_t) i].target) == slot) links.erase (links.begin() + i);
    linksChanged();
    clearSlot (slot);
    for (int s = slot; s < last; ++s) if (slotType (s) == 0 && slotType (s + 1) != 0) moveSlot (s + 1, s);
}

int MajonezProcessor::moveToChain (int slot, int chain)
{
    if (slot < 0 || slot >= kNumSlots || chainOfSlot (slot) == chain) return slot;
    const int to = firstFreeSlot (chain);
    if (to < 0) return -1;
    const int from = chainOfSlot (slot), last = chainFirstSlot (from) + chainSlots (from) - 1;
    const bool rain = slotType (slot) == chimera::FXRain;
    moveSlot (slot, to);
    for (int s = slot; s < last; ++s) if (slotType (s) == 0 && slotType (s + 1) != 0) moveSlot (s + 1, s);
    return rain ? chainFirstSlot (chain) : to;
}

void MajonezProcessor::replaceSlot (int slot, int type)
{
    if (slot < 0 || slot >= kNumSlots) return;
    for (int i = (int) links.size(); --i >= 0;)
        if (isSlotParam (links[(size_t) i].target) && slotOfParam (links[(size_t) i].target) == slot) links.erase (links.begin() + i);
    linksChanged();
    setSlotType (slot, type);
}

int MajonezProcessor::firstFreeSlot (int chain) const
{
    for (int s = chainFirstSlot (chain); s < chainFirstSlot (chain) + chainSlots (chain); ++s) if (slotType (s) == 0) return s;
    return -1;
}

juce::String MajonezProcessor::copySlot (int slot) const
{
    if (slot < 0 || slot >= kNumSlots || slotType (slot) == 0) return {};
    juce::XmlElement x ("MAJONEZ_EFFECT");
    x.setAttribute ("version", 1);
    x.setAttribute ("effect", chimera::fxTypeNames()[slotType (slot)]);
    x.setAttribute ("on", value (pSlot (slot, 1)) > 0.5f ? 1 : 0);
    x.setAttribute ("preset", fxTags[(size_t) slot].name);
    x.setAttribute ("factory", fxTags[(size_t) slot].factory ? 1 : 0);
    const auto& defs = chimera::fxTypeParams (slotType (slot));
    for (int k = 0; k < (int) defs.size() && k < kSlotParams; ++k)
    {
        auto* e = x.createNewChildElement ("P");
        e->setAttribute ("id", defs[(size_t) k].def.id);
        e->setAttribute ("n", juce::String (norm (pSlotP (slot, k)), 6));
    }
    for (const auto& l : links)
    {
        if (! isSlotParam (l.target) || slotOfParam (l.target) != slot) continue;
        auto* e = x.createNewChildElement ("LINK");
        e->setAttribute ("src", l.src);
        e->setAttribute ("field", fieldOfParam (l.target));
        e->setAttribute ("lo", l.lo); e->setAttribute ("hi", l.hi);
        e->setAttribute ("curve", (int) l.kind);
        if (l.kind == CurveKind::Custom) { juce::String pts; for (float y : l.curve) pts << juce::String (y, 4) << " "; e->setAttribute ("pts", pts.trim()); }
        e->setAttribute ("bypass", l.bypass ? 1 : 0);
        e->setAttribute ("quad", l.quad ? 1 : 0);
    }
    return x.toString (juce::XmlElement::TextFormat().singleLine());
}

bool MajonezProcessor::pasteSlot (const juce::String& text, int slot, bool insertAfter)
{
    auto x = juce::parseXML (text);
    if (x == nullptr || ! x->hasTagName ("MAJONEZ_EFFECT") || slot < 0 || slot >= kNumSlots) return false;
    const int type = chimera::fxTypeFromName (x->getStringAttribute ("effect"));
    if (type <= chimera::FXEmpty || type >= chimera::NumFXTypes) return false;
    const int chain = chainOfSlot (slot);
    int dst = slot;
    if (insertAfter || slotType (slot) == 0)
    {
        // into the chain: the first free place, then moved to just after `slot`
        dst = firstFreeSlot (chain);
        if (dst < 0) return false;
    }
    setSlotType (dst, type);
    if (type == chimera::FXRain) dst = rainSlot();
    if (dst < 0) return false;
    const auto& defs = chimera::fxTypeParams (type);
    for (auto* e : x->getChildWithTagNameIterator ("P"))
        for (int k = 0; k < (int) defs.size() && k < kSlotParams; ++k)
            if (defs[(size_t) k].def.id == e->getStringAttribute ("id")) setNorm (pSlotP (dst, k), juce::jlimit (0.f, 1.f, (float) e->getDoubleAttribute ("n")));
    setValue (pSlot (dst, 1), x->getIntAttribute ("on", 1) != 0 ? 1.f : 0.f);
    for (int i = (int) links.size(); --i >= 0;)
        if (isSlotParam (links[(size_t) i].target) && slotOfParam (links[(size_t) i].target) == dst) links.erase (links.begin() + i);
    for (auto* e : x->getChildWithTagNameIterator ("LINK"))
    {
        const int src = e->getIntAttribute ("src", -1), field = e->getIntAttribute ("field", -1);
        if (src < 0 || src >= Src::Count || field < 2 || field >= kSlotStride) continue;
        if ((int) links.size() >= kMaxLinks) break;
        Link l;
        l.src = src; l.target = pSlot (dst, field);
        l.lo = (float) e->getDoubleAttribute ("lo"); l.hi = (float) e->getDoubleAttribute ("hi");
        const int kind = juce::jlimit (0, 5, e->getIntAttribute ("curve"));
        if (kind == (int) CurveKind::Custom)
        {
            l.setCurve (CurveKind::Linear);
            const auto pts = juce::StringArray::fromTokens (e->getStringAttribute ("pts"), " ", "");
            for (int i = 0; i < kCurvePts && i < pts.size(); ++i) l.curve[(size_t) i] = juce::jlimit (0.f, 1.f, pts[i].getFloatValue());
            l.kind = CurveKind::Custom;
        }
        else l.setCurve ((CurveKind) kind);
        l.bypass = e->getIntAttribute ("bypass") != 0; l.quad = e->getIntAttribute ("quad") != 0;
        links.push_back (l);
    }
    linksChanged();
    fxTags[(size_t) dst] = { x->getStringAttribute ("preset"), x->getIntAttribute ("factory") != 0 };
    engine.syncSlots();
    if (insertAfter && type != chimera::FXRain && chainOfSlot (dst) == chain)
    {
        const int want = std::min (slot + 1, chainFirstSlot (chain) + chainSlots (chain) - 1);
        if (dst != want) moveSlot (dst, want);
    }
    return true;
}

int MajonezProcessor::duplicateSlot (int slot)
{
    if (slot < 0 || slot >= kNumSlots || slotType (slot) == 0 || slotType (slot) == chimera::FXRain) return -1;
    const int chain = chainOfSlot (slot);
    if (firstFreeSlot (chain) < 0) return -1;
    const auto text = copySlot (slot);
    if (! pasteSlot (text, slot, true)) return -1;
    return std::min (slot + 1, chainFirstSlot (chain) + chainSlots (chain) - 1);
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
    t.setProperty ("intervals", (int) engine.intervals.load(), nullptr);
    t.setProperty ("customScale", (int) engine.customScale.load(), nullptr);
    t.appendChild (engine.rhythmNow().toTree(), nullptr);
    t.setProperty ("obsPath", engine.obsPathNow().toString(), nullptr);
    juce::ValueTree p ("params");
    for (int i = 0; i < kNumParams; ++i) p.setProperty (paramId (i), value (i), nullptr);
    t.appendChild (p, nullptr);
    t.appendChild (linksToTree(), nullptr);
    t.appendChild (lanesToTree(), nullptr);
    juce::ValueTree s ("seq");
    s.setProperty ("steps", floatsText (seqSteps.data(), kSeqSteps), nullptr);
    t.appendChild (s, nullptr);
    {
        juce::ValueTree ft ("fxPresets");
        for (int k = 0; k < kNumSlots; ++k)
            if (fxTags[(size_t) k].name.isNotEmpty())
                ft.setProperty ("s" + juce::String (k), juce::String (fxTags[(size_t) k].factory ? "f|" : "u|") + fxTags[(size_t) k].name, nullptr);
        t.appendChild (ft, nullptr);
    }
    for (int which = 0; which < 2; ++which)
    {
        const auto& userTable = userTables[(size_t) which];
        const auto& userTablePath = userTablePaths[(size_t) which];
        if (userTable == nullptr) continue;
        juce::ValueTree w (which == 1 ? "wavetable2" : "wavetable");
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
            if (userTable->frames() > WaveTable::kMaxFrames)
            {
                // a big table (up to 256 frames): packed
                juce::MemoryBlock z;
                {
                    juce::MemoryOutputStream mo (z, false);
                    juce::GZIPCompressorOutputStream gz (mo, 6);
                    gz.write (mb.getData(), mb.getSize());
                }
                w.setProperty ("gz", true, nullptr);
                w.setProperty ("data", z, nullptr);
            }
            else w.setProperty ("data", mb, nullptr);
        }
        t.appendChild (w, nullptr);
    }
    if (sample != nullptr)
    {
        juce::ValueTree w ("sample");
        w.setProperty ("name", sample->name, nullptr);
        w.setProperty ("hash", juce::String::toHexString ((juce::int64) sample->hash), nullptr);
        w.setProperty ("rate", sample->rate, nullptr);
        if (samplePath.isNotEmpty()) w.setProperty ("path", samplePath, nullptr);
        if (withData) w.setProperty ("data", sample->packed(), nullptr);
        t.appendChild (w, nullptr);
    }
    return t;
}

void MajonezProcessor::applySound (const juce::ValueTree& t)
{
    const auto p = t.getChildWithName ("params");
    const bool old = (int) t.getProperty ("version", 1) < 2;
    // snap's notes (a sound from before: harmonic, and the custom scale major)
    setIntervals ((uint32_t) (int) t.getProperty ("intervals", (int) kHarmonicIntervals));
    setCustomScale ((uint16_t) (int) t.getProperty ("customScale", (int) kMajorMask));
    engine.setRhythm (RhythmLanes::fromTree (t.getChildWithName ("rhythm")));
    engine.setObsPath (ObsPath::fromString (t.getProperty ("obsPath").toString()));
    auto stored = [&] (int i, float def) { const float v = p.hasProperty (paramId (i)) ? (float) p.getProperty (paramId (i)) : def; return std::isfinite (v) ? v : def; };
    for (int i = 0; i < kNumParams; ++i)
    {
        auto* prm = params[(size_t) i];
        const auto id = paramId (i);
        float v;
        if (p.hasProperty (id)) v = (float) p.getProperty (id);
        else if (i == P::SpreadDn) v = stored (P::Spread, synthParam (P::Spread).def);     // from before spread had two ranges
        else if (i < P::NumSynth) v = synthParam (i).def;
        else v = fieldOfParam (i) == 1 ? 1.f : (fieldOfParam (i) == 0 ? 0.f : 0.5f);
        if (old)
        {
            // sounds from before version 2: the detune each node had came from chaos; trigger hits were quieter
            if (i == P::Detune) v = (1.5f + 8.f * juce::jlimit (0.f, 1.f, stored (P::Chaos, 0.26f))) / 60.f;
            if (i == P::Master && (p.hasProperty ("trig") ? (float) p.getProperty ("trig") : stored (P::Trig, 0.f)) > 0.5f)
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
        const auto ft = t.getChildWithName ("fxPresets");
        for (int s = 0; s < kNumSlots; ++s)
        {
            const auto v = ft.isValid() ? ft.getProperty ("s" + juce::String (s)).toString() : juce::String();
            fxTags[(size_t) s] = v.length() > 2 ? FXPresetTag { v.substring (2), v.startsWith ("f|") } : FXPresetTag {};
        }
    }
    for (int which = 0; which < 2; ++which)
    {
        // the table of your own (and the second): the one in use, one seen lately, the frames it brings, or the file it came from
        const auto w = t.getChildWithName (which == 1 ? "wavetable2" : "wavetable");
        if (! w.isValid()) setUserTable (nullptr, {}, which);
        else
        {
            const auto hash = (uint64_t) w["hash"].toString().getHexValue64();
            std::shared_ptr<const WaveTable> found;
            for (const auto& c : tableCache) if (c->hash == hash) found = c;
            if (found == nullptr && w.hasProperty ("data"))
            {
                juce::MemoryBlock unpacked;
                const juce::MemoryBlock* mb = w["data"].getBinaryData();
                if (mb != nullptr && (bool) w.getProperty ("gz", false))
                {
                    juce::MemoryInputStream mi (*mb, false);
                    juce::GZIPDecompressorInputStream gz (mi);
                    gz.readIntoMemoryBlock (unpacked, 1 << 22);
                    mb = &unpacked;
                }
                if (mb != nullptr)
                {
                    const int count = (int) (mb->getSize() / 2 / WaveTable::kSize);
                    const auto* q = (const int16_t*) mb->getData();
                    std::vector<std::vector<float>> cycles;
                    for (int k = 0; k < count && k < WaveTable::kMaxLibFrames; ++k)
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
            if (found != nullptr) setUserTable (found, w["path"].toString(), which);
            else
            {
                const juce::File file (w["path"].toString());
                juce::String err;
                const float chosen = value (tableParam (which));
                if (! (file.existsAsFile() && loadTable (file, err, which))) setUserTable (nullptr, {}, which);
                setValue (tableParam (which), chosen);
            }
        }
    }
    {
        // the recording: the one in use, one seen lately, the one the sound brings, or the file it came from
        const auto w = t.getChildWithName ("sample");
        std::shared_ptr<const Sample> found;
        if (w.isValid())
        {
            const auto hash = (uint64_t) w["hash"].toString().getHexValue64();
            for (const auto& c : sampleCache) if (c->hash == hash) found = c;
            if (found == nullptr)
                if (const auto* mb = w["data"].getBinaryData()) found = Sample::fromPacked (w["name"].toString(), *mb, (double) w.getProperty ("rate", 48000.0));
            if (found == nullptr)
            {
                juce::String err;
                const auto path = w["path"].toString();
                if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) found = readSample (juce::File (path), err);
            }
        }
        setSample (found, w["path"].toString());
    }
    linksFromTree (t.getChildWithName ("links"));
    soundFromOld (p);
    engine.syncSlots();
}

// a sound from before: the ring hits are gone (a sound that had them takes the walls), each node's attack and release
// come in (a sound with hits keeps the shape its hits took from the envelope; without, nodes come and go at once as
// they did), and the syncs become the one grid
void MajonezProcessor::soundFromOld (const juce::ValueTree& p)
{
    if (! p.hasProperty (paramId (P::Trig)))
    {
        const int t = (int) (float) p.getProperty ("trig", 0.f);
        setValue (P::Trig, t <= 0 ? 0.f : (t >= 3 ? 2.f : 1.f));
    }
    if (! p.hasProperty (paramId (P::NodeAtt)))
    {
        const bool hits = value (P::Trig) > 0.5f;
        setValue (P::NodeAtt, hits ? vNodeAtt (std::min (tAtt (value (P::Att)), 0.08f)) : 0.f);
        setValue (P::NodeRel, hits ? vNodeRel (tDec (value (P::Dec))) : 0.f);
    }
    if (! p.hasProperty ("inTime")) gridFromOld (p);
    // fm as it was, in a sound that uses it (or has something moving it); one without any starts with the new one
    if (! p.hasProperty (paramId (P::FmFirst))) setValue (P::FmFirst, uses (P::Fm) ? 1.f : 0.f);
    // ... and the fm between neighbours
    if (! p.hasProperty (paramId (P::NetFirst))) setValue (P::NetFirst, (int) value (P::NetMode) == 0 && uses (P::Net) ? 1.f : 0.f);
    if (! p.hasProperty (paramId (P::RingFirst))) setValue (P::RingFirst, (int) value (P::NetMode) == 1 && uses (P::Net) ? 1.f : 0.f);
    if (! p.hasProperty (paramId (P::DriveFirst))) setValue (P::DriveFirst, (int) value (P::NetMode) == 2 && uses (P::Net) ? 1.f : 0.f);
}

bool MajonezProcessor::uses (int nodeParam) const
{
    if (value (nodeParam) > 0.0005f) return true;
    for (const auto& l : links) if (l.target == nodeParam) return true;
    const int t = nodeTargetOf (nodeParam);
    if (t >= 0) for (float o : lanes[(size_t) t].offset) if (o > 0.f) return true;
    return false;
}

void MajonezProcessor::setNetFirst (bool first)
{
    if ((value (P::NetFirst) > 0.5f) == first) return;
    setValue (P::Net, first ? netToFirst (value (P::Net)) : netFromFirst (value (P::Net)));
    setValue (P::NetFirst, first ? 1.f : 0.f);
}

void MajonezProcessor::setFmFirst (bool first)
{
    if ((value (P::FmFirst) > 0.5f) == first) return;
    // the knob goes where it bends as deep as it did
    const float r = value (P::RatioSteps) > 0.5f ? stepRatio (value (P::Ratio)) : value (P::Ratio);
    setValue (P::Fm, first ? fmToFirst (value (P::Fm), r) : fmFromFirst (value (P::Fm), r));
    setValue (P::FmFirst, first ? 1.f : 0.f);
}

// a sound from before the one grid: motion, spin, hits, the LFOs and the sequencer each had a sync of their own.
// in time is on if any of them was, and the ones that were not keep free; a triplet or dotted division becomes
// the grid's feel (hits decide first), and a division the feel cannot make takes the nearest it can
void MajonezProcessor::gridFromOld (const juce::ValueTree& p)
{
    auto old = [&] (const juce::String& id, float def) { return p.hasProperty (id) ? (float) p.getProperty (id) : def; };
    auto feelOf = [] (int i) { return (i == 5 || i == 8 || i == 11 || i == 14) ? 1 : ((i == 6 || i == 9 || i == 12 || i == 15) ? 2 : 0); };
    struct C { int grid, free; bool on, keepDiv; int div; };
    std::vector<C> cs;
    const int ss = (int) old ("speedSync", 0.f), ps = (int) old ("spinSync", 0.f), ts = (int) old ("trigSync", 0.f);
    bool seqUsed = false;
    for (const auto& l : links) if (l.src == Src::Seq || l.src == Src::NodeSeq) seqUsed = true;
    cs.push_back ({ P::HitsGrid, P::HitsFree, ts > 0 && value (P::Trig) > 0.5f, false, ts - 1 });
    cs.push_back ({ P::SeqGrid, P::SeqFree, old ("seqSync", 1.f) > 0.5f && seqUsed, true, (int) old ("seqDiv", 13.f) });
    const int ldiv[] = { 7, 3, 10 };
    for (int l = 0; l < kNumLFOs; ++l)
    {
        const juce::String pre = "l" + juce::String (l + 1);
        cs.push_back ({ lfoParam (l, 3), lfoParam (l, 2), old (pre + "sync", 0.f) > 0.5f, true, (int) old (pre + "div", (float) ldiv[l]) });
    }
    cs.push_back ({ P::SpeedGrid, P::SpeedFree, ss > 0, false, ss - 1 });
    cs.push_back ({ P::SpinGrid, P::SpinFree, ps > 0, false, ps - 1 });
    bool inTime = false;
    int feel = 0;
    for (const auto& c : cs) if (c.on && ! inTime) { inTime = true; feel = feelOf (c.div); }
    for (const auto& c : cs)
    {
        if (c.on || c.keepDiv)
        {
            const double want = std::log (syncBeats (c.div));
            int best = 0;
            for (int k = 1; k < kGridSize; ++k)
                if (std::abs (std::log (gridBeats (k, feel)) - want) < std::abs (std::log (gridBeats (best, feel)) - want)) best = k;
            int v = best;
            if (c.grid == P::SpinGrid) v = value (P::Spin) < 0.f ? kSpinGridStill - 1 - best : kSpinGridStill + 1 + best;
            setValue (c.grid, (float) v);
        }
        setValue (c.free, inTime && ! c.on ? 1.f : 0.f);
    }
    setValue (P::InTime, inTime ? 1.f : 0.f);
    setValue (P::Feel, (float) feel);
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
    // (a project from before with a controller on its fm: it is played, so it stays as it was)
    for (auto q : { std::pair<int, int> { P::Fm, P::FmFirst }, { P::Net, P::NetFirst } })
        if (ccFor (q.first) >= 0 && ! st.getChildWithName ("sound").getChildWithName ("params").hasProperty (paramId (q.second))) setValue (q.second, 1.f);
    for (auto q : { std::pair<int, int> { 1, P::RingFirst }, { 2, P::DriveFirst } })
        if (ccFor (P::Net) >= 0 && (int) value (P::NetMode) == q.first && ! st.getChildWithName ("sound").getChildWithName ("params").hasProperty (paramId (q.second))) setValue (q.second, 1.f);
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
