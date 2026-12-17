// majonez: sala, the room the swarm flies through. Nodes near the Observer sound close, dry and bright; far ones darker,
// later and deeper in the room (the voices split each node between the two, by its distance). Bloom: a held note opens
// into the room the longer you hold it, so quick notes stay clear and held chords become pads.
#pragma once
#include "Defs.h"
#include "../fx/Effects.h"
#include "../fx/Fx210.h"

namespace mz
{
// what the voices and the sala effect share (one per plugin instance)
struct SalaHub
{
    // set by the engine each block, before the voices: is there a sala on in the main chain (the voices then split
    // near / far), is there one anywhere (the bloom send is fed), and its settings that the voices need
    bool split = false, any = false;
    float depth = 0.f, bloomTime = 2.f;
    // the far side of the swarm and the bloom send, written by the synth for the whole host block
    std::vector<float> fL, fR, bL, bR;
    int pos = 0;                          // where the effect chunk being processed starts in the block
    int n = 0;                            // samples written this block (0: nothing)
    void prepare (int maxBlock)
    {
        for (auto* v : { &fL, &fR, &bL, &bR }) v->assign ((size_t) std::max (1, maxBlock), 0.f);
        n = 0;
    }
};

namespace SalaP { enum : int { Mix, Size, Decay, Damp, Depth, Air, Bloom, BloomTime, Early, Width, Out, Count }; }

class SalaFX : public chimera::FXUnit
{
public:
    explicit SalaFX (SalaHub* h) : hub (h) {}
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const chimera::FXParams& v, const chimera::FXInfo& info) noexcept override;
    bool trails (const chimera::FXParams&) const noexcept override { return true; }
    double sleepAfter (const chimera::FXParams& v) const noexcept override;
private:
    SalaHub* hub;
    chimera::AmbientFX room;
    std::array<float, chimera::kFXSlotParams> roomNorm {};
    chimera::ParamView roomView;
    std::vector<float> sL, sR, dL, dR;    // the send into the room; the far nodes, delayed
    chimera::DelayLine farDL, farDR;
    float lpL = 0.f, lpR = 0.f;           // the air: the far nodes darker
    float farMs = 0.f;
    int roomIdx (const char* id) const;
};
} // namespace mz
