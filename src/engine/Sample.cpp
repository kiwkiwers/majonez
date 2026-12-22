#include "Sample.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <emmintrin.h>

namespace mz
{
namespace
{
constexpr double kPiD = 3.14159265358979323846;
constexpr double kMaxRate = 50000.0;                 // a faster recording (88.2, 96, 192 kHz) comes down by halves

double bessel0 (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 40; ++k) { t *= (x * 0.5 / k) * (x * 0.5 / k); s += t; if (t < 1e-14 * s) break; } return s; }

// a low pass, 2 * half + 1 taps, its middle at `half` (Kaiser, about 80 dB down)
std::vector<float> lowpass (double cutoff, int half)
{
    std::vector<double> h ((size_t) (2 * half + 1));
    double sum = 0.0;
    for (int i = -half; i <= half; ++i)
    {
        const double x = 2.0 * cutoff * i;
        const double s = i == 0 ? 1.0 : std::sin (kPiD * x) / (kPiD * x);
        const double u = (double) i / (double) (half + 1);
        h[(size_t) (i + half)] = s * bessel0 (8.0 * std::sqrt (1.0 - u * u)) / bessel0 (8.0);
        sum += h[(size_t) (i + half)];
    }
    std::vector<float> f (h.size());
    for (size_t i = 0; i < h.size(); ++i) f[i] = (float) (h[i] / sum);
    return f;
}
float dot (const float* a, const float* b, int n) noexcept
{
    __m128 s = _mm_setzero_ps();
    int i = 0;
    for (; i + 4 <= n; i += 4) s = _mm_add_ps (s, _mm_mul_ps (_mm_loadu_ps (a + i), _mm_loadu_ps (b + i)));
    alignas (16) float v[4];
    _mm_store_ps (v, s);
    float r = v[0] + v[1] + v[2] + v[3];
    for (; i < n; ++i) r += a[i] * b[i];
    return r;
}
// every other sample of x, low-passed (sample 0 stays sample 0)
std::vector<float> halved (const float* x, int n, double cutoff)
{
    constexpr int H = 84;
    static const auto deep = lowpass (0.12, H), gentle = lowpass (0.232, H);
    const auto& h = cutoff < 0.2 ? deep : gentle;
    std::vector<float> pad ((size_t) (n + 2 * H + 2), 0.f);
    std::copy (x, x + n, pad.begin() + H);
    std::vector<float> out ((size_t) ((n + 1) / 2));
    for (int i = 0; i < (int) out.size(); ++i) out[(size_t) i] = dot (pad.data() + 2 * i, h.data(), 2 * H + 1);
    return out;
}
// how alike x at a and at b are, over w samples around each (every `step`th), b moved by a fraction
struct Alike { double r = 0.0, da = 0.0, db = 0.0; };
Alike alike (const Sample& s, int a, int b, int w, int step) noexcept
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (int i = -w / 2; i < w / 2; i += step)
    {
        const double x = s.at (a + i), y = s.at (b + i);
        ab += x * y; aa += x * x; bb += y * y;
    }
    const double k = (double) step / (double) std::max (1, w);
    return { ab / std::sqrt (std::max (1e-14, aa * bb)), std::sqrt (aa * k), std::sqrt (bb * k) };
}
double dB (double a) noexcept { return 20.0 * std::log10 (std::max (1e-9, a)); }
}

// ---------------------------------------------------------------- made ready
std::shared_ptr<const Sample> Sample::make (const juce::String& name, const float* mono, int n, double rate, juce::String* error, float fileLoopA, float fileLoopB)
{
    auto fail = [&] (const char* why) -> std::shared_ptr<const Sample> { if (error != nullptr) *error = why; return nullptr; };
    if (mono == nullptr || n < 64 || ! (rate >= 1000.0)) return fail ("it is too short");
    const int whole = n;
    n = (int) std::min ((double) n, rate * kMaxSeconds);
    fileLoopA *= (float) whole / (float) n; fileLoopB *= (float) whole / (float) n;
    std::vector<float> x (mono, mono + n);
    double mean = 0.0;
    for (float v : x) { if (! std::isfinite (v)) return fail ("it holds something that is not sound"); mean += v; }
    mean /= (double) n;
    for (float& v : x) v -= (float) mean;
    while (rate > kMaxRate) { x = halved (x.data(), (int) x.size(), 0.25); rate *= 0.5; }
    float top = 0.f;
    for (float v : x) top = std::max (top, std::abs (v));
    if (top < 1e-5f) return fail ("it is silent");
    // (16 bits of its own loudest sample: what is saved with the sound is exactly what plays now)
    std::vector<int16_t> q (x.size());
    for (size_t i = 0; i < x.size(); ++i) q[i] = (int16_t) juce::jlimit (-32767, 32767, (int) std::lround (x[i] / top * 32700.f));
    auto s = std::make_shared<Sample>();
    s->name = name; s->rate = rate;
    s->build (q);
    if (fileLoopA >= 0.f && fileLoopB <= 1.0001f && fileLoopB > fileLoopA) { s->loops = true; s->loopA = fileLoopA; s->loopB = std::min (1.f, fileLoopB); }
    {
        // packed for saving
        juce::MemoryBlock mb;
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream> (mb, false);
        juce::FlacAudioFormat ff;
        if (auto w = ff.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (std::round (rate)).withNumChannels (1).withBitsPerSample (16).withQualityOptionIndex (5)))
        {
            std::vector<int> wide (q.size());
            for (size_t i = 0; i < q.size(); ++i) wide[i] = (int) q[i] * 65536;
            const int* chans[] = { wide.data(), nullptr };
            w->write (chans, (int) wide.size());
        }
        s->flac = std::move (mb);
    }
    return s;
}

