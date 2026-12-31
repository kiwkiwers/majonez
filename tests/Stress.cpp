// majonez: rough handling. The audio runs on its own thread while another thread does what you would do with the
// window open (presets, effects, links, undo, A / B, saving); and every setting is thrown about at random while it
// plays, at many sample rates and block sizes.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "fx/FXTypes.h"
#include "fx/Effects.h"
#include <thread>
#if defined (__linux__)
 #include <fenv.h>
#endif

using namespace mz;

namespace
{
void randomNotes (juce::Random& r, juce::MidiBuffer& m, int n, std::array<bool, 128>& on, bool mpe)
{
    const int events = r.nextInt (4);
    for (int e = 0; e < events; ++e)
    {
        const int t = r.nextInt (std::max (1, n));
        const int note = 30 + r.nextInt (70);
        const int ch = mpe ? 2 + r.nextInt (6) : 1;
        if (on[(size_t) note] && r.nextBool()) { m.addEvent (juce::MidiMessage::noteOff (ch, note, (juce::uint8) r.nextInt (128)), t); on[(size_t) note] = false; }
        else if (! on[(size_t) note]) { m.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) (1 + r.nextInt (127))), t); on[(size_t) note] = true; }
        switch (r.nextInt (8))
        {
            case 0: m.addEvent (juce::MidiMessage::controllerEvent (ch, 1, r.nextInt (128)), t); break;
            case 1: m.addEvent (juce::MidiMessage::pitchWheel (ch, r.nextInt (16384)), t); break;
            case 2: m.addEvent (juce::MidiMessage::channelPressureChange (ch, r.nextInt (128)), t); break;
            case 3: m.addEvent (juce::MidiMessage::controllerEvent (ch, 64, r.nextBool() ? 127 : 0), t); break;
            case 4: m.addEvent (juce::MidiMessage::controllerEvent (ch, 74, r.nextInt (128)), t); break;
            case 5: m.addEvent (juce::MidiMessage::aftertouchChange (ch, note, r.nextInt (128)), t); break;
            default: break;
        }
    }
    if (r.nextInt (400) == 0) { m.addEvent (juce::MidiMessage::allNotesOff (1), 0); on.fill (false); }
}

const int kOffered[] = { chimera::FXRain, chimera::FXAmbient, chimera::FXSpring, chimera::FXTape, chimera::FXChorus, chimera::FXStereo, chimera::FXIR,
                         chimera::FXComp, chimera::FXDrive, chimera::FXDelay, chimera::FXSwamp, chimera::FXOver, chimera::FXJurand, chimera::FXGon, chimera::FXKorale, chimera::FXEq, chimera::FXLoFi, chimera::FXRing, chimera::FXGlitch, chimera::FXWymiar };
}

// both threads at once; returns false if anything went wrong
std::shared_ptr<const Sample> anySample (juce::Random& r);      // (Samples.cpp)
bool stressThreads (double seconds, int cores)
{
    auto pOwner = std::make_unique<MajonezProcessor>();   // (on the heap: it is big, and a thread's stack is 1 MB on Windows)
    auto& p = *pOwner;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    p.setCores (cores);
    std::atomic<bool> stop { false };
    std::atomic<float> peak { 0.f };
    std::atomic<bool> finite { true };
    std::atomic<long long> blocks { 0 };
    std::thread audio ([&] {
        juce::Random r (7);
        juce::AudioBuffer<float> buf (2, 1024);
        std::array<bool, 128> on {};
        while (! stop.load())
        {
            const int n = 32 + r.nextInt (900);
            buf.setSize (2, n, false, false, true);
            juce::MidiBuffer m;
            randomNotes (r, m, n, on, false);
            p.processBlock (buf, m);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float x = buf.getSample (c, i);
                    if (! std::isfinite (x)) finite = false;
                    else if (std::abs (x) > peak.load()) peak = std::abs (x);
                }
            ++blocks;
        }
    });
    juce::Random r (11);
    const auto until = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    int ops = 0;
    while (juce::Time::getMillisecondCounterHiRes() < until)
    {
        switch (r.nextInt (13))
        {
            case 0: p.loadPreset (r.nextInt ((int) p.presets.size())); break;
            case 1: p.setSlotType (r.nextInt (kNumSlots), kOffered[r.nextInt ((int) std::size (kOffered))]); break;
            case 2: p.clearSlot (r.nextInt (kNumSlots)); break;
            case 3: p.moveSlot (r.nextInt (kNumSlots), r.nextInt (kNumSlots)); break;
            case 4:
            {
                const int src = r.nextInt (Src::Count), tgt = r.nextInt (kNumParams);
                const int i = p.addLink (src, tgt);
                if (i >= 0) { p.links[(size_t) i].lo = r.nextFloat() * 2.f - 1.f; p.links[(size_t) i].hi = r.nextFloat() * 2.f - 1.f; p.links[(size_t) i].quad = r.nextBool(); p.linksChanged(); }
                break;
            }
            case 5: if (! p.links.empty()) p.removeLink (r.nextInt ((int) p.links.size())); break;
            case 6: if (r.nextBool()) p.undo(); else p.redo(); break;
            case 7: p.selectAB (r.nextInt (2)); break;
            case 8:
            {
                juce::MemoryBlock mb;
                p.getStateInformation (mb);
                p.setStateInformation (mb.getData(), (int) mb.getSize());
                break;
            }
            case 9: p.setQuality (r.nextInt (3)); break;
            case 10: p.setCores (1 + r.nextInt (4)); break;
            case 11: p.setSample (r.nextInt (5) == 0 ? nullptr : anySample (r)); p.fitSample(); p.setValue (P::SmpMode, (float) r.nextInt (3)); p.freeRetired(); break;
            default:
            {
                const int prm = r.nextInt (kNumParams);
                if (! isSlotParam (prm) || fieldOfParam (prm) >= 1) p.setNorm (prm, r.nextFloat());
                break;
            }
        }
        ++ops;
        std::this_thread::sleep_for (std::chrono::milliseconds (r.nextInt (6)));
    }
    stop = true;
    audio.join();
    const bool ok = finite.load() && p.engine.nanCount.load() == 0;
    std::printf ("%s  threads (%d cores): %d edits while %lld blocks played, peak %.2f, silenced %d\n", ok ? "ok  " : "FAIL",
                 cores, ops, blocks.load(), peak.load(), p.engine.nanCount.load());
    if (! ok) std::printf ("      voices bad %d; last effect to break: %d\n", p.engine.synthBad.load(), p.engine.rack.badType.load());
    return ok;
}

