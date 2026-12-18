#include "FxViews.h"
#include "../fx/FXTypes.h"
#include "../fx/IRLibrary.h"
#include "../fx/Effects.h"
#include "../fx/Fx210.h"
#include "../fx/Fx211.h"
#include "../fx/Fx212.h"
#include "../fx/GearFX.h"

namespace mz::ui
{
namespace
{
using chimera::FXRain;
juce::Colour typeColour (int type)
{
    const auto& Pl = pal();
    if (type == FXRain) return Pl.cyan;
    return chimera::fxTypeCategory (type) == chimera::FXCatGear ? Pl.amber : Pl.gold;
}
int paramK (int type, const char* id)
{
    const auto& d = chimera::fxTypeParams (type);
    for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == id) return k;
    return -1;
}
void rr (juce::Graphics& g, juce::Rectangle<float> r, float rad, juce::Colour fill)
{
    g.setColour (fill); g.fillRoundedRectangle (r, rad);
}
const float kRows[3] = { 122.f, 50.f, 194.f };
const float kSendX = 792.f, kSendStep = 90.f, kOutX = 1124.f;   // the sends, the out circle (in a 1152-wide panel)
}

// ================================================================ routing
RoutingView::RoutingView (UiHost& h) : host (h)
{
    const int ps[] = { P::SendA, P::RetA, P::SendB, P::RetB };
    const char* lb[] = { "send", "return", "send", "return" };
    for (int i = 0; i < 4; ++i)
    {
        auto* k = knobs.add (new Knob (h, ps[i], 26.f, lb[i]));
        addAndMakeVisible (k);
    }
    for (int c = 0; c < 2; ++c)
    {
        const int prm = c == 0 ? P::PlaceA : P::PlaceB;
        auto* pl = place.add (new Pill (h, "by place", [this, prm] {
            auto& pr = host.proc();
            const bool on = pr.value (prm) < 0.5f;
            pr.setValue (prm, on ? 1.f : 0.f);
            host.showHelp (on ? juce::String ("by place: the send hears the nodes near its marker in the field (drag it there). each node sends as much as it is close")
                              : juce::String ("the send hears the whole sound again (after the main chain)"));
        }, Pill::Cyan));
        pl->setHelp (synthParam (prm).help);
        pl->setFontSize (10.f);
        addAndMakeVisible (pl);
    }
}

void RoutingView::resized()
{
    const float xs[] = { 764.f, 1078.f, 764.f, 1078.f }, ys[] = { 50.f, 50.f, 194.f, 194.f };
    for (int i = 0; i < 4; ++i) knobs[i]->setBounds ((int) xs[i] - 24, (int) ys[i] - 13, 48, 56);
    for (int c = 0; c < 2; ++c) place[c]->setBounds ((int) kSendX + 52, c == 0 ? 7 : 219, place[c]->idealWidth(), 18);
}

int RoutingView::count (int chain) const
{
    int n = 0;
    for (int k = 0; k < chainSlots (chain); ++k) if (host.proc().slotType (chainFirstSlot (chain) + k) != 0) n = k + 1;
    return n;
}

juce::Rectangle<float> RoutingView::slotRect (int slot) const
{
    const int c = chainOfSlot (slot), i = slot - chainFirstSlot (c);
    juce::Rectangle<float> r = c == 0 ? juce::Rectangle<float> (96.f + (float) i * 104.f, kRows[0] - 22.f, 94.f, 44.f)
                                      : juce::Rectangle<float> (kSendX + (float) i * kSendStep, kRows[c] - 22.f, 82.f, 44.f);
    if (slot == dragSlot && moved) r.setX (dragX);
    return r;
}

juce::Rectangle<float> RoutingView::addRect (int chain) const
{
    const int n = count (chain);
    if (n >= chainSlots (chain)) return {};
    auto r = slotRect (chainFirstSlot (chain) + n);
    return r.withWidth (chain == 0 ? 44.f : 40.f);
}

std::vector<juce::Point<float>> RoutingView::path (int kind) const
{
    if (kind == 0) return { { 46.f, 122.f }, { 738.f, 122.f }, { kOutX, 122.f } };
    const float y = kRows[kind], dy = kind == 1 ? -1.f : 1.f;
    return { { 738.f, 122.f }, { 748.f, 122.f + dy * 14.f }, { 758.f, y - dy * 20.f }, { 764.f, y }, { 1078.f, y },
             { 1100.f, y }, { 1112.f, 122.f + dy * 20.f }, { kOutX, 122.f } };
}

int RoutingView::slotAt (juce::Point<float> p) const
{
    for (int s = 0; s < kNumSlots; ++s)
        if (host.proc().slotType (s) != 0 && slotRect (s).contains (p)) return s;
    return -1;
}

void RoutingView::tick()
{
    // a plain chain: it draws again only when the chain changes (what is in it, on / off, the sends)
    auto& pr = host.proc();
    juce::String sig;
    for (int s = 0; s < kNumSlots; ++s) sig << pr.slotType (s) << (pr.value (pSlot (s, 1)) > 0.5f ? "+" : "-");
    sig << pr.value (P::SendA) << "/" << pr.value (P::SendB) << "/" << selected << "/" << dragSlot << (moved ? (int) dragX : 0);
    sig << (pr.value (P::PlaceA) > 0.5f ? "A" : "a") << (pr.value (P::PlaceB) > 0.5f ? "B" : "b");
    place[0]->setOn (pr.value (P::PlaceA) > 0.5f); place[1]->setOn (pr.value (P::PlaceB) > 0.5f);
    for (auto* k : knobs) k->tick();
    if (sig != lastSig) { lastSig = sig; repaint(); }
}

void RoutingView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    panel (g, getLocalBounds().toFloat());
    heading (g, "signal", 14.f, 12.f);
    auto line = [&] (int kind, juce::Colour c, float a) {
        const auto pts = path (kind);
        juce::Path p; p.startNewSubPath (pts[0]);
        for (size_t i = 1; i < pts.size(); ++i) p.lineTo (pts[i]);
        g.setColour (withA (c, a)); g.strokePath (p, juce::PathStrokeType (1.5f));
    };
    line (0, Pl.gold, 0.45f);
    if (count (1) > 0) line (1, Pl.cyan, 0.15f + 0.4f * pr.value (P::SendA));
    if (count (2) > 0) line (2, Pl.cyan, 0.15f + 0.4f * pr.value (P::SendB));
    // the voices, the split, out: still
    g.setColour (Pl.fed); g.fillEllipse (46.f - 22.f, 122.f - 22.f, 44.f, 44.f);
    g.setColour (withA (Pl.gold, 0.7f)); g.drawEllipse (46.f - 22.f, 122.f - 22.f, 44.f, 44.f, 1.5f);
    g.setColour (withA (Pl.gold, 0.8f)); g.fillEllipse (46.f - 4.f, 122.f - 4.f, 8.f, 8.f);
    g.setColour (Pl.gold); g.fillEllipse (738.f - 3.5f, 122.f - 3.5f, 7.f, 7.f);
    g.setColour (Pl.fed); g.fillEllipse (kOutX - 17.f, 122.f - 17.f, 34.f, 34.f);
    g.setColour (withA (Pl.cream, 0.7f)); g.drawEllipse (kOutX - 17.f, 122.f - 17.f, 34.f, 34.f, 1.f);
    // rain in a send hears the voices straight; so does a send by place (the nodes near its marker)
    for (int c = 1; c < 3; ++c)
    {
        const int first = chainFirstSlot (c);
        if (pr.slotType (first) != FXRain && ! (pr.value (c == 1 ? P::PlaceA : P::PlaceB) > 0.5f && count (c) > 0)) continue;
        const auto r = slotRect (first);
        juce::Path p;
        p.startNewSubPath (46.f + 16.f, 122.f + (c == 1 ? -16.f : 16.f));
        p.cubicTo (46.f + 120.f, r.getY() + 22.f, r.getX() - 140.f, r.getY() + 22.f, r.getX(), r.getY() + 22.f);
        juce::Path d; const float dashes[] = { 3.f, 4.f };
        juce::PathStrokeType (1.2f).createDashedStroke (d, p, dashes, 2);
        g.setColour (withA (Pl.cyan, 0.5f)); g.fillPath (d);
    }
    // labels
    g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
    g.drawText ("voices", juce::Rectangle<float> (24.f, 148.f, 46.f, 12.f), juce::Justification::centred, false);
    g.drawSingleLineText ("main chain", 96, 90);
    g.drawSingleLineText ("send A", (int) kSendX, 20); g.drawSingleLineText ("send B", (int) kSendX, 232);
    g.drawText ("out", juce::Rectangle<float> (kOutX - 15.f, 146.f, 30.f, 12.f), juce::Justification::centred, false);
    // add buttons
    for (int c = 0; c < 3; ++c)
    {
        const auto r = addRect (c);
        if (r.isEmpty()) continue;
        g.setColour (withA (Pl.line, Pl.aPb * (hoverAdd == c ? 2.5f : 1.f))); g.fillRoundedRectangle (r, 10.f);
        juce::Path p; p.addRoundedRectangle (r.reduced (0.5f), 10.f);
        juce::Path d; const float dashes[] = { 3.f, 3.f };
        juce::PathStrokeType (1.f).createDashedStroke (d, p, dashes, 2);
        g.setColour (hoverAdd == c ? withA (Pl.gold, 0.7f) : mute (std::min (1.f, Pl.aLine * 1.9f))); g.fillPath (d);
        g.setFont (sans (18.f, 500)); g.setColour (hoverAdd == c ? Pl.gold : Pl.lab);
        g.drawText ("+", r, juce::Justification::centred, false);
    }
}

void RoutingView::paintOverChildren (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    for (int pass = 0; pass < 2; ++pass)
        for (int s = 0; s < kNumSlots; ++s)
        {
            const int type = pr.slotType (s);
            if (type == 0) continue;
            if ((pass == 1) != (s == dragSlot && moved)) continue;
            const auto r = slotRect (s);
            const bool sel = s == selected, on = pr.value (pSlot (s, 1)) > 0.5f;
            const juce::Colour col = typeColour (type);
            rr (g, r, 10.f, sel ? Pl.slotSel : withA (Pl.slotBg, 0.92f));
            g.setColour (sel ? withA (Pl.gold, 0.8f) : (hoverSlot == s ? withA (col, 0.5f) : mute (Pl.aLine)));
            g.drawRoundedRectangle (r.reduced (0.5f), 10.f, 1.f);
            g.setColour (col); g.fillRoundedRectangle (r.getX(), r.getY() + 8.f, 3.f, 28.f, 1.5f);
            g.setFont (sans (11.f, 700)); g.setColour (on ? Pl.text : withA (Pl.text, 0.45f));
            g.drawText (chimera::fxShortName (type), juce::Rectangle<float> (r.getX() + 11.f, r.getY() + 9.f, r.getWidth() - 30.f, 13.f), juce::Justification::centredLeft, true);
            g.setFont (sans (9.5f, 500)); g.setColour (on ? Pl.lab : withA (Pl.lab, 0.5f));
            const juce::String sub = ! on ? juce::String ("off") : (type == FXRain ? juce::String ("rain") : chimera::fxCategoryNames()[chimera::fxTypeCategory (type)]);
            g.drawText (sub, juce::Rectangle<float> (r.getX() + 11.f, r.getY() + 25.f, r.getWidth() - 14.f, 11.f), juce::Justification::centredLeft, true);
            const auto d = dotRect (s);
            g.setColour (on ? col : juce::Colours::transparentBlack); g.fillEllipse (d.reduced (1.f));
            g.setColour (col); g.drawEllipse (d.reduced (1.f), 1.5f);
        }
}

void RoutingView::mouseMove (const juce::MouseEvent& e)
{
    const int s = slotAt (e.position);
    int a = -1;
    for (int c = 0; c < 3; ++c) if (addRect (c).contains (e.position)) a = c;
    if (s != hoverSlot || a != hoverAdd)
    {
        hoverSlot = s; hoverAdd = a;
        if (s >= 0)
            host.showHelp (chimera::fxDisplayName (host.proc().slotType (s)) + ": click to open it, drag to move it along the chain, the dot switches it on and off. right-click: presets, copy, duplicate, move, remove");
        else if (a >= 0) host.showHelp ("add an effect here (right-click: paste one)");
        repaint();
    }
}

void RoutingView::copy (int s)
{
    const auto t = host.proc().copySlot (s);
    if (t.isEmpty()) return;
    juce::SystemClipboard::copyTextToClipboard (t);
    host.showHelp (chimera::fxDisplayName (host.proc().slotType (s)) + " copied: paste it into any chain, here or in another majonez");
}

void RoutingView::paste (int s, bool after)
{
    auto& pr = host.proc();
    const auto t = juce::SystemClipboard::getTextFromClipboard();
    if (! t.startsWith ("<MAJONEZ_EFFECT")) { host.showHelp ("nothing to paste: copy an effect first"); return; }
    const int chain = chainOfSlot (s);
    if ((after || pr.slotType (s) == 0) && pr.firstFreeSlot (chain) < 0) { host.showHelp ("this chain is full"); return; }
    if (pr.pasteSlot (t, s, after && pr.slotType (s) != 0))
    {
        selected = after && pr.slotType (s) != 0 ? std::min (s + 1, chainFirstSlot (chain) + chainSlots (chain) - 1) : s;
        if (pr.slotType (selected) == 0) selected = s;
        if (onSelect) onSelect();
    }
}

void RoutingView::duplicate (int s)
{
    auto& pr = host.proc();
    if (pr.slotType (s) == FXRain) { host.showHelp ("rain can only be in one place"); return; }
    const int d = pr.duplicateSlot (s);
    if (d < 0) { host.showHelp ("this chain is full"); return; }
    selected = d;
    if (onSelect) onSelect();
}

void RoutingView::remove (int s)
{
    auto& pr = host.proc();
    if (s < 0 || pr.slotType (s) == 0) return;
    const auto name = chimera::fxDisplayName (pr.slotType (s));
    pr.removeSlot (s);
    if (pr.slotType (selected) == 0) selected = std::max (chainFirstSlot (chainOfSlot (s)), s - 1);
    host.showHelp (name + " removed (ctrl+Z brings it back)");
    if (onSelect) onSelect();
}