std::shared_ptr<const Sample> Sample::fromPacked (const juce::String& name, const juce::MemoryBlock& flac, double rate)
{
    juce::FlacAudioFormat ff;
    std::unique_ptr<juce::AudioFormatReader> r (ff.createReaderFor (new juce::MemoryInputStream (flac, false), true));
    if (r == nullptr || r->lengthInSamples < 64 || r->lengthInSamples > (juce::int64) (kMaxRate * kMaxSeconds) + 1024) return nullptr;
    const int n = (int) r->lengthInSamples;
    std::vector<int> wide ((size_t) n);
    int* chans[] = { wide.data() };
    if (! r->read (chans, 1, 0, n, false)) return nullptr;
    std::vector<int16_t> q ((size_t) n);
    for (int i = 0; i < n; ++i) q[(size_t) i] = (int16_t) (wide[(size_t) i] >> 16);
    auto s = std::make_shared<Sample>();
    s->name = name;
    s->rate = rate >= 1000.0 && rate <= kMaxRate ? rate : r->sampleRate;
    s->build (q);
    s->flac = flac;
    return s;
}

void Sample::build (const std::vector<int16_t>& q)
{
    length = (int) q.size();
    std::vector<float> x (q.size());
    for (size_t i = 0; i < q.size(); ++i) x[i] = (float) q[i] / 32700.f;
    uint64_t h = 1469598103934665603ull;
    for (auto v : q) h = (h ^ (uint64_t) (uint16_t) v) * 1099511628211ull;
    hash = h ^ (uint64_t) length ^ ((uint64_t) std::llround (rate) << 32);

    // level 0: twice the rate. The recording's own samples, and one between every two
    {
        constexpr int H = 32;
        static const auto half = [] {
            std::array<float, H> t {};
            double sum = 0.0;
            for (int j = 0; j < H; ++j)
            {
                const double d = j + 0.5, u = d / (H + 0.5);
                const double v = std::sin (kPiD * d) / (kPiD * d) * bessel0 (7.0 * std::sqrt (1.0 - u * u)) / bessel0 (7.0);
                t[(size_t) j] = (float) v; sum += 2.0 * v;
            }
            for (float& v : t) v = (float) (v / sum);
            return t;
        }();
        auto& l = levels[0];
        l.assign ((size_t) (2 * length + 2 * kGuard), 0.f);
        std::vector<float> pad ((size_t) (length + 2 * H + 2), 0.f);
        std::copy (x.begin(), x.end(), pad.begin() + H);
        for (int i = 0; i < length; ++i)
        {
            l[(size_t) (kGuard + 2 * i)] = x[(size_t) i];
            const float* p = pad.data() + H + i;
            float s = 0.f;
            for (int j = 0; j < H; ++j) s += half[(size_t) j] * (p[-j] + p[1 + j]);
            l[(size_t) (kGuard + 2 * i + 1)] = s;
        }
    }
    for (int k = 1; k < kLevels; ++k)
    {
        const auto& up = levels[(size_t) k - 1];
        const auto d = halved (up.data() + kGuard, (int) up.size() - 2 * kGuard, 0.12);
        auto& l = levels[(size_t) k];
        l.assign (d.size() + 2 * (size_t) kGuard, 0.f);
        std::copy (d.begin(), d.end(), l.begin() + kGuard);
    }

    // its loudest third of a second, brought near a wavetable's level
    {
        const int w = juce::jlimit (1, length, (int) (rate * 0.3));
        double e = 0.0, best = 0.0;
        for (int i = 0; i < length; ++i) { e += (double) x[(size_t) i] * x[(size_t) i]; if (i >= w) e -= (double) x[(size_t) (i - w)] * x[(size_t) (i - w)]; best = std::max (best, e); }
        gain = juce::jlimit (1.f, 2.5f, (float) (0.35 / std::sqrt (std::max (1e-9, best / w))));
    }
    peaks.resize ((size_t) ((length + kPeak - 1) / kPeak));
    for (size_t b = 0; b < peaks.size(); ++b)
    {
        float lo = 1e9f, hi = -1e9f;
        for (int i = (int) b * kPeak; i < std::min (length, ((int) b + 1) * kPeak); ++i) { lo = std::min (lo, x[(size_t) i]); hi = std::max (hi, x[(size_t) i]); }
        peaks[b] = { lo, hi };
    }
    findEnds (x);
    findNote (x);
    loops = findLoop (startAt, endAt, loopA, loopB);
    findPartials (x);
}

