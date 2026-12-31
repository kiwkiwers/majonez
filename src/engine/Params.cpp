#include "Params.h"
#include "Wavetable.h"
#include <map>

namespace mz
{
juce::String timeText (float s)
{
    if (s < 1.f) return juce::String (juce::roundToInt (s * 1000.f)) + " ms";
    return juce::String (s, s < 10.f ? 2 : 1) + " s";
}
juce::String hzText (float f)
{
    if (f >= 1000.f) return juce::String (f / 1000.f, f >= 10000.f ? 0 : 1) + " kHz";
    return juce::String (juce::roundToInt (f)) + " Hz";
}
juce::String pctText (float v) { return juce::String (juce::roundToInt (v * 100.f)) + "%"; }

const juce::StringArray& waveNames()
{
    static juce::StringArray n { "sine", "triangle", "soft saw", "saw", "square", "pulse", "thin pulse", "sync 2", "sync 3",
                                 "formant a", "formant o", "organ", "reed", "hollow", "bell", "glass", "digital", "fracture" };
    return n;
}

uint16_t scaleMask (int type) noexcept
{
    static const uint16_t m[] = {
        0b010110101101,   // minor 0 2 3 5 7 8 10
        0b101010110101,   // major 0 2 4 5 7 9 11
        0b011010101101,   // dorian 0 2 3 5 7 9 10
        0b010110101011,   // phrygian 0 1 3 5 7 8 10
        0b101011010101,   // lydian 0 2 4 6 7 9 11
        0b011010110101,   // mixolydian 0 2 4 5 7 9 10
        0b100110101101,   // harmonic minor 0 2 3 5 7 8 11
        0b001010010101,   // pentatonic 0 2 4 7 9
        0b010010101001,   // minor pentatonic 0 3 5 7 10
        0b010101010101,   // whole tone
        0b111111111111 }; // chromatic
    if (type == kCustomScale) return kMajorMask;
    return m[juce::jlimit (0, 10, type)];
}

namespace
{
struct B
{
    std::vector<ParamInfo> v;
    ParamInfo& f (const char* id, const char* name, const char* group, float mn, float mx, float def, Scope sc,
                  std::function<juce::String (float)> text, const char* help)
    {
        ParamInfo p; p.id = id; p.name = name; p.group = group; p.min = mn; p.max = mx; p.def = def; p.scope = sc;
        p.text = std::move (text); p.help = juce::String (juce::CharPointer_UTF8 (help));
        v.push_back (p);
        return v.back();
    }
    ParamInfo& i (const char* id, const char* name, const char* group, int mn, int mx, int def, std::function<juce::String (float)> text, const char* help)
    {
        auto& p = f (id, name, group, (float) mn, (float) mx, (float) def, Scope::None, std::move (text), help);
        p.kind = PKind::Int;
        return p;
    }
    ParamInfo& c (const char* id, const char* name, const char* group, juce::StringArray ch, int def, const char* help)
    {
        auto& p = f (id, name, group, 0.f, (float) (ch.size() - 1), (float) def, Scope::None, nullptr, help);
        p.kind = PKind::Choice; p.choices = ch;
        p.text = [ch] (float x) { return ch[juce::jlimit (0, ch.size() - 1, (int) std::lround (x))]; };
        return p;
    }
    ParamInfo& b (const char* id, const char* name, const char* group, bool def, const char* help)
    {
        auto& p = f (id, name, group, 0.f, 1.f, def ? 1.f : 0.f, Scope::None, [] (float x) { return juce::String (x > 0.5f ? "on" : "off"); }, help);
        p.kind = PKind::Bool;
        return p;
    }
};

std::vector<ParamInfo> build()
{
    B b;
    auto pct = [] (float v) { return pctText (v); };
    auto bip = [] (float v) { return (v > 0.005f ? "+" : "") + juce::String (juce::roundToInt (v * 100.f)) + "%"; };
    const juce::StringArray shapes { "circle", "triangle", "square", "star" };

    b.f ("shape", "shape", "boundary", 0.f, 3.f, 0.55f, Scope::Voice, [shapes] (float v) { return shapes[juce::jlimit (0, 3, juce::roundToInt (v))]; },
         "shape: the Boundary the swarm moves inside, from circle through triangle and square to star");
    b.f ("scale", "size", "boundary", 0.2f, 1.f, 0.86f, Scope::Voice, pct, "size: how far the swarm roams, and so how wide it sounds (and how much of it the Observer can reach)");
    b.f ("spin", "spin", "boundary", -1.f, 1.f, 0.12f, Scope::Voice, bip, "spin: turns the Boundary, left or right").bipolar = true;
    b.f ("warp", "warp", "boundary", 0.f, 1.f, 0.24f, Scope::Voice, pct, "warp: no longer used (the Boundary keeps its shape)").automatable = false;
    b.b ("bound", "boundary", "boundary", true,
         "boundary: on, the swarm keeps inside the Boundary (its shape, size and spin); off, there is none: the nodes roam the whole field and bounce off its edges");
    b.f ("speed", "speed", "motion", 0.f, 1.f, 0.34f, Scope::Node, pct, "speed: how fast the nodes travel");
    b.f ("chaos", "chaos", "motion", 0.f, 1.f, 0.26f, Scope::Node, pct, "chaos: from tidy geometric orbits to scattered wandering");
    b.i ("nodes", "nodes", "motion", 1, kMaxNodes, 32, [] (float v) { return juce::String (juce::roundToInt (v)); },
         "nodes: how many nodes make up each voice. fewer is lighter on your computer").automatable = false;
    b.f ("impact", "impact", "motion", 0.f, 1.f, 0.3f, Scope::Voice, pct,
         "impact: playing a note kicks the nodes outwards, harder the harder you play");
    b.c ("speedGrid", "speed", "motion", gridNames(), 0,
         "speed, in time: the nodes\xe2\x80\x99 orbit takes this long on the song\xe2\x80\x99s grid");
    b.c ("spinGrid", "spin", "boundary", spinGridNames(), kSpinGridStill,
         "spin, in time: the Boundary turns once in this long on the song\xe2\x80\x99s grid (left: the other way)");
    b.c ("path", "path", "motion", { "orbit", "figure 8", "spiral", "swing", "wander" }, 0,
         "path: the way the nodes travel. orbit goes round; figure 8 crosses over itself; spiral breathes in and out; swing passes back and forth through the middle; wander drifts from place to place");
    b.f ("orbit", "orbit", "forces", -1.f, 1.f, 0.f, Scope::Voice, bip,
         "orbit: which way the nodes turn. in the middle each goes its own way; to the right more and more of them turn clockwise, to the left the other way").bipolar = true;
    b.f ("scatter", "scatter", "forces", 0.f, 1.f, 1.f, Scope::Voice, pct,
         "scatter: how far apart the nodes\xe2\x80\x99 paths are. down: all on one ring; up: spread from the middle to the edge");
    b.f ("gravity", "gravity", "forces", -1.f, 1.f, 0.f, Scope::Voice, bip,
         "gravity: the Observer pulls the nodes towards it (right) or pushes them away (left)").bipolar = true;
    b.f ("repel", "repel", "forces", 0.f, 1.f, 0.f, Scope::Voice, pct, "repel: the nodes push each other away, so they keep their distance");
    b.f ("strobe", "strobe", "forces", 0.f, 1.f, 0.f, Scope::Voice, [] (float v) { return v < 0.01f ? juce::String ("off") : timeText (strobeSec (v)); },
         "strobe: the nodes move in stop-frames: they hold still, then jump to where they would be, so the field changes in steps");
    b.f ("obsX", "observer x", "observer", 0.f, 1.f, 0.64f, Scope::Voice, pct, "observer x: where the Observer stands, left to right");
    b.f ("obsY", "observer y", "observer", 0.f, 1.f, 0.4f, Scope::Voice, pct, "observer y: where the Observer stands, top to bottom");
    b.f ("reach", "reach", "observer", 0.05f, 1.f, 0.42f, Scope::Voice, pct,
         "reach: how far the Observer reaches. nodes inside its glow get more of every control linked to the field");
    b.f ("focus", "focus", "observer", 0.f, 1.f, 0.3f, Scope::Voice, pct,
         "focus: how much louder the nodes near the Observer are. all the way up, only the nodes in its glow sound");
    b.c ("obsMove", "moves", "observer", { "still", "wander", "orbit", "follow the swarm", "keep away", "follow your playing", "hunt", "your path" }, 0,
         "moves: the Observer travels on its own. wander drifts about; orbit circles where you put it; follow the swarm goes to its middle; keep away flees it; follow your playing goes right for high notes and up for hard ones; hunt chases one node after another; your path goes round a loop you draw in the field");
    b.f ("obsPace", "pace", "observer", 0.f, 1.f, 0.35f, Scope::None, [] (float v) { return timeText (obsPeriod (v)); },
         "pace: how long the Observer takes for a round (orbit, wander) or to reach where it is going");
    b.c ("obsGrid", "pace", "observer", gridNames(), 2, "pace, in time: one round (or one hunt) takes this long on the song\xe2\x80\x99s grid");
    b.b ("obsFree", "pace: keep free", "grid", false, "pace: keep free: the Observer keeps its own pace when in time is on");
    b.f ("beam", "beam", "observer", 0.f, 1.f, 0.f, Scope::None, [] (float v) { return v < 0.005f ? juce::String ("round") : juce::String (juce::roundToInt (360.f * (1.f - 0.88f * v))) + juce::String (juce::CharPointer_UTF8 ("\xc2\xb0")); },
         "beam: the Observer hears in one direction only, a beam this wide (round: all the way round, as a glow)");
    b.c ("beamSweep", "sweep", "observer", { "heading", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4" }, 0,
         "sweep: heading points the beam where the Observer goes (still: at the swarm); the others turn it round once in that long, on the song\xe2\x80\x99s tempo");
    b.b ("placeA", "send A by place", "sends", false,
         "send A by place: the send hears the nodes near its marker in the field (drag it), not the whole sound. each node sends as much as it is close");
    b.b ("placeB", "send B by place", "sends", false,
         "send B by place: the send hears the nodes near its marker in the field (drag it), not the whole sound. each node sends as much as it is close");
    b.f ("markAX", "marker A x", "sends", 0.f, 1.f, 0.3f, Scope::None, pct, "marker A: where send A listens, left to right");
    b.f ("markAY", "marker A y", "sends", 0.f, 1.f, 0.35f, Scope::None, pct, "marker A: where send A listens, top to bottom");
    b.f ("markBX", "marker B x", "sends", 0.f, 1.f, 0.7f, Scope::None, pct, "marker B: where send B listens, left to right");
    b.f ("markBY", "marker B y", "sends", 0.f, 1.f, 0.65f, Scope::None, pct, "marker B: where send B listens, top to bottom");
    b.c ("hits", "hits", "trigger", { "off", "walls", "lanes" }, 0,
         "hits: off, every node sounds all the time (as the Observer hears it); walls, a node sounds as it bounces off the Boundary; lanes, the rhythm lanes strike the swarm on their steps");
    b.c ("sees", "sees", "trigger", { "all the time", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32" }, 0,
         "sees: all the time, or the Observer takes in the swarm once a step and holds it till the next, so the nodes come and go on the beat (each fading in and out by its node attack and release)");
    b.c ("hitsGrid", "hits land on", "trigger", gridNames(), 7,
         "hits land on: in time, a node that is hit waits for the next step of this length, so the swarm plays in time");
    b.b ("inTime", "in time", "grid", false,
         "in time: everything that moves follows the song\xe2\x80\x99s grid (motion, spin, the LFOs, the sequencer, hits). right-click a control to keep it free");
    b.c ("feel", "feel", "grid", { "straight", "triplet", "dotted" }, 0, "feel: the grid in straight steps, triplets or dotted steps");
    b.f ("swing", "swing", "grid", 0.f, 1.f, 0.f, Scope::None, [] (float v) { return juce::String (juce::roundToInt (50.f + 25.f * v)) + "%"; },
         "swing: every other step comes late (50%: straight, 66%: a triplet shuffle, 75%: hard). moves the lanes, the sequencer and hits");
    b.b ("speedFree", "speed: keep free", "grid", false, "speed: keep free: the nodes keep their own speed when in time is on");
    b.b ("spinFree", "spin: keep free", "grid", false, "spin: keep free: the Boundary keeps its own spin when in time is on");
    b.b ("hitsFree", "hits: keep free", "grid", false, "hits: keep free: hits sound the moment they happen, even when in time is on");

    b.c ("table", "table", "timbre", Wavetables::names(), 0,
         "table: which wavetable the nodes read. classic is the first majonez's 18 shapes; the others morph smoothly through 32 frames; your own is one you load or drop on the window");
    b.f ("position", "position", "timbre", 0.f, 17.f, 3.4f, Scope::Node, [] (float v) { return juce::String (juce::roundToInt (v / 17.f * 100.f)) + "%"; },
         "position: where in the table each node reads (all the way left, the first frame; right, the last)");
    b.c ("table2", "second table", "timbre", Wavetables::names(), 10,
         "second table: another wavetable, for some of the nodes: how many is on the bar beside it");
    b.f ("lean", "reads second", "timbre", 0.f, 1.f, 0.f, Scope::Node, [] (float v) { return v < 0.005f ? juce::String ("none") : v > 0.995f ? juce::String ("all") : pctText (v); },
         "reads second: how much of the swarm reads the second table. each node goes over at its own point, so half way up the two tables play side by side. draw it across the nodes, or link it");
    b.c ("snap", "snap", "pitch", { "free", "intervals", "scale" }, 1,
         "snap: free lets the nodes drift anywhere; intervals keeps them on the intervals you pick, from the note you play (octaves and fifths to start); scale keeps them on a key's notes. pick the notes on the lines above");
    b.f ("spread", "spread up", "pitch", 0.f, 1.f, 0.32f, Scope::Node, pct,
         "spread up: how far above the note the nodes near the Observer drift (half the nodes go up, half down). snap keeps them on harmonics or a scale");
    b.f ("spreadDn", "spread down", "pitch", 0.f, 1.f, 0.32f, Scope::Node, pct,
         "spread down: how far below the note the nodes near the Observer drift. at 0 the nodes that would go down stay on the note, so the swarm only rises");
    b.i ("octave", "octave", "pitch", -3, 3, 0, [] (float v) { const int o = juce::roundToInt (v); return (o > 0 ? "+" : "") + juce::String (o); }, "octave").bipolar = true;
    b.f ("fine", "fine", "pitch", -100.f, 100.f, 0.f, Scope::Node,
         [] (float v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c) + " ct"; }, "fine: tune in cents").bipolar = true;
    b.c ("root", "root", "pitch", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0, "root: the key of the scale that snap = scale keeps the nodes on");
    b.c ("scaleType", "scale", "pitch", scaleNames(), 0, "scale: which scale snap = scale keeps the nodes on");
    b.f ("tune", "tune", "pitch", -24.f, 24.f, 0.f, Scope::Node, [] (float v) {
             const float r = std::round (v);
             const juce::String s = std::abs (v - r) < 0.05f ? juce::String ((int) r) : juce::String (v, 1);
             return (v > 0.05f ? "+" : "") + s + " st"; },
         "tune: in semitones. draw it across the nodes (on the nodes page) and one key plays a chord. with snap = scale it stays on the scale").bipolar = true;
    b.f ("detune", "detune", "pitch", 0.f, 1.f, 0.08f, Scope::Node,
         [] (float v) { return juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (juce::roundToInt (v * 60.f)) + " ct"; },
         "detune: how far each node is pulled off the note, each its own way. a little is a chorus, a lot is a cluster");
    b.f ("doppler", "doppler", "pitch", 0.f, 1.f, 0.f, Scope::Node, pct,
         "doppler: nodes rise in pitch as they rush towards the Observer and fall as they fly away, like a passing siren");
    b.f ("spring", "spring", "pitch", 0.f, 1.f, 0.f, Scope::Node, [] (float v) { const float c = 100.f * springSemis (v); return v < 0.005f ? juce::String ("off") : juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + (c < 9.95f ? juce::String (c, 1) : juce::String (juce::roundToInt (c))) + " ct"; },
         "spring: a new note, a hit or a bounce off the Boundary knocks each node's pitch off by up to this much, and it wobbles back, each at its own pace. harder playing knocks it further");
    b.f ("level", "level", "mix", 0.f, 1.f, 1.f, Scope::Node, pct, "level: how loud each node is. draw it across the nodes to quiet some and bring others forward");
    b.f ("pan", "pan", "mix", -1.f, 1.f, 0.f, Scope::Node,
         [] (float v) { const int p = juce::roundToInt (v * 100.f); return p == 0 ? juce::String ("centre") : (p < 0 ? "L " + juce::String (-p) : "R " + juce::String (p)); },
         "pan: moves the nodes left or right, on top of where they are in the field").bipolar = true;
    b.f ("width", "width", "mix", 0.f, 1.f, 0.85f, Scope::Voice, pct, "width: how far apart left and right the nodes are, by where they are in the field. 0 is mono");

    b.f ("fm", "fm amount", "fm", 0.f, 1.f, 0.16f, Scope::Node, pct, "fm amount: a second wave, at the ratio, bends each node's: new overtones, from glassy to metallic");
    b.f ("ratio", "ratio", "fm", 0.5f, 8.f, 2.f, Scope::Node, [] (float v) { return juce::String (v, 2) + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")); },
         "ratio: the fm modulator\xe2\x80\x99s pitch, as a multiple of the note");
    b.f ("fmSoft", "soft", "fm", 0.f, 1.f, 0.f, Scope::Node, [] (float v) { return v < 0.005f ? juce::String ("as it is") : v > 0.995f ? juce::String ("pure tone") : pctText (v); },
         "soft: smooths the wave before fm bends it, all the way to a pure tone. the pure end is the classic fm of bells, glass and electric pianos");
    b.f ("fmFade", "fm fade", "fm", -1.f, 1.f, 0.f, Scope::Voice,
         [] (float v) { return fadeHeld (v) ? juce::String ("holds") : (v > 0.f ? "settles " : "comes in ") + timeText (fadeSec (v)); },
         "fm fade: right, a note starts with all its fm and settles, sooner the further; left, the fm comes in, later the further. in the middle it holds. with hits, each hit starts it").bipolar = true;
    b.b ("fmFirst", "the first fm", "fm", false, "the first fm: how fm was made in sounds from before: it bends high overtones much harder than low ones").automatable = false;
    b.f ("net", "network", "network", 0.f, 1.f, 0.22f, Scope::Node, pct, "network amount: how hard each node reaches into its nearest neighbour (pull: from how far)");
    b.c ("netMode", "network mode", "network", { "fm", "ring", "drive", "pull" }, 0,
         "network mode, between each node and its nearest: fm bends one with the other\xe2\x80\x99s tone; ring multiplies them; drive pushes them into each other; pull brings them into tune as they come close, and lets go as they part");
    b.b ("netFirst", "the first network fm", "network", false, "the first network fm: how it was made in sounds from before: rough, and wild when turned up").automatable = false;
    b.b ("ringFirst", "the first network ring", "network", false, "the first network ring: how it was made in sounds from before: quieter as it is turned up, and silent at the top").automatable = false;
    b.b ("driveFirst", "the first network drive", "network", false, "the first network drive: how it was made in sounds from before: rough, and near the top it chokes").automatable = false;
    b.f ("fold", "fold", "fold", 0.f, 1.f, 0.12f, Scope::Node, pct, "fold amount: folds the wave back on itself for new harmonics, even from a sine");
    b.f ("anchor", "anchor", "fold", 0.f, 1.f, 0.f, Scope::Voice, pct,
         "anchor: a steady oscillator right on the note, under the swarm, that the field never moves");

    const auto cents = [] (float v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c) + " ct"; };
    b.f ("refract", "refract", "refract", 0.f, 1.f, 0.f, Scope::Node, pct,
         "refract: each node splits in two, the further up the more. the twin slides out of it to its own place in the field, and is heard from there. draw it across the nodes, or link it");
    b.c ("refKind", "kind", "refract", { "pool", "stones", "soap", "prism", "mirrors" }, 0,
         "kind of refraction. pool: the twin is one pure overtone, lighting up and changing. stones: a clean interval above. soap: a slow sweep through the overtones. prism: the high half leaves the low half. mirrors: soft high copies, up to a twinkle");
    b.c ("refNear", "splits", "refract", { "near the Observer", "everywhere" }, 0,
         "splits: near the Observer, nodes are whole far away and split as they come into its reach, as in a lens; everywhere, all of them, wherever they are");
    b.f ("refDist", "distance", "refract", 0.f, 1.f, 0.45f, Scope::Voice, pct, "distance: how far a twin goes from its node (all the way up: the Boundary's radius)");
    b.f ("refTurn", "turn", "refract", 0.f, 1.f, 0.35f, Scope::Voice, [] (float v) { return v < 0.02f ? juce::String ("still") : timeText (1.f / turnHz (v)); },
         "turn: how long a twin takes to circle its node (each a little faster or slower, half of them the other way)");
    b.f ("poolHz", "overtones", "refract", 0.f, 1.f, 0.5f, Scope::Voice, [] (float v) { return hzText (poolHz (v)); },
         "overtones: about where the pool's overtones ring. each twin picks the overtones of its own note nearest to it, an octave either way by its angle to the Observer");
    b.c ("stone", "stone", "refract", { "crystal", "water", "glass", "diamond" }, 2,
         "stone: how strongly it bends, heard as a clean interval. crystal: the same note; water: a fourth up; glass: a fifth; diamond: an octave and a minor third. with the scale snap on, the nearest note of the scale");
    b.f ("soapRate", "sweep", "refract", 0.f, 1.f, 0.295f, Scope::None, [] (float v) { return timeText (soapSec (v)); },
         "sweep: how long the soap takes to sweep through the overtones and back. all the nodes nearly together");
    b.f ("prismCut", "cut", "refract", 0.f, 1.f, 0.41f, Scope::Voice, [] (float v) { return juce::String (prismCut (v), 1) + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")); },
         "cut: where the prism cuts a node's sound in two, in overtones above its note: below, what stays; above, what leaves with the twin");
    b.f ("twinkle", "twinkle", "refract", 0.f, 1.f, 0.f, Scope::Voice, [] (float v) { return v < 0.005f ? juce::String ("steady") : pctText (v); },
         "twinkle: the mirrors' copies flicker like stars. none: they glow steadily");
    b.f ("smpMix", "blend", "sample", 0.f, 1.f, 0.f, Scope::Node, [] (float v) { return v < 0.005f ? juce::String ("synth only") : v > 0.995f ? juce::String ("sample only") : pctText (v); },
         "blend: how much of each node is your recording and how much the wave. draw it across the nodes and some play one, some the other");
    b.c ("smpMode", "played as", "sample", { "keys", "grains", "partials" }, 0,
         "played as: keys plays the recording at each node's pitch; grains plays short slices, each node from its own spot; partials gives each node one of its overtones");
    b.i ("smpRoot", "recorded note", "sample", 0, 127, 60, [] (float v) { return noteText (juce::roundToInt (v)); },
         "recorded note: the note the recording is. found when you load it; set it by hand if it is another (one lower: it plays one higher)").automatable = false;
    {
        auto& t = b.i ("smpTune", "tune", "sample", -48, 48, 0, [] (float v) { const int n = juce::roundToInt (v); return (n > 0 ? "+" : "") + juce::String (n) + " st"; },
                       "tune: moves the recording up or down in semitones, on its own (the wave stays)");
        t.scope = Scope::Voice; t.bipolar = true;
    }
    b.f ("smpFine", "fine", "sample", -100.f, 100.f, 0.f, Scope::Voice, cents,
         "fine: tunes the recording by hand, in cents. loading one sets it to what brings it onto the note").bipolar = true;
    b.f ("smpTrack", "follows keys", "sample", 0.f, 1.f, 1.f, Scope::None, pct,
         "follows keys: all the way up the recording plays the note you play; at 0 every key plays it as it was recorded (drums, noises)");
    b.f ("smpStart", "start", "sample", 0.f, 1.f, 0.f, Scope::Voice, pct, "start: where the recording begins to play. drag its handle in the picture; move it with velocity or note random for a different start each time");
    b.f ("smpEnd", "end", "sample", 0.f, 1.f, 1.f, Scope::None, pct, "end: where it stops");
    b.c ("smpLoop", "loop", "sample", { "off", "loop", "back and forth", "while held" }, 0,
         "loop: off plays it once; loop goes round between the loop points; back and forth turns at each; while held goes round until you let go, then plays on to the end");
    b.f ("smpLoopA", "loop start", "sample", 0.f, 1.f, 0.f, Scope::None, pct, "loop start: where the loop begins. drag its handle in the picture");
    b.f ("smpLoopB", "loop end", "sample", 0.f, 1.f, 1.f, Scope::None, pct, "loop end: where the loop goes back. dragged in the picture it lands where it matches the loop start (alt: anywhere)");
    b.f ("smpFade", "crossfade", "sample", 0.f, 1.f, 0.2f, Scope::None, pct, "crossfade: how much of the loop fades into its own beginning, so you don't hear it go round (100%: half of it)");
    b.f ("smpStagger", "stagger", "sample", 0.f, 1.f, 0.22f, Scope::Voice, [] (float v) { return timeText (smpStagger (v)); },
         "stagger: how far apart the nodes start, like players in a section. 0: all at the same moment");
    b.f ("smpSpot", "spot", "sample", 0.f, 1.f, 0.f, Scope::Node, pct, "spot: where in the recording (from start to end) it is read from");
    b.f ("smpPlace", "by place", "sample", 0.f, 1.f, 1.f, Scope::Voice, pct,
         "by place: how much a node's place in the field picks its spot: nodes on the left read the beginning, on the right the end, so the Observer picks which part you hear");
    b.f ("smpSpeed", "speed", "sample", -2.f, 2.f, 1.f, Scope::Voice, [] (float v) { return std::abs (v) < 0.005f ? juce::String ("held still") : pctText (v); },
         "speed: how fast it moves through the recording, whatever the pitch. 100% as recorded, 0 held still, below 0 backwards").bipolar = true;
    b.f ("smpGrain", "grain", "sample", 0.f, 1.f, 0.53f, Scope::Voice, [] (float v) { return timeText (smpGrain (v)); }, "grain: how long each slice is");
    b.f ("smpDensity", "density", "sample", 0.f, 1.f, 0.75f, Scope::Voice, [] (float v) { return juce::String (smpDensity (v), 1) + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")); },
         "density: how many slices sound at once in each node. below 1 there are gaps between them");
    b.f ("smpJitter", "stray", "sample", 0.f, 1.f, 0.1f, Scope::Voice, [] (float v) { return juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + timeText (smpJitter (v)); },
         "stray: how far from its spot each slice may be taken");

    b.c ("fmode", "filter mode", "filter", { "lp", "bp", "hp", "notch", "comb", "formant" }, 0,
         "filter mode: low pass, band pass, high pass, notch, comb (a ringing echo tuned by the cutoff) or formant (a voice: the cutoff picks the vowel)");
    b.c ("fmodel", "character", "filter", { "svf", "ladder", "ob-xd", "diode" }, 0,
         "character: svf is clean, ladder is round, ob-xd is bright and pushy, diode is squelchy");
    b.f ("cutoff", "cutoff", "filter", 0.f, 1.f, 0.64f, Scope::Node, [] (float v) { return hzText (cutoffHz (v)); },
         "cutoff: where the filter starts working, on every node");
    b.f ("res", "resonance", "filter", 0.f, 1.f, 0.24f, Scope::Node, pct, "resonance: a peak at the cutoff (comb: how long it rings; formant: how sharp the vowel is)");
    b.f ("keytrack", "key", "filter", 0.f, 1.f, 0.f, Scope::Voice, pct,
         "key tracking: the cutoff follows each node\xe2\x80\x99s pitch. all the way up it moves a semitone with every semitone, so a comb rings every node\xe2\x80\x99s note");
    b.f ("noise", "noise", "filter", 0.f, 1.f, 0.f, Scope::Node, pct,
         "noise: breath mixed into every node before the filter. through band pass or formant it whispers; through comb it rings");
    b.c ("fquant", "cutoff steps", "filter", { "free", "notes", "scale" }, 0,
         "cutoff steps: the cutoff lands only on notes (or the scale\xe2\x80\x99s notes), so resonance, comb and formant stay in tune");
    b.f ("fenvAmt", "envelope", "filter", -1.f, 1.f, 0.f, Scope::Voice,
         [] (float v) { return std::abs (v) < 0.005f ? juce::String ("off") : (v > 0.f ? "+" : "") + juce::String (v * kFEnvOct, 1) + " oct"; },
         "filter envelope: how far each note opens the filter (right) or closes it (left) as it starts, in octaves of the cutoff").bipolar = true;
    b.f ("fenvVel", "velocity", "filter", 0.f, 1.f, 0.6f, Scope::None, pct, "velocity: how much less the filter envelope opens when you play softly. harder is brighter");
    b.f ("fenvA", "attack", "filter", 0.f, 1.f, 0.05f, Scope::Voice, [] (float v) { return timeText (tAtt (v)); }, "filter attack: how quickly the filter opens");
    b.f ("fenvD", "decay", "filter", 0.f, 1.f, 0.55f, Scope::Voice, [] (float v) { return timeText (tDec (v)); }, "filter decay: how quickly it falls to its sustain. short: a pluck");
    b.f ("fenvS", "sustain", "filter", 0.f, 1.f, 0.15f, Scope::Voice, pct, "filter sustain: how open it stays while you hold the key");
    b.f ("fenvR", "release", "filter", 0.f, 1.f, 0.5f, Scope::Voice, [] (float v) { return timeText (tRel (v)); }, "filter release: how it closes after you let go");

    b.f ("att", "attack", "amp", 0.f, 1.f, 0.22f, Scope::Voice, [] (float v) { return timeText (tAtt (v)); }, "attack: how quickly a note fades in");
    b.f ("dec", "decay", "amp", 0.f, 1.f, 0.42f, Scope::Voice, [] (float v) { return timeText (tDec (v)); }, "decay: how quickly it falls to the sustain level");
    b.f ("sus", "sustain", "amp", 0.f, 1.f, 0.68f, Scope::Voice, pct, "sustain: the level while you hold the key");
    b.f ("rel", "release", "amp", 0.f, 1.f, 0.48f, Scope::Voice, [] (float v) { return timeText (tRel (v)); }, "release: how long it rings after you let go");
    b.f ("nodeAtt", "node attack", "amp", 0.f, 1.f, 0.303f, Scope::Voice, [] (float v) { return v < 0.002f ? juce::String ("at once") : timeText (tNodeAtt (v)); },
         "node attack: how each node fades in as the Observer comes to hear it (with hits: each hit's attack)");
    b.f ("nodeRel", "node release", "amp", 0.f, 1.f, 0.552f, Scope::Voice, [] (float v) { return v < 0.002f ? juce::String ("at once") : timeText (tNodeRel (v)); },
         "node release: how each node fades out as it leaves the Observer's hearing (with hits: how long each hit rings)");
    b.f ("nodeLen", "node length", "amp", 0.f, 1.f, 1.f, Scope::Node, [] (float v) { return lenHeld (v) ? juce::String ("held") : timeText (tNodeLen (v)); },
         "node length: how long each node lasts while you hold the note. high ones die away sooner, as on strings and bells, and each a little by its own luck. held: as long as the note (with hits, each hit starts it over)");
    b.f ("nodeStart", "node start", "amp", 0.f, 1.f, 0.f, Scope::Node, [] (float v) { return v < 0.002f ? juce::String ("together") : timeText (tNodeStart (v)); },
         "node start: the nodes come in one after another, the last one this long after the note: a strum when short, a slow bloom when long. each starts with the note's own attack and decay");
    b.c ("startBy", "first in", "amp", { "low", "high", "near", "far", "chance", "drawn" }, 0,
         "first in: which nodes start first: the low or the high ones, the ones near the Observer or far from it, or by chance. drawn: each waits as long as its own node start says (draw it across the nodes, or link it)");
    b.f ("velsens", "velocity", "amp", 0.f, 1.f, 0.7f, Scope::None, pct, "velocity: how much louder playing harder makes it");
    const char* envName[] = { "env 2", "env 3" };
    const char* eid[2][4] = { { "e2a", "e2d", "e2s", "e2r" }, { "e3a", "e3d", "e3s", "e3r" } };
    const float edef[2][4] = { { 0.3f, 0.5f, 0.2f, 0.45f }, { 0.1f, 0.35f, 0.f, 0.3f } };
    for (int e = 0; e < 2; ++e)
    {
        const juce::String g = envName[e];
        b.f (eid[e][0], "attack", envName[e], 0.f, 1.f, edef[e][0], Scope::Voice, [] (float v) { return timeText (tAtt (v)); }, "attack").help = g + " attack";
        b.f (eid[e][1], "decay", envName[e], 0.f, 1.f, edef[e][1], Scope::Voice, [] (float v) { return timeText (tDec (v)); }, "decay").help = g + " decay";
        b.f (eid[e][2], "sustain", envName[e], 0.f, 1.f, edef[e][2], Scope::Voice, pct, "sustain").help = g + " sustain";
        b.f (eid[e][3], "release", envName[e], 0.f, 1.f, edef[e][3], Scope::Voice, [] (float v) { return timeText (tRel (v)); }, "release").help = g + " release";
    }
    const juce::StringArray lshapes { "sine", "triangle", "saw", "square", "random", "smooth" };
    const float lrate[] = { 0.38f, 0.16f, 0.55f };
    const int lshape[] = { 0, 1, 5 }, ldiv[] = { 5, 3, 6 };     // 1/4, 1 bar, 1/8
    for (int l = 0; l < kNumLFOs; ++l)
    {
        const juce::String n = "lfo " + juce::String (l + 1), pre = "l" + juce::String (l + 1);
        auto& r = b.f ((pre + "rate").toRawUTF8(), "rate", "lfo", 0.f, 1.f, lrate[l], Scope::Global, [] (float v) { return juce::String (lfoHz (v), 2) + " Hz"; }, "rate");
        r.id = pre + "rate"; r.group = n; r.help = n + " rate: how fast it moves";
        auto& s = b.c ("x", "shape", "lfo", lshapes, lshape[l], "shape"); s.id = pre + "shape"; s.group = n; s.help = n + " shape";
        auto& y = b.b ("x", "keep free", "lfo", false, "free"); y.id = pre + "free"; y.group = n; y.help = n + " keep free: its own rate even when in time is on";
        auto& d = b.c ("x", "rate", "lfo", gridNames(), ldiv[l], "grid"); d.id = pre + "grid"; d.group = n; d.help = n + " rate, in time: one cycle takes this long on the song\xe2\x80\x99s grid";
        auto& t = b.b ("x", "retrigger", "lfo", false, "retrig"); t.id = pre + "retrig"; t.group = n;
        t.help = n + " retrigger: starts over with every note (off: one wave for everything, locked to the song while it plays)";
    }
    // the step sequencer
    b.f ("seqRate", "rate", "sequencer", 0.f, 1.f, 0.55f, Scope::Global, [] (float v) { return juce::String (seqHz (v), 2) + " /s"; },
         "sequencer rate: how many steps a second");
    b.b ("seqFree", "keep free", "sequencer", false, "sequencer keep free: its own rate even when in time is on");
    b.c ("seqGrid", "rate", "sequencer", gridNames(), 7, "sequencer rate, in time: one step lasts this long on the song\xe2\x80\x99s grid");
    b.i ("seqSteps", "steps", "sequencer", 1, kSeqSteps, 8, [] (float v) { return juce::String (juce::roundToInt (v)); },
         "steps: how many steps before it starts over");
    b.f ("seqGlide", "glide", "sequencer", 0.f, 1.f, 0.f, Scope::None, pct, "glide: slides from each step to the next instead of jumping");
    b.b ("seqRetrig", "retrigger", "sequencer", false,
         "retrigger: every note starts the sequence from its first step (off: one sequence for everything, locked to the song while it plays)");
    b.i ("seqShift", "node shift", "sequencer", 0, kSeqSteps - 1, 1, [] (float v) { return "+" + juce::String (juce::roundToInt (v)); },
         "node shift: for node seq, each node reads the sequence this many steps after the node before it, so the swarm plays it as a round or a chord");
    // drift: every node's own random walk
    b.f ("driftRate", "rate", "drift", 0.f, 1.f, 0.35f, Scope::None, [] (float v) { return juce::String (driftHz (v), 2) + " Hz"; },
         "drift rate: how often each node picks a new random value");
    b.f ("driftSmooth", "smooth", "drift", 0.f, 1.f, 1.f, Scope::None, pct, "smooth: from jumping to each new value (stepped) to gliding there");
    // the follower: how loud the swarm is
    b.f ("folAtt", "attack", "follower", 0.f, 1.f, 0.25f, Scope::None, [] (float v) { return timeText (tAtt (v)); }, "follower attack: how fast it rises with the sound");
    b.f ("folRel", "release", "follower", 0.f, 1.f, 0.45f, Scope::None, [] (float v) { return timeText (tRel (v)); }, "follower release: how fast it falls back");
    b.f ("folGain", "gain", "follower", -12.f, 24.f, 6.f, Scope::None,
         [] (float v) { return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; }, "follower gain: how much louder it hears the sound");
    b.i ("ccA", "cc A", "controllers", 0, 119, 2, [] (float v) { return "CC " + juce::String (juce::roundToInt (v)); },
         "cc A: which MIDI controller (CC number) the cc A source follows");
    b.i ("ccB", "cc B", "controllers", 0, 119, 16, [] (float v) { return "CC " + juce::String (juce::roundToInt (v)); },
         "cc B: which MIDI controller (CC number) the cc B source follows");
    for (int m = 0; m < kNumMacros; ++m)
    {
        auto& p = b.f ("x", "macro", "macros", 0.f, 1.f, 0.f, Scope::None, pct, "macro");
        p.id = "m" + juce::String (m + 1); p.name = "macro " + juce::String (m + 1);
        p.help = "macro " + juce::String (m + 1) + ": a knob of your own. link it to anything, and automate it from your DAW";
    }
    b.i ("voices", "voices", "play", 1, kMaxVoices, 8, [] (float v) { return juce::String (juce::roundToInt (v)); }, "voices: how many notes can sound at once").automatable = false;
    b.c ("mode", "mode", "play", { "poly", "mono", "legato", "poly legato" }, 0,
         "mode: poly plays chords; mono one note at a time; legato one note that slides without starting over; poly legato plays chords, and each new note takes over from the nearest note held (or just let go), without a new attack").automatable = false;
    b.f ("glide", "glide", "play", 0.f, 1.f, 0.f, Scope::None, [] (float v) { return v < 0.01f ? juce::String ("off") : timeText (glideSec (v)); },
         "glide: notes slide into each other");
    b.i ("bendRange", "bend range", "play", 0, 24, 2, [] (float v) { return juce::String (juce::roundToInt (v)) + " st"; }, "bend range: how far the pitch wheel bends").automatable = false;
    b.b ("mpe", "mpe", "play", false, "mpe: every note on its own channel, with its own bend, pressure and slide (MPE controllers)").automatable = false;
    b.b ("seedLock", "seed lock", "play", false, "seed lock: every note starts its swarm the same way, so a part plays back alike every time");
    b.c ("swarmMode", "swarm", "play", { "per note", "shared" }, 0,
         "swarm: per note, every note has a swarm of its own; shared, the notes of a chord are one swarm, and a later note joins it where it is").automatable = false;
    b.b ("tuneSteps", "tune steps", "pitch", false, "tune steps: tune (the knob, its links and the lane) lands on whole semitones");
    b.b ("ratioSteps", "ratio steps", "fm", false, "ratio steps: the fm ratio lands on whole numbers and simple ratios (1, 1.5, 2, 3...), so the fm stays harmonic");
    b.b ("posSteps", "position steps", "timbre", false, "position steps: each node reads a whole frame of the table, never one between two");
    b.b ("glideFinger", "glide when overlapping", "play", false, "glide only between notes that overlap (fingered portamento): a note played on its own starts clean on its pitch");
    auto ms = [] (float v) { return v < 1.f ? juce::String (juce::roundToInt (v * 1000.f)) + " ms" : juce::String (v, 2) + " s"; };
    b.c ("legStyle", "legato style", "legato", { "glide", "bend" }, 0,
         "legato style: glide starts the new note at the old one's pitch and slides it to its own; bend starts it near its own pitch while the old one bends toward it (as the SIPS legato script does)");
    b.f ("legTime", "legato time", "legato", 0.005f, 2.f, 0.12f, Scope::None, ms, "legato time: how long the glide (or the bend) takes");
    b.f ("legXfade", "crossfade", "legato", 0.002f, 0.5f, 0.05f, Scope::None, ms, "crossfade: how long the old note fades out while the new one fades in");
    b.f ("legBend", "bend", "legato", 0.f, 100.f, 25.f, Scope::None, [] (float v) { return juce::String (juce::roundToInt (v)) + " ct"; },
         "bend: how far the two notes bend toward each other for a semitone (more for wider intervals, see octave bend)");
    b.f ("legSlope", "octave bend", "legato", 1.f, 5.f, 3.f, Scope::None, [] (float v) { return juce::String (v, 1) + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")); },
         "octave bend: how much more an octave bends than a semitone (1x: every interval alike)");
    b.f ("legWindow", "window", "legato", 0.f, 0.3f, 0.06f, Scope::None, ms,
         "window: a note let go this long before the next one comes (or while it comes) still connects to it. held longer than this after the new note, it stays: a chord");
    b.i ("legRange", "range", "legato", 1, 24, 12, [] (float v) { return juce::String (juce::roundToInt (v)) + " st"; },
         "range: the widest interval that connects; wider, the new note starts on its own");
    b.f ("legRelFade", "release fade", "legato", 0.05f, 1.f, 1.f, Scope::None, pct,
         "release fade: how quickly the old note fades under the new one, as a share of the crossfade (less: it gets out of the way sooner)");
    b.f ("legAtkFade", "fade-in time", "legato", 0.1f, 1.f, 1.f, Scope::None, pct,
         "fade-in time: the new note fades in in two parts; how much of the crossfade the first part takes (100%: one straight fade)");
    b.f ("legNode", "fade-in level", "legato", 0.1f, 0.9f, 0.5f, Scope::None, pct,
         "fade-in level: how loud the new note is where the first part of its fade-in ends (fast to high, then slow, fills the dip of a crossfade)");
    b.b ("rytmOn", "rytmikon", "rytmikon", false,
         "rytmikon: every note pulses at its own rate, the chord's pitch ratios as rhythm (a fifth: three against two; a major chord: four, five and six). the lowest note you hold keeps the beat");
    b.c ("rytmDiv", "beat", "rytmikon", { "1/1", "1/2", "1/4", "1/8", "1/16" }, 2, "beat: how often the lowest note pulses, on the song's tempo; the others faster by their ratio to it");
    b.c ("rytmTuning", "ratios", "rytmikon", { "pure", "real" }, 0,
         "ratios: pure takes each interval's simple ratio (5:4, 3:2), so the patterns meet again on the beat; real takes the tuning as it is, so they drift slowly apart and back");
    b.b ("rytmFold", "fold octaves", "rytmikon", true, "fold octaves: a note an octave up pulses like the one below it (off: twice as fast, as in the harmonic series)");
    b.f ("rytmLen", "pulse length", "rytmikon", 0.05f, 1.f, 0.45f, Scope::Voice, pct, "pulse length: how much of each note's own beat a pulse lasts");
    b.f ("rytmDepth", "pulse depth", "rytmikon", 0.f, 1.f, 1.f, Scope::Voice, pct,
         "pulse depth: how much the pulses gate the sound (0: the notes hold, and the pulse source still moves what you link it to)");

    b.f ("sendA", "send A", "out", 0.f, 1.f, 0.32f, Scope::Global, pct, "send A: how much of the main chain goes to send A");
    b.f ("retA", "return A", "out", 0.f, 1.f, 0.8f, Scope::Global, pct, "return: how loud send A comes back");
    b.f ("sendB", "send B", "out", 0.f, 1.f, 0.2f, Scope::Global, pct, "send B: how much of the main chain goes to send B");
    b.f ("retB", "return B", "out", 0.f, 1.f, 0.8f, Scope::Global, pct, "return: how loud send B comes back");
    b.f ("master", "volume", "out", -48.f, 6.f, -3.f, Scope::Global,
         [] (float v) { return v <= -47.9f ? juce::String ("-inf") : (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; }, "volume: the level of everything");
    b.b ("limiter", "limiter", "out", true, "limiter: catches peaks at the very end, so nothing clips");
    jassert ((int) b.v.size() == P::NumSynth);
    return b.v;
}
} // namespace

const std::vector<ParamInfo>& synthParams()
{
    static const auto v = build();
    return v;
}
const ParamInfo& synthParam (int p) { return synthParams()[(size_t) juce::jlimit (0, P::NumSynth - 1, p)]; }

juce::String slotPrefix (int slot)
{
    const int c = chainOfSlot (slot);
    return juce::String (c == 0 ? "m" : (c == 1 ? "a" : "b")) + juce::String (slot - chainFirstSlot (c) + 1);
}

juce::String paramId (int p)
{
    if (p < P::NumSynth) return synthParam (p).id;
    const int s = slotOfParam (p), f = fieldOfParam (p);
    return slotPrefix (s) + (f == 0 ? juce::String ("_type") : f == 1 ? juce::String ("_on") : "_p" + juce::String (f - 2));
}

int paramIndex (const juce::String& id)
{
    static const std::map<juce::String, int> m = [] {
        std::map<juce::String, int> r;
        for (int p = 0; p < kNumParams; ++p) r[paramId (p)] = p;
        return r;
    }();
    auto it = m.find (id);
    return it == m.end() ? -1 : it->second;
}

Scope targetScope (int p) noexcept
{
    if (p < 0 || p >= kNumParams) return Scope::None;
    if (p < P::NumSynth) return synthParam (p).scope;
    return fieldOfParam (p) >= 2 ? Scope::Global : Scope::None;
}

// ---------------------------------------------------------------- sources
namespace
{
const char* kSrcIds[] = { "field", "rush", "flight", "nodex", "nodey", "noderand", "hit", "drift", "nodeseq",
                          "env2", "env3", "lfo1", "lfo2", "lfo3", "seq", "follow",
                          "vel", "lift", "key", "press", "slide", "bend", "noterand", "pulse",
                          "wheel", "at", "expr", "cca", "ccb", "mac1", "mac2", "mac3", "mac4" };
const char* kSrcLabels[] = { "field", "rush", "flight", "node x", "node y", "node random", "hit", "drift", "node seq",
                             "env 2", "env 3", "lfo 1", "lfo 2", "lfo 3", "sequencer", "follower",
                             "velocity", "lift", "key", "pressure", "slide", "bend", "note random", "pulse",
                             "mod wheel", "aftertouch", "expression", "cc A", "cc B", "macro 1", "macro 2", "macro 3", "macro 4" };
static_assert (sizeof (kSrcIds) / sizeof (kSrcIds[0]) == Src::Count, "one id per source");
}
const char* srcId (int s) { return kSrcIds[juce::jlimit (0, Src::Count - 1, s)]; }
const char* srcLabel (int s) { return kSrcLabels[juce::jlimit (0, Src::Count - 1, s)]; }
int srcFromId (const juce::String& id)
{
    for (int s = 0; s < Src::Count; ++s) if (id == kSrcIds[s]) return s;
    return -1;
}
bool canLink (int src, Scope t) noexcept
{
    if (t == Scope::None || src < 0 || src >= Src::Count) return false;
    switch (srcKind (src))
    {
        // (on what every note shares, the effects and the sends: one value for all, see Synth: the swarm as a whole,
        // the newest note, the most open envelope. node random has no such value: on average it never moves)
        case SrcKind::Node:   return t == Scope::Node || (t == Scope::Global && src != Src::NodeRnd);
        case SrcKind::Voice:  return t == Scope::Node || t == Scope::Voice || t == Scope::Global;
        case SrcKind::Lfo:
        case SrcKind::Global: return true;
    }
    return false;
}
} // namespace mz
