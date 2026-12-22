#include "Voice.h"
#include "Params.h"
#include "Rain.h"
#include "Simd.h"
#include "Wavetable.h"
#include "sst/filters.h"

namespace mz
{
using namespace simd;
namespace sf = sst::filters;

namespace
{
const ParamInfo* defs() noexcept { static const ParamInfo* d = synthParams().data(); return d; }
inline float real (int p, float n) noexcept { const auto& d = defs()[p]; return d.min + clamp01 (n) * (d.max - d.min); }
// the nearest note of the scale to a pitch (semitones)
inline int toScale (float semi, int root, uint16_t mask) noexcept
{
    const int t = (int) std::lround (semi);
    if (mask == 0) return t;
    int best = t; float bd = 1e9f;
    for (int d = -12; d <= 12; ++d)
    {
        const int n = t + d;
        const int pc = ((n - root) % 12 + 12) % 12;
        if (((mask >> pc) & 1) && std::abs ((float) n - semi) < bd) { bd = std::abs ((float) n - semi); best = n; }
    }
    return best;
}
// a node's drift: smooth random, the same wherever it is asked (time, node, note)
inline float driftAt (double t, uint32_t seed, int node, float smooth) noexcept
{
    const double fl = std::floor (t);
    const float fr = (float) (t - fl);
    const auto k = (uint32_t) (int64_t) fl;
    auto h = [&] (uint32_t kk) { return (float) hash32 (seed ^ hash32 (kk * 0x9E3779B9u + (uint32_t) node * 0x85EBCA6Bu)) * (2.f / 4294967296.f) - 1.f; };
    const float a = h (k);
    if (smooth < 0.001f) return a;
    if (fr < 1.f - smooth) return a;
    float x = (fr - (1.f - smooth)) / smooth;
    x = x * x * (3.f - 2.f * x);
    return a + (h (k + 1) - a) * x;
}
// formant filter: the vowels' first three formants (Hz), a e i o u
constexpr float kVowel[5][3] = { { 730.f, 1090.f, 2440.f }, { 530.f, 1840.f, 2480.f }, { 270.f, 2290.f, 3010.f },
                                 { 570.f, 840.f, 2410.f }, { 300.f, 870.f, 2240.f } };
constexpr float kFormantGain[3] = { 1.f, 0.62f, 0.3f };
}

void Voice::forEffects (float* g) const noexcept
{
    g[Src::Vel] = vel; g[Src::Lift] = lift;
    g[Src::Key] = clampf (((float) note - 60.f) / 48.f, -1.f, 1.f);
    g[Src::Press] = pressure; g[Src::Slide] = slideV; g[Src::Bend] = clampf (bendNorm, -1.f, 1.f);
    g[Src::NoteRnd] = noteRnd; g[Src::Pulse] = pulseNow;
    const int N = juce::jlimit (0, kMaxNodes, nodesNow);
    const float scX = shapeNow.halfX(), scY = shapeNow.halfY();
    float w = 0.f, x = 0.f, y = 0.f;
    for (int i = 0; i < N; ++i)
    {
        const auto& nd = sw.n[(size_t) i];
        w += nd.w; x += clampf (nd.sx / scX, -1.f, 1.f); y += clampf (nd.sy / scY, -1.f, 1.f);
    }
    const float inv = 1.f / (float) std::max (1, N);
    g[Src::Field] = w * inv; g[Src::NodeX] = x * inv; g[Src::NodeY] = y * inv;
    g[Src::Drift] = driftV[0]; g[Src::NodeSeq] = nseqV[0];
}

float Voice::hitActivity() const noexcept
{
    const int N = juce::jlimit (0, kMaxNodes, nodesNow);
    float s = 0.f;
    for (int i = 0; i < N; ++i) s += hit[(size_t) i];
    return std::min (1.f, s / std::sqrt ((float) std::max (1, N)));
}

float Env::step (float dt, float a, float d, float s, float r) noexcept
{
    switch (stage)
    {
        case 1:
            v += dt / std::max (0.0005f, a);
            if (v >= 1.f) { v = 1.f; stage = 2; }
            break;
        case 2:
        {
            const float k = 1.f - std::exp (-dt * 4.6f / std::max (0.001f, d));
            v += (s - v) * k;
            break;
        }
        case 3:
        {
            const float k = 1.f - std::exp (-dt * 4.6f / std::max (0.001f, r));
            v += (-0.01f - v) * k;
            if (v <= 0.f) { v = 0.f; stage = 0; }
            break;
        }
        default: v = 0.f; break;
    }
    return v;
}

struct Voice::Lanes
{
    alignas (16) float phase[kMaxLanes], inc[kMaxLanes], mph[kMaxLanes], minc[kMaxLanes];
    alignas (16) float pm[kMaxLanes], dpm[kMaxLanes], net[kMaxLanes], dnet[kMaxLanes];
    alignas (16) float fg[kMaxLanes], dfg[kMaxLanes], fmix[kMaxLanes], dfmix[kMaxLanes];
    alignas (16) float gl[kMaxLanes], dgl[kMaxLanes], gr[kMaxLanes], dgr[kMaxLanes];
    alignas (16) float x1[kMaxLanes], wf[kMaxLanes];
    alignas (16) float nz[kMaxLanes], dnz[kMaxLanes];
    alignas (16) float ex[kMaxLanes], dex[kMaxLanes];          // trigger: each hit's envelope, before the filter
    alignas (16) float outA[kMaxLanes], outB[kMaxLanes];
    alignas (16) float fl[kMaxLanes], fr[kMaxLanes], dfl[kMaxLanes], dfr[kMaxLanes];     // sala: each node's far side
    alignas (16) float pg[4][kMaxLanes], dpg[4][kMaxLanes];    // sends by place: each node into send A, B (left, right)
    // the formant filter: three band passes (TPT state variable) a lane, their settings moving across the block
    alignas (16) float fz1[3][kMaxLanes], fz2[3][kMaxLanes];
    alignas (16) float fa1[3][kMaxLanes], fa2[3][kMaxLanes], fa3[3][kMaxLanes], fgn[3][kMaxLanes];
    alignas (16) float dfa1[3][kMaxLanes], dfa2[3][kMaxLanes], dfa3[3][kMaxLanes], dfgn[3][kMaxLanes];
    alignas (16) uint32_t rng[kMaxLanes];
    // the recording: its samples for this block (a row of lanes a sample), how loud it and the wave are in each lane,
    // the fm on it (cycles), and what the nodes last put out (its network fm hears them one block late)
    alignas (16) float smp[kCtl * 2 * kMaxLanes], bend[kCtl * 2 * kMaxLanes], hist[kCtl * 2 * kMaxLanes];
    alignas (16) float sm[kMaxLanes], dsm[kMaxLanes], sy[kMaxLanes], dsy[kMaxLanes];
    float smpSemi[kMaxLanes], smpX[kMaxLanes], smpSpot[kMaxLanes];
    alignas (16) float tsz[kMaxLanes];                          // samples per cycle of each lane's table level
    alignas (16) int32_t tmax[kMaxLanes];
    alignas (16) float vL[kCtl * 2], vR[kCtl * 2], vFL[kCtl * 2], vFR[kCtl * 2];
    alignas (16) float vP[4][kCtl * 2];
    const float* ta[kMaxLanes];
    const float* tb[kMaxLanes];
    int nb[kMaxLanes];
    float pitchOff[kMaxLanes], level[kMaxLanes];
    sf::QuadFilterUnitState fs[kMaxLanes / 4];
    sf::FilterCoefficientMaker<> cm[kMaxLanes];
    sf::FilterUnitQFPtr fn = nullptr;
    // the comb filter's delay lines, one a lane (made once: they are big)
    static constexpr int kCombLen = sf::utilities::MAX_FB_COMB + sf::utilities::SincTable::FIRipol_N;
    std::vector<float> comb;
    void resetFilters (float sr, int blockLen, bool combOn) noexcept
    {
        for (int g = 0; g < kMaxLanes / 4; ++g)
        {
            auto& s = fs[g];
            std::memset (&s, 0, sizeof (s));
            for (int i = 0; i < 4; ++i)
            {
                s.DB[i] = comb.empty() ? nullptr : comb.data() + (size_t) (g * 4 + i) * (size_t) kCombLen;
                s.active[i] = (int) 0xffffffff; s.WP[i] = 0;
            }
            s.sampleRate = sr; s.sampleRateInv = 1.f / sr;
        }
        if (combOn && ! comb.empty()) std::fill (comb.begin(), comb.end(), 0.f);
        for (auto& c : cm) { c.Reset(); c.setSampleRateAndBlockSize (sr, blockLen); }
        for (int f = 0; f < 3; ++f)
            for (int i = 0; i < kMaxLanes; ++i) { fz1[f][i] = fz2[f][i] = 0.f; fa1[f][i] = 1.f; fa2[f][i] = fa3[f][i] = fgn[f][i] = 0.f;
                                                  dfa1[f][i] = dfa2[f][i] = dfa3[f][i] = dfgn[f][i] = 0.f; }
    }
};

Voice::Voice() : L (std::make_unique<Lanes>()) {}
Voice::~Voice() = default;

void Voice::prepare (float srInt)
{
    // the filters' pitch table fills itself on first use, unguarded: fill it here, before voices run on several cores
    (void) sf::detail::BasicTuningProvider::twoToThe (0.f);
    if (L->comb.empty()) L->comb.assign ((size_t) kMaxLanes * (size_t) Lanes::kCombLen, 0.f);
    L->resetFilters (srInt, kCtl, false);
    for (int i = 0; i < kMaxLanes; ++i) { L->rng[i] = 0x9E3779B9u * (uint32_t) (i + 1) + 12345u; L->sm[i] = L->dsm[i] = L->dsy[i] = 0.f; L->sy[i] = 1.f; }
    std::memset (L->smp, 0, sizeof (L->smp)); std::memset (L->bend, 0, sizeof (L->bend)); std::memset (L->hist, 0, sizeof (L->hist));
    blending = false; histAt = 0;
    lastFType = lastFSub = -1;
    active = false;
}

void Voice::start (const Start& s, const BlockCtx& c) noexcept
{
    if (cap >= 0 && c.rain != nullptr) { c.rain->end (cap); cap = -1; }
    note = s.note; vel = s.vel; noteId = s.noteId; ord = s.order;
    pitchTarget = (float) s.note;
    pitch = s.fromPitch >= 0.f ? s.fromPitch : (float) s.note;
    Rng r (s.seed * 2654435761u + 17u);
    seedNow = s.seed * 747796405u + 2891336453u;
    noteRnd = r.bi();
    lift = 0.f; bend = 0.f; pressure = 0.f; slideV = 0.f;
    if (! (s.carryOn && active)) player.begin (c.smp, seedNow, smpStagger (real (P::SmpStagger, c.norm[P::SmpStagger])), c.srInt, active && amp.v > 1.0e-4f);
    smpAgain = false;
    if (! s.legato || ! active)
    {
        hit.fill (0.f); hitAtt.fill (0.f); held.fill (0.f); heard.fill (0.f);
        // a voice taken from a sounding note keeps its oscillators, levels, filters and swarm running (the swarm as in
        // legato: a new swarm would jump every node's place in the wavetable), and moves to the new note over the
        // first block. Cut to silence and restarted, it clicked
        const bool stolen = active && amp.v > 1.0e-4f;
        if (! stolen) sw.init (s.seed);
        if (! stolen)
        {
            for (int i = 0; i < kMaxLanes; ++i)
            {
                const float p0 = i < kMaxNodes ? sw.n[(size_t) i].phase0 : 0.f;
                L->phase[i] = p0; L->mph[i] = p0; L->inc[i] = L->minc[i] = 0.f;
                L->pm[i] = L->dpm[i] = L->net[i] = L->dnet[i] = 0.f;
                L->fg[i] = 1.f; L->dfg[i] = 0.f; L->fmix[i] = L->dfmix[i] = 0.f;
                L->gl[i] = L->gr[i] = L->dgl[i] = L->dgr[i] = 0.f;
                L->fl[i] = L->fr[i] = L->dfl[i] = L->dfr[i] = 0.f;
                for (int q = 0; q < 4; ++q) L->pg[q][i] = L->dpg[q][i] = 0.f;
                L->x1[i] = 0.f; L->wf[i] = 0.f;
                L->nz[i] = L->dnz[i] = 0.f;
                L->ex[i] = 1.f; L->dex[i] = 0.f;
                L->outA[i] = L->outB[i] = 0.f;
                L->sm[i] = L->dsm[i] = L->dsy[i] = 0.f; L->sy[i] = 1.f;
                L->ta[i] = L->tb[i] = Wavetables::get()[0].frame (0, 0);
                L->tsz[i] = (float) WaveTable::kSize; L->tmax[i] = WaveTable::kSize - 1;
                L->pitchOff[i] = 0.f; L->level[i] = 0.f;
            }
            lastFType = lastFSub = -1;    // the filters start clean
            amp.v = 0.f;
            std::memset (L->hist, 0, sizeof (L->hist));
            blending = false;
        }
        for (int i = 0; i < kMaxLanes; ++i) L->nb[i] = i;
        pending.fill (false);
        seqPh = 0.f;
        hitGain = 1.6f;
        jump = ! stolen;
        env2.v = env3.v = fenv.v = 0.f;
        for (auto& e : fenvN) { e.v = 0.f; e.stage = 0; }
        spinA = c.spinA;
        fresh = true;
        block = 0;
        gainNorm = 0.f;
        for (int l = 0; l < kNumLFOs; ++l) { lfoPh[(size_t) l] = 0.f; lfoHold[(size_t) l] = r.bi(); lfoPrev[(size_t) l] = r.bi(); }
    }
    amp.on(); env2.on(); env3.on(); fenv.on();
    if (! s.legato || ! active) age = 0.f;
    legAttack = legRelease = legGlide = -1.f; legBendBack = 0.f;
    handedFor = -1.f; legDuck = legDuckTarget = 1.f; legLetGo = -1.f;
    relAge = 0.f;
    active = true; released = false;
    if (c.rain != nullptr && c.rain->inUse) cap = c.rain->begin (note, vel);
}

void Voice::retarget (int newNote, float v, int newId, bool retrigger) noexcept
{
    note = newNote; noteId = newId; pitchTarget = (float) newNote;
    if (retrigger) { vel = v; amp.on(); env2.on(); env3.on(); fenv.on(); smpAgain = true; age = 0.f; }
    relAge = 0.f;
    released = false;
}

// rytmikon: the note's pulse. Its rate is the lowest held note's (the beat) times their ratio: pure (the interval's
// simple ratio) or real (as tuned), octaves folded or not. The phase comes from the beat itself, so every note's
// pulses line up on the song's grid and meet again (pure) or drift apart and back (real)
float Voice::rytmPulse (const BlockCtx& c, float len) const noexcept
{
    static constexpr float kJust[12] = { 1.f, 16.f / 15.f, 9.f / 8.f, 6.f / 5.f, 5.f / 4.f, 4.f / 3.f, 7.f / 5.f, 3.f / 2.f, 8.f / 5.f, 5.f / 3.f, 7.f / 4.f, 15.f / 8.f };
    const float iv = pitchTarget - c.rytmRef;
    const float a = std::abs (iv);
    float r;
    if (c.rytmPure)
    {
        const int st = (int) std::lround (a);
        r = kJust[st % 12] * (c.rytmFold ? 1.f : (float) (1 << std::min (6, st / 12)));
    }
    else r = std::exp2 ((c.rytmFold ? std::fmod (a, 12.f) : a) / 12.f);
    if (iv < 0.f) r = 1.f / r;
    const double per = (double) c.rytmDiv / (double) r;            // beats per pulse
    const double ph = c.beat / per - std::floor (c.beat / per);
    const float secs = (float) (per * 60.0 / std::max (20.0, (double) c.bpm));
    // a quick rise (3 ms, no click), then down over the pulse's length
    const float l = std::clamp (len, 0.05f, 1.f);
    const float x = (float) ph;
    if (x >= l) return 0.f;
    const float rise = std::min (1.f, x * secs / 0.003f);
    const float fall = 1.f - x / l;
    return rise * fall * std::sqrt (fall);
}

void Voice::release (float liftVel) noexcept
{
    if (released) return;
    released = true; lift = liftVel;
    // poly legato: taken over and let go within the window: it fades out over the crossfade
    if (handedFor >= 0.f) legRelease = handedFor <= legWin + 1.0e-4f ? legLetGo : -1.f;
    amp.off(); env2.off(); env3.off(); fenv.off();
}

bool Voice::connectable (float windowSec) const noexcept
{
    if (! active || handedFor >= 0.f || amp.stage == 0) return false;
    if (age < 0.04f) return false;                     // played together with the new note: a chord
    return ! released || relAge <= windowSec;
}

void Voice::connectFrom (Voice& old, bool bendStyle, float timeSec, float xfadeSec, float bendSemis, float relFade, float window) noexcept
{
    const float interval = (float) note - (float) old.note;
    const float dir = interval > 0.f ? 1.f : (interval < 0.f ? -1.f : 0.f);
    const float b = std::min (bendSemis, std::abs (interval));
    // the new note: no attack of its own, from the old one's pitch (glide) or bent toward it (bend), in the old one's
    // swarm (its nodes where they were, their oscillators in step), so the field carries on
    legAttack = xfadeSec;
    legGlide = timeSec;
    pitch = bendStyle ? (float) note - dir * b : old.pitch;
    sw = old.sw;
    spinA = old.spinA;
    hit = old.hit; hitAtt = old.hitAtt;
    // the filter as open as it was, and the recording where it was (its middle, not its attack again)
    fenv = old.fenv; if (fenv.stage == 3 || fenv.stage == 0) fenv.stage = 2;
    fenvN = old.fenvN; fenvHit = old.fenvHit;
    player.carryOn (old.player);
    for (int i = 0; i < kMaxLanes; ++i) { L->phase[i] = old.L->phase[i]; L->mph[i] = old.L->mph[i]; }
    // the old one: fades under the new one if it is let go within the window (or already was); bends toward it
    old.handedFor = 0.f;
    old.legWin = window;
    old.legLetGo = xfadeSec * std::clamp (relFade, 0.05f, 1.f);
    old.legDuckTarget = 0.f;
    if (old.released) old.legRelease = old.legLetGo;
    if (bendStyle && dir != 0.f)
    {
        old.legBendBack = dir * b;
        old.pitchTarget += old.legBendBack;
        old.legGlide = timeSec;
    }
}

// the taken-over note's fade-in, in two parts (as SIPS: up to the fade-in level over part of the crossfade, then the rest)
float Voice::legFadeIn (const BlockCtx& c) const noexcept
{
    if (legAttack <= 0.f) return 1.f;
    const float x = clamp01 (age / legAttack);
    const float a = std::clamp (c.legAtkFade, 0.1f, 1.f), nd = std::clamp (c.legNode, 0.1f, 0.9f);
    if (a >= 0.999f) return x;
    return x < a ? nd * x / a : nd + (1.f - nd) * (x - a) / (1.f - a);
}

void Voice::kill() noexcept
{
    active = false; released = true; amp.v = 0.f; amp.stage = 0;
}

// how far a node is from the note (semitones): the spread (by where it is) and its tune, on the snap
float Voice::noteOffset (int i, float up, float down, float w, float tune, const BlockCtx& c) const noexcept
{
    // half the nodes go up, half down, each as far as its own range lets it (a range of 0: it stays on the note)
    float o = 0.f;
    if (i >= 0) { const float dir = sw.n[(size_t) i].dir; o = (dir > 0.f ? up : down) * 24.f * w * dir; }
    if (c.snap == 1)
    {
        // intervals: the nearest one picked, up or down as the node goes (the note itself is always there)
        const float a = std::abs (o);
        float b = 0.f;
        for (int k = 1; k <= 24; ++k)
            if ((c.intervals >> k) & 1u) { const float x = (float) k + (k == 19 ? 0.02f : 0.f); if (std::abs (x - a) < std::abs (b - a)) b = x; }
        o = (o < 0.f ? -b : b) + std::round (tune);
    }
    else if (c.snap == 2)
    {
        o += tune;
        if (std::abs (o) < 0.5f && std::abs (tune) < 0.5f) return 0.f;
        return (float) (toScale ((float) note + o, c.root, c.scaleMask) - note);
    }
    else o += tune;
    return o;
}

// a node is hit: its envelope, its filter's, and the recording from its start
void Voice::strike (int i, float top, bool hitsOn) noexcept
{
    hitAtt[(size_t) i] = 1.f; hitTop[(size_t) i] = top;
    fenvN[(size_t) i].on(); fenvHit[(size_t) i] = top;
    if (hitsOn) player.strike (i);
}

void Voice::setFormant (int i, float cut01, float res01, float ktMul, bool jumpNow, float invNS, float srInt) noexcept
{
    // the cutoff walks through the vowels a e i o u
    const float vp = clamp01 (cut01) * 4.f;
    const int v0 = std::min (3, (int) vp);
    const float fr = vp - (float) v0;
    const float q = 2.5f + 22.f * res01 * res01 + 4.f * res01;
    const float k = 1.f / q;
    for (int f = 0; f < 3; ++f)
    {
        const float hz = std::exp (std::log (kVowel[v0][f]) * (1.f - fr) + std::log (kVowel[v0 + 1][f]) * fr) * ktMul;
        const float g = std::tan (kPi * std::min (hz, 0.45f * srInt) / srInt);
        const float a1 = 1.f / (1.f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float gn = k * kFormantGain[f] * 2.6f;
        if (jumpNow)
        {
            L->fa1[f][i] = a1; L->fa2[f][i] = a2; L->fa3[f][i] = a3; L->fgn[f][i] = gn;
            L->dfa1[f][i] = L->dfa2[f][i] = L->dfa3[f][i] = L->dfgn[f][i] = 0.f;
        }
        else
        {
            L->dfa1[f][i] = (a1 - L->fa1[f][i]) * invNS; L->dfa2[f][i] = (a2 - L->fa2[f][i]) * invNS;
            L->dfa3[f][i] = (a3 - L->fa3[f][i]) * invNS; L->dfgn[f][i] = (gn - L->fgn[f][i]) * invNS;
        }
    }
}

float Voice::lfoValue (int l, float ph, int shape) noexcept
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

void Voice::render (const BlockCtx& c, float* outL, float* outR, float* farL, float* farR, float* const* place) noexcept
{
    const bool farOn = farL != nullptr && farR != nullptr;
    const bool placeOn = place != nullptr && (place[0] != nullptr || place[2] != nullptr);
    if (! active) return;
    const int N = juce::jlimit (1, kMaxNodes, c.nodes);
    const float* base = c.norm;
    const LinkSet& ls = *c.links;
    const float dt = c.dt;
    const int nS = c.m * c.os;

    // ---------------------------------------------------------------- the voice's own sources
    float vs[kSrcSlots];
    std::copy (c.gsrc, c.gsrc + kSrcSlots, vs);
    vs[Src::Env2] = env2.v; vs[Src::Env3] = env3.v;
    vs[Src::Vel] = vel; vs[Src::Lift] = lift;
    vs[Src::Key] = clampf (((float) note - 60.f) / 48.f, -1.f, 1.f);
    vs[Src::Press] = pressure; vs[Src::Slide] = slideV; vs[Src::Bend] = clampf (bendNorm, -1.f, 1.f);
    vs[Src::NoteRnd] = noteRnd;
    // rytmikon: the pulse, while it is on or something listens to it
    if (c.rytmOn || ls.uses[Src::Pulse]) pulseNow = rytmPulse (c, real (P::RytmLen, base[P::RytmLen]));
    vs[Src::Pulse] = pulseNow;
    for (int l = 0; l < kNumLFOs; ++l)
    {
        if (! c.lfoRetrig[(size_t) l]) continue;
        float& ph = lfoPh[(size_t) l];
        ph += c.lfoInc[(size_t) l];
        if (ph >= 1.f) { ph -= std::floor (ph); lfoPrev[(size_t) l] = lfoHold[(size_t) l]; lfoHold[(size_t) l] = hash32 ((uint32_t) (ord * 31 + block + l * 977)) * (2.f / 4294967296.f) - 1.f; }
        vs[Src::Lfo1 + l] = lfoValue (l, ph, c.lfoShape[(size_t) l]);
        vs[Src::Count + l] = lfoValue (l, ph + 0.25f - std::floor (ph + 0.25f), c.lfoShape[(size_t) l]);
    }
    // the sequencer: shared, or this note's own from its first step
    float seqPos = c.seqPos;
    if (c.seqRetrig)
    {
        if (! fresh) seqPh += c.seqInc;
        const float len = (float) std::max (1, c.seqLen);
        if (seqPh >= len) seqPh -= len * std::floor (seqPh / len);
        seqPos = seqPh;
        seqNow = seqAt (ls.seq, seqPh, c.seqLen, c.seqGlide);
        vs[Src::Seq] = seqNow;
    }
    else { seqPh = c.seqPos; seqNow = vs[Src::Seq]; }

    // ---------------------------------------------------------------- what the links add (knob units)
    float off[P::NumSynth];
    std::fill (off, off + P::NumSynth, 0.f);
    for (int k = 0; k < ls.nVoice; ++k)
    {
        const auto& lk = ls.links[(size_t) ls.voiceLinks[(size_t) k]];
        if (lk.target < P::NumSynth) off[lk.target] += lk.apply (vs[lk.slot()]);
    }
    for (int k = 0; k < ls.nNode; ++k)
    {
        const auto& lk = ls.links[(size_t) ls.nodeLinks[(size_t) k]];
        if (srcKind (lk.src) != SrcKind::Node && lk.target < P::NumSynth) off[lk.target] += lk.apply (vs[lk.slot()]);
    }
    auto V = [&] (int p) { return real (p, base[p] + off[p]); };

    // ---------------------------------------------------------------- envelopes
    const float velGain = 1.f - c.velsens * (1.f - std::pow (vel, 1.5f));
    ampPrev = amp.v;
    // (the trigger: attack fades the whole note in as well; each hit has its own attack, the same up to 80 ms, and
    // its own decay; sustain is how much the nodes sound between hits)
    // (poly legato: a note that took over fades in over the crossfade, with no attack of its own; one taken over and let
    // go within the window fades out over it)
    const float attNow = legAttack >= 0.f ? std::max (0.0005f, legAttack) : tAtt (V (P::Att));
    const float relNow = legRelease >= 0.f && released ? std::max (0.001f, legRelease) : tRel (V (P::Rel));
    if (c.trig) amp.step (dt, attNow, 0.05f, 1.f, relNow);
    else amp.step (dt, attNow, tDec (V (P::Dec)), V (P::Sus), relNow);
    env2.step (dt, tAtt (V (P::E2A)), tDec (V (P::E2D)), V (P::E2S), tRel (V (P::E2R)));
    env3.step (dt, tAtt (V (P::E3A)), tDec (V (P::E3D)), V (P::E3S), tRel (V (P::E3R)));
    const bool ending = amp.stage == 0;
    // the filter's own: opens (or closes) every node's filter as the note starts, less when you play softly. Through the
    // cutoff's node lane like everything that moves it (its depth: how much of it each node takes)
    const float fAmt = V (P::FEnvAmt), fA = tAtt (V (P::FEnvA)), fD = tDec (V (P::FEnvD)), fS = V (P::FEnvS);
    fenv.step (dt, fA, fD, fS, tRel (V (P::FEnvR)));
    const float fDepth = std::abs (fAmt) < 0.003f ? 0.f : fAmt * (1.f - clamp01 (base[P::FEnvVel]) * (1.f - vel));
    if (fDepth != 0.f && ! c.trig) off[P::Cutoff] += fDepth * fenv.v;

    // poly legato's clocks: a note taken over but still held past the window stays (a chord), its bend undone
    if (handedFor >= 0.f)
    {
        handedFor += dt;
        if (! released && handedFor > legWin && legDuckTarget < 1.f)
        {
            if (legBendBack != 0.f) { pitchTarget -= legBendBack; legBendBack = 0.f; }
            legDuckTarget = 1.f; legRelease = -1.f;
        }
        const float xf = std::max (0.001f, legLetGo);
        const float step = dt / xf;
        legDuck = legDuckTarget > legDuck ? std::min (legDuckTarget, legDuck + step) : std::max (legDuckTarget, legDuck - step);
    }

    // glide (poly legato's own time for a note that took over, or the one bending toward it)
    const float glideT = legGlide >= 0.f ? legGlide : c.glide;
    if (glideT <= 0.0005f) pitch = pitchTarget;
    else pitch += (pitchTarget - pitch) * (1.f - std::exp (-dt * 3.f / glideT));

    // ---------------------------------------------------------------- the Boundary
    const float spin = V (P::Spin);
    if (c.spinSync) spinA += dt * c.spinHz * kTwoPi;                // (in time: the way round is in spinHz)
    else spinA += dt * spin * 1.3f;
    if (spinA > 1000.f || spinA < -1000.f) spinA = std::fmod (spinA, kTwoPi);
    shapeNow.shape = V (P::Shape); shapeNow.scale = V (P::Scale); shapeNow.warp = 0.f;     // (warp is gone)
    shapeNow.open = V (P::Bound) < 0.5f;
    shapeNow.spinA = spinA; shapeNow.t = (float) std::fmod (c.time, 10000.0);

    // ---------------------------------------------------------------- the nodes' own random sources
    if (ls.uses[Src::Drift])
    {
        const double t = c.time * (double) c.driftHz;
        for (int i = 0; i < N; ++i) driftV[(size_t) i] = driftAt (t + (double) sw.n[(size_t) i].phase0, seedNow, i, c.driftSmooth);
    }
    if (ls.uses[Src::NodeSeq])
    {
        const int len = std::max (1, c.seqLen);
        const float fl = std::floor (seqPos), fr = seqPos - fl;
        for (int i = 0; i < N; ++i) nseqV[(size_t) i] = seqAt (ls.seq, (float) ((((int) fl + i * c.seqShift) % len + len) % len) + fr, len, c.seqGlide);
    }

    // ---------------------------------------------------------------- per-node controls
    // the knob and the voice's links, through the node lane (its offset, and how much of the modulation reaches
    // the node), then the node's own sources
    for (int t = 0; t < kNodeTargets; ++t)
    {
        const int p = kNodeTarget[t];
        auto& dst = nv[(size_t) t];
        if (ls.laneOn[(size_t) t])
        {
            const auto& ln = ls.lanes[(size_t) t];
            for (int i = 0; i < N; ++i) dst[(size_t) i] = base[p] + ln.offset[(size_t) i] + ln.depth[(size_t) i] * off[p];
        }
        else std::fill (dst.begin(), dst.begin() + N, base[p] + off[p]);
    }
    if (ls.nodeSourced)
    {
        const float scX = shapeNow.halfX(), scY = shapeNow.halfY();
        for (int k = 0; k < ls.nNode; ++k)
        {
            const auto& lk = ls.links[(size_t) ls.nodeLinks[(size_t) k]];
            if (srcKind (lk.src) != SrcKind::Node) continue;
            const int t = nodeTargetOf (lk.target);
            if (t < 0) continue;
            auto& dst = nv[(size_t) t];
            const NodeLane* ln = ls.laneOn[(size_t) t] ? &ls.lanes[(size_t) t] : nullptr;
            for (int i = 0; i < N; ++i)
            {
                const auto& nd = sw.n[(size_t) i];
                float s = 0.f;
                switch (lk.src)
                {
                    case Src::Field:   s = held[(size_t) std::min (i, kMaxNodes - 1)]; break;
                    case Src::NodeX:   s = clampf (nd.sx / scX, -1.f, 1.f); break;
                    case Src::NodeY:   s = clampf (nd.sy / scY, -1.f, 1.f); break;
                    case Src::NodeRnd: s = nd.rnd; break;
                    case Src::Hit:     s = hit[(size_t) i]; break;
                    case Src::Drift:   s = driftV[(size_t) i]; break;
                    case Src::NodeSeq: s = nseqV[(size_t) i]; break;
                    default: break;
                }
                const float a = lk.apply (s);
                dst[(size_t) i] += ln != nullptr ? a * ln->depth[(size_t) i] : a;
            }
        }
    }
    // hits: each node's filter opens with its own hits, as far as each is strong
    if (fDepth != 0.f && c.trig)
    {
        const NodeLane* ln = ls.laneOn[NT::Cut] ? &ls.lanes[NT::Cut] : nullptr;
        for (int i = 0; i < N; ++i)
        {
            fenvN[(size_t) i].step (dt, fA, fD, fS, 0.1f);
            nv[NT::Cut][(size_t) i] += fDepth * fenvN[(size_t) i].v * fenvHit[(size_t) i] * (ln != nullptr ? ln->depth[(size_t) i] : 1.f);
        }
    }
    for (int i = 0; i < N; ++i) { spd[(size_t) i] = clamp01 (nv[NT::Speed][(size_t) i]); chs[(size_t) i] = clamp01 (nv[NT::Chaos][(size_t) i]); }

    // ---------------------------------------------------------------- the swarm
    SwarmStep st;
    st.b = shapeNow;
    st.obsX = clamp01 (base[P::ObsX] + off[P::ObsX] + c.obsDX); st.obsY = clamp01 (base[P::ObsY] + off[P::ObsY] + c.obsDY);
    st.beamHalf = c.beamHalf; st.beamDir = c.beamDir;
    st.reach = V (P::Reach);
    st.speed = spd.data(); st.chaos = chs.data(); st.speedHz = c.speedHz;
    st.path = c.path;
    st.orbit = V (P::Orbit); st.scatter = V (P::Scatter); st.gravity = V (P::Gravity); st.repel = V (P::Repel);
    const float strobe = V (P::Strobe);
    st.strobe = strobe < 0.01f ? 0.f : strobeSec (strobe);
    st.dt = dt; st.time = (float) std::fmod (c.time, 10000.0);
    sw.step (st, N);
    if (fresh)
    {
        const float imp = V (P::Impact);
        if (imp > 0.001f) sw.kick (imp * (0.4f + vel) * 2.2f, N);
    }
    nodesNow = N;

    // rhythm lanes: a step strikes its band of the swarm (by distance from the Observer: nearest quarter ... farthest)
    std::array<float, kMaxNodes> laneStrike {};
    if (c.hitsFrom == 2 && ! fresh)
    {
        bool any = false;
        for (float x : c.laneHit) any = any || x > 0.f;
        if (any)
        {
            std::array<int, kMaxNodes> order {};
            for (int i = 0; i < N; ++i) order[(size_t) i] = i;
            std::sort (order.begin(), order.begin() + N, [this] (int a, int b) { return sw.n[(size_t) a].od < sw.n[(size_t) b].od; });
            for (int l = 0; l < 4; ++l)
            {
                if (c.laneHit[(size_t) l] <= 0.f) continue;
                const int band = c.laneBand[(size_t) l];
                for (int r = 0; r < N; ++r)
                {
                    const int q = juce::jlimit (1, 4, 1 + r * 4 / std::max (1, N));
                    if (band == 0 || band == q) laneStrike[(size_t) order[(size_t) r]] = std::max (laneStrike[(size_t) order[(size_t) r]], c.laneHit[(size_t) l]);
                }
            }
        }
    }

    // what the Observer hears of each node: taken in all the time, or once a step (sees)
    for (int i = 0; i < N; ++i)
        if (c.seeStep || fresh) held[(size_t) i] = sw.n[(size_t) i].w;

    // hits: a node bouncing off the Boundary (in time: on the next step of the grid), or the lanes' steps. Each hit
    // takes the node attack and release
    const float hitA = tNodeAtt (V (P::NodeAtt)), hitD = std::max (0.002f, tNodeRel (V (P::NodeRel)));
    const float hitK = std::exp (-dt * 4.6f / hitD);
    for (int i = 0; i < N; ++i)
    {
        float& h = hit[(size_t) i];
        const bool struck = c.hitsFrom == 1 && sw.n[(size_t) i].wall;
        if (struck && ! fresh)
        {
            if (c.trigDiv > 0) pending[(size_t) i] = true;
            else strike (i, 1.f, c.trig);
        }
        if (c.trigDiv <= 0) pending[(size_t) i] = false;
        else if (c.gridStep && pending[(size_t) i]) { pending[(size_t) i] = false; strike (i, 1.f, c.trig); }
        if (laneStrike[(size_t) i] > 0.f) strike (i, laneStrike[(size_t) i], c.trig);
        const float top = hitTop[(size_t) i] > 0.f ? hitTop[(size_t) i] : 1.f;
        if (hitAtt[(size_t) i] > 0.f) { h += dt / std::max (0.0005f, hitA); if (h >= top) { h = top; hitAtt[(size_t) i] = 0.f; } }
        else h *= hitK;
    }

    // the network's neighbours (the swarm finds them)
    for (int i = 0; i < N; ++i) L->nb[i] = sw.nb[(size_t) i];

    // ---------------------------------------------------------------- the lanes for this block
    const float anchor = V (P::Anchor);
    const bool anchorOn = anchor > 0.001f;
    const int lanes = N + (anchorOn ? 1 : 0);
    const int groups = (lanes + 3) / 4;
    for (int i = N; i < groups * 4; ++i) L->nb[i] = i;
    laneCount = lanes;
    const bool formant = c.fType < 0;
    if (c.fType != lastFType || c.fSub != lastFSub)
    {
        const bool combOn = c.fType == sf::fut_comb_pos || c.fType == sf::fut_comb_neg;
        L->resetFilters (c.srInt, kCtl * c.os, combOn);
        L->fn = formant ? nullptr : sf::GetCompensatedQFPtrFilterUnit<true> ((sf::FilterType) c.fType, (sf::FilterSubType) c.fSub);
        lastFType = c.fType; lastFSub = c.fSub;
    }
    const float focus = V (P::Focus);
    const float nodeAT = tNodeAtt (V (P::NodeAtt)), nodeRT = tNodeRel (V (P::NodeRel));
    const float nodeUp = nodeAT <= 0.f ? 1.f : 1.f - std::exp (-dt * 4.6f / nodeAT);
    const float nodeDown = nodeRT <= 0.f ? 1.f : 1.f - std::exp (-dt * 4.6f / nodeRT);
    float sumsq = 0.f, sumw = 0.f, hitSq = 0.f;
    for (int i = 0; i < N; ++i)
    {
        const float fw = lerpf (1.f, held[(size_t) i], focus) + 1e-3f;
        sumsq += fw * fw; sumw += fw;
        hitSq += fw * fw * hit[(size_t) i] * hit[(size_t) i];
    }
    const float normT = 1.f / std::sqrt (std::max (sumsq, 0.01f));
    gainNorm = jump ? normT : gainNorm + (normT - gainNorm) * 0.35f;
    // trigger: each hit about as loud as a note, however many nodes there are (a little more: hits are short and
    // far between, and sound quieter than a held note at the same level); several at once share that
    const float hitT = 1.6f / std::sqrt (std::max (1.f, hitSq));
    hitGain += (hitT - hitGain) * (hitT < hitGain ? 0.6f : 0.08f);
    // (a note that took over: its fade-in in two parts, the attack being a straight line; one taken over: ducked under it)
    float legGain = legDuck;
    if (legAttack > 0.f && age < legAttack) { const float x = age / legAttack; legGain *= x > 1.0e-4f ? legFadeIn (c) / x : 1.f; }
    // rytmikon: the pulses gate the note (as deep as pulse depth)
    if (c.rytmOn) legGain *= 1.f - clamp01 (V (P::RytmDepth)) * (1.f - pulseNow);
    const float voiceGain = (ending ? 0.f : amp.v) * velGain * 0.5f * legGain;
    const float sus = V (P::Sus);
    const float invNS = 1.f / (float) nS;
    const float nyq = 0.45f * c.srInt;
    const WaveTable& wt = c.table != nullptr ? *c.table : Wavetables::get()[0];
    const int nFrames = wt.frames();
    const float scl = shapeNow.halfX();
    const float basePitch = pitch + bend + (float) c.octave * 12.f;
    const float width = V (P::Width);
    const float kt = V (P::KeyTrack);

    // the recording: is any of it heard? How loud beside the wave (nodes that start together and read the same thing add
    // up: brought down; partials add up to the recording itself), and its pitch in this note
    const Sample* rec = c.smp.sample;
    bool smpOn = false;
    if (rec != nullptr)
    {
        for (int i = 0; i < N && ! smpOn; ++i) smpOn = nv[NT::SmpMix][(size_t) i] > 0.0005f;
        smpOn = smpOn || (anchorOn && base[P::SmpMix] + off[P::SmpMix] > 0.0005f);
    }
    float recGain = 0.f, recBase = 0.f;
    if (smpOn)
    {
        recGain = rec->gain;
        if (c.smp.mode == 0)
        {
            const float together = std::exp (-smpStagger (V (P::SmpStagger)) / 0.0025f);
            recGain /= std::sqrt (1.f + together * std::max (0.f, sumw * sumw / std::max (1.0e-6f, sumsq) - 1.f));
        }
        else if (c.smp.mode == 2) recGain *= std::sqrt ((float) N);
        recBase = (pitch - (float) c.smp.root) * clamp01 (base[P::SmpTrack]) + bend + (float) c.octave * 12.f + V (P::SmpTune) + V (P::SmpFine) * 0.01f;
    }

    for (int i = 0; i < groups * 4; ++i)
    {
        if (i >= lanes)
        {
            L->dsm[i] = -L->sm[i] * invNS; L->dsy[i] = (1.f - L->sy[i]) * invNS;
            L->inc[i] = L->minc[i] = 0.f; L->dgl[i] = -L->gl[i] * invNS; L->dgr[i] = -L->gr[i] * invNS;
            L->dfl[i] = -L->fl[i] * invNS; L->dfr[i] = -L->fr[i] * invNS;
            for (int q = 0; q < 4; ++q) L->dpg[q][i] = -L->pg[q][i] * invNS;
            L->dpm[i] = L->dnet[i] = L->dfg[i] = L->dfmix[i] = 0.f; L->dnz[i] = 0.f; L->dex[i] = 0.f;
            // (a spare lane still reads its table: never one that may go away, a table of your own)
            L->ta[i] = L->tb[i] = Wavetables::get()[0].frame (0, 0);
            L->tsz[i] = (float) WaveTable::kSize; L->tmax[i] = WaveTable::kSize - 1;
            if (formant) for (int f = 0; f < 3; ++f) L->dfa1[f][i] = L->dfa2[f][i] = L->dfa3[f][i] = L->dfgn[f][i] = 0.f;
            continue;
        }
        const bool isAnchor = anchorOn && i == N;
        auto node = [&] (int t) { return isAnchor ? clamp01 (base[kNodeTarget[t]] + off[kNodeTarget[t]]) : clamp01 (nv[(size_t) t][(size_t) i]); };
        const auto& nd = sw.n[(size_t) std::min (i, kMaxNodes - 1)];
        const float w = isAnchor ? 0.f : nd.w;                                       // (where it is: the pitch spread)
        const float wh = isAnchor ? 0.f : held[(size_t) std::min (i, kMaxNodes - 1)];   // what the Observer took in of it
        // pitch: the note, fine, the spread and tune (on the snap), the node's own detune, the doppler
        float tune = real (P::Tune, node (NT::Tune));
        if (c.tuneSteps) tune = std::round (tune);
        float semi = basePitch + real (P::Fine, node (NT::Fine)) * 0.01f;
        const float offS = noteOffset (isAnchor ? -1 : i, isAnchor ? 0.f : node (NT::Spread), isAnchor ? 0.f : node (NT::SpreadDn), w, tune, c);
        semi += offS;
        if (! isAnchor)
        {
            semi += 60.f * node (NT::Detune) * nd.det * 0.01f;
            const float dop = node (NT::Doppler);
            if (dop > 0.001f) semi -= dop * 12.f * std::log2 (1.f + clampf (nd.vr / 3.f, -0.6f, 2.f));
        }
        L->pitchOff[i] = offS;
        {
            const float mix = smpOn ? node (NT::SmpMix) : 0.f;
            const float smT = mix > 0.0005f ? std::sin (mix * kPi * 0.5f) * recGain : 0.f, syT = mix > 0.9995f ? 0.f : std::cos (mix * kPi * 0.5f);
            L->dsm[i] = jump ? 0.f : (smT - L->sm[i]) * invNS;
            L->dsy[i] = jump ? 0.f : (syT - L->sy[i]) * invNS;
            if (jump) { L->sm[i] = smT; L->sy[i] = syT; }
            if (smpOn)
            {
                L->smpSemi[i] = clampf (recBase + (semi - basePitch), -96.f, 96.f);
                L->smpX[i] = isAnchor ? 0.f : 0.5f + 0.5f * clampf (nd.sx / scl, -1.f, 1.f);
                L->smpSpot[i] = node (NT::SmpSpot);
            }
        }
        const float hz = clampf (midiHz (semi), 1.f, nyq);
        L->inc[i] = hz / c.srInt;
        const int mip = WaveTable::mipFor (hz, c.srInt);
        // position: through the table's frames, all the way left the first, right the last
        const float fp = (c.posSteps ? stepPos (node (NT::Pos), nFrames) : node (NT::Pos)) * (float) (nFrames - 1);
        const int wa = std::min (std::max (0, nFrames - 2), (int) fp);
        L->wf[i] = nFrames > 1 ? fp - (float) wa : 0.f;
        L->ta[i] = wt.frame (wa, mip);
        L->tb[i] = wt.frame (std::min (nFrames - 1, wa + 1), mip);
        L->tsz[i] = (float) WaveTable::sizeOf (mip);
        L->tmax[i] = WaveTable::sizeOf (mip) - 1;
        const float fmA = node (NT::Fm);
        const float pmT = fmA * fmA * 1.2f * std::min (1.f, 2500.f / hz);
        L->dpm[i] = jump ? 0.f : (pmT - L->pm[i]) * invNS;
        if (jump) L->pm[i] = pmT;
        const float ratio = real (P::Ratio, node (NT::Ratio));
        L->minc[i] = std::min (0.49f, hz * (c.ratioSteps ? stepRatio (ratio) : ratio) / c.srInt);
        const float netT = isAnchor ? 0.f : node (NT::Net);
        L->dnet[i] = jump ? 0.f : (netT - L->net[i]) * invNS;
        if (jump) L->net[i] = netT;
        const float fo = node (NT::Fold);
        const float fgT = 1.5707963f * (1.f + 7.f * fo), fmT = std::min (1.f, fo * 4.f);
        L->dfg[i] = jump ? 0.f : (fgT - L->fg[i]) * invNS;
        L->dfmix[i] = jump ? 0.f : (fmT - L->fmix[i]) * invNS;
        if (jump) { L->fg[i] = fgT; L->fmix[i] = fmT; }
        const float nzT = node (NT::Noise);
        L->dnz[i] = jump ? 0.f : (nzT - L->nz[i]) * invNS;
        if (jump) L->nz[i] = nzT;
        // the filter (key tracking follows the node's own pitch: a comb or a formant stays with every node)
        const float ktSemis = (semi - 60.f) * kt;
        const float cut = node (NT::Cut), res = clamp01 (node (NT::Res));
        if (formant) setFormant (i, cut, res, std::exp2 (ktSemis / 12.f), jump, invNS, c.srInt);
        else if (L->fn != nullptr)
        {
            const int g = i >> 2, lane = i & 3;
            float semis = 12.f * std::log2 (cutoffHz (cut) / 440.f) + ktSemis;
            if (c.fQuant == 1) semis = std::round (semis);
            else if (c.fQuant == 2) semis = (float) (toScale (semis + 69.f, c.root, c.scaleMask) - 69);
            semis = std::min (semis, 12.f * std::log2 (nyq / 440.f));
            auto& cm = L->cm[i];
            if (! jump) cm.updateCoefficients (L->fs[g], lane);
            cm.MakeCoeffs (semis, res * 0.98f, (sf::FilterType) c.fType, (sf::FilterSubType) c.fSub, nullptr, false);
            cm.updateState (L->fs[g], lane);
        }
        // level and place. Trigger: the hit's envelope goes in before the filter (peaking at the wave's own level, so
        // the filter is driven as hard as ever), and what the filter rings on after it is heard: a comb plucks
        float lvl, exT = 1.f;
        if (isAnchor) lvl = anchor * 0.8f;
        else
        {
            const float fw = lerpf (1.f, wh, focus) + 1e-3f;
            if (c.trig)
            {
                const float G = sus * gainNorm + (1.f - sus) * hitGain;
                exT = G > 1e-6f ? (sus * gainNorm + (1.f - sus) * hit[(size_t) i] * hitGain) / G : 0.f;
                lvl = fw * G;
            }
            else lvl = fw * gainNorm;
        }
        // each node fades in and out of what is heard by its own attack and release. (After the loudness is shared
        // out: a node alone in the glow would otherwise come and go at full level whatever its fade)
        if (! isAnchor)
        {
            float& e = heard[(size_t) std::min (i, kMaxNodes - 1)];
            if (jump || fresh) e = lvl;
            else e += (lvl - e) * (lvl > e ? nodeUp : nodeDown);
            lvl = e;
        }
        L->dex[i] = jump ? 0.f : (exT - L->ex[i]) * invNS;
        if (jump) L->ex[i] = exT;
        const float lv = node (NT::Level);
        lvl *= lv * lv;
        L->level[i] = lvl * exT;
        const float pan = real (P::Pan, node (NT::Pan));
        const float px = clampf ((isAnchor ? 0.f : clampf (nd.sx / scl, -1.f, 1.f) * width) + pan, -1.f, 1.f);
        const float th = (px + 1.f) * (kPi * 0.25f);
        const float gT = lvl * voiceGain;
        // sala: a node far from the Observer goes to the back of the room (its far side), one near it stays in front
        float nearG = 1.f, farG = 0.f;
        if (c.salaDepth > 0.f)
        {
            const float f = c.salaDepth * (isAnchor ? 0.f : 1.f - wh);
            nearG = std::cos (f * kPi * 0.5f); farG = std::sin (f * kPi * 0.5f);
        }
        L->dgl[i] = (gT * nearG * std::cos (th) - L->gl[i]) * invNS;
        L->dgr[i] = (gT * nearG * std::sin (th) - L->gr[i]) * invNS;
        L->dfl[i] = (gT * farG * std::cos (th) - L->fl[i]) * invNS;
        L->dfr[i] = (gT * farG * std::sin (th) - L->fr[i]) * invNS;
        // sends by place: as much as it is close to the send's marker
        if (placeOn)
            for (int k = 0; k < 2; ++k)
            {
                float cl = 0.f;
                if (c.place[(size_t) k])
                {
                    cl = clamp01 (1.f - std::hypot (nd.sx - c.markX[(size_t) k], nd.sy - c.markY[(size_t) k]) / kPlaceReach);
                    cl = cl * cl * (3.f - 2.f * cl);
                }
                L->dpg[k * 2][i] = (gT * cl * std::cos (th) - L->pg[k * 2][i]) * invNS;
                L->dpg[k * 2 + 1][i] = (gT * cl * std::sin (th) - L->pg[k * 2 + 1][i]) * invNS;
            }
    }

    // the spare lanes of the last group run too (four at a time): give their filters the settings of the last
    // real lane, standing still. Left alone they would keep the slope of an old block forever (or start from
    // all-zero settings, which some filters divide by), and a not-a-number times a gain of 0 is still one.
    if (L->fn != nullptr && (lanes & 3) != 0)
    {
        auto& f = L->fs[groups - 1];
        const int from = (lanes - 1) & 3;
        for (int k = 0; k < sf::n_cm_coeffs; ++k)
        {
            float* cc = reinterpret_cast<float*> (&f.C[k]);
            float* dc = reinterpret_cast<float*> (&f.dC[k]);
            for (int j = lanes & 3; j < 4; ++j) { cc[j] = cc[from]; dc[j] = 0.f; }
        }
    }

    // ---------------------------------------------------------------- audio
    float* vL = L->vL;
    float* vR = L->vR;
    const int nm = c.netMode;
    float* prev = L->outA;
    float* cur = L->outB;
    bool foldOn[kMaxLanes / 4], fmOn[kMaxLanes / 4], nzOn[kMaxLanes / 4];
    for (int g = 0; g < groups; ++g)
    {
        bool on = false, fm = false, nz = false;
        for (int j = 0; j < 4; ++j)
        {
            on = on || L->fmix[g * 4 + j] > 0.f || L->dfmix[g * 4 + j] > 0.f;
            fm = fm || L->pm[g * 4 + j] > 0.f || L->dpm[g * 4 + j] != 0.f;
            nz = nz || L->nz[g * 4 + j] > 0.f || L->dnz[g * 4 + j] != 0.f;
        }
        foldOn[g] = on; fmOn[g] = fm; nzOn[g] = nz;
    }
    const __m128 one = _mm_set1_ps (1.f), half = _mm_set1_ps (0.5f), two = _mm_set1_ps (2.f), eps = _mm_set1_ps (1e-4f);
    // the recording's side of the block, made ready before the nodes run: each lane's samples in a row of lanes
    const bool blend = smpOn || blending;
    bool keepHist = false, waveOn[kMaxLanes / 4];
    for (int g = 0; g < groups; ++g)
    {
        waveOn[g] = ! blend;
        for (int j = 0; j < 4 && blend; ++j) waveOn[g] = waveOn[g] || L->sy[g * 4 + j] > 1.0e-4f || L->dsy[g * 4 + j] > 0.f;
    }
    if (smpAgain) { player.begin (c.smp, seedNow + (uint32_t) block, smpStagger (V (P::SmpStagger)), c.srInt, true); smpAgain = false; }
    if (blend)
    {
        if (! smpOn) std::memset (L->smp, 0, sizeof (float) * (size_t) (nS * kMaxLanes));
        else
        {
            bool bent = false;
            for (int i = 0; i < N; ++i) keepHist = keepHist || (nm == 0 && (L->net[i] > 0.f || L->dnet[i] != 0.f));
            for (int g = 0; g < groups; ++g) bent = bent || fmOn[g];
            bent = bent || keepHist;
            if (bent)
                for (int g = 0; g < groups; ++g)
                {
                    // fm bends where the recording is read, as it bends the wave's phase
                    const int b = g * 4;
                    __m128 mph = _mm_load_ps (L->mph + b), pm = _mm_load_ps (L->pm + b), net = _mm_load_ps (L->net + b);
                    const __m128 minc = _mm_load_ps (L->minc + b), dpm = _mm_load_ps (L->dpm + b), dnet = _mm_load_ps (L->dnet + b);
                    for (int s = 0; s < nS; ++s)
                    {
                        __m128 y = _mm_setzero_ps();
                        if (fmOn[g]) { mph = wrap01 (_mm_add_ps (mph, minc)); y = _mm_mul_ps (pm, sin2pi4 (mph)); pm = _mm_add_ps (pm, dpm); }
                        if (keepHist)
                        {
                            const float* h = L->hist + (size_t) (((histAt + s - nS) & (kCtl * 2 - 1)) * kMaxLanes);
                            const __m128 nbv = _mm_max_ps (_mm_set1_ps (-1.f), _mm_min_ps (one, _mm_set_ps (h[L->nb[b + 3]], h[L->nb[b + 2]], h[L->nb[b + 1]], h[L->nb[b]])));
                            y = _mm_add_ps (y, _mm_mul_ps (_mm_mul_ps (net, nbv), half));
                            net = _mm_add_ps (net, dnet);
                        }
                        _mm_store_ps (L->bend + s * kMaxLanes + b, y);
                    }
                }
            SamplePlayer::Block pb;
            pb.r = c.smp; pb.nS = nS; pb.nodes = N; pb.lanes = lanes; pb.anchor = anchorOn; pb.srInt = c.srInt; pb.released = released;
            pb.start = std::min ((double) V (P::SmpStart) * (double) rec->length, std::max (0.0, c.smp.end - 32.0));
            pb.semi = L->smpSemi;
            pb.speed = V (P::SmpSpeed); pb.spot = L->smpSpot;
            if (c.smp.mode == 1) { pb.place = V (P::SmpPlace); pb.fieldX = L->smpX; }
            pb.grain = smpGrain (V (P::SmpGrain)); pb.density = smpDensity (V (P::SmpDensity)); pb.jitter = smpJitter (V (P::SmpJitter));
            pb.bend = bent ? L->bend : nullptr;
            for (int i = lanes; i < groups * 4; ++i) for (int s = 0; s < nS; ++s) L->smp[s * kMaxLanes + i] = 0.f;
            player.render (pb, L->smp);
        }
    }
    const __m128 nzScale = _mm_set1_ps (0.8f / 2147483648.f);
    for (int s = 0; s < nS; ++s)
    {
        __m128 accL = _mm_setzero_ps(), accR = _mm_setzero_ps(), accFL = _mm_setzero_ps(), accFR = _mm_setzero_ps();
        __m128 accP[4] = { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
        for (int g = 0; g < groups; ++g)
        {
            const int b = g * 4;
            // the fm modulator
            // (a ringing filter can put out more than 1: kept within, or two neighbours could feed each other without end)
            const __m128 nbv = _mm_max_ps (_mm_set1_ps (-1.f), _mm_min_ps (one,
                _mm_set_ps (prev[L->nb[b + 3]], prev[L->nb[b + 2]], prev[L->nb[b + 1]], prev[L->nb[b]])));
            const __m128 net = _mm_load_ps (L->net + b);
            __m128 ph = _mm_load_ps (L->phase + b);
            __m128 pm = _mm_setzero_ps();
            if (fmOn[g])
            {
                const __m128 mph = wrap01 (_mm_add_ps (_mm_load_ps (L->mph + b), _mm_load_ps (L->minc + b)));
                _mm_store_ps (L->mph + b, mph);
                pm = _mm_mul_ps (_mm_load_ps (L->pm + b), sin2pi4 (mph));
                _mm_store_ps (L->pm + b, _mm_add_ps (_mm_load_ps (L->pm + b), _mm_load_ps (L->dpm + b)));
            }
            if (nm == 0) pm = _mm_add_ps (pm, _mm_mul_ps (_mm_mul_ps (net, nbv), half));
            const __m128 p = wrap01 (_mm_add_ps (ph, pm));
            // the wavetable: two shapes, linear between neighbouring samples
            const __m128 fi = _mm_mul_ps (p, _mm_load_ps (L->tsz + b));
            const __m128i ii = _mm_min_epi16 (_mm_cvttps_epi32 (fi), _mm_load_si128 ((const __m128i*) (L->tmax + b)));
            alignas (16) float fr[4];
            alignas (16) int idx[4];
            _mm_store_ps (fr, _mm_sub_ps (fi, _mm_cvtepi32_ps (ii)));
            _mm_store_si128 ((__m128i*) idx, ii);
            alignas (16) float v[4] = { 0.f, 0.f, 0.f, 0.f };
            for (int j = 0; j < 4 && waveOn[g]; ++j)
            {
                const int i0 = idx[j];
                const float f = fr[j];
                const float* A = L->ta[b + j];
                const float* B = L->tb[b + j];
                const float a = A[i0] + (A[i0 + 1] - A[i0]) * f;
                const float bb = B[i0] + (B[i0 + 1] - B[i0]) * f;
                v[j] = a + (bb - a) * L->wf[b + j];
            }
            __m128 x = _mm_load_ps (v);
            if (blend)
            {
                const __m128 sm = _mm_load_ps (L->sm + b), sy = _mm_load_ps (L->sy + b);
                x = _mm_add_ps (_mm_mul_ps (x, sy), _mm_mul_ps (_mm_load_ps (L->smp + s * kMaxLanes + b), sm));
                _mm_store_ps (L->sm + b, _mm_add_ps (sm, _mm_load_ps (L->dsm + b)));
                _mm_store_ps (L->sy + b, _mm_add_ps (sy, _mm_load_ps (L->dsy + b)));
            }
            if (nm == 1) x = _mm_mul_ps (x, _mm_add_ps (_mm_sub_ps (one, net), _mm_mul_ps (_mm_mul_ps (net, nbv), two)));
            else if (nm == 2) x = tanh4 (_mm_mul_ps (_mm_add_ps (one, _mm_mul_ps (net, _mm_set1_ps (4.f))), _mm_add_ps (x, _mm_mul_ps (net, nbv))));
            // the fold: sin (g x), antiderivative anti-aliased. (cos (g x1) - cos (g x)) / (g (x - x1)) written as
            // sin (g (x + x1) / 2) * sinc (g (x - x1) / 2): no cancellation when the wave barely moves, and both ends
            // with this sample's g (the cosine kept from the last sample had the last g: while the fold moved, a
            // nearly flat wave divided their difference by almost nothing and spiked)
            if (foldOn[g])
            {
                const __m128 fg = _mm_load_ps (L->fg + b);
                const __m128 x1 = _mm_load_ps (L->x1 + b);
                __m128 sm, cm, su, cu;
                sincos4 (_mm_mul_ps (fg, _mm_mul_ps (_mm_add_ps (x, x1), half)), sm, cm);
                const __m128 u = _mm_mul_ps (fg, _mm_mul_ps (_mm_sub_ps (x, x1), half));
                const __m128 u2 = _mm_mul_ps (u, u);
                __m128 sinc;
                if (_mm_movemask_ps (_mm_cmpgt_ps (u2, _mm_set1_ps (0.25f))) == 0)
                {
                    // small steps (most of the time): the series, good to a few millionths
                    sinc = _mm_add_ps (one, _mm_mul_ps (u2, _mm_add_ps (_mm_set1_ps (-1.f / 6.f), _mm_mul_ps (u2, _mm_set1_ps (1.f / 120.f)))));
                }
                else
                {
                    sincos4 (u, su, cu);
                    const __m128 big = _mm_cmpgt_ps (abs4 (u), eps);
                    sinc = select (big, _mm_div_ps (su, select (big, u, one)), _mm_sub_ps (one, _mm_mul_ps (u2, _mm_set1_ps (1.f / 6.f))));
                }
                const __m128 folded = _mm_mul_ps (sm, sinc);
                _mm_store_ps (L->x1 + b, x);
                const __m128 fm = _mm_load_ps (L->fmix + b);
                x = _mm_add_ps (x, _mm_mul_ps (_mm_sub_ps (folded, x), fm));
                _mm_store_ps (L->fg + b, _mm_add_ps (fg, _mm_load_ps (L->dfg + b)));
                _mm_store_ps (L->fmix + b, _mm_add_ps (fm, _mm_load_ps (L->dfmix + b)));
            }
            // noise: breath in place of some of the wave
            if (nzOn[g])
            {
                __m128i r = _mm_load_si128 ((const __m128i*) (L->rng + b));
                r = _mm_xor_si128 (r, _mm_slli_epi32 (r, 13));
                r = _mm_xor_si128 (r, _mm_srli_epi32 (r, 17));
                r = _mm_xor_si128 (r, _mm_slli_epi32 (r, 5));
                _mm_store_si128 ((__m128i*) (L->rng + b), r);
                const __m128 nzv = _mm_mul_ps (_mm_cvtepi32_ps (r), nzScale);
                const __m128 na = _mm_load_ps (L->nz + b);
                x = _mm_add_ps (_mm_mul_ps (x, _mm_sub_ps (one, _mm_mul_ps (na, half))), _mm_mul_ps (nzv, na));
                _mm_store_ps (L->nz + b, _mm_add_ps (na, _mm_load_ps (L->dnz + b)));
            }
            if (c.trig)
            {
                const __m128 e = _mm_load_ps (L->ex + b);
                x = _mm_mul_ps (x, e);
                _mm_store_ps (L->ex + b, _mm_add_ps (e, _mm_load_ps (L->dex + b)));
            }
            __m128 y;
            if (formant)
            {
                y = _mm_setzero_ps();
                for (int f = 0; f < 3; ++f)
                {
                    const __m128 a1 = _mm_load_ps (L->fa1[f] + b), a2 = _mm_load_ps (L->fa2[f] + b), a3 = _mm_load_ps (L->fa3[f] + b);
                    const __m128 z1 = _mm_load_ps (L->fz1[f] + b), z2 = _mm_load_ps (L->fz2[f] + b);
                    const __m128 v3 = _mm_sub_ps (x, z2);
                    const __m128 v1 = _mm_add_ps (_mm_mul_ps (a1, z1), _mm_mul_ps (a2, v3));
                    const __m128 v2 = _mm_add_ps (z2, _mm_add_ps (_mm_mul_ps (a2, z1), _mm_mul_ps (a3, v3)));
                    _mm_store_ps (L->fz1[f] + b, _mm_sub_ps (_mm_mul_ps (two, v1), z1));
                    _mm_store_ps (L->fz2[f] + b, _mm_sub_ps (_mm_mul_ps (two, v2), z2));
                    const __m128 gn = _mm_load_ps (L->fgn[f] + b);
                    y = _mm_add_ps (y, _mm_mul_ps (gn, v1));
                    _mm_store_ps (L->fa1[f] + b, _mm_add_ps (a1, _mm_load_ps (L->dfa1[f] + b)));
                    _mm_store_ps (L->fa2[f] + b, _mm_add_ps (a2, _mm_load_ps (L->dfa2[f] + b)));
                    _mm_store_ps (L->fa3[f] + b, _mm_add_ps (a3, _mm_load_ps (L->dfa3[f] + b)));
                    _mm_store_ps (L->fgn[f] + b, _mm_add_ps (gn, _mm_load_ps (L->dfgn[f] + b)));
                }
            }
            else y = L->fn != nullptr ? L->fn (&L->fs[g], x) : x;
            _mm_store_ps (cur + b, y);
            const __m128 gl = _mm_load_ps (L->gl + b), gr = _mm_load_ps (L->gr + b);
            accL = _mm_add_ps (accL, _mm_mul_ps (y, gl));
            accR = _mm_add_ps (accR, _mm_mul_ps (y, gr));
            {
                const __m128 fl = _mm_load_ps (L->fl + b), fr = _mm_load_ps (L->fr + b);
                if (farOn) { accFL = _mm_add_ps (accFL, _mm_mul_ps (y, fl)); accFR = _mm_add_ps (accFR, _mm_mul_ps (y, fr)); }
                _mm_store_ps (L->fl + b, _mm_add_ps (fl, _mm_load_ps (L->dfl + b)));
                _mm_store_ps (L->fr + b, _mm_add_ps (fr, _mm_load_ps (L->dfr + b)));
            }
            if (placeOn)
                for (int q = 0; q < 4; ++q)
                {
                    const __m128 pg = _mm_load_ps (L->pg[q] + b);
                    accP[q] = _mm_add_ps (accP[q], _mm_mul_ps (y, pg));
                    _mm_store_ps (L->pg[q] + b, _mm_add_ps (pg, _mm_load_ps (L->dpg[q] + b)));
                }
            _mm_store_ps (L->gl + b, _mm_add_ps (gl, _mm_load_ps (L->dgl + b)));
            _mm_store_ps (L->gr + b, _mm_add_ps (gr, _mm_load_ps (L->dgr + b)));
            _mm_store_ps (L->net + b, _mm_add_ps (net, _mm_load_ps (L->dnet + b)));
            _mm_store_ps (L->phase + b, wrap01 (_mm_add_ps (ph, _mm_load_ps (L->inc + b))));
        }
        vL[s] = hsum (accL);
        vR[s] = hsum (accR);
        L->vFL[s] = hsum (accFL);
        L->vFR[s] = hsum (accFR);
        if (placeOn) for (int q = 0; q < 4; ++q) L->vP[q][s] = hsum (accP[q]);
        if (keepHist) std::memcpy (L->hist + (size_t) (((histAt + s) & (kCtl * 2 - 1)) * kMaxLanes), cur, sizeof (float) * (size_t) (groups * 4));
        std::swap (prev, cur);
    }
    histAt = (histAt + nS) & (kCtl * 2 - 1);
    if (blend && ! smpOn)
    {
        // back to the wave alone: exactly, once the recording has faded
        bool left = false;
        for (int i = 0; i < groups * 4; ++i) { if (L->sm[i] < 1.0e-4f && L->sy[i] > 0.9999f) { L->sm[i] = 0.f; L->sy[i] = 1.f; } else left = true; }
        blending = left;
    }
    else blending = smpOn;
    if (prev != L->outA) std::memcpy (L->outA, prev, sizeof (float) * (size_t) (groups * 4));
    for (int s = 0; s < nS; ++s) { outL[s] += vL[s]; outR[s] += vR[s]; }
    if (farOn) for (int s = 0; s < nS; ++s) { farL[s] += L->vFL[s]; farR[s] += L->vFR[s]; }
    if (placeOn) for (int q = 0; q < 4; ++q) if (place[q] != nullptr) for (int s = 0; s < nS; ++s) place[q][s] += L->vP[q][s];

    // the rain hears every note on its own
    if (cap >= 0 && c.rain != nullptr)
    {
        float mono[kCtl];
        for (int s = 0; s < c.m; ++s)
        {
            float m = 0.f;
            for (int k = 0; k < c.os; ++k) m += vL[s * c.os + k] + vR[s * c.os + k];
            mono[s] = m * (0.5f / (float) c.os) / std::max (0.05f, velGain);
        }
        // a full recording is let go: its place may go to another note, which this voice must not write into
        if (! c.rain->write (cap, mono, c.m)) cap = -1;
    }

    fresh = jump = false;
    ++block;
    age += dt;
    if (released) relAge += dt;
    // poly legato: taken over, faded out and let go: done
    const bool handedOut = handedFor >= 0.f && released && legDuck <= 1.0e-3f && legDuckTarget <= 0.f;
    if (ending || handedOut)
    {
        active = false;
        if (cap >= 0 && c.rain != nullptr) { c.rain->end (cap); cap = -1; }
    }
}

void Voice::fillView (VoiceView& v) const noexcept
{
    v.note = note; v.nodes = nodesNow; v.amp = amp.v; v.env2 = env2.v; v.env3 = env3.v; v.fenv = fenv.v; v.released = released;
    v.vel = vel; v.age = age; v.relAge = relAge; v.stage = amp.stage;
    for (int i = 0; i < nodesNow; ++i)
    {
        const auto& n = sw.n[(size_t) i];
        v.x[(size_t) i] = n.sx; v.y[(size_t) i] = n.sy; v.w[(size_t) i] = n.w; v.hit[(size_t) i] = hit[(size_t) i];
        v.pos[(size_t) i] = clamp01 (nv[NT::Pos][(size_t) i]);
        v.pitch[(size_t) i] = L->pitchOff[i];
        v.cut[(size_t) i] = clamp01 (nv[NT::Cut][(size_t) i]);
        v.level[(size_t) i] = L->level[i];
        v.drift[(size_t) i] = driftV[(size_t) i];
        v.nseq[(size_t) i] = nseqV[(size_t) i];
        v.smp[(size_t) i] = blending ? player.shownAt (i) : -1.f;
    }
    v.spinA = shapeNow.spinA; v.shape = shapeNow.shape; v.scale = shapeNow.scale; v.warp = shapeNow.warp; v.warpT = shapeNow.t; v.open = shapeNow.open;
}

void Voice::fillLaneValues (std::array<std::array<float, kMaxNodes>, kNodeTargets>& dst) const noexcept
{
    for (int t = 0; t < kNodeTargets; ++t)
        for (int i = 0; i < kMaxNodes; ++i) dst[(size_t) t][(size_t) i] = i < nodesNow ? clamp01 (nv[(size_t) t][(size_t) i]) : 0.f;
}
// the middle of the swarm (as heard), and where one node is: for the Observer's own movement
bool Voice::swarmCentre (float& x, float& y) const noexcept
{
    if (! active || nodesNow <= 0) return false;
    float sx = 0.f, sy = 0.f;
    for (int i = 0; i < nodesNow; ++i) { sx += sw.n[(size_t) i].sx; sy += sw.n[(size_t) i].sy; }
    x = sx / (float) nodesNow; y = sy / (float) nodesNow;
    return std::isfinite (x) && std::isfinite (y);
}
bool Voice::nodeAt (int i, float& x, float& y) const noexcept
{
    if (! active || i < 0 || i >= nodesNow) return false;
    x = sw.n[(size_t) i].sx; y = sw.n[(size_t) i].sy;
    return std::isfinite (x) && std::isfinite (y);
}
} // namespace mz
