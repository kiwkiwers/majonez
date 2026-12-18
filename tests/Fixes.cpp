// majonez tests: the fix list. Effect presets (świeżo's, rain's, yours), copy / paste / duplicate / move / remove,
// every source on the effects, the envelope with the trigger on, the keyboard row and the settings kept for you.
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include "../src/UserSettings.h"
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
const int kOffered[] = { chimera::FXRain, chimera::FXAmbient, chimera::FXSpring, chimera::FXTape, chimera::FXChorus, chimera::FXStereo, chimera::FXIR,
                         chimera::FXComp, chimera::FXDrive, chimera::FXDelay, chimera::FXSwamp, chimera::FXOver, chimera::FXJurand, chimera::FXGon,
                         chimera::FXKorale, chimera::FXEq, chimera::FXLoFi, chimera::FXRing, chimera::FXGlitch, chimera::FXWymiar, chimera::FXSala };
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
// plays for secs (a note at the start, held); peak, and whether it stayed finite
std::pair<float, bool> play (MajonezProcessor& p, double secs, int note = 60, std::function<void (int)> each = {})
{
    juce::AudioBuffer<float> buf (2, 256);
    float peak = 0.f; bool finite = true;
    int k = 0;
    for (int pos = 0; pos < (int) (secs * 48000.0); pos += 256, ++k)
    {
        juce::MidiBuffer m;
        if (pos == 0) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        p.processBlock (buf, m);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) { const float v = buf.getSample (c, i); finite = finite && std::isfinite (v); peak = std::max (peak, std::abs (v)); }
        if (each) each (k);
    }
    juce::MidiBuffer off; off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    p.processBlock (buf, off);
    p.engine.synth.panic();
    juce::MidiBuffer none;
    for (int i = 0; i < 40; ++i) p.processBlock (buf, none);
    return { peak, finite };
}
int chainCount (const MajonezProcessor& p, int chain)
{
    int n = 0;
    for (int s = chainFirstSlot (chain); s < chainFirstSlot (chain) + chainSlots (chain); ++s) if (p.slotType (s) != 0) ++n;
    return n;
}
bool compact (const MajonezProcessor& p)
{
    for (int c = 0; c < 3; ++c)
    {
        bool gap = false;
        for (int s = chainFirstSlot (c); s < chainFirstSlot (c) + chainSlots (c); ++s)
        {
            if (p.slotType (s) == 0) gap = true;
            else if (gap) return false;
        }
    }
    return true;
}
}

