// majonez: the plugin as a host would use it, offline. Every preset plays; the state survives a save and a load;
// undo undoes; and the window is drawn to PNG files to look at.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UserSettings.h"
#include "fx/FXTypes.h"

using namespace mz;

bool stressThreads (double seconds, int cores);
bool fuzzSettings (double secondsPerRate, int cores);
bool sameOnAllCores();
bool effectsHold (int trials);
void coreSpeed();
bool stealingIsSmooth();
bool editorWhilePlaying (double seconds);
bool notesEnd (int rounds);
void renderPresets (int first, const juce::File& dir);
void renderTones (const juce::File& dir);
bool newFeatures();
bool wavetableTests();
bool envelopeTests();
bool fixTests();
bool batch3Tests();
bool batch4Tests();
bool sampleTests();
bool filterEnvelopeTests();
bool qualityTests();
bool fmTests();
void fmShots (const juce::File& dir);
bool nodeTests();
void nodeShots (const juce::File& dir);
bool refractTests();                                              // Refract.cpp: rush, flight, spring, refract
void refractShots (const juce::File& dir);
void sampleShots (const juce::File& dir);

namespace
{
int fails = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++fails;
}

struct Play
{
    MajonezProcessor& p;
    double sr = 48000.0;
    int block = 256;
    float peak = 0.f;
    bool finite = true;
    double busy = 0.0, seconds = 0.0;
    void run (double secs, std::function<void (juce::MidiBuffer&, int pos)> notes)
    {
        juce::AudioBuffer<float> buf (2, block);
        const int total = (int) (secs * sr);
        for (int pos = 0; pos < total; pos += block)
        {
            juce::MidiBuffer m;
            if (notes) notes (m, pos);
            const auto t0 = juce::Time::getHighResolutionTicks();
            p.processBlock (buf, m);
            busy += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < block; ++i)
                {
                    const float x = buf.getSample (c, i);
                    if (! std::isfinite (x)) finite = false;
                    peak = std::max (peak, std::abs (x));
                }
        }
        seconds += secs;
    }
};

std::function<void (juce::MidiBuffer&, int)> chord (std::initializer_list<int> ns, double on, double off)
{
    std::vector<int> v (ns);
    return [v, on, off] (juce::MidiBuffer& m, int pos) {
        const int a = (int) (on * 48000.0), b = (int) (off * 48000.0);
        for (int n : v)
        {
            if (a >= pos && a < pos + 256) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), a - pos);
            if (b >= pos && b < pos + 256) m.addEvent (juce::MidiMessage::noteOff (1, n), b - pos);
        }
    };
}

