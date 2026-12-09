// majonez: how the nodes move. Distances are in units of the Boundary's full radius (scale 1 = radius 1); the
// field the editor draws is kFieldW x kFieldH of these units, centred on the Boundary.
#pragma once
#include "Defs.h"

namespace mz
{
constexpr float kFieldW = 568.f / 150.f, kFieldH = 330.f / 150.f;

struct Node
{
    float th = 0.f, rho = 0.5f, sm = 1.f, dir = 1.f, ph = 0.f;     // the orbit it follows
    float x = 0.f, y = 0.f, vx = 0.f, vy = 0.f;                     // where it is
    float d0 = -1.f;                                                  // its distance from the centre last step
    float w = 0.f;                                                    // the field: how close to the Observer (0..1)
    float rnd = 0.f, det = 0.f, phase0 = 0.f;                         // its own random values (-1..1), start phase (0..1)
    bool crossed = false;                                             // it crossed the trigger ring this step
    bool init = false;
};

struct SwarmShape
{
    float shape = 0.55f, scale = 0.86f, spinA = 0.f, warp = 0.24f, t = 0.f;
    float radius (float th) const noexcept;                            // the Boundary at angle th
};

struct SwarmStep
{
    SwarmShape b;
    float obsX = 0.64f, obsY = 0.4f, reach = 0.42f, ring = 0.56f;      // knob values (0..1)
    const float* speed = nullptr;                                     // per node, 0..1 (knob units)
    const float* chaos = nullptr;
    float speedHz = -1.f;                                             // tempo sync: orbits per second (< 0: the speed knob)
    float dt = 0.f, time = 0.f;
};

struct Swarm
{
    std::array<Node, kMaxNodes> n;
    void init (uint32_t seed) noexcept;                               // a fresh swarm (positions placed on the first step)
    void step (const SwarmStep& s, int count) noexcept;
    void kick (float amount, int count) noexcept;                     // impact: outwards
    static float orbitRate (float speed) noexcept { return 0.06f + 2.2f * speed * speed; }
};
} // namespace mz
