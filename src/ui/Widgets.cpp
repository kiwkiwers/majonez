#include "Widgets.h"
#include "../fx/FXTypes.h"

namespace mz::ui
{
namespace
{
constexpr float kA0 = kPi * 0.75f, kA1 = kPi * 2.25f;      // canvas angles (0 = 3 o'clock, clockwise)
inline juce::Point<float> polar (juce::Point<float> c, float r, float a) { return { c.x + std::cos (a) * r, c.y + std::sin (a) * r }; }
void arc (juce::Graphics& g, juce::Point<float> c, float r, float a0, float a1, float width)
{
    if (a1 < a0) std::swap (a0, a1);
    if (a1 - a0 < 0.002f) return;
    juce::Path p;
    p.addCentredArc (c.x, c.y, r, r, 0.f, a0 + kPi * 0.5f, a1 + kPi * 0.5f, true);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline float aOf (float n) { return kA0 + clamp01 (n) * (kA1 - kA0); }

// what you typed, in the parameter's own units
float parseTyped (int p, const juce::String& t)
{
    const auto& d = synthParam (p);
    if (d.kind == PKind::Choice || p == P::Position)
    {
        const auto& names = p == P::Position ? waveNames() : d.choices;
        for (int i = 0; i < names.size(); ++i) if (names[i].equalsIgnoreCase (t)) return (float) i;
    }
    float v = t.retainCharacters ("-0123456789.").getFloatValue();
    const bool ms = t.containsIgnoreCase ("ms"), khz = t.containsIgnoreCase ("k");
    auto secs = [&] { return ms ? v * 0.001f : v; };
    auto inv = [] (float x, float base, float range) { return std::log (std::max (base, x) / base) / std::log (range); };
    switch (p)
    {
        case P::Cutoff: return inv (khz ? v * 1000.f : v, 20.f, 1000.f);
        case P::Att: case P::E2A: case P::E3A: return inv (secs(), 0.002f, 2000.f);
        case P::Dec: case P::E2D: case P::E3D: return inv (secs(), 0.01f, 500.f);
        case P::Rel: case P::E2R: case P::E3R: return inv (secs(), 0.01f, 1000.f);
        case P::L1Rate: case P::L2Rate: case P::L3Rate: return inv (v, 0.02f, 1000.f);
        case P::Glide: return std::sqrt (std::max (0.f, secs()) / 2.f);
        default: break;
    }
    if (d.kind == PKind::Float && d.max <= 1.f && d.min >= -1.f && (t.contains ("%") || std::abs (v) > 1.f)) return v * 0.01f;
    return v;
}
}

// ---------------------------------------------------------------- knob
Knob::Knob (UiHost& h, int p, float size, juce::String l) : host (h), param (p), sz (size), label (std::move (l))
{
    if (label.isEmpty()) label = p < P::NumSynth ? synthParam (p).name : juce::String();
    if (p < P::NumSynth) help = synthParam (p).help;
    setRepaintsOnMouseActivity (false);
}

float Knob::normNow() const { return host.proc().norm (param); }
float Knob::defaultNorm() const
{
    auto* prm = host.proc().param (param);
    return prm != nullptr ? prm->getDefaultValue() : 0.5f;
}

bool Knob::hasLinks() const
{
    for (const auto& l : host.proc().links) if (l.target == param) return true;
    return false;
}

juce::Rectangle<float> Knob::knobArea() const
{
    const float x = ((float) getWidth() - sz) * 0.5f;
    return { x, 0.f, sz, sz };
}

juce::String Knob::valueText() const
{
    auto& pr = host.proc();
    if (param < P::NumSynth)
    {
        if (param == P::Speed && pr.value (P::SpeedSync) > 0.5f) return syncNames()[(int) pr.value (P::SpeedSync) - 1];
        if (param == P::Spin && pr.value (P::SpinSync) > 0.5f) return (pr.value (P::Spin) < 0.f ? "-" : "+") + syncNames()[(int) pr.value (P::SpinSync) - 1];
        return synthParam (param).format (pr.value (param));
    }
    if (isSlotParam (param) && fieldOfParam (param) >= 2) return pr.slotParamText (slotOfParam (param), fieldOfParam (param) - 2, pr.value (param));
    return {};
}

void Knob::tick()
{
    const float n = normNow();
    float sig = flash + (hot ? 1.f : 0.f) + (float) host.selectedSource() * 0.01f;
    const bool live = hasLinks();
    if (n != lastNorm || sig != lastSig || live)
    {
        lastNorm = n; lastSig = sig;
        repaint();
    }
    if (flash > 0.f) flash = std::max (0.f, flash - 0.06f);
}

void Knob::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto ka = knobArea();
    const juce::Point<float> c = ka.getCentre();
    const float r = sz * 0.5f - 5.5f;
    const float n = normNow();
    const float ang = aOf (n);
    const bool bip = param < P::NumSynth ? synthParam (param).bipolar
                                          : (isSlotParam (param) && fieldOfParam (param) >= 2
                                             && chimera::fxTypeParams (pr.slotType (slotOfParam (param))).size() > (size_t) (fieldOfParam (param) - 2)
                                             && chimera::fxTypeParams (pr.slotType (slotOfParam (param)))[(size_t) (fieldOfParam (param) - 2)].def.unit == "bipolar%");
    const juce::Colour acc = hasAccent ? accent : Pl.gold;
    // the face
    juce::ColourGradient face (Pl.knobHi, c.x - r * 0.3f, c.y - r * 0.4f, Pl.knobLo, c.x - r * 0.3f + r, c.y - r * 0.4f, true);
    g.setGradientFill (face);
    g.fillEllipse (c.x - (r - 2.5f), c.y - (r - 2.5f), (r - 2.5f) * 2.f, (r - 2.5f) * 2.f);
    g.setColour (mute (0.22f)); arc (g, c, r, kA0, kA1, 2.4f);
    const float from = bip ? (kA0 + kA1) * 0.5f : kA0;
    g.setColour (acc); arc (g, c, r, from, ang, 2.4f);
    g.setColour (Pl.cream);
    g.drawLine (juce::Line<float> (polar (c, r * 0.25f, ang), polar (c, r - 3.5f, ang)), 2.f);

