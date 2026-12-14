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

// a node lane: what every node adds to one per-node control (offset, in the knob's 0..1 travel), and how much of
// the control's modulation reaches each node (depth, 0..1)
struct NodeLane
{
    std::array<float, kMaxNodes> offset {}, depth {};
    NodeLane() noexcept { depth.fill (1.f); }
    bool isFlat() const noexcept
    {
        for (int i = 0; i < kMaxNodes; ++i) if (offset[(size_t) i] != 0.f || depth[(size_t) i] != 1.f) return false;
        return true;
    }
};

// everything the audio thread needs about modulation, laid out for it: the links, the node lanes, the sequence
struct LinkSet
{
    std::array<Link, kMaxLinks> links {};
    int count = 0;
    // by target scope (indices into links): computed by prepare()
    std::array<int8_t, kMaxLinks> nodeLinks {}, voiceLinks {}, globalLinks {};
    int nNode = 0, nVoice = 0, nGlobal = 0;
    // per-node targets that have links from node sources (so per-node work is skipped when there are none)
    bool nodeSourced = false;
    std::array<bool, Src::Count> uses {};          // sources with at least one link
    std::array<NodeLane, kNodeTargets> lanes;
    std::array<bool, kNodeTargets> laneOn {};       // computed by prepare(): lanes that are not flat
    bool anyLane = false;
    std::array<float, kSeqSteps> seq {};            // the step sequencer's steps (-1..1)
    void prepare() noexcept;
};

// the sequencer's value at pos (in steps): each step holds its value, or glides into the next over its last part
inline float seqAt (const std::array<float, kSeqSteps>& s, float pos, int len, float glide) noexcept
{
    len = std::max (1, std::min (kSeqSteps, len));
    const float fl = std::floor (pos);
    const int k = (((int) fl) % len + len) % len;
    const float fr = pos - fl;
    float v = s[(size_t) k];
    if (glide > 0.001f && fr > 1.f - glide)
    {
        float x = (fr - (1.f - glide)) / glide;
        x = x * x * (3.f - 2.f * x);
        v += (s[(size_t) ((k + 1) % len)] - v) * x;
    }
    return v;
}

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
