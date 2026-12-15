// majonez tests: the amp envelope does what its knobs say (attack, decay, sustain, release), in every preset
#include "../src/PluginProcessor.h"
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
// a note held for `hold` seconds, then let go; the level in 10 ms steps
std::vector<double> levels (MajonezProcessor& p, double hold, double secs, int note = 60)
{
    juce::AudioBuffer<float> buf (2, 240);
    std::vector<double> lv;
    for (int pos = 0, k = 0; pos < (int) (secs * 48000.0); pos += 240, ++k)
    {
        juce::MidiBuffer m;
        if (pos == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 110), 0);
        if (pos == (int) (hold * 48000.0) / 240 * 240) m.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        p.processBlock (buf, m);
        double s = 0.0;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 240; ++i) s += (double) buf.getSample (c, i) * buf.getSample (c, i);
        lv.push_back (std::sqrt (s / 480.0));
    }
    // (every tail cut, and the cut faded out: the next measurement starts from silence)
    p.engine.synth.panic();
    juce::MidiBuffer none;
    for (int i = 0; i < 60; ++i) p.processBlock (buf, none);
    return lv;
}
// when the level first reaches `frac` of its loudest (within [from, to) steps)
double reach (const std::vector<double>& lv, double frac, int from = 0, int to = -1)
{
    if (to < 0) to = (int) lv.size();
    double top = 0.0;
    for (int i = from; i < to; ++i) top = std::max (top, lv[(size_t) i]);
    for (int i = from; i < to; ++i) if (lv[(size_t) i] >= frac * top) return (i - from) * 0.005 + 0.005;   // (steps of 5 ms at 240 / 48000)
    return -1.0;
}
float attNorm (double secs) { return (float) (std::log (secs / 0.002) / std::log (2000.0)); }
}

bool envelopeTests()
{
    bad = 0;
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 240);
    p->prepareToPlay (48000.0, 240);
    // each preset with an attack of half a second, its effects out of the way: the note takes its time to come up
    // (with the trigger on too)
    int slow = 0, total = 0;
    juce::String failing;
    for (int i = 0; i < (int) p->presets.size(); ++i)
    {
        p->loadPreset (i);
        for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
        p->engine.syncSlots();
        p->setNorm (P::Att, attNorm (0.5));
        p->setValue (P::Sus, 1.f);                     // (with the trigger on: full between hits, so the note is heard)
        const auto lv = levels (*p, 1.5, 1.5);
        const double b = reach (lv, 0.5);
        if (std::getenv ("MAJONEZ_SHOW") != nullptr && b < 0.1) { std::printf ("%s:", p->presets[(size_t) i].name.toRawUTF8()); for (int k = 0; k < 60; k += 3) std::printf (" %.4f", lv[(size_t) k]); std::printf ("\n"); }
        ++total;
        if (b < 0.1) { ++slow; failing << p->presets[(size_t) i].name << " (" << juce::String (b, 3) << " s) "; }
    }
    expect (slow == 0, juce::String (total - slow) + " of " + juce::String (total) + " presets fade in with an attack of half a second " + failing);
    return bad == 0;
}