    // links: the range each one covers, and where it is now
    const float ro = sz * 0.5f - 1.6f;
    const int sel = host.selectedSource();
    bool selLinked = false;
    for (const auto& l : pr.links)
    {
        if (l.target != param) continue;
        const juce::Colour col = srcColour (l.src);
        const bool on = sel == l.src;
        selLinked = selLinked || on;
        g.setColour (withA (col, l.bypass ? 0.15f : (on ? 0.9f : 0.45f)));
        arc (g, c, ro, aOf (n + l.lo), aOf (n + l.hi), on ? 2.4f : 1.6f);
        if (l.bypass) continue;
        if (srcKind (l.src) == SrcKind::Node)
        {
            const auto& v = host.view();
            if (v.newest >= 0)
            {
                const auto& vv = v.voices[(size_t) v.newest];
                const float sc = std::max (0.2f, vv.scale);
                for (int i = 0; i < vv.nodes; i += 2)
                {
                    float s = 0.f;
                    switch (l.src)
                    {
                        case Src::Field: s = vv.w[(size_t) i]; break;
                        case Src::NodeX: s = clampf (vv.x[(size_t) i] / sc, -1.f, 1.f); break;
                        case Src::NodeY: s = clampf (vv.y[(size_t) i] / sc, -1.f, 1.f); break;
                        case Src::Hit: s = vv.hit[(size_t) i]; break;
                        case Src::Drift: s = vv.drift[(size_t) i]; break;
                        case Src::NodeSeq: s = vv.nseq[(size_t) i]; break;
                        default: s = 0.f; break;
                    }
                    const auto p = polar (c, ro, aOf (n + l.apply (s)));
                    g.setColour (withA (col, 0.3f + 0.7f * (l.src == Src::Field ? s : 0.6f)));
                    g.fillEllipse (p.x - 1.15f, p.y - 1.15f, 2.3f, 2.3f);
                }
            }
        }
        else
        {
            const auto p = polar (c, ro, aOf (n + l.apply (host.sourceValue (l.slot()))));
            g.setColour (col);
            g.fillEllipse (p.x - 2.3f, p.y - 2.3f, 4.6f, 4.6f);
        }
    }
    if (sel >= 0 && ! selLinked && canLink (sel, targetScope (param)))
    {
        const float t = (float) host.now();
        juce::Path p;
        p.addCentredArc (c.x, c.y, ro, ro, 0.f, kA0 + kPi * 0.5f, kA1 + kPi * 0.5f, true);
        juce::Path d;
        const float dashes[] = { 2.f, 3.f };
        juce::PathStrokeType (1.f).createDashedStroke (d, p, dashes, 2);
        g.setColour (withA (srcColour (sel), 0.35f + 0.2f * std::sin (t * 5.f)));
        g.fillPath (d);
    }
    if (flash > 0.01f || hot)
    {
        g.setColour (withA (Pl.cream, hot ? 0.9f : flash));
        g.drawEllipse (c.x - sz * 0.5f + 1.f, c.y - sz * 0.5f + 1.f, sz - 2.f, sz - 2.f, 1.5f);
    }
    if (showText)
    {
        g.setFont (sans (10.f, 500));
        g.setColour (Pl.lab);
        g.drawText (label, juce::Rectangle<float> (-10.f, sz + 3.f, (float) getWidth() + 20.f, 12.f), juce::Justification::centred, false);
        g.setFont (mono (10.f, 500));
        g.setColour (Pl.text);
        g.drawText (valueText(), juce::Rectangle<float> (-10.f, sz + 15.f, (float) getWidth() + 20.f, 12.f), juce::Justification::centred, false);
    }
}

void Knob::mouseEnter (const juce::MouseEvent&)
{
    hover = true;
    auto h = help;
    const int cc = host.proc().ccFor (param);
    if (cc >= 0) h += "  (MIDI CC " + juce::String (cc) + ")";
    if (host.selectedSource() >= 0 && canLink (host.selectedSource(), targetScope (param)))
        h = juce::String ("drag to set how far ") + srcLabel (host.selectedSource()) + " moves " + label + ". shift: finer, alt: the other end";
    host.showHelp (h);
}
void Knob::mouseExit (const juce::MouseEvent&) { hover = false; }

void Knob::mouseDown (const juce::MouseEvent& e)
{
    if (onTouch) onTouch (param);
    if (e.mods.isPopupMenu()) { menu(); return; }
    dragStart = (float) e.getScreenY();
    const int sel = host.selectedSource();
    auto& pr = host.proc();
    modDrag = sel >= 0 && canLink (sel, targetScope (param));
    if (modDrag)
    {
        modLink = pr.addLink (sel, param);
        if (modLink < 0) { modDrag = false; return; }
        startLo = pr.links[(size_t) modLink].lo; startHi = pr.links[(size_t) modLink].hi;
        flash = 1.f;
        return;
    }
    if (auto* prm = pr.param (param)) { prm->beginChangeGesture(); dragging = true; startNorm = prm->getValue(); }
}

void Knob::mouseDrag (const juce::MouseEvent& e)
{
    const float dy = dragStart - (float) e.getScreenY();
    const float sens = e.mods.isShiftDown() ? 0.0012f : 0.0055f;
    auto& pr = host.proc();
    if (modDrag)
    {
        if (modLink < 0 || modLink >= (int) pr.links.size()) return;
        auto& l = pr.links[(size_t) modLink];
        const float d = dy * sens;
        if (e.mods.isAltDown()) l.lo = clampf (startLo + d, -1.f, 1.f);
        else if (srcBipolar (l.src) && std::abs (startLo + startHi) < 1e-4f) { l.hi = clampf (startHi + d, -1.f, 1.f); l.lo = -l.hi; }
        else l.hi = clampf (startHi + d, -1.f, 1.f);
        pr.linksChanged();
        repaint();
        return;
    }
    if (! dragging) return;
    if (auto* prm = pr.param (param))
    {
        float nn = clamp01 (startNorm + dy * sens);
        if (param < P::NumSynth && synthParam (param).kind != PKind::Float)
        {
            const auto& d = synthParam (param);
            nn = d.toNorm (std::round (d.fromNorm (nn)));
        }
        prm->setValueNotifyingHost (nn);
    }
    repaint();
}

void Knob::mouseUp (const juce::MouseEvent&)
{
    if (dragging) if (auto* prm = host.proc().param (param)) prm->endChangeGesture();
    dragging = false; modDrag = false; modLink = -1;
}

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    if (host.selectedSource() >= 0 && canLink (host.selectedSource(), targetScope (param)))
    {
        const int i = host.proc().findLink (host.selectedSource(), param);
        if (i >= 0) host.proc().removeLink (i);
        return;
    }
    host.proc().setNorm (param, defaultNorm());
}

