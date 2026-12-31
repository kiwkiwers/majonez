#include "NodeViews.h"

namespace mz::ui
{
namespace
{
juce::StringArray choicesOf (int p)
{
    const auto& d = synthParam (p);
    if (d.kind == PKind::Bool) return { "off", "on" };
    if (d.kind == PKind::Choice) return d.choices;
    juce::StringArray a;
    for (int i = (int) d.min; i <= (int) d.max; ++i) a.add (d.format ((float) i));
    return a;
}
}

// ---------------------------------------------------------------- menu pill
MenuPill::MenuPill (UiHost& h, std::function<juce::String()> text, std::function<void (juce::PopupMenu&)> b, std::function<void (int)> p)
    : host (h), textFn (std::move (text)), build (std::move (b)), picked (std::move (p))
{
    shown = textFn ? textFn() : juce::String();
}

MenuPill* MenuPill::forParam (UiHost& h, int param)
{
    auto* m = new MenuPill (h,
        [&h, param] { const auto ch = choicesOf (param); const int i = (int) h.proc().value (param); return ch[juce::jlimit (0, ch.size() - 1, i)]; },
        [&h, param] (juce::PopupMenu& menu) {
            const auto ch = choicesOf (param);
            const int now = (int) h.proc().value (param);
            menu.addSectionHeader (synthParam (param).name);
            for (int i = 0; i < ch.size(); ++i) menu.addItem (i + 1, ch[i], true, i == now);
        },
        [&h, param] (int r) { h.proc().setValue (param, (float) (r - 1)); });
    m->setHelp (synthParam (param).help);
    return m;
}

int MenuPill::idealWidth() const
{
    return (int) std::ceil (juce::GlyphArrangement::getStringWidth (sans (fontPx, 500), shown)) + 30;
}

void MenuPill::tick()
{
    const auto t = textFn ? textFn() : juce::String();
    if (t != shown) { shown = t; repaint(); }
}

void MenuPill::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float rad = r.getHeight() * 0.5f;
    g.setColour (withA (Pl.line, Pl.aPb)); g.fillRoundedRectangle (r, rad);
    g.setColour (hover ? withA (Pl.gold, 0.6f) : mute (Pl.aLine));
    g.drawRoundedRectangle (r, rad, 1.f);
    g.setFont (sans (fontPx, 500)); g.setColour (hover ? Pl.text : Pl.pt);
    g.drawText (shown, r.withTrimmedLeft (9.f).withTrimmedRight (18.f), juce::Justification::centredLeft, true);
    juce::Path tri;
    const float cx = r.getRight() - 11.f, cy = r.getCentreY();
    tri.addTriangle (cx - 3.5f, cy - 1.8f, cx + 3.5f, cy - 1.8f, cx, cy + 2.6f);
    g.setColour (hover ? Pl.gold : Pl.lab); g.fillPath (tri);
}

void MenuPill::mouseEnter (const juce::MouseEvent&) { hover = true; repaint(); if (help.isNotEmpty()) host.showHelp (help); }

void MenuPill::mouseDown (const juce::MouseEvent&)
{
    if (! build) return;
    juce::PopupMenu m;
    build (m);
    juce::Component::SafePointer<MenuPill> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r) {
        if (safe == nullptr || r == 0) return;
        if (safe->picked) safe->picked (r);
        safe->tick();
    });
}

// ---------------------------------------------------------------- a menu laid out like a knob
MenuCell::MenuCell (UiHost& h, int p, float knobSize, juce::String l) : param (p), sz (knobSize), label (l.isEmpty() ? synthParam (p).name : l)
{
    pill.reset (MenuPill::forParam (h, p));
    addAndMakeVisible (*pill);
}

void MenuCell::resized() { pill->setBounds (0, juce::roundToInt (sz * 0.5f) - 10, getWidth(), 20); }

void MenuCell::paint (juce::Graphics& g)
{
    g.setFont (sans (10.f, 500)); g.setColour (pal().lab);
    g.drawText (label, juce::Rectangle<float> (-10.f, sz + 3.f, (float) getWidth() + 20.f, 12.f), juce::Justification::centred, false);
}

