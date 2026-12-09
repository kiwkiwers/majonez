// real(ish) gear, part 2: JURAND KOSMOS ECHO (tape echo) and GOŃ ROZKOSZ RZYMSKICH ŁAŹNI (analog timeshifter)
#include "GearFX.h"

namespace chimera
{
//==============================================================================
// JURAND KOSMOS ECHO
namespace
{
constexpr float kBumpDb = 2.5f;                 // the playback head's bump (the loudest part of the loop)
const float kBumpGain = std::pow (10.f, kBumpDb / 20.f);
constexpr double kLoopSeconds = 7.2;            // the endless tape: about 1.7 m, 7 s at the middle speed
constexpr float kRecCal = 2.f;                  // 0 VU (-18 dBFS rms) reaches the tape at 0.36 peak
constexpr float kSatKnee = 1.3f;                // the tape: about 1 % THD at 0 VU, 4 % at +6
constexpr float kRevCal = 1.25f;                // REVERB VOLUME 10: the springs about as loud as the dry sound
constexpr float kHeadGain[3] = { 1.f, 0.97f, 0.985f };    // heads set up as equal as the alignment allows

// INSTRUMENT VOLUME: an audio taper pot, about unity at 6, +12 dB at 10
inline float volumeGain (float dial) noexcept
{
    const float d = clamp01 (dial / 10.f);
    return d <= 0.f ? 0.f : 4.f * std::pow (d, 2.6f);
}
// the oxide: soft, symmetric saturation (bias imperfections add a little of the even kind)
inline float tapeSat (float x) noexcept
{
    const float u = x * (1.f / kSatKnee);
    return x / std::sqrt (1.f + u * u);
}
} // namespace

constexpr float JurandFX::kHead[3];
constexpr float JurandFX::kHead301[3];

int JurandFX::headsOf301 (int mode) noexcept
{
    static const int m[7] = { 1, 2, 4, 3, 6, 5, 7 };          // 1, 2, 3, 1+2, 2+3, 1+3, 1+2+3
    return m[juce::jlimit (0, 6, mode)];
}

float JurandFX::syncSpeed301 (int mode, float beatsPerNote, float bpm) noexcept
{
    const int h = headsOf301 (mode);
    const float d = kHead301[(h & 4) ? 2 : ((h & 2) ? 1 : 0)];
    const float T = beatsPerNote * 60.f / juce::jmax (20.f, bpm);
    float s = d / juce::jmax (1e-4f, T);
    for (int i = 0; i < 12 && s < kSpeedMin301; ++i) s *= 2.f;
    for (int i = 0; i < 12 && s > kSpeedMax301; ++i) s *= 0.5f;
    return s;
}

int JurandFX::headsOf (int mode) noexcept
{
    // the selector's table (service notes): 1-4 repeat, 5-11 reverb + echo, 12 reverb only
    static const int m[12] = { 1, 2, 4, 6, 1, 2, 4, 3, 6, 5, 7, 0 };
    return m[juce::jlimit (0, 11, mode)];
}

float JurandFX::intensityGain (float dial, float adj) noexcept
{
    // VR5 is linear; VR12 sets where the loop gain reaches 1 at the head bump (heads in parallel average, so any mode)
    return clamp01 (dial / 10.f) * 10.f / juce::jmax (1.f, adj) / kBumpGain;
}

float JurandFX::syncSpeed (int mode, float beatsPerNote, float bpm) noexcept
{
    const int h = headsOf (mode);
    if (h == 0) return 1.f;
    const float d = kHead[(h & 4) ? 2 : ((h & 2) ? 1 : 0)];
    const float T = beatsPerNote * 60.f / juce::jmax (20.f, bpm);
    float s = d / juce::jmax (1e-4f, T);
    for (int i = 0; i < 12 && s < 0.5f; ++i) s *= 2.f;       // the motor can't go that slow: half the note
    for (int i = 0; i < 12 && s > 1.8f; ++i) s *= 0.5f;      // ... or that fast: twice the note
    return s;
}

JurandFX::JurandFX()
{
    static std::atomic<uint32_t> machines { 0 };
    const uint32_t h = hash32 (0x51ace0u + 977u * machines.fetch_add (1));
    rng.setSeed (h | 1u);
    tank.seed (h * 2654435761u + 7u);
}

void JurandFX::prepare (double s, int)
{
    sr = s;
    const float fs = (float) s;
    int len = 1;
    while (len < (int) (s * 0.75) + 8) len <<= 1;
    mask = len - 1;
    tapePos.assign ((size_t) len, 0.0);
    for (auto& t : tape) t.assign ((size_t) len, 0.f);
    // the RE-301: the sound on sound loop (a whole loop of tape and some), the chorus line
    int sl = 1;
    while (sl < (int) (kSos301 * kSosCells) + 4096) sl <<= 1;
    sosMask = sl - 1;
    for (auto& t : sosTape) t.assign ((size_t) sl, 0.f);
    int cl = 1;
    while (cl < (int) (0.02 * s) + 8) cl <<= 1;
    choMask = cl - 1;
    for (auto& b : choBuf) b.assign ((size_t) cl, 0.f);
    for (int c = 0; c < 2; ++c)
    {
        choPre[c][0].setLP (7000.f, 0.54f, fs); choPre[c][1].setLP (7000.f, 1.31f, fs);
        choPost[c][0].setLP (7000.f, 0.54f, fs); choPost[c][1].setLP (7000.f, 1.31f, fs);
    }
    for (auto& c : ch)
    {
        c.emph.setHighShelf (3200.f, 9.f, fs);
        c.deemph.setHighShelf (3200.f, -9.f, fs);
        c.inHP.setLP (15.f, fs);
        c.outHP.setLP (10.f, fs);
    }
    tank.prepare (s);
    SpringTank::Settings st;            // the three springs of the Z-3F unit
    st.decay = 2.8f; st.tension = 0.6f; st.length = 0.62f; st.tone = 0.42f; st.drip = 0.55f; st.width = 0.35f; st.count = 3;
    tank.configure (st);
    revHP.setHP (180.f, 0.6f, fs);
    revLP.setLP (4800.f, 0.6f, fs);
    reset();
}

void JurandFX::reset()
{
    const int len = mask + 1;
    // the tape so far: silence, recorded at the middle speed
    for (int j = 0; j < len; ++j) tapePos[(size_t) j] = (double) (j - len) / sr;
    for (auto& t : tape) std::fill (t.begin(), t.end(), 0.f);
    wpos = len;
    X = 0.0;
    for (int k = 0; k < 3; ++k) rd[(size_t) k] = (int64_t) len - (int64_t) std::ceil ((double) kHead[k] * sr) - 2;
    for (auto& c : ch)
    {
        for (auto* b : { &c.emph, &c.deemph, &c.pb1, &c.pb2, &c.bump, &c.lowCut, &c.bass, &c.treble }) b->reset();
        c.inHP.z = c.outHP.z = c.recLoss.z = 0.f;
        c.pb = 0.f;
    }
    tank.reset(); revHP.reset(); revLP.reset();
    speed = speedCmd = 1.f;
    capPh = rollPh = loopPh = 0.f; wow = wowV = wowTarget = 0.f; wowCount = 0; wfFrom = wfTo = 0.f;
    tankIdle = false;
    filterSpeed = filterHf = -1.f; toneBass = toneTreble = -99.f;
    vuEnv = fbEnv = 0.f; uiHop = 0;
    primed = false;
    for (auto& t : sosTape) std::fill (t.begin(), t.end(), 0.f);
    sosW = 0; sosPrevC = 0.0; sosPrev[0] = sosPrev[1] = 0.f;
    for (auto& b : choBuf) std::fill (b.begin(), b.end(), 0.f);
    choW = 0;
    for (int c = 0; c < 2; ++c)
    {
        for (auto* b : { &choPre[c][0], &choPre[c][1], &choPost[c][0], &choPost[c][1], &sosPb[c], &toneLo[c], &toneHi[c] }) b->reset();
    }
    choPh1 = choPh2 = motorPh = 0.f;
    sChorus = sSos = 0.f; sDirect = 1.f;
    tone301Bass = tone301Treble = sosCut = -99.f;
    lastModel = -1;
}

void JurandFX::seekHeads (const float* head) noexcept
{
    const int64_t oldest = wpos - (int64_t) mask + 4;
    for (int k = 0; k < 3; ++k)
    {
        const double q = X - (double) head[k];
        int64_t m = wpos - 4;
        while (m > oldest && tapePos[(size_t) (m & mask)] > q) --m;
        rd[(size_t) k] = m;
    }
}

// the wavelength losses follow the tape speed: gap and spacing loss at playback, self-demagnetisation at
// recording; the head bump moves with it too
void JurandFX::setTapeFilters (float s, float hf, float bias) noexcept
{
    const float fs = (float) sr, ny = 0.45f * fs;
    for (auto& c : ch)
    {
        c.recLoss.setLP (juce::jmin (ny, 11000.f * s * hf * (1.f - 0.25f * bias)), fs);
        c.pb1.setLP (juce::jmin (ny, 6200.f * s * hf), 0.62f, fs);
        c.bump.setPeak (95.f * s, 1.1f, kBumpDb, fs);
        c.lowCut.setHP (28.f * s, 0.6f, fs);
    }
    filterSpeed = s; filterHf = hf;
}

// 2.13: the loop gain to aim for. A runaway (loop gain at 1 or more) falls back to 0.8 once the input has been quiet
// for a second, so it dies away instead of howling on its own; below a runaway nothing changes, and RUN ON keeps the
// machine's behaviour
float JurandFX::fbTarget (float fbT, const float* L, const float* R, int n, bool runOn) noexcept
{
    float peak = 0.f;
    for (int i = 0; i < n; ++i) peak = juce::jmax (peak, std::abs (L[i]), std::abs (R[i]));
    quietSamples = peak > 3.0e-5f ? 0 : quietSamples + n;
    if (runOn || quietSamples < (int64_t) sr || fbT * kBumpGain < 0.999f) return fbT;
    return 0.8f / kBumpGain;
}

float JurandFX::dropout (double q, int kind) const noexcept
{
    if (kind == 0) return 1.f;
    // the loop comes round every kLoopSeconds: its flaws (and the splice) pass the heads again and again
    double p = q / kLoopSeconds;
    p -= std::floor (p);
    constexpr int cells = 1440;                    // 5 ms of tape each
    const double c = p * (double) cells;
    const int i0 = (int) c;
    const float f = (float) (c - (double) i0);
    const float th = kind == 1 ? 0.992f : 0.94f;
    auto depth = [th] (int i) {
        const float u = hashUni ((uint32_t) i * 2654435761u + 0x2f6bu);
        return u > th ? (u - th) / (1.f - th) : 0.f;
    };
    const float d0 = depth (i0), d1 = depth ((i0 + 1) % cells);
    const float sm = f * f * (3.f - 2.f * f);
    float g = 1.f - (kind == 1 ? 0.25f : 0.7f) * (d0 + (d1 - d0) * sm);
    // the splice: a short dip where the two ends of the tape are taped together
    const double sp = p * kLoopSeconds;
    if (sp < 0.008) g *= 1.f - (kind == 1 ? 0.2f : 0.5f) * std::sin ((float) (sp / 0.008) * kPi);
    return g;
}

void JurandFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    const int model = v.choice (JurP::Model) == 1 ? 1 : 0;
    if (model != lastModel)
    {
        // the other machine: its heads are somewhere else on the same tape, its tone sits elsewhere
        if (lastModel >= 0 || model == 1) seekHeads (model == 1 ? kHead301 : kHead);
        toneBass = toneTreble = tone301Bass = tone301Treble = -99.f;
        lastModel = model;
        uiModel.store (model, std::memory_order_relaxed);
    }
    if (model == 1) { process301 (L, R, n, v, info); return; }
    const float fs = (float) sr;
    const int mode = juce::jlimit (0, 11, v.choice (JurP::Mode));
    const int heads = headsOf (mode);
    const bool fromPA = v.choice (JurP::Input) == 1;
    const float inGain = fromPA ? 1.f : volumeGain (v.get (JurP::InVol));
    const float dryT = fromPA ? 0.f : 1.f;
    const float echoT = heads != 0 ? clamp01 (v.get (JurP::EchoVol) / 10.f) * 1.41f : 0.f;
    const float revT = reverbOf (mode) ? clamp01 (v.get (JurP::RevVol) / 10.f) * kRevCal : 0.f;
    const int outSw = v.choice (JurP::Output);
    const float outT = outSw == 0 ? dbToGain (-12.f) : (outSw == 2 ? dbToGain (8.f) : 1.f);
    const float fbT = heads != 0 ? intensityGain (v.get (JurP::Intensity), v.get (JurP::IntAdj)) : 0.f;
    const float fbUse = fbTarget (fbT, L, R, n, v.on (JurP::RunOn));
    const float cancelT = v.on (JurP::Cancel) ? 0.f : 1.f;
    const float bias = clampf (v.get (JurP::Bias), -1.f, 1.f);
    const int tapeKind = juce::jlimit (0, 2, v.choice (JurP::Tape));
    const float hf = tapeKind == 0 ? 1.15f : (tapeKind == 1 ? 1.f : 0.72f);
    const float wfAmt = tapeKind == 0 ? 0.7f : (tapeKind == 1 ? 1.f : 1.8f);
    // VR11: more current into the head for the same reading; the echo level stays, the squash grows
    const float recT = dbToGain (v.get (JurP::RecLevel)) * juce::jmax (0.55f, 1.f - 0.45f * bias) * (tapeKind == 2 ? 1.2f : 1.f);
    const float asym = 0.07f * juce::jmax (0.f, -bias);
    const float biasLevel = 1.f - 0.12f * bias * bias;           // VR21 is set for the most output
    int headCount = 0;
    for (int k = 0; k < 3; ++k) headCount += (heads >> k) & 1;
    const float headNorm = 1.f / (float) juce::jmax (1, headCount);
    const float speedT = v.on (JurP::Sync) ? syncSpeed (mode, (float) tempoDivisionBeats (v.choice (JurP::Div)), info.bpm)
                                           : rateToSpeed (v.get (JurP::Rate));
    {
        const float bassDb = (v.get (JurP::Bass) - 5.f) * (13.f / 5.f), trebDb = (v.get (JurP::Treble) - 5.f) * (13.f / 5.f);
        if (std::abs (bassDb - toneBass) > 0.01f) { for (auto& c : ch) c.bass.setLowShelf (170.f, bassDb, fs); toneBass = bassDb; }
        if (std::abs (trebDb - toneTreble) > 0.01f) { for (auto& c : ch) c.treble.setHighShelf (3300.f, trebDb, fs); toneTreble = trebDb; }
    }
    const float aS = 1.f - std::exp (-1.f / (0.01f * fs)), aC = 1.f - std::exp (-1.f / (0.005f * fs));
    const float aCmd = 1.f - std::exp (-1.f / (0.06f * fs));
    const float aUp = 1.f - std::exp (-1.f / (0.15f * fs)), aDown = 1.f - std::exp (-1.f / (0.35f * fs));
    const float aWow = 1.f - std::exp (-1.f / (0.12f * fs));
    const float aVu = 1.f - std::exp (-1.f / (0.3f * fs));
    if (! primed)
    {
        sIn = inGain; sDry = dryT; sEcho = echoT; sRev = revT; sOut = outT; sFb = fbT; sRec = recT; sCancel = cancelT;
        speed = speedCmd = speedT;
        primed = true;
    }
    if (filterSpeed < 0.f || std::abs (filterHf - hf * (1.f - 0.25f * bias)) > 1e-4f) setTapeFilters (speed, hf, bias);
    const float hfNow = hf;

