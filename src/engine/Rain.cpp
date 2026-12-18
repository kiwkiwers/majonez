#include "Rain.h"
#include "../fx/FXTypes.h"

namespace mz
{
using chimera::FXParams;
using chimera::FXInfo;
namespace RainP = chimera::RainP;

// ---------------------------------------------------------------- the recordings
void RainHub::prepare (double sampleRate)
{
    capLen = (int) (sampleRate * kCapSeconds);
    for (auto& c : caps) { c.a.assign ((size_t) capLen, 0.f); c.len = 0; c.recording = false; c.used = false; }
}

int RainHub::begin (int note, float vel) noexcept
{
    if (! inUse) return -1;
    int best = -1;
    for (int i = 0; i < kCaps; ++i)
    {
        const auto& c = caps[(size_t) i];
        if (c.recording) continue;
        if (! c.used) { best = i; break; }
        if (best < 0 || c.order < caps[(size_t) best].order) best = i;
    }
    if (best < 0) return -1;
    auto& c = caps[(size_t) best];
    c.len = 0; c.note = note; c.vel = vel; c.peak = 0.f; c.order = ++order; c.recording = true; c.used = true;
    return best;
}

bool RainHub::write (int i, const float* x, int n) noexcept
{
    if (i < 0 || i >= kCaps) return false;
    auto& c = caps[(size_t) i];
    if (! c.recording) return false;
    const int m = std::min (n, capLen - c.len);
    for (int k = 0; k < m; ++k) { c.a[(size_t) (c.len + k)] = x[k]; c.peak = std::max (c.peak, std::abs (x[k])); }
    c.len += m;
    if (c.len >= capLen) c.recording = false;
    return c.recording;
}

void RainHub::end (int i) noexcept
{
    if (i >= 0 && i < kCaps) caps[(size_t) i].recording = false;
}

// ---------------------------------------------------------------- the effect
namespace
{
struct Weather { float rate, size, fall, lvl, len; int kind; };
const Weather kW[3] = {
    { 9.f, 0.50f, 0.80f, -6.f, 1.00f, 0 },      // rain
    { 6.f, 0.70f, 0.50f, -4.f, 0.50f, 1 },      // hail
    { 24.f, 0.12f, 2.60f, -15.f, 1.60f, 2 } };  // mist
inline float mixWet (float m) { return 1.5f * std::pow (std::max (0.f, m), 2.5f); }
inline float mixDry (float m) { return m <= 0.5f ? 1.f : std::cos ((std::min (1.f, m) - 0.5f) * kPi); }
inline double hash01 (int a, int b, int c) noexcept
{
    return (double) hash32 ((uint32_t) a * 73856093u ^ hash32 ((uint32_t) b * 19349663u ^ hash32 ((uint32_t) c * 83492791u + 7u))) / 4294967296.0;
}
inline float valueNoise (int seed, double x) noexcept
{
    const double f = std::floor (x);
    const float t = (float) (x - f);
    const auto h = [seed] (long long i) { return (float) (hash32 ((uint32_t) (i * 2654435761ll) ^ (uint32_t) seed * 40503u) >> 8) * (2.f / 16777216.f) - 1.f; };
    const float a = h ((long long) f), b = h ((long long) f + 1);
    const float s = t * t * (3.f - 2.f * t);
    return a + (b - a) * s;
}
const double kGrid[] = { 0.0, 1.0, 0.5, 1.0 / 3.0, 0.25, 0.125 };
}

void RainFX::prepare (double s, int maxBlock)
{
    sr = s;
    wetL.assign ((size_t) std::max (maxBlock, 64), 0.f);
    wetR.assign ((size_t) std::max (maxBlock, 64), 0.f);
    reset();
}

void RainFX::reset()
{
    for (auto& k : keys) k = Key {};
    held.fill (false); sustained.fill (false); heldVel.fill (0.f); holdNotes.fill (false);
    for (auto& l : lands) l.on = false;
    nLands = 0;
    for (auto& d : drops) d.on = false;
    detValid = false;
    mixS = -1.f;
}

double RainFX::sleepAfter (const FXParams&) const noexcept { return 1.0e30; }   // drops come from the recordings, not from what comes in

void RainFX::noteEvent (const RainHub::Ev& e, const FXParams& v) noexcept
{
    const int n = juce::jlimit (0, 127, e.note);
    if (e.on)
    {
        if (v.on (RainP::Hold))
        {
            // hold: a new note after you let go of everything starts a new set
            bool any = false;
            for (int i = 0; i < 128; ++i) any = any || held[(size_t) i];
            if (! any) holdNotes.fill (false);
            holdNotes[(size_t) n] = true;
        }
        held[(size_t) n] = true; heldVel[(size_t) n] = e.vel;
        velEnv = velEnv * 0.6f + e.vel * 0.4f;
    }
    else held[(size_t) n] = false;
}

void RainFX::openKeys (const FXParams& v) noexcept
{
    const bool hold = v.on (RainP::Hold);
    if (hold && ! holdWas) for (int i = 0; i < 128; ++i) holdNotes[(size_t) i] = held[(size_t) i];
    holdWas = hold;
    for (int k = 0; k < 12; ++k)
    {
        auto& K = keys[(size_t) k];
        const bool was = K.open;
        K.nNotes = 0;
        float vmax = 0.f;
        for (int n = k; n < 128; n += 12)
        {
            const bool on = held[(size_t) n] || (hold && holdNotes[(size_t) n]);
            if (on && K.nNotes < 8) { K.notes[(size_t) K.nNotes++] = n; vmax = std::max (vmax, heldVel[(size_t) n]); }
        }
        K.open = K.nNotes > 0;
        if (K.open) { K.vel = vmax > 0.f ? vmax : K.vel; K.last = K.notes; K.nLast = K.nNotes; K.dripUntil = 0.0; }
        if (was && ! K.open) K.relAt = clock;
    }
}

float RainFX::keyRate (int k, double sec, const FXParams& v) const noexcept
{
    const auto& K = keys[(size_t) k];
    if (K.ease <= 0.f) return 0.f;
    const auto& w = kW[juce::jlimit (0, 2, v.choice (RainP::Weather))];
    const float f = std::pow (clampf (intensityEff, 0.f, 1.4f), 1.4f) * 2.f;
    constexpr float sigma = 0.55f;
    const float cl = std::exp (sigma * valueNoise (k + 101, sec / 0.7) - sigma * sigma / 6.f);
    int nOpen = 0;
    for (auto& q : keys) nOpen += q.ease > 0.f ? 1 : 0;
    const float velF = 0.4f + 1.2f * K.vel;
    return w.rate * f * K.ease * velF * cl / std::sqrt ((float) std::max (1, nOpen));
}

void RainFX::spawn (int k, long long landAt, uint32_t seed, bool drip, const FXParams& v, const FXInfo& info) noexcept
{
    if (nLands >= kLandings) return;
    auto& K = keys[(size_t) k];
    const int nn = drip ? K.nLast : K.nNotes;
    if (nn <= 0) return;
    const int wi = juce::jlimit (0, 2, v.choice (RainP::Weather));
    const auto& w = kW[wi];
    Rng r (seed | 1u);
    const float va = v.get (RainP::Variation);
    const int base = drip ? K.last[(size_t) (r.next() % (uint32_t) nn)] : K.notes[(size_t) (r.next() % (uint32_t) nn)];
    const int om = chimera::rainOctMask (v.choice (RainP::Octaves));
    float oct = 0.f;
    if (! (drip && (om & 0b00100)))
    {
        static const float wt[] = { 0.5f, 1.f, 2.f, 1.f, 0.5f };
        float tot = 0.f;
        for (int b = 0; b < 5; ++b) if ((om >> b) & 1) tot += wt[b];
        if (tot > 0.f)
        {
            float u = r.uni() * tot;
            for (int b = 0; b < 5; ++b)
                if ((om >> b) & 1) { if (u < wt[b]) { oct = (float) (b - 2); break; } u -= wt[b]; oct = (float) (b - 2); }
        }
    }
    float midi = (float) base + oct * 12.f;
    while (midi > 120.f) midi -= 12.f;
    while (midi < 12.f) midi += 12.f;
    const float size = clampf (w.size * (0.35f + 1.3f * v.get (RainP::Size)) * (drip ? 1.2f : 1.f), 0.05f, 1.3f);
    const float len = std::max (0.015f, v.get (RainP::Length) * w.len * (0.55f + 0.9f * size) * (1.f + r.bi() * 0.85f * va) * (drip ? 0.8f : 1.f));
    const float lvl = w.lvl + (size - 0.5f) * 8.f + r.bi() * 10.f * va + (drip ? -7.f : 0.f) + 20.f * std::log10 (std::max (0.1f, densComp));
    const float tone = clampf (0.9f - size * 0.45f + r.bi() * 0.4f * va + (w.kind == 1 ? 0.2f : 0.f), 0.f, 1.f);
    const float pan = clampf (((float) k / 11.f * 2.f - 1.f) * 0.35f + r.bi() * 0.55f * va, -1.f, 1.f);
    const float off = 0.008f + r.uni() * 0.03f + r.uni() * 0.06f * va;
    const float fall = (drip ? 1.05f : w.fall) * (1.f + r.bi() * 0.12f) * (1.1f - 0.25f * size);
    const int gi = v.choice (RainP::Grid);
    const double spb = sr * 60.0 / std::max (20.0, (double) info.bpm);
    if (landAt < 0)
    {
        long long at = clock + (long long) ((fall + r.bi() * (gi > 0 ? 0.015f : 0.07f) * va) * (float) sr);
        if (gi > 0)
        {
            const double beatsNow = info.playing ? info.ppq : clockSec * info.bpm / 60.0;
            const double b = beatsNow + (double) (at - clock) / spb;
            const double q = std::ceil (b / kGrid[gi] - 1e-9) * kGrid[gi];
            at = clock + (long long) ((q - beatsNow) * spb);
        }
        landAt = std::max (clock + 1, at);
    }
    auto& L = lands[(size_t) nLands++];
    L.on = true; L.at = landAt; L.midi = midi; L.size = size; L.pan = pan; L.tone = tone; L.lvl = lvl; L.len = len;
    L.att = wi == 2 ? 0.02f : 0.0008f; L.rel = 0.008f + 0.3f * len; L.off = off; L.kind = drip ? 3 : w.kind; L.seed = r.next();
    // the sky
    int s1, n1, s2, n2;
    hub->uiFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0)
    {
        auto& e = hub->uiDrops[(size_t) s1];
        e.note = (int) midi; e.fall = (float) ((double) (landAt - clock) / sr); e.size = size; e.x = r.uni(); e.kind = L.kind;
        e.landAt = clockSec + (double) (landAt - clock) / sr;
        hub->uiFifo.finishedWrite (1);
    }
}

