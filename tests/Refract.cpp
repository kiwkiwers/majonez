// majonez tests: how nodes move heard as pitch and as sources (rush, flight, spring), and refract: nodes that split in two.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include <juce_dsp/juce_dsp.h>
#include <cstdio>

using namespace mz;

namespace
{
int bad = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++bad;
}
constexpr double kSr = 48000.0;
struct Ev { double t; int note; int vel; };       // vel 0: off
std::vector<float> run (MajonezProcessor& p, double secs, std::vector<Ev> evs, std::function<void (double)> each = {})
{
    const int bs = 256, n = (int) (secs * kSr) / bs * bs;
    juce::AudioBuffer<float> buf (2, bs);
    std::vector<float> out;
    for (int pos = 0; pos < n; pos += bs)
    {
        juce::MidiBuffer m;
        for (const auto& e : evs) { const int at = (int) (e.t * kSr) - pos; if (at >= 0 && at < bs) m.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel) : juce::MidiMessage::noteOff (1, e.note), at); }
        buf.clear();
        p.processBlock (buf, m);
        for (int i = 0; i < bs; ++i) out.push_back (0.5f * (buf.getSample (0, i) + buf.getSample (1, i)));
        if (each) each ((double) (pos + bs) / kSr);
    }
    return out;
}
double hzOf (int note) { return 440.0 * std::exp2 ((note - 69) / 12.0); }
double level (const std::vector<float>& x, double a, double b)
{
    double e = 1e-20; int n = 0;
    for (size_t i = (size_t) (a * kSr); i < std::min (x.size(), (size_t) (b * kSr)); ++i) { e += (double) x[i] * x[i]; ++n; }
    return 10.0 * std::log10 (e / std::max (1, n));
}
double apart (const std::vector<float>& a, const std::vector<float>& b) { double d = 0.0; for (size_t i = 0; i < std::min (a.size(), b.size()); ++i) d = std::max (d, (double) std::abs (a[i] - b[i])); return d; }
// how much of a stretch is above `from` Hz (dB of the whole)
double above (const std::vector<float>& x, double at, double from, int order = 12)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i) { const double t = juce::MathConstants<double>::twoPi * i / N; d[(size_t) i] = (float) (x[(size_t) (at * kSr) + (size_t) i] * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t))); }
    f.performRealOnlyForwardTransform (d.data(), true);
    double all = 1e-20, hi = 1e-20;
    for (int k = 3; k < N / 2; ++k) { const double m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2); all += m; if (k * kSr / N > from) hi += m; }
    return 10.0 * std::log10 (hi / all);
}
// how much lies beside the note's overtones
double beside (const std::vector<float>& x, double from, double hz, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i) { const double t = juce::MathConstants<double>::twoPi * i / N; d[(size_t) i] = (float) (x[(size_t) (from * kSr) + (size_t) i] * (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t))); }
    f.performRealOnlyForwardTransform (d.data(), true);
    double on = 1e-20, off = 1e-20;
    const double bin = kSr / N;
    for (int k = 30; k < N / 2 && k * bin < 18000.0; ++k)
    {
        const double fr = k * bin, m = std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2), h = std::round (fr / hz);
        (h >= 1 && std::abs (fr - h * hz) < 7 * bin ? on : off) += m;
    }
    return 10.0 * std::log10 (off / on);
}
using Set = std::vector<std::pair<int, float>>;
std::unique_ptr<MajonezProcessor> plain (const Set& set = {})
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->setCores (1);
    p->loadPreset (0);
    for (const auto& kv : Set { { P::Impact, 0.f }, { P::Speed, 0.f }, { P::Chaos, 0.f }, { P::Limiter, 0.f }, { P::Att, 0.f }, { P::Rel, 0.3f }, { P::Dec, 1.f }, { P::Sus, 1.f }, { P::Net, 0.f }, { P::Fold, 0.f }, { P::Fm, 0.f },
                                { P::Focus, 0.f }, { P::SeedLock, 1.f }, { P::Nodes, 8.f }, { P::VelSens, 0.f } }) p->setValue (kv.first, kv.second);
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    for (const auto& kv : set) p->setValue (kv.first, kv.second);
    p->engine.syncSlots();
    return p;
}
juce::String db (double v) { return juce::String (juce::roundToInt (v)); }
juce::String db1 (double v) { return juce::String (v, 1); }
int presetNamed (MajonezProcessor& p, const char* name) { for (int i = 0; i < (int) p.presets.size(); ++i) if (p.presets[(size_t) i].name == name) return i; return -1; }
SynthView seen;
const VoiceView* newest (MajonezProcessor& p) { p.engine.synth.view.read (seen); return seen.newest >= 0 ? &seen.voices[(size_t) seen.newest] : nullptr; }


