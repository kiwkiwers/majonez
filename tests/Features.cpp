// majonez tests: node lanes, the trigger grid, the new sources, forces, per-node pitch and mix, the filters
#include "../src/PluginProcessor.h"
#include <cstdio>

using namespace mz;

namespace
{
int bad = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++bad;
}

// renders and keeps what came out (left + right / 2), and lets the test look between blocks
struct Take
{
    MajonezProcessor& p;
    int block = 256;
    std::vector<float> out;
    bool finite = true;
    float peak = 0.f;
    void run (double secs, std::function<void (juce::MidiBuffer&, int)> midi, std::function<void (int)> each = {})
    {
        juce::AudioBuffer<float> buf (2, block);
        const int total = (int) (secs * 48000.0);
        const int base = (int) out.size();
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer m;
            if (midi) midi (m, base + pos);
            p.processBlock (buf, m);
            for (int i = 0; i < block; ++i)
            {
                const float l = buf.getSample (0, i), r = buf.getSample (1, i);
                if (! std::isfinite (l) || ! std::isfinite (r)) finite = false;
                peak = std::max (peak, std::max (std::abs (l), std::abs (r)));
                out.push_back (0.5f * (l + r));
            }
            if (each) each (base + pos + block);
        }
    }
    double rms (double from, double to) const
    {
        const int a = (int) (from * 48000.0), b = std::min ((int) out.size(), (int) (to * 48000.0));
        double s = 0.0;
        for (int i = a; i < b; ++i) s += (double) out[(size_t) i] * out[(size_t) i];
        return std::sqrt (s / std::max (1, b - a));
    }
    // how strong one frequency is (Goertzel, Hann window)
    double at (double hz, double from, double to) const
    {
        const int a = (int) (from * 48000.0), b = std::min ((int) out.size(), (int) (to * 48000.0));
        const int n = b - a;
        const double w = 2.0 * juce::MathConstants<double>::pi * hz / 48000.0, c = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double win = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * i / (n - 1));
            const double s0 = out[(size_t) (a + i)] * win + c * s1 - s2;
            s2 = s1; s1 = s0;
        }
        return std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / n;
    }
};

std::function<void (juce::MidiBuffer&, int)> hold (std::initializer_list<int> notes, double on, double off)
{
    std::vector<int> v (notes);
    return [v, on, off] (juce::MidiBuffer& m, int pos) {
        const int a = (int) (on * 48000.0), b = (int) (off * 48000.0);
        for (int n : v)
        {
            if (a >= pos && a < pos + 256) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), a - pos);
            if (b >= pos && b < pos + 256) m.addEvent (juce::MidiMessage::noteOff (1, n), b - pos);
        }
    };
}

std::unique_ptr<MajonezProcessor> fresh()
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 256);
    p->prepareToPlay (48000.0, 256);
    p->initSound();
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    p->setValue (P::Limiter, 0.f);
    p->engine.syncSlots();
    return p;
}

// a plain, steady swarm: sines, no filter, no motion in pitch
void plain (MajonezProcessor& p, int nodes)
{
    p.setValue (P::Nodes, (float) nodes);
    p.setValue (P::Position, 0.f);
    for (int q : { (int) P::Spread, (int) P::SpreadDn, (int) P::Fm, (int) P::Net, (int) P::Fold, (int) P::Detune, (int) P::Focus, (int) P::Chaos, (int) P::Anchor, (int) P::Impact })
        p.setValue (q, 0.f);
    p.setValue (P::Cutoff, 1.f);
    p.setValue (P::Res, 0.f);
    p.setValue (P::Att, 0.05f); p.setValue (P::Sus, 1.f); p.setValue (P::Rel, 0.1f);
    p.setValue (P::Snap, 0.f);
}

SynthView look (MajonezProcessor& p) { SynthView v; p.engine.synth.view.read (v); return v; }
const VoiceView* newestOf (const SynthView& v) { return v.newest >= 0 ? &v.voices[(size_t) v.newest] : nullptr; }
}