void RainFX::land (const Landing& L) noexcept
{
    // the recording: the same note if there is one, else the nearest of the newest few
    int best = -1; float bestScore = 1e9f;
    const int minLen = (int) (0.03 * sr);
    long long newest = 0;
    for (int i = 0; i < RainHub::kCaps; ++i) newest = std::max (newest, hub->cap (i).order);
    Rng r (L.seed);
    for (int i = 0; i < RainHub::kCaps; ++i)
    {
        const auto& c = hub->cap (i);
        if (! c.used || c.len < minLen || c.peak < 1e-4f) continue;
        const float age = (float) (newest - c.order);
        if (age > 12.f) continue;
        const float d = std::abs ((float) c.note - L.midi);
        const float score = (d < 0.5f ? 0.f : 6.f + std::fmod (d, 12.f) * 0.3f) + age * 0.6f + r.uni() * 2.f;
        if (score < bestScore) { bestScore = score; best = i; }
    }
    if (best < 0) return;
    const auto& c = hub->cap (best);
    // a voice: a free one, else the quietest
    DropVoice* dv = nullptr;
    for (auto& d : drops) if (! d.on) { dv = &d; break; }
    if (dv == nullptr)
    {
        long long most = -1;
        for (auto& d : drops) if (d.t > most) { most = d.t; dv = &d; }
    }
    if (dv == nullptr) return;
    const double rate = std::exp2 ((L.midi - (float) c.note) / 12.0);
    const double start = std::min ((double) L.off * sr, (double) c.len * 0.5);
    const double avail = ((double) c.len - start) / rate;
    dv->on = true; dv->cap = best; dv->pos = start; dv->rate = rate; dv->t = 0;
    dv->total = (long long) std::max (8.0, std::min ((double) L.len * sr, avail - 2.0));
    dv->att = std::max (1, (int) (L.att * sr)); dv->rel = std::max (1, std::min ((int) (L.rel * sr), (int) dv->total / 2));
    dv->gain = dbGain (L.lvl) * 0.45f / std::max (0.05f, c.peak);
    const float th = (L.pan + 1.f) * kPi * 0.25f;
    dv->gl = std::cos (th) * 1.4142f; dv->gr = std::sin (th) * 1.4142f;
    const float hz = std::min (0.45f * (float) sr, 350.f * std::exp2 (L.tone * 5.8f));
    dv->lpA = std::exp (-kTwoPi * hz / (float) sr); dv->lpZ = 0.f; dv->hpZ = 0.f;
}