// every setting at random while notes play, at several sample rates and block sizes, the limiter off
bool fuzzSettings (double secondsPerRate, int cores)
{
    bool allOk = true;
    const double rates[] = { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 };
    int seed = 1;
    // MAJONEZ_RATE=<rate>: only that one (each has its own settings, the same every time)
    const double only = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_RATE", "0").getDoubleValue();
    for (double sr : rates)
    {
        if (only > 0.0 && only != sr) { ++seed; continue; }
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        const int maxBlock = 2048;
        p.setRateAndBufferSizeDetails (sr, maxBlock);
        p.prepareToPlay (sr, maxBlock);
        p.setCores (cores);
        juce::Random r (seed++);
        juce::AudioBuffer<float> buf (2, 4096);
        std::array<bool, 128> on {};
        float peak = 0.f;
        bool finite = true;
        double played = 0.0, nextChange = 0.0, busy = 0.0;
        while (played < secondsPerRate)
        {
            if (played >= nextChange)
            {
                // a handful of random settings, sometimes everything at once
                const int count = r.nextInt (10) == 0 ? kNumParams : 1 + r.nextInt (12);
                for (int k = 0; k < count; ++k)
                {
                    const int prm = count == kNumParams ? k : r.nextInt (kNumParams);
                    if (prm == P::Limiter || prm == P::Master) continue;
                    if (isSlotParam (prm) && fieldOfParam (prm) == 0) { if (r.nextInt (6) == 0) p.setSlotType (slotOfParam (prm), r.nextInt (4) == 0 ? 0 : kOffered[r.nextInt ((int) std::size (kOffered))]); continue; }
                    const float v = r.nextInt (4) == 0 ? (r.nextBool() ? 0.f : 1.f) : r.nextFloat();   // the ends often
                    p.setNorm (prm, v);
                }
                p.setValue (P::Limiter, 0.f);
                p.setValue (P::Master, 0.f);
                if (r.nextInt (8) == 0) p.setSample (r.nextInt (6) == 0 ? nullptr : anySample (r));
                if (r.nextInt (5) == 0)
                {
                    const int i = p.addLink (r.nextInt (Src::Count), r.nextInt (kNumParams));
                    if (i >= 0) { p.links[(size_t) i].lo = r.nextBool() ? -1.f : 1.f; p.links[(size_t) i].hi = r.nextBool() ? -1.f : 1.f; p.linksChanged(); }
                }
                if (r.nextInt (4) == 0)
                {
                    // node lanes and the sequencer's steps, the ends often
                    auto& ln = p.lanes[(size_t) r.nextInt (kNodeTargets)];
                    for (int i = 0; i < kMaxNodes; ++i)
                    {
                        ln.offset[(size_t) i] = r.nextInt (3) == 0 ? (r.nextBool() ? -1.f : 1.f) : r.nextFloat() * 2.f - 1.f;
                        ln.depth[(size_t) i] = r.nextInt (3) == 0 ? (r.nextBool() ? 0.f : 1.f) : r.nextFloat();
                    }
                    for (auto& st : p.seqSteps) st = r.nextFloat() * 2.f - 1.f;
                    if (r.nextInt (4) == 0) for (auto& l2 : p.lanes) l2 = NodeLane();
                    p.linksChanged();
                }
                if (r.nextInt (8) == 0) p.setQuality (r.nextInt (3));
                p.engine.syncSlots();
                nextChange = played + 0.05 + r.nextDouble() * 0.3;
            }
            const int n = r.nextInt (5) == 0 ? 1 + r.nextInt (8) : 16 + r.nextInt (maxBlock);
            buf.setSize (2, n, false, false, true);
            juce::MidiBuffer m;
            randomNotes (r, m, n, on, p.value (P::Mpe) > 0.5f);
            const auto t0 = juce::Time::getHighResolutionTicks();
           #if defined (__linux__)
            // MAJONEZ_TRAP=<rate>: stop at the first not-a-number made at that rate (run it in a debugger)
            static const int trapAt = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_TRAP", "0").getIntValue();
            if (trapAt == (int) sr) feenableexcept (FE_INVALID | FE_OVERFLOW);
           #endif
            p.processBlock (buf, m);
            busy += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            {
                // MAJONEZ_SHOW: what was set when the voices first got loud
                static const bool show = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_SHOW", {}).isNotEmpty();
                static float shown = 6.f;
                if (show && p.engine.synthPeak.load() > shown)
                {
                    shown = p.engine.synthPeak.load() * 1.5f;
                    juce::String s;
                    for (int q : { (int) P::FMode, (int) P::FModel, (int) P::Cutoff, (int) P::Res, (int) P::KeyTrack, (int) P::FQuant, (int) P::Noise, (int) P::Trig, (int) P::Sus,
                                   (int) P::Nodes, (int) P::Level, (int) P::Fold, (int) P::Net, (int) P::NetMode, (int) P::Fm, (int) P::Anchor, (int) P::Tune, (int) P::Doppler, (int) P::Focus })
                        s << paramId (q) << "=" << juce::String (p.value (q), 2) << " ";
                    std::printf ("      voices reached %.2f at %.0f Hz, quality %d: %s\n", p.engine.synthPeak.load(), sr, p.quality, s.toRawUTF8());
                    for (const auto& l : p.links) std::printf ("        link %s -> %s (%.2f..%.2f)\n", srcLabel (l.src), paramId (l.target).toRawUTF8(), l.lo, l.hi);
                    juce::String all;
                    for (int q = 0; q < P::NumSynth; ++q) all << paramId (q) << "=" << juce::String (p.value (q), 3) << " ";
                    std::printf ("        all: %s\n", all.toRawUTF8());
                    for (int t = 0; t < kNodeTargets; ++t)
                        if (! p.lanes[(size_t) t].isFlat()) std::printf ("        lane %s: offset[0] %.2f depth[0] %.2f\n", paramId (kNodeTarget[t]).toRawUTF8(), p.lanes[(size_t) t].offset[0], p.lanes[(size_t) t].depth[0]);
                    SynthView v; p.engine.synth.view.read (v);
                    for (const auto& vv : v.voices) if (vv.note >= 0) std::printf ("        voice note %d amp %.2f nodes %d pitch0 %.1f cut0 %.2f level0 %.2f\n", vv.note, vv.amp, vv.nodes, vv.pitch[0], vv.cut[0], vv.level[0]);
                }
            }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const float x = buf.getSample (c, i);
                    if (! std::isfinite (x)) finite = false;
                    else peak = std::max (peak, std::abs (x));
                }
            played += (double) n / sr;
        }
        // effects may add gain on purpose (+12 dB here and there, and they stack), so "too loud" means running away
        const bool ok = finite && p.engine.nanCount.load() == 0 && peak < 1.0e4f;
        allOk = allOk && ok;
        std::printf ("%s  fuzz at %6.0f Hz (%d cores): peak %.2f (voices %.2f) without the limiter, silenced %d, cpu %.0f%%\n", ok ? "ok  " : "FAIL", sr, cores, peak,
                     p.engine.synthPeak.load(), p.engine.nanCount.load(), busy / played * 100.0);
        if (! ok) std::printf ("      voices: peak %.2f, bad %d; last effect to break: %d\n", p.engine.synthPeak.load(), p.engine.synthBad.load(),
                               p.engine.rack.badType.load());
    }
    return allOk;
}

