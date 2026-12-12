#include "PlayViews.h"

namespace mz::ui
{
// ---------------------------------------------------------------- bend / wheel
Strip::Strip (UiHost& h, bool isBend) : host (h), bend (isBend) { value = bend ? 0.5f : 0.f; }

void Strip::set (float y)
{
    value = clamp01 (1.f - (y - 4.f) / ((float) getHeight() - 8.f));
    auto& pr = host.proc();
    (bend ? pr.stripBend : pr.stripWheel).store (value);
    repaint();
}
void Strip::mouseDown (const juce::MouseEvent& e) { set (e.position.y); }
void Strip::mouseDrag (const juce::MouseEvent& e) { set (e.position.y); }
void Strip::mouseUp (const juce::MouseEvent&)
{
    if (! bend) return;
    value = 0.5f;
    host.proc().stripBend.store (0.5f);
    repaint();
}
void Strip::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp (bend ? "pitch bend: drag up or down, it springs back" : "mod wheel: drag up or down. link it to any knob from the mod wheel source");
}
void Strip::tick()
{
    auto& s = host.proc().engine.synth;
    const float v = bend ? (s.uiBend.load() + 1.f) * 0.5f : s.uiWheel.load();
    if (! isMouseButtonDown() && std::abs (v - shown) > 0.002f) { value = v; }
    if (value != shown) { shown = value; repaint(); }
}
void Strip::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    well (g, r, 7.f);
    const float h = r.getHeight() - 8.f;
    if (bend)
    {
        g.setColour (mute (0.3f)); g.fillRect (r.getX() + 4.f, r.getCentreY() - 0.5f, r.getWidth() - 8.f, 1.f);
        const float y = r.getY() + 4.f + (1.f - value) * h;
        g.setColour (withA (Pl.sky, 0.55f));
        g.fillRect (r.getX() + 5.f, std::min (y, r.getCentreY()), r.getWidth() - 10.f, std::abs (y - r.getCentreY()));
        g.setColour (Pl.cream); g.fillRoundedRectangle (r.getX() + 3.f, y - 2.f, r.getWidth() - 6.f, 4.f, 2.f);
    }
    else
    {
        g.setColour (withA (Pl.sky, 0.55f));
        g.fillRoundedRectangle (r.getX() + 5.f, r.getY() + 4.f + (1.f - value) * h, r.getWidth() - 10.f, value * h, 2.f);
        g.setColour (Pl.cream); g.fillRoundedRectangle (r.getX() + 3.f, r.getY() + 4.f + (1.f - value) * h - 2.f, r.getWidth() - 6.f, 4.f, 2.f);
    }
}

// ---------------------------------------------------------------- keys
Keys::Keys (UiHost& h) : host (h) { host.proc().keyboard.addListener (this); latched.fill (false); soundingPrev.fill (false); }
Keys::~Keys() { host.proc().keyboard.removeListener (this); }

int Keys::whiteIndex (int n)
{
    static const int idx[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    return ((n - kLow) / 12) * 7 + idx[n % 12];
}

juce::Rectangle<float> Keys::keyRect (int n) const
{
    const float ww = (float) getWidth() / 21.f, h = (float) getHeight();
    if (! isBlack (n)) return { (float) whiteIndex (n) * ww, 0.f, ww, h };
    const float x = (float) (whiteIndex (n - 1) + 1) * ww - 13.f;
    return { x, 0.f, 26.f, h * 0.62f };
}

int Keys::keyAt (juce::Point<float> p, float& vel) const
{
    for (int n = kLow; n <= kHigh; ++n)
        if (isBlack (n) && keyRect (n).contains (p)) { vel = 0.3f + 0.7f * clamp01 (p.y / keyRect (n).getHeight()); return n; }
    for (int n = kLow; n <= kHigh; ++n)
        if (! isBlack (n) && keyRect (n).contains (p)) { vel = 0.3f + 0.7f * clamp01 (p.y / (float) getHeight()); return n; }
    return -1;
}

void Keys::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("play: click a key (lower on the key = louder). turn on latch to leave notes on");
}

void Keys::mouseDown (const juce::MouseEvent& e)
{
    float vel = 0.8f;
    const int n = keyAt (e.position, vel);
    if (n < 0) return;
    auto& kb = host.proc().keyboard;
    if (latch)
    {
        if (latched[(size_t) n]) { kb.noteOff (1, n, 0.f); latched[(size_t) n] = false; }
        else { kb.noteOn (1, n, vel); latched[(size_t) n] = true; }
        dragNote = -1;
        return;
    }
    kb.noteOn (1, n, vel);
    dragNote = n;
}

void Keys::mouseDrag (const juce::MouseEvent& e)
{
    if (dragNote < 0) return;
    float vel = 0.8f;
    const int n = keyAt (e.position, vel);
    if (n == dragNote || n < 0) return;
    auto& kb = host.proc().keyboard;
    kb.noteOff (1, dragNote, 0.f);
    kb.noteOn (1, n, vel);
    dragNote = n;
}

