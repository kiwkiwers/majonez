#include "SoundViews.h"
#include "../engine/Wavetable.h"
#include <map>
#include <complex>

namespace mz::ui
{
float Canvas::liveNorm (int p) const
{
    auto& pr = host.proc();
    float n = pr.norm (p);
    for (const auto& l : pr.links)
        if (l.target == p && ! l.bypass && srcKind (l.src) != SrcKind::Node) n += l.apply (host.sourceValue (l.slot()));
    return clamp01 (n);
}

bool Canvas::linkedTo (int src, int p) const
{
    for (const auto& l : host.proc().links) if (l.src == src && l.target == p && ! l.bypass) return true;
    return false;
}

namespace
{
void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float w)
{
    g.setColour (withA (c, 0.07f)); g.strokePath (p, juce::PathStrokeType (w + 6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (withA (c, 0.14f)); g.strokePath (p, juce::PathStrokeType (w + 3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void dashedCircle (juce::Graphics& g, juce::Point<float> c, float r, float d1, float d2, float w)
{
    juce::Path p; p.addEllipse (c.x - r, c.y - r, r * 2.f, r * 2.f);
    juce::Path d;
    const float dashes[] = { d1, d2 };
    juce::PathStrokeType (w).createDashedStroke (d, p, dashes, 2);
    g.fillPath (d);
}
float real (int p, float n) { return synthParam (p).fromNorm (n); }
}

// ---------------------------------------------------------------- the field
FieldView::FieldView (UiHost& h)
    : Canvas (h, "the field: each dot is a node, in the colour of the note it plays; brighter, the more the Observer hears it. drag the Observer; scroll to change its reach")
{
    idle.init (7);
    trailNote.fill (-1);
    trailCount.fill (0);
    for (auto& a : hitAt) a.fill (-9.0);
    accent = C::gold;
}

bool FieldView::isInterestedInDragSource (const SourceDetails& d)
{
    const auto s = d.description.toString();
    return s.startsWith ("src:") && canLink (s.substring (4).getIntValue(), Scope::Voice);
}

void FieldView::itemDropped (const SourceDetails& d)
{
    dropHot = false;
    const int src = d.description.toString().substring (4).getIntValue();
    auto& pr = host.proc();
    const int a = pr.addLink (src, P::ObsX), b = pr.addLink (src, P::ObsY);
    // an lfo walks the Observer round in a circle: y runs a quarter cycle after x
    if (b >= 0 && src >= Src::Lfo1 && src <= Src::Lfo3) { pr.links[(size_t) b].quad = true; pr.linksChanged(); }
    if (a >= 0 || b >= 0) host.selectSource (src);
    host.showHelpIn (juce::String (srcLabel (src)) + " now moves the Observer" + (src >= Src::Lfo1 && src <= Src::Lfo3 ? " round in a circle" : ""), srcColour (src));
}

void FieldView::setObserver (juce::Point<float> p)
{
    auto& pr = host.proc();
    pr.param (P::ObsX)->setValueNotifyingHost (clamp01 (p.x / (float) getWidth()));
    pr.param (P::ObsY)->setValueNotifyingHost (clamp01 (p.y / (float) getHeight()));
}

void FieldView::mouseDown (const juce::MouseEvent& e)
{
    for (int k = 0; k < 3; ++k)
        if (modeBox[(size_t) k].contains (e.position))
        {
            if (onColourMode) onColourMode (k);
            static const char* say[] = { "colour by note: each node in the colour of the note it plays. neighbours on the circle of fifths look alike, so a chord's notes sit close and a clash stands apart",
                                         "colour by voice: which key each node belongs to, in the same colour as the key",
                                         "colour by level: how much you hear each node right now, quiet to loud" };
            host.showHelpIn (say[k], C::cream);
            return;
        }
    auto& pr = host.proc();
    // a send's marker (by place) before the Observer
    dragMark = markAt (e.position);
    if (dragMark >= 0)
    {
        const int px = dragMark == 0 ? P::MarkAX : P::MarkBX, py = dragMark == 0 ? P::MarkAY : P::MarkBY;
        pr.param (px)->beginChangeGesture(); pr.param (py)->beginChangeGesture();
        return;
    }
    // your path: drag anywhere to draw a new loop (its middle, the ring, moves the whole of it)
    if ((int) pr.value (P::ObsMove) == 7 && ! onPathMiddle (e.position))
    {
        drawing = true;
        stroke.assign (1, { e.position.x / (float) getWidth(), e.position.y / (float) getHeight() });
        return;
    }
    pr.param (P::ObsX)->beginChangeGesture(); pr.param (P::ObsY)->beginChangeGesture();
    grabbing = true;
    setObserver (e.position);
}
bool FieldView::onPathMiddle (juce::Point<float> p) const
{
    auto& pr = host.proc();
    return juce::Point<float> (pr.norm (P::ObsX) * (float) getWidth(), pr.norm (P::ObsY) * (float) getHeight()).getDistanceFrom (p) < 14.f;
}
int FieldView::markAt (juce::Point<float> p) const
{
    auto& pr = host.proc();
    for (int k = 1; k >= 0; --k)
    {
        if (pr.value (k == 0 ? P::PlaceA : P::PlaceB) < 0.5f) continue;
        const juce::Point<float> m (pr.value (k == 0 ? P::MarkAX : P::MarkBX) * (float) getWidth(), pr.value (k == 0 ? P::MarkAY : P::MarkBY) * (float) getHeight());
        if (m.getDistanceFrom (p) < 13.f) return k;
    }
    return -1;
}
void FieldView::mouseDrag (const juce::MouseEvent& e)
{
    mouse = e.position;
    if (dragMark >= 0)
    {
        auto& pr = host.proc();
        pr.param (dragMark == 0 ? P::MarkAX : P::MarkBX)->setValueNotifyingHost (clamp01 (e.position.x / (float) getWidth()));
        pr.param (dragMark == 0 ? P::MarkAY : P::MarkBY)->setValueNotifyingHost (clamp01 (e.position.y / (float) getHeight()));
        return;
    }
    if (drawing)
    {
        const juce::Point<float> q (e.position.x / (float) getWidth(), e.position.y / (float) getHeight());
        const auto last = stroke.back();
        if (std::hypot ((q.x - last.x) * (float) getWidth(), (q.y - last.y) * (float) getHeight()) > 3.f) stroke.push_back ({ clamp01 (q.x), clamp01 (q.y) });
        repaint();
        return;
    }
    if (grabbing) setObserver (e.position);
}
void FieldView::mouseUp (const juce::MouseEvent& e)
{
    if (drawing)
    {
        drawing = false;
        auto& pr = host.proc();
        float len = 0.f;
        for (size_t i = 1; i < stroke.size(); ++i) len += std::hypot ((stroke[i].x - stroke[i - 1].x) * (float) getWidth(), (stroke[i].y - stroke[i - 1].y) * (float) getHeight());
        pr.param (P::ObsX)->beginChangeGesture(); pr.param (P::ObsY)->beginChangeGesture();
        if (stroke.size() >= 6 && len > 40.f)
        {
            // a loop: the Observer goes round it, its middle where the knobs are
            juce::Point<float> middle;
            pr.engine.setObsPath (ObsPath::fromStroke (stroke, middle));
            pr.param (P::ObsX)->setValueNotifyingHost (clamp01 (middle.x));
            pr.param (P::ObsY)->setValueNotifyingHost (clamp01 (middle.y));
            host.showHelp ("the Observer goes round your path, at its pace (in time: a lap a step of the grid). draw again to change it");
        }
        else setObserver (e.position);       // (a click: the path's middle goes there)
        pr.param (P::ObsX)->endChangeGesture(); pr.param (P::ObsY)->endChangeGesture();
        stroke.clear();
        repaint();
        return;
    }
    if (dragMark >= 0)
    {
        auto& pr = host.proc();
        const int px = dragMark == 0 ? P::MarkAX : P::MarkBX, py = dragMark == 0 ? P::MarkAY : P::MarkBY;
        pr.param (px)->endChangeGesture(); pr.param (py)->endChangeGesture();
        dragMark = -1;
        return;
    }
    if (! grabbing) return;
    auto& pr = host.proc();
    pr.param (P::ObsX)->endChangeGesture(); pr.param (P::ObsY)->endChangeGesture();
    grabbing = false;
}
void FieldView::mouseMove (const juce::MouseEvent& e)
{
    mouse = e.position;
    const int mk = markAt (e.position);
    if (mk < 0 && (int) host.proc().value (P::ObsMove) == 7)
    {
        host.showHelpIn (onPathMiddle (e.position) ? juce::String ("the middle of your path: drag it to move the whole loop")
                                                   : juce::String ("your path: drag anywhere to draw a loop for the Observer to go round"), C::gold);
        return;
    }
    if (mk >= 0) { host.showHelpIn (juce::String ("send ") + (mk == 0 ? "A" : "B") + "'s marker: the send hears the nodes near it, each as much as it is close. drag it", pal().cyan); return; }
    for (int k = 0; k < 3; ++k)
        if (modeBox[(size_t) k].contains (e.position)) { host.showHelpIn ("colour the nodes by the note they play, the voice (key) they belong to, or how loud they are", C::cream); return; }
}
void FieldView::mouseExit (const juce::MouseEvent&) { mouse = { -1.f, -1.f }; }
void FieldView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    auto& pr = host.proc();
    const float d = (w.deltaY != 0.f ? w.deltaY : w.deltaX) > 0.f ? 0.02f : -0.02f;
    pr.setNorm (P::Reach, clamp01 (pr.norm (P::Reach) + d));
}

void FieldView::findCard()
{
    // the node nearest the pointer (newest voice first), within reach of a fingertip
    const auto& v = host.view();
    int bv = -1, bn = -1;
    float best = 14.f * 14.f;
    if (mouse.x >= 0.f && ! grabbing)
        for (int vi = 0; vi < kMaxVoices; ++vi)
        {
            const auto& vv = v.voices[(size_t) vi];
            if (vv.note < 0) continue;
            for (int i = 0; i < vv.nodes; ++i)
            {
                const auto p = toPx (vv.x[(size_t) i], vv.y[(size_t) i]);
                const float d = p.getDistanceSquaredFrom (mouse) - (vi == v.newest ? 20.f : 0.f);
                if (d < best) { best = d; bv = vi; bn = i; }
            }
        }
    if (bv != cardV || bn != cardN)
    {
        if (bv >= 0 && (cardV < 0 || bv != cardV || bn != cardN))
        {
            cardAt = host.now();
            const auto& vv = v.voices[(size_t) bv];
            const float pitch = (float) vv.note + vv.pitch[(size_t) bn];
            static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int r = (int) std::lround (pitch);
            host.showHelpIn ("node " + juce::String (bn + 1) + ": its colour is the note it plays (" + nn[(r % 12 + 12) % 12] + juce::String (r / 12 - 1)
                             + "); the brighter, the more the Observer hears it", host.nodeColour (bv, bn));
        }
        cardV = bv; cardN = bn;
    }
    if (cardV >= 0) cardNote = v.voices[(size_t) cardV].note;
}

void FieldView::tick()
{
    const double t = host.now();
    const float dt = (float) juce::jlimit (0.0, 0.1, t - lastT);
    lastT = t;
    auto& pr = host.proc();
    const auto& v = host.view();
    if (v.nVoices == 0)
    {
        // a quiet swarm keeps moving, so you see what the knobs do before you play
        idleTime += dt;
        std::array<float, kMaxNodes> sp, ch;
        sp.fill (pr.norm (P::Speed)); ch.fill (pr.norm (P::Chaos));
        SwarmStep st;
        st.b.shape = pr.value (P::Shape); st.b.scale = pr.value (P::Scale); st.b.warp = 0.f; st.b.open = pr.value (P::Bound) < 0.5f;
        st.b.spinA = pr.engine.synth.spinAngle(); st.b.t = idleTime;
        const bool mv = (int) pr.value (P::ObsMove) != 0;
        st.obsX = clamp01 (pr.norm (P::ObsX) + (mv ? pr.engine.synth.uiObsDX.load() : 0.f));
        st.obsY = clamp01 (pr.norm (P::ObsY) + (mv ? pr.engine.synth.uiObsDY.load() : 0.f));
        st.reach = pr.value (P::Reach);
        st.beamHalf = pr.value (P::Beam) > 0.005f ? pr.engine.synth.uiBeamHalf.load() : kPi; st.beamDir = pr.engine.synth.uiBeamDir.load();
        st.speed = sp.data(); st.chaos = ch.data(); st.dt = dt; st.time = idleTime;
        st.path = (int) pr.value (P::Path); st.orbit = pr.value (P::Orbit); st.scatter = pr.value (P::Scatter);
        st.gravity = pr.value (P::Gravity); st.repel = pr.value (P::Repel);
        st.strobe = pr.value (P::Strobe) < 0.01f ? 0.f : strobeSec (pr.value (P::Strobe));
        // (in small steps: the forces are stiff)
        const int sub = 4;
        st.dt = dt / (float) sub;
        for (int k = 0; k < sub; ++k) { idle.step (st, (int) pr.value (P::Nodes)); st.time += st.dt; }
        splitIdle (dt);
    }
    // ripples where nodes are hit (a hit flashes white, then rings out in the node's colour), when hits
    // do something: the trigger is on, or the hit source moves something; trails
    bool hitsShow = pr.value (P::Trig) > 0.5f;
    for (const auto& l : pr.links) hitsShow = hitsShow || (l.src == Src::Hit && ! l.bypass);
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const auto& vv = v.voices[(size_t) vi];
        if (vv.note < 0) { trailNote[(size_t) vi] = -1; continue; }
        if (trailNote[(size_t) vi] != vv.note) { trailNote[(size_t) vi] = vv.note; trailCount[(size_t) vi] = 0; lastHit[(size_t) vi].fill (0.f); hitAt[(size_t) vi].fill (-9.0); }
        const int head = trailCount[(size_t) vi] % 8;
        for (int i = 0; i < vv.nodes; ++i)
        {
            trail[(size_t) vi][(size_t) (head * kMaxNodes + i)] = toPx (vv.x[(size_t) i], vv.y[(size_t) i]);
            const float h = vv.hit[(size_t) i];
            if (h > 0.8f && lastHit[(size_t) vi][(size_t) i] < 0.5f && hitsShow)
            {
                const auto c = host.nodeColour (vi, i);
                hitAt[(size_t) vi][(size_t) i] = t;
                if (ripples.size() < 90) { const auto p = toPx (vv.x[(size_t) i], vv.y[(size_t) i]); ripples.push_back ({ p.x, p.y, t, c }); }
                if (hits.size() < 400) hits.push_back ({ t, c });
            }
            lastHit[(size_t) vi][(size_t) i] = h;
        }
        ++trailCount[(size_t) vi];
    }
    ripples.erase (std::remove_if (ripples.begin(), ripples.end(), [t] (const Ripple& r) { return t - r.t > 0.45; }), ripples.end());
    hits.erase (std::remove_if (hits.begin(), hits.end(), [t] (const HitMark& r) { return t - r.t > 4.0; }), hits.end());
    findCard();
    repaint();
}

// nothing playing: the quiet swarm splits as a note's would, so you see what refract does before you play (see Voice::splitNodes)
void FieldView::splitIdle (float dt)
{
    auto& pr = host.proc();
    auto& v = idleSplit;
    const int N = (int) pr.value (P::Nodes);
    const auto kind = (Refract) (int) pr.value (P::RefKind);
    v.refKind = pr.uses (P::Refr) ? (int) kind : -1;
    v.nodes = N; v.note = 60;
    if (v.refKind < 0) { v.split.fill (0.f); return; }
    const float dist = pr.value (P::RefDist), turn = pr.value (P::RefTurn), rate = turn < 0.02f ? 0.f : kTwoPi * turnHz (turn) * dt * (kind == Refract::Prism ? 0.45f : 1.f);
    const bool nearOnly = pr.value (P::RefNear) < 0.5f;
    const float sweep = pr.engine.synth.soapPhase();
    const auto& ln = pr.lanes[NT::Refr];
    for (size_t i = 0; i < (size_t) N; ++i)
    {
        const auto& nd = idle.n[i];
        const float want = clamp01 (pr.norm (P::Refr) + ln.offset[i]) * (nearOnly ? splitNear (kind == Refract::Soap ? 0.25f + 0.72f * nd.w : nd.w) : 1.f);
        v.split[i] += (want - v.split[i]) * std::min (1.f, dt * 12.f);
        auto& psi = idlePsi[i];
        if (psi == 0.f) psi = nd.phase0 * kTwoPi + 0.001f;
        psi = std::fmod (psi + rate * (0.65f + 0.7f * std::fmod (nd.phase0 * 7.3f, 1.f)) * (i % 2 == 0 ? 1.f : -1.f), 1000.f * kTwoPi);
        const float D = kind == Refract::Soap ? 0.f : dist * v.split[i];
        v.tx[i] = nd.sx + D * std::cos (psi); v.ty[i] = nd.sy + D * std::sin (psi);
        const float q = std::cos (1.7f * psi + nd.phase0 * 40.f + 1.3f * nd.od);
        v.glow[i] = kind == Refract::Soap ? 0.5f + 0.5f * std::sin (kTwoPi * sweep + 0.45f * (2.f * std::fmod (nd.phase0 * 13.f, 1.f) - 1.f)) : kind == Refract::Pool ? 0.05f / (0.05f + q * q) : 0.6f;
        v.tpitch[i] = 0.f;
        for (int j = 0; j < kGlints; ++j)
        {
            const float d = dist * v.split[i] * (0.47f + 0.4f * (float) j), a = psi + 0.55f * (float) j;
            v.gx[(size_t) j][i] = nd.sx + d * std::cos (a); v.gy[(size_t) j][i] = nd.sy + d * std::sin (a);
            v.glint[(size_t) j][i] = v.split[i] * 0.8f;
        }
    }
}

// a split node: what its twin is made of, where it is, and how bright. In the colour of what it sounds
void FieldView::drawSplit (juce::Graphics& g, int voice, const VoiceView& vv, int i, juce::Point<float> p, juce::Colour hue, float level, bool isIdle)
{
    const float a = vv.split[(size_t) i];
    const float dim = isIdle ? 0.7f : 1.f;
    if (isIdle) hue = C::quiet;
    // (hundreds of nodes at once: each drawn with less, so the window stays quick)
    const bool crowded = splitsShown > 130;
    const auto kind = (Refract) vv.refKind;
    const auto q = toPx (vv.tx[(size_t) i], vv.ty[(size_t) i]);
    const float glow = clamp01 (vv.glow[(size_t) i]);
    // (its own note's colour, where the nodes wear their notes')
    const auto own = isIdle || host.colourMode() != 0 ? hue : noteColour ((int) std::lround ((float) vv.note + vv.tpitch[(size_t) i]));
    const auto star = [&] (juce::Point<float> c, float len, juce::Colour col, float alpha)
    {
        g.setColour (withA (col, alpha));
        g.drawLine (c.x - len, c.y, c.x + len, c.y, 0.9f); g.drawLine (c.x, c.y - len, c.x, c.y + len, 0.9f);
        if (crowded) return;
        const float d = len * 0.42f;
        g.drawLine (c.x - d, c.y - d, c.x + d, c.y + d, 0.8f); g.drawLine (c.x - d, c.y + d, c.x + d, c.y - d, 0.8f);
    };
    const auto dot = [&] (juce::Point<float> c, float r, juce::Colour col, float alpha) { g.setColour (withA (col, alpha)); g.fillEllipse (c.x - r, c.y - r, r * 2.f, r * 2.f); };
    if (a <= 0.004f && kind != Refract::Mirrors) return;
    switch (kind)
    {
        case Refract::Pool:
        {
            // a point of light on the bottom of a pool: faint, then it gathers and flares, and a ripple leaves it
            const float k = a * level * dim;
            g.setColour (withA (hue, 0.13f * k)); g.drawLine (p.x, p.y, q.x, q.y, 1.f);
            const float ring = 3.f + 15.f * (1.f - glow);
            g.setColour (withA (own, 0.38f * k * glow)); g.drawEllipse (q.x - ring, q.y - ring, ring * 2.f, ring * 2.f, 1.f);
            if (glow > 0.12f || ! crowded) dot (q, 2.5f + 6.5f * glow, own, 0.20f * k * glow);
            if (glow > 0.12f) star (q, 3.f + 10.f * glow * a, own, 0.75f * k * glow);
            dot (q, 1.2f + 1.5f * glow, mixC (own, juce::Colours::white, 0.6f * glow), k * (0.35f + 0.65f * glow));
            break;
        }
        case Refract::Stones:
        {
            // a small gem of its own cut, in the colour of its note
            const float k = level * dim * std::min (1.f, 2.f * a), r = 2.5f + 4.f * a * (0.75f + 0.4f * glow);
            g.setColour (withA (hue, 0.24f * k)); g.drawLine (p.x, p.y, q.x, q.y, 1.f);
            juce::Path gem;
            const int stone = (int) host.proc().value (P::Stone);
            if (stone == 0) { gem.startNewSubPath (0.f, -1.25f); for (auto c : { juce::Point<float> (0.72f, -0.55f), { 0.72f, 0.55f }, { 0.f, 1.25f }, { -0.72f, 0.55f }, { -0.72f, -0.55f } }) gem.lineTo (c); gem.closeSubPath(); }
            else if (stone == 1) { gem.startNewSubPath (0.f, -1.3f); gem.cubicTo (0.25f, -0.6f, 0.85f, -0.15f, 0.85f, 0.35f); gem.cubicTo (0.85f, 0.85f, 0.45f, 1.1f, 0.f, 1.1f); gem.cubicTo (-0.45f, 1.1f, -0.85f, 0.85f, -0.85f, 0.35f); gem.cubicTo (-0.85f, -0.15f, -0.25f, -0.6f, 0.f, -1.3f); gem.closeSubPath(); }
            else if (stone == 2) gem.addTriangle (0.f, -1.15f, 1.05f, 0.75f, -1.05f, 0.75f);
            else { gem.startNewSubPath (-0.6f, -0.8f); for (auto c : { juce::Point<float> (0.6f, -0.8f), { 1.15f, -0.2f }, { 0.f, 1.2f }, { -1.15f, -0.2f } }) gem.lineTo (c); gem.closeSubPath(); }
            gem.applyTransform (juce::AffineTransform::scale (r).translated (q.x, q.y));
            g.setColour (withA (own, k * (0.16f + 0.5f * glow))); g.fillPath (gem);
            g.setColour (withA (own, k * (0.55f + 0.45f * glow))); g.strokePath (gem, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
            break;
        }
        case Refract::Soap:
        {
            // a film round the node, its colours turning as the sweep goes through the overtones
            const float k = a * level * dim * (0.35f + 0.65f * vv.w[(size_t) i]), r = 5.f + 4.5f * a + 1.5f * glow;
            const float u = 0.08f + 0.62f * glow, turn = 0.6f * (float) host.now() + (float) i;
            const juce::Point<float> d (std::cos (turn) * r, std::sin (turn) * r);
            juce::ColourGradient cg (withA (rainbow (u), 0.95f * k), p.x - d.x, p.y - d.y, withA (rainbow (u + 0.3f), 0.95f * k), p.x + d.x, p.y + d.y, false);
            g.setGradientFill (cg); g.drawEllipse (p.x - r, p.y - r, r * 2.f, r * 2.f, 1.6f);
            dot (p, r, rainbow (u), 0.09f * k);
            break;
        }
        case Refract::Prism:
        {
            // the light spread between the two halves: warm where the low one stays, violet where the high one leaves
            const float k = a * level * dim, len = p.getDistanceFrom (q);
            if (len > 1.f)
            {
                const juce::Point<float> n ((p.y - q.y) / len, (q.x - p.x) / len);
                const int rays = crowded ? 3 : 6;
                for (int j = 0; j < rays; ++j)
                {
                    const float wide01 = 5.f / (float) (rays - 1), off = ((float) j * wide01 - 2.5f) * (0.5f + 3.2f * a);
                    juce::Path ray;
                    const auto far = q + n * off, wide = n * (1.6f * a + 0.2f) * wide01;
                    ray.addTriangle (p.x, p.y, far.x - wide.x, far.y - wide.y, far.x + wide.x, far.y + wide.y);
                    const auto c = rainbow ((float) j / (float) (rays - 1));
                    if (crowded) g.setColour (withA (c, 0.26f * k));
                    else g.setGradientFill (juce::ColourGradient (withA (c, 0.55f * k), p, withA (c, 0.10f * k), q, false));
                    g.fillPath (ray);
                }
            }
            dot (p, 3.f + 3.5f * a, C::amber, 0.22f * k);
            const float r = 1.6f + 1.3f * glow;
            dot (q, r * 2.6f, rainbow (0.72f), 0.20f * k * glow);
            dot (q, r, mixC (hue, juce::Colour (0xffD6E4FF), 0.65f), k * (0.45f + 0.55f * glow));
            break;
        }
        case Refract::Mirrors:
        {
            // a trail of ever smaller copies, each as bright as it sounds
            auto last = p;
            for (int j = 0; j < kGlints; ++j)
            {
                const float lit = clamp01 (vv.glint[(size_t) j][(size_t) i]) * level * dim;
                if (lit < 0.01f) continue;
                const auto c = toPx (vv.gx[(size_t) j][(size_t) i], vv.gy[(size_t) j][(size_t) i]);
                if (! crowded) { g.setColour (withA (hue, 0.12f * lit)); g.drawLine (last.x, last.y, c.x, c.y, 0.8f); }
                last = c;
                const auto col = mixC (own, juce::Colours::white, 0.35f + 0.12f * (float) j);
                const float r = 2.3f - 0.35f * (float) j;
                if (! crowded) dot (c, r * 2.2f, own, 0.14f * lit);
                if (lit > (crowded ? 0.6f : 0.45f)) star (c, (2.5f + 6.f * (lit - 0.45f)) * (1.1f - 0.1f * (float) j), col, 0.9f * (lit - 0.35f));
                dot (c, r, col, std::min (1.f, 0.2f + lit));
            }
            break;
        }
    }
    juce::ignoreUnused (voice);
}

void FieldView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight(), cx = w * 0.5f, cy = h * 0.5f;
    const float R = kR();
    const double t = host.now();
    const int mode = host.colourMode();
    juce::Path clip; clip.addRoundedRectangle (getLocalBounds().toFloat(), 16.f);
    g.reduceClipRegion (clip);
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! bg.isValid() || std::abs (sc - bgScale) > 0.01f || bg.getWidth() != std::max (1, (int) (w * sc)) || bg.getHeight() != std::max (1, (int) (h * sc)))
    {
        bgScale = sc;
        bg = juce::Image (juce::Image::ARGB, std::max (1, (int) (w * sc)), std::max (1, (int) (h * sc)), true, juce::SoftwareImageType());
        juce::Graphics q (bg);
        q.addTransform (juce::AffineTransform::scale (sc));
        q.setColour (C::field); q.fillRect (0.f, 0.f, w, h);
        q.setColour (withA (C::sub, 0.028f));
        for (float r = 40.f; r < w; r += 40.f) q.drawEllipse (cx - r, cy - r, r * 2.f, r * 2.f, 1.f);
        grain (q, { 0.f, 0.f, w, h }, 0.35f);
    }
    g.drawImage (bg, getLocalBounds().toFloat());

    // the Observer's glow: what it hears (moving on its own: from where the knobs put it; a beam: only that way)
    const bool moving = (int) pr.value (P::ObsMove) != 0;
    const float bxp = liveNorm (P::ObsX) * w, byp = liveNorm (P::ObsY) * h;
    const float ox = bxp + (moving ? pr.engine.synth.uiObsDX.load (std::memory_order_relaxed) * w : 0.f);
    const float oy = byp + (moving ? pr.engine.synth.uiObsDY.load (std::memory_order_relaxed) * h : 0.f);
    const float reach = 18.f + real (P::Reach, liveNorm (P::Reach)) * R * 1.4f;
    const bool beamOn = pr.value (P::Beam) > 0.005f;
    {
        juce::ColourGradient rg (withA (C::amber, 0.20f), ox, oy, withA (C::amber, 0.f), ox + reach, oy, true);
        rg.addColour (0.55, withA (C::amber, 0.07f));
        g.setGradientFill (rg);
        if (! beamOn) g.fillEllipse (ox - reach, oy - reach, reach * 2.f, reach * 2.f);
        else
        {
            const float half = pr.engine.synth.uiBeamHalf.load (std::memory_order_relaxed), dir = pr.engine.synth.uiBeamDir.load (std::memory_order_relaxed);
            const float a0 = dir - half + juce::MathConstants<float>::halfPi, a1 = dir + half + juce::MathConstants<float>::halfPi;
            juce::Path pie;
            pie.addPieSegment (ox - reach, oy - reach, reach * 2.f, reach * 2.f, a0, a1, 0.f);
            g.fillPath (pie);
            const float core = reach * 0.16f;
            g.fillEllipse (ox - core, oy - core, core * 2.f, core * 2.f);
            g.setColour (withA (C::amber, 0.22f));
            for (float a : { dir - half, dir + half })
                g.drawLine (ox + std::cos (a) * core, oy + std::sin (a) * core, ox + std::cos (a) * reach, oy + std::sin (a) * reach, 1.f);
        }
    }
    if (moving)
    {
        // where the knobs put it: what it wanders round, orbits, keeps away from (the middle of your path)
        g.setColour (withA (C::gold, 0.4f));
        g.drawEllipse (bxp - 4.5f, byp - 4.5f, 9.f, 9.f, 1.f);
    }
    if ((int) pr.value (P::ObsMove) == 7)
    {
        // your path, round its middle; a new one as you draw it
        const auto path = pr.engine.obsPathNow();
        juce::Path lp;
        for (int i = 0; i <= ObsPath::kPoints; ++i)
        {
            const int k = i % ObsPath::kPoints;
            const float x = bxp + path.x[(size_t) k] * w, y = byp + path.y[(size_t) k] * h;
            if (i == 0) lp.startNewSubPath (x, y); else lp.lineTo (x, y);
        }
        const float dash[] = { 3.f, 5.f };
        juce::Path dashed;
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, lp, dash, 2);
        g.setColour (withA (C::gold, drawing ? 0.15f : 0.45f)); g.fillPath (dashed);
        if (drawing && stroke.size() > 1)
        {
            juce::Path sp;
            sp.startNewSubPath (stroke[0].x * w, stroke[0].y * h);
            for (size_t i = 1; i < stroke.size(); ++i) sp.lineTo (stroke[i].x * w, stroke[i].y * h);
            g.setColour (withA (C::cream, 0.85f)); g.strokePath (sp, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    // the Boundary (as the newest voice sees it, or as the knobs say)
    SwarmShape b;
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        b.shape = vv.shape; b.scale = vv.scale; b.warp = vv.warp; b.spinA = vv.spinA; b.t = vv.warpT; b.open = vv.open;
    }
    else { b.shape = pr.value (P::Shape); b.scale = pr.value (P::Scale); b.warp = 0.f; b.spinA = pr.engine.synth.spinAngle(); b.t = idleTime; b.open = pr.value (P::Bound) < 0.5f; }
    juce::Path bp;
    for (int i = 0; i <= 160; ++i)
    {
        const float a = (float) i / 160.f * kTwoPi, r = b.radius (a) * R;
        const float x = cx + std::cos (a) * r, y = cy + std::sin (a) * r;
        if (i == 0) bp.startNewSubPath (x, y); else bp.lineTo (x, y);
    }
    bp.closeSubPath();
    if (! b.open)
    {
        g.setColour (withA (C::gold, 0.025f)); g.fillPath (bp);
        g.setColour (withA (C::gold, 0.75f)); g.strokePath (bp, juce::PathStrokeType (1.4f));
    }

    const int hitsFrom = (int) pr.value (P::Trig);
    const bool trig = hitsFrom > 0;
    if (hitsFrom == 2)
    {
        // the rhythm lanes: a ring each around the Observer (its band: nearest inside, farthest outside), a dot per
        // step, the one playing bright
        const auto rl = pr.engine.rhythmNow();
        for (int l = 0; l < 4; ++l)
        {
            const auto& ln = rl.lane[(size_t) l];
            if (! ln.on) continue;
            const float rr = ln.band == 0 ? reach * 1.12f : reach * (0.22f + 0.24f * (float) (ln.band - 1));
            const int now = pr.engine.synth.uiLaneStep[(size_t) l].load();
            g.setColour (withA (sectionHue (STrigger), 0.16f));
            g.drawEllipse (ox - rr, oy - rr, rr * 2.f, rr * 2.f, 1.f);
            for (int i = 0; i < ln.steps; ++i)
            {
                const float a = -juce::MathConstants<float>::halfPi + kTwoPi * (float) i / (float) ln.steps;
                const float x = ox + std::cos (a) * rr, y = oy + std::sin (a) * rr;
                const uint8_t st = ln.at (i);
                const bool on = i == now;
                const float d = st == 2 ? 5.f : (st == 1 ? 3.6f : 2.f);
                g.setColour (withA (on ? C::cream : sectionHue (STrigger), on ? 0.95f : (st > 0 ? 0.6f : 0.2f)));
                g.fillEllipse (x - d * 0.5f, y - d * 0.5f, d, d);
            }
        }
    }
    // gravity: rings drawn in towards the Observer (or pushed out from it)
    {
        const float gv = real (P::Gravity, liveNorm (P::Gravity));
        if (std::abs (gv) > 0.02f)
            for (int k = 0; k < 3; ++k)
            {
                float ph = (float) std::fmod (t * 0.45 + k / 3.0, 1.0);
                if (gv > 0.f) ph = 1.f - ph;
                const float rr = 14.f + ph * 70.f;
                g.setColour (withA (gv > 0.f ? C::amber : Pl.sky, std::abs (gv) * 0.22f * std::sin (ph * kPi)));
                g.drawEllipse (ox - rr, oy - rr, rr * 2.f, rr * 2.f, 1.f);
            }
    }
    for (const auto& r : ripples)
    {
        const float k = (float) ((t - r.t) / 0.45);
        const float e = 1.f - (1.f - k) * (1.f - k) * (1.f - k);
        const float rad = 4.f + e * 13.f;
        g.setColour (withA (r.c, 0.15f * (1.f - k))); g.drawEllipse (r.x - rad, r.y - rad, rad * 2.f, rad * 2.f, 3.f);
        g.setColour (withA (r.c, 0.8f * (1.f - k))); g.drawEllipse (r.x - rad, r.y - rad, rad * 2.f, rad * 2.f, 1.2f);
    }

    // the swarms: hue is the note (or voice, or level); brightness how much you hear it; white a hit
    const float net = liveNorm (P::Net);
    const int netMode = (int) pr.value (P::NetMode);
    const juce::Colour netCol = netMode == 1 ? Pl.cyan : (netMode == 2 ? Pl.coral : (netMode == 3 ? Pl.mint : C::cream));
    auto drawSwarm = [&] (int vi, const float* xs, const float* ys, const float* ws, const float* hitsV, const float* there, int N, float ampAll, bool isIdle, const VoiceView& vv)
    {
        if (net > 0.01f && ! isIdle)
        {
            for (int i = 0; i < N; ++i)
            {
                int best = -1; float bd = 1e9f;
                for (int j = 0; j < N; ++j)
                {
                    if (j == i) continue;
                    const float dd = (xs[i] - xs[j]) * (xs[i] - xs[j]) + (ys[i] - ys[j]) * (ys[i] - ys[j]);
                    if (dd < bd) { bd = dd; best = j; }
                }
                if (best < 0) continue;
                const float amp = there != nullptr ? ampAll * std::sqrt (there[i] * there[best]) : ampAll;
                const float fl = 0.6f + 0.4f * std::sin ((float) t * 23.f + (float) i * 1.7f);
                const auto a = toPx (xs[i], ys[i]), c2 = toPx (xs[best], ys[best]);
                if (netMode == 3)
                {
                    // pull: a bond that shows as they come close, steady once they are in tune
                    const float held = pullAt (std::sqrt (bd), net);
                    if (held < 0.02f) continue;
                    g.setColour (withA (netCol, held * 0.6f * amp)); g.drawLine (a.x, a.y, c2.x, c2.y, 1.f + 1.2f * held);
                    continue;
                }
                g.setColour (withA (netCol, net * 0.35f * amp * fl));
                g.drawLine (a.x, a.y, c2.x, c2.y, 1.f);
            }
        }
        for (int i = 0; i < N; ++i)
        {
            // (a node that hasn't come in yet, or has died away, is only a faint dot)
            const float here = there != nullptr ? std::sqrt (clamp01 (there[i])) : 1.f, amp = ampAll * here;
            const float wv = ws[i];
            const float lvl = isIdle ? 0.f : (trig ? amp * (0.25f + 0.75f * (hitsV != nullptr ? hitsV[i] : 0.f)) : amp);
            const float flash = isIdle ? 0.f : (float) juce::jlimit (0.0, 1.0, 1.0 - (t - hitAt[(size_t) vi][(size_t) i]) / 0.3);
            const juce::Colour hue = isIdle ? C::dim : host.nodeColour (vi, i);
            const float heard = isIdle ? 0.f : wv * lvl;
            juce::Colour body = mode == 2 || isIdle ? hue : mixC (C::dim, hue, 0.35f + 0.65f * std::min (1.f, heard + 0.25f * lvl));
            body = mixC (body, juce::Colours::white, flash * 0.8f);
            const auto p = toPx (xs[i], ys[i]);
            if (! isIdle && trailCount[(size_t) vi] > 2)
            {
                const int cnt = std::min (8, trailCount[(size_t) vi]);
                const int head = (trailCount[(size_t) vi] - 1) % 8;
                juce::Path tp;
                tp.startNewSubPath (p);
                for (int k = 1; k < cnt; ++k) tp.lineTo (trail[(size_t) vi][(size_t) (((head - k + 8) % 8) * kMaxNodes + i)]);
                g.setColour (withA (hue, 0.14f * lvl));
                g.strokePath (tp, juce::PathStrokeType (1.2f));
            }
            if (vv.refKind >= 0) drawSplit (g, vi, vv, i, p, hue, isIdle ? 1.f : lvl, isIdle);
            const float rad = isIdle ? 1.6f : 2.4f + 1.8f * heard + 1.5f * flash;
            if (! isIdle && (heard > 0.25f || flash > 0.f))
            {
                const float gr = rad * (2.2f + 1.6f * heard);
                g.setColour (withA (hue, 0.16f * std::max (heard, flash)));
                g.fillEllipse (p.x - gr, p.y - gr, gr * 2.f, gr * 2.f);
            }
            g.setColour (withA (body, isIdle ? 0.6f : (0.55f + 0.45f * std::max (lvl, flash)) * (0.35f + 0.65f * here)));
            g.fillEllipse (p.x - rad, p.y - rad, rad * 2.f, rad * 2.f);
        }
    };
    splitsShown = 0;
    for (const auto& vv : v.voices) if (vv.note >= 0 && vv.refKind >= 0) for (int i = 0; i < vv.nodes; ++i) splitsShown += vv.split[(size_t) i] > 0.004f;
    if (v.nVoices == 0)
    {
        const int N = (int) pr.value (P::Nodes);
        float xs[kMaxNodes], ys[kMaxNodes], ws[kMaxNodes];
        for (int i = 0; i < N; ++i) { xs[i] = idle.n[(size_t) i].sx; ys[i] = idle.n[(size_t) i].sy; ws[i] = idle.n[(size_t) i].w; }
        drawSwarm (0, xs, ys, ws, nullptr, nullptr, N, 0.2f, true, idleSplit);
    }
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const auto& vv = v.voices[(size_t) vi];
        if (vv.note < 0) continue;
        drawSwarm (vi, vv.x.data(), vv.y.data(), vv.w.data(), vv.hit.data(), vv.alive.data(), vv.nodes, std::min (1.f, vv.amp * 1.2f), false, vv);
    }
    // the node the lane points at
    if (highlight >= 0 && v.newest >= 0 && highlight < v.voices[(size_t) v.newest].nodes)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        const auto p = toPx (vv.x[(size_t) highlight], vv.y[(size_t) highlight]);
        g.setColour (withA (C::cream, 0.85f)); g.drawEllipse (p.x - 7.f, p.y - 7.f, 14.f, 14.f, 1.4f);
        g.setFont (mono (9.f, 500)); g.drawSingleLineText (juce::String (highlight + 1), juce::roundToInt (p.x + 9.f), juce::roundToInt (p.y - 6.f));
    }
    else if (highlight >= 0 && v.nVoices == 0 && highlight < (int) pr.value (P::Nodes))
    {
        const auto p = toPx (idle.n[(size_t) highlight].sx, idle.n[(size_t) highlight].sy);
        g.setColour (withA (C::cream, 0.6f)); g.drawEllipse (p.x - 7.f, p.y - 7.f, 14.f, 14.f, 1.2f);
    }
    // sends by place: each send's marker, and how far it hears
    for (int k = 0; k < 2; ++k)
    {
        if (pr.value (k == 0 ? P::PlaceA : P::PlaceB) < 0.5f) continue;
        const float mx = pr.value (k == 0 ? P::MarkAX : P::MarkBX) * w, my = pr.value (k == 0 ? P::MarkAY : P::MarkBY) * h;
        const float rr = kPlaceReach * R;
        juce::ColourGradient cg (withA (pal().cyan, 0.07f), mx, my, withA (pal().cyan, 0.f), mx + rr, my, true);
        g.setGradientFill (cg); g.fillEllipse (mx - rr, my - rr, rr * 2.f, rr * 2.f);
        g.setColour (withA (pal().cyan, 0.18f)); dashedCircle (g, { mx, my }, rr, 2.f, 6.f, 1.f);
        const bool hot = dragMark == k || markAt (mouse) == k;
        g.setColour (withA (C::field, 0.85f)); g.fillEllipse (mx - 9.f, my - 9.f, 18.f, 18.f);
        g.setColour (withA (pal().cyan, hot ? 1.f : 0.8f)); g.drawEllipse (mx - 9.f, my - 9.f, 18.f, 18.f, hot ? 1.8f : 1.3f);
        g.setFont (sans (10.f, 600)); g.drawText (k == 0 ? "A" : "B", juce::Rectangle<float> (mx - 9.f, my - 9.f, 18.f, 18.f), juce::Justification::centred, false);
    }
    // the Observer
    {
        const float og = grabbing || dropHot ? 1.f : 0.f;
        if (dropHot)
        {
            g.setColour (withA (C::cream, 0.5f + 0.3f * std::sin ((float) t * 8.f)));
            g.drawEllipse (ox - 16.f, oy - 16.f, 32.f, 32.f, 1.5f);
        }
        g.setColour (withA (C::gold, 0.12f)); g.fillEllipse (ox - 16.f, oy - 16.f, 32.f, 32.f);
        g.setColour (withA (C::gold, 0.25f)); g.fillEllipse (ox - 11.f - og * 2.f, oy - 11.f - og * 2.f, 22.f + og * 4.f, 22.f + og * 4.f);
        g.setColour (C::cream); g.fillEllipse (ox - 7.f, oy - 7.f, 14.f, 14.f);
    }
    // the card: the node under the pointer, what it is doing right now
    if (cardV >= 0 && cardN >= 0 && v.voices[(size_t) cardV].note >= 0 && cardN < v.voices[(size_t) cardV].nodes)
    {
        const auto& vv = v.voices[(size_t) cardV];
        const float a = (float) juce::jlimit (0.0, 1.0, (t - cardAt) / 0.18), e = 1.f - (1.f - a) * (1.f - a) * (1.f - a);
        const auto p = toPx (vv.x[(size_t) cardN], vv.y[(size_t) cardN]);
        const float cw = 176.f, ch = 78.f;
        const float bx = juce::jlimit (8.f, w - cw - 8.f, p.x + 18.f), by = juce::jlimit (36.f, h - ch - 8.f, p.y - ch - 18.f) + 8.f * (1.f - e);
        const auto nc = host.nodeColour (cardV, cardN);
        g.setColour (withA (C::cream, 0.5f * e)); g.drawLine (p.x, p.y, bx + 10.f, by + ch - 4.f, 1.f);
        g.setColour (withA (nc, e)); g.drawEllipse (p.x - 6.f, p.y - 6.f, 12.f, 12.f, 1.4f);
        g.setColour (withA (C::card, 0.94f * e)); g.fillRoundedRectangle (bx, by, cw, ch, 10.f);
        g.setColour (withA (C::sub, 0.18f * e)); g.drawRoundedRectangle (bx + 0.5f, by + 0.5f, cw - 1.f, ch - 1.f, 10.f, 1.f);
        static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const float pitch = (float) vv.note + vv.pitch[(size_t) cardN];
        const int r = (int) std::lround (pitch);
        const int cents = (int) std::lround ((pitch - (float) r) * 100.f);
        const juce::String chip = juce::String (nn[(r % 12 + 12) % 12]) + juce::String (r / 12 - 1) + " " + (cents >= 0 ? "+" : "") + juce::String (cents) + " ct";
        g.setFont (sans (11.f, 400)); g.setColour (withA (C::sub, e));
        g.drawText ("node " + juce::String (cardN + 1), juce::Rectangle<float> (bx + 12.f, by + 9.f, 80.f, 14.f), juce::Justification::centredLeft, false);
        const float chw = juce::GlyphArrangement::getStringWidth (mono (10.5f, 500), chip) + 12.f;
        g.setColour (withA (nc, e)); g.fillRoundedRectangle (bx + cw - 12.f - chw, by + 8.f, chw, 16.f, 5.f);
        g.setFont (mono (10.5f, 500)); g.setColour (withA (C::field, e));
        g.drawText (chip, juce::Rectangle<float> (bx + cw - 12.f - chw, by + 8.f, chw, 16.f), juce::Justification::centred, false);
        auto row = [&] (int k, int section, const juce::String& name, const juce::String& val, float barV) {
            const float y = by + 32.f + (float) k * 14.f;
            g.setColour (withA (sectionHue (section), e)); g.fillEllipse (bx + 12.f, y + 4.f, 6.f, 6.f);
            g.setFont (sans (10.5f, 400)); g.setColour (withA (C::quiet, e));
            g.drawText (name, juce::Rectangle<float> (bx + 24.f, y, 60.f, 14.f), juce::Justification::centredLeft, false);
            if (barV >= 0.f)
            {
                g.setColour (withA (C::track, e)); g.fillRoundedRectangle (bx + 84.f, y + 5.5f, 40.f, 3.f, 1.5f);
                g.setColour (withA (sectionHue (section), e)); g.fillRoundedRectangle (bx + 84.f, y + 5.5f, 40.f * clamp01 (barV), 3.f, 1.5f);
            }
            g.setFont (mono (10.5f, 400)); g.setColour (withA (C::cream, e));
            g.drawText (val, juce::Rectangle<float> (bx + 84.f, y, cw - 96.f, 14.f), juce::Justification::centredRight, false);
        };
        const float heard = vv.w[(size_t) cardN];
        row (0, SField, "heard", juce::String (juce::roundToInt (heard * 100.f)) + "%", heard);
        const float hz = cutoffHz (vv.cut[(size_t) cardN]);
        row (1, SFilter, "cutoff", hz >= 1000.f ? juce::String (hz / 1000.f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz", -1.f);
        auto wave = pr.frameName (vv.pos[(size_t) cardN]);
        if (wave.length() > 16) wave = wave.substring (0, 15) + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6"));
        row (2, STimbre, "wave", wave, -1.f);
    }
    // the legend (which colours are in play), the "colour by" switch, the key
    {
        static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        float x = 18.f;
        g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
        const juce::String title = mode == 0 ? "notes" : (mode == 1 ? "voices" : juce::String (juce::CharPointer_UTF8 ("quiet \xe2\x86\x92 loud")));
        const float tw = juce::GlyphArrangement::getStringWidth (sans (11.f, 400), title);
        g.drawText (title, juce::Rectangle<float> (x, 12.f, tw + 2.f, 16.f), juce::Justification::centredLeft, false);
        x += tw + 8.f;
        auto chip = [&] (const juce::String& s, juce::Colour c) {
            const float cw = juce::GlyphArrangement::getStringWidth (mono (10.5f, 500), s) + 12.f;
            g.setColour (c); g.fillRoundedRectangle (x, 12.f, cw, 16.f, 5.f);
            g.setFont (mono (10.5f, 500)); g.setColour (C::field);
            g.drawText (s, juce::Rectangle<float> (x, 12.f, cw, 16.f), juce::Justification::centred, false);
            x += cw + 5.f;
        };
        if (mode == 0)
        {
            std::array<bool, 12> seen {};
            int count = 0;
            for (int vi = 0; vi < kMaxVoices && count < 10; ++vi)
            {
                const auto& vv = v.voices[(size_t) vi];
                if (vv.note < 0) continue;
                for (int i = 0; i < vv.nodes && count < 10; ++i)
                {
                    const int pc = (((int) std::lround ((float) vv.note + vv.pitch[(size_t) i])) % 12 + 12) % 12;
                    if (! seen[(size_t) pc]) { seen[(size_t) pc] = true; ++count; }
                }
            }
            // in circle-of-fifths order, the way the colours run
            for (int k = 0; k < 12; ++k) { const int pc = (k * 7) % 12; if (seen[(size_t) pc]) chip (nn[pc], noteColour (pc)); }
        }
        else if (mode == 1)
        {
            for (int vi = 0; vi < kMaxVoices; ++vi)
            {
                const auto& vv = v.voices[(size_t) vi];
                if (vv.note < 0 || vv.released) continue;
                chip (juce::String (nn[vv.note % 12]) + juce::String (vv.note / 12 - 1), voiceColour (vi));
                if (x > w * 0.5f) break;
            }
        }
        else
        {
            juce::ColourGradient hg (heatColour (0.f), x, 0.f, heatColour (1.f), x + 70.f, 0.f, false);
            hg.addColour (0.33, heatColour (0.33f)); hg.addColour (0.5, heatColour (0.5f));
            g.setGradientFill (hg); g.fillRoundedRectangle (x, 17.f, 70.f, 6.f, 3.f);
        }
        // colour by
        static const char* modes[] = { "note", "voice", "level" };
        float rx = w - 18.f;
        for (int k = 2; k >= 0; --k)
        {
            const float mw = juce::GlyphArrangement::getStringWidth (sans (11.f, 400), modes[k]) + 16.f;
            rx -= mw;
            modeBox[(size_t) k] = { rx, 11.f, mw, 18.f };
            g.setColour (k == mode ? C::cream : withA (C::sub, 0.08f)); g.fillRoundedRectangle (modeBox[(size_t) k], 6.f);
            g.setFont (sans (11.f, 400)); g.setColour (k == mode ? C::field : C::sub);
            g.drawText (modes[k], modeBox[(size_t) k], juce::Justification::centred, false);
            rx -= 4.f;
        }
        g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
        g.drawText ("colour by", juce::Rectangle<float> (rx - 64.f, 11.f, 60.f, 18.f), juce::Justification::centredRight, false);
        // the key
        g.setFont (sans (10.5f, 400));
        float kx = w - 18.f;
        auto keyItem = [&] (const juce::String& s, std::function<void (float)> mark) {
            const float sw = juce::GlyphArrangement::getStringWidth (sans (10.5f, 400), s);
            kx -= sw;
            g.setColour (C::quiet); g.drawText (s, juce::Rectangle<float> (kx, h - 24.f, sw + 2.f, 14.f), juce::Justification::centredLeft, false);
            kx -= 15.f;
            mark (kx);
            kx -= 14.f;
        };
        keyItem ("white: a hit", [&] (float x0) { g.setColour (C::cream); g.drawEllipse (x0 + 1.f, h - 21.f, 8.f, 8.f, 1.5f); });
        keyItem ("dim: out of reach", [&] (float x0) { g.setColour (juce::Colour (0xff6B6F8C)); g.fillEllipse (x0 + 2.f, h - 20.f, 6.f, 6.f); });
        keyItem ("the Observer hears", [&] (float x0) { g.setColour (withA (C::amber, 0.25f)); g.fillEllipse (x0, h - 22.f, 10.f, 10.f); });
    }
    if (v.nVoices == 0)
    {
        g.setFont (sans (11.f, 400));
        g.setColour (withA (C::sub, 0.75f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("play a key below \xe2\x80\x94 every note becomes a swarm")),
                    juce::Rectangle<float> (18.f, h - 25.f, 300.f, 16.f), juce::Justification::centredLeft, false);
    }
}

// ---------------------------------------------------------------- pitch
namespace
{
constexpr bool isBlackKey (int pc) noexcept { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
}
// the keys of the picker: scale (one octave, C to B) or intervals (two octaves up from the note you play)
std::vector<PitchView::Key> PitchView::keys() const
{
    auto& pr = host.proc();
    const auto& v = host.view();
    const bool iv = (int) pr.value (P::Snap) == 1;
    const int first = iv ? (v.newest >= 0 ? v.voices[(size_t) v.newest].note : 60) : 60;
    const int count = iv ? 25 : 12;
    // white keys spread evenly; a range that starts on a black key gets the white one below it, drawn faint
    int lo = first, hi = first + count - 1;
    if (isBlackKey (((lo % 12) + 12) % 12)) --lo;
    if (isBlackKey (((hi % 12) + 12) % 12)) ++hi;
    int whites = 0;
    for (int m = lo; m <= hi; ++m) if (! isBlackKey (((m % 12) + 12) % 12)) ++whites;
    const auto area = getLocalBounds().toFloat().withTrimmedTop (15.f).reduced (4.f, 2.f);
    const float ww = area.getWidth() / (float) std::max (1, whites);
    std::vector<Key> out;
    float x = area.getX();
    for (int m = lo; m <= hi; ++m)
    {
        const int pc = ((m % 12) + 12) % 12;
        if (isBlackKey (pc)) continue;
        out.push_back ({ m - first, m, false, m >= first && m <= first + count - 1, juce::Rectangle<float> (x, area.getY(), ww, area.getHeight()).reduced (1.f, 0.f) });
        x += ww;
    }
    x = area.getX();
    for (int m = lo; m <= hi; ++m)
    {
        const int pc = ((m % 12) + 12) % 12;
        if (isBlackKey (pc)) { out.push_back ({ m - first, m, true, m >= first && m <= first + count - 1, juce::Rectangle<float> (x - ww * 0.28f, area.getY(), ww * 0.56f, area.getHeight() * 0.58f) }); continue; }
        x += ww;
    }
    return out;
}
int PitchView::keyAt (juce::Point<float> p) const
{
    const auto ks = keys();
    for (const auto& k : ks) if (k.black && k.inRange && k.r.contains (p)) return k.step;     // (black keys lie on top)
    for (const auto& k : ks) if (! k.black && k.inRange && k.r.contains (p)) return k.step;
    return -100;
}
bool PitchView::lit (int step) const
{
    auto& pr = host.proc();
    if ((int) pr.value (P::Snap) == 1) return step == 0 || ((pr.intervalsNow() >> std::abs (step)) & 1u);
    const int st = (int) pr.value (P::ScaleType);
    const uint16_t mask = st == kCustomScale ? pr.customScaleNow() : scaleMask (st);
    const int pc = (((60 + step - (int) pr.value (P::Root)) % 12) + 12) % 12;
    return (mask >> pc) & 1;
}

void PitchView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    if (! bare) surface (g, getLocalBounds().toFloat());
    const int snap = (int) pr.value (P::Snap);
    if (snap == 0)
    {
        // free: where each node's pitch is, around the note you play
        auto X = [w] (float o) { return w * 0.5f + o / 26.f * (w * 0.5f - 6.f); };
        g.setColour (accent); g.fillRect (X (0.f) - 1.f, 3.f, 2.f, h - 6.f);
        if (v.newest >= 0)
        {
            const auto& vv = v.voices[(size_t) v.newest];
            for (int i = 0; i < vv.nodes; ++i)
            {
                const float y = 6.f + ((float) i / (float) std::max (1, vv.nodes - 1)) * (h - 12.f);
                g.setColour (withA (host.nodeColour (v.newest, i), 0.45f + 0.55f * vv.w[(size_t) i]));
                g.fillEllipse (X (vv.pitch[(size_t) i] + vv.spring[(size_t) i]) - 2.2f, y - 2.2f, 4.4f, 4.4f);
            }
        }
        return;
    }
    // a keyboard: the keys the nodes can land on lit; click one to switch it (a named scale becomes your own)
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto ks = keys();
    const int root = (int) pr.value (P::Root);
    // where the nodes are: a dot on the key each sounds (folded into the octave for a scale)
    std::array<int, 64> onKey {};
    std::array<float, 64> heardOn {};
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        for (int i = 0; i < vv.nodes; ++i)
        {
            int st = juce::roundToInt (vv.pitch[(size_t) i]);
            if (snap == 2) st = (((vv.note + st - 60) % 12) + 12) % 12;
            else st = std::abs (st);
            if (st >= 0 && st < 64) { ++onKey[(size_t) st]; heardOn[(size_t) st] = std::max (heardOn[(size_t) st], vv.w[(size_t) i]); }
        }
    }
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& k : ks)
        {
            if (k.black != (pass == 1)) continue;
            const bool on = k.inRange && lit (k.step), hot = k.inRange && k.step == hoverStep && hovering;
            const auto r = k.r;
            // white keys pale, black keys dark (like keys); the ones the nodes can land on in the section's colour
            if (k.black)
            {
                g.setColour (on ? accent : juce::Colour (0xff0B0C14)); g.fillRoundedRectangle (r, 2.f);
                if (hot) { g.setColour (on ? C::cream : accent); g.drawRoundedRectangle (r, 2.f, 1.4f); }
            }
            else
            {
                g.setColour (on ? withA (accent, 0.8f) : withA (C::body, k.inRange ? 0.22f : 0.07f)); g.fillRoundedRectangle (r, 3.f);
                if (hot) { g.setColour (on ? C::cream : accent); g.drawRoundedRectangle (r, 3.f, 1.4f); }
            }
            if (! k.inRange) continue;
            // the root (a scale) or the note you play (intervals): a small ring at the foot of its key
            const bool home = snap == 2 ? ((k.midi % 12) == root) : k.step == 0;
            const float fy = r.getBottom() - 6.f;
            if (home) { g.setColour (on || ! k.black ? C::win : C::cream); g.drawEllipse (r.getCentreX() - 3.f, fy - 3.f, 6.f, 6.f, 1.4f); }
            else if (snap == 2 && ! k.black && ks.size() <= 14)
            {
                g.setFont (sans (9.f, 500)); g.setColour (on ? C::win : withA (C::win, 0.75f));
                g.drawText (names[k.midi % 12], juce::Rectangle<float> (r.getX(), fy - 6.f, r.getWidth(), 11.f), juce::Justification::centred, false);
            }
            // the nodes sounding on it
            const int idx = snap == 2 ? k.midi % 12 : k.step;
            if (idx >= 0 && idx < 64 && onKey[(size_t) idx] > 0)
            {
                const int n = std::min (4, onKey[(size_t) idx]);
                for (int d = 0; d < n; ++d)
                {
                    g.setColour (withA (on ? C::win : C::cream, 0.45f + 0.55f * heardOn[(size_t) idx]));
                    const float dy = k.black ? r.getY() + 4.f : r.getBottom() - (home || (snap == 2 && ks.size() <= 14) ? 17.f : 9.f);   // (below the black keys)
                    g.fillEllipse (r.getCentreX() - 2.f + ((float) d - (float) (n - 1) * 0.5f) * 5.f, dy, 4.f, 4.f);
                }
            }
        }
    // the header: what is picked (a menu)
    g.setFont (sans (9.f, 500)); g.setColour (withA (Pl.text, 0.8f));
    const juce::String arrow (juce::CharPointer_UTF8 (" \xe2\x96\xbe"));
    const juce::String head = snap == 1 ? "intervals" + arrow
                                        : juce::String (names[root % 12]) + " " + scaleNames()[(int) pr.value (P::ScaleType)] + arrow;
    g.drawText (head, juce::Rectangle<float> (4.f, 1.f, w * 0.5f, 12.f), juce::Justification::centredLeft, false);
    g.setColour (C::quiet);
    g.drawText (snap == 1 ? juce::String ("two octaves up from your note (and as far down)") : juce::String ("click the keys for your own scale"),
                juce::Rectangle<float> (w * 0.4f, 1.f, w * 0.6f - 4.f, 12.f), juce::Justification::centredRight, false);
}

int PitchView::stepAt (float x) const { return keyAt ({ x, (float) getHeight() - 4.f }); }

void PitchView::mouseMove (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    const int snap = (int) pr.value (P::Snap);
    const int s = snap > 0 && e.position.y > 14.f ? keyAt (e.position) : -100;
    const bool was = hovering;
    hovering = s > -100;
    if (s != hoverStep || was != hovering) { hoverStep = s; repaint(); }
    if (! hovering) return;
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* iv[] = { "unison", "minor 2nd", "2nd", "minor 3rd", "3rd", "4th", "tritone", "5th", "minor 6th", "6th", "minor 7th", "7th", "octave" };
    if (snap == 1)
    {
        const int a = std::abs (s);
        const juce::String name = a <= 12 ? iv[a] : juce::String (iv[a - 12]) + " + octave";
        host.showHelp (s == 0 ? juce::String ("the note you play: always there")
                              : name + (lit (s) ? ": on" : ": off") + " (click to switch it; up and down together)");
    }
    else
    {
        const bool own = (int) pr.value (P::ScaleType) == kCustomScale;
        host.showHelp (juce::String (names[(60 + s) % 12]) + (lit (s) ? ": in the scale" : ": not in the scale")
                       + (own ? " (click to switch it)" : " (click to switch it: the scale becomes your own, starting from this one)"));
    }
}

void PitchView::mouseExit (const juce::MouseEvent&) { if (hovering) { hovering = false; repaint(); } }

void PitchView::mouseUp (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    const int snap = (int) pr.value (P::Snap);
    if (e.position.y > 14.f && snap > 0)
    {
        // the picker: intervals (up and down together), or a note of the scale (in every octave). A named scale
        // becomes your own, starting from its notes
        const int s = keyAt (e.position);
        if (s <= -100) return;
        if (snap == 1) { if (s != 0) pr.setIntervals (pr.intervalsNow() ^ (1u << std::abs (s))); }
        else
        {
            const int st = (int) pr.value (P::ScaleType);
            const uint16_t mask = st == kCustomScale ? pr.customScaleNow() : scaleMask (st);
            const int pc = (((60 + s - (int) pr.value (P::Root)) % 12) + 12) % 12;
            const auto next = (uint16_t) (mask ^ (1u << pc));
            if (next != 0)
            {
                pr.setCustomScale (next);
                if (st != kCustomScale) pr.setValue (P::ScaleType, (float) kCustomScale);
            }
        }
        repaint();
        return;
    }
    if (snap == 1)
    {
        juce::PopupMenu m;
        m.addItem (1, "harmonic (octaves and the fifth over the octave)");
        m.addItem (2, "octaves");
        m.addItem (3, "fifths and octaves");
        m.addItem (4, "a major chord");
        m.addItem (5, "a minor chord");
        m.addItem (6, "none (only the note)");
        auto* p = &pr;
        juce::Component::SafePointer<PitchView> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [p, safe] (int r) {
            auto bits = [] (std::initializer_list<int> ks) { uint32_t b = 0; for (int k : ks) b |= 1u << k; return b; };
            static const uint32_t sets[] = { 0, kHarmonicIntervals, bits ({ 12, 24 }), bits ({ 7, 12, 19, 24 }), bits ({ 4, 7, 12, 16, 19, 24 }), bits ({ 3, 7, 12, 15, 19, 24 }), 0 };
            if (r < 1 || r > 6) return;
            p->setIntervals (sets[r]);
            if (safe != nullptr) safe->repaint();
        });
        return;
    }
    if (snap != 2) return;
    juce::PopupMenu roots, scales;
    static const char* rn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 12; ++i) roots.addItem (1 + i, rn[i], true, (int) pr.value (P::Root) == i);
    for (int i = 0; i < scaleNames().size(); ++i) scales.addItem (100 + i, scaleNames()[i], true, (int) pr.value (P::ScaleType) == i);
    juce::PopupMenu m;
    m.addSubMenu ("root", roots);
    m.addSubMenu ("scale", scales);
    auto* p = &pr;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [p] (int r) {
        if (r >= 1 && r <= 12) p->setValue (P::Root, (float) (r - 1));
        else if (r >= 100) p->setValue (P::ScaleType, (float) (r - 100));
    });
}

