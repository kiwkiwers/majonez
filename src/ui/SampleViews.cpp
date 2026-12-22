#include "SampleViews.h"

namespace mz::ui
{
namespace
{
juce::String utf (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String secs (double s) { return juce::String (s, s < 10.0 ? 3 : 2) + " s"; }
constexpr int kLoopParams[] = { P::SmpLoopA, P::SmpLoopB };
}

// ---------------------------------------------------------------- the recording
WaveView::WaveView (UiHost& h, bool isBig)
    : Canvas (h, isBig ? "the recording: drag its start and end (top) and the loop (bottom). the wheel zooms, dragging anywhere else moves along it. the dots are the nodes, where each reads"
                       : "your recording: drag its start and end, and the loop between them. the dots are the nodes, each where it reads"),
      big (isBig)
{
}

juce::Rectangle<float> WaveView::waveArea() const
{
    auto r = getLocalBounds().toFloat();
    return big ? r.withTrimmedTop (18.f).withTrimmedBottom (18.f).reduced (6.f, 0.f) : r.withTrimmedBottom (5.f).reduced (4.f, 1.f);
}
float WaveView::xOf (double u) const { const auto r = waveArea(); return r.getX() + (float) ((u - from) / (to - from)) * r.getWidth(); }
double WaveView::uAt (float x) const { const auto r = waveArea(); return from + (double) (x - r.getX()) / (double) std::max (1.f, r.getWidth()) * (to - from); }

void WaveView::show (double a, double b)
{
    const auto* s = host.proc().sample.get();
    const double least = s != nullptr ? std::min (1.0, 160.0 / (double) s->length) : 1.0;
    const double w = juce::jlimit (least, 1.0, b - a);
    from = juce::jlimit (0.0, 1.0 - w, a);
    to = from + w;
    repaint();
}

void WaveView::buildWave (const Sample& s, juce::Rectangle<float> r)
{
    const juce::String sig = juce::String ((juce::int64) s.hash) + " " + juce::String (from, 9) + " " + juce::String (to, 9) + " " + r.toString();
    if (sig == waveSig) return;
    waveSig = sig;
    wave.clear();
    const double n0 = from * s.length, n1 = to * s.length;
    const float mid = r.getCentreY(), hh = r.getHeight() * 0.48f;
    const int W = std::max (2, (int) r.getWidth());
    if (n1 - n0 < (double) W * 2.0)
    {
        // close enough to see its shape
        bool first = true;
        for (int i = (int) n0; i <= (int) n1 + 1; ++i)
        {
            const float x = r.getX() + (float) ((i - n0) / (n1 - n0)) * r.getWidth(), y = mid - s.at (i) * hh;
            if (first) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
            first = false;
        }
        juce::Path line;
        juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (line, wave);
        wave.swapWithPath (line);
        return;
    }
    // each pixel from the lowest sample in it to the highest
    std::vector<float> lo ((size_t) W), hi ((size_t) W);
    for (int k = 0; k < W; ++k) s.range (n0 + (n1 - n0) * k / W, n0 + (n1 - n0) * (k + 1) / W, lo[(size_t) k], hi[(size_t) k]);
    wave.startNewSubPath (r.getX(), mid - hi[0] * hh - 0.5f);
    for (int k = 0; k < W; ++k) wave.lineTo (r.getX() + (float) k + 0.5f, mid - hi[(size_t) k] * hh - 0.5f);
    for (int k = W - 1; k >= 0; --k) wave.lineTo (r.getX() + (float) k + 0.5f, mid - lo[(size_t) k] * hh + 0.5f);
    wave.closeSubPath();
}

void WaveView::buildTones (const Sample& s, juce::Rectangle<float> r)
{
    const int W = std::max (2, (int) r.getWidth()), H = std::max (2, (int) r.getHeight());
    const int nodes = juce::jlimit (1, Sample::kPartials, (int) host.proc().value (P::Nodes));
    const juce::String sig = juce::String ((juce::int64) s.hash) + " " + juce::String (from, 9) + " " + juce::String (to, 9) + " " + juce::String (W) + " " + juce::String (H) + " " + juce::String (nodes);
    if (sig == toneSig) return;
    toneSig = sig;
    tones = juce::Image (juce::Image::ARGB, W, H, true, juce::SoftwareImageType());
    juce::Image::BitmapData px (tones, juce::Image::BitmapData::readWrite);
    const auto& p = s.partials;
    const float root = midiHz (s.rootMidi);
    float lowest = 1e9f, highest = 0.f, loudest = 1e-6f;
    for (int i = 0; i < std::min (nodes, p.count); ++i) { const float f = root * p.ratio[(size_t) p.order[(size_t) nodes][(size_t) i]]; lowest = std::min (lowest, f); highest = std::max (highest, f); }
    for (float a : p.amp) loudest = std::max (loudest, a);
    lowest *= 0.8f; highest = std::max (highest * 1.25f, lowest * 2.f);
    for (int i = 0; i < std::min (nodes, p.count); ++i)
    {
        const int k = p.order[(size_t) nodes][(size_t) i];
        for (int x = 0; x < W; ++x)
        {
            const double f = juce::jlimit (0.0, (double) p.frames - 1.001, (from + (to - from) * (x + 0.5) / W) * s.length / p.hop);
            const int f0 = (int) f;
            const float t = (float) (f - f0);
            const size_t q = (size_t) (f0 * Sample::kPartials + k);
            const float a = p.amp[q] + (p.amp[q + (size_t) Sample::kPartials] - p.amp[q]) * t, d = p.dev[q] + (p.dev[q + (size_t) Sample::kPartials] - p.dev[q]) * t;
            const float shown = juce::jlimit (0.f, 1.f, (20.f * std::log10 (std::max (1e-6f, a / loudest)) + 54.f) / 54.f);
            if (shown <= 0.f) continue;
            const float y = (1.f - std::log (root * p.ratio[(size_t) k] * std::exp2 (d / 12.f) / lowest) / std::log (highest / lowest)) * (float) (H - 1);
            for (int o = 0; o < 2; ++o)
            {
                const int yy = (int) std::floor (y) + o;
                if (yy < 0 || yy >= H) continue;
                const float w = o == 0 ? 1.f - (y - std::floor (y)) : y - std::floor (y);
                const auto was = px.getPixelColour (x, yy);
                px.setPixelColour (x, yy, accent.withAlpha (std::min (1.f, was.getFloatAlpha() + shown * w)));
            }
        }
    }
}

void WaveView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto rec = pr.sample;
    if (rec == nullptr) return;
    if (rec->hash != shownHash) { shownHash = rec->hash; from = 0.0; to = 1.0; }
    const auto r = waveArea();
    const int mode = (int) pr.value (P::SmpMode), loop = (int) pr.value (P::SmpLoop);
    const double a = pr.value (P::SmpStart), b = pr.value (P::SmpEnd);
    double la = pr.value (P::SmpLoopA), lb = pr.value (P::SmpLoopB);
    if (lb < la) std::swap (la, lb);
    auto X = [&] (double u) { return juce::jlimit (r.getX() - 4.f, r.getRight() + 4.f, xOf (u)); };
    if (big) { g.setColour (withA (C::field, 0.75f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.f); }
    g.setColour (withA (C::sub, 0.12f)); g.fillRect (r.getX(), r.getCentreY() - 0.5f, r.getWidth(), 1.f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (r.expanded (1.f, 1.f).toNearestInt());
        // the loop: a lit stretch
        if (loop != 0) { g.setColour (withA (accent, 0.1f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (X (la), r.getY(), X (lb), r.getBottom())); }
        buildWave (*rec, r);
        const float dimmer = mode == 2 ? 0.3f : 1.f;
        g.setColour (withA (C::sub, 0.22f * dimmer)); g.fillPath (wave);
        {
            juce::Graphics::ScopedSaveState in (g);
            g.reduceClipRegion (juce::Rectangle<float>::leftTopRightBottom (X (a), r.getY() - 1.f, X (b), r.getBottom() + 1.f).toNearestInt());
            g.setColour (withA (accent, 0.55f * dimmer)); g.fillPath (wave);
            if (mode == 2)
            {
                // partials: its overtones, each as loud as it is bright
                buildTones (*rec, r);
                g.setColour (juce::Colours::white);
                g.drawImageAt (tones, (int) r.getX(), (int) r.getY());
            }
        }
        if (loop != 0)
        {
            {
                juce::Graphics::ScopedSaveState in (g);
                g.reduceClipRegion (juce::Rectangle<float>::leftTopRightBottom (X (std::max (la, a)), r.getY() - 1.f, X (std::min (lb, b)), r.getBottom() + 1.f).toNearestInt());
                g.setColour (withA (accent, 0.3f * dimmer)); g.fillPath (wave);
            }
            // its crossfade: the end going down as the stretch before the start comes up
            const double fade = loop == 2 ? 0.0 : std::min (0.5 * (double) pr.value (P::SmpFade) * (lb - la), la);
            if (fade > 0.0 && mode == 0)
            {
                g.setColour (withA (C::cream, big ? 0.55f : 0.4f));
                g.drawLine (X (lb - fade), r.getY() + 1.f, X (lb), r.getBottom() - 1.f, 1.f);
                g.drawLine (X (la - fade), r.getBottom() - 1.f, X (la), r.getY() + 1.f, 1.f);
            }
        }
    }
    // the nodes, each where it reads (one above the other)
    const auto& v = host.view();
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const auto& vv = v.voices[(size_t) vi];
        if (vv.note < 0) continue;
        for (int i = 0; i < vv.nodes; ++i)
        {
            const float s = vv.smp[(size_t) i];
            if (s < (float) from || s > (float) to) continue;
            const float x = xOf (s), y = r.getBottom() - ((float) i + 0.5f) / (float) vv.nodes * r.getHeight(), rad = (big ? 2.4f : 1.7f) + vv.w[(size_t) i];
            g.setColour (withA (host.nodeColour (vi, i), (0.4f + 0.6f * vv.w[(size_t) i]) * std::min (1.f, vv.amp * 1.5f)));
            g.fillEllipse (x - rad, y - rad, rad * 2.f, rad * 2.f);
        }
    }
    // the handles
    auto on = [&] (Grab k) { return hot == k || grab == k; };
    auto bar = [&] (double u, juce::Colour c, bool lit, bool top) {
        const float x = xOf (u);
        if (x < r.getX() - 2.f || x > r.getRight() + 2.f) return;
        g.setColour (withA (c, lit ? 1.f : 0.75f)); g.fillRect (x - 0.75f, top ? r.getY() : r.getY() + 3.f, 1.5f, r.getHeight() - (top ? 0.f : 3.f));
    };
    const auto loopC = loop != 0 ? accent : C::quiet;
    bar (la, loopC, on (LoopA) || on (Loop), false); bar (lb, loopC, on (LoopB) || on (Loop), false);
    bar (a, C::cream, on (Start), true); bar (b, C::cream, on (End), true);
    if (! big)
    {
        // the loop as a strip under it
        const float y = r.getBottom() + 1.5f;
        g.setColour (withA (loopC, loop != 0 ? 0.9f : 0.35f)); g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (X (la), y, X (lb), y + 2.5f), 1.2f);
        return;
    }
    // big: named flags. Start and end above, the loop below, a ruler between
    g.setFont (sans (10.f, 500));
    auto flag = [&] (double u, const juce::String& t, juce::Colour c, bool lit, bool top, bool toRight) {
        const float x = xOf (u);
        if (x < r.getX() - 2.f || x > r.getRight() + 2.f) return;
        const float w = juce::GlyphArrangement::getStringWidth (sans (10.f, 500), t) + 10.f;
        float fx = toRight ? x : x - w;
        fx = juce::jlimit (r.getX() - 4.f, r.getRight() + 4.f - w, fx);
        const juce::Rectangle<float> f (fx, top ? 2.f : (float) getHeight() - 16.f, w, 14.f);
        g.setColour (withA (c, lit ? 1.f : 0.85f)); g.fillRoundedRectangle (f, 4.f);
        g.setColour (C::win); g.drawText (t, f, juce::Justification::centred, false);
    };
    flag (a, "start", C::cream, on (Start), true, true);
    flag (b, "end", C::cream, on (End), true, false);
    {
        const float x0 = juce::jlimit (r.getX(), r.getRight(), xOf (la)), x1 = juce::jlimit (r.getX(), r.getRight(), xOf (lb));
        g.setColour (withA (loopC, on (Loop) ? 0.6f : 0.3f)); g.fillRoundedRectangle (x0, (float) getHeight() - 13.f, std::max (0.f, x1 - x0), 8.f, 3.f);
    }
    flag (la, "loop", loopC, on (LoopA) || on (Loop), false, true);
    flag (lb, "back", loopC, on (LoopB) || on (Loop), false, false);
    // the ruler
    const double span = (to - from) * rec->seconds();
    double step = 1e-4;
    for (double m : { 0.0005, 0.001, 0.002, 0.005, 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0 }) { step = m; if (span / m < 9.0) break; }
    g.setFont (mono (9.f, 400));
    for (double t = std::ceil (from * rec->seconds() / step) * step; t < to * rec->seconds(); t += step)
    {
        const float x = xOf (t / rec->seconds());
        g.setColour (withA (C::sub, 0.1f)); g.fillRect (x, r.getY(), 1.f, r.getHeight());
        g.setColour (withA (C::quiet, 0.8f));
        g.drawText (step < 0.01 ? juce::String (t * 1000.0, step < 0.001 ? 1 : 0) + " ms" : juce::String (t, step < 0.1 ? 2 : 1), juce::Rectangle<float> (x + 3.f, r.getBottom() - 12.f, 60.f, 11.f), juce::Justification::centredLeft, false);
    }
}

// ---------------------------------------------------------------- its handles
WaveView::Grab WaveView::grabAt (juce::Point<float> p) const
{
    auto& pr = host.proc();
    if (pr.sample == nullptr) return None;
    const auto r = waveArea();
    const bool low = big ? p.y > r.getCentreY() : p.y > r.getY() + r.getHeight() * 0.6f;
    struct H { Grab g; int param; bool low; };
    static constexpr H hs[] = { { Start, P::SmpStart, false }, { End, P::SmpEnd, false }, { LoopA, P::SmpLoopA, true }, { LoopB, P::SmpLoopB, true } };
    Grab best = None; float bd = 1e9f;
    const float reach = big ? 7.f : 5.f;
    for (const auto& h : hs)
    {
        const float d = std::abs (xOf (pr.value (h.param)) - p.x) + (h.low == low ? 0.f : 2.5f);
        if (d < reach && d < bd) { bd = d; best = h.g; }
    }
    if (best != None) return best;
    if (big)
    {
        // on a flag
        const float w = 32.f;
        if (p.y < 18.f) { const float a = xOf (pr.value (P::SmpStart)), b = xOf (pr.value (P::SmpEnd)); if (p.x >= a && p.x < a + w) return Start; if (p.x <= b && p.x > b - w + 6.f) return End; }
        if (p.y > (float) getHeight() - 18.f)
        {
            const float a = xOf (pr.value (P::SmpLoopA)), b = xOf (pr.value (P::SmpLoopB));
            if (p.x >= a && p.x < a + w) return LoopA;
            if (p.x <= b && p.x > b - w - 2.f) return LoopB;
            if (p.x > a && p.x < b) return Loop;
        }
        if (to - from < 0.999) return Pan;
    }
    else if (p.y > r.getBottom()) { const double u = uAt (p.x); if (u > pr.value (P::SmpLoopA) && u < pr.value (P::SmpLoopB)) return Loop; }
    return None;
}

void WaveView::say (Grab g)
{
    auto& pr = host.proc();
    if (g == None || g == Pan) { host.showHelpIn (help, accent); return; }
    const int p = g == Start ? P::SmpStart : g == End ? P::SmpEnd : g == LoopB ? P::SmpLoopB : P::SmpLoopA;
    if (g == Loop) host.showHelpIn ("the loop: from " + pr.secondsText (P::SmpLoopA) + " to " + pr.secondsText (P::SmpLoopB) + ". drag to move all of it", accent);
    else host.showHelpIn (synthParam (p).name + ": " + pr.secondsText (p)
                          + (g == LoopB ? ". it lands where it joins the loop start best (alt: anywhere)" : g == LoopA ? ". it lands on a crossing, and the loop end follows (alt: anywhere)" : ". double-click: back to where majonez found it"), accent);
}

void WaveView::mouseMove (const juce::MouseEvent& e)
{
    const auto g = grabAt (e.position);
    if (g == hot) return;
    hot = g;
    setMouseCursor (g == None ? juce::MouseCursor::NormalCursor : (g == Loop || g == Pan ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor));
    say (g);
}
void WaveView::mouseExit (const juce::MouseEvent&) { hot = None; }

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    grab = grabAt (e.position);
    grabU = uAt (e.position.x);
    grabA = grab == Pan ? from : (double) pr.value (P::SmpLoopA); grabB = grab == Pan ? to : (double) pr.value (P::SmpLoopB);
    if (grab == Start) pr.param (P::SmpStart)->beginChangeGesture();
    if (grab == End) pr.param (P::SmpEnd)->beginChangeGesture();
    if (grab == LoopA || grab == LoopB || grab == Loop) for (int p : kLoopParams) pr.param (p)->beginChangeGesture();
}