void Sample::range (double from, double to, float& lo, float& hi) const noexcept
{
    lo = 1e9f; hi = -1e9f;
    const int a = juce::jlimit (0, length, (int) std::floor (from)), b = juce::jlimit (0, length, (int) std::ceil (to));
    if (b - a < 3 * kPeak) { for (int i = a; i < b; ++i) { lo = std::min (lo, at (i)); hi = std::max (hi, at (i)); } }
    else for (int k = a / kPeak; k <= (b - 1) / kPeak && k < (int) peaks.size(); ++k) { lo = std::min (lo, peaks[(size_t) k].first); hi = std::max (hi, peaks[(size_t) k].second); }
    if (lo > hi) lo = hi = 0.f;
}

// ---------------------------------------------------------------- where it begins and ends
void Sample::findEnds (const std::vector<float>& x)
{
    const int w = std::max (8, (int) (rate * 0.005)), blocks = std::max (1, length / w);
    std::vector<double> e ((size_t) blocks, 0.0);
    double top = 0.0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = b * w; i < (b + 1) * w && i < length; ++i) e[(size_t) b] += (double) x[(size_t) i] * x[(size_t) i];
        e[(size_t) b] = std::sqrt (e[(size_t) b] / w);
        top = std::max (top, e[(size_t) b]);
    }
    int a = 0, z = blocks - 1;
    while (a < z && e[(size_t) a] < top * 0.005) ++a;             // 46 dB under its loudest
    while (z > a && e[(size_t) z] < top * 0.002) --z;             // 54 dB: a tail rings out
    const int from = std::max (0, a * w - (int) (rate * 0.003)), to = std::min (length, (z + 1) * w + (int) (rate * 0.02));
    startAt = from < (int) (rate * 0.006) ? 0.f : (float) from / (float) length;
    endAt = length - to < (int) (rate * 0.03) ? 1.f : (float) to / (float) length;
}