void RainFX::control (const FXParams& v, const FXInfo& info, int m) noexcept
{
    const float dt = (float) m / (float) sr;
    const bool same = v.choice (RainP::Same) > 0 && info.playing;
    clockSec = info.playing ? info.ppq * 60.0 / std::max (1.0, (double) info.bpm) : clockSec + dt;
    velEnv += (0.6f - velEnv) * (1.f - std::exp (-dt / 6.f));
    float in = v.get (RainP::Intensity);
    in = in + hub->wheel * (1.f - in);
    if (v.on (RainP::Follow)) in *= 0.55f + 0.75f * velEnv;
    intensityEff = in;
    hub->uiIntensity.store (in, std::memory_order_relaxed);
    const float gutter = v.get (RainP::Gutter);
    for (int k = 0; k < 12; ++k)
    {
        auto& K = keys[(size_t) k];
        if (K.open) K.ease += (1.f - K.ease) * (1.f - std::exp (-dt / 0.05f));
        else if (K.ease > 0.f)
        {
            K.ease = std::exp (-(float) (clock - K.relAt) / (float) sr / 0.5f);
            if (K.ease < 0.03f)
            {
                K.ease = 0.f;
                if (gutter > 0.3f && K.nLast > 0) { K.dripUntil = clockSec + gutter; K.nextDrip = clockSec + 0.3; K.gap = 0.35; }
            }
        }
        if (! K.open && K.ease <= 0.f && K.dripUntil > clockSec && clockSec >= K.nextDrip)
        {
            spawn (k, -1, rng.next(), true, v, info);
            K.gap *= 1.45; K.nextDrip = clockSec + K.gap * (0.8 + 0.4 * rng.uni());
        }
    }
    // more drops at once: each a little quieter
    float overlap = 0.f;
    const float avgDur = v.get (RainP::Length) * 1.3f;
    for (int k = 0; k < 12; ++k) overlap += keyRate (k, clockSec, v) * avgDur;
    const float dcT = 1.f / std::sqrt (std::max (1.f, overlap / 2.5f));
    densComp += (std::max (0.3f, dcT) - densComp) * (1.f - std::exp (-dt / 0.4f));
    if (same)
    {
        // the same rain every bar (or 2, 4): candidate drops at hashed places in the loop, kept or not by the rate
        const double barBeats = 4.0;
        const int loop = v.choice (RainP::Same) == 1 ? 1 : (v.choice (RainP::Same) == 2 ? 2 : 4);
        const double target = info.ppq + (double) info.bpm / 60.0;   // a second ahead
        if (! detValid || detCursor > target + 0.5 || detCursor < info.ppq - 1.0) { detCursor = target; detValid = true; }
        const double barSec = barBeats * 60.0 / std::max (1.0, (double) info.bpm);
        const double spb = sr * 60.0 / std::max (20.0, (double) info.bpm);
        constexpr int N = 96;
        for (long long bar = (long long) std::floor (detCursor / barBeats); bar <= (long long) std::floor (target / barBeats); ++bar)
        {
            const int sb = (int) (((bar % loop) + loop) % loop);
            for (int k = 0; k < 12; ++k)
            {
                if (keys[(size_t) k].ease <= 0.f) continue;
                for (int i = 0; i < N; ++i)
                {
                    const double ph = hash01 (sb * 31 + 7, k, i);
                    double tc = ((double) bar + ph) * barBeats;
                    if (tc <= detCursor || tc > target) continue;
                    const float p = keyRate (k, ((double) sb + ph) * barSec, v) * (float) barSec / (float) N;
                    if (hash01 (sb, k, i + 5000) >= p) continue;
                    const int gi = v.choice (RainP::Grid);
                    if (gi > 0) tc = std::ceil (tc / kGrid[gi] - 1e-9) * kGrid[gi];
                    spawn (k, clock + (long long) ((tc - info.ppq) * spb), hash32 ((uint32_t) (sb * 977 + k * 131 + i)), false, v, info);
                }
            }
        }
        detCursor = target;
    }
    else
    {
        detValid = false;
        for (int k = 0; k < 12; ++k)
        {
            float x = keyRate (k, clockSec, v) * dt;
            while (x > 0.f) { if (rng.uni() < std::min (1.f, x)) spawn (k, -1, rng.next(), false, v, info); x -= 1.f; }
        }
    }
    // the sky: which notes rain
    for (int n = 0; n < 128; ++n) hub->uiHeld[(size_t) n].store (keys[(size_t) (n % 12)].ease * (held[(size_t) n] || holdNotes[(size_t) n] ? 1.f : 0.f), std::memory_order_relaxed);
    hub->uiClock.store (clockSec, std::memory_order_relaxed);
}

