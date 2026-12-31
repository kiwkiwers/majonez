#include "Voice.h"
#include "Params.h"
#include "Rain.h"
#include "Simd.h"
#include "Wavetable.h"
#include "sst/filters.h"

#if defined (_MSC_VER) && ! defined (__clang__)
 #define MZ_NOINLINE __declspec (noinline)
#else
 #define MZ_NOINLINE __attribute__ ((noinline))
#endif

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
// one more random value of a node's own (0..1), that stays with it wherever its swarm goes
inline float ownOf (const Node& n, uint32_t which) noexcept
{
    return (float) (hash32 ((uint32_t) (n.phase0 * 16777216.f) ^ (which * 0x9E3779B9u)) >> 8) * (1.f / 16777216.f);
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

// ---------------------------------------------------------------- the faster inner rate for fm and fold
// Down by two: polyphase all-pass halfbands. The last step to the base rate is steep (flat to 20 kHz, 64 dB down from
// 28 kHz at 48), the first one has room (from 4 times to 2: 62 dB)
constexpr int kSteep = 4, kWide = 2;
constexpr float kSteepC[kSteep] = { 0.0919947f, 0.3171081f, 0.5844608f, 0.8541801f };
constexpr float kWideC[kWide] = { 0.1380250f, 0.5846833f };
template <int K> inline __m128 downBy2 (__m128* z, const float (&c)[K], __m128 first, __m128 second) noexcept
{
    __m128 v[2] = { second, first };
    for (int i = 0; i < K; ++i)
    {
        __m128& x = v[i & 1];
        const __m128 y = _mm_add_ps (_mm_mul_ps (_mm_sub_ps (x, z[i * 2 + 1]), _mm_set1_ps (c[i])), z[i * 2]);
        z[i * 2] = x; z[i * 2 + 1] = y;
        x = y;
    }
    return _mm_mul_ps (_mm_add_ps (v[0], v[1]), _mm_set1_ps (0.5f));
}
// four lanes of tables read at once, each at its own place, in a line between neighbouring samples
inline __m128 read4 (const float* const* t, const int* at, __m128 f) noexcept
{
    const __m128 z = _mm_setzero_ps();
    const __m128 a = _mm_loadh_pi (_mm_loadl_pi (z, (const __m64*) (t[0] + at[0])), (const __m64*) (t[1] + at[1]));
    const __m128 b = _mm_loadh_pi (_mm_loadl_pi (z, (const __m64*) (t[2] + at[2])), (const __m64*) (t[3] + at[3]));
    const __m128 v0 = _mm_shuffle_ps (a, b, _MM_SHUFFLE (2, 0, 2, 0)), v1 = _mm_shuffle_ps (a, b, _MM_SHUFFLE (3, 1, 3, 1));
    return _mm_add_ps (v0, _mm_mul_ps (_mm_sub_ps (v1, v0), f));
}
inline __m128 place4 (__m128 p, const float* size, const int* top, int* at) noexcept
{
    const __m128 fi = _mm_mul_ps (p, _mm_load_ps (size));
    const __m128i ii = _mm_min_epi16 (_mm_cvttps_epi32 (fi), _mm_load_si128 ((const __m128i*) top));
    _mm_store_si128 ((__m128i*) at, ii);
    return _mm_sub_ps (fi, _mm_cvtepi32_ps (ii));
}
}

void Voice::forEffects (float* g) const noexcept
{
    g[Src::Vel] = vel; g[Src::Lift] = lift;
    g[Src::Key] = clampf (((float) note - 60.f) / 48.f, -1.f, 1.f);
    g[Src::Press] = pressure; g[Src::Slide] = slideV; g[Src::Bend] = clampf (bendNorm, -1.f, 1.f);
    g[Src::NoteRnd] = noteRnd; g[Src::Pulse] = pulseNow;
    const int N = juce::jlimit (0, kMaxNodes, nodesNow);
    const float scX = shapeNow.halfX(), scY = shapeNow.halfY();
    float w = 0.f, x = 0.f, y = 0.f, rush = 0.f, flight = 0.f;
    for (int i = 0; i < N; ++i)
    {
        const auto& nd = sw.n[(size_t) i];
        rush += rushOf (nd.vr); flight += flightOf (std::max (0.f, nd.fly));
        w += nd.w; x += clampf (nd.sx / scX, -1.f, 1.f); y += clampf (nd.sy / scY, -1.f, 1.f);
    }
    const float inv = 1.f / (float) std::max (1, N);
    g[Src::Rush] = rush * inv; g[Src::Flight] = flight * inv;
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
    // refract. Soap: how far on in its cycle each lane's wave is read once more, and what keeps the two as strong as the one.
    // Prism: a lane's sound cut in two (a state variable filter): c0 of all of it, c1 of the high side, c2 of the middle
    alignas (16) float sp[kMaxLanes], dsp[kMaxLanes], sg[kMaxLanes], dsg[kMaxLanes];
    alignas (16) float cz1[kMaxLanes], cz2[kMaxLanes], ca1[kMaxLanes], ca2[kMaxLanes], ca3[kMaxLanes];
    alignas (16) float c0[kMaxLanes], c1[kMaxLanes], dc1[kMaxLanes], c2[kMaxLanes], dc2[kMaxLanes];
    // pool, mirrors: the pure tones, kGlints a node: phase, pitch, level (left, right; the far side; into the sends)
    static constexpr int kTones = kMaxNodes * kGlints;
    alignas (16) float tp[kTones], ti[kTones], tl[kTones], dtl[kTones], tr[kTones], dtr[kTones];
    alignas (16) float tfl[kTones], dtfl[kTones], tfr[kTones], dtfr[kTones], tpg[4][kTones], dtpg[4][kTones];
    float soapG[kMaxNodes];
    std::array<int, kMaxNodes> soapAt {};                  // soap on a recording: where its short echo is written
    // the recording: its samples for this block (a row of lanes a sample), how loud it and the wave are in each lane,
    // the fm on it (cycles), and what the nodes last put out (its network fm hears them one block late)
    alignas (16) float smp[kCtl * 2 * kMaxLanes], bend[kCtl * 2 * kMaxLanes], hist[kCtl * 2 * kMaxLanes];
    alignas (16) float sm[kMaxLanes], dsm[kMaxLanes], sy[kMaxLanes], dsy[kMaxLanes];
    float smpSemi[kMaxLanes], smpX[kMaxLanes], smpSpot[kMaxLanes];
    float hz[kMaxLanes], inL[kMaxLanes], inR[kMaxLanes];   // each node's pitch, its level in the mix (without the voice's own)
    int wa[kMaxLanes];                                     // and which frame of the table it reads
    alignas (16) float low[kMaxLanes];                     // what it puts out below 40 Hz
    alignas (16) float tsz[kMaxLanes];                          // samples per cycle of each lane's table level
    alignas (16) int32_t tmax[kMaxLanes];
    // fm and fold at a faster inner rate, a group of four at a time where it needs it: how many times, what it was before
    // (one fades into the other), the decimators' memory (two sets, for the fade), and the next softer level of the table
    int over[kMaxLanes / 4], overWas[kMaxLanes / 4], overSet[kMaxLanes / 4];
    __m128 down[kMaxLanes / 4][2][kSteep * 2 + kWide * 2];
    float reach[kMaxLanes], reachMin[kMaxLanes], side[kMaxLanes], tail[kMaxLanes], bright[kMaxLanes];
    const float* ta1[kMaxLanes]; const float* tb1[kMaxLanes]; const float* ta2[kMaxLanes]; const float* tb2[kMaxLanes];
    alignas (16) float tsz1[kMaxLanes], tsz2[kMaxLanes], soft[kMaxLanes], nbWas[kMaxLanes], x1was[kMaxLanes];
    alignas (16) int32_t tmax1[kMaxLanes], tmax2[kMaxLanes];
    // the second table: how much of each lane is the first (w1) and the second (w2), and the second's frames, as the first's
    alignas (16) float w1[kMaxLanes], dw1[kMaxLanes], w2[kMaxLanes], dw2[kMaxLanes], wfB[kMaxLanes];
    int waB[kMaxLanes];
    float alike[kMaxLanes];                                // how alike the two are there (the mean of their product)
    const float* tc[kMaxLanes]; const float* td[kMaxLanes];
    const float* tc1[kMaxLanes]; const float* td1[kMaxLanes]; const float* tc2[kMaxLanes]; const float* td2[kMaxLanes];
    const float* qc1[kMaxLanes]; const float* qd1[kMaxLanes]; const float* qc2[kMaxLanes]; const float* qd2[kMaxLanes];
    // the network's drive: how much of the neighbour's tone goes in, and what brings the driven node back to its own level
    alignas (16) float drT[kMaxLanes], ddrT[kMaxLanes], drC[kMaxLanes], ddrC[kMaxLanes];
    // soft: how far down the table's levels, and what that costs in strength (made up). Its frames a quarter turn on (for
    // the fm that bends every harmonic alike)
    float lev[kMaxLanes];
    // the network's fm: whose tone bends each node (from one neighbour to the next in a few hundredths of a second)
    int nbUse[kMaxLanes], nbOld[kMaxLanes];
    alignas (16) float nbT[kMaxLanes], dnbT[kMaxLanes], nbInc[kMaxLanes], nbIncOld[kMaxLanes];
    alignas (16) float make[kMaxLanes];
    const float* qa1[kMaxLanes]; const float* qb1[kMaxLanes]; const float* qa2[kMaxLanes]; const float* qb2[kMaxLanes];
    __m128 turnS[kMaxLanes / 4][4], turnC[kMaxLanes / 4][4], turnS2[kMaxLanes / 4][4], turnC2[kMaxLanes / 4][4];      // the modulator from this sample to each place inside it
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
    void hush (int i) noexcept
    {
        gl[i] = gr[i] = dgl[i] = dgr[i] = fl[i] = fr[i] = dfl[i] = dfr[i] = 0.f;
        for (int q = 0; q < 4; ++q) pg[q][i] = dpg[q][i] = 0.f;
    }
    // soap: the wave read again further on in its cycle, and the two together (long: the way fm and the softer levels of the
    // table are read; turned: a quarter turn on). A function of its own, so that the usual way stays as quick as it is
    MZ_NOINLINE __m128 further (int b, __m128 at0, __m128 first, bool morph, bool two, bool longWay, bool turned) const noexcept
    {
        alignas (16) int at[4];
        const __m128 q = wrap01 (_mm_add_ps (at0, _mm_load_ps (sp + b)));
        auto look = [&] (const float* const* A, const float* const* B, const float* const* C, const float* const* D, __m128 f) noexcept
        {
            __m128 v = read4 (A + b, at, f);
            if (morph) v = _mm_add_ps (v, _mm_mul_ps (_mm_sub_ps (read4 (B + b, at, f), v), _mm_load_ps (wf + b)));
            if (two)
            {
                const __m128 u = read4 (C + b, at, f);
                v = _mm_add_ps (_mm_mul_ps (v, _mm_load_ps (w1 + b)), _mm_mul_ps (_mm_add_ps (u, _mm_mul_ps (_mm_sub_ps (read4 (D + b, at, f), u), _mm_load_ps (wfB + b))), _mm_load_ps (w2 + b)));
            }
            return v;
        };
        __m128 v;
        if (! longWay) { const __m128 f = place4 (q, tsz + b, tmax + b, at); v = look (ta, tb, tc, td, f); }
        else
        {
            __m128 f = place4 (q, tsz1 + b, tmax1 + b, at);
            v = turned ? look (qa1, qb1, qc1, qd1, f) : look (ta1, tb1, tc1, td1, f);
            f = place4 (q, tsz2 + b, tmax2 + b, at);
            v = _mm_add_ps (v, _mm_mul_ps (_mm_sub_ps (turned ? look (qa2, qb2, qc2, qd2, f) : look (ta2, tb2, tc2, td2, f), v), _mm_load_ps (soft + b)));
        }
        return _mm_mul_ps (_mm_add_ps (first, v), _mm_mul_ps (_mm_set1_ps (0.5f), _mm_load_ps (sg + b)));
    }
    // a lane goes on as another one is, but silent (a node's twin leaves it)
    void copyLane (int a, int b, bool combOn) noexcept
    {
        for (float* p : { phase, inc, mph, minc, pm, dpm, net, dnet, fg, dfg, fmix, dfmix, x1, x1was, wf, nz, dnz, ex, dex, outA, outB, sm, dsm, sy, dsy,
                          hz, low, w1, dw1, w2, dw2, wfB, alike, drT, ddrT, drC, ddrC, nbT, dnbT, nbInc, nbIncOld, nbWas, make, lev, soft, cz1, cz2 }) p[b] = p[a];
        for (int* p : { wa, waB, nb, nbUse, nbOld }) p[b] = p[a];
        hush (b);
        sp[b] = dsp[b] = 0.f; sg[b] = 1.f; dsg[b] = 0.f;
        for (int f = 0; f < 3; ++f)
            for (auto* p : { &fz1, &fz2, &fa1, &fa2, &fa3, &fgn, &dfa1, &dfa2, &dfa3, &dfgn }) (*p)[f][b] = (*p)[f][a];
        for (auto& set : down[b >> 2]) for (auto& z : set) reinterpret_cast<float*> (&z)[b & 3] = 0.f;
        auto& from = fs[a >> 2]; auto& to = fs[b >> 2];
        const int j = a & 3, k = b & 3;
        auto lane = [j, k] (__m128* t, const __m128* f, int n) { for (int i = 0; i < n; ++i) reinterpret_cast<float*> (t + i)[k] = reinterpret_cast<const float*> (f + i)[j]; };
        lane (to.C, from.C, sf::n_cm_coeffs); lane (to.dC, from.dC, sf::n_cm_coeffs); lane (to.R, from.R, sf::n_filter_registers);
        to.WP[k] = from.WP[j];
        if (combOn && to.DB[k] != nullptr) std::memcpy (to.DB[k], from.DB[j], sizeof (float) * (size_t) kCombLen);
        cm[b] = cm[a];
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
    unsplit();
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
                L->x1[i] = 0.f; L->wf[i] = 0.f; L->low[i] = 0.f; L->nbWas[i] = 0.f;
                L->nz[i] = L->dnz[i] = 0.f;
                L->ex[i] = 1.f; L->dex[i] = 0.f;
                L->outA[i] = L->outB[i] = 0.f;
                L->sm[i] = L->dsm[i] = L->dsy[i] = 0.f; L->sy[i] = 1.f;
                L->ta[i] = L->tb[i] = Wavetables::get()[0].frame (0, 0);
                L->tsz[i] = (float) WaveTable::kSize; L->tmax[i] = WaveTable::kSize - 1;
                L->pitchOff[i] = 0.f; L->level[i] = 0.f;
                L->w1[i] = 1.f; L->w2[i] = L->dw1[i] = L->dw2[i] = 0.f; L->alike[i] = 0.f;
                L->drT[i] = L->ddrT[i] = L->ddrC[i] = 0.f; L->drC[i] = 1.f;
                L->sp[i] = L->dsp[i] = L->dsg[i] = 0.f; L->sg[i] = 1.f;
                L->cz1[i] = L->cz2[i] = L->c1[i] = L->dc1[i] = L->c2[i] = L->dc2[i] = 0.f; L->c0[i] = 1.f;
            }
            unsplit(); L->soapAt.fill (-1);
            sprP.fill (0.f); sprV.fill (0.f);
            entering = false;
            for (auto& e : ampN) { e.v = 0.f; e.stage = 0; }
            life.fill (1.f); lifeUp.fill (false);
            lastFType = lastFSub = -1;    // the filters start clean
            amp.v = 0.f;
            std::memset (L->hist, 0, sizeof (L->hist));
            blending = false;
            evenG = 1.f;
        }
        evenE = evenA = evenT = 0.f;
        if (! stolen) for (int g = 0; g < kMaxLanes / 4; ++g) { L->over[g] = L->overWas[g] = 1; L->overSet[g] = 0; }
        for (int i = 0; i < kMaxLanes; ++i) { L->nb[i] = i; if (! stolen) { L->nbUse[i] = L->nbOld[i] = -1; L->nbT[i] = 1.f; L->dnbT[i] = 0.f; } }
        if (! stolen) tuned.fill (0.f);
        else for (int i = 0; i < kMaxNodes; ++i) lifeUp[(size_t) i] = life[(size_t) i] < 1.f;
        pending.fill (false);
        seqPh = 0.f;
        hitGain = 1.6f;
        jump = ! stolen;
        env2.v = env3.v = fenv.v = 0.f;
        for (auto& e : fenvN) { e.v = 0.f; e.stage = 0; }
        fmZ = 1.f; fmZN.fill (1.f);
        spinA = c.spinA;
        fresh = true;
        block = 0;
        gainNorm = 0.f;
        for (int l = 0; l < kNumLFOs; ++l) { lfoPh[(size_t) l] = 0.f; lfoHold[(size_t) l] = r.bi(); lfoPrev[(size_t) l] = r.bi(); }
    }
    if (s.legato && active)
    {
        // a new note in the swarm of one that was let go: its nodes are all there again, or come in again
        for (int i = 0; i < kMaxNodes; ++i) lifeUp[(size_t) i] = life[(size_t) i] < 1.f;
        if (! s.carryOn) enterAgain = true;
        else if (entering) for (int i = 0; i < kMaxNodes; ++i) if (entered[(size_t) i]) ampN[(size_t) i].on();
    }
    else enterAgain = false;
    knockAll = true;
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
    knockAll = true;
    if (retrigger)
    {
        vel = v; amp.on(); env2.on(); env3.on(); fenv.on(); fmZ = 1.f; fmZN.fill (1.f); smpAgain = true; age = 0.f;
        enterAgain = true;
        for (int i = 0; i < kMaxNodes; ++i) lifeUp[(size_t) i] = life[(size_t) i] < 1.f;
    }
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
    fenvN = old.fenvN; fenvHit = old.fenvHit; fmZ = old.fmZ; fmZN = old.fmZN; tuned = old.tuned;
    player.carryOn (old.player);
    // (its nodes still coming in go on doing so)
    entering = old.entering; placed = old.placed; since = old.since; turnAt = old.turnAt; entered = old.entered;
    if (entering)
        for (int i = 0; i < kMaxNodes; ++i)
        {
            ampN[(size_t) i].v = 0.f; ampN[(size_t) i].stage = entered[(size_t) i] ? 1 : 0;
            if (fenvN[(size_t) i].stage == 3) fenvN[(size_t) i].stage = 2;
        }
    for (int i = 0; i < kMaxLanes; ++i) { L->phase[i] = old.L->phase[i]; L->mph[i] = old.L->mph[i]; }
    // (its nodes as split as they were, and as far out on their springs)
    twin = old.twin; copies = old.copies; split = old.split; slotOf = old.slotOf; nodeOf = old.nodeOf; leaving = old.leaving;
    refNow = old.refNow; twinGroups = old.twinGroups;
    std::memcpy (L->tp, old.L->tp, sizeof (L->tp));
    sprP = old.sprP; sprV = old.sprV;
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
    entering = false;
}

