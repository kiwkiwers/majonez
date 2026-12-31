#include "Swarm.h"

namespace mz
{
namespace
{
inline float wrapAngle (float a, float seg) noexcept { float x = std::fmod (a, seg); return x < 0.f ? x + seg : x; }
inline float poly (float a, int n) noexcept
{
    const float seg = kTwoPi / (float) n;
    const float x = wrapAngle (a, seg) - seg * 0.5f;
    return std::cos (kPi / (float) n) / std::cos (x);
}
inline float star (float a) noexcept
{
    const float seg = kTwoPi / 5.f;
    const float x = wrapAngle (a, seg) / seg;
    return 0.55f + 0.45f * std::abs (x - 0.5f) * 2.f;
}
inline float one (int k, float a) noexcept { return k == 0 ? 1.f : (k == 1 ? poly (a, 3) : (k == 2 ? poly (a, 4) : star (a))); }

// the prototype's random numbers (mulberry32), so a seed gives the same swarm as there
struct M32
{
    uint32_t s;
    float operator()() noexcept
    {
        s += 0x6D2B79F5u;
        uint32_t t = s;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return (float) ((t ^ (t >> 14)) >> 8) * (1.f / 16777216.f);
    }
};
} // namespace

float SwarmShape::radius (float th) const noexcept
{
    if (open)
    {
        // the field's own edges (a little in from them)
        const float c = std::abs (std::cos (th)), sn = std::abs (std::sin (th));
        return std::min (c > 1e-6f ? halfX() / c : 1e9f, sn > 1e-6f ? halfY() / sn : 1e9f);
    }
    const float s = clampf (shape, 0.f, 3.f);
    const int i = std::min (2, (int) s);
    const float f = s - (float) i, a = th - spinA;
    float r = one (i, a) * (1.f - f) + one (i + 1, a) * f;
    r *= 1.f + warp * 0.2f * std::sin (3.f * a + t * 1.1f) * std::sin (2.f * a - t * 0.63f);
    return r * scale;
}

void Swarm::init (uint32_t seed) noexcept
{
    M32 r { seed };
    for (int i = 0; i < kMaxNodes; ++i)
    {
        auto& d = n[(size_t) i];
        d.th = r() * kTwoPi;
        d.rho = 0.16f + 0.8f * std::fmod ((float) i * 0.61803f + r() * 0.15f, 1.f);
        d.sm = 0.55f + 0.9f * r();
        d.dir = r() < 0.5f ? -1.f : 1.f;
        d.ph = r() * 100.f;
        d.rnd = r() * 2.f - 1.f;
        d.det = r() * 2.f - 1.f;
        d.phase0 = r();
        d.vx = d.vy = 0.f; d.tx = d.ty = 0.f; d.d0 = -1.f; d.od = -1.f; d.vr = 0.f; d.fly = -1.f; d.w = 0.f; d.wall = false; d.wallGap = 0.f; d.corner = -1.f; d.spinSeen = 0.f; d.init = false;
        nb[(size_t) i] = i;
    }
    steps = 0;
    strobeT = 0.f;
}

void Swarm::kick (float amount, int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        auto& d = n[(size_t) i];
        const float r = std::hypot (d.x, d.y);
        const float ux = r > 1e-4f ? d.x / r : std::cos (d.th), uy = r > 1e-4f ? d.y / r : std::sin (d.th);
        const float k = amount * (0.6f + 0.8f * std::abs (d.rnd));
        d.vx += ux * k; d.vy += uy * k;
    }
}

void Swarm::findNeighbours (int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        float best = 1e9f; int bi = i;
        const float xi = n[(size_t) i].x, yi = n[(size_t) i].y;
        for (int j = 0; j < count; ++j)
        {
            if (j == i) continue;
            const float dx = n[(size_t) j].x - xi, dy = n[(size_t) j].y - yi, d = dx * dx + dy * dy;
            if (d < best) { best = d; bi = j; }
        }
        nb[(size_t) i] = bi;
    }
}

float Swarm::hears (float x, float y, float& od) const noexcept
{
    od = std::hypot (x - ox, y - oy);
    const float in01 = std::max (0.f, 1.f - od / reach);
    float w = in01 * in01 * (3.f - 2.f * in01);
    // a beam: only the nodes in its direction are heard (and the few right at the Observer)
    if (beamHalf < kPi - 1.0e-3f && w > 0.f)
    {
        float df = std::atan2 (y - oy, x - ox) - beamDir;
        df -= kTwoPi * std::floor ((df + kPi) / kTwoPi);
        constexpr float soft = 0.22f;
        const float in = clamp01 ((beamHalf + soft - std::abs (df)) / (2.f * soft));
        const float core = clamp01 (2.f - od / (0.06f * reach + 0.02f));
        w *= std::max (in * in * (3.f - 2.f * in), core);
    }
    return w;
}