// the same notes, one core and several: the same sound
bool sameOnAllCores()
{
    auto render = [] (int cores) {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        p.loadPreset (0);
        p.setValue (P::SeedLock, 1.f);
        p.setValue (P::Fold, 0.4f); p.setValue (P::Net, 0.5f); p.setValue (P::Anchor, 0.3f); p.setValue (P::Trig, 0.f);
        p.addLink (Src::Lfo1, P::Cutoff); p.addLink (Src::Field, P::Position); p.addLink (Src::Press, P::Fm);
        p.setCores (cores);
        p.engine.syncSlots();
        std::vector<float> out;
        juce::AudioBuffer<float> buf (2, 512);
        juce::Random r (3);
        for (int b = 0; b < 300; ++b)
        {
            juce::MidiBuffer m;
            if (b % 20 == 0) for (int k = 0; k < 3; ++k) m.addEvent (juce::MidiMessage::noteOn (1, 48 + (b / 20) % 12 + k * 7, (juce::uint8) 100), 17 * k);
            if (b % 20 == 12) for (int k = 0; k < 3; ++k) m.addEvent (juce::MidiMessage::noteOff (1, 48 + (b / 20) % 12 + k * 7), 5);
            m.addEvent (juce::MidiMessage::pitchWheel (1, 8192 + (int) (3000.0 * std::sin (b * 0.1))), 100);
            p.processBlock (buf, m);
            for (int i = 0; i < 512; ++i) out.push_back (buf.getSample (0, i));
        }
        return out;
    };
    const auto a = render (1), b = render (4);
    double diff = 0.0, ref = 0.0;
    for (size_t i = 0; i < a.size(); ++i) { diff += std::abs ((double) a[i] - b[i]); ref += std::abs ((double) a[i]); }
    const bool ok = ref > 1.0 && diff / ref < 1e-6;
    std::printf ("%s  one core and four sound the same (difference %.2e of the signal)\n", ok ? "ok  " : "FAIL", ref > 0 ? diff / ref : 1.0);
    return ok;
}

