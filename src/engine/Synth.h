// majonez: the voices, how notes reach them (poly / mono / legato, MPE), the sources every voice shares,
// and what the editor sees of them.
#pragma once
#include "Voice.h"
#include "Rain.h"
#include "Workers.h"
#include "Rhythm.h"

namespace mz
{
struct SalaHub;
class WaveTable;
struct SynthIn
{
    const float* norm = nullptr;          // knob values 0..1 [kNumParams]
    const float* real = nullptr;          // real values [kNumParams]
    const LinkSet* links = nullptr;
    RainHub* rain = nullptr;
    SalaHub* sala = nullptr;
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    long long clock = 0;                  // the engine's sample clock at the block start
    const WaveTable* userTable2 = nullptr;  // ... and for the second table
    const WaveTable* userTable = nullptr; // a table of your own (lives at least to the end of this block)
    const Sample* sample = nullptr;       // a recording of your own (likewise)
    uint32_t intervals = kHarmonicIntervals;   // snap = intervals: which
    uint16_t customScale = kMajorMask;          // scale = custom: which notes
    const RhythmLanes* rhythm = nullptr;        // the rhythm lanes
    const ObsPath* obsPath = nullptr;           // the Observer's own path
    std::array<float*, 4> place {};             // sends by place: send A, B (left, right) as the voices make them (n samples; nullptr: off)
};

// the audio thread writes, the editor copies the newest: three copies passed round by one atomic exchange, so neither
// side ever reads what the other is writing (a seqlock here read while the audio thread wrote: harmless on today's
// machines, but a data race all the same)
template <typename T>
class Shared
{
public:
    void write (const T& v) noexcept { buf.back() = v; buf.publish(); }
    bool read (T& out) noexcept { buf.fetch(); out = buf.front(); return true; }   // editor (one thread)
private:
    TripleBuffer<T> buf;
};

struct SynthView
{
    std::array<VoiceView, kMaxVoices> voices;        // note < 0: not sounding
    int newest = -1;                                 // index of the newest voice (-1 none)
    int nVoices = 0;
    std::array<std::array<float, kMaxNodes>, kNodeTargets> lanes {};   // the newest voice's per-node values (knob units)
    float seqPos = 0.f;                              // where the sequencer is (steps): the newest note's own when it retriggers
};

class Synth : private juce::MPEInstrument::Listener
{
public:
    int heldVoices() const noexcept { int k = 0; for (auto& v : voices) k += v.isActive() && ! v.isReleased() ? 1 : 0; return k; }   // (for the tests)
    Synth();
    ~Synth() override;
    void prepare (double sampleRate, int maxBlock);
    void setOversampling (int os);                   // 1 or 2 (quality)
    void setNodeCap (int cap) noexcept { nodeCap = cap; }
    void setWorkers (Workers* w) noexcept { workers = w; }
    // renders n samples into L / R (overwrites); midi is consumed
    void render (float* L, float* R, int n, const juce::MidiBuffer& midi, const SynthIn& in) noexcept;
    void panic() noexcept { panicFlag.store (true); }
    void allOff() noexcept;

    // after render: what the effects need
    const uint8_t* gate() const noexcept { return gateBuf.data(); }
    float newestHz() const noexcept { return newestNoteHz; }
    const float* globalSources() const noexcept { return gsrc.data(); }
    float voiceLevel (int i) const noexcept { return voices[(size_t) i].isActive() ? voices[(size_t) i].level() : 0.f; }   // (tests, on the audio thread)
    float voicePitch (int i) const noexcept { return voices[(size_t) i].pitchNow(); }               // (for the tests)
    float voicePulse (int i) const noexcept { return voices[(size_t) i].pulse(); }
    int voiceNote (int i) const noexcept { return voices[(size_t) i].isActive() ? voices[(size_t) i].noteNumber() : -1; }

