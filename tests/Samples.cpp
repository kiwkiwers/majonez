// majonez tests: recordings of your own (their note, ends and loop; keys, grains, partials; blending, saving, undo) and
// the filter's own envelope.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include <juce_dsp/juce_dsp.h>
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
constexpr double kSr = 48000.0;
std::unique_ptr<MajonezProcessor> fresh()
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->loadPreset (0);
    p->initSound();
    // one plain node, nothing in its way
    for (auto kv : std::initializer_list<std::pair<int, float>> { { P::Nodes, 1.f }, { P::Width, 0.f }, { P::Focus, 0.f }, { P::Spread, 0.f }, { P::SpreadDn, 0.f }, { P::Detune, 0.f },
            { P::Fm, 0.f }, { P::Net, 0.f }, { P::Fold, 0.f }, { P::Anchor, 0.f }, { P::Cutoff, 1.f }, { P::Res, 0.f }, { P::Att, 0.f }, { P::Sus, 1.f }, { P::Rel, 0.2f }, { P::NodeAtt, 0.f },
            { P::NodeRel, 0.f }, { P::Limiter, 0.f }, { P::Impact, 0.f }, { P::VelSens, 0.f }, { P::SmpStagger, 0.f } }) p->setValue (kv.first, kv.second);
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    p->engine.syncSlots();
    return p;
}
struct Ev { double t; int note; int vel; };       // vel 0: off
std::vector<float> run (MajonezProcessor& p, double secs, std::vector<Ev> evs, std::function<void (double)> each = {}, std::vector<float>* right = nullptr)
{
    const int n = (int) (secs * kSr), bs = 256;
    juce::AudioBuffer<float> buf (2, bs);
    std::vector<float> out;
    if (right != nullptr) right->clear();
    for (int pos = 0; pos < n; pos += bs)
    {
        juce::MidiBuffer m;
        for (const auto& e : evs) { const int at = (int) (e.t * kSr) - pos; if (at >= 0 && at < bs) m.addEvent (e.vel > 0 ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel) : juce::MidiMessage::noteOff (1, e.note), at); }
        if (each) each ((double) pos / kSr);
        buf.clear();
        p.processBlock (buf, m);
        out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + bs);
        if (right != nullptr) right->insert (right->end(), buf.getReadPointer (1), buf.getReadPointer (1) + bs);
    }
    return out;
}
double rmsOf (const std::vector<float>& x, double from, double to)
{
    double e = 0.0; int n = 0;
    for (int i = (int) (from * kSr); i < (int) (to * kSr) && i < (int) x.size(); ++i, ++n) e += (double) x[(size_t) i] * x[(size_t) i];
    return std::sqrt (e / std::max (1, n));
}
double db (double a) { return 20.0 * std::log10 (std::max (1e-9, a)); }
// the frequency of the strongest line between lo and hi (Hann, 32768 points from `from`, a parabola on the top)
double line (const std::vector<float>& x, double from, double lo, double hi, double* level = nullptr, int order = 15)
{
    const int N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> b ((size_t) (2 * N), 0.f);
    const int s0 = (int) (from * kSr);
    for (int i = 0; i < N && s0 + i < (int) x.size(); ++i) b[(size_t) i] = x[(size_t) (s0 + i)] * (float) (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / N));
    fft.performRealOnlyForwardTransform (b.data(), true);
    auto mag = [&] (int k) { return std::hypot ((double) b[(size_t) (2 * k)], (double) b[(size_t) (2 * k + 1)]); };
    int at = std::max (1, (int) (lo * N / kSr));
    for (int k = at; k < std::min (N / 2 - 1, (int) (hi * N / kSr)); ++k) if (mag (k) > mag (at)) at = k;
    const double a = std::log (mag (at - 1) + 1e-12), c = std::log (mag (at) + 1e-12), d = std::log (mag (at + 1) + 1e-12), q = a - 2 * c + d;
    if (level != nullptr) *level = std::exp (c - 0.25 * (a - d) * (q < 0 ? 0.5 * (a - d) / q : 0.0)) * 4.0 / N;
    return ((double) at + (q < 0 ? 0.5 * (a - d) / q : 0.0)) * kSr / N;
}
// the fundamental of x near hz, in cents off it
double centsOff (const std::vector<float>& x, double from, double hz) { return 1200.0 * std::log2 (line (x, from, hz * 0.7, hz * 1.4) / hz); }
// how much of x's power lies on lines at multiples of hz (the rest: noise, aliases), in dB under it
double dirt (const std::vector<float>& x, double from, double hz)
{
    constexpr int order = 15, N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> b ((size_t) (2 * N), 0.f);
    const int s0 = (int) (from * kSr);
    for (int i = 0; i < N; ++i) { const double t = 2.0 * 3.14159265358979 * i / N; b[(size_t) i] = x[(size_t) (s0 + i)] * (float) (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t)); }
    fft.performRealOnlyForwardTransform (b.data(), true);
    double on = 0.0, off = 0.0;
    for (int k = 20; k < N / 2; ++k)
    {
        const double f = k * kSr / N, h = f / hz, p = (double) b[(size_t) (2 * k)] * b[(size_t) (2 * k)] + (double) b[(size_t) (2 * k + 1)] * b[(size_t) (2 * k + 1)];
        if (std::round (h) >= 1.0 && std::abs (h - std::round (h)) * hz < 6.0 * kSr / N) on += p; else off += p;
    }
    return 10.0 * std::log10 (off / std::max (1e-20, on) + 1e-14);
}