bool fixTests()
{
    bad = 0;
    // ---- the factory's effect presets
    {
        const auto& probs = chimera::factoryFXPresetProblems();
        juce::String first = probs.isEmpty() ? juce::String() : probs[0];
        expect (probs.isEmpty(), "every factory effect preset reads cleanly" + (first.isEmpty() ? juce::String() : " (" + juce::String (probs.size()) + ", first: " + first + ")"));
        int total = 0, types = 0;
        juce::String none;
        for (int t : kOffered)
        {
            const int n = (int) chimera::factoryFXPresets (t).size();
            total += n;
            if (n > 0) ++types; else none << chimera::fxDisplayName (t) << " ";
        }
        expect (types == (int) std::size (kOffered), juce::String (total) + " presets for " + juce::String (types) + " of the " + juce::String ((int) std::size (kOffered)) + " effects " + none);
        expect (chimera::factoryFXPresets (chimera::FXReverb).empty() && chimera::factoryFXPresets (chimera::FXPhaser).empty() && chimera::factoryFXPresets (chimera::FXDistance).empty(),
                "none for the effects majonez does not offer");
        bool irs = true;
        for (const auto& p : chimera::factoryFXPresets (chimera::FXIR))
        {
            chimera::IRInfo info;
            irs = irs && chimera::IRLibrary::get().find ((int) std::lround (chimera::fxPresetValue (p, 0)), info);
        }
        expect (irs, "every IR the IR presets name is there");
        // each one loads and sounds as it says (and renders cleanly)
        auto p = fresh();
        p->loadPreset (0);
        for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
        int matched = 0, loaded = 0;
        bool finite = true;
        juce::String odd;
        for (int t : kOffered)
            for (const auto& pre : chimera::factoryFXPresets (t))
            {
                const int slot = p->applyFXPreset (0, pre);
                ++loaded;
                if (slot >= 0 && chimera::fxPresetMatches (pre, p->slotRealValues (slot), false) && p->fxTags[(size_t) slot].name == pre.name) ++matched;
                else odd << chimera::fxDisplayName (t) << "/" << pre.name << " ";
                finite = finite && play (*p, 0.08).second;
                p->clearSlot (slot);
            }
        expect (matched == loaded, juce::String (matched) + " of " + juce::String (loaded) + " load as they say " + odd);
        expect (finite, "and every one plays cleanly");
    }
    // ---- yours: save, read back, load
    {
        chimera::fxPresetRootForTests() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("majonez-test-fx-presets");
        chimera::fxPresetRootForTests().deleteRecursively();
        auto p = fresh();
        p->setSlotType (0, chimera::FXDelay);
        const auto& defs = chimera::fxTypeParams (chimera::FXDelay);
        for (int k = 0; k < (int) defs.size(); ++k) if (defs[(size_t) k].def.id == "fb") p->setNorm (pSlotP (0, k), 0.77f);
        auto mine = p->captureFXPreset (0);
        mine.name = "my echo";
        const auto f = chimera::userFXPresetFile (chimera::FXDelay, mine.name);
        const bool wrote = chimera::writeFXPreset (mine, f);
        const auto list = chimera::userFXPresets (chimera::FXDelay);
        p->setSlotType (0, chimera::FXDelay);
        const bool found = list.size() == 1 && list[0].name == "my echo";
        if (found) p->applyFXPreset (0, list[0]);
        expect (wrote && found && chimera::fxPresetMatches (list[0], p->slotRealValues (0), false),
                "a preset of yours saves to a file, lists, and loads back");
        expect (chimera::uniqueFXPresetName (chimera::FXDelay, "my echo") == "my echo 2", "a new name never takes one that is used");
        chimera::fxPresetRootForTests().deleteRecursively();
    }
    // ---- copy, paste, duplicate, move, remove
    {
        auto p = fresh();
        p->setSlotType (0, chimera::FXChorus);
        p->setSlotType (1, chimera::FXDelay);
        const int mixK = [] { const auto& d = chimera::fxTypeParams (chimera::FXChorus); for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == "mix") return k; return 0; }();
        p->setNorm (pSlotP (0, mixK), 0.33f);
        p->addLink (Src::Lfo1, pSlotP (0, mixK));
        const int d = p->duplicateSlot (0);
        int linksOn1 = 0;
        for (const auto& l : p->links) if (isSlotParam (l.target) && slotOfParam (l.target) == 1) ++linksOn1;
        expect (d == 1 && p->slotType (1) == chimera::FXChorus && p->slotType (2) == chimera::FXDelay && std::abs (p->norm (pSlotP (1, mixK)) - 0.33f) < 1e-3f && linksOn1 == 1,
                "duplicate: a copy right after it, with its settings and its links; the rest move along");
        // a copy into another majonez
        const auto text = p->copySlot (0);
        auto q = fresh();
        q->setSlotType (6, chimera::FXAmbient);
        const bool pasted = q->pasteSlot (text, 6, true);
        expect (pasted && q->slotType (7) == chimera::FXChorus && q->findLink (Src::Lfo1, pSlotP (7, mixK)) >= 0, "copy and paste: into another chain of another majonez, links and all");
        expect (! q->pasteSlot ("not an effect", 0, false) && q->slotType (0) == 0, "pasting something that is no effect does nothing");
        // full chains
        for (int s = 0; s < kMainSlots; ++s) q->setSlotType (s, chimera::FXDrive);
        expect (q->duplicateSlot (0) < 0 && ! q->pasteSlot (text, 0, true), "a full chain takes no more");
        // move to a send and back; remove closes the gap
        const int to = p->moveToChain (0, 1);
        expect (to == kMainSlots + 0 && p->slotType (to) == chimera::FXChorus && compact (*p) && p->findLink (Src::Lfo1, pSlotP (to, mixK)) >= 0,
                "move to send A: the chain it left closes up, the link goes along");
        p->removeSlot (to);
        expect (p->slotType (to) == 0 && p->findLink (Src::Lfo1, pSlotP (to, mixK)) < 0, "remove: its links go too");
        p->setSlotType (0, chimera::FXRain);
        expect (p->duplicateSlot (p->rainSlot()) < 0, "rain cannot be duplicated (only one place)");
        p->replaceSlot (1, chimera::FXEq);
        expect (p->slotType (1) == chimera::FXEq && compact (*p), "replace: another effect in its place");
        // the preset's name goes with the effect when it moves
        auto r = fresh();
        r->setSlotType (0, chimera::FXDrive);
        r->setSlotType (1, chimera::FXTape);
        r->applyFXPreset (1, chimera::factoryFXPresets (chimera::FXTape).front());
        r->moveSlot (1, 0);
        expect (r->fxTags[0].name == chimera::factoryFXPresets (chimera::FXTape).front().name && r->fxTags[1].name.isEmpty(), "the preset's name moves with its effect");
        // and it is kept with the sound
        const auto snd = r->captureSound();
        r->fxTags[0] = {};
        r->applySound (snd);
        expect (r->fxTags[0].name == chimera::factoryFXPresets (chimera::FXTape).front().name, "and is kept with the sound (undo, presets)");
    }
    // ---- every source on the effects
    {
        juce::String refused;
        for (int s = 0; s < Src::Count; ++s) if (s != Src::NodeRnd && ! canLink (s, Scope::Global)) refused << srcLabel (s) << " ";
        expect (refused.isEmpty() && ! canLink (Src::NodeRnd, Scope::Global), "every source but node random can move an effect " + refused);
        auto p = fresh();
        p->loadPreset (0);
        for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
        p->setSlotType (0, chimera::FXChorus);
        const int mixK = [] { const auto& d = chimera::fxTypeParams (chimera::FXChorus); for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == "mix") return k; return 0; }();
        for (int s = 0; s < Src::Count; ++s) if (s != Src::NodeRnd) { const int i = p->addLink (s, pSlotP (0, mixK)); if (i >= 0) p->links[(size_t) i].hi = 0.05f; }
        p->linksChanged();
        p->setValue (P::E2A, 0.3f);
        float e2max = 0.f, fieldMax = 0.f, velNow = 0.f;
        const auto r = play (*p, 0.8, 60, [&] (int) {
            const float* g = p->engine.synth.globalSources();
            e2max = std::max (e2max, g[Src::Env2]); fieldMax = std::max (fieldMax, g[Src::Field]); velNow = g[Src::Vel];
        });
        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer none;
        for (int i = 0; i < 400; ++i) p->processBlock (buf, none);
        const float* g = p->engine.synth.globalSources();
        expect (r.second && e2max > 0.3f && fieldMax > 0.f && std::abs (velNow - 100.f / 127.f) < 0.02f && g[Src::Env2] < 1e-3f,
                juce::String::formatted ("on an effect: env 2 the most open note's (%.2f, then 0 when it ends), the field the swarm's (%.2f), velocity the newest note's", e2max, fieldMax));
        // hits, with the trigger on
        p->setValue (P::Trig, 1.f); p->setValue (P::Nodes, 32.f);       // (the plain init has one node: a swarm to hit)
        p->setValue (P::Shape, 3.f); p->setValue (P::Spin, 0.7f); p->setValue (P::Speed, 0.7f); p->setValue (P::Chaos, 0.5f);   // (walls to hit)
        float hits = 0.f;
        play (*p, 1.5, 60, [&] (int) { hits = std::max (hits, p->engine.synth.globalSources()[Src::Hit]); });
        expect (hits > 0.05f, juce::String::formatted ("hit on an effect: how much hitting there is (up to %.2f)", hits));
    }
    // ---- the envelope with the trigger on: attack fades the note in too
    {
        auto p = fresh();
        p->loadPreset (0);
        for (int s = 0; s < kNumSlots; ++s) p->clearSlot (s);
        p->setValue (P::Trig, 1.f);
        p->setValue (P::Sus, 1.f);
        // the amp envelope itself, read from the voices
        auto rise = [&] (float att) {
            p->setValue (P::Att, att);
            juce::AudioBuffer<float> buf (2, 256);
            juce::MidiBuffer on; on.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            p->processBlock (buf, on);
            double t = 256.0 / 48000.0;
            juce::MidiBuffer none;
            for (int k = 0; k < 400; ++k)
            {
                float amp = 0.f;
                for (int v = 0; v < kMaxVoices; ++v) amp = std::max (amp, p->engine.synth.voiceLevel (v));
                if (amp >= 0.5f) break;
                p->processBlock (buf, none);
                t += 256.0 / 48000.0;
            }
            p->engine.synth.panic();
            return t;
        };
        const double quick = rise (0.f), slow = rise (std::log (0.5f / 0.002f) / std::log (2000.f));
        expect (quick < 0.02 && slow > 0.18 && slow < 0.4, juce::String::formatted ("with the trigger on, attack fades the note in (half way after %.3f s at none, %.3f s at half a second)", quick, slow));
    }
    // ---- the keyboard row, and the settings kept for you
    {
        auto p = fresh();
        {
            auto e = std::make_unique<MajonezEditor> (*p);
            expect (e->keyboardShownForTests() && e->getHeight() == juce::roundToInt (800.f * p->uiScale), "the keyboard shows, all 88 keys, in a taller row");
            e->setKeyboardForTests (false);
            expect (e->getHeight() == juce::roundToInt (666.f * p->uiScale), "hidden: the window is shorter by the row");
        }
        {
            auto e = std::make_unique<MajonezEditor> (*p);
            expect (! e->keyboardShownForTests(), "and the next window (any project) remembers it");
            e->setKeyboardForTests (true);
        }
        juce::SharedResourcePointer<UserSettings> us;
        expect (us->keyboard() && us->file() == UserSettings::fileForTests(), "kept in the settings file (the tests' own)");
    }
    return bad == 0;
}
