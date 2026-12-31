#include "ModViews.h"
#include "../fx/FXTypes.h"

namespace mz::ui
{
namespace
{
juce::String srcHelp (int s)
{
    switch (s)
    {
        case Src::Field:   return "field: the swarm itself. each node gets its own amount, more the closer it is to the Observer. on an effect: how much it hears overall";
        case Src::Rush:    return "rush: how fast each node comes at the Observer (up to +1) or flies away from it (down to -1): what the doppler follows, for any knob. on an effect: the swarm as a whole";
        case Src::Flight:  return "flight: how fast each node flies, whichever way: 0 when it is still. on an effect: the swarm on average";
        case Src::NodeX:   return "node x: where each node is, left (-1) to right (+1) across the Boundary. on an effect: where the swarm's centre is";
        case Src::NodeY:   return "node y: where each node is, top (-1) to bottom (+1). on an effect: where the swarm's centre is";
        case Src::NodeRnd: return "node random: a fixed random number for every node. spreads any knob across the swarm (not on effects: there it would never move)";
        case Src::Hit:     return "hit: flashes as a node is hit (the walls or the lanes), rising and falling by the node attack and release. on an effect: how much hitting is going on";
        case Src::Drift:   return "drift: smooth random, every node its own. each wanders to a new value at the rate you set. on an effect: node 1's drift";
        case Src::NodeSeq: return "node seq: the sequencer's steps, every node on its own step (node shift apart), so a pattern runs across the swarm. on an effect: node 1's step";
        case Src::Seq:     return "sequencer: up to 16 steps you draw, locked to the song or running free; one for everything or one per note";
        case Src::Follow:  return "follower: how loud the swarm is right now. link it back in for sounds that answer themselves";
        case Src::CcA:     return "cc A: any MIDI controller you pick (or learn), the same for every note";
        case Src::CcB:     return "cc B: a second MIDI controller of your choice";
        case Src::Env2:    return "env 2: a second envelope, one per note. on an effect: the most open of the notes sounding";
        case Src::Env3:    return "env 3: a third envelope, one per note. on an effect: the most open of the notes sounding";
        case Src::Lfo1: case Src::Lfo2: case Src::Lfo3:
            return "a repeating wave: one for everything (locked to the song while it plays), or starting over with every note";
        case Src::Vel:     return "velocity: how hard you play each note. on an effect (and the playing sources all): the newest note's";
        case Src::Lift:    return "lift: how fast you let go of the key (release velocity)";
        case Src::Key:     return "key: which note you play, from -1 four octaves below middle C to +1 four octaves above";
        case Src::Press:   return "pressure: pressing into the key after the note starts (MPE pressure, or aftertouch)";
        case Src::Slide:   return "slide: moving your finger along the key (MPE slide, CC 74)";
        case Src::Bend:    return "bend: the note's own pitch bend (MPE), or the pitch wheel";
        case Src::NoteRnd: return "note random: a new random number with every note";
        case Src::Pulse:   return "pulse: rytmikon's beat for each note (the chord's ratios as rhythm). it runs while rytmikon is on, or while something listens to it; on an effect, the newest note's";
        case Src::Wheel:   return "mod wheel: your controller's wheel, or the strip left of the keys";
        case Src::Aftertouch: return "aftertouch: pressing into the keys (channel pressure), the same for every note";
        case Src::Expr:    return "expression: CC 11, an expression pedal";
        default:           return "a knob of your own: link it to anything, then automate it from your DAW or learn a MIDI controller";
    }
}
const int kTabFirst[] = { Src::Field, Src::Env2, Src::Vel, Src::Wheel, Src::Count };
const char* kTabNames[] = { "swarm", "shapes", "playing", "controllers" };
int tabOf (int s) { for (int t = 0; t < 4; ++t) if (s >= kTabFirst[t] && s < kTabFirst[t + 1]) return t; return 0; }
}

// ---------------------------------------------------------------- chip
Chip::Chip (UiHost& h, int s) : src (s), host (h) {}

void Chip::tick()
{
    static int frame = 0;
    if ((src < Src::Lfo1 || src > Src::Lfo3) || (++frame % 3) == 0)
    {
        hist[(size_t) histPos] = host.sourceValue (src);
        histPos = (histPos + 1) % (int) hist.size();
    }
    if (src == Src::Vel || src == Src::Lift)
    {
        const auto& v = host.view();
        if (v.newest >= 0)
        {
            const float x = src == Src::Vel ? v.voices[(size_t) v.newest].vel : host.sourceValue (Src::Lift);
            if (x != lastVel) { lastVel = x; std::rotate (vels.begin(), vels.begin() + 1, vels.end()); vels.back() = x; }
        }
    }
    repaint();
}

void Chip::drawMini (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& Pl = pal();
    const juce::Colour col = srcColour (src);
    const float w = r.getWidth(), h = r.getHeight(), t = (float) host.now();
    const auto& v = host.view();
    g.saveState();
    g.addTransform (juce::AffineTransform::translation (r.getX(), r.getY()));
    const bool hasVoice = v.newest >= 0;
    const auto* vv = hasVoice ? &v.voices[(size_t) v.newest] : nullptr;
    switch (src)
    {
        case Src::Field: case Src::NodeX: case Src::NodeY: case Src::NodeRnd: case Src::Hit:
        {
            for (int i = 0; i < 10; ++i)
            {
                const float a = (float) i / 10.f * kTwoPi + t * (0.6f + (float) (i % 3) * 0.3f);
                const float rr = 4.f + (float) (i % 4) * 2.4f;
                float x = w * 0.5f + std::cos (a) * rr * 1.3f, y = h * 0.5f + std::sin (a) * rr * 0.85f, lit = 0.f;
                if (src == Src::NodeRnd) { x = 3.f + std::fmod ((float) i * 7.3f, w - 6.f); y = 3.f + std::fmod ((float) i * 5.1f + 2.f, h - 6.f); lit = std::fmod ((float) i * 0.37f, 1.f); }
                if (vv != nullptr && i < vv->nodes)
                {
                    if (src == Src::Field) lit = vv->w[(size_t) i];
                    else if (src == Src::Hit) lit = vv->hit[(size_t) i];
                    else if (src == Src::NodeX) lit = clamp01 (vv->x[(size_t) i] * 0.5f + 0.5f);
                    else if (src == Src::NodeY) lit = clamp01 (vv->y[(size_t) i] * 0.5f + 0.5f);
                }
                if (src == Src::NodeX) x = 3.f + lit * (w - 6.f);
                if (src == Src::NodeY) y = 3.f + lit * (h - 6.f);
                const float s = 1.4f + lit * 1.2f;
                g.setColour (withA (col, 0.45f + 0.55f * lit));
                g.fillEllipse (x - s, y - s, s * 2.f, s * 2.f);
            }
            break;
        }
        case Src::Rush: case Src::Flight: case Src::Drift: case Src::NodeSeq:
        {
            const int n = 10;
            for (int i = 0; i < n; ++i)
            {
                float val = 0.f;
                if (src == Src::Rush || src == Src::Flight)
                {
                    // (a tail behind each: up, as it comes closer or flies faster)
                    val = vv != nullptr && i < vv->nodes ? (src == Src::Rush ? vv->rush[(size_t) i] : 2.f * vv->flight[(size_t) i] - 1.f)
                                                         : (src == Src::Rush ? 0.8f : 0.6f) * std::sin (t * (0.9f + 0.17f * (float) i) + (float) i * 1.9f);
                    const float x = 2.f + (float) i * (w - 4.f) / (float) n, y0 = src == Src::Rush ? h * 0.5f : h - 3.f, y = h * 0.5f - val * (h * 0.5f - 3.f);
                    g.setColour (withA (col, 0.35f)); g.fillRect (x - 0.5f, std::min (y0, y), 1.f, std::abs (y - y0));
                }
                else if (vv != nullptr && i < vv->nodes) val = src == Src::Drift ? vv->drift[(size_t) i] : vv->nseq[(size_t) i];
                else val = src == Src::Drift ? std::sin (t * (0.7f + 0.13f * (float) i) + (float) i * 2.1f) : host.proc().seqSteps[(size_t) ((i + (int) (t * 4.f)) % kSeqSteps)];
                const float x = 2.f + (float) i * (w - 4.f) / (float) n, y = h * 0.5f - val * (h * 0.5f - 3.f);
                g.setColour (withA (col, 0.85f));
                g.fillEllipse (x - 1.6f, y - 1.6f, 3.2f, 3.2f);
            }
            break;
        }
        case Src::Seq:
        {
            auto& pr = host.proc();
            const int len = juce::jlimit (1, kSeqSteps, (int) pr.value (P::SeqSteps));
            const int cur = (int) std::floor (v.seqPos) % len;
            const float bw = (w - 2.f) / (float) len;
            for (int i = 0; i < len; ++i)
            {
                const float s = pr.seqSteps[(size_t) i], y1 = h * 0.5f - s * (h * 0.5f - 2.f);
                g.setColour (withA (col, i == cur ? 1.f : 0.4f));
                g.fillRect (1.f + (float) i * bw, std::min (h * 0.5f, y1), std::max (1.f, bw - 1.f), std::max (1.f, std::abs (y1 - h * 0.5f)));
            }
            break;
        }
        case Src::Follow:
        {
            juce::Path p;
            const int n = (int) hist.size();
            for (int i = 0; i < n; ++i)
            {
                const float val = clamp01 (hist[(size_t) ((histPos + i) % n)]);
                const float x = (float) i / (float) (n - 1) * (w - 2.f), y = h - 2.f - val * (h - 4.f);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (withA (col, 0.85f)); g.strokePath (p, juce::PathStrokeType (1.3f));
            break;
        }
        case Src::Lfo1: case Src::Lfo2: case Src::Lfo3:
        {
            juce::Path p;
            const int n = (int) hist.size();
            for (int i = 0; i < n; ++i)
            {
                const float val = hist[(size_t) ((histPos + i) % n)];
                const float x = (float) i / (float) (n - 1) * (w - 4.f), y = h * 0.5f - val * (h * 0.5f - 3.f);
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            g.setColour (withA (col, 0.85f)); g.strokePath (p, juce::PathStrokeType (1.4f));
            const float val = host.sourceValue (src);
            g.setColour (col); g.fillEllipse (w - 4.f - 2.4f, h * 0.5f - val * (h * 0.5f - 3.f) - 2.4f, 4.8f, 4.8f);
            break;
        }
        case Src::Env2: case Src::Env3:
        {
            juce::Path p;
            p.startNewSubPath (1.f, h - 2.f); p.lineTo (w * 0.25f, 3.f); p.lineTo (w * 0.5f, h - 2.f - 0.2f * (h - 5.f));
            p.lineTo (w * 0.75f, h - 2.f - 0.2f * (h - 5.f)); p.lineTo (w - 1.f, h - 2.f);
            g.setColour (withA (col, 0.55f)); g.strokePath (p, juce::PathStrokeType (1.2f));
            const float val = host.sourceValue (src);
            g.setColour (col); g.fillRect (0.f, h - 2.f - val * (h - 4.f), w, 1.5f);
            break;
        }
        case Src::Vel: case Src::Lift:
        {
            const float bw = w / 8.f;
            for (int i = 0; i < 8; ++i)
            {
                const float x = vels[(size_t) i];
                g.setColour (withA (col, i == 7 ? 1.f : 0.45f));
                g.fillRect ((float) i * bw + 1.f, h - x * (h - 2.f), bw - 2.f, x * (h - 2.f));
            }
            break;
        }
        default:
        {
            const float val = host.sourceValue (src);
            g.setColour (mute (0.18f)); g.fillRect (w * 0.5f - 4.f, 2.f, 8.f, h - 4.f);
            g.setColour (col);
            if (srcBipolar (src))
            {
                const float y0 = h * 0.5f, y1 = h * 0.5f - val * (h * 0.5f - 2.f);
                g.fillRect (w * 0.5f - 4.f, std::min (y0, y1), 8.f, std::abs (y1 - y0) + 1.f);
            }
            else g.fillRect (w * 0.5f - 4.f, 2.f + (1.f - clamp01 (val)) * (h - 4.f), 8.f, clamp01 (val) * (h - 4.f));
            break;
        }
    }
    g.restoreState();
    juce::ignoreUnused (Pl);
}

void Chip::paint (juce::Graphics& g)
{
    if (slim)
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool sel = host.selectedSource() == src, lit = hover || sel || host.hoverSource() == src;
        const juce::Colour col = srcColour (src);
        g.setColour (lit ? mixC (C::win, col, 0.14f) : withA (C::sub, 0.05f)); g.fillRoundedRectangle (r, 9.f);
        g.setColour (lit ? col : mixC (C::win, col, 0.35f)); g.drawRoundedRectangle (r, 9.f, 1.f);
        const bool tight = getWidth() < 116;                  // (nine in a row: the picture gives way to the name)
        if (tight)
        {
            const juce::Graphics::ScopedSaveState keep (g);
            g.addTransform (juce::AffineTransform::scale (0.8f, 0.8f, 6.f, r.getHeight() * 0.5f));
            drawMini (g, { 6.f, (r.getHeight() - 18.f) * 0.5f, 34.f, 18.f });
        }
        else drawMini (g, { 8.f, (r.getHeight() - 18.f) * 0.5f, 34.f, 18.f });
        const float tx = tight ? 39.f : 48.f;
        int n = 0;
        for (const auto& l : host.proc().links) if (l.src == src) ++n;
        g.setFont (sans (11.5f, 400)); g.setColour (lit ? col : C::cream);
        g.drawFittedText (srcLabel (src), juce::Rectangle<float> (tx, n > 0 ? 3.f : 0.f, r.getWidth() - tx - 2.f, n > 0 ? 15.f : r.getHeight()).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        if (n > 0)
        {
            g.setFont (mono (9.5f, 400)); g.setColour (C::quiet);
            g.drawText (juce::String (n) + (n == 1 ? " link" : " links"), juce::Rectangle<float> (tx, 17.f, r.getWidth() - tx - 2.f, 12.f), juce::Justification::centredLeft, false);
        }
        return;
    }
    const auto& Pl = pal();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const bool sel = host.selectedSource() == src;
    const juce::Colour col = srcColour (src);
    g.setColour (sel ? withA (col, 0.16f) : withA (Pl.line, hover ? 0.1f : Pl.aPb));
    g.fillRoundedRectangle (r, 12.f);
    g.setColour (sel ? withA (col, 0.8f) : (hover ? withA (col, 0.5f) : mute (Pl.aLine)));
    g.drawRoundedRectangle (r, 12.f, 1.f);
    drawMini (g, { 6.f, (r.getHeight() - 24.f) * 0.5f, 30.f, 24.f });
    int n = 0;
    for (const auto& l : host.proc().links) if (l.src == src) ++n;
    g.setFont (sans (10.f, 500));
    g.setColour (sel ? col : Pl.text);
    const auto tr = juce::Rectangle<float> (42.f, n > 0 ? 10.f : 0.f, r.getWidth() - 44.f, n > 0 ? 14.f : r.getHeight());
    g.drawText (srcLabel (src), tr, juce::Justification::centredLeft, false);
    if (n > 0)
    {
        g.setFont (mono (9.f, 500)); g.setColour (withA (col, 0.8f));
        g.drawText (juce::String (n) + (n == 1 ? " link" : " links"), juce::Rectangle<float> (42.f, 26.f, r.getWidth() - 44.f, 12.f), juce::Justification::centredLeft, false);
    }
}

void Chip::mouseEnter (const juce::MouseEvent&)
{
    hover = true; repaint();
    host.setHoverSource (src);
    host.showHelpIn (srcHelp (src) + ". everything it moves lights up in its colour. drag it onto a value to link it, click to edit its links", srcColour (src));
}
void Chip::mouseDown (const juce::MouseEvent&) { dragged = false; }
void Chip::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged || e.getDistanceFromDragStart() < 5) return;
    dragged = true;
    if (auto* dc = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        juce::Image im (juce::Image::ARGB, 14, 14, true);
        { juce::Graphics g (im); g.setColour (srcColour (src)); g.fillEllipse (1.f, 1.f, 12.f, 12.f); }
        dc->startDragging ("src:" + juce::String (src), this, juce::ScaledImage (im), false, nullptr, &e.source);
    }
}
void Chip::mouseUp (const juce::MouseEvent& e)
{
    if (dragged || ! getLocalBounds().contains (e.getPosition())) return;
    host.selectSource (host.selectedSource() == src ? -1 : src);
}

// ---------------------------------------------------------------- strip
ModStrip::ModStrip (UiHost& h) : host (h)
{
    for (int t = 0; t < 4; ++t)
    {
        auto* p = tabs.add (new Pill (h, kTabNames[t], [this, t] { showTab (t); }));
        p->setHelp (juce::String ("sources: ") + kTabNames[t]);
        p->setFontSize (10.f);
        addAndMakeVisible (p);
    }
    showTab (0);
}

void ModStrip::showTab (int t)
{
    tab = t;
    chips.clear();
    for (int s = kTabFirst[t]; s < kTabFirst[t + 1]; ++s) { auto* c = chips.add (new Chip (host, s)); c->slim = slim; addAndMakeVisible (c); }
    for (int i = 0; i < 4; ++i) tabs[i]->setOn (i == t);
    if (group != nullptr) group->tick();
    resized();
}

void ModStrip::setSlim (bool b)
{
    slim = b;
    for (auto* t : tabs) t->setVisible (! b);
    if (b && group == nullptr)
    {
        group.reset (new MenuPill (host, [this] { return juce::String (kTabNames[tab]); },
            [this] (juce::PopupMenu& m) { m.addSectionHeader ("sources"); for (int t = 0; t < 4; ++t) m.addItem (t + 1, kTabNames[t], true, t == tab); },
            [this] (int r) { showTab (r - 1); }));
        group->setHelp ("which sources: the swarm's own, shapes (envelopes, lfos, the sequencer), how you play, your controllers");
        group->setFontSize (10.5f);
        addAndMakeVisible (*group);
    }
    if (group != nullptr) group->setVisible (b);
    showTab (tab);
}

void ModStrip::paint (juce::Graphics& g)
{
    if (slim)
    {
        g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
        g.drawText ("sources", juce::Rectangle<float> (0.f, 0.f, 60.f, (float) getHeight()), juce::Justification::centredLeft, false);
        return;
    }
    panel (g, getLocalBounds().toFloat());
    heading (g, "modulate", 14.f, 12.f);
    const int x0 = chips.isEmpty() ? 160 : chips.getLast()->getRight() + 12;
    g.setFont (sans (10.f, 500)); g.setColour (pal().lab);
    g.drawFittedText ("drag a source onto any knob to link it. click one to set its ranges and curves",
                      juce::Rectangle<int> (x0, 12, getWidth() - x0 - 16, 46), juce::Justification::centredLeft, 3);
}

void ModStrip::resized()
{
    if (slim)
    {
        const int gw = 96;
        if (group != nullptr) group->setBounds (60, (getHeight() - 20) / 2, gw, 20);
        const int x0 = 60 + gw + 10, avail = getWidth() - x0;
        const int n = std::max (1, chips.size());
        const int step = std::min (150, avail / n), cw = step - 6;
        int x = x0;
        for (auto* c : chips) { c->setBounds (x, (getHeight() - 34) / 2, cw, 34); x += step; }
        return;
    }
    // tabs: two rows of two under the heading
    const int tw[] = { 50, 54, 56, 78 };
    tabs[0]->setBounds (14, 30, tw[0], 18); tabs[1]->setBounds (14 + tw[0] + 3, 30, tw[1], 18);
    tabs[2]->setBounds (14, 50, tw[2], 18); tabs[3]->setBounds (14 + tw[2] + 3, 50, tw[3], 18);
    int x = 160;
    const int step = chips.size() > 7 ? 96 : 100, cw = step - 6;
    for (auto* c : chips) { c->setBounds (x, 9, cw, 52); x += step; }
}

void ModStrip::tick()
{
    const int sel = host.selectedSource();
    if (sel != lastSel)
    {
        lastSel = sel;
        if (sel >= 0 && tabOf (sel) != tab) showTab (tabOf (sel));
    }
    for (auto* c : chips) c->tick();
}

// ---------------------------------------------------------------- range bar
void RangeBar::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size()) return;
    const auto& l = pr.links[(size_t) index];
    const juce::Colour col = srcColour (l.src);
    const float h = (float) getHeight(), cy = h * 0.5f;
    g.setColour (mute (0.25f)); g.fillRoundedRectangle (6.f, cy - 1.f, (float) getWidth() - 12.f, 2.f, 1.f);
    // where the knob is (the middle), and the ends of the knob's travel from there
    const float base = pr.norm (l.target);
    g.setColour (mute (0.18f));
    g.fillRect (xOf (-base) - 0.5f, cy - 5.f, 1.f, 10.f);
    g.fillRect (xOf (1.f - base) - 0.5f, cy - 5.f, 1.f, 10.f);
    g.setColour (Pl.gold); g.fillRect (xOf (0.f) - 1.f, cy - 6.f, 2.f, 12.f);
    const float x0 = xOf (l.lo), x1 = xOf (l.hi);
    g.setColour (withA (col, l.bypass ? 0.2f : 0.55f));
    g.fillRoundedRectangle (std::min (x0, x1), cy - 2.5f, std::abs (x1 - x0), 5.f, 2.5f);
    g.setColour (withA (col, l.bypass ? 0.3f : 1.f));
    g.drawEllipse (x0 - 4.f, cy - 4.f, 8.f, 8.f, 1.5f);
    g.fillEllipse (x1 - 4.5f, cy - 4.5f, 9.f, 9.f);
    if (! l.bypass && (srcKind (l.src) != SrcKind::Node || targetScope (l.target) == Scope::Global))
    {
        const float x = xOf (l.apply (host.linkValue (l)));
        g.setColour (Pl.cream); g.fillRect (x - 1.f, cy - 7.f, 2.f, 14.f);
    }
}