    // the editor
    Shared<SynthView> view;
    std::array<std::atomic<float>, kSrcSlots> uiSrc {};     // the shared sources, and the newest voice's own
    std::atomic<float> uiWheel { 0.f }, uiBend { 0.f };
    float spinAngle() const noexcept { return uiSpinA.load (std::memory_order_relaxed); }   // (for the editor)
    float soapPhase() const noexcept { return uiSoapPh.load (std::memory_order_relaxed); }
private:
    std::array<Voice, kMaxVoices> voices;
    SynthView viewScratch;
    juce::MPEInstrument mpe;
    double sr = 48000.0;
    int os = 1, nodeCap = kMaxNodes, maxVoices = 8, mode = 0;
    bool mpeOn = false; int bendRange = -1;
    // a stretch: the samples between two events that start or stop notes. Its control blocks are planned first, one
    // after another (sources, the shared context, each voice's expression); then the voices render it on as many
    // cores as there are, each into its own buffer; then they are added up.
    static constexpr int kMaxStretch = 2048;
    static constexpr int kMaxPlan = kMaxStretch / kCtl + 8;
    struct Planned { BlockCtx ctx; std::array<float, kSrcSlots> src {}; int start = 0; };
    std::array<Planned, kMaxPlan> plan;
    int planCount = 0, stretchLen = 0;
    std::array<std::array<Voice::Expression, kMaxPlan>, kMaxVoices> exprPlan;
    std::array<int, kMaxVoices> playing {};
    int nPlaying = 0;
    std::array<std::vector<float>, kMaxVoices> voiceL, voiceR;
    std::array<std::vector<float>, kMaxVoices> voiceFL, voiceFR;     // sala: each voice's far side
    std::array<std::array<std::vector<float>, 4>, kMaxVoices> voiceP; // sends by place: each voice into send A, B
    std::array<std::vector<float>, 4> mixP;
    bool placeOn = false;
    std::vector<float> mixL, mixR, mixFL, mixFR, mixBL, mixBR;        // ... all voices' far side, and the bloom send
    bool salaSplit = false, salaAny = false;
    float rytmRef = 60.f;                 // rytmikon: the lowest note held (the beat's)
    // rhythm lanes: where each one is (step, ratchet) and its chance's dice
    std::array<int, 4> laneAt { { -1, -1, -1, -1 } };
    juce::Random laneDice { 7 };
    // the Observer's own movement: where it is (on top of the knobs), how it heads, whom it hunts
    float obsPh = 0.f, obsDX = 0.f, obsDY = 0.f, obsVX = 0.f, obsVY = 0.f, obsHead = -kPi * 0.5f;
    int huntVoice = -1, huntNode = -1;
    long long seeAt = std::numeric_limits<long long>::min();   // sees: the step the Observer last took in
    long long huntRound = std::numeric_limits<long long>::min();
    float huntSince = 0.f;
    juce::Random obsDice { 11 };
    void moveObserver (float dt) noexcept;
    void placeSample() noexcept;
    struct { uint64_t hash = 0; double a = -1.0, b = -1.0, fade = -1.0; float like = 1.f; } joinSeen;   // the loop's crossfade, measured when it changes
    Voice* leader (const Voice* not_) noexcept;
public:
    std::array<std::atomic<int>, 4> uiLaneStep {};          // (the editor's playheads)
    std::atomic<float> uiObsDX { 0.f }, uiObsDY { 0.f }, uiBeamDir { 0.f }, uiBeamHalf { kPi };   // (the editor: the Observer as it moves)
private:
    Workers* workers = nullptr;
    static void renderJob (void* self, int i) noexcept;
    void renderVoice (int i) noexcept;
    static bool startsOrStopsNotes (const juce::MidiMessage& m) noexcept;
    std::vector<uint8_t> gateBuf;
    std::array<float, kSrcSlots> gsrc {};
    std::array<float, kNumLFOs> lfoPh {}, lfoHold {}, lfoPrev {};
    float wheel = 0.f, at = 0.f, expr = 0.f, ccA = 0.f, ccB = 0.f;
    // the sequencer (shared), the follower, the trigger grid
    float seqPos = 0.f, seqInc = 0.f, follow = 0.f, folEnv = 0.f;
    long long lastGrid = std::numeric_limits<long long>::min();
    double songBeatsAt (int at) const noexcept;
    float soapPh = 0.f;                              // refract, soap: the sweep, the same for every note
    float spinA = 0.f;
    std::atomic<float> uiSpinA { 0.f }, uiSoapPh { 0.f };
    double time = 0.0;
    long long order = 0;
    float lastPitch = -1.f;
    float newestNoteHz = 0.f;
    std::atomic<bool> panicFlag { false };
    Rng rng { 0x51A7u };
    // decimation (2x): a half-band FIR, per channel
    static constexpr int kHB = 31;
    std::array<float, kHB> hbTaps {};
    std::array<std::array<float, 64>, 10> hbHist {};      // main, sala's far side, sala's bloom send, send A and B by place (left, right)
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