// ---------------------------------------------------------------- sequencer steps
void SeqGrid::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    surface (g, getLocalBounds().toFloat(), 0.3f, 6.f);
    const auto r = plot();
    const int len = juce::jlimit (1, kSeqSteps, (int) pr.value (P::SeqSteps));
    const float bw = r.getWidth() / (float) kSeqSteps, cy = r.getCentreY(), hh = r.getHeight() * 0.5f;
    g.setColour (mute (0.18f)); g.fillRect (r.getX(), cy - 0.5f, r.getWidth(), 1.f);
    const float pos = host.view().seqPos;
    const int cur = (int) std::floor (pos) % len;
    const juce::Colour col = srcColour (Src::Seq);
    for (int i = 0; i < kSeqSteps; ++i)
    {
        const float v = pr.seqSteps[(size_t) i];
        const float x = r.getX() + (float) i * bw;
        const float y1 = cy - v * hh;
        const bool on = i < len;
        g.setColour (withA (col, on ? (i == cur ? 1.f : 0.6f) : 0.14f));
        g.fillRect (x + 1.f, std::min (cy, y1), bw - 2.f, std::max (1.5f, std::abs (y1 - cy)));
        if (i % 4 == 0) { g.setColour (mute (0.1f)); g.fillRect (x, r.getY(), 1.f, r.getHeight()); }
    }
    // where it is now
    g.setColour (withA (Pl.cream, 0.5f));
    g.fillRect (r.getX() + (float) cur * bw, r.getBottom() + 1.f, bw, 2.f);
}

void SeqGrid::mouseEnter (const juce::MouseEvent&)
{
    host.showHelp ("the sequencer's steps: draw each step up or down. the bright ones play (steps); double-click to clear one");
}

void SeqGrid::setAt (juce::Point<float> p, bool line)
{
    auto& pr = host.proc();
    const auto r = plot();
    const float bw = r.getWidth() / (float) kSeqSteps;
    auto put = [&] (juce::Point<float> q) {
        const int i = juce::jlimit (0, kSeqSteps - 1, (int) ((q.x - r.getX()) / bw));
        float v = juce::jlimit (-1.f, 1.f, (r.getCentreY() - q.y) / (r.getHeight() * 0.5f));
        if (std::abs (v) < 0.04f) v = 0.f;
        pr.seqSteps[(size_t) i] = v;
    };
    if (line)
    {
        const int n = std::max (1, (int) (std::abs (p.x - last.x) / 3.f));
        for (int k = 1; k <= n; ++k) put (last + (p - last) * ((float) k / (float) n));
    }
    else put (p);
    last = p;
    pr.linksChanged();
    repaint();
}

void SeqGrid::mouseDown (const juce::MouseEvent& e) { last = e.position; setAt (e.position, false); }
void SeqGrid::mouseDrag (const juce::MouseEvent& e) { setAt (e.position, true); }
void SeqGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto r = plot();
    const int i = juce::jlimit (0, kSeqSteps - 1, (int) ((e.position.x - r.getX()) / (r.getWidth() / (float) kSeqSteps)));
    host.proc().seqSteps[(size_t) i] = 0.f;
    host.proc().linksChanged();
    repaint();
}

// ---------------------------------------------------------------- the node lane
namespace
{
const char* kChordNames[] = { "major", "minor", "sus", "fifths", "octaves", "maj 7", "min 7", "add 9" };
const std::vector<int>& chordOf (int k)
{
    static const std::vector<std::vector<int>> c = { { 0, 4, 7, 12 }, { 0, 3, 7, 12 }, { 0, 5, 7, 12 }, { 0, 7, 12, 19, 24 }, { 0, 12, -12, 24 },
                                                     { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 4, 7, 14 } };
    return c[(size_t) juce::jlimit (0, 7, k)];
}
inline float semis (float v) { return std::round (v * 48.f) / 48.f; }
juce::String targetLabel (int t)
{
    const auto& d = synthParam (kNodeTarget[t]);
    return kNodeTarget[t] == P::SmpMix || kNodeTarget[t] == P::SmpSpot ? "sample " + d.name : kNodeTarget[t] == P::FmSoft ? juce::String ("fm soft") : kNodeTarget[t] == P::Lean ? juce::String ("second table") : d.name;
}
}

