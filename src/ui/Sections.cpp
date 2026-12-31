#include "Sections.h"
#include "../engine/Wavetable.h"

namespace mz::ui
{
namespace
{
float ease (double x) { const float u = (float) juce::jlimit (0.0, 1.0, x); return 1.f - (1.f - u) * (1.f - u) * (1.f - u); }
float c01 (double x) { return (float) juce::jlimit (0.0, 1.0, x); }
}

// ---------------------------------------------------------------- the wavetable's frames
FramesView::FramesView (UiHost& h)
    : Canvas (h, "the wavetable: its frames from first (front) to last (back). the bright one is the position you set, as soft and fm shape it; each dot under it is a node, where it reads")
{
    load = std::make_unique<Pill> (h, juce::String (juce::CharPointer_UTF8 ("tables\xe2\x80\xa6")), [this] { if (onLoad) onLoad(); });
    load->setHelp ("the tables: majonez's own and your library (Documents/majonez/Tables), by what they sound like, with a picture of each. or drop a file on the right of the window");
    load->setFontSize (10.f);
    addAndMakeVisible (*load);
}

TriggerView::TriggerView (UiHost& h, FieldView& f)
    : Canvas (h, "the hits: every dot is a node being hit (by the walls or the lanes), in its colour. newest on the right"), field (f)
{
    lanes = std::make_unique<Pill> (h, juce::String (juce::CharPointer_UTF8 ("lanes\xe2\x80\xa6")), [this] { if (onLanes) onLanes(); });
    lanes->setHelp ("the rhythm lanes: four rows of steps that hit bands of the swarm in time with the song (hits: lanes)");
    lanes->setFontSize (10.f);
    addAndMakeVisible (*lanes);
}

void TriggerView::resized()
{
    lanes->setBounds (getWidth() - lanes->idealWidth() - 2, getHeight() - 20, lanes->idealWidth(), 18);
}

// ---------------------------------------------------------------- play
PlayView::PlayView (UiHost& h)
    : Canvas (h, "how notes play: the lines are notes in time, left to right. poly stacks them; mono and legato keep one; glide slides between")
{
    legato = std::make_unique<Pill> (h, juce::String (juce::CharPointer_UTF8 ("legato\xe2\x80\xa6")), [this] { if (onLegato) onLegato(); });
    legato->setHelp ("poly legato: its 24 presets and its finer controls (the bend, the fades, the range)");
    legato->setFontSize (10.f);
    addChildComponent (*legato);
}
void PlayView::resized() { legato->setBounds (getWidth() - legato->idealWidth() - 2, getHeight() - 20, legato->idealWidth(), 18); }
void PlayView::tick()
{
    legato->setVisible ((int) host.proc().value (P::Mode) == 3);
    repaint();
}
void PlayView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const int mode = (int) pr.value (P::Mode);
    const float w = (float) getWidth(), h = (float) getHeight();
    const float glide = juce::jlimit (0.f, 1.f, pr.norm (P::Glide));
    const bool finger = pr.value (P::GlideFinger) > 0.5f;
    // three notes, one after another, the second over the first (overlapping) and the third after a gap
    const float x0 = 6.f, x1 = w * 0.62f, top = 8.f, bot = h - 8.f;
    struct N { float a, b, y; };
    const N notes[] = { { 0.f, 0.42f, 0.75f }, { 0.3f, 0.7f, 0.3f }, { 0.78f, 1.f, 0.55f } };
    auto X = [&] (float u) { return x0 + u * (x1 - x0); };
    auto Y = [&] (float v) { return top + v * (bot - top); };
    const float slide = 0.02f + glide * 0.2f;
    g.setFont (sans (9.5f, 400));
    if (mode == 0 || mode == 3)
    {
        // poly: each note its own line; poly legato: the new note takes over the nearest one (slides from it)
        for (int k = 0; k < 3; ++k)
        {
            const auto& n = notes[k];
            juce::Path p;
            float start = n.a;
            if (mode == 3 && k == 1)
            {
                p.startNewSubPath (X (n.a), Y (notes[0].y));
                p.quadraticTo (X (n.a + slide * 0.5f), Y (n.y), X (n.a + slide), Y (n.y));
                start = n.a + slide;
            }
            else p.startNewSubPath (X (start), Y (n.y));
            p.lineTo (X (mode == 3 && k == 0 ? notes[1].a + 0.04f : n.b), Y (n.y));
            g.setColour (withA (accent, 0.85f)); g.strokePath (p, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    else
    {
        // mono and legato: one line from note to note; the glide slides it (legato: only between notes that overlap
        // when overlap only is on; mono: always when glide is up)
        juce::Path p;
        p.startNewSubPath (X (0.f), Y (notes[0].y));
        for (int k = 1; k < 3; ++k)
        {
            const auto& n = notes[k];
            const bool overlaps = notes[k - 1].b > n.a;
            const bool slides = glide > 0.01f && (! finger || overlaps);
            p.lineTo (X (n.a), Y (notes[k - 1].y));
            if (! overlaps && k == 2) { p.startNewSubPath (X (n.a), Y (slides ? notes[k - 1].y : n.y)); }
            if (slides) p.quadraticTo (X (n.a + slide * 0.5f), Y (n.y), X (n.a + slide), Y (n.y));
            else p.lineTo (X (n.a), Y (n.y));
        }
        p.lineTo (X (1.f), Y (notes[2].y));
        g.setColour (withA (accent, 0.85f)); g.strokePath (p, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // the voices: one dot each, lit for a note sounding (in its colour)
    const auto& v = host.view();
    const int nv = mode == 0 || mode == 3 ? (int) pr.value (P::Voices) : 1;
    float x = x1 + 22.f, y = top + 4.f;
    int k = 0;
    for (const auto& vv : v.voices)
        if (vv.note >= 0 && k < nv) { g.setColour (host.keyColour (vv.note)); g.fillEllipse (x + (float) (k % 8) * 12.f, y + (float) (k / 8) * 12.f, 7.f, 7.f); ++k; }
    for (; k < nv; ++k) { g.setColour (withA (accent, 0.3f)); g.drawEllipse (x + (float) (k % 8) * 12.f, y + (float) (k / 8) * 12.f, 7.f, 7.f, 1.f); }
    g.setColour (C::quiet);
    g.drawText (juce::String (nv) + (nv == 1 ? " voice" : " voices") + (pr.value (P::SwarmMode) > 0.5f ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 one swarm")) : juce::String()),
                juce::Rectangle<float> (x, y + 26.f, w - x, 12.f), juce::Justification::centredLeft, false);
}

void FramesView::resized()
{
    load->setBounds (getWidth() - load->idealWidth() - 2, getHeight() - 20, load->idealWidth(), 18);
}

void FramesView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto& v = host.view();
    const auto& tb = pr.tableNow();
    const int n = tb.frames();
    const float W = (float) getWidth(), H = (float) getHeight();
    const int K = std::min (n, 12);
    const float dx = 4.5f, dy = 1.5f, fw = W * 0.5f, x0 = 4.f, base = H - 8.f, amp = (H - 10.f - (float) (K - 1) * dy) * 0.48f;
    float pts[97];
    auto frameAt = [&] (float pos01, float depth, juce::Colour c, float lw) {
        tb.preview (pos01, pts, 96);
        pts[96] = pts[0];
        const float ox = x0 + depth * dx, oy = base - amp - depth * dy;
        juce::Path p;
        for (int i = 0; i <= 96; ++i)
        {
            const float x = ox + (float) i / 96.f * fw, y = oy - pts[i] * amp;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (c); g.strokePath (p, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    // the frames, back to front
    for (int k = K - 1; k >= 0; --k)
    {
        const float u = K > 1 ? (float) k / (float) (K - 1) : 0.f;
        frameAt (u, (float) k, withA (C::sub, 0.07f + 0.1f * (1.f - u)), 1.f);
    }
    // where the nodes read (the newest note), and the position you set
    const float depthOf = (float) std::max (1, K - 1);
    const float pos = liveNorm (P::Position);
    std::vector<std::pair<float, juce::Colour>> marks;
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        const int step = std::max (1, vv.nodes / 12);
        bool differs = false;
        for (int i = 0; i < vv.nodes; i += step)
        {
            marks.push_back ({ vv.pos[(size_t) i], host.nodeColour (v.newest, i) });
            differs = differs || std::abs (vv.pos[(size_t) i] - pos) > 0.004f;
        }
        if (differs) for (size_t k = 0; k < marks.size(); k += 3) frameAt (marks[k].first, marks[k].first * depthOf, withA (marks[k].second, 0.45f), 1.f);
    }
    // the second table's wave there, if some of the nodes read it
    const bool second = pr.uses (P::Lean);
    if (second)
    {
        pr.tableNow (1).preview (pos, pts, 96);
        pts[96] = pts[0];
        const float ox = x0 + pos * depthOf * dx, oy = base - amp - pos * depthOf * dy;
        juce::Path p;
        for (int i = 0; i <= 96; ++i) { const float x = ox + (float) i / 96.f * fw, y = oy - pts[i] * amp; if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
        g.setColour (withA (C::cream, 0.55f)); g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // the position you set: the wave as it is, and over it what soft and the fm make of it now (the newest note's, as its fm
    // fades), one cycle on a note in the middle
    const float soft = liveNorm (P::FmSoft);
    const float k = liveNorm (P::Fm) * (v.newest >= 0 ? v.voices[(size_t) v.newest].fmFade : 1.f);
    const bool made = soft > 0.004f || k > 0.004f;
    frameAt (pos, pos * depthOf, made ? withA (accent, 0.38f) : accent, made ? 1.f : 1.7f);
    if (made)
    {
        float r = synthParam (P::Ratio).fromNorm (liveNorm (P::Ratio));
        if (pr.value (P::RatioSteps) > 0.5f) r = stepRatio (r);
        const bool first = pr.value (P::FmFirst) > 0.5f;
        const float deep = first ? 0.f : fmDepth (k, r, 200.f);
        constexpr int M = 240;
        float wv[M + 1];
        tb.shaped (pos, soft, deep * (1.f - kFmBite), first ? k * k * 1.2f : deep * kFmBite / kTwoPi, r, first ? 0.f : 0.125f, wv, M);
        wv[M] = r == std::floor (r) ? wv[0] : wv[M - 1];
        float top = 1.f;
        for (float y : wv) top = std::max (top, std::abs (y));
        const float ox = x0 + pos * depthOf * dx, oy = base - amp - pos * depthOf * dy;
        juce::Path p;
        for (int i = 0; i <= M; ++i)
        {
            const float x = ox + (float) i / (float) M * fw, y = oy - wv[i] / top * amp;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (accent); g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // the frame axis under the stack, a dot per node on it
    const float ax0 = x0 + fw * 0.5f, ay0 = base + 5.f;
    g.setColour (withA (C::sub, 0.2f));
    g.drawLine (ax0, ay0, ax0 + depthOf * dx, ay0 - depthOf * dy, 1.f);
    for (const auto& m : marks)
    {
        const float x = ax0 + m.first * depthOf * dx, y = ay0 - m.first * depthOf * dy;
        g.setColour (m.second); g.fillEllipse (x - 2.f, y - 2.f, 4.f, 4.f);
    }
    {
        const float x = ax0 + pos * depthOf * dx, y = ay0 - pos * depthOf * dy;
        g.setColour (accent); g.drawEllipse (x - 3.5f, y - 3.5f, 7.f, 7.f, 1.2f);
    }
    // which table, which frame
    const float tx = x0 + fw + depthOf * dx + 14.f;
    g.setFont (sans (11.f, 500)); g.setColour (accent);
    g.drawText (tb.name, juce::Rectangle<float> (tx, 2.f, W - tx, 14.f), juce::Justification::centredLeft, true);
    const int f = juce::jlimit (1, n, (int) std::lround (pos * (float) (n - 1)) + 1);
    const juce::Rectangle<float> l2 (tx, 17.f, W - tx, 13.f), l3 (tx, 30.f, W - tx, 13.f);
    if (second)
    {
        // (the second table's name in the colour of its wave)
        g.setFont (sans (11.f, 400)); g.setColour (withA (C::cream, 0.8f));
        g.drawText ("+ " + pr.tableNow (1).name, l2, juce::Justification::centredLeft, true);
        g.setFont (mono (10.5f, 400)); g.setColour (C::quiet);
        g.drawText ("at " + juce::String (f) + " / " + juce::String (n), l3, juce::Justification::centredLeft, false);
        return;
    }
    g.setFont (mono (10.5f, 400)); g.setColour (C::body);
    g.drawText (juce::String (n) + (n == 1 ? " frame" : " frames"), l2, juce::Justification::centredLeft, false);
    g.setColour (C::quiet);
    g.drawText ("at " + juce::String (f), l3, juce::Justification::centredLeft, false);
}

// ---------------------------------------------------------------- what the Observer hears
void ReachView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto& v = host.view();
    const float W = (float) getWidth(), H = (float) getHeight();
    const float reach = 18.f + synthParam (P::Reach).fromNorm (liveNorm (P::Reach)) * 150.f * 1.4f;     // field pixels at 150 a unit
    const float focus = synthParam (P::Focus).fromNorm (liveNorm (P::Focus));
    const float far = 2.2f * 18.f + 2.2f * 150.f * 1.4f;          // the axis: out to twice the longest reach
    const float x0 = 8.f, x1 = W - 8.f, y0 = H - 8.f, y1 = 6.f;
    auto X = [&] (float d) { return x0 + juce::jlimit (0.f, 1.f, d / far) * (x1 - x0); };
    auto Y = [&] (float gain) { return y0 - gain * (y0 - y1); };
    auto gainAt = [&] (float d) { float w = std::max (0.f, 1.f - d / reach); w = w * w * (3.f - 2.f * w); return 1.f + (w - 1.f) * focus; };
    g.setColour (withA (C::sub, 0.18f)); g.drawLine (x0, y0, x1, y0, 1.f);
    g.setColour (withA (C::amber, 0.12f)); g.fillRect (juce::Rectangle<float> (x0, y1, X (reach) - x0, y0 - y1));
    juce::Path p;
    for (int i = 0; i <= 80; ++i)
    {
        const float d = (float) i / 80.f * far;
        if (i == 0) p.startNewSubPath (X (d), Y (gainAt (d))); else p.lineTo (X (d), Y (gainAt (d)));
    }
    g.setColour (accent); g.strokePath (p, juce::PathStrokeType (1.6f));
    // each node where it is (its distance, from how much the Observer hears it)
    if (v.newest >= 0)
    {
        const auto& vv = v.voices[(size_t) v.newest];
        for (int i = 0; i < vv.nodes; ++i)
        {
            const float w = vv.w[(size_t) i];
            float d;
            if (w <= 0.001f) d = reach * (1.08f + 0.5f * std::fmod ((float) i * 0.618f, 1.f));
            else
            {
                // the smoothstep backwards (Newton)
                float u = w;
                for (int k = 0; k < 6; ++k) { const float f = u * u * (3.f - 2.f * u) - w, df = 6.f * u * (1.f - u); if (df > 1e-4f) u = juce::jlimit (0.f, 1.f, u - f / df); }
                d = (1.f - u) * reach;
            }
            const float gain = 1.f + (w - 1.f) * focus;
            g.setColour (host.nodeColour (v.newest, i)); g.fillEllipse (X (d) - 2.5f, Y (gain) - 2.5f, 5.f, 5.f);
        }
    }
    g.setFont (sans (10.f, 400)); g.setColour (C::quiet);
    g.drawText (juce::String (juce::CharPointer_UTF8 ("near \xe2\x86\x92 far from the Observer")), juce::Rectangle<float> (x1 - 200.f, y1 - 2.f, 198.f, 12.f), juce::Justification::centredRight, false);
    juce::ignoreUnused (pr);
}

// ---------------------------------------------------------------- the path
void MotionView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const float W = (float) getWidth(), H = (float) getHeight(), cx = W * 0.5f, cy = H * 0.5f, rx = W * 0.36f, ry = H * 0.4f;
    const int path = (int) pr.value (P::Path);
    const float t = (float) host.now();
    auto at = [&] (float a, float k) -> juce::Point<float> {
        switch (path)
        {
            case 1: return { cx + std::sin (a) * rx, cy + std::sin (2.f * a) * ry * 0.9f };                     // figure 8
            case 2: { const float r = 0.35f + 0.65f * std::fmod (a / kTwoPi + k, 1.f); return { cx + std::cos (a) * rx * r, cy + std::sin (a) * ry * r }; }   // spiral
            case 3: return { cx + std::sin (a) * rx, cy + ry * 0.6f - std::cos (a) * std::cos (a) * ry * 0.9f };  // swing
            case 4: return { cx + (std::sin (a) * 0.6f + std::sin (a * 2.3f + 1.f) * 0.4f) * rx, cy + (std::cos (a * 1.3f) * 0.6f + std::sin (a * 3.1f) * 0.4f) * ry };   // wander
            default: return { cx + std::cos (a) * rx, cy + std::sin (a) * ry };                                // orbit
        }
    };
    juce::Path p;
    for (int i = 0; i <= 160; ++i)
    {
        const auto q = at ((float) i / 160.f * kTwoPi, 0.f);
        if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
    }
    g.setColour (withA (accent, 0.55f)); g.strokePath (p, juce::PathStrokeType (1.3f));
    // a few nodes along it, at the speed you set, shaken by chaos, held still by strobe
    const float speed = liveNorm (P::Speed), chaos = liveNorm (P::Chaos), strobe = pr.value (P::Strobe);
    float tt = t;
    if (strobe > 0.01f) { const float s = strobeSec (strobe); tt = std::floor (t / s) * s; }
    const float rate = Swarm::orbitRate (speed);
    for (int k = 0; k < 6; ++k)
    {
        const float a = tt * rate * (0.8f + 0.1f * (float) k) + (float) k * kTwoPi / 6.f;
        auto q = at (a, (float) k / 6.f);
        q += { chaos * 6.f * std::sin (tt * 7.f + (float) k * 2.1f), chaos * 4.f * std::cos (tt * 5.3f + (float) k) };
        g.setColour (k == 0 ? C::cream : withA (accent, 0.85f));
        g.fillEllipse (q.x - 3.f, q.y - 3.f, 6.f, 6.f);
    }
}

// ---------------------------------------------------------------- refract: the five kinds
void RefractView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const int kind = (int) pr.value (P::RefKind);
    const auto t = (float) host.now();
    static const char* names[kKinds] = { "pool", "stones", "soap", "prism", "mirrors" };
    for (int k = 0; k < kKinds; ++k)
    {
        const auto r = cell (k);
        const bool on = k == kind, lit = on || k == hoverK;
        const float a = on ? 1.f : (lit ? 0.75f : 0.42f), live = on ? t : 0.f;
        if (lit) { g.setColour (withA (accent, on ? 0.10f : 0.05f)); g.fillRoundedRectangle (r, 9.f); }
        if (on) { g.setColour (withA (accent, 0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), 9.f, 1.f); }
        const float cx = r.getCentreX(), cy = r.getY() + 17.f;
        g.setColour (withA (accent, a));
        switch ((Refract) k)
        {
            case Refract::Pool:
            {
                // ripples, and a point where the light gathers
                for (int j = 0; j < 3; ++j)
                {
                    const float u = std::fmod (live * 0.35f + (float) j / 3.f + 0.2f, 1.f), rr = 4.f + u * 20.f;
                    g.setColour (withA (accent, a * (0.75f - 0.65f * u))); g.drawEllipse (cx - rr, cy - rr * 0.48f, rr * 2.f, rr * 0.96f, 1.1f);
                }
                g.setColour (withA (C::cream, a)); g.fillEllipse (cx - 2.f, cy - 2.f, 4.f, 4.f);
                break;
            }
            case Refract::Stones:
            {
                juce::Path p; p.addPolygon ({ cx, cy }, 6, 10.f, 0.15f * std::sin (live * 0.9f));
                g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
                juce::Path q; q.addPolygon ({ cx, cy }, 3, 5.f, live * 0.4f);
                g.setColour (withA (accent, a * 0.55f)); g.strokePath (q, juce::PathStrokeType (1.f, juce::PathStrokeType::curved));
                break;
            }
            case Refract::Soap:
            {
                const float s = 0.5f + 0.5f * std::sin (kTwoPi * (on ? pr.engine.synth.soapPhase() : 0.1f));
                for (int j = 0; j < 2; ++j)
                {
                    const float rr = j == 0 ? 10.5f : 5.5f, x = cx + (j == 0 ? -5.f : 11.f), y = cy + (j == 0 ? 0.f : 4.f);
                    juce::ColourGradient cg (withA (rainbow (std::fmod (0.15f + 0.6f * s + 0.2f * (float) j, 1.f)), a), x - rr, y - rr, withA (rainbow (std::fmod (0.6f + 0.6f * s, 1.f)), a), x + rr, y + rr, false);
                    g.setGradientFill (cg); g.drawEllipse (x - rr, y - rr, rr * 2.f, rr * 2.f, 1.5f);
                }
                break;
            }
            case Refract::Prism:
            {
                g.drawLine (cx - 27.f, cy + 7.f, cx - 5.f, cy + 1.f, 1.2f);
                for (int j = 0; j < 5; ++j) { g.setColour (withA (rainbow ((float) j / 4.f), a * 0.9f)); g.drawLine (cx + 4.f, cy, cx + 27.f, cy - 6.f + (float) j * 4.f, 1.3f); }
                juce::Path p; p.addTriangle (cx, cy - 10.f, cx + 10.f, cy + 8.f, cx - 10.f, cy + 8.f);
                g.setColour (C::win); g.fillPath (p);
                g.setColour (withA (accent, a)); g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
                break;
            }
            case Refract::Mirrors:
            {
                const float tw = pr.value (P::Twinkle);
                for (int j = 0; j < 5; ++j)
                {
                    const float fl = on && j > 0 ? 1.f - tw * (0.5f + 0.5f * std::sin (live * (5.f + 1.3f * (float) j) + (float) j * 2.f)) : 1.f;
                    const float x = cx - 22.f + (float) j * 11.f, rr = 4.6f - 0.8f * (float) j;
                    g.setColour (withA (j == 0 ? C::cream : accent, a * fl * (1.f - 0.15f * (float) j))); g.fillEllipse (x - rr, cy + 3.f - 2.2f * (float) j - rr, rr * 2.f, rr * 2.f);
                }
                break;
            }
        }
        g.setFont (sans (10.5f, on ? 500 : 400)); g.setColour (on ? accent : (lit ? C::cream : C::quiet));
        g.drawText (names[k], r.withTop (r.getBottom() - 16.f), juce::Justification::centredTop, false);
    }
}

void RefractView::mouseMove (const juce::MouseEvent& e)
{
    const int k = cellAt (e.position);
    if (k == hoverK) return;
    hoverK = k;
    static const char* what[kKinds] = { "pool: the twin is one pure overtone of its node, ringing out as the light gathers and turning into others as it goes round",
                                        "stones: the twin sings a clean interval above its node: none, a fourth, a fifth, or more than an octave, by the stone",
                                        "soap: a film round each node sweeps slowly through its overtones, the whole swarm together",
                                        "prism: the high half of a node's sound leaves the low half and flies somewhere else",
                                        "mirrors: a trail of soft copies, high above, each later and further out; with twinkle up, they flicker like stars" };
    if (k >= 0) host.showHelpIn (what[k], accent);
}

void RefractView::mouseUp (const juce::MouseEvent& e)
{
    const int k = cellAt (e.position);
    if (k < 0) return;
    if (auto* p = host.proc().param (P::RefKind)) { p->beginChangeGesture(); host.proc().setValue (P::RefKind, (float) k); p->endChangeGesture(); }
    repaint();
}

// ---------------------------------------------------------------- the hits
void TriggerView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const float W = (float) getWidth(), H = (float) getHeight();
    const double t = host.now();
    const bool on = pr.value (P::Trig) > 0.5f;
    for (int k = 0; k < 16; ++k) { const float x = 8.f + (float) k * (W - 16.f) / 15.f; g.setColour (withA (C::sub, 0.16f)); g.fillRect (x - 0.5f, H - 10.f, 1.f, 6.f); }
    if (! on)
    {
        g.setFont (sans (10.5f, 400)); g.setColour (C::quiet);
        g.drawFittedText ("hits off: every node sounds all the time. walls or lanes: a node sounds only when it is hit, so the swarm plays itself",
                          juce::Rectangle<int> (8, 4, (int) W - 16, (int) H - 16), juce::Justification::centredLeft, 2);
        return;
    }
    // the last 3 seconds, newest on the right; hits close together stack up
    std::vector<float> lastX;
    std::vector<int> stack;
    for (const auto& h : field.hits)
    {
        const float age = (float) (t - h.t);
        if (age > 3.f) continue;
        const float x = W - 8.f - age / 3.f * (W - 16.f);
        int level = 0;
        for (size_t k = 0; k < lastX.size(); ++k) if (std::abs (lastX[k] - x) < 5.f) level = std::max (level, stack[k] + 1);
        lastX.push_back (x); stack.push_back (level);
        const float y = H - 16.f - (float) (level % 6) * 7.f;
        const float fresh = c01 (1.0 - age / 0.3);
        g.setColour (mixC (h.c, juce::Colours::white, fresh * 0.8f).withAlpha (0.35f + 0.65f * (1.f - age / 3.f)));
        g.fillEllipse (x - 3.5f, y - 3.5f, 7.f, 7.f);
    }
    g.setColour (accent); g.fillRect (W - 8.f, 4.f, 1.f, H - 8.f);
}

// ---------------------------------------------------------------- the sections
namespace
{
// two controls that share one cell, half each: the first, the second
constexpr int kPairs[][2] = { { P::Spread, P::SpreadDn }, { P::ObsX, P::ObsY }, { P::Beam, P::BeamSweep },
                              { P::SmpTune, P::SmpFine }, { P::SmpStart, P::SmpEnd }, { P::SmpLoopA, P::SmpLoopB }, { P::SmpSpot, P::SmpPlace }, { P::SmpGrain, P::SmpDensity }, { P::Doppler, P::Spring },
                              { P::NodeStart, P::StartBy }, { P::Ratio, P::FmSoft }, { P::Fold, P::Anchor }, { P::FEnvAmt, P::FEnvVel }, { P::FEnvA, P::FEnvD }, { P::FEnvS, P::FEnvR } };
}

// (with one of the two not shown, the other takes the whole cell)
bool Sections::halfFirst (int p) const { for (const auto& q : kPairs) if (q[0] == p) return shown (p) && shown (q[1]); return false; }
bool Sections::halfSecond (int p) const { for (const auto& q : kPairs) if (q[1] == p) return shown (p) && shown (q[0]); return false; }

Sections::Sections (UiHost& h, FieldView& field) : host (h)
{
    pitch = std::make_unique<PitchView> (h, "each dot is a node's pitch around the note you play, in its colour. the faint lines are where they snap");
    frames = std::make_unique<FramesView> (h);
    frames->onLoad = [this] { if (onLoadTable) onLoadTable (0); };
    sample = std::make_unique<SampleView> (h);
    sample->onLoad = [this] { if (onLoadSample) onLoadSample(); };
    sample->onEdit = [this] { if (onEditSample) onEditSample(); };
    filter = std::make_unique<FilterView> (h, "the filter on every node: the bright curve is what you set; the faint ones, nodes whose cutoff something moves. on the right, the filter's own envelope: each dot a note");
    amp = std::make_unique<AmpView> (h, "the amp envelope. each dot is a note you hold, in its colour, travelling along it");
    reach = std::make_unique<ReachView> (h, "how much the Observer hears at each distance: reach is how far, focus how much less the far ones get. each dot is a node");
    motion = std::make_unique<MotionView> (h, "the path the nodes take, at their speed. chaos shakes them; strobe holds them still between frames");
    refract = std::make_unique<RefractView> (h);
    trigger = std::make_unique<TriggerView> (h, field);
    trigger->onLanes = [this] { if (onLanes) onLanes(); };
    play = std::make_unique<PlayView> (h);
    play->onLegato = [this] { if (onLegato) onLegato(); };
    struct Def { int id; std::vector<int> params; Canvas* viz; const char* glyph; };
    const Def defs[] = {
        { SVoices, { P::Nodes, P::Snap, P::Spread, P::SpreadDn, P::Tune, P::Detune, P::Octave, P::Fine, P::Doppler, P::Spring, P::Pan, P::Width }, pitch.get(), "M8 14V12M21 14V8.8M34 14V6.4M47 14V2.4" },
        { STimbre, { P::Table, P::Position, P::Table2, P::Lean, P::Fm, P::Ratio, P::FmSoft, P::FmFade, P::Fold, P::Anchor, P::Net, P::NetMode }, frames.get(), "M4 12L16 3L16 12L28 3L28 12L40 3L40 12L52 3" },
        { SSample, { P::SmpMix, P::SmpMode, P::SmpRoot, P::SmpTune, P::SmpFine, P::SmpTrack, P::SmpLoop, P::SmpSpot, P::SmpPlace, P::SmpSpeed, P::SmpGrain, P::SmpDensity, P::SmpJitter,
                     P::SmpStart, P::SmpEnd, P::SmpLoopA, P::SmpLoopB, P::SmpFade, P::SmpStagger }, sample.get(), "M4 8V8.1M9 5V11M14 2V14M19 6V10M24 3V13M29 6.5V9.5M34 5V11M39 7V9M44 6V10M49 7.5V8.5M53 8V8.1" },
        { SFilter, { P::FMode, P::FModel, P::Cutoff, P::Res, P::KeyTrack, P::Noise, P::FQuant, P::FEnvAmt, P::FEnvVel, P::FEnvA, P::FEnvD, P::FEnvS, P::FEnvR }, filter.get(), "M2 6H30Q38 6 42 3Q46 12 54 14" },
        { SEnvelope, { P::Att, P::Dec, P::Sus, P::Rel, P::NodeAtt, P::NodeRel, P::NodeLen, P::NodeStart, P::StartBy, P::VelSens, P::Level }, amp.get(), "M2 14L8 2L18 8H40L54 14" },
        { SField, { P::ObsX, P::ObsY, P::Reach, P::Focus, P::ObsMove, P::ObsPace, P::Beam, P::BeamSweep, P::Bound, P::Shape, P::Scale, P::Spin }, reach.get(), "" },
        { SMotion, { P::Speed, P::Chaos, P::Impact, P::Path, P::Orbit, P::Scatter, P::Gravity, P::Repel, P::Strobe }, motion.get(), "M4 8C12 -2 20 18 28 8S44 -2 52 8" },
        { SRefract, { P::Refr, P::RefNear, P::RefDist, P::RefTurn, P::PoolHz, P::Stone, P::SoapRate, P::PrismCut, P::Twinkle }, refract.get(), "M2 14L22 8M22 8L52 2M22 8L54 7M22 8L54 12" },
        { STrigger, { P::Trig, P::Sees, P::RytmOn, P::RytmDiv, P::RytmTuning, P::RytmFold, P::RytmLen, P::RytmDepth }, trigger.get(), "M4 14V8M11 14V12M18 14V4M25 14V12M32 14V8M39 14V12M46 14V4M53 14V12" },
        { SPlay, { P::Mode, P::Voices, P::Glide, P::GlideFinger, P::SwarmMode, P::SeedLock, P::LegStyle, P::LegTime, P::LegXfade, P::LegWindow }, play.get(),
          "M4 12H16C24 12 26 4 34 4H52" } };
    for (int k = 0; k < (int) secs.size(); ++k)
    {
        auto s = std::make_unique<Sec>();
        s->id = defs[k].id;
        s->params = defs[k].params;
        s->viz = defs[k].viz;
        if (k == SField) { s->glyph.addEllipse (22.f, 2.f, 12.f, 12.f); s->glyph.addEllipse (27.f, 7.f, 2.f, 2.f); }
        else s->glyph = juce::Drawable::parseSVGPath (defs[k].glyph);
        const auto hue = sectionHue (s->id);
        s->viz->setLook (hue, true);
        s->holder.addAndMakeVisible (s->viz);
        s->holder.setInterceptsMouseClicks (false, true);
        for (int p : s->params)
        {
            auto kn = std::make_unique<Knob> (h, p, 30.f);
            kn->setBar (hue);
            if (p == P::Speed || p == P::Spin) kn->setHelp (synthParam (p).help + ". in time (the top bar), it takes a step of the song's grid");
            if (p == P::Table || p == P::Table2) kn->onLoad = [this, p] { if (onLoadTable) onLoadTable (p == P::Table2 ? 1 : 0); };
            if (p == P::SpreadDn) kn->setLabel ("down");          // it sits right beside "spread up"
            if (p == P::ObsX) kn->setLabel ("x");                  // x and y share a cell
            if (p == P::ObsY) kn->setLabel ("y");
            if (p == P::ObsPace) kn->setHelp (synthParam (p).help + ". in time (the top bar), a round takes a step of the song's grid");
            if (p == P::GlideFinger) kn->setLabel ("overlap only");
            if (p == P::Bound) kn->setLabel ("boundary");
            if (p == P::SmpLoopA) kn->setLabel ("from");
            if (p == P::SmpLoopB) kn->setLabel ("to");
            if (p == P::FEnvAmt) kn->setLabel ("env");
            kn->onTouch = [this] (int prm) { if (onTouch) onTouch (prm); };
            s->holder.addAndMakeVisible (*kn);
            s->bars.push_back (std::move (kn));
        }
        s->contentH = heightOf (*s);
        addChildComponent (s->holder);
        secs[(size_t) k] = std::move (s);
    }
    shownH.fill (0.f);
    shownH[(size_t) openK] = (float) secs[(size_t) openK]->contentH;
    shownSig = shownNow();
    openAt = -9.0;
}

// a bar that does nothing in the present setting is not shown
bool Sections::shown (int p) const
{
    auto& pr = host.proc();
    const int mode = (int) pr.value (P::Mode);
    if (p == P::Shape || p == P::Scale || p == P::Spin) return pr.value (P::Bound) > 0.5f;       // (no Boundary: nothing to shape)
    if (p == P::StartBy) return pr.uses (P::NodeStart);                                          // (the nodes start together: no first)
    if (p == P::Voices) return mode == 0 || mode == 3;                                           // (mono and legato: one voice)
    if (p == P::LegStyle || p == P::LegTime || p == P::LegXfade || p == P::LegWindow) return mode == 3;
    if (p >= P::RefDist && p <= P::Twinkle)
    {
        // refract: each kind its own control; the soap's film stays round its node
        const auto kind = (Refract) (int) pr.value (P::RefKind);
        if (p == P::RefDist || p == P::RefTurn) return kind != Refract::Soap;
        return p == (kind == Refract::Pool ? P::PoolHz : kind == Refract::Stones ? P::Stone : kind == Refract::Soap ? P::SoapRate : kind == Refract::Prism ? P::PrismCut : P::Twinkle);
    }
    if (p >= P::SmpMix && p <= P::SmpJitter)
    {
        // the recording: none, no controls; else what its way of playing uses
        if (pr.sample == nullptr) return false;
        const int way = (int) pr.value (P::SmpMode), loop = (int) pr.value (P::SmpLoop);
        if (p == P::SmpStagger) return way == 0;
        if (p == P::SmpFade) return way == 0 && (loop == 1 || loop == 3);
        if (p == P::SmpLoopA || p == P::SmpLoopB) return way == 0 && loop != 0;          // (grains and partials: the handles in the picture)
        if (p == P::SmpStart || p == P::SmpEnd) return way != 1;
        if (p == P::SmpSpot || p == P::SmpSpeed) return way != 0;
        if (p == P::SmpPlace || p == P::SmpGrain || p == P::SmpDensity || p == P::SmpJitter) return way == 1;
    }
    return true;
}
juce::String Sections::shownNow() const
{
    juce::String sig;
    for (const auto& s : secs) for (int p : s->params) sig << (shown (p) ? "1" : "0");
    return sig;
}
int Sections::heightOf (const Sec& s) const
{
    int cells = 0;
    for (int p : s.params) if (shown (p) && ! halfFirst (p)) ++cells;     // a pair shares a cell
    const int rows = (cells + 1) / 2;
    return kViz + 6 + rows * Knob::kBarH + 4;
}

std::vector<Knob*> Sections::allBars() const
{
    std::vector<Knob*> v;
    for (const auto& s : secs) for (const auto& b : s->bars) v.push_back (b.get());
    return v;
}

void Sections::open (int k)
{
    k = juce::jlimit (0, (int) secs.size() - 1, k);
    if (k == openK) return;
    closingK = openK; closeAt = host.now();
    openK = k; openAt = host.now();
    resized();
}

// a click on the open one's header closes it (all of them can be shut)
void Sections::toggle (int k)
{
    if (k != openK) { open (k); return; }
    closingK = openK; closeAt = host.now();
    openK = -1;
    resized();
}

void Sections::resized()
{
    const int W = getWidth();
    float y = 0.f;
    const int colW = (W - 8) / 2;
    for (int k = 0; k < (int) secs.size(); ++k)
    {
        auto& s = *secs[(size_t) k];
        y += (float) kHead;
        const int hgt = (int) std::round (shownH[(size_t) k]);
        s.holder.setVisible (hgt > 0);
        s.holder.setBounds (0, (int) y, W, std::max (0, hgt));
        s.viz->setBounds (0, 0, W, kViz);
        // a pair (spread up and down, the Observer's x and y, the beam and its sweep) shares one cell, half each
        int cell = 0;
        for (size_t j = 0; j < s.bars.size(); ++j)
        {
            const int col = cell % 2, row = cell / 2;
            const int x = col * (colW + 8), yy = kViz + 6 + row * Knob::kBarH;
            const int p = s.params[j];
            s.bars[j]->setVisible (shown (p));
            if (! shown (p)) continue;
            if (p == P::NodeStart) s.bars[j]->setLabel (halfFirst (p) ? juce::String ("start") : synthParam (p).name);
            if (halfFirst (p)) { s.bars[j]->setBounds (x, yy, (colW - 4) / 2, Knob::kBarH); continue; }
            if (halfSecond (p)) { s.bars[j]->setBounds (x + (colW + 4) / 2, yy, colW - (colW + 4) / 2, Knob::kBarH); ++cell; continue; }
            s.bars[j]->setBounds (x, yy, colW, Knob::kBarH);
            ++cell;
        }
        y += shownH[(size_t) k];
    }
}

void Sections::tick()
{
    const double t = host.now();
    bool moved = false;
    for (int k = 0; k < (int) secs.size(); ++k)
    {
        auto& s = *secs[(size_t) k];
        float age = 0.f;
        if (k == openK) age = ease ((t - openAt) / 0.26);
        else if (k == closingK) age = 1.f - ease ((t - closeAt) / 0.2);
        const float hgt = (float) s.contentH * age;
        if (std::abs (hgt - shownH[(size_t) k]) > 0.01f) { shownH[(size_t) k] = hgt; moved = true; }
        if (k == openK || k == closingK)
        {
            s.viz->setAlpha (age);
            for (size_t j = 0; j < s.bars.size(); ++j)
                s.bars[j]->setAlpha (k == openK ? c01 ((t - openAt - 0.05 * (double) (j / 2)) / 0.2) : 1.f);
        }
    }
    if (closingK >= 0 && t - closeAt > 0.2) closingK = -1;
    // bars come and go with the setting (no Boundary, the poly legato controls): the sections take their new heights
    {
        const auto sig = shownNow();
        if (sig != shownSig)
        {
            shownSig = sig;
            for (auto& sc : secs) sc->contentH = heightOf (*sc);
            moved = true;
        }
    }
    // the first fm: said on its bar
    {
        const bool first = host.proc().value (P::FmFirst) > 0.5f;
        if (first != fmFirst)
        {
            fmFirst = first;
            for (auto& b : secs[(size_t) STimbre]->bars)
                if (b->getParam() == P::Fm)
                {
                    b->setLabel (first ? juce::String ("fm (first)") : synthParam (P::Fm).name);
                    b->setHelp (first ? juce::String ("fm amount: this sound has the first fm, as it was made with. right-click for the new one: smoother, and even along the knob") : synthParam (P::Fm).help);
                }
        }
    }
    // the network: the first fm said on its bar, and what the amount does in pull
    {
        const int mode = (int) host.proc().value (P::NetMode), now = mode == 3 ? 2 : (mode == 0 && host.proc().value (P::NetFirst) > 0.5f ? 1 : (mode == 1 && host.proc().value (P::RingFirst) > 0.5f ? 3 : (mode == 2 && host.proc().value (P::DriveFirst) > 0.5f ? 4 : 0)));
        if (now != netShown)
        {
            netShown = now;
            for (auto& b : secs[(size_t) STimbre]->bars)
                if (b->getParam() == P::Net)
                {
                    b->setLabel (now == 1 || now >= 3 ? juce::String ("network (first)") : synthParam (P::Net).name);
                    b->setHelp (now == 1 ? juce::String ("network amount: this sound has the first network fm, as it was made with. right-click for the new one: clear instead of rough")
                                : now == 3 ? juce::String ("network amount: this sound has the first network ring, as it was made with. right-click for the new one: as loud all the way up")
                                : now == 4 ? juce::String ("network amount: this sound has the first network drive, as it was made with. right-click for the new one: it no longer chokes near the top")
                                : now == 2 ? juce::String ("network amount: from how far nodes pull each other into tune. low: only when they nearly touch. all the way up: the whole swarm")
                                           : synthParam (P::Net).help);
                }
        }
    }
    // the envelope with the trigger on: what each control does then
    {
        const bool trig = host.proc().value (P::Trig) > 0.5f;
        if (trig != envTrig)
        {
            envTrig = trig;
            for (auto& b : secs[(size_t) SEnvelope]->bars)
            {
                const int p = b->getParam();
                if (p == P::NodeAtt) b->setHelp (trig ? "node attack: how each hit rises (hits are on)" : synthParam (p).help);
                if (p == P::NodeRel) b->setHelp (trig ? "node release: how long each hit rings (hits are on)" : synthParam (p).help);
                if (p == P::Sus) { b->setLabel (trig ? "between hits" : "sustain"); b->setHelp (trig ? "between hits: how much the nodes sound when they are not hitting (the trigger is on). none: only the hits" : synthParam (p).help); }
            }
        }
    }
    if (moved) { resized(); repaint(); }
    // the open one is alive
    if (openK >= 0)
    {
        auto& s = *secs[(size_t) openK];
        s.viz->tick();
        for (auto& b : s.bars) b->tick();
    }
    repaint (0, 0, getWidth(), getHeight());
}

juce::String Sections::mainValue (int k) const
{
    auto& pr = host.proc();
    auto fmt = [&] (int p) { return synthParam (p).format (pr.value (p)); };
    switch (k)
    {
        case SVoices: return juce::String ((int) pr.value (P::Nodes)) + " nodes";
        case STimbre:
        {
            auto t = pr.tableNow().name + (pr.uses (P::Lean) ? " + " + pr.tableNow (1).name : juce::String()) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + pr.frameName (pr.norm (P::Position));
            if (t.length() > 26) t = t.substring (0, 25) + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6"));
            return t;
        }
        case SSample:
        {
            if (pr.sample == nullptr) return pr.sampleLoading() ? juce::String (juce::CharPointer_UTF8 ("listening\xe2\x80\xa6")) : juce::String ("none");
            const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
            const bool heard = pr.value (P::SmpMix) > 0.004f || ! pr.lanes[NT::SmpMix].isFlat();
            const auto how = dot + fmt (P::SmpMode) + (heard ? (pr.value (P::SmpMix) < 0.995f && pr.value (P::SmpMix) > 0.004f ? dot + fmt (P::SmpMix) : juce::String()) : dot + "silent");
            auto t = pr.sample->name;
            const int room = std::max (6, 29 - how.length());
            if (t.length() > room) t = t.substring (0, room - 1) + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa6"));
            return t + how;
        }
        case SFilter: return fmt (P::FMode) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + fmt (P::Cutoff)
                             + (std::abs (pr.value (P::FEnvAmt)) < 0.005f ? juce::String() : juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 env ")) + fmt (P::FEnvAmt));
        case SEnvelope: return fmt (P::Att) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + fmt (P::Rel);
        case SField: return (int) pr.value (P::ObsMove) != 0 ? fmt (P::ObsMove) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 reach ")) + fmt (P::Reach)
                                                         : "reach " + fmt (P::Reach);
        case SMotion: return "speed " + (pr.value (P::InTime) > 0.5f && pr.value (P::SpeedFree) < 0.5f
                                         ? gridName ((int) pr.value (P::SpeedGrid), (int) pr.value (P::Feel)) : fmt (P::Speed));
        case SRefract: return pr.uses (P::Refr) ? fmt (P::RefKind) + (pr.value (P::Refr) > 0.004f ? juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + fmt (P::Refr) : juce::String()) : juce::String ("off");
        case STrigger:
        {
            juce::StringArray on;
            if (pr.value (P::Trig) > 0.5f) on.add ("hits: " + fmt (P::Trig));
            if (pr.value (P::Sees) > 0.5f) on.add ("sees " + fmt (P::Sees));
            if (pr.value (P::RytmOn) > 0.5f) on.add ("rytmikon " + fmt (P::RytmDiv));
            return on.isEmpty() ? juce::String ("off") : on.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")));
        }
        case SPlay:
        {
            const int mode = (int) pr.value (P::Mode);
            auto t = fmt (P::Mode);
            if (mode == 0 || mode == 3) t << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) << (int) pr.value (P::Voices) << " voices";
            if (pr.value (P::Glide) > 0.01f) t << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 glide ")) << fmt (P::Glide);
            if (pr.value (P::SwarmMode) > 0.5f) t << juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 shared"));
            return t;
        }
        default: return {};
    }
}

int Sections::headAt (float yy) const
{
    float y = 0.f;
    for (int k = 0; k < (int) secs.size(); ++k)
    {
        if (yy >= y && yy < y + (float) kHead) return k;
        y += (float) kHead + shownH[(size_t) k];
    }
    return -1;
}

void Sections::paint (juce::Graphics& g)
{
    const float W = (float) getWidth();
    float y = 0.f;
    for (int k = 0; k < (int) secs.size(); ++k)
    {
        const auto& s = *secs[(size_t) k];
        const auto hue = sectionHue (s.id);
        const bool isOpen = k == openK;
        if (hoverK == k && ! isOpen) { g.setColour (withA (C::sub, 0.04f)); g.fillRoundedRectangle (0.f, y + 2.f, W, (float) kHead - 4.f, 8.f); }
        g.setColour (C::line); g.fillRect (0.f, y, W, 1.f);
        const float cy = y + (float) kHead * 0.5f;
        g.setColour (withA (hue, isOpen ? 1.f : 0.7f)); g.fillEllipse (2.f, cy - 4.f, 8.f, 8.f);
        g.setFont (sans (13.f, isOpen ? 500 : 400)); g.setColour (isOpen ? hue : C::sub);
        g.drawText (sectionName (s.id), juce::Rectangle<float> (22.f, cy - 9.f, 80.f, 18.f), juce::Justification::centredLeft, false);
        {
            auto p = s.glyph;
            p.applyTransform (juce::AffineTransform::translation (104.f, cy - 8.f));
            g.setColour (isOpen ? hue : mixC (hue, C::win, 0.45f));
            g.strokePath (p, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setFont (mono (12.f, 400)); g.setColour (isOpen ? C::cream : C::body);
        g.drawText (mainValue (k), juce::Rectangle<float> (170.f, cy - 9.f, W - 172.f, 18.f), juce::Justification::centredRight, false);
        y += (float) kHead + shownH[(size_t) k];
    }
    g.setColour (C::line); g.fillRect (0.f, y, W, 1.f);
}

void Sections::mouseMove (const juce::MouseEvent& e)
{
    const int k = headAt (e.position.y);
    if (k != hoverK)
    {
        hoverK = k;
        if (k >= 0)
        {
            const int id = secs[(size_t) k]->id;
            static const char* what[] = { "how many nodes, and how each is tuned", "the wavetable, fm, the network and the fold",
                                          "a recording of your own, beside the wave or in its place: in keys, in grains, or its overtones", "the filter on every node: its mode, character and steps, and its own envelope", "how each note starts and ends",
                                          "the Observer and the Boundary", "how the nodes move, and the forces on them",
                                          "each node splits in two near the Observer, as light does in water, glass or soap; the twin has a place, a pitch and a sound of its own",
                                          "hits (from the walls or the rhythm lanes), what the Observer sees, and rytmikon (each note pulses, the chord's ratios as rhythm)",
                                          "how notes play: many at once or one, gliding or not, taking over from each other (poly legato), one swarm each or one for all" };
            host.showHelpIn (sectionName (id) + ": " + what[id] + ". every control of the " + sectionName (id) + " wears this colour, wherever you meet it", sectionHue (id));
        }
        repaint();
    }
}

void Sections::mouseExit (const juce::MouseEvent&) { hoverK = -1; repaint(); }

void Sections::mouseDown (const juce::MouseEvent& e)
{
    const int k = headAt (e.position.y);
    if (k >= 0) toggle (k);
}
} // namespace mz::ui