// ---------------------------------------------------------------- filter
void FilterView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float full = (float) getWidth(), h = (float) getHeight(), w = std::floor (full * 0.63f);       // (the curve on the left, the envelope on the right)
    if (! bare) surface (g, getLocalBounds().toFloat());
    const float res = liveNorm (P::Res);
    const float q = 0.55f + res * 9.f;
    const int mode = (int) pr.value (P::FMode), model = (int) pr.value (P::FModel);
    auto mag = [&] (float x, float nc) {
        if (mode == 4)
        {
            // comb: peaks on every harmonic of the cutoff (or between them, minus), with or without the dry sound
            const float r = res * 0.98f * (model == 1 || model == 3 ? -1.f : 1.f);
            const float th = kTwoPi * x;
            const std::complex<float> e (std::cos (th), -std::sin (th));
            const std::complex<float> wet = e / (1.f - r * e);
            return std::abs (model >= 2 ? wet : 0.5f + 0.5f * wet);
        }
        if (mode == 5)
        {
            // formant: three peaks where the vowel's formants are
            static const float V[5][3] = { { 730.f, 1090.f, 2440.f }, { 530.f, 1840.f, 2480.f }, { 270.f, 2290.f, 3010.f }, { 570.f, 840.f, 2410.f }, { 300.f, 870.f, 2240.f } };
            static const float G[3] = { 1.f, 0.62f, 0.3f };
            const float vp = clamp01 (nc) * 4.f;
            const int v0 = std::min (3, (int) vp);
            const float fr = vp - (float) v0, f = x * cutoffHz (nc), fq = 2.5f + 22.f * res * res + 4.f * res;
            float m = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                const float F = std::exp (std::log (V[v0][k]) * (1.f - fr) + std::log (V[v0 + 1][k]) * fr), y = f / F;
                m += G[k] * (y / fq) / std::sqrt ((1.f - y * y) * (1.f - y * y) + (y / fq) * (y / fq));
            }
            return m * 1.3f;
        }
        const float den = std::sqrt ((1.f - x * x) * (1.f - x * x) + (x / q) * (x / q));
        float m = mode == 2 ? x * x / den : (mode == 1 ? (x / q) / den : (mode == 3 ? std::abs (1.f - x * x) / den : 1.f / den));
        if (model == 1 && mode == 0) m = m * m * (1.f + 0.5f / q);
        if (model == 3 && mode == 0) m = std::pow (m, 1.5f);
        return m;
    };
    auto curve = [&] (float nc, juce::Colour col, float lw, bool glow) {
        const float fc = cutoffHz (nc);
        juce::Path p;
        const int steps = mode == 4 ? 300 : 120;
        for (int i = 0; i <= steps; ++i)
        {
            const float f = 20.f * std::pow (1000.f, (float) i / (float) steps);
            const float db = 20.f * std::log10 (std::max (1e-4f, mag (f / fc, nc)));
            const float y = juce::jlimit (1.f, h - 1.f, h * 0.42f - db / 30.f * (h * 0.5f));
            const float x = (float) i / (float) steps * w;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        if (glow) glowStroke (g, p, col, lw); else { g.setColour (col); g.strokePath (p, juce::PathStrokeType (lw)); }
    };
    for (float f : { 100.f, 1000.f, 10000.f }) { const float x = std::log (f / 20.f) / std::log (1000.f) * w; g.setColour (mute (0.12f)); g.fillRect (x, 0.f, 1.f, h); }
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        bool differs = false;
        for (int i = 0; i < vv.nodes && ! differs; ++i) differs = std::abs (vv.cut[(size_t) i] - liveNorm (P::Cutoff)) > 0.01f;
        if (differs) for (int i = 0; i < vv.nodes; i += 3) curve (vv.cut[(size_t) i], withA (host.nodeColour (v.newest, i), 0.12f + 0.4f * vv.w[(size_t) i]), 1.f, false);
    }
    curve (liveNorm (P::Cutoff), accent, 1.6f, ! bare);
    juce::ignoreUnused (Pl);
    // the filter's own envelope: up from the cutoff (or down, below 0) as far as the amount, each note a dot on it
    {
        const float amt = synthParam (P::FEnvAmt).fromNorm (liveNorm (P::FEnvAmt));
        const bool on = std::abs (amt) > 0.004f;
        const float x0 = w + 14.f, x1 = full - 5.f, y0 = amt < 0.f ? 7.f : h - 7.f, top = amt < 0.f ? h - 7.f : 7.f, tall = on ? 0.35f + 0.65f * std::min (1.f, std::abs (amt) * 1.6f) : 0.35f;
        auto Y = [&] (float u) { return y0 + (top - y0) * u * tall; };
        const float A = tAtt (liveNorm (P::FEnvA)), D = tDec (liveNorm (P::FEnvD)), S = liveNorm (P::FEnvS), R = tRel (liveNorm (P::FEnvR));
        auto sc = [] (float x) { return std::log (1.f + x * 8.f) / std::log (1.f + 40.f * 8.f); };
        const float W = x1 - x0, wa = 3.f + sc (A) * W * 0.6f, wd = 4.f + sc (D) * W * 0.6f, ws = W * 0.16f, wr = 4.f + sc (R) * W * 0.6f, k = W / (wa + wd + ws + wr);
        juce::Path p;
        p.startNewSubPath (x0, Y (0.f)); p.lineTo (x0 + wa * k, Y (1.f));
        for (int i = 1; i <= 8; ++i) { const float u = (float) i / 8.f; p.lineTo (x0 + (wa + wd * u) * k, Y (S + (1.f - S) * std::exp (-u * 4.6f))); }
        p.lineTo (x0 + (wa + wd + ws) * k, Y (S)); p.lineTo (x1, Y (0.f));
        g.setColour (withA (C::sub, 0.18f)); g.fillRect (x0, Y (0.f) - 0.5f, W, 1.f);
        if (on) { juce::Path f (p); f.closeSubPath(); g.setColour (withA (accent, 0.08f)); g.fillPath (f); }
        g.setColour (withA (accent, on ? 1.f : 0.3f)); g.strokePath (p, juce::PathStrokeType (on ? 1.6f : 1.1f));
        g.setFont (sans (10.f, 400));
        if (! on) { g.setColour (C::quiet); g.drawText ("envelope off", juce::Rectangle<float> (x0, 2.f, W, 12.f), juce::Justification::centredRight, false); }
        else if (pr.value (P::Trig) > 0.5f) { g.setColour (C::quiet); g.drawText ("each hit", juce::Rectangle<float> (x0, amt < 0.f ? h - 13.f : 2.f, W, 12.f), juce::Justification::centredRight, false); }
        if (on && pr.value (P::Trig) < 0.5f)
            for (const auto& vv : v.voices)
            {
                if (vv.note < 0) continue;
                float x;
                if (vv.released) x = x0 + (wa + wd + ws + wr * std::min (1.f, vv.relAge / R)) * k;
                else if (vv.age < A) x = x0 + wa * k * vv.age / A;
                else if (vv.age < A + D) x = x0 + (wa + wd * (vv.age - A) / D) * k;
                else x = x0 + (wa + wd + ws * std::min (1.f, (vv.age - A - D) / 3.f)) * k;
                const auto dc = host.keyColour (vv.note);
                g.setColour (withA (dc, 0.18f)); g.fillEllipse (x - 6.f, Y (vv.fenv) - 6.f, 12.f, 12.f);
                g.setColour (dc); g.fillEllipse (x - 3.f, Y (vv.fenv) - 3.f, 6.f, 6.f);
            }
    }
}

