// majonez: the plugin. Parameters, state, presets, undo, A/B, MIDI learn, and the engine.
#pragma once
#include "engine/Engine.h"
#include "engine/Params.h"
#include "engine/Mod.h"
#include "engine/Wavetable.h"
#include "engine/Sample.h"
#include "fx/FXPresets.h"
#include "TableLibrary.h"
#include "fx/IRLibrary.h"

namespace mz
{
struct PresetInfo
{
    juce::String name, category;
    juce::File file;          // empty: a factory preset
    int factoryIndex = -1;
};

class MajonezProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    MajonezProcessor();
    ~MajonezProcessor() override;

    // ---- juce::AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "majonez"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return presetName; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- parameters
    juce::AudioProcessorValueTreeState apvts;
    juce::RangedAudioParameter* param (int p) const noexcept { return params[(size_t) p]; }
    float value (int p) const noexcept { return raw[(size_t) p]->load (std::memory_order_relaxed); }     // real value
    float norm (int p) const noexcept { return params[(size_t) p]->getValue(); }
    void setValue (int p, float realValue);                 // from the editor, as one gesture
    void setNorm (int p, float n);
    int slotType (int slot) const noexcept { return (int) value (pSlot (slot, 0)); }
    float slotNorm (int slot, int k) const noexcept { return value (pSlotP (slot, k)); }
    juce::String slotParamText (int slot, int k, float n) const;

    // ---- effects (message thread)
    void setSlotType (int slot, int type);                  // with the type's defaults; rain goes first in its chain
    void clearSlot (int slot);
    void moveSlot (int from, int to);                        // to any slot (another chain too); the rest shuffle along
    int rainSlot() const;                                    // -1 if none
    // effect presets: which one each slot was loaded from (and whether it is one of the factory's); a preset in
    // (its sound settings; in / out / link and the performance switches stay); what a slot holds, as a preset
    struct FXPresetTag { juce::String name; bool factory = false; };
    std::array<FXPresetTag, kNumSlots> fxTags;
    int applyFXPreset (int slot, const chimera::FXPreset& p);   // returns the slot it ended up in (rain goes first)
    chimera::FXPreset captureFXPreset (int slot) const;
    std::vector<float> slotRealValues (int slot) const;
    // copy / paste / duplicate: an effect (its type, on / off, every setting, its preset's name and the links that
    // move it) as a small text block, for the clipboard
    juce::String copySlot (int slot) const;
    bool pasteSlot (const juce::String& text, int slot, bool insertAfter);   // false: not an effect, or no room
    int duplicateSlot (int slot);                            // -1: no room (or rain, which can only be in one place)
    int firstFreeSlot (int chain) const;                     // -1: full
    void removeSlot (int slot);                              // out of its chain; the rest close the gap
    int moveToChain (int slot, int chain);                   // to the end of another chain (-1: it is full)
    void replaceSlot (int slot, int type);                   // another effect in its place (the old one's links go)

    // ---- modulation (message thread)
    std::vector<Link> links;
    int findLink (int src, int target) const;
    int addLink (int src, int target);                       // returns its index (or the one that was there)
    void removeLink (int index);
    // node lanes (per-node offsets and depths of the per-node controls) and the sequencer's steps
    std::array<NodeLane, kNodeTargets> lanes;
    std::array<float, kSeqSteps> seqSteps {};
    static std::array<float, kSeqSteps> defaultSeq() noexcept;
    void linksChanged();                                     // publish links, lanes and steps to the engine (call after editing them)
    std::atomic<int> linksVersion { 0 };

    // ---- presets
    std::vector<PresetInfo> presets;                         // factory then yours
    juce::String presetName { "init" };
    int presetIndex = 0;
    void scanPresets();
    void loadPreset (int index);
    bool savePreset (const juce::String& name, const juce::String& category);
    void initSound();
    // snap's notes: the intervals (bits 1..24) and the custom scale (bits 0..11 from the root)
    void setIntervals (uint32_t m) { engine.intervals.store (m & 0x1FFFFFEu); }
    void setCustomScale (uint16_t m) { engine.customScale.store ((uint16_t) (m & 0xFFFu)); }
    uint32_t intervalsNow() const { return engine.intervals.load(); }
    uint16_t customScaleNow() const { return engine.customScale.load(); }
    static juce::File presetDir();
    // your own init: the sound "init" loads (and a new majonez starts with) instead of the plain one
    static juce::File userInitFile();
    static bool hasUserInit() { return userInitFile().existsAsFile(); }
    bool saveAsInit();
    static void clearUserInit() { userInitFile().deleteFile(); }

    // ---- undo, A / B
    void undo();
    void redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void selectAB (int which);                               // 0 A, 1 B
    int abNow = 0;

    // the first fm (sounds from before) or the new one; the knob moves to where it bends as deep
    void setFmFirst (bool first);
    void setNetFirst (bool first);                           // ... the same for the fm between neighbours
    void hearSecond();                                       // a second table was chosen: let some of the nodes read it, if none did
    bool uses (int nodeParam) const;                         // the knob is up, or a link or the node lane moves it

    // ---- MIDI learn
    std::array<std::atomic<int>, 128> ccMap;                 // cc -> parameter (-1 none)
    std::atomic<int> learning { -1 };                        // the parameter waiting for a controller
    std::atomic<int> learnedCc { -1 };                       // set when one was caught (the editor shows it)
    std::atomic<int> ccSourceLearn { 0 };                    // 1: the next controller becomes cc A, 2: cc B

