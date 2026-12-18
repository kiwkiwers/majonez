#include "RhythmViews.h"
#include "../PluginProcessor.h"

namespace mz::ui
{
namespace
{
const char* kBands[] = { "all", "nearest", "near", "far", "farthest" };
enum Part { POn, PBand, PRate, PSteps, PMode, PHits, PTurn, PNum };
const float kPartX[] = { 8.f, 30.f, 104.f, 156.f, 204.f, 262.f, 318.f };
const float kPartW[] = { 16.f, 68.f, 46.f, 42.f, 52.f, 50.f, 46.f };
constexpr float kGridX = 380.f;
}

RhythmEditor::RhythmEditor (UiHost& h) : host (h)
{
    r = host.proc().engine.rhythmNow();
    useP.reset (new Pill (h, "hits from the lanes", [this] {
        auto& pr = host.proc();
        pr.setValue (P::Trig, (int) pr.value (P::Trig) == 3 ? 1.f : 3.f);
    }));
    useP->setHelp ("the swarm's hits come from these lanes (off: back to the ring). set in the rhythm section too, as hits");
    closeP.reset (new Pill (h, "close", [this] { if (onClose) onClose(); }));
    closeP->setHelp ("put the lanes away (esc). they keep playing");
    addAndMakeVisible (*useP); addAndMakeVisible (*closeP);
    startTimerHz (30);
}

void RhythmEditor::reload() { r = host.proc().engine.rhythmNow(); repaint(); }

void RhythmEditor::push() { host.proc().engine.setRhythm (r); lastSig = r.toTree().toXmlString(); repaint(); }

void RhythmEditor::timerCallback()
{
    useP->setOn ((int) host.proc().value (P::Trig) == 3);
    // a preset or undo changed them: show it
    const auto now = host.proc().engine.rhythmNow();
    const auto sig = now.toTree().toXmlString();
    if (sig != lastSig && dragL < 0) { r = now; lastSig = sig; }
    repaint();
}

void RhythmEditor::resized()
{
    closeP->setBounds (getWidth() - closeP->idealWidth(), 0, closeP->idealWidth(), 22);
    useP->setBounds (closeP->getX() - 8 - useP->idealWidth(), 0, useP->idealWidth(), 22);
}

juce::Rectangle<float> RhythmEditor::rowR (int l) const
{
    const float top = 28.f, rh = ((float) getHeight() - top) / 4.f;
    return { 0.f, top + (float) l * rh, (float) getWidth(), rh - 3.f };
}

juce::Rectangle<float> RhythmEditor::cellR (int l, int i) const
{
    const auto rr = rowR (l);
    const float w = ((float) getWidth() - kGridX) / 16.f;
    return { kGridX + (float) i * w + 1.5f, rr.getY() + 1.f, w - 3.f, rr.getHeight() - 2.f };
}

juce::Rectangle<float> RhythmEditor::partR (int l, int part) const
{
    const auto rr = rowR (l);
    const float h = std::min (20.f, rr.getHeight() - 2.f);
    return { kPartX[part], rr.getCentreY() - h * 0.5f, kPartW[part], h };
}

void RhythmEditor::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto hue = sectionHue (STrigger);
    g.setColour (withA (C::card, 0.97f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.f);
    g.setFont (sans (12.f, 600)); g.setColour (C::cream);
    g.drawText ("rhythm lanes", juce::Rectangle<float> (10.f, 0.f, 120.f, 22.f), juce::Justification::centredLeft, false);
    g.setFont (sans (10.f, 400)); g.setColour (C::quiet);
    g.drawText ((int) pr.value (P::Trig) == 3 ? juce::String ("each lane hits its band of the swarm: click a step for a hit, again for an accent; drag it for its chance; right-click for a ratchet")
                                             : juce::String ("the swarm's hits come from the ring now: switch on hits from the lanes to hear them"),
                juce::Rectangle<float> (120.f, 0.f, (float) useP->getX() - 130.f, 22.f), juce::Justification::centredLeft, true);
    for (int l = 0; l < 4; ++l)
    {
        const auto& ln = r.lane[(size_t) l];
        const auto rr = rowR (l);
        const float a = ln.on ? 1.f : 0.45f;
        // on
        auto on = partR (l, POn);
        const float d = std::min (12.f, on.getHeight() - 6.f);
        g.setColour (ln.on ? hue : withA (C::sub, 0.4f));
        if (ln.on) g.fillEllipse (on.getCentreX() - d * 0.5f, on.getCentreY() - d * 0.5f, d, d);
        else g.drawEllipse (on.getCentreX() - d * 0.5f, on.getCentreY() - d * 0.5f, d, d, 1.2f);
        // the pills
        auto pill = [&] (int part, const juce::String& t, bool dim) {
            const auto pr2 = partR (l, part);
            g.setColour (withA (part == hoverPart && l == hoverL ? C::sub : C::field, part == hoverPart && l == hoverL ? 0.25f : 0.8f));
            g.fillRoundedRectangle (pr2, 5.f);
            g.setFont (sans (10.f, 500)); g.setColour (withA (dim ? C::quiet : C::body, a));
            g.drawText (t, pr2, juce::Justification::centred, true);
        };
        pill (PBand, kBands[ln.band], false);
        pill (PRate, syncNames()[ln.rate], false);
        pill (PSteps, juce::String (ln.steps) + " steps", false);
        pill (PMode, ln.euclid ? "euclid" : "drawn", false);
        pill (PHits, juce::String (ln.hits) + " hits", ! ln.euclid);
        pill (PTurn, "turn " + juce::String (ln.rotate), ! ln.euclid);
        // the steps
        const int now = pr.engine.synth.uiLaneStep[(size_t) l].load();
        for (int i = 0; i < 16; ++i)
        {
            const auto c = cellR (l, i);
            const bool inLane = i < ln.steps;
            const uint8_t st = ln.at (i);
            g.setColour (withA (C::field, inLane ? 0.9f : 0.35f)); g.fillRoundedRectangle (c, 4.f);
            if (inLane && st > 0)
            {
                const float ch = (float) ln.chance[(size_t) i] / 100.f;
                const auto f = c.withTrimmedTop (c.getHeight() * (1.f - std::max (0.12f, ch)));
                g.setColour (withA (hue, a * (st == 2 ? 0.95f : 0.55f))); g.fillRoundedRectangle (f, 4.f);
                if (st == 2) { g.setColour (withA (C::cream, a * 0.9f)); g.fillRect (c.getX() + 3.f, c.getY() + 2.f, c.getWidth() - 6.f, 2.f); }
                const int rat = ln.ratchet[(size_t) i];
                for (int k = 1; k < rat; ++k) { g.setColour (withA (C::win, 0.8f)); g.fillRect (c.getX() + c.getWidth() * (float) k / (float) rat - 0.5f, c.getY() + 3.f, 1.f, c.getHeight() - 6.f); }
            }
            if (inLane && i % 4 == 0) { g.setColour (withA (C::sub, 0.25f)); g.fillRect (c.getX(), c.getBottom() + 1.f, 2.f, 1.f); }
            if (ln.on && i == now) { g.setColour (withA (C::cream, 0.7f)); g.drawRoundedRectangle (c, 4.f, 1.2f); }
            if (l == hoverL && i == hoverI) { g.setColour (withA (C::sub, 0.35f)); g.drawRoundedRectangle (c.reduced (1.f), 3.f, 1.f); }
        }
        juce::ignoreUnused (rr);
    }
}

void RhythmEditor::mouseMove (const juce::MouseEvent& e)
{
    int L = -1, I = -1, Pt = -1;
    for (int l = 0; l < 4; ++l)
    {
        for (int i = 0; i < 16; ++i) if (cellR (l, i).contains (e.position)) { L = l; I = i; }
        for (int p = 0; p < PNum; ++p) if (partR (l, p).contains (e.position)) { L = l; Pt = p; }
    }
    if (L != hoverL || I != hoverI || Pt != hoverPart) { hoverL = L; hoverI = I; hoverPart = Pt; repaint(); }
    static const char* help[] = { "the lane on or off", "which band of the swarm it hits: all, or the nodes nearest the Observer out to the farthest",
                                  "how fast its steps go, on the song's tempo", "how many steps before it starts again",
                                  "drawn (by hand) or euclid (the hits spread as evenly as they go)", "euclid: how many hits", "euclid: turns the pattern" };
    if (Pt >= 0) host.showHelp (help[Pt]);
    else if (I >= 0)
    {
        const auto& ln = r.lane[(size_t) L];
        host.showHelp ("step " + juce::String (I + 1) + ": " + (ln.at (I) == 2 ? "an accent" : ln.at (I) == 1 ? "a hit" : "none") + ", chance "
                       + juce::String ((int) ln.chance[(size_t) I]) + "%, ratchet " + juce::String ((int) ln.ratchet[(size_t) I])
                       + ". click: none, hit, accent; drag: chance; right-click: ratchet");
    }
}

void RhythmEditor::mouseExit (const juce::MouseEvent&) { hoverL = hoverI = hoverPart = -1; repaint(); }

void RhythmEditor::partMenu (int l, int part)
{
    auto& ln = r.lane[(size_t) l];
    juce::PopupMenu m;
    if (part == PBand) for (int b = 0; b < 5; ++b) m.addItem (1 + b, kBands[b], true, ln.band == b);
    else if (part == PRate) for (int i = 3; i < syncNames().size(); ++i) m.addItem (1 + i, syncNames()[i], true, ln.rate == i);
    else if (part == PSteps) for (int i = 1; i <= 16; ++i) m.addItem (i, juce::String (i), true, ln.steps == i);
    else if (part == PHits) for (int i = 0; i <= ln.steps; ++i) m.addItem (1 + i, juce::String (i), true, ln.hits == i);
    else if (part == PTurn) for (int i = 0; i < ln.steps; ++i) m.addItem (1 + i, juce::String (i), true, ln.rotate == i);
    juce::Component::SafePointer<RhythmEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (partR (l, part).toNearestInt())),
                     [safe, l, part] (int res) {
        if (safe == nullptr || res == 0) return;
        auto& x = safe->r.lane[(size_t) l];
        if (part == PBand) x.band = res - 1;
        else if (part == PRate) x.rate = res - 1;
        else if (part == PSteps) { x.steps = res; x.hits = std::min (x.hits, res); x.rotate = std::min (x.rotate, res - 1); }
        else if (part == PHits) x.hits = res - 1;
        else if (part == PTurn) x.rotate = res - 1;
        safe->push();
    });
}

