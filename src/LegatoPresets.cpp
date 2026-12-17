#include "LegatoPresets.h"

namespace mz
{
const std::vector<int>& legatoParams()
{
    static const std::vector<int> p { P::LegStyle, P::LegTime, P::LegXfade, P::LegBend, P::LegSlope, P::LegWindow, P::LegRange,
                                      P::LegRelFade, P::LegAtkFade, P::LegNode };
    return p;
}

namespace
{
// SIPS legato: XTime, AtkFade, NodeVol, BTime, Slope x10, Bend, RlsFade (ms, %, %, ms, x10, ct, %)
LegatoPreset sips (const char* name, const char* who, int x, int atk, int node, int bt, int slope, int bend, int rls)
{
    return { name, "from the SIPS legato script",
             juce::String ("by ") + who + ", from the SIPS legato script: crossfade " + juce::String (x) + " ms, bend " + juce::String (bend)
                 + " ct over " + juce::String (bt) + " ms",
             { { P::LegStyle, 1.f }, { P::LegXfade, (float) x * 0.001f }, { P::LegAtkFade, (float) atk * 0.01f }, { P::LegNode, (float) node * 0.01f },
               { P::LegTime, (float) bt * 0.001f }, { P::LegSlope, (float) slope * 0.1f }, { P::LegBend, (float) bend }, { P::LegRelFade, (float) rls * 0.01f } } };
}
}

const std::vector<LegatoPreset>& legatoPresets()
{
    static const std::vector<LegatoPreset> v = [] {
        std::vector<LegatoPreset> a;
        const juce::String own = "majonez";
        // for synths, swarms and pads
        a.push_back ({ "smooth pad", own, "pads and drones: a slow glide, a long crossfade that comes up quickly and fills the dip",
                       { { P::LegStyle, 0.f }, { P::LegTime, 0.30f }, { P::LegXfade, 0.25f }, { P::LegAtkFade, 0.45f }, { P::LegNode, 0.75f }, { P::LegRelFade, 1.f } } });
        a.push_back ({ "synth portamento", own, "a mono-synth lead's slide, played as chords: quick, clean, no dip",
                       { { P::LegStyle, 0.f }, { P::LegTime, 0.07f }, { P::LegXfade, 0.02f }, { P::LegAtkFade, 1.f }, { P::LegNode, 0.5f }, { P::LegRelFade, 0.6f } } });
        a.push_back ({ "tight keys", own, "keys, plucks and mallets: notes run into each other without a new attack, hardly a glide",
                       { { P::LegStyle, 0.f }, { P::LegTime, 0.025f }, { P::LegXfade, 0.012f }, { P::LegAtkFade, 0.3f }, { P::LegNode, 0.8f }, { P::LegRelFade, 0.5f },
                         { P::LegWindow, 0.03f } } });
        a.push_back ({ "vocal slur", own, "a sung line: the notes lean into each other, wide leaps more, without the slide of a glide",
                       { { P::LegStyle, 1.f }, { P::LegBend, 35.f }, { P::LegSlope, 2.2f }, { P::LegTime, 0.11f }, { P::LegXfade, 0.09f }, { P::LegAtkFade, 0.25f },
                         { P::LegNode, 0.7f }, { P::LegRelFade, 0.7f } } });
        a.push_back ({ "tape glide", own, "slow, lazy and a little seasick: the pitch slides the whole way",
                       { { P::LegStyle, 0.f }, { P::LegTime, 0.35f }, { P::LegXfade, 0.18f }, { P::LegAtkFade, 1.f }, { P::LegNode, 0.5f }, { P::LegRelFade, 1.f } } });
        a.push_back ({ "guitar hammer-on", own, "a string hammered or pulled off: no glide, a short bend into the note, the old one gone at once",
                       { { P::LegStyle, 1.f }, { P::LegBend, 18.f }, { P::LegSlope, 1.5f }, { P::LegTime, 0.035f }, { P::LegXfade, 0.015f }, { P::LegAtkFade, 0.2f },
                         { P::LegNode, 0.85f }, { P::LegRelFade, 0.2f }, { P::LegRange, 5.f } } });
        // the SIPS legato script's own (in its menu's order)
        a.push_back (sips ("clarinet 1", "the script's author (BB)",       60, 100, 50,  60, 50, 10, 100));
        a.push_back (sips ("bassoon", "Theo Krueger (TK1)",                  82,  27, 60,  57, 10, 44, 100));
        a.push_back (sips ("cello 1", "Theo Krueger (TK2)",                 477,  37, 66, 127, 34, 43,  10));
        a.push_back (sips ("cello 2", "Andrew Keresztes (AK1)",              85,  26, 65, 135, 28, 22,  34));
        a.push_back (sips ("clarinet 2", "Theo Krueger (TK3)",               89,  20, 45,  66, 16, 29, 100));
        a.push_back (sips ("flute", "Theo Krueger (TK4)",                    69,  20, 34,  23, 15, 24, 100));
        a.push_back (sips ("french horn 1", "Theo Krueger (TK5)",           158,  53, 78, 123, 20, 44, 100));
        a.push_back (sips ("french horn 2", "Andrew Keresztes (AK2)",        98,  12, 90,  63, 20, 44,  24));
        a.push_back (sips ("horn section", "Andrew Keresztes (AK3)",        316,  13, 90,  79, 28, 13,  24));
        a.push_back (sips ("oboe", "Theo Krueger (TK6)",                     74,  22, 53,  55, 13, 38,  54));
        a.push_back (sips ("piccolo flute", "Theo Krueger (TK7)",            71,  22, 46,  54, 13, 23, 100));
        a.push_back (sips ("trombone", "Theo Krueger (TK8)",                114,  47, 68, 138, 35, 52, 100));
        a.push_back (sips ("trumpet 1", "Theo Krueger (TK9)",                66,  48, 67,  78, 18, 64, 100));
        a.push_back (sips ("trumpet 2", "Andrew Keresztes (AK4)",            24,  10, 47,  24, 18, 22,   5));
        a.push_back (sips ("violin 1", "Theo Krueger (TK10)",                81,  27, 61,  43, 14, 16, 100));
        a.push_back (sips ("violin 2", "Andrew Keresztes (AK5)",            105,  10, 53, 151, 30, 16,  22));
        a.push_back (sips ("violin section 1", "Theo Krueger (TK11)",       180,  37, 66,  58, 23, 20, 100));
        a.push_back (sips ("violin section 2", "Andrew Keresztes (AK6)",    248,  26, 61,  57, 28,  9,  84));
        return a;
    }();
    return v;
}
} // namespace mz