// the loudest partial near a pitch (Hz), and how strong it is (dB)
double strength (const std::vector<float>& x, double from, double hz, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT f (order);
    std::vector<float> d ((size_t) (2 * N), 0.f);
    for (int i = 0; i < N; ++i) d[(size_t) i] = x[(size_t) (from * kSr) + (size_t) i] * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / N));
    f.performRealOnlyForwardTransform (d.data(), true);
    double e = 1e-20;
    for (int k = (int) (hz * 0.985 / kSr * N); k <= (int) (hz * 1.015 / kSr * N) + 1; ++k) e += std::pow ((double) d[(size_t) (2 * k)], 2) + std::pow ((double) d[(size_t) (2 * k + 1)], 2);
    return 10.0 * std::log10 (e) - 20.0 * std::log10 (N * 0.25);
}
double sharpest (const std::vector<float>& x) { double j = 0.0; for (size_t i = 2; i < x.size(); ++i) j = std::max (j, (double) std::abs (x[i] - 2.f * x[i - 1] + x[i - 2])); return j; }
bool sound (const std::vector<float>& x) { for (float v : x) if (! std::isfinite (v) || std::abs (v) > 4.f) return false; return true; }

// a recording to play: a held tone with overtones
void giveSample (MajonezProcessor& p)
{
    std::vector<float> x ((size_t) (1.5 * kSr));
    for (size_t i = 0; i < x.size(); ++i) { double v = 0.0; for (int h = 1; h <= 14; ++h) v += std::sin (juce::MathConstants<double>::twoPi * std::fmod (220.0 * h * (double) i / kSr, 1.0) + h) / h; x[i] = (float) (0.35 * v * std::min (1.0, (double) i / 2000.0)); }
    p.setSample (Sample::make ("tone", x.data(), (int) x.size(), kSr));
}

void sourceTests()
{
    // rush against how the distances really change, flight against how fast the nodes really go
    auto p = plain ({ { P::Speed, 0.6f }, { P::Chaos, 0.2f }, { P::Nodes, 16.f } });
    std::array<float, 16> was {}, wx {}, wy {};
    int right = 0, all = 0; double fast = 0.0, most = 0.0; int nF = 0; bool first = true;
    run (*p, 3.0, { { 0.0, 57, 100 } }, [&] (double t)
    {
        const auto* v = newest (*p);
        if (v == nullptr || t < 0.5) return;
        const float ox = (p->value (P::ObsX) - 0.5f) * kFieldW, oy = (p->value (P::ObsY) - 0.5f) * kFieldH;
        for (size_t i = 0; i < 16; ++i)
        {
            const float d = std::hypot (v->x[i] - ox, v->y[i] - oy);
            if (! first && std::abs (d - was[i]) > 0.0015f && std::abs (v->rush[i]) > 0.05f) { ++all; right += (d < was[i]) == (v->rush[i] > 0.f); }
            if (! first) { fast += v->flight[i]; ++nF; }
            most = std::max (most, (double) std::abs (v->rush[i]));
            was[i] = d;
        }
        first = false;
    });
    expect (all > 200 && right > 0.93 * all && most < 1.0, "rush: up as a node comes at the Observer, down as it flies away (" + juce::String (right) + " of " + juce::String (all) + " looks, at most " + juce::String (most, 2) + ")");
    auto still = plain ({ { P::Nodes, 16.f } });
    double idle = 0.0; run (*still, 1.0, { { 0.0, 57, 100 } }, [&] (double t) { const auto* v = newest (*still); if (v != nullptr && t > 0.5) for (size_t i = 0; i < 16; ++i) idle = std::max (idle, (double) std::max (v->flight[i], std::abs (v->rush[i]))); });
    expect (fast / nF > 0.2 && idle < 0.1, "flight: how fast they go (" + juce::String (fast / nF, 2) + " on average; standing still " + juce::String (idle, 3) + ")");
    // linked: they move a knob, node by node, and an effect or a send as one
    auto linked = [] (int src, float speed) { auto q = plain ({ { P::Speed, speed }, { P::Nodes, 16.f }, { P::Cutoff, 0.5f } }); const int k = q->addLink (src, P::Cutoff); if (k >= 0) { q->links[(size_t) k].lo = -0.4f; q->links[(size_t) k].hi = 0.4f; q->linksChanged(); } return run (*q, 1.0, { { 0.0, 57, 100 } }); };
    auto dry = [] (float speed) { return run (*plain ({ { P::Speed, speed }, { P::Nodes, 16.f }, { P::Cutoff, 0.5f } }), 1.0, { { 0.0, 57, 100 } }); };
    expect (apart (linked (Src::Rush, 0.4f), dry (0.4f)) > 0.01 && apart (linked (Src::Flight, 0.4f), dry (0.4f)) > 0.01 && apart (linked (Src::Rush, 0.f), dry (0.f)) < 0.2 * apart (linked (Src::Rush, 0.6f), dry (0.6f)), "linked to the filter both are heard, and rush does next to nothing to a still swarm");
    expect (canLink (Src::Rush, Scope::Global) && canLink (Src::Flight, Scope::Node) && srcFromId ("rush") == Src::Rush && srcFromId ("flight") == Src::Flight && srcFromId ("drift") == Src::Drift && srcFromId ("mac4") == Src::Mac4, "... and are saved by name, as the others");
}

