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
        if (p == P::Position && t.contains ("%")) return t.retainCharacters ("0123456789.").getFloatValue() / 100.f * 17.f;
    }
    float v = t.retainCharacters ("-0123456789.").getFloatValue();
    const bool ms = t.containsIgnoreCase ("ms"), khz = t.containsIgnoreCase ("k");
    auto secs = [&] { return ms ? v * 0.001f : v; };
    auto inv = [] (float x, float base, float range) { return std::log (std::max (base, x) / base) / std::log (range); };
    switch (p)
    {
        case P::Cutoff: return inv (khz ? v * 1000.f : v, 20.f, 1000.f);
        case P::Att: case P::E2A: case P::E3A: case P::FEnvA: return inv (secs(), 0.002f, 2000.f);
        case P::Dec: case P::E2D: case P::E3D: case P::FEnvD: return inv (secs(), 0.01f, 500.f);
        case P::Rel: case P::E2R: case P::E3R: case P::FEnvR: return inv (secs(), 0.01f, 1000.f);
        case P::L1Rate: case P::L2Rate: case P::L3Rate: return inv (v, 0.02f, 1000.f);
        case P::Glide: return std::sqrt (std::max (0.f, secs()) / 2.f);
        case P::NodeAtt: return vNodeAtt (secs());
        case P::NodeRel: return vNodeRel (secs());
        case P::NodeLen: return t.containsIgnoreCase ("held") ? 1.f : vNodeLen (secs());
        case P::NodeStart: return vNodeStart (secs());
        case P::FEnvAmt: return t.contains ("%") ? v * 0.01f : v / kFEnvOct;
        case P::SmpStagger: return std::sqrt (std::max (0.f, secs()) / 0.25f);
        case P::SmpGrain: return inv (secs(), 0.01f, 50.f);
        case P::SmpDensity: return inv (v, 0.25f, 16.f);
        case P::SmpJitter: return std::sqrt (std::max (0.f, secs()) / 0.5f);
        case P::SmpSpeed: return t.contains ("%") || std::abs (v) > 2.f ? v * 0.01f : v;
        case P::SmpRoot:
        {
            // a note by its name (a3, f#2, eb4), or its MIDI number
            static const char* names = "c d ef g a b";
            const auto low = t.toLowerCase();
            const int pc = low.isEmpty() ? -1 : juce::String (names).indexOfChar (low[0]);
            if (pc < 0 || low[0] == ' ') return v;
            const int sharp = low.contains ("#") ? 1 : (low.length() > 1 && low[1] == 'b' ? -1 : 0);
            return (float) ((low.containsAnyOf ("0123456789") ? (int) low.retainCharacters ("-0123456789").getIntValue() + 1 : 5) * 12 + pc + sharp);
        }
        default: break;
    }
    if (d.kind == PKind::Float && d.max <= 1.f && d.min >= -1.f && (t.contains ("%") || std::abs (v) > 1.f)) return v * 0.01f;
    return v;
}
}

// ---------------------------------------------------------------- colours
juce::Colour UiHost::nodeColour (int vi, int i) const
{
    const auto& v = view();
    const auto& vv = v.voices[(size_t) juce::jlimit (0, kMaxVoices - 1, vi)];
    const int n = juce::jlimit (0, kMaxNodes - 1, i);
    switch (colourMode())
    {
        case 1: return voiceColour (vi);
        case 2: return heatColour (0.15f + 0.85f * vv.w[(size_t) n]);
        default: return noteColour ((int) std::lround ((float) std::max (0, vv.note) + vv.pitch[(size_t) n]));
    }
}

float UiHost::linkValue (const Link& l) const
{
    if (targetScope (l.target) == Scope::Global && srcKind (l.src) != SrcKind::Lfo && srcKind (l.src) != SrcKind::Global)
        return const_cast<UiHost*> (this)->proc().engine.synth.uiSrc[(size_t) juce::jlimit (0, kSrcSlots - 1, l.slot())].load (std::memory_order_relaxed);
    return sourceValue (l.slot());
}

juce::Colour UiHost::keyColour (int note) const
{
    const int mode = colourMode();
    if (mode == 2) return C::amber;
    if (mode == 1)
    {
        const auto& v = view();
        for (int vi = 0; vi < kMaxVoices; ++vi) if (v.voices[(size_t) vi].note == note && ! v.voices[(size_t) vi].released) return voiceColour (vi);
        return voiceColour (0);
    }
    return noteColour (note);
}