// each effect on its own: a steady tone in, random settings (the ends often): it may get louder, it may not run away
bool effectsHold (int trials)
{
    bool allOk = true;
    for (int type : kOffered)
    {
        if (type == chimera::FXRain) continue;        // needs notes; the fuzz plays it
        float worst = 0.f; bool finite = true; int grew = 0;
        juce::Random r (type * 31 + 5);
        for (int t = 0; t < trials; ++t)
        {
            const double sr = t % 3 == 0 ? 44100.0 : (t % 3 == 1 ? 48000.0 : 96000.0);
            auto u = chimera::makeFX (type);
            if (u == nullptr) continue;
            u->type = type;
            u->prepareFor (sr, 512);
            std::array<float, kSlotParams> norm {};
            const auto& defs = chimera::fxTypeParams (type);
            for (int k = 0; k < kSlotParams; ++k)
                norm[(size_t) k] = k < (int) defs.size() ? (r.nextInt (3) == 0 ? (r.nextBool() ? 0.f : 1.f) : r.nextFloat()) : 0.f;
            // the IN and OUT trims (24 dB each way) are left at 0 dB: they turn up whatever comes through on purpose
            const int ti = chimera::gearTrimIndex (type);
            if (ti >= 0 && ti + 2 < kSlotParams) { norm[(size_t) ti] = 0.5f; norm[(size_t) ti + 1] = 0.5f; norm[(size_t) ti + 2] = 0.f; }
            chimera::ParamView view { norm.data() };
            const chimera::FXParams fp { &view, 0, type, true };
            std::vector<float> L (512), R (512), dL (512), dR (512);
            std::vector<uint8_t> gate (512, 1);
            float w = 1.f; bool tr = false;
            double ph = 0.0;
            float pk[3] = { 0, 0, 0 };
            const int blocks = (int) (3.0 * sr / 512.0);
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 512; ++i)
                {
                    ph += 220.0 / sr;
                    L[(size_t) i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * ph);
                    R[(size_t) i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * ph * 1.01);
                }
                chimera::FXInfo info; info.sr = sr; info.gate = gate.data(); info.noteHz = 220.f;
                chimera::runSlot (u.get(), w, tr, L.data(), R.data(), 512, fp, info, true, dL.data(), dR.data());
                const int third = std::min (2, b * 3 / blocks);
                for (int i = 0; i < 512; ++i)
                {
                    if (! std::isfinite (L[(size_t) i]) || ! std::isfinite (R[(size_t) i])) finite = false;
                    else pk[third] = std::max (pk[third], std::max (std::abs (L[(size_t) i]), std::abs (R[(size_t) i])));
                }
            }
            worst = std::max (worst, pk[2]);
            if (pk[2] > 4.f * std::max (pk[0], pk[1]) && pk[2] > 4.f)   // (a slow flanger sweep rises and falls: that is not growing)
            {
                ++grew;
                std::printf ("      grew: %s %.1f -> %.1f -> %.1f with", chimera::fxShortName (type).toRawUTF8(), pk[0], pk[1], pk[2]);
                for (int k = 0; k < (int) defs.size() && k < 10; ++k) std::printf (" %s=%.2f", defs[(size_t) k].def.id.toRawUTF8(), fp.get (k));
                std::printf ("\n");
            }
        }
        const bool ok = finite && worst < 64.f && grew == 0;
        allOk = allOk && ok;
        std::printf ("%s  effect %-10s alone, %d settings: loudest %.1f from 0.5 in%s%s\n", ok ? "ok  " : "FAIL",
                     chimera::fxShortName (type).toRawUTF8(), trials, worst, finite ? "" : ", NOT FINITE", grew > 0 ? ", KEEPS GROWING" : "");
    }
    return allOk;
}