void springTests()
{
    // one node: its pitch at the start of a note and later on
    auto off = [] (float k, int vel, double t0) {
        auto p = plain ({ { P::Spring, k }, { P::Nodes, 6.f }, { P::Speed, 0.f } });
        double far = 0.0;
        run (*p, t0 + 0.5, { { 0.0, 57, vel } }, [&] (double t) { const auto* v = newest (*p); if (v != nullptr && t > t0) for (size_t i = 0; i < 6; ++i) far = std::max (far, (double) std::abs (v->spring[i]) * 100.0); });
        return far;
    };
    const double soft = off (0.5f, 20, 0.0), hard = off (0.5f, 127, 0.0), later = off (0.5f, 127, 2.5);
    expect (hard > 25.0 && hard < 60.0 && soft < 0.7 * hard && soft > 5.0, "spring: a new note knocks the nodes off pitch, harder playing further (" + db (soft) + " and " + db (hard) + " cents)");
    expect (later < 1.5, "... and they come to rest on it (" + db1 (later) + " cents after 2.5 s)");
    // heard: at the start the pitches are apart
    const auto dry = run (*plain ({ { P::Nodes, 6.f } }), 1.0, { { 0.0, 57, 100 } }), wet = run (*plain ({ { P::Nodes, 6.f }, { P::Spring, 0.5f } }), 1.0, { { 0.0, 57, 100 } }), none = run (*plain ({ { P::Nodes, 6.f }, { P::Spring, 0.f } }), 1.0, { { 0.0, 57, 100 } });
    expect (apart (dry, wet) > 0.02 && apart (dry, none) == 0.0, "... heard, and nothing at all when it is off");
    // hits and walls knock it again, long after the note began
    auto again = [] (Set set) {
        auto p = plain (set);
        double far = 0.0;
        run (*p, 5.0, { { 0.0, 57, 110 } }, [&] (double t) { const auto* v = newest (*p); if (v != nullptr && t > 3.0) for (size_t i = 0; i < 8; ++i) far = std::max (far, (double) std::abs (v->spring[i]) * 100.0); });
        return far;
    };
    const double walls = again ({ { P::Spring, 0.5f }, { P::Speed, 0.6f }, { P::Scale, 0.4f } }), hits = again ({ { P::Spring, 0.5f }, { P::Speed, 0.6f }, { P::Scale, 0.4f }, { P::Trig, 1.f } }), rest = again ({ { P::Spring, 0.5f } });
    expect (walls > 8.0 && hits > 15.0 && rest < 3.0, "... a bounce off the Boundary or a hit sets it off again (" + db (walls) + ", " + db (hits) + "; left alone " + db1 (rest) + " cents)");
}

const char* kKind[] = { "pool", "stones", "soap", "prism", "mirrors" };

