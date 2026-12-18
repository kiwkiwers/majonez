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

// what the open effect's picture hears: its input and its output (while the effects page shows it), and how loud each
// was over the last few seconds. Written by the audio thread, read by the editor
struct FxTap
{
    static constexpr int N = 4096, kEnv = 512, kEnvHop = 256;
    std::atomic<int> slot { -1 };                          // the slot listened to (-1: none)
    std::array<std::atomic<float>, N> inL {}, inR {}, outL {}, outR {};
    std::atomic<int> write { 0 };
    std::array<std::atomic<float>, kEnv> envIn {}, envOut {};   // RMS every kEnvHop samples
    std::atomic<int> envWrite { 0 };
    std::atomic<float> sr { 48000.f };
    void push (const float* il, const float* ir, const float* ol, const float* orr, int n, float rate) noexcept;
private:
    double accIn = 0.0, accOut = 0.0;
    int accN = 0;
};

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
    FxTap tap;
    // the editor: a look at the effect in a slot (its meters and traces), safely (not while it is being replaced)
    template <typename F> void withUnit (int slot, int type, F&& f)
    {
        const juce::ScopedLock sl (syncLock);
        if (slot >= 0 && slot < kNumSlots && shadow[(size_t) slot] != nullptr && shadowType[(size_t) slot] == type) f (*shadow[(size_t) slot]);
    }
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
    std::vector<float> dryL, dryR, tapL, tapR;
    juce::CriticalSection syncLock;
    void retire (chimera::FXUnit* u) noexcept;
    bool push (const Cmd& c) noexcept;
};
} // namespace mz
