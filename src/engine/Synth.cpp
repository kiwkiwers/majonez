#include "Synth.h"
#include "Sala.h"
#include "Params.h"
#include "Wavetable.h"
#include "sst/filters/FilterConfiguration.h"

namespace mz
{
namespace sf = sst::filters;

namespace
{
void filterOf (int mode, int model, int& type, int& sub) noexcept
{
    model = juce::jlimit (0, 3, model);
    if (mode == 4)
    {
        // comb: the character picks how it rings (+ / -, half the dry sound in or none)
        static const int CT[4] = { sf::fut_comb_pos, sf::fut_comb_neg, sf::fut_comb_pos, sf::fut_comb_neg };
        static const int CS[4] = { sf::st_comb_pos_50, sf::st_comb_neg_50, sf::st_comb_pos_100, sf::st_comb_neg_100 };
        type = CT[model]; sub = CS[model];
        return;
    }
    if (mode == 5) { type = -1; sub = 0; return; }   // formant: majonez's own
    static const int T[4][4] = {
        { sf::fut_cytomic_svf, sf::fut_cytomic_svf, sf::fut_cytomic_svf, sf::fut_cytomic_svf },
        { sf::fut_vintageladder, sf::fut_bp24, sf::fut_hp24, sf::fut_notch24 },
        { sf::fut_obxd_2pole_lp, sf::fut_obxd_2pole_bp, sf::fut_obxd_2pole_hp, sf::fut_obxd_2pole_n },
        { sf::fut_diode, sf::fut_cutoffwarp_bp, sf::fut_k35_hp, sf::fut_cutoffwarp_n } };
    static const int S[4][4] = {
        { sf::st_cytomic_lp, sf::st_cytomic_bp, sf::st_cytomic_hp, sf::st_cytomic_notch },
        { sf::st_vintage_type3_compensated, sf::st_Driven, sf::st_Driven, sf::st_Notch },
        { sf::st_obxd2pole_standard, sf::st_obxd2pole_standard, sf::st_obxd2pole_standard, sf::st_obxd2pole_standard },
        { sf::st_diode_24dB, sf::st_cutoffwarp_ojd2, sf::st_k35_moderate, sf::st_cutoffwarp_ojd2 } };
    model = juce::jlimit (0, 3, model); mode = juce::jlimit (0, 3, mode);
    type = T[model][mode]; sub = S[model][mode];
}
}

Synth::Synth()
{
    mpe.addListener (this);
    mpe.enableLegacyMode (2);
    // the half-band decimator: windowed sinc at a quarter of the internal rate
    constexpr int c = kHB / 2;
    float sum = 0.f;
    for (int k = 0; k < kHB; ++k)
    {
        const float x = (float) (k - c);
        const float s = x == 0.f ? 0.5f : std::sin (kPi * 0.5f * x) / (kPi * x);
        const float w = 0.42f - 0.5f * std::cos (kTwoPi * (float) k / (float) (kHB - 1)) + 0.08f * std::cos (2.f * kTwoPi * (float) k / (float) (kHB - 1));
        hbTaps[(size_t) k] = s * w;
        sum += hbTaps[(size_t) k];
    }
    for (auto& t : hbTaps) t /= sum;
    stack.reserve (128);
}

Synth::~Synth() { mpe.removeListener (this); }

void Synth::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate;
    for (auto* b : { &mixL, &mixR, &mixFL, &mixFR, &mixBL, &mixBR }) b->assign ((size_t) kMaxStretch * 2, 0.f);
    for (int v = 0; v < kMaxVoices; ++v)
        for (auto* b : { &voiceL[(size_t) v], &voiceR[(size_t) v], &voiceFL[(size_t) v], &voiceFR[(size_t) v] }) b->assign ((size_t) kMaxStretch * 2, 0.f);
    gateBuf.assign ((size_t) std::max (maxBlock, 4096) + 64, 0);
    for (auto& v : voices) v.prepare ((float) (sr * os));
    for (auto& h : hbHist) h.fill (0.f);
    allOff();
}

void Synth::setOversampling (int o)
{
    o = o >= 2 ? 2 : 1;
    if (o == os) return;
    os = o;
    for (auto& v : voices) { v.kill(); v.prepare ((float) (sr * os)); }
}

void Synth::allOff() noexcept
{
    for (auto& v : voices) v.kill();
    mpe.releaseAllNotes();
    stack.clear();
}

