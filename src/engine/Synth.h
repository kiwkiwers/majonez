// majonez: the voices, how notes reach them (poly / mono / legato, MPE), the sources every voice shares,
// and what the editor sees of them.
#pragma once
#include "Voice.h"
#include "Rain.h"

namespace mz
{
struct SynthIn
{
    const float* norm = nullptr;          // knob values 0..1 [kNumParams]
    const float* real = nullptr;          // real values [kNumParams]
    const LinkSet* links = nullptr;
    RainHub* rain = nullptr;
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    long long clock = 0;                  // the engine's sample clock at the block start
};

// a seqlock: the audio thread writes, the editor copies when nothing is being written
template <typename T>
class Shared
{
public:
    void write (const T& v) noexcept
    {
        seq.fetch_add (1, std::memory_order_acq_rel);
        data = v;
        seq.fetch_add (1, std::memory_order_acq_rel);
    }
    bool read (T& out) const noexcept
    {
        for (int tries = 0; tries < 4; ++tries)
        {
            const uint32_t a = seq.load (std::memory_order_acquire);
            if (a & 1u) continue;
            out = data;
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_acquire) == a) return true;
        }
        return false;
    }
private:
    std::atomic<uint32_t> seq { 0 };
    T data {};
};

struct SynthView
{
    std::array<VoiceView, kMaxVoices> voices;        // note < 0: not sounding
    int newest = -1;                                 // index of the newest voice (-1 none)
    int nVoices = 0;
};

class Synth : private juce::MPEInstrument::Listener
{
public:
    Synth();
    ~Synth() override;
    void prepare (double sampleRate, int maxBlock);
    void setOversampling (int os);                   // 1 or 2 (quality)
    void setNodeCap (int cap) noexcept { nodeCap = cap; }
    // renders n samples into L / R (overwrites); midi is consumed
    void render (float* L, float* R, int n, const juce::MidiBuffer& midi, const SynthIn& in) noexcept;
    void panic() noexcept { panicFlag.store (true); }
    void allOff() noexcept;

    // after render: what the effects need
    const uint8_t* gate() const noexcept { return gateBuf.data(); }
    float newestHz() const noexcept { return newestNoteHz; }
    const float* globalSources() const noexcept { return gsrc.data(); }

    // the editor
    Shared<SynthView> view;
    std::array<std::atomic<float>, Src::Count> uiSrc {};     // the shared sources, and the newest voice's own
    std::atomic<float> uiWheel { 0.f }, uiBend { 0.f };
    float spinAngle() const noexcept { return spinA; }
private:
    std::array<Voice, kMaxVoices> voices;
    SynthView viewScratch;
    juce::MPEInstrument mpe;
    double sr = 48000.0;
    int os = 1, nodeCap = kMaxNodes, maxVoices = 8, mode = 0;
    bool mpeOn = false; int bendRange = -1;
    std::vector<float> osL, osR, gateVec;
    std::vector<uint8_t> gateBuf;
    std::array<float, Src::Count> gsrc {};
    std::array<float, kNumLFOs> lfoPh {}, lfoHold {}, lfoPrev {};
    float wheel = 0.f, at = 0.f, expr = 0.f;
    float spinA = 0.f;
    double time = 0.0;
    long long order = 0;
    float lastPitch = -1.f;
    float newestNoteHz = 0.f;
    std::atomic<bool> panicFlag { false };
    Rng rng { 0x51A7u };
    // decimation (2x): a half-band FIR, per channel
    static constexpr int kHB = 31;
    std::array<float, kHB> hbTaps {};
    std::array<std::array<float, 64>, 2> hbHist {};
    int hbPos = 0;
    float dcL = 0.f, dcR = 0.f, dcXL = 0.f, dcXR = 0.f;
    // mono / legato
    struct Held { int note; int id; float vel; };
    std::vector<Held> stack;
    // the block being worked on
    const SynthIn* in = nullptr;
    BlockCtx ctx;
    long long segStart = 0;
    int segOffset = 0;
    bool gateStart = false;

    void noteAdded (juce::MPENote) override;
    void notePressureChanged (juce::MPENote) override;
    void notePitchbendChanged (juce::MPENote) override;
    void noteTimbreChanged (juce::MPENote) override;
    void noteKeyStateChanged (juce::MPENote) override {}
    void noteReleased (juce::MPENote) override;
    void zoneLayoutChanged() override {}
    void expressionOf (const juce::MPENote& n, Voice& v) const noexcept;
    Voice* voiceFor (int noteId) noexcept;
    Voice* freeVoice() noexcept;
    void startVoice (Voice& v, const juce::MPENote& n, bool legato, float fromPitch) noexcept;
    void handleMidi (const juce::MidiMessage& m) noexcept;
    void updateSources (int m) noexcept;
    void fillCtx (int m) noexcept;
    float lfoShapeValue (int l, float ph, int shape) const noexcept;
};
} // namespace mz
