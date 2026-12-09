// majonez: modulation links. A link moves one parameter from one source: the source (0..1, or -1..1 for bipolar
// sources, read as 0..1) goes through the link's response curve and lands between the link's two ends:
//     parameter = knob + lerp (lo, hi, curve (source))      (all in the knob's 0..1 travel)
#pragma once
#include "Defs.h"

namespace mz
{
enum class CurveKind : uint8_t { Linear, Exp, Log, S, Steps, Custom };

struct Link
{
    int src = 0, target = 0;
    float lo = 0.f, hi = 0.25f;
    CurveKind kind = CurveKind::Linear;
    std::array<float, kCurvePts> curve {};             // y (0..1) at x = i / (kCurvePts - 1)
    bool bypass = false;
    bool quad = false;                                 // an lfo a quarter cycle on (the Observer's y circles its x)
    int slot() const noexcept { return quad && src >= Src::Lfo1 && src <= Src::Lfo3 ? Src::Count + (src - Src::Lfo1) : src; }
    void setCurve (CurveKind k) noexcept;              // one of the shapes (Custom keeps the points)
    inline float shape (float u) const noexcept
    {
        const float x = clamp01 (u) * (float) (kCurvePts - 1);
        const int i = std::min (kCurvePts - 2, (int) x);
        const float f = x - (float) i;
        return curve[(size_t) i] + (curve[(size_t) i + 1] - curve[(size_t) i]) * f;
    }
    inline float apply (float srcValue) const noexcept
    {
        const float u = srcBipolar (src) ? (srcValue + 1.f) * 0.5f : srcValue;
        return lo + (hi - lo) * shape (u);
    }
};
const char* curveName (CurveKind k);

// everything the audio thread needs about the links, laid out for it
struct LinkSet
{
    std::array<Link, kMaxLinks> links {};
    int count = 0;
    // by target scope (indices into links): computed by prepare()
    std::array<int8_t, kMaxLinks> nodeLinks {}, voiceLinks {}, globalLinks {};
    int nNode = 0, nVoice = 0, nGlobal = 0;
    // per-node targets that have links from node sources (so per-node work is skipped when there are none)
    bool nodeSourced = false;
    void prepare() noexcept;
};

// a lock-free triple buffer: the message thread publishes, the audio thread picks up the newest at block start
template <typename T>
class TripleBuffer
{
public:
    T& back() noexcept { return buf[(size_t) backIdx]; }
    void publish() noexcept
    {
        backIdx = mid.exchange (backIdx | kDirty, std::memory_order_acq_rel) & 3;
    }
    // audio thread: true if a new one arrived
    bool fetch() noexcept
    {
        if ((mid.load (std::memory_order_acquire) & kDirty) == 0) return false;
        frontIdx = mid.exchange (frontIdx, std::memory_order_acq_rel) & 3;
        return true;
    }
    const T& front() const noexcept { return buf[(size_t) frontIdx]; }
private:
    static constexpr int kDirty = 4;
    std::array<T, 3> buf {};
    int backIdx = 0, frontIdx = 1;
    std::atomic<int> mid { 2 };
};
} // namespace mz
