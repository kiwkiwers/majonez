// majonez: shared constants, parameter indices, modulation sources.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mz
{
constexpr int kMaxNodes = 48;          // nodes in one voice's swarm
constexpr int kTwin0 = 52;             // refract: where the lanes of the twins begin (before: the nodes + the anchor, rounded up to a multiple of 4)
constexpr int kMaxLanes = kTwin0 + kMaxNodes;
constexpr int kGlints = 4;             // refract: at most this many pure tones a node (mirrors)
constexpr int kMaxVoices = 16;
constexpr int kCtl = 32;               // control block: motion, modulation and coefficients move every 32 samples
constexpr int kNumLFOs = 3;
constexpr int kNumMacros = 4;
constexpr int kMaxLinks = 64;
constexpr int kCurvePts = 65;          // a response curve: 65 points from source 0 to 1
constexpr int kSeqSteps = 16;          // the step sequencer's most steps
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

// ---------------------------------------------------------------- effect chains
// main: 6 slots; send A, send B: 3 slots each. Slot k of chain c is slot index kSlotBase[c] + k.
constexpr int kMainSlots = 6, kSendSlots = 3, kNumSlots = kMainSlots + 2 * kSendSlots, kNumChains = 3;
constexpr int kSlotParams = 28;
constexpr int kSlotStride = 2 + kSlotParams;    // type, on, p0 .. p27
constexpr int chainFirstSlot (int chain) noexcept { return chain == 0 ? 0 : (chain == 1 ? kMainSlots : kMainSlots + kSendSlots); }
constexpr int chainSlots (int chain) noexcept { return chain == 0 ? kMainSlots : kSendSlots; }
constexpr int chainOfSlot (int slot) noexcept { return slot < kMainSlots ? 0 : (slot < kMainSlots + kSendSlots ? 1 : 2); }

// ---------------------------------------------------------------- synth parameters (the order is the host's order)
namespace P { enum : int {
    // the field
    Shape, Scale, Spin, Warp, Bound,
    Speed, Chaos, Nodes, Impact, SpeedGrid, SpinGrid,
    Path, Orbit, Scatter, Gravity, Repel, Strobe,           // forces
    ObsX, ObsY, Reach, Focus,
    ObsMove, ObsPace, ObsGrid, ObsFree, Beam, BeamSweep,     // the Observer's own movement and its beam
    PlaceA, PlaceB, MarkAX, MarkAY, MarkBX, MarkBY,         // sends by place: each send hears the nodes near its marker
    Trig, Sees, HitsGrid,          // hits (off, walls, lanes); what the Observer hears, all the time or a step of the grid at a time
    // the one grid: in time, its feel and swing; the controls kept free of it
    InTime, Feel, Swing, SpeedFree, SpinFree, HitsFree,
    // the sound of each node
    Table, Position, Table2, Lean, Snap, Spread, SpreadDn, Octave, Fine, Root, ScaleType,
    Tune, Detune, Doppler, Spring, Level, Pan, Width,
    Fm, Ratio, FmSoft, FmFade, FmFirst,                      // soft: the wave made smoother before it is bent; fade: the fm's own time; the first fm
    Net, NetMode, NetFirst, RingFirst, DriveFirst, Fold, Anchor,   // (the first network fm, ring and drive: how they were before)
    // refract: each node splits in two (how far, in which way, where; the kinds' own controls)
    Refr, RefKind, RefNear, RefDist, RefTurn, PoolHz, Stone, SoapRate, PrismCut, Twinkle,
    // a recording of your own, beside the wave or in its place
    SmpMix, SmpMode, SmpRoot, SmpTune, SmpFine, SmpTrack, SmpStart, SmpEnd, SmpLoop, SmpLoopA, SmpLoopB, SmpFade,
    SmpStagger, SmpSpot, SmpPlace, SmpSpeed, SmpGrain, SmpDensity, SmpJitter,
    FMode, FModel, Cutoff, Res, KeyTrack, Noise, FQuant,
    FEnvAmt, FEnvVel, FEnvA, FEnvD, FEnvS, FEnvR,            // the filter's own envelope
    // envelopes
    Att, Dec, Sus, Rel, NodeAtt, NodeRel, NodeLen, NodeStart, StartBy, VelSens,
    E2A, E2D, E2S, E2R, E3A, E3D, E3S, E3R,
    // lfos
    L1Rate, L1Shape, L1Free, L1Grid, L1Retrig,
    L2Rate, L2Shape, L2Free, L2Grid, L2Retrig,
    L3Rate, L3Shape, L3Free, L3Grid, L3Retrig,
    // the step sequencer, the nodes' own random walk, the follower, two MIDI controllers
    SeqRate, SeqFree, SeqGrid, SeqSteps, SeqGlide, SeqRetrig, SeqShift,
    DriftRate, DriftSmooth,
    FolAtt, FolRel, FolGain,
    CcA, CcB,
    M1, M2, M3, M4,
    // playing
    Voices, Mode, Glide, BendRange, Mpe, SeedLock, SwarmMode,
    TuneSteps, RatioSteps, PosSteps,                         // steps: tune in semitones, fm ratio on simple ratios, position on whole frames
    GlideFinger,                                             // glide only between notes that overlap
    LegStyle, LegTime, LegXfade, LegBend, LegSlope, LegWindow, LegRange, LegRelFade, LegAtkFade, LegNode,   // poly legato (after świeżo)
    RytmOn, RytmDiv, RytmTuning, RytmFold, RytmLen, RytmDepth,   // rytmikon: the chord's ratios as rhythm (after Henry Cowell)
    // out (the last group: global modulation of these happens after the voices)
    SendA, RetA, SendB, RetB, Master, Limiter,
    NumSynth }; }
constexpr int kSlotBase = P::NumSynth;
constexpr int kNumParams = kSlotBase + kNumSlots * kSlotStride;
constexpr int pSlot (int slot, int field) noexcept { return kSlotBase + slot * kSlotStride + field; }   // field: 0 type, 1 on, 2+k param k
constexpr int pSlotP (int slot, int k) noexcept { return pSlot (slot, 2 + k); }
constexpr bool isSlotParam (int p) noexcept { return p >= kSlotBase && p < kNumParams; }
constexpr int slotOfParam (int p) noexcept { return (p - kSlotBase) / kSlotStride; }
constexpr int fieldOfParam (int p) noexcept { return (p - kSlotBase) % kSlotStride; }
constexpr int lfoParam (int lfo, int k) noexcept { return P::L1Rate + lfo * 5 + k; }       // k: 0 rate, 1 shape, 2 free, 3 grid, 4 retrig

// where a modulated parameter takes effect: per node, per voice, or once for everything (effects, sends)
enum class Scope : uint8_t { None, Node, Voice, Global };

// the controls every node has its own value of (in this order: the node lanes, Voice's per-node values)
constexpr int kNodeTargets = 26;
constexpr int kNodeTarget[kNodeTargets] = { P::Speed, P::Chaos, P::Position, P::Spread, P::Fine, P::Fm, P::Ratio, P::Net, P::Fold,
                                            P::Cutoff, P::Res, P::Tune, P::Detune, P::Doppler, P::Level, P::Pan, P::Noise, P::SpreadDn,
                                            P::SmpMix, P::SmpSpot, P::FmSoft, P::Lean, P::NodeLen, P::NodeStart, P::Spring, P::Refr };
namespace NT { enum : int { Speed, Chaos, Pos, Spread, Fine, Fm, Ratio, Net, Fold, Cut, Res, Tune, Detune, Doppler, Level, Pan, Noise, SpreadDn, SmpMix, SmpSpot, FmSoft, Lean, Len, Start, Spring, Refr }; }
// the one grid: the division a control takes when in time (-1: none) and its keep-free switch (-1: none)
inline int gridParamOf (int p) noexcept
{
    if (p == P::Speed) return P::SpeedGrid;
    if (p == P::Spin) return P::SpinGrid;
    if (p == P::SeqRate) return P::SeqGrid;
    if (p == P::ObsPace) return P::ObsGrid;
    for (int l = 0; l < kNumLFOs; ++l) if (p == lfoParam (l, 0)) return lfoParam (l, 3);
    return -1;
}
inline int freeParamOf (int p) noexcept
{
    if (p == P::Speed) return P::SpeedFree;
    if (p == P::Spin) return P::SpinFree;
    if (p == P::SeqRate) return P::SeqFree;
    if (p == P::ObsPace) return P::ObsFree;
    if (p == P::Trig) return P::HitsFree;
    for (int l = 0; l < kNumLFOs; ++l) if (p == lfoParam (l, 0)) return lfoParam (l, 2);
    return -1;
}
inline bool isGridParam (int p) noexcept
{
    if (p == P::SpeedGrid || p == P::SpinGrid || p == P::SeqGrid || p == P::HitsGrid || p == P::ObsGrid) return true;
    for (int l = 0; l < kNumLFOs; ++l) if (p == lfoParam (l, 3)) return true;
    return false;
}

inline int nodeTargetOf (int p) noexcept
{
    for (int i = 0; i < kNodeTargets; ++i) if (kNodeTarget[i] == p) return i;
    return -1;
}

// ---------------------------------------------------------------- modulation sources
namespace Src { enum : int {
    Field, Rush, Flight, NodeX, NodeY, NodeRnd, Hit, Drift, NodeSeq,       // swarm: one value per node (rush, flight: how it moves)
    Env2, Env3, Lfo1, Lfo2, Lfo3, Seq, Follow,               // shapes
    Vel, Lift, Key, Press, Slide, Bend, NoteRnd, Pulse,      // playing: one value per note (pulse: rytmikon's)
    Wheel, Aftertouch, Expr, CcA, CcB, Mac1, Mac2, Mac3, Mac4,   // controllers: one value for everything
    Count }; }
constexpr int kSrcSlots = Src::Count + 3;      // the sources, then the three lfos a quarter cycle on (circles)
// Lfo: one wave for everything, or one per note when it starts over with every note (the lfos and the sequencer)
enum class SrcKind : uint8_t { Node, Voice, Global, Lfo };
inline SrcKind srcKind (int s) noexcept
{
    if (s <= Src::NodeSeq) return SrcKind::Node;
    if ((s >= Src::Lfo1 && s <= Src::Lfo3) || s == Src::Seq) return SrcKind::Lfo;
    if (s == Src::Follow || s >= Src::Wheel) return SrcKind::Global;
    return SrcKind::Voice;
}
// bipolar sources run -1..1 (their middle is "nothing"), the others 0..1
inline bool srcBipolar (int s) noexcept
{
    return s == Src::Rush || s == Src::NodeX || s == Src::NodeY || s == Src::NodeRnd || s == Src::Drift || s == Src::NodeSeq
        || (s >= Src::Lfo1 && s <= Src::Lfo3) || s == Src::Seq || s == Src::Key || s == Src::Bend || s == Src::NoteRnd;
}
const char* srcId (int s);              // "field", "env2", ... (saved in presets)
const char* srcLabel (int s);           // "field", "env 2", ...
int srcFromId (const juce::String& id); // -1 if none
// can this source move this target? (per-node sources only reach per-node targets, effects only take global sources)
bool canLink (int src, Scope target) noexcept;

// ---------------------------------------------------------------- small helpers
inline juce::String noteText (int n) { static const char* k[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return juce::String (k[(n % 12 + 12) % 12]) + juce::String (n / 12 - 1); }
inline float clamp01 (float x) noexcept { return x > 0.f ? (x < 1.f ? x : 1.f) : 0.f; }
inline float clampf (float x, float lo, float hi) noexcept { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf (float a, float b, float t) noexcept { return a + (b - a) * t; }
inline float semis (float s) noexcept { return std::exp2 (s * (1.f / 12.f)); }
inline float midiHz (float n) noexcept { return 440.f * std::exp2 ((n - 69.f) * (1.f / 12.f)); }
inline float dbGain (float db) noexcept { return db <= -99.f ? 0.f : std::pow (10.f, db * 0.05f); }

// the prototype's mappings (knob 0..1 -> seconds / Hz)
inline float tAtt (float v) noexcept { return 0.002f * std::pow (2000.f, v); }
// each node's own attack and release (0: at once): how it fades in and out of hearing, and each hit's shape
inline float tNodeAtt (float v) noexcept { return v < 0.002f ? 0.f : 0.001f * std::pow (2000.f, v); }     // 1 ms .. 2 s
inline float tNodeRel (float v) noexcept { return v < 0.002f ? 0.f : 0.002f * std::pow (2500.f, v); }     // 2 ms .. 5 s
inline float vNodeAtt (float t) noexcept { return t < 0.001f ? 0.f : juce::jlimit (0.f, 1.f, std::log (t / 0.001f) / std::log (2000.f)); }
inline float vNodeRel (float t) noexcept { return t < 0.002f ? 0.f : juce::jlimit (0.f, 1.f, std::log (t / 0.002f) / std::log (2500.f)); }
// how long a node lasts once it sounds (all the way up: for as long as the note), and how long the last node waits to come in
inline bool lenHeld (float v) noexcept { return v > 0.997f; }
inline float tNodeLen (float v) noexcept { return 0.05f * std::pow (400.f, v); }                              // 50 ms .. 20 s
inline float vNodeLen (float t) noexcept { return juce::jlimit (0.f, 1.f, std::log (std::max (0.05f, t) / 0.05f) / std::log (400.f)); }
inline float tNodeStart (float v) noexcept { return v < 0.002f ? 0.f : 0.01f * std::pow (1000.f, v); }        // 10 ms .. 10 s
inline float vNodeStart (float t) noexcept { return t < 0.01f ? 0.f : juce::jlimit (0.f, 1.f, std::log (t / 0.01f) / std::log (1000.f)); }
// how a node flies, as sources: rush, towards the Observer (up to 1) or away from it (down to -1), from how fast its distance
// grows; flight, how fast it goes (0: still)
inline float rushOf (float vr) noexcept { const float x = -1.5f * vr; return x / std::sqrt (1.f + x * x); }
inline float flightOf (float v) noexcept { return v / (v + 0.8f); }
// spring: how far a full knock throws a node's pitch (semitones), at amount v: a few cents for most of the way, two semitones at the end
inline float springSemis (float v) noexcept { return 2.f * v * v; }
// ---------------------------------------------------------------- refract: a node splits in two
enum class Refract : int { Pool, Stones, Soap, Prism, Mirrors };
inline float turnHz (float v) noexcept { return 1.6f * v * v; }                                  // how often a pair circles
inline float poolHz (float v) noexcept { return 400.f * std::pow (16.f, v); }                     // pool: about where its overtones ring
inline float soapSec (float v) noexcept { return 20.f * std::pow (0.0125f, v); }                  // soap: one sweep
inline float prismCut (float v) noexcept { return 1.5f * std::pow (8.f, v); }                     // prism: where it cuts, times the note
// the stones, by how strongly they bend light: 1, 4/3, 3/2, 12/5
constexpr float kStoneSemis[4] = { 0.f, 4.9804f, 7.0196f, 15.1564f };
// near the Observer: how split a node is, by how much the Observer hears it
inline float splitNear (float heard) noexcept { const float x = clamp01 (1.8f * heard); return x * x * (3.f - 2.f * x); }
// the second table: how far a node leans to it, at knob k. Each crosses over at its own point along the knob (own: 0..1), so
// half way up some nodes read one table, some the other, and a few are in between
inline float leanOf (float k, float own) noexcept { const float x = clamp01 (2.f * k - own); return x * x * (3.f - 2.f * x); }
// sees: how long the Observer holds what it heard (0: all the time)
inline double seesBeats (int i) noexcept { static const double b[] = { 0, 4, 2, 1, 0.5, 0.25, 0.125 }; return b[juce::jlimit (0, 6, i)]; }
// the recording: how far apart the nodes start, how long a grain is, how many at once, how far a grain strays
inline float smpStagger (float v) noexcept { return 0.25f * v * v; }                              // 0 .. 250 ms
inline float smpGrain (float v) noexcept { return 0.01f * std::pow (50.f, v); }                   // 10 .. 500 ms
inline float smpDensity (float v) noexcept { return 0.25f * std::pow (16.f, v); }                 // 0.25 .. 4
inline float smpJitter (float v) noexcept { return 0.5f * v * v; }                                // up to half a second
constexpr float kFEnvOct = 10.f;        // the filter envelope's amount all the way up: the cutoff knob's whole way
inline float tDec (float v) noexcept { return 0.01f * std::pow (500.f, v); }
inline float tRel (float v) noexcept { return 0.01f * std::pow (1000.f, v); }
inline float cutoffHz (float v) noexcept { return 20.f * std::pow (1000.f, v); }
inline float obsPeriod (float v) noexcept { return 24.f * std::pow (1.f / 48.f, v); }   // the Observer's pace: a cycle in 24 s .. 0.5 s
constexpr float kPlaceReach = 1.f;    // sends by place: how far (field units) a marker hears
inline float lfoHz (float v) noexcept { return 0.02f * std::pow (1000.f, v); }
inline float glideSec (float v) noexcept { return v * v * 2.f; }
// ---------------------------------------------------------------- fm
// The first fm moved the wave's phase, so harmonic h was bent h times as far: on anything brighter than a sine the top
// turned to noise long before the bottom did anything. Now every harmonic is bent alike (all but a little of it), less
// for high notes and high ratios, evenly along the knob. How deep, in radians, for amount k at ratio r on a note of hz
// (the most it bends is kept short of where the note itself would drop out, at a ratio of 1)
constexpr float kFmBite = 0.15f;                       // how much of it still goes the first way
inline float fmDepth (float k, float r, float hz) noexcept
{
    if (k <= 0.f) return 0.f;
    return 5.5f * std::pow (k, 1.3f) / std::sqrt (std::max (1.5f, r)) * (hz > 261.6256f ? std::pow (261.6256f / hz, 0.4f) : 1.f);
}
// the amount that bends a note in the middle as deep as the first fm did at k, and back
inline float fmFromFirst (float k, float r) noexcept { return clamp01 (std::pow (2.4f * kPi * k * k * std::sqrt (std::max (1.5f, r)) / 5.5f, 1.f / 1.3f)); }
inline float fmToFirst (float k, float r) noexcept { return clamp01 (std::sqrt (fmDepth (k, r, 200.f) / (2.4f * kPi))); }
// fade: right, the fm is at its most as a note starts and settles (to an eighth), sooner the further; left, it comes in,
// later the further. 0: it holds. How long most of it takes, in seconds
constexpr float kFadeStays = 0.12f;
inline bool fadeHeld (float v) noexcept { return std::abs (v) < 0.01f; }
inline float fadeSec (float v) noexcept { return v > 0.f ? 12.f * std::pow (0.04f / 12.f, v) : 0.04f * std::pow (12.f / 0.04f, -v); }
// where it is: z goes from 1 as the note starts to 0
inline float fadeAt (float v, float z) noexcept { return fadeHeld (v) ? 1.f : v > 0.f ? kFadeStays + (1.f - kFadeStays) * z : 1.f - z; }
// ---------------------------------------------------------------- the network
// fm between neighbours: the first one bent a node by what its neighbour put out (all of it, bent by its own neighbour
// in turn: turned up, the loops ran wild). Now a node is bent by its neighbour's plain tone, as the fm is. The amount that
// stirs about as deep as the first did, and back
inline float netFromFirst (float k) noexcept { return clamp01 (std::pow (1.55f * k * 1.2247f / 5.5f, 1.f / 1.3f)); }
inline float netToFirst (float k) noexcept { return clamp01 (fmDepth (k, 1.f, 200.f) / 1.55f); }
// pull: how firmly a node d away from its nearest (field units: 1 is the Boundary's radius) is held in tune, at amount k.
// The reach grows with it: all the way up, the whole swarm
inline float pullAt (float d, float k) noexcept
{
    if (k <= 0.f) return 0.f;
    const float x = clamp01 (1.3f * (1.f - d / (0.06f + 1.7f * k * k)));
    return x * x * (3.f - 2.f * x) * std::min (1.f, k * 4.f);
}
// ... and where it is held: the nearest clean interval from the note (whole-number ratios). Free: only the sweet ones
// (unison, thirds, fourth, fifth, sixth, octave); on a snap: its own step, tuned pure
inline float pureInterval (float semis, bool snapped) noexcept
{
    static constexpr float kSweet[] = { 0.f, 3.1564f, 3.8631f, 4.9804f, 7.0196f, 8.8436f, 12.f };
    static constexpr float kSteps[] = { 0.f, 1.1173f, 2.0391f, 3.1564f, 3.8631f, 4.9804f, 6.f, 7.0196f, 8.1369f, 8.8436f, 9.9609f, 10.8827f, 12.f };
    const float a = std::abs (semis), oct = std::floor (a / 12.f), r = a - oct * 12.f;
    float best = 0.f;
    if (snapped) best = kSteps[(int) std::lround (r)];
    else for (float x : kSweet) if (std::abs (x - r) < std::abs (best - r)) best = x;
    return (semis < 0.f ? -1.f : 1.f) * (oct * 12.f + best);
}
// steps: the fm ratio on whole numbers and simple ratios (nearest, by how far apart they sound)
inline float stepRatio (float r) noexcept
{
    static constexpr float kR[] = { 0.5f, 1.f, 1.5f, 2.f, 2.5f, 3.f, 3.5f, 4.f, 5.f, 6.f, 7.f, 8.f };
    float best = kR[0], bd = 1e9f;
    for (float x : kR) { const float d = std::abs (std::log (std::max (0.01f, r) / x)); if (d < bd) { bd = d; best = x; } }
    return best;
}
// steps: a position (0..1 across the frames) on a whole frame
inline float stepPos (float pos01, int frames) noexcept
{
    if (frames < 2) return 0.f;
    return std::round (std::clamp (pos01, 0.f, 1.f) * (float) (frames - 1)) / (float) (frames - 1);
}
inline float strobeSec (float v) noexcept { return 0.008f + 0.4f * v * v; }      // how long the nodes hold still
inline float seqHz (float v) noexcept { return 0.25f * std::pow (160.f, v); }    // steps a second (free)
inline float driftHz (float v) noexcept { return 0.05f * std::pow (400.f, v); }  // new random values a second

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    explicit Rng (uint32_t seed = 0x1234567u) noexcept { setSeed (seed); }
    void setSeed (uint32_t seed) noexcept { s = seed ? seed : 0x9E3779B9u; }
    inline uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni() noexcept { return (float) (next() >> 8) * (1.f / 16777216.f); }
    inline float bi() noexcept { return uni() * 2.f - 1.f; }
};
inline uint32_t hash32 (uint32_t x) noexcept { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }

// tempo divisions for sync (beats)
inline const juce::StringArray& syncNames()
{
    static juce::StringArray n { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/2T", "1/2.", "1/4", "1/4T", "1/4.",
                                 "1/8", "1/8T", "1/8.", "1/16", "1/16T", "1/16.", "1/32" };
    return n;
}
inline double syncBeats (int i) noexcept
{
    static const double b[] = { 32, 16, 8, 4, 2, 4.0 / 3.0, 3, 1, 2.0 / 3.0, 1.5, 0.5, 1.0 / 3.0, 0.75, 0.25, 1.0 / 6.0, 0.375, 0.125 };
    return b[juce::jlimit (0, 16, i)];
}

// the one grid: what a control in time takes (a straight division; the feel makes them all triplets or dotted)
inline const juce::StringArray& gridNames()
{
    static juce::StringArray n { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32" };
    return n;
}
constexpr int kGridSize = 9;
inline double gridBeats (int i, int feel) noexcept
{
    static const double b[] = { 32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125 };
    return b[juce::jlimit (0, kGridSize - 1, i)] * (feel == 1 ? 2.0 / 3.0 : (feel == 2 ? 1.5 : 1.0));
}
inline juce::String gridName (int i, int feel)
{
    const auto n = gridNames()[juce::jlimit (0, kGridSize - 1, i)];
    if (feel == 0) return n;
    if (n.contains ("bar")) return n + (feel == 1 ? " triplet" : " dotted");
    return n + (feel == 1 ? "T" : ".");
}
// spin on the grid: backwards (fast to slow), still, forwards (slow to fast)
constexpr int kSpinGridStill = kGridSize;
inline juce::StringArray spinGridNames()
{
    juce::StringArray n;
    for (int i = kGridSize - 1; i >= 0; --i) n.add ("-" + gridNames()[i]);
    n.add ("still");
    for (int i = 0; i < kGridSize; ++i) n.add ("+" + gridNames()[i]);
    return n;
}
inline juce::String spinGridName (int k, int feel)
{
    if (k == kSpinGridStill) return "still";
    return (k < kSpinGridStill ? "-" : "+") + gridName (k < kSpinGridStill ? kSpinGridStill - 1 - k : k - kSpinGridStill - 1, feel);
}
// swing: within each pair of steps the first lasts longer (s 0..0.5: 50% to 75%). u is in steps; the result too
inline double swingWarp (double u, double s) noexcept
{
    if (s <= 1.0e-6) return u;
    const double pair = std::floor (u * 0.5), t = u - pair * 2.0;
    return pair * 2.0 + (t < 1.0 + s ? t / (1.0 + s) : 1.0 + (t - 1.0 - s) / (1.0 - s));
}
// the beat where step n starts, swung
inline double swingStart (long long n, double s) noexcept
{
    const auto pair = (double) (n >= 0 ? n / 2 : (n - 1) / 2);
    return pair * 2.0 + ((n & 1) != 0 ? 1.0 + s : 0.0);
}

// the scales for snap = scale (semitones from the root)
inline const juce::StringArray& scaleNames()
{
    static juce::StringArray n { "minor", "major", "dorian", "phrygian", "lydian", "mixolydian", "harmonic minor",
                                 "pentatonic", "minor pentatonic", "whole tone", "chromatic", "custom" };
    return n;
}
constexpr int kCustomScale = 11;            // the scale you pick note by note
uint16_t scaleMask (int type) noexcept;   // bit k: semitone k is in the scale (custom: major, until you pick)
// snap = intervals: bit k (1..24) lets a node land k semitones from the note, up or down (the note itself always);
// harmonic (octaves and the fifth over the octave) to start with
constexpr uint32_t kHarmonicIntervals = (1u << 12) | (1u << 19) | (1u << 24);
constexpr uint16_t kMajorMask = 0b101010110101;
} // namespace mz
