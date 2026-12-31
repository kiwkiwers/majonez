// majonez: one voice. A swarm of nodes, each a wavetable oscillator with its own fm, network coupling, fold and filter,
// plus the anchor (a steady node right on the note). Motion and modulation move every control block (kCtl samples);
// the audio runs four nodes at a time (SSE).
#pragma once
#include "Defs.h"
#include "Mod.h"
#include "Swarm.h"
#include "SamplePlayer.h"
#include <memory>

namespace mz
{
class WaveTable;
}
namespace mz
{
class RainHub;

// what every voice needs for one control block (filled once per block by the synth)
struct BlockCtx
{
    const float* norm = nullptr;          // knob values 0..1 [kNumParams]
    const LinkSet* links = nullptr;
    const WaveTable* table = nullptr;     // the wavetable the nodes read
    const WaveTable* table2 = nullptr;    // ... and the second one, for those that lean to it
    const float* gsrc = nullptr;          // global sources [kSrcSlots] (lfos: the free-running waves)
    SampleRegion smp;                     // the recording, and where it loops
    float srBase = 48000.f, srInt = 48000.f;
    int os = 1;                           // node audio runs at srBase * os
    int over = 4;                         // fm and fold may run up to this many times faster than that, where they need it (1, 2, 4)
    int m = kCtl;                         // samples (at srBase) in this block, at most kCtl
    float dt = 0.f;                       // seconds per control block
    double time = 0.0;                    // engine seconds
    float spinA = 0.f;                    // the shared Boundary angle (new voices start from it)
    float speedHz = -1.f, spinHz = 0.f;   // tempo sync (< 0 / 0: off)
    float obsDX = 0.f, obsDY = 0.f;       // the Observer's own movement (knob units, on top of x and y)
    float beamHalf = kPi, beamDir = 0.f;  // its beam: half its width (pi: round) and where it points (field angle)
    std::array<bool, 2> place { { false, false } };       // sends by place: send A, send B hear the nodes near their markers
    std::array<float, 2> markX {}, markY {};             // ... where (field units)
    bool spinSync = false;
    int nodes = 32, snap = 1, root = 0, netMode = 0, octave = 0;
    uint32_t intervals = kHarmonicIntervals;
    bool tuneSteps = false, ratioSteps = false, posSteps = false;
    bool fmFirst = false, netFirst = false, ringFirst = false, driveFirst = false;   // fm, and fm, ring and drive between neighbours, as sounds from before had them
    int startBy = 0;                      // node start: which nodes come in first (0 low, 1 high, 2 near, 3 far, 4 by chance, 5 as drawn)
    int refKind = 0, stone = 2;           // refract: which kind (Refract), which stone
    bool refNear = true;                  // ... only near the Observer
    float soapPh = 0.f;                   // soap: where its sweep is (0..1)
    int hitsFrom = 0;                     // 1 the walls, 2 the rhythm lanes
    bool seeStep = true;                  // sees: the Observer takes in the swarm afresh (all the time: every block)
    std::array<float, 4> laneHit {};      // rhythm lanes: a step falls in this block (its strength: 0.7 a hit, 1 an accent)
    std::array<int, 4> laneBand {};
    float salaDepth = 0.f;                // sala: how far back the nodes away from the Observer go (0: no split)
    // rytmikon: the beat (song beats; free-running while the song is stopped), the lowest note held, its pulse
    double beat = 0.0;
    float bpm = 120.f, rytmRef = 60.f, rytmDiv = 1.f;
    bool rytmOn = false, rytmPure = true, rytmFold = true;
    // poly legato (after świeżo)
    float legXfade = 0.05f, legRelFade = 1.f, legAtkFade = 1.f, legNode = 0.5f, legWindow = 0.06f;
    uint16_t scaleMask = 0xfff;
    int fType = 0, fSub = 0;              // sst filter type / subtype
    int fMode = 0;                        // 0 lp 1 bp 2 hp 3 notch 4 comb 5 formant (formant is majonez's own)
    int fQuant = 0;                       // cutoff on: 0 anywhere, 1 notes, 2 the scale
    int path = 0;
    bool trig = false;
    int trigDiv = 0;                      // trigger sync: 0 free, else waits for the grid
    bool gridStep = false;                // a step of the trigger grid falls in this block
    // the sequencer: where the shared one is (steps, 0..len), how far it moves in this block, how it reads
    float seqPos = 0.f, seqInc = 0.f, seqGlide = 0.f;
    int seqLen = 8, seqShift = 1;
    bool seqRetrig = false;
    float driftHz = 1.f, driftSmooth = 1.f;
    float velsens = 0.7f;
    float glide = 0.f;                    // seconds
    std::array<int, kNumLFOs> lfoShape {};
    std::array<bool, kNumLFOs> lfoRetrig {};
    std::array<float, kNumLFOs> lfoInc {};   // cycles per control block (from the rate or the sync)
    RainHub* rain = nullptr;
};

// what the editor shows of one voice
struct VoiceView
{
    int note = -1, nodes = 0;
    float amp = 0.f, env2 = 0.f, env3 = 0.f, fenv = 0.f, vel = 0.f, age = 0.f, relAge = 0.f, fmFade = 1.f;     // (fmFade: how much of its fm it has now)
    int stage = 0;
    bool released = false;
    std::array<float, kMaxNodes> x {}, y {}, w {}, hit {}, pos {}, pitch {}, cut {}, level {}, drift {}, nseq {}, smp {};   // smp: where in the recording (below 0: nowhere)
    std::array<float, kMaxNodes> alive {};   // how much of it there is: 0 before it comes in, 1, and down as it dies away
    std::array<float, kMaxNodes> rush {}, flight {}, spring {};       // how it flies; how far its spring has it off its pitch (semitones)
    // refract: the kind (-1: nothing is split), how far each node is split, where its twin is, the twin's pitch from the note, and
    // how bright it is now (pool: how much its overtone rings; soap: where the sweep is; mirrors: its first copy's glow)
    int refKind = -1;
    std::array<float, kMaxNodes> split {}, tx {}, ty {}, tpitch {}, glow {};
    std::array<std::array<float, kMaxNodes>, kGlints> gx {}, gy {}, glint {};      // mirrors: where the copies are, how bright
    float spinA = 0.f, shape = 0.f, scale = 1.f, warp = 0.f, warpT = 0.f;
    bool open = false;                    // no Boundary: the whole field
};

struct Env
{
    float v = 0.f; int stage = 0;          // 0 idle, 1 attack, 2 decay / sustain, 3 release
    void on() noexcept { stage = 1; }
    void off() noexcept { if (stage != 0) stage = 3; }
    float step (float dt, float a, float d, float s, float r) noexcept;
};

class Voice
{
public:
    Voice();
    ~Voice();
    void prepare (float srInt);
    struct Start
    {
        int note = 60; float vel = 0.8f; int noteId = -1;
        bool legato = false;            // keep the swarm and the envelopes going (mono / legato)
        bool carryOn = false;           // ... and the recording where it is (poly legato)
        float fromPitch = -1.f;         // glide from here (semitones), < 0: no glide
        uint32_t seed = 1;
        long long order = 0;
    };
    void start (const Start& s, const BlockCtx& c) noexcept;
    void release (float liftVel) noexcept;
    void kill() noexcept;
    void setExpression (float bendSemis, float bendN, float press, float slide) noexcept { bend = bendSemis; bendNorm = bendN; pressure = press; slideV = slide; }
    struct Expression { float bend = 0.f, bendN = 0.f, press = 0.f, slide = 0.f; };
    Expression expression() const noexcept { return { bend, bendNorm, pressure, slideV }; }
    void setExpression (const Expression& e) noexcept { bend = e.bend; bendNorm = e.bendN; pressure = e.press; slideV = e.slide; }
    bool isActive() const noexcept { return active; }
    bool isReleased() const noexcept { return released; }
    int noteNumber() const noexcept { return note; }
    int id() const noexcept { return noteId; }
    void forgetId() noexcept { noteId = -1; }       // a ringing tail whose key was pressed again: the new note owns the id
    long long order() const noexcept { return ord; }
    bool swarmCentre (float& x, float& y) const noexcept;    // the middle of its swarm, as heard (field units)
    bool nodeAt (int i, float& x, float& y) const noexcept;  // where node i is seen (field units)
    int nodeCount() const noexcept { return nodesNow; }
    void copySwarmFrom (const Voice& o) noexcept { sw = o.sw; }                          // one swarm for the whole chord
    void kickSwarm (float amount) noexcept { if (active && nodesNow > 0) sw.kick (amount, nodesNow); }
    float level() const noexcept { return entering ? loudest() : amp.v; }
    // for what every note shares (the effects, the sends): this note's sources as one value each. Per note: as they
    // are; per node: the swarm as a whole (how much the Observer hears on average, where its centre is, node 1's drift
    // and sequencer step)
    void forEffects (float* g) const noexcept;
    float env2Now() const noexcept { return env2.v; }
    float env3Now() const noexcept { return env3.v; }
    float hitActivity() const noexcept;        // how much hitting is going on (rises with each hit, falls with the decay)
    float velocity() const noexcept { return vel; }
    float pressureNow() const noexcept { return pressure; }
    float slideNow() const noexcept { return slideV; }
    float pitchNow() const noexcept { return pitch; }
    void retarget (int newNote, float vel, int newId, bool retrigger) noexcept;   // mono / legato: the same voice, a new note
    // poly legato: can a new note take over from this one (held, or let go within the window, not taken over yet)
    bool connectable (float windowSec) const noexcept;
    // poly legato: this new note takes over from old: no attack, the old one's swarm, its pitch (glide) or bent toward it
    void connectFrom (Voice& old, bool bendStyle, float timeSec, float xfadeSec, float bendSemis, float relFade, float window) noexcept;
    float glideFor() const noexcept { return legGlide; }
    void jumpPitch() noexcept { pitch = pitchTarget; }

