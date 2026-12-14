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
    : Canvas (h, "the field: each dot is a node. drag the bright Observer; nodes inside its glow get more of every control linked to the field. scroll to change its reach")
{
    idle.init (7);
    trailNote.fill (-1);
    trailCount.fill (0);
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
    host.showHelp (juce::String (srcLabel (src)) + " now moves the Observer" + (src >= Src::Lfo1 && src <= Src::Lfo3 ? " round in a circle" : ""));
}

void FieldView::setObserver (juce::Point<float> p)
{
    auto& pr = host.proc();
    pr.param (P::ObsX)->setValueNotifyingHost (clamp01 (p.x / (float) getWidth()));
    pr.param (P::ObsY)->setValueNotifyingHost (clamp01 (p.y / (float) getHeight()));
}

void FieldView::mouseDown (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    pr.param (P::ObsX)->beginChangeGesture(); pr.param (P::ObsY)->beginChangeGesture();
    grabbing = true;
    setObserver (e.position);
}
void FieldView::mouseDrag (const juce::MouseEvent& e) { if (grabbing) setObserver (e.position); }
void FieldView::mouseUp (const juce::MouseEvent&)
{
    if (! grabbing) return;
    auto& pr = host.proc();
    pr.param (P::ObsX)->endChangeGesture(); pr.param (P::ObsY)->endChangeGesture();
    grabbing = false;
}
void FieldView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    auto& pr = host.proc();
    const float d = (w.deltaY != 0.f ? w.deltaY : w.deltaX) > 0.f ? 0.02f : -0.02f;
    pr.setNorm (P::Reach, clamp01 (pr.norm (P::Reach) + d));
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
        st.b.shape = pr.value (P::Shape); st.b.scale = pr.value (P::Scale); st.b.warp = pr.value (P::Warp);
        st.b.spinA = pr.engine.synth.spinAngle(); st.b.t = idleTime;
        st.obsX = pr.norm (P::ObsX); st.obsY = pr.norm (P::ObsY); st.reach = pr.value (P::Reach); st.ring = pr.value (P::Ring);
        st.speed = sp.data(); st.chaos = ch.data(); st.dt = dt; st.time = idleTime;
        st.path = (int) pr.value (P::Path); st.orbit = pr.value (P::Orbit); st.scatter = pr.value (P::Scatter);
        st.gravity = pr.value (P::Gravity); st.repel = pr.value (P::Repel);
        st.strobe = pr.value (P::Strobe) < 0.01f ? 0.f : strobeSec (pr.value (P::Strobe));
        // (in small steps: the forces are stiff)
        const int sub = 4;
        st.dt = dt / (float) sub;
        for (int k = 0; k < sub; ++k) { idle.step (st, (int) pr.value (P::Nodes)); st.time += st.dt; }
    }
    // ripples where nodes cross the ring; trails behind every node
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const auto& vv = v.voices[(size_t) vi];
        if (vv.note < 0) { trailNote[(size_t) vi] = -1; continue; }
        if (trailNote[(size_t) vi] != vv.note) { trailNote[(size_t) vi] = vv.note; trailCount[(size_t) vi] = 0; lastHit[(size_t) vi].fill (0.f); }
        const int head = trailCount[(size_t) vi] % 8;
        for (int i = 0; i < vv.nodes; ++i)
        {
            trail[(size_t) vi][(size_t) (head * kMaxNodes + i)] = toPx (vv.x[(size_t) i], vv.y[(size_t) i]);
            const float h = vv.hit[(size_t) i];
            if (h > 0.8f && lastHit[(size_t) vi][(size_t) i] < 0.5f && ripples.size() < 90)
            {
                const auto p = toPx (vv.x[(size_t) i], vv.y[(size_t) i]);
                ripples.push_back ({ p.x, p.y, t });
            }
            lastHit[(size_t) vi][(size_t) i] = h;
        }
        ++trailCount[(size_t) vi];
    }
    ripples.erase (std::remove_if (ripples.begin(), ripples.end(), [t] (const Ripple& r) { return t - r.t > 0.7; }), ripples.end());
    repaint();
}