double hzOf (double midi) { return 440.0 * std::exp2 ((midi - 69.0) / 12.0); }
// recordings: a tone with overtones (falling as 1/h), swelling in and out, with vibrato
std::vector<float> tone (double midi, double secs, double sr = kSr, int harmonics = 20, double vibCents = 0.0, double vibHz = 5.5)
{
    std::vector<float> x ((size_t) (secs * sr));
    double ph = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / sr, hz = hzOf (midi + 0.01 * vibCents * std::sin (2 * 3.14159265358979 * vibHz * t));
        ph += hz / sr;
        double v = 0.0;
        for (int h = 1; h <= harmonics && hz * h < 0.45 * sr; ++h) v += std::sin (2 * 3.14159265358979 * std::fmod (ph * h, 1.0) + h * 1.3) / h;
        const double env = std::min (1.0, t / 0.06) * std::min (1.0, (secs - t) / 0.1);
        x[i] = (float) (0.4 * v * env);
    }
    return x;
}
std::vector<float> noise (double secs, double fall = 0.0)
{
    juce::Random r (5);
    std::vector<float> x ((size_t) (secs * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = (r.nextFloat() * 2.f - 1.f) * (fall > 0.0 ? (float) std::exp (-(double) i / kSr / fall) : 0.7f);
    return x;
}
// a struck bar: overtones off the whole multiples, each dying at its own rate
const double kBar[] = { 1.0, 2.756, 5.404, 8.933 };
std::vector<float> bar (double midi, double secs)
{
    std::vector<float> x ((size_t) (secs * kSr));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / kSr;
        double v = 0.0;
        for (int k = 0; k < 4; ++k) v += std::sin (2 * 3.14159265358979 * hzOf (midi) * kBar[k] * t) * std::exp (-t * (1.0 + k * 1.5)) / (1 + k);
        x[i] = (float) (0.4 * v);
    }
    return x;
}
// four quarters of a second: 200, 400, 800, 1600 Hz (so you can tell where in it something reads)
std::vector<float> marks()
{
    std::vector<float> x ((size_t) kSr);
    double ph = 0.0;
    for (size_t i = 0; i < x.size(); ++i) { ph += 200.0 * (1 << (i / 12000)) / kSr; x[i] = (float) (0.8 * std::sin (2 * 3.14159265358979 * std::fmod (ph, 1.0))); }
    return x;
}
std::shared_ptr<const Sample> made (const std::vector<float>& x, double sr = kSr, const char* name = "test") { return Sample::make (name, x.data(), (int) x.size(), sr); }
void put (MajonezProcessor& p, const std::vector<float>& x, bool fit = true)
{
    p.setSample (made (x));
    if (fit) p.fitSample();
    else { p.setValue (P::SmpMix, 1.f); p.setValue (P::SmpRoot, 60.f); }
}
float jumpOf (const std::vector<float>& x, double from, double to)
{
    // the sharpest corner (second difference) against the usual one: a click stands out
    std::vector<float> d;
    for (int i = std::max (2, (int) (from * kSr)); i < (int) (to * kSr) && i < (int) x.size(); ++i) d.push_back (std::abs (x[(size_t) i] - 2.f * x[(size_t) i - 1] + x[(size_t) i - 2]));
    auto s = d;
    std::nth_element (s.begin(), s.begin() + (long) (s.size() * 99 / 100), s.end());
    return *std::max_element (d.begin(), d.end()) / std::max (1e-6f, s[s.size() * 99 / 100]);
}

// ---------------------------------------------------------------- what is found in a recording
void found()
{
    juce::String line1;
    bool ok = true;
    for (double m : { 28.1, 40.0, 57.23, 69.0, 84.4, 96.7 })
    {
        const auto s = made (tone (m, 1.5));
        const double off = s != nullptr && s->pitched ? (s->rootMidi - m) * 100.0 : 999.0;
        ok = ok && std::abs (off) < 3.0;
        line1 << juce::String (m, 1) << ": " << juce::String (off, 1) << " ct  ";
    }
    expect (ok, "the note of a recording, to a few cents (" + line1.trim() + ")");
    {
        // harder ones: like instruments, not like a textbook
        auto voice = [] (double m, double secs, std::function<double (int, double)> level, double breath, double slideFrom = 0.0) {
            std::vector<float> x ((size_t) (secs * kSr));
            juce::Random r (2);
            double ph = 0.0, lp = 0.0;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / kSr, hz = hzOf (m + slideFrom * std::exp (-t * 12.0) + 0.15 * std::sin (2 * 3.14159265358979 * 5.2 * t) * std::min (1.0, t));
                ph += hz / kSr;
                double v = 0.0;
                for (int h = 1; h <= 16 && hz * h < 20000.0; ++h) v += level (h, hz * h) * std::sin (2 * 3.14159265358979 * std::fmod (ph * h, 1.0) + h * h);
                lp += 0.3 * ((r.nextFloat() * 2.0 - 1.0) - lp);
                x[i] = (float) (0.2 * (v + breath * lp) * std::min (1.0, t / 0.05) * std::min (1.0, (secs - t) / 0.08));
            }
            return x;
        };
        auto pluck = [] (double m, double secs) {
            // a string: noise round a delay, a little darker each time
            std::vector<float> x ((size_t) (secs * kSr));
            const double per = kSr / hzOf (m);
            const int n = (int) (per - 0.5);
            const float f = (float) (per - 0.5 - n), c = (1.f - f) / (1.f + f);
            juce::Random r (8);
            std::vector<float> d ((size_t) n);
            for (auto& v : d) v = r.nextFloat() * 2.f - 1.f;
            float last = 0.f, ax = 0.f, ay = 0.f;
            for (size_t i = 0, k = 0; i < x.size(); ++i, k = (k + 1) % d.size())
            {
                const float y = d[k], av = 0.5f * (y + last); last = y;
                const float ap = c * av + ax - c * ay; ax = av; ay = ap;
                d[k] = ap * 0.997f; x[i] = 0.6f * y;
            }
            return x;
        };
        struct T { const char* what; double midi; std::vector<float> x; };
        const T ts[] = { { "weak first overtone", 48.3, voice (48.3, 1.5, [] (int h, double) { return h == 1 ? 0.03 : 1.0 / h; }, 0.05) },
                         { "strong second", 60.0, voice (60.0, 1.5, [] (int h, double) { return h == 2 ? 2.0 : 0.6 / h; }, 0.05) },
                         { "a reed (odd ones)", 55.0, voice (55.0, 1.2, [] (int h, double) { return h % 2 == 1 ? 1.0 / h : 0.05 / h; }, 0.05) },
                         { "a breathy flute", 74.0, voice (74.0, 1.2, [] (int h, double) { return h <= 3 ? 1.0 / (h * h) : 0.0; }, 1.2) },
                         { "a sung vowel", 52.0, voice (52.0, 1.2, [] (int, double f) { return std::exp (-std::pow ((f - 700.0) / 300.0, 2.0)) + 0.5 * std::exp (-std::pow ((f - 1150.0) / 250.0, 2.0)) + 0.05; }, 0.1) },
                         { "a slide into the note", 64.0, voice (64.0, 1.5, [] (int h, double) { return 1.0 / h; }, 0.05, -3.0) },
                         { "a plucked string", 50.0, pluck (50.0, 1.5) } };
        juce::String said; bool fine = true;
        for (const auto& q : ts)
        {
            const auto s = made (q.x);
            const double off = s->pitched ? (s->rootMidi - q.midi) * 100.0 : 9999.0;
            fine = fine && std::abs (off) < 15.0;
            said << q.what << " " << juce::String (off, 0 + 1) << " ct, ";
        }
        expect (fine, "... and of harder ones: " + said.dropLastCharacters (2));
    }
    {
        const auto s = made (tone (62.0, 2.0, kSr, 14, 45.0));
        expect (s->pitched && std::abs (s->rootMidi - 62.0) < 0.12, "... with vibrato (" + juce::String ((s->rootMidi - 62.0) * 100.0, 1) + " ct)");
        const auto w = made (noise (1.0)), d = made (noise (0.4, 0.05));
        expect (! w->pitched && ! d->pitched, "noise and a drum have none");
        const auto b = made (bar (64.0, 1.5));
        expect (b->pitched && std::abs (b->rootMidi - 64.0) < 0.1, "a struck bar has one (" + juce::String (b->rootMidi, 2) + ")");
        const auto h = made (tone (57.0, 1.0, 96000.0), 96000.0);
        expect (std::abs (h->rate - 48000.0) < 1.0 && std::abs (h->rootMidi - 57.0) < 0.03, "a 96 kHz recording comes down to 48 (" + juce::String (h->rootMidi, 2) + ")");
    }
    {
        // silence before and after is left out by the start and end, not cut away
        auto x = tone (60.0, 1.0);
        std::vector<float> y (24000, 0.f);
        y.insert (y.end(), x.begin(), x.end()); y.insert (y.end(), 24000, 0.f);
        const auto s = made (y);
        expect (std::abs (s->startAt - 0.25f) < 0.01f && std::abs (s->endAt - 0.75f) < 0.02f && s->length == (int) y.size(),
                "the silence around it lies outside start and end (" + juce::String (s->startAt, 3) + ", " + juce::String (s->endAt, 3) + ")");
    }
    {
        const auto a = made (tone (57.0, 2.0)), p2 = made (bar (57.0, 2.0)), d = made (noise (0.4, 0.05));
        expect (a->loops && ! p2->loops && ! d->loops, juce::String ("a held tone gets a loop, a struck bar and a drum none (") + (a->loops ? "1" : "0") + (p2->loops ? "1" : "0") + (d->loops ? "1" : "0") + ")");
        const double per = kSr / hzOf (57.0), cycles = (a->loopB - a->loopA) * a->length / per;
        expect (std::abs (cycles - std::round (cycles)) < 0.02 && a->joinLikeness (a->loopA * a->length, a->loopB * a->length, 2000.0) > 0.98f,
                "... a whole number of its cycles long (" + juce::String (cycles, 2) + ")");
        juce::String why;
        std::vector<float> none (4800, 0.f);
        const bool nothing = Sample::make ("x", none.data(), 4800, kSr, &why) == nullptr;
        expect (nothing && why.isNotEmpty(), "silence is turned away (" + why + ")");
    }
}

