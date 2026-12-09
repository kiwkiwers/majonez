// majonez: the 18 shapes every node reads, band-limited per octave (mip levels), built once.
#pragma once
#include "Defs.h"

namespace mz
{
class Wavetable
{
public:
    static constexpr int kWaves = 18;
    static constexpr int kSize = 2048;              // samples per cycle
    static constexpr int kMips = 11;                // level k keeps harmonics 1 .. 1024 >> k
    static const Wavetable& get();
    // the table for wave w at level m: kSize + 1 samples (the last repeats the first, for interpolation)
    const float* table (int w, int m) const noexcept { return data.data() + ((size_t) w * kMips + (size_t) m) * (kSize + 1); }
    // the level whose highest harmonic stays below `nyq` (as a fraction of the sample rate) at `hz`
    static int mipFor (float hz, float sr) noexcept
    {
        const float h = 0.45f * sr / std::max (1.f, hz);   // harmonics that fit
        int m = 0;
        while (m < kMips - 1 && (float) (1024 >> m) > h) ++m;
        return m;
    }
    // a small picture of a wave (for the editor): n points of the full-band shape
    void preview (float pos, float* out, int n) const noexcept;
private:
    Wavetable();
    std::vector<float> data;
};
} // namespace mz