LaneEditor::LaneEditor (UiHost& h, bool w) : host (h), wide (w)
{
    targetMenu.reset (new MenuPill (h, [this] { return targetLabel (tgt); },
        [this] (juce::PopupMenu& m) {
            auto& pr = host.proc();
            m.addSectionHeader ("which control the lane draws");
            // in the order of the panels: motion, timbre, pitch, mix, filter
            const int order[] = { NT::Tune, NT::Detune, NT::Doppler, NT::Spring, NT::Refr, NT::Spread, NT::SpreadDn, NT::Fine, NT::Level, NT::Pan, NT::Len, NT::Start, NT::Pos, NT::Lean, NT::Fm, NT::Ratio, NT::FmSoft,
                                  NT::Net, NT::Fold, NT::SmpMix, NT::SmpSpot, NT::Cut, NT::Res, NT::Noise, NT::Speed, NT::Chaos };
            for (int t : order)
            {
                const bool drawn = ! pr.lanes[(size_t) t].isFlat();
                m.addItem (t + 1, targetLabel (t) + (drawn ? juce::String (juce::CharPointer_UTF8 ("  \xe2\x97\x8f")) : juce::String()), true, t == tgt);
            }
        },
        [this] (int r) { setTarget (r - 1); }));
    targetMenu->setHelp ("which per-node control the lane shows and draws. a dot marks the lanes you have drawn");
    addAndMakeVisible (*targetMenu);
    offsetP.reset (new Pill (h, "values", [this] { layer = 0; changed(); }));
    offsetP->setHelp ("values: draw what each node adds to the knob. on tune, each node's interval (a chord from one key)");
    depthP.reset (new Pill (h, "depth", [this] { layer = 1; changed(); }, Pill::Cyan));
    depthP->setHelp ("depth: how much of the knob's modulation (its links) reaches each node. down to nothing keeps a node out of it");
    addAndMakeVisible (*offsetP); addAndMakeVisible (*depthP);
    chordMenu.reset (new MenuPill (h, [] { return juce::String ("chord"); },
        [] (juce::PopupMenu& m) { m.addSectionHeader ("spread a chord across the nodes"); for (int i = 0; i < 8; ++i) m.addItem (i + 1, kChordNames[i]); },
        [this] (int r) { chord (r - 1); }));
    chordMenu->setHelp ("chord: the nodes take the chord's notes in turn, so one key plays it (snap = scale keeps them on the scale)");
    addAndMakeVisible (*chordMenu);
    auto tool = [&] (const char* name, const char* hlp, std::function<void()> f) {
        auto* p = tools.add (new Pill (h, name, std::move (f)));
        p->setHelp (hlp);
        addAndMakeVisible (p);
    };
    tool ("ramp", "ramp: rising from the first node to the last (on tune: an octave either side)", [this] {
        apply ([this] (int i, int n, float& v) { const float t = n > 1 ? (float) i / (float) (n - 1) : 0.f; v = layer == 1 ? t : (isTune() ? semis ((t - 0.5f) * 0.5f) : (t - 0.5f) * 0.5f); });
    });
    tool ("scatter", "scatter: every node somewhere of its own", [this] {
        juce::Random r ((juce::int64) juce::Time::getMillisecondCounter());
        apply ([this, &r] (int, int, float& v) { v = layer == 1 ? r.nextFloat() : (isTune() ? semis ((r.nextFloat() - 0.5f) * 0.5f) : (r.nextFloat() - 0.5f) * 0.6f); });
    });
    tool ("alternate", "alternate: every other node up (on tune: an octave up)", [this] {
        apply ([this] (int i, int, float& v) { v = layer == 1 ? (i % 2 == 0 ? 1.f : 0.f) : (isTune() ? (i % 2 == 1 ? 12.f / 48.f : 0.f) : (i % 2 == 0 ? 0.15f : -0.15f)); });
    });
    tool ("invert", "invert: upside down", [this] { apply ([this] (int, int, float& v) { v = layer == 1 ? 1.f - v : -v; }); });
    tool ("smooth", "smooth: softens the steps between neighbours", [this] {
        auto& ln = host.proc().lanes[(size_t) tgt];
        auto& a = layer == 1 ? ln.depth : ln.offset;
        const auto c = a;
        const int n = nodes();
        for (int i = 0; i < n; ++i) a[(size_t) i] = 0.25f * c[(size_t) std::max (0, i - 1)] + 0.5f * c[(size_t) i] + 0.25f * c[(size_t) std::min (n - 1, i + 1)];
        changed();
    });
    tool ("reset", "reset: back to flat (every node the knob's own value, all of the modulation)", [this] {
        apply ([this] (int, int, float& v) { v = layer == 1 ? 1.f : 0.f; });
    });
    sizeP.reset (new Pill (h, "bigger", [this] { if (onSize) onSize(); }));
    sizeP->setHelp ("a bigger lane, in the keyboard's row, for setting each node exactly (smaller: back)");
    addAndMakeVisible (*sizeP);
}