void RangeBar::mouseEnter (const juce::MouseEvent&)
{
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size()) return;
    const auto& l = pr.links[(size_t) index];
    auto pc = [] (float v) { return (v >= 0.f ? "+" : "") + juce::String (juce::roundToInt (v * 100.f)) + "%"; };
    host.showHelp ("range: from " + pc (l.lo) + " (hollow end: the source at its lowest) to " + pc (l.hi)
                   + " (filled end: at its highest) of the knob's travel. drag an end, or the middle to move both. double-click: reset");
}

void RangeBar::mouseDown (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size()) return;
    const auto& l = pr.links[(size_t) index];
    const float x = e.position.x, dl = std::abs (x - xOf (l.lo)), dh = std::abs (x - xOf (l.hi));
    startLo = l.lo; startHi = l.hi; grabX = x;
    if (std::min (dl, dh) < 7.f) grab = dl < dh ? 1 : 2;
    else if (x > std::min (xOf (l.lo), xOf (l.hi)) && x < std::max (xOf (l.lo), xOf (l.hi))) grab = 3;
    else { grab = dl < dh ? 1 : 2; mouseDrag (e); }
}

void RangeBar::mouseDrag (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size() || grab == 0) return;
    auto& l = pr.links[(size_t) index];
    const float d = (e.position.x - grabX) / ((float) getWidth() - 12.f) * 2.f * (e.mods.isShiftDown() ? 0.2f : 1.f);
    if (grab == 1) l.lo = clampf (startLo + d, -1.f, 1.f);
    else if (grab == 2) l.hi = clampf (startHi + d, -1.f, 1.f);
    else { const float dd = clampf (d, -1.f - std::min (startLo, startHi), 1.f - std::max (startLo, startHi)); l.lo = startLo + dd; l.hi = startHi + dd; }
    pr.linksChanged();
    repaint();
    mouseEnter (e);
}