void RoutingView::contextMenu (int s, juce::Point<float> at)
{
    auto& pr = host.proc();
    const bool canPaste = juce::SystemClipboard::getTextFromClipboard().startsWith ("<MAJONEZ_EFFECT");
    juce::Component::SafePointer<RoutingView> safe (this);
    static const char* chainNames[] = { "the main chain", "send A", "send B" };
    if (s < 0)
    {
        // an empty + : add, or paste
        int c = -1;
        for (int k = 0; k < 3; ++k) if (addRect (k).contains (at)) c = k;
        if (c < 0) return;
        juce::PopupMenu m;
        m.addSectionHeader (chainNames[c]);
        m.addItem (1, juce::String (juce::CharPointer_UTF8 ("addâ¦")));
        m.addItem (2, "paste here", canPaste);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (addRect (c).toNearestInt())), [safe, c] (int r) {
            if (safe == nullptr) return;
            auto& prr = safe->host.proc();
            if (r == 1 && safe->onAdd) safe->onAdd (c, safe->addRect (c).toNearestInt());
            if (r == 2) { const int f = prr.firstFreeSlot (c); if (f >= 0) safe->paste (f, false); }
        });
        return;
    }
    selected = s;
    if (onSelect) onSelect();
    repaint();
    const int type = pr.slotType (s), chain = chainOfSlot (s);
    const bool on = pr.value (pSlot (s, 1)) > 0.5f, full = pr.firstFreeSlot (chain) < 0;
    juce::PopupMenu m;
    m.addSectionHeader (chimera::fxDisplayName (type));
    m.addItem (1, on ? "switch off" : "switch on");
    juce::PopupMenu presets;
    const auto list = FxPresetBar::listFor (type);
    FxPresetBar::addItems (presets, list, pr.fxTags[(size_t) s], 1000);
    presets.addSeparator();
    presets.addItem (20, juce::String (juce::CharPointer_UTF8 ("save asâ¦")));
    m.addSubMenu ("presets", presets);
    m.addSeparator();
    auto keyed = [&m] (int id, const juce::String& text, bool enabled, const juce::String& keys) {
        juce::PopupMenu::Item it (text);
        it.itemID = id; it.isEnabled = enabled; it.shortcutKeyDescription = keys;
        m.addItem (it);
    };
    keyed (2, "copy", true, "ctrl+C");
    keyed (3, "paste over it", canPaste, {});
    keyed (4, "paste after it", canPaste && ! full, "ctrl+V");
    keyed (5, "duplicate", ! full && type != FXRain, "ctrl+D");
    juce::PopupMenu move;
    for (int c = 0; c < 3; ++c) if (c != chain) move.addItem (10 + c, chainNames[c], pr.firstFreeSlot (c) >= 0);
    m.addSubMenu ("move to", move);
    m.addItem (6, juce::String (juce::CharPointer_UTF8 ("replace withâ¦")));
    m.addItem (7, "reset to its defaults");
    m.addSeparator();
    keyed (8, "remove", true, "delete");
    const auto area = localAreaToGlobal (slotRect (s).toNearestInt());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area), [safe, s, list, type] (int r) {
        if (safe == nullptr || r == 0) return;
        auto& prr = safe->host.proc();
        if (prr.slotType (s) != type) return;
        if (r >= 1000 && r - 1000 < (int) list.size())
        {
            safe->selected = prr.applyFXPreset (s, list[(size_t) (r - 1000)]);
            if (safe->onSelect) safe->onSelect();
            return;
        }
        switch (r)
        {
            case 1: prr.setValue (pSlot (s, 1), prr.value (pSlot (s, 1)) > 0.5f ? 0.f : 1.f); break;
            case 2: safe->copy (s); break;
            case 3: safe->paste (s, false); break;
            case 4: safe->paste (s, true); break;
            case 5: safe->duplicate (s); break;
            case 6: if (safe->onReplace) safe->onReplace (s, safe->slotRect (s).toNearestInt()); break;
            case 7: prr.setSlotType (s, type); break;
            case 8: safe->remove (s); break;
            case 20: if (safe->onSavePreset) safe->onSavePreset (s); break;
            case 10: case 11: case 12:
            {
                const int to = prr.moveToChain (s, r - 10);
                if (to >= 0) { safe->selected = to; if (safe->onSelect) safe->onSelect(); }
                break;
            }
            default: break;
        }
        safe->repaint();
    });
}

void RoutingView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { contextMenu (slotAt (e.position), e.position); return; }
    for (int c = 0; c < 3; ++c)
        if (addRect (c).contains (e.position))
        {
            if (onAdd) onAdd (c, addRect (c).toNearestInt());
            return;
        }
    const int s = slotAt (e.position);
    if (s < 0) return;
    if (dotRect (s).expanded (3.f).contains (e.position))
    {
        auto& pr = host.proc();
        pr.setValue (pSlot (s, 1), pr.value (pSlot (s, 1)) > 0.5f ? 0.f : 1.f);
        return;
    }
    dragSlot = s; moved = false;
    dragStartX = e.position.x;
    dragX = slotRect (s).getX();
}

void RoutingView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragSlot < 0 || host.proc().slotType (dragSlot) == FXRain) return;
    if (! moved && std::abs (e.position.x - dragStartX) > 6.f) moved = true;
    if (moved)
    {
        const int c = chainOfSlot (dragSlot), i = dragSlot - chainFirstSlot (c);
        const float x0 = c == 0 ? 96.f : kSendX, step = c == 0 ? 104.f : kSendStep;
        dragX = x0 + (float) i * step + (e.position.x - dragStartX);
        repaint();
    }
}

void RoutingView::mouseUp (const juce::MouseEvent& e)
{
    if (dragSlot < 0) return;
    const int s = dragSlot;
    dragSlot = -1;
    if (! moved)
    {
        selected = s;
        if (onSelect) onSelect();
        repaint();
        return;
    }
    moved = false;
    const int c = chainOfSlot (s), i = s - chainFirstSlot (c);
    const float x0 = c == 0 ? 96.f : kSendX, step = c == 0 ? 104.f : kSendStep;
    const float nx = x0 + (float) i * step + (e.position.x - dragStartX);
    auto& pr = host.proc();
    const int pinned = pr.slotType (chainFirstSlot (c)) == FXRain ? 1 : 0;
    int to = juce::jlimit (pinned, std::max (pinned, count (c) - 1), juce::roundToInt ((nx - x0) / step));
    to += chainFirstSlot (c);
    if (to != s) { pr.moveSlot (s, to); selected = to; if (onSelect) onSelect(); }
    repaint();
}

// ================================================================ the sky
float SkyView::keyX (int n) const
{
    static const int idx[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    while (n < 48) n += 12;
    while (n > 83) n -= 12;
    const float ww = ((float) getWidth() - 20.f) / 21.f;
    const int m = n % 12;
    const bool black = m == 1 || m == 3 || m == 6 || m == 8 || m == 10;
    const int wi = ((n - 48) / 12) * 7 + idx[m];
    return 10.f + (black ? (float) (wi + 1) * ww : ((float) wi + 0.5f) * ww);
}

void SkyView::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("the sky: drops fall on the notes you hold. each drop is that note's own voice, cut and played again");
}

void SkyView::tick (int slot)
{
    auto& hub = host.proc().engine.rain;
    if (slot != slotNow) { slotNow = slot; clear(); }
    const double now = host.now();
    const double clk = hub.uiClock.load();
    int s1, n1, s2, n2;
    hub.uiFifo.prepareToRead (hub.uiFifo.getNumReady(), s1, n1, s2, n2);
    auto take = [&] (int i) {
        const auto& d = hub.uiDrops[(size_t) i];
        if (drops.size() < 160)
            drops.push_back ({ d.note, keyX (d.note) + (d.x - 0.5f) * 8.f, std::max (0.05f, d.fall), d.size, d.kind, now + (d.landAt - clk), now });
    };
    for (int i = 0; i < n1; ++i) take (s1 + i);
    for (int i = 0; i < n2; ++i) take (s2 + i);
    hub.uiFifo.finishedRead (n1 + n2);
    const float keyTop = (float) getHeight() - 34.f;
    for (auto& d : drops)
        if (now >= d.landAt && d.kind != 2 && splashes.size() < 120) splashes.push_back ({ d.x, keyTop, 4.f + d.size * 5.f, now, d.kind == 1 });
    drops.erase (std::remove_if (drops.begin(), drops.end(), [now] (const Drop& d) { return now >= d.landAt + (d.kind == 2 ? 1.2 : 0.0); }), drops.end());
    splashes.erase (std::remove_if (splashes.begin(), splashes.end(), [now] (const Splash& s) { return now - s.t > 0.6; }), splashes.end());
    repaint();
}

void SkyView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    auto& hub = pr.engine.rain;
    const float w = (float) getWidth(), h = (float) getHeight();
    const double now = host.now();
    juce::Path clip; clip.addRoundedRectangle (getLocalBounds().toFloat(), 10.f);
    g.reduceClipRegion (clip);
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! bg.isValid() || std::abs (sc - bgScale) > 0.01f || bg.getWidth() != std::max (1, (int) (w * sc)) || bg.getHeight() != std::max (1, (int) (h * sc)))
    {
        bgScale = sc;
        bg = juce::Image (juce::Image::ARGB, std::max (1, (int) (w * sc)), std::max (1, (int) (h * sc)), true, juce::SoftwareImageType());
        juce::Graphics q (bg);
        q.addTransform (juce::AffineTransform::scale (sc));
        juce::ColourGradient gr (Pl.sky0, 0.f, 0.f, Pl.sky2, 0.f, h, false);
        gr.addColour (0.7, Pl.sky1);
        q.setGradientFill (gr); q.fillRect (0.f, 0.f, w, h);
        grain (q, { 0.f, 0.f, w, h }, 0.55f);
    }
    g.drawImage (bg, getLocalBounds().toFloat());
    for (int i = 0; i < 4; ++i)
    {
        const float x = std::fmod ((float) now * (6.f + (float) i * 2.f) + (float) i * 190.f, w + 260.f) - 130.f, y = 24.f + (float) i * 16.f;
        juce::ColourGradient cg (mute (0.10f), x, y, mute (0.f), x + 110.f, y, true);
        g.setGradientFill (cg); g.fillRect (x - 120.f, y - 60.f, 240.f, 120.f);
    }
    const float keyTop = h - 34.f, ww = (w - 20.f) / 21.f;
    bool any = false;
    static const int idx[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    auto heldAt = [&] (int n) { return std::max (0.f, hub.uiHeld[(size_t) n].load()); };
    for (int n = 48; n <= 83; ++n)
    {
        const int m = n % 12;
        if (m == 1 || m == 3 || m == 6 || m == 8 || m == 10) continue;
        const float x = 10.f + (float) (((n - 48) / 12) * 7 + idx[m]) * ww;
        const float e = heldAt (n);
        any = any || e > 0.f;
        g.setColour (e > 0.f ? mixC (Pl.keySky, Pl.gold, 0.75f * e) : Pl.keySky);
        g.fillRoundedRectangle (x + 0.5f, keyTop, ww - 1.f, 32.f, 3.f);
    }
    for (int n = 48; n <= 83; ++n)
    {
        const int m = n % 12;
        if (! (m == 1 || m == 3 || m == 6 || m == 8 || m == 10)) continue;
        const float x = 10.f + (float) (((n - 48) / 12) * 7 + idx[m - 1] + 1) * ww - 7.f;
        const float e = heldAt (n);
        any = any || e > 0.f;
        g.setColour (e > 0.f ? mixC (Pl.keyB, Pl.gold, e) : Pl.keyB);
        g.fillRoundedRectangle (x, keyTop, 14.f, 20.f, 2.f);
        if (e > 0.f)
        {
            juce::ColourGradient gr (withA (Pl.cyan, 0.f), 0.f, 0.f, withA (Pl.cyan, 0.10f * e), 0.f, keyTop, false);
            g.setGradientFill (gr); g.fillRect (x - 3.f, 0.f, 20.f, keyTop);
        }
    }
    for (int n = 0; n < 128; ++n)
    {
        const float e = hub.uiHeld[(size_t) n].load();
        if (e <= 0.f) continue;
        any = true;
        const float x = keyX (n);
        juce::ColourGradient gr (withA (Pl.cyan, 0.f), 0.f, 0.f, withA (Pl.cyan, 0.10f * e), 0.f, keyTop, false);
        g.setGradientFill (gr); g.fillRect (x - 10.f, 0.f, 20.f, keyTop);
    }
    const int slot = pr.rainSlot();
    const float mix = slot >= 0 ? pr.value (pSlotP (slot, chimera::RainP::Mix)) : 0.5f;
    const float mixA = 0.45f + 0.55f * std::min (1.f, mix * 1.6f);
    for (const auto& d : drops)
    {
        const float k = (float) juce::jlimit (0.0, 1.0, 1.0 - (d.landAt - now) / std::max (0.05, (double) d.fall));
        if (d.kind == 2)
        {
            const float life = (float) (now - d.born), y = keyTop - 30.f - (1.f - k) * 120.f;
            const float a = std::sin (std::min (1.f, life / 2.2f) * kPi) * 0.35f * mixA, r = 10.f + d.size * 8.f;
            juce::ColourGradient rg (withA (Pl.sky, a), d.x, y, withA (Pl.sky, 0.f), d.x + r, y, true);
            g.setGradientFill (rg); g.fillEllipse (d.x - r, y - r, r * 2.f, r * 2.f);
            continue;
        }
        const float y = -10.f + k * k * (keyTop + 10.f);
        if (d.kind == 1) { const float r = 1.6f + d.size * 1.4f; g.setColour (withA (Pl.cream, 0.8f * mixA)); g.fillEllipse (d.x - r, y - r, r * 2.f, r * 2.f); continue; }
        const float len = 6.f + d.size * 9.f + k * 6.f;
        g.setColour (withA (d.kind == 3 ? Pl.sky : Pl.cyan, 0.85f * mixA));
        g.drawLine (d.x, y - len, d.x, y, 1.f + d.size * 0.9f);
    }
    for (const auto& s : splashes)
    {
        const float k = (float) ((now - s.t) / 0.6);
        juce::Path p;
        p.addCentredArc (s.x, s.y - 1.f, s.r * (0.4f + k * 1.4f), s.r * 0.35f * (0.4f + k), 0.f, -kPi * 0.5f, kPi * 0.5f, true);
        g.setColour (withA (s.cream ? Pl.cream : Pl.cyan, 0.7f * (1.f - k)));
        g.strokePath (p, juce::PathStrokeType (1.2f));
    }
    g.setFont (sans (10.f, 500));
    if (! any && drops.empty())
    {
        g.setColour (withA (Pl.txt, 0.75f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("hold notes on the keyboard below \xe2\x80\x94 the rain falls on them")),
                    juce::Rectangle<float> (0.f, keyTop * 0.5f - 8.f, w, 16.f), juce::Justification::centred, false);
    }
    if (slot >= 0)
    {
        const int grid = (int) std::lround (pr.value (pSlotP (slot, chimera::RainP::Grid)) * 5.f);
        const int same = (int) std::lround (pr.value (pSlotP (slot, chimera::RainP::Same)) * 3.f);
        g.setColour (withA (Pl.txt, 0.7f));
        if (grid > 0) { g.setColour (withA (Pl.gold, 0.6f)); g.fillRect (10.f, 8.f, 4.f, 4.f); g.setColour (withA (Pl.txt, 0.7f)); g.drawSingleLineText ("on the grid", 20, 14); }
        if (same > 0) g.drawText (juce::String ("repeats every ") + (same == 1 ? "bar" : (same == 2 ? "2 bars" : "4 bars")) + " while the song plays",
                                  juce::Rectangle<float> (w - 330.f, 4.f, 320.f, 14.f), juce::Justification::centredRight, false);
    }
}