void LaneEditor::setTarget (int t)
{
    tgt = juce::jlimit (0, kNodeTargets - 1, t);
    chordMenu->setVisible (isTune() && layer == 0);
    targetMenu->tick();
    if (getWidth() > 0) resized();                  // (the menu as wide as its new name)
    repaint();
}

int LaneEditor::nodes() const { return juce::jlimit (1, kMaxNodes, (int) host.proc().value (P::Nodes)); }

void LaneEditor::resized()
{
    if (slim)
    {
        // one line: the target, values / depth, the chord and the tools on the right; the bars under it
        const int hh = 18;
        int x = 34;
        targetMenu->setFontSize (10.5f);
        targetMenu->setBounds (x, 0, std::max (70, targetMenu->idealWidth()), hh); x += std::max (70, targetMenu->idealWidth()) + 8;
        offsetP->setFontSize (10.f); depthP->setFontSize (10.f);
        offsetP->setBounds (x, 0, offsetP->idealWidth(), hh); x += offsetP->idealWidth() + 3;
        depthP->setBounds (x, 0, depthP->idealWidth(), hh);
        sizeP->setFontSize (10.f);
        int tw = chordMenu->idealWidth() + 3 + sizeP->idealWidth() + 8;
        for (auto* t : tools) { t->setFontSize (10.f); tw += t->idealWidth() + 3; }
        int tx = getWidth() - tw;
        chordMenu->setFontSize (10.f);
        chordMenu->setBounds (tx, 0, chordMenu->idealWidth(), hh); tx += chordMenu->idealWidth() + 3;
        for (auto* t : tools) { t->setBounds (tx, 0, t->idealWidth(), hh); tx += t->idealWidth() + 3; }
        sizeP->setBounds (getWidth() - sizeP->idealWidth(), 0, sizeP->idealWidth(), hh);
        plot = juce::Rectangle<float> (0.f, 24.f, (float) getWidth(), (float) getHeight() - 24.f);
        chordMenu->setVisible (isTune() && layer == 0);
        return;
    }
    const int top = 0;
    int x = wide ? 120 : 108;
    targetMenu->setBounds (x, top, std::max (92, targetMenu->idealWidth()), 22);
    x += std::max (92, targetMenu->idealWidth()) + 6;
    offsetP->setBounds (x, top, offsetP->idealWidth(), 22); x += offsetP->idealWidth() + 3;
    depthP->setBounds (x, top, depthP->idealWidth(), 22); x += depthP->idealWidth() + 10;
    // the tools: on the same row when there is room, else along the bottom
    int tw = chordMenu->idealWidth() + 3 + sizeP->idealWidth() + 10;
    for (auto* t : tools) tw += t->idealWidth() + 3;
    const bool oneRow = x + tw < getWidth() - 4;
    int tx = oneRow ? getWidth() - tw : 0;
    const int ty = oneRow ? top : getHeight() - 22;
    chordMenu->setBounds (tx, ty, chordMenu->idealWidth(), 22); tx += chordMenu->idealWidth() + 3;
    for (auto* t : tools) { t->setBounds (tx, ty, t->idealWidth(), 22); tx += t->idealWidth() + 3; }
    sizeP->setBounds (getWidth() - sizeP->idealWidth(), ty, sizeP->idealWidth(), 22);
    plot = juce::Rectangle<float> (0.f, 30.f, (float) getWidth(), (float) getHeight() - 30.f - (oneRow ? 0.f : 28.f));
    chordMenu->setVisible (isTune() && layer == 0);
}

