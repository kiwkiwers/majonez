#include "Rack.h"
#include "Rain.h"
#include "Sala.h"
#include "../fx/FXTypes.h"

namespace mz
{
using chimera::FXUnit;

std::unique_ptr<FXUnit> Rack::make (int type, RainHub* h, SalaHub* sh)
{
    if (type == chimera::FXSala)
    {
        auto u = std::make_unique<SalaFX> (sh);
        u->type = type;
        return u;
    }
    if (type == chimera::FXRain)
    {
        auto u = std::make_unique<RainFX> (h);
        u->type = type;
        return u;
    }
    return chimera::makeFX (type);
}

Rack::~Rack()
{
    int s1, n1, s2, n2;
    cmdFifo.prepareToRead (cmdFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) if (cmds[(size_t) (s1 + i)].kind == 0) delete cmds[(size_t) (s1 + i)].unit;
    for (int i = 0; i < n2; ++i) if (cmds[(size_t) (s2 + i)].kind == 0) delete cmds[(size_t) (s2 + i)].unit;
    cmdFifo.finishedRead (n1 + n2);
    for (auto* u : active) delete u;
    for (int i = 0; i < overflowCount; ++i) delete overflow[(size_t) i];
    collectGarbage();
}

bool Rack::push (const Cmd& c) noexcept
{
    int s1, n1, s2, n2;
    cmdFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 == 0) return false;
    cmds[(size_t) s1] = c;
    cmdFifo.finishedWrite (1);
    return true;
}

void Rack::sync (const int* types, double sr, int maxBlock)
{
    const juce::ScopedLock sl (syncLock);
    for (int s = 0; s < kNumSlots; ++s)
    {
        const int type = juce::jlimit (0, chimera::NumFXTypes - 1, types[s]);
        if (type == shadowType[(size_t) s]) continue;
        auto u = make (type, hub, salaHub);
        if (u) u->prepareFor (sr, juce::jmin (2048, juce::jmax (64, maxBlock)));
        Cmd c; c.kind = 0; c.slot = s; c.unit = u.get(); c.type = type;
        if (! push (c)) break;
        shadow[(size_t) s] = u.release();
        shadowType[(size_t) s] = type;
    }
    collectGarbage();
}

void Rack::rebuild (const int* types, double sr, int maxBlock)
{
    const juce::ScopedLock sl (syncLock);
    int s1, n1, s2, n2;
    cmdFifo.prepareToRead (cmdFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) if (cmds[(size_t) (s1 + i)].kind == 0) delete cmds[(size_t) (s1 + i)].unit;
    for (int i = 0; i < n2; ++i) if (cmds[(size_t) (s2 + i)].kind == 0) delete cmds[(size_t) (s2 + i)].unit;
    cmdFifo.finishedRead (n1 + n2);
    for (int i = 0; i < overflowCount; ++i) delete overflow[(size_t) i];
    overflowCount = 0;
    collectGarbage();
    for (int s = 0; s < kNumSlots; ++s)
    {
        delete active[(size_t) s];
        const int type = juce::jlimit (0, chimera::NumFXTypes - 1, types[s]);
        auto u = make (type, hub, salaHub);
        if (u) u->prepareFor (sr, juce::jmin (2048, juce::jmax (64, maxBlock)));
        active[(size_t) s] = u.release();
        activeType[(size_t) s] = type;
        shadow[(size_t) s] = active[(size_t) s];
        shadowType[(size_t) s] = type;
        wet[(size_t) s] = 0.f; trailing[(size_t) s] = false; quietFor[(size_t) s] = 0.0;
    }
    dryL.assign (2048, 0.f); dryR.assign (2048, 0.f);
    tapL.assign (2048, 0.f); tapR.assign (2048, 0.f);
}

void Rack::permute (const std::array<int, kNumSlots>& from)
{
    const juce::ScopedLock sl (syncLock);
    Cmd c; c.kind = 1;
    for (int s = 0; s < kNumSlots; ++s)
    {
        const int f = from[(size_t) s];
        c.perm[(size_t) s] = (int8_t) (f >= 0 && f < kNumSlots ? f : s);
    }
    if (! push (c)) return;
    auto sh = shadow; auto st = shadowType;
    for (int s = 0; s < kNumSlots; ++s) { shadow[(size_t) s] = sh[(size_t) c.perm[(size_t) s]]; shadowType[(size_t) s] = st[(size_t) c.perm[(size_t) s]]; }
}

void Rack::collectGarbage()
{
    int s1, n1, s2, n2;
    retFifo.prepareToRead (retFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) delete ret[(size_t) (s1 + i)];
    for (int i = 0; i < n2; ++i) delete ret[(size_t) (s2 + i)];
    retFifo.finishedRead (n1 + n2);
}

void Rack::retire (FXUnit* u) noexcept
{
    if (u == nullptr) return;
    int s1, n1, s2, n2;
    retFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0) { ret[(size_t) s1] = u; retFifo.finishedWrite (1); }
    else if (overflowCount < (int) overflow.size()) overflow[(size_t) overflowCount++] = u;
}