void RainFX::process (float* Lb, float* Rb, int n, const FXParams& v, const FXInfo& info) noexcept
{
    if (hub == nullptr || (int) wetL.size() < n) return;
    // the notes that came and went
    if (hub->blockId != seenBlock) { seenBlock = hub->blockId; evIdx = 0; }
    if (std::llabs (hub->now - clock) > (long long) (sr * 0.5)) { held.fill (false); clock = hub->now; }   // it was switched off a while
    clock = hub->now;
    if (hub->clearRequest.exchange (false))
    {
        for (auto& d : drops) d.on = false;
        nLands = 0;
        holdNotes.fill (false);
        for (auto& k : keys) { k.dripUntil = 0.0; k.nLast = 0; }
    }
    while (evIdx < hub->nEv && hub->ev[(size_t) evIdx].t < clock + n) noteEvent (hub->ev[(size_t) evIdx++], v);
    openKeys (v);
    control (v, info, n);
    // drops that land now
    std::fill (wetL.begin(), wetL.begin() + n, 0.f);
    std::fill (wetR.begin(), wetR.begin() + n, 0.f);
    for (int i = 0; i < nLands; )
    {
        if (lands[(size_t) i].at < clock + n) { land (lands[(size_t) i]); lands[(size_t) i] = lands[(size_t) --nLands]; }
        else ++i;
    }
    for (auto& d : drops)
    {
        if (! d.on) continue;
        const auto& c = hub->cap (d.cap);
        const float* a = c.a.data();
        const int len = c.len;
        for (int s = 0; s < n; ++s)
        {
            if (d.t >= d.total) { d.on = false; break; }
            const int i0 = (int) d.pos;
            if (i0 + 1 >= len) { d.on = false; break; }
            const float f = (float) (d.pos - (double) i0);
            float x = a[i0] + (a[i0 + 1] - a[i0]) * f;
            float e = 1.f;
            if (d.t < d.att) e = (float) d.t / (float) d.att;
            const long long left = d.total - d.t;
            if (left < d.rel) e = std::min (e, (float) left / (float) d.rel);
            d.lpZ = x + d.lpA * (d.lpZ - x);
            x = d.lpZ;
            d.hpZ += (x - d.hpZ) * 0.004f;
            x = (x - d.hpZ) * e * d.gain;
            wetL[(size_t) s] += x * d.gl;
            wetR[(size_t) s] += x * d.gr;
            d.pos += d.rate; ++d.t;
        }
    }
    // the mix: up to the middle your playing stays full
    const float mT = v.get (RainP::Mix);
    if (mixS < 0.f) mixS = mT;
    const float m0 = mixS, step = (mT - m0) / (float) n;
    for (int s = 0; s < n; ++s)
    {
        const float m = m0 + step * (float) (s + 1);
        const float dg = mixDry (m), wg = mixWet (m);
        Lb[s] = Lb[s] * dg + wetL[(size_t) s] * wg;
        Rb[s] = Rb[s] * dg + wetR[(size_t) s] * wg;
    }
    mixS = mT;
    clock += n;
}
} // namespace mz
