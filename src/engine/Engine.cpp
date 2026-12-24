#include "Engine.h"
#include "Params.h"
#include "Wavetable.h"
#include "../fx/FXTypes.h"

namespace mz
{
Engine::Engine() : limiter (std::make_unique<chimera::LimiterFX>())
{
    rack.setRainHub (&rain);
    rack.setSalaHub (&sala);
    synth.setWorkers (&workers);
    // on a send, an effect is all wet: its own dry part would come back twice
    for (int t = 0; t < chimera::NumFXTypes && t < (int) forced.size(); ++t)
    {
        const auto& d = chimera::fxTypeParams (t);
        for (int k = 0; k < (int) d.size(); ++k)
        {
            const auto& id = d[(size_t) k].def.id;
            if (id == "mix" || id == "drywet") forced[(size_t) t].push_back ({ k, 1.f });
            else if (id == "dry" || id == "invol") forced[(size_t) t].push_back ({ k, 0.f });
        }
    }
    links.back().count = 0; links.back().prepare(); links.publish();
    links.fetch();
}

Engine::~Engine() = default;

void Engine::prepare (double sampleRate, int block)
{
    Wavetables::get();                        // built here, not on the audio thread at the first note
    sr = sampleRate;
    maxBlock = std::max (64, block);
    synth.prepare (sr, std::max (maxBlock, 4096));
    rain.prepare (sr);
    sala.prepare (std::max (maxBlock, 4096));
    limiter->prepare (sr);
    aL.assign ((size_t) 4096, 0.f); aR.assign ((size_t) 4096, 0.f);
    bL.assign ((size_t) 4096, 0.f); bR.assign ((size_t) 4096, 0.f);
    for (auto& b : placeBuf) b.assign ((size_t) 4096, 0.f);
    readParams();
    std::array<int, kNumSlots> types {};
    for (int s = 0; s < kNumSlots; ++s) types[(size_t) s] = (int) real[(size_t) pSlot (s, 0)];
    rack.rebuild (types.data(), sr, 512);
    masterS = sendAS = sendBS = retAS = retBS = -1.f;
    qualityNow = -1;
}

void Engine::syncSlots()
{
    std::array<int, kNumSlots> types {};
    for (int s = 0; s < kNumSlots; ++s)
        types[(size_t) s] = params[(size_t) pSlot (s, 0)] != nullptr ? (int) params[(size_t) pSlot (s, 0)]->load (std::memory_order_relaxed) : 0;
    rack.sync (types.data(), sr, 512);
}

void Engine::readParams() noexcept
{
    for (int p = 0; p < kNumParams; ++p)
    {
        const float v = params[(size_t) p] != nullptr ? params[(size_t) p]->load (std::memory_order_relaxed) : 0.f;
        real[(size_t) p] = std::isfinite (v) ? v : 0.f;
        norm[(size_t) p] = p < P::NumSynth ? synthParam (p).toNorm (real[(size_t) p]) : clamp01 (real[(size_t) p]);
    }
}

void Engine::process (float* L, float* R, int n, const juce::MidiBuffer& midi, const HostInfo& host) noexcept
{
    if (aL.empty() || n > (int) aL.size()) { std::fill (L, L + n, 0.f); std::fill (R, R + n, 0.f); return; }   // not prepared
    const auto t0 = juce::Time::getHighResolutionTicks();
    readParams();
    links.fetch();
    const LinkSet& ls = links.front();
    rack.beginBlock();

    // quality: how many times over the nodes run, and how many there may be
    const int q = offline.load() ? 2 : quality.load();
    if (q != qualityNow)
    {
        qualityNow = q;
        synth.setOversampling (q >= 2 ? 2 : 1);
        synth.setNodeCap (q == 0 ? 16 : kMaxNodes);
        uiQualityNow.store (q);
    }

    // rain: is there one anywhere?
    bool rainIn = false;
    for (int s = 0; s < kNumSlots; ++s) rainIn = rainIn || (int) real[(size_t) pSlot (s, 0)] == chimera::FXRain;
    rain.inUse = rainIn;
    rain.clearEvents();
    // sala: the first one that is on; the voices split near / far for it when it is in the main chain
    sala.split = sala.any = false;
    for (int s = 0; s < kNumSlots; ++s)
    {
        if ((int) real[(size_t) pSlot (s, 0)] != chimera::FXSala || real[(size_t) pSlot (s, 1)] < 0.5f) continue;
        const auto& d = chimera::fxTypeParams (chimera::FXSala);
        sala.any = true;
        sala.split = chainOfSlot (s) == 0;
        sala.depth = d[(size_t) SalaP::Depth].fromNorm (norm[(size_t) pSlotP (s, SalaP::Depth)]);
        sala.bloomTime = d[(size_t) SalaP::BloomTime].fromNorm (norm[(size_t) pSlotP (s, SalaP::BloomTime)]);
        if (sala.depth <= 0.001f) sala.split = false;
        break;
    }

    // the voices
    SynthIn si;
    si.norm = norm.data(); si.real = real.data(); si.links = &ls; si.rain = &rain; si.sala = &sala;
    si.bpm = host.bpm; si.ppq = host.ppq; si.playing = host.playing; si.clock = clock;
    si.userTable = userTable.load(); si.userTable2 = userTable2.load();
    si.sample = sample.load();
    si.intervals = intervals.load (std::memory_order_relaxed);
    {
        const juce::SpinLock::ScopedTryLockType l (rhythmLock);
        if (l.isLocked() && rhythmNew) { rhythmLocal = rhythmIn; rhythmNew = false; }
        if (l.isLocked() && pathNew) { pathLocal = pathIn; pathNew = false; }
    }
    si.rhythm = &rhythmLocal;
    si.obsPath = &pathLocal;
    si.customScale = customScale.load (std::memory_order_relaxed);
    // sends by place: the voices make what each send hears (while the send has an effect)
    bool sendUsed[2] = { false, false };
    for (int c = 1; c <= 2; ++c)
        for (int s = chainFirstSlot (c); s < chainFirstSlot (c) + kSendSlots; ++s) sendUsed[c - 1] = sendUsed[c - 1] || (int) real[(size_t) pSlot (s, 0)] != 0;
    const bool byPlace[2] = { real[P::PlaceA] > 0.5f && sendUsed[0], real[P::PlaceB] > 0.5f && sendUsed[1] };
    for (int q = 0; q < 4; ++q) si.place[(size_t) q] = byPlace[q / 2] ? placeBuf[(size_t) q].data() : nullptr;
    synth.render (L, R, n, midi, si);
    {
        float pk = 0.f, z = 0.f;
        for (int i = 0; i < n; ++i) { z += L[i] * 0.f + R[i] * 0.f; pk = std::max (pk, std::max (std::abs (L[i]), std::abs (R[i]))); }
        if (z != 0.f) synthBad.fetch_add (1, std::memory_order_relaxed);
        if (pk > synthPeak.load (std::memory_order_relaxed)) synthPeak.store (pk, std::memory_order_relaxed);
    }
    rain.wheel = synth.globalSources()[Src::Wheel];

    // the effects, in chunks (so global modulation of their settings moves smoothly)
    const float* gsrc = synth.globalSources();
    constexpr int kChunk = 128;
    for (int pos = 0; pos < n; pos += kChunk)
    {
        const int m = std::min (kChunk, n - pos);
        // global modulation: sends, returns, volume, effect settings
        float off[kNumParams];
        std::fill (off + P::SendA, off + P::NumSynth, 0.f);
        std::fill (off + kSlotBase, off + kNumParams, 0.f);
        for (int k = 0; k < ls.nGlobal; ++k)
        {
            const auto& lk = ls.links[(size_t) ls.globalLinks[(size_t) k]];
            if (lk.target >= P::SendA) off[lk.target] += lk.apply (gsrc[lk.slot()]);
        }
        std::array<Rack::SlotIn, kNumSlots> slots;
        for (int s = 0; s < kNumSlots; ++s)
        {
            auto& sn = slotNorm[(size_t) s];
            const int type = juce::jlimit (0, chimera::NumFXTypes - 1, (int) real[(size_t) pSlot (s, 0)]);
            for (int k = 0; k < kSlotParams; ++k) sn[(size_t) k] = clamp01 (norm[(size_t) pSlotP (s, k)] + off[pSlotP (s, k)]);
            if (chainOfSlot (s) != 0 && type < (int) forced.size())
                for (const auto& f : forced[(size_t) type]) sn[(size_t) f.first] = f.second;
            slots[(size_t) s] = { type, real[(size_t) pSlot (s, 1)] > 0.5f, sn.data() };
        }
        chimera::FXInfo info;
        info.sr = sr; info.bpm = (float) host.bpm; info.playing = host.playing;
        info.ppq = host.ppq + (double) pos / sr * host.bpm / 60.0;
        info.gate = synth.gate() + pos; info.noteHz = synth.newestHz();
        rain.now = clock + pos;
        sala.pos = pos;

        float* l = L + pos;
        float* r = R + pos;
        rack.processChain (0, l, r, m, slots.data(), info);
        // the sends: what comes out of the main chain, into each send chain, back beside it
        auto smooth = [] (float& s, float t) { if (s < 0.f) s = t; const float a = s; s = t; return a; };
        const float sA = synthParam (P::SendA).fromNorm (norm[P::SendA] + off[P::SendA]);
        const float sB = synthParam (P::SendB).fromNorm (norm[P::SendB] + off[P::SendB]);
        const float rA = synthParam (P::RetA).fromNorm (norm[P::RetA] + off[P::RetA]);
        const float rB = synthParam (P::RetB).fromNorm (norm[P::RetB] + off[P::RetB]);
        const float sA0 = smooth (sendAS, sA), sB0 = smooth (sendBS, sB), rA0 = smooth (retAS, rA), rB0 = smooth (retBS, rB);
        const float inv = 1.f / (float) m;
        bool aUsed = false, bUsed = false;
        for (int s = chainFirstSlot (1); s < chainFirstSlot (1) + kSendSlots; ++s) aUsed = aUsed || slots[(size_t) s].type != 0;
        for (int s = chainFirstSlot (2); s < chainFirstSlot (2) + kSendSlots; ++s) bUsed = bUsed || slots[(size_t) s].type != 0;
        if (aUsed)
        {
            const float* inL = byPlace[0] ? placeBuf[0].data() + pos : l;
            const float* inR = byPlace[0] ? placeBuf[1].data() + pos : r;
            for (int i = 0; i < m; ++i) { const float g = sA0 + (sA - sA0) * (float) (i + 1) * inv; aL[(size_t) i] = inL[i] * g; aR[(size_t) i] = inR[i] * g; }
            rack.processChain (1, aL.data(), aR.data(), m, slots.data(), info);
        }
        if (bUsed)
        {
            const float* inL = byPlace[1] ? placeBuf[2].data() + pos : l;
            const float* inR = byPlace[1] ? placeBuf[3].data() + pos : r;
            for (int i = 0; i < m; ++i) { const float g = sB0 + (sB - sB0) * (float) (i + 1) * inv; bL[(size_t) i] = inL[i] * g; bR[(size_t) i] = inR[i] * g; }
            rack.processChain (2, bL.data(), bR.data(), m, slots.data(), info);
        }
        for (int i = 0; i < m; ++i)
        {
            const float t = (float) (i + 1) * inv;
            if (aUsed) { const float g = rA0 + (rA - rA0) * t; l[i] += aL[(size_t) i] * g; r[i] += aR[(size_t) i] * g; }
            if (bUsed) { const float g = rB0 + (rB - rB0) * t; l[i] += bL[(size_t) i] * g; r[i] += bR[(size_t) i] * g; }
        }
        // volume
        const float mT = dbGain (synthParam (P::Master).fromNorm (norm[P::Master] + off[P::Master]) <= -47.9f ? -100.f
                                 : synthParam (P::Master).fromNorm (norm[P::Master] + off[P::Master]));
        const float m0 = smooth (masterS, mT);
        for (int i = 0; i < m; ++i) { const float g = m0 + (mT - m0) * (float) (i + 1) * inv; l[i] *= g; r[i] *= g; }
        if (pos == 0)
            for (int s = 0; s < kNumSlots; ++s)
                for (int k = 0; k < kSlotParams; ++k) uiSlotNorm[(size_t) (s * kSlotParams + k)].store (slotNorm[(size_t) s][(size_t) k], std::memory_order_relaxed);
    }
    if (real[P::Limiter] > 0.5f) { limiter->process (L, R, n); limiterGr.store (limiter->gainReductionDb(), std::memory_order_relaxed); }
    else limiterGr.store (0.f, std::memory_order_relaxed);

    // never anything but numbers
    float pl = 0.f, pr = 0.f;
    bool bad = false;
    for (int i = 0; i < n; ++i)
    {
        if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) { bad = true; break; }
        pl = std::max (pl, std::abs (L[i])); pr = std::max (pr, std::abs (R[i]));
    }
    if (bad)
    {
        nanCount.fetch_add (1, std::memory_order_relaxed);
        std::fill (L, L + n, 0.f); std::fill (R, R + n, 0.f);
        rack.clearTails();
        synth.panic();
    }
    peakL.store (std::max (pl, peakL.load (std::memory_order_relaxed)), std::memory_order_relaxed);
    peakR.store (std::max (pr, peakR.load (std::memory_order_relaxed)), std::memory_order_relaxed);
    clock += n;
    const double el = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
    const float load = (float) (el / ((double) n / sr));
    cpu.store (cpu.load (std::memory_order_relaxed) * 0.9f + load * 0.1f, std::memory_order_relaxed);
    blocksDone.fetch_add (1);
}
} // namespace mz