void FieldView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight(), cx = w * 0.5f, cy = h * 0.5f;
    const double t = host.now();
    juce::Path clip; clip.addRoundedRectangle (getLocalBounds().toFloat(), 10.f);
    g.reduceClipRegion (clip);
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (! bg.isValid() || std::abs (sc - bgScale) > 0.01f || bg.getWidth() != std::max (1, (int) (w * sc)) || bg.getHeight() != std::max (1, (int) (h * sc)))
    {
        bgScale = sc;
        bg = juce::Image (juce::Image::ARGB, std::max (1, (int) (w * sc)), std::max (1, (int) (h * sc)), true);
        juce::Graphics q (bg);
        q.addTransform (juce::AffineTransform::scale (sc));
        juce::ColourGradient gr (Pl.f0, cx, cy, Pl.f2, cx + w * 0.62f, cy, true);
        gr.addColour (0.55, Pl.f1);
        q.setGradientFill (gr); q.fillRect (0.f, 0.f, w, h);
        q.setColour (mute (0.06f));
        for (float r = 30.f; r < w; r += 30.f) q.drawEllipse (cx - r, cy - r, r * 2.f, r * 2.f, 1.f);
        for (int i = 0; i < 12; ++i) { const float a = (float) i * kPi / 6.f; q.drawLine (cx, cy, cx + std::cos (a) * w, cy + std::sin (a) * w, 1.f); }
        grain (q, { 0.f, 0.f, w, h }, 0.6f);
    }
    g.drawImage (bg, getLocalBounds().toFloat());

    // the Boundary (as the newest voice sees it, or as the knobs say)
    SwarmShape b;
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        b.shape = vv.shape; b.scale = vv.scale; b.warp = vv.warp; b.spinA = vv.spinA; b.t = vv.warpT;
    }
    else { b.shape = pr.value (P::Shape); b.scale = pr.value (P::Scale); b.warp = pr.value (P::Warp); b.spinA = pr.engine.synth.spinAngle(); b.t = idleTime; }
    juce::Path bp;
    for (int i = 0; i <= 160; ++i)
    {
        const float a = (float) i / 160.f * kTwoPi, r = b.radius (a) * kR;
        const float x = cx + std::cos (a) * r, y = cy + std::sin (a) * r;
        if (i == 0) bp.startNewSubPath (x, y); else bp.lineTo (x, y);
    }
    bp.closeSubPath();
    g.setColour (withA (Pl.gold, 0.035f)); g.fillPath (bp);
    glowStroke (g, bp, withA (Pl.gold, 0.8f), 1.4f);

    const bool trig = pr.value (P::Trig) > 0.5f;
    if (trig)
    {
        const float pulse = (float) std::pow (1.0 - std::fmod (t * 2.0, 1.0), 3.0);
        g.setColour (withA (Pl.cream, 0.35f + 0.35f * pulse));
        dashedCircle (g, { cx, cy }, real (P::Ring, liveNorm (P::Ring)) * kR * b.scale, 3.f, 5.f, 1.2f + pulse);
    }
    // the Observer's glow
    const float ox = liveNorm (P::ObsX) * w, oy = liveNorm (P::ObsY) * h;
    const float reach = 18.f + real (P::Reach, liveNorm (P::Reach)) * kR * 1.4f;
    {
        juce::ColourGradient rg (withA (Pl.amber, 0.30f), ox, oy, withA (Pl.amber, 0.f), ox + reach, oy, true);
        rg.addColour (0.6, withA (Pl.amber, 0.08f));
        g.setGradientFill (rg);
        g.fillEllipse (ox - reach, oy - reach, reach * 2.f, reach * 2.f);
        g.setColour (withA (Pl.amber, 0.45f));
        dashedCircle (g, { ox, oy }, reach, 2.f, 4.f, 1.f);
    }
    // gravity: rings drawn in towards the Observer (or pushed out from it)
    {
        const float gv = real (P::Gravity, liveNorm (P::Gravity));
        if (std::abs (gv) > 0.02f)
        {
            for (int k = 0; k < 3; ++k)
            {
                float ph = (float) std::fmod (t * 0.45 + k / 3.0, 1.0);
                if (gv > 0.f) ph = 1.f - ph;
                const float rr = 14.f + ph * 70.f;
                g.setColour (withA (gv > 0.f ? Pl.amber : Pl.sky, std::abs (gv) * 0.28f * std::sin (ph * kPi)));
                g.drawEllipse (ox - rr, oy - rr, rr * 2.f, rr * 2.f, 1.f);
            }
        }
    }
    for (const auto& r : ripples)
    {
        const float k = (float) ((t - r.t) / 0.7);
        const float rad = 3.f + k * 22.f;
        g.setColour (withA (Pl.cream, 0.6f * (1.f - k)));
        g.drawEllipse (r.x - rad, r.y - rad, rad * 2.f, rad * 2.f, 1.2f);
    }

    // the swarms
    const float net = liveNorm (P::Net);
    const int netMode = (int) pr.value (P::NetMode);
    const juce::Colour netCol = netMode == 1 ? Pl.cyan : (netMode == 2 ? Pl.coral : Pl.cream);
    auto drawSwarm = [&] (int vi, const float* xs, const float* ys, const float* ws, const float* hits, int N, float amp, bool isIdle)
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
                const float fl = 0.6f + 0.4f * std::sin ((float) t * 23.f + (float) i * 1.7f);
                g.setColour (withA (netCol, net * (netMode == 2 ? 0.55f : (netMode == 1 ? 0.5f : 0.45f)) * amp * fl));
                const auto a = toPx (xs[i], ys[i]), c2 = toPx (xs[best], ys[best]);
                g.drawLine (a.x, a.y, c2.x, c2.y, 1.f);
            }
        }
        for (int i = 0; i < N; ++i)
        {
            const float wv = ws[i], hit = hits != nullptr ? hits[i] : 0.f;
            const float lvl = isIdle ? 0.18f : (trig ? amp * (0.15f + 0.85f * hit) : amp);
            const juce::Colour col = mixC (Pl.node, Pl.amber, wv);
            const auto p = toPx (xs[i], ys[i]);
            if (! isIdle && trailCount[(size_t) vi] > 2)
            {
                const int cnt = std::min (8, trailCount[(size_t) vi]);
                const int head = (trailCount[(size_t) vi] - 1) % 8;
                juce::Path tp;
                tp.startNewSubPath (p);
                for (int k = 1; k < cnt; ++k) tp.lineTo (trail[(size_t) vi][(size_t) (((head - k + 8) % 8) * kMaxNodes + i)]);
                g.setColour (withA (col, 0.18f * lvl));
                g.strokePath (tp, juce::PathStrokeType (1.2f));
            }
            const float rad = isIdle ? 1.4f : 1.6f + 2.6f * lvl * (0.55f + 0.45f * wv) + (trig ? hit * 2.5f : 0.f);
            if (! isIdle && (wv > 0.3f || hit > 0.3f))
            {
                g.setColour (withA (Pl.amber, 0.12f * lvl * std::max (wv, hit)));
                g.fillEllipse (p.x - rad * 2.6f, p.y - rad * 2.6f, rad * 5.2f, rad * 5.2f);
            }
            g.setColour (withA (col, isIdle ? 0.32f : 0.35f + 0.65f * lvl));
            g.fillEllipse (p.x - rad, p.y - rad, rad * 2.f, rad * 2.f);
        }
    };
    if (v.nVoices == 0)
    {
        const int N = (int) pr.value (P::Nodes);
        float xs[kMaxNodes], ys[kMaxNodes], ws[kMaxNodes];
        for (int i = 0; i < N; ++i) { xs[i] = idle.n[(size_t) i].sx; ys[i] = idle.n[(size_t) i].sy; ws[i] = idle.n[(size_t) i].w; }
        drawSwarm (0, xs, ys, ws, nullptr, N, 0.2f, true);
    }
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const auto& vv = v.voices[(size_t) vi];
        if (vv.note < 0) continue;
        drawSwarm (vi, vv.x.data(), vv.y.data(), vv.w.data(), vv.hit.data(), vv.nodes, std::min (1.f, vv.amp * 1.2f), false);
    }
    // the node the lane points at
    if (highlight >= 0 && v.newest >= 0 && highlight < v.voices[(size_t) v.newest].nodes)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        const auto p = toPx (vv.x[(size_t) highlight], vv.y[(size_t) highlight]);
        g.setColour (withA (Pl.cream, 0.85f)); g.drawEllipse (p.x - 7.f, p.y - 7.f, 14.f, 14.f, 1.4f);
        g.setFont (mono (9.f, 500)); g.drawSingleLineText (juce::String (highlight + 1), juce::roundToInt (p.x + 9.f), juce::roundToInt (p.y - 6.f));
    }
    else if (highlight >= 0 && v.nVoices == 0 && highlight < (int) pr.value (P::Nodes))
    {
        const auto p = toPx (idle.n[(size_t) highlight].sx, idle.n[(size_t) highlight].sy);
        g.setColour (withA (Pl.cream, 0.6f)); g.drawEllipse (p.x - 7.f, p.y - 7.f, 14.f, 14.f, 1.2f);
    }
    // the Observer
    const float og = grabbing || dropHot ? 1.f : 0.f;
    if (dropHot)
    {
        g.setColour (withA (Pl.cream, 0.5f + 0.3f * std::sin ((float) t * 8.f)));
        g.drawEllipse (ox - 16.f, oy - 16.f, 32.f, 32.f, 1.5f);
    }
    g.setColour (withA (Pl.amber, 0.9f));
    g.drawEllipse (ox - 9.f - og * 2.f, oy - 9.f - og * 2.f, (9.f + og * 2.f) * 2.f, (9.f + og * 2.f) * 2.f, 1.5f);
    g.setColour (Pl.cream);
    g.fillEllipse (ox - 4.2f, oy - 4.2f, 8.4f, 8.4f);
    g.setFont (sans (9.5f, 500));
    g.setColour (withA (Pl.amber, 0.85f));
    g.drawSingleLineText ("observer", juce::roundToInt (ox + 14.f), juce::roundToInt (oy - 7.f));
    if (v.nVoices == 0)
    {
        g.setColour (withA (Pl.txt, 0.7f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("play a key below \xe2\x80\x94 every note becomes a swarm")),
                    juce::Rectangle<float> (0.f, h - 24.f, w, 16.f), juce::Justification::centred, false);
    }
}