void shot (juce::Component& c, const juce::File& f)
{
    auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.f);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    std::setvbuf (stdout, nullptr, _IONBF, 0);              // every line as it comes (a crash would lose a buffer)
    juce::SystemStats::setApplicationCrashHandler ([] (void*) {
        std::fprintf (stdout, "\nCRASHED\n%s\n", juce::SystemStats::getStackBacktrace().toRawUTF8());
        std::fflush (stdout);
    });
    const juce::File out = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory().getChildFile ("test-out");
    out.createDirectory();
    // the tests' own user settings, fresh each run (never the real ones)
    mz::UserSettings::fileForTests() = out.getChildFile ("test.settings");
    mz::UserSettings::fileForTests().deleteFile();

    // MAJONEZ_ONLY=fuzz:<cores> or threads:<cores>: just that, for chasing a bug
    const auto only = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_ONLY", {});
    if (only.isNotEmpty())
    {
        const int c = only.fromFirstOccurrenceOf (":", false, false).getIntValue();
        const double secs = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_SECS", "4").getDoubleValue();
        if (only.startsWith ("fuzz")) return fuzzSettings (secs, juce::jmax (1, c)) ? 0 : 1;
        if (only.startsWith ("threads")) return stressThreads (secs, juce::jmax (1, c)) ? 0 : 1;
        if (only.startsWith ("same")) return sameOnAllCores() ? 0 : 1;
        if (only.startsWith ("effects")) return effectsHold (juce::jmax (3, c)) ? 0 : 1;
        if (only.startsWith ("speed")) { coreSpeed(); return 0; }
        if (only.startsWith ("steal")) return stealingIsSmooth() ? 0 : 1;
        if (only.startsWith ("window")) return editorWhilePlaying (secs) ? 0 : 1;
        if (only.startsWith ("notes")) return notesEnd (juce::jmax (1, c)) ? 0 : 1;
        if (only.startsWith ("render")) { renderPresets (c, out); return 0; }
        if (only.startsWith ("tone")) { renderTones (out); return 0; }
        if (only.startsWith ("features")) return newFeatures() ? 0 : 1;
        if (only == "tables") return wavetableTests() ? 0 : 1;
        if (only == "envelope") return envelopeTests() ? 0 : 1;
        if (only == "fixes") return fixTests() ? 0 : 1;
        if (only == "batch3") return batch3Tests() ? 0 : 1;
        if (only == "batch4") return batch4Tests() ? 0 : 1;
        if (only == "samples") return sampleTests() ? 0 : 1;
        if (only == "fenv") return filterEnvelopeTests() ? 0 : 1;
        if (only == "fm") return fmTests() ? 0 : 1;
        if (only == "fmshots") { fmShots (out); return 0; }
        if (only == "nodes") return nodeTests() ? 0 : 1;
        if (only == "nodeshots") { nodeShots (out); return 0; }
        if (only == "refract") return refractTests() ? 0 : 1;
        if (only == "refractshots") { refractShots (out); return 0; }
        if (only == "quality") return qualityTests() ? 0 : 1;
        if (only == "sampleshots") { sampleShots (out); return 0; }
        if (only.startsWith ("shots")) goto window;
        if (only.startsWith ("swarm"))
        {
            // how a preset's swarm moves: radius of the nodes against the ring, and hits, every quarter second
            auto pOwner = std::make_unique<MajonezProcessor>();
            auto& p = *pOwner;
            p.setRateAndBufferSizeDetails (48000.0, 256);
            p.prepareToPlay (48000.0, 256);
            p.loadPreset (c);
            std::printf ("%s: size %.2f\n", p.presetName.toRawUTF8(), p.value (P::Scale));
            juce::AudioBuffer<float> buf (2, 256);
            std::array<float, kMaxNodes> lastH {};
            int rises = 0;
            for (int k = 0; k < 48000 * 6 / 256; ++k)
            {
                juce::MidiBuffer m;
                if (k == 0) for (int n : { 48, 55, 63 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 90), 0);
                p.processBlock (buf, m);
                SynthView v; p.engine.synth.view.read (v);
                if (v.newest < 0) continue;
                for (int i = 0; i < v.voices[(size_t) v.newest].nodes; ++i)
                {
                    const float h = v.voices[(size_t) v.newest].hit[(size_t) i];
                    if (h > 0.5f && lastH[(size_t) i] <= 0.5f) ++rises;
                    lastH[(size_t) i] = h;
                }
                if (k % 47 != 0) continue;
                const auto& vv = v.voices[(size_t) v.newest];
                float lo = 9.f, hi = 0.f, mean = 0.f; int hits = 0;
                for (int i = 0; i < vv.nodes; ++i) { const float r = std::hypot (vv.x[(size_t) i], vv.y[(size_t) i]); lo = std::min (lo, r); hi = std::max (hi, r); mean += r / vv.nodes; hits += vv.hit[(size_t) i] > 0.3f; }
                std::printf ("t %.2f  r %.2f..%.2f (mean %.2f)  hits %d  amp %.2f\n", k * 256 / 48000.0, lo, hi, mean, hits, vv.amp);
            }
            std::printf ("hits of the newest note in 6 s: %d\n", rises);
            return 0;
        }
    }

    // ---- every preset plays
    {
        auto pOwner = std::make_unique<MajonezProcessor>();   // (on the heap: it is big, and a thread's stack is 1 MB on Windows)
        auto& p = *pOwner;
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        for (int i = 0; i < (int) p.presets.size(); ++i)
        {
            p.loadPreset (i);
            p.engine.syncSlots();
            Play pl { p };
            pl.run (3.0, chord ({ 48, 55, 60, 64 }, 0.05, 2.0));
            check (pl.finite && pl.peak > 1e-3f && pl.peak < 4.f,
                   "preset " + p.presets[(size_t) i].name + juce::String::formatted (": peak %.3f, cpu %.1f%%", pl.peak, pl.busy / pl.seconds * 100.0));
        }
    }
    // ---- the state comes back as it was
    {
        auto aOwner = std::make_unique<MajonezProcessor>();
        auto& a = *aOwner;
        a.loadPreset (1);
        a.setValue (P::Cutoff, 0.31f);
        a.setValue (P::Nodes, 17.f);
        a.setSlotType (kMainSlots + 1, chimera::FXKorale);
        const int li = a.addLink (Src::Mac2, P::Fold);
        a.links[(size_t) li].lo = -0.15f; a.links[(size_t) li].hi = 0.4f; a.links[(size_t) li].setCurve (CurveKind::S);
        a.links[(size_t) li].curve[10] = 0.77f; a.links[(size_t) li].kind = CurveKind::Custom;
        a.linksChanged();
        a.ccMap[74].store (P::Res);
        juce::MemoryBlock mb;
        a.getStateInformation (mb);
        auto bOwner = std::make_unique<MajonezProcessor>();
        auto& b = *bOwner;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        check (a.captureSound().isEquivalentTo (b.captureSound()), "state: the sound comes back the same");
        check (b.ccMap[74].load() == P::Res, "state: MIDI learn comes back");
        const int bi = b.findLink (Src::Mac2, P::Fold);
        check (bi >= 0 && std::abs (b.links[(size_t) bi].curve[10] - 0.77f) < 1e-3f && b.links[(size_t) bi].kind == CurveKind::Custom, "state: a drawn curve comes back");
    }
    // ---- undo, redo, A / B
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        const float before = p.value (P::Chaos);
        p.setValue (P::Chaos, 0.9f);
        p.undo();
        check (std::abs (p.value (P::Chaos) - before) < 1e-4f, "undo puts chaos back");
        p.redo();
        check (std::abs (p.value (P::Chaos) - 0.9f) < 1e-4f, "redo does it again");
        p.selectAB (1);
        p.setValue (P::Chaos, 0.1f);
        p.selectAB (0);
        check (std::abs (p.value (P::Chaos) - 0.9f) < 1e-4f, "A keeps its sound");
        p.selectAB (1);
        check (std::abs (p.value (P::Chaos) - 0.1f) < 1e-4f, "B keeps its sound");
    }
    // ---- moving effects keeps their settings and links
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        p.initSound();
        p.setSlotType (0, chimera::FXDelay);
        p.setSlotType (1, chimera::FXTape);
        p.setNorm (pSlotP (0, chimera::DlyP::Fb), 0.77f);
        p.addLink (Src::Lfo1, pSlotP (0, chimera::DlyP::Fb));
        p.moveSlot (0, 1);
        check (p.slotType (1) == chimera::FXDelay && p.slotType (0) == chimera::FXTape, "move: the delay went after the tape");
        check (std::abs (p.value (pSlotP (1, chimera::DlyP::Fb)) - 0.77f) < 1e-3f, "move: its feedback came along");
        check (p.findLink (Src::Lfo1, pSlotP (1, chimera::DlyP::Fb)) >= 0, "move: its link came along");
        p.setSlotType (2, chimera::FXRain);
        check (p.slotType (0) == chimera::FXRain, "rain goes first in its chain");
    }
    // ---- MPE, mono, legato play
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        p.setValue (P::Mpe, 1.f);
        Play pl { p };
        pl.run (2.0, [] (juce::MidiBuffer& m, int pos) {
            if (pos == 0) for (int ch = 2; ch <= 4; ++ch) m.addEvent (juce::MidiMessage::noteOn (ch, 50 + ch * 4, (juce::uint8) 90), 10);
            if (pos > 4800 && pos < 48000) for (int ch = 2; ch <= 4; ++ch) { m.addEvent (juce::MidiMessage::pitchWheel (ch, 8192 + (pos / 64) % 3000), 0); m.addEvent (juce::MidiMessage::channelPressureChange (ch, (pos / 512) % 127), 5); }
            if (pos == 72192) for (int ch = 2; ch <= 4; ++ch) m.addEvent (juce::MidiMessage::noteOff (ch, 50 + ch * 4), 0);
        });
        check (pl.finite && pl.peak > 1e-3f, "mpe plays");
        p.setValue (P::Mpe, 0.f);
        p.setValue (P::Mode, 2.f);
        p.setValue (P::Glide, 0.3f);
        Play pl2 { p };
        pl2.run (2.0, [] (juce::MidiBuffer& m, int pos) {
            const int notes[] = { 48, 52, 55, 60 };
            for (int i = 0; i < 4; ++i)
            {
                const int on = 2400 + i * 9600, off = on + 12000;
                if (on >= pos && on < pos + 256) m.addEvent (juce::MidiMessage::noteOn (1, notes[i], (juce::uint8) 100), on - pos);
                if (off >= pos && off < pos + 256) m.addEvent (juce::MidiMessage::noteOff (1, notes[i]), off - pos);
            }
        });
        check (pl2.finite && pl2.peak > 1e-3f, "legato with glide plays");
    }
    // ---- node lanes, the trigger grid, the new sources, forces, pitch and mix, the filters
    if (! newFeatures()) ++fails;
    if (! wavetableTests()) ++fails;
    if (! fixTests()) ++fails;
    if (! batch3Tests()) ++fails;
    if (! batch4Tests()) ++fails;
    if (! sampleTests()) ++fails;
    if (! filterEnvelopeTests()) ++fails;
    if (! qualityTests()) ++fails;
    if (! fmTests()) ++fails;
    if (! nodeTests()) ++fails;
    if (! refractTests()) ++fails;
    // ---- rough handling: two threads at once, random settings, every sample rate, one core and many
    {
        const bool longRun = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_LONG", {}).isNotEmpty();
        if (! sameOnAllCores()) ++fails;
        coreSpeed();
        if (! stealingIsSmooth()) ++fails;
        if (! notesEnd (longRun ? 400 : 60)) ++fails;
        if (! stressThreads (longRun ? 60.0 : 8.0, 4)) ++fails;
        if (! stressThreads (longRun ? 20.0 : 3.0, 1)) ++fails;
        if (! fuzzSettings (longRun ? 30.0 : 4.0, 3)) ++fails;
        if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_NO_SHOTS", {}).isEmpty() && ! editorWhilePlaying (longRun ? 30.0 : 4.0)) ++fails;
        if (! effectsHold (longRun ? 60 : 12)) ++fails;
    }
    // ---- the window