void RhythmEditor::mouseDown (const juce::MouseEvent& e)
{
    dragged = false;
    for (int l = 0; l < 4; ++l)
    {
        auto& ln = r.lane[(size_t) l];
        if (partR (l, POn).expanded (4.f).contains (e.position)) { ln.on = ! ln.on; push(); return; }
        if (partR (l, PMode).contains (e.position))
        {
            if (ln.euclid) for (int i = 0; i < 16; ++i) ln.step[(size_t) i] = ln.at (i);      // drawn: start from what it played
            ln.euclid = ! ln.euclid;
            push();
            return;
        }
        for (int p : { PBand, PRate, PSteps, PHits, PTurn })
            if (partR (l, p).contains (e.position)) { if ((p != PHits && p != PTurn) || ln.euclid) partMenu (l, p); return; }
        for (int i = 0; i < 16; ++i)
        {
            if (! cellR (l, i).contains (e.position) || i >= ln.steps) continue;
            if (e.mods.isPopupMenu() || e.mods.isShiftDown())
            {
                if (e.mods.isShiftDown() && ! e.mods.isPopupMenu()) { ln.ratchet[(size_t) i] = (uint8_t) (ln.ratchet[(size_t) i] % 4 + 1); push(); return; }
                juce::PopupMenu m;
                for (int k = 1; k <= 4; ++k) m.addItem (k, k == 1 ? juce::String ("no ratchet") : "ratchet " + juce::String (k), true, ln.ratchet[(size_t) i] == k);
                m.addSeparator();
                for (int c : { 100, 75, 50, 25 }) m.addItem (100 + c, "chance " + juce::String (c) + "%", true, ln.chance[(size_t) i] == c);
                juce::Component::SafePointer<RhythmEditor> safe (this);
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, l, i] (int res) {
                    if (safe == nullptr || res == 0) return;
                    auto& x = safe->r.lane[(size_t) l];
                    if (res <= 4) x.ratchet[(size_t) i] = (uint8_t) res; else x.chance[(size_t) i] = (uint8_t) (res - 100);
                    safe->push();
                });
                return;
            }
            dragL = l; dragI = i; dragY0 = e.position.y; dragC0 = ln.chance[(size_t) i];
            return;
        }
    }
}

void RhythmEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragL < 0) return;
    if (std::abs (e.position.y - dragY0) < 3.f && ! dragged) return;
    dragged = true;
    auto& ln = r.lane[(size_t) dragL];
    if (ln.at (dragI) == 0) { if (ln.euclid) return; ln.step[(size_t) dragI] = 1; }
    const int c = juce::jlimit (0, 100, dragC0 + (int) std::lround ((dragY0 - e.position.y) * 1.5f));
    ln.chance[(size_t) dragI] = (uint8_t) c;
    host.showHelp ("chance " + juce::String (c) + "%");
    push();
}

void RhythmEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragL >= 0 && ! dragged)
    {
        auto& ln = r.lane[(size_t) dragL];
        auto& st = ln.step[(size_t) dragI];
        if (ln.euclid) { if (euclidHit (dragI, ln.steps, ln.hits, ln.rotate)) st = st == 2 ? 0 : 2; }     // euclid: accents only
        else st = (uint8_t) ((st + 1) % 3);
        if (ln.at (dragI) > 0 && ! ln.on) ln.on = true;
        push();
    }
    dragL = dragI = -1;
}
} // namespace mz::ui