float LaneEditor::nodeX (int i) const { return plot.getX() + ((float) i + 0.5f) * plot.getWidth() / (float) kMaxNodes; }
int LaneEditor::nodeAt (float x) const { return juce::jlimit (0, kMaxNodes - 1, (int) ((x - plot.getX()) / plot.getWidth() * (float) kMaxNodes)); }
// (the slim lane, on tune: an octave either side of the knob, so a chord is tall enough to see and draw)
float LaneEditor::yOf (float v) const
{
    if (slim && isTune() && layer == 0) v = 0.5f + (v - host.proc().norm (param())) * 2.f;
    return plot.getBottom() - 4.f - clamp01 (v) * (plot.getHeight() - 8.f);
}
float LaneEditor::vOf (float y) const
{
    const float u = clamp01 ((plot.getBottom() - 4.f - y) / (plot.getHeight() - 8.f));
    if (slim && isTune() && layer == 0) return clamp01 (host.proc().norm (param()) + (u - 0.5f) * 0.5f);
    return u;
}

void LaneEditor::setNode (int i, float v, bool snap)
{
    auto& ln = host.proc().lanes[(size_t) tgt];
    if (layer == 1) { ln.depth[(size_t) i] = clamp01 (v); return; }
    float off = v - host.proc().norm (param());
    if (isTune() && snap) off = std::round (off * 48.f) / 48.f;          // semitones
    else if (synthParam (param()).kind != PKind::Float && snap)
    {
        const float span = synthParam (param()).max - synthParam (param()).min;
        if (span > 0.f) off = std::round (off * span) / span;
    }
    ln.offset[(size_t) i] = juce::jlimit (-1.f, 1.f, off);
}

void LaneEditor::drawTo (juce::Point<float> p, bool snap)
{
    const int a = nodeAt (last.x), b = nodeAt (p.x);
    const int lo = std::min (a, b), hi = std::max (a, b);
    for (int i = lo; i <= hi; ++i)
    {
        const float t = hi == lo ? 1.f : (float) (i - a) / (float) (b - a);
        setNode (i, vOf (last.y + (p.y - last.y) * clamp01 (t)), snap);
    }
    last = p;
    changed();
}

void LaneEditor::apply (const std::function<void (int, int, float&)>& f)
{
    auto& ln = host.proc().lanes[(size_t) tgt];
    auto& a = layer == 1 ? ln.depth : ln.offset;
    const int n = nodes();
    for (int i = 0; i < kMaxNodes; ++i)
    {
        // the nodes past the count repeat the pattern, so adding nodes carries it on
        if (i < n) f (i, n, a[(size_t) i]);
        else a[(size_t) i] = a[(size_t) (i % n)];
        a[(size_t) i] = layer == 1 ? clamp01 (a[(size_t) i]) : juce::jlimit (-1.f, 1.f, a[(size_t) i]);
    }
    changed();
}

void LaneEditor::chord (int kind)
{
    const auto& c = chordOf (kind);
    layer = 0;
    apply ([&c] (int i, int, float& v) { v = (float) c[(size_t) i % c.size()] / 48.f; });
}

void LaneEditor::changed()
{
    host.proc().linksChanged();
    offsetP->setOn (layer == 0); depthP->setOn (layer == 1);
    chordMenu->setVisible (isTune() && layer == 0);
    repaint();
}

juce::String LaneEditor::readout (int i) const
{
    auto& pr = host.proc();
    const auto& d = synthParam (param());
    const auto& ln = pr.lanes[(size_t) tgt];
    juce::String s = "node " + juce::String (i + 1) + ": ";
    if (layer == 1) return s + juce::String (juce::roundToInt (ln.depth[(size_t) i] * 100.f)) + "% of the modulation";
    const float base = pr.norm (param());
    s += d.format (d.fromNorm (base + ln.offset[(size_t) i]));
    if (isTune())
    {
        const int st = juce::roundToInt (ln.offset[(size_t) i] * 48.f);
        s += " (" + juce::String (st >= 0 ? "+" : "") + juce::String (st) + " st from the knob)";
    }
    const auto& v = host.view();
    if (v.newest >= 0 && i < v.voices[(size_t) v.newest].nodes) s += juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  now ")) + d.format (d.fromNorm (v.lanes[(size_t) tgt][(size_t) i]));
    return s;
}