void RangeBar::mouseDoubleClick (const juce::MouseEvent&)
{
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size()) return;
    auto& l = pr.links[(size_t) index];
    if (srcBipolar (l.src)) { l.lo = -0.2f; l.hi = 0.2f; } else { l.lo = 0.f; l.hi = 0.3f; }
    pr.linksChanged();
    repaint();
}

// ---------------------------------------------------------------- curve
void CurveEditor::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    surface (g, getLocalBounds().toFloat());
    const auto r = plot();
    g.setColour (mute (0.1f));
    for (int i = 1; i < 4; ++i)
    {
        g.fillRect (r.getX() + r.getWidth() * (float) i / 4.f, r.getY(), 1.f, r.getHeight());
        g.fillRect (r.getX(), r.getY() + r.getHeight() * (float) i / 4.f, r.getWidth(), 1.f);
    }
    if (index < 0 || index >= (int) pr.links.size())
    {
        g.setFont (sans (10.f, 500)); g.setColour (withA (Pl.txt, 0.7f));
        g.drawFittedText ("pick a link to see its response curve", getLocalBounds().reduced (14), juce::Justification::centred, 3);
        return;
    }
    const auto& l = pr.links[(size_t) index];
    g.setColour (mute (0.2f)); g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.f);
    juce::Path p;
    for (int i = 0; i < kCurvePts; ++i)
    {
        const float x = r.getX() + r.getWidth() * (float) i / (float) (kCurvePts - 1);
        const float y = r.getBottom() - r.getHeight() * l.curve[(size_t) i];
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (withA (srcColour (l.src), 0.15f)); g.strokePath (p, juce::PathStrokeType (5.f));
    g.setColour (srcColour (l.src)); g.strokePath (p, juce::PathStrokeType (1.8f));
    if (srcKind (l.src) != SrcKind::Node || targetScope (l.target) == Scope::Global)
    {
        float u = host.linkValue (l);
        if (srcBipolar (l.src)) u = (u + 1.f) * 0.5f;
        const float x = r.getX() + r.getWidth() * clamp01 (u), y = r.getBottom() - r.getHeight() * l.shape (u);
        g.setColour (srcColour (l.src)); g.fillEllipse (x - 3.5f, y - 3.5f, 7.f, 7.f);
    }
    g.setFont (sans (9.f, 500)); g.setColour (withA (Pl.txt, 0.6f));
    g.drawText (srcLabel (l.src), r.withTrimmedTop (r.getHeight() - 11.f), juce::Justification::centredRight, false);
}