bool newFeatures()
{
    bad = 0;
    // ---- lanes and the sequence come back with the state, and with undo
    {
        auto a = fresh();
        a->lanes[(size_t) NT::Tune].offset[3] = 7.f / 48.f;
        a->lanes[(size_t) NT::Cut].depth[5] = 0.25f;
        a->seqSteps[2] = -0.6f;
        a->linksChanged();
        juce::MemoryBlock mb;
        a->getStateInformation (mb);
        auto b = std::make_unique<MajonezProcessor>();
        b->setStateInformation (mb.getData(), (int) mb.getSize());
        expect (a->captureSound().isEquivalentTo (b->captureSound()), "lanes: the sound comes back the same");
        expect (std::abs (b->lanes[(size_t) NT::Tune].offset[3] - 7.f / 48.f) < 1e-4f && std::abs (b->lanes[(size_t) NT::Cut].depth[5] - 0.25f) < 1e-4f
                    && std::abs (b->seqSteps[2] + 0.6f) < 1e-4f, "lanes: offsets, depths and steps come back");
        auto& ls = b->engine.links.back();
        juce::ignoreUnused (ls);
        b->initSound();
        expect (b->lanes[(size_t) NT::Tune].isFlat() && std::abs (b->seqSteps[0] - MajonezProcessor::defaultSeq()[0]) < 1e-6f, "lanes: init clears them");
    }
    // ---- a tune lane: three nodes, one key, a chord
    {
        auto p = fresh();
        plain (*p, 3);
        p->lanes[(size_t) NT::Tune].offset[1] = 4.f / 48.f;
        p->lanes[(size_t) NT::Tune].offset[2] = 7.f / 48.f;
        p->linksChanged();
        Take t { *p };
        t.run (1.5, hold ({ 60 }, 0.02, 1.4));
        const double c = t.at (261.63, 0.4, 1.3), e = t.at (329.63, 0.4, 1.3), g = t.at (392.0, 0.4, 1.3);
        const double d = t.at (293.66, 0.4, 1.3), f = t.at (349.23, 0.4, 1.3);
        expect (t.finite && std::min ({ c, e, g }) > 8.0 * std::max (d, f),
                juce::String::formatted ("tune lane: one key plays C E G (C %.4f E %.4f G %.4f, D %.5f F %.5f)", c, e, g, d, f));
        // on the scale: snap = scale pulls a drawn 6 to a scale note (C major: 5 or 7)
        p->setValue (P::Snap, 2.f);
        p->lanes[(size_t) NT::Tune].offset[1] = 6.f / 48.f;
        p->linksChanged();
        Take t2 { *p };
        t2.run (1.5, hold ({ 60 }, 0.02, 1.4));
        const double fs = t2.at (369.99, 0.4, 1.3), on = std::max (t2.at (349.23, 0.4, 1.3), t2.at (392.0, 0.4, 1.3));
        expect (on > 8.0 * fs, juce::String::formatted ("tune lane on the scale: F# becomes a scale note (scale %.4f, F# %.5f)", on, fs));
    }
    // ---- depth: a node the lane keeps out of the modulation stays put
    {
        auto p = fresh();
        plain (*p, 4);
        p->setValue (P::Cutoff, 0.5f);
        const int li = p->addLink (Src::Lfo1, P::Cutoff);
        p->links[(size_t) li].lo = -0.4f; p->links[(size_t) li].hi = 0.4f;
        p->setValue (P::L1Rate, 0.7f);
        p->lanes[(size_t) NT::Cut].depth[0] = 0.f;
        p->lanes[(size_t) NT::Cut].offset[2] = 0.2f;
        p->linksChanged();
        float lo0 = 9.f, hi0 = -9.f, lo1 = 9.f, hi1 = -9.f, v2 = 0.f, v3 = 0.f;
        Take t { *p };
        t.run (1.0, hold ({ 60 }, 0.0, 0.95), [&] (int pos) {
            if (pos < 4800) return;
            auto v = look (*p);
            lo0 = std::min (lo0, v.lanes[NT::Cut][0]); hi0 = std::max (hi0, v.lanes[NT::Cut][0]);
            lo1 = std::min (lo1, v.lanes[NT::Cut][1]); hi1 = std::max (hi1, v.lanes[NT::Cut][1]);
            v2 = v.lanes[NT::Cut][2]; v3 = v.lanes[NT::Cut][3];
        });
        expect (hi0 - lo0 < 1e-4f && hi1 - lo1 > 0.3f, juce::String::formatted ("lane depth: node 1 ignores the lfo (moves %.4f), node 2 follows it (moves %.3f)", hi0 - lo0, hi1 - lo1));
        expect (std::abs ((v2 - v3) - 0.2f) < 0.02f, juce::String::formatted ("lane offset: node 3 sits 0.2 above node 4 (%.3f)", v2 - v3));
    }
    // ---- the trigger grid: with sync every hit starts on a sixteenth; hits are about as loud as a note
    {
        auto p = fresh();
        plain (*p, 16);
        p->setValue (P::Speed, 0.75f); p->setValue (P::Chaos, 0.5f); p->setValue (P::Shape, 3.f); p->setValue (P::Spin, 0.7f);   // (a turning star: walls to hit)
        p->setValue (P::Trig, 1.f); p->setValue (P::Sus, 0.f); p->setValue (P::NodeAtt, 0.f); p->setValue (P::NodeRel, vNodeRel (tDec (0.12f)));
        auto onsets = [&] (int sync, double& nearGrid, int& count) {
            p->setValue (P::InTime, sync > 0 ? 1.f : 0.f); p->setValue (P::HitsGrid, 7.f);      // (on: sixteenths)
            p->setValue (P::SpeedFree, 1.f); p->setValue (P::SpinFree, 1.f);   // (the swarm keeps its own speed and spin: only the hits wait)
            Take t { *p };
            t.run (4.0, hold ({ 60 }, 0.0, 3.9));
            // where the sound jumps up: 48-sample windows, a rise of 4x over the one before
            std::vector<int> on;
            double prev = 0.0;
            for (int w = 48000 / 4; w + 48 < 48000 * 3; w += 48)
            {
                double s = 0.0;
                for (int i = 0; i < 48; ++i) s += (double) t.out[(size_t) (w + i)] * t.out[(size_t) (w + i)];
                s = std::sqrt (s / 48.0);
                if (s > 4.0 * prev && s > 0.002) on.push_back (w);
                prev = s;
            }
            int near = 0;
            const int base = (int) (std::round (0.0) * 48000.0);
            for (int w : on)
            {
                // the grid runs from when this take started: sixteenths at 120 bpm = 6000 samples
                const int rel = ((w - base) % 6000 + 6000) % 6000;
                if (rel < 240 || rel > 6000 - 48) ++near;
            }
            count = (int) on.size();
            nearGrid = count > 0 ? (double) near / count : 0.0;
        };
        // (each take starts where the last stopped: 4 s, a whole number of sixteenths, so the grid lines up)
        double nearSync = 0.0, nearFree = 0.0; int nSync = 0, nFree = 0;
        onsets (14, nearSync, nSync);
        onsets (0, nearFree, nFree);
        expect (nSync >= 6 && nearSync > 0.85, juce::String::formatted ("trigger sync: %d of %d hits start on a sixteenth", (int) std::lround (nearSync * nSync), nSync));
        expect (nFree >= 6 && nearFree < 0.6, juce::String::formatted ("trigger free: hits fall anywhere (%d of %d near the grid)", (int) std::lround (nearFree * nFree), nFree));
        // loudness: the trigger against the same sound held
        p->setValue (P::InTime, 0.f);
        p->setValue (P::Dec, 0.45f);
        Take tr { *p };
        tr.run (3.0, hold ({ 60 }, 0.0, 2.9));
        double peakTrig = 0.0;
        for (int w = 24000; w + 480 < 48000 * 2 + 24000; w += 480) peakTrig = std::max (peakTrig, tr.rms (w / 48000.0, (w + 480) / 48000.0));
        p->setValue (P::Trig, 0.f); p->setValue (P::Sus, 1.f); p->setValue (P::Att, 0.05f);
        Take held { *p };
        held.run (2.0, hold ({ 60 }, 0.0, 1.9));
        const double note = held.rms (0.5, 1.8);
        const double db = 20.0 * std::log10 (peakTrig / std::max (1e-9, note));
        expect (db > -6.0 && db < 6.0, juce::String::formatted ("trigger hits are about as loud as the note (%+.1f dB)", db));
    }
    // ---- the sequencer: steps in order, at the rate
    {
        auto p = fresh();
        plain (*p, 4);
        p->setValue (P::InTime, 0.f);
        p->setValue (P::SeqRate, std::log (32.f) / std::log (160.f));     // 8 steps a second
        p->setValue (P::SeqSteps, 4.f);
        p->seqSteps = { 0.9f, -0.3f, 0.5f, -0.8f };
        p->addLink (Src::Seq, P::Cutoff);
        p->linksChanged();
        std::vector<float> seen;
        Take t { *p };
        t.run (1.2, hold ({ 60 }, 0.0, 1.1), [&] (int) {
            const float v = p->engine.synth.uiSrc[Src::Seq].load();
            if (seen.empty() || std::abs (seen.back() - v) > 1e-4f) seen.push_back (v);
        });
        bool inOrder = seen.size() >= 8;
        const float want[] = { 0.9f, -0.3f, 0.5f, -0.8f };
        int start = -1;
        for (int k = 0; k < 4 && ! seen.empty(); ++k) if (std::abs (seen[0] - want[k]) < 1e-3f) start = k;
        inOrder = inOrder && start >= 0;
        for (size_t i = 0; inOrder && i < seen.size(); ++i) inOrder = std::abs (seen[i] - want[(start + (int) i) % 4]) < 1e-3f;
        expect (inOrder && seen.size() <= 11, juce::String::formatted ("sequencer: steps in order, about 8 a second (%d changes in 1.2 s)", (int) seen.size()));
        // node seq: node i is i steps on
        p->setValue (P::SeqShift, 1.f);
        p->addLink (Src::NodeSeq, P::Pan);
        p->linksChanged();
        bool shifted = true;
        Take t2 { *p };
        t2.run (0.5, hold ({ 60 }, 0.0, 0.45), [&] (int pos) {
            if (pos < 2400) return;
            auto v = look (*p);
            if (const auto* vv = newestOf (v))
                for (int i = 0; i < 4; ++i)
                {
                    // each node reads a step of the four (on a step, not between: glide is off)
                    bool any = false;
                    for (float w : want) any = any || std::abs (vv->nseq[(size_t) i] - w) < 1e-3f;
                    shifted = shifted && any && std::abs (vv->nseq[(size_t) i] - vv->nseq[(size_t) ((i + 1) % 4)]) > 1e-3f;
                }
        });
        expect (shifted, "node seq: every node on its own step");
    }
    // ---- drift: every node its own, smooth random
    {
        auto p = fresh();
        plain (*p, 8);
        p->setValue (P::DriftRate, 0.6f);
        p->addLink (Src::Drift, P::Pan);
        p->linksChanged();
        float spread = 0.f, moved = 0.f, first = 0.f, biggest = 0.f;
        bool have = false;
        Take t { *p };
        t.run (2.0, hold ({ 60 }, 0.0, 1.9), [&] (int pos) {
            if (pos < 4800) return;
            auto v = look (*p);
            const auto* vv = newestOf (v);
            if (vv == nullptr) return;
            float lo = 9.f, hi = -9.f;
            for (int i = 0; i < 8; ++i) { lo = std::min (lo, vv->drift[(size_t) i]); hi = std::max (hi, vv->drift[(size_t) i]); biggest = std::max (biggest, std::abs (vv->drift[(size_t) i])); }
            spread = std::max (spread, hi - lo);
            if (! have) { first = vv->drift[0]; have = true; }
            moved = std::max (moved, std::abs (vv->drift[0] - first));
        });
        expect (spread > 0.5f && moved > 0.3f && biggest <= 1.f, juce::String::formatted ("drift: the nodes differ (%.2f apart) and wander (%.2f)", spread, moved));
    }
    // ---- the follower: rises with the sound, falls after it
    {
        auto p = fresh();
        plain (*p, 8);
        p->addLink (Src::Follow, P::Cutoff);
        p->linksChanged();
        float during = 0.f, after = 1.f;
        Take t { *p };
        t.run (2.5, hold ({ 60 }, 0.0, 1.0), [&] (int pos) {
            const float v = p->engine.synth.uiSrc[Src::Follow].load();
            if (pos > 24000 && pos < 48000) during = std::max (during, v);
            if (pos > 48000 * 2) after = std::min (after, v);
        });
        expect (during > 0.2f && after < 0.02f, juce::String::formatted ("follower: %.2f while the note plays, %.3f after", during, after));
    }
    // ---- cc A / cc B follow the controllers they are set to
    {
        auto p = fresh();
        p->setValue (P::CcA, 74.f); p->setValue (P::CcB, 21.f);
        Take t { *p };
        t.run (0.05, [] (juce::MidiBuffer& m, int pos) { if (pos == 0) { m.addEvent (juce::MidiMessage::controllerEvent (1, 74, 100), 3); m.addEvent (juce::MidiMessage::controllerEvent (1, 21, 20), 9); } });
        const float a = p->engine.synth.uiSrc[Src::CcA].load(), b = p->engine.synth.uiSrc[Src::CcB].load();
        expect (std::abs (a - 100.f / 127.f) < 1e-3f && std::abs (b - 20.f / 127.f) < 1e-3f, juce::String::formatted ("cc A and cc B: %.3f and %.3f", a, b));
    }
    // ---- forces
    {
        auto distToObserver = [] (MajonezProcessor& p, float gravity) {
            p.setValue (P::Gravity, gravity);
            double sum = 0.0; int n = 0;
            Take t { p };
            t.run (2.0, hold ({ 60 }, 0.0, 1.9), [&] (int pos) {
                if (pos < 48000) return;
                auto v = look (p);
                const auto* vv = newestOf (v);
                if (vv == nullptr) return;
                const float ox = (p.value (P::ObsX) - 0.5f) * kFieldW, oy = (p.value (P::ObsY) - 0.5f) * kFieldH;
                for (int i = 0; i < vv->nodes; ++i) { sum += std::hypot (vv->x[(size_t) i] - ox, vv->y[(size_t) i] - oy); ++n; }
            });
            return n > 0 ? sum / n : 0.0;
        };
        auto p = fresh();
        plain (*p, 24);
        p->setValue (P::Chaos, 0.3f);
        const double d0 = distToObserver (*p, 0.f), d1 = distToObserver (*p, 1.f), dm = distToObserver (*p, -1.f);
        expect (d1 < 0.8 * d0 && dm > d0, juce::String::formatted ("gravity: the Observer pulls them in (%.2f, from %.2f) or pushes them off (%.2f)", d1, d0, dm));
        p->setValue (P::Gravity, 0.f);
        // strobe: the nodes hold still between frames
        p->setValue (P::Strobe, 0.6f);      // 0.152 s frames
        int same = 0, diff = 0;
        std::array<float, kMaxNodes> lastX {};
        Take t { *p };
        t.run (1.5, hold ({ 60 }, 0.0, 1.4), [&] (int pos) {
            if (pos < 24000) return;
            auto v = look (*p);
            const auto* vv = newestOf (v);
            if (vv == nullptr) return;
            if (std::abs (vv->x[0] - lastX[0]) < 1e-7f) ++same; else ++diff;
            lastX = vv->x;
        });
        expect (same > 4 * diff && diff >= 3, juce::String::formatted ("strobe: still for %d looks, jumping %d times", same, diff));
        p->setValue (P::Strobe, 0.f);
        // orbit: all one way
        p->setValue (P::Orbit, 1.f); p->setValue (P::Chaos, 0.f);
        int cw = 0, ccw = 0;
        std::array<float, kMaxNodes> lastA {};
        bool haveA = false;
        Take t2 { *p };
        t2.run (1.0, hold ({ 60 }, 0.0, 0.95), [&] (int pos) {
            if (pos < 24000) return;
            auto v = look (*p);
            const auto* vv = newestOf (v);
            if (vv == nullptr) return;
            for (int i = 0; i < vv->nodes; ++i)
            {
                const float a = std::atan2 (vv->y[(size_t) i], vv->x[(size_t) i]);
                if (haveA) { float d = a - lastA[(size_t) i]; while (d > kPi) d -= kTwoPi; while (d < -kPi) d += kTwoPi; (d > 0.f ? cw : ccw)++; }
                lastA[(size_t) i] = a;
            }
            haveA = true;
        });
        expect (cw > 20 * std::max (1, ccw), juce::String::formatted ("orbit: every node turns the same way (%d against %d)", cw, ccw));
        // every path keeps them in the field and plays
        bool allPaths = true;
        for (int path = 0; path < 5; ++path)
        {
            p->setValue (P::Path, (float) path); p->setValue (P::Orbit, 0.f); p->setValue (P::Repel, 0.8f); p->setValue (P::Scatter, 0.3f);
            Take tp { *p };
            bool inside = true;
            tp.run (1.0, hold ({ 60 }, 0.0, 0.9), [&] (int) {
                auto v = look (*p);
                if (const auto* vv = newestOf (v)) for (int i = 0; i < vv->nodes; ++i) inside = inside && std::hypot (vv->x[(size_t) i], vv->y[(size_t) i]) < 1.6f;
            });
            allPaths = allPaths && inside && tp.finite && tp.peak > 1e-3f;
        }
        expect (allPaths, "paths (orbit, figure 8, spiral, swing, wander) with repel and scatter: the nodes stay in the field and play");
    }
    // ---- doppler, level, pan, width
    {
        auto p = fresh();
        plain (*p, 8);
        p->setValue (P::Speed, 0.8f);
        p->setValue (P::SeedLock, 1.f);     // the same swarm every note: takes to compare
        Take a { *p };
        a.run (1.0, hold ({ 69 }, 0.0, 0.95));
        p->setValue (P::Doppler, 1.f);
        Take b { *p };
        b.run (1.0, hold ({ 69 }, 0.0, 0.95));
        // the steady note smears: less of it right on 440
        const double on0 = a.at (440.0, 0.3, 0.9) / std::max (1e-9, a.rms (0.3, 0.9)), on1 = b.at (440.0, 0.3, 0.9) / std::max (1e-9, b.rms (0.3, 0.9));
        expect (b.finite && on1 < 0.7 * on0, juce::String::formatted ("doppler: moving nodes bend away from the note (%.3f of it left)", on1 / std::max (1e-9, on0)));
        p->setValue (P::Doppler, 0.f);
        p->setValue (P::Level, 0.5f);
        Take c { *p };
        c.run (1.0, hold ({ 69 }, 0.0, 0.95));
        const double lv = 20.0 * std::log10 (c.rms (0.3, 0.9) / std::max (1e-9, a.rms (0.3, 0.9)));
        expect (lv < -10.f && lv > -14.f, juce::String::formatted ("level at half: %.1f dB", lv));
        p->setValue (P::Level, 1.f);
        p->setValue (P::Width, 0.f); p->setValue (P::Pan, -1.f);
        juce::AudioBuffer<float> buf (2, 256);
        double l = 0.0, r = 0.0;
        for (int k = 0; k < 120; ++k)
        {
            juce::MidiBuffer m;
            if (k == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            p->processBlock (buf, m);
            if (k > 40) for (int i = 0; i < 256; ++i) { l += std::abs (buf.getSample (0, i)); r += std::abs (buf.getSample (1, i)); }
        }
        expect (r < 1e-3 * l && l > 0.0, "pan all the way left, width 0: nothing on the right");
    }
    // ---- the filters: every mode and character stays sane with resonance, noise, key tracking and steps
    {
        auto p = fresh();
        plain (*p, 12);
        p->setValue (P::Speed, 0.6f); p->setValue (P::Chaos, 0.5f);
        p->setValue (P::Noise, 0.7f); p->setValue (P::KeyTrack, 1.f); p->setValue (P::Res, 0.95f);
        p->addLink (Src::Field, P::Cutoff);
        p->addLink (Src::Lfo1, P::Res);
        bool sane = true;
        juce::String worst;
        for (int mode = 0; mode < 6; ++mode)
            for (int model = 0; model < 4; ++model)
                for (int q = 0; q < 3; ++q)
                {
                    p->setValue (P::FMode, (float) mode); p->setValue (P::FModel, (float) model); p->setValue (P::FQuant, (float) q);
                    p->setValue (P::Cutoff, (float) ((mode * 7 + model * 3 + q) % 10) / 9.f);
                    Take t { *p };
                    t.run (0.6, hold ({ 36, 60, 84 }, 0.0, 0.4));
                    const bool ok = t.finite && t.peak < 8.f && t.peak > 1e-4f;
                    if (! ok) worst << " mode " << mode << " model " << model << " steps " << q << " peak " << t.peak << (t.finite ? "" : " (not finite)");
                    sane = sane && ok;
                }
        expect (sane, "filters: lp bp hp notch comb formant, every character, every step, with resonance, noise and key tracking" + worst);
        // formant: the vowels sound different (a against i: where the energy sits)
        p->setValue (P::FMode, 5.f); p->setValue (P::Noise, 0.f); p->setValue (P::KeyTrack, 0.f); p->setValue (P::Res, 0.5f);
        p->setValue (P::Position, 3.f);    // saw
        p->removeLink (p->findLink (Src::Field, P::Cutoff)); p->removeLink (p->findLink (Src::Lfo1, P::Res));
        auto ratio = [&] (float cut) {
            p->setValue (P::Cutoff, cut);
            Take t { *p };
            t.run (0.8, hold ({ 48 }, 0.0, 0.75));
            return t.at (261.63 * 9.0, 0.3, 0.7) / std::max (1e-9, t.at (261.63 * 3.0, 0.3, 0.7));   // around 2.3k against around 780
        };
        const double ra = ratio (0.f), ri = ratio (0.5f);
        expect (ri > 4.0 * ra, juce::String::formatted ("formant: 'i' is brighter than 'a' (%.2f against %.2f)", ri, ra));
        // comb: tuned to each node's note with key tracking and cutoff steps (a sine at the note, and noise: the
        // comb's overtones can only come from the noise ringing it)
        p->setValue (P::FMode, 4.f); p->setValue (P::FModel, 2.f); p->setValue (P::Res, 0.9f); p->setValue (P::KeyTrack, 1.f); p->setValue (P::FQuant, 1.f);
        p->setValue (P::Cutoff, std::log (261.63f / 20.f) / std::log (1000.f));   // C4 at C4
        p->setValue (P::Noise, 1.f); p->setValue (P::Level, 1.f);
        p->setValue (P::Position, 0.f);
        Take tc { *p };
        tc.run (1.0, hold ({ 55 }, 0.0, 0.95));                  // G3: the comb rings G3
        double peaksOn = 0.0, peaksOff = 0.0;
        for (int h = 2; h <= 5; ++h) { peaksOn += tc.at (196.0 * h, 0.3, 0.9); peaksOff += tc.at (196.0 * (h + 0.5), 0.3, 0.9); }
        expect (peaksOn > 3.0 * peaksOff, juce::String::formatted ("comb: rings the played note (harmonics %.4f against between %.4f)", peaksOn, peaksOff));
    }
    // ---- the fold, moving, on a wave that barely moves: no spikes (it divided a difference of two cosines taken with
    //      two different fold amounts by almost nothing)
    {
        auto p = fresh();
        plain (*p, 1);
        p->setValue (P::Position, 16.f); p->setValue (P::Octave, -3.f); p->setValue (P::Tune, -20.f);
        p->setValue (P::Fold, 0.7f); p->setValue (P::L1Rate, 0.9f);
        const int li = p->addLink (Src::Lfo1, P::Fold);
        p->links[(size_t) li].lo = -0.5f; p->links[(size_t) li].hi = 0.3f;
        p->linksChanged();
        Take t { *p };
        t.run (3.0, [] (juce::MidiBuffer& m, int pos) { if (pos % 24000 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 30 + (pos / 24000) * 5, (juce::uint8) 100), 0); });
        expect (t.finite && t.peak < 1.5f, juce::String::formatted ("a moving fold on a slow wave stays in bounds (peak %.2f)", t.peak));
    }
    // ---- sounds from before: detune came from chaos
    {
        auto p = fresh();
        juce::ValueTree t ("sound");
        juce::ValueTree prm ("params");
        prm.setProperty ("chaos", 0.5f, nullptr);
        t.appendChild (prm, nullptr);
        p->applySound (t);
        expect (std::abs (p->value (P::Detune) - 5.5f / 60.f) < 1e-3f, "an older sound keeps its detune (from its chaos)");
    }
    return bad == 0;
}

