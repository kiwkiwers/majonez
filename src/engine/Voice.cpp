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
// the per-node targets, in the order Voice::nv keeps them
constexpr int kNT[] = { P::Speed, P::Chaos, P::Position, P::Spread, P::Fine, P::Fm, P::Ratio, P::Net, P::Fold, P::Cutoff, P::Res };
enum NT { tSpeed, tChaos, tPos, tSpread, tFine, tFm, tRatio, tNet, tFold, tCut, tRes };
inline int nodeTargetOf (int p) noexcept
{
    for (int i = 0; i < (int) (sizeof (kNT) / sizeof (kNT[0])); ++i) if (kNT[i] == p) return i;
    return -1;
}
const ParamInfo* defs() noexcept { static const ParamInfo* d = synthParams().data(); return d; }
inline float real (int p, float n) noexcept { const auto& d = defs()[p]; return d.min + clamp01 (n) * (d.max - d.min); }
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
    alignas (16) float x1[kMaxLanes], c1[kMaxLanes], wf[kMaxLanes];
    alignas (16) float outA[kMaxLanes], outB[kMaxLanes];
    alignas (16) float tmp[4];
    alignas (16) float vL[kCtl * 2], vR[kCtl * 2];
    const float* ta[kMaxLanes];
    const float* tb[kMaxLanes];
    int nb[kMaxLanes];
    float pitchOff[kMaxLanes], level[kMaxLanes];
    sf::QuadFilterUnitState fs[kMaxLanes / 4];
    sf::FilterCoefficientMaker<> cm[kMaxLanes];
    sf::FilterUnitQFPtr fn = nullptr;
    void resetFilters (float sr, int blockLen) noexcept
    {
        for (auto& s : fs)
        {
            std::memset (&s, 0, sizeof (s));
            for (int i = 0; i < 4; ++i) { s.DB[i] = nullptr; s.active[i] = (int) 0xffffffff; s.WP[i] = 0; }
            s.sampleRate = sr; s.sampleRateInv = 1.f / sr;
        }
        for (auto& c : cm) { c.Reset(); c.setSampleRateAndBlockSize (sr, blockLen); }
    }
};

Voice::Voice() : L (std::make_unique<Lanes>()) {}
Voice::~Voice() = default;

void Voice::prepare (float srInt)
{
    // the filters' pitch table fills itself on first use, unguarded: fill it here, before voices run on several cores
    (void) sf::detail::BasicTuningProvider::twoToThe (0.f);
    L->resetFilters (srInt, kCtl);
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
    noteRnd = r.bi();
    lift = 0.f; bend = 0.f; pressure = 0.f; slideV = 0.f;
    if (! s.legato || ! active)
    {
        hit.fill (0.f); hitAtt.fill (0.f);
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
                L->x1[i] = 0.f; L->c1[i] = 1.f; L->wf[i] = 0.f;
                L->outA[i] = L->outB[i] = 0.f;
                L->ta[i] = L->tb[i] = Wavetable::get().table (0, 0);
                L->pitchOff[i] = 0.f; L->level[i] = 0.f;
            }
            lastFType = lastFSub = -1;    // the filters start clean
            amp.v = 0.f;
        }
        for (int i = 0; i < kMaxLanes; ++i) L->nb[i] = i;
        jump = ! stolen;
        env2.v = env3.v = 0.f;
        spinA = c.spinA;
        fresh = true;
        block = 0;
        gainNorm = 0.f;
        for (int l = 0; l < kNumLFOs; ++l) { lfoPh[(size_t) l] = 0.f; lfoHold[(size_t) l] = r.bi(); lfoPrev[(size_t) l] = r.bi(); }
    }
    amp.on(); env2.on(); env3.on();
    if (! s.legato || ! active) age = 0.f;
    relAge = 0.f;
    active = true; released = false;
    if (c.rain != nullptr && c.rain->inUse) cap = c.rain->begin (note, vel);
}

void Voice::retarget (int newNote, float v, int newId, bool retrigger) noexcept
{
    note = newNote; noteId = newId; pitchTarget = (float) newNote;
    if (retrigger) { vel = v; amp.on(); env2.on(); env3.on(); age = 0.f; }
    relAge = 0.f;
    released = false;
}

void Voice::release (float liftVel) noexcept
{
    if (released) return;
    released = true; lift = liftVel;
    amp.off(); env2.off(); env3.off();
}

void Voice::kill() noexcept
{
    active = false; released = true; amp.v = 0.f; amp.stage = 0;
}