Voice* Synth::voiceFor (int id) noexcept
{
    // a key's id is the same every time it goes down (JUCE makes it from the channel and the note), so the tail
    // of the last time can still be ringing: the note that is held comes first
    Voice* tail = nullptr;
    for (auto& v : voices)
        if (v.isActive() && v.id() == id)
        {
            if (! v.isReleased()) return &v;
            if (tail == nullptr) tail = &v;
        }
    return tail;
}

Voice* Synth::freeVoice() noexcept
{
    Voice* best = nullptr;
    // a voice that is free (within the voice count)
    for (int i = 0; i < maxVoices; ++i) if (! voices[(size_t) i].isActive()) return &voices[(size_t) i];
    // the oldest released, then the oldest
    for (int i = 0; i < maxVoices; ++i)
    {
        auto& v = voices[(size_t) i];
        if (v.isReleased() && (best == nullptr || ! best->isReleased() || v.order() < best->order())) best = &v;
        else if (! v.isReleased() && (best == nullptr || (! best->isReleased() && v.order() < best->order()))) best = &v;
    }
    return best != nullptr ? best : &voices[0];
}

void Synth::startVoice (Voice& v, const juce::MPENote& n, bool legato, float fromPitch) noexcept
{
    Voice::Start s;
    s.note = n.initialNote; s.vel = std::max (0.01f, n.noteOnVelocity.asUnsignedFloat()); s.noteId = n.noteID;
    s.legato = legato; s.fromPitch = fromPitch; s.order = ++order;
    const bool lock = in != nullptr && in->real[P::SeedLock] > 0.5f;
    s.seed = lock ? (uint32_t) (427 + n.initialNote) : rng.next();
    v.start (s, ctx);
    expressionOf (n, v);
}

void Synth::expressionOf (const juce::MPENote& n, Voice& v) const noexcept
{
    v.setExpression ((float) n.totalPitchbendInSemitones, n.pitchbend.asSignedFloat(), n.pressure.asUnsignedFloat(), n.timbre.asUnsignedFloat());
}

void Synth::noteAdded (juce::MPENote n)
{
    const float vel = n.noteOnVelocity.asUnsignedFloat();
    if (in != nullptr && in->rain != nullptr) in->rain->note (in->clock + segOffset, n.initialNote, vel, true);
    const bool glideOn = ctx.glide > 0.0005f;
    // the key's last note may still be ringing out with the same id: it lets go of the id, or the key's next release
    // (and its pressure and bends) would go to that tail and leave this note sounding for ever
    for (auto& v : voices) if (v.isActive() && v.id() == n.noteID) v.forgetId();
    // fingered portamento: glide only from a note still held
    const bool finger = in != nullptr && in->real[P::GlideFinger] > 0.5f;
    if (mode == 0 || mode == 3)
    {
        const bool overlap = heldVoices() > 0;
        // poly legato: the nearest note held (or let go within the window), within the range, not taken over yet
        Voice* from = nullptr;
        if (mode == 3 && in != nullptr)
        {
            const float window = in->real[P::LegWindow], range = in->real[P::LegRange];
            float best = 1.0e9f;
            for (int i = 0; i < maxVoices; ++i)
            {
                auto& o = voices[(size_t) i];
                if (! o.connectable (window)) continue;
                const float d = std::abs ((float) o.noteNumber() - (float) n.initialNote);
                if (d < 0.5f || d > range + 0.01f) continue;          // (the same note again: a new note)
                if (d < best) { best = d; from = &o; }
            }
        }
        Voice* v = freeVoice();
        if (from != nullptr && v != from)
        {
            startVoice (*v, n, false, -1.f);
            const auto& r = in->real;
            const bool bend = (int) r[P::LegStyle] == 1;
            // the bend: the cents for a semitone, octave-bend times as many at an octave, in a line in between (SIPS)
            const float interval = std::abs ((float) n.initialNote - (float) from->noteNumber());
            const float slope = std::clamp (r[P::LegSlope], 1.f, 5.f);
            const float bendSemis = bend ? r[P::LegBend] * 0.01f * (1.f + (slope - 1.f) * (std::max (1.f, interval) - 1.f) / 11.f) : 0.f;
            v->connectFrom (*from, bend, r[P::LegTime], r[P::LegXfade], bendSemis, r[P::LegRelFade], r[P::LegWindow]);
        }
        else if (from != nullptr)
        {
            // the note it would take over from is the one to give up (every voice busy): it carries on as legato
            startVoice (*v, n, true, (int) in->real[P::LegStyle] == 0 ? v->pitchNow() : -1.f);
        }
        else
        {
            const bool glideNow = glideOn && lastPitch >= 0.f && (! finger || overlap);
            startVoice (*v, n, false, glideNow ? lastPitch : -1.f);
        }
    }
    else
    {
        stack.push_back ({ n.initialNote, n.noteID, vel });
        Voice& v = voices[0];
        if (v.isActive() && ! v.isReleased())
        {
            v.retarget (n.initialNote, vel, n.noteID, mode == 1);
            if (! glideOn) v.jumpPitch();
            expressionOf (n, v);
        }
        else startVoice (v, n, v.isActive(), glideOn && v.isActive() && ! finger ? v.pitchNow() : -1.f);
    }
    lastPitch = (float) n.initialNote;
    newestNoteHz = midiHz ((float) n.initialNote);
    gateStart = true;
}

