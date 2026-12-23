#include "Wavetable.h"
#include "Params.h"
#include <juce_dsp/juce_dsp.h>

namespace mz
{
namespace
{
constexpr int H = 1024;                 // harmonics at level 0
constexpr double kPiD = 3.14159265358979323846;
using Spec = WaveTable::Spec;

juce::dsp::FFT& fftOf (int order)
{
    // (one per size, built once; performing a transform does not change it)
    static juce::dsp::FFT f8 (8), f9 (9), f10 (10), f11 (11);
    return order == 8 ? f8 : order == 9 ? f9 : order == 10 ? f10 : f11;
}
int orderOf (int size) { int o = 0; while ((1 << o) < size) ++o; return o; }

Spec harmonics (const std::function<double (int)>& a, double phase = 0.0)
{
    Spec s ((size_t) H + 1);
    for (int h = 1; h < H; ++h)                 // (below the top bin, which has no phase of its own)
    {
        const double v = a (h);
        if (v != 0.0) s[(size_t) h] = std::polar (v, phase - kPiD * 0.5);
    }
    return s;
}
Spec fromTime (const std::function<double (double)>& f)
{
    std::vector<float> c ((size_t) WaveTable::kSize);
    for (int i = 0; i < WaveTable::kSize; ++i) c[(size_t) i] = (float) f ((double) i / WaveTable::kSize);
    return WaveTable::spectrumOf (c.data(), WaveTable::kSize);
}
Spec mixSpec (const Spec& a, const Spec& b, double t)
{
    Spec s (a.size());
    for (size_t k = 0; k < a.size(); ++k) s[k] = a[k] * (1.0 - t) + b[k] * t;
    return s;
}
// frames along keyframes: frame f of n sits between two keys
std::vector<Spec> along (const std::vector<Spec>& keys, int n)
{
    std::vector<Spec> out;
    for (int f = 0; f < n; ++f)
    {
        const double u = (double) f / (n - 1) * (double) (keys.size() - 1);
        const int k = std::min ((int) keys.size() - 2, (int) u);
        out.push_back (mixSpec (keys[(size_t) k], keys[(size_t) k + 1], u - k));
    }
    return out;
}
template <typename F> std::vector<Spec> sweep (int n, F&& make)
{
    std::vector<Spec> out;
    for (int f = 0; f < n; ++f) out.push_back (make ((double) f / (n - 1)));
    return out;
}

// the 18 shapes of the first majonez, unchanged (sounds made with them stay as they were)
std::vector<Spec> classic()
{
    const double pi = kPiD;
    std::vector<Spec> s;
    auto A = [&s] (std::function<double (int)> f, double ph = 0.0) { s.push_back (harmonics (f, ph)); };
    auto T = [&s] (std::function<double (double)> f) { s.push_back (fromTime (f)); };
    A ([] (int h) { return h == 1 ? 1.0 : 0.0; });
    A ([] (int h) { return (h % 2) ? (((h - 1) / 2) % 2 ? -1.0 : 1.0) / (h * h) : 0.0; });
    A ([] (int h) { return std::exp (-h / 6.0) / h; });
    A ([] (int h) { return 1.0 / h; });
    A ([] (int h) { return (h % 2) ? 1.0 / h : 0.0; });
    A ([pi] (int h) { return std::sin (pi * h * 0.25) / h; }, pi / 2);
    A ([pi] (int h) { return std::sin (pi * h * 0.1) / h; }, pi / 2);
    T ([] (double x) { return std::fmod (x * 2.6, 1.0) * 2.0 - 1.0; });
    T ([] (double x) { return std::fmod (x * 3.4, 1.0) * 2.0 - 1.0; });
    A ([] (int h) { return std::exp (-std::pow ((h - 3) / 1.2, 2)) + 0.7 * std::exp (-std::pow ((h - 7) / 1.6, 2)) + 0.3 / h; });
    A ([] (int h) { return std::exp (-std::pow ((h - 2) / 0.9, 2)) + 0.5 * std::exp (-std::pow ((h - 5) / 1.3, 2)) + 0.3 / h; });
    A ([] (int h) { switch (h) { case 1: return 1.0; case 2: return 0.8; case 3: return 0.6; case 4: return 0.5; case 6: return 0.4; case 8: return 0.35; default: return 0.0; } });
    A ([] (int h) { return (h % 2) ? std::pow ((double) h, -0.75) * (h < 12 ? 1.0 : 0.4) : 0.0; });
    A ([] (int h) { return (h % 2) ? 0.0 : 1.0 / h; });
    A ([] (int h) { switch (h) { case 1: return 1.0; case 3: return 0.55; case 5: return 0.3; case 7: return 0.42; case 11: return 0.2; default: return 0.0; } });
    A ([] (int h) { switch (h) { case 1: return 1.0; case 9: return 0.25; case 10: return 0.3; case 13: return 0.18; case 17: return 0.1; default: return 0.0; } });
    T ([] (double x) { return std::round ((x * 2.0 - 1.0) * 4.0) / 4.0; });
    T ([] (double x) {
        const double k = std::floor (x * 9.0), r = std::sin (k * 91.7) * 43758.5, f = r - std::floor (r);
        return (f * 2.0 - 1.0) * (0.4 + 0.6 * std::abs (std::sin (x * 21.0))); });
    return s;
}

constexpr int F = 32;                   // frames in each new factory table

std::vector<Spec> basic()
{
    const Spec sine = harmonics ([] (int h) { return h == 1 ? 1.0 : 0.0; });
    const Spec tri = harmonics ([] (int h) { return (h % 2) ? (((h - 1) / 2) % 2 ? -1.0 : 1.0) / (h * h) : 0.0; });
    const Spec saw = harmonics ([] (int h) { return 1.0 / h; });
    const Spec sq = harmonics ([] (int h) { return (h % 2) ? 1.0 / h : 0.0; });
    return along ({ sine, tri, saw, sq }, F);
}
std::vector<Spec> pulseWidth() { return sweep (F, [] (double u) { const double d = 0.5 - 0.47 * u; return fromTime ([d] (double x) { return x < d ? 1.0 : -1.0; }); }); }
// (sync pulls the shape apart quickly: more frames, so each is close to the next)
std::vector<Spec> hardSync() { return sweep (128, [] (double u) { const double r = 1.0 + 7.0 * u; return fromTime ([r] (double x) { return std::fmod (x * r, 1.0) * 2.0 - 1.0; }); }); }
std::vector<Spec> vowels()
{
    // a sung 110 Hz: the voice's buzz through three formants, walking a e i o u
    static const double V[5][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
    return sweep (F, [] (double u) {
        const double p = u * 4.0;
        const int k = std::min (3, (int) p);
        const double t = p - k;
        double fm[3];
        for (int j = 0; j < 3; ++j) fm[j] = std::exp (std::log (V[k][j]) * (1.0 - t) + std::log (V[k + 1][j]) * t);
        return harmonics ([fm] (int h) {
            const double f = 110.0 * h;
            static const double bw[3] = { 90, 110, 160 }, g[3] = { 1.0, 0.7, 0.35 };
            double a = 0.02;
            for (int j = 0; j < 3; ++j) { const double d = (f - fm[j]) / (bw[j] * 0.5); a += g[j] / std::sqrt (1.0 + d * d); }
            return f > 9000.0 ? 0.0 : a * std::pow ((double) h, -0.6);
        });
    });
}
std::vector<Spec> brightness() { return sweep (F, [] (double u) { const double c = 0.3 * std::pow (400.0, u); return harmonics ([c] (int h) { return std::exp (-(h - 1) / c) / h; }); }); }
std::vector<Spec> oddEven()
{
    return sweep (F, [] (double u) {
        const double even = u < 0.5 ? 1.0 - 2.0 * u : 2.0 * u - 1.0, odd = u < 0.5 ? 1.0 : 2.0 - 2.0 * u;
        return harmonics ([=] (int h) { return h == 1 ? 1.0 : (h % 2 ? odd : even) / h; });
    });
}
std::vector<Spec> organ()
{
    // drawbars 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1': harmonics 1 2 3 4 5 6 8, each step 3 dB
    static const int bars[7][7] = { { 8, 0, 0, 0, 0, 0, 0 }, { 8, 8, 0, 0, 0, 0, 0 }, { 8, 8, 8, 0, 0, 0, 0 }, { 8, 6, 8, 4, 0, 0, 0 },
                                    { 8, 8, 8, 6, 0, 4, 0 }, { 8, 8, 8, 8, 6, 6, 6 }, { 8, 8, 8, 8, 8, 8, 8 } };
    static const int harm[7] = { 1, 2, 3, 4, 5, 6, 8 };
    std::vector<Spec> keys;
    for (const auto& b : bars)
        keys.push_back (harmonics ([&b] (int h) {
            for (int j = 0; j < 7; ++j) if (harm[j] == h) return b[j] > 0 ? std::pow (10.0, (b[j] - 8) * 3.0 / 20.0) : 0.0;
            return 0.0;
        }));
    return along (keys, F);
}
std::vector<Spec> fm() { return sweep (F, [] (double u) { const double i = 6.0 * u; return fromTime ([i] (double x) { return std::sin (2.0 * kPiD * x + i * std::sin (4.0 * kPiD * x)); }); }); }
std::vector<Spec> fold() { return sweep (F, [] (double u) { const double g = 1.0 + 7.0 * u; return fromTime ([g] (double x) { return std::sin (kPiD * 0.5 * g * std::sin (2.0 * kPiD * x)); }); }); }
std::vector<Spec> glass()
{
    return sweep (F, [] (double u) {
        const double c = 3.0 + 26.0 * u;
        return harmonics ([c] (int h) { const double d = (h - c) / 2.0; return (h == 1 ? 0.7 : 0.0) + std::exp (-d * d) * (h % 2 ? 1.0 : 0.5); });
    });
}
std::vector<Spec> digital()
{
    return sweep (F, [] (double u) {
        const double steps = std::round (64.0 * std::pow (2.0, -4.0 * u)), levels = std::round (std::pow (2.0, 5.0 - 4.0 * u));
        return fromTime ([steps, levels] (double x) { return std::round (std::sin (2.0 * kPiD * (std::floor (x * steps) + 0.5) / steps) * levels) / levels; });
    });
}
std::vector<Spec> spectra()
{
    // random spectra, one after another: every frame a different grain
    std::vector<Spec> keys;
    uint32_t s = 0x2545F491u;
    auto rnd = [&s] { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (double) s / 4294967296.0; };
    for (int k = 0; k < 8; ++k)
    {
        std::array<double, 97> a {};
        for (int h = 1; h <= 96; ++h) a[(size_t) h] = std::pow ((double) h, -0.9) * (0.15 + 0.85 * rnd()) * (rnd() < 0.3 ? -1.0 : 1.0);
        keys.push_back (harmonics ([a] (int h) { return h <= 96 ? a[(size_t) h] : 0.0; }));
    }
    return along (keys, F);
}
std::vector<Spec> partials() { return sweep (F, [] (double u) { const int n = 1 + juce::roundToInt (u * (F - 1)); return harmonics ([n] (int h) { return h == n ? 1.0 : 0.0; }); }); }

struct Def { const char* name; std::vector<Spec> (*make)(); };
const Def kDefs[] = { { "classic", classic }, { "basic", basic }, { "pulse width", pulseWidth }, { "hard sync", hardSync }, { "vowels", vowels },
                      { "brightness", brightness }, { "odd, even", oddEven }, { "organ", organ }, { "fm", fm }, { "fold", fold },
                      { "glass", glass }, { "digital", digital }, { "spectra", spectra }, { "harmonics", partials } };
}

// ---------------------------------------------------------------- one table
WaveTable::Spec WaveTable::spectrumOf (const float* cycle, int len)
{
    Spec s ((size_t) H + 1);
    if (len <= 1) return s;
    const int keep = std::min (H, len / 2 - (len % 2 == 0 ? 1 : 0));
    if (len == kSize)
    {
        // (a full-size cycle keeps its top bin too, as the first majonez's tables did)
        std::vector<float> buf ((size_t) kSize * 2, 0.f);
        std::copy (cycle, cycle + kSize, buf.begin());
        fftOf (11).performRealOnlyForwardTransform (buf.data(), true);
        for (int k = 1; k <= H; ++k) s[(size_t) k] = std::complex<double> (buf[(size_t) (2 * k)], buf[(size_t) (2 * k + 1)]) * (2.0 / kSize);
        return s;
    }
    // any other length: the harmonics one by one
    for (int k = 1; k <= keep; ++k)
    {
        std::complex<double> acc;
        const double w = -2.0 * kPiD * k / len;
        for (int i = 0; i < len; ++i) acc += (double) cycle[i] * std::polar (1.0, w * i);
        s[(size_t) k] = acc * (2.0 / len);
    }
    return s;
}

std::unique_ptr<WaveTable> WaveTable::fromSpectra (const juce::String& name, const std::vector<Spec>& spectra, bool eachFrame)
{
    auto t = std::make_unique<WaveTable>();
    t->name = name;
    t->nFrames = juce::jlimit (1, 256, (int) spectra.size());
    size_t off = 0;
    for (int m = 0; m < kMips; ++m) { t->offsets[(size_t) m] = off; off += (size_t) sizeOf (m) + 1; }
    t->perFrame = off;
    t->data.assign (t->perFrame * (size_t) t->nFrames, 0.f);
    std::vector<float> buf ((size_t) kSize * 2);
    std::vector<float> peaks ((size_t) t->nFrames, 0.f);
    t->tops.assign ((size_t) t->nFrames, 1);
    t->quarter.assign (t->data.size(), 0.f);
    t->rms.assign ((size_t) (t->nFrames * kMips), 0.f);
    t->pure.assign ((size_t) t->nFrames, (uint8_t) (kMips - 1));
    for (int f = 0; f < t->nFrames; ++f)
    {
        const auto& sp = spectra[(size_t) f];
        {
            double most = 0.0;
            for (int k = 1; k <= H && k < (int) sp.size(); ++k) most = std::max (most, std::norm (sp[(size_t) k]));
            for (int k = std::min (H, (int) sp.size() - 1); k > 1; --k) if (std::norm (sp[(size_t) k]) > most * 1.0e-6) { t->tops[(size_t) f] = (uint16_t) k; break; }
            // (its lowest harmonic: the first within 24 dB of the strongest)
            for (int k = 1; k <= H && k < (int) sp.size(); ++k)
                if (std::norm (sp[(size_t) k]) > most * 0.004) { int m = 0; while (m < kMips - 1 && (H >> (m + 1)) >= k) ++m; t->pure[(size_t) f] = (uint8_t) m; break; }
        }
        for (int m = 0; m < kMips; ++m)
        {
            const int n = sizeOf (m), keep = std::min (H >> m, m == 0 ? n / 2 : n / 2 - 1);
            double power = 0.0;
            for (int turn = 0; turn < 2; ++turn)
            {
                std::fill (buf.begin(), buf.begin() + 2 * n, 0.f);
                for (int k = 1; k <= keep && k < (int) sp.size(); ++k)
                {
                    // (JUCE's inverse divides by the size)
                    const auto z = turn == 0 ? sp[(size_t) k] : std::complex<double> (sp[(size_t) k].imag(), -sp[(size_t) k].real());
                    buf[(size_t) (2 * k)] = (float) (z.real() * n * 0.5);
                    buf[(size_t) (2 * k + 1)] = (float) (z.imag() * n * 0.5);
                    if (turn == 0) power += std::norm (z) * 0.5;
                }
                fftOf (orderOf (n)).performRealOnlyInverseTransform (buf.data());
                float* to = (turn == 0 ? t->data : t->quarter).data() + (size_t) f * t->perFrame + t->offsets[(size_t) m];
                for (int i = 0; i < n; ++i) to[i] = buf[(size_t) i];
                to[n] = to[0];
            }
            t->rms[(size_t) (f * kMips + m)] = (float) std::sqrt (power);
            const float* dst = t->data.data() + (size_t) f * t->perFrame + t->offsets[(size_t) m];
            if (m == 0) for (int i = 0; i < n; ++i) peaks[(size_t) f] = std::max (peaks[(size_t) f], std::abs (dst[i]));
        }
    }
    float all = 0.f;
    for (float p : peaks) all = std::max (all, p);
    for (int f = 0; f < t->nFrames; ++f)
    {
        const float p = eachFrame ? peaks[(size_t) f] : all;
        const float g = p > 1e-9f ? 1.f / p : 1.f;
        float* d = t->data.data() + (size_t) f * t->perFrame;
        float* q = t->quarter.data() + (size_t) f * t->perFrame;
        for (size_t i = 0; i < t->perFrame; ++i) { d[i] *= g; q[i] *= g; }
        for (int m = 0; m < kMips; ++m) t->rms[(size_t) (f * kMips + m)] *= g;
    }
    // a fingerprint of the frames (a table of your own is known by it, for undo and A / B)
    uint64_t h = 1469598103934665603ull;
    for (int f = 0; f < t->nFrames; ++f)
    {
        const float* d = t->frame (f, 0);
        for (int i = 0; i < kSize; i += 3) { int32_t q = (int32_t) std::lround (d[i] * 32768.f); h = (h ^ (uint64_t) (uint32_t) q) * 1099511628211ull; }
    }
    t->hash = h ^ (uint64_t) t->nFrames;
    return t;
}

std::unique_ptr<WaveTable> WaveTable::fromCycles (const juce::String& name, const std::vector<std::vector<float>>& cycles, bool eachFrame)
{
    std::vector<Spec> sp;
    for (const auto& c : cycles)
    {
        // without its mean (a cycle has none)
        std::vector<float> d (c);
        double mean = 0.0;
        for (float v : d) mean += v;
        mean /= std::max<size_t> (1, d.size());
        for (float& v : d) v -= (float) mean;
        sp.push_back (spectrumOf (d.data(), (int) d.size()));
    }
    if (sp.empty()) return nullptr;
    return fromSpectra (name, sp, eachFrame);
}

std::unique_ptr<WaveTable> WaveTable::morphOf (const juce::String& name, const std::vector<std::vector<float>>& keys, int count, bool align, bool eachFrame)
{
    if (keys.empty()) return nullptr;
    std::vector<Spec> ks;
    for (const auto& c : keys)
    {
        std::vector<float> d (c);
        double mean = 0.0;
        for (float v : d) mean += v;
        mean /= std::max<size_t> (1, d.size());
        for (float& v : d) v -= (float) mean;
        auto sp = spectrumOf (d.data(), (int) d.size());
        if (align && sp.size() > 1 && std::abs (sp[1]) > 1e-9)
        {
            // turn the cycle so its fundamental starts at the same phase as every other's
            const double ph = std::arg (sp[1]);
            for (size_t k = 1; k < sp.size(); ++k) sp[k] *= std::polar (1.0, -ph * (double) k);
        }
        if (eachFrame)
        {
            double e = 0.0;
            for (size_t k = 1; k < sp.size(); ++k) e += std::norm (sp[k]);
            if (e > 1e-12) { const double g = 1.0 / std::sqrt (e); for (auto& v : sp) v *= g; }
        }
        ks.push_back (std::move (sp));
    }
    count = juce::jlimit (1, kMaxLibFrames, std::max (count, (int) ks.size()));
    std::vector<Spec> out;
    for (int f = 0; f < count; ++f)
    {
        const double pos = ks.size() < 2 ? 0.0 : (double) f / (double) (count - 1) * (double) (ks.size() - 1);
        const int a = std::min ((int) ks.size() - 1, (int) pos), b = std::min ((int) ks.size() - 1, a + 1);
        const double t = pos - (double) a;
        const auto& A = ks[(size_t) a];
        const auto& B = ks[(size_t) b];
        Spec s (std::max (A.size(), B.size()));
        for (size_t k = 0; k < s.size(); ++k)
        {
            const auto x = k < A.size() ? A[k] : std::complex<double>();
            const auto y = k < B.size() ? B[k] : std::complex<double>();
            const double m = std::abs (x) * (1.0 - t) + std::abs (y) * t;
            double d = std::arg (y) - std::arg (x);
            while (d > kPiD) d -= 2.0 * kPiD;
            while (d < -kPiD) d += 2.0 * kPiD;
            // a harmonic only one side has takes the other side's phase
            const double ph = std::abs (x) < 1e-12 ? std::arg (y) : (std::abs (y) < 1e-12 ? std::arg (x) : std::arg (x) + d * t);
            s[k] = std::polar (m, ph);
        }
        out.push_back (std::move (s));
    }
    return fromSpectra (name, out, eachFrame);
}

std::unique_ptr<WaveTable> WaveTable::fromFrames (const juce::String& name, const std::vector<std::vector<float>>& frames, bool eachFrame)
{
    if (frames.empty()) return nullptr;
    const int n = (int) frames.size();
    if (n >= 2 && n <= 32) return morphOf (name, frames, 64, false, eachFrame);
    if (n <= kMaxLibFrames) return fromCycles (name, frames, eachFrame);
    std::vector<std::vector<float>> fewer;
    for (int k = 0; k < kMaxLibFrames; ++k) fewer.push_back (frames[(size_t) ((double) k / (kMaxLibFrames - 1) * (n - 1))]);
    return fromCycles (name, fewer, eachFrame);
}

std::unique_ptr<WaveTable> WaveTable::fromAudio (const juce::String& name, const float* x, int n, int frameLen)
{
    if (x == nullptr || n < 8) return nullptr;
    float loud = 0.f;
    for (int i = 0; i < n; ++i) if (std::isfinite (x[i])) loud = std::max (loud, std::abs (x[i]));
    if (loud < 1e-5f) return nullptr;                                                                 // silence
    for (int i = 0; i < n; ++i) if (! std::isfinite (x[i])) return nullptr;
    bool sliced = false;
    std::vector<std::vector<float>> cycles;
    auto cut = [&] (int start, int len) { return std::vector<float> (x + start, x + start + len); };
    if (frameLen > 0 && n >= frameLen)
    {
        for (int s = 0; s + frameLen <= n; s += frameLen) cycles.push_back (cut (s, frameLen));       // a Serum table
        return fromFrames (name, cycles, false);
    }
    else if (n % kSize == 0 && n / kSize <= 256 && n > kSize)
    {
        for (int s = 0; s < n; s += kSize) cycles.push_back (cut (s, kSize));                        // frames of 2048
        return fromFrames (name, cycles, false);
    }
    else if (n <= 4096)
    {
        cycles.push_back (cut (0, n));                                                               // one cycle
    }
    else
    {
        // any sound: find its period (where it best repeats, in the middle of it), then take cycles across it
        const int win = std::min (8192, n / 2), w0 = std::max (0, n / 2 - win / 2);
        double e0 = 0.0;
        for (int i = 0; i < win; ++i) e0 += (double) x[w0 + i] * x[w0 + i];
        int best = 0; double bestR = 0.0;
        std::vector<double> r ((size_t) 2050, 0.0);
        if (e0 > 1e-9)
        {
            for (int lag = 16; lag <= 2048 && lag < win / 2; ++lag)
            {
                double acc = 0.0, ea = 0.0, eb = 0.0;
                for (int i = 0; i + lag < win; i += 2) { const double a = x[w0 + i], b = x[w0 + i + lag]; acc += a * b; ea += a * a; eb += b * b; }
                r[(size_t) lag] = acc / std::sqrt (std::max (1e-12, ea * eb));
            }
            // the first strong peak (not its multiples)
            double top = 0.0;
            for (int lag = 16; lag <= 2048; ++lag) top = std::max (top, r[(size_t) lag]);
            for (int lag = 17; lag < 2048; ++lag)
                if (r[(size_t) lag] > 0.85 * top && r[(size_t) lag] >= r[(size_t) lag - 1] && r[(size_t) lag] >= r[(size_t) lag + 1]) { best = lag; bestR = r[(size_t) lag]; break; }
        }
        sliced = true;
        if (best > 0 && bestR > 0.5)
        {
            // the period between samples (the peak's top, by a parabola through it), and each cycle read at 2048
            // points from an upward zero crossing, so the frames line up and loop without a step
            double P = best;
            if (best > 16 && best < 2048)
            {
                const double ra = r[(size_t) best - 1], rb = r[(size_t) best], rc = r[(size_t) best + 1], d = ra - 2.0 * rb + rc;
                if (d < 0.0) P = best + juce::jlimit (-0.5, 0.5, 0.5 * (ra - rc) / d);
            }
            auto at = [&] (double t)
            {
                const int i = (int) std::floor (t);
                const float f = (float) (t - i);
                auto v = [&] (int k) { return x[juce::jlimit (0, n - 1, k)]; };
                const float y0 = v (i - 1), y1 = v (i), y2 = v (i + 1), y3 = v (i + 2);
                return y1 + 0.5f * f * (y2 - y0 + f * (2.f * y0 - 5.f * y1 + 4.f * y2 - y3 + f * (3.f * (y1 - y2) + y3 - y0)));
            };
            const int count = 32;
            const double span = (double) n - 2.0 * P - 4.0;
            for (int k = 0; k < count && span > 0.0; ++k)
            {
                const int s0 = 1 + (int) ((double) k / (count - 1) * span);
                double start = s0;
                for (int j = s0; j < s0 + (int) P && j + 1 < n; ++j)
                    if (x[j] <= 0.f && x[j + 1] > 0.f) { start = j + (double) x[j] / ((double) x[j] - x[j + 1]); break; }
                if (start + P + 2.0 >= (double) n) continue;
                std::vector<float> c ((size_t) kSize);
                for (int i = 0; i < kSize; ++i) c[(size_t) i] = at (start + P * i / kSize);
                cycles.push_back (std::move (c));
            }
        }
        else
        {
            // no pitch: windows of the sound, each closed into a loop
            const int count = std::min (32, std::max (2, n / kSize));
            for (int k = 0; k < count; ++k)
            {
                const int s = (int) ((double) k / std::max (1, count - 1) * (n - kSize));
                auto c = cut (s, kSize);
                for (int i = 0; i < 128; ++i) { const float a = (float) i / 128.f; c[(size_t) (kSize - 128 + i)] = c[(size_t) (kSize - 128 + i)] * (1.f - a) + c[(size_t) i] * a; }
                cycles.push_back (std::move (c));
            }
        }
        // cycles cut from a sound: the near-silent ones go (a fade, a gap), the rest each at full level (the
        // envelope makes the loudness; the table only the shapes)
        float loudest = 0.f;
        std::vector<float> pk;
        for (const auto& c : cycles) { float p = 0.f; for (float v : c) p = std::max (p, std::abs (v)); pk.push_back (p); loudest = std::max (loudest, p); }
        std::vector<std::vector<float>> kept;
        for (size_t k = 0; k < cycles.size(); ++k) if (pk[k] > 0.02f * loudest) kept.push_back (std::move (cycles[k]));
        cycles.swap (kept);
    }
    if (cycles.empty()) return nullptr;
    if ((int) cycles.size() > kMaxFrames)
    {
        std::vector<std::vector<float>> fewer;
        for (int k = 0; k < kMaxFrames; ++k) fewer.push_back (cycles[(size_t) ((double) k / (kMaxFrames - 1) * ((int) cycles.size() - 1))]);
        cycles.swap (fewer);
    }
    return fromCycles (name, cycles, sliced);
}

std::vector<float> WaveTable::fullFrames() const
{
    std::vector<float> out ((size_t) nFrames * kSize);
    for (int f = 0; f < nFrames; ++f) std::copy (frame (f, 0), frame (f, 0) + kSize, out.begin() + (ptrdiff_t) ((size_t) f * kSize));
    return out;
}

void WaveTable::preview (float pos01, float* out, int n) const noexcept
{
    const float fp = clamp01 (pos01) * (float) (nFrames - 1);
    const int a = std::min (std::max (0, nFrames - 2), (int) fp), b = std::min (nFrames - 1, a + 1);
    const float f = fp - (float) a;
    const float* ta = frame (a, 2);
    const float* tb = frame (b, 2);
    for (int i = 0; i < n; ++i)
    {
        const int k = (int) ((float) i / (float) n * sizeOf (2));
        out[i] = ta[k] + (tb[k] - ta[k]) * f;
    }
}

void WaveTable::shaped (float pos01, float soft, float turn, float bend, float ratio, float offset, float* out, int n) const noexcept
{
    const float fp = clamp01 (pos01) * (float) (nFrames - 1);
    const int a = std::min (std::max (0, nFrames - 2), (int) fp), b = std::min (nFrames - 1, a + 1);
    const float f = fp - (float) a;
    constexpr int m0 = 2;
    const float level = (float) m0 + clamp01 (soft) * (std::max ((float) m0, lerpf ((float) purest (a), (float) purest (b), f)) - (float) m0);
    const int m = std::min (kMips - 2, (int) level);
    float o = level - (float) m; o *= 2.f - o;
    auto at = [&] (const float* x, const float* y, int mm, float ph) { const int k = std::min (sizeOf (mm) - 1, (int) (ph * (float) sizeOf (mm))); return x[k] + (y[k] - x[k]) * f; };
    const float full = std::max (1.0e-6f, lerpf (rmsOf (a, m0), rmsOf (b, m0), f)), left = std::max (1.0e-6f, lerpf (lerpf (rmsOf (a, m), rmsOf (b, m), f), lerpf (rmsOf (a, m + 1), rmsOf (b, m + 1), f), o));
    const float make = std::min (16.f, full / left);
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) i / (float) n, mod = std::sin (2.f * kPi * (x * ratio + offset));
        float ph = x + bend * mod;
        ph -= std::floor (ph);
        float w = lerpf (at (frame (a, m), frame (b, m), m, ph), at (frame (a, m + 1), frame (b, m + 1), m + 1, ph), o);
        if (turn != 0.f)
        {
            const float q = lerpf (at (turned (a, m), turned (b, m), m, ph), at (turned (a, m + 1), turned (b, m + 1), m + 1, ph), o);
            w = w * std::cos (turn * mod) - q * std::sin (turn * mod);
        }
        out[i] = w * make;
    }
}

// ---------------------------------------------------------------- the factory set
const Wavetables& Wavetables::get()
{
    static const Wavetables w;
    return w;
}

const juce::StringArray& Wavetables::names()
{
    static const juce::StringArray n = [] { juce::StringArray a; for (const auto& d : kDefs) a.add (d.name); a.add ("your own"); return a; }();
    return n;
}

Wavetables::Wavetables()
{
    for (const auto& d : kDefs)
    {
        auto t = WaveTable::fromSpectra (d.name, d.make(), true);
        if (juce::String (d.name) == "classic") t->frameNames = waveNames();
        this->t.push_back (std::move (t));
    }
}
} // namespace mz
