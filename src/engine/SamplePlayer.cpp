#include "SamplePlayer.h"
#include "Simd.h"

namespace mz
{
namespace
{
// between samples: four points, a cubic, best for sound that fills at most half of its band, as every level does
// (Olli Niemitalo's optimal 2x interpolator)
inline float cubic (const float* d, double p) noexcept
{
    const int i = (int) (p + 8.0) - 8;
    const float z = (float) (p - (double) i) - 0.5f;
    const float e1 = d[i + 1] + d[i], o1 = d[i + 1] - d[i], e2 = d[i + 2] + d[i - 1], o2 = d[i + 2] - d[i - 1];
    const float c0 = e1 * 0.45645918406487612f + e2 * 0.04354173901996461f;
    const float c1 = o1 * 0.47236675362442071f + o2 * 0.17686613581136501f;
    const float c2 = e1 * -0.253674794204558521f + e2 * 0.25371918651882464f;
    const float c3 = o1 * -0.37917091811631082f + o2 * 0.11952965967158000f;
    const float c4 = e1 * 0.04252164479749607f + e2 * -0.04289144034653719f;
    return (((c4 * z + c3) * z + c2) * z + c1) * z + c0;
}
// four in a row at once (p, p + inc, ...): all of them at 0 or after
inline __m128 cubic4 (const float* d, double p, double inc) noexcept
{
    const __m128d pa = _mm_set_pd (p + inc, p), pb = _mm_set_pd (p + 3.0 * inc, p + 2.0 * inc);
    const __m128i ia = _mm_cvttpd_epi32 (pa), ib = _mm_cvttpd_epi32 (pb);
    const __m128 f = _mm_movelh_ps (_mm_cvtpd_ps (_mm_sub_pd (pa, _mm_cvtepi32_pd (ia))), _mm_cvtpd_ps (_mm_sub_pd (pb, _mm_cvtepi32_pd (ib))));
    alignas (16) int i[4];
    _mm_store_si128 ((__m128i*) i, _mm_unpacklo_epi64 (ia, ib));
    __m128 a = _mm_loadu_ps (d + i[0] - 1), b = _mm_loadu_ps (d + i[1] - 1), c = _mm_loadu_ps (d + i[2] - 1), e = _mm_loadu_ps (d + i[3] - 1);
    _MM_TRANSPOSE4_PS (a, b, c, e);                          // now the point before, the two either side, the one after
    const __m128 z = _mm_sub_ps (f, _mm_set1_ps (0.5f));
    const __m128 e1 = _mm_add_ps (c, b), o1 = _mm_sub_ps (c, b), e2 = _mm_add_ps (e, a), o2 = _mm_sub_ps (e, a);
    auto mix = [] (__m128 x, float g, __m128 y, float h) { return _mm_add_ps (_mm_mul_ps (x, _mm_set1_ps (g)), _mm_mul_ps (y, _mm_set1_ps (h))); };
    __m128 r = mix (e1, 0.04252164479749607f, e2, -0.04289144034653719f);
    r = _mm_add_ps (_mm_mul_ps (r, z), mix (o1, -0.37917091811631082f, o2, 0.11952965967158000f));
    r = _mm_add_ps (_mm_mul_ps (r, z), mix (e1, -0.253674794204558521f, e2, 0.25371918651882464f));
    r = _mm_add_ps (_mm_mul_ps (r, z), mix (o1, 0.47236675362442071f, o2, 0.17686613581136501f));
    return _mm_add_ps (_mm_mul_ps (r, z), mix (e1, 0.45645918406487612f, e2, 0.04354173901996461f));
}
// the recording at the level its speed asks for; silence outside it
struct Reader
{
    Reader (const Sample& s, double speed) noexcept
    {
        const int k = Sample::levelFor (speed);
        d = s.level (k); scale = Sample::levelScale (k); top = (double) s.levelLength (k) + 4.0;
    }
    float operator() (double pos) const noexcept
    {
        const double p = pos * scale;
        return p > -4.0 && p < top ? cubic (d, p) : 0.f;
    }
    const float* d; double scale, top;
};
// a grain's window: a raised cosine
const float* window() noexcept
{
    static const auto t = [] { std::array<float, 1026> a {}; for (int i = 0; i < 1026; ++i) a[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * std::min (1.f, (float) i / 1024.f)); return a; }();
    return t.data();
}
// the recording's samples in one cycle of its note
inline double cycleOf (const Sample& s) noexcept { return s.rate / (double) midiHz (s.rootMidi); }
inline double wrapIn (double x, double len) noexcept { return x - len * std::floor (x / len); }
}

SamplePlayer::SamplePlayer() { (void) window(); }

void SamplePlayer::again (Lane& a, float wait, bool fadeOld) noexcept
{
    if (fadeOld && a.on && a.wait <= 0.f && ! a.fresh) { a.oldHead = a.head; a.oldDir = a.dir; a.oldG = 1.f; }
    a.fresh = true; a.on = true; a.wait = wait;
}

void SamplePlayer::begin (const SampleRegion& r, uint32_t seed, float staggerSec, float srInt, bool wasSounding) noexcept
{
    wasSounding = wasSounding && r.sample != nullptr && r.sample == seen && r.mode == modeSeen;
    seen = r.sample; modeSeen = r.mode;
    if (r.sample == nullptr) return;
    for (int i = 0; i < kMaxLanes; ++i)
    {
        auto& a = l[(size_t) i];
        const uint32_t h = hash32 (seed ^ ((uint32_t) i * 0x9E3779B9u));
        a.rng = h | 1u;
        // (the first node at once, the others anywhere after it: a section, not a delay)
        const float late = i == 0 ? 0.f : (float) (h >> 8) * (1.f / 16777216.f);
        again (a, late * staggerSec * srInt, wasSounding);
        if (! wasSounding)
        {
            a.oldG = 0.f; a.amp = 0.f; a.shown = -1.f;
            a.ph = (float) (hash32 (h) >> 8) * (1.f / 16777216.f);
            for (auto& g : a.g) g.on = false;
        }
    }
}

void SamplePlayer::strike (int lane) noexcept { again (l[(size_t) juce::jlimit (0, kMaxLanes - 1, lane)], 0.f, true); }

void SamplePlayer::render (const Block& b, float* out) noexcept
{
    if (b.r.sample != seen || b.r.mode != modeSeen)
    {
        // another recording (or way of playing it) under a held note: it starts over
        for (auto& a : l)
        {
            a.fresh = true; a.on = true; a.wait = 0.f;
            a.oldG = 0.f;
            for (auto& g : a.g) g.on = false;
        }
        seen = b.r.sample; modeSeen = b.r.mode;
    }
    for (int k = 0; k < b.lanes + b.twins; ++k)
    {
        const int i = k < b.lanes ? k : kTwin0 + k - b.lanes, who = k < b.lanes ? k : (int) b.twinOf[k - b.lanes];
        if (who < 0) { for (int n = 0; n < b.nS; ++n) out[n * b.stride + i] = 0.f; continue; }
        auto& a = l[(size_t) i];
        if (a.fresh)
        {
            a.fresh = false; a.first = true; a.dir = 1; a.looping = false; a.next = 0.f;
            a.head = b.r.mode == 0 ? b.start : 0.0;
            a.rise = b.start > 0.5 ? 0.f : 1.f;
            if (b.anchor && i == b.lanes - 1) a.wait = 0.f;
        }
        switch (b.r.mode)
        {
            case 1: grains (a, i, b, out + i); break;
            case 2: partial (a, i, who, b, out + i); break;
            default: keys (a, i, b, out + i); break;
        }
    }
}

// ---------------------------------------------------------------- keys
void SamplePlayer::keys (Lane& a, int i, const Block& b, float* out) noexcept
{
    const auto& r = b.r;
    const Sample& s = *r.sample;
    const int st = b.stride;
    const double speed = std::min (512.0, s.rate / (double) b.srInt * std::exp2 ((double) b.semi[i] / 12.0));
    const Reader rd (s, speed);
    const double per = cycleOf (s);
    int n = 0;
    if (a.wait > 0.f)
    {
        const int w = std::min (b.nS, (int) std::ceil (a.wait));
        a.wait -= (float) w;
        for (; n < w; ++n) out[n * st] = 0.f;
    }
    const int from = n;
    const bool there = r.loop == 2;
    const double A = r.loopA, B = r.loopB, len = std::max (1.0, B - A);
    const bool want = r.loop != 0 && ! (r.loop == 3 && b.released);
    if (! there) a.dir = 1;
    // (a loop let go in the middle of its crossfade finishes it first)
    if (want) { if (a.head < B) a.looping = true; }
    else if (! (a.looping && ! there && r.fade > 0.0 && a.head > B - r.fade)) a.looping = false;
    if (a.on && n < b.nS)
    {
        const double out3 = std::max (1.0, std::min (0.003 * (double) b.srInt * speed, 0.1 * std::max (1.0, r.end - b.start)));      // fades out over 3 ms at its end
        const double edge = a.looping ? (there ? B : B - r.fade) : r.end - out3;
        const bool plain = b.bend == nullptr && a.rise >= 1.f && a.dir > 0 && a.head + speed * (double) (b.nS - n + 1) < edge;
        if (plain)
        {
            double p = a.head * rd.scale;
            const double inc = speed * rd.scale;
            if (p >= 0.0 && p + inc * (double) (b.nS - n) < rd.top)
            {
                alignas (16) float v[4];
                for (; n + 4 <= b.nS; n += 4, p += 4.0 * inc)
                {
                    _mm_store_ps (v, cubic4 (rd.d, p, inc));
                    for (int j = 0; j < 4; ++j) out[(n + j) * st] = v[j];
                }
                for (; n < b.nS; ++n, p += inc) out[n * st] = cubic (rd.d, p);
            }
            else for (; n < b.nS; ++n, p += inc) out[n * st] = p > -4.0 && p < rd.top ? cubic (rd.d, p) : 0.f;
            a.head = p / rd.scale;
        }
        else
        {
            const float riseBy = 1.f / (0.001f * b.srInt);
            for (; n < b.nS && a.on; ++n)
            {
                const double off = b.bend != nullptr ? (double) b.bend[n * st + i] * per : 0.0;
                float y = rd (a.head + off);
                if (a.looping)
                {
                    if (! there && r.fade > 0.5 && a.head > B - r.fade)
                    {
                        // the end fades into the stretch before the loop's start, as loud all the way however alike the two are
                        const float t = (float) ((a.head - (B - r.fade)) / r.fade), u = 1.f - t;
                        y = (y * u + rd (a.head - len + off) * t) / std::sqrt (std::max (0.05f, u * u + t * t + 2.f * u * t * r.likeness));
                    }
                }
                else if (r.end - a.head < out3) y *= (float) std::max (0.0, (r.end - a.head) / out3);
                if (a.rise < 1.f) { y *= a.rise; a.rise = std::min (1.f, a.rise + riseBy); }
                out[n * st] = y;
                a.head += (double) a.dir * speed;
                if (a.looping)
                {
                    if (there)
                    {
                        if (a.dir > 0 && a.head >= B) { a.head = std::max (A, 2.0 * B - a.head); a.dir = -1; }
                        else if (a.dir < 0 && a.head <= A) { a.head = std::min (B, 2.0 * A - a.head); a.dir = 1; }
                    }
                    else if (a.head >= B) { a.head = A + wrapIn (a.head - A, len); if (! want) a.looping = false; }
                }
                else if (a.head >= r.end) a.on = false;
            }
        }
    }
    for (; n < b.nS; ++n) out[n * st] = 0.f;
    // what it played before it was started again: gone in 4 ms
    if (a.oldG > 0.f)
    {
        const float step = 1.f / (0.004f * b.srInt);
        for (int k = 0; k < b.nS && a.oldG > 0.f; ++k)
        {
            if (a.oldHead < r.end) out[k * st] += rd (a.oldHead) * a.oldG;
            a.oldHead += (double) a.oldDir * speed;
            a.oldG -= step;
        }
        a.oldG = std::max (0.f, a.oldG);
    }
    a.shown = a.on && from < b.nS ? (float) (a.head / (double) s.length) : -1.f;
}

// ---------------------------------------------------------------- where grains and partials are in the recording
// from the lane's own spot, moving at `speed`, round the loop when there is one. false: it has run out
bool SamplePlayer::moveOn (Lane& a, int i, const Block& b, double& where) const noexcept
{
    const auto& r = b.r;
    const bool want = r.loop != 0 && ! (r.loop == 3 && b.released);
    float u = (b.spot != nullptr ? clamp01 (b.spot[i]) : 0.f) + (b.fieldX != nullptr ? b.place * clamp01 (b.fieldX[i]) : 0.f);
    if (u > 1.f) u -= 1.f;
    u = std::min (u, 0.9995f);
    const double top = want ? r.loopB : r.end;
    const double base = b.start + (double) u * std::max (0.0, top - b.start);
    if (a.looping && ! want) a.head = a.oldHead - base;               // (let go: on from where it is, to the end)
    a.looping = want;
    double p = base + a.head;
    a.head += (double) b.speed * r.sample->rate / (double) b.srInt * (double) b.nS;
    const double len = std::max (1.0, r.loopB - r.loopA);
    if (want)
    {
        if (p >= r.loopB || (b.speed < 0.f && p < r.loopA))
        {
            if (r.loop == 2) { const double q = wrapIn (p - r.loopA, 2.0 * len); p = r.loopA + (q < len ? q : 2.0 * len - q); }
            else p = r.loopA + wrapIn (p - r.loopA, len);
        }
    }
    else if (p >= r.end || p < std::min (b.start, base) - 1.0) { a.on = false; return false; }
    a.oldHead = p;
    where = p;
    return true;
}

// ---------------------------------------------------------------- grains
void SamplePlayer::grains (Lane& a, int i, const Block& b, float* out) noexcept
{
    const auto& r = b.r;
    const Sample& s = *r.sample;
    const int st = b.stride;
    for (int n = 0; n < b.nS; ++n) out[n * st] = 0.f;
    const double speed = std::min (512.0, s.rate / (double) b.srInt * std::exp2 ((double) b.semi[i] / 12.0));
    const Reader rd (s, speed);
    const float* win = window();
    const float len = std::max (64.f, b.grain * b.srInt), dens = juce::jlimit (0.1f, 4.f, b.density), gap = len / dens;
    const double per = cycleOf (s);
    auto rnd = [&a] { a.rng ^= a.rng << 13; a.rng ^= a.rng >> 17; a.rng ^= a.rng << 5; return (float) (a.rng >> 8) * (1.f / 16777216.f); };
    double where = 0.0;
    bool go = a.on;
    float first = 0.f;                                     // output samples into this block where it may begin
    if (go && a.wait > 0.f)
    {
        if (a.wait >= (float) b.nS) { a.wait -= (float) b.nS; go = false; }
        else { first = a.wait; a.wait = 0.f; }
    }
    if (go) go = moveOn (a, i, b, where);
    if (go)
    {
        auto put = [&] (double pos, float age, float wait, float rise) {
            Grain* g = nullptr;
            for (auto& q : a.g) if (! q.on) { g = &q; break; }
            if (g == nullptr) { g = &a.g[0]; for (auto& q : a.g) if (q.age / q.len > g->age / g->len) g = &q; }
            *g = { pos, age, len, wait, rise, true };
        };
        const double room = (double) len * speed;          // of the recording, that a grain reads
        auto keepIn = [&] (double p) { return std::max (b.start, std::min (p, r.end - room)); };
        if (a.first)
        {
            // it begins as if it had been going: the grains that would be sounding now, all from the same place
            a.first = false;
            const float at = rnd() * gap;
            if (dens < 1.99f) { put (keepIn (where), 0.5f * len, first, 0.f); a.next = first + gap * (0.5f + 0.5f * rnd()); }
            else
            {
                const double p = keepIn (where);
                for (float age = at; age < len; age += gap) put (p, age, first, 0.f);
                a.next = first + gap - at;
            }
        }
        while (a.next < (float) b.nS)
        {
            const float at = std::max (0.f, a.next);
            double p = keepIn (where + (b.jitter > 0.f ? (double) ((rnd() * 2.f - 1.f) * b.jitter) * s.rate : 0.0));
            if (s.pitched)
            {
                // in step with the grain before it (whole cycles apart): a held note stays whole
                const Grain* last = nullptr;
                for (const auto& q : a.g) if (q.on && (last == nullptr || q.age < last->age)) last = &q;
                if (last != nullptr)
                {
                    const double q = last->pos + speed * (double) std::max (0.f, at - last->wait);
                    p = q + std::round ((p - q) / per) * per;
                }
            }
            put (p, 0.f, at, 1.f);
            a.next += gap;
        }
        a.next -= (float) b.nS;
    }
    const float g0 = s.pitched ? 1.f / std::max (1.f, dens * 0.5f) : 1.f / std::sqrt (std::max (1.f, dens * 0.375f));
    const float riseBy = 1.f / (0.002f * b.srInt);
    for (auto& g : a.g)
    {
        if (! g.on) continue;
        int n = 0;
        if (g.wait > 0.f) { n = std::min (b.nS, (int) std::ceil (g.wait)); g.wait -= (float) n; }
        const float k = 1024.f / g.len;
        if (n == 0 && b.bend == nullptr && g.rise >= 1.f && g.age + (float) b.nS < g.len && g.pos >= 0.0 && (g.pos + speed * (double) b.nS) * rd.scale < rd.top)
        {
            // the most of the time: four at once, the window as a sine squared
            const float w0 = kPi / g.len;
            const double inc = speed * rd.scale;
            double p = g.pos * rd.scale;
            __m128 ph = _mm_mul_ps (_mm_add_ps (_mm_set1_ps (g.age), _mm_set_ps (3.f, 2.f, 1.f, 0.f)), _mm_set1_ps (w0));
            const __m128 on = _mm_set1_ps (4.f * w0), gv = _mm_set1_ps (g0);
            alignas (16) float v[4];
            for (; n + 4 <= b.nS; n += 4, p += 4.0 * inc)
            {
                const __m128 w = simd::sin4 (ph);
                ph = _mm_add_ps (ph, on);
                _mm_store_ps (v, _mm_mul_ps (_mm_mul_ps (cubic4 (rd.d, p, inc), gv), _mm_mul_ps (w, w)));
                for (int j = 0; j < 4; ++j) out[(n + j) * st] += v[j];
            }
            g.pos += speed * (double) n; g.age += (float) n;
        }
        for (; n < b.nS; ++n)
        {
            if (g.age >= g.len) { g.on = false; break; }
            const float x = g.age * k;
            const int xi = std::min (1024, (int) x);
            float w = win[xi] + (win[xi + 1] - win[xi]) * (x - (float) xi);
            if (g.rise < 1.f) { w *= g.rise; g.rise += riseBy; }
            out[n * st] += rd (g.pos + (b.bend != nullptr ? (double) b.bend[n * st + i] * per : 0.0)) * w * g0;
            g.pos += speed; g.age += 1.f;
        }
    }
    a.shown = go ? (float) (where / (double) s.length) : (a.on && a.wait <= 0.f ? a.shown : -1.f);
}

// ---------------------------------------------------------------- partials
void SamplePlayer::partial (Lane& a, int i, int node, const Block& b, float* out) noexcept
{
    using namespace simd;
    const Sample& s = *b.r.sample;
    const auto& p = s.partials;
    const int st = b.stride, N = juce::jlimit (1, Sample::kPartials, b.nodes);
    const bool anchor = b.anchor && i == b.lanes - 1;
    const int k = p.order[(size_t) (anchor ? 1 : N)][(size_t) (anchor ? 0 : std::min (node, Sample::kPartials - 1))];
    double where = 0.0;
    bool go = a.on;
    if (go && a.wait > 0.f) { a.wait -= (float) b.nS; go = false; }
    if (go) go = moveOn (a, i, b, where);
    float target = 0.f, dev = 0.f;
    if (go && p.frames > 1)
    {
        const double f = juce::jlimit (0.0, (double) (p.frames - 1) - 1e-6, where / p.hop);
        const int f0 = (int) f;
        const float t = (float) (f - f0);
        const size_t q0 = (size_t) (f0 * Sample::kPartials + k), q1 = q0 + (size_t) Sample::kPartials;
        target = p.amp[q0] + (p.amp[q1] - p.amp[q0]) * t;
        dev = p.dev[q0] + (p.dev[q1] - p.dev[q0]) * t;
        // more nodes than partials: they share
        if (N > p.count && ! anchor) target /= std::sqrt ((float) ((N - 1 - node % p.count) / p.count + 1));
    }
    const float hz = midiHz (s.rootMidi) * p.ratio[(size_t) k] * std::exp2 ((b.semi[i] + dev) / 12.f);
    if (hz > 0.45f * b.srInt) target = 0.f;
    a.shown = go ? (float) (where / (double) s.length) : -1.f;
    const float inc = std::min (0.49f, hz / b.srInt);
    const float da = (target - a.amp) / (float) b.nS;
    if (a.amp <= 0.f && target <= 0.f) { for (int n = 0; n < b.nS; ++n) out[n * st] = 0.f; a.ph = a.ph + inc * (float) b.nS; a.ph -= std::floor (a.ph); a.amp = 0.f; return; }
    alignas (16) float v[4], bd[4] = { 0.f, 0.f, 0.f, 0.f };
    __m128 ph = _mm_add_ps (_mm_set1_ps (a.ph), _mm_mul_ps (_mm_set_ps (3.f, 2.f, 1.f, 0.f), _mm_set1_ps (inc)));
    __m128 am = _mm_add_ps (_mm_set1_ps (a.amp), _mm_mul_ps (_mm_set_ps (3.f, 2.f, 1.f, 0.f), _mm_set1_ps (da)));
    const __m128 inc4 = _mm_set1_ps (inc * 4.f), da4 = _mm_set1_ps (da * 4.f);
    for (int n = 0; n < b.nS; n += 4)
    {
        const int m = std::min (4, b.nS - n);
        __m128 q = ph;
        if (b.bend != nullptr) { for (int j = 0; j < m; ++j) bd[j] = b.bend[(n + j) * st + i]; q = _mm_add_ps (q, _mm_load_ps (bd)); }
        _mm_store_ps (v, _mm_mul_ps (am, sin2pi4 (q)));
        for (int j = 0; j < m; ++j) out[(n + j) * st] = v[j];
        ph = _mm_add_ps (ph, inc4); ph = wrap01 (ph);
        am = _mm_add_ps (am, da4);
    }
    a.ph += inc * (float) b.nS; a.ph -= std::floor (a.ph);
    a.amp = target;
}
} // namespace mz