void refractBasics()
{
    const Set moving { { P::Speed, 0.3f }, { P::Chaos, 0.35f }, { P::Nodes, 22.f }, { P::Focus, 0.8f }, { P::Reach, 0.6f }, { P::Cutoff, 0.65f }, { P::Detune, 0.1f } };
    auto with = [&] (Set more) { auto s = moving; s.insert (s.end(), more.begin(), more.end()); return plain (s); };
    const std::vector<Ev> chord { { 0.0, 45, 100 }, { 0.0, 52, 100 }, { 0.0, 60, 100 } };
    const auto dry = run (*with ({}), 4.0, chord);
    // down: the sound as it was, to the last digit, whatever else is set
    double most = 0.0;
    for (int k = 0; k < 5; ++k) most = std::max (most, apart (dry, run (*with ({ { P::RefKind, (float) k }, { P::RefNear, 1.f }, { P::RefDist, 1.f }, { P::RefTurn, 1.f }, { P::PoolHz, 1.f }, { P::Stone, 0.f }, { P::SoapRate, 1.f }, { P::PrismCut, 0.f }, { P::Twinkle, 1.f } }), 4.0, chord)));
    expect (most == 0.0, "refract down: the same sound to the last digit, whichever kind and however it is set");
    // up: heard, and about as loud
    juce::String how; bool heard = true, even = true;
    for (int k = 0; k < 5; ++k)
        for (float a : { 0.3f, 0.65f, 1.f })
        {
            const auto x = run (*with ({ { P::RefKind, (float) k }, { P::Refr, a } }), 4.0, chord);
            const double l = level (x, 0.5, 4.0) - level (dry, 0.5, 4.0);
            heard = heard && apart (x, dry) > 0.01; even = even && std::abs (l) < 2.2 && sound (x);
            how << (a < 0.4f ? juce::String (k > 0 ? ", " : "") + kKind[k] : juce::String()) << " " << db1 (l);
        }
    expect (heard && even, "refract up: heard, and about as loud (" + how + " dB)");
    // near the Observer: only what it hears splits. everywhere: all of it
    double farSplit = 0.0, nearSplit = 0.0, least = 1.0; bool whole = true;
    for (float mode : { 0.f, 1.f })
    {
        auto p = with ({ { P::RefKind, 1.f }, { P::Refr, 1.f }, { P::RefNear, mode }, { P::Reach, 0.35f } });
        run (*p, 2.0, { { 0.0, 57, 100 } }, [&] (double t)
        {
            const auto* v = newest (*p);
            if (v == nullptr || t < 0.5) return;
            for (size_t i = 0; i < 22; ++i)
            {
                if (mode > 0.5f) { least = std::min (least, (double) v->split[i]); continue; }
                if (v->w[i] < 0.001f) farSplit = std::max (farSplit, v->split[i] > 0.6f ? 1.0 : 0.0);          // (they close in a moment)
                if (v->w[i] > 0.6f) nearSplit = std::max (nearSplit, (double) v->split[i]);
                whole = whole && v->refKind == 1;
            }
        });
    }
    expect (farSplit == 0.0 && nearSplit > 0.98 && least > 0.98 && whole, "splits: near the Observer only the nodes it hears are split, everywhere all of them");
    // the twin goes as far as distance says, and round
    auto p = with ({ { P::RefKind, 1.f }, { P::Refr, 1.f }, { P::RefNear, 1.f }, { P::RefDist, 0.5f }, { P::RefTurn, 0.7f } });
    double off = 0.0, turned = 0.0; float a0 = -9.f;
    run (*p, 2.0, { { 0.0, 57, 100 } }, [&] (double t) { const auto* v = newest (*p); if (v == nullptr || t < 0.5) return; for (size_t i = 0; i < 22; ++i) off = std::max (off, std::abs (std::hypot (v->tx[i] - v->x[i], v->ty[i] - v->y[i]) - 0.5)); const float a = std::atan2 (v->ty[3] - v->y[3], v->tx[3] - v->x[3]); if (a0 > -8.f) turned += std::abs (std::remainder (a - a0, kTwoPi)); a0 = a; });
    expect (off < 0.01 && turned > 3.0, "... a twin is as far from its node as distance says, and circles it (" + juce::String (turned / kTwoPi, 1) + " rounds in 1.5 s)");
}

