// majonez tests: the wavetables. The factory tables, the classic 18 kept as they were, tables made from files
// (Serum frames, one cycle, cycles cut from a sound), and a table of your own kept with the sound.
#include "../src/PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>
#include <thread>

using namespace mz;

namespace
{
int bad = 0;
void expect (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++bad;
}

// how strong harmonic h is in one cycle
double harm (const float* c, int len, int h)
{
    double re = 0.0, im = 0.0;
    for (int i = 0; i < len; ++i) { const double a = 2.0 * juce::MathConstants<double>::pi * h * i / len; re += c[i] * std::cos (a); im -= c[i] * std::sin (a); }
    return 2.0 * std::sqrt (re * re + im * im) / len;
}
double corr (const float* a, const float* b, int n)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (int i = 0; i < n; ++i) { ab += (double) a[i] * b[i]; aa += (double) a[i] * a[i]; bb += (double) b[i] * b[i]; }
    return ab / std::sqrt (std::max (1e-18, aa * bb));
}
// a band-limited saw at hz, decaying
std::vector<float> sawSound (double hz, double secs, double decay)
{
    std::vector<float> x ((size_t) (secs * 48000.0));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / 48000.0;
        double v = 0.0;
        for (int h = 1; h <= 20; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * hz * h * t) / h;
        x[i] = (float) (0.5 * v * std::exp (-t * decay));
    }
    return x;
}
juce::File writeWav (const juce::String& name, const std::vector<float>& x, int clmFrame = 0)
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    f.deleteFile();
    if (clmFrame == 0)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os = f.createOutputStream();
        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
        const float* ch[1] = { x.data() };
        w->writeFromFloatArrays (ch, 1, (int) x.size());
        w.reset();
        return f;
    }
    // by hand: a 32-bit float WAV with Serum's "clm " chunk before the samples
    juce::MemoryOutputStream m;
    const juce::String clm = "<!>" + juce::String (clmFrame) + " 10000000 wavetable (www.xferrecords.com)";
    const int clmLen = clm.length() + (clm.length() & 1);
    const int dataLen = (int) x.size() * 4;
    m.write ("RIFF", 4); m.writeInt (4 + 8 + 16 + 8 + clmLen + 8 + dataLen); m.write ("WAVE", 4);
    m.write ("fmt ", 4); m.writeInt (16); m.writeShort (3); m.writeShort (1); m.writeInt (48000); m.writeInt (48000 * 4); m.writeShort (4); m.writeShort (32);
    m.write ("clm ", 4); m.writeInt (clmLen); m.write (clm.toRawUTF8(), (size_t) clm.length()); if (clm.length() & 1) m.writeByte (0);
    m.write ("data", 4); m.writeInt (dataLen); m.write (x.data(), (size_t) dataLen);
    f.replaceWithData (m.getData(), m.getDataSize());
    return f;
}
std::unique_ptr<MajonezProcessor> fresh()
{
    auto p = std::make_unique<MajonezProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 256);
    p->prepareToPlay (48000.0, 256);
    p->initSound();
    for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
    p->engine.syncSlots();
    return p;
}
// plays a note for secs; peak and whether it stayed finite
std::pair<float, bool> play (MajonezProcessor& p, double secs, int note = 48)
{
    juce::AudioBuffer<float> buf (2, 256);
    float peak = 0.f; bool finite = true;
    for (int pos = 0; pos < (int) (secs * 48000.0); pos += 256)
    {
        juce::MidiBuffer m;
        if (pos == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        p.processBlock (buf, m);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const float v = buf.getSample (c, i); finite = finite && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
    }
    juce::MidiBuffer off; off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    p.processBlock (buf, off);
    return { peak, finite };
}
}