// ---------------------------------------------------------------- its note
// the period at which it best repeats, in windows across it (McLeod's normalised square difference), then the middle
// of what they say, louder and clearer windows counting for more
void Sample::findNote (const std::vector<float>& x)
{
    constexpr int W = 4096, order = 13, F = 1 << order;
    juce::dsp::FFT fft (order);
    const int a = (int) (startAt * (float) length), z = (int) (endAt * (float) length);
    const int span = std::max (1, z - a - W), count = juce::jlimit (1, 48, span / (W / 4) + 1);
    struct Hit { double oct, w; };
    std::vector<Hit> hits;
    double all = 0.0;
    std::vector<float> buf ((size_t) (2 * F));
    std::vector<double> nsdf ((size_t) W);
    std::vector<double> loud;
    std::vector<std::pair<double, double>> found;                 // (period, clarity) of each window
    for (int k = 0; k < count; ++k)
    {
        const int s0 = a + (count > 1 ? (int) ((double) k / (count - 1) * span) : 0);
        std::fill (buf.begin(), buf.end(), 0.f);
        double e = 0.0;
        for (int i = 0; i < W; ++i) { const float v = s0 + i < length ? x[(size_t) (s0 + i)] : 0.f; buf[(size_t) i] = v; e += (double) v * v; }
        loud.push_back (std::sqrt (e / W));
        found.push_back ({ 0.0, 0.0 });
        if (e < 1e-9) continue;
        std::vector<float> w (buf.begin(), buf.begin() + W);
        fft.performRealOnlyForwardTransform (buf.data(), true);
        for (int i = 0; i <= F / 2; ++i) { const float re = buf[(size_t) (2 * i)], im = buf[(size_t) (2 * i + 1)]; buf[(size_t) (2 * i)] = re * re + im * im; buf[(size_t) (2 * i + 1)] = 0.f; }
        fft.performRealOnlyInverseTransform (buf.data());
        double m = 2.0 * e;
        const int maxLag = W * 6 / 10;
        for (int t = 0; t < maxLag; ++t)
        {
            if (t > 0) m -= (double) w[(size_t) (t - 1)] * w[(size_t) (t - 1)] + (double) w[(size_t) (W - t)] * w[(size_t) (W - t)];
            nsdf[(size_t) t] = m > 1e-12 ? 2.0 * buf[(size_t) t] / m : 0.0;
        }
        // the tops of its positive stretches, after the first dip
        const int minLag = std::max (4, (int) (rate / 5000.0));
        int t = 1;
        while (t < maxLag && nsdf[(size_t) t] > 0.0) ++t;
        std::vector<int> tops;
        double best = 0.0;
        while (t < maxLag - 1)
        {
            while (t < maxLag - 1 && nsdf[(size_t) t] <= 0.0) ++t;
            int at = t;
            while (t < maxLag - 1 && nsdf[(size_t) t] > 0.0) { if (nsdf[(size_t) t] > nsdf[(size_t) at]) at = t; ++t; }
            if (at >= minLag && at < maxLag - 1 && nsdf[(size_t) at] > 0.0) { tops.push_back (at); best = std::max (best, nsdf[(size_t) at]); }
        }
        int pick = -1;
        for (int c : tops) if (nsdf[(size_t) c] >= 0.9 * best) { pick = c; break; }
        if (pick < 0) continue;
        auto top = [&] (int c, double& v) {
            const double ya = nsdf[(size_t) c - 1], yb = nsdf[(size_t) c], yc = nsdf[(size_t) c + 1], d = ya - 2.0 * yb + yc;
            const double o = d < 0.0 ? juce::jlimit (-0.5, 0.5, 0.5 * (ya - yc) / d) : 0.0;
            v = yb - 0.25 * (ya - yc) * o;
            return (double) c + o;
        };
        double clear = 0.0, per = top (pick, clear);
        // several periods on, the same top tells the period more finely
        for (int mult = 2; mult <= 12; ++mult)
        {
            const double want = per * mult;
            const int r = std::max (1, (int) (per * 0.2));
            if (want + r + 2 >= maxLag) break;
            int at = (int) want;
            for (int c = std::max (1, (int) want - r); c <= (int) want + r; ++c) if (nsdf[(size_t) c] > nsdf[(size_t) at]) at = c;
            double v = 0.0;
            const double p2 = top (at, v) / mult;
            if (v < 0.85 * clear || std::abs (p2 / per - 1.0) > 0.03) break;
            per = p2;
        }
        found.back() = { per, clear };
    }
    double top = 0.0;
    for (double l : loud) top = std::max (top, l);
    for (size_t k = 0; k < loud.size(); ++k)
    {
        if (loud[k] < top * 0.02) continue;
        const double w = std::sqrt (loud[k]);
        all += w;
        if (found[k].second > 0.72 && found[k].first > 0.0) hits.push_back ({ std::log2 (rate / found[k].first), w * found[k].second });
    }
    pitched = false; rootMidi = 60.f;
    if (hits.empty()) return;
    std::sort (hits.begin(), hits.end(), [] (const Hit& p, const Hit& q) { return p.oct < q.oct; });
    double sum = 0.0, half = 0.0;
    for (const auto& q : hits) sum += q.w;
    double mid = hits.back().oct;
    for (const auto& q : hits) { half += q.w; if (half >= sum * 0.5) { mid = q.oct; break; } }
    double near = 0.0, mean = 0.0;
    for (const auto& q : hits) if (std::abs (q.oct - mid) < 0.75 / 12.0) { near += q.w; mean += q.w * q.oct; }
    if (near < all * 0.35) return;                       // most of it has no note, or wanders all over
    const double hz = std::exp2 (mean / near);
    if (hz < 20.0 || hz > 5000.0) return;
    pitched = true;
    rootMidi = (float) (69.0 + 12.0 * std::log2 (hz / 440.0));
}

