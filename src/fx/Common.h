#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <array>
#include <vector>
#include <atomic>
#include <memory>
#include <algorithm>
#include <complex>

namespace chimera
{
constexpr int kNumLanes = 4;
constexpr int kMaxVoices = 32;
constexpr int kMaxCopies = 2;            // 2.16: the ensemble: copies of a note per lane
constexpr int kSubBlock = 32;           // modulation update interval (samples)
constexpr int kMaxFFT = 4096;           // largest morph FFT size
constexpr int kNumLFOs = 6;
constexpr int kNumModEnvs = 3;
constexpr int kNumMacros = 8;
constexpr int kNumModSlots = 64;
constexpr int kNumSeqLanes = 8;
constexpr int kMaxSeqSteps = 64;
constexpr int kMaxSubSteps = 8;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

using cfloat = std::complex<float>;

// text with Polish letters: JUCE reads a plain const char* as ASCII
inline juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
inline juce::String productName() { return "majonez"; }
// Documents/świeżo: presets, prints, controller presets, the library, your IRs.
// The first time, everything from Documents/Chimera (2.3 and before) is copied over (the old folder stays).
juce::File appDataDir();
inline juce::String presetExt() { return "swiezo"; }        // new presets; .chimera files still load
inline juce::String presetWildcard() { return "*.swiezo;*.chimera"; }

// overtone accents: a gain per harmonic 1..32 from the chosen harmonics (bit h-1 of mask, h <= 16) and a
// moving focus (a bell around harmonic `focus`, `width` harmonics wide; focus < 0.5 is off)
inline void overtoneAccents (float gainDb, float focus, float width, uint32_t mask, std::array<float, 33>& g) noexcept
{
    g.fill (1.f);
    if (std::abs (gainDb) < 0.01f) return;
    for (int h = 1; h <= 32; ++h)
    {
        float w = (h <= 16 && ((mask >> (h - 1)) & 1u)) ? 1.f : 0.f;
        if (focus >= 0.5f) { const float d = ((float) h - focus) / std::max (0.05f, width); w = std::max (w, std::exp (-d * d)); }
        if (w > 1e-4f) g[(size_t) h] = std::pow (10.f, gainDb * w * 0.05f);
    }
}

// NaN-safe: a NaN (a corrupted state, say) comes out as 0, never as NaN (2.12.2)
inline float clamp01 (float x) noexcept { return x > 0.f ? (x < 1.f ? x : 1.f) : 0.f; }
// rounded to an int; def when it isn't a finite number an int can hold (a float -> int out of range is UB) (2.12.2)
inline int safeRound (double x, int def = 0) noexcept { return std::isfinite (x) && std::abs (x) < 2.0e9 ? (int) std::lround (x) : def; }
// a value read from a saved state: def when it isn't a finite number, else held to lo .. hi (2.12.2)
inline float finiteIn (float x, float def, float lo, float hi) noexcept { return std::isfinite (x) ? (x < lo ? lo : (x > hi ? hi : x)) : def; }
inline float clampf (float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf (float a, float b, float t) noexcept { return a + (b - a) * t; }
inline float dbToGain (float db) noexcept { return db <= -99.f ? 0.f : std::pow (10.f, db * 0.05f); }
inline float gainToDb (float g) noexcept { return g <= 1e-6f ? -120.f : 20.f * std::log10 (g); }
inline float semisToRatio (float s) noexcept { return std::exp2 (s * (1.f / 12.f)); }
inline float midiToHz (float n) noexcept { return 440.f * std::exp2 ((n - 69.f) * (1.f / 12.f)); }
inline float wrapPhase (float p) noexcept { return p - std::floor (p); }
inline float princArg (float p) noexcept { return p - kTwoPi * std::floor ((p + kPi) * (1.f / kTwoPi)); }

// fast approximations (accurate enough for spectral magnitude work)
// |z| without the overflow care of std::abs (hypotf): the spectra here are nowhere near float's range (2.12)
inline float cmag (std::complex<float> z) noexcept { return std::sqrt (z.real() * z.real() + z.imag() * z.imag()); }
inline float fastLog2 (float x) noexcept
{
    union { float f; uint32_t i; } v { x };
    float e = (float) (int) ((v.i >> 23) & 255) - 128.f;
    v.i = (v.i & 0x807fffffu) | 0x3f800000u;
    float m = v.f;
    return e + (-0.34484843f * m + 2.02466578f) * m - 0.67487759f;
}
inline float fastExp2 (float p) noexcept
{
    p = clampf (p, -126.f, 126.f);
    float w = std::floor (p);
    float z = p - w;
    union { uint32_t i; float f; } v { (uint32_t) ((1u << 23) * (p + 121.2740575f + 27.7280233f / (4.84252568f - z) - 1.49012907f * z)) };
    return v.f;
}
inline float fastTanh (float x) noexcept
{
    x = clampf (x, -4.5f, 4.5f);
    float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}

// atan2 with ~1e-5 rad error
inline float fastAtan2 (float y, float x) noexcept
{
    const float ax = std::abs (x), ay = std::abs (y);
    if (ax < 1e-30f && ay < 1e-30f) return 0.f;
    const bool swap = ay > ax;
    const float t = swap ? ax / ay : ay / ax;
    const float t2 = t * t;
    float r = t * (0.99997726f + t2 * (-0.33262347f + t2 * (0.19354346f + t2 * (-0.11643287f + t2 * (0.05265332f + t2 * -0.01172120f)))));
    if (swap) r = 1.57079632679f - r;
    if (x < 0.f) r = 3.14159265359f - r;
    return y < 0.f ? -r : r;
}
// sin & cos of arbitrary phase (~2e-6 error)
inline void fastSinCos (float x, float& s, float& c) noexcept
{
    x = x - kTwoPi * std::floor (x * (1.f / kTwoPi) + 0.5f);   // [-pi, pi]
    // reduce to [-pi/2, pi/2] for sine
    float xs = x; float cs = 1.f;
    if (xs > 1.57079632679f) { xs = kPi - xs; cs = -1.f; }
    else if (xs < -1.57079632679f) { xs = -kPi - xs; cs = -1.f; }
    const float z = xs * xs;
    s = xs * (1.f + z * (-0.16666667f + z * (0.0083333310f + z * (-0.00019840874f + z * 2.7525562e-6f))));
    const float cz = 1.f + z * (-0.5f + z * (0.041666638f + z * (-0.0013888378f + z * 2.4760495e-5f)));
    c = cs * cz;
}

// small fast PRNG (xorshift), safe for audio thread
struct Rng
{
    uint32_t s = 0x9E3779B9u;
    explicit Rng (uint32_t seed = 0x1234567u) noexcept { setSeed (seed); }
    void setSeed (uint32_t seed) noexcept { s = seed ? seed : 0x9E3779B9u; }
    inline uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni() noexcept { return (float) (next() >> 8) * (1.f / 16777216.f); }   // [0,1)
    inline float bi() noexcept { return uni() * 2.f - 1.f; }                              // [-1,1)
};
inline uint32_t hash32 (uint32_t x) noexcept
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x;
}
inline float hashUni (uint32_t x) noexcept { return (float) (hash32 (x) >> 8) * (1.f / 16777216.f); }

// one-pole smoother
struct Smoother
{
    float v = 0.f, coef = 0.f;
    void setTime (float seconds, float sr) noexcept { coef = seconds <= 0.f ? 0.f : std::exp (-1.f / (seconds * sr)); }
    inline float process (float target) noexcept { v = target + coef * (v - target); return v; }
    void reset (float x) noexcept { v = x; }
};

// Tempo divisions shared by LFOs, delay and sequencer
inline const juce::StringArray& tempoDivisionNames()
{
    static juce::StringArray n { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/2T", "1/2.", "1/4", "1/4T", "1/4.",
                                 "1/8", "1/8T", "1/8.", "1/16", "1/16T", "1/16.", "1/32", "1/32T", "1/64" };
    return n;
}
inline double tempoDivisionBeats (int idx) noexcept
{
    static const double b[] = { 32, 16, 8, 4, 2, 4.0 / 3.0, 3, 1, 2.0 / 3.0, 1.5, 0.5, 1.0 / 3.0, 0.75,
                                0.25, 1.0 / 6.0, 0.375, 0.125, 1.0 / 12.0, 0.0625 };
    return b[juce::jlimit (0, 18, idx)];
}

// Hermite (4-point, 3rd order) interpolation
inline float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
{
    const float c = (x1 - xm1) * 0.5f;
    const float v = x0 - x1;
    const float w = c + v;
    const float a = w + v + (x2 - x0) * 0.5f;
    const float bNeg = w + a;
    return ((((a * t) - bNeg) * t + c) * t + x0);
}

} // namespace chimera