// how much the cores help: a heavy sound (eight notes, every node, high quality), played on 1, 2, 4 cores
void coreSpeed()
{
    for (int cores : { 1, 2, 4 })
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        p.loadPreset (0);
        p.setValue (P::Nodes, 48.f); p.setValue (P::Voices, 8.f); p.setValue (P::Fold, 0.3f); p.setValue (P::Rel, 1.f);
        p.addLink (Src::Lfo1, P::Cutoff); p.addLink (Src::Field, P::Position);
        p.setQuality (2);
        p.setCores (cores);
        p.engine.syncSlots();
        juce::AudioBuffer<float> buf (2, 256);
        double busy = 0.0, played = 0.0;
        for (int b = 0; b < 1500; ++b)
        {
            juce::MidiBuffer m;
            if (b == 0) for (int k = 0; k < 8; ++k) m.addEvent (juce::MidiMessage::noteOn (1, 40 + k * 5, (juce::uint8) 100), k);
            const auto t0 = juce::Time::getHighResolutionTicks();
            p.processBlock (buf, m);
            if (b >= 100) { busy += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0); played += 256.0 / 48000.0; }
        }
        std::printf ("info  %d core%s: eight notes of 48 nodes at high quality take %.0f%% of the time they last\n", cores, cores == 1 ? " " : "s", busy / played * 100.0);
    }
}

// one voice, notes overlapping: each new note takes the voice from the last. It must carry on, not jump to silence
// and start over (a click): the biggest step between samples at the steal against the biggest in the moments before
bool stealingIsSmooth()
{
    auto pOwner = std::make_unique<MajonezProcessor>();
    auto& p = *pOwner;
    p.setRateAndBufferSizeDetails (48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    p.loadPreset (0);
    p.setValue (P::Voices, 1.f);
    p.setValue (P::Att, 0.f); p.setValue (P::Sus, 1.f);
    p.setValue (P::Limiter, 0.f);
    p.setCores (1);
    p.engine.syncSlots();
    juce::AudioBuffer<float> buf (2, 512);
    float worst = 0.f;
    for (int b = 0; b < 60; ++b)
    {
        juce::MidiBuffer m;
        const int at = 300;
        if (b % 10 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48 + (b / 10) * 3, (juce::uint8) 100), at);
        p.processBlock (buf, m);
        if (b % 10 == 0 && b > 0)
        {
            auto step = [&] (int from, int to) { float s = 0.f; for (int c = 0; c < 2; ++c) for (int i = from; i < to; ++i) s = std::max (s, std::abs (buf.getSample (c, i) - buf.getSample (c, i - 1))); return s; };
            const float before = step (20, at - 4), there = step (at - 2, at + 6);
            if (before > 1e-4f) worst = std::max (worst, there / before);
        }
    }
    const bool ok = worst < 1.5f;
    std::printf ("%s  a stolen voice carries on (the biggest step at a steal: %.2f of the biggest before)\n", ok ? "ok  " : "FAIL", worst);
    return ok;
}