void LaneEditor::tick()
{
    targetMenu->tick();
    offsetP->setOn (layer == 0); depthP->setOn (layer == 1);
    const int n = nodes();
    if (n != shownNodes) shownNodes = n;
    repaint();
}

void LaneEditor::paintSlim (juce::Graphics& g)
{
    auto& pr = host.proc();
    g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
    g.drawText ("lane", juce::Rectangle<float> (0.f, 0.f, 32.f, 18.f), juce::Justification::centredLeft, false);
    const int n = nodes();
    const auto& ln = pr.lanes[(size_t) tgt];
    const float bw = plot.getWidth() / (float) kMaxNodes;
    // octaves (tune) or quarters, very faint
    if (isTune() && layer == 0)
        for (int st : { -12, -7, -5, 5, 7, 12 }) { g.setColour (withA (C::sub, std::abs (st) == 12 ? 0.1f : 0.04f)); g.fillRect (plot.getX(), yOf (pr.norm (param()) + (float) st / 48.f), plot.getWidth(), 1.f); }
    const float base = layer == 1 ? 1.f : pr.norm (param());
    const float yb = yOf (base);
    g.setColour (withA (layer == 1 ? C::sub : C::gold, 0.45f)); g.fillRect (plot.getX(), yb - 0.5f, plot.getWidth(), 1.f);
    const auto& v = host.view();
    const VoiceView* vv = v.newest >= 0 ? &v.voices[(size_t) v.newest] : nullptr;
    const double t = host.now();
    for (int i = 0; i < kMaxNodes; ++i)
    {
        const bool on = i < n;
        const float x = plot.getX() + (float) i * bw;
        const float val = layer == 1 ? ln.depth[(size_t) i] : clamp01 (base + ln.offset[(size_t) i]);
        const float y = yOf (val), y0 = layer == 1 ? yOf (0.f) : yb;
        // the node's colour (its note, its voice or its level), dim past the node count
        juce::Colour c = C::dim;
        if (vv != nullptr && i < vv->nodes) c = host.nodeColour (v.newest, i);
        else if (on) c = mixC (C::dim, C::sub, 0.4f);
        if (! on) c = mixC (c, C::win, 0.75f);
        if (vv != nullptr && i < vv->nodes) c = mixC (c, juce::Colours::white, 0.8f * clamp01 (vv->hit[(size_t) i] - 0.2f));
        if (i == hoverNode) c = mixC (c, juce::Colours::white, 0.35f);
        g.setColour (c);
        g.fillRoundedRectangle (x + bw * 0.18f, std::min (y, y0) - 1.f, bw * 0.64f, std::max (2.f, std::abs (y - y0) + 2.f), 2.f);
        // what the node has now
        if (on && vv != nullptr && layer == 0 && i < vv->nodes)
        {
            const float yl = yOf (v.lanes[(size_t) tgt][(size_t) i]);
            g.setColour (withA (C::amber, 0.9f));
            g.fillEllipse (x + bw * 0.5f - 2.f, yl - 2.f, 4.f, 4.f);
        }
    }
    juce::ignoreUnused (t);
    paintReadout (g);
}

