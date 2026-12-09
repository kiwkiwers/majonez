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
        d.vx = d.vy = 0.f; d.d0 = -1.f; d.w = 0.f; d.crossed = false; d.init = false;
    }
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

void Swarm::step (const SwarmStep& s, int count) noexcept
{
    const float dt = s.dt;
    const float ox = (s.obsX - 0.5f) * kFieldW, oy = (s.obsY - 0.5f) * kFieldH;
    const float reach = (18.f + s.reach * 150.f * 1.4f) / 150.f;
    const float ringR = s.ring * s.b.scale;
    for (int i = 0; i < count; ++i)
    {
        auto& d = n[(size_t) i];
        const float spd = s.speed ? clamp01 (s.speed[i]) : 0.34f, ch = s.chaos ? clamp01 (s.chaos[i]) : 0.26f;
        const float sp = s.speedHz >= 0.f ? s.speedHz * kTwoPi : orbitRate (spd);
        d.th += dt * sp * d.sm * d.dir;
        if (d.th > 1000.f || d.th < -1000.f) d.th = std::fmod (d.th, kTwoPi);
        const float tr = d.rho * s.b.radius (d.th);
        const float tx = std::cos (d.th) * tr, ty = std::sin (d.th) * tr;
        if (! d.init) { d.x = tx; d.y = ty; d.init = true; }
        const float nt = s.time * (0.35f + sp) + d.ph;
        const float fx = std::sin (nt * 1.7f) + std::sin (nt * 0.73f + d.ph * 1.3f) * 0.8f;
        const float fy = std::cos (nt * 1.37f + d.ph) + std::sin (nt * 0.91f - d.ph) * 0.8f;
        const float k = 26.f * (1.f - ch);
        const float push = ch * 2.8f * (0.25f + sp);
        d.vx += ((tx - d.x) * k + fx * push) * dt;
        d.vy += ((ty - d.y) * k + fy * push) * dt;
        const float damp = std::exp (-dt * (3.f + 7.f * (1.f - ch)));
        d.vx *= damp; d.vy *= damp;
        d.x += d.vx * dt; d.y += d.vy * dt;
        // inside the Boundary: pushed back to its edge, bouncing off it
        const float r = std::hypot (d.x, d.y);
        if (r > 1e-6f)
        {
            const float rb = s.b.radius (std::atan2 (d.y, d.x)) * 0.985f;
            if (r > rb)
            {
                const float ux = d.x / r, uy = d.y / r;
                d.x = ux * rb; d.y = uy * rb;
                const float vr = d.vx * ux + d.vy * uy;
                if (vr > 0.f) { d.vx -= 1.8f * vr * ux; d.vy -= 1.8f * vr * uy; }
            }
        }
        if (! std::isfinite (d.x) || ! std::isfinite (d.y)) { d.x = tx; d.y = ty; d.vx = d.vy = 0.f; }
        const float dist = std::hypot (d.x, d.y);
        d.crossed = d.d0 >= 0.f && (d.d0 - ringR) * (dist - ringR) < 0.f;
        d.d0 = dist;
        const float od = std::hypot (d.x - ox, d.y - oy);
        const float w = std::max (0.f, 1.f - od / reach);
        d.w = w * w * (3.f - 2.f * w);
    }
}
} // namespace mz
