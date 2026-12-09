// majonez: the engine on its own, offline. Plays a few notes through a few settings and effect chains, checks that
// nothing but numbers comes out, measures how long it takes, and writes WAV files to look at.
#include "engine/Engine.h"
#include "engine/Params.h"
#include "fx/FXTypes.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace mz;

struct Rig
{
    std::array<std::atomic<float>, kNumParams> store;
    std::array<std::atomic<float>*, kNumParams> ptrs {};
    Engine eng;
    Rig()
    {
        for (int p = 0; p < kNumParams; ++p)
        {
            float d = 0.f;
            if (p < P::NumSynth) d = synthParam (p).def;
            else
            {
                const int s = slotOfParam (p), f = fieldOfParam (p);
                if (f == 1) d = 1.f;
                juce::ignoreUnused (s);
            }
            store[(size_t) p].store (d);
            ptrs[(size_t) p] = &store[(size_t) p];
        }
        eng.attach (ptrs);
    }
    void set (int p, float v) { store[(size_t) p].store (v); }
    void slot (int s, int type)
    {
        set (pSlot (s, 0), (float) type);
        set (pSlot (s, 1), 1.f);
        const auto& d = chimera::fxTypeParams (type);
        for (int k = 0; k < (int) d.size(); ++k) set (pSlotP (s, k), d[(size_t) k].toNorm (d[(size_t) k].def.def));
    }
};