void kindTests()
{
    // one still note, a pure tone to hear the twins beside
    auto tone = [] (Set more) { Set s { { P::Nodes, 12.f }, { P::Detune, 0.f }, { P::FmSoft, 1.f }, { P::RefNear, 1.f }, { P::Refr, 1.f }, { P::RefTurn, 0.f } }; s.insert (s.end(), more.begin(), more.end()); return s; };
    const double f = hzOf (57);
    juce::String how; bool right = true;
    const double want[] = { 1.0, 4.0 / 3.0, 1.5, 2.4 };
    for (int k = 0; k < 4; ++k)
    {
        const auto x = run (*plain (tone ({ { P::RefKind, 1.f }, { P::Stone, (float) k } })), 1.6, { { 0.0, 57, 100 } });
        const double there = strength (x, 0.6, f * want[k]), beside = std::max (strength (x, 0.6, f * 1.19), strength (x, 0.6, f * 1.8));
        right = right && there > beside + 30.0; how << " " << db (there - beside);
    }
    expect (right, "stones: the twins sing the same note, a fourth, a fifth, and an octave and a minor third (" + how.trim() + " dB over what lies between)");
    {
        // on the scale (C major): a fourth above F is A sharp, which isn't in it
        auto p = plain (tone ({ { P::RefKind, 1.f }, { P::Stone, 1.f }, { P::Snap, 2.f }, { P::Root, 0.f }, { P::ScaleType, 1.f } }));
        const auto mask = scaleMask ((int) p->value (P::ScaleType));
        bool in = true;
        run (*p, 0.6, { { 0.0, 53, 100 } }, [&] (double t) { const auto* v = newest (*p); if (v == nullptr || t < 0.3) return; for (size_t i = 0; i < 12; ++i) { const int n = (int) std::lround ((float) v->note + v->tpitch[i]); in = in && ((mask >> (n % 12)) & 1) && std::abs ((float) v->note + v->tpitch[i] - (float) n) < 0.01f && n > 53; } });
        expect (in, "... with the scale snap on, the nearest note of the scale");
    }
    {
        // pool: what is added are overtones of the note, about where the knob says
        const auto d = run (*plain (tone ({ { P::Refr, 0.f } })), 2.6, { { 0.0, 45, 100 } });
        juce::String at; bool on = true; double last = 0.0;
        for (float k : { 0.25f, 0.75f })
        {
            auto x = run (*plain (tone ({ { P::RefKind, 0.f }, { P::PoolHz, k } })), 2.6, { { 0.0, 45, 100 } });
            for (size_t i = 0; i < x.size(); ++i) x[i] -= d[i];
            const double b = beside (x, 1.0, hzOf (45), 16);
            double c = 0.0, e = 1e-20; for (int h = 2; h < 100; ++h) { const double s = std::pow (10.0, strength (x, 1.0, hzOf (45) * h, 16) / 10.0); c += s * h * hzOf (45); e += s; }
            on = on && b < -8.0 && c / e > last * 1.5; last = c / e; at << " " << db (c / e) << " Hz (beside them " << db (b) << " dB)";
        }
        expect (on, "pool: the twins are overtones of their note, higher as overtones goes up:" + at);
    }
    {
        // prism: below the cut the nodes keep what they had; with the twins far out of the Observer's reach, what was above it is gone
        auto far = [&] (float a) { return run (*plain ({ { P::Nodes, 12.f }, { P::Detune, 0.1f }, { P::RefNear, 1.f }, { P::Refr, a }, { P::RefKind, 3.f }, { P::RefTurn, 0.f }, { P::RefDist, 1.f }, { P::Reach, 0.1f }, { P::Focus, 1.f }, { P::Scale, 0.1f }, { P::Speed, 0.1f }, { P::ObsX, 0.5f }, { P::ObsY, 0.5f } }), 2.0, { { 0.0, 45, 100 } }); };
        const auto a = far (0.f), b = far (1.f);
        const double low = strength (b, 0.6, hzOf (45), 16) - strength (a, 0.6, hzOf (45), 16), hi = strength (b, 0.6, hzOf (45) * 12, 16) - strength (a, 0.6, hzOf (45) * 12, 16);
        expect (std::abs (low) < 2.5 && hi < -9.0, "prism: the low half stays (" + db1 (low) + " dB) and the high half leaves with the twin (" + db1 (hi) + " dB where it is out of reach)");
        const auto c = run (*plain ({ { P::Nodes, 12.f }, { P::RefNear, 1.f }, { P::Refr, 0.15f }, { P::RefKind, 3.f } }), 2.0, { { 0.0, 45, 100 } }), d = run (*plain ({ { P::Nodes, 12.f } }), 2.0, { { 0.0, 45, 100 } });
        double worst = 0.0; for (int h : { 1, 3, 4, 6, 9 }) worst = std::max (worst, std::abs (strength (c, 0.6, hzOf (45) * h, 16) - strength (d, 0.6, hzOf (45) * h, 16)));
        expect (worst < 2.5, "... hardly open, the two halves are still the one sound (within " + db1 (worst) + " dB)");
    }
    {
        // mirrors: copies on C5 and up, whatever is played; steady, or flickering
        auto wob = [&] (float tw) { auto x = run (*plain (tone ({ { P::RefKind, 4.f }, { P::Twinkle, tw } })), 6.0, { { 0.0, 45, 100 } }); double lo = 1e9, hi = -1e9; for (double t = 3.5; t < 5.8; t += 0.04) { const double s = strength (x, t, 880.0, 11); lo = std::min (lo, s); hi = std::max (hi, s); } return hi - lo; };
        auto x = run (*plain (tone ({ { P::RefKind, 4.f } })), 6.0, { { 0.0, 45, 100 } }), d = run (*plain (tone ({ { P::Refr, 0.f } })), 6.0, { { 0.0, 45, 100 } });
        for (size_t i = 0; i < x.size(); ++i) x[i] -= d[i];
        const double up = above (x, 4.0, 500.0, 15), first = level (x, 0.1, 0.4), later = level (x, 4.0, 5.0);
        const double steady = wob (0.f), stars = wob (1.f);
        expect (up > -0.5 && later > first + 5.0, "mirrors: the copies are all above C5 and bloom slowly (" + db (later - first) + " dB louder after a few seconds)");
        expect (stars > steady + 5.0, "... and flicker with twinkle up (they move by " + db (stars) + " dB; steady " + db (steady) + ")");
    }
    {
        // soap: an even note's overtones come and go with the sweep
        auto sweep = [&] (float a) { auto x = run (*plain ({ { P::Nodes, 1.f }, { P::RefNear, 1.f }, { P::Refr, a }, { P::RefKind, 2.f }, { P::SoapRate, 0.52f } }), 4.0, { { 0.0, 45, 100 } }); double most = 0.0, l0 = 1e9, l1 = -1e9; for (int h : { 2, 3, 4, 5 }) { double lo = 1e9, hi = -1e9; for (double t = 0.5; t < 3.8; t += 0.1) { const double s = strength (x, t, 110.0 * h, 12); lo = std::min (lo, s); hi = std::max (hi, s); } most = std::max (most, hi - lo); } for (double t = 0.5; t < 3.8; t += 0.1) { const double l = level (x, t, t + 0.1); l0 = std::min (l0, l); l1 = std::max (l1, l); } return std::pair<double, double> (most, l1 - l0); };
        const auto a = sweep (0.f), b = sweep (1.f);
        expect (b.first > a.first + 12.0 && b.second < 4.0, "soap: its sweep takes overtones out and brings them back (by up to " + db (b.first) + " dB; without, " + db (a.first) + "), the whole staying even (within " + db1 (b.second) + " dB)");
    }
}

