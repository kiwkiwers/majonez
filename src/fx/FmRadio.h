#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace chimera
{
// The radio inside FUCK THAT, OVER (after the Fairfield Circuitry Roger That): a 4046-style FM modulator
// (a square-wave VCO swung by the audio) and a PLL demodulator (a second square-wave VCO, an XOR phase
// comparator and an RC loop filter). The loop runs oversampled; the phase comparator is integrated exactly
// between the two oscillators' edges, so it stays clean however fast the VCOs run. Nothing here is a
// filter pretending to be a radio: squeals between stations, crackle at the edge of lock, harmonic
// "stations" and the self-noise all come out of the loop itself.
struct FmRadio
{
    int over = 16;                             // loop steps per audio sample (the loop runs near 768 kHz)
    static constexpr double kCarrier = 20000.0; // modulator rest frequency (Hz)
    static constexpr double kDev = 0.3;         // full-scale audio swings the carrier +-30 %

    // controls (set per block)
    double tuneHz = kCarrier;    // demodulator VCO free-run frequency (TUNE + R)
    double vcoSpan = 0.4;        // demodulator VCO swing, +-fraction of tuneHz across the loop filter range
    double loopHz = 3000.0;      // loop filter cutoff (SHIFT)
    double noise = 0.0012;       // relative FM noise of the modulator (circuit hiss)

    void prepare (double audioRate)
    {
        over = std::max (4, std::min (32, (int) std::lround (768000.0 / audioRate)));
        fs = audioRate * over;
        dt = 1.0 / fs;
        // decimation: two cascaded 2-pole low-passes at 15 kHz, run at the loop rate
        designLP (15000.0, 0.54, d1); designLP (15000.0, 1.31, d2);
        reset();
    }
    void reset()
    {
        phA = 0.0; phD = 0.25; lf = 0.5; aPrev = 0.0;
        for (auto* b : { &d1, &d2 }) b->z1 = b->z2 = 0.0;
        fAavg = fDavg = kCarrier;
    }
    void seed (uint32_t s) { rng = s | 1u; }

    // one audio sample in (the preamp output), the demodulated loop voltage out (0..1, rest near 0.5)
    inline double process (double a) noexcept
    {
        const double aLF = 1.0 - std::exp (-2.0 * 3.141592653589793 * loopHz * dt);
        double y = 0.0;
        const double inv = 1.0 / (double) over;
        for (int k = 0; k < over; ++k)
        {
            const double ai = aPrev + (a - aPrev) * (double) (k + 1) * inv;
            const double fA = std::max (100.0, kCarrier * (1.0 + kDev * ai + noise * gauss()));
            const double fD = std::max (50.0, tuneHz * (1.0 + vcoSpan * (2.0 * lf - 1.0)));
            const double x = xorAverage (phA, fA * dt, phD, fD * dt);
            phA += fA * dt; phA -= std::floor (phA);
            phD += fD * dt; phD -= std::floor (phD);
            lf += (x - lf) * aLF;
            y = biquad (d2, biquad (d1, lf));
            fAavg += (fA - fAavg) * 2e-4; fDavg += (fD - fDavg) * 2e-4;
        }
        aPrev = a;
        return y;
    }

    // for the display
    double carrierNow() const noexcept { return fAavg; }
    double receiverNow() const noexcept { return fDavg; }

private:
    struct BQ { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0; };
    double fs = 768000.0, dt = 1.0 / 768000.0;
    double phA = 0.0, phD = 0.25, lf = 0.5, aPrev = 0.0;
    double fAavg = kCarrier, fDavg = kCarrier;
    BQ d1 {}, d2 {};
    uint32_t rng = 0x1234567u;

    void designLP (double f, double q, BQ& b)
    {
        const double w = 2.0 * 3.141592653589793 * f / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q), n = 1.0 + al;
        b.b0 = (1.0 - c) * 0.5 / n; b.b1 = (1.0 - c) / n; b.b2 = b.b0; b.a1 = -2.0 * c / n; b.a2 = (1.0 - al) / n;
    }
    static inline double biquad (BQ& b, double x) noexcept
    {
        const double y = b.b0 * x + b.z1;
        b.z1 = b.b1 * x - b.a1 * y + b.z2;
        b.z2 = b.b2 * x - b.a2 * y;
        return y;
    }
    inline double gauss() noexcept
    {
        // sum of four uniforms: cheap, near-gaussian, unit variance
        double s = 0.0;
        for (int i = 0; i < 4; ++i) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; s += (double) rng * (1.0 / 4294967296.0); }
        return (s - 2.0) * 1.7320508;
    }
    // square waves high for the first half of each cycle; the XOR of the two, averaged over one step
    static inline double xorAverage (double pa, double da, double pd, double dd) noexcept
    {
        double cuts[24]; int n = 0;
        auto addEdges = [&] (double p, double d) {
            if (d <= 0.0) return;
            double next = std::floor (p * 2.0 + 1.0) * 0.5;              // the next half-cycle boundary
            while (next < p + d && n < 22) { cuts[n++] = (next - p) / d; next += 0.5; }
        };
        addEdges (pa, da); addEdges (pd, dd);
        if (n == 0) return ((std::fmod (pa, 1.0) < 0.5) != (std::fmod (pd, 1.0) < 0.5)) ? 1.0 : 0.0;
        std::sort (cuts, cuts + n);
        cuts[n++] = 1.0;
        double acc = 0.0, u0 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double u1 = cuts[i], um = 0.5 * (u0 + u1);
            double qa = pa + da * um, qd = pd + dd * um;
            qa -= std::floor (qa); qd -= std::floor (qd);
            if ((qa < 0.5) != (qd < 0.5)) acc += u1 - u0;
            u0 = u1;
        }
        return acc;
    }
};
} // namespace chimera