    // ---- a wavetable of your own (message thread)
    // (which: 0 the table, 1 the second table)
    std::array<std::shared_ptr<const WaveTable>, 2> userTables;
    std::array<juce::String, 2> userTablePaths;
    static int tableParam (int which) noexcept { return which == 1 ? (int) P::Table2 : (int) P::Table; }
    // a sound file (or a Serum table) becomes the table, and the table is chosen; false and why if not
    bool loadTable (const juce::File& file, juce::String& error, int which = 0);
    // the table library: one of its tables (built on a thread of its own, then swapped in); onDone on the message
    // thread (false and why, if it couldn't)
    TableLibrary library;
    void chooseLibraryTable (const LibEntry& e, std::function<void (bool, const juce::String&)> onDone = {}, int which = 0);
    std::array<juce::String, 2> libraryChoice;        // the entry last chosen (the browser shows it)
    bool useLibraryTable (const LibEntry& e, std::shared_ptr<const WaveTable> t, int which = 0);   // (message thread) in use now
    bool useLibraryTableNow (const LibEntry& e, juce::String& error, int which = 0);              // (tests: built here, then in use)
    void clearTableCacheForTests() { tableCache.clear(); }
    juce::ThreadPool libPool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    void setUserTable (std::shared_ptr<const WaveTable> t, const juce::String& path = {}, int which = 0);
    static bool isAudioFile (const juce::File& f);

    // ---- a recording of your own (message thread). Loading one sets its note, its ends and its loop to what was found
    // in it, and lets it be heard (blend) if it wasn't
    std::shared_ptr<const Sample> sample;
    juce::String samplePath;
    bool loadSample (const juce::File& file, juce::String& error);                     // (made ready here: a second at most)
    void chooseSample (const juce::File& file, std::function<void (bool, const juce::String&)> onDone);   // ... on a thread of its own
    bool sampleLoading() const noexcept { return samplePending; }
    juce::ThreadPool samplePool { 1 };
    void stepSample (int by, std::function<void (bool, const juce::String&)> onDone);   // the next (or last) sound in its folder
    void setSample (std::shared_ptr<const Sample> s, const juce::String& path = {});
    void fitSample();                                                                  // the controls as found in it
    static std::shared_ptr<const Sample> readSample (const juce::File& file, juce::String& error);
    juce::String secondsText (int p) const;                                            // start, end and the loop points in seconds
    // the table the nodes read now (message thread), and what to call the place pos (0..1) in it
    const WaveTable& tableNow (int which = 0) const;
    juce::String frameName (float pos01) const;
    int ccFor (int p) const;
    void forgetCc (int p);

    // ---- settings
    int quality = 1;                                         // 0 eco, 1 normal, 2 high
    float uiScale = 1.f;
    bool compactLayout = false;                              // (the old layouts; kept so older sessions read back)
    uint32_t seed = 427;
    void setQuality (int q) { quality = juce::jlimit (0, 2, q); engine.setQuality (quality); }
    int cores = 0;                                           // 0: as many as make sense, else this many (the audio thread is one)
    void setCores (int c);
    int coresInUse() const { return engine.workers.helpers() + 1; }

    // ---- what the editor plays
    juce::MidiKeyboardState keyboard;
    std::atomic<float> stripWheel { -1.f }, stripBend { -1.f };   // the on-screen wheels (-1: not moved)
    Engine engine;

    // the whole sound as a tree (parameters and links), for presets, undo and A / B
    // withData: a table of your own goes in whole (state, preset files); else only its fingerprint (undo, A / B)
    juce::ValueTree captureSound (bool withData = false) const;
    void applySound (const juce::ValueTree& t);
    void gridFromOld (const juce::ValueTree& params);
    void soundFromOld (const juce::ValueTree& params);  // a sound from before: hits, node attack and release, the grid   // a sound from before the one grid: its own syncs, as in time
private:
    std::array<juce::RangedAudioParameter*, kNumParams> params {};
    std::array<std::atomic<float>*, kNumParams> raw {};
    juce::MidiBuffer chunkMidi;
    float lastWheel = -1.f, lastBend = -1.f;
    // undo
    std::vector<juce::ValueTree> undoStack, redoStack;
    juce::ValueTree current;
    juce::String currentSig;
    bool applying = false;
    int undoTick = 0;
    std::array<juce::ValueTree, 2> ab;
    juce::String signature (const juce::ValueTree& t) const;
    void timerCallback() override;
    // tables of your own seen lately (undo and A / B find them by fingerprint), and old ones waiting for the audio
    // thread to finish a block without them before they are let go
    std::vector<std::shared_ptr<const WaveTable>> tableCache;
    struct Retired { std::shared_ptr<const void> t; uint64_t at; };
    std::vector<Retired> retiredTables;                                  // (recordings too)
    void retire (std::shared_ptr<const void> t);
    std::vector<std::shared_ptr<const Sample>> sampleCache;
    bool samplePending = false;
    juce::String sampleWanted;
public:
    void freeRetired (bool all = false);     // (the timer does this; tests too)
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout (MajonezProcessor& self);
    juce::ValueTree linksToTree() const;
    void linksFromTree (const juce::ValueTree& t);
    juce::ValueTree lanesToTree() const;
    void lanesFromTree (const juce::ValueTree& lanesTree, const juce::ValueTree& seqTree);
};
} // namespace mz