void Swarm::step (const SwarmStep& s, int count) noexcept
{
    const float dt = s.dt;
    ox = (s.obsX - 0.5f) * kFieldW; oy = (s.obsY - 0.5f) * kFieldH;
    reach = (18.f + s.reach * 150.f * 1.4f) / 150.f;
    beamHalf = s.beamHalf; beamDir = s.beamDir;
    // strobe: the nodes are seen (heard) where they were at the last frame
    bool frame = true;
    if (s.strobe > 0.f)
    {
        strobeT += dt;
        if (strobeT >= s.strobe) strobeT = std::fmod (strobeT, s.strobe);
        else frame = false;
    }
    for (int i = 0; i < count; ++i)
    {
        auto& d = n[(size_t) i];
        const float spd = s.speed ? clamp01 (s.speed[i]) : 0.34f, ch = s.chaos ? clamp01 (s.chaos[i]) : 0.26f;
        const float sp = s.speedHz >= 0.f ? s.speedHz * kTwoPi : orbitRate (spd);
        // which way it turns: orbit swings more and more of the nodes one way
        const float own = (d.rnd + 1.f) * 0.5f;
        const float dir = std::abs (s.orbit) > own ? (s.orbit > 0.f ? 1.f : -1.f) : d.dir;
        d.th += dt * sp * d.sm * dir;
        if (d.th > 1000.f || d.th < -1000.f) d.th = std::fmod (d.th, kTwoPi);
        // where its path wants it now
        const float rho = 0.56f + (d.rho - 0.56f) * clamp01 (s.scatter);
        float tx, ty;
        switch (s.path)
        {
            case 1:     // figure 8, each turned its own way
            {
                const float fx = std::cos (d.th), fy = std::sin (2.f * d.th) * 0.6f;
                const float q = std::fmod (d.ph, kTwoPi), cq = std::cos (q), sq = std::sin (q);
                const float rx = fx * cq - fy * sq, ry = fx * sq + fy * cq;
                const float r = rho * s.b.radius (std::atan2 (ry, rx));
                tx = rx * r; ty = ry * r;
                break;
            }
            case 2:     // spiral: breathing in and out as it goes round
            {
                const float tr = rho * (0.25f + 0.75f * (0.5f + 0.5f * std::sin (d.th * 0.5f + d.ph))) * s.b.radius (d.th);
                tx = std::cos (d.th) * tr; ty = std::sin (d.th) * tr;
                break;
            }
            case 3:     // swing: back and forth through the middle, along its own line
            {
                const float ax = std::fmod (d.ph, kTwoPi), sw = std::sin (d.th);
                const float r = rho * s.b.radius (sw >= 0.f ? ax : ax + kPi);
                tx = std::cos (ax) * sw * r; ty = std::sin (ax) * sw * r;
                break;
            }
            case 4:     // wander: drifting from place to place
            {
                const float tt = s.time * (0.12f + 0.5f * sp * d.sm);
                const float a = d.ph + 2.1f * std::sin (tt * 0.31f + d.ph) + 1.3f * std::sin (tt * 0.17f + d.ph * 2.3f);
                const float tr = rho * (0.55f + 0.45f * std::sin (tt * 0.23f + d.ph * 0.7f)) * s.b.radius (a);
                tx = std::cos (a) * tr; ty = std::sin (a) * tr;
                break;
            }
            default:    // orbit
            {
                const float tr = rho * s.b.radius (d.th);
                tx = std::cos (d.th) * tr; ty = std::sin (d.th) * tr;
                break;
            }
        }
        if (! d.init) { d.x = d.sx = d.tx = tx; d.y = d.sy = d.ty = ty; d.init = true; }
        // how fast the path itself moves: the node is damped towards that, not towards standing still, so it keeps
        // up with a fast (tempo-synced) orbit instead of falling in towards the middle
        float pvx = dt > 0.f ? (tx - d.tx) / dt : 0.f, pvy = dt > 0.f ? (ty - d.ty) / dt : 0.f;
        const float pv = std::hypot (pvx, pvy);
        if (pv > 40.f) { pvx *= 40.f / pv; pvy *= 40.f / pv; }      // (a jump of the path is not a speed)
        d.tx = tx; d.ty = ty;
        const float nt = s.time * (0.35f + sp) + d.ph;
        const float fx = std::sin (nt * 1.7f) + std::sin (nt * 0.73f + d.ph * 1.3f) * 0.8f;
        const float fy = std::cos (nt * 1.37f + d.ph) + std::sin (nt * 0.91f - d.ph) * 0.8f;
        const float k = 26.f * (1.f - ch);
        const float push = ch * 2.8f * (0.25f + sp);
        float ax = (tx - d.x) * k + fx * push;
        float ay = (ty - d.y) * k + fy * push;
        // gravity: the Observer pulls them in (or pushes them off), gently near it
        if (s.gravity != 0.f)
        {
            const float gx = ox - d.x, gy = oy - d.y, gd = std::hypot (gx, gy) + 1e-3f;
            const float g = s.gravity * 13.f * std::min (1.f, gd * 1.6f) / gd;
            ax += gx * g; ay += gy * g;
        }
        // repel: away from its nearest neighbour
        if (s.repel > 0.f && count > 1)
        {
            const auto& o = n[(size_t) nb[(size_t) i]];
            const float rx = d.x - o.x, ry = d.y - o.y, r2 = rx * rx + ry * ry + 0.004f;
            const float f = s.repel * 0.9f / r2;
            ax += rx * f; ay += ry * f;
        }
        d.vx += ax * dt;
        d.vy += ay * dt;
        // (the faster its path turns, the tighter it rides it: a slow path leaves kicks and chaos room to play)
        const float damp = std::exp (-dt * (3.f + 7.f * (1.f - ch) + 2.f * sp * d.sm * (1.f - 0.7f * ch)));
        const float follow = 1.f - ch * 0.6f;
        d.vx = pvx * follow + (d.vx - pvx * follow) * damp;
        d.vy = pvy * follow + (d.vy - pvy * follow) * damp;
        d.x += d.vx * dt; d.y += d.vy * dt;
        // inside the Boundary: pushed back to its edge, bouncing off it
        const float r = std::hypot (d.x, d.y);
        bool bounced = false;
        if (r > 1e-6f)
        {
            const float rb = s.b.radius (std::atan2 (d.y, d.x)) * 0.985f;
            if (r > rb)
            {
                const float ux = d.x / r, uy = d.y / r;
                d.x = ux * rb; d.y = uy * rb;
                const float vr = d.vx * ux + d.vy * uy;
                if (vr > 0.f) { d.vx -= 1.8f * vr * ux; d.vy -= 1.8f * vr * uy; }
                // a hit if it really ran into it (not just resting against it), and not again straight away
                bounced = vr > 0.05f && d.wallGap <= 0.f;
            }
        }
        // ... or a corner of the turning Boundary sweeps past it (a triangle 3 times a turn, a square 4, a star 5)
        {
            static constexpr int kCorners[] = { 0, 3, 4, 5 };
            const int nc = s.b.open ? 0 : kCorners[juce::jlimit (0, 3, (int) std::lround (s.b.shape))];
            if (nc > 0 && r > 0.3f * s.b.scale)
            {
                float a = (std::atan2 (d.y, d.x) - s.b.spinA) / kTwoPi;
                a -= std::floor (a);
                const float c = std::floor (a * (float) nc);
                if (d.corner >= 0.f && c != d.corner && std::abs (s.b.spinA - d.spinSeen) > 1e-5f) bounced = bounced || d.wallGap <= 0.f;
                d.corner = c;
            }
            else d.corner = -1.f;
            d.spinSeen = s.b.spinA;
        }
        d.wallGap -= dt;
        if (bounced) d.wallGap = 0.06f;
        d.wall = bounced;
        if (! std::isfinite (d.x) || ! std::isfinite (d.y) || ! std::isfinite (d.vx) || ! std::isfinite (d.vy)) { d.x = d.tx = tx; d.y = d.ty = ty; d.vx = d.vy = 0.f; }
        if (frame) { d.sx = d.x; d.sy = d.y; }
        // what the rest hears: where it is seen
        const float dist = std::hypot (d.sx, d.sy);
        d.d0 = dist;
        float od;
        const float w = hears (d.sx, d.sy, od);
        if (d.od >= 0.f && dt > 0.f) d.vr += ((od - d.od) / dt - d.vr) * std::min (1.f, dt * 25.f);
        d.od = od;
        d.w = w;
        if (d.fly < 0.f) d.fly = 0.f;
        else if (dt > 0.f) d.fly += (std::hypot (d.sx - d.lx, d.sy - d.ly) / dt - d.fly) * std::min (1.f, dt * 25.f);
        d.lx = d.sx; d.ly = d.sy;
    }
    if ((steps & 3) == 0) findNeighbours (count);
    ++steps;
}
} // namespace mz
