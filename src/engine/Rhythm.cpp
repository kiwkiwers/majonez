#include "Rhythm.h"
#include "Swarm.h"

namespace mz
{
bool euclidHit (int i, int n, int k, int r) noexcept
{
    if (n <= 0 || k <= 0) return false;
    k = std::min (k, n);
    const int j = ((i - r) % n + n) % n;
    return (j * k) % n < k;
}

uint8_t RhythmLane::at (int i) const noexcept
{
    if (i < 0 || i >= steps) return 0;
    if (! euclid) return step[(size_t) i];
    if (! euclidHit (i, steps, hits, rotate)) return 0;
    return step[(size_t) i] == 2 ? 2 : 1;
}

RhythmLanes::RhythmLanes()
{
    for (auto& l : lane) { l.chance.fill (100); l.ratchet.fill (1); }
    auto& a = lane[0];
    a.on = true;
    for (int i = 0; i < 16; i += 4) a.step[(size_t) i] = 1;
    a.step[0] = 2;
    const int bands[] = { 0, 1, 2, 4 }, hits[] = { 4, 5, 3, 7 }, rots[] = { 0, 0, 2, 1 };
    for (int l = 1; l < 4; ++l) { lane[(size_t) l].euclid = true; lane[(size_t) l].band = bands[l]; lane[(size_t) l].hits = hits[l]; lane[(size_t) l].rotate = rots[l]; }
    lane[3].steps = 12;
}

juce::ValueTree RhythmLanes::toTree() const
{
    juce::ValueTree t ("rhythm");
    for (int l = 0; l < 4; ++l)
    {
        const auto& x = lane[(size_t) l];
        juce::ValueTree c ("lane");
        c.setProperty ("on", x.on, nullptr); c.setProperty ("steps", x.steps, nullptr); c.setProperty ("rate", x.rate, nullptr);
        c.setProperty ("band", x.band, nullptr); c.setProperty ("euclid", x.euclid, nullptr); c.setProperty ("hits", x.hits, nullptr);
        c.setProperty ("rotate", x.rotate, nullptr);
        juce::String s, ch, ra;
        for (int i = 0; i < 16; ++i) { s << (int) x.step[(size_t) i]; ch << (int) x.chance[(size_t) i] << (i < 15 ? " " : ""); ra << (int) x.ratchet[(size_t) i]; }
        c.setProperty ("step", s, nullptr); c.setProperty ("chance", ch, nullptr); c.setProperty ("ratchet", ra, nullptr);
        t.appendChild (c, nullptr);
    }
    return t;
}

RhythmLanes RhythmLanes::fromTree (const juce::ValueTree& t)
{
    RhythmLanes r;
    if (! t.isValid()) return r;
    for (int l = 0; l < 4 && l < t.getNumChildren(); ++l)
    {
        const auto c = t.getChild (l);
        auto& x = r.lane[(size_t) l];
        x.on = (bool) c.getProperty ("on", x.on);
        x.steps = juce::jlimit (1, 16, (int) c.getProperty ("steps", x.steps));
        x.rate = juce::jlimit (0, syncNames().size() - 1, (int) c.getProperty ("rate", x.rate));
        x.band = juce::jlimit (0, 4, (int) c.getProperty ("band", x.band));
        x.euclid = (bool) c.getProperty ("euclid", x.euclid);
        x.hits = juce::jlimit (0, 16, (int) c.getProperty ("hits", x.hits));
        x.rotate = juce::jlimit (0, 15, (int) c.getProperty ("rotate", x.rotate));
        const auto s = c.getProperty ("step").toString(), ra = c.getProperty ("ratchet").toString();
        const auto ch = juce::StringArray::fromTokens (c.getProperty ("chance").toString(), " ", "");
        for (int i = 0; i < 16; ++i)
        {
            if (i < s.length()) x.step[(size_t) i] = (uint8_t) juce::jlimit (0, 2, (int) (s[i] - '0'));
            if (i < ra.length()) x.ratchet[(size_t) i] = (uint8_t) juce::jlimit (1, 4, (int) (ra[i] - '0'));
            if (i < ch.size()) x.chance[(size_t) i] = (uint8_t) juce::jlimit (0, 100, ch[i].getIntValue());
        }
    }
    return r;
}
// ---------------------------------------------------------------- the Observer's path
ObsPath::ObsPath()
{
    // a figure eight, about as wide as the Observer's orbit, as tall
    for (int i = 0; i < kPoints; ++i)
    {
        const float t = kTwoPi * (float) i / (float) kPoints;
        x[(size_t) i] = 0.2f * std::sin (t);
        y[(size_t) i] = 0.2f * (kFieldW / kFieldH) * std::sin (t) * std::cos (t);
    }
}
ObsPath ObsPath::fromStroke (const std::vector<juce::Point<float>>& pts, juce::Point<float>& middle)
{
    ObsPath p;
    if (pts.size() < 3) { middle = pts.empty() ? juce::Point<float> (0.5f, 0.5f) : pts.front(); return p; }
    // its middle (the average of the points)
    juce::Point<float> m;
    for (auto q : pts) m += q;
    m /= (float) pts.size();
    middle = m;
    // along it (and back to the start: a loop), in the field's own proportions
    std::vector<juce::Point<float>> loop (pts);
    loop.push_back (pts.front());
    std::vector<float> at (loop.size(), 0.f);
    for (size_t i = 1; i < loop.size(); ++i)
        at[i] = at[i - 1] + std::hypot ((loop[i].x - loop[i - 1].x) * kFieldW, (loop[i].y - loop[i - 1].y) * kFieldH);
    const float len = at.back();
    if (len < 1.0e-4f) return p;
    size_t j = 1;
    for (int k = 0; k < kPoints; ++k)
    {
        const float want = len * (float) k / (float) kPoints;
        while (j < loop.size() - 1 && at[j] < want) ++j;
        const float seg = std::max (1.0e-6f, at[j] - at[j - 1]), f = juce::jlimit (0.f, 1.f, (want - at[j - 1]) / seg);
        const auto q = loop[j - 1] + (loop[j] - loop[j - 1]) * f;
        p.x[(size_t) k] = q.x - m.x; p.y[(size_t) k] = q.y - m.y;
    }
    return p;
}
juce::Point<float> ObsPath::at (float lap) const noexcept
{
    float u = (lap - std::floor (lap)) * (float) kPoints;
    const int a = std::min (kPoints - 1, (int) u), b = (a + 1) % kPoints;
    u -= (float) a;
    return { x[(size_t) a] + (x[(size_t) b] - x[(size_t) a]) * u, y[(size_t) a] + (y[(size_t) b] - y[(size_t) a]) * u };
}
juce::String ObsPath::toString() const
{
    juce::String s;
    for (int i = 0; i < kPoints; ++i) s << juce::String (x[(size_t) i], 4) << "," << juce::String (y[(size_t) i], 4) << (i + 1 < kPoints ? " " : "");
    return s;
}
ObsPath ObsPath::fromString (const juce::String& s)
{
    ObsPath p;
    juce::StringArray pts;
    pts.addTokens (s, " ", "");
    pts.removeEmptyStrings();
    if (pts.size() != kPoints) return p;
    for (int i = 0; i < kPoints; ++i)
    {
        const float a = pts[i].upToFirstOccurrenceOf (",", false, false).getFloatValue(), b = pts[i].fromFirstOccurrenceOf (",", false, false).getFloatValue();
        p.x[(size_t) i] = std::isfinite (a) ? juce::jlimit (-1.f, 1.f, a) : 0.f;
        p.y[(size_t) i] = std::isfinite (b) ? juce::jlimit (-1.f, 1.f, b) : 0.f;
    }
    return p;
}
} // namespace mz