// the window open and drawing while notes play on other threads: what it reads of the sound must be safe to read
bool editorWhilePlaying (double seconds)
{
    auto pOwner = std::make_unique<MajonezProcessor>();
    auto& p = *pOwner;
    p.setRateAndBufferSizeDetails (48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    p.loadPreset (1);
    p.setCores (4);
    p.engine.syncSlots();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* e = dynamic_cast<MajonezEditor*> (ed.get());
    if (e == nullptr) return false;
    std::atomic<bool> stop { false }, finite { true };
    std::thread audio ([&] {
        juce::Random r (11);
        juce::AudioBuffer<float> buf (2, 256);
        std::array<bool, 128> on {};
        while (! stop.load())
        {
            juce::MidiBuffer m;
            randomNotes (r, m, 256, on, false);
            p.processBlock (buf, m);
            for (int i = 0; i < 256; ++i) if (! std::isfinite (buf.getSample (0, i))) finite = false;
        }
    });
    juce::Random r (12);
    int frames = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    while (juce::Time::getMillisecondCounterHiRes() - t0 < seconds * 1000.0)
    {
        e->tickForTests();
        if (frames % 3 == 0) (void) e->createComponentSnapshot (e->getLocalBounds(), true, 1.f);
        if (frames % 40 == 0)
        {
            switch (r.nextInt (9))
            {
                case 0: e->showPageForTests (r.nextBool(), r.nextInt (kNumSlots)); break;
                case 1: e->selectSource (r.nextInt (6) == 0 ? -1 : r.nextInt (Src::Count)); break;
                case 2: e->openPopoverForTests (r.nextInt (3) - 1); break;
                case 3: p.loadPreset (r.nextInt ((int) p.presets.size())); break;
                case 4: e->setLaneForTests (r.nextInt (kNodeTargets)); break;
                case 5: e->openSectionForTests (r.nextInt (ui::Sections::kNum)); break;
                case 6: e->setColourModeForTests (r.nextInt (3)); e->hoverSourceForTests (r.nextInt (Src::Count + 1) - 1); break;
                case 7:
                {
                    // draw on a lane and the sequencer while it plays
                    auto& ln = p.lanes[(size_t) r.nextInt (kNodeTargets)];
                    for (int i = 0; i < kMaxNodes; ++i) { ln.offset[(size_t) i] = r.nextFloat() - 0.5f; ln.depth[(size_t) i] = r.nextFloat(); }
                    for (auto& st : p.seqSteps) st = r.nextFloat() * 2.f - 1.f;
                    p.linksChanged();
                    break;
                }
                default: e->setScale (r.nextBool() ? 1.f : 1.25f); break;
            }
        }
        ++frames;
    }
    stop = true;
    audio.join();
    const bool ok = finite.load() && p.engine.nanCount.load() == 0;
    std::printf ("%s  the window drew %d frames while notes played\n", ok ? "ok  " : "FAIL", frames);
    return ok;
}

// play, let go of every key (and the pedal): no voice may still be held. Every preset, voice count, mode, MPE,
// pedal, block size and core count, with chords, repeated notes and notes ending where others start
bool notesEnd (int rounds)
{
    int stuck = 0, runs = 0;
    juce::String first;
    juce::Random r (99);
    for (int round = 0; round < rounds; ++round)
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        const int blocks[] = { 32, 64, 128, 256, 441, 480, 512, 1024, 2048 };
        const int bs = blocks[r.nextInt (9)];
        p.setRateAndBufferSizeDetails (48000.0, bs);
        p.prepareToPlay (48000.0, bs);
        p.loadPreset (r.nextInt ((int) p.presets.size()));
        const int voiceCounts[] = { 1, 2, 4, 6, 8, 12, 16 };
        p.setValue (P::Voices, (float) voiceCounts[r.nextInt (7)]);
        if (r.nextInt (4) == 0) p.setValue (P::Mode, (float) r.nextInt (3));
        const bool mpe = r.nextInt (4) == 0;
        p.setValue (P::Mpe, mpe ? 1.f : 0.f);
        if (r.nextInt (3) == 0) p.setValue (P::Trig, 1.f);
        if (r.nextInt (3) == 0) p.setValue (P::Glide, r.nextFloat());
        p.setQuality (r.nextInt (3));
        p.setCores (r.nextBool() ? 1 : 4);
        p.engine.syncSlots();
        const bool pedal = r.nextBool();
        juce::AudioBuffer<float> buf (2, bs);
        std::array<int, 128> chOf {};     // the channel a key went down on, 0 = up
        int t = 0;
        std::vector<std::pair<int, juce::MidiMessage>> log;
        const int total = 48000 * 3;
        while (t < total)
        {
            juce::MidiBuffer m;
            const int events = r.nextInt (6);
            std::array<int, 6> ats {};
            for (int e = 0; e < events; ++e) ats[(size_t) e] = r.nextInt (bs);
            std::sort (ats.begin(), ats.begin() + events);         // in time order, or the keys held would not be the keys we think
            for (int e = 0; e < events; ++e)
            {
                const int at = ats[(size_t) e];
                const int kind = r.nextInt (10);
                if (kind < 2)       // a chord, all at once
                {
                    const int root = 36 + r.nextInt (48);
                    for (int k : { 0, 4, 7, 11 })
                        if (chOf[(size_t) (root + k)] == 0) { const int ch = mpe ? 2 + r.nextInt (14) : 1; m.addEvent (juce::MidiMessage::noteOn (ch, root + k, (juce::uint8) (1 + r.nextInt (127))), at); chOf[(size_t) (root + k)] = ch; }
                }
                else if (kind < 5)  // one key down, or (repeated) up then down again at the same moment
                {
                    const int note = 36 + r.nextInt (60);
                    if (chOf[(size_t) note] != 0) m.addEvent (juce::MidiMessage::noteOff (chOf[(size_t) note], note, (juce::uint8) 64), at);
                    const int ch = mpe ? 2 + r.nextInt (14) : 1;
                    m.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) (1 + r.nextInt (127))), at);
                    chOf[(size_t) note] = ch;
                }
                else if (kind < 9)  // keys up
                {
                    for (int k = 0; k < 4; ++k)
                    {
                        const int note = 36 + r.nextInt (60);
                        if (chOf[(size_t) note] != 0)
                        {
                            const bool asZeroVel = r.nextInt (3) == 0;
                            m.addEvent (asZeroVel ? juce::MidiMessage::noteOn (chOf[(size_t) note], note, (juce::uint8) 0)
                                                  : juce::MidiMessage::noteOff (chOf[(size_t) note], note, (juce::uint8) r.nextInt (128)), at);
                            chOf[(size_t) note] = 0;
                        }
                    }
                }
                else if (pedal) m.addEvent (juce::MidiMessage::controllerEvent (1, 64, r.nextBool() ? 127 : 0), at);
            }
            if (r.nextInt (5) == 0) m.addEvent (juce::MidiMessage::pitchWheel (1, r.nextInt (16384)), r.nextInt (bs));
            for (const auto ev : m) log.push_back ({ t + ev.samplePosition, ev.getMessage() });
            p.processBlock (buf, m);
            t += bs;
        }
        // everything up, somewhere in a block, then a moment more
        juce::MidiBuffer m;
        const int at = r.nextInt (bs);
        for (int note = 0; note < 128; ++note) if (chOf[(size_t) note] != 0) m.addEvent (juce::MidiMessage::noteOff (chOf[(size_t) note], note, (juce::uint8) 64), at);
        if (pedal) for (int ch = 1; ch <= 16; ++ch) m.addEvent (juce::MidiMessage::controllerEvent (ch, 64, 0), at);
        p.processBlock (buf, m);
        juce::MidiBuffer none;
        p.processBlock (buf, none);
        ++runs;
        const int held = p.engine.synth.heldVoices();
        if (held > 0)
        {
            ++stuck;
            if (first.isEmpty())
                first << "preset " << p.presetName << ", voices " << (int) p.value (P::Voices) << ", mode " << (int) p.value (P::Mode) << ", mpe " << (int) mpe
                      << ", trig " << (int) p.value (P::Trig) << ", pedal " << (int) pedal << ", block " << bs << ", quality " << p.quality << ", cores " << p.cores
                      << ": " << held << " held";
            if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_SHOW", {}).isNotEmpty())
            {
                SynthView sv;
                p.engine.synth.view.read (sv);
                for (const auto& vv : sv.voices)
                    if (vv.note >= 0 && ! vv.released)
                    {
                        std::printf ("  held: note %d (block %d)\n", vv.note, bs);
                        for (auto& [when, msg] : log)
                            if (msg.isNoteOnOrOff() && msg.getNoteNumber() == vv.note)
                                std::printf ("    %8d (block %d +%d): %s\n", when, when / bs, when % bs, msg.getDescription().toRawUTF8());
                    }
            }
        }
    }
    const bool ok = stuck == 0;
    std::printf ("%s  every key let go: no note left held (%d of %d runs had some)%s%s\n", ok ? "ok  " : "FAIL", stuck, runs, ok ? "" : "\n      first: ", first.toRawUTF8());
    return ok;
}

