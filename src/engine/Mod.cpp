#include "Mod.h"
#include "Params.h"

namespace mz
{
const char* curveName (CurveKind k)
{
    switch (k)
    {
        case CurveKind::Linear: return "linear";
        case CurveKind::Exp:    return "exp";
        case CurveKind::Log:    return "log";
        case CurveKind::S:      return "s-curve";
        case CurveKind::Steps:  return "steps";
        case CurveKind::Custom: return "drawn";
    }
    return "linear";
}

void Link::setCurve (CurveKind k) noexcept
{
    kind = k;
    if (k == CurveKind::Custom) return;
    for (int i = 0; i < kCurvePts; ++i)
    {
        const float x = (float) i / (float) (kCurvePts - 1);
        float y = x;
        switch (k)
        {
            case CurveKind::Exp:   y = std::pow (x, 2.6f); break;
            case CurveKind::Log:   y = 1.f - std::pow (1.f - x, 2.6f); break;
            case CurveKind::S:     { const float s = x * x * (3.f - 2.f * x); y = s * s * (3.f - 2.f * s); break; }
            case CurveKind::Steps: y = std::min (1.f, std::floor (x * 4.9999f) / 4.f); break;
            default: break;
        }
        curve[(size_t) i] = y;
    }
}

void LinkSet::prepare() noexcept
{
    nNode = nVoice = nGlobal = 0;
    nodeSourced = false;
    uses.fill (false);
    anyLane = false;
    for (int t = 0; t < kNodeTargets; ++t) { laneOn[(size_t) t] = ! lanes[(size_t) t].isFlat(); anyLane = anyLane || laneOn[(size_t) t]; }
    for (int i = 0; i < count; ++i)
    {
        const auto& l = links[(size_t) i];
        if (l.bypass) continue;
        const Scope sc = targetScope (l.target);
        if (! canLink (l.src, sc)) continue;
        uses[(size_t) l.src] = true;
        switch (sc)
        {
            case Scope::Node:   nodeLinks[(size_t) nNode++] = (int8_t) i; if (srcKind (l.src) == SrcKind::Node) nodeSourced = true; break;
            case Scope::Voice:  voiceLinks[(size_t) nVoice++] = (int8_t) i; break;
            case Scope::Global: globalLinks[(size_t) nGlobal++] = (int8_t) i; break;
            default: break;
        }
    }
}
} // namespace mz