void CurveEditor::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("response curve: across is the source, up is how far the link moves the knob (between its two ends). draw your own, or pick a shape");
}

void CurveEditor::paintAt (juce::Point<float> p)
{
    auto& pr = host.proc();
    if (index < 0 || index >= (int) pr.links.size()) return;
    auto& l = pr.links[(size_t) index];
    const auto r = plot();
    auto toIdx = [&] (float x) { return juce::jlimit (0, kCurvePts - 1, juce::roundToInt ((x - r.getX()) / r.getWidth() * (float) (kCurvePts - 1))); };
    auto toY = [&] (float y) { return clamp01 ((r.getBottom() - y) / r.getHeight()); };
    const int i0 = toIdx (last.x), i1 = toIdx (p.x);
    const float y0 = toY (last.y), y1 = toY (p.y);
    const int lo = std::min (i0, i1), hi = std::max (i0, i1);
    for (int i = lo; i <= hi; ++i)
    {
        const float t = hi == lo ? 1.f : (float) (i - i0) / (float) (i1 - i0);
        l.curve[(size_t) i] = lerpf (y0, y1, clamp01 (t));
    }
    l.kind = CurveKind::Custom;
    last = p;
    pr.linksChanged();
    repaint();
}

void CurveEditor::mouseDown (const juce::MouseEvent& e) { drawing = true; last = e.position; paintAt (e.position); }
void CurveEditor::mouseDrag (const juce::MouseEvent& e) { if (drawing) paintAt (e.position); }
void CurveEditor::mouseUp (const juce::MouseEvent&) { drawing = false; }