void LaneEditor::paint (juce::Graphics& g)
{
    if (slim) { paintSlim (g); return; }
    const auto& Pl = pal();
    auto& pr = host.proc();
    heading (g, "node lane", 0.f, 15.f);
    surface (g, plot, 0.3f, 8.f);
    const int n = nodes();
    const auto& ln = pr.lanes[(size_t) tgt];
    const float bw = plot.getWidth() / (float) kMaxNodes;
    // the grid: semitones and octaves on tune, quarters elsewhere
    if (isTune() && layer == 0)
    {
        for (int st = -24; st <= 24; ++st)
        {
            const float y = yOf ((float) (st + 24) / 48.f);
            g.setColour (mute (st % 12 == 0 ? 0.16f : 0.045f));
            g.fillRect (plot.getX() + 2.f, y, plot.getWidth() - 4.f, 1.f);
        }
    }
    else for (int k = 1; k < 4; ++k) { g.setColour (mute (0.08f)); g.fillRect (plot.getX() + 2.f, yOf ((float) k / 4.f), plot.getWidth() - 4.f, 1.f); }
    // the knob's own value (values layer), or all of the modulation (depth)
    const float base = layer == 1 ? 1.f : pr.norm (param());
    const float yb = yOf (base);
    g.setColour (withA (layer == 1 ? Pl.cyan : Pl.gold, 0.55f)); g.fillRect (plot.getX() + 2.f, yb - 0.5f, plot.getWidth() - 4.f, 1.f);
    const auto& v = host.view();
    const VoiceView* vv = v.newest >= 0 ? &v.voices[(size_t) v.newest] : nullptr;
    const juce::Colour col = layer == 1 ? Pl.cyan : Pl.gold;
    for (int i = 0; i < kMaxNodes; ++i)
    {
        const bool on = i < n;
        const float x = plot.getX() + (float) i * bw;
        const float val = layer == 1 ? ln.depth[(size_t) i] : clamp01 (base + ln.offset[(size_t) i]);
        const float y = yOf (val);
        const float y0 = layer == 1 ? yOf (0.f) : yb;
        const float a = on ? (i == hoverNode ? 1.f : 0.75f) : 0.12f;
        // the bar from the knob's value to the node's
        g.setColour (withA (col, a * 0.35f));
        g.fillRect (x + bw * 0.2f, std::min (y, y0), bw * 0.6f, std::max (1.f, std::abs (y - y0)));
        g.setColour (withA (col, a));
        g.fillRoundedRectangle (x + bw * 0.12f, y - 1.5f, bw * 0.76f, 3.f, 1.5f);
        // what the node has now (the knob, its links, the lane)
        if (on && vv != nullptr && layer == 0 && i < vv->nodes)
        {
            const float yl = yOf (v.lanes[(size_t) tgt][(size_t) i]);
            const float w = vv->w[(size_t) i];
            g.setColour (withA (mixC (Pl.node, Pl.amber, w), 0.9f));
            g.fillEllipse (x + bw * 0.5f - 2.6f, yl - 2.6f, 5.2f, 5.2f);
        }
    }
    // node numbers every 8
    g.setFont (mono (8.5f, 500));
    for (int i = 0; i < kMaxNodes; i += 8) { g.setColour (withA (Pl.lab, i < n ? 0.8f : 0.3f)); g.drawText (juce::String (i + 1), juce::Rectangle<float> (plot.getX() + (float) i * bw + 2.f, plot.getBottom() - 13.f, 24.f, 11.f), juce::Justification::centredLeft, false); }
    if (isTune() && layer == 0)
    {
        g.setColour (withA (Pl.lab, 0.7f));
        for (int st : { -24, -12, 12, 24 })
            g.drawText ((st > 0 ? "+" : "") + juce::String (st), juce::Rectangle<float> (plot.getRight() - 30.f, yOf ((float) (st + 24) / 48.f) - 6.f, 26.f, 11.f), juce::Justification::centredRight, false);
    }
    // the readout
    g.setFont (sans (10.f, 500)); g.setColour (hoverNode >= 0 ? Pl.text : Pl.lab);
    const juce::String info = hoverNode >= 0 ? readout (hoverNode)
                            : (layer == 1 ? juce::String ("depth: how much of the knob's links reach each node")
                                          : juce::String (juce::CharPointer_UTF8 ("draw across the nodes \xc2\xb7 shift-drag: one node, finely \xc2\xb7 double-click resets one, or the lane's name all of them")));
    const bool toolsOnTop = tools.getFirst() != nullptr && tools.getFirst()->getY() < 4;
    if (! toolsOnTop)
    {
        const float ix = (float) depthP->getRight() + 10.f;
        g.drawText (info, juce::Rectangle<float> (ix, 3.f, (float) getWidth() - ix, 16.f), juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (withA (hoverNode >= 0 ? Pl.text : Pl.lab, 0.9f));
        g.drawText (info, plot.reduced (8.f, 4.f).withHeight (14.f), juce::Justification::topRight, true);
    }
    paintReadout (g);
}

void LaneEditor::mouseMove (const juce::MouseEvent& e)
{
    const int i = plot.contains (e.position) ? nodeAt (e.position.x) : -1;
    if (i != hoverNode) { hoverNode = i; repaint(); }
    if (i >= 0) host.showHelp (juce::String ("node lane, ") + targetLabel (tgt) + (layer == 1 ? " depth" : "") + ": " + readout (i) + ". drag to draw; shift-drag sets just this node, finely; double-click resets it");
    else if (e.position.y < plot.getY() && e.position.x < (slim ? 32.f : 120.f)) host.showHelp ("the node lane: double-click here to make it flat again");
}

void LaneEditor::mouseExit (const juce::MouseEvent&) { hoverNode = -1; repaint(); }

void LaneEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! plot.contains (e.position)) return;
    const int i = nodeAt (e.position.x);
    if (e.mods.isPopupMenu())
    {
        auto& ln = host.proc().lanes[(size_t) tgt];
        if (layer == 1) ln.depth[(size_t) i] = 1.f; else ln.offset[(size_t) i] = 0.f;
        changed();
        return;
    }
    if (e.mods.isShiftDown())
    {
        // fine: this node only, five times slower, between the steps
        fine = true; fineNode = i; fineY0 = e.position.y; fineYv = nodeShownY (i); hoverNode = i;
        host.showHelp (readout (i));
        repaint();
        return;
    }
    drawing = true;
    last = e.position;
    setNode (i, vOf (e.position.y), true);
    host.showHelp (readout (i));
    changed();
}

