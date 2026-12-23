// majonez: wavetables. A table is a row of frames, each one cycle, band-limited per octave (mip levels); position
// morphs through the frames. The factory tables are built once in code; one table of your own can be loaded from a
// file (Serum-style frames, one cycle, or cycles sliced out of any sound).
#pragma once
#include "Defs.h"
#include <complex>

namespace mz
{
class WaveTable
{
public:
    static constexpr int kSize = 2048;              // samples per cycle at the full levels
    static constexpr int kMips = 11;                // level k keeps harmonics 1 .. 1024 >> k
    static constexpr int kMaxFrames = 64;           // a table cut from a sound keeps at most this many
    static constexpr int kMaxLibFrames = 256;       // a table made as one (Serum's, the library's) keeps them all
    // samples per cycle at level m: the higher levels need fewer (they keep 16 or more samples per harmonic)
    static constexpr int sizeOf (int m) noexcept { return m <= 3 ? 2048 : m == 4 ? 1024 : m == 5 ? 512 : 256; }
    // the level whose highest harmonic stays below 0.45 of the sample rate at `hz`
    static int mipFor (float hz, float sr) noexcept
    {
        const float h = 0.45f * sr / std::max (1.f, hz);
        int m = 0;
        while (m < kMips - 1 && (float) (1024 >> m) > h) ++m;
        return m;
    }
    int frames() const noexcept { return nFrames; }
    // frame f at level m: sizeOf (m) + 1 samples (the last repeats the first, for interpolation)
    const float* frame (int f, int m) const noexcept { return data.data() + (size_t) f * perFrame + offsets[(size_t) m]; }
    // the same frame with every harmonic a quarter turn back: with it any amount of turn can be had, the same for all
    // harmonics (w cos a - turned sin a)
    const float* turned (int f, int m) const noexcept { return quarter.data() + (size_t) f * perFrame + offsets[(size_t) m]; }
    // how strong frame f is at level m (rms), and the highest level that still has its lowest harmonic (soft stops there)
    float rmsOf (int f, int m) const noexcept { return rms[(size_t) (f * kMips + m)]; }
    int purest (int f) const noexcept { return (int) pure[(size_t) f]; }
    // the highest harmonic of a frame that still counts (within 60 dB of its strongest)
    int topOf (int f) const noexcept { return (int) tops[(size_t) f]; }
    // a small picture of the table at pos (0..1 across the frames): n points of the shape
    void preview (float pos01, float* out, int n) const noexcept;
    // ... as it sounds: softened, then bent (turn: radians, every harmonic alike; bend: cycles, the first way) by a sine at ratio
    void shaped (float pos01, float soft, float turn, float bend, float ratio, float offset, float* out, int n) const noexcept;
    // the full-band frames, kSize each (for saving a table of your own)
    std::vector<float> fullFrames() const;
    juce::String name;
    juce::StringArray frameNames;                  // the classic table names its frames; the others don't
    uint64_t hash = 0;

    // a spectrum: bins 0 .. 1024, in amplitude units (bin h = a e^(i (phase - pi/2)) for a sin (2 pi h x + phase))
    using Spec = std::vector<std::complex<double>>;
    // eachFrame: every frame brought to a peak of 1; else the whole table together (keeps a file's own levels)
    static std::unique_ptr<WaveTable> fromSpectra (const juce::String& name, const std::vector<Spec>& spectra, bool eachFrame);
    // cycles of any length (each one cycle); harmonics above half their length are left out
    static std::unique_ptr<WaveTable> fromCycles (const juce::String& name, const std::vector<std::vector<float>>& cycles, bool eachFrame);
    // a sound from a file: frames of frameLen (a Serum table says so), else 2048-sample frames, one cycle, or
    // cycles found in the sound (its pitch) or cut from it. nullptr if there is nothing to make a table of
    static std::unique_ptr<WaveTable> fromAudio (const juce::String& name, const float* x, int n, int frameLen = 0);
    // frames of a table made as one: all of them (up to kMaxLibFrames); a few key frames (2 - 32) get the frames in
    // between, morphed one spectrum into the next (a crossfade between two different waves sounds hollow half way)
    static std::unique_ptr<WaveTable> fromFrames (const juce::String& name, const std::vector<std::vector<float>>& frames, bool eachFrame);
    // key frames morphed into `count` frames: each harmonic's level in a line, its phase the short way round;
    // align: each frame turned so its fundamental starts alike (single cycles from different synths)
    static std::unique_ptr<WaveTable> morphOf (const juce::String& name, const std::vector<std::vector<float>>& keys, int count, bool align, bool eachFrame);
    static Spec spectrumOf (const float* cycle, int len);

private:
    int nFrames = 0;
    size_t perFrame = 0;
    std::array<size_t, kMips> offsets {};
    std::vector<float> data, quarter, rms;
    std::vector<uint8_t> pure;
    std::vector<uint16_t> tops;
};

// the factory tables, built once (the first time anything asks)
class Wavetables
{
public:
    static const Wavetables& get();
    // the choices of the table parameter: the factory tables, then "your own"
    static const juce::StringArray& names();
    static int userIndex() noexcept { return names().size() - 1; }
    int count() const noexcept { return (int) t.size(); }
    const WaveTable& operator[] (int i) const noexcept { return *t[(size_t) juce::jlimit (0, count() - 1, i)]; }
private:
    Wavetables();
    std::vector<std::unique_ptr<WaveTable>> t;
};
} // namespace mz
