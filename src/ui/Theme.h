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

// ---- the colour system: hue says what a thing is (its note, its section, the source moving it), brightness how
// much you hear it, white a hit, red only too loud
namespace C
{
const juce::Colour win { 0xff181A29 }, field { 0xff12141F }, card { 0xff1E2134 }, track { 0xff2A2D44 }, dim { 0xff4A4E6B },
                   quiet { 0xff8A8EAA }, sub { 0xffAEB1C9 }, body { 0xffD0D2E1 }, cream { 0xffFFF4D6 }, gold { 0xffFFD60A },
                   amber { 0xffFFBF1C }, hot { 0xffFF5A4E }, ok { 0xff5EF0B5 }, line { 0x1aAEB1C9 };
}
// a note's colour: its place on the circle of fifths, so the notes of a chord sit close and a clash stands apart
juce::Colour noteColour (int pitchClass);
// the colours of the voices (the keys you hold), in turn
juce::Colour voiceColour (int k);
// quiet to loud
juce::Colour heatColour (float w);
// a place in the rainbow (0 red .. 1 violet), as pale as light through glass
juce::Colour rainbow (float u);
// the ten sections: voices, timbre, sample, filter, envelope, field, motion, refract, rhythm, play
enum Section { SVoices, STimbre, SSample, SFilter, SEnvelope, SField, SMotion, SRefract, STrigger, SPlay, SNone };
juce::Colour sectionHue (int section);
int sectionOf (int param);              // which section a synth parameter lives in (SNone: none)
juce::String sectionName (int section);
} // namespace mz::ui
