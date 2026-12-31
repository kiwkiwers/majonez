// majonez: how the nodes move. Distances are in units of the Boundary's full radius (scale 1 = radius 1); the
// field the editor draws is kFieldW x kFieldH of these units, centred on the Boundary.
#pragma once
#include "Defs.h"

namespace mz
{
constexpr float kFieldW = 568.f / 150.f, kFieldH = 330.f / 150.f;

struct Node
{
    float th = 0.f, rho = 0.5f, sm = 1.f, dir = 1.f, ph = 0.f;     // the path it follows
    float x = 0.f, y = 0.f, vx = 0.f, vy = 0.f;                     // where it is
    float tx = 0.f, ty = 0.f;                                         // where its path wanted it last step
    float sx = 0.f, sy = 0.f;                                         // where it is seen (strobe holds this still)
    float d0 = -1.f;                                                  // its distance from the centre last step
    float od = -1.f, vr = 0.f;                                        // its distance from the Observer, and how fast that grows
    float lx = 0.f, ly = 0.f, fly = -1.f;                             // where it was seen last, and how fast it goes (-1: not known yet)
    float w = 0.f;                                                    // the field: how close to the Observer (0..1)
    float rnd = 0.f, det = 0.f, phase0 = 0.f;                         // its own random values (-1..1), start phase (0..1)
    bool wall = false;                                                // it bounced off the Boundary this step
    float wallGap = 0.f;                                              // (no second wall hit for a moment)
    float corner = -1.f;                                              // which of the Boundary's corners it is past (turning)
    float spinSeen = 0.f;
    bool init = false;
};

struct SwarmShape
{
    float shape = 0.55f, scale = 0.86f, spinA = 0.f, warp = 0.24f, t = 0.f;
    bool open = false;                                                 // no Boundary: the whole field (its edges the walls)
    float radius (float th) const noexcept;                            // the Boundary at angle th
    float halfX() const noexcept { return open ? kFieldW * 0.5f * kOpenEdge : std::max (0.2f, scale); }   // how far out a node can be
    float halfY() const noexcept { return open ? kFieldH * 0.5f * kOpenEdge : std::max (0.2f, scale); }
    static constexpr float kOpenEdge = 0.94f;
};

struct SwarmStep
{
    SwarmShape b;
    float obsX = 0.64f, obsY = 0.4f, reach = 0.42f;                   // knob values (0..1)
    float beamHalf = kPi, beamDir = 0.f;                              // the Observer's beam (half width; pi: round)
    const float* speed = nullptr;                                     // per node, 0..1 (knob units)
    const float* chaos = nullptr;
    float speedHz = -1.f;                                             // tempo sync: orbits per second (< 0: the speed knob)
    int path = 0;                                                     // 0 orbit, 1 figure 8, 2 spiral, 3 swing, 4 wander
    float orbit = 0.f;                                                // -1..1: how many turn the same way
    float scatter = 1.f;                                              // 0..1: one ring .. spread out
    float gravity = 0.f;                                              // -1..1: towards the Observer / away
    float repel = 0.f;                                                // 0..1
    float strobe = 0.f;                                               // seconds the nodes are seen holding still (0: off)
    float dt = 0.f, time = 0.f;
};

struct Swarm
{
    std::array<Node, kMaxNodes> n;
    std::array<int, kMaxNodes> nb {};                                 // each node's nearest neighbour (the network, repel)
    void init (uint32_t seed) noexcept;                               // a fresh swarm (positions placed on the first step)
    void step (const SwarmStep& s, int count) noexcept;
    void kick (float amount, int count) noexcept;                     // impact: outwards
    void findNeighbours (int count) noexcept;
    // how much the Observer hears of a place, as of the last step (0..1), and how far from it that is
    float hears (float x, float y, float& dist) const noexcept;
    float obsX() const noexcept { return ox; }
    float obsY() const noexcept { return oy; }
    static float orbitRate (float speed) noexcept { return 0.06f + 2.2f * speed * speed; }
private:
    int steps = 0;
    float strobeT = 0.f;
    float ox = 0.f, oy = 0.f, reach = 0.7f, beamHalf = kPi, beamDir = 0.f;     // the Observer, as of the last step
};
} // namespace mz