static void writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto os = f.createOutputStream();
    if (os == nullptr) return;
    std::unique_ptr<juce::OutputStream> stream (os.release());
    auto opts = juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24);
    if (auto w = wav.createWriterFor (stream, opts)) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static bool run (const juce::String& name, Rig& rig, double seconds, int quality, const juce::File& outDir,
                 std::function<void (juce::MidiBuffer&, long long, int)> notes)
{
    const double sr = 48000.0;
    const int block = 256;
    rig.eng.setQuality (quality);
    rig.eng.prepare (sr, block);
    rig.eng.syncSlots();
    const int total = (int) (seconds * sr);
    juce::AudioBuffer<float> out (2, total);
    out.clear();
    double busy = 0.0;
    float peak = 0.f;
    bool bad = false;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        juce::MidiBuffer midi;
        notes (midi, pos, n);
        HostInfo h; h.bpm = 120.0; h.ppq = (double) pos / sr * 2.0; h.playing = true;
        rig.eng.syncSlots();
        const auto t0 = juce::Time::getHighResolutionTicks();
        rig.eng.process (out.getWritePointer (0, pos), out.getWritePointer (1, pos), n, midi, h);
        busy += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = out.getSample (c, pos + i);
                if (! std::isfinite (x)) bad = true;
                peak = std::max (peak, std::abs (x));
            }
    }
    writeWav (outDir.getChildFile (name + ".wav"), out, sr);
    std::printf ("%-28s cpu %5.1f%% of real time, peak %.3f%s\n", name.toRawUTF8(), busy / seconds * 100.0, peak, bad ? "  NaN/INF!" : "");
    return ! bad && peak > 1e-4f;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File outDir = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("test-out");
    outDir.createDirectory();
    int fails = 0;
    if (juce::SystemStats::getEnvironmentVariable ("MZ_PROFILE", {}).isNotEmpty())
    {
        Rig r;
        r.set (P::Voices, 8.f); r.set (P::Nodes, 32.f);
        auto notes = [] (juce::MidiBuffer& m, long long pos, int) { if (pos == 0) for (int x : { 48, 55, 60, 64, 67, 71, 72, 76 }) m.addEvent (juce::MidiMessage::noteOn (1, x, (juce::uint8) 100), 0); };
        run ("profile", r, 1.0, 1, outDir, notes);
        return 0;
    }
    auto chord = [] (std::initializer_list<int> ns, double onAt, double offAt)
    {
        std::vector<int> v (ns);
        return [v, onAt, offAt] (juce::MidiBuffer& m, long long pos, int n) {
            const long long on = (long long) (onAt * 48000.0), off = (long long) (offAt * 48000.0);
            for (int x : v)
            {
                if (on >= pos && on < pos + n) m.addEvent (juce::MidiMessage::noteOn (1, x, (juce::uint8) 100), (int) (on - pos));
                if (off >= pos && off < pos + n) m.addEvent (juce::MidiMessage::noteOff (1, x), (int) (off - pos));
            }
        };
    };
    {
        Rig r;
        if (! run ("01 default chord", r, 4.0, 1, outDir, chord ({ 48, 55, 60, 64 }, 0.05, 2.5))) ++fails;
    }
    {
        Rig r;
        r.set (P::Voices, 16.f); r.set (P::Nodes, 48.f); r.set (P::Anchor, 0.5f); r.set (P::Fold, 0.6f); r.set (P::Net, 0.7f);
        if (! run ("02 sixteen voices x48 nodes", r, 3.0, 1, outDir, chord ({ 36, 43, 48, 52, 55, 59, 60, 62, 64, 67, 71, 72, 74, 76, 79, 84 }, 0.02, 2.0))) ++fails;
    }
    {
        Rig r;
        r.set (P::Voices, 16.f); r.set (P::Nodes, 48.f);
        if (! run ("03 high quality x16", r, 2.0, 2, outDir, chord ({ 36, 43, 48, 52, 55, 59, 60, 62, 64, 67, 71, 72, 74, 76, 79, 84 }, 0.02, 1.5))) ++fails;
    }
    {
        Rig r;
        r.set (P::Trig, 1.f); r.set (P::Speed, 0.7f); r.set (P::NetMode, 1.f); r.set (P::FModel, 1.f);
        if (! run ("04 trigger ladder", r, 3.0, 1, outDir, chord ({ 57, 64 }, 0.0, 2.0))) ++fails;
    }
    for (int model = 0; model < 4; ++model)
        for (int mode = 0; mode < 4; ++mode)
        {
            Rig r;
            r.set (P::FModel, (float) model); r.set (P::FMode, (float) mode); r.set (P::Res, 0.9f);
            if (! run ("05 filter " + juce::String (model) + "-" + juce::String (mode), r, 1.0, 1, outDir, chord ({ 60 }, 0.0, 0.8))) ++fails;
        }
    {
        Rig r;
        r.slot (0, chimera::FXRain); r.slot (1, chimera::FXTape); r.slot (2, chimera::FXAmbient);
        r.slot (kMainSlots, chimera::FXDelay); r.slot (kMainSlots + kSendSlots, chimera::FXJurand);
        if (! run ("06 rain tape ambient sends", r, 6.0, 1, outDir, [] (juce::MidiBuffer& m, long long pos, int n) {
                const int notes[] = { 60, 64, 67, 72, 67, 64 };
                for (int i = 0; i < 6; ++i)
                {
                    const long long on = (long long) ((0.1 + i * 0.5) * 48000.0), off = on + 18000;
                    if (on >= pos && on < pos + n) m.addEvent (juce::MidiMessage::noteOn (1, notes[i], (juce::uint8) 90), (int) (on - pos));
                    if (off >= pos && off < pos + n) m.addEvent (juce::MidiMessage::noteOff (1, notes[i]), (int) (off - pos));
                }
            })) ++fails;
    }
    {
        Rig r;
        const int types[] = { chimera::FXDrive, chimera::FXChorus, chimera::FXComp, chimera::FXSpring, chimera::FXStereo, chimera::FXIR,
                              chimera::FXSwamp, chimera::FXOver, chimera::FXGon, chimera::FXKorale };
        for (int i = 0; i < 6; ++i) r.slot (i, types[i]);
        for (int i = 0; i < 3; ++i) r.slot (kMainSlots + i, types[6 + i]);
        r.slot (kMainSlots + kSendSlots, types[9]);
        if (! run ("07 every other effect", r, 4.0, 1, outDir, chord ({ 48, 60, 63, 67 }, 0.05, 3.0))) ++fails;
    }
    {
        Rig r;
        // links: the field on cutoff and position, an lfo on the observer, velocity on fold, macro on a send effect
        auto& ls = r.eng.links.back();
        ls.count = 0;
        auto add = [&ls] (int src, int target, float lo, float hi, CurveKind k)
        {
            auto& l = ls.links[(size_t) ls.count++];
            l.src = src; l.target = target; l.lo = lo; l.hi = hi; l.setCurve (k);
        };
        add (Src::Field, P::Cutoff, 0.f, 0.3f, CurveKind::Exp);
        add (Src::Field, P::Position, 0.f, 0.4f, CurveKind::Linear);
        add (Src::Lfo1, P::ObsX, -0.3f, 0.3f, CurveKind::S);
        add (Src::Vel, P::Fold, 0.f, 0.5f, CurveKind::Steps);
        add (Src::Hit, P::Fine, -0.2f, 0.2f, CurveKind::Linear);
        add (Src::Lfo2, pSlotP (0, chimera::DlyP::Fb), 0.f, 0.3f, CurveKind::Log);
        ls.prepare();
        r.eng.links.publish();
        r.slot (0, chimera::FXDelay);
        if (! run ("08 modulation", r, 4.0, 1, outDir, chord ({ 50, 57, 62 }, 0.05, 3.0))) ++fails;
    }
    std::printf (fails == 0 ? "all passed\n" : "%d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