void smoothTests()
{
    // opened, closed, changed from kind to kind under a held chord: no clicks, and whole again at the end
    const std::vector<Ev> chord { { 0.0, 45, 100 }, { 0.0, 57, 100 }, { 0.0, 64, 100 } };
    const Set base { { P::Speed, 0.3f }, { P::Chaos, 0.35f }, { P::Nodes, 22.f }, { P::Cutoff, 0.6f }, { P::Detune, 0.1f }, { P::RefNear, 1.f }, { P::Att, 0.4f } };
    const double calm = sharpest (run (*plain (base), 6.0, chord));
    double worst = 0.0; juce::String how; bool closed = true;
    for (int k = 0; k < 6; ++k)
    {
        auto p = plain (base);
        p->setValue (P::RefKind, (float) (k % 5));
        const auto x = run (*p, 7.0, chord, [&] (double t)
        {
            p->setValue (P::Refr, t < 1.0 ? 0.f : t < 5.0 ? (std::fmod (t, 0.7) < 0.35 ? 1.f : 0.f) : 0.f);
            if (k == 5) { p->setValue (P::Refr, t > 5.0 ? 0.f : 1.f); p->setValue (P::RefKind, (float) ((int) (t * 3.0) % 5)); }
        });
        // (against the sharpest corner there is with the kind simply left open: the twins are brighter than the note)
        double open = calm;
        for (int j = 0; j < 5; ++j) if (k == 5 || j == k) { auto o = plain (base); o->setValue (P::RefKind, (float) j); o->setValue (P::Refr, 1.f); open = std::max (open, sharpest (run (*o, 7.0, chord))); }
        const double s = sharpest (x) / open;
        worst = std::max (worst, s); how << " " << (k < 5 ? kKind[k] : "one after another") << " " << juce::String (s, 1);
        const auto* v = newest (*p);
        closed = closed && v != nullptr && (v->refKind < 0 || (k % 5) == 4);              // (the mirrors' trails take a while)
    }
    expect (worst < 1.6 && closed, "opened, closed and changed under a held chord: no clicks, and all whole at the end (sharpest corner against left open:" + how + ")");
}