void Knob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    auto& pr = host.proc();
    float step = 0.01f;
    if (param < P::NumSynth && synthParam (param).kind != PKind::Float)
    {
        const auto& d = synthParam (param);
        step = 1.f / std::max (1.f, d.max - d.min);
    }
    if (e.mods.isShiftDown()) step *= 0.2f;
    const float dir = (w.deltaY != 0.f ? w.deltaY : w.deltaX) > 0.f ? 1.f : -1.f;
    pr.setNorm (param, clamp01 (normNow() + dir * step));
}

bool Knob::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    if (! s.startsWith ("src:")) return false;
    return canLink (s.substring (4).getIntValue(), targetScope (param));
}

void Knob::itemDropped (const SourceDetails& d)
{
    hot = false;
    const int src = d.description.toString().substring (4).getIntValue();
    host.linkDropped (src, param);
    flash = 1.f;
    repaint();
}

void Knob::menu()
{
    auto& pr = host.proc();
    juce::PopupMenu m;
    m.addSectionHeader (label);
    m.addItem (1, "type a value");
    m.addItem (2, "back to default");
    const int cc = pr.ccFor (param);
    m.addSeparator();
    if (pr.learning.load() == param) m.addItem (4, "stop waiting for a controller");
    else m.addItem (3, "learn MIDI controller");
    if (cc >= 0) m.addItem (5, "forget MIDI CC " + juce::String (cc));
    juce::PopupMenu sync;
    const bool canSync = param == P::Speed || param == P::Spin;
    if (canSync)
    {
        const int sp = param == P::Speed ? P::SpeedSync : P::SpinSync;
        const int now = (int) pr.value (sp);
        sync.addItem (100, "free (the knob)", true, now == 0);
        for (int i = 0; i < syncNames().size(); ++i) sync.addItem (101 + i, syncNames()[i], true, now == i + 1);
        m.addSubMenu ("lock to the song's tempo", sync);
    }
    int li = 0;
    bool any = false;
    for (const auto& l : pr.links)
    {
        if (l.target == param)
        {
            if (! any) m.addSeparator();
            any = true;
            m.addItem (200 + li, juce::String ("remove the link from ") + srcLabel (l.src));
        }
        ++li;
    }
    const int p = param;
    juce::Component::SafePointer<Knob> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, p, canSync] (int r) {
        if (safe == nullptr || r == 0) return;
        auto& pr2 = safe->host.proc();
        if (r == 1) safe->typeValue();
        else if (r == 2) pr2.setNorm (p, safe->defaultNorm());
        else if (r == 3) pr2.learning.store (p);
        else if (r == 4) pr2.learning.store (-1);
        else if (r == 5) pr2.forgetCc (p);
        else if (canSync && r >= 100 && r < 200) pr2.setValue (p == P::Speed ? P::SpeedSync : P::SpinSync, (float) (r - 100));
        else if (r >= 200) pr2.removeLink (r - 200);
        safe->repaint();
    });
}