window:
    if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_NO_SHOTS", {}).isEmpty()) { sampleShots (out); fmShots (out); nodeShots (out); refractShots (out); }
    if (juce::SystemStats::getEnvironmentVariable ("MAJONEZ_NO_SHOTS", {}).isEmpty())
    {
        auto pOwner = std::make_unique<MajonezProcessor>();
        auto& p = *pOwner;
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        p.loadPreset (1);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto* e = dynamic_cast<MajonezEditor*> (ed.get());
        if (e != nullptr)
        {
            e->setScale (1.f);
            Play pl { p };
            auto drive = [&] (double secs, std::function<void (juce::MidiBuffer&, int)> notes) {
                const int frames = (int) (secs * 60.0);
                for (int f = 0; f < frames; ++f)
                {
                    pl.run (1.0 / 60.0, notes);
                    e->tickForTests();
                }
            };
            // a note held from the first frame on (the int the notes get is the position within each frame's run)
            // (the player takes the callback by value, each frame: what it remembers lives outside it)
            auto hold = [] (int note) { auto done = std::make_shared<bool> (false);
                return std::function<void (juce::MidiBuffer&, int)> ([note, done] (juce::MidiBuffer& m, int) {
                    if (! *done) { *done = true; m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0); } }); };
            drive (0.5, {});
            shot (*e, out.getChildFile ("01 sound idle.png"));
            bool started = false;
            drive (1.2, [&started] (juce::MidiBuffer& m, int) {
                if (started) return;
                started = true;
                for (int n : { 48, 55, 60, 64 }) m.addEvent (juce::MidiMessage::noteOn (1, n, (juce::uint8) 100), 0);
            });
            shot (*e, out.getChildFile ("02 sound playing.png"));
            e->selectSource (Src::Field);
            drive (0.3, {});
            shot (*e, out.getChildFile ("03 mod editor field.png"));
            e->selectSource (Src::Lfo1);
            drive (0.3, {});
            shot (*e, out.getChildFile ("04 mod editor lfo.png"));
            e->selectSource (-1);
            e->showPageForTests (true, 0);
            drive (1.0, {});
            shot (*e, out.getChildFile ("05 effects rain.png"));
            e->showPageForTests (true, 1);
            drive (0.5, {});
            shot (*e, out.getChildFile ("06 effects tape.png"));
            e->showPageForTests (true, kMainSlots);
            drive (0.5, {});
            shot (*e, out.getChildFile ("07 effects delay send.png"));
            e->showPageForTests (false, 0);
            e->openPopoverForTests (0);
            drive (0.2, {});
            shot (*e, out.getChildFile ("08 presets.png"));
            e->openPopoverForTests (1);
            drive (0.2, {});
            shot (*e, out.getChildFile ("09 settings.png"));
            e->openPopoverForTests (-1);
            e->setScale (1.5f);
            drive (0.2, {});
            shot (*e, out.getChildFile ("10 scaled 150.png"));
            e->setScale (1.f);
            // the sections one by one, each with something to show
            for (int k = 0; k < ui::Sections::kNum; ++k)
            {
                e->openSectionForTests (k);
                if (k == ui::SMotion) { p.setValue (P::Gravity, 0.6f); p.setValue (P::Path, 1.f); }
                if (k == ui::STrigger) p.setValue (P::Trig, 1.f);
                drive (0.6, {});
                shot (*e, out.getChildFile ("11 section " + juce::String (k) + ".png"));
            }
            p.setValue (P::Trig, 0.f);
            e->openSectionForTests (ui::SFilter);
            p.setValue (P::FMode, 5.f);
            drive (0.3, {});
            shot (*e, out.getChildFile ("12 formant.png"));
            p.setValue (P::FMode, 4.f); p.setValue (P::Res, 0.8f);
            drive (0.3, {});
            shot (*e, out.getChildFile ("13 comb.png"));
            p.setValue (P::FMode, 0.f);
            // a chord drawn on the lane, in the notes' colours; then by voice and by level
            for (int i = 0; i < kMaxNodes; ++i) { static const int ch[] = { 0, 4, 7, 12 }; p.lanes[(size_t) NT::Tune].offset[(size_t) i] = (float) ch[i % 4] / 48.f; }
            p.lanes[(size_t) NT::Cut].offset[3] = 0.3f;
            p.linksChanged();
            e->setLaneForTests (NT::Tune);
            e->openSectionForTests (ui::SVoices);
            bool again = false;
            drive (0.8, [&again] (juce::MidiBuffer& m, int) { if (again) return; again = true; m.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 0); });
            shot (*e, out.getChildFile ("14 lane chord by note.png"));
            e->setColourModeForTests (1);
            drive (0.3, {});
            shot (*e, out.getChildFile ("15 by voice.png"));
            e->setColourModeForTests (2);
            e->setLaneForTests (NT::Cut);
            drive (0.3, {});
            shot (*e, out.getChildFile ("16 by level, lane cutoff.png"));
            e->setColourModeForTests (0);
            // a source under the pointer lights what it moves
            p.addLink (Src::Lfo1, P::Cutoff);
            e->openSectionForTests (ui::SFilter);
            e->hoverSourceForTests (Src::Lfo1);
            drive (0.5, {});
            shot (*e, out.getChildFile ("17 lfo lights what it moves.png"));
            e->hoverSourceForTests (-1);
            p.addLink (Src::Seq, P::Cutoff);
            e->selectSource (Src::Seq);
            drive (0.5, {});
            shot (*e, out.getChildFile ("18 sequencer.png"));
            e->selectSource (-1);
            // a wavetable of its own
            {
                std::vector<float> x (48000);
                for (size_t i = 0; i < x.size(); ++i) { const double tt = (double) i / 48000.0; double vv = 0.0; for (int hh = 1; hh <= 12; ++hh) vv += std::sin (2.0 * juce::MathConstants<double>::pi * 165.0 * hh * tt) / hh * (hh % 3 == 0 ? 2.0 * tt : 1.0); x[i] = (float) (0.4 * vv); }
                auto tb = WaveTable::fromAudio ("my sound", x.data(), (int) x.size());
                p.setUserTable (std::shared_ptr<const WaveTable> (std::move (tb)));
                p.setValue (P::Table, (float) Wavetables::userIndex());
                p.addLink (Src::Field, P::Position);
                e->openSectionForTests (ui::STimbre);
                drive (0.6, {});
                shot (*e, out.getChildFile ("19 your own wavetable.png"));
            }
            // the card of the node under the pointer
            e->setColourModeForTests (0);
            e->pointAtFieldForTests (361.f, 210.f);
            drive (0.4, {});
            shot (*e, out.getChildFile ("21 node card.png"));
            e->pointAtFieldForTests (-1.f, -1.f);
            for (int tbl : { 1, 4, 12 })
            {
                p.setValue (P::Table, (float) tbl);
                drive (0.3, {});
                shot (*e, out.getChildFile ("20 table " + juce::String (tbl) + ".png"));
            }
            // an effect from one of its presets; the keyboard hidden, and a source open in its place
            {
                for (int s = 0; s < kNumSlots; ++s) p.clearSlot (s);
                p.setSlotType (0, chimera::FXChorus);
                p.setSlotType (1, chimera::FXDelay);
                p.applyFXPreset (1, chimera::factoryFXPresets (chimera::FXDelay).front());
                e->showPageForTests (true, 1);
                drive (0.3, {});
                shot (*e, out.getChildFile ("22 effect presets.png"));
                e->showPageForTests (false, 0);
                e->setKeyboardForTests (false);
                drive (0.3, {});
                shot (*e, out.getChildFile ("23 keyboard hidden.png"));
                e->selectSource (Src::Lfo1);
                drive (0.4, {});
                shot (*e, out.getChildFile ("24 keyboard hidden, a source open.png"));
                e->selectSource (-1);
                e->setKeyboardForTests (true);
                drive (0.3, {});
            }
            // the bigger lane (tune, a chord drawn), and steps on the tune and ratio bars
            {
                p.loadPreset (1);
                for (int i = 0; i < kMaxNodes; ++i) p.lanes[(size_t) NT::Tune].offset[(size_t) i] = (float) ((i % 4) * 4 - 4) / 48.f;
                p.setValue (P::TuneSteps, 1.f); p.setValue (P::RatioSteps, 1.f); p.setValue (P::Ratio, 2.3f);
                p.linksChanged();
                e->setBigLane (true);
                drive (0.6, hold (60));
                shot (*e, out.getChildFile ("25 bigger lane.png"));
                check (e->bigLaneOpenForTests() && e->bigLaneForTests()->isVisible(), "the bigger lane opens in the keyboard's row");
                e->selectSource (Src::Lfo1);
                check (! e->bigLaneOpenForTests(), "opening a source puts the bigger lane away");
                e->selectSource (-1);
                e->setBigLane (true);
                e->setKeyboardForTests (false);
                drive (0.3, {});
                shot (*e, out.getChildFile ("26 bigger lane, keyboard hidden.png"));
                e->setBigLane (false);
                e->setKeyboardForTests (true);
                p.setValue (P::TuneSteps, 0.f); p.setValue (P::RatioSteps, 0.f);
                drive (0.3, {});
            }
            // the table browser (on the Echo Sound Works tables when they are here, else a few made up), poly legato, sala
            {
                juce::SharedResourcePointer<UserSettings> st;
                const juce::File esw ("/home/claude/esw");
                st->setLibraryFolder (esw.isDirectory() ? esw.getFullPathName() : juce::String());
                e->openTableBrowser();
                if (auto* b = e->tableBrowserForTests())
                {
                    b->selectCategoryForTests ("voices & choirs");
                    if (b->rowCountForTests() > 2) b->chooseRowForTests (2);
                    b->picturesNowForTests();
                }
                drive (1.2, hold (57));
                shot (*e, out.getChildFile ("27 tables.png"));
                if (auto* b = e->tableBrowserForTests()) { b->searchForTests ("saw"); b->picturesNowForTests(); }
                drive (0.8, {});
                shot (*e, out.getChildFile ("28 tables, a search.png"));
                e->closeTableBrowser();
                st->setLibraryFolder ({});
                e->openLegato();
                drive (0.3, {});
                shot (*e, out.getChildFile ("29 poly legato.png"));
                e->closePopoversForTests();
                for (int s = 0; s < kNumSlots; ++s) p.clearSlot (s);
                p.setSlotType (0, chimera::FXSala);
                p.applyFXPreset (0, chimera::factoryFXPresets (chimera::FXSala).front());
                e->showPageForTests (true, 0);
                drive (0.4, {});
                shot (*e, out.getChildFile ("30 sala.png"));
                e->showPageForTests (false, 0);
                p.clearSlot (0);
                drive (0.2, {});
            }
            // the rhythm lanes: the editor in the keyboard's row, the rings round the Observer
            {
                p.loadPreset (1);
                p.setValue (P::Trig, 2.f); p.setValue (P::NodeRel, vNodeRel (tDec (0.2f)));
                RhythmLanes rl;
                rl.lane[1].on = true; rl.lane[2].on = true;
                rl.lane[0].ratchet[6] = 3; rl.lane[0].step[6] = 1; rl.lane[0].chance[10] = 50; rl.lane[0].step[10] = 1;
                p.engine.setRhythm (rl);
                e->setRhythmEditor (true);
                drive (1.3, hold (57));
                shot (*e, out.getChildFile ("31 rhythm lanes.png"));
                check (e->rhythmOpenForTests(), "the rhythm lanes open in the keyboard's row");
                e->setBigLane (true);
                check (! e->rhythmOpenForTests(), "the bigger lane puts the rhythm lanes away");
                e->setBigLane (false);
                p.setValue (P::Trig, 0.f);
                drive (0.3, {});
            }
            // the one grid: in time on, the motion section's bars on the grid, spin kept free, the pop-up
            {
                p.loadPreset (1);
                p.setValue (P::InTime, 1.f); p.setValue (P::Feel, 1.f); p.setValue (P::Swing, 0.35f);
                p.setValue (P::SpinFree, 1.f);
                e->openSectionForTests (ui::SMotion);
                drive (0.6, hold (57));
                check (e->barParamForTests (P::Speed) == P::SpeedGrid, "in time: the speed bar picks a division");
                e->openGrid();
                drive (0.3, {});
                shot (*e, out.getChildFile ("32 in time.png"));
                e->closePopoversForTests();
                p.setValue (P::SpeedFree, 1.f);
                check (e->barParamForTests (P::Speed) == P::Speed, "kept free: the speed bar is the speed again");
                p.setValue (P::InTime, 0.f);
                drive (0.3, {});
            }
            // the Observer on its own: orbiting where you put it, a beam pointing where it heads; the field's bars
            {
                p.loadPreset (1);
                p.setValue (P::ObsMove, 2.f); p.setValue (P::ObsPace, 0.55f); p.setValue (P::Beam, 0.55f);
                e->openSectionForTests (ui::SField);
                drive (1.6, hold (57));
                shot (*e, out.getChildFile ("33 observer.png"));
                p.setValue (P::ObsMove, 0.f); p.setValue (P::Beam, 0.f);
                drive (0.3, {});
            }
            // sends by place: the markers in the field, the switches on the effects page
            {
                p.loadPreset (1);
                p.setSlotType (chainFirstSlot (1), chimera::FXAmbient); p.setSlotType (chainFirstSlot (2), chimera::FXDelay);
                p.engine.syncSlots();
                p.setValue (P::PlaceA, 1.f); p.setValue (P::PlaceB, 1.f);
                p.setValue (P::MarkAX, 0.36f); p.setValue (P::MarkAY, 0.3f); p.setValue (P::MarkBX, 0.62f); p.setValue (P::MarkBY, 0.72f);
                drive (1.0, hold (57));
                shot (*e, out.getChildFile ("34 sends by place.png"));
                e->showPageForTests (true, chainFirstSlot (1));
                drive (0.4, {});
                shot (*e, out.getChildFile ("35 sends by place effects.png"));
                e->showPageForTests (false, 0);
                p.setValue (P::PlaceA, 0.f); p.setValue (P::PlaceB, 0.f);
                p.clearSlot (chainFirstSlot (1)); p.clearSlot (chainFirstSlot (2));
                drive (0.3, {});
            }
            // the keyboard picker (a dorian scale, then intervals), the play section (poly legato), no Boundary, sees
            {
                p.loadPreset (1);
                p.setValue (P::Snap, 2.f); p.setValue (P::ScaleType, 4.f); p.setValue (P::Root, 2.f);
                e->openSectionForTests (ui::SVoices);
                drive (0.8, hold (62));
                shot (*e, out.getChildFile ("36 scale keyboard.png"));
                p.setValue (P::Snap, 1.f);
                drive (0.3, {});
                shot (*e, out.getChildFile ("37 intervals keyboard.png"));
                p.setValue (P::Snap, 0.f);
                p.setValue (P::Mode, 3.f);
                e->openSectionForTests (ui::SPlay);
                drive (0.5, {});
                shot (*e, out.getChildFile ("38 play.png"));
                check (e->barParamForTests (P::LegTime) == P::LegTime, "the play section holds the poly legato controls (shown in poly legato)");
                p.setValue (P::Mode, 0.f);
                p.setValue (P::Bound, 0.f); p.setValue (P::Speed, 0.6f);
                e->openSectionForTests (ui::SField);
                drive (1.2, {});
                shot (*e, out.getChildFile ("39 no boundary.png"));
                p.setValue (P::Bound, 1.f);
                // your path: a loop drawn, the Observer on it
                {
                    std::vector<juce::Point<float>> stroke;
                    for (int i = 0; i < 40; ++i) { const float a = kTwoPi * (float) i / 40.f; stroke.push_back ({ 0.5f + 0.25f * std::cos (a) * (1.f + 0.35f * std::sin (3.f * a)), 0.5f + 0.32f * std::sin (a) }); }
                    juce::Point<float> mid;
                    p.engine.setObsPath (ObsPath::fromStroke (stroke, mid));
                    p.setValue (P::ObsX, mid.x); p.setValue (P::ObsY, mid.y); p.setValue (P::ObsMove, 7.f); p.setValue (P::ObsPace, 0.6f);
                    drive (1.0, hold (57));
                    shot (*e, out.getChildFile ("42 your path.png"));
                    p.setValue (P::ObsMove, 0.f);
                }
                p.setValue (P::Trig, 1.f); p.setValue (P::Sees, 4.f);
                e->openSectionForTests (ui::STrigger);
                drive (0.5, {});
                shot (*e, out.getChildFile ("40 rhythm sees.png"));
                e->openSectionForTests (ui::SEnvelope);
                drive (0.4, {});
                shot (*e, out.getChildFile ("41 node attack and release.png"));
                p.setValue (P::Trig, 0.f); p.setValue (P::Sees, 0.f);
                drive (0.3, {});
            }
            // the effect pictures that listen: each effect alone in the main chain, a phrase played and let go
            {
                p.loadPreset (1);
                const std::pair<int, const char*> fxs[] = { { chimera::FXSwamp, "bagno" }, { chimera::FXOver, "over" }, { chimera::FXGon, "gon" },
                    { chimera::FXPhaser, "phaser" }, { chimera::FXReverb, "reverb" }, { chimera::FXDistance, "distance" }, { chimera::FXComp, "comp" },
                    { chimera::FXStereo, "stereo" }, { chimera::FXRing, "ring" }, { chimera::FXEq, "eq" }, { chimera::FXDrive, "drive" },
                    { chimera::FXDelay, "delay" }, { chimera::FXLoFi, "lofi" }, { chimera::FXGlitch, "glitch" } };
                int n = 0;
                for (const auto& f : fxs)
                {
                    for (int sl = 0; sl < kNumSlots; ++sl) p.clearSlot (sl);
                    p.setSlotType (0, f.first);
                    p.engine.syncSlots();
                    e->showPageForTests (true, 0);
                    p.setValue (P::Sus, 0.2f); p.setValue (P::Dec, 0.3f); p.setValue (P::Rel, 0.2f); p.setValue (P::Att, 0.f);   // (short notes: tails and echoes show)
                    auto frames = std::make_shared<int> (0);
                    drive (2.0, [frames] (juce::MidiBuffer& m, int pos) {
                        if (pos != 0) return;
                        const int fr = ++*frames;           // (frames: 60 a second)
                        if (fr == 1 || fr == 35) m.addEvent (juce::MidiMessage::noteOn (1, fr == 1 ? 57 : 64, (juce::uint8) 110), 0);
                        if (fr == 15 || fr == 50) m.addEvent (juce::MidiMessage::noteOff (1, fr == 15 ? 57 : 64), 0);
                    });
                    shot (*e, out.getChildFile (juce::String::formatted ("fx %02d %s.png", ++n, f.second)));
                }
                for (int sl = 0; sl < kNumSlots; ++sl) p.clearSlot (sl);
                p.engine.syncSlots();
                e->showPageForTests (false, 0);
                check (p.engine.rack.tap.slot.load() == -1, "the effect pictures stop listening when the effects page closes");
                drive (0.3, {});
            }
            check (true, "window drawn (see the PNG files)");
        }
        else check (false, "the editor opens");
    }
    std::printf (fails == 0 ? "\nall passed\n" : "\n%d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