// MAJONEZ_ONLY=render:<first preset>: each factory preset from there played a short phrase (a chord with the mod wheel
// rising, single notes, a low held note), written as WAV files for listening and measuring
void renderPresets (int first, const juce::File& dir)
{
    dir.createDirectory();
    auto pOwner = std::make_unique<MajonezProcessor>();
    auto& p = *pOwner;
    const double sr = 48000.0; const int bs = 512;
    p.setRateAndBufferSizeDetails (sr, bs);
    p.prepareToPlay (sr, bs);
    for (int idx = first; idx < (int) p.presets.size() && p.presets[(size_t) idx].factoryIndex >= 0; ++idx)
    {
        p.loadPreset (idx);
        if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_NOFX", {}).isNotEmpty())
            for (int s = 0; s < kNumSlots; ++s) if (s != 5) p.clearSlot (s);   // (slot 5 holds the level)
        p.engine.syncSlots();
        p.prepareToPlay (sr, bs);       // fresh tails between presets
        const int total = (int) (sr * 16.0);
        juce::AudioBuffer<float> out (2, total);
        juce::AudioBuffer<float> buf (2, bs);
        struct Ev { double t; juce::MidiMessage m; };
        std::vector<Ev> evs;
        for (int k : { 48, 55, 63 }) evs.push_back ({ 0.0, juce::MidiMessage::noteOn (1, k, (juce::uint8) 90) });
        for (int i = 0; i <= 40; ++i) evs.push_back ({ 1.0 + i * 0.1, juce::MidiMessage::controllerEvent (1, 1, i * 127 / 40) });
        for (int k : { 48, 55, 63 }) evs.push_back ({ 6.0, juce::MidiMessage::noteOff (1, k) });
        evs.push_back ({ 6.0, juce::MidiMessage::controllerEvent (1, 1, 0) });
        const int line[] = { 60, 67, 70, 72 };
        for (int i = 0; i < 4; ++i)
        {
            evs.push_back ({ 8.0 + i * 0.8, juce::MidiMessage::noteOn (1, line[i], (juce::uint8) (70 + i * 15)) });
            evs.push_back ({ 8.0 + i * 0.8 + 0.6, juce::MidiMessage::noteOff (1, line[i]) });
        }
        evs.push_back ({ 11.6, juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100) });
        evs.push_back ({ 14.6, juce::MidiMessage::noteOff (1, 36) });
        for (int pos = 0; pos < total; pos += bs)
        {
            const int n = std::min (bs, total - pos);
            juce::MidiBuffer m;
            for (auto& e : evs) { const int at = (int) (e.t * sr) - pos; if (at >= 0 && at < n) m.addEvent (e.m, at); }
            buf.setSize (2, n, false, false, true);
            p.processBlock (buf, m);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, buf, c, 0, n);
        }
        auto f = dir.getChildFile (juce::String (idx).paddedLeft ('0', 2) + " " + p.presetName + ".wav");
        f.deleteFile();
        {
            // 32-bit float WAV, written by hand (the tests don't carry JUCE's audio formats)
            juce::MemoryOutputStream w;
            const uint32_t dataBytes = (uint32_t) total * 2u * 4u;
            w.write ("RIFF", 4); w.writeInt ((int) (36 + dataBytes)); w.write ("WAVE", 4);
            w.write ("fmt ", 4); w.writeInt (16); w.writeShort (3); w.writeShort (2); w.writeInt ((int) sr); w.writeInt ((int) sr * 8); w.writeShort (8); w.writeShort (32);
            w.write ("data", 4); w.writeInt ((int) dataBytes);
            for (int i = 0; i < total; ++i) { w.writeFloat (out.getSample (0, i)); w.writeFloat (out.getSample (1, i)); }
            f.replaceWithData (w.getData(), w.getDataSize());
        }
        std::printf ("rendered %s (peak %.2f)\n", p.presetName.toRawUTF8(), out.getMagnitude (0, total));
    }
}

