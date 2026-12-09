// 2.12: engines after Airwindows plugins (MIT, Chris Johnson). See Airwin.h.
#include "Airwin.h"
#include <algorithm>

namespace chimera::aw
{
namespace
{
constexpr double kPi = 3.14159265358979323846, kHalfPi = 1.57079632679489661923, kPhi = 1.618033988749894848204586;
inline uint32_t xorshift (uint32_t& s) noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
inline double sgnSq (double v) noexcept { return v * std::abs (v); }
} // namespace

// ---------------------------------------------------------------- PAFNUTY
void Pafnuty::set (const float* k) noexcept
{
    static const double scale[9] = { 1.0, -0.60, -0.60, 0.45, 0.45, -0.38, -0.38, 0.35, 0.35 };
    for (int i = 0; i < 9; ++i) w[(size_t) i] = sgnSq ((double) k[i] * scale[i]);
}

double Pafnuty::effect (double x) const noexcept
{
    const double p2 = x * x, p3 = p2 * x, p4 = p3 * x, p5 = p4 * x, p6 = p5 * x, p7 = p6 * x, p8 = p7 * x, p9 = p8 * x, p10 = p9 * x;
    double e = 0.0;
    if (w[0] != 0.0) e += w[0] * (2.0 * p2);
    if (w[1] != 0.0) e += w[1] * (4.0 * p3 - 3.0 * x);
    if (w[2] != 0.0) e += w[2] * (8.0 * p4 - 8.0 * p2);
    if (w[3] != 0.0) e += w[3] * (16.0 * p5 - 20.0 * p3 + 5.0 * x);
    if (w[4] != 0.0) e += w[4] * (32.0 * p6 - 48.0 * p4 + 18.0 * p2);
    if (w[5] != 0.0) e += w[5] * (64.0 * p7 - 112.0 * p5 + 56.0 * p3 - 7.0 * x);
    if (w[6] != 0.0) e += w[6] * (128.0 * p8 - 256.0 * p6 + 160.0 * p4 - 32.0 * p2);
    if (w[7] != 0.0) e += w[7] * (256.0 * p9 - 576.0 * p7 + 432.0 * p5 - 120.0 * p3 + 9.0 * x);
    if (w[8] != 0.0) e += w[8] * (512.0 * p10 - 1280.0 * p8 + 1120.0 * p6 - 400.0 * p4 + 50.0 * p2);
    return e;
}

// ---------------------------------------------------------------- FRACTURE
double fracture (double x, double density, int folds, double threshold) noexcept
{
    x *= density;
    for (int k = 0; k < folds; ++k)
    {
        x *= std::abs (x) + 1.0;
        if (std::abs (x) > 1.0e9) x = x > 0.0 ? 1.0e9 : -1.0e9;     // past this it is noise anyway; never inf
    }
    if (x > kHalfPi) return std::sin (x) * threshold + (1.0 - threshold);
    if (x < -kHalfPi) return std::sin (x) * threshold - (1.0 - threshold);
    return std::sin (x);
}

// ---------------------------------------------------------------- HUGE
double Huge::process (double x, double threshold, double attack) noexcept
{
    // the harmonics come from the input held to -1 .. 1 (the polynomials run away past it)
    const double c = std::clamp (x, -1.0, 1.0);
    const double p3 = c * c * c, p5 = p3 * c * c, p7 = p5 * c * c, p9 = p7 * c * c, p11 = p9 * c * c, p13 = p11 * c * c;
    const double o[6] = { (4.0 * p3 - 3.0 * c) * -0.36,
                          (16.0 * p5 - 20.0 * p3 + 5.0 * c) * 0.2025,
                          (64.0 * p7 - 112.0 * p5 + 56.0 * p3 - 7.0 * c) * -0.1444,
                          (256.0 * p9 - 576.0 * p7 + 432.0 * p5 - 120.0 * p3 + 9.0 * c) * 0.1225,
                          (1024.0 * p11 - 2816.0 * p9 + 2816.0 * p7 - 1232.0 * p5 + 220.0 * p3 - 11.0 * c) * -0.1024,
                          (4096.0 * p13 - 13312.0 * p11 + 16640.0 * p9 - 9984.0 * p7 + 2912.0 * p5 - 364.0 * p3 + 13.0 * c) * 0.09 };
    for (int k = 0; k < 6; ++k)
    {
        const double slew = std::abs (o[k] - prev[(size_t) k]);
        prev[(size_t) k] = o[k];
        limit[(size_t) k] += slew < threshold ? attack : -attack;
    }
    // a harmonic that opens opens the ones below it; one that closes closes the ones above
    for (int k = 0; k < 6; ++k)
        if (limit[(size_t) k] > 1.0) for (int j = 0; j <= k; ++j) limit[(size_t) j] = 1.0;
    for (int k = 0; k < 6; ++k)
        if (limit[(size_t) k] < 0.0) for (int j = k; j < 6; ++j) limit[(size_t) j] = 0.0;
    double cheb = 0.0;
    for (int k = 0; k < 6; ++k) cheb += o[k] * limit[(size_t) k];
    const double y = x + (cheb + prevOut) * 0.5;
    prevOut = cheb;
    return y;
}

// ---------------------------------------------------------------- CREATURE
double Creature::process (double x, double source, int stages) noexcept
{
    stages = std::clamp (stages, 1, kMaxStages);
    for (int s = 0; s < stages; ++s)
    {
        x = (slew[(size_t) s] + std::sin (slew[(size_t) s] - x) * 0.5) * source;
        slew[(size_t) s] = x * 0.5;
    }
    return (stages & 1) ? -x : x;
}

// ---------------------------------------------------------------- ToTape9
void ToTape9::reset() noexcept
{
    for (int c = 0; c < 2; ++c)
    {
        iirEnc[c] = iirDec[c] = 0.0; compEnc[c] = compDec[c] = 1.0; avgEnc[c] = avgDec[c] = 0.0;
        d[(size_t) c].fill (0.0);
        sweep[c] = kPi; nextmax[c] = 0.5;
        hysteresis[c] = 0.0; headBump[c] = 0.0; lastDark[c] = 0.0;
        for (auto* a : { &avg32, &avg16, &avg8, &avg4, &avg2, &post32, &post16, &post8, &post4, &post2 }) (*a)[(size_t) c].fill (0.0);
        lastSample[c] = 0.0; wasPosClip[c] = wasNegClip[c] = false;
        intermediate[(size_t) c].fill (0.0); slewHist[(size_t) c].fill (0.0);
    }
    gcount = 0; avgPos = 0;
    gslew.fill (0.0);
    std::fill (std::begin (hdbA), std::end (hdbA), 0.0);
    std::fill (std::begin (hdbB), std::end (hdbB), 0.0);
}

void ToTape9::process (float* L, float* R, int n, const Knobs& k) noexcept
{
    enum { hFreq, hReso, hA0, hA1, hA2, hB1, hB2, hSL1, hSL2, hSR1, hSR2 };
    const double overallscale = sr / 44100.0;
    const int spacing = std::clamp ((int) std::floor (overallscale), 1, 16);
    const int slewsing = std::clamp ((int) std::floor (overallscale * 2.0), 2, 32);
    const double inputGain = std::pow (k.input * 2.0, 2.0);
    const double dublyAmount = k.tilt * 2.0;
    const double outlyAmount = std::max (-1.0, (1.0 - k.tilt) * -2.0);
    const double iirEncFreq = (1.0 - k.shape) / overallscale;
    const double iirDecFreq = k.shape / overallscale;
    const double flutDepth = std::min (498.0, std::pow (k.flutter, 6.0) * overallscale * 50.0);
    const double flutFrequency = (0.02 * std::pow (k.flutSpd, 3.0)) / overallscale;
    const double bias = k.bias * 2.0 - 1.0;
    double underBias = (std::pow (bias, 4.0) * 0.25) / overallscale;
    double overBias = std::pow (1.0 - bias, 3.0) / overallscale;
    if (bias > 0.0) underBias = 0.0;
    if (bias < 0.0) overBias = 1.0 / overallscale;
    for (int t = 9; t >= 1; --t) { gslew[(size_t) (3 * t - 1)] = overBias; overBias *= kPhi; }
    const double headBumpDrive = (k.headBump * 0.1) / overallscale;
    const double headBumpMix = k.headBump * 0.5;
    hdbA[hFreq] = (((k.headFreq * k.headFreq) * 175.0) + 25.0) / sr;
    hdbB[hFreq] = hdbA[hFreq] * 0.9375;
    hdbB[hReso] = hdbA[hReso] = 0.618033988749894848204586;
    hdbB[hA1] = hdbA[hA1] = 0.0;
    for (double* h : { hdbA, hdbB })
    {
        const double K = std::tan (kPi * h[hFreq]);
        const double norm = 1.0 / (1.0 + K / h[hReso] + K * K);
        h[hA0] = K / h[hReso] * norm;
        h[hA2] = -h[hA0];
        h[hB1] = 2.0 * (K * K - 1.0) * norm;
        h[hB2] = (1.0 - K / h[hReso] + K * K) * norm;
    }
    const double outputGain = k.output * 2.0;
    const double flutA0 = 0.24, flutSpan = 0.74;

    for (int i = 0; i < n; ++i)
    {
        double s[2] = { L[i], R[i] };
        if (inputGain != 1.0) { s[0] *= inputGain; s[1] *= inputGain; }
        // Dubly encode
        for (int c = 0; c < 2; ++c)
        {
            iirEnc[c] = (iirEnc[c] * (1.0 - iirEncFreq)) + (s[c] * iirEncFreq);
            double highPart = ((s[c] - iirEnc[c]) * 2.848);
            highPart += avgEnc[c]; avgEnc[c] = (s[c] - iirEnc[c]) * 1.152;
            highPart = std::clamp (highPart, -1.0, 1.0);
            double dubly = std::abs (highPart);
            if (dubly > 0.0)
            {
                const double adjust = std::log (1.0 + (255.0 * dubly)) / 2.40823996531;
                if (adjust > 0.0) dubly /= adjust;
                compEnc[c] = (compEnc[c] * (1.0 - iirEncFreq)) + (dubly * iirEncFreq);
                s[c] += ((highPart * compEnc[c]) * dublyAmount);
            }
        }
        // flutter
        if (flutDepth > 0.0)
        {
            if (gcount < 0 || gcount > 999) gcount = 999;
            for (int c = 0; c < 2; ++c)
            {
                d[(size_t) c][(size_t) gcount] = s[c];
                int count = gcount;
                const double offset = flutDepth + (flutDepth * std::sin (sweep[c]));
                sweep[c] += nextmax[c] * flutFrequency;
                if (sweep[c] > (kPi * 2.0))
                {
                    sweep[c] -= kPi * 2.0;
                    const double fa = flutA0 + ((double) fpd[c] / (double) UINT32_MAX * flutSpan);
                    xorshift (fpd[c]);
                    const double fb = flutA0 + ((double) fpd[c] / (double) UINT32_MAX * flutSpan);
                    const int o = 1 - c;
                    nextmax[c] = std::abs (fa - std::sin (sweep[o] + nextmax[o])) < std::abs (fb - std::sin (sweep[o] + nextmax[o])) ? fa : fb;
                }
                count += (int) std::floor (offset);
                const double fr = offset - std::floor (offset);
                const auto& dd = d[(size_t) c];
                const int i0 = std::clamp (count - ((count > 999) ? 1000 : 0), 0, 1001);
                const int i1 = std::clamp (count + 1 - ((count + 1 > 999) ? 1000 : 0), 0, 1001);
                s[c] = dd[(size_t) i0] * (1.0 - fr) + dd[(size_t) i1] * fr;
            }
            gcount--;
        }
        // bias: under-biased sticks, over-biased slews
        if (std::abs (bias) > 0.001)
        {
            for (int x = 0; x < 27; x += 3)
            {
                for (int c = 0; c < 2; ++c)
                {
                    double& prev = gslew[(size_t) (x + c)];
                    if (underBias > 0.0)
                    {
                        const double stuck = std::abs (s[c] - (prev / 0.975)) / underBias;
                        if (stuck < 1.0) s[c] = (s[c] * stuck) + ((prev / 0.975) * (1.0 - stuck));
                    }
                    const double th = gslew[(size_t) (x + 2)];
                    if ((s[c] - prev) > th) s[c] = prev + th;
                    if (-(s[c] - prev) > th) s[c] = prev - th;
                    prev = s[c] * 0.975;
                }
            }
        }
        // a tiny hysteresis
        for (int c = 0; c < 2; ++c)
        {
            const double apply = (1.0 - std::abs (s[c])) * (1.0 - std::abs (s[c])) * 0.012;
            hysteresis[c] = std::clamp (hysteresis[c] + (s[c] * std::abs (s[c])), -0.011449, 0.011449) * 0.999;
            s[c] += hysteresis[c] * apply;
        }
        // TapeHack2: averaging that follows the slew, around a Taylor-series sine
        if (avgPos > 31) avgPos = 0;
        double avgSlew[2];
        for (int c = 0; c < 2; ++c)
        {
            double dark = s[c];
            auto stage = [&] (std::array<std::array<double, 33>, 2>& arr, int len, int pos) {
                arr[(size_t) c][(size_t) pos] = dark;
                double sum = 0.0;
                for (int x = 0; x < len; ++x) sum += arr[(size_t) c][(size_t) x];
                dark = sum / (double) len;
            };
            if (slewsing > 31) stage (avg32, 32, avgPos);
            if (slewsing > 15) stage (avg16, 16, avgPos % 16);
            if (slewsing > 7) stage (avg8, 8, avgPos % 8);
            if (slewsing > 3) stage (avg4, 4, avgPos % 4);
            if (slewsing > 1) stage (avg2, 2, avgPos % 2);
            double as = std::min (std::abs (lastDark[c] - s[c]) * 0.12 * overallscale, 1.0);
            as = 1.0 - (1.0 - as * 1.0 - as);
            avgSlew[c] = as;
            s[c] = (s[c] * (1.0 - as)) + (dark * as);
            lastDark[c] = dark;
            // TapeHack
            double x = std::clamp (s[c], -2.305929007734908, 2.305929007734908);
            const double addtwo = x * x;
            double empower = x * addtwo;
            x -= empower / 6.0; empower *= addtwo;
            x += empower / 69.0; empower *= addtwo;
            x -= empower / 2530.08; empower *= addtwo;
            x += empower / 224985.6; empower *= addtwo;
            x -= empower / 9979200.0;
            s[c] = x;
        }
        for (int c = 0; c < 2; ++c)
        {
            double dark = s[c];
            auto stage = [&] (std::array<std::array<double, 33>, 2>& arr, int len, int pos) {
                arr[(size_t) c][(size_t) pos] = dark;
                double sum = 0.0;
                for (int x = 0; x < len; ++x) sum += arr[(size_t) c][(size_t) x];
                dark = sum / (double) len;
            };
            if (slewsing > 31) stage (post32, 32, avgPos);
            if (slewsing > 15) stage (post16, 16, avgPos % 16);
            if (slewsing > 7) stage (post8, 8, avgPos % 8);
            if (slewsing > 3) stage (post4, 4, avgPos % 4);
            if (slewsing > 1) stage (post2, 2, avgPos % 2);
            s[c] = (s[c] * (1.0 - avgSlew[c])) + (dark * avgSlew[c]);
        }
        avgPos++;
        // head bump: a resonant low band fed by a soft-limited integrator
        if (headBumpMix > 0.0)
        {
            const double sq = 0.0618 / std::sqrt (overallscale);
            for (int c = 0; c < 2; ++c)
            {
                headBump[c] += s[c] * headBumpDrive;
                headBump[c] -= headBump[c] * headBump[c] * headBump[c] * sq;
                const int s1 = c == 0 ? hSL1 : hSR1, s2 = c == 0 ? hSL2 : hSR2;
                const double biq = (headBump[c] * hdbA[hA0]) + hdbA[s1];
                hdbA[s1] = (headBump[c] * hdbA[hA1]) - (biq * hdbA[hB1]) + hdbA[s2];
                hdbA[s2] = (headBump[c] * hdbA[hA2]) - (biq * hdbA[hB2]);
                const double hb = (biq * hdbB[hA0]) + hdbB[s1];
                hdbB[s1] = (biq * hdbB[hA1]) - (hb * hdbB[hB1]) + hdbB[s2];
                hdbB[s2] = (biq * hdbB[hA2]) - (hb * hdbB[hB2]);
                s[c] += hb * headBumpMix;
            }
        }
        // Dubly decode
        for (int c = 0; c < 2; ++c)
        {
            iirDec[c] = (iirDec[c] * (1.0 - iirDecFreq)) + (s[c] * iirDecFreq);
            double highPart = ((s[c] - iirDec[c]) * 2.628);
            highPart += avgDec[c]; avgDec[c] = (s[c] - iirDec[c]) * 1.372;
            highPart = std::clamp (highPart, -1.0, 1.0);
            double dubly = std::abs (highPart);
            if (dubly > 0.0)
            {
                const double adjust = std::log (1.0 + (255.0 * dubly)) / 2.40823996531;
                if (adjust > 0.0) dubly /= adjust;
                compDec[c] = (compDec[c] * (1.0 - iirDecFreq)) + (dubly * iirDecFreq);
                s[c] += ((highPart * compDec[c]) * outlyAmount);
            }
        }
        if (outputGain != 1.0) { s[0] *= outputGain; s[1] *= outputGain; }
        // ClipOnly3: peaks rounded over a 44.1 kHz sample's worth of latency
        for (int c = 0; c < 2; ++c)
        {
            double& x = s[c];
            double& last = lastSample[c];
            auto& inter = intermediate[(size_t) c];
            auto& slw = slewHist[(size_t) c];
            const double noise = 1.0 - (((double) fpd[c] / (double) UINT32_MAX) * 0.076);
            if (wasPosClip[c]) { if (x < last) last = (0.9085097 * noise) + (x * (1.0 - noise)); else last = 0.94; }
            wasPosClip[c] = false;
            if (x > 0.9085097) { wasPosClip[c] = true; x = (0.9085097 * noise) + (last * (1.0 - noise)); }
            if (wasNegClip[c]) { if (x > last) last = (-0.9085097 * noise) + (x * (1.0 - noise)); else last = -0.94; }
            wasNegClip[c] = false;
            if (x < -0.9085097) { wasNegClip[c] = true; x = (-0.9085097 * noise) + (last * (1.0 - noise)); }
            slw[(size_t) (spacing * 2)] = std::abs (last - x);
            for (int q = spacing * 2; q > 0; --q) slw[(size_t) (q - 1)] = slw[(size_t) q];
            inter[(size_t) spacing] = x; x = last;
            for (int q = spacing; q > 0; --q) inter[(size_t) (q - 1)] = inter[(size_t) q];
            last = inter[0];
            if (wasPosClip[c] || wasNegClip[c])
            {
                for (int q = spacing; q > 0; --q) last += inter[(size_t) q];
                last /= spacing;
            }
            double finalSlew = 0.0;
            for (int q = spacing * 2; q >= 0; --q) finalSlew = std::max (finalSlew, slw[(size_t) q]);
            const double postclip = 0.94 / (1.0 + (finalSlew * 1.3986013));
            x = std::clamp (x, -postclip, postclip);
            xorshift (fpd[c]);
        }
        L[i] = (float) s[0];
        R[i] = (float) s[1];
    }
}

// ---------------------------------------------------------------- TakeCare
void TakeCare::prepare (double sampleRate)
{
    sr = sampleRate;
    for (auto& v : a) v.assign ((size_t) kBuf, 0.f);
    reset();
}

void TakeCare::reset() noexcept
{
    for (auto& v : a) std::fill (v.begin(), v.end(), 0.f);
    c.fill (1);
    f3AL = f3BL = f3CL = f3CR = f3FR = f3IR = avg3L = avg3R = 0.0;
    std::fill (std::begin (bez), std::end (bez), 0.0);
    bez[16] = 1.0;
    rotate = 0.0; oldfpd = 0.4294967295; buf = 8192; vibDepth = 0.0; derezA = derezB = 0.5;
    lastSample[0] = lastSample[1] = 0.0; wasPosClip[0] = wasPosClip[1] = wasNegClip[0] = wasNegClip[1] = false;
}

void TakeCare::process (const float* inL, const float* inR, float* wetL, float* wetR, int n, const Knobs& k) noexcept
{
    if (! ready()) { std::fill (wetL, wetL + n, 0.f); std::fill (wetR, wetR + n, 0.f); return; }
    enum { AL, BL, CL_, DL, EL, FL, GL, HL, IL, AR, BR, CR, DR, ER, FR, GR, HR, IR };
    enum { bAL, bAR, bBL, bBR, bCL, bCR, bInL, bInR, bUnInL, bUnInR, bSampL, bSampR, bAvgInL, bAvgInR, bAvgOutL, bAvgOutR, bCycle };
    const double overallscale = sr / 44100.0;
    const double vibRandom = std::pow (k.rando, 3.0) * 0.99;
    const double targetDepth = std::pow (k.depth, 2.0) * 0.5;
    const double reg3n = k.regen * 0.0625;
    derezA = derezB; derezB = k.derez * 2.0;
    bool stepped = true;
    if (derezB > 1.0) { stepped = false; derezB = 1.0 - (derezB - 1.0); }
    derezB = std::min (std::max (derezB / overallscale, 0.0005), 1.0);
    const int bezFraction = (int) (1.0 / derezB);
    double bezTrim = (double) bezFraction / (bezFraction + 1.0);
    if (stepped) { derezB = 1.0 / bezFraction; bezTrim = 1.0 - (derezB * bezTrim); }
    else
    {
        derezB /= (2.0 / std::pow (overallscale, 0.5 - ((overallscale - 1.0) * 0.0375)));
        bezTrim = 1.0 - std::pow (derezB * 0.5, 1.0 / (derezB * 0.5));
    }
    // the sweep in Hz: one turn of 'rotate' per period, at the inside rate
    const double vibSpeed = 2.0 * kPi * k.rateHz / (sr * std::max (1.0e-4, derezB));
    const int targetBuf = (int) (std::pow (k.buffer, 3.0) * 32510.0) + 256;

    auto wr = [this] (int idx, double v) {
        a[(size_t) idx][(size_t) c[(size_t) idx]] = (float) v;
        int& ci = c[(size_t) idx];
        ++ci; if (ci < 0 || ci > buf) ci = 0;
    };
    auto rd = [this] (int idx, double m) {
        const auto& arr = a[(size_t) idx];
        const double p0 = c[(size_t) idx] + m, p1 = p0 + 1.0;
        const int i0 = std::clamp ((int) (p0 - ((p0 > buf) ? buf + 1 : 0)), 0, kBuf - 1);
        const int i1 = std::clamp ((int) (p1 - ((p1 > buf) ? buf + 1 : 0)), 0, kBuf - 1);
        const double fr = m - std::floor (m);
        return (double) arr[(size_t) i0] * (1.0 - fr) + (double) arr[(size_t) i1] * fr;
    };
    auto clipOnly = [this] (double x, int ch) {
        x = std::clamp (x, -4.0, 4.0);
        double& last = lastSample[ch];
        if (wasPosClip[ch]) { if (x < last) last = 0.79 + (x * 0.2); else last = 0.2 + (last * 0.79); }
        wasPosClip[ch] = false;
        if (x > 0.99) { wasPosClip[ch] = true; x = 0.79 + (last * 0.2); }
        if (wasNegClip[ch]) { if (x > last) last = -0.79 + (x * 0.2); else last = -0.2 + (last * 0.79); }
        wasNegClip[ch] = false;
        if (x < -0.99) { wasNegClip[ch] = true; x = -0.79 + (last * 0.2); }
        last = x;
        return x;
    };

    for (int i = 0; i < n; ++i)
    {
        const double temp = (double) (n - 1 - i) / (double) n;
        const double derez = (derezA * temp) + (derezB * (1.0 - temp));
        const double inputL = inL[i], inputR = inR[i];
        bez[bCycle] += derez;
        bez[bSampL] += ((inputL + bez[bInL]) * derez);
        bez[bSampR] += ((inputR + bez[bInR]) * derez);
        bez[bInL] = inputL; bez[bInR] = inputR;
        if (bez[bCycle] > 1.0)
        {
            if (stepped) bez[bCycle] = 0.0; else bez[bCycle] -= 1.0;
            double sL = (bez[bSampL] + bez[bAvgInL]) * 0.5; bez[bAvgInL] = bez[bSampL];
            double sR = (bez[bSampR] + bez[bAvgInR]) * 0.5; bez[bAvgInR] = bez[bSampR];
            rotate += oldfpd * vibSpeed;
            if (rotate > kPi * 2.0)
            {
                rotate -= kPi * 2.0;
                oldfpd = (1.0 - vibRandom) + ((fpdL * 0.000000000618) * vibRandom);
            }
            vibDepth = (vibDepth * 0.99) + (targetDepth * 0.01);
            if (buf < targetBuf) buf++;
            if (buf > targetBuf) buf--;
            double m[9];
            for (int q = 0; q < 9; ++q) m[q] = (std::sin (rotate + (kPi / 9.0) * q) + 1.0) * vibDepth * buf;
            sL = std::sin (std::clamp (sL * 0.5, -kHalfPi, kHalfPi));
            sR = std::sin (std::clamp (sR * 0.5, -kHalfPi, kHalfPi));
            wr (AL, sL + std::clamp (f3AL * reg3n, -kPi, kPi));
            wr (BL, sL + std::clamp (f3BL * reg3n, -kPi, kPi));
            wr (CL_, sL + std::clamp (f3CL * reg3n, -kPi, kPi));
            wr (CR, sR + std::clamp (f3CR * reg3n, -kPi, kPi));
            wr (FR, sR + std::clamp (f3FR * reg3n, -kPi, kPi));
            wr (IR, sR + std::clamp (f3IR * reg3n, -kPi, kPi));
            const double oAL = rd (AL, m[0]), oBL = rd (BL, m[1]), oCL = rd (CL_, m[2]);
            const double oCR = rd (CR, m[2]), oFR = rd (FR, m[5]), oIR = rd (IR, m[8]);
            wr (DL, ((oBL + oCL) * -2.0) + oAL);
            wr (EL, ((oAL + oCL) * -2.0) + oBL);
            wr (FL, ((oAL + oBL) * -2.0) + oCL);
            wr (BR, ((oFR + oIR) * -2.0) + oCR);
            wr (ER, ((oCR + oIR) * -2.0) + oFR);
            wr (HR, ((oCR + oFR) * -2.0) + oIR);
            const double oDL = rd (DL, m[3]), oEL = rd (EL, m[4]), oFL = rd (FL, m[5]);
            const double oBR = rd (BR, m[1]), oER = rd (ER, m[4]), oHR = rd (HR, m[7]);
            wr (GL, ((oEL + oFL) * -2.0) + oDL);
            wr (HL, ((oDL + oFL) * -2.0) + oEL);
            wr (IL, ((oDL + oEL) * -2.0) + oFL);
            wr (AR, ((oER + oHR) * -2.0) + oBR);
            wr (DR, ((oBR + oHR) * -2.0) + oER);
            wr (GR, ((oBR + oER) * -2.0) + oHR);
            const double oGL = rd (GL, m[6]), oHL = rd (HL, m[7]), oIL = rd (IL, m[8]);
            const double oAR = rd (AR, m[0]), oDR = rd (DR, m[3]), oGR = rd (GR, m[6]);
            f3AL = f3BL = f3CL = ((oGR + oHR) * -2.0) + oIR;
            f3CR = f3FR = f3IR = ((oAL + oDL) * -2.0) + oGL;
            double outL = (oGL + oHL + oIL) * 0.03125;
            double outR = (oAR + oDR + oGR) * 0.03125;
            f3AL = (f3AL + f3AL + f3AL + std::abs (avg3L)) * 0.25; avg3L = f3AL;
            f3CR = (f3CR + f3CR + f3CR + std::abs (avg3R)) * 0.25; avg3R = f3CR;
            outL = std::asin (clipOnly (outL, 0) * 0.7);
            outR = std::asin (clipOnly (outR, 1) * 0.7);
            bez[bCL] = bez[bBL]; bez[bBL] = bez[bAL]; bez[bAL] = outL; bez[bSampL] = 0.0;
            bez[bCR] = bez[bBR]; bez[bBR] = bez[bAR]; bez[bAR] = outR; bez[bSampR] = 0.0;
        }
        const double X = bez[bCycle] * bezTrim;
        const double CBL = (bez[bCL] * (1.0 - X)) + (bez[bBL] * X);
        const double CBR = (bez[bCR] * (1.0 - X)) + (bez[bBR] * X);
        const double BAL = (bez[bBL] * (1.0 - X)) + (bez[bAL] * X);
        const double BAR = (bez[bBR] * (1.0 - X)) + (bez[bAR] * X);
        const double CBAL = (bez[bBL] + (CBL * (1.0 - X)) + (BAL * X)) * -0.25;
        const double CBAR = (bez[bBR] + (CBR * (1.0 - X)) + (BAR * X)) * -0.25;
        const double yL = CBAL + bez[bAvgOutL]; bez[bAvgOutL] = CBAL;
        const double yR = CBAR + bez[bAvgOutR]; bez[bAvgOutR] = CBAR;
        wetL[i] = (float) (yL * k.out);
        wetR[i] = (float) (yR * k.out);
        xorshift (fpdL);
    }
}

// ---------------------------------------------------------------- ButterComp2
void ButterComp::reset() noexcept
{
    for (int c = 0; c < 2; ++c)
    {
        controlApos[c] = controlAneg[c] = controlBpos[c] = controlBneg[c] = 1.0;
        targetpos[c] = targetneg[c] = 1.0; lastOutput[c] = 0.0;
    }
    flip = false;
}

void ButterComp::process (float* L, float* R, int n, double compress, double outGain, double wet, double sampleRate, float* grOut) noexcept
{
    const double overallscale = sampleRate / 44100.0;
    const double inputgain = std::pow (10.0, (compress * 14.0) / 20.0);
    const double compfactor = 0.012 * (compress / 135.0);
    const double outputgain = ((inputgain - 1.0) / 1.5) + 1.0;
    double minMul = 1.0;
    float* io[2] = { L, R };
    for (int i = 0; i < n; ++i)
    {
        double total[2];
        double x[2], dry[2];
        for (int c = 0; c < 2; ++c)
        {
            dry[c] = io[c][i];
            x[c] = dry[c] * inputgain;
            double divisor = compfactor / (1.0 + std::abs (lastOutput[c]));
            divisor /= overallscale;
            const double remainder = divisor;
            divisor = 1.0 - divisor;
            double inputpos = std::max (0.0, x[c] + 1.0);
            const double outputpos = std::min (1.0, inputpos / 2.0);
            inputpos *= inputpos;
            targetpos[c] = targetpos[c] * divisor + inputpos * remainder;
            const double calcpos = 1.0 / (targetpos[c] * targetpos[c]);
            double inputneg = std::max (0.0, -x[c] + 1.0);
            const double outputneg = std::min (1.0, inputneg / 2.0);
            inputneg *= inputneg;
            targetneg[c] = targetneg[c] * divisor + inputneg * remainder;
            const double calcneg = 1.0 / (targetneg[c] * targetneg[c]);
            if (x[c] > 0.0)
            {
                if (flip) controlApos[c] = controlApos[c] * divisor + calcpos * remainder;
                else      controlBpos[c] = controlBpos[c] * divisor + calcpos * remainder;
            }
            else
            {
                if (flip) controlAneg[c] = controlAneg[c] * divisor + calcneg * remainder;
                else      controlBneg[c] = controlBneg[c] * divisor + calcneg * remainder;
            }
            total[c] = flip ? (controlApos[c] * outputpos) + (controlAneg[c] * outputneg)
                            : (controlBpos[c] * outputpos) + (controlBneg[c] * outputneg);
        }
        for (int c = 0; c < 2; ++c)
        {
            double y = x[c] * total[c] / outputgain * outGain;
            y = y * wet + dry[c] * (1.0 - wet);
            if (! std::isfinite (y)) y = 0.0;
            lastOutput[c] = y;
            io[c][i] = (float) y;
            minMul = std::min (minMul, total[c]);
        }
        flip = ! flip;
    }
    if (grOut != nullptr) *grOut = (float) (20.0 * std::log10 (std::max (1.0e-4, minMul)));
}
} // namespace chimera::aw
