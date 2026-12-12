// majonez: rain (after deszcz). Each note you play is recorded straight from its voice; drops cut from those recordings
// fall again on the notes you hold, re-pitched to the note each one lands on.
#pragma once
#include "Defs.h"
#include "../fx/Effects.h"

namespace mz
{
// what the voices and the rain effect share (one per plugin instance)
class RainHub
{
public:
    static constexpr int kCaps = 24;                   // recordings kept (the oldest finished one makes room)
    static constexpr float kCapSeconds = 2.f;
    void prepare (double sampleRate);
    // audio thread: the voices record into these while a rain effect is in a chain
    int begin (int note, float vel) noexcept;          // -1: no rain, nothing recorded
    bool write (int cap, const float* mono, int n) noexcept;   // false: this recording is over (full), let it go
    void end (int cap) noexcept;
    struct Capture
    {
        std::vector<float> a;
        int len = 0, note = 60;
        float vel = 0.7f, peak = 0.f;
        long long order = 0;
        bool recording = false, used = false;
    };
    const Capture& cap (int i) const noexcept { return caps[(size_t) i]; }

    // notes as they come and go this block (sample times are absolute, the engine's clock)
    struct Ev { long long t = 0; int note = 60; float vel = 0.f; bool on = false; };
    static constexpr int kEvents = 512;
    std::array<Ev, kEvents> ev {};
    int nEv = 0;
    bool sustain = false;
    uint32_t blockId = 0;
    void clearEvents() noexcept { nEv = 0; ++blockId; }
    void note (long long t, int n, float v, bool on) noexcept { if (nEv < kEvents) ev[(size_t) nEv++] = { t, n, v, on }; }

    bool inUse = false;                                 // a rain effect sits in some chain (set by the engine)
    long long now = 0;                                   // the engine's clock at the start of the effect chunk
    float wheel = 0.f;                                   // the mod wheel (adds to intensity)

    // what the sky shows: drops starting to fall, written by the audio thread
    struct DropEvent { int note = 60; float fall = 1.f, size = 0.5f, x = 0.5f; int kind = 0; double landAt = 0.0; };
    juce::AbstractFifo uiFifo { 256 };
    std::array<DropEvent, 256> uiDrops {};
    std::atomic<double> uiClock { 0.0 };                 // seconds, the clock the drops land by
    std::array<std::atomic<float>, 128> uiHeld {};       // notes raining now (ease 0..1)
    std::atomic<float> uiIntensity { 0.f };
    std::atomic<bool> clearRequest { false };          // the editor's "clear": every drop stops
private:
    std::array<Capture, kCaps> caps;
    long long order = 0;
    int capLen = 96000;
};

// the effect: sits first in its chain
class RainFX : public chimera::FXUnit
{
public:
    explicit RainFX (RainHub* h) : hub (h) {}
    void prepare (double s, int maxBlock) override;
    void reset() override;
    void process (float* L, float* R, int n, const chimera::FXParams& v, const chimera::FXInfo& info) noexcept override;
    double sleepAfter (const chimera::FXParams& v) const noexcept override;
private:
    RainHub* hub;
    struct Key { bool open = false; float ease = 0.f; std::array<int, 8> notes {}; int nNotes = 0; std::array<int, 8> last {}; int nLast = 0;
                 long long relAt = 0; double dripUntil = 0.0, nextDrip = 0.0, gap = 0.35; float vel = 0.7f; };
    std::array<Key, 12> keys;
    std::array<bool, 128> held {}, sustained {};
    std::array<float, 128> heldVel {};
    struct Landing { bool on = false; long long at = 0; float midi = 60.f, size = 0.5f, pan = 0.f, tone = 0.5f, lvl = 0.f, len = 0.1f, att = 0.001f, rel = 0.02f, off = 0.f; int kind = 0; uint32_t seed = 0; };
    static constexpr int kLandings = 512;
    std::array<Landing, kLandings> lands;
    int nLands = 0;
    struct DropVoice
    {
        bool on = false; int cap = -1; double pos = 0.0, rate = 1.0; long long t = 0, total = 0;
        int att = 1, rel = 1; float gain = 0.f, gl = 0.f, gr = 0.f, lpA = 0.f, lpZ = 0.f, hpZ = 0.f;
    };
    static constexpr int kDrops = 64;
    std::array<DropVoice, kDrops> drops;
    std::vector<float> wetL, wetR;
    Rng rng { 0xD3A5C2u };
    long long clock = 0;
    double clockSec = 0.0;
    float velEnv = 0.6f, densComp = 1.f, intensityEff = 0.f, mixS = -1.f;
    bool detValid = false; double detCursor = 0.0;
    uint32_t seenBlock = 0xffffffffu; int evIdx = 0;
    bool holdWas = false;
    std::array<bool, 128> holdNotes {};
    void noteEvent (const RainHub::Ev& e, const chimera::FXParams& v) noexcept;
    void openKeys (const chimera::FXParams& v) noexcept;
    float keyRate (int k, double sec, const chimera::FXParams& v) const noexcept;
    void control (const chimera::FXParams& v, const chimera::FXInfo& info, int m) noexcept;
    void spawn (int k, long long landAt, uint32_t seed, bool drip, const chimera::FXParams& v, const chimera::FXInfo& info) noexcept;
    void land (const Landing& L) noexcept;
};
} // namespace mz