void Synth::noteReleased (juce::MPENote n)
{
    if (in != nullptr && in->rain != nullptr) in->rain->note (in->clock + segOffset, n.initialNote, 0.f, false);
    const float lift = n.noteOffVelocity.asUnsignedFloat();
    if (mode == 0 || mode == 3)
    {
        if (auto* v = voiceFor (n.noteID)) v->release (lift);
        return;
    }
    for (size_t i = 0; i < stack.size(); ++i) if (stack[i].id == n.noteID) { stack.erase (stack.begin() + (long) i); break; }
    Voice& v = voices[0];
    if (v.id() != n.noteID) return;
    if (! stack.empty())
    {
        const auto top = stack.back();
        v.retarget (top.note, top.vel, top.id, false);
        if (ctx.glide <= 0.0005f) v.jumpPitch();
    }
    else v.release (lift);
}

void Synth::notePressureChanged (juce::MPENote n) { if (auto* v = voiceFor (n.noteID)) expressionOf (n, *v); }
void Synth::notePitchbendChanged (juce::MPENote n) { if (auto* v = voiceFor (n.noteID)) expressionOf (n, *v); }
void Synth::noteTimbreChanged (juce::MPENote n) { if (auto* v = voiceFor (n.noteID)) expressionOf (n, *v); }

void Synth::handleMidi (const juce::MidiMessage& m) noexcept
{
    if (m.isController())
    {
        const int cc = m.getControllerNumber();
        const float v = (float) m.getControllerValue() / 127.f;
        if (cc == 1) wheel = v;
        else if (cc == 11) expr = v;
        else if (cc == 120 || cc == 123) { if (cc == 120) { for (auto& vv : voices) vv.kill(); } mpe.releaseAllNotes(); stack.clear(); return; }
    }
    if (m.isController() && in != nullptr)
    {
        const int cc = m.getControllerNumber();
        const float v = (float) m.getControllerValue() / 127.f;
        if (cc == (int) in->real[P::CcA]) ccA = v;
        if (cc == (int) in->real[P::CcB]) ccB = v;
    }
    if (m.isChannelPressure()) at = (float) m.getChannelPressureValue() / 127.f;
    else if (m.isPitchWheel()) uiBend.store ((float) (m.getPitchWheelValue() - 8192) / 8192.f, std::memory_order_relaxed);
    mpe.processNextMidiEvent (m);
}

bool Synth::startsOrStopsNotes (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOnOrOff()) return true;
    if (! m.isController()) return false;
    // sustain and sostenuto (letting go of the pedal ends notes), all notes / sound off, and the MPE setup messages
    const int cc = m.getControllerNumber();
    return cc == 64 || cc == 66 || cc == 120 || cc == 123 || cc == 121 || cc == 6 || cc == 38 || (cc >= 98 && cc <= 101);
}

void Synth::renderJob (void* self, int i) noexcept { static_cast<Synth*> (self)->renderVoice (i); }

void Synth::renderVoice (int i) noexcept
{
    const int vi = playing[(size_t) i];
    Voice& v = voices[(size_t) vi];
    float* bl = voiceL[(size_t) vi].data();
    float* br = voiceR[(size_t) vi].data();
    float* fl = voiceFL[(size_t) vi].data();
    float* fr = voiceFR[(size_t) vi].data();
    std::fill (bl, bl + stretchLen * os, 0.f);
    std::fill (br, br + stretchLen * os, 0.f);
    if (salaSplit) { std::fill (fl, fl + stretchLen * os, 0.f); std::fill (fr, fr + stretchLen * os, 0.f); }
    for (int k = 0; k < planCount; ++k)
    {
        const auto& pl = plan[(size_t) k];
        v.setExpression (exprPlan[(size_t) vi][(size_t) k]);
        v.render (pl.ctx, bl + pl.start * os, br + pl.start * os, salaSplit ? fl + pl.start * os : nullptr, salaSplit ? fr + pl.start * os : nullptr);
    }
}

