#include "Wavetable.h"
#include <juce_dsp/juce_dsp.h>

namespace mz
{
const Wavetable& Wavetable::get()
{
    static const Wavetable w;
    return w;
}

namespace
{
constexpr int H = 1024;     // harmonics at level 0

// a shape as harmonic amplitudes (sine phase) and optional phases; or as a function of time (one cycle)
struct Shape
{
    std::function<double (int)> amp;          // harmonic h -> amplitude
    double phase = 0.0;                       // added to every harmonic
    std::function<double (double)> time;      // x in 0..1 -> value (time-domain shapes)
};

std::vector<Shape> shapes()
{
    std::vector<Shape> s;
    auto A = [&s] (std::function<double (int)> f, double ph = 0.0) { Shape x; x.amp = std::move (f); x.phase = ph; s.push_back (x); };
    auto T = [&s] (std::function<double (double)> f) { Shape x; x.time = std::move (f); s.push_back (x); };
    const double pi = juce::MathConstants<double>::pi;
    A ([] (int h) { return h == 1 ? 1.0 : 0.0; });                                                       // sine
    A ([] (int h) { return (h % 2) ? (((h - 1) / 2) % 2 ? -1.0 : 1.0) / (h * h) : 0.0; });                 // triangle
    A ([] (int h) { return std::exp (-h / 6.0) / h; });                                                    // soft saw
    A ([] (int h) { return 1.0 / h; });                                                                     // saw
    A ([] (int h) { return (h % 2) ? 1.0 / h : 0.0; });                                                     // square
    A ([pi] (int h) { return std::sin (pi * h * 0.25) / h; }, pi / 2);                                      // pulse
    A ([pi] (int h) { return std::sin (pi * h * 0.1) / h; }, pi / 2);                                       // thin pulse
    T ([] (double x) { return std::fmod (x * 2.6, 1.0) * 2.0 - 1.0; });                                     // sync 2
    T ([] (double x) { return std::fmod (x * 3.4, 1.0) * 2.0 - 1.0; });                                     // sync 3
    A ([] (int h) { return std::exp (-std::pow ((h - 3) / 1.2, 2)) + 0.7 * std::exp (-std::pow ((h - 7) / 1.6, 2)) + 0.3 / h; });   // formant a
    A ([] (int h) { return std::exp (-std::pow ((h - 2) / 0.9, 2)) + 0.5 * std::exp (-std::pow ((h - 5) / 1.3, 2)) + 0.3 / h; });   // formant o
    A ([] (int h) { switch (h) { case 1: return 1.0; case 2: return 0.8; case 3: return 0.6; case 4: return 0.5; case 6: return 0.4; case 8: return 0.35; default: return 0.0; } });   // organ
    A ([] (int h) { return (h % 2) ? std::pow ((double) h, -0.75) * (h < 12 ? 1.0 : 0.4) : 0.0; });          // reed
    A ([] (int h) { return (h % 2) ? 0.0 : 1.0 / h; });                                                     // hollow
    A ([] (int h) { switch (h) { case 1: return 1.0; case 3: return 0.55; case 5: return 0.3; case 7: return 0.42; case 11: return 0.2; default: return 0.0; } });   // bell
    A ([] (int h) { switch (h) { case 1: return 1.0; case 9: return 0.25; case 10: return 0.3; case 13: return 0.18; case 17: return 0.1; default: return 0.0; } });  // glass
    T ([] (double x) { return std::round ((x * 2.0 - 1.0) * 4.0) / 4.0; });                                // digital
    T ([] (double x) {                                                                                       // fracture
        const double k = std::floor (x * 9.0), r = std::sin (k * 91.7) * 43758.5, f = r - std::floor (r);
        return (f * 2.0 - 1.0) * (0.4 + 0.6 * std::abs (std::sin (x * 21.0))); });
    return s;
}
} // namespace

Wavetable::Wavetable()
{
    constexpr int N = kSize, order = 11;
    data.assign ((size_t) kWaves * kMips * (N + 1), 0.f);
    juce::dsp::FFT fft (order);
    std::vector<float> buf ((size_t) N * 2);
    const auto sh = shapes();
    for (int w = 0; w < kWaves; ++w)
    {
        // the spectrum (complex, bins 0..N/2) of the full-band shape
        std::vector<std::complex<double>> spec ((size_t) N / 2 + 1);
        if (sh[(size_t) w].time)
        {
            std::fill (buf.begin(), buf.end(), 0.f);
            double mean = 0.0;
            for (int i = 0; i < N; ++i) { buf[(size_t) i] = (float) sh[(size_t) w].time ((double) i / N); mean += buf[(size_t) i]; }
            mean /= N;
            for (int i = 0; i < N; ++i) buf[(size_t) i] -= (float) mean;
            fft.performRealOnlyForwardTransform (buf.data(), true);
            for (int k = 0; k <= N / 2; ++k) spec[(size_t) k] = { buf[(size_t) (2 * k)], buf[(size_t) (2 * k + 1)] };
            spec[0] = 0.0;
        }
        else
        {
            // sum_h a_h sin(2 pi h x + ph): as bins of a real inverse FFT (JUCE's inverse divides by N)
            for (int h = 1; h <= H && h < N / 2; ++h)
            {
                const double a = sh[(size_t) w].amp (h);
                if (a == 0.0) continue;
                const double ph = sh[(size_t) w].phase - juce::MathConstants<double>::halfPi;   // sin = cos shifted
                spec[(size_t) h] = std::polar (a * N * 0.5, ph);
            }
        }
        float norm = 1.f;
        for (int m = 0; m < kMips; ++m)
        {
            const int keep = H >> m;
            std::fill (buf.begin(), buf.end(), 0.f);
            for (int k = 1; k <= N / 2 && k <= keep; ++k)
            {
                buf[(size_t) (2 * k)] = (float) spec[(size_t) k].real();
                buf[(size_t) (2 * k + 1)] = (float) spec[(size_t) k].imag();
            }
            fft.performRealOnlyInverseTransform (buf.data());
            if (m == 0)
            {
                float pk = 0.f;
                for (int i = 0; i < N; ++i) pk = std::max (pk, std::abs (buf[(size_t) i]));
                norm = pk > 1e-9f ? 1.f / pk : 1.f;
            }
            float* t = data.data() + ((size_t) w * kMips + (size_t) m) * (N + 1);
            for (int i = 0; i < N; ++i) t[i] = buf[(size_t) i] * norm;
            t[N] = t[0];
        }
    }
}

void Wavetable::preview (float pos, float* out, int n) const noexcept
{
    pos = clampf (pos, 0.f, (float) (kWaves - 1));
    const int a = std::min (kWaves - 2, (int) pos);
    const float f = pos - (float) a;
    const float* ta = table (a, 2);
    const float* tb = table (a + 1, 2);
    for (int i = 0; i < n; ++i)
    {
        const int k = (int) ((float) i / (float) n * kSize);
        out[i] = ta[k] + (tb[k] - ta[k]) * f;
    }
}
} // namespace mz