// ---------------------------------------------------------------- keys
void keysTests()
{
    auto p = fresh();
    put (*p, tone (57.23, 2.0));
    expect (p->value (P::SmpMix) > 0.99f && (int) p->value (P::SmpRoot) == 57 && std::abs (p->value (P::SmpFine) + 23.f) < 3.f,
            "loading one: heard, its note " + synthParam (P::SmpRoot).format (p->value (P::SmpRoot)) + ", fine " + juce::String (juce::roundToInt (p->value (P::SmpFine))) + " ct");
    juce::String how; bool ok = true;
    for (int n : { 36, 50, 57, 64, 81 })
    {
        const auto x = run (*p, 1.6, { { 0.0, n, 100 }, { 1.2, n, 0 } });
        const double off = centsOff (x, 0.3, hzOf (n));
        ok = ok && std::abs (off) < 4.0;
        how << n << ": " << juce::String (off, 1) << " ct  ";
    }
    expect (ok, "keys: every key plays its own note (" + how.trim() + ")");
    // by hand
    p->setValue (P::SmpTune, 7.f);
    auto x = run (*p, 1.4, { { 0.0, 57, 100 }, { 1.2, 57, 0 } });
    expect (std::abs (centsOff (x, 0.3, hzOf (64))) < 4.0, "tune +7 st: a fifth up");
    p->setValue (P::SmpTune, 0.f); p->setValue (P::SmpFine, p->value (P::SmpFine) + 40.f);
    x = run (*p, 1.4, { { 0.0, 57, 100 }, { 1.2, 57, 0 } });
    expect (std::abs (centsOff (x, 0.3, hzOf (57.4))) < 4.0, "fine +40 ct by hand");
    p->fitSample();
    p->setValue (P::SmpRoot, 45.f);
    x = run (*p, 1.4, { { 0.0, 57, 100 }, { 1.2, 57, 0 } });
    expect (std::abs (centsOff (x, 0.3, hzOf (69))) < 4.0, "the recorded note set an octave lower: it plays an octave higher");
    p->fitSample();
    p->setValue (P::SmpTrack, 0.f);
    x = run (*p, 1.4, { { 0.0, 72, 100 }, { 1.2, 72, 0 } });
    expect (std::abs (centsOff (x, 0.3, hzOf (57.0))) < 4.0, "follows keys at 0: every key plays it as it is");
    p->setValue (P::SmpTrack, 1.f);

    // clean, up and down
    how.clear(); ok = true;
    for (int n : { 45, 57, 64, 76, 88 })
    {
        const auto y = run (*p, 1.6, { { 0.0, n, 100 }, { 1.4, n, 0 } });
        const double d = dirt (y, 0.4, line (y, 0.4, hzOf (n) * 0.9, hzOf (n) * 1.1));
        ok = ok && d < -55.0;
        how << n << ": " << juce::String (juce::roundToInt (d)) << " dB  ";
    }
    expect (ok, "clean at every pitch: what is not on its overtones (" + how.trim() + ")");
    // held far longer than it lasts: the loop goes round without a click or a pump
    x = run (*p, 8.2, { { 0.0, 57, 100 }, { 8.0, 57, 0 } });
    double lo = 1e9, hi = -1e9;
    for (double t = 0.4; t < 7.8; t += 0.05) { const double l = db (rmsOf (x, t, t + 0.05)); lo = std::min (lo, l); hi = std::max (hi, l); }
    expect (hi - lo < 1.0 && jumpOf (x, 0.4, 7.8) < 1.5f, "looped for 8 s: level within " + juce::String (hi - lo, 2) + " dB, sharpest corner " + juce::String (jumpOf (x, 0.4, 7.8), 2) + " x the usual");

    // start, end and loops, by where it reads
    auto at = [&] (const std::vector<float>& y, double t) { return line (y, t, 100.0, 3000.0, nullptr, 12); };
    auto q = fresh();
    put (*q, marks(), false);
    q->setValue (P::SmpStart, 0.25f); q->setValue (P::SmpEnd, 0.75f); q->setValue (P::SmpLoop, 0.f);
    x = run (*q, 1.0, { { 0.0, 60, 100 }, { 0.9, 60, 0 } });
    expect (std::abs (at (x, 0.05) - 400.0) < 20.0 && std::abs (at (x, 0.35) - 800.0) < 30.0 && db (rmsOf (x, 0.55, 0.85)) < -90.0,
            "start and end: it begins where you say and stops where you say");
    q->setValue (P::SmpLoop, 1.f); q->setValue (P::SmpLoopA, 0.5f); q->setValue (P::SmpLoopB, 0.75f); q->setValue (P::SmpEnd, 1.f); q->setValue (P::SmpFade, 0.f);
    x = run (*q, 3.0, { { 0.0, 60, 100 } });
    expect (std::abs (at (x, 1.0) - 800.0) < 30.0 && std::abs (at (x, 2.7) - 800.0) < 30.0, "loop: round and round between its points");
    run (*q, 1.0, { { 0.0, 60, 0 } });
    q->setValue (P::SmpLoop, 3.f); q->setValue (P::Rel, 0.8f);
    x = run (*q, 2.4, { { 0.0, 60, 100 }, { 1.5, 60, 0 } });
    expect (std::abs (at (x, 1.3) - 800.0) < 30.0 && std::abs (at (x, 1.80) - 1600.0) < 60.0, "while held: let go, it plays on to its end");
    q->setValue (P::Rel, 0.2f); q->setValue (P::SmpLoop, 2.f); q->setValue (P::SmpLoopA, 0.25f);
    std::vector<float> place;
    x = run (*q, 2.6, { { 0.0, 60, 100 } }, [&] (double) { SynthView v; q->engine.synth.view.read (v); if (v.newest >= 0) place.push_back (v.voices[(size_t) v.newest].smp[0]); });
    int turns = 0; bool inside = true;
    for (size_t i = 2; i < place.size(); ++i) { if ((place[i] - place[i - 1]) * (place[i - 1] - place[i - 2]) < 0.f) ++turns; if (i > 140) inside = inside && place[i] > 0.24f && place[i] < 0.76f; }
    expect (turns >= 3 && turns <= 5 && inside, "back and forth: it turns at each end (" + juce::String (turns) + " turns in 2.6 s)");
    run (*q, 1.0, { { 0.0, 60, 0 } });
    // a start in the middle comes in without a click, moved by velocity
    q->setValue (P::SmpLoop, 0.f); q->setValue (P::SmpStart, 0.f);
    const int k = q->addLink (Src::Vel, P::SmpStart);
    q->links[(size_t) k].lo = 0.f; q->links[(size_t) k].hi = 0.5f; q->linksChanged();
    x = run (*q, 0.5, { { 0.0, 60, 127 }, { 0.3, 60, 0 } });
    expect (std::abs (at (x, 0.05) - 800.0) < 40.0, "velocity moves the start");

    // a section: many nodes, a little apart
    auto e = fresh();
    put (*e, tone (57.0, 2.0));
    e->setValue (P::Nodes, 24.f); e->setValue (P::Detune, 0.15f);
    e->setValue (P::SmpStagger, 0.f);
    const auto together = run (*e, 1.4, { { 0.0, 57, 100 }, { 1.0, 57, 0 } });
    e->setValue (P::SmpStagger, 0.45f);
    const auto apart = run (*e, 1.4, { { 0.0, 57, 100 }, { 1.0, 57, 0 } });
    float pk1 = 0.f, pk2 = 0.f;
    for (float v : together) pk1 = std::max (pk1, std::abs (v));
    for (float v : apart) pk2 = std::max (pk2, std::abs (v));
    expect (pk1 < 1.6f && pk2 < 1.6f && pk1 > 0.1f, "24 nodes on one recording, together or 50 ms apart: no wall of level (peaks " + juce::String (pk1, 2) + ", " + juce::String (pk2, 2) + ")");
    // legato: the same recording goes on at the new pitch; retriggered: it starts again without a click
    auto l = fresh();
    put (*l, tone (57.0, 2.0));
    l->setValue (P::Mode, 2.f);
    std::vector<float> where;
    x = run (*l, 1.4, { { 0.0, 57, 100 }, { 0.6, 64, 100 }, { 1.2, 57, 0 }, { 1.2, 64, 0 } }, [&] (double) { SynthView v; l->engine.synth.view.read (v); where.push_back (v.newest >= 0 ? v.voices[(size_t) v.newest].smp[0] : -1.f); });
    bool on = true;
    for (size_t i = 12; i < 200; ++i) on = on && where[i] > 0.02f;
    expect (on && std::abs (1200 * std::log2 (line (x, 0.7, 280, 380, nullptr, 14) / hzOf (64))) < 6.0, juce::String ("legato: a new note goes on in the same recording (") + (on ? "on, " : "off, ") + juce::String (1200 * std::log2 (line (x, 0.7, 280, 380, nullptr, 14) / hzOf (64)), 1) + " ct)");
    l->setValue (P::Mode, 1.f);
    x = run (*l, 1.6, { { 0.0, 57, 100 }, { 0.6, 57, 0 }, { 0.6, 57, 100 }, { 1.2, 57, 0 } });
    expect (jumpOf (x, 0.55, 0.7) < 6.f, "mono: struck again it starts over without a click (" + juce::String (jumpOf (x, 0.55, 0.7), 1) + ")");
}