bool wavetableTests()
{
    bad = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto& tables = Wavetables::get();
    std::printf ("info  the factory tables take %.0f ms to build (the first time)\n", juce::Time::getMillisecondCounterHiRes() - t0);
    // ---- the factory tables
    {
        expect (tables.count() == 14 && Wavetables::names().size() == 15 && Wavetables::names()[Wavetables::userIndex()] == "your own",
                juce::String (tables.count()) + " factory tables, then your own");
        bool finite = true, levels = true, banded = true;
        juce::String smooth;
        for (int t = 0; t < tables.count(); ++t)
        {
            const auto& tb = tables[t];
            double adj = 0.0;
            for (int f = 0; f < tb.frames(); ++f)
            {
                float pk = 0.f;
                for (int m = 0; m < WaveTable::kMips; ++m)
                    for (int i = 0; i <= WaveTable::sizeOf (m); ++i) { const float v = tb.frame (f, m)[i]; finite = finite && std::isfinite (v); if (m == 0) pk = std::max (pk, std::abs (v)); }
                levels = levels && pk > 0.99f && pk < 1.001f;
                // level 6 keeps harmonics up to 16 and no more
                double above = 0.0;
                for (int h = 17; h < 60; ++h) above += harm (tb.frame (f, 6), WaveTable::sizeOf (6), h);
                banded = banded && above < 1e-4;
                if (f > 0) adj += corr (tb.frame (f - 1, 0), tb.frame (f, 0), WaveTable::kSize);
            }
            smooth << tb.name << " " << juce::String (adj / std::max (1, tb.frames() - 1), 2) << (t + 1 < tables.count() ? ", " : "");
            if (t > 0 && tb.name != "harmonics") expect (tb.frames() >= 32 && adj / (tb.frames() - 1) > 0.75, tb.name + ": " + juce::String (tb.frames()) + " frames, each close to the next");
        }
        expect (finite && levels && banded, "every frame finite, at full level, nothing above its level's harmonics");
        std::printf ("      frame to frame: %s\n", smooth.toRawUTF8());
    }
    // ---- the classic 18: what the first majonez had
    {
        const double was[18][2] = { { 0.012269, 0.024547 }, { -0.003325, 0.014989 }, { 0.067091, 0.125555 }, { 0.417415, 0.215149 }, { -1.982187, 0.214696 },
                                    { -10.429625, -1.668565 }, { -10.798142, -1.844537 }, { 0.965558, 0.420324 }, { 5.597772, 0.876434 }, { 0.128667, 0.165948 },
                                    { 0.136128, 0.135405 }, { 0.060935, 0.122315 }, { -2.533627, 0.171303 }, { 2.820999, 0.215602 }, { 0.081669, 0.164424 },
                                    { 0.079805, 0.135042 }, { 2.495858, -0.220770 }, { 2.581458, 0.746798 } };
        const auto& c = tables[0];
        double worst = 0.0;
        for (int w = 0; w < 18 && c.frames() == 18; ++w)
        {
            double s0 = 0, s6 = 0;
            for (int i = 0; i < 2048; ++i) s0 += (double) c.frame (w, 0)[i] * (double) ((i % 7) - 3);
            for (int i = 0; i < 256; ++i) s6 += (double) c.frame (w, 6)[i] * (double) (((i * 8) % 5) - 2);
            worst = std::max ({ worst, std::abs (s0 - was[w][0]), std::abs (s6 - was[w][1]) });
        }
        expect (c.frames() == 18 && c.frameNames.size() == 18 && worst < 2e-3, juce::String::formatted ("classic: the 18 shapes as they were (off by %.2g)", worst));
        const double h1 = harm (c.frame (3, 0), 2048, 1), h2 = harm (c.frame (3, 0), 2048, 2), h5 = harm (c.frame (3, 0), 2048, 5);
        expect (std::abs (h2 / h1 - 0.5) < 0.01 && std::abs (h5 / h1 - 0.2) < 0.01, "classic saw: harmonics fall as 1 / h");
    }
    // ---- tables from sounds
    {
        // frames of 2048 (as many wavetable files are)
        std::vector<float> x (8 * 2048);
        for (int f = 0; f < 8; ++f) for (int i = 0; i < 2048; ++i) x[(size_t) (f * 2048 + i)] = (float) std::sin (2.0 * juce::MathConstants<double>::pi * (f + 1) * i / 2048.0);
        auto t = WaveTable::fromAudio ("eight", x.data(), (int) x.size());
        // (a few key frames get the frames in between morphed: 64, each key frame where it was, 9 apart)
        expect (t != nullptr && t->frames() == 64 && harm (t->frame (36, 0), 2048, 5) > 0.95, "2048-sample frames: 8 key frames morphed into 64, the fifth still harmonic 5");
        // Serum frames of another length
        auto s = WaveTable::fromAudio ("serum", x.data(), (int) x.size(), 1024);
        expect (s != nullptr && s->frames() == 64, "frames of 1024 (a Serum table says so): 16 key frames, morphed into 64");
        // one cycle
        std::vector<float> one (600);
        for (int i = 0; i < 600; ++i) one[(size_t) i] = (float) (i / 300.0 - 1.0);
        auto o = WaveTable::fromAudio ("one", one.data(), 600);
        expect (o != nullptr && o->frames() == 1 && std::abs (harm (o->frame (0, 0), 2048, 2) / harm (o->frame (0, 0), 2048, 1) - 0.5) < 0.02, "one cycle of a saw (600 samples): one frame, still a saw");
        // a played note: cycles found in it
        auto snd = sawSound (220.0, 1.0, 2.0);
        auto p = WaveTable::fromAudio ("saw 220", snd.data(), (int) snd.size());
        bool sawLike = p != nullptr, aligned = p != nullptr;
        for (int f = 0; p != nullptr && f < p->frames(); ++f)
        {
            const float* c = p->frame (f, 0);
            sawLike = sawLike && std::abs (harm (c, 2048, 2) / harm (c, 2048, 1) - 0.5) < 0.03 && harm (c, 2048, 30) < 0.01;
            aligned = aligned && corr (c, p->frame (0, 0), 2048) > 0.98;
        }
        expect (p != nullptr && p->frames() == 32 && sawLike && aligned,
                juce::String ("a note of 220 Hz: ") + juce::String (p != nullptr ? p->frames() : 0) + " cycles, each a saw, lined up");
        // noise: windows of it
        juce::Random r (7);
        std::vector<float> nz (48000);
        for (auto& v : nz) v = r.nextFloat() * 2.f - 1.f;
        auto q = WaveTable::fromAudio ("noise", nz.data(), (int) nz.size());
        bool fin = q != nullptr;
        for (int f = 0; q != nullptr && f < q->frames(); ++f) for (int i = 0; i < 2048; ++i) fin = fin && std::isfinite (q->frame (f, 0)[i]);
        expect (q != nullptr && q->frames() >= 2 && q->frames() <= 32 && fin, "noise: cut into looped windows");
        // nothing there
        std::vector<float> quiet (20000, 0.f);
        std::vector<float> broken (5000, 0.1f); broken[100] = std::numeric_limits<float>::quiet_NaN();
        expect (WaveTable::fromAudio ("silence", quiet.data(), (int) quiet.size()) == nullptr
                && WaveTable::fromAudio ("nan", broken.data(), (int) broken.size()) == nullptr
                && WaveTable::fromAudio ("short", quiet.data(), 5) == nullptr, "silence, a broken file and almost nothing make no table");
        // a sound that fades out: the silent end is left out
        auto fade = sawSound (110.0, 2.0, 6.0);
        auto fd = WaveTable::fromAudio ("fade", fade.data(), (int) fade.size());
        float lowest = 1.f;
        for (int f = 0; fd != nullptr && f < fd->frames(); ++f) { float pk = 0.f; for (int i = 0; i < 2048; ++i) pk = std::max (pk, std::abs (fd->frame (f, 0)[i])); lowest = std::min (lowest, pk); }
        expect (fd != nullptr && lowest > 0.98f, "a fading note: every frame at full level");
    }
    // ---- a table of your own, kept with the sound
    {
        auto p = fresh();
        const auto snd = sawSound (220.0, 1.0, 1.0);
        auto file = writeWav ("majonez-test-saw.wav", snd);
        juce::String err;
        const bool loaded = p->loadTable (file, err);
        expect (loaded && (int) p->value (P::Table) == Wavetables::userIndex() && p->tableNow().name == "majonez-test-saw" && p->tableNow().frames() == 32,
                "a file becomes your table, and the table is chosen" + (err.isEmpty() ? juce::String() : " (" + err + ")"));
        const auto hash = p->tableNow().hash;
        expect (! p->captureSound().getChildWithName ("wavetable").hasProperty ("data") && p->captureSound (true).getChildWithName ("wavetable").hasProperty ("data"),
                "undo keeps its fingerprint; the saved state keeps the frames");
        const auto pk = play (*p, 0.5);
        expect (pk.second && pk.first > 0.01f && pk.first < 1.5f, juce::String::formatted ("it plays (peak %.2f)", pk.first));
        juce::MemoryBlock mb;
        p->getStateInformation (mb);
        file.deleteFile();
        auto q = fresh();
        q->setStateInformation (mb.getData(), (int) mb.getSize());
        bool same = q->userTables[0] != nullptr && q->tableNow().frames() == 32;
        double worst = 0.0;
        for (int f = 0; same && f < 32; ++f) for (int i = 0; i < 2048; ++i) worst = std::max (worst, (double) std::abs (q->tableNow().frame (f, 0)[i] - p->tableNow().frame (f, 0)[i]));
        expect (same && worst < 2e-3 && q->tableNow().hash == hash && (int) q->value (P::Table) == Wavetables::userIndex(),
                juce::String::formatted ("it comes back with the session, the file gone (off by %.1g)", worst));
        // undo and A / B by fingerprint: another table, then back
        const auto before = p->captureSound();
        const auto* ptr = p->userTables[0].get();
        p->setUserTable (std::shared_ptr<const WaveTable> (WaveTable::fromAudio ("other", snd.data(), 4000)));
        p->applySound (before);
        expect (p->userTables[0].get() == ptr, "undo brings the same table back (no file, no copy)");
        p->initSound();
        expect (p->userTables[0] == nullptr && (int) p->value (P::Table) == 0, "a new sound has no table of its own");
        // your own, with none: the classic table plays
        p->setValue (P::Table, (float) Wavetables::userIndex());
        const auto none = play (*p, 0.3);
        expect (none.second && none.first > 0.01f, "your own with none loaded plays the classic table");
        // a Serum file
        std::vector<float> frames (8 * 256);
        for (int f = 0; f < 8; ++f) for (int i = 0; i < 256; ++i) frames[(size_t) (f * 256 + i)] = (float) std::sin (2.0 * juce::MathConstants<double>::pi * i / 256.0) * (i < 128 ? 1.f : 0.2f + 0.1f * (float) f);
        auto sf = writeWav ("majonez-test-serum.wav", frames, 256);
        const bool sl = p->loadTable (sf, err);
        expect (sl && p->tableNow().frames() == 64, "a Serum table (frames of 256): 8 key frames, morphed into 64" + (sl ? juce::String() : " (" + err + ")"));
        sf.deleteFile();
        auto bad = writeWav ("majonez-test-bad.wav", {});
        bad.replaceWithText ("not a sound");
        const bool badLoaded = p->loadTable (bad, err);
        expect (! badLoaded && err.isNotEmpty() && p->tableNow().frames() == 64, "a file that is no sound changes nothing (\"" + err + "\")");
        bad.deleteFile();
    }
    // ---- every table plays, at both ends and the middle
    {
        auto p = fresh();
        juce::String worst;
        bool ok = true;
        for (int t = 0; t < tables.count(); ++t)
            for (float pos : { 0.f, 0.5f, 1.f })
            {
                p->setValue (P::Table, (float) t);
                p->setValue (P::Position, pos * 17.f);
                const auto r = play (*p, 0.25, 36 + t * 3);
                if (! r.second || r.first < 0.005f || r.first > 1.5f) { ok = false; worst << tables[t].name << " at " << pos << " (" << r.first << ") "; }
            }
        expect (ok, "every table plays at every position " + worst);
    }
    // ---- tables swapped while it plays (the old ones let go only when the audio thread is done with them)
    {
        auto p = fresh();
        p->setValue (P::Table, (float) Wavetables::userIndex());
        p->setValue (P::Nodes, 24.f);
        p->setValue (P::Table2, (float) Wavetables::userIndex()); p->setValue (P::Lean, 0.5f);
        std::atomic<bool> stop { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&] {
            juce::AudioBuffer<float> buf (2, 128);
            int k = 0;
            while (! stop.load())
            {
                juce::MidiBuffer m;
                if (k % 40 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 40 + (k / 40) % 30, (juce::uint8) 100), 0);
                if (k % 40 == 30) m.addEvent (juce::MidiMessage::allNotesOff (1), 0);
                p->processBlock (buf, m);
                ++k; blocks.store (k);
            }
        });
        const auto snd = sawSound (180.0, 0.5, 0.5);
        int swaps = 0;
        const auto until = juce::Time::getMillisecondCounter() + 1500;
        while (juce::Time::getMillisecondCounter() < until)
        {
            const int len = 3000 + (swaps * 977) % 20000;
            p->setUserTable (std::shared_ptr<const WaveTable> (WaveTable::fromAudio ("t" + juce::String (swaps), snd.data(), len)), {}, swaps % 3 == 0 ? 1 : 0);      // (the second table too)
            if (swaps % 5 == 0) p->applySound (p->captureSound());
            if (swaps % 7 == 0) p->setValue (P::Table, (float) (swaps % (Wavetables::userIndex() + 1)));
            p->freeRetired();
            ++swaps;
        }
        stop.store (true);
        audio.join();
        p->freeRetired (true);
        expect (swaps > 3 && blocks.load() > 50, juce::String (swaps) + " tables swapped in while " + juce::String (blocks.load()) + " blocks played");
    }
    return bad == 0;
}