void togetherTests()
{
    // with everything else at once: still a sound
    bool good = true; juce::String bads;
    auto tryOut = [&] (const char* name, Set set, std::function<void (MajonezProcessor&, double)> f = {}, std::vector<Ev> evs = { { 0.0, 48, 100 }, { 0.2, 55, 90 }, { 0.6, 55, 0 }, { 0.7, 60, 120 }, { 1.4, 48, 0 }, { 1.5, 60, 0 } })
    {
        for (int k = 0; k < 5; ++k)
        {
            Set s { { P::Refr, 0.9f }, { P::RefKind, (float) k }, { P::Speed, 0.4f }, { P::Chaos, 0.3f }, { P::Spring, 0.4f }, { P::Rel, 0.4f } };
            s.insert (s.end(), set.begin(), set.end());
            auto p = plain (s);
            const auto x = run (*p, 2.0, evs, [&] (double t) { if (f) f (*p, t); });
            const double l = level (x, 0.1, 1.0);
            // (the engine silences a block that isn't a number, so a fault hides: it counts them)
            if (! sound (x) || p->engine.nanCount.load() > 0 || l < -70.0 || l > 0.0) { good = false; bads << " " << name << " (" << kKind[k] << " " << db (l) << ")"; }
        }
    };
    tryOut ("hits", { { P::Trig, 1.f }, { P::Sus, 0.2f } });
    tryOut ("coming in and dying away", { { P::NodeStart, 0.4f }, { P::NodeLen, 0.6f } });
    tryOut ("comb", { { P::FMode, 4.f }, { P::Res, 0.8f } });
    tryOut ("formant", { { P::FMode, 5.f } });
    for (float m : { 0.f, 1.f, 2.f, 3.f }) tryOut ("network", { { P::Net, 0.7f }, { P::NetMode, m } });
    tryOut ("fm, fold, soft, second table, noise", { { P::Fm, 0.6f }, { P::Fold, 0.6f }, { P::FmSoft, 0.4f }, { P::Lean, 0.5f }, { P::Noise, 0.3f } });
    tryOut ("fewer and more nodes", {}, [] (MajonezProcessor& p, double t) { p.setValue (P::Nodes, 4.f + 44.f * (float) (0.5 + 0.5 * std::sin (t * 9.0))); });
    // (nearly all of them gone in the same moment as the filter becomes another)
    tryOut ("one node left, another filter", { { P::Res, 0.9f }, { P::RefNear, 1.f }, { P::Net, 0.3f }, { P::NetMode, 1.f } }, [] (MajonezProcessor& p, double t) { const int k = (int) (t * 187.5); p.setValue (P::Nodes, k % 12 < 6 ? 48.f : 1.f); p.setValue (P::FMode, (float) ((k + 6) / 12 % 4)); p.setValue (P::FModel, (float) ((k + 6) / 48 % 4)); });
    tryOut ("poly legato", { { P::Mode, 3.f }, { P::RefNear, 1.f } });
    tryOut ("mono", { { P::Mode, 1.f }, { P::Glide, 0.3f } });
    tryOut ("two voices", { { P::Voices, 2.f }, { P::RefNear, 1.f } });
    tryOut ("beam, sees, sala, sends by place", { { P::Beam, 0.6f }, { P::Sees, 3.f }, { P::PlaceA, 1.f }, { P::PlaceB, 1.f }, { P::RefNear, 1.f } });
    tryOut ("the filter changed", {}, [] (MajonezProcessor& p, double t) { p.setValue (P::FMode, (float) ((int) (t * 5.0) % 6)); });
    expect (good, "refract with hits, node start and length, every network mode and filter, fm, fold, other play modes and sends: always a sound" + bads);
    // a recording: its twins read it too
    juce::String how; bool rec = true;
    for (int way = 0; way < 3; ++way)
        for (int k = 0; k < 5; ++k)
        {
            Set s { { P::Speed, 0.3f }, { P::RefNear, 1.f }, { P::RefKind, (float) k }, { P::SmpMix, 1.f }, { P::SmpMode, (float) way }, { P::Nodes, 12.f } };
            auto make = [&] (float a) { auto p = plain (s); p->setValue (P::Refr, a); giveSample (*p); return run (*p, 1.6, { { 0.0, 60, 100 } }); };
            const auto a = make (0.f), b = make (1.f);
            const double l = level (b, 0.2, 1.4) - level (a, 0.2, 1.4);
            if (! sound (b) || apart (a, b) < 0.005 || std::abs (l) > 5.0) { rec = false; how << " " << way << "/" << kKind[k] << " " << db1 (l); }
        }
    expect (rec, "... and on a recording, in keys, grains and overtones" + how);
    // other rates
    bool rates = true;
    for (double sr : { 44100.0, 96000.0, 192000.0 })
        for (int k = 0; k < 5; ++k)
        {
            // (on the heap: it is bigger than the whole stack a Windows program has)
            const auto owned = std::make_unique<MajonezProcessor>(); auto& p = *owned; p.setRateAndBufferSizeDetails (sr, 333); p.prepareToPlay (sr, 333); p.setCores (1); p.loadPreset (0);
            p.setValue (P::Refr, 1.f); p.setValue (P::RefKind, (float) k); p.setValue (P::RefNear, 1.f); p.setValue (P::Spring, 0.5f); p.setValue (P::Twinkle, 0.5f);
            juce::AudioBuffer<float> b (2, 333); double e = 0.0; bool fine = true;
            for (int i = 0; i < 100; ++i) { juce::MidiBuffer m; if (i == 0) for (int n : { 24, 60, 100 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 3); b.clear(); p.processBlock (b, m); for (int j = 0; j < 333; ++j) { const float v = b.getSample (0, j); fine = fine && std::isfinite (v) && std::abs (v) < 4.f; e += v * v; } }
            rates = rates && fine && e > 0.01;
        }
    expect (rates, "... at 44.1, 96 and 192 kHz, from C1 to E7");
}

} // namespace