// ---------------------------------------------------------------- grains
void grainTests()
{
    auto p = fresh();
    put (*p, tone (57.0, 2.0, kSr, 12));
    p->setValue (P::SmpMode, 1.f); p->setValue (P::SmpPlace, 0.f); p->setValue (P::SmpSpot, 0.5f); p->setValue (P::SmpSpeed, 0.f); p->setValue (P::SmpJitter, 0.2f);
    auto x = run (*p, 3.2, { { 0.0, 64, 100 }, { 3.0, 64, 0 } });
    double lo = 1e9, hi = -1e9;
    for (double t = 0.3; t < 2.9; t += 0.02) { const double l = db (rmsOf (x, t, t + 0.02)); lo = std::min (lo, l); hi = std::max (hi, l); }
    expect (std::abs (centsOff (x, 0.4, hzOf (64))) < 5.0 && hi - lo < 3.0, "grains held still: one steady note (" + juce::String (centsOff (x, 0.4, hzOf (64)), 1) + " ct, level within " + juce::String (hi - lo, 1) + " dB)");
    // the pitch moves, the recording's own time does not
    auto q = fresh();
    put (*q, marks(), false);
    q->setValue (P::SmpMode, 1.f); q->setValue (P::SmpPlace, 0.f); q->setValue (P::SmpJitter, 0.f); q->setValue (P::SmpGrain, 0.35f);
    auto at = [&] (const std::vector<float>& y, double t) { return line (y, t, 100.0, 6000.0, nullptr, 12); };
    for (int n : { 60, 72 })
    {
        const double up = std::exp2 ((n - 60) / 12.0);
        x = run (*q, 1.4, { { 0.0, n, 100 }, { 1.3, n, 0 } });
        expect (std::abs (at (x, 0.10) / (200 * up) - 1) < 0.1 && std::abs (at (x, 0.34) / (400 * up) - 1) < 0.08 && std::abs (at (x, 0.60) / (800 * up) - 1) < 0.06 && std::abs (at (x, 0.85) / (1600 * up) - 1) < 0.05
                && db (rmsOf (x, 1.15, 1.3)) < -60.0, juce::String ("grains at the recording's own speed, key ") + juce::String (n) + ": each quarter in its own time, then silence");
    }
    q->setValue (P::SmpSpeed, 0.5f);
    x = run (*q, 1.4, { { 0.0, 60, 100 }, { 1.3, 60, 0 } });
    expect (std::abs (at (x, 0.7) / 400.0 - 1) < 0.08, "half speed: half as far");
    q->setValue (P::SmpSpeed, -1.f); q->setValue (P::SmpSpot, 1.f);
    x = run (*q, 1.4, { { 0.0, 60, 100 }, { 1.3, 60, 0 } });
    expect (std::abs (at (x, 0.08) / 1600.0 - 1) < 0.08 && std::abs (at (x, 0.6) / 400.0 - 1) < 0.1, "backwards from the end");
    // by place: the nodes read all over it
    q->setValue (P::SmpSpeed, 0.f); q->setValue (P::SmpSpot, 0.f); q->setValue (P::SmpPlace, 1.f); q->setValue (P::Nodes, 32.f);
    float a = 1.f, b = 0.f; float worst = 0.f;
    run (*q, 1.0, { { 0.0, 60, 100 }, { 0.9, 60, 0 } }, [&] (double t) {
        SynthView v; q->engine.synth.view.read (v);
        if (v.newest < 0 || t < 0.1 || t > 0.8) return;
        const auto& vv = v.voices[(size_t) v.newest];
        for (int i = 0; i < vv.nodes; ++i) { a = std::min (a, vv.smp[(size_t) i]); b = std::max (b, vv.smp[(size_t) i]); worst = std::max (worst, std::abs (vv.smp[(size_t) i] - (0.5f + 0.5f * juce::jlimit (-1.f, 1.f, vv.x[(size_t) i] / 1.f)))); }
    });
    expect (a < 0.25f && b > 0.75f, "by place: the nodes read from all over the recording (" + juce::String (a, 2) + " to " + juce::String (b, 2) + ")");
}

