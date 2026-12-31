#include "Theme.h"
#include "BinaryData.h"
#include "../engine/Defs.h"

namespace mz::ui
{
const Palette& pal()
{
    static const Palette p = [] {
        Palette x;
        auto c = [] (juce::uint32 rgb) { return juce::Colour (0xff000000u | rgb); };
        x.bg = c (0x202234); x.bgHi = c (0x2F334B); x.bgLo = c (0x161929); x.fed = c (0x1C1E2E); x.ink = c (0x171927); x.pop = c (0x1F2133);
        x.deep = c (0x111320); x.wellC = c (0x161929); x.f0 = c (0x2D3149); x.f1 = c (0x22253A); x.f2 = c (0x151728);
        x.sky0 = c (0x111320); x.sky1 = c (0x1F2237); x.sky2 = c (0x30344E); x.knobHi = c (0x3A3F5E); x.knobLo = c (0x1A1D2D);
        x.node = c (0x979BB7); x.keyW = c (0xEFEFF3); x.keyW2 = c (0xD2D3DD); x.keyB = c (0x1C1E2E); x.keySky = c (0xE5E6ED);
        x.text = c (0xFFF4D6); x.lab = c (0xAEB1C9); x.pt = c (0xD0D2E1); x.hd = c (0xD1A309); x.line = c (0xAEB1C9); x.txt = c (0xD0D2E1);
        x.dark = c (0x111320); x.surfTop = c (0x2D3148); x.surfBot = c (0x151728); x.panTop = c (0x373B59); x.panBot = c (0x161929);
        x.slotBg = c (0x1D2032); x.slotSel = c (0x313550);
        x.gold = c (0xFFD60A); x.amber = c (0xFFBF1C); x.rod = c (0xD1A309); x.cream = c (0xFFF4D6); x.cyan = c (0x49D6F5);
        x.coral = c (0xFF7B6B); x.mint = c (0x5EF0B5); x.orchid = c (0xE59BFF); x.lav = c (0xB9A8FF); x.sky = c (0x8FD8FF);
        x.peach = c (0xFFB48A); x.red = c (0xFF5A4E);
        return x;
    }();
    return p;
}

namespace
{
juce::Typeface::Ptr tf (const char* data, int size)
{
    return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
}
struct Faces
{
    juce::Typeface::Ptr sansR, sansM, sansB, monoR, monoM;
    Faces()
    {
        sansR = tf (BinaryData::DMSansRegular_ttf, BinaryData::DMSansRegular_ttfSize);
        sansM = tf (BinaryData::DMSansMedium_ttf, BinaryData::DMSansMedium_ttfSize);
        sansB = tf (BinaryData::DMSansBold_ttf, BinaryData::DMSansBold_ttfSize);
        monoR = tf (BinaryData::DMMonoRegular_ttf, BinaryData::DMMonoRegular_ttfSize);
        monoM = tf (BinaryData::DMMonoMedium_ttf, BinaryData::DMMonoMedium_ttfSize);
    }
};
Faces& faces() { static Faces f; return f; }
}

juce::Font sans (float px, int weight)
{
    auto& f = faces();
    auto t = weight >= 700 ? f.sansB : (weight >= 500 ? f.sansM : f.sansR);
    return juce::Font (juce::FontOptions (t).withPointHeight (px));
}
juce::Font mono (float px, int weight)
{
    auto& f = faces();
    return juce::Font (juce::FontOptions (weight >= 500 ? f.monoM : f.monoR).withPointHeight (px));
}
juce::Font headingFont() { return juce::Font (juce::FontOptions (faces().sansB).withPointHeight (10.5f).withKerningFactor (0.14f)); }

void heading (juce::Graphics& g, const juce::String& s, float x, float y)
{
    g.setFont (sans (11.5f, 500));
    g.setColour (C::sub);
    g.drawSingleLineText (s, juce::roundToInt (x), juce::roundToInt (y + 9.f));
}

float grainAmount() { return 0.15f; }

namespace
{
const juce::Image& grainTile()
{
    static juce::Image img = [] {
        // (in plain memory, never the graphics card's: it is shared by every window and every copy of majonez, and
        // the card can drop what it holds, when the host is minimized for one)
        juce::Image im (juce::Image::ARGB, 160, 160, true, juce::SoftwareImageType());
        uint32_t s = 99u;
        auto r = [&s] { s += 0x6D2B79F5u; uint32_t t = s; t = (t ^ (t >> 15)) * (t | 1u); t ^= t + (t ^ (t >> 7)) * (t | 61u); return (float) ((t ^ (t >> 14)) >> 8) / 16777216.f; };
        juce::Image::BitmapData bd (im, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 160; ++x)
            {
                const float u = (r() + r() + r() - 1.5f) * 0.9f;
                const float a = juce::jlimit (0.f, 1.f, std::abs (u) * 0.55f);
                bd.setPixelColour (x, y, (u > 0 ? juce::Colours::white : juce::Colours::black).withAlpha (a));
            }
        return im;
    }();
    return img;
}
}

void grain (juce::Graphics& g, juce::Rectangle<float> r, float amount)
{
    const float a = amount * grainAmount() / 0.55f;
    if (a <= 0.002f) return;
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (r.toNearestInt());
    g.setTiledImageFill (grainTile(), 0, 0, juce::jlimit (0.f, 1.f, a * 0.6f));
    g.fillRect (r);
}

void panel (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setColour (withA (C::field, 0.7f));
    g.fillRoundedRectangle (r, std::max (radius, 14.f));
    g.setColour (C::line);
    g.drawRoundedRectangle (r.reduced (0.5f), std::max (radius, 14.f), 1.f);
}

void surface (juce::Graphics& g, juce::Rectangle<float> r, float grainA, float radius)
{
    const auto& P = pal();
    juce::Graphics::ScopedSaveState ss (g);
    juce::Path clip; clip.addRoundedRectangle (r, radius);
    g.reduceClipRegion (clip);
    g.setGradientFill (juce::ColourGradient (withA (P.surfTop, P.aSurfTop), r.getX(), r.getY(), withA (P.surfBot, P.aSurfBot), r.getX(), r.getBottom(), false));
    g.fillRect (r);
    grain (g, r, grainA);
}

void well (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    const auto& P = pal();
    g.setColour (withA (P.wellC, P.aWell));
    g.fillRoundedRectangle (r, radius);
    g.setColour (mute (P.aLine));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.f);
}