    for (int i = 0; i < n; ++i)
    {
        sIn += (inGain - sIn) * aS; sDry += (dryT - sDry) * aS; sEcho += (echoT - sEcho) * aS; sRev += (revT - sRev) * aS;
        sOut += (outT - sOut) * aS; sFb += (fbUse - sFb) * aS; sRec += (recT - sRec) * aS; sCancel += (cancelT - sCancel) * aC;

        // the motor: the servo follows the knob, the flywheel follows the servo (slower when braking)
        speedCmd += (speedT - speedCmd) * aCmd;
        speed += (speedCmd - speed) * (speedCmd > speed ? aUp : aDown);
        // wow and flutter: capstan, pinch roller, the loop going round, and the tape's own wandering tension
        capPh += 14.5f * speed / fs; capPh -= std::floor (capPh);
        rollPh += 3.7f * speed / fs; rollPh -= std::floor (rollPh);
        loopPh += speed / (float) (kLoopSeconds * sr); loopPh -= std::floor (loopPh);
        if (--wowCount <= 0) { wowTarget = rng.bi(); wowCount = (int) (fs * (0.08f + 0.14f * rng.uni())); }
        wowV += (wowTarget - wowV) * aWow; wow += (wowV - wow) * aWow;
        if ((i & 7) == 0)
        {
            // the mechanics move slowly: worked out every 8 samples, glided in between
            wfFrom = wfTo;
            wfTo = wfAmt * (0.00045f * std::sin (kTwoPi * capPh) + 0.0004f * std::sin (kTwoPi * rollPh)
                            + 0.0011f * wow + 0.0003f * std::sin (kTwoPi * loopPh));
        }
        const float w = wfFrom + (wfTo - wfFrom) * (float) ((i & 7) + 1) * 0.125f;
        X += (double) (speed * (1.f + w)) / sr;
        if ((i & 31) == 0 && std::abs (speed - filterSpeed) > 0.002f * filterSpeed) setTapeFilters (speed, hfNow, bias);

        // the playback heads: the selector's decks put the chosen heads in parallel on one line into the
        // pre-amp, so two heads give the average of the two (each echo 6 dB down), three a third each
        float hp[2] = { 0.f, 0.f };
        for (int k = 0; k < 3; ++k)
        {
            if (((heads >> k) & 1) == 0) continue;
            const double q = X - (double) kHead[k];
            int64_t m = rd[(size_t) k];
            while (m + 3 < wpos && tapePos[(size_t) ((m + 1) & mask)] <= q) ++m;
            rd[(size_t) k] = m;
            const double p0 = tapePos[(size_t) (m & mask)], p1 = tapePos[(size_t) ((m + 1) & mask)];
            const float f = (float) juce::jlimit (0.0, 1.0, (q - p0) / juce::jmax (1e-12, p1 - p0));
            const float amp = kHeadGain[k] * dropout (q, tapeKind);
            const size_t im1 = (size_t) ((m - 1) & mask), i0 = (size_t) (m & mask), i1 = (size_t) ((m + 1) & mask), i2 = (size_t) ((m + 2) & mask);
            for (int c = 0; c < 2; ++c)
            {
                const auto& t = tape[(size_t) c];
                hp[c] += amp * hermite (t[im1], t[i0], t[i1], t[i2], f);
            }
        }

        hp[0] *= headNorm; hp[1] *= headNorm;
        float* io[2] = { L + i, R + i };
        float inS[2], echo[2];
        float recPeak = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            // playback pre-amp: losses, de-emphasis, the bump, the head's low end; lots of headroom
            float y = C.pb1.process (hp[c]);
            y = C.lowCut.process (C.bump.process (C.deemph.process (y))) * biasLevel;
            y = 3.2f * fastTanh (y * (1.f / 3.2f));
            if (! std::isfinite (y)) { y = 0.f; C.pb1.reset(); C.deemph.reset(); C.bump.reset(); C.lowCut.reset(); }
            C.pb = y;
            echo[c] = C.treble.process (C.bass.process (y * sEcho));
            // the recording pre-amp: the input, and INTENSITY x the playback
            inS[c] = C.inHP.hp (*io[c]) * sIn;
            float r = (inS[c] + y * sFb) * sCancel;
            r = 4.f * fastTanh (r * 0.25f);
            recPeak = juce::jmax (recPeak, std::abs (r));
            // the recording amp: pre-emphasis into the oxide, then back to the level the playback expects
            float t = C.emph.process (r * kRecCal * sRec);
            t = tapeSat (t + asym * t * t) * (1.f / (kRecCal * sRec));
            tape[(size_t) c][(size_t) (wpos & mask)] = C.recLoss.lp (t);
        }
        tapePos[(size_t) (wpos & mask)] = X;
        ++wpos;