// ---------------------------------------------------------------- timbre
void TimbreView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    surface (g, getLocalBounds().toFloat());
    const float top = 6.f, hh = h - 34.f, mid = top + hh * 0.5f, amp = hh * 0.42f;
    g.setColour (mute (0.12f)); g.drawLine (0.f, mid, w, mid, 1.f);
    const auto& wt = Wavetable::get();
    auto plot = [&] (float pos, juce::Colour col, float lw, bool glow)
    {
        float pts[129];
        wt.preview (pos, pts, 128);
        pts[128] = pts[0];
        juce::Path p;
        for (int i = 0; i <= 128; ++i)
        {
            const float x = (float) i / 128.f * w, y = mid - pts[i] * amp;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        if (glow) glowStroke (g, p, col, lw);
        else { g.setColour (col); g.strokePath (p, juce::PathStrokeType (lw)); }
    };
    const bool field = linkedTo (Src::Field, P::Position);
    std::vector<float> dots;
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        const int step = std::max (1, vv.nodes / 9);
        bool differs = false;
        for (int i = 0; i < vv.nodes; i += step)
        {
            dots.push_back (vv.pos[(size_t) i]);
            differs = differs || std::abs (vv.pos[(size_t) i] - real (P::Position, liveNorm (P::Position))) > 0.05f;
        }
        if (field || differs)
            for (int i = 0; i < vv.nodes; i += step)
                plot (vv.pos[(size_t) i], withA (Pl.amber, 0.18f + 0.4f * vv.w[(size_t) i]), 1.f, false);
    }
    const float base = real (P::Position, liveNorm (P::Position));
    plot (base, Pl.gold, 2.f, true);
    const float sy = h - 18.f;
    for (int i = 0; i < 18; ++i) { const float x = 8.f + (float) i * (w - 16.f) / 17.f; g.setColour (mute (0.35f)); g.fillRect (x - 0.5f, sy - 3.f, 1.f, 6.f); }
    for (float d : dots) { const float x = 8.f + d / 17.f * (w - 16.f); g.setColour (withA (Pl.amber, 0.7f)); g.fillEllipse (x - 2.f, sy - 2.f, 4.f, 4.f); }
    const float bx = 8.f + base / 17.f * (w - 16.f);
    juce::Path tri; tri.addTriangle (bx, sy - 6.f, bx - 4.f, sy - 11.f, bx + 4.f, sy - 11.f);
    g.setColour (Pl.gold); g.fillPath (tri);
    g.setFont (sans (9.f, 500)); g.setColour (withA (Pl.txt, 0.65f));
    g.drawText ("sine", juce::Rectangle<float> (6.f, h - 11.f, 60.f, 10.f), juce::Justification::centredLeft, false);
    g.drawText ("fracture", juce::Rectangle<float> (w - 66.f, h - 11.f, 60.f, 10.f), juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------- pitch
void PitchView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    surface (g, getLocalBounds().toFloat());
    auto X = [w] (float o) { return w * 0.5f + o / 26.f * (w * 0.5f - 6.f); };
    const int snap = (int) pr.value (P::Snap);
    g.setColour (mute (0.16f));
    if (snap == 1) for (float o : { -24.f, -19.02f, -12.f, 12.f, 19.02f, 24.f }) g.fillRect (X (o) - 0.5f, 4.f, 1.f, h - 8.f);
    else if (snap == 2)
    {
        const uint16_t mask = scaleMask ((int) pr.value (P::ScaleType));
        const int root = (int) pr.value (P::Root);
        const int note = v.newest >= 0 ? v.voices[(size_t) v.newest].note : 60;
        for (int o = -24; o <= 24; ++o) { const int pc = ((note + o - root) % 12 + 12) % 12; if (o != 0 && ((mask >> pc) & 1)) g.fillRect (X ((float) o) - 0.5f, 4.f, 1.f, h - 8.f); }
    }
    g.setColour (Pl.gold); g.fillRect (X (0.f) - 1.f, 3.f, 2.f, h - 6.f);
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        for (int i = 0; i < vv.nodes; ++i)
        {
            const float y = 6.f + ((float) i / (float) std::max (1, vv.nodes - 1)) * (h - 12.f);
            g.setColour (withA (mixC (Pl.node, Pl.amber, vv.w[(size_t) i]), 0.9f));
            g.fillEllipse (X (vv.pitch[(size_t) i]) - 1.8f, y - 1.8f, 3.6f, 3.6f);
        }
    }
    if (snap == 2)
    {
        static const char* roots[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        g.setFont (sans (9.f, 500)); g.setColour (withA (Pl.text, 0.8f));
        g.drawText (juce::String (roots[(int) pr.value (P::Root) % 12]) + " " + scaleNames()[(int) pr.value (P::ScaleType)] + juce::String (juce::CharPointer_UTF8 (" \xe2\x96\xbe")),
                    juce::Rectangle<float> (4.f, 2.f, w - 8.f, 11.f), juce::Justification::centredLeft, false);
    }
}