// ================================================================ what an effect is doing
float FxVis::get (const char* id) const
{
    auto& pr = host.proc();
    const int type = pr.slotType (slot), k = paramK (type, id);
    if (k < 0) return 0.f;
    return chimera::fxTypeParams (type)[(size_t) k].fromNorm (pr.value (pSlotP (slot, k)));
}
int FxVis::choice (const char* id) const { return (int) std::lround (get (id)); }

void FxVis::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp (slot >= 0 ? chimera::fxDisplayName (host.proc().slotType (slot)) + ": " + chimera::fxTypeHelp (host.proc().slotType (slot)) : juce::String());
}

FxVis::FxVis (UiHost& h) : host (h), fft (std::make_unique<juce::dsp::FFT> (11)), work ((size_t) 4096, 0.f)
{
    specIn.fill (-90.f); specOut.fill (-90.f);
}
FxVis::~FxVis() { stopListening(); }
void FxVis::stopListening() { host.proc().engine.rack.tap.slot.store (-1); }

void FxVis::tick (int s)
{
    if (s != slot) { slot = s; pts.clear(); specIn.fill (-90.f); specOut.fill (-90.f); resp.fill (0.f); envIn.fill (0.f); envOut.fill (0.f); }
    listen();
    // how loud the effect itself is now (its own output, not the whole sound)
    const float now = std::max (envOut[envOut.size() - 1], envOut[envOut.size() - 2]);
    level += (std::min (1.f, std::sqrt (now) * 2.2f) - level) * 0.25f;
    repaint();
}

// what the effect hears and makes: the last 2048 samples in and out, as bands; how loud over the last seconds
void FxVis::listen()
{
    auto& tap = host.proc().engine.rack.tap;
    if (tap.slot.load() != slot) { tap.slot.store (slot); return; }
    srNow = std::max (8000.f, tap.sr.load());
    constexpr int M = 2048;
    const int w = tap.write.load (std::memory_order_acquire);
    std::array<float, M> in {}, out {};
    float pk = 0.f;
    for (int i = 0; i < M; ++i)
    {
        const int k = (w - M + i) & (FxTap::N - 1);
        in[(size_t) i] = 0.5f * (tap.inL[(size_t) k].load (std::memory_order_relaxed) + tap.inR[(size_t) k].load (std::memory_order_relaxed));
        out[(size_t) i] = 0.5f * (tap.outL[(size_t) k].load (std::memory_order_relaxed) + tap.outR[(size_t) k].load (std::memory_order_relaxed));
        pk = std::max (pk, std::abs (out[(size_t) i]));
    }
    heard = pk > 1.0e-4f;
    // the output left against right (a stereo picture)
    scope.clear();
    for (int i = M - 600; i < M; i += 2)
    {
        const int k = (w - M + i) & (FxTap::N - 1);
        scope.push_back ({ tap.outL[(size_t) k].load (std::memory_order_relaxed), tap.outR[(size_t) k].load (std::memory_order_relaxed) });
    }
    // bands, log-spaced from 30 Hz to 18 kHz
    auto bands = [&] (const std::array<float, M>& x, std::array<float, kBands>& dst, std::array<float, kBands>& now) {
        std::fill (work.begin(), work.end(), 0.f);
        for (int i = 0; i < M; ++i) work[(size_t) i] = x[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (M - 1)));
        fft->performFrequencyOnlyForwardTransform (work.data(), true);
        for (int b = 0; b < kBands; ++b)
        {
            const float f0 = 30.f * std::pow (600.f, (float) b / (float) kBands), f1 = 30.f * std::pow (600.f, (float) (b + 1) / (float) kBands);
            const int i0 = juce::jlimit (1, M / 2 - 1, (int) (f0 / srNow * (float) M)), i1 = juce::jlimit (i0 + 1, M / 2, (int) (f1 / srNow * (float) M) + 1);
            float sum = 0.f;
            for (int i = i0; i < i1; ++i) sum += work[(size_t) i] * work[(size_t) i];
            const float db = 10.f * std::log10 (sum / (float) (i1 - i0) + 1.0e-12f) - 54.f;      // (about 0 dB for a full-scale sine)
            now[(size_t) b] = db;
            dst[(size_t) b] += (std::max (-90.f, db) - dst[(size_t) b]) * (db > dst[(size_t) b] ? 0.5f : 0.18f);
        }
    };
    std::array<float, kBands> nowIn {}, nowOut {};
    bands (in, specIn, nowIn);
    bands (out, specOut, nowOut);
    for (int b = 0; b < kBands; ++b)
        if (nowIn[(size_t) b] > -66.f) resp[(size_t) b] += (juce::jlimit (-36.f, 24.f, nowOut[(size_t) b] - nowIn[(size_t) b]) - resp[(size_t) b]) * 0.2f;
    // how loud, the last few seconds
    const int e = tap.envWrite.load (std::memory_order_acquire);
    for (int i = 0; i < FxTap::kEnv; ++i)
    {
        const int k = (e + i) % FxTap::kEnv;
        envIn[(size_t) i] = tap.envIn[(size_t) k].load (std::memory_order_relaxed);
        envOut[(size_t) i] = tap.envOut[(size_t) k].load (std::memory_order_relaxed);
    }
}

// ---------------------------------------------------------------- the pictures that listen
namespace
{
void drawBands (juce::Graphics& g, const std::array<float, FxVis::kBands>& sp, const juce::Rectangle<float>& a, juce::Colour c, float fillA, float lineA)
{
    juce::Path p;
    for (int b = 0; b < FxVis::kBands; ++b)
    {
        const float x = a.getX() + a.getWidth() * ((float) b + 0.5f) / (float) FxVis::kBands;
        const float y = a.getBottom() - a.getHeight() * juce::jlimit (0.f, 1.f, (sp[(size_t) b] + 72.f) / 72.f);
        if (b == 0) p.startNewSubPath (a.getX(), y);
        p.lineTo (x, y);
    }
    p.lineTo (a.getRight(), p.getCurrentPosition().y);
    juce::Path f (p); f.lineTo (a.getRight(), a.getBottom()); f.lineTo (a.getX(), a.getBottom()); f.closeSubPath();
    g.setColour (withA (c, fillA)); g.fillPath (f);
    if (lineA > 0.f) { g.setColour (withA (c, lineA)); g.strokePath (p, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved)); }
}
}