        // the springs hear the dry input only (the reverb drive amp clips when pushed). Modes 1 - 4 switch them
        // out: once they are quiet they rest (and start clean when they come back)
        float wl = 0.f, wr = 0.f;
        if (revT > 0.f || sRev > 1e-5f)
        {
            if (tankIdle) { tank.reset(); revHP.reset(); revLP.reset(); tankIdle = false; }
            float x = (inS[0] + inS[1]) * 0.5f;
            x = 0.6f * fastTanh (x * 1.6f);
            x = revLP.process (revHP.process (x));
            tank.process (x, wl, wr);
        }
        else tankIdle = true;
        const float rv[2] = { wl * sRev, wr * sRev };
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            float o = (inS[c] * sDry + echo[c] + rv[c]) * sOut;
            o = C.outHP.hp (o);
            *io[c] = 6.f * fastTanh (o * (1.f / 6.f));
        }
        vuEnv += (recPeak - vuEnv) * aVu;                    // average-responding, like the meter
        fbEnv = juce::jmax (fbEnv * 0.99995f, std::abs (ch[0].pb));
    }
    if ((uiHop += n) >= 512)
    {
        uiHop = 0;
        // 0 VU: a -18 dBFS rms sine at the recording pre-amp (its rectified average is 0.9 x its rms)
        uiVu.store (gainToDb (vuEnv / (0.9003f * 0.12589f)), std::memory_order_relaxed);
        uiSpeed.store (speed, std::memory_order_relaxed);
        uiTapePos.store ((float) std::fmod (X / kLoopSeconds, 1.0), std::memory_order_relaxed);
        for (int k = 0; k < 3; ++k) uiDelayMs[(size_t) k].store (1000.f * kHead[k] / juce::jmax (0.1f, speed), std::memory_order_relaxed);
        uiRunaway.store (fbT * kBumpGain >= 0.999f && fbEnv > 0.05f, std::memory_order_relaxed);
    }
}