float Synth::lfoShapeValue (int l, float ph, int shape) const noexcept
{
    switch (shape)
    {
        case 0: return std::sin (kTwoPi * ph);
        case 1: return 1.f - 4.f * std::abs (ph - 0.5f);
        case 2: return ph * 2.f - 1.f;
        case 3: return ph < 0.5f ? 1.f : -1.f;
        case 4: return lfoHold[(size_t) l];
        default:
        {
            const float t = 0.5f - 0.5f * std::cos (kPi * ph);
            return lfoPrev[(size_t) l] + (lfoHold[(size_t) l] - lfoPrev[(size_t) l]) * t;
        }
    }
}

void Synth::updateSources (int m) noexcept
{
    const float dt = (float) m / (float) sr;
    const float* nrm = in->norm;
    const float* rv = in->real;
    // global links on the lfo rates (macros, controllers, other lfos)
    std::array<float, kNumLFOs> rateOff {};
    float seqRateOff = 0.f;
    const auto& ls = *in->links;
    for (int k = 0; k < ls.nGlobal; ++k)
    {
        const auto& lk = ls.links[(size_t) ls.globalLinks[(size_t) k]];
        for (int l = 0; l < kNumLFOs; ++l) if (lk.target == lfoParam (l, 0)) rateOff[(size_t) l] += lk.apply (gsrc[(size_t) lk.slot()]);
        if (lk.target == P::SeqRate) seqRateOff += lk.apply (gsrc[(size_t) lk.slot()]);
    }
    const double beatsNow = in->ppq + (double) segOffset / sr * in->bpm / 60.0;
    for (int l = 0; l < kNumLFOs; ++l)
    {
        const bool sync = rv[lfoParam (l, 2)] > 0.5f;
        const double beats = syncBeats ((int) rv[lfoParam (l, 3)]);
        float& ph = lfoPh[(size_t) l];
        const float before = ph;
        if (sync && in->playing && ! (rv[lfoParam (l, 4)] > 0.5f)) ph = (float) std::fmod (beatsNow / beats, 1.0);
        else
        {
            const float hz = sync ? (float) (in->bpm / 60.0 / beats) : lfoHz (clamp01 (nrm[lfoParam (l, 0)] + rateOff[(size_t) l]));
            ph += hz * dt;
            ph -= std::floor (ph);
        }
        if (ph < before) { lfoPrev[(size_t) l] = lfoHold[(size_t) l]; lfoHold[(size_t) l] = rng.bi(); }
        gsrc[(size_t) (Src::Lfo1 + l)] = lfoShapeValue (l, ph, (int) rv[lfoParam (l, 1)]);
        gsrc[(size_t) (Src::Count + l)] = lfoShapeValue (l, ph + 0.25f - std::floor (ph + 0.25f), (int) rv[lfoParam (l, 1)]);
    }
    // the sequencer: on the song's grid while it plays, else running on its own
    {
        const int len = juce::jlimit (1, kSeqSteps, (int) rv[P::SeqSteps]);
        const bool sync = rv[P::SeqSync] > 0.5f, retrig = rv[P::SeqRetrig] > 0.5f;
        const double div = syncBeats ((int) rv[P::SeqDiv]);
        const float stepsPerSec = sync ? (float) (in->bpm / 60.0 / div) : seqHz (clamp01 (nrm[P::SeqRate] + seqRateOff));
        if (sync && in->playing && ! retrig) seqPos = (float) std::fmod (std::max (0.0, beatsNow) / div, (double) len);
        else
        {
            seqPos += stepsPerSec * dt;
            if (seqPos >= (float) len) seqPos -= (float) len * std::floor (seqPos / (float) len);
        }
        seqInc = stepsPerSec * dt;
        gsrc[Src::Seq] = seqAt (ls.seq, seqPos, len, rv[P::SeqGlide]);
    }
    gsrc[Src::Follow] = follow;
    gsrc[Src::CcA] = ccA; gsrc[Src::CcB] = ccB;
    gsrc[Src::Wheel] = wheel; gsrc[Src::Aftertouch] = at; gsrc[Src::Expr] = expr;
    for (int k = 0; k < kNumMacros; ++k) gsrc[(size_t) (Src::Mac1 + k)] = nrm[P::M1 + k];
}