// ---------------------------------------------------------------- partials
void partialTests()
{
    const auto src = tone (57.0, 1.5, kSr, 16);
    auto p = fresh();
    put (*p, src);
    p->setValue (P::SmpMode, 2.f); p->setValue (P::Nodes, 48.f); p->setValue (P::SmpLoop, 0.f);
    auto x = run (*p, 1.6, { { 0.0, 57, 100 }, { 1.55, 57, 0 } });
    // each overtone as loud (beside the first) as in the recording
    double worst = 0.0; juce::String how;
    double r1 = 0.0, x1 = 0.0;
    line (src, 0.5, hzOf (57) * 0.9, hzOf (57) * 1.1, &r1); line (x, 0.5, hzOf (57) * 0.9, hzOf (57) * 1.1, &x1);
    for (int h = 2; h <= 16; ++h) { double a = 0.0, b = 0.0; const double f = hzOf (57) * h; line (src, 0.5, f - 40, f + 40, &a); line (x, 0.5, f - 40, f + 40, &b); worst = std::max (worst, std::abs (db (a / r1) - db (b / x1))); how << juce::String (db (b / x1) - db (a / r1), 2) << " "; }
    expect (worst < 1.0, "partials: every overtone as loud as in the recording (dB: " + how.trim() + ")");
    const double full = db (rmsOf (x, 0.4, 1.2)) - db (rmsOf (src, 0.4, 1.2));
    auto k = fresh();
    put (*k, src);
    k->setValue (P::SmpLoop, 0.f);
    const auto y = run (*k, 1.6, { { 0.0, 57, 100 }, { 1.55, 57, 0 } });
    expect (std::abs (db (rmsOf (x, 0.4, 1.2)) - db (rmsOf (y, 0.4, 1.2))) < 1.5, "... and together as loud as keys plays it (" + juce::String (db (rmsOf (x, 0.4, 1.2)) - db (rmsOf (y, 0.4, 1.2)), 2) + " dB)");
    juce::ignoreUnused (full);
    // another key: another pitch, the same time
    x = run (*p, 2.0, { { 0.0, 69, 100 }, { 1.95, 69, 0 } });
    expect (std::abs (centsOff (x, 0.4, hzOf (69))) < 3.0 && db (rmsOf (x, 1.2, 1.35)) > -40.0 && db (rmsOf (x, 1.65, 1.9)) < -70.0, "an octave up it lasts as long");
    // a bar keeps its own overtones
    auto b = fresh();
    put (*b, bar (64.0, 1.5));
    b->setValue (P::SmpMode, 2.f); b->setValue (P::Nodes, 16.f);
    x = run (*b, 1.4, { { 0.0, 67, 100 }, { 1.3, 67, 0 } });
    bool ok = true; how.clear();
    for (int i = 0; i < 4; ++i) { const double f = hzOf (67) * kBar[i], g = line (x, 0.1, f * 0.95, f * 1.05); ok = ok && std::abs (1200 * std::log2 (g / f)) < 8.0; how << juce::String (1200 * std::log2 (g / f), 1) << " "; }
    expect (ok, "a struck bar keeps its own overtones, off the whole multiples (cents " + how.trim() + ")");
    // vibrato comes along
    auto v = fresh();
    put (*v, tone (62.0, 2.0, kSr, 10, 50.0, 5.0));
    v->setValue (P::SmpMode, 2.f); v->setValue (P::Nodes, 10.f); v->setValue (P::SmpLoop, 0.f);
    x = run (*v, 1.9, { { 0.0, 62, 100 } });
    double lo = 1e9, hi = 0.0;
    for (double t = 0.3; t < 1.5; t += 0.01) { const double f = line (x, t, hzOf (62) * 0.9, hzOf (62) * 1.1, nullptr, 11); lo = std::min (lo, f); hi = std::max (hi, f); }
    expect (1200 * std::log2 (hi / lo) > 60.0 && 1200 * std::log2 (hi / lo) < 130.0, "its vibrato comes along (" + juce::String (juce::roundToInt (1200 * std::log2 (hi / lo))) + " ct wide)");
    // held still: one moment, for ever
    p->setValue (P::SmpSpeed, 0.f); p->setValue (P::SmpSpot, 0.5f);
    x = run (*p, 4.0, { { 0.0, 57, 100 } });
    expect (std::abs (db (rmsOf (x, 0.5, 1.0)) - db (rmsOf (x, 3.4, 3.9))) < 0.3, "held still: one moment of it for as long as you like");
}

// ---------------------------------------------------------------- with the wave, hits, fm; kept with the sound
void together()
{
    // blend at 0: exactly the synth it was
    auto a = fresh(), b = fresh();
    for (auto* p : { a.get(), b.get() }) { p->setValue (P::Nodes, 12.f); p->setValue (P::Fold, 0.3f); p->setValue (P::Net, 0.4f); p->setValue (P::SeedLock, 1.f); }
    b->setSample (made (tone (57.0, 1.0)));
    const auto x = run (*a, 1.0, { { 0.0, 57, 100 }, { 0.8, 57, 0 } }), y = run (*b, 1.0, { { 0.0, 57, 100 }, { 0.8, 57, 0 } });
    expect (x == y, "blend at 0: not a sample of difference");
    b->setValue (P::SmpMix, 1.f);
    run (*b, 0.3, { { 0.0, 57, 100 }, { 0.2, 57, 0 } });
    // half and half, and by the lane: the first nodes the wave, the rest the recording
    auto c = fresh();
    put (*c, noise (1.0));
    c->setValue (P::SmpLoop, 1.f); c->setValue (P::SmpLoopA, 0.2f); c->setValue (P::SmpLoopB, 0.9f);
    auto toneShare = [&] (const std::vector<float>& z) { return dirt (z, 0.3, hzOf (57)); };
    const double all = toneShare (run (*c, 1.3, { { 0.0, 57, 100 }, { 1.2, 57, 0 } }));
    c->setValue (P::SmpMix, 0.5f);
    const double mid = toneShare (run (*c, 1.3, { { 0.0, 57, 100 }, { 1.2, 57, 0 } }));
    c->setValue (P::SmpMix, 0.f);
    const double none = toneShare (run (*c, 1.3, { { 0.0, 57, 100 }, { 1.2, 57, 0 } }));
    expect (all > 8.0 && std::abs (mid) < 12.0 && none < -50.0, "blend: noise " + juce::String (juce::roundToInt (all)) + " dB over the tone, " + juce::String (juce::roundToInt (mid)) + ", " + juce::String (juce::roundToInt (none)));
    c->setValue (P::Nodes, 2.f); c->setValue (P::SmpMix, 0.f);
    c->lanes[NT::SmpMix].offset[1] = 1.f; c->linksChanged();
    const double lane = toneShare (run (*c, 1.3, { { 0.0, 57, 100 }, { 1.2, 57, 0 } }));
    expect (lane > -20.0 && lane < 12.0, "by the lane: one node the wave, one the recording (" + juce::String (juce::roundToInt (lane)) + " dB)");
    // fm and the network reach it
    auto f = fresh();
    put (*f, tone (57.0, 1.5, kSr, 1));
    auto over = [&] { const auto z = run (*f, 1.2, { { 0.0, 57, 100 }, { 1.1, 57, 0 } }); double u = 0, w = 0; line (z, 0.3, 200, 240, &u); line (z, 0.3, 600, 720, &w); return db (w / u); };
    const double plain = over();
    f->setValue (P::Fm, 0.6f); f->setValue (P::Ratio, 2.f);
    const double fm = over();
    f->setValue (P::Fm, 0.f); f->setValue (P::Nodes, 2.f); f->setValue (P::Net, 0.8f);
    const double net = over();
    expect (plain < -60.0 && fm > -20.0 && net > -45.0, "fm and the network bend the recording too (overtones " + juce::String (juce::roundToInt (plain)) + ", " + juce::String (juce::roundToInt (fm)) + ", " + juce::String (juce::roundToInt (net)) + " dB)");
    // hits play it from its start
    auto h = fresh();
    put (*h, marks(), false);
    h->setValue (P::Trig, 2.f); h->setValue (P::Sus, 0.f); h->setValue (P::NodeRel, 0.75f);
    RhythmLanes r;
    r.lane[0].on = true; r.lane[0].steps = 16; r.lane[0].rate = 4; r.lane[0].band = 0; r.lane[0].step.fill (1);
    h->engine.setRhythm (r);
    int starts = 0; float last = -1.f;
    run (*h, 4.2, { { 0.0, 60, 100 } }, [&] (double) { SynthView v; h->engine.synth.view.read (v); const float s = v.newest >= 0 ? v.voices[(size_t) v.newest].smp[0] : -1.f; if (s >= 0.f && (last < 0.f || s < last)) ++starts; last = s; });
    expect (starts == 5, "the note and then hits: every step of the lane plays it from its start (" + juce::String (starts) + " in 4 s)");

    // kept: the state, a preset, undo; gone with a plain sound
    auto s = fresh();
    put (*s, tone (57.23, 1.0));
    s->setValue (P::SmpFine, -11.f); s->setValue (P::SmpMode, 1.f);
    juce::MemoryBlock mb;
    s->getStateInformation (mb);
    auto t = fresh();
    t->setStateInformation (mb.getData(), (int) mb.getSize());
    expect (t->sample != nullptr && t->sample->hash == s->sample->hash && std::abs (t->value (P::SmpFine) + 11.f) < 0.01f && (int) t->value (P::SmpMode) == 1
            && std::abs (t->sample->rootMidi - s->sample->rootMidi) < 1e-4f, "saved with the sound, whole (" + juce::String (juce::roundToInt ((double) mb.getSize() / 1024.0)) + " kB for a second)");
    for (auto* q : { s.get(), t.get() }) { q->setValue (P::SmpMode, 0.f); q->setValue (P::SeedLock, 1.f); q->prepareToPlay (kSr, 256); }
    expect (run (*s, 0.6, { { 0.0, 50, 100 } }) == run (*t, 0.6, { { 0.0, 50, 100 } }), "... and it plays the same");
    const auto hash = s->sample->hash;
    const auto before = s->captureSound();
    s->loadPreset (1);
    const bool gone = s->sample == nullptr;
    s->applySound (before);
    expect (gone && s->sample != nullptr && s->sample->hash == hash, "a preset without one takes it away; undo brings it back");
    s->freeRetired (true);

    // a file: stereo, 44.1 kHz, with a loop of its own
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("majonez-sample-test");
    dir.deleteRecursively(); dir.createDirectory();
    const auto z = tone (50.0, 1.0, 44100.0);
    for (int k = 0; k < 2; ++k)
    {
        const auto file = dir.getChildFile (k == 0 ? "a cello.wav" : "b flute.wav");
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (file);
        auto o = juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24);
        if (k == 0) o = o.withMetadata ("NumSampleLoops", "1").withMetadata ("Loop0Start", "10000").withMetadata ("Loop0End", "29999").withMetadata ("Loop0Type", "0").withMetadata ("MidiUnityNote", "50");
        auto w = wav.createWriterFor (os, o);
        juce::AudioBuffer<float> st (2, (int) z.size());
        for (int i = 0; i < st.getNumSamples(); ++i) { st.setSample (0, i, z[(size_t) i]); st.setSample (1, i, z[(size_t) i] * 0.5f); }
        w->writeFromAudioSampleBuffer (st, 0, st.getNumSamples());
    }
    juce::String err;
    auto u = fresh();
    expect (u->loadSample (dir.getChildFile ("a cello.wav"), err) && std::abs (u->sample->rootMidi - 50.f) < 0.05f && u->sample->name == "a cello"
            && std::abs (u->value (P::SmpLoopA) - 10000.f / (float) z.size()) < 1e-3f && std::abs (u->value (P::SmpLoopB) - 30000.f / (float) z.size()) < 1e-3f && (int) u->value (P::SmpLoop) == 1,
            "a stereo file, with the loop it brings " + err);
    u->setValue (P::SmpLoop, 0.f);
    const auto w = run (*u, 1.2, { { 0.0, 57, 100 }, { 1.1, 57, 0 } });
    expect (std::abs (centsOff (w, 0.3, hzOf (57))) < 4.0, "... at 44.1 kHz it is in tune here (" + juce::String (centsOff (w, 0.3, hzOf (57)), 1) + " ct)");
    const bool turned = ! u->loadSample (dir.getChildFile ("nothing.wav"), err);
    expect (turned && err.isNotEmpty() && u->sample != nullptr, "a file that isn't there: said so, and the old one stays (" + err + ")");
    // another one under a held note
    run (*u, 0.4, { { 0.0, 57, 100 } });
    const bool swapped = u->loadSample (dir.getChildFile ("b flute.wav"), err);
    const auto v2 = run (*u, 0.6, {});
    u->freeRetired();
    expect (swapped && rmsOf (v2, 0.2, 0.5) > 0.01, "changed under a held note: the new one plays");
    dir.deleteRecursively();
}