// a handle to u (0..1 of the recording): start and end on a crossing nearby (no click), the loop where it joins
void WaveView::move (Grab g, double u, bool anywhere)
{
    auto& pr = host.proc();
    const auto rec = pr.sample;
    if (rec == nullptr) return;
    const float gap = (float) std::min (0.5, 32.0 / (double) rec->length);
    const int reach = (int) juce::jlimit (0.0, 400.0, (to - from) * rec->length / std::max (1.f, waveArea().getWidth()) * 5.0);
    auto put = [&] (int p, float v) { pr.param (p)->setValueNotifyingHost (clamp01 (v)); };
    const float x = (float) juce::jlimit (0.0, 1.0, u);
    const bool matched = ! anywhere && (int) pr.value (P::SmpLoop) != 2;
    const float s = pr.value (P::SmpStart), e = pr.value (P::SmpEnd), a = pr.value (P::SmpLoopA), b = pr.value (P::SmpLoopB);
    if ((g == LoopA || g == LoopB || g == Loop) && (int) pr.value (P::SmpLoop) == 0) pr.setValue (P::SmpLoop, 1.f);     // (you mean it to loop)
    switch (g)
    {
        case Start: put (P::SmpStart, std::min (x < 0.0005f || anywhere ? x : rec->nearestCrossing (x, reach), e - gap)); break;
        case End:   put (P::SmpEnd, std::max (x > 0.9995f || anywhere ? x : rec->nearestCrossing (x, reach), s + gap)); break;
        case LoopA:
        {
            const float v = std::min (anywhere ? x : rec->nearestCrossing (x, reach), b - gap);
            put (P::SmpLoopA, v);
            if (matched) put (P::SmpLoopB, juce::jlimit (v + gap, std::max (v + gap, e), rec->matchLoopEnd (v, (float) grabB)));
            break;
        }
        case LoopB:
        {
            const float v = juce::jlimit (a + gap, std::max (a + gap, e), x);
            put (P::SmpLoopB, matched ? juce::jlimit (a + gap, std::max (a + gap, e), rec->matchLoopEnd (a, v)) : v);
            break;
        }
        case Loop:
        {
            const double len = grabB - grabA, at = juce::jlimit (0.0, std::max (0.0, (double) e - len), grabA + (u - grabU));
            const float v = anywhere ? (float) at : rec->nearestCrossing ((float) at, reach);
            put (P::SmpLoopA, v);
            put (P::SmpLoopB, std::min (e, matched ? rec->matchLoopEnd (v, v + (float) len) : v + (float) len));
            break;
        }
        default: break;
    }
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (grab == None) return;
    if (grab == Pan)
    {
        const double d = (double) (e.position.x - e.mouseDownPosition.x) / std::max (1.f, waveArea().getWidth()) * (grabB - grabA);
        show (grabA - d, grabB - d);
        return;
    }
    move (grab, uAt (e.position.x), e.mods.isAltDown());
    say (grab);
}

