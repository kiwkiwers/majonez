// 2.12 effects: the glitch shifter and distance (classic). Ports of Airwindows GlitchShifter and Distance3
// (MIT, Chris Johnson). See Fx212.h.
#include "Fx212.h"

namespace chimera
{
// ---------------------------------------------------------------- glitch shifter
void GlitchShifterFX::prepare (double s, int)
{
    sr = s;
    // the original's 65536-sample buffer is 1.5 s at 44.1 kHz: kept in time here
    widthMax = juce::jmax (1024, (int) (65536.0 * s / 44100.0));
    for (auto& c : ch) c.p.assign ((size_t) (2 * widthMax + 8), 0);
    reset();
}

void GlitchShifterFX::reset()
{
    for (auto& c : ch)
    {
        std::fill (c.p.begin(), c.p.end(), 0);
        c.offset.fill (0); c.pastzero.fill (0); c.previous.fill (0); c.third.fill (0); c.fourth.fill (0);
        c.crosses = c.realzeroes = c.sincezerocross = 0;
        c.temp = c.lasttemp = c.thirdtemp = c.fourthtemp = 0;
        c.airPrev = c.airEven = c.airOdd = c.position = 0.0;
        c.splicing = false;
    }
    gcount = 0; lastwidth = 16386; flip = false; sMix = -1.f;
}

void GlitchShifterFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    if (ch[0].p.empty()) return;
    const double semis = (double) v.get (GlsP::Note) + (double) v.get (GlsP::Fine) * 0.01;
    const double speed = std::pow (2.0, semis / 12.0) - 1.0;
    const double tight = v.get (GlsP::Tight);
    const double scale = (double) widthMax / 65536.0;
    const int width = juce::jlimit (6, widthMax, (int) ((65536.0 - ((1.0 - std::pow (1.0 - tight, 2.0)) * 65530.0)) * scale));
    const double bias = std::pow (tight, 3.0);
    const double feedback = v.get (GlsP::Fb) / 1.5;
    const float mixT = v.get (GlsP::Mix), outT = dbToGain (v.get (GlsP::Out));
    if (sMix < 0.f) { sMix = mixT; sOut = outT; }
    const float a = 1.f - std::exp (-1.f / (0.02f * (float) sr));
    constexpr double kScale = 8388352.0;

    auto wrapIdx = [width] (int c) { while (c < 0) c += width; while (c > width) c -= width; return c; };

    for (int i = 0; i < n; ++i)
    {
        sMix += (mixT - sMix) * a; sOut += (outT - sOut) * a;
        const float dry[2] = { L[i], R[i] };
        double in[2] = { dry[0], dry[1] };
        // air: puts back the highs the interpolation takes away
        for (int c = 0; c < 2; ++c)
        {
            auto& q = ch[(size_t) c];
            double airFactor = q.airPrev - in[c];
            if (flip) { q.airEven += airFactor; q.airOdd -= airFactor; airFactor = q.airEven; }
            else { q.airOdd += airFactor; q.airEven -= airFactor; airFactor = q.airOdd; }
            q.airOdd = (q.airOdd - ((q.airOdd - q.airEven) / 256.0)) / 1.0001;
            q.airEven = (q.airEven - ((q.airEven - q.airOdd) / 256.0)) / 1.0001;
            q.airPrev = in[c];
            in[c] += airFactor;
        }
        flip = ! flip;
        if (lastwidth != width) { for (auto& q : ch) { q.crosses = 0; q.realzeroes = 0; } lastwidth = width; }
        gcount++;
        if (gcount < 0 || gcount > width) gcount = 0;
        const int count = wrapIdx (gcount), countone = wrapIdx (gcount - 1), counttwo = wrapIdx (gcount - 2);
        for (int c = 0; c < 2; ++c)
        {
            auto& q = ch[(size_t) c];
            const double w = in[c] * kScale + (double) q.lasttemp * feedback;
            const int32_t s32 = (int32_t) juce::jlimit (-2.0e9, 2.0e9, w);
            q.p[(size_t) (count + width)] = q.p[(size_t) count] = s32;
            if ((q.p[(size_t) countone] > 0 && q.p[(size_t) count] < 0) || (q.p[(size_t) countone] < 0 && q.p[(size_t) count] > 0))
            {
                q.crosses++; q.realzeroes++;
                if (q.crosses > 256) q.crosses = 0;
                if (q.realzeroes > 256) q.realzeroes = 256;
                q.offset[(size_t) q.crosses] = count;
                q.pastzero[(size_t) q.crosses] = q.p[(size_t) count];
                q.previous[(size_t) q.crosses] = q.p[(size_t) countone];
                q.third[(size_t) q.crosses] = q.p[(size_t) counttwo];
            }
        }
        for (int c = 0; c < 2; ++c)
        {
            auto& q = ch[(size_t) c];
            q.position -= speed;
            const bool past = q.position > width, before = q.position < 0;
            if (past || before)
            {
                if (q.realzeroes > 0)
                {
                    // the splice: the crossing that best matches where the tap is now
                    q.position = 0;
                    double diff = 99999999.0;
                    int best = 0;
                    for (int scan = q.realzeroes - 1; scan >= 0; --scan)
                    {
                        int scanone = scan + q.crosses;
                        if (scanone > 256) scanone -= 256;
                        // in double: the 24-bit samples with feedback can sum past what an int holds
                        double howdiff = ((double) q.temp - q.pastzero[(size_t) scanone]) + ((double) q.lasttemp - q.previous[(size_t) scanone])
                                       + ((double) q.thirdtemp - q.third[(size_t) scanone]) + ((double) q.fourthtemp - q.fourth[(size_t) scanone]);
                        howdiff -= (double) scan * bias;
                        if (howdiff < diff) { diff = howdiff; best = scanone; }
                    }
                    q.position = q.offset[(size_t) best] - q.sincezerocross;
                }
                else q.position += past ? -width : width;     // no crossing to splice at: a hard splice
                q.crosses = 0; q.realzeroes = 0; q.splicing = true;
            }
            const double fl = std::floor (q.position), fr = q.position - fl;
            const int c0 = wrapIdx (gcount - (int) fl);
            const int64_t p0 = q.p[(size_t) c0], p1 = q.p[(size_t) (c0 + 1)], p2 = q.p[(size_t) (c0 + 2)];
            int64_t t = 0;
            t += (int64_t) ((double) p0 * (1.0 - fr));
            t += p1;
            t += (int64_t) ((double) p2 * fr);
            t -= ((p0 - p1) - (p1 - p2)) / 50;
            t /= 2;
            if (std::abs (t) > (int64_t) kScale) t = juce::jlimit<int64_t> (-(int64_t) kScale, (int64_t) kScale, 2 * (int64_t) q.lasttemp - q.thirdtemp);
            q.temp = (int32_t) juce::jlimit<int64_t> (-2000000000, 2000000000, t);
            q.sincezerocross++;
            if (q.sincezerocross < 0 || q.sincezerocross > width) q.sincezerocross = 0;
            if (q.splicing) { q.temp = (int32_t) (((int64_t) q.temp + (q.lasttemp + ((int64_t) q.lasttemp - q.thirdtemp))) / 2); q.splicing = false; }
            if ((q.lasttemp > 0 && q.temp < 0) || (q.lasttemp < 0 && q.temp > 0)) q.sincezerocross = 0;
            q.fourthtemp = q.thirdtemp; q.thirdtemp = q.lasttemp; q.lasttemp = q.temp;
        }
        const float wl = (float) ((double) ch[0].temp / kScale), wr = (float) ((double) ch[1].temp / kScale);
        L[i] = juce::jlimit (-4.f, 4.f, dry[0] * (1.f - sMix) + wl * sMix) * sOut;
        R[i] = juce::jlimit (-4.f, 4.f, dry[1] * (1.f - sMix) + wr * sMix) * sOut;
    }
}