void PitchView::mouseUp (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    if ((int) pr.value (P::Snap) != 2 || e.position.y > 16.f) return;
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

// ---------------------------------------------------------------- fm
void FmView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const float w = (float) getWidth(), h = (float) getHeight();
    surface (g, getLocalBounds().toFloat());
    auto bessel = [] (int k, float x) {
        double s = 0.0, f1 = 1.0;
        for (int m = 0; m < 14; ++m)
        {
            if (m > 0) f1 *= m;
            double f2 = 1.0;
            for (int j = 2; j <= m + k; ++j) f2 *= j;
            s += ((m % 2) ? -1.0 : 1.0) / (f1 * f2) * std::pow (x / 2.0, 2 * m + k);
        }
        return (float) s;
    };
    const float beta = liveNorm (P::Fm) * liveNorm (P::Fm) * 7.5f * (0.9f + 0.1f * std::sin ((float) host.now() * 3.f));
    const float ratio = real (P::Ratio, liveNorm (P::Ratio));
    constexpr float maxH = 16.f;
    std::map<int, float> bars;
    for (int k = -8; k <= 8; ++k)
    {
        const float f = std::abs (1.f + (float) k * ratio);
        if (f > maxH || f < 0.25f) continue;
        bars[juce::roundToInt (f * 100.f)] += std::abs (bessel (std::abs (k), beta));
    }
    for (auto& [kf, a0] : bars)
    {
        const float f = (float) kf / 100.f, a = std::min (1.f, a0), x = 6.f + f / maxH * (w - 12.f);
        g.setColour (kf == 100 ? Pl.gold : withA (Pl.cream, 0.75f));
        g.fillRect (x - 1.5f, h - 6.f - a * (h - 12.f), 3.f, a * (h - 12.f));
    }
    g.setColour (mute (0.25f)); g.fillRect (4.f, h - 5.f, w - 8.f, 1.f);
}