void WaveView::mouseUp (const juce::MouseEvent&)
{
    auto& pr = host.proc();
    if (grab == Start) pr.param (P::SmpStart)->endChangeGesture();
    if (grab == End) pr.param (P::SmpEnd)->endChangeGesture();
    if (grab == LoopA || grab == LoopB || grab == Loop) for (int p : kLoopParams) pr.param (p)->endChangeGesture();
    grab = None;
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto& pr = host.proc();
    if (pr.sample == nullptr) return;
    const auto g = grabAt (e.position);
    if (g == Start) pr.setValue (P::SmpStart, pr.sample->startAt);
    else if (g == End) pr.setValue (P::SmpEnd, pr.sample->endAt);
    else if (g == LoopA || g == LoopB || g == Loop) { pr.setValue (P::SmpLoopA, pr.sample->loopA); pr.setValue (P::SmpLoopB, pr.sample->loopB); }
    else show (0.0, 1.0);
}

void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! big) { Component::mouseWheelMove (e, w); return; }
    if (std::abs (w.deltaX) > std::abs (w.deltaY)) { const double d = -(double) w.deltaX * (to - from); show (from + d, to + d); return; }
    // round the pointer
    const double u = uAt (e.position.x), k = std::exp2 (-(double) w.deltaY * 2.5);
    show (u - (u - from) * k, u + (to - u) * k);
}