// ---------------------------------------------------------------- distance
void DistanceFX::prepare (double s, int) { sr = s; reset(); }

void DistanceFX::reset()
{
    for (auto& side : st)
        for (auto& q : side) q = Stage();
    sMix = -1.f;
}

void DistanceFX::process (float* L, float* R, int n, const FXParams& v, const FXInfo&) noexcept
{
    const double overallscale = sr / 44100.0;
    const double A = v.get (DstP::Distance) / 10.0;
    const double B = (v.get (DstP::Top) - 70.0) / 70.0;
    double softslew = (A * 100.0) + 0.5;
    softslew *= overallscale;
    const double outslew = softslew * (1.0 - (A * 0.333));
    const double refdB = (B * 70.0) + 70.0;
    const double topdB = 0.000000075 * std::pow (10.0, refdB / 20.0) * overallscale;
    const float mixT = v.get (DstP::Mix), outT = dbToGain (v.get (DstP::Out));
    if (sMix < 0.f) { sMix = mixT; sOut = outT; }
    const float a = 1.f - std::exp (-1.f / (0.02f * (float) sr));
    float* io[2] = { L, R };
    for (int i = 0; i < n; ++i)
    {
        sMix += (mixT - sMix) * a; sOut += (outT - sOut) * a;
        for (int c = 0; c < 2; ++c)
        {
            const double dry = io[c][i];
            double x = dry;
            for (int k = 0; k < 3; ++k)
            {
                auto& q = st[(size_t) c][(size_t) k];
                x *= softslew;
                q.lastclamp = q.clampv; q.clampv = x - q.last;
                double postfilter = q.change = std::abs (q.clampv - q.lastclamp);
                postfilter += softslew / 2.0;
                if (k > 0) q.last = x;                      // as in Distance3: the first stage never updates its 'last'
                x /= (k < 2 ? outslew : softslew);          // the last stage doesn't boost
                x += q.prevresult * postfilter;
                x /= postfilter + 1.0;
                q.prevresult = x;
                // the air: a clip at the top, and a delay that follows the level (Discontinuity)
                x *= topdB;
                x = juce::jlimit (-0.222, 0.222, x);
                q.buf[(size_t) q.x] = x;
                q.pos *= 0.5;
                q.pos += std::abs ((x * ((x * 0.25) - 0.5)) * 0.5);
                if (! (q.pos < 1.0)) q.pos = 0.0;                 // (a NaN coming in)
                int dly = (int) std::floor (q.pos * kBuf);
                const double di = (q.pos * kBuf) - dly;
                auto at = [&q] (int j) { j = q.x - j; if (j < 0) j += kBuf; return q.buf[(size_t) juce::jlimit (0, kBuf + 4, j)]; };
                x = at (dly) * (1.0 - di);
                dly++;
                x += at (dly) * di;
                q.x++; if (q.x < 0 || q.x >= kBuf) q.x = 0;
                x /= topdB;
            }
            if (! std::isfinite (x)) { x = 0.0; for (auto& q : st[(size_t) c]) q = Stage(); }
            io[c][i] = (float) ((dry * (1.0 - sMix) + x * sMix) * sOut);
        }
    }
}
} // namespace chimera