// ---------------------------------------------------------------- a link row
LinkRow::LinkRow (UiHost& h, int i, juce::String target, std::function<void (int)> pickCurve)
    : index (i), host (h), name (std::move (target)), bar (h, i),
      curve (h, "linear"), bypass (h, "on"), remove (h, juce::String (juce::CharPointer_UTF8 ("\xc3\x97")))
{
    addAndMakeVisible (bar);
    curve.onClick = [pickCurve, i] { pickCurve (i); };
    curve.setHelp ("its response curve: click to shape it on the right");
    bypass.setHelp ("switch this link off for a moment (it stays)");
    bypass.onClick = [this] { auto& pr = host.proc(); if (index < (int) pr.links.size()) { pr.links[(size_t) index].bypass = ! pr.links[(size_t) index].bypass; pr.linksChanged(); } };
    remove.setHelp ("remove this link");
    remove.onClick = [this] { juce::MessageManager::callAsync ([&pr = host.proc(), i = index] { pr.removeLink (i); }); };
    addAndMakeVisible (curve); addAndMakeVisible (bypass); addAndMakeVisible (remove);
}

void LinkRow::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    if (selected) { g.setColour (withA (Pl.gold, 0.07f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.f); }
    g.setFont (sans (10.5f, 500)); g.setColour (Pl.text);
    g.drawFittedText (name, juce::Rectangle<int> (8, 0, nameW - 10, getHeight()), juce::Justification::centredLeft, 2, 0.9f);
}