// ---------------------------------------------------------------- the seam
SeamView::SeamView (UiHost& h) : Canvas (h, "the seam: what comes before the loop end (left) running into what comes after its start (right). one smooth line: you won't hear it go round") {}

void SeamView::paint (juce::Graphics& g)
{
    auto& pr = host.proc();
    const auto r = getLocalBounds().toFloat();
    g.setColour (withA (C::field, 0.75f)); g.fillRoundedRectangle (r, 8.f);
    const auto rec = pr.sample;
    const int loop = (int) pr.value (P::SmpLoop);
    g.setFont (sans (10.f, 400));
    if (rec == nullptr || loop == 0)
    {
        g.setColour (C::quiet); g.drawText ("no loop", r, juce::Justification::centred, false);
        return;
    }
    const auto in = r.reduced (6.f, 8.f);
    double a = (double) pr.value (P::SmpLoopA) * rec->length, b = (double) pr.value (P::SmpLoopB) * rec->length;
    if (b < a) std::swap (a, b);
    const double span = rec->pitched ? 2.5 * rec->rate / (double) midiHz (rec->rootMidi) : rec->rate * 0.006;
    const double fade = loop == 2 ? 0.0 : std::min (0.5 * (double) pr.value (P::SmpFade) * (b - a), a);
    const float like = rec->joinLikeness (a, b, fade);
    auto at = [&] (double i) { const int k = (int) std::floor (i); const float f = (float) (i - k); return rec->at (k) + (rec->at (k + 1) - rec->at (k)) * f; };
    auto sounds = [&] (double o) {                                  // o samples from the seam
        if (loop == 2) return at (b - std::abs (o));                 // back the way it came
        if (o >= 0.0) return at (a + o);
        const double p = b + o;
        if (fade < 1.0 || p < b - fade) return at (p);
        const float t = (float) ((p - (b - fade)) / fade), u = 1.f - t;
        return (at (p) * u + at (p - (b - a)) * t) / std::sqrt (std::max (0.05f, u * u + t * t + 2.f * u * t * like));
    };
    float top = 0.02f;
    const int W = (int) in.getWidth();
    std::vector<float> y ((size_t) W + 1);
    for (int i = 0; i <= W; ++i) { y[(size_t) i] = sounds (((double) i / W * 2.0 - 1.0) * span); top = std::max (top, std::abs (y[(size_t) i])); }
    juce::Path left, right;
    for (int i = 0; i <= W; ++i)
    {
        const float x = in.getX() + (float) i, yy = in.getCentreY() - y[(size_t) i] / top * in.getHeight() * 0.42f;
        if (i == 0) left.startNewSubPath (x, yy); else if (i <= W / 2) left.lineTo (x, yy); else right.lineTo (x, yy);
        if (i == W / 2) right.startNewSubPath (x, yy);
    }
    g.setColour (withA (C::sub, 0.25f)); g.fillRect (in.getCentreX() - 0.5f, r.getY() + 4.f, 1.f, r.getHeight() - 8.f);
    g.setColour (accent); g.strokePath (left, juce::PathStrokeType (1.5f));
    g.setColour (C::cream); g.strokePath (right, juce::PathStrokeType (1.5f));
    g.setColour (C::quiet); g.drawText ("the seam", in.withHeight (10.f).translated (0.f, -4.f), juce::Justification::topLeft, false);
}