// everything at once, at random, for a while: only numbers come out
void rough()
{
    auto p = fresh();
    p->setValue (P::Nodes, 16.f); p->setValue (P::Limiter, 1.f);
    juce::Random r (3);
    const std::vector<std::vector<float>> recs { tone (57.2, 1.0), noise (0.5, 0.1), marks(), bar (70.0, 0.8), std::vector<float> (tone (60.0, 0.01)) };
    int holes = 0; float top = 0.f;
    for (int k = 0; k < 60; ++k)
    {
        if (k % 4 == 0) put (*p, recs[(size_t) r.nextInt ((int) recs.size())]);
        for (int q = P::SmpMix; q <= P::SmpJitter; ++q) if (q != P::SmpRoot && r.nextInt (3) == 0) p->setValue (q, synthParam (q).fromNorm (r.nextFloat()));
        p->setValue (P::Trig, (float) r.nextInt (3)); p->setValue (P::Mode, (float) r.nextInt (4)); p->setValue (P::Fm, r.nextFloat()); p->setValue (P::Net, r.nextFloat()); p->setValue (P::NetMode, (float) r.nextInt (3));
        p->setValue (P::Nodes, (float) (1 + r.nextInt (20))); p->setValue (P::Anchor, r.nextBool() ? 0.5f : 0.f); p->setValue (P::FEnvAmt, r.nextFloat() * 2.f - 1.f);
        const int n = 30 + r.nextInt (70), m = 30 + r.nextInt (70);
        for (float v : run (*p, 0.25, { { 0.01, n, 100 }, { 0.05, m, 60 }, { 0.18, n, 0 }, { 0.2, m, 0 } })) { if (! std::isfinite (v)) ++holes; top = std::max (top, std::abs (v)); }
        p->freeRetired();
    }
    expect (holes == 0 && p->engine.nanCount.load() == 0 && top < 4.f, "at random, 60 settings and recordings: only numbers (peak " + juce::String (top, 2) + ")");
}
// the handles, by hand
void handles()
{
    auto p = fresh();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* e = dynamic_cast<MajonezEditor*> (ed.get());
    if (e == nullptr) return;
    put (*p, tone (57.0, 2.0));
    e->openSampleEditor();
    for (int k = 0; k < 5; ++k) e->tickForTests();
    auto& w = e->sampleEditorForTests()->waveForTests();
    const auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto ev = [&] (juce::Point<float> at, juce::Point<float> down, int mods = 0) {
        return juce::MouseEvent (src, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | mods), 1.f, 0.f, 0.f, 0.f, 0.f, &w, &w, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, true);
    };
    auto drag = [&] (juce::Point<float> a, juce::Point<float> b, int mods = 0) { w.mouseDown (ev (a, a, mods)); w.mouseDrag (ev ((a + b) * 0.5f, a, mods)); w.mouseDrag (ev (b, a, mods)); w.mouseUp (ev (b, a, mods)); };
    const float mid = w.waveArea().getCentreY(), low = w.waveArea().getBottom() - 12.f, high = w.waveArea().getY() + 12.f;
    const auto rec = p->sample;
    drag ({ w.xOf (0.0), high }, { w.xOf (0.1), high });
    const float s = p->value (P::SmpStart);
    expect (std::abs (s - 0.1f) < 0.005f && rec->at ((int) (s * (float) rec->length) - 1) < 0.02f && rec->at ((int) (s * (float) rec->length) + 2) > -0.02f, "drag the start: it goes there, on a crossing (" + juce::String (s, 4) + ")");
    drag ({ w.xOf (1.0), high }, { w.xOf (0.9), high });
    expect (std::abs (p->value (P::SmpEnd) - 0.9f) < 0.005f, "drag the end");
    drag ({ w.xOf (p->value (P::SmpLoopB)), low }, { w.xOf (0.7), low });
    const double a = p->value (P::SmpLoopA), b = p->value (P::SmpLoopB), per = kSr / hzOf (57.0), cycles = (b - a) * rec->length / per;
    expect (std::abs (b - 0.7) < 0.01 && std::abs (cycles - std::round (cycles)) < 0.02, "drag the loop end: it lands a whole number of cycles from its start (" + juce::String (cycles, 2) + ")");
    drag ({ w.xOf (p->value (P::SmpLoopB)), low }, { w.xOf (0.6033), low }, juce::ModifierKeys::altModifier);
    expect (std::abs (p->value (P::SmpLoopB) - (float) w.uAt (w.xOf (0.6033))) < 0.0005f, "... with alt, anywhere");
    drag ({ w.xOf (p->value (P::SmpLoopA)), low }, { w.xOf (0.4), low });
    const double c2 = (p->value (P::SmpLoopB) - p->value (P::SmpLoopA)) * rec->length / per;
    expect (std::abs (p->value (P::SmpLoopA) - 0.4f) < 0.01f && std::abs (c2 - std::round (c2)) < 0.02, "drag the loop start: its end follows to where it joins");
    const float len = p->value (P::SmpLoopB) - p->value (P::SmpLoopA);
    const float strip = (float) w.getHeight() - 9.f, xm = w.xOf ((p->value (P::SmpLoopA) + p->value (P::SmpLoopB)) * 0.5);
    drag ({ xm, strip }, { xm + w.xOf (0.1) - w.xOf (0.0), strip });
    expect (std::abs (p->value (P::SmpLoopA) - 0.5f) < 0.01f && std::abs (p->value (P::SmpLoopB) - p->value (P::SmpLoopA) - len) < 0.005f, "drag the loop: all of it moves");
    juce::MouseWheelDetails wheel; wheel.deltaX = 0.f; wheel.deltaY = 1.f; wheel.isReversed = wheel.isSmooth = wheel.isInertial = false;
    const double under = w.uAt (300.f);
    w.mouseWheelMove (ev ({ 300.f, mid }, { 300.f, mid }), wheel);
    expect (w.shownTo() - w.shownFrom() < 0.25 && std::abs (w.uAt (300.f) - under) < 1e-6, "the wheel zooms where you point");
    w.mouseDoubleClick (ev ({ 200.f, mid }, { 200.f, mid }));
    expect (w.shownTo() - w.shownFrom() > 0.999, "double-click: all of it again");
    e->closeSampleEditor();
}

