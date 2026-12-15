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
    auto white = [] (int m) { return (m / 12) * 7 + idx[m % 12]; };
    return white (n) - white (kLow);
}

juce::Rectangle<float> Keys::keyRect (int n) const
{
    const float ww = (float) getWidth() / (float) (whiteIndex (kHigh) + 1), h = (float) getHeight();
    if (! isBlack (n)) return { (float) whiteIndex (n) * ww, 0.f, ww, h };
    const float bw = std::min (26.f, ww * 0.62f);
    const float x = (float) (whiteIndex (n - 1) + 1) * ww - bw * 0.5f;
    return { x, 0.f, bw, h * 0.6f };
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
    // a note you hold wears its colour (the same as its nodes); a new one flashes white
    for (int n = kLow; n <= kHigh; ++n)
    {
        if (isBlack (n)) continue;
        const auto r = keyRect (n).reduced (1.f, 0.f);
        juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 4.f, 4.f, false, false, true, true);
        g.setColour (on[(size_t) n] ? host.keyColour (n) : juce::Colour (0xffE9EAF0));
        g.fillPath (p);
        if (flash[(size_t) n] > 0.02f) { g.setColour (withA (juce::Colours::white, flash[(size_t) n] * 0.8f)); g.fillPath (p); }
        if (n % 12 == 0)
        {
            g.setFont (mono (8.5f, 500)); g.setColour (withA (Pl.ink, n == 60 ? 0.9f : 0.55f));
            g.drawText ("C" + juce::String (n / 12 - 1), r.withTrimmedTop (r.getHeight() - 15.f), juce::Justification::centred, false);
        }
    }
    for (int n = kLow; n <= kHigh; ++n)
    {
        if (! isBlack (n)) continue;
        const auto r = keyRect (n);
        juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 3.f, 3.f, false, false, true, true);
        g.setColour (on[(size_t) n] ? host.keyColour (n) : juce::Colour (0xff232537));
        g.fillPath (p);
        if (flash[(size_t) n] > 0.02f) { g.setColour (withA (juce::Colours::white, flash[(size_t) n] * 0.8f)); g.fillPath (p); }
        g.setColour (C::win); g.strokePath (p, juce::PathStrokeType (1.5f));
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
    // calm (mint), warm (amber), too hot (red)
    auto ramp = [] (float v) { return v < 0.7f ? C::ok : (v < 0.9f ? C::amber : C::hot); };
    const float H = (float) getHeight(), cy = H * 0.5f;
    const float out = std::max (lv[0], lv[1]);
    const float gr = host.proc().engine.limiterGr.load (std::memory_order_relaxed);
    g.setFont (mono (11.f, 400)); g.setColour (C::quiet);
    g.drawText ("out", juce::Rectangle<float> (0.f, 0.f, 26.f, H), juce::Justification::centredLeft, false);
    g.setColour (C::track); g.fillRoundedRectangle (28.f, cy - 1.5f, 40.f, 3.f, 1.5f);
    g.setColour (ramp (out)); g.fillRoundedRectangle (28.f, cy - 1.5f, 40.f * std::min (1.f, out), 3.f, 1.5f);
    g.setColour (C::cream); g.fillRect (28.f + 39.f * std::min (1.f, std::max (pk[0], pk[1])), cy - 3.f, 1.f, 6.f);
    if (std::abs (gr) > 0.5f) { limitAt = host.now(); }
    const float la = (float) juce::jlimit (0.0, 1.0, 1.0 - (host.now() - limitAt - 0.4) / 0.4);
    g.setColour (withA (C::hot, la));
    g.drawText ("limit", juce::Rectangle<float> (72.f, 0.f, 40.f, H), juce::Justification::centredLeft, false);
    g.setColour (C::quiet);
    g.drawText ("cpu", juce::Rectangle<float> (114.f, 0.f, 28.f, H), juce::Justification::centredLeft, false);
    const float c = std::min (1.f, cpu / 100.f);
    g.setColour (C::track); g.fillRoundedRectangle (142.f, cy - 1.5f, 28.f, 3.f, 1.5f);
    g.setColour (ramp (c)); g.fillRoundedRectangle (142.f, cy - 1.5f, std::max (2.f, 28.f * c), 3.f, 1.5f);
}

void Meter::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("out: how loud majonez is (mint calm, amber warm, red too hot; \"limit\" lights when the limiter catches a peak). cpu: how much of your computer's time it takes. turn quality down in settings if it runs high");
}
} // namespace mz::ui