void Keys::mouseUp (const juce::MouseEvent&)
{
    if (dragNote >= 0) host.proc().keyboard.noteOff (1, dragNote, 0.f);
    dragNote = -1;
}

void Keys::tick()
{
    // notes that start sounding (from anywhere: the host, your controller) flash too
    const auto& v = host.view();
    std::array<bool, 128> now {};
    for (const auto& vv : v.voices) if (vv.note >= 0 && ! vv.released) now[(size_t) vv.note] = true;
    for (int n = 0; n < 128; ++n)
    {
        if ((now[(size_t) n] && ! soundingPrev[(size_t) n]) || pressed[(size_t) n].exchange (false, std::memory_order_relaxed)) flash[(size_t) n] = 1.f;
        soundingPrev[(size_t) n] = now[(size_t) n];
        flash[(size_t) n] *= 0.9f;
    }
    if (! latch) for (int n = 0; n < 128; ++n) if (latched[(size_t) n]) { host.proc().keyboard.noteOff (1, n, 0.f); latched[(size_t) n] = false; }
    repaint();
}

void Keys::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& kb = host.proc().keyboard;
    const auto& v = host.view();
    std::array<bool, 128> on {};
    for (const auto& vv : v.voices) if (vv.note >= 0 && ! vv.released) on[(size_t) vv.note] = true;
    for (int n = kLow; n <= kHigh; ++n) if (kb.isNoteOn (1, n)) on[(size_t) n] = true;
    for (int n = kLow; n <= kHigh; ++n)
    {
        if (isBlack (n)) continue;
        const auto r = keyRect (n).reduced (0.5f, 0.f);
        juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 6.f, 6.f, false, false, true, true);
        g.setColour (on[(size_t) n] ? mixC (Pl.keyW, Pl.gold, 0.8f) : Pl.keyW);
        g.fillPath (p);
        if (flash[(size_t) n] > 0.02f) { g.setColour (withA (Pl.gold, flash[(size_t) n] * 0.5f)); g.fillPath (p); }
        g.setColour (withA (Pl.ink, 0.9f)); g.strokePath (p, juce::PathStrokeType (1.f));
        if (n % 12 == 0)
        {
            g.setFont (mono (8.5f, 500)); g.setColour (withA (Pl.ink, 0.55f));
            g.drawText ("C" + juce::String (n / 12 - 1), r.withTrimmedTop (r.getHeight() - 14.f), juce::Justification::centred, false);
        }
    }
    for (int n = kLow; n <= kHigh; ++n)
    {
        if (! isBlack (n)) continue;
        const auto r = keyRect (n);
        juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 5.f, 5.f, false, false, true, true);
        g.setColour (on[(size_t) n] ? Pl.gold : Pl.keyB);
        g.fillPath (p);
        if (flash[(size_t) n] > 0.02f) { g.setColour (withA (Pl.gold, flash[(size_t) n] * 0.6f)); g.fillPath (p); }
        g.setColour (Pl.ink); g.strokePath (p, juce::PathStrokeType (1.f));
    }
}

// ---------------------------------------------------------------- meter
void Meter::tick()
{
    auto& e = host.proc().engine;
    const float l = e.peakL.exchange (0.f), r = e.peakR.exchange (0.f);
    const float in[2] = { l, r };
    for (int c = 0; c < 2; ++c)
    {
        const float v = std::min (1.f, std::sqrt (in[c]));      // a gentler scale than linear
        lv[c] = v > lv[c] ? v : lv[c] * 0.9f;
        pk[c] = std::max (lv[c], pk[c] - 0.008f);
    }
    cpu = e.cpu.load() * 100.f;
    repaint();
}

void Meter::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    constexpr float L = 62.f;
    for (int c = 0; c < 2; ++c)
    {
        const float y = 9.f + (float) c * 7.f;
        g.setColour (mute (0.14f)); g.fillRect (0.f, y, L, 4.f);
        juce::ColourGradient gr (Pl.rod, 0.f, 0.f, Pl.red, L, 0.f, false);
        gr.addColour (0.8, Pl.gold);
        g.setGradientFill (gr); g.fillRect (0.f, y, L * lv[c], 4.f);
        g.setColour (Pl.cream); g.fillRect (std::min (L - 1.f, L * pk[c]), y - 1.f, 1.5f, 6.f);
    }
    g.setFont (mono (9.5f, 500));
    g.setColour (Pl.lab); g.drawSingleLineText ("cpu", 70, 12);
    g.setColour (cpu > 60.f ? Pl.coral : Pl.cream); g.drawSingleLineText (juce::String (juce::roundToInt (cpu)) + "%", 70, 24);
}

void Meter::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("output level (left and right) and how much of your computer's time majonez takes. turn quality down in settings if it is high");
}
} // namespace mz::ui