// where the trigger grid is (beats) at sample `at` of the block: the song's place while it plays, else our own clock
double Synth::gridBeats (int at) const noexcept
{
    if (in->playing) return in->ppq + (double) at / sr * in->bpm / 60.0;
    return (time + (double) (at - segOffset) / sr) * in->bpm / 60.0;
}

void Synth::fillCtx (int m) noexcept
{
    const float* rv = in->real;
    ctx.norm = in->norm; ctx.links = in->links; ctx.gsrc = gsrc.data(); ctx.rain = in->rain;
    ctx.srBase = (float) sr; ctx.os = os; ctx.srInt = (float) sr * (float) os;
    ctx.m = m; ctx.dt = (float) m / (float) sr; ctx.time = time;
    const int ss = (int) rv[P::SpeedSync], ps = (int) rv[P::SpinSync];
    ctx.speedHz = ss > 0 ? (float) (in->bpm / 60.0 / syncBeats (ss - 1)) : -1.f;
    ctx.spinSync = ps > 0;
    ctx.spinHz = ps > 0 ? (float) (in->bpm / 60.0 / syncBeats (ps - 1)) : 0.f;
    if (ctx.spinSync) spinA += ctx.dt * ctx.spinHz * kTwoPi * (rv[P::Spin] < 0.f ? -1.f : 1.f);
    else spinA += ctx.dt * rv[P::Spin] * 1.3f;
    if (spinA > 1000.f || spinA < -1000.f) spinA = std::fmod (spinA, kTwoPi);
    ctx.spinA = spinA;
    uiSpinA.store (spinA, std::memory_order_relaxed);
    ctx.nodes = std::min (nodeCap, (int) rv[P::Nodes]);
    ctx.snap = (int) rv[P::Snap]; ctx.root = (int) rv[P::Root]; ctx.scaleMask = scaleMask ((int) rv[P::ScaleType]);
    ctx.netMode = (int) rv[P::NetMode]; ctx.octave = (int) rv[P::Octave];
    ctx.salaDepth = salaSplit ? in->sala->depth : 0.f;
    ctx.bpm = (float) std::max (20.0, in->bpm);
    ctx.beat = in->playing ? in->ppq + (double) segOffset / sr * in->bpm / 60.0 : time * in->bpm / 60.0;
    ctx.rytmOn = rv[P::RytmOn] > 0.5f; ctx.rytmPure = (int) rv[P::RytmTuning] == 0; ctx.rytmFold = rv[P::RytmFold] > 0.5f;
    {
        static constexpr float kDiv[] = { 4.f, 2.f, 1.f, 0.5f, 0.25f };
        ctx.rytmDiv = kDiv[juce::jlimit (0, 4, (int) rv[P::RytmDiv])];
    }
    {
        // the beat's note: the lowest held (if none is held, the last one)
        int lo = 999;
        for (int i = 0; i < maxVoices; ++i) { const auto& v = voices[(size_t) i]; if (v.isActive() && ! v.isReleased()) lo = std::min (lo, v.noteNumber()); }
        if (lo < 999) rytmRef = (float) lo;
        ctx.rytmRef = rytmRef;
    }
    ctx.tuneSteps = rv[P::TuneSteps] > 0.5f; ctx.ratioSteps = rv[P::RatioSteps] > 0.5f; ctx.posSteps = rv[P::PosSteps] > 0.5f;
    ctx.legXfade = rv[P::LegXfade]; ctx.legRelFade = rv[P::LegRelFade]; ctx.legAtkFade = rv[P::LegAtkFade]; ctx.legNode = rv[P::LegNode];
    ctx.legWindow = rv[P::LegWindow];
    filterOf ((int) rv[P::FMode], (int) rv[P::FModel], ctx.fType, ctx.fSub);
    ctx.fMode = (int) rv[P::FMode]; ctx.fQuant = (int) rv[P::FQuant];
    {
        const int ti = (int) rv[P::Table];
        const auto& tables = Wavetables::get();
        ctx.table = ti >= tables.count() ? (in->userTable != nullptr ? in->userTable : &tables[0]) : &tables[ti];
    }
    ctx.path = (int) rv[P::Path];
    ctx.trig = rv[P::Trig] > 0.5f;
    ctx.trigDiv = ctx.trig ? (int) rv[P::TrigSync] : 0;
    ctx.gridStep = false;
    ctx.seqPos = seqPos; ctx.seqInc = seqInc; ctx.seqGlide = rv[P::SeqGlide];
    ctx.seqLen = juce::jlimit (1, kSeqSteps, (int) rv[P::SeqSteps]); ctx.seqShift = (int) rv[P::SeqShift];
    ctx.seqRetrig = rv[P::SeqRetrig] > 0.5f;
    ctx.driftHz = driftHz (rv[P::DriftRate]); ctx.driftSmooth = rv[P::DriftSmooth];
    ctx.velsens = rv[P::VelSens];
    ctx.glide = glideSec (rv[P::Glide]);
    for (int l = 0; l < kNumLFOs; ++l)
    {
        ctx.lfoShape[(size_t) l] = (int) rv[lfoParam (l, 1)];
        ctx.lfoRetrig[(size_t) l] = rv[lfoParam (l, 4)] > 0.5f;
        const bool sync = rv[lfoParam (l, 2)] > 0.5f;
        const float hz = sync ? (float) (in->bpm / 60.0 / syncBeats ((int) rv[lfoParam (l, 3)])) : lfoHz (in->norm[lfoParam (l, 0)]);
        ctx.lfoInc[(size_t) l] = hz * ctx.dt;
    }
}