    // one control block: adds m * os samples to outL / outR (at the internal rate)
    void render (const BlockCtx& c, float* outL, float* outR, float* farL = nullptr, float* farR = nullptr, float* const* place = nullptr) noexcept;   // place: send A, B (left, right)
    float pulse() const noexcept { return pulseNow; }
    float ageNow() const noexcept { return released ? std::max (0.f, age - relAge) : age; }    // how long it has been held
    void fillView (VoiceView& v) const noexcept;
    // every node's value of every per-node control (knob units), for the node lane
    void fillLaneValues (std::array<std::array<float, kMaxNodes>, kNodeTargets>& dst) const noexcept;
    float seqValue() const noexcept { return seqNow; }
    float seqPosition() const noexcept { return seqPh; }
private:
    struct Lanes;
    std::unique_ptr<Lanes> L;
    Swarm sw;
    Env amp, env2, env3, fenv;
    std::array<Env, kMaxNodes> fenvN {};              // the filter's envelope, one a node: with hits on, each hit starts it
    std::array<float, kMaxNodes> fenvHit {};         // ... as strong as the hit
    // node start: the nodes come in one after another, each with the note's envelope of its own from there (entering);
    // since: how long ago the note began; turnAt: where in the line each is (0 first .. 1 last)
    bool entering = false, enterAgain = false, placed = false;
    float since = 0.f;
    std::array<Env, kMaxNodes> ampN {};
    std::array<bool, kMaxNodes> entered {};
    std::array<float, kMaxNodes> turnAt {};
    // node length: what is left of each node (lifeUp: it was hit or played again, and rises back)
    std::array<float, kMaxNodes> life {};
    std::array<bool, kMaxNodes> lifeUp {};
    void placeNodes (const BlockCtx& c, int N) noexcept;
    bool sounding() const noexcept;                   // (entering: is any of them still in its envelope)
    float loudest() const noexcept;
    // refract. A split node's twin has a place of its own; where it is a whole voice of the node (stones, prism) it runs in a
    // lane of its own, one of those from kTwin0 on, taken as the node splits and given back once it is whole again. The
    // pool's and the mirrors' twins are pure tones: up to kGlints of them a node, in a bank of their own
    struct Twin
    {
        float psi = -1.f, x = 0.f, y = 0.f, od = -1.f, vr = 0.f, held = 0.f, heard = 0.f;     // which way it is, where, what the Observer hears
        float ph = 0.f, at = 0.f, up = 0.f, glow = 0.f, semi = 0.f;                           // pool: its note's phase, which overtone it is near; mirrors: octaves up
        std::array<float, 2> part { { 0.f, 0.f } };
        bool there = false;
    };
    struct Copy { float od = -1.f, vr = 0.f, held = 0.f, heard = 0.f, amt = 0.f, flick = 1.f, x = 0.f, y = 0.f, lit = 0.f; };
    std::array<Twin, kMaxNodes> twin {};
    std::array<std::array<Copy, kGlints>, kMaxNodes> copies {};
    std::array<float, kMaxNodes> split {};            // how far each node is split now (0..1)
    std::array<int8_t, kMaxNodes> slotOf {}, nodeOf {};      // node -> its twin's lane (from kTwin0), and back (-1: none)
    std::array<bool, kMaxNodes> newSlot {}, leaving {}, glinting {};
    int refNow = -1, twinGroups = 0;
    bool refOn = false;                               // some node is split (or about to be)
    void unsplit() noexcept;                          // all of them whole, at once (a new note)
    void splitNodes (const BlockCtx& c, int N, float dist, float turn, bool combOn) noexcept;
    void takeSlot (int node, bool combOn) noexcept;
    void freeSlot (int node) noexcept;
    struct NodeOut { float semi = 60.f, dop = 0.f, off = 0.f, gain = 0.f, pan = 0.f; };       // a node's pitch without its doppler, that, its place in the chord, its level
    void shine (const BlockCtx& c, int N, const NodeOut* out, float level, float focus, float width, float up, float down, float twinkle, float overtones) noexcept;
    // spring: each node's pitch on a spring of its own: how far out it is (-1..1 of a full knock), how fast it moves
    std::array<float, kMaxNodes> sprP {}, sprV {};
    bool springs = false, knockAll = false;           // some node has one; a new note is about to knock them all
    void knock (int i, float hard, bool atOnce) noexcept;
    std::array<float, kMaxNodes> tuned {};            // pull: how far each node is moved into tune (semitones)
    float fmNow = 1.f;                                // how much of its fm the note has now
    float fmZ = 1.f;                                  // the fm's fade: 1 as the note starts, going to 0; with hits on, one a node
    std::array<float, kMaxNodes> fmZN {};
    SamplePlayer player;                             // the recording
    bool smpAgain = false, blending = false;         // start it over; some of it is heard (or still fading)
    int histAt = 0;
    // evenness: nodes near one pitch add up or cancel by the luck of where each cycle starts, so the same key came out
    // louder one time and softer the next. What the nodes would make without that luck, against what they made, since the
    // note began (then over the last second or so): the note's level is brought to the first, slowly enough that the
    // beating you hear as movement stays
    float evenE = 0.f, evenA = 0.f, evenT = 0.f, evenG = 1.f, evenKeep = 1.f;
    std::array<float, kNumLFOs> lfoPh {}, lfoHold {}, lfoPrev {};
    std::array<float, kMaxNodes> hit {}, hitAtt {}, hitTop {};
    std::array<float, kMaxNodes> held {}, heard {};   // what the Observer took in (sees), and as each node fades in and out of it
    std::array<float, kMaxNodes> spd {}, chs {};
    std::array<bool, kMaxNodes> pending {};          // crossed the ring, waiting for the grid (trigger sync)
    std::array<float, kMaxNodes> driftV {}, nseqV {};
    // per-node targets, knob units 0..1: [target][node]
    std::array<std::array<float, kMaxLanes>, kNodeTargets> nv {};
    float seqPh = 0.f, seqNow = 0.f;                 // this note's own sequencer (retrigger)
    uint32_t seedNow = 1;
    bool active = false, released = false, fresh = false;
    bool jump = false;      // the first block of a note from silence: settings start where they belong (a stolen voice glides from where it was)
    int note = 60, noteId = -1, nodesNow = 0, laneCount = 0, block = 0;
    long long ord = 0;
    float vel = 0.8f, lift = 0.f, noteRnd = 0.f, bend = 0.f, bendNorm = 0.f, pressure = 0.f, slideV = 0.f;
    float pitch = 60.f, pitchTarget = 60.f;
    float spinA = 0.f, gainNorm = 0.f, ampPrev = 0.f, age = 0.f, relAge = 0.f;
    float dcL = 0.f, dcR = 0.f, dcXL = 0.f, dcXR = 0.f;
    int lastFType = -1, lastFSub = -1;
    float hitGain = 1.6f;
    int cap = -1;
    // poly legato: the new note's fade-in and glide; the old one's fade-out, its bend, its clocks
    float legAttack = -1.f, legRelease = -1.f, legGlide = -1.f, legBendBack = 0.f;
    float handedFor = -1.f, legDuck = 1.f, legDuckTarget = 1.f, legLetGo = -1.f, legWin = 0.06f;
    float legFadeIn (const BlockCtx& c) const noexcept;
    float pulseNow = 0.f;                            // rytmikon: this note's pulse (0..1)
    float rytmPulse (const BlockCtx& c, float len) const noexcept;
    SwarmShape shapeNow;
    float impactPending = 0.f;
    float noteOffset (int i, float up, float down, float w, float tune, const BlockCtx& c) const noexcept;
    float lfoValue (int l, float ph, int shape) noexcept;
    void strike (int i, float top, bool hitsOn) noexcept;
    void settle (int lanes, const WaveTable& wt, const WaveTable& wt2, bool fmFirst) noexcept;
    void evenOut (float alone, float together, float dt) noexcept;
    void setFormant (int i, float cut01, float res01, float ktMul, bool jumpNow, float invNS, float srInt) noexcept;
};
} // namespace mz
