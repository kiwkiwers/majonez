#pragma once
#include "Effects.h"
#include "IRLibrary.h"

namespace chimera
{
// ---------------------------------------------------------------- stereo tool
// what the goniometer and correlation meter show (written by the audio thread, read by the UI)
struct StereoMeter
{
    static constexpr int kPoints = 512;
    std::array<std::atomic<float>, kPoints> side {}, mid {};
    std::atomic<int> write { 0 };
    std::atomic<float> correlation { 1.f }, balance { 0.f }, width { 0.f };
    std::atomic<float> bottomLed { 0.f };     // the big bottom drive LED: lit while the bass is held at its level
};

// The Aphex Aural Exciter and Big Bottom (2.9), one channel. Both are sidechains added back to the untouched sound.
// Exciter (Type B circuit, 204 controls): a tunable 2-pole high-pass (its phase shift is part of the sound), then a
// harmonics generator: an OTA-like soft clipper driven by the signal against its own level, harder on transients
// (the 204's transient discrimination) and a little harder when loud (the Type B's amplitude dependence), plus a
// full-wave rectified part for even harmonics. Big Bottom (204): a tunable low-pass, a phase shaper (all-pass), and a
// dynamics processor that holds the bass at a constant level once driven past its threshold: more sustain, the
// peaks barely grow.
struct AphexChannel
{
    Biquad exHP, bbLP, bbAP;
    OnePole exPost;
    float envFast = 0.f, envSlow = 0.f, bbEnv = 0.f, bbGain = 1.f;
    void reset() noexcept { exHP.reset(); bbLP.reset(); bbAP.reset(); exPost.z = 0.f; envFast = envSlow = bbEnv = 0.f; bbGain = 1.f; }
};

class StereoFX : public FXUnit
{
public:
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    StereoMeter meter;
private:
    DelayLine dl, dr;
    Biquad sideLP1, sideLP2, midAP;          // Linkwitz-Riley high-pass on the sides, the matching all-pass on the middle
    AphexChannel aph[2];
    float lastExTune = -1.f, lastBbTune = -1.f, exMixS = 0.f, bbMixS = 0.f;
    void enhance (float* L, float* R, int n, const FXParams& v) noexcept;
    float lastMonoHz = -1.f, haas = 0.f, width = 1.f, gl = 1.f, gr = 1.f;
    double sLL = 0, sRR = 0, sLR = 0, sM = 0, sS = 0;
    int acc = 0, decim = 0;
};

// ---------------------------------------------------------------- IR loader
// Convolution with a factory IR or one of yours. Shaping the IR (start, length, size, reverse) happens on a
// background thread; the new IR is handed to the audio thread and crossfaded in.
class IRFX : public FXUnit
{
public:
    double sleepAfter (const FXParams&) const noexcept override { return 12.0; }   // 2.13: a loaded response may have gaps
    IRFX();
    ~IRFX() override;
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const FXParams& v, const FXInfo& info) noexcept override;
    void processChunk (float* L, float* R, int m, float mixT, float lvlT, float pre, float lc, float hc, float bs, float tr, float width) noexcept;

    struct Shape
    {
        int id = 0; float startMs = 0.f, length = 1.f, size = 1.f, fade = 0.2f; bool reverse = false;
        bool operator== (const Shape& o) const noexcept
        { return id == o.id && startMs == o.startMs && length == o.length && size == o.size && fade == o.fade && reverse == o.reverse; }
    };
    // the IR after start / length / fade / size / reverse, normalised (also what the panel draws)
    // 2.12: the fade-out of a shortened IR, its gain at t (0 .. 1 through the fade)
    static float fadeGain (float t) noexcept;
    static std::unique_ptr<juce::AudioBuffer<float>> shapeIR (const Shape& s, double& srOut);
    std::atomic<int> loadedId { -1 };          // the IR that is playing (-1 none yet)

    // the worker thread's side
    bool workerStep();                          // builds a pending request; true if it did something
private:
    juce::dsp::Convolution conv;
    juce::SpinLock shapeLock;                  // try-locked by the audio thread
    Shape want, built;
    int wantSeq = 0, builtSeq = -1;
    std::atomic<juce::AudioBuffer<float>*> ready { nullptr }, spent { nullptr };
    std::atomic<double> readySR { 48000.0 };
    std::atomic<int> readyId { 0 };
    std::atomic<bool> needed { false };
    juce::uint32 lastChange = 0;
    DelayLine preL, preR;
    std::array<Biquad, 2> lowCut, highCut, bass, treble;
    std::array<float, 4> lastTone { -1, -1, -999, -999 };
    std::vector<float> wetL, wetR;
    bool hasIR = false;
    float mixS = 0.f, lvlS = 1.f;
};
} // namespace chimera
