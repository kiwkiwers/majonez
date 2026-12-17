// majonez: the effect slots of all three chains (main, send A, send B). Units are made on the message thread when a
// slot's type changes and handed to the audio thread through a lock-free queue (old ones come back to be freed); the
// switching, trails and sleeping are świeżo's.
#pragma once
#include <array>
#include "Defs.h"
#include "../fx/Effects.h"

namespace mz
{
class RainHub;
struct SalaHub;

class Rack
{
public:
    Rack() = default;
    ~Rack();
    void setRainHub (RainHub* h) noexcept { hub = h; }
    void setSalaHub (SalaHub* h) noexcept { salaHub = h; }
    // message thread (or an offline render, never at the same time as process)
    void sync (const int* types, double sr, int maxBlock);             // types[kNumSlots]
    void rebuild (const int* types, double sr, int maxBlock);          // audio stopped: fresh units everywhere
    void permute (const std::array<int, kNumSlots>& from);             // slot i now holds what was in slot from[i]
    void collectGarbage();
    chimera::FXUnit* unitForUI (int slot) const noexcept { return shadow[(size_t) slot]; }
    int unitTypeForUI (int slot) const noexcept { return shadowType[(size_t) slot]; }

    // audio thread
    void beginBlock() noexcept;                                         // picks up new units, once per block
    struct SlotIn { int type = 0; bool on = false; const float* norm = nullptr; };   // norm: kSlotParams values
    void processChain (int chain, float* L, float* R, int n, const SlotIn* slots, const chimera::FXInfo& info) noexcept;
    void clearTails() noexcept;
    std::atomic<int> sleeping { 0 };
    // for the tests: the last effect that turned numbers into not-numbers
    std::atomic<int> badType { -1 };
    static std::unique_ptr<chimera::FXUnit> make (int type, RainHub* hub, SalaHub* sala = nullptr);
private:
    RainHub* hub = nullptr;
    SalaHub* salaHub = nullptr;
    struct Cmd { int kind = 0; int slot = 0; chimera::FXUnit* unit = nullptr; int type = 0; std::array<int8_t, kNumSlots> perm {}; };
    juce::AbstractFifo cmdFifo { 64 };
    std::array<Cmd, 64> cmds;
    juce::AbstractFifo retFifo { 256 };
    std::array<chimera::FXUnit*, 256> ret {};
    std::array<chimera::FXUnit*, kNumSlots> active {};
    std::array<int, kNumSlots> activeType {};
    std::array<float, kNumSlots> wet {};
    std::array<bool, kNumSlots> trailing {};
    std::array<double, kNumSlots> quietFor {};
    std::array<float, kNumSlots> paramSig {};
    std::array<chimera::FXUnit*, kNumSlots> shadow {};
    std::array<int, kNumSlots> shadowType {};
    std::array<chimera::FXUnit*, 64> overflow {};
    int overflowCount = 0;
    std::vector<float> dryL, dryR;
    juce::CriticalSection syncLock;
    void retire (chimera::FXUnit* u) noexcept;
    bool push (const Cmd& c) noexcept;
};
} // namespace mz