// ---------------------------------------------------------------- where it loops
float Sample::matchLoopEnd (float loopStart, float near) const
{
    const double per = pitched ? rate / (double) midiHz (rootMidi) : 0.0;
    const int w = pitched ? juce::jlimit (128, 4096, (int) (per * 4.0)) : 1024;
    const int R = pitched ? std::max (4, (int) (per * 0.75)) : (int) (rate * 0.004);
    const int a = (int) std::lround ((double) loopStart * length), b = (int) std::lround ((double) near * length);
    const int coarse = std::max (1, R / 48), step = std::max (1, w / 512);
    int best = b; double br = -2.0;
    for (int o = -R; o <= R; o += coarse) { const double r = alike (*this, a, b + o, w, step).r; if (r > br) { br = r; best = b + o; } }
    // to the sample, then between samples
    int fine = best; br = -2.0;
    for (int o = best - coarse; o <= best + coarse; ++o) { const double r = alike (*this, a, o, w, 1).r; if (r > br) { br = r; fine = o; } }
    const double ra = alike (*this, a, fine - 1, w, 1).r, rc = alike (*this, a, fine + 1, w, 1).r, d = ra - 2.0 * br + rc;
    const double frac = d < 0.0 ? juce::jlimit (-0.5, 0.5, 0.5 * (ra - rc) / d) : 0.0;
    return (float) juce::jlimit (0.0, 1.0, ((double) fine + frac) / (double) length);
}

float Sample::nearestCrossing (float at01, int reach) const
{
    const int c = (int) std::lround ((double) at01 * length);
    for (int o = 0; o <= reach; ++o)
        for (int s : { c - o, c + o })
            if (s >= 0 && s + 1 < length && at (s) <= 0.f && at (s + 1) > 0.f)
            {
                const double f = (double) at (s) / ((double) at (s) - (double) at (s + 1));
                return (float) (((double) s + f) / (double) length);
            }
    return at01;
}

float Sample::joinLikeness (double a, double b, double fade) const noexcept
{
    if (fade < 4.0) return 1.f;
    const int points = 384;
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (int i = 0; i < points; ++i)
    {
        const double o = -fade + fade * (double) i / points;
        const double x = at ((int) (a + o)), y = at ((int) (b + o));
        ab += x * y; aa += x * x; bb += y * y;
    }
    return (float) (ab / std::sqrt (std::max (1e-12, aa * bb)));
}

bool Sample::findLoop (float start, float end, float& la, float& lb) const
{
    const double s0 = (double) start * length, s1 = (double) end * length, len = s1 - s0;
    la = (float) ((s0 + len * 0.3) / length); lb = (float) ((s0 + len * 0.9) / length);
    if (len < rate * 0.12) return false;
    const double per = pitched ? rate / (double) midiHz (rootMidi) : 0.0;
    const int w = pitched ? juce::jlimit (128, 4096, (int) (per * 4.0)) : 2048;
    const int R = pitched ? std::max (4, (int) (per * 0.6)) : (int) (rate * 0.004);
    const int step = std::max (1, w / 256), coarse = std::max (1, R / 24);
    // how loud it is, in windows across it: a loop lies where it holds its level
    double top = 0.0;
    for (int k = 0; k < 40; ++k) { const int c = (int) (s0 + len * (k + 0.5) / 40.0); top = std::max (top, alike (*this, c, c, std::max (w, (int) (rate * 0.03)), step).da); }
    double best = -1e9, bestR = 0.0, bestDrop = 0.0; int ba = 0, bb = 0;
    for (int i = 0; i < 9; ++i)
    {
        const int a = (int) (s0 + len * (0.22 + 0.045 * i));
        for (int j = 0; j < 8; ++j)
        {
            const int b0 = (int) (s0 + len * (0.66 + 0.04 * j));
            if (b0 - a < std::max (rate * 0.06, per * 6.0)) continue;
            Alike m; int at = b0; double mr = -2.0;
            for (int o = -R; o <= R; o += coarse) { const auto q = alike (*this, a, b0 + o, w, step); if (q.r > mr) { mr = q.r; m = q; at = b0 + o; } }
            const double drop = std::abs (dB (m.da) - dB (m.db)), quiet = dB (top) - std::max (dB (m.da), dB (m.db));
            const double score = m.r - 0.06 * drop - 0.02 * std::max (0.0, quiet - 6.0) + 0.15 * (b0 - a) / len;
            if (score > best) { best = score; bestR = m.r; bestDrop = dB (m.da) - dB (m.db); ba = a; bb = at; }
        }
    }
    if (best < -1e8) return false;
    // the start on an upward crossing, the end where it matches the start
    la = nearestCrossing ((float) ((double) ba / length), pitched ? (int) per + 1 : 64);
    lb = matchLoopEnd (la, (float) (((double) bb + ((double) la * length - ba)) / length));
    lb = std::min (lb, end);
    const auto lv = alike (*this, ba, bb, std::max (w, (int) (rate * 0.03)), step);
    // does it hold, or fade all the way (a plucked string, a bell)? Its middle against its later part
    auto level = [&] (double from, double to) {
        std::vector<double> v;
        for (int k = 0; k < 16; ++k) { const int c = (int) (s0 + len * (from + (to - from) * k / 15.0)); v.push_back (alike (*this, c, c, std::max (w, (int) (rate * 0.03)), step).da); }
        std::nth_element (v.begin(), v.begin() + 8, v.end());
        return dB (v[8]);
    };
    const double fades = level (0.2, 0.45) - level (0.6, 0.8);
    const bool holds = fades < 4.5 && dB (std::max (lv.da, lv.db)) > dB (top) - 18.0 && bestDrop < 3.5 && bestDrop > -6.0;
    return holds && (! pitched || bestR > 0.7) && lb - la > 0.02f * (end - start);
}