void background (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& P = pal();
    g.setColour (P.bg);
    g.fillRect (r);
    {
        juce::ColourGradient cg (P.bgHi, r.getX() + r.getWidth() * 0.22f, r.getY() + r.getHeight() * 0.06f,
                                 P.bgHi.withAlpha (0.f), r.getX() + r.getWidth() * 0.22f + r.getWidth() * 0.7f * 0.62f, r.getY() + r.getHeight() * 0.06f, true);
        g.setGradientFill (cg);
        g.fillRect (r);
    }
    {
        juce::ColourGradient cg (P.bgLo, r.getX() + r.getWidth() * 0.98f, r.getBottom(),
                                 P.bgLo.withAlpha (0.f), r.getX() + r.getWidth() * 0.98f + r.getWidth() * 0.6f * 0.7f, r.getBottom(), true);
        g.setGradientFill (cg);
        g.fillRect (r);
    }
    grain (g, r, 0.55f);
}

juce::Colour noteColour (int pc)
{
    const int f = ((pc % 12 + 12) % 12) * 7 % 12;
    return juce::Colour::fromHSL ((float) ((45 + f * 30) % 360) / 360.f, 0.85f, 0.70f, 1.f);
}

juce::Colour voiceColour (int k)
{
    static const juce::Colour c[] = { juce::Colour (0xff8FD8FF), juce::Colour (0xff5EF0B5), juce::Colour (0xffFFB48A), juce::Colour (0xffE59BFF) };
    return c[((k % 4) + 4) % 4];
}

juce::Colour heatColour (float w)
{
    w = juce::jlimit (0.f, 1.f, w);
    if (w < 0.5f) return mixC (juce::Colour (0xff3A3F5E), juce::Colour (0xff979BB7), w * 2.f);
    return mixC (juce::Colour (0xffFFBF1C), juce::Colour (0xffFFF4D6), (w - 0.5f) * 2.f);
}

juce::Colour sectionHue (int s)
{
    static const juce::Colour c[] = { juce::Colour (0xff9DB4FF), juce::Colour (0xffFFB892), juce::Colour (0xff6FC8F2), juce::Colour (0xff86E0D0), juce::Colour (0xffC7B3FF),
                                      juce::Colour (0xffFFD60A), juce::Colour (0xffFF9FCF), juce::Colour (0xffC4F4FF), juce::Colour (0xffC6E98A), juce::Colour (0xffFF8F7A),
                                      juce::Colour (0xffAEB1C9) };
    return c[juce::jlimit (0, 10, s)];
}

juce::Colour rainbow (float u) { return juce::Colour::fromHSL (0.80f * juce::jlimit (0.f, 1.f, u), 0.9f, 0.72f, 1.f); }

juce::String sectionName (int s)
{
    static const char* n[] = { "voices", "timbre", "sample", "filter", "envelope", "field", "motion", "refract", "rhythm", "play", "" };
    return n[juce::jlimit (0, 10, s)];
}