// The RE-301: the same tape and motor, its own heads, the sound on sound loop, the chorus, the tone on everything
void JurandFX::process301 (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    const float fs = (float) sr;
    const int mode = juce::jlimit (0, 6, v.choice (JurP::Mode301));
    const int heads = headsOf301 (mode);
    const bool echoOn = v.on (JurP::EchoOn), sosOn = v.on (JurP::Sos), chorusOn = v.on (JurP::ChorusOn);
    const float inGain = volumeGain (v.get (JurP::InVol));
    const float echoLevel = clamp01 (v.get (JurP::EchoVol) / 10.f) * 1.41f;
    const float echoT = echoOn ? echoLevel : 0.f;
    const float sosT = sosOn ? echoLevel : 0.f;
    const float revT = clamp01 (v.get (JurP::RevVol) / 10.f) * kRevCal;
    const float choT = chorusOn ? 0.8f : 0.f;
    const float dryT = chorusOn ? 0.75f : 1.f;                  // Q11: the direct sound drops when the chorus is on
    const int outSw = v.choice (JurP::Output);
    const float outT = outSw == 0 ? dbToGain (-12.f) : (outSw == 2 ? dbToGain (8.f) : 1.f);
    const float fbT = intensityGain (v.get (JurP::Intensity), v.get (JurP::IntAdj));
    const float fbUse = fbTarget (fbT, L, R, n, v.on (JurP::RunOn));
    const float cancelT = v.on (JurP::Cancel) ? 0.f : 1.f;
    const float bias = clampf (v.get (JurP::Bias), -1.f, 1.f);
    const int tapeKind = juce::jlimit (0, 2, v.choice (JurP::Tape));
    const float hf = tapeKind == 0 ? 1.15f : (tapeKind == 1 ? 1.f : 0.72f);
    const float wfAmt = tapeKind == 0 ? 0.7f : (tapeKind == 1 ? 1.f : 1.8f);
    const float recT = dbToGain (v.get (JurP::RecLevel)) * juce::jmax (0.55f, 1.f - 0.45f * bias) * (tapeKind == 2 ? 1.2f : 1.f);
    const float asym = 0.07f * juce::jmax (0.f, -bias);
    const float biasLevel = 1.f - 0.12f * bias * bias;
    int headCount = 0;
    for (int k = 0; k < 3; ++k) headCount += (heads >> k) & 1;
    const float headNorm = 1.f / (float) juce::jmax (1, headCount);
    const float speedT = v.on (JurP::Sync) ? syncSpeed301 (mode, (float) tempoDivisionBeats (v.choice (JurP::Div)), info.bpm)
                                           : rateToSpeed301 (v.get (JurP::Rate));
    const float choInt = clamp01 (v.get (JurP::ChorusInt) / 10.f);
    const float choDelayT = 2.f + 10.f * choInt;               // ms (service notes: 2 - 12 ms)
    {
        // the tone works on everything here (the service notes measure it on the direct sound)
        const float bassDb = (v.get (JurP::Bass) - 5.f) * (12.f / 5.f), trebDb = (v.get (JurP::Treble) - 5.f) * (12.f / 5.f);
        if (std::abs (bassDb - tone301Bass) > 0.01f) { for (auto& f : toneLo) f.setLowShelf (300.f, bassDb, fs); tone301Bass = bassDb; }
        if (std::abs (trebDb - tone301Treble) > 0.01f) { for (auto& f : toneHi) f.setHighShelf (3500.f, trebDb, fs); tone301Treble = trebDb; }
    }
    const float aS = 1.f - std::exp (-1.f / (0.01f * fs)), aC = 1.f - std::exp (-1.f / (0.005f * fs));
    const float aCmd = 1.f - std::exp (-1.f / (0.06f * fs));
    const float aUp = 1.f - std::exp (-1.f / (0.15f * fs)), aDown = 1.f - std::exp (-1.f / (0.35f * fs));
    const float aWow = 1.f - std::exp (-1.f / (0.12f * fs));
    const float aVu = 1.f - std::exp (-1.f / (0.3f * fs));
    const float aCho = 1.f - std::exp (-1.f / (0.08f * fs));
    if (! primed)
    {
        sIn = inGain; sDry = dryT; sEcho = echoT; sRev = revT; sOut = outT; sFb = fbT; sRec = recT; sCancel = cancelT;
        sChorus = choT; sSos = sosT; sChoDelay = choDelayT;
        speed = speedCmd = speedT;
        primed = true;
    }
    if (filterSpeed < 0.f || std::abs (filterHf - hf * (1.f - 0.25f * bias)) > 1e-4f) setTapeFilters (speed, hf, bias);
    constexpr float kSosKeep = 0.85f;                           // what survives being recorded over (each pass)
    const int64_t sosSpan = (int64_t) (kSos301 * kSosCells);
    for (int i = 0; i < n; ++i)
    {
        sIn += (inGain - sIn) * aS; sDry += (dryT - sDry) * aS; sEcho += (echoT - sEcho) * aS; sRev += (revT - sRev) * aS;
        sOut += (outT - sOut) * aS; sFb += (fbUse - sFb) * aS; sRec += (recT - sRec) * aS; sCancel += (cancelT - sCancel) * aC;
        sChorus += (choT - sChorus) * aS; sSos += (sosT - sSos) * aS; sChoDelay += (choDelayT - sChoDelay) * aCho;

        // the chorus LFOs (a slow triangle and a quick shimmer); they also go to the motor
        choPh1 += 0.55f / fs; choPh1 -= std::floor (choPh1);
        choPh2 += 6.f / fs; choPh2 -= std::floor (choPh2);
        const float lfo1 = 4.f * std::abs (choPh1 - 0.5f) - 1.f;
        const float lfo2 = std::sin (kTwoPi * choPh2);
        motorPh += 0.6f / fs; motorPh -= std::floor (motorPh);

        speedCmd += (speedT - speedCmd) * aCmd;
        speed += (speedCmd - speed) * (speedCmd > speed ? aUp : aDown);
        capPh += 14.5f * speed / fs; capPh -= std::floor (capPh);
        rollPh += 3.7f * speed / fs; rollPh -= std::floor (rollPh);
        loopPh += speed / (float) (kLoopSeconds * sr); loopPh -= std::floor (loopPh);
        if (--wowCount <= 0) { wowTarget = rng.bi(); wowCount = (int) (fs * (0.08f + 0.14f * rng.uni())); }
        wowV += (wowTarget - wowV) * aWow; wow += (wowV - wow) * aWow;
        if ((i & 7) == 0)
        {
            wfFrom = wfTo;
            wfTo = wfAmt * (0.00045f * std::sin (kTwoPi * capPh) + 0.0004f * std::sin (kTwoPi * rollPh) + 0.0011f * wow + 0.0003f * std::sin (kTwoPi * loopPh))
                 + 0.0009f * std::sin (kTwoPi * motorPh)                                   // the motor's own sway
                 + (sChorus / 0.8f) * (0.003f * lfo1 + 0.0005f * lfo2);                    // the chorus LFOs on the motor
        }
        const float w = wfFrom + (wfTo - wfFrom) * (float) ((i & 7) + 1) * 0.125f;
        X += (double) (speed * (1.f + w)) / sr;
        if ((i & 31) == 0 && std::abs (speed - filterSpeed) > 0.002f * filterSpeed) setTapeFilters (speed, hf, bias);

        // the echo heads
        float hp[2] = { 0.f, 0.f };
        for (int k = 0; k < 3; ++k)
        {
            if (((heads >> k) & 1) == 0) continue;
            const double q = X - (double) kHead301[k];
            int64_t m = rd[(size_t) k];
            while (m + 3 < wpos && tapePos[(size_t) ((m + 1) & mask)] <= q) ++m;
            rd[(size_t) k] = m;
            const double p0 = tapePos[(size_t) (m & mask)], p1 = tapePos[(size_t) ((m + 1) & mask)];
            const float f = (float) juce::jlimit (0.0, 1.0, (q - p0) / juce::jmax (1e-12, p1 - p0));
            const float amp = kHeadGain[k] * dropout (q, tapeKind);
            const size_t im1 = (size_t) ((m - 1) & mask), i0 = (size_t) (m & mask), i1 = (size_t) ((m + 1) & mask), i2 = (size_t) ((m + 2) & mask);
            for (int c = 0; c < 2; ++c)
            {
                const auto& t = tape[(size_t) c];
                hp[c] += amp * hermite (t[im1], t[i0], t[i1], t[i2], f);
            }
        }
        hp[0] *= headNorm; hp[1] *= headNorm;
        // the sound on sound head: a whole loop behind the record head
        float sosOut[2] = { 0.f, 0.f };
        {
            const double rc = (X - (double) kSos301) * (double) kSosCells;
            const double fl = std::floor (rc);
            const int64_t ci = (int64_t) fl;
            const float f = (float) (rc - fl);
            const float sp = juce::jmin (0.45f * fs, 6500.f * speed);
            if (std::abs (sp - sosCut) > 0.02f * sosCut) { for (auto& b : sosPb) b.setLP (sp, 0.62f, fs); sosCut = sp; }
            const float amp = dropout (X - (double) kSos301, tapeKind);
            for (int c = 0; c < 2; ++c)
            {
                const auto& t = sosTape[(size_t) c];
                const float y = hermite (t[(size_t) ((ci - 1) & sosMask)], t[(size_t) (ci & sosMask)], t[(size_t) ((ci + 1) & sosMask)],
                                         t[(size_t) ((ci + 2) & sosMask)], f) * amp;
                sosOut[c] = sosPb[c].process (y) * sSos;
            }
        }

        float* io[2] = { L + i, R + i };
        float inS[2], echo[2], recVal[2];
        float recPeak = 0.f;
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            float y = C.pb1.process (hp[c]);
            y = C.lowCut.process (C.bump.process (C.deemph.process (y))) * biasLevel;
            y = 3.2f * fastTanh (y * (1.f / 3.2f));
            if (! std::isfinite (y)) { y = 0.f; C.pb1.reset(); C.deemph.reset(); C.bump.reset(); C.lowCut.reset(); }
            C.pb = y;
            echo[c] = y * sEcho;
            inS[c] = C.inHP.hp (*io[c]) * sIn;
            float r = (inS[c] + y * sFb) * sCancel;
            r = 4.f * fastTanh (r * 0.25f);
            recPeak = juce::jmax (recPeak, std::abs (r));
            float t = C.emph.process (r * kRecCal * sRec);
            t = tapeSat (t + asym * t * t) * (1.f / (kRecCal * sRec));
            recVal[c] = C.recLoss.lp (t);
            tape[(size_t) c][(size_t) (wpos & mask)] = recVal[c];
        }
        tapePos[(size_t) (wpos & mask)] = X;
        ++wpos;
        // the same recording onto the sound on sound loop: erased first, unless sound on sound is on
        {
            const double cNow = X * (double) kSosCells;
            const int64_t last = (int64_t) std::floor (cNow);
            if (last - sosW > 64 || last < sosW) sosW = last - 1;               // a jump (a reset): start here
            const double span = juce::jmax (1e-9, cNow - sosPrevC);
            for (int64_t cc = sosW + 1; cc <= last; ++cc)
            {
                const float fr = (float) juce::jlimit (0.0, 1.0, ((double) cc - sosPrevC) / span);
                for (int c = 0; c < 2; ++c)
                {
                    const float val = sosPrev[c] + (recVal[c] - sosPrev[c]) * fr;
                    float& cell = sosTape[(size_t) c][(size_t) (cc & sosMask)];
                    cell = sosOn ? tapeSat (cell * kSosKeep + val) : val;
                }
            }
            sosW = juce::jmax (sosW, last);
            sosPrevC = cNow; sosPrev[0] = recVal[0]; sosPrev[1] = recVal[1];
            juce::ignoreUnused (sosSpan);
        }

        // the chorus: a bucket brigade line on the direct sound, the two sides swept against each other
        float cho[2] = { 0.f, 0.f };
        if (sChorus > 1e-5f || chorusOn)
        {
            const float d0 = sChoDelay * 0.001f * fs, depth = (0.22f * sChoDelay + 0.2f) * 0.001f * fs;
            for (int c = 0; c < 2; ++c)
            {
                float u = choPre[c][1].process (choPre[c][0].process (inS[c] * sCancel));
                u = 0.9f * fastTanh (u * (1.f / 0.9f));                          // the AGC keeps the chip below clipping
                choBuf[(size_t) c][(size_t) choW] = u;
                const float d = juce::jmax (2.f, d0 + (c == 0 ? 1.f : -1.f) * depth * lfo1 + 0.00005f * fs * lfo2);
                const float rp = (float) choW - d;
                const float flr = std::floor (rp);
                const int i0 = (int) flr;
                const float t = rp - flr;
                const auto& b = choBuf[(size_t) c];
                const float y = hermite (b[(size_t) ((i0 - 1) & choMask)], b[(size_t) (i0 & choMask)], b[(size_t) ((i0 + 1) & choMask)],
                                         b[(size_t) ((i0 + 2) & choMask)], t);
                cho[c] = choPost[c][1].process (choPost[c][0].process (y)) * sChorus;
            }
            choW = (choW + 1) & choMask;
        }

        // the springs: the direct sound and some of the echo
        float wl = 0.f, wr = 0.f;
        if (revT > 0.f || sRev > 1e-5f)
        {
            if (tankIdle) { tank.reset(); revHP.reset(); revLP.reset(); tankIdle = false; }
            float x = ((inS[0] + inS[1]) * sCancel + 0.4f * (echo[0] + echo[1])) * 0.5f;
            x = 0.6f * fastTanh (x * 1.6f);
            x = revLP.process (revHP.process (x));
            tank.process (x, wl, wr);
        }
        else tankIdle = true;
        const float rv[2] = { wl * sRev, wr * sRev };
        for (int c = 0; c < 2; ++c)
        {
            auto& C = ch[(size_t) c];
            float o = inS[c] * sDry + echo[c] + sosOut[c] + cho[c] + rv[c];
            o = toneHi[c].process (toneLo[c].process (o)) * sOut;
            o = C.outHP.hp (o);
            *io[c] = 6.f * fastTanh (o * (1.f / 6.f));
        }
        vuEnv += (recPeak - vuEnv) * aVu;
        fbEnv = juce::jmax (fbEnv * 0.99995f, std::abs (ch[0].pb));
    }
    if ((uiHop += n) >= 512)
    {
        uiHop = 0;
        uiVu.store (gainToDb (vuEnv / (0.9003f * 0.12589f)), std::memory_order_relaxed);
        uiSpeed.store (speed, std::memory_order_relaxed);
        uiTapePos.store ((float) std::fmod (X / kLoopSeconds, 1.0), std::memory_order_relaxed);
        for (int k = 0; k < 3; ++k) uiDelayMs[(size_t) k].store (1000.f * kHead301[k] / juce::jmax (0.1f, speed), std::memory_order_relaxed);
        uiSosMs.store (1000.f * kSos301 / juce::jmax (0.1f, speed), std::memory_order_relaxed);
        uiChorusMs.store (sChoDelay, std::memory_order_relaxed);
        uiRunaway.store (fbT * kBumpGain >= 0.999f && fbEnv > 0.05f, std::memory_order_relaxed);
    }
}