// ---------------------------------------------------------------- in the sample section
SampleView::SampleView (UiHost& h) : Canvas (h, "a recording of your own: drop a file on the window, or load one"), wave (h, false)
{
    addAndMakeVisible (wave);
    load = std::make_unique<Pill> (h, utf ("load\xe2\x80\xa6"), [this] { if (onLoad) onLoad(); });
    load->setHelp ("load a recording: wav, aiff, flac, ogg or mp3, up to a minute, summed to mono. or drop one on the window");
    edit = std::make_unique<Pill> (h, utf ("edit\xe2\x80\xa6"), [this] { if (onEdit) onEdit(); });
    edit->setHelp ("the recording, big: tune it by hand, set its start, end and loop closely, step through the files in its folder");
    for (auto* p : { load.get(), edit.get() }) { p->setFontSize (10.f); addAndMakeVisible (*p); }
}
void SampleView::resized()
{
    const int lw = load->idealWidth(), ew = edit->idealWidth(), side = std::max (lw, ew);
    const bool have = host.proc().sample != nullptr;
    edit->setVisible (have); wave.setVisible (have);
    wave.setBounds (0, 0, getWidth() - side - 8, getHeight());
    if (have) { edit->setBounds (getWidth() - ew - 2, 6, ew, 18); load->setBounds (getWidth() - lw - 2, 28, lw, 18); }
    else load->setBounds (getWidth() - lw - 2, (getHeight() - 18) / 2, lw, 18);
}
void SampleView::tick()
{
    wave.setLook (accent, true);
    if ((host.proc().sample != nullptr) != wave.isVisible()) resized();
    wave.tick();
    repaint();
}
void SampleView::paint (juce::Graphics& g)
{
    if (host.proc().sampleLoading())
    {
        g.setFont (sans (11.f, 400)); g.setColour (withA (accent, 0.6f + 0.3f * (float) std::sin (host.now() * 6.0)));
        g.drawText (utf ("listening to it\xe2\x80\xa6"), getLocalBounds().withTrimmedLeft (8), juce::Justification::centredLeft, false);
        return;
    }
    if (host.proc().sample != nullptr) return;
    juce::Path p; p.addRoundedRectangle (juce::Rectangle<float> (4.f, 4.f, (float) load->getX() - 14.f, (float) getHeight() - 10.f), 8.f);
    juce::Path d; const float dashes[] = { 4.f, 4.f };
    juce::PathStrokeType (1.f).createDashedStroke (d, p, dashes, 2);
    g.setColour (withA (accent, 0.4f)); g.fillPath (d);
    g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
    g.drawText ("drop a recording here: a note, a drum, a voice, anything", juce::Rectangle<float> (18.f, 4.f, (float) load->getX() - 40.f, (float) getHeight() - 10.f), juce::Justification::centredLeft, true);
}