// ---------------------------------------------------------------- network
void NetView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const float w = (float) getWidth(), h = (float) getHeight(), t = (float) host.now(), amt = liveNorm (P::Net);
    surface (g, getLocalBounds().toFloat());
    const int mode = (int) pr.value (P::NetMode);
    const juce::Colour col = mode == 1 ? Pl.cyan : (mode == 2 ? Pl.coral : Pl.cream);
    juce::Point<float> pts[7];
    for (int i = 0; i < 7; ++i) { const float a = (float) i / 7.f * kTwoPi + t * 0.2f; pts[i] = { w * 0.5f + std::cos (a) * w * 0.33f, h * 0.5f + std::sin (a) * h * 0.34f }; }
    for (int i = 0; i < 7; ++i)
    {
        const auto a = pts[i], b = pts[(i + 1) % 7];
        g.setColour (withA (col, 0.15f + 0.5f * amt));
        g.drawLine (a.x, a.y, b.x, b.y, mode == 2 ? 1.f + amt * 2.f : 1.f);
        const float u = std::fmod (t * (0.4f + amt * 2.4f) + (float) i * 0.37f, 1.f);
        const float r = 1.6f + amt * 1.4f;
        g.setColour (withA (col, 0.25f + 0.75f * amt));
        g.fillEllipse (a.x + (b.x - a.x) * u - r, a.y + (b.y - a.y) * u - r, r * 2.f, r * 2.f);
    }
    g.setColour (Pl.gold);
    for (auto& q : pts) g.fillEllipse (q.x - 3.f, q.y - 3.f, 6.f, 6.f);
}