void Rack::beginBlock() noexcept
{
    while (overflowCount > 0 && retFifo.getFreeSpace() > 0) retire (overflow[(size_t) --overflowCount]);
    while (cmdFifo.getNumReady() > 0)
    {
        int s1, n1, s2, n2;
        cmdFifo.prepareToRead (1, s1, n1, s2, n2);
        const Cmd c = cmds[(size_t) s1];
        cmdFifo.finishedRead (1);
        if (c.kind == 0)
        {
            retire (active[(size_t) c.slot]);
            active[(size_t) c.slot] = c.unit;
            activeType[(size_t) c.slot] = c.type;
            wet[(size_t) c.slot] = 0.f; trailing[(size_t) c.slot] = false; quietFor[(size_t) c.slot] = 0.0;
        }
        else
        {
            auto a = active; auto at = activeType; auto w = wet; auto tr = trailing; auto q = quietFor;
            for (int s = 0; s < kNumSlots; ++s)
            {
                const int f = c.perm[(size_t) s];
                active[(size_t) s] = a[(size_t) f]; activeType[(size_t) s] = at[(size_t) f]; wet[(size_t) s] = w[(size_t) f];
                trailing[(size_t) s] = tr[(size_t) f]; quietFor[(size_t) s] = q[(size_t) f];
            }
        }
    }
    sleeping.store (0, std::memory_order_relaxed);
}

void Rack::clearTails() noexcept
{
    beginBlock();
    for (auto* u : active) if (u != nullptr) u->reset();
}

static bool finiteAll (const float* a, const float* b, int n) noexcept
{
    float z = 0.f;
    for (int i = 0; i < n; ++i) z += a[i] * 0.f + b[i] * 0.f;   // stays 0 unless something is inf or NaN
    return z == 0.f;
}

void Rack::processChain (int chain, float* L, float* R, int n, const SlotIn* slots, const chimera::FXInfo& info) noexcept
{
    if ((int) dryL.size() < 2048 || (int) tapL.size() < 2048) return;
    const int first = chainFirstSlot (chain), count = chainSlots (chain);
    const int heard = tap.slot.load (std::memory_order_relaxed);
    for (int pos = 0; pos < n; pos += 2048)
    {
        const int c = juce::jmin (2048, n - pos);
        float* l = L + pos; float* r = R + pos;
        chimera::FXInfo ci = info;
        if (ci.gate != nullptr) ci.gate += pos;
        auto peakOf = [c] (const float* a, const float* b) { float m = 0.f; for (int i = 0; i < c; ++i) m = std::max (m, std::max (std::abs (a[i]), std::abs (b[i]))); return m; };
        bool noteStarts = false;
        if (ci.gate != nullptr) for (int i = 0; i < c && ! noteStarts; ++i) noteStarts = (ci.gate[i] & 2) != 0;
        int asleep = 0;
        for (int k = 0; k < count; ++k)
        {
            const int s = first + k;
            const auto& si = slots[s];
            FXUnit* u = active[(size_t) s];
            if (si.type == chimera::FXEmpty || u == nullptr || activeType[(size_t) s] != si.type) continue;
            chimera::ParamView view { si.norm };
            const chimera::FXParams fp { &view, 0, si.type, si.on };
            // asleep while nothing goes in and (long enough) nothing came out; a change of its settings wakes it
            constexpr float kQuiet = 1.0e-6f;
            float sig = si.on ? 1.f : 0.f;
            for (int q = 0; q < kSlotParams; ++q) sig += si.norm[q] * (float) (q + 2);
            if (sig != paramSig[(size_t) s]) { paramSig[(size_t) s] = sig; quietFor[(size_t) s] = 0.0; }
            const float inPk = noteStarts ? 1.f : peakOf (l, r);
            const float ws = wet[(size_t) s];
            const bool settled = ws == (si.on ? 1.f : 0.f);
            if (inPk < kQuiet && settled && quietFor[(size_t) s] >= u->sleepAfter (fp))
            {
                ++asleep;
                if (s == heard) tap.push (l, r, l, r, c, (float) ci.sr);
                continue;
            }
            const bool inFinite = finiteAll (l, r, c);
            bool tr = trailing[(size_t) s];
            if (s == heard) { std::copy (l, l + c, tapL.data()); std::copy (r, r + c, tapR.data()); }
            chimera::runSlot (u, wet[(size_t) s], tr, l, r, c, fp, ci, si.on, dryL.data(), dryR.data());
            if (s == heard) tap.push (tapL.data(), tapR.data(), l, r, c, (float) ci.sr);
            trailing[(size_t) s] = tr;
            const float outPk = peakOf (l, r);
            if (inFinite && ! finiteAll (l, r, c)) badType.store (si.type, std::memory_order_relaxed);
            quietFor[(size_t) s] = inPk < kQuiet && outPk < kQuiet ? quietFor[(size_t) s] + (double) c / ci.sr : 0.0;
        }
        sleeping.fetch_add (asleep, std::memory_order_relaxed);
    }
}
void FxTap::push (const float* il, const float* ir, const float* ol, const float* orr, int n, float rate) noexcept
{
    sr.store (rate, std::memory_order_relaxed);
    int w = write.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        inL[(size_t) w].store (il[i], std::memory_order_relaxed); inR[(size_t) w].store (ir[i], std::memory_order_relaxed);
        outL[(size_t) w].store (ol[i], std::memory_order_relaxed); outR[(size_t) w].store (orr[i], std::memory_order_relaxed);
        w = (w + 1) & (N - 1);
        accIn += 0.5 * ((double) il[i] * il[i] + (double) ir[i] * ir[i]);
        accOut += 0.5 * ((double) ol[i] * ol[i] + (double) orr[i] * orr[i]);
        if (++accN >= kEnvHop)
        {
            const int e = envWrite.load (std::memory_order_relaxed);
            envIn[(size_t) e].store ((float) std::sqrt (accIn / accN), std::memory_order_relaxed);
            envOut[(size_t) e].store ((float) std::sqrt (accOut / accN), std::memory_order_relaxed);
            envWrite.store ((e + 1) % kEnv, std::memory_order_release);
            accIn = accOut = 0.0; accN = 0;
        }
    }
    write.store (w, std::memory_order_release);
}
} // namespace mz