// ---------------------------------------------------------------- the editor
SampleEditor::SampleEditor (UiHost& h) : host (h), wave (h, true), seam (h)
{
    const auto hue = sectionHue (SSample);
    wave.setLook (hue, true); seam.setLook (hue, true);
    addAndMakeVisible (wave); addAndMakeVisible (seam);
    prev = std::make_unique<IconButton> (h, iconLeft(), "the sound before it in its folder", [this] { if (onStep) onStep (-1); });
    next = std::make_unique<IconButton> (h, iconRight(), "the next sound in its folder", [this] { if (onStep) onStep (1); });
    prev->frame = next->frame = false;
    addAndMakeVisible (*prev); addAndMakeVisible (*next);
    auto pill = [&] (std::unique_ptr<Pill>& p, const juce::String& t, const juce::String& help, std::function<void()> f) {
        p = std::make_unique<Pill> (h, t, std::move (f));
        p->setHelp (help); p->setFontSize (10.5f);
        addAndMakeVisible (*p);
    };
    pill (load, utf ("load\xe2\x80\xa6"), "another recording, from a file", [this] { if (onLoad) onLoad(); });
    pill (away, "take away", "take the recording out of this sound", [this] { host.proc().setSample (nullptr); host.proc().setValue (P::SmpMix, 0.f); if (onClose) onClose(); });
    pill (closeP, "close", "close the editor (esc)", [this] { if (onClose) onClose(); });
    pill (note, "find its note", "find its note: sets the recorded note and fine back to what majonez hears in it", [this] {
        auto& pr = host.proc();
        if (pr.sample == nullptr) return;
        const int n = juce::jlimit (0, 127, juce::roundToInt (pr.sample->rootMidi));
        pr.setValue (P::SmpRoot, (float) n); pr.setValue (P::SmpFine, ((float) n - pr.sample->rootMidi) * 100.f); pr.setValue (P::SmpTune, 0.f);
        host.showHelpIn (pr.sample->pitched ? "it is " + synthParam (P::SmpRoot).format ((float) n) + ", tuned onto the note by " + synthParam (P::SmpFine).format (pr.value (P::SmpFine))
                                            : juce::String ("no clear note in it: C4 plays it as it was recorded. set the note by hand, or turn follows keys down"), sectionHue (SSample));
    });
    pill (loop, "find a loop", "find a loop: the best place to go round between start and end", [this] {
        auto& pr = host.proc();
        if (pr.sample == nullptr) return;
        float a = 0.f, b = 1.f;
        const bool good = pr.sample->findLoop (pr.value (P::SmpStart), pr.value (P::SmpEnd), a, b);
        pr.setValue (P::SmpLoopA, a); pr.setValue (P::SmpLoopB, b);
        if ((int) pr.value (P::SmpLoop) == 0) pr.setValue (P::SmpLoop, 1.f);
        host.showHelpIn (good ? "a loop from " + pr.secondsText (P::SmpLoopA) + " to " + pr.secondsText (P::SmpLoopB)
                              : juce::String ("it fades or changes all the way, so a loop will be heard. this is the best place; more crossfade hides it"), sectionHue (SSample));
    });
    pill (all, "see all", "see all of it", [this] { wave.show (0.0, 1.0); });
    pill (whole, "see the seam", "closer: the loop end, near enough to set it sample by sample", [this] {
        auto& pr = host.proc();
        if (pr.sample == nullptr) return;
        const double b = pr.value (P::SmpLoopB), w = pr.sample->pitched ? 6.0 * pr.sample->rate / (double) midiHz (pr.sample->rootMidi) / pr.sample->length : 0.02 * pr.sample->rate / pr.sample->length;
        wave.show (b - w, b + w);
    });
    for (int p : { P::SmpRoot, P::SmpTune, P::SmpFine, P::SmpTrack, P::SmpStart, P::SmpEnd, P::SmpMode, P::SmpMix, P::SmpLoopA, P::SmpLoopB, P::SmpLoop, P::SmpFade })
    {
        auto k = std::make_unique<Knob> (h, p, 30.f);
        k->setBar (hue);
        k->onTouch = [this] (int prm) { if (onTouch) onTouch (prm); };
        addAndMakeVisible (*k);
        bars.push_back (std::move (k));
    }
}