void Knob::typeValue()
{
    auto* ed = new juce::TextEditor();
    ed->setFont (mono (12.f, 500));
    ed->setJustification (juce::Justification::centred);
    ed->setColour (juce::TextEditor::backgroundColourId, pal().pop);
    ed->setColour (juce::TextEditor::textColourId, pal().text);
    ed->setColour (juce::TextEditor::outlineColourId, withA (pal().gold, 0.6f));
    ed->setColour (juce::TextEditor::focusedOutlineColourId, pal().gold);
    ed->setText (valueText(), false);
    ed->selectAll();
    auto* top = getTopLevelComponent();
    const auto r = top->getLocalArea (this, getLocalBounds()).withHeight ((int) sz + 4).withSizeKeepingCentre (juce::jmax (70, getWidth() + 16), 24);
    ed->setBounds (r);
    top->addAndMakeVisible (ed);
    ed->grabKeyboardFocus();
    juce::Component::SafePointer<juce::TextEditor> sp (ed);
    juce::Component::SafePointer<Knob> me (this);
    auto finish = [sp, me] (bool apply) {
        if (sp == nullptr) return;
        if (apply && me != nullptr)
        {
            auto t = sp->getText().trim();
            auto& pr = me->host.proc();
            const int p = me->param;
            float v = t.retainCharacters ("-0123456789.").getFloatValue();
            if (p < P::NumSynth)
            {
                const auto& d = synthParam (p);
                pr.setValue (p, juce::jlimit (d.min, d.max, parseTyped (p, t)));
            }
            else if (isSlotParam (p) && fieldOfParam (p) >= 2)
            {
                const auto& defs = chimera::fxTypeParams (pr.slotType (slotOfParam (p)));
                const int k = fieldOfParam (p) - 2;
                if (k < (int) defs.size())
                {
                    const auto& d = defs[(size_t) k];
                    if (d.def.unit == "%" && ! t.contains (".")) v *= 0.01f;
                    if (t.containsIgnoreCase ("khz")) v *= 1000.f;
                    pr.setNorm (p, d.toNorm (v));
                }
            }
        }
        auto* comp = sp.getComponent();
        juce::MessageManager::callAsync ([comp] { delete comp; });
    };
    ed->onReturnKey = [finish] { finish (true); };
    ed->onEscapeKey = [finish] { finish (false); };
    ed->onFocusLost = [finish] { finish (false); };
}

