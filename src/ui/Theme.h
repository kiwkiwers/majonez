// majonez: the look. Colours (the muted navy palette with the original accents), fonts (DM Sans, DM Mono), the panels,
// the drawing surfaces and the grain.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace mz::ui
{
struct Palette
{
    juce::Colour bg, bgHi, bgLo, fed, ink, pop, deep, wellC, f0, f1, f2, sky0, sky1, sky2, knobHi, knobLo, node,
                 keyW, keyW2, keyB, keySky, text, lab, pt, hd, line, txt, dark, surfTop, surfBot, panTop, panBot, slotBg, slotSel,
                 gold, amber, rod, cream, cyan, coral, mint, orchid, lav, sky, peach, red;
    float aPanTop = 0.32f, aPanBot = 0.5f, aSurfTop = 0.55f, aSurfBot = 0.7f, aWell = 0.6f, aLine = 0.18f, aPb = 0.06f;
};
const Palette& pal();
inline juce::Colour withA (juce::Colour c, float a) { return c.withAlpha (juce::jlimit (0.f, 1.f, a)); }
inline juce::Colour mixC (juce::Colour a, juce::Colour b, float t) { return a.interpolatedWith (b, juce::jlimit (0.f, 1.f, t)); }
inline juce::Colour mute (float a) { return withA (pal().line, a); }

// weight: 400, 500 or 700; size in CSS pixels
juce::Font sans (float px, int weight = 500);
juce::Font mono (float px, int weight = 500);
// the uppercase letter-spaced section heading
void heading (juce::Graphics& g, const juce::String& s, float x, float y);
juce::Font headingFont();

// the grain: a noise tile drawn lighter and darker (soft-light, roughly)
void grain (juce::Graphics& g, juce::Rectangle<float> r, float amount);
float grainAmount();                        // the global setting (0.15)
// a panel: gradient, hairline border, rounded 14
void panel (juce::Graphics& g, juce::Rectangle<float> r, float radius = 14.f);
// a drawing surface (the small canvases), rounded 8
void surface (juce::Graphics& g, juce::Rectangle<float> r, float grainA = 0.35f, float radius = 8.f);
// the well behind pills and boxes
void well (juce::Graphics& g, juce::Rectangle<float> r, float radius);
// the whole window's background
void background (juce::Graphics& g, juce::Rectangle<float> r);

// a source's colour
juce::Colour srcColour (int src);
} // namespace mz::ui