// what it costs: making the longest one ready, saving it, and playing
void cost()
{
    juce::Random r (9);
    auto x = tone (50.0, 60.0, kSr, 16, 20.0);
    for (auto& v : x) v += (r.nextFloat() - 0.5f) * 0.05f;
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto s = made (x);
    const double ready = juce::Time::getMillisecondCounterHiRes() - t0;
    t0 = juce::Time::getMillisecondCounterHiRes();
    const auto back = Sample::fromPacked ("x", s->packed(), s->rate);
    const double again = juce::Time::getMillisecondCounterHiRes() - t0;
    expect (ready < 30000.0 && back != nullptr && back->hash == s->hash, "a whole minute: ready in " + juce::String (juce::roundToInt (ready)) + " ms, " + juce::String ((double) s->packed().getSize() / 1048576.0, 1) + " MB saved, back in " + juce::String (juce::roundToInt (again)) + " ms");
    auto p = fresh();
    p->setValue (P::Nodes, 32.f); p->setValue (P::Voices, 8.f);
    p->setCores (1);
    auto load = [&] {
        std::vector<Ev> on, off;
        for (int n : { 48, 52, 55, 59, 60, 64, 67, 71 }) { on.push_back ({ 0.0, n, 100 }); off.push_back ({ 0.0, n, 0 }); }
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        run (*p, 2.0, on);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t1;
        run (*p, 0.5, off);
        return ms / 20.0;
    };
    const double wave = load();
    put (*p, tone (57.0, 2.0));
    juce::String said = "8 notes of 32 nodes on one core: the wave " + juce::String (wave, 1) + "%";
    double worst = 0.0;
    for (int m = 0; m < 3; ++m) { p->setValue (P::SmpMode, (float) m); const double c = load(); worst = std::max (worst, c); said << ", " << synthParam (P::SmpMode).choices[m] << " " << juce::String (c, 1) << "%"; }
    p->setValue (P::SmpMix, 0.5f); p->setValue (P::SmpMode, 0.f);
    said << ", half and half " << juce::String (load(), 1) << "%";
    expect (worst < std::max (60.0, wave * 6.0), said);
}
} // namespace

// one of a few short recordings, made afresh (the stress tests swap them while the audio thread plays)
std::shared_ptr<const Sample> anySample (juce::Random& r)
{
    switch (r.nextInt (5))
    {
        case 0: return made (tone (40.0 + r.nextFloat() * 40.0, 0.3));
        case 1: return made (noise (0.2, 0.05));
        case 2: return made (bar (60.0 + r.nextFloat() * 20.0, 0.4));
        case 3: return made (tone (60.0, 0.004));
        default: return made (marks());
    }
}

bool sampleTests()
{
    bad = 0;
    std::printf ("\n-- recordings of your own\n");
    found(); keysTests(); grainTests(); partialTests(); together(); rough(); cost();
    if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_NO_SHOTS", {}).isEmpty()) handles();
    return bad == 0;
}