//==============================================================================
// GOŃ ROZKOSZ RZYMSKICH ŁAŹNI
namespace
{
constexpr float kCti = 0.55f;          // charge left behind at every transfer: -6 dB at a quarter of the clock
constexpr float kBbdClip = 0.9f;       // the chips' input swing
constexpr float kLpfQ = 1.4f;          // "slightly resonant"
} // namespace

float GonFX::intervalRatio (int p) noexcept
{
    // -2 oct, -oct -5th, -1 oct, -5th, -4th, off, +4th, +5th, +1 oct, +oct +5th, +2 oct: pure intervals of the clock
    static const float r[11] = { 0.25f, 1.f / 3.f, 0.5f, 2.f / 3.f, 0.75f, 1.f, 4.f / 3.f, 1.5f, 2.f, 3.f, 4.f };
    return r[juce::jlimit (0, 10, p)];
}

GonFX::Steps GonFX::sequence (float P, int i1, int i2, int t1, int t2, int t3) noexcept
{
    Steps s;
    const bool on1 = i1 != 5, on2 = i2 != 5;
    if (! on1 && ! on2)
    {
        // a classic analog delay: the left toggle divides the tap
        s.count = 1; s.delay[0] = P * noteFraction (t1); s.length[0] = s.delay[0]; s.which[0] = 0;
        return s;
    }
    // the base step plays the tapped delay; the intervals stack (INT 2 counts from INT 1)
    s.count = 1; s.delay[0] = P; s.length[0] = P * noteFraction (t1); s.which[0] = 0;
    float d = P;
    if (on1) { d /= intervalRatio (i1); s.delay[(size_t) s.count] = d; s.length[(size_t) s.count] = P * noteFraction (t2); s.which[(size_t) s.count] = 1; ++s.count; }
    if (on2) { d /= intervalRatio (i2); s.delay[(size_t) s.count] = d; s.length[(size_t) s.count] = P * noteFraction (t3); s.which[(size_t) s.count] = 2; ++s.count; }
    return s;
}