bool Voice::sounding() const noexcept
{
    for (const auto& e : ampN) if (e.stage != 0) return true;
    return false;
}

float Voice::loudest() const noexcept
{
    float v = 0.f;
    for (const auto& e : ampN) v = std::max (v, e.v);
    return v;
}

// node start: who comes in when, from where the nodes are as the note begins
void Voice::placeNodes (const BlockCtx& c, int N) noexcept
{
    turnAt.fill (0.f);
    if (c.startBy >= 5) { std::fill (turnAt.begin(), turnAt.begin() + N, 1.f); return; }
    if (N < 2) return;
    std::array<float, kMaxNodes> key {};
    std::array<int, kMaxNodes> order {};
    for (int i = 0; i < N; ++i)
    {
        const auto& nd = sw.n[(size_t) i];
        order[(size_t) i] = i;
        float k;
        if (c.startBy == 4) k = (float) (hash32 (seedNow ^ ((uint32_t) i * 0x9E3779B9u)) >> 8) * (1.f / 16777216.f);
        else if (c.startBy >= 2) k = c.startBy == 2 ? nd.od : -nd.od;
        else
        {
            float tune = real (P::Tune, nv[NT::Tune][(size_t) i]);
            if (c.tuneSteps) tune = std::round (tune);
            k = noteOffset (i, clamp01 (nv[NT::Spread][(size_t) i]), clamp01 (nv[NT::SpreadDn][(size_t) i]), nd.w, tune, c)
              + 0.01f * real (P::Fine, nv[NT::Fine][(size_t) i]) + 0.6f * clamp01 (nv[NT::Detune][(size_t) i]) * nd.det;
            if (c.startBy == 1) k = -k;
        }
        key[(size_t) i] = k;
    }
    std::sort (order.begin(), order.begin() + N, [&key] (int a, int b) { return key[(size_t) a] < key[(size_t) b] || (key[(size_t) a] == key[(size_t) b] && a < b); });
    const float lo = key[(size_t) order[0]], hi = key[(size_t) order[(size_t) (N - 1)]];
    // (evenly, one after another; by chance: at any moment, the first at once and the last at the end)
    for (int r = 0; r < N; ++r)
        turnAt[(size_t) order[(size_t) r]] = c.startBy == 4 ? (key[(size_t) order[(size_t) r]] - lo) / std::max (1.0e-6f, hi - lo) : (float) r / (float) (N - 1);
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

// where in its cycle each node of a new note starts. Nodes at one pitch add up or cancel by it, harmonic by harmonic, and
// drift through that as their tuning differs. Picked blind, the same key came out 4 dB apart from one time to the next.
// Here they join one at a time, loudest first, each trying a few places and keeping the one where every harmonic of all
// of them so far has the power it would have by chance on average, now and over the next half second
void Voice::settle (int lanes, const WaveTable& wt, const WaveTable& wt2, bool fmFirst) noexcept
{
    constexpr int kH = 4, kT = 6, kTry = 12, kPts = 32, kMaxC = 96;
    static constexpr float kWhen[kT] = { 0.f, 0.04f, 0.1f, 0.2f, 0.35f, 0.55f };
    static const auto turn = [] { std::array<std::array<float, 2>, kPts> t {}; for (int k = 0; k < kPts; ++k) t[(size_t) k] = { std::cos (2.f * kPi * (float) k / kPts), std::sin (2.f * kPi * (float) k / kPts) }; return t; }();
    static const auto spots = [] { std::array<std::array<std::array<float, 2>, kH>, kTry> t {}; for (int k = 0; k < kTry; ++k) for (int h = 0; h < kH; ++h) { const float a = 2.f * kPi * (float) (k * (h + 1)) / (float) kTry; t[(size_t) k][(size_t) h] = { std::cos (a), std::sin (a) }; } return t; }();
    if (lanes < 2) return;
    int order[kMaxLanes];
    float loud[kMaxLanes], top = 0.f;
    for (int i = 0; i < lanes; ++i) { order[i] = i; loud[i] = L->inL[i] * L->inL[i] + L->inR[i] * L->inR[i]; top = std::max (top, loud[i]); }
    if (top <= 1.0e-12f) return;
    std::sort (order, order + lanes, [&] (int a, int b) { return loud[a] > loud[b] || (loud[a] == loud[b] && a < b); });
    // the pitches where something meets: within a semitone of each other
    float cHz[kMaxC], cE[kMaxC];
    float cs[kMaxC][kT][4];                                  // left (re, im), right (re, im)
    int nC = 0;
    for (int o = 0; o < lanes; ++o)
    {
        const int i = order[o];
        if (loud[i] < top * 1.0e-4f) break;
        // one cycle of its wave as it will sound (fm and fold and all), and its first harmonics
        const int m = std::max (std::max (6, WaveTable::mipFor (L->hz[i], 48000.f)), (int) (L->lev[i] + 0.5f));
        const float* A = wt.frame (L->wa[i], m);
        const float* B = wt.frame (std::min (wt.frames() - 1, L->wa[i] + 1), m);
        const float size = (float) WaveTable::sizeOf (m), ratio = L->inc[i] > 0.f ? L->minc[i] / L->inc[i] : 1.f;
        const float *Aq = wt.turned (L->wa[i], m), *Bq = wt.turned (std::min (wt.frames() - 1, L->wa[i] + 1), m);
        const bool two = L->w2[i] != 0.f;                    // (some of it from the second table)
        const float *C = A, *D = B, *Cq = Aq, *Dq = Bq;
        const float w1 = L->w1[i], w2 = L->w2[i], wfB = L->wfB[i];
        if (two) { const int b2 = std::min (wt2.frames() - 1, L->waB[i] + 1); C = wt2.frame (L->waB[i], m); D = wt2.frame (b2, m); Cq = wt2.turned (L->waB[i], m); Dq = wt2.turned (b2, m); }
        const float bend = fmFirst ? L->pm[i] : L->pm[i] * kFmBite, spin = fmFirst ? 0.f : L->pm[i] * (1.f - kFmBite) * 2.f * kPi;
        const float fg = L->fg[i], fm = L->fmix[i], wf = L->wf[i];
        float hr[kH] = {}, hi[kH] = {};
        for (int k = 0; k < kPts; ++k)
        {
            float ph = L->phase[i] + (float) k / (float) kPts;
            const float mod = L->pm[i] > 1.0e-4f ? std::sin (2.f * kPi * (L->mph[i] + ratio * (float) k / (float) kPts)) : 0.f;
            ph += bend * mod;
            ph -= std::floor (ph);
            const int at = std::min (WaveTable::sizeOf (m) - 1, (int) (ph * size));
            float x = A[at] + (B[at] - A[at]) * wf;
            if (two) x = x * w1 + (C[at] + (D[at] - C[at]) * wfB) * w2;
            if (spin > 0.f)
            {
                float t = Aq[at] + (Bq[at] - Aq[at]) * wf;
                if (two) t = t * w1 + (Cq[at] + (Dq[at] - Cq[at]) * wfB) * w2;
                x = x * std::cos (spin * mod) - t * std::sin (spin * mod);
            }
            x *= L->make[i];
            if (fm > 0.f) x += (std::sin (fg * x) - x) * fm;
            for (int h = 0; h < kH; ++h) { const auto& t = turn[(size_t) ((k * (h + 1)) & (kPts - 1))]; hr[h] += x * t[0]; hi[h] -= x * t[1]; }
        }
        // where each of them falls, what is there already, and what it would add
        int cl[kH];
        float cost0[kH][kT], qr[kH][kT], qi[kH][kT], want[kH], zr[kH][kT], zi[kH][kT], ca[kT], sa[kT], ct[kT], st[kT];
        for (int t = 0; t < kT; ++t)
        {
            const float x = L->hz[i] * kWhen[t], a = 2.f * kPi * (x - std::floor (x));
            ca[t] = ct[t] = std::cos (a); sa[t] = st[t] = std::sin (a);
        }
        for (int h = 0; h < kH; ++h)
        {
            if (h > 0) for (int t = 0; t < kT; ++t) { const float x = ct[t] * ca[t] - st[t] * sa[t]; st[t] = st[t] * ca[t] + ct[t] * sa[t]; ct[t] = x; }
            hr[h] *= 2.f / (float) kPts; hi[h] *= 2.f / (float) kPts;
            const float f = L->hz[i] * (float) (h + 1);
            int c = 0;
            while (c < nC && ! (f < cHz[c] * 1.03f && f > cHz[c] * 0.97f)) ++c;
            if (c == nC && nC < kMaxC) { ++nC; cHz[c] = f; cE[c] = 1.0e-9f; for (auto& t : cs[c]) for (auto& v : t) v = 0.f; }
            cl[h] = c < nC ? c : -1;
            if (cl[h] < 0) continue;
            const float pw = (hr[h] * hr[h] + hi[h] * hi[h]) * loud[i];
            want[h] = cE[c] + pw;
            for (int t = 0; t < kT; ++t)
            {
                zr[h][t] = hr[h] * ct[t] - hi[h] * st[t]; zi[h][t] = hr[h] * st[t] + hi[h] * ct[t];
                const float* v = cs[c][t];
                const float sr = L->inL[i] * v[0] + L->inR[i] * v[2], si = L->inL[i] * v[1] + L->inR[i] * v[3];
                // |s + z e^ja|^2 = |s|^2 + |z|^2 + 2 Re (conj (s) z e^ja)
                qr[h][t] = 2.f * (sr * zr[h][t] + si * zi[h][t]); qi[h][t] = 2.f * (sr * zi[h][t] - si * zr[h][t]);
                cost0[h][t] = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3] + pw - want[h];
            }
        }
        int best = 0;
        float bestCost = 1.0e30f;
        for (int k = 0; k < kTry && o > 0; ++k)
        {
            float cost = 0.f;
            for (int h = 0; h < kH; ++h)
            {
                if (cl[h] < 0) continue;
                const auto& z = spots[(size_t) k][(size_t) h];
                float d = 0.f;
                for (int t = 0; t < kT; ++t) { const float e = cost0[h][t] + qr[h][t] * z[0] - qi[h][t] * z[1]; d += e * e; }
                cost += d / want[h];
            }
            if (cost < bestCost) { bestCost = cost; best = k; }
        }
        // the whole node is moved in time, its modulator with it: its own wave stays as it was
        const float by = (float) best / (float) kTry;
        L->phase[i] += by; L->phase[i] -= std::floor (L->phase[i]);
        L->mph[i] += by * ratio; L->mph[i] -= std::floor (L->mph[i]);
        for (int h = 0; h < kH; ++h)
        {
            if (cl[h] < 0) continue;
            cE[cl[h]] = want[h];
            const auto& z = spots[(size_t) best][(size_t) h];
            for (int t = 0; t < kT; ++t)
            {
                const float re = zr[h][t] * z[0] - zi[h][t] * z[1], im = zr[h][t] * z[1] + zi[h][t] * z[0];
                float* v = cs[cl[h]][t];
                v[0] += L->inL[i] * re; v[1] += L->inL[i] * im; v[2] += L->inR[i] * re; v[3] += L->inR[i] * im;
            }
        }
    }
}

void Voice::evenOut (float alone, float together, float dt) noexcept
{
    constexpr float kMemory = 1.2f, kTrust = 0.02f;           // seconds: how far back it looks, and before it is believed
    evenT = std::min (kMemory, evenT + dt);
    const float a = dt / evenT;
    evenE += (alone - evenE) * a; evenA += (together - evenA) * a;
    float want = 1.f;
    if (evenE > 1.0e-10f) want = std::sqrt (clampf (evenE * (evenT + kTrust) / (evenA * evenT + evenE * kTrust), 0.12f, 4.f));
    want = 1.f + (want - 1.f) * evenKeep;
    evenG += (want - evenG) * (1.f - std::exp (-dt / 0.03f));
}

// a node is hit: its envelope, its filter's, and the recording from its start
void Voice::strike (int i, float top, bool hitsOn) noexcept
{
    hitAtt[(size_t) i] = 1.f; hitTop[(size_t) i] = top;
    fenvN[(size_t) i].on(); fenvHit[(size_t) i] = top;
    fmZN[(size_t) i] = 1.f;
    if (life[(size_t) i] < 1.f) lifeUp[(size_t) i] = true;
    if (hitsOn) { player.strike (i); if (slotOf[(size_t) i] >= 0) player.strike (kTwin0 + slotOf[(size_t) i]); }
    if (springs) knock (i, top * (0.4f + 0.6f * vel), false);
}

// a knock: the node's pitch is thrown off (as a note begins: at once; while it sounds: it swings out) and wobbles back
void Voice::knock (int i, float hard, bool atOnce) noexcept
{
    const auto& nd = sw.n[(size_t) i];
    const float far = hard * (0.5f + 0.5f * ownOf (nd, 6)) * (nd.det < 0.f ? -1.f : 1.f);
    if (atOnce) { sprP[(size_t) i] = far; sprV[(size_t) i] = 0.f; }
    else sprV[(size_t) i] = clampf (sprV[(size_t) i] + 1.2f * far * kTwoPi * (2.5f + 4.f * ownOf (nd, 7)), -45.f, 45.f);
}

// ---------------------------------------------------------------- refract
void Voice::unsplit() noexcept
{
    twin.fill ({});
    for (auto& k : copies) k.fill ({});
    split.fill (0.f); slotOf.fill (-1); nodeOf.fill (-1);
    newSlot.fill (false); leaving.fill (false); glinting.fill (false);
    refNow = -1; twinGroups = 0; refOn = false;
    for (float* p : { L->tl, L->dtl, L->tr, L->dtr, L->tfl, L->dtfl, L->tfr, L->dtfr }) std::memset (p, 0, sizeof (L->tl));
    std::memset (L->tpg, 0, sizeof (L->tpg)); std::memset (L->dtpg, 0, sizeof (L->dtpg));
}

void Voice::takeSlot (int i, bool combOn) noexcept
{
    int k = 0;
    while (k < kMaxNodes - 1 && nodeOf[(size_t) k] >= 0) ++k;
    nodeOf[(size_t) k] = (int8_t) i; slotOf[(size_t) i] = (int8_t) k; newSlot[(size_t) i] = true;
    L->copyLane (i, kTwin0 + k, combOn);
    for (auto& t : nv) t[(size_t) (kTwin0 + k)] = t[(size_t) i];
    if (! jump) player.copyLane (i, kTwin0 + k);
}

void Voice::freeSlot (int i) noexcept
{
    const int k = slotOf[(size_t) i];
    leaving[(size_t) i] = false;
    if (k < 0) return;
    nodeOf[(size_t) k] = -1; slotOf[(size_t) i] = -1;
    L->hush (kTwin0 + k);
}