// ---------------------------------------------------------------- the filter's own envelope
bool filterEnvelopeTests()
{
    bad = 0;
    std::printf ("\n-- the filter's own envelope\n");
    auto bright = [] (const std::vector<float>& x, double t) {
        // the share of it above 1 kHz, dB
        const int order = 12, N = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> b ((size_t) (2 * N), 0.f);
        const int s0 = (int) (t * kSr);
        for (int i = 0; i < N; ++i) b[(size_t) i] = x[(size_t) (s0 + i)] * (float) (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / N));
        fft.performRealOnlyForwardTransform (b.data(), true);
        double hi = 0.0, all = 1e-20;
        for (int k = 2; k < N / 2; ++k) { const double m = (double) b[(size_t) (2 * k)] * b[(size_t) (2 * k)] + (double) b[(size_t) (2 * k + 1)] * b[(size_t) (2 * k + 1)]; all += m; if (k * kSr / N > 1000.0) hi += m; }
        return 10.0 * std::log10 (hi / all + 1e-12);
    };
    auto p = fresh();
    p->setValue (P::Table, 0.f); p->setValue (P::Position, 3.f); p->setValue (P::Cutoff, 0.35f); p->setValue (P::SeedLock, 1.f);
    auto note = [&] (int vel) { return run (*p, 1.5, { { 0.0, 45, vel }, { 1.2, 45, 0 } }); };
    {
        auto q = fresh(), r = fresh();
        for (auto* z : { q.get(), r.get() }) { z->setValue (P::SeedLock, 1.f); z->setValue (P::Cutoff, 0.4f); z->setValue (P::Res, 0.3f); }
        r->setValue (P::FEnvD, 0.45f); r->setValue (P::FEnvS, 0.f); r->setValue (P::FEnvR, 0.4f); r->setValue (P::FEnvVel, 1.f);
        expect (run (*q, 1.0, { { 0.0, 45, 80 }, { 0.8, 45, 0 } }) == run (*r, 1.0, { { 0.0, 45, 80 }, { 0.8, 45, 0 } }), "amount at 0: nothing changes, whatever its times");
    }
    const auto flat = note (100);
    p->setValue (P::FEnvD, 0.45f); p->setValue (P::FEnvS, 0.f); p->setValue (P::FEnvR, 0.4f); p->setValue (P::FEnvVel, 1.f);
    p->setValue (P::FEnvAmt, 0.5f);
    const auto x = note (127);
    expect (bright (x, 0.01) > bright (flat, 0.01) + 12.0 && std::abs (bright (x, 0.9) - bright (flat, 0.9)) < 1.5,
            "+5 oct: bright as it starts (" + juce::String (juce::roundToInt (bright (x, 0.01))) + " dB above 1 kHz, flat " + juce::String (juce::roundToInt (bright (flat, 0.01))) + "), then back to the cutoff");
    const auto soft = note (40);
    expect (bright (soft, 0.01) < bright (x, 0.01) - 5.0, "played softly it opens less (" + juce::String (juce::roundToInt (bright (soft, 0.01))) + " dB)");
    p->setValue (P::FEnvS, 0.6f);
    expect (bright (note (127), 0.9) > bright (flat, 0.9) + 8.0, "its sustain holds the filter open");
    p->setValue (P::FEnvS, 0.f); p->setValue (P::Cutoff, 0.7f); p->setValue (P::FEnvAmt, -0.6f);
    const auto shut = note (127);
    expect (bright (shut, 0.01) < bright (shut, 0.9) - 6.0, "below 0 it closes the filter instead (" + juce::String (bright (shut, 0.01), 1) + " dB, later " + juce::String (bright (shut, 0.9), 1) + ")");
    // the cutoff's lane: how much of it each node takes
    p->setValue (P::Cutoff, 0.35f); p->setValue (P::FEnvAmt, 0.5f); p->setValue (P::Nodes, 2.f);
    p->lanes[NT::Cut].depth[1] = 0.f; p->linksChanged();
    float a = 0.f, b = 0.f;
    run (*p, 0.1, { { 0.0, 45, 127 } }, [&] (double t) { SynthView v; p->engine.synth.view.read (v); if (v.newest >= 0 && t < 0.05) { a = std::max (a, v.voices[(size_t) v.newest].cut[0]); b = std::max (b, v.voices[(size_t) v.newest].cut[1]); } });
    expect (a > 0.75f && std::abs (b - 0.35f) < 0.01f, "the cutoff's lane says how much of it each node takes (" + juce::String (a, 2) + ", " + juce::String (b, 2) + ")");
    // hits: each opens its own node
    auto h = fresh();
    h->setValue (P::Position, 3.f); h->setValue (P::Cutoff, 0.3f); h->setValue (P::Nodes, 8.f); h->setValue (P::Trig, 2.f); h->setValue (P::Sus, 0.f); h->setValue (P::NodeRel, 0.7f);
    h->setValue (P::FEnvAmt, 0.5f); h->setValue (P::FEnvD, 0.35f); h->setValue (P::FEnvS, 0.f);
    RhythmLanes r;
    r.lane[0].on = true; r.lane[0].steps = 16; r.lane[0].rate = 4; r.lane[0].band = 1; r.lane[0].step.fill (2);
    h->engine.setRhythm (r);
    int mostAtOnce = 0, seen = 0;
    run (*h, 2.6, { { 0.0, 45, 127 } }, [&] (double) {
        SynthView v; h->engine.synth.view.read (v);
        if (v.newest < 0) return;
        int open = 0;
        for (int i = 0; i < 8; ++i) if (v.voices[(size_t) v.newest].cut[(size_t) i] > 0.55f) ++open;
        mostAtOnce = std::max (mostAtOnce, open); if (open > 0) ++seen;
    });
    expect (mostAtOnce == 2 && seen > 4, "hits: each opens the filter of the nodes it strikes, no others (" + juce::String (mostAtOnce) + " of 8)");
    // poly legato: the filter goes on as open as it was
    auto l = fresh();
    l->setValue (P::Position, 3.f); l->setValue (P::Cutoff, 0.3f); l->setValue (P::Mode, 3.f); l->setValue (P::FEnvAmt, 0.4f); l->setValue (P::FEnvA, 0.7f); l->setValue (P::FEnvS, 1.f); l->setValue (P::FEnvVel, 0.f);
    float dip = 1.f;
    run (*l, 1.6, { { 0.0, 50, 100 }, { 1.0, 55, 100 }, { 1.03, 50, 0 } }, [&] (double t) { SynthView v; l->engine.synth.view.read (v); if (v.newest >= 0 && t > 1.02) dip = std::min (dip, v.voices[(size_t) v.newest].cut[0]); });
    expect (dip > 0.65f, "poly legato: the new note's filter is as open as the last one's (" + juce::String (dip, 2) + ")");
    return bad == 0;
}

// the window with a recording in it: the section in each way of playing, the editor, the drop zones
void sampleShots (const juce::File& dir)
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (kSr, 256);
    p->prepareToPlay (kSr, 256);
    p->loadPreset (1);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* e = dynamic_cast<MajonezEditor*> (ed.get());
    if (e == nullptr) return;
    e->setScale (1.f);
    auto drive = [&] (double secs, std::vector<int> on = {}, std::vector<int> off = {}) {
        juce::AudioBuffer<float> buf (2, 400);
        for (int f = 0; f < (int) (secs * 60.0); ++f)
        {
            for (int k = 0; k < 2; ++k)
            {
                juce::MidiBuffer m;
                if (f == 0 && k == 0) { for (int n : off) m.addEvent (juce::MidiMessage::noteOff (1, n), 0); for (int n : on) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 105), 0); }
                buf.clear(); p->processBlock (buf, m);
            }
            e->tickForTests();
        }
    };
    auto shot = [&] (const char* name) {
        auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.f);
        const auto f = dir.getChildFile (name);
        dir.createDirectory(); f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
    };
    e->openSectionForTests (ui::SSample);
    drive (0.5);
    shot ("43 sample none.png");
    // a bowed note: vibrato that grows, a scratch as it starts, a swell
    std::vector<float> x = tone (57.23, 2.6, kSr, 24, 35.0);
    {
        juce::Random r (4);
        for (size_t i = 0; i < x.size(); ++i) { const double t = (double) i / kSr; x[i] = (float) (x[i] * (0.55 + 0.45 * std::sin (t * 1.6)) + (r.nextFloat() - 0.5f) * (0.5 * std::exp (-t * 14.0) + 0.02)); }
    }
    p->setSample (made (x, kSr, "erhu a3 slow bow"));
    p->fitSample();
    drive (0.4);
    drive (0.9, { 57, 64 });
    shot ("44 sample keys.png");
    p->setValue (P::SmpMode, 1.f);
    drive (0.6);
    shot ("45 sample grains.png");
    p->setValue (P::SmpMode, 2.f); p->setValue (P::SmpMix, 0.6f);
    drive (0.6);
    shot ("46 sample partials.png");
    e->openSampleEditor();
    drive (0.4);
    shot ("47 sample editor partials.png");
    p->setValue (P::SmpMode, 0.f);
    drive (0.3);
    shot ("48 sample editor.png");
    const double b = p->value (P::SmpLoopB);
    e->sampleEditorForTests()->waveForTests().show (b - 0.006, b + 0.006);
    drive (0.2);
    shot ("49 sample editor close.png");
    e->closeSampleEditor();
    e->showDropForTests (0); drive (0.05); shot ("50 sample drop.png"); e->showDropForTests (-1);
    e->openSectionForTests (ui::SFilter);
    p->setValue (P::Cutoff, 0.45f); p->setValue (P::FEnvAmt, 0.35f); p->setValue (P::FEnvD, 0.6f);
    drive (0.4, {}, { 57, 64 });
    drive (0.25, { 52, 59 });
    shot ("51 filter envelope.png");
}