float LaneEditor::nodeShownY (int i) const
{
    const auto& ln = host.proc().lanes[(size_t) tgt];
    return yOf (layer == 1 ? ln.depth[(size_t) i] : clamp01 (host.proc().norm (param()) + ln.offset[(size_t) i]));
}

void LaneEditor::paintReadout (juce::Graphics& g)
{
    // while you set a node: its value over its bar
    if (! (drawing || fine) || hoverNode < 0) return;
    const auto t = readout (hoverNode).fromFirstOccurrenceOf (": ", false, false);
    g.setFont (mono (10.f, 500));
    const float w = juce::GlyphArrangement::getStringWidth (mono (10.f, 500), t) + 10.f;
    const float x = juce::jlimit (plot.getX(), plot.getRight() - w, nodeX (hoverNode) - w * 0.5f);
    const float y = juce::jlimit (plot.getY(), plot.getBottom() - 16.f, nodeShownY (hoverNode) - 22.f);
    const juce::Rectangle<float> r (x, y, w, 15.f);
    g.setColour (withA (C::win, 0.92f)); g.fillRoundedRectangle (r, 4.f);
    g.setColour (withA (fine ? C::cream : C::gold, 0.8f)); g.drawRoundedRectangle (r, 4.f, 1.f);
    g.setColour (C::cream); g.drawText (t, r, juce::Justification::centred, false);
}

void LaneEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (fine)
    {
        setNode (fineNode, vOf (fineYv + (e.position.y - fineY0) * 0.2f), false);
        hoverNode = fineNode;
        host.showHelp (readout (fineNode));
        changed();
        return;
    }
    if (! drawing) return;
    auto p = e.position;
    p.x = juce::jlimit (plot.getX(), plot.getRight() - 1.f, p.x);
    drawTo (p, true);
    hoverNode = nodeAt (p.x);
    host.showHelp (readout (hoverNode));
}

void LaneEditor::mouseUp (const juce::MouseEvent&) { drawing = false; fine = false; repaint(); }

void LaneEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    // like every other control: a double-click puts it back. On a bar, that node (to the knob's own value, or all of
    // the modulation on depth); on the lane's name, every node
    auto& ln = host.proc().lanes[(size_t) tgt];
    drawing = false;
    if (plot.contains (e.position))
    {
        const int i = nodeAt (e.position.x);
        if (layer == 1) ln.depth[(size_t) i] = 1.f; else ln.offset[(size_t) i] = 0.f;
        host.showHelp ("node " + juce::String (i + 1) + (layer == 1 ? ": all of the modulation again" : ": back to the knob's own value"));
        changed();
    }
    else if (e.position.y < plot.getY() && e.position.x < (slim ? 32.f : 120.f))
    {
        for (int i = 0; i < kMaxNodes; ++i) { if (layer == 1) ln.depth[(size_t) i] = 1.f; else ln.offset[(size_t) i] = 0.f; }
        host.showHelp ("the lane is flat again");
        changed();
    }
}
} // namespace mz::ui