GonFX::GonFX()
{
    static std::atomic<uint32_t> pedals { 0 };
    rng.setSeed (hash32 (0x7e57a11u + 131u * pedals.fetch_add (1)) | 1u);
}

bool GonFX::trails (const FXParams& v) const noexcept
{
    return (((uint32_t) std::lround (v.get (GonP::Dips))) & GonDip::Trails) != 0;
}

void GonFX::prepare (double s, int)
{
    sr = s;
    const float fs = (float) s;
    for (auto& ln : line)
    {
        ln.fifo.assign ((size_t) kBuckets, 0.f);
        // 4th order around the chips: anti-aliasing in, reconstruction out (fixed: at slow clocks they let aliases through)
        ln.aa1.setLP (juce::jmin (7500.f, 0.45f * fs), 0.54f, fs); ln.aa2.setLP (juce::jmin (7500.f, 0.45f * fs), 1.31f, fs);
        ln.rc1.setLP (juce::jmin (9500.f, 0.45f * fs), 0.54f, fs); ln.rc2.setLP (juce::jmin (9500.f, 0.45f * fs), 1.31f, fs);
        ln.inHP.setLP (20.f, fs); ln.outHP.setLP (20.f, fs);
    }
    reset();
}

void GonFX::reset()
{
    for (auto& ln : line)
    {
        std::fill (ln.fifo.begin(), ln.fifo.end(), 0.f);
        ln.pos = 0; ln.held = ln.cti = ln.uPrev = ln.wetPrev = 0.f; ln.s1 = ln.s2 = 0.f;
        for (auto* b : { &ln.aa1, &ln.aa2, &ln.rc1, &ln.rc2 }) b->reset();
        ln.inHP.z = ln.outHP.z = 0.f;
    }
    tick = 0.0; incPrev = 0.f;
    stepIdx = 0; stepTime = 0.0;
    ramp = 0.f; rampDir = 1;
    lfoPh = 0.f; lfoGlitch = lfoGlitchT = lfoHeld = lfoSm = 0.f; glitchCount = 0;
    primed = false; traceHop = 0;
}

void GonFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept
{
    const float fs = (float) sr;
    const auto& defs = fxTypeParams (FXGon);
    const uint32_t dips = (uint32_t) juce::jlimit (0, (int) GonDip::All, (int) std::lround (v.get (GonP::Dips)));
    const bool modMode = (dips & GonDip::Modulation) != 0, stepMode = (dips & GonDip::Step) != 0, slow = (dips & GonDip::Slowdown) != 0;
    const bool bounce = (dips & GonDip::Bounce) != 0, top = (dips & GonDip::SweepTop) != 0, ramping = (dips & GonDip::RampTargets) != 0;
    // changing what ramps starts the ramp again (on the pedal: whenever it is switched on)
    constexpr uint32_t rampBits = GonDip::RampTargets | GonDip::Bounce | GonDip::SweepTop;
    if ((dips & rampBits) != (lastDips & rampBits)) { ramp = 0.f; rampDir = 1; }
    lastDips = dips;
    const float rampTime = juce::jmax (0.05f, v.get (GonP::Ramp));
    const float mix = clamp01 (v.get (GonP::Mix));
    const bool hold = v.on (GonP::Hold);
    bool advance = false;
    {
        const bool st = v.on (GonP::Step);
        if (stepMode && st && ! stepPrev) advance = true;
        stepPrev = st;
    }
    const bool sync = v.on (GonP::Sync);
    const float P = sync ? 60.f / juce::jmax (20.f, info.bpm) : juce::jmax (0.001f, v.get (GonP::Time) * 0.001f);
    const int t1 = v.choice (GonP::Tog1), t2 = v.choice (GonP::Tog2), t3 = v.choice (GonP::Tog3);
    const int wave = juce::jlimit (0, 8, v.choice (GonP::ModWave));
    const int shape = wave / 3, rnd = wave % 3;
    // MIX: dry at full up to noon, the echoes at full from noon, a little boost all the way up. Bypassed with
    // trails: the dry sound passes, nothing new reaches the chips
    const float dryT = v.slotOn ? (mix <= 0.5f ? 1.f : 2.f * (1.f - mix)) : 1.f;
    const float wetT = mix <= 0.5f ? 2.f * mix : 1.f + 0.26f * (2.f * mix - 1.f);
    const float inT = v.slotOn ? 1.f : 0.f;
    const float aS = 1.f - std::exp (-1.f / (0.005f * fs));
    // a knob as the ramp moves it: between its position and the top (sweep T) or the bottom (sweep B)
    auto knob = [&] (int k, uint32_t enable, uint32_t rise) {
        const float kn = v.view->norm (v.base + k);
        if ((dips & enable) == 0) return kn;
        const float lo = top ? kn : 0.f, hi = top ? 1.f : kn;
        return (dips & rise) != 0 ? lo + (hi - lo) * ramp : hi - (hi - lo) * ramp;
    };
    if (! primed) { sDry = dryT; sWet = wetT; sIn = inT; primed = true; }

    constexpr int kSub = 32;
    for (int i0 = 0; i0 < n; i0 += kSub)
    {
        const int m = juce::jmin (kSub, n - i0);
        const float dt = (float) m / fs;
        if (ramping)
        {
            if (bounce)
            {
                ramp += (float) rampDir * dt / rampTime;
                if (ramp >= 1.f) { ramp = 2.f - ramp; rampDir = -1; }
                if (ramp <= 0.f) { ramp = -ramp; rampDir = 1; }
                ramp = clamp01 (ramp);
            }
            else ramp = juce::jmin (1.f, ramp + dt / rampTime);
        }
        const float cutoff = defs[GonP::Lpf].fromNorm (knob (GonP::Lpf, GonDip::Lpf, GonDip::RiseLpf));
        const float regen = defs[GonP::Regen].fromNorm (knob (GonP::Regen, GonDip::Regen, GonDip::RiseRegen));
        const float glide = defs[GonP::Glide].fromNorm (knob (GonP::Glide, GonDip::Glide, GonDip::RiseGlide));
        float target;
        if (! modMode)
        {
            const int i1 = (int) defs[GonP::Int1].fromNorm (knob (GonP::Int1, GonDip::Int1, GonDip::RiseInt1));
            const int i2 = (int) defs[GonP::Int2].fromNorm (knob (GonP::Int2, GonDip::Int2, GonDip::RiseInt2));
            const auto seq = sequence (P, i1, i2, t1, t2, t3);
            if (stepIdx >= seq.count) { stepIdx = 0; stepTime = 0.0; }
            if (seq.count > 1)
            {
                if (stepMode) { if (advance) { stepIdx = (stepIdx + 1) % seq.count; advance = false; } }
                else if (sync && info.playing)
                {
                    // locked to the song: one tap = one beat (slowdown: two)
                    const double mult = slow ? 2.0 : 1.0;
                    double cycle = 0.0;
                    for (int k = 0; k < seq.count; ++k) cycle += (double) (seq.length[(size_t) k] / P) * mult;
                    const double beat = info.ppq + (double) (i0 + m) / sr * (double) info.bpm / 60.0;
                    double pos = std::fmod (beat, cycle);
                    if (pos < 0.0) pos += cycle;
                    int k = 0;
                    while (k < seq.count - 1 && pos >= (double) (seq.length[(size_t) k] / P) * mult) { pos -= (double) (seq.length[(size_t) k] / P) * mult; ++k; }
                    stepIdx = k; stepTime = pos * P / mult;
                }
                else
                {
                    stepTime += (double) dt * (slow ? 0.5 : 1.0);
                    for (int guard = 0; guard < 8 && stepTime >= (double) seq.length[(size_t) stepIdx]; ++guard)
                    {
                        stepTime -= (double) seq.length[(size_t) stepIdx];
                        stepIdx = (stepIdx + 1) % seq.count;
                    }
                }
            }
            else { stepIdx = 0; stepTime = 0.0; }
            target = seq.delay[(size_t) stepIdx];
            uiSteps.store (seq.count, std::memory_order_relaxed);
            uiStep.store (stepIdx, std::memory_order_relaxed);
            uiWhich.store (seq.which[(size_t) stepIdx], std::memory_order_relaxed);
        }
        else
        {
            target = P * noteFraction (t1);
            uiSteps.store (1, std::memory_order_relaxed); uiStep.store (0, std::memory_order_relaxed); uiWhich.store (0, std::memory_order_relaxed);
        }
        target = clampf (target, kMinDelay, kMaxDelay);
        // GLIDE: the clock slides (in pitch) towards the step's delay
        const float lt = std::log (target);
        if (glide < 0.002f) logDelay = lt;
        else logDelay += (lt - logDelay) * (1.f - std::exp (-dt / glide));
        float ld = logDelay;
        if (modMode)
        {
            const float hz = defs[GonP::ModSpeed].fromNorm (knob (GonP::ModSpeed, GonDip::Int1, GonDip::RiseInt1));
            const float depth = defs[GonP::ModDepth].fromNorm (knob (GonP::ModDepth, GonDip::Int2, GonDip::RiseInt2));
            lfoPh += hz * dt;
            const bool wrapped = lfoPh >= 1.f;
            lfoPh -= std::floor (lfoPh);
            const float ph = lfoPh;
            float y = shape == 0 ? (ph < 0.5f ? 4.f * ph - 1.f : 3.f - 4.f * ph)
                    : (shape == 1 ? std::sin (kTwoPi * ph) : (ph < 0.5f ? 1.f : -1.f));
            // the second half of every cycle: twitchy glitches (fluttering tape) or abrupt scrambled jumps
            if (ph >= 0.5f && rnd == 1)
            {
                if (--glitchCount <= 0) { lfoGlitchT = rng.bi(); glitchCount = juce::jmax (1, (int) (fs / juce::jmax (20.f, 12.f * hz) / (float) kSub)); }
                lfoGlitch += (lfoGlitchT - lfoGlitch) * 0.5f;
                y = clampf (y + 0.6f * lfoGlitch, -1.f, 1.f);
            }
            else if (ph >= 0.5f && rnd == 2)
            {
                if (--glitchCount <= 0) { lfoHeld = rng.bi(); glitchCount = juce::jmax (1, (int) (fs / juce::jmax (4.f, 4.f * hz) / (float) kSub)); }
                y = lfoHeld;
            }
            else if (wrapped) glitchCount = 0;
            lfoSm += (y - lfoSm) * (1.f - std::exp (-dt / 0.002f));
            ld -= 7.f * depth * depth * lfoSm * (0.6931472f / 12.f);      // up to +-7 semitones; up = shorter
        }
        const float inc = (float) kBuckets / std::exp (ld) / fs;       // clock ticks per sample
        if (incPrev <= 0.f) incPrev = inc;
        const float regenT = (hold ? 1.2f : 1.18f * regen);              // 1 at about 85 % (forever), runaway past it

        for (int j = 0; j < m; ++j)
        {
            const int i = i0 + j;
            const float incNow = incPrev + (inc - incPrev) * (float) (j + 1) / (float) m;
            sDry += (dryT - sDry) * aS; sWet += (wetT - sWet) * aS; sIn += (inT - sIn) * aS;
            sRegen += (regenT - sRegen) * aS; sCut += (cutoff - sCut) * aS;
            if ((j & 7) == 0)
            {
                g = std::tan (kPi * clampf (sCut, 20.f, 0.45f * fs) / fs);
                svfK = 1.f / kLpfQ;
                a1 = 1.f / (1.f + g * (g + svfK)); a2 = g * a1; a3 = g * a2;
            }
            // the clock ticks inside this sample
            const double t0 = tick;
            tick += (double) incNow;
            const int64_t k0 = (int64_t) std::floor (t0), k1 = (int64_t) std::floor (tick);
            const int nt = (int) juce::jmin ((int64_t) 48, k1 - k0);
            float tau[48];
            for (int q = 0; q < nt; ++q) tau[q] = (float) (((double) (k0 + 1 + q) - t0) / (double) incNow);
            if (tick > 1.0e9) tick -= std::floor (tick);
            for (int c = 0; c < 2; ++c)
            {
                auto& ln = line[(size_t) c];
                float* io = c == 0 ? L + i : R + i;
                const float x = ln.inHP.hp (*io);
                float u = x * sIn + ln.wetPrev * sRegen;
                u = kBbdClip * fastTanh (u * (1.f / kBbdClip));
                u = ln.aa2.process (ln.aa1.process (u));
                // sample at every tick, shift the buckets, hold the output between ticks (averaged over the sample)
                float acc = 0.f, tPrev = 0.f, h = ln.held;
                for (int q = 0; q < nt; ++q)
                {
                    acc += h * (tau[q] - tPrev);
                    const float in = ln.uPrev + (u - ln.uPrev) * tau[q];
                    const float out = ln.fifo[(size_t) ln.pos];
                    ln.fifo[(size_t) ln.pos] = in;
                    ln.pos = (ln.pos + 1) & (kBuckets - 1);
                    ln.cti += (out - ln.cti) * kCti;
                    h = ln.cti;
                    tPrev = tau[q];
                }
                acc += h * (1.f - tPrev);
                ln.held = h; ln.uPrev = u;
                float y = ln.rc2.process (ln.rc1.process (acc));
                // LPF: resonant, in the loop
                const float v3 = y - ln.s2;
                const float v1 = a1 * ln.s1 + a2 * v3;
                const float v2 = ln.s2 + a2 * ln.s1 + a3 * v3;
                ln.s1 = 2.f * v1 - ln.s1; ln.s2 = 2.f * v2 - ln.s2;
                y = v2;
                if (! std::isfinite (y)) { y = 0.f; ln.s1 = ln.s2 = 0.f; ln.cti = ln.held = 0.f; ln.rc1.reset(); ln.rc2.reset(); }
                ln.wetPrev = y;
                *io = x * sDry + ln.outHP.hp (y) * sWet;
            }
        }
        incPrev = inc;
        if ((traceHop += m) >= (int) (fs / 60.f))
        {
            traceHop = 0;
            const float dNow = std::exp (ld);
            const int w = traceWrite.load (std::memory_order_relaxed);
            traceDelay[(size_t) w].store (dNow * 1000.f, std::memory_order_relaxed);
            traceWrite.store ((w + 1) % kTrace, std::memory_order_release);
            uiDelayMs.store (dNow * 1000.f, std::memory_order_relaxed);
            uiClockHz.store ((float) kBuckets / dNow, std::memory_order_relaxed);
            uiRamp.store (ramp, std::memory_order_relaxed);
            uiLevel.store (std::abs (line[0].wetPrev), std::memory_order_relaxed);
        }
    }
}
} // namespace chimera