bool FxVis::paintLive (juce::Graphics& g, int T, float w, float h)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto area = juce::Rectangle<float> (18.f, 26.f, w - 36.f, h - 46.f);
    const juce::Colour hue = chimera::fxTypeCategory (T) == chimera::FXCatGear ? Pl.amber : Pl.gold;
    auto fx = [&] (float f, const juce::Rectangle<float>& a) { return a.getX() + a.getWidth() * std::log (std::max (30.f, f) / 30.f) / std::log (600.f); };
    auto title = [&] (const juce::String& s) { g.setFont (sans (10.5f, 500)); g.setColour (withA (Pl.txt, 0.8f)); g.drawText (s, juce::Rectangle<float> (18.f, 6.f, w - 36.f, 16.f), juce::Justification::centredLeft, false); };
    auto note = [&] (const juce::String& s, juce::Colour c) { g.setFont (mono (10.f, 500)); g.setColour (c); g.drawText (s, juce::Rectangle<float> (18.f, 6.f, w - 36.f, 16.f), juce::Justification::centredRight, false); };
    auto freqGrid = [&] (const juce::Rectangle<float>& a) {
        g.setFont (mono (9.f, 500));
        for (float f : { 100.f, 1000.f, 10000.f })
        {
            const float x = fx (f, a);
            g.setColour (mute (0.12f)); g.fillRect (x, a.getY(), 1.f, a.getHeight());
            g.setColour (withA (Pl.lab, 0.8f)); g.drawSingleLineText (f >= 1000.f ? juce::String ((int) (f / 1000.f)) + "k" : juce::String ((int) f), juce::roundToInt (x + 3.f), juce::roundToInt (a.getBottom() + 11.f));
        }
    };
    auto spectrum = [&] (const std::array<float, kBands>& sp, const juce::Rectangle<float>& a, juce::Colour c, float fillA, float lineA) { drawBands (g, sp, a, c, fillA, lineA); };
    // what it does to each frequency: the output against the input (0 dB: untouched)
    auto response = [&] (const juce::Rectangle<float>& a, juce::Colour c) {
        spectrum (specOut, a, Pl.lab, 0.10f, 0.f);
        auto y = [&] (float db) { return a.getCentreY() - juce::jlimit (-30.f, 18.f, db) / 30.f * a.getHeight() * 0.5f; };
        g.setColour (mute (0.25f)); g.fillRect (a.getX(), y (0.f), a.getWidth(), 1.f);
        g.setFont (mono (9.f, 500)); g.setColour (withA (Pl.lab, 0.8f));
        g.drawSingleLineText ("0 dB", juce::roundToInt (a.getX() + 2.f), juce::roundToInt (y (0.f) - 3.f));
        g.drawSingleLineText ("-24", juce::roundToInt (a.getX() + 2.f), juce::roundToInt (y (-24.f) - 3.f));
        juce::Path p;
        for (int b = 0; b < kBands; ++b)
        {
            const float x = a.getX() + a.getWidth() * ((float) b + 0.5f) / (float) kBands;
            if (b == 0) p.startNewSubPath (x, y (resp[(size_t) b])); else p.lineTo (x, y (resp[(size_t) b]));
        }
        g.setColour (withA (c, heard ? 1.f : 0.35f)); g.strokePath (p, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        freqGrid (a);
    };
    // how loud, in and out, over the last seconds (a tail rings on after the input stops; echoes come back)
    auto history = [&] (const juce::Rectangle<float>& a, juce::Colour c) {
        const int n = (int) envOut.size();
        const float secs = (float) (FxTap::kEnv * FxTap::kEnvHop) / srNow;
        auto y = [&] (float rms) { return a.getBottom() - a.getHeight() * juce::jlimit (0.f, 1.f, (20.f * std::log10 (rms + 1.0e-6f) + 60.f) / 60.f); };
        auto at = [&] (const std::array<float, 512>& e, int i) { return std::max ({ e[(size_t) std::max (0, i - 1)], e[(size_t) i], e[(size_t) std::min (n - 1, i + 1)] }); };
        juce::Path pin, pout;
        pin.startNewSubPath (a.getX(), a.getBottom());
        for (int i = 0; i < n; ++i)
        {
            const float x = a.getX() + a.getWidth() * (float) i / (float) (n - 1);
            pin.lineTo (x, y (at (envIn, i)));
            if (i == 0) pout.startNewSubPath (x, y (at (envOut, i))); else pout.lineTo (x, y (at (envOut, i)));
        }
        pin.lineTo (a.getRight(), a.getBottom()); pin.closeSubPath();
        g.setColour (withA (Pl.lab, 0.22f)); g.fillPath (pin);
        g.setColour (c); g.strokePath (pout, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
        g.setColour (mute (0.2f)); g.fillRect (a.getX(), a.getBottom(), a.getWidth(), 1.f);
        g.setFont (mono (9.f, 500)); g.setColour (withA (Pl.lab, 0.8f));
        g.drawSingleLineText ("-" + juce::String (secs, 1) + " s", juce::roundToInt (a.getX()), juce::roundToInt (a.getBottom() + 11.f));
        g.drawSingleLineText ("now", juce::roundToInt (a.getRight() - 20.f), juce::roundToInt (a.getBottom() + 11.f));
        // the key: grey what goes in, the colour what comes out
        g.setFont (sans (9.5f, 500));
        g.setColour (withA (Pl.lab, 0.9f)); g.drawSingleLineText ("in", juce::roundToInt (a.getRight() - 64.f), juce::roundToInt (a.getY() + 10.f));
        g.setColour (c); g.drawSingleLineText ("out", juce::roundToInt (a.getRight() - 44.f), juce::roundToInt (a.getY() + 10.f));
        // how long it rings: from the loudest of the last seconds down 30 dB, as the input went quiet (times 2: to 60)
        int peak = 0;
        for (int i = 1; i < n; ++i) if (envOut[(size_t) i] > envOut[(size_t) peak]) peak = i;
        for (int i = peak; i < n; ++i)
            if (envOut[(size_t) i] < envOut[(size_t) peak] * 0.0316f && envIn[(size_t) i] < envOut[(size_t) peak] * 0.01f && envOut[(size_t) peak] > 1.0e-3f)
            {
                const float rt = 2.f * (float) (i - peak) * (float) FxTap::kEnvHop / srNow;
                g.setFont (mono (10.f, 500)); g.setColour (Pl.cream);
                g.drawSingleLineText ("rings about " + juce::String (rt, rt < 1.f ? 2 : 1) + " s", juce::roundToInt (a.getX() + 4.f), juce::roundToInt (a.getY() + 10.f));
                break;
            }
    };
    switch (T)
    {
        case chimera::FXSwamp:
        {
            // BAGNO: the microcontroller's random steps, the delay they give the bucket brigade (the wobble you hear),
            // and how far the low pass gate opens
            title ("random steps, the delay they set (the wobble), the gate");
            bool any = false;
            pr.engine.rack.withUnit (slot, T, [&] (chimera::FXUnit& u) {
                auto* sw = dynamic_cast<chimera::SwampFX*> (&u);
                if (sw == nullptr) return;
                any = true;
                constexpr int N = chimera::SwampFX::kTrace;
                const int wr = sw->traceWrite.load();
                auto at = [&] (const std::array<std::atomic<float>, N>& a, int i) { return a[(size_t) ((wr + i) % N)].load (std::memory_order_relaxed); };
                const auto top = area.withHeight (area.getHeight() * 0.58f), gate = area.withTrimmedTop (area.getHeight() * 0.68f);
                auto ym = [&] (float v) { return top.getBottom() - 4.f - juce::jlimit (0.f, 1.f, v) * (top.getHeight() - 8.f); };
                juce::Path steps, clock;
                const float dMax = chimera::SwampFX::kMaxDelayMs;
                for (int i = 0; i < N; ++i)
                {
                    const float x = top.getX() + top.getWidth() * (float) i / (float) (N - 1);
                    const float st = ym (at (sw->traceStep, i)), c = ym ((dMax / std::max (0.5f, at (sw->traceDelay, i)) - 1.f) * 0.5f);
                    if (i == 0) { steps.startNewSubPath (x, st); clock.startNewSubPath (x, c); }
                    else { steps.lineTo (x, steps.getCurrentPosition().y); steps.lineTo (x, st); clock.lineTo (x, c); }
                }
                g.setColour (withA (Pl.lab, 0.6f)); g.strokePath (steps, juce::PathStrokeType (1.f));
                g.setColour (hue); g.strokePath (clock, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                auto yg = [&] (float hz) { return gate.getBottom() - juce::jlimit (0.f, 1.f, std::log (std::max (100.f, hz) / 100.f) / std::log (160.f)) * gate.getHeight(); };
                juce::Path area2;
                area2.startNewSubPath (gate.getX(), gate.getBottom());
                for (int i = 0; i < N; ++i) area2.lineTo (gate.getX() + gate.getWidth() * (float) i / (float) (N - 1), yg (at (sw->traceCutoff, i)));
                area2.lineTo (gate.getRight(), gate.getBottom()); area2.closeSubPath();
                g.setColour (withA (Pl.cream, 0.28f)); g.fillPath (area2);
                g.setFont (sans (9.5f, 500)); g.setColour (withA (Pl.lab, 0.9f));
                g.drawSingleLineText ("random steps", juce::roundToInt (top.getX() + 4.f), juce::roundToInt (top.getY() + 10.f));
                g.drawSingleLineText ("low pass gate", juce::roundToInt (gate.getX() + 4.f), juce::roundToInt (gate.getY() + 10.f));
                const float dNow = at (sw->traceDelay, N - 1), fNow = at (sw->traceCutoff, N - 1);
                g.setFont (mono (10.f, 500)); g.setColour (hue);
                g.drawText ("delay " + juce::String (dNow, 2) + " ms", juce::Rectangle<float> (top.getX(), top.getY(), top.getWidth() - 4.f, 14.f), juce::Justification::centredRight, false);
                g.setColour (Pl.cream);
                g.drawText (fNow >= 1000.f ? juce::String (fNow / 1000.f, 1) + " kHz" : juce::String (juce::roundToInt (fNow)) + " Hz",
                            juce::Rectangle<float> (gate.getX(), gate.getY(), gate.getWidth() - 4.f, 14.f), juce::Justification::centredRight, false);
                const float span = (float) N / std::max (1.f, sw->traceRate.load());
                g.setFont (mono (9.f, 500)); g.setColour (withA (Pl.lab, 0.8f));
                g.drawSingleLineText ("last " + juce::String (span, 1) + " s", juce::roundToInt (area.getX()), juce::roundToInt (area.getBottom() + 11.f));
            });
            return any;
        }
        case chimera::FXOver:
        {
            // OVER: a radio receiver. Where TUNE parks it, where it really is (pulled to what you play), how well it locks
            title ("the receiver: where it is tuned, how well it locks");
            bool any = false;
            pr.engine.rack.withUnit (slot, T, [&] (chimera::FXUnit& u) {
                auto* ov = dynamic_cast<chimera::OverFX*> (&u);
                if (ov == nullptr) return;
                any = true;
                const auto dial = area.withHeight (area.getHeight() * 0.42f), tr = area.withTrimmedTop (area.getHeight() * 0.55f);
                // the dial: a frequency scale, the stations it could pick up (what comes out), the needle
                spectrum (specOut, dial, hue, 0.16f, 0.5f);
                freqGrid (dial);
                const float park = ov->parkedHz.load(), rx = ov->receiverHz.load(), car = ov->carrierHz.load(), sig = juce::jlimit (0.f, 1.f, ov->signal.load());
                g.setColour (withA (Pl.lab, 0.7f)); g.drawLine (fx (park, dial), dial.getY(), fx (park, dial), dial.getBottom(), 1.f);
                g.setColour (hue); g.drawLine (fx (rx, dial), dial.getY() - 2.f, fx (rx, dial), dial.getBottom() + 2.f, 2.f);
                g.setColour (Pl.cream); g.fillEllipse (fx (car, dial) - 3.5f, dial.getCentreY() - 3.5f, 7.f, 7.f);
                note ((rx >= 1000.f ? juce::String (rx / 1000.f, 2) + " kHz" : juce::String (juce::roundToInt (rx)) + " Hz") + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 lock ")) + juce::String (juce::roundToInt (sig * 100.f)) + "%", hue);
                // the last seconds: the level coming through and the lock
                constexpr int N = chimera::OverFX::kTrace;
                const int wr = ov->traceWrite.load();
                juce::Path lp, sp;
                for (int i = 0; i < N; ++i)
                {
                    const int k = (wr + i) % N;
                    const float x = tr.getX() + tr.getWidth() * (float) i / (float) (N - 1);
                    const float lv = juce::jlimit (0.f, 1.f, ov->traceLevel[(size_t) k].load (std::memory_order_relaxed));
                    const float sg = juce::jlimit (0.f, 1.f, ov->traceSignal[(size_t) k].load (std::memory_order_relaxed));
                    if (i == 0) { lp.startNewSubPath (x, tr.getBottom() - lv * tr.getHeight()); sp.startNewSubPath (x, tr.getBottom() - sg * tr.getHeight()); }
                    else { lp.lineTo (x, tr.getBottom() - lv * tr.getHeight()); sp.lineTo (x, tr.getBottom() - sg * tr.getHeight()); }
                }
                g.setColour (withA (Pl.lab, 0.7f)); g.strokePath (lp, juce::PathStrokeType (1.f));
                g.setColour (Pl.cream); g.strokePath (sp, juce::PathStrokeType (1.6f));
                g.setFont (sans (9.5f, 500));
                g.setColour (withA (Pl.lab, 0.9f)); g.drawSingleLineText ("level", juce::roundToInt (tr.getX() + 4.f), juce::roundToInt (tr.getY() + 10.f));
                g.setColour (Pl.cream); g.drawSingleLineText ("lock", juce::roundToInt (tr.getX() + 40.f), juce::roundToInt (tr.getY() + 10.f));
            });
            return any;
        }
        case chimera::FXGon:
        {
            // GON: the delay time as the sequence steps it (the clock), the step it is on, and the echoes coming back
            title ("the delay as the sequence steps it, and the echoes");
            bool any = false;
            pr.engine.rack.withUnit (slot, T, [&] (chimera::FXUnit& u) {
                auto* gn = dynamic_cast<chimera::GonFX*> (&u);
                if (gn == nullptr) return;
                any = true;
                const auto top = area.withHeight (area.getHeight() * 0.42f), bot = area.withTrimmedTop (area.getHeight() * 0.55f);
                constexpr int N = chimera::GonFX::kTrace;
                const int wr = gn->traceWrite.load();
                float lo = 1.0e9f, hi = 0.f;
                for (int i = 0; i < N; ++i) { const float d = gn->traceDelay[(size_t) i].load (std::memory_order_relaxed); if (d > 0.f) { lo = std::min (lo, d); hi = std::max (hi, d); } }
                if (hi <= 0.f) { lo = 10.f; hi = 1000.f; }
                lo = std::max (1.f, lo * 0.7f); hi = std::max (lo * 2.f, hi * 1.4f);
                juce::Path p;
                for (int i = 0; i < N; ++i)
                {
                    const float d = gn->traceDelay[(size_t) ((wr + i) % N)].load (std::memory_order_relaxed);
                    const float x = top.getX() + top.getWidth() * (float) i / (float) (N - 1);
                    const float y = top.getBottom() - top.getHeight() * juce::jlimit (0.f, 1.f, std::log (std::max (lo, d) / lo) / std::log (hi / lo));
                    if (i == 0) p.startNewSubPath (x, y); else { p.lineTo (x, p.getCurrentPosition().y); p.lineTo (x, y); }
                }
                g.setColour (hue); g.strokePath (p, juce::PathStrokeType (1.8f));
                const int steps = std::max (1, gn->uiSteps.load()), on = gn->uiStep.load();
                for (int k = 0; k < steps; ++k)
                {
                    g.setColour (k == on ? Pl.cream : withA (Pl.lab, 0.6f));
                    g.fillEllipse (top.getRight() - 14.f * (float) (steps - k), top.getY() + 2.f, 8.f, 8.f);
                }
                note ("delay " + juce::String (juce::roundToInt (gn->uiDelayMs.load())) + " ms", hue);
                history (bot, Pl.cream);
            });
            return any;
        }
        case chimera::FXPhaser: case chimera::FXDistance: case chimera::FXLoFi:
            title (T == chimera::FXPhaser ? "what it does to each frequency: the notches sweeping (out against in)"
                 : T == chimera::FXDistance ? "what the air does to each frequency (out against in): the far away loses its top"
                                            : "what the converter does to each frequency (out against in)");
            response (area, hue);
            return true;
        case chimera::FXReverb: case chimera::FXIR: case chimera::FXSala: case chimera::FXDelay:
            title (T == chimera::FXDelay ? "how loud, in and out: the echoes coming back" : "how loud, in and out: the tail ringing on after you stop");
            history (area, hue);
            return true;
        case chimera::FXComp:
        {
            // what goes in, what comes out, and how much it turns down, over the last seconds
            title ("in, out, and how much it turns down");
            bool any = false;
            pr.engine.rack.withUnit (slot, T, [&] (chimera::FXUnit& u) {
                auto* c = dynamic_cast<chimera::CompFX*> (&u);
                if (c == nullptr) return;
                any = true;
                constexpr int N = chimera::CompMeter::kHist;
                const int wr = c->meter.write.load();
                auto y = [&] (float db) { return area.getY() + area.getHeight() * juce::jlimit (0.f, 1.f, -db / 60.f); };
                juce::Path pi, po, pg;
                pg.startNewSubPath (area.getX(), area.getY());
                for (int i = 0; i < N; ++i)
                {
                    const int k = (wr + i) % N;
                    const float x = area.getX() + area.getWidth() * (float) i / (float) (N - 1);
                    const float din = c->meter.in[(size_t) k].load (std::memory_order_relaxed), dout = c->meter.out[(size_t) k].load (std::memory_order_relaxed);
                    const float gr = std::abs (c->meter.gr[(size_t) k].load (std::memory_order_relaxed));
                    if (i == 0) { pi.startNewSubPath (x, y (din)); po.startNewSubPath (x, y (dout)); } else { pi.lineTo (x, y (din)); po.lineTo (x, y (dout)); }
                    pg.lineTo (x, area.getY() + area.getHeight() * juce::jlimit (0.f, 1.f, gr / 24.f) * 0.5f);
                }
                pg.lineTo (area.getRight(), area.getY()); pg.closeSubPath();
                g.setColour (withA (Pl.coral, 0.35f)); g.fillPath (pg);
                g.setColour (withA (Pl.lab, 0.6f)); g.strokePath (pi, juce::PathStrokeType (1.f));
                g.setColour (hue); g.strokePath (po, juce::PathStrokeType (1.8f));
                grS += (std::abs (c->meter.grNow.load()) - grS) * 0.3f;
                note ("-" + juce::String (grS, 1) + " dB", Pl.coral);
                g.setFont (sans (9.5f, 500));
                g.setColour (withA (Pl.coral, 0.9f)); g.drawSingleLineText ("turned down", juce::roundToInt (area.getX() + 4.f), juce::roundToInt (area.getY() + 12.f));
                g.setColour (withA (Pl.lab, 0.9f)); g.drawSingleLineText ("in", juce::roundToInt (area.getRight() - 64.f), juce::roundToInt (area.getBottom() - 4.f));
                g.setColour (hue); g.drawSingleLineText ("out", juce::roundToInt (area.getRight() - 44.f), juce::roundToInt (area.getBottom() - 4.f));
            });
            return any;
        }
        case chimera::FXRing:
        {
            // the sound's frequencies, the carrier, and the new ones they make (above and below it)
            title ("the frequencies going in, and what comes out around the carrier");
            spectrum (specIn, area, Pl.lab, 0.12f, 0.5f);
            spectrum (specOut, area, hue, 0.18f, 1.f);
            freqGrid (area);
            pr.engine.rack.withUnit (slot, T, [&] (chimera::FXUnit& u) {
                if (auto* r = dynamic_cast<chimera::RingFX*> (&u))
                {
                    const float c = r->uiCarrierHz.load();
                    g.setColour (Pl.cream); g.drawLine (fx (c, area), area.getY(), fx (c, area), area.getBottom(), 1.5f);
                    note ("carrier " + juce::String (juce::roundToInt (c)) + " Hz", Pl.cream);
                }
            });
            return true;
        }
        case chimera::FXGlitch:
            title ("the frequencies going in, and coming out at the new pitch");
            spectrum (specIn, area, Pl.lab, 0.12f, 0.5f);
            spectrum (specOut, area, hue, 0.18f, 1.f);
            freqGrid (area);
            note ((get ("note") >= 0.f ? "+" : "") + juce::String (juce::roundToInt (get ("note"))) + " st", Pl.cream);
            return true;
        case chimera::FXStereo:
        {
            // left against right: a line up the middle is mono, a wide cloud is wide
            title ("left against right: up the middle is mono, spread out is wide");
            const float cx = w * 0.5f, cy = area.getCentreY(), r = area.getHeight() * 0.48f;
            g.setColour (mute (0.25f));
            g.drawLine (cx, cy - r, cx, cy + r, 1.f); g.drawLine (cx - r, cy, cx + r, cy, 1.f);
            float pk = 1.0e-3f;
            for (auto q : scope) pk = std::max (pk, std::max (std::abs (q.x), std::abs (q.y)));
            const float k = r / std::max (0.05f, pk) * 0.9f;
            double side = 0.0, mid = 0.0;
            for (auto q : scope)
            {
                const float m = (q.x + q.y) * 0.7071f, sd = (q.y - q.x) * 0.7071f;
                mid += (double) m * m; side += (double) sd * sd;
                g.setColour (withA (hue, 0.4f)); g.fillRect (cx + sd * k - 1.f, cy - m * k - 1.f, 2.f, 2.f);
            }
            note ("width " + juce::String (juce::roundToInt (100.f * (float) std::sqrt (side / std::max (1.0e-9, mid + side)) * 1.414f)) + "%", Pl.cream);
            return true;
        }
        default: return false;
    }
}

void FxVis::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    if (slot < 0) return;
    const int T = pr.slotType (slot);
    const bool on = pr.value (pSlot (slot, 1)) > 0.5f;
    const float w = (float) getWidth(), h = (float) getHeight(), t = (float) host.now(), lv = on ? level : 0.f;
    surface (g, getLocalBounds().toFloat(), 0.4f, 10.f);
    const bool gear = chimera::fxTypeCategory (T) == chimera::FXCatGear;
    if (gear)
    {
        juce::ColourGradient gr (withA (Pl.amber, 0.10f), 0.f, 0.f, withA (Pl.rod, 0.03f), 0.f, h, false);
        g.setGradientFill (gr); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.f);
        g.setColour (withA (Pl.amber, 0.5f));
        for (auto q : { juce::Point<float> (12.f, 12.f), juce::Point<float> (w - 12.f, 12.f), juce::Point<float> (12.f, h - 12.f), juce::Point<float> (w - 12.f, h - 12.f) })
            g.fillEllipse (q.x - 2.5f, q.y - 2.5f, 5.f, 5.f);
    }
    const bool live = paintLive (g, T, w, h);
    auto wave = [&] (juce::Colour c, float a, float amp, float freq, float speed, float phase, float lw) {
        juce::Path p;
        for (int i = 0; i <= 160; ++i)
        {
            const float x = 20.f + (float) i / 160.f * (w - 40.f);
            const float y = h * 0.5f + std::sin ((float) i * freq + t * speed + phase) * amp;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (withA (c, a)); g.strokePath (p, juce::PathStrokeType (lw));
    };
    if (live) {}
    else if (T == chimera::FXAmbient)
    {
        const juce::Colour tints[] = { Pl.cream, Pl.sky, Pl.orchid, Pl.mint };
        const juce::Colour tint = tints[juce::jlimit (0, 3, choice ("engine"))];
        const float size = get ("size"), decay = get ("decay"), bloom = get ("bloom");
        if (rnd.nextFloat() < lv * 0.9f)
            for (int i = 0; i < 3; ++i)
                pts.push_back ({ w * 0.5f + (rnd.nextFloat() - 0.5f) * 30.f, h * 0.5f + (rnd.nextFloat() - 0.5f) * 30.f,
                                 (rnd.nextFloat() - 0.5f) * (20.f + size * 60.f), (rnd.nextFloat() - 0.5f) * (14.f + size * 40.f), 0.5f, 3.f + rnd.nextFloat() * 6.f });
        const float dn = juce::jlimit (0.f, 1.f, std::log (std::max (0.1f, decay)) / std::log (60.f));
        for (auto& q : pts) { q.x += q.vx / 60.f; q.y += q.vy / 60.f; q.r += 0.06f + size * 0.1f; q.a *= 1.f - (0.012f + (1.f - dn) * 0.04f) * (1.f - bloom * 0.6f); }
        pts.erase (std::remove_if (pts.begin(), pts.end(), [] (const Pt& q) { return q.a < 0.01f; }), pts.end());
        if (pts.size() > 260) pts.erase (pts.begin(), pts.begin() + (long) (pts.size() - 260));
        for (auto& q : pts)
        {
            juce::ColourGradient rg (withA (tint, q.a * 0.5f), q.x, q.y, withA (tint, 0.f), q.x + q.r, q.y, true);
            g.setGradientFill (rg); g.fillEllipse (q.x - q.r, q.y - q.r, q.r * 2.f, q.r * 2.f);
        }
    }
    else if (T == chimera::FXSpring)
    {
        const int n = juce::jlimit (1, 3, choice ("count") + 1);
        const float tension = get ("tension"), decay = juce::jlimit (0.f, 1.f, get ("decay") / 8.f), drip = get ("drip");
        for (int k = 0; k < n; ++k)
        {
            const float y = h / (float) (n + 1) * (float) (k + 1);
            juce::Path p;
            for (int i = 0; i <= 200; ++i)
            {
                const float x = 20.f + (float) i / 200.f * (w - 40.f);
                const float wob = std::sin ((float) i * 0.9f + t * (12.f + tension * 20.f)) * (3.f + lv * 9.f * (0.5f + decay)) * std::sin ((float) i / 200.f * kPi);
                if (i == 0) p.startNewSubPath (x, y + wob); else p.lineTo (x, y + wob);
            }
            g.setColour (withA (Pl.cream, 0.5f + 0.4f * lv)); g.strokePath (p, juce::PathStrokeType (1.2f));
        }
        if (rnd.nextFloat() < lv * drip) pts.push_back ({ 30.f + rnd.nextFloat() * (w - 60.f), h * 0.5f, 0.f, 0.f, 1.f, 2.f });
        for (auto& q : pts) { q.a *= 0.92f; g.setColour (withA (Pl.cyan, q.a)); g.fillEllipse (q.x - 2.f, q.y + (1.f - q.a) * 30.f - 2.f, 4.f, 4.f); }
        pts.erase (std::remove_if (pts.begin(), pts.end(), [] (const Pt& q) { return q.a < 0.05f; }), pts.end());
    }
    else if (T == chimera::FXTape || T == chimera::FXJurand)
    {
        const float rot = t * (T == chimera::FXJurand ? 1.f + get ("rate") * 0.3f : 2.2f), cy = h * 0.42f;
        const float rx[] = { w * 0.25f, w * 0.75f };
        for (int i = 0; i < 2; ++i)
        {
            const float x = rx[i];
            g.setColour (withA (Pl.cream, 0.5f)); g.drawEllipse (x - 46.f, cy - 46.f, 92.f, 92.f, 1.5f);
            const float hr = 18.f + (float) i * 8.f;
            g.setColour (withA (Pl.rod, 0.35f)); g.fillEllipse (x - hr, cy - hr, hr * 2.f, hr * 2.f);
            for (int k = 0; k < 3; ++k)
            {
                const float a = rot + (float) k * 2.094f;
                g.setColour (withA (Pl.cream, 0.45f)); g.drawLine (x, cy, x + std::cos (a) * 40.f, cy + std::sin (a) * 40.f, 1.f);
            }
        }
        const float wow = T == chimera::FXTape ? get ("wow") : 0.2f;
        juce::Path p;
        for (int i = 0; i <= 100; ++i)
        {
            const float x = rx[0] + (float) i / 100.f * (rx[1] - rx[0]);
            const float y = cy + 60.f + std::sin ((float) i * 0.2f + t * 4.f) * wow * 5.f * (0.3f + lv);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (withA (Pl.amber, 0.7f)); g.strokePath (p, juce::PathStrokeType (2.f));
        if (T == chimera::FXJurand)
        {
            const int mode = choice ("mode");
            for (int k = 0; k < 3; ++k)
            {
                const float x = w * 0.38f + (float) k * w * 0.12f;
                const bool hd = ((mode % 4) + 1) & (1 << k);
                g.setColour (hd ? withA (Pl.gold, 0.6f + 0.4f * lv * std::abs (std::sin (t * 6.f + (float) k))) : mute (0.3f));
                g.fillRoundedRectangle (x - 8.f, cy + 66.f, 16.f, 12.f, 3.f);
            }
        }
        else { const float dr = get ("drive"); g.setColour (withA (Pl.coral, 0.15f + 0.6f * lv * dr)); g.fillEllipse (w * 0.5f - (10.f + 10.f * dr), cy + 60.f - (10.f + 10.f * dr), (10.f + 10.f * dr) * 2.f, (10.f + 10.f * dr) * 2.f); }
    }
    else if (T == chimera::FXDelay)
    {
        const float fb = juce::jlimit (0.f, 1.f, get ("fb"));
        const int n = std::min (14, 2 + juce::roundToInt (fb * 12.f));
        const bool pp = choice ("mode") == 1;
        for (int k = 0; k < n; ++k)
        {
            const float a = std::pow (fb, (float) k) * lv;
            const float x = 40.f + (float) k * (w - 80.f) / (float) n, y = h * 0.5f + (pp ? (k % 2 ? -1.f : 1.f) * 40.f : 0.f);
            const float r = 4.f + 8.f * a;
            g.setColour (withA (k ? Pl.cyan : Pl.gold, 0.15f + 0.85f * a)); g.fillEllipse (x - r, y - r, r * 2.f, r * 2.f);
        }
    }
    else if (T == chimera::FXComp)
    {
        const bool butter = choice ("character") == 1;
        const float th = juce::jlimit (0.f, 1.f, (get ("thresh") + 60.f) / 60.f), ra = std::max (1.f, get ("ratio"));
        juce::Path p;
        for (int i = 0; i <= 100; ++i)
        {
            const float x = (float) i / 100.f, y = x < th ? x : th + (x - th) / ra;
            const float px = 20.f + x * (w * 0.55f - 40.f), py = h - 20.f - y * (h - 40.f);
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        g.setColour (butter ? Pl.amber : Pl.gold); g.strokePath (p, juce::PathStrokeType (2.f));
        float gr = 0.f;
        if (auto* c = dynamic_cast<chimera::CompFX*> (pr.engine.rack.unitForUI (slot))) gr = -c->meter.grNow.load();
        grS += (gr - grS) * 0.3f;
        g.setColour (mute (0.2f)); g.fillRect (w * 0.7f, 20.f, 22.f, h - 40.f);
        g.setColour (Pl.coral); g.fillRect (w * 0.7f, 20.f, 22.f, (h - 40.f) * juce::jlimit (0.f, 1.f, std::abs (grS) / 24.f));
        g.setFont (mono (10.f, 500)); g.setColour (Pl.cream);
        g.drawSingleLineText ("-" + juce::String (std::abs (grS), 1) + " dB", juce::roundToInt (w * 0.7f + 32.f), 32);
    }
    else if (T == chimera::FXDrive)
    {
        const float amt = get ("amt"), k = 1.f + amt * 9.f;
        const int ch = choice ("type");
        auto F = [&] (float x) {
            float y;
            switch (ch)
            {
                case 1: y = std::tanh (k * x + 0.3f * k * x * x) / std::tanh (k + 0.3f * k); break;
                case 2: y = juce::jlimit (-1.f, 1.f, k * x); break;
                case 3: y = std::sin (k * x * 1.2f); break;
                case 4: { const float q = 12.f - amt * 10.f; y = std::round (x * q) / q; break; }
                case 5: y = std::cos (3.f * std::acos (juce::jlimit (-1.f, 1.f, x))) * amt + x * (1.f - amt); break;
                case 6: y = std::abs (k * x) > 1.f ? (x > 0 ? 1.f : -1.f) * (2.f - std::min (2.f, std::abs (k * x))) : k * x; break;
                case 7: y = std::tanh (k * 2.2f * x); break;
                case 8: y = std::tanh (k * x) * (0.75f + 0.25f * std::sin (x * 9.f)); break;
                default: y = std::tanh (k * x); break;
            }
            return juce::jlimit (-1.1f, 1.1f, y);
        };
        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const float x = (float) i / 60.f - 1.f, y = F (x);
            const float px = w * 0.5f + x * (w * 0.5f - 30.f), py = h * 0.5f - y * (h * 0.5f - 20.f);
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        drawBands (g, specOut, juce::Rectangle<float> (20.f, h * 0.55f, w - 40.f, h * 0.45f - 14.f), Pl.lab, 0.12f, 0.3f);
        g.setColour (Pl.gold); g.strokePath (p, juce::PathStrokeType (2.f));
        // where the sound hits the curve now: its peak in the last moment, either way
        const float xi = juce::jlimit (0.f, 1.f, envIn[envIn.size() - 1] * 1.414f) * (std::sin (t * 2.f) >= 0.f ? 1.f : -1.f);
        g.setColour (Pl.cream); g.fillEllipse (w * 0.5f + xi * (w * 0.5f - 30.f) - 4.f, h * 0.5f - F (xi) * (h * 0.5f - 20.f) - 4.f, 8.f, 8.f);
        g.setFont (sans (9.5f, 500)); g.setColour (withA (Pl.lab, 0.9f));
        g.drawSingleLineText ("the curve the sound goes through; the dot, how hard it hits it now; below, what comes out", 20, 14);
    }
    else if (T == chimera::FXStereo)
    {
        const float wd = get ("width");
        g.setColour (mute (0.25f));
        g.drawLine (w * 0.5f, 14.f, w * 0.5f, h - 14.f, 1.f);
        g.drawLine (w * 0.5f - 100.f, h * 0.5f, w * 0.5f + 100.f, h * 0.5f, 1.f);
        for (int i = 0; i < 160; ++i)
        {
            const float a = std::sin (t * 7.f + (float) i * 0.37f) * lv, b = std::sin (t * 7.3f + (float) i * 0.41f + 0.5f) * lv;
            const float m = (a + b) * 0.5f, sd = (a - b) * 0.5f * wd;
            g.setColour (withA (Pl.gold, 0.35f)); g.fillRect (w * 0.5f + sd * 90.f - 1.f, h * 0.5f - m * 90.f - 1.f, 2.f, 2.f);
        }
    }
    else if (T == chimera::FXIR)
    {
        juce::Random r ((juce::int64) (13 + (int) get ("ir")));
        const float len = juce::jlimit (0.05f, 1.f, get ("length")), size = juce::jlimit (0.f, 2.f, get ("size"));
        juce::Path p;
        for (int i = 0; i < 260; ++i)
        {
            const float x = 20.f + (float) i / 260.f * (w - 40.f) * (0.4f + 0.6f * len);
            const float e = std::exp (-(float) i / (40.f + size * 60.f));
            const float y = (r.nextFloat() - 0.5f) * 2.f * e * (h * 0.5f - 20.f);
            p.startNewSubPath (x, h * 0.5f - y); p.lineTo (x, h * 0.5f + y);
        }
        g.setColour (withA (Pl.cream, 0.55f)); g.strokePath (p, juce::PathStrokeType (1.f));
        const float ph = std::fmod (t * 0.5f, 1.f);
        g.setColour (withA (Pl.gold, 0.4f + 0.6f * lv)); g.fillRect (20.f + ph * (w - 40.f) * (0.4f + 0.6f * len), 16.f, 1.5f, h - 32.f);
        chimera::IRInfo info;
        g.setFont (sans (10.f, 500)); g.setColour (withA (Pl.txt, 0.75f));
        if (chimera::IRLibrary::get().find ((int) get ("ir"), info)) g.drawSingleLineText (info.category + ": " + info.name, 20, juce::roundToInt (h - 14.f));
    }
    else if (T == chimera::FXChorus)
    {
        const float rate = get ("rate"), depth = get ("depth");
        for (int k = 0; k < 3; ++k)
        {
            juce::Path p;
            for (int i = 0; i <= 160; ++i)
            {
                const float x = 20.f + (float) i / 160.f * (w - 40.f);
                const float y = h * 0.5f + std::sin ((float) i * 0.12f + t * 3.f + std::sin (t * (0.5f + rate) + (float) k * 2.f) * depth * 3.f) * (30.f + 20.f * lv);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            const juce::Colour cs[] = { Pl.gold, Pl.cream, Pl.sky };
            g.setColour (withA (cs[k], 0.55f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        }
    }
    else if (T == chimera::FXEq)
    {
        // the curve: cuts, shelves and the bell, on a log axis from 20 Hz to 20 kHz
        const float lc = get ("lowcut"), lf = get ("lowfreq"), lg = get ("lowgain"), mf = get ("midfreq"), mg = get ("midgain"), mq = std::max (0.2f, get ("midq"));
        const float hf = get ("highfreq"), hg = get ("highgain"), hc = get ("highcut");
        auto db = [&] (float f) {
            float d = 0.f;
            if (lc > 21.f) d += 10.f * std::log10 (1.f / (1.f + std::pow (lc / f, 4.f)));
            if (hc < 19900.f) d += 10.f * std::log10 (1.f / (1.f + std::pow (f / hc, 4.f)));
            d += lg / (1.f + std::pow (f / lf, 2.f));
            d += hg / (1.f + std::pow (hf / f, 2.f));
            const float o = std::log2 (f / mf) * mq * 1.4f;
            d += mg * std::exp (-o * o);
            return d;
        };
        {
            g.setFont (sans (10.5f, 500)); g.setColour (withA (Pl.txt, 0.8f));
            g.drawSingleLineText ("the curve you set; behind it, what comes out now", 20, 14);
            // what comes out now, behind the curve
            const float x0 = 20.f + std::log10 (30.f / 20.f) / 3.f * (w - 40.f), x1 = 20.f + std::log10 (18000.f / 20.f) / 3.f * (w - 40.f);
            drawBands (g, specOut, juce::Rectangle<float> (x0, 14.f, x1 - x0, h - 28.f), Pl.lab, 0.14f, 0.35f);
        }
        g.setColour (mute (0.12f));
        for (float f : { 100.f, 1000.f, 10000.f }) { const float x = 20.f + std::log10 (f / 20.f) / 3.f * (w - 40.f); g.fillRect (x, 14.f, 1.f, h - 28.f); }
        g.fillRect (20.f, h * 0.5f, w - 40.f, 1.f);
        juce::Path p;
        for (int i = 0; i <= 180; ++i)
        {
            const float f = 20.f * std::pow (1000.f, (float) i / 180.f);
            const float y = juce::jlimit (8.f, h - 8.f, h * 0.5f - db (f) / 18.f * (h * 0.4f));
            const float x = 20.f + (float) i / 180.f * (w - 40.f);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (Pl.gold); g.strokePath (p, juce::PathStrokeType (2.f));
        g.setFont (mono (9.5f, 500)); g.setColour (Pl.lab);
        g.drawSingleLineText ("100", juce::roundToInt (22.f + std::log10 (5.f) / 3.f * (w - 40.f)), juce::roundToInt (h - 10.f));
        g.drawSingleLineText ("1k", juce::roundToInt (22.f + std::log10 (50.f) / 3.f * (w - 40.f)), juce::roundToInt (h - 10.f));
        g.drawSingleLineText ("10k", juce::roundToInt (22.f + std::log10 (500.f) / 3.f * (w - 40.f)), juce::roundToInt (h - 10.f));
    }
    else if (T == chimera::FXRing)
    {
        // the sound, the carrier, and what they make together
        const float ratio = get ("ratio"), shape = get ("shape");
        juce::Path a, b;
        for (int i = 0; i <= 220; ++i)
        {
            const float x = (float) i / 220.f, px = 20.f + x * (w - 40.f);
            const float s = std::sin (x * 14.f + t * 2.f);
            float c = std::sin (x * 14.f * ratio * 2.f + t * 3.f);
            c = c * (1.f - shape) + (c >= 0.f ? 1.f : -1.f) * shape;
            if (i == 0) { a.startNewSubPath (px, h * 0.5f - s * h * 0.3f); b.startNewSubPath (px, h * 0.5f - s * c * h * 0.3f * (0.4f + lv * 2.f)); }
            else { a.lineTo (px, h * 0.5f - s * h * 0.3f); b.lineTo (px, h * 0.5f - s * c * h * 0.3f * (0.4f + lv * 2.f)); }
        }
        g.setColour (withA (Pl.lab, 0.35f)); g.strokePath (a, juce::PathStrokeType (1.f));
        g.setColour (Pl.gold); g.strokePath (b, juce::PathStrokeType (1.6f));
        if (auto* r = dynamic_cast<chimera::RingFX*> (pr.engine.rack.unitForUI (slot)))
        {
            g.setFont (mono (10.f, 500)); g.setColour (Pl.cream);
            g.drawSingleLineText ("carrier " + juce::String (juce::roundToInt (r->uiCarrierHz.load())) + " Hz", 20, 24);
        }
    }
    else if (T == chimera::FXLoFi)
    {
        // a wave through the converter: held in steps of the rate, rounded to the bits
        const float rate = get ("rate"), bits = get ("bits");
        const float steps = std::pow (2.f, bits - 1.f), hold = juce::jlimit (1.f, 80.f, 48000.f / rate * 1.2f);
        juce::Path a, b;
        for (int i = 0; i <= 240; ++i)
        {
            const float x = (float) i / 240.f, px = 20.f + x * (w - 40.f);
            const float s = std::sin (x * 9.f + t * 1.5f) * (0.5f + 0.4f * std::sin (x * 2.f - t)), held = (float) (std::floor ((float) i / hold) * hold) / 240.f;
            float q = std::sin (held * 9.f + t * 1.5f) * (0.5f + 0.4f * std::sin (held * 2.f - t));
            q = std::round (q * std::min (steps, 64.f)) / std::min (steps, 64.f);
            if (i == 0) { a.startNewSubPath (px, h * 0.5f - s * h * 0.38f); b.startNewSubPath (px, h * 0.5f - q * h * 0.38f); }
            else { a.lineTo (px, h * 0.5f - s * h * 0.38f); b.lineTo (px, h * 0.5f - q * h * 0.38f); }
        }
        g.setColour (withA (Pl.lab, 0.3f)); g.strokePath (a, juce::PathStrokeType (1.f));
        g.setColour (Pl.gold); g.strokePath (b, juce::PathStrokeType (1.5f));
    }
    else if (T == chimera::FXGlitch)
    {
        // the sound cut into short pieces, each played back at the new pitch
        const float note = get ("note"), tight = get ("tight");
        const float r = std::pow (2.f, note / 12.f);
        const int pieces = 4 + juce::roundToInt (tight * 10.f);
        for (int k = 0; k < pieces; ++k)
        {
            juce::Path p;
            const float x0 = 20.f + (float) k / (float) pieces * (w - 40.f), x1 = 20.f + (float) (k + 1) / (float) pieces * (w - 40.f) - 3.f;
            for (int i = 0; i <= 30; ++i)
            {
                const float u = (float) i / 30.f, px = x0 + u * (x1 - x0);
                const float y = h * 0.5f - std::sin (u * 6.f * r + (float) k * 1.3f + t * 3.f) * h * 0.3f * std::sin (u * 3.14159f) * (0.4f + lv * 2.f);
                if (i == 0) p.startNewSubPath (px, y); else p.lineTo (px, y);
            }
            g.setColour (withA (k % 2 ? Pl.gold : Pl.cream, 0.8f)); g.strokePath (p, juce::PathStrokeType (1.4f));
        }
        g.setFont (mono (10.f, 500)); g.setColour (Pl.cream);
        g.drawSingleLineText ((note >= 0.f ? "+" : "") + juce::String (juce::roundToInt (note)) + " st", 20, 24);
    }
    else if (T == chimera::FXWymiar)
    {
        // two lines swept against each other, crossing over to the other side
        const int m = choice ("buttons");
        const float speed = (m & 12) != 0 ? 0.5f : 0.25f, depth = 0.3f + 0.15f * (float) ((m & 1) + ((m >> 1) & 1) + ((m >> 2) & 1) * 2 + ((m >> 3) & 1) * 3);
        for (int side = 0; side < 2; ++side)
        {
            juce::Path p;
            for (int i = 0; i <= 160; ++i)
            {
                const float x = (float) i / 160.f, px = 20.f + x * (w - 40.f);
                const float sweep = std::sin (t * speed * 6.28f + (side ? 3.14159f : 0.f)) * depth;
                const float y = h * 0.5f - std::sin (x * 12.f + sweep * 4.f + (side ? 0.6f : 0.f)) * h * 0.28f * (m == 0 ? 0.2f : 1.f);
                if (i == 0) p.startNewSubPath (px, y); else p.lineTo (px, y);
            }
            g.setColour (withA (side ? Pl.cream : Pl.amber, 0.75f)); g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    }
    else if (T == chimera::FXKorale)
    {
        const float density = get ("density"), size = get ("size");
        if (rnd.nextFloat() < lv * (0.3f + density)) pts.push_back ({ 20.f + rnd.nextFloat() * (w - 40.f), 20.f + rnd.nextFloat() * (h - 40.f), 0.f, 0.f, 1.f, 2.f + size * 10.f });
        for (auto& q : pts) { q.a *= 0.94f; g.setColour (withA (Pl.amber, q.a * 0.6f)); g.fillEllipse (q.x - q.r, q.y - q.r, q.r * 2.f, q.r * 2.f); }
        pts.erase (std::remove_if (pts.begin(), pts.end(), [] (const Pt& q) { return q.a < 0.03f; }), pts.end());
    }
    else
    {
        const float shift = T == chimera::FXOver ? get ("shift") : 0.f;
        juce::Path p;
        for (int i = 0; i <= 200; ++i)
        {
            const float x = 20.f + (float) i / 200.f * (w - 40.f);
            const float y = h * 0.5f + std::sin ((float) i * 0.15f + t * 5.f) * std::sin ((float) i * 0.031f + t) * (20.f + 50.f * lv)
                            * (1.f + std::sin ((float) i * 1.7f + t * 40.f) * 0.3f * shift);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (withA (Pl.amber, 0.8f)); g.strokePath (p, juce::PathStrokeType (1.6f));
        juce::ignoreUnused (wave);
    }
    if (! on)
    {
        g.setColour (withA (Pl.dark, 0.55f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.f);
        g.setFont (sans (12.f, 500)); g.setColour (Pl.cream);
        g.drawText ("switched off", getLocalBounds(), juce::Justification::centred, false);
    }
    else
    {
        // nothing has come through lately: say so (in the middle, over a picture that has nothing to show)
        float recent = 0.f;
        for (float v : envOut) recent = std::max (recent, v);
        const bool quiet = live ? (recent < 1.0e-4f && ! heard) : lv < 0.003f;
        if (quiet)
        {
            const juce::String msg ("play a key to see it work");
            const float tw = juce::GlyphArrangement::getStringWidth (sans (10.5f, 500), msg) + 24.f;
            const juce::Rectangle<float> r ((w - tw) * 0.5f, h * 0.5f - 11.f, tw, 22.f);
            g.setColour (withA (Pl.dark, 0.7f)); g.fillRoundedRectangle (r, 11.f);
            g.setFont (sans (10.5f, 500)); g.setColour (withA (Pl.txt, 0.85f));
            g.drawText (msg, r, juce::Justification::centred, false);
        }
    }
}

// ================================================================ the open effect
namespace
{
std::vector<juce::String> essentials (int type)
{
    switch (type)
    {
        case chimera::FXDrive:   return { "type", "amt", "tone", "mix" };
        case chimera::FXChorus:  return { "mode", "rate", "depth", "fb", "mix" };
        case chimera::FXComp:    return { "character", "thresh", "ratio", "attack", "release", "butter", "mix" };
        case chimera::FXDelay:   return { "mode", "sync", "divL", "divR", "timeL", "timeR", "fb", "moddepth", "mix" };
        case chimera::FXSpring:  return { "decay", "tension", "drip", "count", "mix" };
        case chimera::FXTape:    return { "model", "drive", "wow", "flutter", "age", "hiss", "mix" };
        case chimera::FXSwamp:   return { "rate", "depth", "damp", "lpg", "mix" };
        case chimera::FXOver:    return { "tune", "shift", "drive", "wet", "dry" };
        case chimera::FXStereo:  return { "width", "monobelow", "haas", "exMix", "bbMix" };
        case chimera::FXIR:      return { "ir", "size", "predelay", "length", "mix" };
        case chimera::FXJurand:  return { "model", "mode", "rate", "intensity", "echovol", "revvol" };
        case chimera::FXGon:     return { "mix", "lpf", "regen", "glide" };
        case chimera::FXKorale:  return { "time", "size", "shape", "pitch", "density", "drywet" };
        case chimera::FXAmbient: return { "engine", "size", "decay", "bloom", "moddepth", "mix" };
        case chimera::FXEq:      return { "lowcut", "lowgain", "midfreq", "midgain", "highgain", "highcut" };
        case chimera::FXWymiar:  return { "buttons", "inmode" };
        case chimera::FXRing:    return { "track", "ratio", "freq", "shape", "soar", "mix" };
        case chimera::FXLoFi:    return { "rate", "bits", "square", "glitter", "drive", "mix" };
        case chimera::FXGlitch:  return { "note", "fine", "tight", "fb", "mix" };
        default: return {};
    }
}
bool visibleNow (MajonezProcessor& pr, int slot, const chimera::FXParamDef& d)
{
    if (d.showIf < 0) return true;
    const auto& defs = chimera::fxTypeParams (pr.slotType (slot));
    if (d.showIf >= (int) defs.size()) return true;
    const int v = (int) std::lround (defs[(size_t) d.showIf].fromNorm (pr.value (pSlotP (slot, d.showIf))));
    return ((d.showMask >> v) & 1u) != 0;
}
}

FxPanel::FxPanel (UiHost& h)
    : presets (h), host (h), sky (h), vis (h), onPill (h, "on"), removePill (h, "remove"), morePill (h, "more")
{
    addChildComponent (sky);
    addChildComponent (vis);
    onPill.setHelp ("switch this effect on or off. effects with tails let them ring out");
    onPill.onClick = [this] { auto& pr = host.proc(); if (slot >= 0) pr.setValue (pSlot (slot, 1), pr.value (pSlot (slot, 1)) > 0.5f ? 0.f : 1.f); };
    removePill.setHelp ("take this effect out of the chain");
    removePill.onClick = [this] { if (slot >= 0) host.proc().removeSlot (slot); };
    presets.onLoaded = [this] { layoutSig.clear(); };
    addChildComponent (presets);
    morePill.setHelp ("show every setting of this effect, or just the main ones");
    morePill.onClick = [this] { more = ! more; layoutSig.clear(); };
    addChildComponent (onPill); addChildComponent (removePill); addChildComponent (morePill);
    addChildComponent (view);
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollBarThickness (6);
    view.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, mute (0.35f));
}

juce::String FxPanel::signature() const
{
    auto& pr = host.proc();
    juce::String s = juce::String (slot) + ":" + juce::String (pr.slotType (slot)) + ":" + (more ? "m" : "-");
    if (slot >= 0)
    {
        const auto& defs = chimera::fxTypeParams (pr.slotType (slot));
        for (const auto& d : defs) s << (visibleNow (pr, slot, d) ? "1" : "0");
    }
    return s;
}

void FxPanel::build()
{
    auto& pr = host.proc();
    knobs.clear(); pills.clear(); rows.clear();
    holder.removeAllChildren();
    type = slot >= 0 ? pr.slotType (slot) : -1;
    const bool has = type > 0;
    sky.setVisible (has && type == FXRain);
    vis.setVisible (has && type != FXRain);
    onPill.setVisible (has); removePill.setVisible (has);
    view.setVisible (has);
    if (! has) { morePill.setVisible (false); repaint(); return; }
    const auto& defs = chimera::fxTypeParams (type);
    const auto ess = essentials (type);
    const bool rain = type == FXRain;
    std::vector<int> show;
    bool anyHidden = false;
    for (int k = 0; k < (int) defs.size(); ++k)
    {
        const auto& d = defs[(size_t) k];
        if (! visibleNow (pr, slot, d)) continue;
        // on a send the effect is all wet: its own mix is not yours to set
        if (chainOfSlot (slot) != 0 && (d.def.id == "mix" || d.def.id == "drywet" || d.def.id == "dry" || d.def.id == "invol")) continue;
        const bool essential = rain || ess.empty() || std::find (ess.begin(), ess.end(), d.def.id) != ess.end();
        if (! essential && ! more) { anyHidden = true; continue; }
        if (! essential) anyHidden = true;
        show.push_back (k);
    }
    morePill.setVisible (anyHidden || more);
    morePill.setText (more ? "less" : "more");
    const int W = rain ? 462 : 600;
    int y = 0;
    auto pillsFor = [&] (int k) {
        const auto& d = defs[(size_t) k];
        const int p = pSlotP (slot, k);
        ChoiceRow row; row.label = d.def.name.toLowerCase() == d.def.name ? d.def.name : d.def.name.toLowerCase();
        const bool isBool = d.def.type == chimera::PType::Bool;
        juce::StringArray ch = isBool ? juce::StringArray { "off", "on" } : d.def.choices;
        int x = 68;
        int total = 0;
        for (auto& c : ch) total += (int) juce::GlyphArrangement::getStringWidth (sans (10.5f, 500), c) + 18 + 3;
        if (! isBool && (ch.size() > 8 || x + total > W))
        {
            // a menu instead of a row of pills
            const int cur = (int) std::lround (d.fromNorm (pr.value (p)));
            auto* pl = pills.add (new Pill (host, ch[juce::jlimit (0, ch.size() - 1, cur)] + juce::String (juce::CharPointer_UTF8 (" \xe2\x96\xbe")), {}));
            pl->setHelp (d.help);
            pl->onClick = [this, k, p, ch, pl] {
                auto& prr = host.proc();
                const auto& dd = chimera::fxTypeParams (prr.slotType (slot))[(size_t) k];
                juce::PopupMenu m;
                const int now = (int) std::lround (dd.fromNorm (prr.value (p)));
                for (int i = 0; i < ch.size(); ++i) m.addItem (1 + i, ch[i], true, i == now);
                m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pl), [this, p, k] (int r) {
                    if (r <= 0) return;
                    auto& prr2 = host.proc();
                    const auto& d2 = chimera::fxTypeParams (prr2.slotType (slot))[(size_t) k];
                    prr2.setNorm (p, d2.toNorm ((float) (r - 1)));
                    layoutSig.clear();
                });
            };
            pl->setBounds (x, y, pl->idealWidth(), 20);
            holder.addAndMakeVisible (pl);
        }
        else
        {
            for (int i = 0; i < ch.size(); ++i)
            {
                auto* pl = pills.add (new Pill (host, ch[i], {}, type == FXRain ? Pill::Cyan : Pill::Gold));
                pl->setHelp (d.help);
                pl->onClick = [this, p, k, i] { auto& prr = host.proc(); prr.setNorm (p, chimera::fxTypeParams (prr.slotType (slot))[(size_t) k].toNorm ((float) i)); };
                pl->setComponentID (juce::String (p) + ":" + juce::String (i));
                const int w = pl->idealWidth();
                pl->setBounds (x, y, w, 20);
                holder.addAndMakeVisible (pl);
                x += w + 3;
            }
        }
        row.area = { 0, y, 64, 20 };
        rows.push_back (row);
        y += 26;
    };
    // rain's octaves: one switch each (two down, one down, the note, one up, two up)
    auto octaves = [&] (int k) {
        const int p = pSlotP (slot, k);
        ChoiceRow row; row.label = "octaves";
        int x = 68;
        static const char* nm[] = { "-2", "-1", "note", "+1", "+2" };
        for (int b = 0; b < 5; ++b)
        {
            auto* pl = pills.add (new Pill (host, nm[b], {}, Pill::Cyan));
            pl->setHelp (juce::String (b == 2 ? "the note you hold" : (juce::String (b < 2 ? "" : "") + nm[b] + (std::abs (b - 2) == 1 ? " octave" : " octaves")))
                         + ": drops fall here (click to switch it). any of them, the note twice as often as one away");
            pl->onClick = [this, p, k, b] {
                auto& prr = host.proc();
                const auto& dd = chimera::fxTypeParams (prr.slotType (slot))[(size_t) k];
                const int mask = chimera::rainOctMask ((int) std::lround (dd.fromNorm (prr.value (p)))) ^ (1 << b);
                if (mask == 0) { host.showHelp ("the drops need somewhere to fall: one octave at least"); return; }
                prr.setNorm (p, dd.toNorm ((float) chimera::rainOctIndex (mask)));
            };
            pl->setComponentID (juce::String (p) + ":oct" + juce::String (b));
            const int w = pl->idealWidth();
            pl->setBounds (x, y, w, 20);
            holder.addAndMakeVisible (pl);
            x += w + 3;
        }
        row.area = { 0, y, 64, 20 };
        rows.push_back (row);
        y += 26;
    };
    // choices first, then switches, then knobs
    for (int k : show)
    {
        if (defs[(size_t) k].def.type != chimera::PType::Choice || defs[(size_t) k].def.id == "ir") continue;
        if (type == FXRain && defs[(size_t) k].def.id == "octs") octaves (k);
        else pillsFor (k);
    }
    for (int k : show) if (defs[(size_t) k].def.type == chimera::PType::Bool) pillsFor (k);
    for (int k : show)
    {
        if (defs[(size_t) k].def.id != "ir") continue;
        // the IR: a menu of every recording, and your own
        const int p = pSlotP (slot, k);
        chimera::IRInfo info;
        const int id = (int) std::lround (defs[(size_t) k].fromNorm (pr.value (p)));
        const juce::String nm = chimera::IRLibrary::get().find (id, info) ? info.category + ": " + info.name : juce::String ("pick a space");
        auto* pl = pills.add (new Pill (host, nm + juce::String (juce::CharPointer_UTF8 (" \xe2\x96\xbe")), {}));
        pl->setHelp ("the space: recordings of caves, tunnels, a pool and odd places, or your own");
        pl->onClick = [this, p, k, pl] {
            auto all = chimera::IRLibrary::get().all();
            juce::PopupMenu m;
            std::map<juce::String, juce::PopupMenu> cats;
            for (const auto& i : all) cats[i.category].addItem (i.id, i.name);
            for (auto& [c, sub] : cats) m.addSubMenu (c, sub);
            m.addSeparator();
            m.addItem (-2, "load your own (wav, aiff, flac)");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (pl), [this, p, k] (int r) {
                auto& prr = host.proc();
                const auto& d = chimera::fxTypeParams (prr.slotType (slot))[(size_t) k];
                if (r > 0) { prr.setNorm (p, d.toNorm ((float) r)); layoutSig.clear(); return; }
                if (r != -2) return;
                auto fc = std::make_shared<juce::FileChooser> ("an impulse response", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
                fc->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, p, k, fc] (const juce::FileChooser& c) {
                    const auto f = c.getResult();
                    if (! f.existsAsFile()) return;
                    juce::String err;
                    const int nid = chimera::IRLibrary::get().importFile (f, err);
                    if (nid <= 0) { host.showHelp ("could not load it: " + err); return; }
                    auto& prr2 = host.proc();
                    prr2.setNorm (p, chimera::fxTypeParams (prr2.slotType (slot))[(size_t) k].toNorm ((float) nid));
                    layoutSig.clear();
                });
            });
        };
        pl->setBounds (68, y, std::min (W - 70, pl->idealWidth()), 20);
        holder.addAndMakeVisible (pl);
        rows.push_back ({ "space", { 0, y, 64, 20 } });
        y += 26;
    }
    // knobs
    const float ksz = rain ? 32.f : 36.f;
    const int cell = rain ? 64 : 66;
    int x = 0;
    y += 6;
    for (int k : show)
    {
        if (defs[(size_t) k].def.type != chimera::PType::Float || defs[(size_t) k].def.id == "ir") continue;
        auto* kn = knobs.add (new Knob (host, pSlotP (slot, k), ksz, defs[(size_t) k].def.name.toLowerCase() == defs[(size_t) k].def.name ? defs[(size_t) k].def.name : defs[(size_t) k].def.name));
        kn->setHelp (defs[(size_t) k].help);
        kn->setCell (cell);
        if (x + cell > W) { x = 0; y += kn->cellHeight() + 10; }
        kn->setBounds (x, y, cell, kn->cellHeight());
        holder.addAndMakeVisible (kn);
        x += cell;
    }
    if (! knobs.isEmpty()) y += knobs.getLast()->cellHeight() + 10;
    helpText = chimera::fxTypeHelp (type);
    holder.setSize (W, y + 4);
    resized();
    repaint();
}

void FxPanel::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    panel (g, getLocalBounds().toFloat());
    if (slot < 0 || type <= 0)
    {
        g.setFont (sans (12.f, 500)); g.setColour (Pl.lab);
        g.drawText ("click an effect above to open it, or + to add one", getLocalBounds(), juce::Justification::centred, false);
        return;
    }
    g.setColour (typeColour (type)); g.fillEllipse (16.f, 20.f, 10.f, 10.f);
    g.setFont (sans (15.f, 700)); g.setColour (Pl.text);
    const auto name = chimera::fxDisplayName (type);
    g.drawSingleLineText (name, 34, 31);
    const float nw = juce::GlyphArrangement::getStringWidth (sans (15.f, 700), name);
    g.setFont (sans (11.f, 500)); g.setColour (Pl.lab);
    const auto origin = type == FXRain ? juce::String ("drops of your notes, after deszcz") : chimera::fxGearOrigin (type);
    g.drawText (origin, juce::Rectangle<float> (44.f + nw, 18.f, std::max (0.f, 366.f - 44.f - nw), 16.f), juce::Justification::centredLeft, true);
    const int c = chainOfSlot (slot);
    const juce::String where = juce::String (c == 0 ? "main chain" : (c == 1 ? "send A" : "send B")) + ", slot " + juce::String (slot - chainFirstSlot (c) + 1)
                               + (c != 0 ? " (all wet)" : "");
    const float right = (float) getWidth() - 136.f - (morePill.isVisible() || type == FXRain ? 58.f : 0.f);
    g.drawText (where, juce::Rectangle<float> (right - 260.f, 18.f, 256.f, 16.f), juce::Justification::centredRight, false);
    // the labels of the choice rows
    g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
    const auto vb = view.getBounds();
    for (const auto& r : rows)
    {
        const auto a = r.area.translated (vb.getX(), vb.getY() - view.getViewPositionY());
        if (a.getBottom() < vb.getY() || a.getY() > vb.getBottom()) continue;
        g.drawText (r.label, a, juce::Justification::centredLeft, true);
    }
}

void FxPanel::resized()
{
    presets.setBounds (380, 13, 300, 26);
    sky.setBounds (16, 48, 656, getHeight() - 62);
    vis.setBounds (16, 48, 500, getHeight() - 62);
    onPill.setBounds (getWidth() - 132, 15, 44, 22);
    removePill.setBounds (getWidth() - 82, 15, 66, 22);
    if (type == FXRain) view.setBounds (690, 48, 470, getHeight() - 56);
    else view.setBounds (536, 48, 616, getHeight() - 56);
    morePill.setBounds (getWidth() - 190, 15, 52, 22);
}

void FxPanel::tick (int s)
{
    if (s != slot) { slot = s; layoutSig.clear(); }
    auto& pr = host.proc();
    if (slot >= 0 && pr.slotType (slot) == 0) slot = -1;
    presets.setSlot (slot);
    presets.setVisible (slot >= 0);
    presets.tick();
    const auto sig = signature();
    if (sig != layoutSig) { layoutSig = sig; build(); }
    if (slot < 0) { vis.stopListening(); return; }
    const bool on = pr.value (pSlot (slot, 1)) > 0.5f;
    onPill.setOn (on); onPill.setText (on ? "on" : "off");
    for (auto* k : knobs) k->tick();
    for (auto* p : pills)
    {
        const auto id = p->getComponentID();
        if (id.isEmpty()) continue;
        const int prm = id.upToFirstOccurrenceOf (":", false, false).getIntValue(), i = id.fromFirstOccurrenceOf (":", false, false).getIntValue();
        const int k = fieldOfParam (prm) - 2;
        const auto& defs = chimera::fxTypeParams (pr.slotType (slot));
        if (k < 0 || k >= (int) defs.size()) continue;
        const int now = (int) std::lround (defs[(size_t) k].fromNorm (pr.value (prm)));
        if (id.contains (":oct")) p->setOn (((chimera::rainOctMask (now) >> id.fromFirstOccurrenceOf (":oct", false, false).getIntValue()) & 1) != 0);
        else p->setOn (now == i);
    }
    if (type == FXRain) { sky.tick (slot); vis.stopListening(); } else vis.tick (slot);
}
// ---------------------------------------------------------------- an effect's presets
std::vector<chimera::FXPreset> FxPresetBar::listFor (int type)
{
    auto r = chimera::factoryFXPresets (type);
    for (auto& u : chimera::userFXPresets (type)) r.push_back (std::move (u));
    return r;
}

void FxPresetBar::addItems (juce::PopupMenu& m, const std::vector<chimera::FXPreset>& list, const MajonezProcessor::FXPresetTag& tag, int base)
{
    juce::String bank;
    bool yours = false;
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto& p = list[(size_t) i];
        if (p.factory && p.bank != bank) { bank = p.bank; m.addSectionHeader (bank); }
        if (! p.factory && ! yours) { yours = true; m.addSectionHeader ("yours"); }
        m.addItem (base + i, p.name, true, p.name == tag.name && p.factory == tag.factory);
    }
    if (! yours) { m.addSectionHeader ("yours"); m.addItem (-1, "(none yet: save one)", false); }
}

bool FxPresetBar::currentPreset (chimera::FXPreset& out)
{
    auto& pr = host.proc();
    if (slot < 0) return false;
    const int type = pr.slotType (slot);
    const auto& tag = pr.fxTags[(size_t) slot];
    if (type == 0 || tag.name.isEmpty()) return false;
    const auto key = juce::String (type) + (tag.factory ? "|f|" : "|u|") + tag.name;
    if (key != cacheKey)
    {
        cacheKey = key;
        cached = {};
        if (tag.factory) found = chimera::findFactoryFXPreset (type, tag.name, cached);
        else
        {
            found = false;
            for (auto& p : chimera::userFXPresets (type)) if (p.name == tag.name) { cached = p; found = true; break; }
        }
    }
    if (found) out = cached;
    return found;
}

void FxPresetBar::tick()
{
    auto& pr = host.proc();
    if (slot < 0 || pr.slotType (slot) == 0) return;
    const auto tag = pr.fxTags[(size_t) slot];
    chimera::FXPreset p;
    const bool has = currentPreset (p);
    const bool mod = has && ! chimera::fxPresetMatches (p, pr.slotRealValues (slot), chainOfSlot (slot) != 0);
    if (tag.name != name || tag.factory != factory || mod != modified)
    {
        name = tag.name; factory = tag.factory; modified = mod;
        repaint();
    }
}

void FxPresetBar::resized()
{
    auto b = getLocalBounds();
    saveR = b.removeFromRight (50);
    b.removeFromRight (6);
    prevR = b.removeFromLeft (26);
    nextR = b.removeFromRight (26);
    nameR = b;
}

int FxPresetBar::partAt (juce::Point<int> p) const
{
    if (prevR.contains (p)) return 0;
    if (nextR.contains (p)) return 2;
    if (saveR.contains (p)) return 3;
    if (nameR.contains (p)) return 1;
    return -1;
}

void FxPresetBar::paint (juce::Graphics& g)
{
    const auto pill = prevR.getUnion (nextR).toFloat();
    g.setColour (withA (C::sub, hover >= 0 && hover <= 2 ? 0.1f : 0.06f)); g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
    g.setFont (sans (13.f, 400));
    g.setColour (hover == 0 ? C::cream : C::quiet); g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xb9")), prevR, juce::Justification::centred, false);
    g.setColour (hover == 2 ? C::cream : C::quiet); g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xba")), nextR, juce::Justification::centred, false);
    auto nr = nameR.reduced (4, 0);
    const auto shown = name.isEmpty() ? juce::String ("presets") : name + (modified ? " *" : "");
    if (factory && name.isNotEmpty())
    {
        g.setColour (withA (C::gold, 0.8f));
        g.fillEllipse ((float) nr.getX() + 2.f, (float) nr.getCentreY() - 2.5f, 5.f, 5.f);
    }
    g.setFont (sans (12.f, 500));
    g.setColour (name.isEmpty() ? C::quiet : (hover == 1 ? C::cream : C::body));
    g.drawFittedText (shown, nr.withTrimmedLeft (10).withTrimmedRight (12), juce::Justification::centred, 1, 0.85f);
    {
        juce::Path tri;
        const float cx = (float) nr.getRight() - 5.f, cy = (float) nr.getCentreY();
        tri.addTriangle (cx - 3.5f, cy - 2.f, cx + 3.5f, cy - 2.f, cx, cy + 2.5f);
        g.setColour (hover == 1 ? C::cream : C::quiet); g.fillPath (tri);
    }
    const auto sr = saveR.toFloat();
    g.setColour (withA (C::sub, hover == 3 ? 0.14f : 0.06f)); g.fillRoundedRectangle (sr, sr.getHeight() * 0.5f);
    g.setFont (sans (11.f, 500)); g.setColour (hover == 3 ? C::cream : C::sub);
    g.drawText ("save", saveR, juce::Justification::centred, false);
}

void FxPresetBar::mouseMove (const juce::MouseEvent& e)
{
    const int h = partAt (e.getPosition());
    if (h != hover)
    {
        hover = h; repaint();
        chimera::FXPreset p;
        const bool has = currentPreset (p);
        juce::String tip;
        if (h == 0 || h == 2) tip = "the previous / next preset for this effect";
        else if (h == 3) tip = "save these settings as a preset of yours (in Documents/majonez/Effect Presets)";
        else if (name.isEmpty()) tip = "presets for this effect: pick one, or save what you have";
        else if (has && p.factory) tip = name + ": " + p.note;
        else if (has) tip = name + " (yours)";
        else tip = name + ": not found any more (renamed or deleted)";
        if (modified && h == 1) tip += ". * changed since it was loaded";
        host.showHelp (tip);
    }
}

void FxPresetBar::mouseDown (const juce::MouseEvent& e)
{
    if (slot < 0 || host.proc().slotType (slot) == 0) return;
    switch (partAt (e.getPosition()))
    {
        case 0: step (-1); break;
        case 2: step (1); break;
        case 1: menu(); break;
        case 3: save(); break;
        default: break;
    }
}

void FxPresetBar::load (const chimera::FXPreset& p)
{
    slot = host.proc().applyFXPreset (slot, p);
    cacheKey.clear();
    tick();
    if (onLoaded) onLoaded();
}

void FxPresetBar::step (int dir)
{
    auto& pr = host.proc();
    const int type = pr.slotType (slot);
    const auto list = listFor (type);
    if (list.empty()) return;
    const auto tag = pr.fxTags[(size_t) slot];
    int at = -1;
    for (int i = 0; i < (int) list.size(); ++i)
        if (list[(size_t) i].name == tag.name && list[(size_t) i].factory == tag.factory) { at = i; break; }
    const int n = (int) list.size();
    const int next = at < 0 ? (dir > 0 ? 0 : n - 1) : ((at + dir) % n + n) % n;
    load (list[(size_t) next]);
}

void FxPresetBar::menu()
{
    auto& pr = host.proc();
    const int type = pr.slotType (slot);
    const auto list = listFor (type);
    const auto tag = pr.fxTags[(size_t) slot];
    juce::PopupMenu m;
    addItems (m, list, tag, 1000);
    m.addSeparator();
    chimera::FXPreset cur;
    const bool mine = currentPreset (cur) && ! cur.factory;
    m.addItem (1, mine ? "save over \"" + tag.name + "\"" : juce::String ("save"), mine);
    m.addItem (2, juce::String (juce::CharPointer_UTF8 ("save as\xe2\x80\xa6")));
    m.addItem (3, "rename \"" + (mine ? tag.name : juce::String ("...")) + "\"", mine);
    m.addItem (4, "delete \"" + (mine ? tag.name : juce::String ("...")) + "\"", mine);
    m.addSeparator();
    m.addItem (5, "back to the defaults");
    m.addItem (6, "show the folder with yours");
    juce::Component::SafePointer<FxPresetBar> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()), [safe, list, type] (int r) {
        if (safe == nullptr || r == 0) return;
        if (r >= 1000 && r - 1000 < (int) list.size()) { safe->load (list[(size_t) (r - 1000)]); return; }
        switch (r)
        {
            case 1: safe->save(); break;
            case 2: { chimera::FXPreset c; safe->saveAs (safe->currentPreset (c) ? c.name : chimera::fxDisplayName (type)); break; }
            case 3: safe->rename(); break;
            case 4: safe->remove(); break;
            case 5: { chimera::FXPreset d; d.type = type; safe->load (d); break; }
            case 6: chimera::fxPresetFolder (type).revealToUser(); break;
            default: break;
        }
    });
}

void FxPresetBar::writeAndTag (chimera::FXPreset p, const juce::File& f, const juce::File& replacing)
{
    if (! chimera::writeFXPreset (p, f)) { host.showHelp ("could not write " + f.getFullPathName()); return; }
    if (replacing.existsAsFile() && replacing != f) replacing.deleteFile();
    host.proc().fxTags[(size_t) slot] = { p.name, false };
    cacheKey.clear();
    tick();
    host.showHelp ("saved: " + p.name);
}

void FxPresetBar::save()
{
    chimera::FXPreset cur;
    if (currentPreset (cur) && ! cur.factory && cur.file.existsAsFile())
    {
        auto p = host.proc().captureFXPreset (slot);
        p.name = cur.name;
        writeAndTag (p, cur.file, {});
        return;
    }
    saveAs (currentPreset (cur) ? cur.name : chimera::fxDisplayName (host.proc().slotType (slot)));
}

void FxPresetBar::saveAs (const juce::String& suggestion, const juce::File& replacing)
{
    const int type = host.proc().slotType (slot);
    if (type == 0) return;
    const bool renaming = replacing != juce::File();
    auto* w = new juce::AlertWindow (renaming ? "rename preset" : "save preset", renaming ? juce::String() : "your " + chimera::fxDisplayName (type) + " preset, called:",
                                     juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", renaming ? suggestion : chimera::uniqueFXPresetName (type, suggestion));
    w->addButton (renaming ? "rename" : "save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<FxPresetBar> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, type, replacing, renaming] (int res) {
        if (res != 1 || safe == nullptr || safe->host.proc().slotType (safe->slot) != type) return;
        const auto nm = w->getTextEditorContents ("name").trim();
        if (nm.isEmpty()) return;
        chimera::FXPreset p;
        if (renaming) { if (! chimera::readFXPreset (replacing, p)) return; }
        else p = safe->host.proc().captureFXPreset (safe->slot);
        p.name = nm;
        safe->writeAndTag (p, chimera::userFXPresetFile (type, nm), replacing);
    }), true);
}

void FxPresetBar::rename()
{
    chimera::FXPreset cur;
    if (! currentPreset (cur) || cur.factory) return;
    saveAs (cur.name, cur.file);
}

void FxPresetBar::remove()
{
    chimera::FXPreset cur;
    if (! currentPreset (cur) || cur.factory) return;
    juce::Component::SafePointer<FxPresetBar> safe (this);
    const auto f = cur.file;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("delete preset").withMessage ("delete \"" + cur.name + "\"? (the effect keeps its settings)")
                                      .withButton ("delete", 1).withButton ("cancel", 0),
                                  [safe, f] (int r) {
                                      if (r != 1) return;
                                      f.deleteFile();
                                      if (safe == nullptr) return;
                                      safe->host.proc().fxTags[(size_t) safe->slot] = {};
                                      safe->cacheKey.clear();
                                      safe->tick();
                                  });
}
} // namespace mz::ui