// ---------------------------------------------------------------- fold
void FoldView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    const float w = (float) getWidth(), h = (float) getHeight(), t = (float) host.now(), f = liveNorm (P::Fold);
    surface (g, getLocalBounds().toFloat());
    const float gain = 1.f + 7.f * f, mixF = std::min (1.f, f * 4.f);
    auto F = [&] (float x) { return x + (std::sin (x * gain * kPi * 0.5f) - x) * mixF; };
    g.setColour (mute (0.18f)); g.drawLine (6.f, h - 6.f, w - 6.f, 6.f, 1.f);
    juce::Path p;
    for (int i = 0; i <= 100; ++i)
    {
        const float x = (float) i / 50.f - 1.f, y = F (x);
        const float px = w * 0.5f + x * (w * 0.5f - 8.f), py = h * 0.5f - y * (h * 0.5f - 6.f);
        if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    g.setColour (Pl.gold); g.strokePath (p, juce::PathStrokeType (1.8f));
    const float xi = std::sin (t * 2.3f), yi = F (xi);
    g.setColour (Pl.cream);
    g.fillEllipse (w * 0.5f + xi * (w * 0.5f - 8.f) - 3.2f, h * 0.5f - yi * (h * 0.5f - 6.f) - 3.2f, 6.4f, 6.4f);
}