// MAJONEZ_ONLY=tone: one held note of the init sound and a few variations, to measure how clean the oscillators are
void renderTones (const juce::File& dir)
{
    dir.createDirectory();
    struct V { const char* name; std::function<void (MajonezProcessor&)> set; };
    const V vs[] = {
        { "plain", [] (MajonezProcessor&) {} },
        { "still", [] (MajonezProcessor& p) { p.setValue (P::Speed, 0.f); p.setValue (P::Chaos, 0.f); p.setValue (P::Spread, 0.f); p.setValue (P::SpreadDn, 0.f); } },
        { "still-nofx", [] (MajonezProcessor& p) { p.setValue (P::Speed, 0.f); p.setValue (P::Chaos, 0.f); p.setValue (P::Spread, 0.f); p.setValue (P::SpreadDn, 0.f); p.setValue (P::Fm, 0.f); p.setValue (P::Net, 0.f); p.setValue (P::Fold, 0.f); } },
        { "fm", [] (MajonezProcessor& p) { p.setValue (P::Speed, 0.f); p.setValue (P::Chaos, 0.f); p.setValue (P::Spread, 0.f); p.setValue (P::SpreadDn, 0.f); p.setValue (P::Net, 0.f); p.setValue (P::Fold, 0.f); p.setValue (P::Fm, 0.3f); p.setValue (P::Ratio, 2.f); } },
        { "fold", [] (MajonezProcessor& p) { p.setValue (P::Speed, 0.f); p.setValue (P::Chaos, 0.f); p.setValue (P::Spread, 0.f); p.setValue (P::SpreadDn, 0.f); p.setValue (P::Net, 0.f); p.setValue (P::Fm, 0.f); p.setValue (P::Fold, 0.3f); } },
        { "net", [] (MajonezProcessor& p) { p.setValue (P::Speed, 0.f); p.setValue (P::Chaos, 0.f); p.setValue (P::Spread, 0.f); p.setValue (P::SpreadDn, 0.f); p.setValue (P::Fm, 0.f); p.setValue (P::Fold, 0.f); p.setValue (P::Net, 0.3f); } },
    };
    for (int q = 1; q <= 2; ++q)
        for (const auto& v : vs)
        {
            auto pOwner = std::make_unique<MajonezProcessor>();
            auto& p = *pOwner;
            const double sr = 48000.0; const int bs = 512;
            p.setRateAndBufferSizeDetails (sr, bs); p.prepareToPlay (sr, bs);
            p.loadPreset (0);
            for (int s = 0; s < kNumSlots; ++s) p.clearSlot (s);
            p.setValue (P::Limiter, 0.f); p.setValue (P::Position, 2.f); p.setValue (P::Cutoff, 1.f); p.setValue (P::Res, 0.f);
            v.set (p);
            p.setQuality (q);
            p.engine.syncSlots();
            const int total = (int) (sr * 3.0);
            juce::AudioBuffer<float> out (2, total), buf (2, bs);
            for (int pos = 0; pos < total; pos += bs)
            {
                juce::MidiBuffer m;
                if (pos == 0) m.addEvent (juce::MidiMessage::noteOn (1, 76, (juce::uint8) 100), 0);
                p.processBlock (buf, m);
                for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, buf, c, 0, std::min (bs, total - pos));
            }
            juce::MemoryOutputStream w;
            const uint32_t dataBytes = (uint32_t) total * 2u * 4u;
            w.write ("RIFF", 4); w.writeInt ((int) (36 + dataBytes)); w.write ("WAVE", 4);
            w.write ("fmt ", 4); w.writeInt (16); w.writeShort (3); w.writeShort (2); w.writeInt ((int) sr); w.writeInt ((int) sr * 8); w.writeShort (8); w.writeShort (32);
            w.write ("data", 4); w.writeInt ((int) dataBytes);
            for (int i = 0; i < total; ++i) { w.writeFloat (out.getSample (0, i)); w.writeFloat (out.getSample (1, i)); }
            dir.getChildFile (juce::String ("q") + juce::String (q) + " " + v.name + ".wav").replaceWithData (w.getData(), w.getDataSize());
        }
}