// ---------------------------------------------------------------- knob
Knob::Knob (UiHost& h, int p, float size, juce::String l) : host (h), param (p), base (p), sz (size), label (std::move (l))
{
    if (label.isEmpty()) label = p < P::NumSynth ? synthParam (p).name : juce::String();
    if (p < P::NumSynth) help = synthParam (p).help;
    setRepaintsOnMouseActivity (false);
}

float Knob::normNow() const { return host.proc().norm (param); }

void Knob::follow()
{
    const int g = gridParamOf (base), f = freeParamOf (base);
    auto& pr = host.proc();
    const int want = g >= 0 && pr.value (P::InTime) > 0.5f && pr.value (f) < 0.5f ? g : base;
    if (want != param) { param = want; shownN = -1.f; repaint(); }
}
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

namespace
{
// the steps switch that belongs to a control (-1: none)
int stepsParamOf (int p) noexcept { return p == P::Tune ? (int) P::TuneSteps : p == P::Ratio ? (int) P::RatioSteps : p == P::Position ? (int) P::PosSteps : -1; }
}

int Knob::stepsParam() const noexcept { return stepsParamOf (param); }
bool Knob::stepsOn() const noexcept { const int s = stepsParam(); return s >= 0 && host.proc().value (s) > 0.5f; }

// a knob value (0..1) on its steps, when they are on
float Knob::stepNorm (float n) const noexcept
{
    if (! stepsOn()) return n;
    auto& pr = host.proc();
    const auto& d = synthParam (param);
    if (param == P::Tune) return d.toNorm (std::round (d.fromNorm (n)));
    if (param == P::Ratio) return d.toNorm (stepRatio (d.fromNorm (n)));
    if (param == P::Position) return stepPos (n, pr.tableNow().frames());
    return n;
}

juce::String Knob::valueText() const
{
    auto& pr = host.proc();
    if (param < P::NumSynth)
    {
        if (stepsOn())
        {
            const float n = stepNorm (pr.norm (param));
            if (param == P::Position) return pr.frameName (n);
            return synthParam (param).format (synthParam (param).fromNorm (n));
        }
        if (param == P::Position) return pr.frameName (pr.norm (P::Position));
        if ((param == P::Table || param == P::Table2) && (int) pr.value (param) == Wavetables::userIndex())
        {
            const auto& mine = pr.userTables[param == P::Table2 ? 1 : 0];
            return mine != nullptr ? mine->name : juce::String ("your own (none)");
        }
        if (param == P::SmpStart || param == P::SmpEnd || param == P::SmpLoopA || param == P::SmpLoopB) return pr.secondsText (param);
        if (param == P::SpinGrid) return spinGridName ((int) pr.value (param), (int) pr.value (P::Feel));
        if (isGridParam (param)) return gridName ((int) pr.value (param), (int) pr.value (P::Feel));
        return synthParam (param).format (pr.value (param));
    }
    if (isSlotParam (param) && fieldOfParam (param) >= 2) return pr.slotParamText (slotOfParam (param), fieldOfParam (param) - 2, pr.value (param));
    return {};
}

void Knob::tick()
{
    follow();
    const float n = normNow();
    float sig = flash + (hot ? 1.f : 0.f) + (float) host.selectedSource() * 0.01f;
    const bool live = hasLinks();
    bool animating = false;
    if (bar)
    {
        // a jump (a preset, A / B, undo) slides over to the new value; your own hand moves it at once
        if (shownN < 0.f || dragging || isChoice()) shownN = n;
        else if (std::abs (n - shownN) > 0.0015f) { shownN += (n - shownN) * 0.14f; animating = true; }
        else shownN = n;
        int links = 0;
        for (const auto& l : host.proc().links) if (l.target == param) ++links;
        if (links > linksSeen) linkGrowAt = host.now();
        linksSeen = links;
        animating = animating || host.now() - linkGrowAt < 0.3;
        const int hs = host.hoverSource();
        if (hs != lastHover) { lastHover = hs; animating = true; }
        if (! live && param < P::NumSynth && nodeTargetOf (param) >= 0 && ! host.proc().lanes[(size_t) nodeTargetOf (param)].isFlat()) animating = true;
    }
    if (n != lastNorm || sig != lastSig || live || animating)
    {
        lastNorm = n; lastSig = sig;
        repaint();
    }
    if (flash > 0.f) flash = std::max (0.f, flash - 0.06f);
}