// ---------------------------------------------------------------- pill
Pill::Pill (UiHost& h, juce::String t, std::function<void()> click, Style s) : onClick (std::move (click)), host (h), text (std::move (t)), style (s) {}

int Pill::idealWidth() const
{
    return (int) std::ceil (juce::GlyphArrangement::getStringWidth (sans (fontPx, 500), text)) + 18;
}

void Pill::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    const float rad = r.getHeight() * 0.5f;
    const juce::Colour onC = style == Cyan ? Pl.cyan : (style == Amber ? Pl.amber : Pl.gold);
    const float alpha = enabledLook ? 1.f : 0.35f;
    if (on)
    {
        g.setColour (withA (onC, alpha)); g.fillRoundedRectangle (r, rad);
        g.setColour (withA (Pl.ink, alpha));
    }
    else
    {
        g.setColour (withA (Pl.line, Pl.aPb * alpha)); g.fillRoundedRectangle (r, rad);
        g.setColour (hover && enabledLook ? withA (Pl.gold, 0.6f) : mute (Pl.aLine * alpha));
        g.drawRoundedRectangle (r, rad, 1.f);
        g.setColour (withA (hover && enabledLook ? Pl.text : Pl.pt, alpha));
    }
    g.setFont (sans (fontPx, 500));
    g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
}

void Pill::mouseEnter (const juce::MouseEvent&) { hover = true; repaint(); if (help.isNotEmpty()) host.showHelp (help); }
void Pill::mouseUp (const juce::MouseEvent& e)
{
    if (! enabledLook || ! getLocalBounds().contains (e.getPosition())) return;
    if (onClick) onClick();
}

// ---------------------------------------------------------------- choice pills
ChoicePills::ChoicePills (UiHost& h, int p, juce::StringArray labels, juce::StringArray helps, Pill::Style s) : param (p), host (h)
{
    juce::StringArray ch = labels;
    if (ch.isEmpty())
    {
        if (p < P::NumSynth) ch = synthParam (p).kind == PKind::Bool ? juce::StringArray { "off", "on" } : synthParam (p).choices;
    }
    for (int i = 0; i < ch.size(); ++i)
    {
        auto* pl = pills.add (new Pill (h, ch[i], [this, i] { host.proc().setValue (param, (float) i); }, s));
        pl->setHelp (helps.size() > i ? helps[i] : (param < P::NumSynth ? synthParam (param).help : juce::String()));
        addAndMakeVisible (pl);
    }
}