void LinkRow::resized()
{
    // as wide as it gets: the name, the range, its curve, bypass, remove (narrow: the curve is picked beside it)
    const int h = getHeight(), W = getWidth();
    nameW = juce::jlimit (80, 142, W * 36 / 100);
    const bool roomy = W >= 300;
    remove.setBounds (W - 22, (h - 20) / 2, 20, 20);
    bypass.setBounds (W - 56, (h - 20) / 2, 30, 20);
    curve.setVisible (roomy);
    if (roomy) curve.setBounds (W - 116, (h - 20) / 2, 56, 20);
    bar.setBounds (nameW, 0, (roomy ? W - 120 : W - 60) - nameW, h);
}

void LinkRow::tick()
{
    auto& pr = host.proc();
    if (index >= (int) pr.links.size()) return;
    const auto& l = pr.links[(size_t) index];
    curve.setText (curveName (l.kind));
    bypass.setOn (! l.bypass);
    bypass.setText (l.bypass ? "off" : "on");
    bar.repaint();
}

void LinkRow::mouseEnter (const juce::MouseEvent&) { host.showHelp ("this link: drag the ends of the bar to set the range"); }

// ---------------------------------------------------------------- the editor
ModEditor::ModEditor (UiHost& h) : host (h), curve (h)
{
    close = std::make_unique<Pill> (h, "close", [this] { if (onClose) onClose(); });
    close->setHelp ("close the source editor (esc)");
    addAndMakeVisible (*close);
    addAndMakeVisible (rowsView);
    rowsView.setViewedComponent (&rowsHolder, false);
    rowsView.setScrollBarsShown (true, false);
    rowsView.setScrollBarThickness (6);
    rowsView.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, mute (0.35f));
    addAndMakeVisible (curve);
    const CurveKind kinds[] = { CurveKind::Linear, CurveKind::Exp, CurveKind::Log, CurveKind::S, CurveKind::Steps };
    for (auto k : kinds)
    {
        auto* p = curvePills.add (new Pill (h, curveName (k), [this, k] {
            auto& pr = host.proc();
            const int i = curve.link();
            if (i >= 0 && i < (int) pr.links.size()) { pr.links[(size_t) i].setCurve (k); pr.linksChanged(); curve.repaint(); }
        }));
        p->setFontSize (9.5f);
        p->setHelp (juce::String ("response curve: ") + curveName (k));
        addAndMakeVisible (p);
    }
}

juce::String ModEditor::targetName (int p) const
{
    if (p < P::NumSynth)
    {
        const auto& d = synthParam (p);
        return d.group == d.name ? d.name : d.group + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + d.name;
    }
    const int s = slotOfParam (p), k = fieldOfParam (p) - 2;
    const int type = host.proc().slotType (s);
    const auto& defs = chimera::fxTypeParams (type);
    return chimera::fxShortName (type) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + (k >= 0 && k < (int) defs.size() ? defs[(size_t) k].def.name.toLowerCase() : juce::String ("?"));
}