bool Knob::isChoice() const
{
    return param < P::NumSynth && (synthParam (param).kind == PKind::Choice || synthParam (param).kind == PKind::Bool);
}

void Knob::choiceMenu()
{
    auto& pr = host.proc();
    const auto& d = synthParam (param);
    if (d.kind == PKind::Bool) { pr.setValue (param, pr.value (param) > 0.5f ? 0.f : 1.f); return; }
    juce::PopupMenu m;
    m.addSectionHeader (label);
    const int now = (int) pr.value (param);
    for (int i = 0; i < d.choices.size(); ++i)
    {
        juce::String name = param == P::SpinGrid ? spinGridName (i, (int) pr.value (P::Feel))
                          : isGridParam (param) ? gridName (i, (int) pr.value (P::Feel)) : d.choices[i];
        if ((param == P::Table || param == P::Table2) && i == Wavetables::userIndex())
            if (const auto& mine = pr.userTables[param == P::Table2 ? 1 : 0]) name += ": " + mine->name;
        m.addItem (1 + i, name, true, i == now);
    }
    if (param == P::Table || param == P::Table2) { m.addSeparator(); m.addItem (1000, juce::String (juce::CharPointer_UTF8 ("browse the tables\xe2\x80\xa6"))); }
    const int p = param;
    juce::Component::SafePointer<Knob> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, p] (int r) {
        if (safe == nullptr || r == 0) return;
        if (r == 1000) { if (safe->onLoad) safe->onLoad(); return; }
        safe->host.proc().setValue (p, (float) (r - 1));
        if (p == P::Table2) safe->host.proc().hearSecond();
        safe->repaint();
    });
}