// how far each node is split now, and where its twin has got to: it circles its node, half of them the other way
void Voice::splitNodes (const BlockCtx& c, int N, float dist, float turn, bool combOn) noexcept
{
    bool any = false, wanted = false;
    for (int i = 0; i < kMaxNodes; ++i)
    {
        if (leaving[(size_t) i]) freeSlot (i);
        newSlot[(size_t) i] = false;
        any = any || split[(size_t) i] > 0.f || slotOf[(size_t) i] >= 0 || glinting[(size_t) i];
        wanted = wanted || (i < N && nv[NT::Refr][(size_t) i] > 0.0005f);
    }
    if (! any) refNow = c.refKind;
    const bool was = refOn;
    refOn = any || wanted;
    if (! refOn)
    {
        twinGroups = 0;
        // (whole again: the lanes as they are without it)
        if (was) for (int i = 0; i < kMaxLanes; ++i) { L->sp[i] = L->dsp[i] = L->dsg[i] = 0.f; L->sg[i] = L->c0[i] = 1.f; L->c1[i] = L->dc1[i] = L->c2[i] = L->dc2[i] = 0.f; }
        return;
    }
    const auto kind = (Refract) refNow;
    const bool changing = refNow != c.refKind;               // (another kind: they close first, then open again as that)
    const float dt = c.dt, k = jump ? 1.f : 1.f - std::exp (-dt / (changing ? 0.01f : 0.03f));
    const float rate = turn < 0.02f ? 0.f : kTwoPi * turnHz (turn) * dt * (kind == Refract::Prism ? 0.45f : 1.f);
    for (int i = 0; i < N; ++i)
    {
        const auto& nd = sw.n[(size_t) i];
        auto& t = twin[(size_t) i];
        float want = changing ? 0.f : clamp01 (nv[NT::Refr][(size_t) i]);
        // (soap: a little of the film further out too, or the bare nodes would hide the sweep of the rest)
        if (c.refNear) want *= splitNear (kind == Refract::Soap ? 0.25f + 0.72f * held[(size_t) i] : held[(size_t) i]);
        if (want < 0.003f) want = 0.f;
        float& a = split[(size_t) i];
        a += (want - a) * k;
        if (want <= 0.f && a < 1.0e-3f) a = 0.f;
        if (t.psi < 0.f) t.psi = ownOf (nd, 3) * kTwoPi;
        t.psi += rate * (0.65f + 0.7f * ownOf (nd, 4)) * (ownOf (nd, 5) < 0.5f ? -1.f : 1.f);
        t.psi -= kTwoPi * std::floor (t.psi / kTwoPi);
        const float cs = std::cos (t.psi), sn = std::sin (t.psi);
        if (kind == Refract::Mirrors)
        {
            // a trail of copies, each further out and later than the last
            static constexpr float kSlow[kGlints] = { 0.35f, 0.8f, 1.4f, 2.1f };
            for (int j = 0; j < kGlints; ++j)
            {
                auto& o = copies[(size_t) i][(size_t) j];
                o.amt += (a - o.amt) * (1.f - std::exp (-dt / (changing ? 0.01f : kSlow[j])));
                if (a <= 0.f && o.amt < 5.0e-4f) o.amt = 0.f;
                if (o.amt <= 0.f) { o.od = -1.f; continue; }
                const float D = dist * o.amt * (0.47f + 0.4f * (float) j), bend = 0.55f * (float) j;
                o.x = nd.sx + D * std::cos (t.psi + bend); o.y = nd.sy + D * std::sin (t.psi + bend);
                float od;
                const float w = sw.hears (o.x, o.y, od);
                if (o.od < 0.f) { o.vr = nd.vr; o.held = w; }
                else { o.vr += ((od - o.od) / dt - o.vr) * std::min (1.f, dt * 25.f); if (c.seeStep) o.held = w; }
                o.od = od;
            }
            t.there = a > 0.f;
            continue;
        }
        if (a <= 0.f) { t.there = false; if (slotOf[(size_t) i] >= 0) leaving[(size_t) i] = true; continue; }
        const float D = kind == Refract::Soap ? 0.f : dist * a;
        t.x = nd.sx + cs * D; t.y = nd.sy + sn * D;
        float od;
        const float w = sw.hears (t.x, t.y, od);
        if (! t.there || t.od < 0.f) { t.vr = nd.vr; t.held = w; }
        else { t.vr += ((od - t.od) / dt - t.vr) * std::min (1.f, dt * 25.f); if (c.seeStep) t.held = w; }
        t.od = od; t.there = true;
        if ((kind == Refract::Stones || kind == Refract::Prism) && slotOf[(size_t) i] < 0) takeSlot (i, combOn);
    }
    for (int i = N; i < kMaxNodes; ++i) { split[(size_t) i] = 0.f; twin[(size_t) i].there = false; if (slotOf[(size_t) i] >= 0) leaving[(size_t) i] = true; for (auto& o : copies[(size_t) i]) o.amt = 0.f; }
    twinGroups = 0;
    for (int s = 0; s < kMaxNodes; ++s) if (nodeOf[(size_t) s] >= 0) twinGroups = s / 4 + 1;
}