bool refractTests()
{
    std::printf ("\n-- rush, flight, spring, refract\n");
    bad = 0;
    sourceTests(); springTests(); refractBasics(); kindTests(); smoothTests(); togetherTests();
    if (bad > 0) std::printf ("refract: FAILED\n");
    return bad == 0;
}

void refractShots (const juce::File& dir)
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->loadPreset (0);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* e = dynamic_cast<MajonezEditor*> (ed.get());
    if (e == nullptr) return;
    e->setScale (1.f);
    dir.createDirectory();
    auto go = [&] (const juce::String& name, int frames, bool play = true, float scale = 1.f) {
        juce::AudioBuffer<float> buf (2, 400);
        for (int f = 0; f < frames; ++f)
        {
            for (int k = 0; k < 2; ++k) { juce::MidiBuffer m; if (f == 0 && k == 0) for (int n : { 48, 60, 67 }) { m.addEvent (juce::MidiMessage::noteOff (1, n), 0); if (play) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 1); } buf.clear(); p->processBlock (buf, m); }
            e->tickForTests();
        }
        auto img = e->createComponentSnapshot (e->getLocalBounds(), true, scale);
        const auto file = dir.getChildFile (name);
        file.deleteFile();
        juce::FileOutputStream os (file);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    for (const auto& kv : Set { { P::Refr, 0.8f }, { P::Nodes, 24.f }, { P::Speed, 0.3f }, { P::Rel, 0.1f }, { P::Reach, 0.6f } }) p->setValue (kv.first, kv.second);
    e->openSectionForTests (ui::SRefract);
    static const char* names[] = { "pool", "stones", "soap", "prism", "mirrors" };
    for (int k = 0; k < 5; ++k)
    {
        p->setValue (P::RefKind, (float) k);
        go ("refract " + juce::String (k + 1) + " " + names[k] + ".png", 110, true, 1.5f);
    }
    p->setValue (P::Twinkle, 0.8f);
    go ("refract 6 stars.png", 100);
    p->setValue (P::RefKind, 1.f); p->setValue (P::RefNear, 1.f); p->setValue (P::Stone, 3.f);
    go ("refract 7 everywhere, let go.png", 90, false);
    p->setValue (P::Spring, 0.5f); p->setValue (P::Doppler, 0.1f);
    p->addLink (Src::Rush, P::Cutoff); p->addLink (Src::Flight, P::Refr);
    e->openSectionForTests (ui::SVoices);
    e->setLaneForTests (NT::Refr);
    go ("refract 8 voices, sources, lane.png", 60);
}