void Knob::paintBar (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto& v = host.view();
    const float W = (float) getWidth();
    const float n = shownN < 0.f ? normNow() : shownN;
    const int hs = host.hoverSource(), sel = host.selectedSource();
    const double now = host.now();
    // what moves it
    std::vector<const Link*> mine;
    for (const auto& l : pr.links) if (l.target == param) mine.push_back (&l);
    bool lit = false;
    for (auto* l : mine) lit = lit || (hs >= 0 && l->src == hs);
    const auto box = getLocalBounds().toFloat().reduced (0.5f);
    if (lit || hot || flash > 0.01f)
    {
        const juce::Colour c = hot || flash > 0.01f ? C::cream : srcColour (hs);
        g.setColour (withA (c, 0.06f)); g.fillRoundedRectangle (box, 8.f);
        g.setColour (withA (c, hot ? 0.9f : (lit ? 0.85f : flash))); g.drawRoundedRectangle (box, 8.f, 1.f);
    }
    else if (sel >= 0 && canLink (sel, targetScope (param)) && pr.findLink (sel, param) < 0)
    {
        // the open source could move this one: a dashed outline in its colour
        juce::Path p; p.addRoundedRectangle (box, 8.f);
        juce::Path d; const float dashes[] = { 3.f, 4.f };
        juce::PathStrokeType (1.f).createDashedStroke (d, p, dashes, 2);
        g.setColour (withA (srcColour (sel), 0.3f + 0.15f * std::sin ((float) now * 5.f))); g.fillPath (d);
    }
    else if (hover)
    {
        g.setColour (withA (C::sub, 0.05f)); g.fillRoundedRectangle (box, 8.f);
    }
    // the label, the sources' names, the value
    const float x0 = 6.f, x1 = W - 6.f, tw = x1 - x0;
    const juce::String val = valueText();
    g.setFont (mono (11.f, 400));
    const float vw = juce::GlyphArrangement::getStringWidth (mono (11.f, 400), val);
    g.setColour (C::cream);
    g.drawText (val, juce::Rectangle<float> (x1 - vw - 2.f, 3.f, vw + 2.f, 14.f), juce::Justification::centredRight, false);
    g.setFont (sans (11.f, 400));
    g.setColour (C::sub);
    const float lw = juce::GlyphArrangement::getStringWidth (sans (11.f, 400), label);
    g.drawText (label, juce::Rectangle<float> (x0, 3.f, lw + 2.f, 14.f), juce::Justification::centredLeft, false);
    {
        float tx = x0 + lw + 6.f;
        // the one grid: "in time" while it picks a division; "free" when kept off a grid that is on
        const int fp = freeParamOf (base);
        if (fp >= 0 && pr.value (P::InTime) > 0.5f)
        {
            const bool kept = pr.value (fp) > 0.5f;
            const juce::String t = kept ? "free" : "in time";
            const float w = juce::GlyphArrangement::getStringWidth (sans (9.5f, 500), t) + 10.f;
            const juce::Rectangle<float> tag (tx, 4.f, w, 13.f);
            g.setColour (withA (kept ? C::quiet : C::gold, kept ? 0.12f : 0.16f)); g.fillRoundedRectangle (tag, 6.5f);
            g.setFont (sans (9.5f, 500)); g.setColour (kept ? C::quiet : C::gold);
            g.drawText (t, tag, juce::Justification::centred, false);
            tx += w + 6.f;
        }
        g.setFont (sans (10.f, 400));
        for (auto* l : mine)
        {
            const juce::String t = juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x90 ")) + srcLabel (l->src);
            const float w = juce::GlyphArrangement::getStringWidth (sans (10.f, 400), t);
            if (tx + w > x1 - vw - 8.f) break;
            const auto c = srcColour (l->src);
            g.setColour (hs >= 0 && hs != l->src ? withA (C::quiet, 0.8f) : (l->bypass ? withA (c, 0.4f) : c));
            g.drawText (t, juce::Rectangle<float> (tx, 3.5f, w + 2.f, 14.f), juce::Justification::centredLeft, false);
            tx += w + 6.f;
        }
    }
    auto X = [&] (float u) { return x0 + clamp01 (u) * tw; };
    const float ty = 20.f;
    const juce::Colour hue = accent;
    if (isChoice())
    {
        // one segment per choice; the one chosen in the section's colour
        const auto& d = synthParam (param);
        const int count = d.kind == PKind::Bool ? 2 : std::max (1, d.choices.size());
        const int cur = (int) std::lround (pr.value (param));
        const float gap = count > 12 ? 1.f : 2.f, sw = (tw - gap * (float) (count - 1)) / (float) count;
        for (int i = 0; i < count; ++i)
        {
            const bool on = i == cur;
            g.setColour (on ? hue : C::track);
            g.fillRoundedRectangle (x0 + (float) i * (sw + gap), ty + (on ? 2.f : 3.5f), sw, on ? 6.f : 3.f, 1.5f);
        }
    }
    else
    {
        g.setColour (C::track); g.fillRoundedRectangle (x0, ty + 4.f, tw, 2.f, 1.f);
        if (stepsOn())
        {
            // the steps: a tick on each place the value can land
            const auto& d = synthParam (param);
            std::vector<float> at;
            if (param == P::Tune) for (int s = -24; s <= 24; ++s) at.push_back (d.toNorm ((float) s));
            else if (param == P::Ratio) for (float r : { 0.5f, 1.f, 1.5f, 2.f, 2.5f, 3.f, 3.5f, 4.f, 5.f, 6.f, 7.f, 8.f }) at.push_back (d.toNorm (r));
            else if (param == P::Position) { const int f = pr.tableNow().frames(); if (f > 1 && f <= 64) for (int i = 0; i < f; ++i) at.push_back ((float) i / (float) (f - 1)); }
            g.setColour (withA (accent, 0.55f));
            for (float u : at) g.fillRect (X (u) - 0.5f, ty + 7.5f, 1.f, 3.f);
        }
        // each source's band: from where it can take the value to where it can bring it (stacked)
        const float grow = (float) juce::jlimit (0.0, 1.0, (now - linkGrowAt) / 0.22);
        const float growE = 1.f - (1.f - grow) * (1.f - grow) * (1.f - grow);
        int k = 0;
        for (auto* l : mine)
        {
            const float a = X (n + l->lo), b = X (n + l->hi);
            const float lo = std::min (a, b), w = std::abs (b - a) * (k == (int) mine.size() - 1 ? growE : 1.f);
            const auto c = srcColour (l->src);
            const bool dimmed = hs >= 0 && hs != l->src;
            g.setColour (withA (c, l->bypass ? 0.15f : (dimmed ? 0.2f : (hs == l->src ? 0.8f : 0.45f))));
            g.fillRoundedRectangle (lo, ty + 3.f + (float) k * 3.f - (k > 0 ? 6.f : 0.f) - (k > 0 ? 0.f : 0.f), std::max (2.f, w), 3.f, 1.5f);
            if (++k >= 3) break;
        }
        // the value: filled from the start (or the middle, for both ways)
        const bool bip = param < P::NumSynth && synthParam (param).bipolar;
        const float xa = bip ? X (0.5f) : x0, xb = X (n);
        g.setColour (hue); g.fillRoundedRectangle (std::min (xa, xb), ty + 4.f, std::max (1.f, std::abs (xb - xa)), 2.f, 1.f);
        g.fillRoundedRectangle (xb - 1.f, ty, 2.f, 10.f, 1.f);
        // where the sources have it now (not per node: the ticks show those)
        float nowV = n; bool moving = false; juce::Colour nc = hue;
        for (auto* l : mine)
        {
            if (l->bypass || (srcKind (l->src) == SrcKind::Node && targetScope (param) != Scope::Global)) continue;
            if (! moving) nc = srcColour (l->src);
            nowV += l->apply (host.linkValue (*l));
            moving = true;
        }
        if (moving)
        {
            const float xn = X (nowV);
            g.setColour (withA (nc, 0.25f)); g.fillEllipse (xn - 6.f, ty - 1.f, 12.f, 12.f);
            g.setColour (nc); g.fillEllipse (xn - 3.f, ty + 2.f, 6.f, 6.f);
        }
    }
    // a tick per node, in its colour: what each node has right now
    const int nt = param < P::NumSynth ? nodeTargetOf (param) : -1;
    if (nt >= 0 && v.newest >= 0)
    {
        bool perNode = ! pr.lanes[(size_t) nt].isFlat();
        for (auto* l : mine) perNode = perNode || (srcKind (l->src) == SrcKind::Node && ! l->bypass);
        if (perNode)
        {
            const auto& vv = v.voices[(size_t) v.newest];
            for (int i = 0; i < vv.nodes; ++i)
            {
                const float x = X (v.lanes[(size_t) nt][(size_t) i]);
                g.setColour (withA (host.nodeColour (v.newest, i), 0.45f + 0.55f * vv.w[(size_t) i]));
                g.fillRect (x - 1.f, ty + 12.f, 2.f, 5.f);
            }
        }
    }
}