// ---------------------------------------------------------------- amp
void AmpView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    if (! bare) surface (g, getLocalBounds().toFloat());
    const bool trig = pr.value (P::Trig) > 0.5f;
    const float A = tAtt (liveNorm (P::Att)), D = tDec (liveNorm (P::Dec)), R = tRel (liveNorm (P::Rel)), S = liveNorm (P::Sus);
    auto sc = [] (float x) { return std::log (1.f + x * 8.f) / std::log (1.f + 40.f * 8.f); };
    if (trig)
    {
        // the note fades in (attack) to the level between hits (sustain); each hit rises out of it (node attack) and
        // falls back (node release); release at the end
        const float x0 = 5.f, y0 = h - 5.f, top = 6.f, yS = y0 - S * (y0 - top);
        const float wa = 6.f + sc (A) * (w * 0.3f), wr = sc (R) * (w * 0.3f), ws = w - 10.f - wa - wr;
        const float ha = std::max (2.f, sc (tNodeAtt (liveNorm (P::NodeAtt))) * ws * 0.3f), hd = 4.f + sc (tNodeRel (liveNorm (P::NodeRel))) * ws * 0.35f;
        juce::ignoreUnused (D);
        juce::Path p;
        p.startNewSubPath (x0, y0);
        p.lineTo (x0 + wa, yS);
        for (int k = 0; k < 3; ++k)
        {
            const float hx = x0 + wa + ws * (0.08f + 0.3f * (float) k);
            p.lineTo (hx, yS);
            p.lineTo (hx + ha, top);
            for (int j = 1; j <= 8; ++j) { const float u = (float) j / 8.f; p.lineTo (hx + ha + u * hd, yS + (top - yS) * std::exp (-u * 4.6f)); }
        }
        p.lineTo (x0 + wa + ws, yS);
        p.lineTo (x0 + wa + ws + wr, y0);
        g.setColour (accent); g.strokePath (p, juce::PathStrokeType (1.6f));
        juce::Path f (p); f.lineTo (x0, y0); f.closeSubPath();
        g.setColour (withA (accent, 0.07f)); g.fillPath (f);
        g.setFont (sans (10.f, 400)); g.setColour (C::quiet);
        g.drawText ("between hits", juce::Rectangle<float> (x0 + wa + ws * 0.7f, yS - 14.f, 80.f, 12.f), juce::Justification::centredLeft, false);
        for (const auto& vv : v.voices)
        {
            if (vv.note < 0) continue;
            const juce::Colour dc = host.keyColour (vv.note);
            float x, y;
            if (! vv.released) { const float fr = std::min (1.f, vv.age / std::max (0.001f, A)); x = x0 + fr * wa + (fr >= 1.f ? std::min (1.f, (vv.age - A) / 4.f) * ws : 0.f); y = y0 - fr * (y0 - yS); }
            else { const float fr = std::min (1.f, vv.relAge / R); x = x0 + wa + ws + fr * wr; y = y0 - vv.amp * (y0 - yS); }
            g.setColour (withA (dc, 0.18f)); g.fillEllipse (x - 6.f, y - 6.f, 12.f, 12.f);
            g.setColour (dc); g.fillEllipse (x - 3.5f, y - 3.5f, 7.f, 7.f);
        }
        juce::ignoreUnused (Pl);
        return;
    }
    const float wa = 6.f + sc (A) * (w * 0.6f), wd = sc (D) * (w * 0.5f), ws = w * 0.18f, wr = sc (R) * (w * 0.6f);
    const float tot = wa + wd + ws + wr, k = (w - 10.f) / std::max (tot, w - 10.f);
    const float x0 = 5.f, y0 = h - 5.f, top = 6.f, yS = y0 - S * (y0 - top);
    juce::Path p;
    p.startNewSubPath (x0, y0);
    p.lineTo (x0 + wa * k, top);
    p.lineTo (x0 + (wa + wd) * k, yS);
    p.lineTo (x0 + (wa + wd + ws) * k, yS);
    p.lineTo (x0 + tot * k, y0);
    g.setColour (accent); g.strokePath (p, juce::PathStrokeType (1.6f));
    juce::Path f (p); f.lineTo (x0, y0); f.closeSubPath();
    g.setColour (withA (accent, 0.07f)); g.fillPath (f);
    juce::ignoreUnused (Pl);
    for (const auto& vv : v.voices)
    {
        if (vv.note < 0) continue;
        const juce::Colour dc = host.keyColour (vv.note);
        float x, y;
        if (! vv.released)
        {
            const float el = vv.age;
            if (el < A) { x = x0 + el / A * wa * k; y = y0 - (el / A) * (y0 - top); }
            else if (el < A + D) { const float fr = (el - A) / D; x = x0 + (wa + fr * wd) * k; y = top + fr * (yS - top); }
            else { const float fr = std::min (1.f, (el - A - D) / 3.f); x = x0 + (wa + wd + fr * ws) * k; y = yS; }
        }
        else { const float fr = std::min (1.f, vv.relAge / R); x = x0 + (wa + wd + ws + fr * wr) * k; y = y0 - vv.amp * (y0 - top); }
        g.setColour (withA (dc, 0.18f)); g.fillEllipse (x - 6.f, y - 6.f, 12.f, 12.f);
        g.setColour (dc); g.fillEllipse (x - 3.5f, y - 3.5f, 7.f, 7.f);
    }
}
} // namespace mz::ui