int sectionOf (int p)
{
    switch (p)
    {
        case P::Nodes: case P::Spread: case P::SpreadDn: case P::Snap: case P::Tune: case P::Detune: case P::Octave: case P::Fine: case P::Doppler: case P::Spring:
        case P::Pan: case P::Width: case P::Root: case P::ScaleType: return SVoices;
        case P::Table: case P::Position: case P::Table2: case P::Lean: case P::Fm: case P::Ratio: case P::FmSoft: case P::FmFade: case P::FmFirst: case P::Net: case P::NetMode: case P::NetFirst: case P::RingFirst: case P::DriveFirst: case P::Fold: case P::Anchor: return STimbre;
        case P::SmpMix: case P::SmpMode: case P::SmpRoot: case P::SmpTune: case P::SmpFine: case P::SmpTrack: case P::SmpStart: case P::SmpEnd:
        case P::SmpLoop: case P::SmpLoopA: case P::SmpLoopB: case P::SmpFade: case P::SmpStagger: case P::SmpSpot: case P::SmpPlace: case P::SmpSpeed:
        case P::SmpGrain: case P::SmpDensity: case P::SmpJitter: return SSample;
        case P::FMode: case P::FModel: case P::Cutoff: case P::Res: case P::KeyTrack: case P::Noise: case P::FQuant:
        case P::FEnvAmt: case P::FEnvVel: case P::FEnvA: case P::FEnvD: case P::FEnvS: case P::FEnvR: return SFilter;
        case P::Att: case P::Dec: case P::Sus: case P::Rel: case P::NodeAtt: case P::NodeRel: case P::NodeLen: case P::NodeStart: case P::StartBy: case P::VelSens: case P::Level: return SEnvelope;
        case P::ObsX: case P::ObsY: case P::Reach: case P::Focus: case P::Shape: case P::Scale: case P::Spin: case P::Warp: case P::Bound: case P::SpinGrid: case P::SpinFree:
        case P::ObsMove: case P::ObsPace: case P::ObsGrid: case P::ObsFree: case P::Beam: case P::BeamSweep: return SField;
        case P::Speed: case P::Chaos: case P::Impact: case P::Path: case P::Orbit: case P::Scatter: case P::Gravity: case P::Repel: case P::Strobe: case P::SpeedGrid: case P::SpeedFree: return SMotion;
        case P::Refr: case P::RefKind: case P::RefNear: case P::RefDist: case P::RefTurn: case P::PoolHz: case P::Stone: case P::SoapRate: case P::PrismCut: case P::Twinkle: return SRefract;
        case P::Trig: case P::Sees: case P::HitsGrid: case P::HitsFree:
        case P::RytmOn: case P::RytmDiv: case P::RytmTuning: case P::RytmFold: case P::RytmLen: case P::RytmDepth: return STrigger;
        case P::Mode: case P::Voices: case P::Glide: case P::GlideFinger: case P::SwarmMode: case P::SeedLock:
        case P::LegStyle: case P::LegTime: case P::LegXfade: case P::LegBend: case P::LegSlope: case P::LegWindow: case P::LegRange:
        case P::LegRelFade: case P::LegAtkFade: case P::LegNode: return SPlay;
        default: return SNone;
    }
}

juce::Colour srcColour (int s)
{
    const auto& P = pal();
    switch (s)
    {
        case Src::Field: return P.amber;
        case Src::Rush: return P.sky;
        case Src::Flight: return juce::Colour (0xffC3EE82);
        case Src::NodeX: return P.peach;
        case Src::NodeY: return P.coral;
        case Src::NodeRnd: return P.lav;
        case Src::Hit: return P.cream;
        case Src::Drift: return P.mint;
        case Src::NodeSeq: return P.gold.interpolatedWith (P.orchid, 0.55f);
        case Src::Seq: return juce::Colour (0xffFFE066);
        case Src::Follow: return P.cyan.interpolatedWith (P.mint, 0.4f);
        case Src::CcA: return P.sky.interpolatedWith (P.mint, 0.5f);
        case Src::CcB: return P.coral.interpolatedWith (P.peach, 0.5f);
        case Src::Env2: return P.orchid;
        case Src::Env3: return P.mint.interpolatedWith (P.cyan, 0.45f);
        case Src::Lfo1: return P.coral;
        case Src::Lfo2: return P.lav;
        case Src::Lfo3: return P.peach;
        case Src::Vel: return P.lav;
        case Src::Lift: return P.lav.interpolatedWith (P.sky, 0.5f);
        case Src::Key: return P.gold;
        case Src::Press: return P.peach;
        case Src::Slide: return P.mint;
        case Src::Bend: return P.sky;
        case Src::NoteRnd: return P.orchid.interpolatedWith (P.cream, 0.35f);
        case Src::Pulse: return P.coral.interpolatedWith (P.gold, 0.4f);
        case Src::Wheel: return P.cyan;
        case Src::Aftertouch: return P.peach;
        case Src::Expr: return P.cyan;
        case Src::Mac1: return P.gold;
        case Src::Mac2: return P.mint;
        case Src::Mac3: return P.orchid;
        case Src::Mac4: return P.coral;
        default: return P.cream;
    }
}
} // namespace mz::ui