float Voice::noteOffset (int i, float spread, float w, const BlockCtx& c) const noexcept
{
    float o = spread * 24.f * w * sw.n[(size_t) i].dir;
    if (c.snap == 1)
    {
        static const float H[] = { 0.f, 12.f, 19.02f, 24.f };
        const float a = std::abs (o);
        float b = 0.f;
        for (float x : H) if (std::abs (x - a) < std::abs (b - a)) b = x;
        o = o < 0.f ? -b : b;
    }
    else if (c.snap == 2)
    {
        if (std::abs (o) < 0.5f) return 0.f;
        const int t = (int) std::lround ((float) note + o);
        for (int d = 0; d < 12; ++d)
        {
            for (int sgn = -1; sgn <= 1; sgn += 2)
            {
                const int n = t + d * sgn;
                const int pc = ((n - c.root) % 12 + 12) % 12;
                if ((c.scaleMask >> pc) & 1) return (float) (n - note);
            }
        }
    }
    return o;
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

void Voice::render (const BlockCtx& c, float* outL, float* outR) noexcept
{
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
    for (int l = 0; l < kNumLFOs; ++l)
    {
        if (! c.lfoRetrig[(size_t) l]) continue;
        float& ph = lfoPh[(size_t) l];
        ph += c.lfoInc[(size_t) l];
        if (ph >= 1.f) { ph -= std::floor (ph); lfoPrev[(size_t) l] = lfoHold[(size_t) l]; lfoHold[(size_t) l] = hash32 ((uint32_t) (ord * 31 + block + l * 977)) * (2.f / 4294967296.f) - 1.f; }
        vs[Src::Lfo1 + l] = lfoValue (l, ph, c.lfoShape[(size_t) l]);
        vs[Src::Count + l] = lfoValue (l, ph + 0.25f - std::floor (ph + 0.25f), c.lfoShape[(size_t) l]);
    }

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
    if (c.trig) amp.step (dt, 0.003f, 0.05f, 1.f, tRel (V (P::Rel)));
    else amp.step (dt, tAtt (V (P::Att)), tDec (V (P::Dec)), V (P::Sus), tRel (V (P::Rel)));
    env2.step (dt, tAtt (V (P::E2A)), tDec (V (P::E2D)), V (P::E2S), tRel (V (P::E2R)));
    env3.step (dt, tAtt (V (P::E3A)), tDec (V (P::E3D)), V (P::E3S), tRel (V (P::E3R)));
    const bool ending = amp.stage == 0;

    // glide
    if (c.glide <= 0.0005f) pitch = pitchTarget;
    else pitch += (pitchTarget - pitch) * (1.f - std::exp (-dt * 3.f / c.glide));

    // ---------------------------------------------------------------- the Boundary and the swarm
    const float spin = V (P::Spin);
    if (c.spinSync) spinA += dt * c.spinHz * kTwoPi * (spin < 0.f ? -1.f : 1.f);
    else spinA += dt * spin * 1.3f;
    if (spinA > 1000.f || spinA < -1000.f) spinA = std::fmod (spinA, kTwoPi);
    shapeNow.shape = V (P::Shape); shapeNow.scale = V (P::Scale); shapeNow.warp = V (P::Warp);
    shapeNow.spinA = spinA; shapeNow.t = (float) std::fmod (c.time, 10000.0);

    // per-node targets: the knob and the voice's links, then the node's own sources
    for (int t = 0; t < kNodeTargets; ++t)
    {
        const float b = base[kNT[t]] + off[kNT[t]];
        std::fill (nv[(size_t) t].begin(), nv[(size_t) t].end(), b);
    }
    if (ls.nodeSourced)
    {
        const float sc = std::max (0.2f, shapeNow.scale);
        for (int k = 0; k < ls.nNode; ++k)
        {
            const auto& lk = ls.links[(size_t) ls.nodeLinks[(size_t) k]];
            if (srcKind (lk.src) != SrcKind::Node) continue;
            const int t = nodeTargetOf (lk.target);
            if (t < 0) continue;
            auto& dst = nv[(size_t) t];
            for (int i = 0; i < N; ++i)
            {
                const auto& nd = sw.n[(size_t) i];
                float s = 0.f;
                switch (lk.src)
                {
                    case Src::Field:   s = nd.w; break;
                    case Src::NodeX:   s = clampf (nd.x / sc, -1.f, 1.f); break;
                    case Src::NodeY:   s = clampf (nd.y / sc, -1.f, 1.f); break;
                    case Src::NodeRnd: s = nd.rnd; break;
                    case Src::Hit:     s = hit[(size_t) i]; break;
                    default: break;
                }
                dst[(size_t) i] += lk.apply (s);
            }
        }
    }
    for (int i = 0; i < N; ++i) { spd[(size_t) i] = clamp01 (nv[tSpeed][(size_t) i]); chs[(size_t) i] = clamp01 (nv[tChaos][(size_t) i]); }

    SwarmStep st;
    st.b = shapeNow;
    st.obsX = clamp01 (base[P::ObsX] + off[P::ObsX]); st.obsY = clamp01 (base[P::ObsY] + off[P::ObsY]);
    st.reach = V (P::Reach); st.ring = V (P::Ring);
    st.speed = spd.data(); st.chaos = chs.data(); st.speedHz = c.speedHz;
    st.dt = dt; st.time = (float) std::fmod (c.time, 10000.0);
    sw.step (st, N);
    if (fresh)
    {
        const float imp = V (P::Impact);
        if (imp > 0.001f) sw.kick (imp * (0.4f + vel) * 2.2f, N);
    }
    nodesNow = N;

    // hits: a node crossing the ring
    const float hitA = std::min (tAtt (V (P::Att)), 0.08f), hitD = tDec (V (P::Dec));
    const float hitK = std::exp (-dt * 4.6f / std::max (0.005f, hitD));
    for (int i = 0; i < N; ++i)
    {
        float& h = hit[(size_t) i];
        if (sw.n[(size_t) i].crossed && ! fresh) hitAtt[(size_t) i] = 1.f;
        if (hitAtt[(size_t) i] > 0.f) { h += dt / std::max (0.0005f, hitA); if (h >= 1.f) { h = 1.f; hitAtt[(size_t) i] = 0.f; } }
        else h *= hitK;
    }

    // nearest neighbours (for the network), every fourth block
    if ((block & 3) == 0 || fresh)
    {
        for (int i = 0; i < N; ++i)
        {
            float best = 1e9f; int bi = i;
            const float xi = sw.n[(size_t) i].x, yi = sw.n[(size_t) i].y;
            for (int j = 0; j < N; ++j)
            {
                if (j == i) continue;
                const float dx = sw.n[(size_t) j].x - xi, dy = sw.n[(size_t) j].y - yi, d = dx * dx + dy * dy;
                if (d < best) { best = d; bi = j; }
            }
            L->nb[i] = bi;
        }
    }

    // ---------------------------------------------------------------- the lanes for this block
    const float anchor = V (P::Anchor);
    const bool anchorOn = anchor > 0.001f;
    const int lanes = N + (anchorOn ? 1 : 0);
    const int groups = (lanes + 3) / 4;
    laneCount = lanes;
    if (c.fType != lastFType || c.fSub != lastFSub)
    {
        L->resetFilters (c.srInt, kCtl * c.os);
        L->fn = sf::GetCompensatedQFPtrFilterUnit<true> ((sf::FilterType) c.fType, (sf::FilterSubType) c.fSub);
        lastFType = c.fType; lastFSub = c.fSub;
    }
    const float focus = V (P::Focus);
    float sumsq = 0.f;
    for (int i = 0; i < N; ++i) { const float fgn = lerpf (1.f, sw.n[(size_t) i].w, focus) + 1e-3f; sumsq += fgn * fgn; }
    const float normT = 1.f / std::sqrt (std::max (sumsq, 0.01f));
    gainNorm = jump ? normT : gainNorm + (normT - gainNorm) * 0.35f;
    const float voiceGain = (ending ? 0.f : amp.v) * velGain * 0.5f;
    const float sus = V (P::Sus);
    const float invNS = 1.f / (float) nS;
    const float nyq = 0.45f * c.srInt;
    const auto& wt = Wavetable::get();
    const float scl = std::max (0.2f, shapeNow.scale);
    const float basePitch = pitch + bend + (float) c.octave * 12.f;

    for (int i = 0; i < groups * 4; ++i)
    {
        if (i >= lanes)
        {
            L->inc[i] = L->minc[i] = 0.f; L->dgl[i] = -L->gl[i] * invNS; L->dgr[i] = -L->gr[i] * invNS;
            L->dpm[i] = L->dnet[i] = L->dfg[i] = L->dfmix[i] = 0.f;
            continue;
        }
        const bool isAnchor = anchorOn && i == N;
        auto node = [&] (int t) { return isAnchor ? clamp01 (base[kNT[t]] + off[kNT[t]]) : clamp01 (nv[(size_t) t][(size_t) i]); };
        const float w = isAnchor ? 0.f : sw.n[(size_t) i].w;
        const float spread = node (tSpread);
        const float chaosR = node (tChaos);
        float semi = basePitch + real (P::Fine, node (tFine)) * 0.01f;
        float offS = 0.f;
        if (! isAnchor)
        {
            offS = noteOffset (i, spread, w, c);
            semi += offS + (1.5f + 8.f * chaosR) * sw.n[(size_t) i].det * 0.01f;
        }
        L->pitchOff[i] = offS;
        const float hz = clampf (midiHz (semi), 1.f, nyq);
        L->inc[i] = hz / c.srInt;
        const int mip = Wavetable::mipFor (hz, c.srInt);
        const float pos = real (P::Position, node (tPos));
        const int wa = std::min (Wavetable::kWaves - 2, (int) pos);
        L->wf[i] = pos - (float) wa;
        L->ta[i] = wt.table (wa, mip);
        L->tb[i] = wt.table (wa + 1, mip);
        const float fmA = node (tFm);
        const float pmT = fmA * fmA * 1.2f * std::min (1.f, 2500.f / hz);
        L->dpm[i] = jump ? 0.f : (pmT - L->pm[i]) * invNS;
        if (jump) L->pm[i] = pmT;
        L->minc[i] = std::min (0.49f, hz * real (P::Ratio, node (tRatio)) / c.srInt);
        const float netT = isAnchor ? 0.f : node (tNet);
        L->dnet[i] = jump ? 0.f : (netT - L->net[i]) * invNS;
        if (jump) L->net[i] = netT;
        const float fo = node (tFold);
        const float fgT = 1.5707963f * (1.f + 7.f * fo), fmT = std::min (1.f, fo * 4.f);
        L->dfg[i] = jump ? 0.f : (fgT - L->fg[i]) * invNS;
        L->dfmix[i] = jump ? 0.f : (fmT - L->fmix[i]) * invNS;
        if (jump) { L->fg[i] = fgT; L->fmix[i] = fmT; }
        // the filter
        if (L->fn != nullptr)
        {
            const int g = i >> 2, lane = i & 3;
            const float fc = std::min (cutoffHz (node (tCut)), nyq);
            auto& cm = L->cm[i];
            if (! jump) cm.updateCoefficients (L->fs[g], lane);
            cm.MakeCoeffs (12.f * std::log2 (fc / 440.f), clamp01 (node (tRes)) * 0.98f, (sf::FilterType) c.fType, (sf::FilterSubType) c.fSub, nullptr, false);
            cm.updateState (L->fs[g], lane);
        }
        // level and place
        float lvl;
        if (isAnchor) lvl = anchor * 0.8f;
        else
        {
            lvl = (lerpf (1.f, w, focus) + 1e-3f) * gainNorm;
            // trigger: only a few nodes sound at once, so each is a little louder (the swarm stays about as loud)
            if (c.trig) lvl *= (sus + (1.f - sus) * hit[(size_t) i]) * (1.f + 1.2f * (1.f - sus));
        }
        L->level[i] = lvl;
        const float px = isAnchor ? 0.f : clampf (sw.n[(size_t) i].x / scl, -1.f, 1.f) * 0.85f;
        const float th = (px + 1.f) * (kPi * 0.25f);
        const float gT = lvl * voiceGain;
        L->dgl[i] = (gT * std::cos (th) - L->gl[i]) * invNS;
        L->dgr[i] = (gT * std::sin (th) - L->gr[i]) * invNS;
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
    bool foldOn[kMaxLanes / 4], fmOn[kMaxLanes / 4];
    for (int g = 0; g < groups; ++g)
    {
        bool on = false, fm = false;
        for (int j = 0; j < 4; ++j)
        {
            on = on || L->fmix[g * 4 + j] > 0.f || L->dfmix[g * 4 + j] > 0.f;
            fm = fm || L->pm[g * 4 + j] > 0.f || L->dpm[g * 4 + j] != 0.f;
        }
        foldOn[g] = on; fmOn[g] = fm;
    }
    const __m128 one = _mm_set1_ps (1.f), half = _mm_set1_ps (0.5f), two = _mm_set1_ps (2.f), eps = _mm_set1_ps (1e-4f);
    const __m128 tsz = _mm_set1_ps ((float) Wavetable::kSize);
    for (int s = 0; s < nS; ++s)
    {
        __m128 accL = _mm_setzero_ps(), accR = _mm_setzero_ps();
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
            const __m128 fi = _mm_mul_ps (p, tsz);
            const __m128i ii = _mm_min_epi16 (_mm_cvttps_epi32 (fi), _mm_set1_epi32 (Wavetable::kSize - 1));
            alignas (16) float fr[4];
            alignas (16) int idx[4];
            _mm_store_ps (fr, _mm_sub_ps (fi, _mm_cvtepi32_ps (ii)));
            _mm_store_si128 ((__m128i*) idx, ii);
            alignas (16) float v[4];
            for (int j = 0; j < 4; ++j)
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
            if (nm == 1) x = _mm_mul_ps (x, _mm_add_ps (_mm_sub_ps (one, net), _mm_mul_ps (_mm_mul_ps (net, nbv), two)));
            else if (nm == 2) x = tanh4 (_mm_mul_ps (_mm_add_ps (one, _mm_mul_ps (net, _mm_set1_ps (4.f))), _mm_add_ps (x, _mm_mul_ps (net, nbv))));
            // the fold: sin (g x), antiderivative anti-aliased
            if (foldOn[g])
            {
                const __m128 fg = _mm_load_ps (L->fg + b);
                const __m128 x1 = _mm_load_ps (L->x1 + b), c1 = _mm_load_ps (L->c1 + b);
                __m128 sn, cc;
                sincos4 (_mm_mul_ps (fg, x), sn, cc);
                const __m128 dx = _mm_sub_ps (x, x1);
                const __m128 big = _mm_cmpgt_ps (abs4 (dx), eps);
                const __m128 safeDx = select (big, dx, one);
                const __m128 ad = _mm_div_ps (_mm_sub_ps (c1, cc), _mm_mul_ps (fg, safeDx));
                const __m128 folded = select (big, ad, sn);
                _mm_store_ps (L->x1 + b, x); _mm_store_ps (L->c1 + b, cc);
                const __m128 fm = _mm_load_ps (L->fmix + b);
                x = _mm_add_ps (x, _mm_mul_ps (_mm_sub_ps (folded, x), fm));
                _mm_store_ps (L->fg + b, _mm_add_ps (fg, _mm_load_ps (L->dfg + b)));
                _mm_store_ps (L->fmix + b, _mm_add_ps (fm, _mm_load_ps (L->dfmix + b)));
            }
            const __m128 y = L->fn != nullptr ? L->fn (&L->fs[g], x) : x;
            _mm_store_ps (cur + b, y);
            const __m128 gl = _mm_load_ps (L->gl + b), gr = _mm_load_ps (L->gr + b);
            accL = _mm_add_ps (accL, _mm_mul_ps (y, gl));
            accR = _mm_add_ps (accR, _mm_mul_ps (y, gr));
            _mm_store_ps (L->gl + b, _mm_add_ps (gl, _mm_load_ps (L->dgl + b)));
            _mm_store_ps (L->gr + b, _mm_add_ps (gr, _mm_load_ps (L->dgr + b)));
            _mm_store_ps (L->net + b, _mm_add_ps (net, _mm_load_ps (L->dnet + b)));
            _mm_store_ps (L->phase + b, wrap01 (_mm_add_ps (ph, _mm_load_ps (L->inc + b))));
        }
        vL[s] = hsum (accL);
        vR[s] = hsum (accR);
        std::swap (prev, cur);
    }
    if (prev != L->outA) std::memcpy (L->outA, prev, sizeof (float) * (size_t) (groups * 4));
    for (int s = 0; s < nS; ++s) { outL[s] += vL[s]; outR[s] += vR[s]; }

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
    if (ending)
    {
        active = false;
        if (cap >= 0 && c.rain != nullptr) { c.rain->end (cap); cap = -1; }
    }
}

void Voice::fillView (VoiceView& v) const noexcept
{
    v.note = note; v.nodes = nodesNow; v.amp = amp.v; v.env2 = env2.v; v.env3 = env3.v; v.released = released;
    v.vel = vel; v.age = age; v.relAge = relAge; v.stage = amp.stage;
    for (int i = 0; i < nodesNow; ++i)
    {
        const auto& n = sw.n[(size_t) i];
        v.x[(size_t) i] = n.x; v.y[(size_t) i] = n.y; v.w[(size_t) i] = n.w; v.hit[(size_t) i] = hit[(size_t) i];
        v.pos[(size_t) i] = real (P::Position, nv[tPos][(size_t) i]);
        v.pitch[(size_t) i] = L->pitchOff[i];
        v.cut[(size_t) i] = clamp01 (nv[tCut][(size_t) i]);
        v.level[(size_t) i] = L->level[i];
    }
    v.spinA = shapeNow.spinA; v.shape = shapeNow.shape; v.scale = shapeNow.scale; v.warp = shapeNow.warp; v.warpT = shapeNow.t;
}
} // namespace mz