void Knob::paint (juce::Graphics& g)
{
    follow();
    if (bar) { paintBar (g); return; }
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
        if (srcKind (l.src) == SrcKind::Node && targetScope (param) != Scope::Global)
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
                        case Src::Rush: s = vv.rush[(size_t) i]; break;
                        case Src::Flight: s = vv.flight[(size_t) i]; break;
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
            const auto p = polar (c, ro, aOf (n + l.apply (host.linkValue (l))));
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
    follow();
    hover = true;
    auto h = param != base ? synthParam (param).help + ". right-click: keep it free" : help;
    const int cc = host.proc().ccFor (param);
    if (cc >= 0) h += "  (MIDI CC " + juce::String (cc) + ")";
    if (host.selectedSource() >= 0 && canLink (host.selectedSource(), targetScope (param)))
        h = juce::String ("drag to set how far ") + srcLabel (host.selectedSource()) + " moves " + label + ". shift: finer, alt: the other end";
    if (bar) { host.showHelpIn (h, accent); repaint(); }
    else host.showHelp (h);
}
void Knob::mouseExit (const juce::MouseEvent&) { hover = false; if (bar) repaint(); }

void Knob::mouseDown (const juce::MouseEvent& e)
{
    follow();
    if (onTouch) onTouch (param);
    if (e.mods.isPopupMenu()) { menu(); return; }
    dragStart = (float) e.getScreenY();
    dragStartX = (float) e.getScreenX();
    moved = false;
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
    if (e.getDistanceFromDragStart() > 2) moved = true;
    // a bar: sideways (or up and down), across its width for the whole range
    const float dy = bar ? ((float) e.getScreenX() - dragStartX) + (dragStart - (float) e.getScreenY()) : dragStart - (float) e.getScreenY();
    const float sens = bar ? (e.mods.isShiftDown() ? 0.2f : 1.f) / std::max (60.f, (float) getWidth() - 12.f)
                           : (e.mods.isShiftDown() ? 0.0012f : 0.0055f);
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
        nn = stepNorm (nn);
        if (param < P::NumSynth && synthParam (param).kind != PKind::Float)
        {
            const auto& d = synthParam (param);
            nn = d.toNorm (std::round (d.fromNorm (nn)));
        }
        prm->setValueNotifyingHost (nn);
    }
    repaint();
}