void ModEditor::setSource (int s)
{
    if (s == src) return;
    src = s;
    linkSel = -1;
    rebuildSource();
    rebuildRows();
    repaint();
}

void ModEditor::rebuildSource()
{
    sourceKnobs.clear(); sourcePills.clear(); sourceControls.clear();
    grid.reset();
    learnPill = nullptr; learnWhich = 0;
    sourceHelp = srcHelp (src);
    // (a strip: the source's own controls as bars in its colour)
    auto knob = [this] (int p, float size, const juce::String& label = {}) { auto* k = sourceKnobs.add (new Knob (host, p, size, label)); k->setBar (srcColour (src)); addAndMakeVisible (k); return k; };
    if (src >= Src::Lfo1 && src <= Src::Lfo3)
    {
        const int l = src - Src::Lfo1;
        knob (lfoParam (l, 0), 32.f, "rate")->setHelp ("rate: how fast it moves. in time (the top bar), how long one cycle takes on the song's grid; right-click to keep it free");
        auto* sh = sourcePills.add (new ChoicePills (host, lfoParam (l, 1), { "sine", "tri", "saw", "sq", "rnd", "smooth" }));
        addAndMakeVisible (sh);
        auto* rt = sourcePills.add (new ChoicePills (host, lfoParam (l, 4), { "one for all", "per note" },
                                                     { "one wave for everything (locked to the song while it plays)", "retrigger: every note starts its own wave" }));
        addAndMakeVisible (rt);
    }
    else if (src == Src::Env2 || src == Src::Env3)
    {
        const int b = src == Src::Env2 ? P::E2A : P::E3A;
        for (int i = 0; i < 4; ++i) knob (b + i, 28.f)->setCell (48);
    }
    else if (src >= Src::Mac1) knob (P::M1 + (src - Src::Mac1), 46.f);
    else if (src == Src::Field) { knob (P::Reach, 32.f); knob (P::Focus, 32.f); }
    else if (src == Src::Hit)
    {
        knob (P::NodeAtt, 32.f, "attack"); knob (P::NodeRel, 32.f, "release");
        auto* tp = sourcePills.add (new ChoicePills (host, P::Trig, { "always", "walls", "lanes" }, { "the nodes sound all the time",
                                                                       "hits as nodes bounce off the Boundary", "hits on the rhythm lanes' steps" }));
        addAndMakeVisible (tp);
    }
    else if (src == Src::Seq || src == Src::NodeSeq)
    {
        knob (P::SeqRate, 28.f)->setCell (48);
        knob (P::SeqSteps, 28.f)->setCell (48);
        knob (P::SeqGlide, 28.f)->setCell (48);
        if (src == Src::NodeSeq) knob (P::SeqShift, 28.f)->setCell (48);
        auto* rt = sourcePills.add (new ChoicePills (host, P::SeqRetrig, { "one for all", "per note" },
                                                     { "one sequence for everything (on the song's grid while it plays)", "retrigger: every note starts its own from the first step" }));
        addAndMakeVisible (rt);
        grid.reset (new SeqGrid (host));
        addAndMakeVisible (*grid);
    }
    else if (src == Src::Drift) { knob (P::DriftRate, 32.f); knob (P::DriftSmooth, 32.f); }
    else if (src == Src::Follow) { knob (P::FolAtt, 28.f)->setCell (48); knob (P::FolRel, 28.f)->setCell (48); knob (P::FolGain, 28.f)->setCell (48); }
    else if (src == Src::CcA || src == Src::CcB)
    {
        const int which = src == Src::CcA ? 1 : 2;
        knob (src == Src::CcA ? P::CcA : P::CcB, 32.f, "controller");
        auto* learn = new Pill (host, "learn", [this, which] {
            auto& pr = host.proc();
            pr.ccSourceLearn.store (pr.ccSourceLearn.load() == which ? 0 : which);
        });
        learn->setHelp ("learn: move a knob or fader on your MIDI controller and this source follows it");
        sourceControls.add (learn);
        addAndMakeVisible (learn);
        learnPill = learn;
        learnWhich = which;
    }
    resized();
}

void ModEditor::rebuildRows()
{
    rows.clear();
    auto& pr = host.proc();
    int y = 0;
    for (int i = 0; i < (int) pr.links.size(); ++i)
    {
        if (pr.links[(size_t) i].src != src) continue;
        auto* r = rows.add (new LinkRow (host, i, targetName (pr.links[(size_t) i].target), [this] (int li) { linkSel = li; curve.setLink (li); for (auto* rr : rows) { rr->selected = rr->index == li; rr->repaint(); } }));
        r->setBounds (0, y, rowW, 30);
        rowsHolder.addAndMakeVisible (r);
        y += 32;
        if (linkSel < 0) linkSel = i;
    }
    rowsHolder.setSize (rowW, std::max (y, 10));
    if (linkSel >= (int) pr.links.size() || (linkSel >= 0 && pr.links[(size_t) linkSel].src != src)) linkSel = rows.isEmpty() ? -1 : rows[0]->index;
    curve.setLink (linkSel);
    for (auto* r : rows) r->selected = r->index == linkSel;
    builtLinks = (int) pr.links.size();
    builtVersion = pr.linksVersion.load();
}