// ---------------------------------------------------------------- its overtones
void Sample::findPartials (const std::vector<float>& x)
{
    auto& p = partials;
    const double root = (double) midiHz (rootMidi);
    int order = 12;
    if (pitched) { order = 10; while (order < 14 && (double) (1 << order) < 5.0 * rate / root) ++order; }
    const int N = 1 << order, bins = N / 2 + 1;
    const int hop = std::max (N / 4, (length + 2399) / 2400);
    p.hop = (double) hop;
    p.frames = length / hop + 2;
    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) N), buf ((size_t) (2 * N)), mags ((size_t) p.frames * (size_t) bins);
    for (int i = 0; i < N; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPiD * i / N));
    std::vector<double> power ((size_t) bins, 0.0), loud ((size_t) p.frames, 0.0);
    for (int f = 0; f < p.frames; ++f)
    {
        std::fill (buf.begin(), buf.end(), 0.f);
        const int s0 = f * hop - N / 2;
        for (int i = std::max (0, -s0); i < N && s0 + i < length; ++i) buf[(size_t) i] = x[(size_t) (s0 + i)] * win[(size_t) i];
        fft.performRealOnlyForwardTransform (buf.data(), true);
        float* m = mags.data() + (size_t) f * (size_t) bins;
        for (int b = 0; b < bins; ++b)
        {
            m[b] = std::hypot (buf[(size_t) (2 * b)], buf[(size_t) (2 * b + 1)]) * 4.f / (float) N;
            power[(size_t) b] += (double) m[b] * m[b];
            loud[(size_t) f] += (double) m[b] * m[b];
        }
    }
    const double binHz = rate / N;
    const int lowBin = std::max (1, (int) (30.0 / binHz)), topBin = std::min (bins - 3, (int) (0.45 * rate / binHz));
    // a note with overtones on its whole multiples (a voice, a string, a flute), or not (a bell, a gong, a drum)
    bool harmonic = false;
    int H = 0;
    if (pitched)
    {
        H = std::min (kPartials, (int) (0.45 * rate / root));
        // (looked at finely: windows of 8192 across it)
        constexpr int fine = 13, M = 1 << fine;
        juce::dsp::FFT big (fine);
        std::vector<float> w ((size_t) (2 * M));
        std::vector<double> pw ((size_t) (M / 2), 0.0);
        const int turns = juce::jlimit (1, 24, length / (M / 2));
        for (int t = 0; t < turns; ++t)
        {
            std::fill (w.begin(), w.end(), 0.f);
            const int s0 = turns > 1 ? (int) ((double) t / (turns - 1) * std::max (0, length - M)) : 0;
            for (int i = 0; i < M && s0 + i < length; ++i) w[(size_t) i] = x[(size_t) (s0 + i)] * (float) (0.5 - 0.5 * std::cos (2.0 * kPiD * i / M));
            big.performRealOnlyForwardTransform (w.data(), true);
            for (int b = 0; b < M / 2; ++b) pw[(size_t) b] += (double) w[(size_t) (2 * b)] * w[(size_t) (2 * b)] + (double) w[(size_t) (2 * b + 1)] * w[(size_t) (2 * b + 1)];
        }
        const double hzOf = rate / M;
        double on = 0.0, total = 1e-12, first = 0.0;          // (the first overtone says nothing: it is always there)
        for (int b = std::max (1, (int) (30.0 / hzOf)); b < (int) (0.45 * rate / hzOf); ++b)
        {
            const double h = b * hzOf / root, r = std::round (h);
            if (h < 1.0 + std::max (0.1, 4.0 * hzOf / root)) { first += pw[(size_t) b]; continue; }
            total += pw[(size_t) b];
            if (r <= H && std::abs (h - r) * root < std::max (2.5 * hzOf, std::min (0.03 * r, 0.2) * root)) on += pw[(size_t) b];
        }
        harmonic = on > 0.6 * total || total < 1e-5 * first;
    }
    // the top of the spectrum near bin c of a frame (between bins)
    auto peak = [&] (const float* m, double c, double reach, double& hz, float& a) {
        const int lo = std::max (1, (int) std::floor (c - reach)), hi = std::min (bins - 2, (int) std::ceil (c + reach));
        int at = juce::jlimit (1, bins - 2, (int) std::lround (c));
        for (int b = lo; b <= hi; ++b) if (m[b] > m[at]) at = b;
        const double ya = std::log ((double) m[at - 1] + 1e-12), yb = std::log ((double) m[at] + 1e-12), yc = std::log ((double) m[at + 1] + 1e-12), d = ya - 2.0 * yb + yc;
        const double o = d < 0.0 ? juce::jlimit (-0.5, 0.5, 0.5 * (ya - yc) / d) : 0.0;
        a = (float) std::exp (yb - 0.25 * (ya - yc) * o);
        hz = ((double) at + o) * binHz;
    };
    p.amp.assign ((size_t) p.frames * kPartials, 0.f);
    p.dev.assign ((size_t) p.frames * kPartials, 0.f);
    constexpr float kFloor = 1.0e-4f;
    if (harmonic)
    {
        p.count = std::max (1, H);
        for (int h = 0; h < p.count; ++h) p.ratio[(size_t) h] = (float) (h + 1);
        // the note as it bends: from the loudest moment outwards, never far from the frame before
        std::vector<double> f0 ((size_t) p.frames, root);
        const int start = (int) (std::max_element (loud.begin(), loud.end()) - loud.begin());
        const double most = loud[(size_t) start];
        auto fits = [&] (const float* m, double hz) {
            double s = 0.0;
            for (int h = 1; h <= std::min (H, 12); ++h)
            {
                const double b = hz * h / binHz;
                const int i = (int) b;
                if (i + 1 >= bins) break;
                s += std::sqrt ((double) m[i] + ((double) m[i + 1] - m[i]) * (b - i));
            }
            return s;
        };
        auto follow = [&] (int f, double from, double cents) {
            const float* m = mags.data() + (size_t) f * (size_t) bins;
            if (loud[(size_t) f] < most * 1e-6) return from;
            constexpr int K = 15;
            double v[2 * K + 1]; int at = 0;
            for (int k = 0; k <= 2 * K; ++k) { v[k] = fits (m, from * std::exp2 ((k - K) * cents / K / 1200.0)); if (v[k] > v[at]) at = k; }
            double o = 0.0;
            if (at > 0 && at < 2 * K) { const double d = v[at - 1] - 2.0 * v[at] + v[at + 1]; if (d < 0.0) o = 0.5 * (v[at - 1] - v[at + 1]) / d; }
            const double hz = from * std::exp2 ((at - K + juce::jlimit (-0.5, 0.5, o)) * cents / K / 1200.0);
            return juce::jlimit (root * 0.6, root * 1.7, hz);
        };
        f0[(size_t) start] = follow (start, root, 150.0);
        for (int f = start + 1; f < p.frames; ++f) f0[(size_t) f] = follow (f, f0[(size_t) f - 1], 90.0);
        for (int f = start - 1; f >= 0; --f) f0[(size_t) f] = follow (f, f0[(size_t) f + 1], 90.0);
        std::vector<float> own ((size_t) p.frames, 0.f);                      // the note's own bend, semitones: all its overtones together
        for (int f = 0; f < p.frames; ++f)
        {
            const float* m = mags.data() + (size_t) f * (size_t) bins;
            const double base = f0[(size_t) f];
            double sum = 0.0, bends = 0.0;
            for (int h = 0; h < p.count; ++h)
            {
                const double want = base * (h + 1);
                double hz = want; float a = 0.f;
                if (want < 0.48 * rate) peak (m, want / binHz, std::max (1.5, 0.22 * base / binHz), hz, a);
                if (std::abs (hz - want) > 0.3 * base || a < kFloor) { hz = want; if (a < kFloor) a = 0.f; }
                p.amp[(size_t) (f * kPartials + h)] = a;
                p.dev[(size_t) (f * kPartials + h)] = juce::jlimit (-6.f, 6.f, (float) (12.0 * std::log2 (hz / (root * (h + 1)))));
                if (h < 12) { const double w = (double) a * (h + 1); sum += w; bends += w * p.dev[(size_t) (f * kPartials + h)]; }
            }
            own[(size_t) f] = sum > 1e-6 ? (float) (bends / sum) : (f > 0 ? own[(size_t) f - 1] : 0.f);
        }
        // each overtone goes with the note (a bow or a breath holds them all together), a stiff string's a little off it
        for (int h = 0; h < p.count; ++h)
        {
            double sum = 1e-9, off = 0.0;
            for (int f = 0; f < p.frames; ++f) { const double a = p.amp[(size_t) (f * kPartials + h)], w = a * a; sum += w; off += w * (p.dev[(size_t) (f * kPartials + h)] - own[(size_t) f]); }
            off /= sum;
            const double sure = 12.0 * std::log2 (1.0 + 0.05 * binHz / (root * (h + 1))) + 0.02;        // (as close as this can be told)
            if (std::abs (off) < sure) off = 0.0;
            for (int f = 0; f < p.frames; ++f) p.dev[(size_t) (f * kPartials + h)] = own[(size_t) f] + (float) off;
        }
    }
    else
    {
        // its strongest peaks over the whole of it, each followed where it is
        std::vector<int> tops;
        for (int b = lowBin; b < topBin; ++b)
            if (power[(size_t) b] > power[(size_t) b - 1] && power[(size_t) b] >= power[(size_t) b + 1]) tops.push_back (b);
        std::sort (tops.begin(), tops.end(), [&] (int a, int b) { return power[(size_t) a] > power[(size_t) b]; });
        std::vector<int> kept;
        for (int b : tops)
        {
            if ((int) kept.size() >= kPartials || (! kept.empty() && power[(size_t) b] < power[(size_t) kept[0]] * 1e-7)) break;
            bool clear = true;
            for (int k : kept) clear = clear && std::abs (k - b) > 2;
            if (clear) kept.push_back (b);
        }
        if (kept.empty()) kept.push_back (std::max (1, (int) (root / binHz)));
        std::sort (kept.begin(), kept.end());
        p.count = (int) kept.size();
        for (int k = 0; k < p.count; ++k)
        {
            // where exactly: from the loudest frame of it
            const int b = kept[(size_t) k];
            double sum = 0.0, hzs = 0.0;
            for (int f = 0; f < p.frames; ++f)
            {
                double hz; float a;
                peak (mags.data() + (size_t) f * (size_t) bins, b, 1.5, hz, a);
                sum += (double) a * a; hzs += (double) a * a * hz;
            }
            const double mid = sum > 1e-15 ? hzs / sum : b * binHz;
            p.ratio[(size_t) k] = (float) (mid / root);
            for (int f = 0; f < p.frames; ++f)
            {
                double hz; float a;
                peak (mags.data() + (size_t) f * (size_t) bins, mid / binHz, 1.5, hz, a);
                p.amp[(size_t) (f * kPartials + k)] = a < kFloor ? 0.f : a;
                p.dev[(size_t) (f * kPartials + k)] = a < kFloor ? 0.f : juce::jlimit (-3.f, 3.f, (float) (12.0 * std::log2 (hz / mid)));
            }
        }
    }
    // who plays what: the strongest, in order of pitch
    std::array<double, kPartials> energy {};
    for (int f = 0; f < p.frames; ++f) for (int k = 0; k < p.count; ++k) { const double a = p.amp[(size_t) (f * kPartials + k)]; energy[(size_t) k] += a * a; }
    std::vector<int> byLoud ((size_t) p.count);
    for (int k = 0; k < p.count; ++k) byLoud[(size_t) k] = k;
    std::stable_sort (byLoud.begin(), byLoud.end(), [&] (int a, int b) { return energy[(size_t) a] > energy[(size_t) b]; });
    for (int nodes = 1; nodes <= kPartials; ++nodes)
    {
        const int c = std::min (nodes, p.count);
        std::vector<int> set (byLoud.begin(), byLoud.begin() + c);
        std::sort (set.begin(), set.end(), [&] (int a, int b) { return p.ratio[(size_t) a] < p.ratio[(size_t) b]; });
        for (int i = 0; i < kPartials; ++i) p.order[(size_t) nodes][(size_t) i] = (uint8_t) set[(size_t) (i % c)];
    }
    p.order[0] = p.order[1];
}
} // namespace mz