juce::String SampleEditor::about() const
{
    auto& pr = host.proc();
    const auto s = pr.sample;
    if (s == nullptr) return pr.sampleLoading() ? utf ("listening to it\xe2\x80\xa6") : juce::String ("no recording yet: load one, or drop a file here");
    const juce::String dot = utf (" \xc2\xb7 ");
    const int n = juce::roundToInt (s->rootMidi), c = juce::roundToInt ((s->rootMidi - (float) n) * 100.f);
    return secs (s->seconds()) + dot + juce::String (s->rate / 1000.0, 1) + " kHz" + dot
           + (s->pitched ? "heard as " + noteText (n) + (c != 0 ? (c > 0 ? " +" : " ") + juce::String (c) + " ct" : juce::String()) : juce::String ("no clear note"));
}

void SampleEditor::place()
{
    const int W = getWidth();
    int x = 86;
    prev->setBounds (x, 12, 22, 22); x += 24;
    const auto s = host.proc().sample;
    const int nw = juce::jlimit (40, 190, (int) juce::GlyphArrangement::getStringWidth (sans (12.f, 500), s != nullptr ? s->name : juce::String (utf ("\xe2\x80\x94"))) + 8);
    x += nw;
    next->setBounds (x, 12, 22, 22);
    int rx = W - 16;
    for (auto* p : { closeP.get(), away.get(), load.get() }) { rx -= p->idealWidth(); p->setBounds (rx, 13, p->idealWidth(), 21); rx -= 6; }
    wave.setBounds (14, 44, W - 28, 196);
    overviewR = { 14, 244, W - 28, 18 };
    int px = 14;
    for (auto* p : { note.get(), loop.get(), whole.get(), all.get() }) { p->setBounds (px, 270, p->idealWidth(), 20); px += p->idealWidth() + 6; }
    seam.setBounds (14, 298, 164, 106);
    const int x0 = 190, colW = (W - 14 - x0 - 18) / 4;
    for (size_t i = 0; i < bars.size(); ++i) bars[i]->setBounds (x0 + (int) (i % 4) * (colW + 6), 296 + (int) (i / 4) * Knob::kBarH, colW, Knob::kBarH);
}
void SampleEditor::resized() { place(); }