void ModEditor::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const juce::Colour col = src >= 0 ? srcColour (src) : C::sub;
    g.setColour (C::card); g.fillRoundedRectangle (r, 12.f);
    g.setColour (withA (col, 0.45f)); g.drawRoundedRectangle (r.reduced (0.5f), 12.f, 1.f);
    if (src < 0) return;
    // the header: which source, what kind, what it is
    g.setColour (col); g.fillEllipse (12.f, 8.f, 9.f, 9.f);
    g.setFont (sans (13.f, 600)); g.setColour (C::cream);
    const float tw = juce::GlyphArrangement::getStringWidth (sans (13.f, 600), srcLabel (src));
    g.drawText (srcLabel (src), juce::Rectangle<float> (27.f, 3.f, tw + 2.f, 18.f), juce::Justification::centredLeft, false);
    g.setFont (sans (10.5f, 400)); g.setColour (C::quiet);
    const juce::String kind = srcKind (src) == SrcKind::Node ? "one value per node" : (srcKind (src) == SrcKind::Global ? "one value for everything" : (srcKind (src) == SrcKind::Lfo ? "a wave" : "one value per note"));
    const float kw = juce::GlyphArrangement::getStringWidth (sans (10.5f, 400), kind);
    g.drawText (kind, juce::Rectangle<float> (35.f + tw, 3.f, kw + 2.f, 18.f), juce::Justification::centredLeft, false);
    g.setColour (C::sub);
    g.drawText (sourceHelp, juce::Rectangle<float> (47.f + tw + kw, 3.f, r.getWidth() - 120.f - tw - kw, 18.f), juce::Justification::centredLeft, true);
    // the columns' quiet dividers and names
    g.setColour (C::line);
    g.fillRect ((float) linksX - 9.f, 28.f, 1.f, r.getHeight() - 36.f);
    g.fillRect ((float) curveX - 9.f, 28.f, 1.f, r.getHeight() - 36.f);
    if (rows.isEmpty())
    {
        g.setFont (sans (11.f, 400)); g.setColour (C::sub);
        g.drawFittedText (juce::String ("no links yet. drag the ") + srcLabel (src) + " chip onto any value, or drag a value while this is open",
                          juce::Rectangle<int> (linksX, 34, curveX - linksX - 20, 60), juce::Justification::topLeft, 3);
    }
}

void ModEditor::resized()
{
    // a strip: the source's own controls | its step grid (the sequencers) | its links | the response curve
    const int W = getWidth(), top = 28, bottom = getHeight() - 6;
    close->setBounds (W - 60, 4, 48, 18);
    const int x0 = 12, srcW = 392, perRow = grid != nullptr ? 4 : 3, colW = (srcW - 4 * (perRow - 1)) / perRow;
    int x = x0, y = top;
    int col = 0;
    for (auto* k : sourceKnobs)
    {
        if (col == perRow) { col = 0; y += 34; }
        k->setBounds (x0 + col * (colW + 4), y, colW, 32);
        juce::ignoreUnused (x);
        ++col;
    }
    if (! sourceKnobs.isEmpty()) y += 34;
    // the pills: side by side where they fit, otherwise each on its own line
    x = x0;
    int lineH = 0;
    for (auto* p : sourcePills)
    {
        const int w = std::min (srcW, p->idealWidth());
        if (x > x0 && x + w > x0 + srcW) { x = x0; y += lineH + 4; lineH = 0; }
        const int h = p->idealHeight (w);
        p->setBounds (x, y, w, h);
        x += w + 8;
        lineH = std::max (lineH, h);
    }
    if (! sourcePills.isEmpty()) y += lineH + 4;
    if (learnPill != nullptr) learnPill->setBounds (x0 + colW + 8, top + 6, 56, 20);
    int next = x0 + srcW + 18;
    if (sourceKnobs.isEmpty() && sourcePills.isEmpty() && learnPill == nullptr) next = x0 + 160;
    if (grid != nullptr) { grid->setBounds (next, top, 200, bottom - top); next += 214; }
    linksX = next;
    curveX = W - 280;
    rowW = std::max (200, curveX - linksX - 18);
    rowsView.setBounds (linksX, top, rowW + 8, bottom - top);
    for (auto* rr : rows) rr->setSize (rowW, 30);
    rowsHolder.setSize (rowW, rowsHolder.getHeight());
    curve.setBounds (curveX, top, 130, bottom - top);
    int px = curveX + 140, py = top;
    for (auto* p : curvePills)
    {
        const int w = p->idealWidth() - 2;
        if (px + w > W - 12) { px = curveX + 140; py += 22; }
        p->setBounds (px, py, w, 19);
        px += w + 3;
    }
    juce::ignoreUnused (y);
}

void ModEditor::tick()
{
    auto& pr = host.proc();
    if ((int) pr.links.size() != builtLinks || pr.linksVersion.load() != builtVersion)
    {
        // rebuild only when links were added or removed (editing a range keeps the rows)
        int mine = 0;
        for (const auto& l : pr.links) if (l.src == src) ++mine;
        if (mine != rows.size() || (int) pr.links.size() != builtLinks) rebuildRows();
        builtVersion = pr.linksVersion.load();
        builtLinks = (int) pr.links.size();
    }
    for (auto* k : sourceKnobs) k->tick();
    for (auto* p : sourcePills) p->tick();
    if (grid != nullptr) grid->tick();
    if (learnPill != nullptr)
    {
        const bool waiting = host.proc().ccSourceLearn.load() == learnWhich;
        learnPill->setOn (waiting);
        learnPill->setText (waiting ? "move one" : "learn");
    }
    for (auto* r : rows) r->tick();
    curve.repaint();
}
} // namespace mz::ui
