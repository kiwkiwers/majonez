#include "Sala.h"
#include "../fx/FXTypes.h"

namespace mz
{
int SalaFX::roomIdx (const char* id) const
{
    const auto& d = chimera::fxTypeParams (chimera::FXAmbient);
    for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == id) return k;
    return -1;
}

void SalaFX::prepare (double s, int maxBlock)
{
    sr = s;
    room.prepareFor (s, maxBlock);
    for (auto* v : { &sL, &sR, &dL, &dR }) v->assign ((size_t) std::max (1, maxBlock), 0.f);
    farDL.prepare ((int) (0.06 * s) + 8); farDR.prepare ((int) (0.06 * s) + 8);
    // the room: the ambient reverb, all wet; its settings follow sala's
    const auto& d = chimera::fxTypeParams (chimera::FXAmbient);
    for (int k = 0; k < (int) d.size() && k < chimera::kFXSlotParams; ++k) roomNorm[(size_t) k] = d[(size_t) k].toNorm (d[(size_t) k].def.def);
    roomView.n = roomNorm.data();
    reset();
}

void SalaFX::reset()
{
    room.reset();
    farDL.clear(); farDR.clear();
    lpL = lpR = 0.f;
}

double SalaFX::sleepAfter (const chimera::FXParams& v) const noexcept
{
    return 2.0 + (double) v.get (SalaP::Decay) * 1.5;
}

void SalaFX::process (float* L, float* R, int n, const chimera::FXParams& v, const chimera::FXInfo& info) noexcept
{
    n = std::min (n, (int) sL.size());
    const float mix = v.get (SalaP::Mix), size = v.get (SalaP::Size), decay = v.get (SalaP::Decay), damp = v.get (SalaP::Damp);
    const float depth = v.get (SalaP::Depth), air = v.get (SalaP::Air), bloom = v.get (SalaP::Bloom), early = v.get (SalaP::Early);
    const float width = v.get (SalaP::Width), out = juce::Decibels::decibelsToGain (v.get (SalaP::Out));
    const auto& d = chimera::fxTypeParams (chimera::FXAmbient);
    auto set = [&] (const char* id, float real) { const int k = roomIdx (id); if (k >= 0) roomNorm[(size_t) k] = d[(size_t) k].toNorm (real); };
    set ("mix", 1.f); set ("size", size); set ("decay", decay); set ("damp", damp); set ("early", early); set ("width", width);
    set ("predelay", 8.f + 22.f * depth); set ("bloom", 0.f); set ("duck", 0.f); set ("freeze", 0.f);
    set ("highcut", 16000.f - 9000.f * damp); set ("lowcut", 90.f);

    // what the voices left for the room: the far side of the swarm, and the bloom send (none in a send chain's copy)
    const bool fed = hub != nullptr && hub->n > 0 && hub->pos + n <= hub->n;
    const float* fL = fed ? hub->fL.data() + hub->pos : nullptr;
    const float* fR = fed ? hub->fR.data() + hub->pos : nullptr;
    const float* bL = fed ? hub->bL.data() + hub->pos : nullptr;
    const float* bR = fed ? hub->bR.data() + hub->pos : nullptr;
    const bool slotOn = v.slotOn;

    // the far nodes: darker (the air), a little later (they are further away), into the room more than the near ones
    const float cut = 18000.f * std::pow (1500.f / 18000.f, air);
    const float a = 1.f - std::exp (-kTwoPi * cut / (float) sr);
    const float delayMs = 30.f * depth;
    for (int i = 0; i < n; ++i)
    {
        farMs += (delayMs - farMs) * 0.001f;
        float xl = fL != nullptr ? fL[i] : 0.f, xr = fR != nullptr ? fR[i] : 0.f;
        lpL += a * (xl - lpL); lpR += a * (xr - lpR);
        farDL.push (lpL); farDR.push (lpR);
        const float dly = std::max (1.f, farMs * 0.001f * (float) sr);
        dL[(size_t) i] = farDL.tapLinear (dly); dR[(size_t) i] = farDR.tapLinear (dly);
        // into the room: everything (less as bloom takes over), the held notes as they open, the far ones most
        const float base = 0.55f * (1.f - bloom);
        sL[(size_t) i] = slotOn ? L[i] * base + (bL != nullptr ? bL[i] : 0.f) * bloom * 1.1f + dL[(size_t) i] * 1.1f : 0.f;
        sR[(size_t) i] = slotOn ? R[i] * base + (bR != nullptr ? bR[i] : 0.f) * bloom * 1.1f + dR[(size_t) i] * 1.1f : 0.f;
    }
    chimera::FXParams rp { &roomView, 0, chimera::FXAmbient, true };
    room.process (sL.data(), sR.data(), n, rp, info);
    for (int i = 0; i < n; ++i)
    {
        // the near nodes as they are, the far ones darker and later, the room
        const float far = slotOn ? 0.8f : 0.f;
        L[i] = (L[i] + dL[(size_t) i] * far + sL[(size_t) i] * mix) * out;
        R[i] = (R[i] + dR[(size_t) i] * far + sR[(size_t) i] * mix) * out;
    }
}
} // namespace mz