void Knob::mouseUp (const juce::MouseEvent& e)
{
    if (dragging) if (auto* prm = host.proc().param (param)) prm->endChangeGesture();
    const bool click = dragging && ! moved && ! e.mods.isPopupMenu();
    dragging = false; modDrag = false; modLink = -1;
    // a click on a choice (in a bar) opens its choices; on a switch, flips it
    if (bar && click && isChoice()) choiceMenu();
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
    if (stepsParam() >= 0)
        m.addItem (6, param == P::Tune ? "steps: whole semitones" : param == P::Ratio ? "steps: simple ratios (1, 1.5, 2, 3...)" : "steps: whole frames",
                   true, stepsOn());
    if (param == P::Fm) m.addItem (7, "the first fm (as sounds from before have it)", true, pr.value (P::FmFirst) > 0.5f);
    if ((param == P::Net || param == P::NetMode) && (int) pr.value (P::NetMode) == 0) m.addItem (8, "the first network fm (as sounds from before have it)", true, pr.value (P::NetFirst) > 0.5f);
    if ((param == P::Net || param == P::NetMode) && (int) pr.value (P::NetMode) == 1) m.addItem (9, "the first network ring (as sounds from before have it)", true, pr.value (P::RingFirst) > 0.5f);
    if ((param == P::Net || param == P::NetMode) && (int) pr.value (P::NetMode) == 2) m.addItem (10, "the first network drive (as sounds from before have it)", true, pr.value (P::DriveFirst) > 0.5f);
    const int cc = pr.ccFor (param);
    m.addSeparator();
    if (pr.learning.load() == param) m.addItem (4, "stop waiting for a controller");
    else m.addItem (3, "learn MIDI controller");
    if (cc >= 0) m.addItem (5, "forget MIDI CC " + juce::String (cc));
    // the one grid: keep this control free of it
    const int fp = freeParamOf (base);
    if (fp >= 0)
    {
        m.addSeparator();
        m.addItem (100, base == P::Trig ? "keep hits free of the grid (in time)" : "keep free of the grid (in time)", true, pr.value (fp) > 0.5f);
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
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, p, fp] (int r) {
        if (safe == nullptr || r == 0) return;
        auto& pr2 = safe->host.proc();
        if (r == 1) safe->typeValue();
        else if (r == 2) pr2.setNorm (p, safe->defaultNorm());
        else if (r == 3) pr2.learning.store (p);
        else if (r == 4) pr2.learning.store (-1);
        else if (r == 5) pr2.forgetCc (p);
        else if (r == 6 && safe->stepsParam() >= 0) { const int sp = safe->stepsParam(); pr2.setValue (sp, pr2.value (sp) > 0.5f ? 0.f : 1.f); safe->repaint(); }
        else if (r == 7) pr2.setFmFirst (pr2.value (P::FmFirst) < 0.5f);
        else if (r == 8) pr2.setNetFirst (pr2.value (P::NetFirst) < 0.5f);
        else if (r == 9) pr2.setValue (P::RingFirst, pr2.value (P::RingFirst) > 0.5f ? 0.f : 1.f);
        else if (r == 10) pr2.setValue (P::DriveFirst, pr2.value (P::DriveFirst) > 0.5f ? 0.f : 1.f);
        else if (r == 100 && fp >= 0) pr2.setValue (fp, pr2.value (fp) > 0.5f ? 0.f : 1.f);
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
                const bool place = p == P::SmpStart || p == P::SmpEnd || p == P::SmpLoopA || p == P::SmpLoopB;
                if (place && pr.sample != nullptr && ! t.contains ("%")) v = (float) ((t.containsIgnoreCase ("ms") ? 0.001 : 1.0) * (double) v / pr.sample->seconds());
                else v = parseTyped (p, t);
                pr.setValue (p, juce::jlimit (d.min, d.max, v));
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
