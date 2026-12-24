// majonez: everything that makes sound, in the order it happens: notes -> voices -> main chain -> sends -> volume -> limiter.
#pragma once
#include "Synth.h"
#include "Rack.h"
#include "Rain.h"
#include "Sala.h"
#include "Rhythm.h"

namespace mz
{
struct HostInfo { double bpm = 120.0, ppq = 0.0; bool playing = false; };

class Engine
{
public:
    Engine();
    ~Engine();
    // snap's notes, set from the editor (kept with the sound)
    std::atomic<uint32_t> intervals { kHarmonicIntervals };
    std::atomic<uint16_t> customScale { kMajorMask };
    // the rhythm lanes, from the editor (the audio thread takes a copy when it can)
    void setRhythm (const RhythmLanes& r) { const juce::SpinLock::ScopedLockType l (rhythmLock); rhythmIn = r; rhythmNew = true; }
    RhythmLanes rhythmNow() const { const juce::SpinLock::ScopedLockType l (rhythmLock); return rhythmIn; }
    // the Observer's path (moves: your path), likewise
    void setObsPath (const ObsPath& p) { const juce::SpinLock::ScopedLockType l (rhythmLock); pathIn = p; pathNew = true; }
    ObsPath obsPathNow() const { const juce::SpinLock::ScopedLockType l (rhythmLock); return pathIn; }
    // the host parameters (real values), one per parameter index
    void attach (const std::array<std::atomic<float>*, kNumParams>& raw) { params = raw; }
    void prepare (double sampleRate, int maxBlock);
    void process (float* L, float* R, int n, const juce::MidiBuffer& midi, const HostInfo& host) noexcept;
    void setQuality (int q) noexcept { quality.store (q); }        // 0 eco, 1 normal, 2 high
    void setOffline (bool o) noexcept { offline.store (o); }

    // message thread
    void syncSlots();                                               // makes units for slots whose type changed
    void permuteSlots (const std::array<int, kNumSlots>& from) { rack.permute (from); }
    TripleBuffer<LinkSet> links;                                    // publish a new set: links.back() = ..., links.publish()

    Workers workers;                                                // declared before the synth, which uses them
    Synth synth;
    std::array<std::vector<float>, 4> placeBuf;          // sends by place: what the voices send to A, B (left, right) this block
    RainHub rain;
    SalaHub sala;
    mutable juce::SpinLock rhythmLock;
    RhythmLanes rhythmIn, rhythmLocal;
    bool rhythmNew = true;
    ObsPath pathIn, pathLocal;
    bool pathNew = true;
    Rack rack;
    double sampleRate() const noexcept { return sr; }
    int maxBlockSize() const noexcept { return maxBlock; }

    // the editor
    std::atomic<float> peakL { 0.f }, peakR { 0.f }, cpu { 0.f }, limiterGr { 0.f };
    std::atomic<int> synthBad { 0 };                 // ... of which the voices were to blame
    // a wavetable of your own: swapped by the editor; an old one may be freed once blocksDone has moved on twice
    std::atomic<const WaveTable*> userTable { nullptr }, userTable2 { nullptr };
    std::atomic<const Sample*> sample { nullptr };         // a recording of your own, likewise
    std::atomic<uint64_t> blocksDone { 0 };
    std::atomic<float> synthPeak { 0.f };
    std::atomic<int> nanCount { 0 };                 // blocks that had to be silenced (should stay 0)
    std::array<std::atomic<float>, kNumSlots * kSlotParams> uiSlotNorm {};   // the effect settings with modulation
    std::atomic<int> uiQualityNow { 1 };
private:
    std::array<std::atomic<float>*, kNumParams> params {};
    std::array<float, kNumParams> real {}, norm {};
    std::array<std::array<float, kSlotParams>, kNumSlots> slotNorm {};
    std::vector<float> aL, aR, bL, bR;
    std::unique_ptr<chimera::LimiterFX> limiter;
    double sr = 48000.0;
    int maxBlock = 512;
    long long clock = 0;
    std::atomic<int> quality { 1 };
    std::atomic<bool> offline { false };
    int qualityNow = -1;
    float masterS = -1.f, sendAS = -1.f, sendBS = -1.f, retAS = -1.f, retBS = -1.f;
    // which parameters each effect type has to force on a send (its own mix all the way wet)
    std::array<std::vector<std::pair<int, float>>, 32> forced;
    void readParams() noexcept;
};
} // namespace mz