int ChoicePills::idealWidth() const
{
    int w = 0;
    for (auto* p : pills) w += p->idealWidth() + gap;
    return std::max (0, w - gap);
}

int ChoicePills::idealHeight (int width) const
{
    int x = 0, rowsN = 1;
    for (auto* p : pills) { const int w = p->idealWidth(); if (x > 0 && x + w > width) { x = 0; ++rowsN; } x += w + gap; }
    return rowsN * 20 + (rowsN - 1) * 4;
}

void ChoicePills::resized()
{
    int x = 0, y = 0;
    const int rowH = std::min (getHeight(), 22);
    for (auto* p : pills)
    {
        const int w = p->idealWidth();
        if (x > 0 && x + w > getWidth()) { x = 0; y += rowH + 4; }
        p->setBounds (x, y, w, rowH);
        x += w + gap;
    }
}

void ChoicePills::tick()
{
    const int v = (int) std::lround (host.proc().value (param));
    if (v == last) return;
    last = v;
    for (int i = 0; i < pills.size(); ++i) pills[i]->setOn (i == v);
}

// ---------------------------------------------------------------- icon button
IconButton::IconButton (UiHost& h, juce::Path p, juce::String helpText, std::function<void()> click) : onClick (std::move (click)), host (h), icon (std::move (p))
{
    help = std::move (helpText);
}

void IconButton::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (frame)
    {
        g.setColour (withA (Pl.line, Pl.aPb)); g.fillRoundedRectangle (r, 9.f);
        g.setColour (hover ? withA (Pl.gold, 0.6f) : mute (Pl.aLine)); g.drawRoundedRectangle (r, 9.f, 1.f);
    }
    auto p = icon;
    const auto b = p.getBounds();
    const float s = 14.f / std::max (1.f, std::max (b.getWidth(), b.getHeight()));
    p.applyTransform (juce::AffineTransform::translation (-b.getCentreX(), -b.getCentreY()).scaled (s).translated (r.getCentreX(), r.getCentreY()));
    g.setColour (withA (hover ? Pl.gold : Pl.pt, dim));
    g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void IconButton::mouseEnter (const juce::MouseEvent&) { hover = true; repaint(); host.showHelp (help); }
void IconButton::mouseUp (const juce::MouseEvent& e) { if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }

// ---------------------------------------------------------------- icons
juce::Path iconUndo() { return juce::Drawable::parseSVGPath ("M4 5h5a3 3 0 0 1 0 6H6M4 5l2.5-2.5M4 5l2.5 2.5"); }
juce::Path iconRedo() { return juce::Drawable::parseSVGPath ("M10 5H5a3 3 0 0 0 0 6h3M10 5 7.5 2.5M10 5 7.5 7.5"); }
juce::Path iconLeft() { return juce::Drawable::parseSVGPath ("M7.5 2.5 4 6l3.5 3.5"); }
juce::Path iconRight() { return juce::Drawable::parseSVGPath ("M4.5 2.5 8 6 4.5 9.5"); }
juce::Path iconGear()
{
    auto p = juce::Drawable::parseSVGPath ("M8 1.5v2M8 12.5v2M1.5 8h2M12.5 8h2M3.4 3.4l1.4 1.4M11.2 11.2l1.4 1.4M3.4 12.6l1.4-1.4M11.2 4.8l1.4-1.4");
    p.addEllipse (8.f - 2.3f, 8.f - 2.3f, 4.6f, 4.6f);
    return p;
}
juce::Path logoPath()
{
    return juce::Drawable::parseSVGPath ("M13 3c4.8 0 8 3.4 8 7.6 0 2.1-.9 3.4-2.3 4.4 1.7.7 2.8 2.1 2.8 3.9 0 3-3.1 4.6-8.5 4.6S4.5 21.9 4.5 18.9c0-1.8 1.1-3.2 2.8-3.9C5.9 14 5 12.7 5 10.6 5 6.4 8.2 3 13 3z");
}
} // namespace mz::ui