// the pool's and the mirrors' pure tones: which note each is now, and how loud
void Voice::shine (const BlockCtx& c, int N, const NodeOut* out, float level, float focus, float width, float up, float down, float twinkle, float overtones) noexcept
{
    const int nS = c.m * c.os;
    const float invNS = 1.f / (float) nS, dt = c.dt, scl = shapeNow.halfX();
    const bool pool = refNow == (int) Refract::Pool;
    const auto dopplerOf = [] (float amt, float vr) { return amt * 12.f * std::log2 (1.f + clampf (vr / 3.f, -0.6f, 2.f)); };
    for (int i = 0; i < kMaxNodes; ++i)
    {
        const float a = split[(size_t) i];
        bool alive = i < N && (pool ? a > 0.f : copies[(size_t) i][0].amt > 0.f || copies[(size_t) i][3].amt > 0.f);
        if (! alive && ! glinting[(size_t) i]) continue;
        const int b = i * kGlints;
        if (! glinting[(size_t) i])
            for (int j = 0; j < kGlints; ++j) L->ti[b + j] = 0.f;
        float gain[kGlints] = {}, x[kGlints] = {}, y[kGlints] = {}, heardOf[kGlints] = {};
        if (alive)
        {
            const auto& nd = sw.n[(size_t) i];
            const auto& o = out[i];
            auto& t = twin[(size_t) i];
            const auto fades = [&] (float& e, float to, bool now) { if (now) e = to; else e += (to - e) * (to > e ? up : down); return e; };
            const float at = (float) note + o.off;              // (the note it plays, without what bends it)
            if (pool)
            {
                // the twin is one overtone of the node. Which: about where the knob says, up to an octave either way by the angle
                // between the way to the Observer and the way to the twin; it flares up as the light gathers
                static constexpr int kP[] = { 2, 3, 4, 5, 6, 8, 9, 10, 12, 15, 16, 18, 20, 24, 25, 27, 30, 32, 36, 40, 45, 48, 54, 60, 64 };
                static constexpr int kN = (int) (sizeof (kP) / sizeof (kP[0]));
                static const auto lg = [] { std::array<float, 25> l {}; for (int k = 0; k < 25; ++k) l[(size_t) k] = std::log2 ((float) kP[k]); return l; }();
                static_assert (kN == 25, "");
                t.semi = o.semi - dopplerOf (std::min (1.f, o.dop + 0.08f * a), t.vr);
                const float hz = clampf (midiHz (t.semi), 1.f, 0.45f * c.srInt);
                const float ax = sw.obsX() - nd.sx, ay = sw.obsY() - nd.sy, al = std::hypot (ax, ay) + 1.0e-4f;
                const float want = std::log2 (overtones / hz) + (ax * std::cos (t.psi) + ay * std::sin (t.psi)) / al;
                const bool begins = ! glinting[(size_t) i];
                t.at = begins ? want : t.at + (want - t.at) * (1.f - std::exp (-dt / 0.055f));
                int lo = -1, hi = -1, order = -1;                // the two overtones it is between (on the scale: those that are in it)
                for (int k = 0; k < kN; ++k)
                {
                    if (c.snap == 2 && c.scaleMask != 0)
                    {
                        const int pc = (((int) std::lround (at + 12.f * lg[(size_t) k]) - c.root) % 12 + 12) % 12;
                        if (! ((c.scaleMask >> pc) & 1)) continue;
                    }
                    ++order;
                    if (lo < 0 || lg[(size_t) k] <= t.at) { lo = k; hi = -1; if (lg[(size_t) k] > t.at) break; }
                    else { hi = k; break; }
                }
                if (hi >= 0) --order;
                const float f = lo >= 0 && hi >= 0 ? clamp01 ((t.at - lg[(size_t) lo]) / (lg[(size_t) hi] - lg[(size_t) lo])) : 0.f;
                const float q = std::cos (1.7f * t.psi + ownOf (nd, 8) * kTwoPi + 1.3f * nd.od), flare = 0.05f / (0.05f + q * q);
                t.glow = flare;
                const float e = fades (t.heard, lerpf (1.f, t.held, focus) + 1.0e-3f, begins) * a * flare * 4.3f * o.gain;
                for (int j = 0; j < 2; ++j)
                {
                    const int which = lo < 0 ? 0 : (order & 1) == j ? lo : hi;      // (each of the two keeps its overtone as it comes and goes)
                    const float p = which >= 0 && lo >= 0 ? (float) kP[which] : t.part[(size_t) j];
                    float& now = t.part[(size_t) j];
                    const float g = lo < 0 || which < 0 ? 0.f : which == lo ? std::cos (f * kPi * 0.5f) : std::sin (f * kPi * 0.5f);
                    // (from one overtone to another: once it is silent)
                    const bool quiet = begins || now <= 0.f || std::abs (L->tl[b + j]) + std::abs (L->tr[b + j]) < 1.0e-6f;
                    if (now != p && quiet) now = p;
                    const float h = hz * std::max (1.f, now);
                    gain[j] = now == p ? e * g / std::sqrt (std::max (1.f, now)) * clamp01 ((13000.f - h) / 4000.f) : 0.f;
                    L->ti[b + j] = std::min (0.49f, h / c.srInt);
                    const float ph = t.ph * std::max (1.f, now);
                    L->tp[b + j] = ph - std::floor (ph);
                    x[j] = t.x; y[j] = t.y; heardOf[j] = t.held;
                }
                if (lo >= 0) t.semi = o.off + 12.f * (f < 0.5f || hi < 0 ? lg[(size_t) lo] : lg[(size_t) hi]);
                t.ph += hz / c.srInt * (float) nS; t.ph -= std::floor (t.ph);
            }
            else
            {
                // mirrors: octaves and a fifth, always high up (from C5 on), whatever is played
                static constexpr float kStep[kGlints] = { 0.f, 12.f, 19.f, 24.f }, kLoud[kGlints] = { 0.50f, 0.42f, 0.26f, 0.24f };
                if (t.up < 12.f || o.semi + t.up < 71.f || (o.semi + t.up >= 84.6f && t.up > 12.f)) t.up = 12.f * std::max (1.f, std::ceil ((72.f - std::round (o.semi)) / 12.f));
                for (int j = 0; j < kGlints; ++j)
                {
                    auto& m = copies[(size_t) i][(size_t) j];
                    float step = kStep[j];
                    if (j == 2 && c.snap == 2) step = (float) toScale (at + 19.f, c.root, c.scaleMask) - at;
                    const float semi = o.semi + t.up + step + 0.05f * (2.f * ownOf (nd, 9u + (uint32_t) j) - 1.f) - dopplerOf (0.3f * (o.dop + 0.085f), m.vr);
                    if (j == 0) t.semi = o.off + t.up;
                    const float hz = midiHz (std::min (semi, 140.f));
                    if (L->ti[b + j] <= 0.f) { L->tp[b + j] = ownOf (nd, 13u + (uint32_t) j); m.flick = 1.f; }
                    L->ti[b + j] = std::min (0.49f, hz / c.srInt);
                    // twinkle: the air before a star flickers for all that stand together, so the nodes of a note do in two groups
                    float fl = 1.f;
                    if (twinkle > 0.f)
                    {
                        const uint32_t gr = (uint32_t) note * 31u + (uint32_t) j * 5u + (uint32_t) (i & 1) * 3u;
                        const double beat = c.time * (6.2 + 0.9 * j) + (double) gr * 0.37;
                        const float q = (float) (hash32 ((uint32_t) (int64_t) std::floor (beat) * 0x9E3779B9u ^ gr * 0x85EBCA6Bu) >> 8) * (1.f / 16777216.f);
                        fl = lerpf (1.f, 1.3f * (0.10f + 2.6f * q * q * q), twinkle);
                    }
                    m.flick += (fl - m.flick) * (1.f - std::exp (-dt / 0.028f));
                    const float e = fades (m.heard, lerpf (1.f, m.held, focus) + 1.0e-3f, m.lit <= 0.f && L->tl[b + j] == 0.f && L->tr[b + j] == 0.f);
                    m.lit = m.amt * m.flick * clamp01 ((9500.f - hz) / 3500.f);
                    gain[j] = 0.72f * kLoud[j] * m.lit * e * o.gain;
                    x[j] = m.x; y[j] = m.y; heardOf[j] = m.held;
                }
            }
        }
        bool some = false;
        for (int j = 0; j < kGlints; ++j)
        {
            const float th = (clampf (clampf (x[j] / scl, -1.f, 1.f) * width + (alive ? out[i].pan : 0.f), -1.f, 1.f) + 1.f) * (kPi * 0.25f);
            const float g = gain[j] * level, l = g * std::cos (th), r = g * std::sin (th);
            float nearG = 1.f, farG = 0.f;
            if (c.salaDepth > 0.f) { const float f = c.salaDepth * (1.f - heardOf[j]); nearG = std::cos (f * kPi * 0.5f); farG = std::sin (f * kPi * 0.5f); }
            const int q = b + j;
            L->dtl[q] = (l * nearG - L->tl[q]) * invNS; L->dtr[q] = (r * nearG - L->tr[q]) * invNS;
            L->dtfl[q] = (l * farG - L->tfl[q]) * invNS; L->dtfr[q] = (r * farG - L->tfr[q]) * invNS;
            for (int k = 0; k < 2; ++k)
            {
                float cl = 0.f;
                if (c.place[(size_t) k] && g != 0.f)
                {
                    cl = clamp01 (1.f - std::hypot (x[j] - c.markX[(size_t) k], y[j] - c.markY[(size_t) k]) / kPlaceReach);
                    cl = cl * cl * (3.f - 2.f * cl);
                }
                L->dtpg[k * 2][q] = (l * cl - L->tpg[k * 2][q]) * invNS; L->dtpg[k * 2 + 1][q] = (r * cl - L->tpg[k * 2 + 1][q]) * invNS;
            }
            some = some || g > 1.0e-7f || L->tl[q] > 1.0e-7f || L->tr[q] > 1.0e-7f || L->tfl[q] > 1.0e-7f || L->tfr[q] > 1.0e-7f;
        }
        if (some || alive) glinting[(size_t) i] = true;
        else
        {
            glinting[(size_t) i] = false;
            for (int q = b; q < b + kGlints; ++q)
            {
                L->tl[q] = L->dtl[q] = L->tr[q] = L->dtr[q] = L->tfl[q] = L->dtfl[q] = L->tfr[q] = L->dtfr[q] = L->ti[q] = 0.f;
                for (int k = 0; k < 4; ++k) L->tpg[k][q] = L->dtpg[k][q] = 0.f;
            }
        }
    }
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
    // node start: do they come in one after another? (a note that took over from another carries on with the nodes it had)
    if ((fresh && legAttack < 0.f) || enterAgain)
    {
        const float knob = base[P::NodeStart] + off[P::NodeStart];
        bool apart = knob > 0.002f;
        if (ls.laneOn[NT::Start])
        {
            const auto& ln = ls.lanes[NT::Start];
            apart = false;
            for (int i = 0; i < N; ++i) apart = apart || base[P::NodeStart] + ln.offset[(size_t) i] + ln.depth[(size_t) i] * off[P::NodeStart] > 0.002f;
        }
        for (int k = 0; k < ls.nNode && ! apart; ++k)
        {
            const auto& lk = ls.links[(size_t) ls.nodeLinks[(size_t) k]];
            apart = lk.target == P::NodeStart && srcKind (lk.src) == SrcKind::Node;
        }
        if (apart && ! entering) for (auto& e : ampN) { e.v = jump ? 0.f : ampPrev; e.stage = 0; }
        else if (! apart && entering) amp.v = std::max (amp.v, loudest());
        entering = apart; placed = false; since = 0.f; entered.fill (false);
        enterAgain = false;
    }
    const bool each = c.trig || entering;                    // every node on its own: its filter's envelope, its fm's fade
    // the filter's own: opens (or closes) every node's filter as the note starts, less when you play softly. Through the
    // cutoff's node lane like everything that moves it (its depth: how much of it each node takes)
    const float fAmt = V (P::FEnvAmt), fA = tAtt (V (P::FEnvA)), fD = tDec (V (P::FEnvD)), fS = V (P::FEnvS);
    fenv.step (dt, fA, fD, fS, tRel (V (P::FEnvR)));
    const float fDepth = std::abs (fAmt) < 0.003f ? 0.f : fAmt * (1.f - clamp01 (base[P::FEnvVel]) * (1.f - vel));
    if (fDepth != 0.f && ! each) off[P::Cutoff] += fDepth * fenv.v;
    // the fm's fade: from the note's start, or each node's from its own hits
    const float fmFade = V (P::FmFade);
    const float fmZ0 = fmZ;
    const float fmK = fadeHeld (fmFade) ? 1.f : std::exp (-dt * 4.6f / fadeSec (fmFade));
    if (! fadeHeld (fmFade)) fmZ *= fmK;
    fmNow = fadeAt (fmFade, fmZ0);
    if (each) { float z = fadeHeld (fmFade) ? 1.f : 0.f; for (int i = 0; i < N; ++i) z = std::max (z, fmZN[(size_t) i]); fmNow = fadeAt (fmFade, z); }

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
    auto byKnob = [&] (int t) noexcept
    {
        const int p = kNodeTarget[t];
        auto& dst = nv[(size_t) t];
        if (ls.laneOn[(size_t) t])
        {
            const auto& ln = ls.lanes[(size_t) t];
            for (int i = 0; i < N; ++i) dst[(size_t) i] = base[p] + ln.offset[(size_t) i] + ln.depth[(size_t) i] * off[p];
        }
        else std::fill (dst.begin(), dst.begin() + N, base[p] + off[p]);
        for (int k = 0; k < twinGroups * 4; ++k) if (nodeOf[(size_t) k] >= 0) dst[(size_t) (kTwin0 + k)] = dst[(size_t) nodeOf[(size_t) k]];
    };
    auto byNodes = [&] (int only) noexcept
    {
        const float scX = shapeNow.halfX(), scY = shapeNow.halfY();
        for (int k = 0; k < ls.nNode; ++k)
        {
            const auto& lk = ls.links[(size_t) ls.nodeLinks[(size_t) k]];
            if (srcKind (lk.src) != SrcKind::Node) continue;
            const int t = nodeTargetOf (lk.target);
            if (t < 0 || (only >= 0 && t != only)) continue;
            auto& dst = nv[(size_t) t];
            const NodeLane* ln = ls.laneOn[(size_t) t] ? &ls.lanes[(size_t) t] : nullptr;
            for (int i = 0; i < N; ++i)
            {
                const auto& nd = sw.n[(size_t) i];
                float s = 0.f;
                switch (lk.src)
                {
                    case Src::Field:   s = held[(size_t) std::min (i, kMaxNodes - 1)]; break;
                    case Src::Rush:    s = rushOf (nd.vr); break;
                    case Src::Flight:  s = flightOf (std::max (0.f, nd.fly)); break;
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
                // (its twin hears of itself where it is)
                if (twinGroups > 0 && slotOf[(size_t) i] >= 0)
                {
                    const auto& tw = twin[(size_t) i];
                    if (lk.src == Src::Field) s = tw.held;
                    else if (lk.src == Src::Rush) s = rushOf (tw.vr);
                    else if (lk.src == Src::NodeX) s = clampf (tw.x / scX, -1.f, 1.f);
                    else if (lk.src == Src::NodeY) s = clampf (tw.y / scY, -1.f, 1.f);
                    const float a2 = lk.apply (s);
                    dst[(size_t) (kTwin0 + slotOf[(size_t) i])] += ln != nullptr ? a2 * ln->depth[(size_t) i] : a2;
                }
            }
        }
    };
    for (int t = 0; t < kNodeTargets; ++t) byKnob (t);
    if (ls.nodeSourced) byNodes (-1);
    // hits: each node's filter opens with its own hits, as far as each is strong (or as it comes in)
    if (fDepth != 0.f && each)
    {
        const float fR = c.trig ? 0.1f : tRel (V (P::FEnvR));
        const NodeLane* ln = ls.laneOn[NT::Cut] ? &ls.lanes[NT::Cut] : nullptr;
        for (int i = 0; i < N; ++i)
        {
            if (! c.trig && released && fenvN[(size_t) i].stage < 3) fenvN[(size_t) i].off();
            fenvN[(size_t) i].step (dt, fA, fD, fS, fR);
            const float more = fDepth * fenvN[(size_t) i].v * fenvHit[(size_t) i] * (ln != nullptr ? ln->depth[(size_t) i] : 1.f);
            nv[NT::Cut][(size_t) i] += more;
            if (slotOf[(size_t) i] >= 0) nv[NT::Cut][(size_t) (kTwin0 + slotOf[(size_t) i])] += more;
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

    // spring: is there one on any of them? (Without: all of them at rest)
    {
        const bool was = springs;
        springs = false;
        for (int i = 0; i < N && ! springs; ++i) springs = nv[NT::Spring][(size_t) i] > 0.004f;
        if (was && ! springs) { sprP.fill (0.f); sprV.fill (0.f); }
        const float hard = 0.4f + 0.6f * vel;
        if (springs && knockAll && ! entering) for (int i = 0; i < N; ++i) knock (i, hard, jump);
        knockAll = false;
        // (a bounce off the Boundary, as hard as it flew: one that only leans on the wall stays as it is. Where bounces are hits,
        // the hit does it)
        if (springs && c.hitsFrom != 1 && ! fresh)
            for (int i = 0; i < N; ++i)
            {
                const float hit = clamp01 (2.4f * (flightOf (std::max (0.f, sw.n[(size_t) i].fly)) - 0.12f));
                if (sw.n[(size_t) i].wall && hit > 0.f) knock (i, hard * hit, false);
            }
    }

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

    if (each && fmK < 1.f) for (int i = 0; i < N; ++i) if (! (hitAtt[(size_t) i] > 0.f && fmZN[(size_t) i] >= 1.f)) fmZN[(size_t) i] *= fmK;

    // node start: each comes in when its turn comes, with the note's own envelope from there; let go, those that haven't
    // come in don't. (One still sounding from the note before fades while it waits)
    if (entering)
    {
        if (! placed)
        {
            // (now it is known where they are, and what the Observer hears of them)
            if (fresh && ls.nodeSourced) { byKnob (NT::Start); byNodes (NT::Start); }
            placeNodes (c, N);
            placed = true;
        }
        else since += dt;
        const float eA = legAttack >= 0.f && age < legAttack ? attNow : tAtt (V (P::Att)), eD = c.trig ? 0.05f : tDec (V (P::Dec)), eS = c.trig ? 1.f : V (P::Sus);
        const float hush = std::exp (-dt * 4.6f / 0.02f);
        for (int i = 0; i < N; ++i)
        {
            auto& e = ampN[(size_t) i];
            if (! entered[(size_t) i])
            {
                if (! released && since >= tNodeStart (clamp01 (nv[NT::Start][(size_t) i])) * turnAt[(size_t) i] - 0.5f * dt)
                {
                    entered[(size_t) i] = true;
                    e.v *= life[(size_t) i]; life[(size_t) i] = 1.f; lifeUp[(size_t) i] = false;
                    e.on();
                    fmZN[(size_t) i] = 1.f;
                    if (springs) knock (i, 0.4f + 0.6f * vel, e.v < 1.0e-3f);
                    if (! c.trig) { fenvN[(size_t) i].on(); fenvHit[(size_t) i] = 1.f; if (since > 0.f) { player.strike (i); if (slotOf[(size_t) i] >= 0) player.strike (kTwin0 + slotOf[(size_t) i]); } }
                }
                else { e.stage = 0; e.v *= hush; }
            }
            if (entered[(size_t) i])
            {
                if (released && (e.stage == 1 || e.stage == 2)) e.off();
                e.step (dt, eA, eD, eS, relNow);
            }
        }
        for (int i = N; i < kMaxNodes; ++i) { ampN[(size_t) i].v = 0.f; ampN[(size_t) i].stage = 0; entered[(size_t) i] = false; }     // (fewer nodes now)
    }
    const bool ending = amp.stage == 0 && ! (entering && sounding());
    // node length: each dies away in its own time, the high ones sooner (two octaves up, in half the time)
    {
        bool dies = false;
        for (int i = 0; i < N && ! dies; ++i) dies = life[(size_t) i] < 1.f || ! lenHeld (nv[NT::Len][(size_t) i]);
        for (int i = 0; i < N && dies; ++i)
        {
            float& l = life[(size_t) i];
            const float v = clamp01 (nv[NT::Len][(size_t) i]);
            const bool rising = c.trig ? hitAtt[(size_t) i] > 0.f : entering ? ampN[(size_t) i].stage <= 1 : amp.stage == 1;
            if (lifeUp[(size_t) i])
            {
                l += dt / std::max (0.002f, c.trig ? hitA : attNow);
                if (l >= 1.f) { l = 1.f; lifeUp[(size_t) i] = false; }
            }
            else if (! rising && ! lenHeld (v))
            {
                const float own = clampf (L->pitchOff[i] * (-1.f / 24.f), -1.5f, 1.5f) + 1.2f * ownOf (sw.n[(size_t) i], 2) - 0.6f;
                l *= std::exp (-dt * 4.6f / (tNodeLen (v) * std::exp2 (own)));
                if (l < 1.0e-5f) l = 0.f;
            }
        }
    }

    if (springs)
        for (int i = 0; i < N; ++i)
        {
            const float f = kTwoPi * (2.5f + 4.f * ownOf (sw.n[(size_t) i], 7));
            float &p = sprP[(size_t) i], &q = sprV[(size_t) i];
            q += (-f * f * p - 0.24f * f * q) * dt; p += q * dt;
        }

    // the network's neighbours (the swarm finds them)
    for (int i = 0; i < N; ++i) L->nb[i] = sw.nb[(size_t) i];

    // ---------------------------------------------------------------- the lanes for this block
    const float anchor = V (P::Anchor);
    const bool anchorOn = anchor > 0.001f;
    const int lanes = N + (anchorOn ? 1 : 0);
    const int groups = (lanes + 3) / 4;
    for (int i = N; i < groups * 4; ++i) L->nb[i] = i;
    // how the network works now: 0 the first fm, 1 the first ring, 2 the first drive, 3 pull, 4 fm, 5 ring, 6 drive
    const int nm = c.netMode == 0 && ! c.netFirst ? 4 : c.netMode == 1 && ! c.ringFirst ? 5 : c.netMode == 2 && ! c.driveFirst ? 6 : c.netMode;
    if (nm >= 4)
        for (int i = 0; i < groups * 4; ++i)
        {
            L->dnbT[i] = 0.f; if (L->nbT[i] > 0.999f) L->nbT[i] = 1.f;
            if (L->nbUse[i] < 0 || L->nbUse[i] >= groups * 4 || jump) { L->nbUse[i] = L->nbOld[i] = L->nb[i]; L->nbT[i] = 1.f; }
            else if (L->nbT[i] >= 1.f && L->nbUse[i] != L->nb[i]) { L->nbOld[i] = L->nbUse[i]; L->nbUse[i] = L->nb[i]; L->nbT[i] = 0.f; }
            if (L->nbOld[i] >= groups * 4) L->nbOld[i] = L->nbUse[i];
            if (L->nbT[i] < 1.f) L->dnbT[i] = std::min (dt / 0.025f, 1.f - L->nbT[i]) / (float) nS;
        }
    laneCount = lanes;
    const bool formant = c.fType < 0;
    if (c.fType != lastFType || c.fSub != lastFSub)
    {
        const bool combOn = c.fType == sf::fut_comb_pos || c.fType == sf::fut_comb_neg;
        L->resetFilters (c.srInt, kCtl * c.os, combOn);
        L->fn = formant ? nullptr : sf::GetCompensatedQFPtrFilterUnit<true> ((sf::FilterType) c.fType, (sf::FilterSubType) c.fSub);
        lastFType = c.fType; lastFSub = c.fSub;
    }
    // refract: who is split, how far, where the twins are; and the groups of four that run in this block: the nodes', then the twins'
    splitNodes (c, N, V (P::RefDist), V (P::RefTurn), c.fType == sf::fut_comb_pos || c.fType == sf::fut_comb_neg);
    int gs[kMaxLanes / 4], nG = 0;
    for (int g = 0; g < groups; ++g) gs[nG++] = g;
    // (is a real lane there: one of the nodes, the anchor, or a twin)
    const auto live = [&] (int i) noexcept { return i < kTwin0 ? i < lanes : nodeOf[(size_t) (i - kTwin0)] >= 0 && nodeOf[(size_t) (i - kTwin0)] < N; };
    for (int k = 0; k < twinGroups; ++k)
    {
        const int g = kTwin0 / 4 + k;
        bool some = false;
        for (int i = g * 4; i < g * 4 + 4; ++i)
        {
            const int who = nodeOf[(size_t) (i - kTwin0)];
            some = some || (who >= 0 && who < N);              // (fewer nodes from here on: the twins of the rest stop as they do)
            L->nb[i] = who < 0 || who >= N || L->nb[who] == who ? i : L->nb[who];
        }
        if (some) gs[nG++] = g;
    }
    const auto refKind = refOn ? (Refract) refNow : Refract::Pool;
    const bool stonesOn = refOn && refKind == Refract::Stones, soapOn = refOn && refKind == Refract::Soap, prismOn = refOn && refKind == Refract::Prism;
    const bool tonesOn = refOn && (refKind == Refract::Pool || refKind == Refract::Mirrors);
    if (nm >= 4)
        for (int k = groups; k < nG; ++k)
            for (int i = gs[k] * 4; i < gs[k] * 4 + 4; ++i)
            {
                L->dnbT[i] = 0.f; if (L->nbT[i] > 0.999f) L->nbT[i] = 1.f;
                if (L->nbUse[i] < 0 || L->nbUse[i] >= groups * 4 || jump) { L->nbUse[i] = L->nbOld[i] = L->nb[i]; L->nbT[i] = 1.f; }
                else if (L->nbT[i] >= 1.f && L->nbUse[i] != L->nb[i]) { L->nbOld[i] = L->nbUse[i]; L->nbUse[i] = L->nb[i]; L->nbT[i] = 0.f; }
                if (L->nbOld[i] >= groups * 4) L->nbOld[i] = L->nbUse[i];
                if (L->nbT[i] < 1.f) L->dnbT[i] = std::min (dt / 0.025f, 1.f - L->nbT[i]) / (float) nS;
            }
    NodeOut nodeOut[kMaxNodes];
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
    const float plainGain = (ending ? 0.f : entering ? 1.f : amp.v) * velGain * 0.5f * legGain;     // (the pure tones' level: they take no part in the evening out)
    const float voiceGain = plainGain * evenG;
    const float sus = V (P::Sus);
    const float invNS = 1.f / (float) nS;
    const float nyq = 0.45f * c.srInt;
    const WaveTable& wt = c.table != nullptr ? *c.table : Wavetables::get()[0];
    const int nFrames = wt.frames();
    const WaveTable& wtB = c.table2 != nullptr ? *c.table2 : wt;
    const int nFramesB = wtB.frames();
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
    float recGain = 0.f, recBase = 0.f, recShare = 1.f;      // (recShare: how far it is brought down)
    if (smpOn)
    {
        recGain = rec->gain;
        if (c.smp.mode == 0)
        {
            const float together = std::exp (-smpStagger (V (P::SmpStagger)) / 0.0025f);
            recShare = std::sqrt (1.f + together * std::max (0.f, sumw * sumw / std::max (1.0e-6f, sumsq) - 1.f));
            recGain /= recShare;
        }
        else if (c.smp.mode == 2) recGain *= std::sqrt ((float) N);
        recBase = (pitch - (float) c.smp.root) * clamp01 (base[P::SmpTrack]) + bend + (float) c.octave * 12.f + V (P::SmpTune) + V (P::SmpFine) * 0.01f;
    }

    const float tuneK = 1.f - std::exp (-dt / 0.06f);
    float pullNow[kMaxLanes] = {};
    for (int q4 = 0; q4 < nG * 4; ++q4)
    {
        const int i = gs[q4 >> 2] * 4 + (q4 & 3);
        if (! live (i))
        {
            if (refOn) { L->dsp[i] = -L->sp[i] * invNS; L->dsg[i] = (1.f - L->sg[i]) * invNS; L->dc1[i] = L->dc2[i] = 0.f; }
            L->dsm[i] = -L->sm[i] * invNS; L->dsy[i] = (1.f - L->sy[i]) * invNS;
            L->inc[i] = L->minc[i] = 0.f; L->dgl[i] = -L->gl[i] * invNS; L->dgr[i] = -L->gr[i] * invNS;
            L->dfl[i] = -L->fl[i] * invNS; L->dfr[i] = -L->fr[i] * invNS;
            for (int q = 0; q < 4; ++q) L->dpg[q][i] = -L->pg[q][i] * invNS;
            L->dpm[i] = L->dnet[i] = L->dfg[i] = L->dfmix[i] = 0.f; L->dnz[i] = 0.f; L->dex[i] = 0.f;
            L->lev[i] = 0.f; L->make[i] = 1.f;
            L->w1[i] = 1.f; L->w2[i] = L->dw1[i] = L->dw2[i] = L->wfB[i] = 0.f; L->waB[i] = 0;
            L->drT[i] = L->ddrT[i] = L->ddrC[i] = 0.f; L->drC[i] = 1.f;
            if (nm >= 4) L->net[i] = 0.f;
            L->reach[i] = L->reachMin[i] = 1.f; L->side[i] = L->tail[i] = 0.f; L->bright[i] = 1.f; L->hz[i] = 100.f; L->wa[i] = 0; L->wf[i] = 0.f;
            // (a spare lane still reads its table: never one that may go away, a table of your own)
            L->ta[i] = L->tb[i] = L->tc[i] = L->td[i] = Wavetables::get()[0].frame (0, 0);
            L->tsz[i] = (float) WaveTable::kSize; L->tmax[i] = WaveTable::kSize - 1;
            if (formant) for (int f = 0; f < 3; ++f) L->dfa1[f][i] = L->dfa2[f][i] = L->dfa3[f][i] = L->dfgn[f][i] = 0.f;
            continue;
        }
        const bool isAnchor = anchorOn && i == N, isTwin = i >= kTwin0;
        const int me = isTwin ? (int) nodeOf[(size_t) (i - kTwin0)] : std::min (i, kMaxNodes - 1);     // the node it is, or is the twin of
        const float a = refOn && ! isAnchor ? split[(size_t) me] : 0.f;                                // how far that is split
        auto node = [&] (int t) { return isAnchor ? clamp01 (base[kNodeTarget[t]] + off[kNodeTarget[t]]) : clamp01 (nv[(size_t) t][(size_t) i]); };
        const auto& nd = sw.n[(size_t) me];
        const float w = isAnchor ? 0.f : nd.w;                                       // (where it is: the pitch spread)
        const float wh = isAnchor ? 0.f : isTwin ? twin[(size_t) me].held : held[(size_t) me];   // what the Observer took in of it
        const float atX = isTwin ? twin[(size_t) me].x : nd.sx, atY = isTwin ? twin[(size_t) me].y : nd.sy;
        // pitch: the note, fine, the spread and tune (on the snap), the node's own detune, the doppler
        float tune = real (P::Tune, node (NT::Tune));
        if (c.tuneSteps) tune = std::round (tune);
        float semi = basePitch + real (P::Fine, node (NT::Fine)) * 0.01f;
        const float offS = isTwin ? nodeOut[me].off : noteOffset (isAnchor ? -1 : i, isAnchor ? 0.f : node (NT::Spread), isAnchor ? 0.f : node (NT::SpreadDn), w, tune, c);
        semi += offS;
        float dopNow = 0.f;
        if (isTwin)
        {
            // the twin: its node's pitch, on its own way past the Observer (a little of the doppler even where the node has none);
            // a stone's, an interval above
            const auto& t = twin[(size_t) me];
            const auto& o = nodeOut[me];
            const float dop = std::min (1.f, o.dop + 0.08f * a) * (prismOn ? 1.f - 0.4f * a : 1.f);
            float up = 0.f;
            if (stonesOn)
            {
                up = kStoneSemis[c.stone];
                if (c.snap == 2) up = (float) toScale ((float) note + offS + up, c.root, c.scaleMask) - ((float) note + offS);
            }
            semi = o.semi + up - dop * 12.f * std::log2 (1.f + clampf (t.vr / 3.f, -0.6f, 2.f));
            L->pitchOff[i] = offS + up; pullNow[i] = 0.f;
        }
        else if (! isAnchor)
        {
            semi += 60.f * node (NT::Detune) * nd.det * 0.01f;
            const float dop = node (NT::Doppler);
            if (dop > 0.001f) { dopNow = dop * 12.f * std::log2 (1.f + clampf (nd.vr / 3.f, -0.6f, 2.f)); semi -= dopNow; }
        }
        // pull: near its neighbour a node leaves its own tuning for a clean interval from the note, and with it falls in
        // tune with every other that has; as they part it goes back
        if (isTwin) {}
        else if (! isAnchor)
        {
            float& t = tuned[(size_t) me];
            float to = 0.f, held = 0.f;
            if (nm == 3)
            {
                const auto& o = sw.n[(size_t) sw.nb[(size_t) i]];
                held = sw.nb[(size_t) i] == i ? 0.f : pullAt (std::hypot (nd.sx - o.sx, nd.sy - o.sy), node (NT::Net));
                to = held * (pureInterval (offS, c.snap != 0) - (semi - basePitch - real (P::Fine, node (NT::Fine)) * 0.01f));
            }
            t = jump ? to : t + (to - t) * tuneK;
            if (std::abs (t) < 1.0e-5f && to == 0.f) t = 0.f;
            semi += t;
            pullNow[i] = held;
            L->pitchOff[i] = nm == 3 ? lerpf (offS, pureInterval (offS, c.snap != 0), held) : offS;
            // spring: how far it is from its pitch now
            if (springs) semi += springSemis (node (NT::Spring)) * sprP[(size_t) i];
            auto& o = nodeOut[i];
            o.semi = semi + dopNow; o.dop = node (NT::Doppler); o.off = L->pitchOff[i];
        }
        else { L->pitchOff[i] = offS; pullNow[i] = 0.f; }
        {
            const float mix = smpOn ? node (NT::SmpMix) : 0.f;
            const float smT = mix > 0.0005f ? std::sin (mix * kPi * 0.5f) * recGain : 0.f, syT = mix > 0.9995f ? 0.f : std::cos (mix * kPi * 0.5f);
            L->dsm[i] = jump ? 0.f : (smT - L->sm[i]) * invNS;
            L->dsy[i] = jump ? 0.f : (syT - L->sy[i]) * invNS;
            if (jump) { L->sm[i] = smT; L->sy[i] = syT; }
            if (smpOn)
            {
                L->smpSemi[i] = clampf (recBase + (semi - basePitch), -96.f, 96.f);
                L->smpX[i] = isAnchor ? 0.f : 0.5f + 0.5f * clampf (atX / scl, -1.f, 1.f);
                L->smpSpot[i] = node (NT::SmpSpot);
            }
        }
        const float hz = clampf (midiHz (semi), 1.f, nyq);
        L->inc[i] = hz / c.srInt; L->hz[i] = hz;
        const int mip = WaveTable::mipFor (hz, c.srInt);
        // position: through the table's frames, all the way left the first, right the last
        const float fp = (c.posSteps ? stepPos (node (NT::Pos), nFrames) : node (NT::Pos)) * (float) (nFrames - 1);
        const int wa = std::min (std::max (0, nFrames - 2), (int) fp);
        L->wf[i] = nFrames > 1 ? fp - (float) wa : 0.f;
        L->wa[i] = wa;
        L->ta[i] = wt.frame (wa, mip);
        L->tb[i] = wt.frame (std::min (nFrames - 1, wa + 1), mip);
        L->tsz[i] = (float) WaveTable::sizeOf (mip);
        L->tmax[i] = WaveTable::sizeOf (mip) - 1;
        // soft: down the table's levels, each half the harmonics of the last, to the one that has only the lowest left;
        // as strong as it was
        const float softT = node (NT::FmSoft);
        L->lev[i] = (float) mip; L->make[i] = 1.f;
        const int wb = std::min (nFrames - 1, wa + 1);
        const float wf = L->wf[i];
        // the second table: read at the same position, by the nodes that lean to it
        float lean = node (NT::Lean);
        if (lean > 0.f) lean = &wtB == &wt ? 0.f : leanOf (lean, isAnchor ? 0.5f : ownOf (nd, 1));
        if (lean <= 0.f && std::abs (L->w2[i]) < 1.0e-5f) { L->w1[i] = 1.f; L->w2[i] = L->dw1[i] = L->dw2[i] = 0.f; }
        const bool two = lean > 0.f || L->w2[i] != 0.f;
        int wbB = 0;
        if (two)
        {
            const float fpB = (c.posSteps ? stepPos (node (NT::Pos), nFramesB) : node (NT::Pos)) * (float) (nFramesB - 1);
            const int waB = std::min (std::max (0, nFramesB - 2), (int) fpB);
            wbB = std::min (nFramesB - 1, waB + 1);
            L->waB[i] = waB; L->wfB[i] = nFramesB > 1 ? fpB - (float) waB : 0.f;
            L->tc[i] = wtB.frame (waB, mip); L->td[i] = wtB.frame (wbB, mip);
            // two waves in one node: where they are alike they add up, where not they don't. Looked at now and then on their
            // lowest harmonics; facing each other, the second is turned over (as it comes in: never while it is heard)
            if (jump || L->w2[i] == 0.f || ((block + i) & 7) == 0)
            {
                const int m = std::max (mip, 7);
                const float *a0 = wt.frame (wa, m), *a1 = wt.frame (wb, m), *b0 = wtB.frame (waB, m), *b1 = wtB.frame (wbB, m);
                const float x = L->wfB[i];
                float both = 0.f;
                for (int k = 0; k < 256; k += 8) both += (a0[k] + (a1[k] - a0[k]) * wf) * (b0[k] + (b1[k] - b0[k]) * x);
                L->alike[i] = both * (1.f / 32.f);
            }
            const float r1 = lerpf (wt.rmsOf (wa, mip), wt.rmsOf (wb, mip), wf), r2 = lerpf (wtB.rmsOf (waB, mip), wtB.rmsOf (wbB, mip), L->wfB[i]);
            const float side = L->w2[i] < 0.f || (L->w2[i] == 0.f && L->alike[i] < 0.f) ? -1.f : 1.f, stay = 1.f - lean;
            const float want = stay * r1 * r1 + lean * r2 * r2;
            const float got = stay * stay * r1 * r1 + lean * lean * r2 * r2 + 2.f * stay * lean * side * L->alike[i];
            const float k = lean < 1.f && got > 1.0e-9f ? std::min (2.f, std::sqrt (want / got)) : 1.f;
            L->dw1[i] = jump ? 0.f : (stay * k - L->w1[i]) * invNS; L->dw2[i] = jump ? 0.f : (lean * k * side - L->w2[i]) * invNS;
            if (jump) { L->w1[i] = stay * k; L->w2[i] = lean * k * side; }
        }
        // how strong a wave it reads, at a level (rms)
        auto rmsAt = [&] (int l) noexcept
        {
            const float r1 = lerpf (wt.rmsOf (wa, l), wt.rmsOf (wb, l), wf);
            if (lean <= 0.f) return r1;
            const float r2 = lerpf (wtB.rmsOf (L->waB[i], l), wtB.rmsOf (wbB, l), L->wfB[i]);
            return std::sqrt ((1.f - lean) * r1 * r1 + lean * r2 * r2);
        };
        if (softT > 0.f)
        {
            float last = lerpf ((float) wt.purest (wa), (float) wt.purest (wb), wf);
            if (lean > 0.f) last = lerpf (last, lerpf ((float) wtB.purest (L->waB[i]), (float) wtB.purest (wbB), L->wfB[i]), lean);
            const float end = std::max ((float) mip, last);
            const float level = (float) mip + softT * (end - (float) mip);
            const int m = std::min (WaveTable::kMips - 2, (int) level);
            float o = level - (float) m; o *= 2.f - o;
            const float r1 = rmsAt (m), r2 = rmsAt (m + 1), left = std::sqrt (r2 * r2 + (1.f - o) * (1.f - o) * std::max (0.f, r1 * r1 - r2 * r2));
            L->lev[i] = level;
            L->make[i] = std::min (16.f, rmsAt (mip) / std::max (1.0e-6f, left));
        }
        const float ratio = real (P::Ratio, node (NT::Ratio));
        const float rNow = c.ratioSteps ? stepRatio (ratio) : ratio;
        L->minc[i] = std::min (0.49f, hz * rNow / c.srInt);
        const float fmA = node (NT::Fm) * (each && ! isAnchor ? fadeAt (fmFade, fmZN[(size_t) me]) : fadeAt (fmFade, fmZ0));
        const float pmT = c.fmFirst ? fmA * fmA * 1.2f * std::min (1.f, 2500.f / hz) : fmDepth (fmA, rNow, hz) / (2.f * kPi);
        // where the fm's own wave starts against the node's: an eighth of a turn on. In step with it (as the first fm was),
        // at a ratio of 1 the bent wave loses the note itself half way up
        if (! c.fmFirst && (jump || (L->pm[i] <= 0.f && L->dpm[i] == 0.f && pmT > 0.f)))
        {
            const float p = L->phase[i] * (L->minc[i] / L->inc[i]) + 0.125f;
            L->mph[i] = p - std::floor (p);
        }
        L->dpm[i] = jump ? 0.f : (pmT - L->pm[i]) * invNS;
        if (jump) L->pm[i] = pmT;
        // (in the fm between neighbours: how deep, in cycles, from how far apart they sound; a node alone has none)
        float netT = isAnchor || nm == 3 ? 0.f : node (NT::Net);
        if (nm == 4)
        {
            const int o = L->nbUse[i];
            const float other = jump || o == i || L->hz[o] <= 0.f ? hz : L->hz[o];
            netT = o == i ? 0.f : fmDepth (netT, other / hz, hz) / (2.f * kPi);
        }
        else if (nm == 5 && L->nbUse[i] == i) netT = 0.f;        // (alone: nothing to ring with)
        else if (nm == 6)
        {
            // drive: the neighbour's plain tone, as strong as the node's own wave when all the way up, and both pushed; then
            // back to the node's own level
            const float r = std::max (0.02f, rmsAt (mip)), push = (1.f + 4.f * netT) * r;
            const float s2 = push * push * (1.f + netT * netT), tT = netT * r * 1.41421356f, cT = r / std::sqrt (s2 / (1.f + 1.25f * s2));
            L->ddrT[i] = jump ? 0.f : (tT - L->drT[i]) * invNS; L->ddrC[i] = jump ? 0.f : (cT - L->drC[i]) * invNS;
            if (jump) { L->drT[i] = tT; L->drC[i] = cT; }
        }
        L->dnet[i] = jump ? 0.f : (netT - L->net[i]) * invNS;
        if (jump) L->net[i] = netT;
        const float fo = node (NT::Fold);
        const float fgT = 1.5707963f * (1.f + 7.f * fo), fmT = std::min (1.f, fo * 4.f);
        L->dfg[i] = jump ? 0.f : (fgT - L->fg[i]) * invNS;
        L->dfmix[i] = jump ? 0.f : (fmT - L->fmix[i]) * invNS;
        if (jump) { L->fg[i] = fgT; L->fmix[i] = fmT; }
        // how far up all of it reaches. A harmonic h bent by fm of depth d (cycles) at ratio r spreads over h (1 + 2 pi d r),
        // then a few steps of r more, the more the deeper it goes; folding multiplies it again. (What a neighbour bends it
        // with is a wave of its own: counted as fm at twice the pitch. It is rough by nature, so it only softens a table
        // that runs faster anyway)
        {
            const float d = std::max (pmT, L->pm[i]), nt = std::max (netT, L->net[i]), r = L->minc[i] / L->inc[i];
            const float byNet = nm == 0 ? nt : 0.f;
            L->reach[i] = 1.f + 2.f * kPi * (d * r + byNet * 0.6f);
            L->reachMin[i] = 1.f + 2.f * kPi * (d * r + byNet * 0.1f);
            L->side[i] = d > 1.0e-4f ? 2.f * r : 0.f;
            L->tail[i] = d > 1.0e-4f ? 3.f * r * std::cbrt (2.f * kPi * d) : 0.f;
            if (! c.fmFirst && d > 1.0e-4f)
            {
                // (bent alike: every harmonic spreads as far as the first does, whatever its number)
                L->reach[i] -= 2.f * kPi * d * r * (1.f - kFmBite); L->reachMin[i] -= 2.f * kPi * d * r * (1.f - kFmBite);
                L->side[i] = r * (2.f + (1.f - kFmBite) * 2.f * kPi * d) + L->tail[i];
                L->tail[i] *= std::cbrt (kFmBite);
            }
            if (nm == 4 && nt > 1.0e-4f)
            {
                // (the neighbour's tone: fm at the ratio between them)
                const float rn = jump || L->nbUse[i] == i ? 1.f : clampf (L->hz[L->nbUse[i]] / hz, 0.1f, 16.f), in = 2.f * kPi * nt;
                L->reach[i] += in * rn * kFmBite; L->reachMin[i] += in * rn * kFmBite;
                L->side[i] += rn * (2.f + (1.f - kFmBite) * in + 3.f * std::cbrt (in));
            }
            const float some = std::max (fmT, L->fmix[i]);
            float g = 1.f + some * some * (std::max (fgT, L->fg[i]) - 1.5707963f) * 1.1f;
            if (nm == 1) g += nt * 0.5f; else if (nm == 2 || nm == 6) g += nt * 3.f;
            L->bright[i] = smpOn || blending ? 1.f : g;        // (with a recording the fold comes after, at the usual rate)
        }
        // refract, soap: the wave read a second time, a little further on in its cycle: a slow sweep through its overtones, all the
        // nodes nearly together (each on its own, it washed out). What is lost where the two cancel is made up for
        if (refOn)
        {
            float spT = 0.f, sgT = 1.f;
            if (soapOn && ! isAnchor && ! isTwin && a > 0.f)
            {
                const float sweep = 0.5f + 0.5f * std::sin (kTwoPi * c.soapPh + 0.45f * (2.f * ownOf (nd, 8) - 1.f));
                spT = std::sqrt (a) * clampf (0.03f * std::pow (11.f, sweep) * (1.f + 0.18f * (std::min (1.4f, nd.od) - 0.7f)), 0.02f, 0.40f);
                twin[(size_t) me].glow = sweep;
                if (jump || L->sp[i] <= 0.f || ((block + i) & 3) == 0)
                {
                    const int m = std::max (mip, 6), n = WaveTable::sizeOf (m), hop = n / 32, d = std::min (n - 1, (int) (spT * (float) n));
                    const float *a0 = wt.frame (wa, m), *a1 = wt.frame (wb, m), *b0 = lean > 0.f ? wtB.frame (L->waB[i], m) : a0, *b1 = lean > 0.f ? wtB.frame (wbB, m) : a1;
                    const float x1 = L->w1[i], x2 = lean > 0.f ? L->w2[i] : 0.f, wfB = L->wfB[i];
                    const auto at = [&] (int k) { const float u = a0[k] + (a1[k] - a0[k]) * wf; return x2 == 0.f ? u : u * x1 + (b0[k] + (b1[k] - b0[k]) * wfB) * x2; };
                    float one = 0.f, both = 0.f;
                    for (int k = 0; k < n; k += hop) { const float u = at (k), z = 0.5f * (u + at ((k + d) & (n - 1))); one += u * u; both += z * z; }
                    L->soapG[i] = both > 1.0e-9f ? std::min (3.f, std::sqrt (one / both)) : 1.f;
                }
                sgT = L->soapG[i];
            }
            else if (std::abs (L->sp[i]) < 1.0e-6f) { L->sp[i] = 0.f; L->sg[i] = 1.f; }
            L->dsp[i] = jump ? 0.f : (spT - L->sp[i]) * invNS; L->dsg[i] = jump ? 0.f : (sgT - L->sg[i]) * invNS;
            if (jump) { L->sp[i] = spT; L->sg[i] = sgT; }
        }
        // prism: what is above the cut leaves the node and goes with the twin
        if (refOn)
        {
            float c1T = 0.f, c2T = 0.f;
            L->c0[i] = isTwin && prismOn ? 0.f : 1.f;
            if (prismOn && ! isAnchor)
            {
                const float g = std::tan (kPi * std::min (0.45f, prismCut (V (P::PrismCut)) * midiHz (nodeOut[me].semi) / c.srInt));
                L->ca1[i] = 1.f / (1.f + g * (g + 1.41421356f)); L->ca2[i] = g * L->ca1[i]; L->ca3[i] = g * L->ca2[i];
                c1T = isTwin ? 1.f : -a; c2T = isTwin ? 0.f : -a * a * 1.41421356f;
            }
            const bool now = jump || isTwin;
            L->dc1[i] = now ? 0.f : (c1T - L->c1[i]) * invNS; L->dc2[i] = now ? 0.f : (c2T - L->c2[i]) * invNS;
            if (now) { L->c1[i] = c1T; L->c2[i] = c2T; }
        }
        const float nzT = node (NT::Noise);
        L->dnz[i] = jump ? 0.f : (nzT - L->nz[i]) * invNS;
        if (jump) L->nz[i] = nzT;
        // the filter (key tracking follows the node's own pitch: a comb or a formant stays with every node)
        const float ktSemis = (semi - 60.f) * kt;
        const float cut = isAnchor && entering && ! c.trig ? clamp01 (base[P::Cutoff] + off[P::Cutoff] + fDepth * fenv.v) : node (NT::Cut), res = clamp01 (node (NT::Res));
        if (formant) setFormant (i, cut, res, std::exp2 (ktSemis / 12.f), jump, invNS, c.srInt);
        else if (L->fn != nullptr)
        {
            const int g = i >> 2, lane = i & 3;
            float semis = 12.f * std::log2 (cutoffHz (cut) / 440.f) + ktSemis;
            if (isTwin && prismOn && c.fMode == 0) semis += 13.f * a;       // (what leaves a prism is the bright side)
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
                exT = G > 1e-6f ? (sus * gainNorm + (1.f - sus) * hit[(size_t) me] * hitGain) / G : 0.f;
                lvl = fw * G;
            }
            else lvl = fw * gainNorm;
        }
        // each node fades in and out of what is heard by its own attack and release. (After the loudness is shared
        // out: a node alone in the glow would otherwise come and go at full level whatever its fade)
        if (! isAnchor)
        {
            float& e = isTwin ? twin[(size_t) me].heard : heard[(size_t) me];
            if (jump || fresh || (isTwin && newSlot[(size_t) me])) e = lvl;
            else e += (lvl - e) * (lvl > e ? nodeUp : nodeDown);
            lvl = e;
        }
        L->dex[i] = jump ? 0.f : (exT - L->ex[i]) * invNS;
        if (jump) L->ex[i] = exT;
        const float lv = node (NT::Level);
        lvl *= lv * lv;
        // how much of it there is: before it comes in, nothing; dying away, less and less. (The anchor is always there)
        const float there = isAnchor ? (entering ? amp.v : 1.f) : life[(size_t) me] * (entering ? ampN[(size_t) me].v : 1.f);
        if (a <= 0.f && ! isTwin) {}
        else if (stonesOn) lvl *= isTwin ? std::sin (0.95f * a) : std::cos (0.65f * a);
        else if (isTwin) lvl *= a * (1.f + 0.6f * a);
        L->level[i] = lvl * exT * there;
        const float pan = real (P::Pan, node (NT::Pan));
        if (tonesOn && ! isAnchor) { nodeOut[i].gain = L->level[i] / std::max (1.0e-6f, heard[(size_t) i]) * (c.trig ? sus * gainNorm + (1.f - sus) * hitGain : gainNorm); nodeOut[i].pan = pan;
            if (smpOn) { const float mix = node (NT::SmpMix), y = std::cos (mix * kPi * 0.5f), z = std::sin (mix * kPi * 0.5f) / recShare; nodeOut[i].gain *= std::sqrt (y * y + z * z); } }
        const float px = clampf ((isAnchor ? 0.f : clampf (atX / scl, -1.f, 1.f) * width) + pan, -1.f, 1.f);
        const float th = (px + 1.f) * (kPi * 0.25f);
        const float gT = lvl * there * voiceGain;
        // sala: a node far from the Observer goes to the back of the room (its far side), one near it stays in front
        float nearG = 1.f, farG = 0.f;
        if (c.salaDepth > 0.f)
        {
            const float f = c.salaDepth * (isAnchor ? 0.f : 1.f - wh);
            nearG = std::cos (f * kPi * 0.5f); farG = std::sin (f * kPi * 0.5f);
        }
        L->inL[i] = lvl * nearG * std::cos (th); L->inR[i] = lvl * nearG * std::sin (th);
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
                    cl = clamp01 (1.f - std::hypot (atX - c.markX[(size_t) k], atY - c.markY[(size_t) k]) / kPlaceReach);
                    cl = cl * cl * (3.f - 2.f * cl);
                }
                L->dpg[k * 2][i] = (gT * cl * std::cos (th) - L->pg[k * 2][i]) * invNS;
                L->dpg[k * 2 + 1][i] = (gT * cl * std::sin (th) - L->pg[k * 2 + 1][i]) * invNS;
            }
    }

    // fm and fold make overtones past what the sample rate can hold, and those come back down as notes that aren't there.
    // Where a group's would be heard it runs 2 or 4 times faster inside, and its table is softened to what fits even then.
    // Quiet settings and low notes stay as they were, at no cost
    bool turns[kMaxLanes / 4] = {}, rich[kMaxLanes / 4] = {}, nets[kMaxLanes / 4] = {}, rings[kMaxLanes / 4] = {}, makes[kMaxLanes / 4] = {}, slight[kMaxLanes / 4] = {};    // the new fm, or a softened wave: read the long way
    for (int k4 = 0; k4 < nG; ++k4)
    {
        const int g = gs[k4];
        int want = 1;
        for (int i = g * 4; i < g * 4 + 4; ++i)
        {
            if (! live (i)) continue;
            if (L->reachMin[i] < 1.01f && L->bright[i] < 1.01f && ((c.fmFirst && nm != 4) || L->side[i] == 0.f)) continue;
            float tableTop = (float) std::max (wt.topOf (L->wa[i]), wt.topOf (std::min (nFrames - 1, L->wa[i] + 1)));
            if (L->w2[i] != 0.f || L->dw2[i] != 0.f) tableTop = std::max (tableTop, (float) std::max (wtB.topOf (L->waB[i]), wtB.topOf (std::min (nFramesB - 1, L->waB[i] + 1))));
            const int mip = WaveTable::mipFor (L->hz[i], c.srInt);
            float need = std::min (tableTop, (float) (1024 >> mip));
            if (L->lev[i] > (float) mip) need = std::min (need, std::exp2 (10.f - std::floor (L->lev[i])));
            while (want < c.over)
            {
                // twice is worth it when overtones would reach most of the way round (they fold back loud enough to hear);
                // four times only when twice would cost the wave most of an octave. Down again only when well inside
                const float rate = (float) want * c.srInt * (L->over[g] > want ? 0.85f : 1.f) - ((c.fmFirst && nm != 4) || L->side[i] == 0.f ? 3000.f : 15000.f);
                const float most = rate / (L->hz[i] * L->bright[i]) * (want > 1 ? 1.8f : 1.f);
                if (most >= need * L->reachMin[i] + L->side[i] + L->tail[i] * std::cbrt (need)) break;
                want *= 2;
            }
        }
        L->overWas[g] = jump ? want : L->over[g];
        if (jump) for (auto& z : L->down[g][L->overSet[g]]) z = _mm_setzero_ps();
        if (want != L->overWas[g]) { L->overSet[g] ^= 1; for (auto& z : L->down[g][L->overSet[g]]) z = _mm_setzero_ps(); }
        L->over[g] = want;
        const int most = std::max (want, L->overWas[g]);
        turns[g] = false; rich[g] = false; makes[g] = false;
        nets[g] = false; rings[g] = false;
        float far = 0.f, farN = 0.f;
        for (int i = g * 4; i < g * 4 + 4; ++i)
        {
            turns[g] = turns[g] || (! c.fmFirst && (L->pm[i] > 0.f || L->dpm[i] > 0.f));
            if (! c.fmFirst) far = std::max (far, std::max (L->pm[i], L->pm[i] + L->dpm[i] * (float) nS));
            rings[g] = rings[g] || (nm == 5 && (L->net[i] > 0.f || L->dnet[i] > 0.f));
            if (nm == 4) { nets[g] = nets[g] || L->net[i] > 0.f || L->dnet[i] > 0.f; farN = std::max (farN, std::max (L->net[i], L->net[i] + L->dnet[i] * (float) nS)); }
            makes[g] = makes[g] || L->make[i] != 1.f;
            rich[g] = rich[g] || makes[g] || (live (i) && L->lev[i] > (float) WaveTable::mipFor (L->hz[i], c.srInt));
        }
        rich[g] = rich[g] || turns[g] || nets[g];
        slight[g] = (far + farN) * kTwoPi < 0.8f;
        if (most == 1 && ! rich[g]) continue;
        for (int i = g * 4; i < g * 4 + 4; ++i)
        {
            // (what folds back must land above 18.5 kHz; deep fm spreads far past its rule of thumb, so it gets more room)
            const float keep = 18500.f + 27000.f * (1.f - 1.f / L->reach[i]);
            const bool real4 = live (i);
            const int m0 = real4 ? WaveTable::mipFor (L->hz[i], c.srInt) : WaveTable::kMips - 1;
            const float all = ((float) most * c.srInt - keep) / (L->hz[i] * L->bright[i]) - L->side[i];
            float fits = std::max (1.f, all / L->reach[i]);
            for (int k = 0; k < 2; ++k) fits = std::max (1.f, (all - L->tail[i] * std::cbrt (fits)) / L->reach[i]);
            const float from = std::max ((float) m0, L->lev[i]);
            const float level = real4 ? (most == 1 ? from : clampf (std::log2 (1024.f / std::max (1.f, fits)), from, (float) (WaveTable::kMips - 1))) : (float) (WaveTable::kMips - 1);
            const int m = std::min (WaveTable::kMips - 2, (int) level), a = real4 ? L->wa[i] : 0, b = real4 ? std::min (nFrames - 1, a + 1) : 0;
            const WaveTable& w = real4 ? wt : Wavetables::get()[0];
            const float o = level - (float) m;
            L->soft[i] = o * (2.f - o);
            L->ta1[i] = w.frame (a, m); L->tb1[i] = w.frame (b, m); L->ta2[i] = w.frame (a, m + 1); L->tb2[i] = w.frame (b, m + 1);
            L->qa1[i] = w.turned (a, m); L->qb1[i] = w.turned (b, m); L->qa2[i] = w.turned (a, m + 1); L->qb2[i] = w.turned (b, m + 1);
            {
                const bool second = real4 && (L->w2[i] != 0.f || L->dw2[i] != 0.f);
                const WaveTable& w2 = second ? wtB : w;
                const int c0 = second ? L->waB[i] : a, d0 = second ? std::min (nFramesB - 1, c0 + 1) : b;
                L->tc1[i] = w2.frame (c0, m); L->td1[i] = w2.frame (d0, m); L->tc2[i] = w2.frame (c0, m + 1); L->td2[i] = w2.frame (d0, m + 1);
                L->qc1[i] = w2.turned (c0, m); L->qd1[i] = w2.turned (d0, m); L->qc2[i] = w2.turned (c0, m + 1); L->qd2[i] = w2.turned (d0, m + 1);
            }
            L->tsz1[i] = (float) WaveTable::sizeOf (m); L->tmax1[i] = WaveTable::sizeOf (m) - 1;
            L->tsz2[i] = (float) WaveTable::sizeOf (m + 1); L->tmax2[i] = WaveTable::sizeOf (m + 1) - 1;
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
    if (L->fn != nullptr)
        for (int q = groups; q < nG; ++q)
        {
            const int b = gs[q] * 4;
            int from = -1;
            for (int j = 0; j < 4; ++j) if (live (b + j)) from = j;
            for (int k = 0; k < sf::n_cm_coeffs && from >= 0; ++k)
            {
                float* cc = reinterpret_cast<float*> (&L->fs[gs[q]].C[k]);
                float* dc = reinterpret_cast<float*> (&L->fs[gs[q]].dC[k]);
                for (int j = 0; j < 4; ++j) if (! live (b + j)) { cc[j] = cc[from]; dc[j] = 0.f; }
            }
        }

    // pull, the rest of it: two neighbours held on the same pitch come into step too, and sound as one (each leans its
    // phase towards the other's, up to a couple of turns a second)
    if (nm == 3 && ! jump)
        for (int i = 0; i < N; ++i)
        {
            const int o = sw.nb[(size_t) i];
            if (o == i || o >= N || pullNow[i] <= 0.f || std::abs (L->hz[i] / L->hz[o] - 1.f) > 0.004f) continue;
            const float lean = -2.5f * pullNow[i] * std::sin (kTwoPi * (L->phase[i] - L->phase[o])) / c.srInt;
            L->minc[i] += lean * (L->minc[i] / L->inc[i]); L->inc[i] += lean;
        }
    // prism, only just open: the two halves keep in step, so that together they are the node as it was
    if (prismOn && ! jump)
        for (int i = 0; i < N; ++i)
        {
            const int l = slotOf[(size_t) i] < 0 ? -1 : kTwin0 + slotOf[(size_t) i];
            if (l < 0 || split[(size_t) i] >= 0.35f || L->inc[l] <= 0.f) continue;
            const float lean = -3.f * (1.f - split[(size_t) i] / 0.35f) * std::sin (kTwoPi * (L->phase[l] - L->phase[i])) / c.srInt;
            L->minc[l] += lean * (L->minc[l] / L->inc[l]); L->inc[l] += lean;
        }
    if (nm >= 4)
        for (int k = 0; k < nG; ++k)
            for (int i = gs[k] * 4; i < gs[k] * 4 + 4; ++i) { L->nbInc[i] = L->inc[L->nbUse[i]]; L->nbIncOld[i] = L->inc[L->nbOld[i]]; }

    if (jump)
    {
        settle (lanes, wt, wtB, c.fmFirst);
        for (int k = 0; k < twinGroups * 4; ++k) if (live (kTwin0 + k)) { L->phase[kTwin0 + k] = L->phase[nodeOf[(size_t) k]]; L->mph[kTwin0 + k] = L->mph[nodeOf[(size_t) k]]; }
    }
    if (tonesOn) shine (c, N, nodeOut, plainGain, focus, width, nodeUp, nodeDown, clamp01 (base[P::Twinkle] + off[P::Twinkle]), poolHz (clamp01 (base[P::PoolHz] + off[P::PoolHz])));

    // ---------------------------------------------------------------- audio
    float* vL = L->vL;
    float* vR = L->vR;
    float* prev = L->outA;
    float* cur = L->outB;
    bool foldOn[kMaxLanes / 4], fmOn[kMaxLanes / 4], nzOn[kMaxLanes / 4], morphs[kMaxLanes / 4], softs[kMaxLanes / 4], twos[kMaxLanes / 4], soaps[kMaxLanes / 4], cuts[kMaxLanes / 4];
    for (int k4 = 0; k4 < nG; ++k4)
    {
        const int g = gs[k4];
        soaps[g] = cuts[g] = false;
        for (int i = g * 4; i < g * 4 + 4 && refOn; ++i)
        {
            soaps[g] = soaps[g] || L->sp[i] != 0.f || L->dsp[i] != 0.f;
            cuts[g] = cuts[g] || L->c0[i] != 1.f || L->c1[i] != 0.f || L->dc1[i] != 0.f;
        }
        bool on = false, fm = false, nz = false, mo = false, so = false, tw = false;
        for (int j = 0; j < 4; ++j)
        {
            on = on || L->fmix[g * 4 + j] > 0.f || L->dfmix[g * 4 + j] > 0.f;
            fm = fm || L->pm[g * 4 + j] > 0.f || L->dpm[g * 4 + j] != 0.f;
            nz = nz || L->nz[g * 4 + j] > 0.f || L->dnz[g * 4 + j] != 0.f;
            mo = mo || L->wf[g * 4 + j] > 0.f;
            so = so || L->soft[g * 4 + j] > 0.f;
            tw = tw || L->w2[g * 4 + j] != 0.f || L->dw2[g * 4 + j] != 0.f;
        }
        foldOn[g] = on; fmOn[g] = fm; nzOn[g] = nz; morphs[g] = mo; softs[g] = so; twos[g] = tw;
        // (lanes of the group that read the first table alone still need somewhere to point)
        if (tw) for (int i = g * 4; i < g * 4 + 4; ++i) if (L->w2[i] == 0.f && L->dw2[i] == 0.f) { L->tc[i] = L->ta[i]; L->td[i] = L->tb[i]; L->wfB[i] = 0.f; }
        if (L->over[g] != L->overWas[g]) std::memcpy (L->x1was + g * 4, L->x1 + g * 4, sizeof (float) * 4);
    }
    // the inner rate's places between two samples, ahead by the decimators' own delay (at the inner rate: 1.191 for the
    // steep one, 0.520 for the wide one, which hears twice as often); and how far a neighbour has got by then
    const bool steepLast = c.srInt < 60000.f;
    static constexpr float kAheadSteep[3][4] = { {}, { 1.191f / 2.f, 2.191f / 2.f }, { 2.902f / 4.f, 3.902f / 4.f, 4.902f / 4.f, 5.902f / 4.f } };
    static constexpr float kAheadWide[3][4] = { {}, { 0.520f / 2.f, 1.520f / 2.f }, { 1.560f / 4.f, 2.560f / 4.f, 3.560f / 4.f, 4.560f / 4.f } };
    static constexpr float between[3][4] = { {}, { 0.5f, 1.f }, { 0.25f, 0.5f, 0.75f, 1.f } };
    const auto& ahead = steepLast ? kAheadSteep : kAheadWide;
    for (int k4 = 0; k4 < nG; ++k4)
    {
        const int g = gs[k4];
        if (! fmOn[g]) continue;
        const __m128 step = _mm_mul_ps (_mm_load_ps (L->minc + g * 4), _mm_set1_ps (kTwoPi));
        const int r1 = L->over[g], r2 = L->overWas[g];
        if (r1 > 1) for (int k = 0; k < r1; ++k) sincos4 (_mm_mul_ps (step, _mm_set1_ps (ahead[r1 >> 1][k])), L->turnS[g][k], L->turnC[g][k]);
        if (r2 > 1 && r2 != r1) for (int k = 0; k < r2; ++k) sincos4 (_mm_mul_ps (step, _mm_set1_ps (ahead[r2 >> 1][k])), L->turnS2[g][k], L->turnC2[g][k]);
    }
    const __m128 one = _mm_set1_ps (1.f), half = _mm_set1_ps (0.5f), two = _mm_set1_ps (2.f), eps = _mm_set1_ps (1e-4f), none = _mm_setzero_ps();
    // the tone of each lane's neighbour, `ahead` samples from where its phase is now (moving over to a new one, both)
    auto toneOf = [&] (const int* who, const float* inc, int b, __m128 on) noexcept
    {
        const __m128 p = _mm_set_ps (L->phase[who[b + 3]], L->phase[who[b + 2]], L->phase[who[b + 1]], L->phase[who[b]]);
        return sin2pi4 (wrap01 (_mm_add_ps (p, _mm_mul_ps (_mm_load_ps (inc + b), on))));
    };
    auto neighbour = [&] (int b, __m128 on) noexcept
    {
        const __m128 now = toneOf (L->nbUse, L->nbInc, b, on), t = _mm_load_ps (L->nbT + b);
        if (_mm_movemask_ps (_mm_cmplt_ps (t, one)) == 0) return now;
        const __m128 was = toneOf (L->nbOld, L->nbIncOld, b, on);
        return _mm_add_ps (was, _mm_mul_ps (_mm_sub_ps (now, was), t));
    };
    // the recording's side of the block, made ready before the nodes run: each lane's samples in a row of lanes
    const bool blend = smpOn || blending;
    bool keepHist = false, waveOn[kMaxLanes / 4];
    for (int k4 = 0; k4 < nG; ++k4)
    {
        const int g = gs[k4];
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
            for (int k = 0; k < nG; ++k) bent = bent || fmOn[gs[k]];
            bool byTone = false;
            for (int k = 0; k < nG; ++k) byTone = byTone || nets[gs[k]];
            bent = bent || keepHist || byTone;
            if (bent)
                for (int k4 = 0; k4 < nG; ++k4)
                {
                    const int g = gs[k4];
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
                        if (byTone) { y = _mm_add_ps (y, _mm_mul_ps (net, neighbour (b, _mm_set1_ps ((float) s)))); net = _mm_add_ps (net, dnet); }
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
            pb.twinOf = nodeOf.data(); pb.twins = twinGroups * 4;
            for (int i = lanes; i < groups * 4; ++i) for (int s = 0; s < nS; ++s) L->smp[s * kMaxLanes + i] = 0.f;
            player.render (pb, L->smp);
            // (soap on a recording: heard again a moment later, that part of the note's cycle. It borrows the twins' comb lines)
            if (soapOn)
                for (int i = 0; i < N; ++i)
                {
                    if (L->sp[i] == 0.f && L->dsp[i] == 0.f) { L->soapAt[(size_t) i] = -1; continue; }
                    constexpr int kLen = 2048;
                    float* line = L->comb.data() + (size_t) (kTwin0 + i) * (size_t) Lanes::kCombLen;
                    int& at = L->soapAt[(size_t) i];
                    if (at < 0) { std::fill (line, line + kLen, 0.f); at = 0; }
                    const float cycle = 1.f / std::max (1.0e-6f, L->inc[i]);
                    float s0 = L->sp[i];
                    for (int s = 0; s < nS; ++s, s0 += L->dsp[i])
                    {
                        float& x = L->smp[s * kMaxLanes + i];
                        line[at] = x;
                        const float d = std::min ((float) (kLen - 2), s0 * cycle), fl = std::floor (d), fr = d - fl;
                        const int k = (at - (int) fl) & (kLen - 1);
                        const float then = line[k] + (line[(k - 1) & (kLen - 1)] - line[k]) * fr;
                        x = (x + then) * (0.5f + 0.2071f * std::min (1.f, s0 * 12.f));
                        at = (at + 1) & (kLen - 1);
                    }
                }
        }
    }
    // (a recording played as keys is left alone: its nodes start together, and are already shared out for that)
    evenKeep = smpOn && c.smp.mode == 0 ? 1.f - clamp01 (V (P::SmpMix)) : 1.f;
    const __m128 nzScale = _mm_set1_ps (0.8f / 2147483648.f);
    __m128 lone = _mm_setzero_ps();                          // each node's own power, as if none of them met
    bool farMoves = farOn;
    for (int k = 0; k < nG * 4 && ! farMoves; ++k) { const int i = gs[k >> 2] * 4 + (k & 3); farMoves = L->fl[i] != 0.f || L->fr[i] != 0.f || L->dfl[i] != 0.f || L->dfr[i] != 0.f; }
    float met = 0.f;                                         // ... and what they made together (one sample in four, above 40 Hz:
    const __m128 lowA = _mm_set1_ps (1.f - std::exp (-2.f * kPi * 40.f * 4.f / c.srInt));   // a standing offset isn't heard)
    for (int s = 0; s < nS; ++s)
    {
        __m128 accL = _mm_setzero_ps(), accR = _mm_setzero_ps(), accFL = _mm_setzero_ps(), accFR = _mm_setzero_ps();
        __m128 metL = _mm_setzero_ps(), metR = _mm_setzero_ps();
        const bool listen = (s & 3) == 0;
        __m128 accP[4] = { _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps() };
        for (int k4 = 0; k4 < nG; ++k4)
        {
            const int g = gs[k4], b = g * 4;
            // the fm modulator
            // (a ringing filter can put out more than 1: kept within, or two neighbours could feed each other without end)
            const __m128 nbv = _mm_max_ps (_mm_set1_ps (-1.f), _mm_min_ps (one,
                _mm_set_ps (prev[L->nb[b + 3]], prev[L->nb[b + 2]], prev[L->nb[b + 1]], prev[L->nb[b]])));
            const __m128 net = _mm_load_ps (L->net + b);
            const __m128 ph = _mm_load_ps (L->phase + b);
            __m128 mph = _mm_setzero_ps(), pmNow = _mm_setzero_ps();
            if (fmOn[g])
            {
                mph = wrap01 (_mm_add_ps (_mm_load_ps (L->mph + b), _mm_load_ps (L->minc + b)));
                pmNow = _mm_load_ps (L->pm + b);
                _mm_store_ps (L->mph + b, mph);
                _mm_store_ps (L->pm + b, _mm_add_ps (pmNow, _mm_load_ps (L->dpm + b)));
            }
            const bool foldIt = foldOn[g];
            const __m128 fg = _mm_load_ps (L->fg + b), fmix = _mm_load_ps (L->fmix + b);
            const int over = waveOn[g] ? L->over[g] : 0, was = waveOn[g] ? L->overWas[g] : 0;
            // two of the nodes multiplied, or one driven by the other
            auto meet = [&] (__m128 x, __m128 other, __m128 on) noexcept
            {
                if (rings[g])
                {
                    // with the neighbour's plain tone (what it puts out was rung by its own neighbour in turn: all the way
                    // up, every node waited for another to begin). From the wave to the product at even strength
                    __m128 rung, dry;
                    sincos4 (_mm_mul_ps (net, _mm_set1_ps (kPi * 0.5f)), rung, dry);
                    return _mm_mul_ps (x, _mm_add_ps (dry, _mm_mul_ps (_mm_mul_ps (rung, _mm_set1_ps (1.41421356f)), neighbour (b, on))));
                }
                if (nm == 6)
                {
                    // with the neighbour's plain tone (with what it put out, two that drove each other stuck at the top or the
                    // bottom, and went quiet). The first fifth of the way brings it in
                    const __m128 pushed = tanh4 (_mm_mul_ps (_mm_add_ps (one, _mm_mul_ps (net, _mm_set1_ps (4.f))), _mm_add_ps (x, _mm_mul_ps (_mm_load_ps (L->drT + b), neighbour (b, on)))));
                    return _mm_add_ps (x, _mm_mul_ps (_mm_min_ps (one, _mm_mul_ps (net, _mm_set1_ps (5.f))), _mm_sub_ps (_mm_mul_ps (pushed, _mm_load_ps (L->drC + b)), x)));
                }
                if (nm == 1) return _mm_mul_ps (x, _mm_add_ps (_mm_sub_ps (one, net), _mm_mul_ps (_mm_mul_ps (net, other), two)));
                if (nm == 2) return tanh4 (_mm_mul_ps (_mm_add_ps (one, _mm_mul_ps (net, _mm_set1_ps (4.f))), _mm_add_ps (x, _mm_mul_ps (net, other))));
                return x;
            };
            // the fold: sin (g x), antiderivative anti-aliased. (cos (g x1) - cos (g x)) / (g (x - x1)) written as
            // sin (g (x + x1) / 2) * sinc (g (x - x1) / 2): no cancellation when the wave barely moves, and both ends
            // with this sample's g (the cosine kept from the last sample had the last g: while the fold moved, a
            // nearly flat wave divided their difference by almost nothing and spiked)
            auto folds = [&] (__m128 x) noexcept
            {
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
                _mm_store_ps (L->x1 + b, x);
                return _mm_add_ps (x, _mm_mul_ps (_mm_sub_ps (_mm_mul_ps (sm, sinc), x), fmix));
            };
            alignas (16) int at[4];
            // the wavetable: two shapes, linear between neighbouring samples
            auto plain = [&]() noexcept
            {
                __m128 pm = _mm_setzero_ps();
                if (fmOn[g]) pm = _mm_mul_ps (pmNow, sin2pi4 (mph));
                if (nm == 0) pm = _mm_add_ps (pm, _mm_mul_ps (_mm_mul_ps (net, nbv), half));
                const __m128 f = place4 (wrap01 (_mm_add_ps (ph, pm)), L->tsz + b, L->tmax + b, at);
                __m128 v = read4 (L->ta + b, at, f);
                if (morphs[g]) v = _mm_add_ps (v, _mm_mul_ps (_mm_sub_ps (read4 (L->tb + b, at, f), v), _mm_load_ps (L->wf + b)));
                if (twos[g])
                {
                    const __m128 u = read4 (L->tc + b, at, f);
                    v = _mm_add_ps (_mm_mul_ps (v, _mm_load_ps (L->w1 + b)), _mm_mul_ps (_mm_add_ps (u, _mm_mul_ps (_mm_sub_ps (read4 (L->td + b, at, f), u), _mm_load_ps (L->wfB + b))), _mm_load_ps (L->w2 + b)));
                }
                if (soaps[g]) v = L->further (b, _mm_add_ps (ph, pm), v, morphs[g], twos[g], false, false);
                return v;
            };
            // the same, r times between this sample and the next, brought back down. The phases run ahead by what the
            // decimators hold back, so it lines up with the plain one
            auto faster = [&] (int r, __m128* z) noexcept
            {
                const __m128 inc = _mm_load_ps (L->inc + b), wf = _mm_load_ps (L->wf + b), soft = _mm_load_ps (L->soft + b);
                const __m128 was = _mm_load_ps (L->nbWas + b), move = _mm_sub_ps (nbv, was), stepNet = _mm_mul_ps (net, half);
                const bool byTone = nets[g], turning = (turns[g] && fmOn[g]) || byTone, whole = fmOn[g] && ! turns[g];
                __m128 sub[4], ms = _mm_setzero_ps(), mc = ms;
                // (the plain fold is half a sample late: so is this one, or the wave would step as one takes over)
                const __m128 late = r > 1 && foldIt && ! blend ? _mm_mul_ps (fmix, half) : _mm_setzero_ps();
                const __m128 from = _mm_sub_ps (ph, _mm_mul_ps (inc, late));
                if (r == 1) { if (fmOn[g]) ms = sin2pi4 (mph); }
                else if (fmOn[g]) sincos4 (_mm_mul_ps (_mm_sub_ps (mph, _mm_mul_ps (_mm_load_ps (L->minc + b), late)), _mm_set1_ps (kTwoPi)), ms, mc);
                const __m128 *tS = L->turnS[g], *tC = L->turnC[g];
                if (r != over) { tS = L->turnS2[g]; tC = L->turnC2[g]; }
                for (int k = 0; k < r; ++k)
                {
                    const __m128 off = _mm_set1_ps (r == 1 ? 0.f : ahead[r >> 1][k]);
                    const __m128 other = r == 1 ? nbv : _mm_add_ps (was, _mm_mul_ps (move, _mm_set1_ps (between[r >> 1][k])));
                    __m128 q = _mm_add_ps (from, _mm_mul_ps (inc, off)), bent = _mm_setzero_ps();
                    if (fmOn[g])
                    {
                        bent = _mm_mul_ps (pmNow, r == 1 ? ms : _mm_add_ps (_mm_mul_ps (ms, tC[k]), _mm_mul_ps (mc, tS[k])));
                        if (whole) { q = _mm_add_ps (q, bent); bent = _mm_setzero_ps(); }     // (the first fm: all of it the first way)
                    }
                    if (byTone) bent = _mm_add_ps (bent, _mm_mul_ps (net, neighbour (b, r == 1 ? _mm_setzero_ps() : _mm_sub_ps (off, late))));
                    if (turning) q = _mm_add_ps (q, _mm_mul_ps (bent, _mm_set1_ps (kFmBite)));
                    if (nm == 0) q = _mm_add_ps (q, _mm_mul_ps (stepNet, other));
                    q = wrap01 (q);
                    auto look = [&] (const float* const* A, const float* const* B, const float* const* C, const float* const* D, __m128 fr) noexcept
                    {
                        __m128 v0 = read4 (A, at, fr);
                        if (morphs[g]) v0 = _mm_add_ps (v0, _mm_mul_ps (_mm_sub_ps (read4 (B, at, fr), v0), wf));
                        if (twos[g])
                        {
                            const __m128 u = read4 (C, at, fr);
                            v0 = _mm_add_ps (_mm_mul_ps (v0, _mm_load_ps (L->w1 + b)), _mm_mul_ps (_mm_add_ps (u, _mm_mul_ps (_mm_sub_ps (read4 (D, at, fr), u), _mm_load_ps (L->wfB + b))), _mm_load_ps (L->w2 + b)));
                        }
                        return v0;
                    };
                    __m128 f = place4 (q, L->tsz1 + b, L->tmax1 + b, at);
                    __m128 v = look (L->ta1 + b, L->tb1 + b, L->tc1 + b, L->td1 + b, f), t = turning ? look (L->qa1 + b, L->qb1 + b, L->qc1 + b, L->qd1 + b, f) : v;
                    if (softs[g])
                    {
                        f = place4 (q, L->tsz2 + b, L->tmax2 + b, at);
                        v = _mm_add_ps (v, _mm_mul_ps (_mm_sub_ps (look (L->ta2 + b, L->tb2 + b, L->tc2 + b, L->td2 + b, f), v), soft));
                        if (turning) t = _mm_add_ps (t, _mm_mul_ps (_mm_sub_ps (look (L->qa2 + b, L->qb2 + b, L->qc2 + b, L->qd2 + b, f), t), soft));
                    }
                    if (soaps[g])
                    {
                        v = L->further (b, q, v, morphs[g], twos[g], true, false);
                        if (turning) t = L->further (b, q, t, morphs[g], twos[g], true, true);
                    }
                    if (turning)
                    {
                        // every harmonic turned by the same angle
                        __m128 sn, cs;
                        const __m128 a = _mm_mul_ps (bent, _mm_set1_ps ((1.f - kFmBite) * kTwoPi));
                        if (slight[g])
                        {
                            // (a small angle, as most touches of fm are: a few terms are enough)
                            const __m128 a2 = _mm_mul_ps (a, a);
                            sn = _mm_mul_ps (a, _mm_add_ps (one, _mm_mul_ps (a2, _mm_add_ps (_mm_set1_ps (-1.f / 6.f), _mm_mul_ps (a2, _mm_set1_ps (1.f / 120.f))))));
                            cs = _mm_add_ps (one, _mm_mul_ps (a2, _mm_add_ps (_mm_set1_ps (-0.5f), _mm_mul_ps (a2, _mm_add_ps (_mm_set1_ps (1.f / 24.f), _mm_mul_ps (a2, _mm_set1_ps (-1.f / 720.f)))))));
                        }
                        else sincos4 (a, sn, cs);
                        v = _mm_sub_ps (_mm_mul_ps (v, cs), _mm_mul_ps (t, sn));
                    }
                    if (makes[g]) v = _mm_mul_ps (v, _mm_load_ps (L->make + b));
                    if (r == 1) return v;                    // (the neighbours and the fold come after, as with the plain one)
                    if (! blend) { v = meet (v, other, _mm_sub_ps (off, late)); if (foldIt) { _mm_store_ps (L->x1 + b, v); v = _mm_add_ps (v, _mm_mul_ps (_mm_sub_ps (sin4 (_mm_mul_ps (fg, v)), v), fmix)); } }
                    sub[k] = v;
                }
                if (r == 4) { sub[0] = downBy2 (z + kSteep * 2, kWideC, sub[0], sub[1]); sub[1] = downBy2 (z + kSteep * 2, kWideC, sub[2], sub[3]); }
                return steepLast ? downBy2 (z, kSteepC, sub[0], sub[1]) : downBy2 (z, kWideC, sub[0], sub[1]);
            };
            auto once = [&]() noexcept { return rich[g] ? faster (1, nullptr) : plain(); };
            __m128 x = _mm_setzero_ps();
            if (over > 1 || was > 1)
            {
                x = over > 1 ? faster (over, L->down[g][L->overSet[g]]) : once();
                if (over != was)
                {
                    // from one rate to another: the new one settles for half the block, then takes over in the other half
                    __m128 old;
                    if (! blend && over == 1) { x = meet (x, nbv, none); if (foldIt) x = folds (x); }
                    const __m128 keep = _mm_load_ps (L->x1 + b);
                    _mm_store_ps (L->x1 + b, _mm_load_ps (L->x1was + b));
                    old = was > 1 ? faster (was, L->down[g][L->overSet[g] ^ 1]) : once();
                    if (! blend && was == 1) { old = meet (old, nbv, none); if (foldIt) old = folds (old); }
                    _mm_store_ps (L->x1was + b, _mm_load_ps (L->x1 + b));
                    _mm_store_ps (L->x1 + b, keep);
                    x = _mm_add_ps (old, _mm_mul_ps (_mm_sub_ps (x, old), _mm_set1_ps (clamp01 (((float) s - (float) nS * 0.5f) / ((float) nS * 0.5f)))));
                }
                _mm_store_ps (L->nbWas + b, nbv);
            }
            else if (over == 1) x = once();
            if (blend)
            {
                const __m128 sm = _mm_load_ps (L->sm + b), sy = _mm_load_ps (L->sy + b);
                x = _mm_add_ps (_mm_mul_ps (x, sy), _mm_mul_ps (_mm_load_ps (L->smp + s * kMaxLanes + b), sm));
                _mm_store_ps (L->sm + b, _mm_add_ps (sm, _mm_load_ps (L->dsm + b)));
                _mm_store_ps (L->sy + b, _mm_add_ps (sy, _mm_load_ps (L->dsy + b)));
            }
            if (blend || (over <= 1 && was <= 1)) { x = meet (x, nbv, none); if (foldIt) x = folds (x); }
            if (foldIt)
            {
                _mm_store_ps (L->fg + b, _mm_add_ps (fg, _mm_load_ps (L->dfg + b)));
                _mm_store_ps (L->fmix + b, _mm_add_ps (fmix, _mm_load_ps (L->dfmix + b)));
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
            if (soaps[g])
            {
                _mm_store_ps (L->sp + b, _mm_add_ps (_mm_load_ps (L->sp + b), _mm_load_ps (L->dsp + b)));
                _mm_store_ps (L->sg + b, _mm_add_ps (_mm_load_ps (L->sg + b), _mm_load_ps (L->dsg + b)));
            }
            // prism: what is above the cut taken out, or (the twin) that alone
            if (cuts[g])
            {
                const __m128 z1 = _mm_load_ps (L->cz1 + b), z2 = _mm_load_ps (L->cz2 + b), a2 = _mm_load_ps (L->ca2 + b);
                const __m128 v3 = _mm_sub_ps (x, z2);
                const __m128 v1 = _mm_add_ps (_mm_mul_ps (_mm_load_ps (L->ca1 + b), z1), _mm_mul_ps (a2, v3));
                const __m128 v2 = _mm_add_ps (z2, _mm_add_ps (_mm_mul_ps (a2, z1), _mm_mul_ps (_mm_load_ps (L->ca3 + b), v3)));
                _mm_store_ps (L->cz1 + b, _mm_sub_ps (_mm_mul_ps (two, v1), z1));
                _mm_store_ps (L->cz2 + b, _mm_sub_ps (_mm_mul_ps (two, v2), z2));
                const __m128 high = _mm_sub_ps (_mm_sub_ps (x, _mm_mul_ps (_mm_set1_ps (1.41421356f), v1)), v2), c1 = _mm_load_ps (L->c1 + b), c2 = _mm_load_ps (L->c2 + b);
                x = _mm_add_ps (_mm_mul_ps (x, _mm_load_ps (L->c0 + b)), _mm_add_ps (_mm_mul_ps (high, c1), _mm_mul_ps (v1, c2)));
                _mm_store_ps (L->c1 + b, _mm_add_ps (c1, _mm_load_ps (L->dc1 + b)));
                _mm_store_ps (L->c2 + b, _mm_add_ps (c2, _mm_load_ps (L->dc2 + b)));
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
            const __m128 yl = _mm_mul_ps (y, gl), yr = _mm_mul_ps (y, gr);
            accL = _mm_add_ps (accL, yl);
            accR = _mm_add_ps (accR, yr);
            if (listen)
            {
                const __m128 low = _mm_load_ps (L->low + b), h = _mm_sub_ps (y, low);
                _mm_store_ps (L->low + b, _mm_add_ps (low, _mm_mul_ps (h, lowA)));
                const __m128 hl = _mm_mul_ps (h, gl), hr = _mm_mul_ps (h, gr);
                metL = _mm_add_ps (metL, hl); metR = _mm_add_ps (metR, hr);
                lone = _mm_add_ps (lone, _mm_add_ps (_mm_mul_ps (hl, hl), _mm_mul_ps (hr, hr)));
            }
            if (farMoves)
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
            if (twos[g])
            {
                _mm_store_ps (L->w1 + b, _mm_add_ps (_mm_load_ps (L->w1 + b), _mm_load_ps (L->dw1 + b)));
                _mm_store_ps (L->w2 + b, _mm_add_ps (_mm_load_ps (L->w2 + b), _mm_load_ps (L->dw2 + b)));
            }
            if (nm == 6)
            {
                _mm_store_ps (L->drT + b, _mm_add_ps (_mm_load_ps (L->drT + b), _mm_load_ps (L->ddrT + b)));
                _mm_store_ps (L->drC + b, _mm_add_ps (_mm_load_ps (L->drC + b), _mm_load_ps (L->ddrC + b)));
            }
            if (nm >= 4) _mm_store_ps (L->nbT + b, _mm_min_ps (one, _mm_add_ps (_mm_load_ps (L->nbT + b), _mm_load_ps (L->dnbT + b))));
            _mm_store_ps (L->phase + b, wrap01 (_mm_add_ps (ph, _mm_load_ps (L->inc + b))));
        }
        vL[s] = hsum (accL);
        vR[s] = hsum (accR);
        L->vFL[s] = hsum (accFL);
        L->vFR[s] = hsum (accFR);
        if (listen) { const float a = hsum (metL), b = hsum (metR); met += a * a + b * b; }
        if (placeOn) for (int q = 0; q < 4; ++q) L->vP[q][s] = hsum (accP[q]);
        if (keepHist) std::memcpy (L->hist + (size_t) (((histAt + s) & (kCtl * 2 - 1)) * kMaxLanes), cur, sizeof (float) * (size_t) (groups * 4));
        std::swap (prev, cur);
    }
    // the pure tones of split nodes (pool, mirrors)
    if (tonesOn)
    {
        alignas (16) __m128 sum[8][kCtl * 2];
        std::memset (sum, 0, sizeof (sum));
        bool far4 = farOn;
        for (int i = 0; i < kMaxNodes; ++i)
        {
            if (! glinting[(size_t) i]) continue;
            const int b = i * kGlints;
            __m128 ph = _mm_load_ps (L->tp + b), gl = _mm_load_ps (L->tl + b), gr = _mm_load_ps (L->tr + b);
            const __m128 inc = _mm_load_ps (L->ti + b), dgl = _mm_load_ps (L->dtl + b), dgr = _mm_load_ps (L->dtr + b);
            // (a mirror's copies: with a little of the octave above)
            const __m128 oct = _mm_set1_ps (0.12f);
            __m128 tone[kCtl * 2];
            // (a sine turned on by the same angle each sample, from where its phase is: over one block it stays exact)
            __m128 x, z, sn, cs;
            sincos4 (_mm_mul_ps (ph, _mm_set1_ps (kTwoPi)), x, z);
            sincos4 (_mm_mul_ps (inc, _mm_set1_ps (kTwoPi)), sn, cs);
            const bool withOct = refKind == Refract::Mirrors;
            for (int s = 0; s < nS; ++s)
            {
                const __m128 y = withOct ? _mm_add_ps (x, _mm_mul_ps (oct, _mm_sub_ps (one, _mm_mul_ps (two, _mm_mul_ps (x, x))))) : x;
                tone[s] = y;
                sum[0][s] = _mm_add_ps (sum[0][s], _mm_mul_ps (y, gl)); sum[1][s] = _mm_add_ps (sum[1][s], _mm_mul_ps (y, gr));
                gl = _mm_add_ps (gl, dgl); gr = _mm_add_ps (gr, dgr);
                const __m128 x2 = _mm_add_ps (_mm_mul_ps (x, cs), _mm_mul_ps (z, sn));
                z = _mm_sub_ps (_mm_mul_ps (z, cs), _mm_mul_ps (x, sn)); x = x2;
            }
            ph = wrap01 (_mm_add_ps (ph, _mm_mul_ps (inc, _mm_set1_ps ((float) nS))));
            _mm_store_ps (L->tp + b, ph); _mm_store_ps (L->tl + b, gl); _mm_store_ps (L->tr + b, gr);
            auto into = [&] (float* g, const float* dg, __m128* to) noexcept
            {
                __m128 v = _mm_load_ps (g + b);
                const __m128 d = _mm_load_ps (dg + b);
                for (int s = 0; s < nS; ++s) { to[s] = _mm_add_ps (to[s], _mm_mul_ps (tone[s], v)); v = _mm_add_ps (v, d); }
                _mm_store_ps (g + b, v);
            };
            if (far4) { into (L->tfl, L->dtfl, sum[2]); into (L->tfr, L->dtfr, sum[3]); }
            if (placeOn) for (int q = 0; q < 4; ++q) into (L->tpg[q], L->dtpg[q], sum[4 + q]);
        }
        for (int s = 0; s < nS; ++s) { vL[s] += hsum (sum[0][s]); vR[s] += hsum (sum[1][s]); }
        if (far4) for (int s = 0; s < nS; ++s) { L->vFL[s] += hsum (sum[2][s]); L->vFR[s] += hsum (sum[3][s]); }
        if (placeOn) for (int q = 0; q < 4; ++q) for (int s = 0; s < nS; ++s) L->vP[q][s] += hsum (sum[4 + q][s]);
    }
    histAt = (histAt + nS) & (kCtl * 2 - 1);
    if (evenKeep > 0.f) evenOut (hsum (lone) * 4.f * invNS, met * 4.f * invNS, dt);
    if (blend && ! smpOn)
    {
        // back to the wave alone: exactly, once the recording has faded
        bool left = false;
        for (int k = 0; k < nG * 4; ++k) { const int i = gs[k >> 2] * 4 + (k & 3); if (L->sm[i] < 1.0e-4f && L->sy[i] > 0.9999f) { L->sm[i] = 0.f; L->sy[i] = 1.f; } else left = true; }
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
    v.note = note; v.nodes = nodesNow; v.amp = level(); v.env2 = env2.v; v.env3 = env3.v; v.fenv = fenv.v; v.fmFade = fmNow; v.released = released;
    v.vel = vel; v.age = age; v.relAge = relAge; v.stage = amp.stage;
    const float top = entering ? loudest() : 1.f;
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
        v.alive[(size_t) i] = life[(size_t) i] * (entering ? ampN[(size_t) i].v / std::max (1.0e-3f, top) : 1.f);
        v.rush[(size_t) i] = rushOf (n.vr); v.flight[(size_t) i] = flightOf (std::max (0.f, n.fly));
        v.spring[(size_t) i] = springs ? springSemis (clamp01 (nv[NT::Spring][(size_t) i])) * sprP[(size_t) i] : 0.f;
    }
    v.refKind = refOn ? refNow : -1;
    if (refOn)
        for (int i = 0; i < nodesNow; ++i)
        {
            const auto& t = twin[(size_t) i];
            const int lane = slotOf[(size_t) i] < 0 ? -1 : kTwin0 + slotOf[(size_t) i];
            v.split[(size_t) i] = split[(size_t) i];
            v.tx[(size_t) i] = t.x; v.ty[(size_t) i] = t.y;
            v.tpitch[(size_t) i] = lane >= 0 ? L->pitchOff[lane] : t.semi;
            v.glow[(size_t) i] = lane >= 0 ? t.held : t.glow;
            for (int j = 0; j < kGlints; ++j)
            {
                const auto& m = copies[(size_t) i][(size_t) j];
                v.gx[(size_t) j][(size_t) i] = m.x; v.gy[(size_t) j][(size_t) i] = m.y; v.glint[(size_t) j][(size_t) i] = m.amt > 0.f ? m.lit * (0.25f + 0.75f * m.held) : 0.f;
            }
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