// ---------------------------------------------------------------- filter
void FilterView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    surface (g, getLocalBounds().toFloat());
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
        if (differs) for (int i = 0; i < vv.nodes; i += 3) curve (vv.cut[(size_t) i], withA (Pl.amber, 0.12f + 0.35f * vv.w[(size_t) i]), 1.f, false);
    }
    curve (liveNorm (P::Cutoff), Pl.gold, 1.8f, true);
}

// ---------------------------------------------------------------- amp
void AmpView::paint (juce::Graphics& g)
{
    const auto& Pl = pal();
    auto& pr = host.proc();
    const auto& v = host.view();
    const float w = (float) getWidth(), h = (float) getHeight();
    surface (g, getLocalBounds().toFloat());
    const bool trig = pr.value (P::Trig) > 0.5f;
    const float A = tAtt (liveNorm (P::Att)), D = tDec (liveNorm (P::Dec)), R = tRel (liveNorm (P::Rel)), S = trig ? 1.f : liveNorm (P::Sus);
    auto sc = [] (float x) { return std::log (1.f + x * 8.f) / std::log (1.f + 40.f * 8.f); };
    const float wa = 6.f + sc (A) * (w * 0.6f), wd = trig ? 0.f : sc (D) * (w * 0.5f), ws = w * 0.18f, wr = sc (R) * (w * 0.6f);
    const float tot = wa + wd + ws + wr, k = (w - 10.f) / std::max (tot, w - 10.f);
    const float x0 = 5.f, y0 = h - 5.f, top = 6.f, yS = y0 - S * (y0 - top);
    juce::Path p;
    p.startNewSubPath (x0, y0);
    p.lineTo (x0 + wa * k, top);
    p.lineTo (x0 + (wa + wd) * k, yS);
    p.lineTo (x0 + (wa + wd + ws) * k, yS);
    p.lineTo (x0 + tot * k, y0);
    g.setColour (Pl.gold); g.strokePath (p, juce::PathStrokeType (1.8f));
    juce::Path f (p); f.lineTo (x0, y0); f.closeSubPath();
    g.setColour (withA (Pl.gold, 0.07f)); g.fillPath (f);
    for (const auto& vv : v.voices)
    {
        if (vv.note < 0) continue;
        float x, y;
        if (! vv.released)
        {
            const float el = vv.age;
            if (el < A) { x = x0 + el / A * wa * k; y = y0 - (el / A) * (y0 - top); }
            else if (el < A + D && ! trig) { const float fr = (el - A) / D; x = x0 + (wa + fr * wd) * k; y = top + fr * (yS - top); }
            else { const float fr = std::min (1.f, (el - A - D) / 3.f); x = x0 + (wa + wd + fr * ws) * k; y = yS; }
        }
        else { const float fr = std::min (1.f, vv.relAge / R); x = x0 + (wa + wd + ws + fr * wr) * k; y = y0 - vv.amp * (y0 - top); }
        g.setColour (Pl.cream); g.fillEllipse (x - 3.f, y - 3.f, 6.f, 6.f);
        g.setColour (withA (Pl.cream, 0.15f)); g.fillEllipse (x - 6.f, y - 6.f, 12.f, 12.f);
    }
}
} // namespace mz::ui