void Synth::render (float* L, float* R, int n, const juce::MidiBuffer& midi, const SynthIn& input) noexcept
{
    in = &input;
    const float* rv = input.real;
    // sala: the voices split near / far while one is on in the main chain; the bloom send while there is one anywhere
    salaAny = input.sala != nullptr && input.sala->any && (int) input.sala->fL.size() >= n;
    salaSplit = salaAny && input.sala->split;
    if (input.sala != nullptr) input.sala->n = salaAny ? n : 0;
    // settings that change how notes are dealt
    const int newMode = (int) rv[P::Mode];
    maxVoices = juce::jlimit (1, kMaxVoices, (int) rv[P::Voices]);
    if (newMode != mode) { for (auto& v : voices) if (v.isActive()) v.release (0.f); stack.clear(); mode = newMode; }
    if (mode == 1 || mode == 2) maxVoices = 1;
    for (int i = maxVoices; i < kMaxVoices; ++i) if (voices[(size_t) i].isActive() && ! voices[(size_t) i].isReleased()) voices[(size_t) i].release (0.f);
    const bool wantMpe = rv[P::Mpe] > 0.5f;
    const int br = (int) rv[P::BendRange];
    if (wantMpe != mpeOn || br != bendRange)
    {
        mpe.releaseAllNotes();
        if (wantMpe)
        {
            juce::MPEZoneLayout layout;
            layout.setLowerZone (15, 48, br);
            mpe.setZoneLayout (layout);
        }
        else mpe.enableLegacyMode (br);
        mpeOn = wantMpe; bendRange = br;
    }
    if (panicFlag.exchange (false)) allOff();

    const int nGate = std::min (n, (int) gateBuf.size());
    std::fill (gateBuf.begin(), gateBuf.begin() + nGate, (uint8_t) 0);
    auto it = midi.cbegin();
    const auto end = midi.cend();
    int pos = 0;
    segOffset = 0;
    fillCtx (0);
    while (pos < n)
    {
        segOffset = pos;
        gateStart = false;
        while (it != end && (*it).samplePosition <= pos) { handleMidi ((*it).getMessage()); ++it; }
        // the stretch: up to the next event that starts or stops notes (at least 8 samples)
        // (the follower moves the voices: it is heard every few milliseconds)
        int stretchEnd = std::min (n, pos + (in->links->uses[Src::Follow] ? 256 : kMaxStretch));
        for (auto j = it; j != end && (*j).samplePosition < stretchEnd; ++j)
            if (startsOrStopsNotes ((*j).getMessage())) { stretchEnd = std::max (pos + 8, (*j).samplePosition); break; }
        stretchEnd = std::min (stretchEnd, n);
        stretchLen = stretchEnd - pos;
        nPlaying = 0;
        bool held = false;
        for (int v = 0; v < kMaxVoices; ++v)
            if (voices[(size_t) v].isActive()) { playing[(size_t) nPlaying++] = v; held = held || ! voices[(size_t) v].isReleased(); }
        // plan its control blocks, one after another
        planCount = 0;
        int p = pos;
        for (; p < stretchEnd && planCount < kMaxPlan; )
        {
            if (planCount > 0)
            {
                segOffset = p;
                while (it != end && (*it).samplePosition <= p) { handleMidi ((*it).getMessage()); ++it; }   // bends, pressure, controllers
            }
            int m = std::min (kCtl, stretchEnd - p);
            // trigger sync: a block starts on every step of the grid, so the waiting nodes sound right on it
            bool onGrid = false;
            const int td = rv[P::Trig] > 0.5f ? (int) rv[P::TrigSync] : 0;
            if (td > 0)
            {
                const double div = syncBeats (td - 1);
                const double b = gridBeats (p);
                const auto g = (long long) std::floor (b / div + 1e-7);
                onGrid = g != lastGrid;
                lastGrid = g;
                const double toNext = ((double) (g + 1) * div - b) * 60.0 / std::max (1.0, in->bpm) * sr;
                const int k = (int) std::ceil (toNext - 1e-6);
                if (k >= 1 && k < m) m = k;
            }
            else lastGrid = std::numeric_limits<long long>::min();
            updateSources (m);
            fillCtx (m);
            ctx.gridStep = onGrid;
            auto& pl = plan[(size_t) planCount];
            pl.ctx = ctx;
            pl.src = gsrc;
            pl.ctx.gsrc = pl.src.data();
            pl.start = p - pos;
            for (int i = 0; i < nPlaying; ++i) exprPlan[(size_t) playing[(size_t) i]][(size_t) planCount] = voices[(size_t) playing[(size_t) i]].expression();
            time += (double) m / sr;
            p += m;
            ++planCount;
        }
        // (the plan is full: the rest of the stretch is the next one)
        stretchEnd = p;
        stretchLen = stretchEnd - pos;
        // the voices, each on whichever core is free
        if (workers != nullptr) workers->run (nPlaying, &Synth::renderJob, this);
        else for (int i = 0; i < nPlaying; ++i) renderVoice (i);
        const int nS = stretchLen * os;
        std::fill (mixL.begin(), mixL.begin() + nS, 0.f);
        std::fill (mixR.begin(), mixR.begin() + nS, 0.f);
        if (salaAny) for (auto* b : { &mixFL, &mixFR, &mixBL, &mixBR }) std::fill (b->begin(), b->begin() + nS, 0.f);
        const float bloomT = in->sala != nullptr ? std::max (0.05f, in->sala->bloomTime) : 1.f;
        for (int i = 0; i < nPlaying; ++i)
        {
            const int vi = playing[(size_t) i];
            const auto& vl = voiceL[(size_t) vi];
            const auto& vr = voiceR[(size_t) vi];
            juce::FloatVectorOperations::add (mixL.data(), vl.data(), nS);
            juce::FloatVectorOperations::add (mixR.data(), vr.data(), nS);
            if (! salaAny) continue;
            // sala: the far side; and the bloom send, each note into the room as far as it has opened (held longer, more)
            float x = std::min (1.f, voices[(size_t) vi].ageNow() / bloomT);
            const float bloom = x * x * (3.f - 2.f * x);
            if (salaSplit)
            {
                juce::FloatVectorOperations::add (mixFL.data(), voiceFL[(size_t) vi].data(), nS);
                juce::FloatVectorOperations::add (mixFR.data(), voiceFR[(size_t) vi].data(), nS);
                juce::FloatVectorOperations::addWithMultiply (mixBL.data(), voiceFL[(size_t) vi].data(), bloom, nS);
                juce::FloatVectorOperations::addWithMultiply (mixBR.data(), voiceFR[(size_t) vi].data(), bloom, nS);
            }
            juce::FloatVectorOperations::addWithMultiply (mixBL.data(), vl.data(), bloom, nS);
            juce::FloatVectorOperations::addWithMultiply (mixBR.data(), vr.data(), bloom, nS);
        }
        // back to the host's rate (sala's buses with the rest)
        const int m = stretchLen;
        const int nCh = salaAny ? 6 : 2;
        float* outs[6] = { L + pos, R + pos, nullptr, nullptr, nullptr, nullptr };
        const std::vector<float>* ins[6] = { &mixL, &mixR, &mixFL, &mixFR, &mixBL, &mixBR };
        if (salaAny)
        {
            auto& h = *in->sala;
            outs[2] = h.fL.data() + pos; outs[3] = h.fR.data() + pos; outs[4] = h.bL.data() + pos; outs[5] = h.bR.data() + pos;
        }
        if (os == 1) { for (int c = 0; c < nCh; ++c) std::copy (ins[c]->begin(), ins[c]->begin() + m, outs[c]); }
        else
        {
            for (int s = 0; s < m; ++s)
            {
                for (int k = 0; k < 2; ++k)
                {
                    hbPos = (hbPos + 1) & 63;
                    for (int c = 0; c < nCh; ++c) hbHist[(size_t) c][(size_t) hbPos] = (*ins[c])[(size_t) (s * 2 + k)];
                }
                for (int c = 0; c < nCh; ++c)
                {
                    float y = 0.f;
                    for (int t = 0; t < kHB; ++t) y += hbTaps[(size_t) t] * hbHist[(size_t) c][(size_t) ((hbPos - t) & 63)];
                    outs[c][s] = y;
                }
            }
        }
        // no DC (fold and ring can leave some)
        for (int s = pos; s < stretchEnd; ++s)
        {
            const float xl = L[s], xr = R[s];
            dcL = xl - dcXL + 0.9995f * dcL; dcXL = xl; L[s] = dcL;
            dcR = xr - dcXR + 0.9995f * dcR; dcXR = xr; R[s] = dcR;
        }
        // the follower hears what the voices made
        if (in->links->uses[Src::Follow])
        {
            const float ka = 1.f - std::exp (-1.f / (std::max (0.0005f, tAtt (rv[P::FolAtt])) * (float) sr));
            const float kr = 1.f - std::exp (-1.f / (std::max (0.005f, tRel (rv[P::FolRel])) * (float) sr));
            const float gain = juce::Decibels::decibelsToGain (rv[P::FolGain]);
            float e = folEnv;
            for (int s = pos; s < stretchEnd; ++s)
            {
                const float x = 0.5f * (std::abs (L[s]) + std::abs (R[s]));
                e += (x - e) * (x > e ? ka : kr);
            }
            if (! std::isfinite (e)) e = 0.f;
            folEnv = e;
            follow = std::min (1.f, e * gain);
        }
        else follow = folEnv = 0.f;
        for (int s = pos; s < std::min (stretchEnd, nGate); ++s) gateBuf[(size_t) s] = held ? 1 : 0;
        if (gateStart && pos < nGate) gateBuf[(size_t) pos] |= 2;
        pos = stretchEnd;
    }
    while (it != end) { handleMidi ((*it).getMessage()); ++it; }
    if (! std::isfinite (dcL) || ! std::isfinite (dcR)) { dcL = dcR = dcXL = dcXR = 0.f; }

    // the effects (and anything else every note shares) hear the per-note and per-node sources as one value each:
    // the envelopes as the most open note has them, hits as how much hitting there is, the rest as the newest note
    {
        float e2 = 0.f, e3 = 0.f, hits = 0.f;
        const Voice* nw = nullptr;
        for (const auto& v : voices)
        {
            if (! v.isActive()) continue;
            e2 = std::max (e2, v.env2Now()); e3 = std::max (e3, v.env3Now()); hits = std::max (hits, v.hitActivity());
            if (nw == nullptr || v.order() > nw->order()) nw = &v;
        }
        gsrc[Src::Env2] = e2; gsrc[Src::Env3] = e3; gsrc[Src::Hit] = hits;
        if (nw != nullptr) nw->forEffects (gsrc.data());
        else gsrc[Src::Field] = 0.f;          // (the rest keep the last note's values)
        gsrc[Src::NodeRnd] = 0.f;
    }

    // what the editor shows
    auto& sv = viewScratch;
    const Voice* newest = nullptr;
    sv.newest = -1; sv.nVoices = 0;
    for (int i = 0; i < kMaxVoices; ++i)
    {
        const auto& v = voices[(size_t) i];
        if (v.isActive())
        {
            v.fillView (sv.voices[(size_t) i]);
            ++sv.nVoices;
            if (newest == nullptr || v.order() > newest->order()) { newest = &v; sv.newest = i; }
        }
        else sv.voices[(size_t) i].note = -1;
    }
    sv.seqPos = seqPos;
    if (newest != nullptr)
    {
        newest->fillLaneValues (sv.lanes);
        if (rv[P::SeqRetrig] > 0.5f) sv.seqPos = newest->seqPosition();
    }
    view.write (sv);
    for (int s = 0; s < kSrcSlots; ++s) uiSrc[(size_t) s].store (gsrc[(size_t) s], std::memory_order_relaxed);
    if (newest != nullptr)
    {
        const auto& nv = sv.voices[(size_t) sv.newest];
        uiSrc[Src::Env2].store (nv.env2, std::memory_order_relaxed);
        uiSrc[Src::Env3].store (nv.env3, std::memory_order_relaxed);
        uiSrc[Src::Vel].store (newest->velocity(), std::memory_order_relaxed);
        uiSrc[Src::Press].store (newest->pressureNow(), std::memory_order_relaxed);
        uiSrc[Src::Slide].store (newest->slideNow(), std::memory_order_relaxed);
    }
    uiWheel.store (wheel, std::memory_order_relaxed);
    in = nullptr;
}
} // namespace mz