void SampleEditor::tick()
{
    const auto now = about() + (host.proc().sample != nullptr ? host.proc().sample->name : juce::String());
    if (now != told) { told = now; place(); repaint(); }
    const bool have = host.proc().sample != nullptr;
    for (auto* c : { (juce::Component*) away.get(), (juce::Component*) note.get(), (juce::Component*) loop.get(), (juce::Component*) all.get(), (juce::Component*) whole.get(), (juce::Component*) prev.get(), (juce::Component*) next.get() }) c->setVisible (have);
    wave.tick(); seam.tick();
    for (auto& b : bars) { b->setVisible (have); b->tick(); }
    repaint (overviewR);
}

void SampleEditor::paint (juce::Graphics& g)
{
    const auto hue = sectionHue (SSample);
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r.reduced (2.f).translated (0.f, 5.f), 14.f);
    g.setColour (C::card); g.fillRoundedRectangle (r.reduced (2.f), 12.f);
    g.setColour (withA (C::sub, 0.18f)); g.drawRoundedRectangle (r.reduced (2.5f), 12.f, 1.f);
    g.setFont (sans (13.f, 600)); g.setColour (C::cream);
    g.drawText ("sample", juce::Rectangle<float> (20.f, 12.f, 62.f, 22.f), juce::Justification::centredLeft, false);
    const auto s = host.proc().sample;
    g.setFont (sans (12.f, 500)); g.setColour (hue);
    if (s != nullptr) g.drawText (s->name, juce::Rectangle<int> (prev->getRight() + 2, 12, next->getX() - prev->getRight() - 4, 22), juce::Justification::centred, true);
    g.setFont (sans (11.f, 400)); g.setColour (C::quiet);
    const int tx = s != nullptr ? next->getRight() + 8 : 90;
    g.drawText (about(), juce::Rectangle<int> (tx, 12, load->getX() - tx - 8, 22), juce::Justification::centredLeft, true);
    if (s == nullptr) return;
    // all of it, small: the stretch you see framed
    const auto o = overviewR.toFloat();
    g.setColour (withA (C::field, 0.6f)); g.fillRoundedRectangle (o, 5.f);
    g.setColour (withA (hue, 0.45f));
    const int W = (int) o.getWidth();
    for (int k = 0; k < W; ++k)
    {
        float lo, hi;
        s->range ((double) k / W * s->length, (double) (k + 1) / W * s->length, lo, hi);
        g.fillRect (o.getX() + (float) k, o.getCentreY() - hi * 8.f, 1.f, std::max (1.f, (hi - lo) * 8.f));
    }
    const juce::Rectangle<float> f = juce::Rectangle<float>::leftTopRightBottom (o.getX() + (float) wave.shownFrom() * o.getWidth(), o.getY(), std::max (o.getX() + (float) wave.shownTo() * o.getWidth(), o.getX() + (float) wave.shownFrom() * o.getWidth() + 3.f), o.getBottom());
    if (wave.shownTo() - wave.shownFrom() < 0.999) { g.setColour (withA (C::cream, 0.12f)); g.fillRoundedRectangle (f, 4.f); g.setColour (withA (C::cream, 0.7f)); g.drawRoundedRectangle (f.reduced (0.5f), 4.f, 1.f); }
}

void SampleEditor::mouseDown (const juce::MouseEvent& e)
{
    if (! overviewR.contains (e.getPosition())) return;
    const double u = (double) (e.position.x - (float) overviewR.getX()) / overviewR.getWidth(), w = wave.shownTo() - wave.shownFrom();
    if (u < wave.shownFrom() || u > wave.shownTo()) wave.show (u - w * 0.5, u + w * 0.5);
    grabbed = wave.shownFrom();
}
void SampleEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (! overviewR.contains (e.getMouseDownPosition())) return;
    const double w = wave.shownTo() - wave.shownFrom(), d = (double) (e.position.x - e.mouseDownPosition.x) / overviewR.getWidth();
    wave.show (grabbed + d, grabbed + d + w);
}
} // namespace mz::ui
