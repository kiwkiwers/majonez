#include "PluginEditor.h"
#include "fx/FXTypes.h"
#include "LegatoPresets.h"

namespace mz
{
namespace ui
{
// ---------------------------------------------------------------- small parts of the window
// a page's name in the header: plain text, underlined in gold when it is the page you are on
class TextTab : public juce::Component
{
public:
    TextTab (UiHost& h, juce::String t, juce::String hlp, std::function<void()> click) : host (h), text (std::move (t)), help (std::move (hlp)), onClick (std::move (click)) {}
    void setOn (bool b) { if (b != on) { on = b; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        g.setFont (sans (13.f, on ? 500 : 400));
        g.setColour (on ? C::cream : (hover ? C::body : C::quiet));
        g.drawText (text, getLocalBounds().withTrimmedBottom (4), juce::Justification::centredLeft, false);
        if (on) { g.setColour (C::gold); g.fillRect (0.f, (float) getHeight() - 4.f, juce::GlyphArrangement::getStringWidth (sans (13.f, 500), text), 2.f); }
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); host.showHelp (help); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
private:
    UiHost& host;
    juce::String text, help;
    std::function<void()> onClick;
    bool on = false, hover = false;
};

// A / B: the one you are on is bright; click either
class ABToggle : public juce::Component
{
public:
    explicit ABToggle (UiHost& h) : host (h) {}
    void paint (juce::Graphics& g) override
    {
        const int now = host.proc().abNow;
        g.setFont (mono (12.f, 400));
        g.setColour (now == 0 ? C::cream : C::quiet); g.drawText ("A", juce::Rectangle<float> (0.f, 0.f, 12.f, (float) getHeight()), juce::Justification::centred, false);
        g.setColour (C::quiet); g.drawText ("/", juce::Rectangle<float> (12.f, 0.f, 14.f, (float) getHeight()), juce::Justification::centred, false);
        g.setColour (now == 1 ? C::cream : C::quiet); g.drawText ("B", juce::Rectangle<float> (26.f, 0.f, 12.f, (float) getHeight()), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { host.showHelp ("A / B: keep two versions of the sound and flip between them to compare"); }
    void mouseUp (const juce::MouseEvent& e) override { host.proc().selectAB (e.position.x < 19.f ? 0 : 1); repaint(); }
    void tick() { if (host.proc().abNow != shown) { shown = host.proc().abNow; repaint(); } }
private:
    UiHost& host;
    int shown = -1;
};

class PresetButton : public juce::Component
{
public:
    PresetButton (UiHost& h, std::function<void()> click) : host (h), onClick (std::move (click)) {}
    void paint (juce::Graphics& g) override
    {
        auto& pr = host.proc();
        juce::String cat;
        if (pr.presetIndex >= 0 && pr.presetIndex < (int) pr.presets.size()) cat = pr.presets[(size_t) pr.presetIndex].category;
        const juce::String dot = cat.isEmpty() ? juce::String() : juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + cat;
        const float tw = juce::GlyphArrangement::getStringWidth (sans (14.f, 500), pr.presetName);
        const float cw = juce::GlyphArrangement::getStringWidth (sans (14.f, 400), dot);
        const float x0 = std::max (2.f, ((float) getWidth() - tw - cw) * 0.5f);
        g.setFont (sans (14.f, 500)); g.setColour (hover ? C::gold : C::cream);
        g.drawText (pr.presetName, juce::Rectangle<float> (x0, 0.f, tw + 2.f, (float) getHeight()), juce::Justification::centredLeft, true);
        g.setFont (sans (14.f, 400)); g.setColour (C::quiet);
        g.drawText (dot, juce::Rectangle<float> (x0 + tw + 1.f, 0.f, cw + 2.f, (float) getHeight()), juce::Justification::centredLeft, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); host.showHelp ("browse presets"); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick(); }
private:
    UiHost& host;
    std::function<void()> onClick;
    bool hover = false;
};

// a floating panel above everything; a click outside closes it
class Popover : public juce::Component
{
public:
    Popover() { setAlwaysOnTop (true); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (6.f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0.f, 6.f), 14.f);
        g.setColour (C::card); g.fillRoundedRectangle (r, 12.f);
        g.setColour (withA (C::sub, 0.18f)); g.drawRoundedRectangle (r.reduced (0.5f), 12.f, 1.f);
        for (const auto& hd : headings)
        {
            g.setFont (sans (12.f, 500)); g.setColour (C::cream);
            g.drawSingleLineText (hd.first, hd.second.x, hd.second.y + 10);
        }
        g.setFont (sans (10.5f, 400)); g.setColour (C::quiet);
        for (const auto& l : labels) g.drawText (l.first, l.second, juce::Justification::centredLeft, true);
    }
    std::vector<std::pair<juce::String, juce::Point<int>>> headings;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> labels;
    juce::OwnedArray<juce::Component> parts;
    template <typename T> T* add (T* c) { parts.add (c); addAndMakeVisible (c); return c; }
    std::function<void()> onTick;
};

// the cable from a source to where you drag it, and a new link drawn out once
class Overlay : public juce::Component
{
public:
    explicit Overlay (MajonezEditor& e) : ed (e) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        const double t = ed.clock;
        for (const auto& f : ed.linkFx)
        {
            const float a = (float) juce::jlimit (0.0, 1.0, (t - f.t) / 0.3);
            const float e = 1.f - (1.f - a) * (1.f - a) * (1.f - a);
            const float fade = (float) juce::jlimit (0.0, 1.0, 1.0 - (t - f.t - 0.3) / 0.25);
            juce::Path p;
            p.startNewSubPath (f.a);
            const auto m = f.a + (f.b - f.a) * e;
            p.quadraticTo ((f.a.x + m.x) * 0.5f, std::min (f.a.y, m.y) - 40.f * e, m.x, m.y);
            g.setColour (withA (f.c, 0.25f * fade)); g.strokePath (p, juce::PathStrokeType (5.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (withA (f.c, fade)); g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse (m.x - 3.f, m.y - 3.f, 6.f, 6.f);
        }
        if (ed.dropping)
        {
            // a file on its way in: what it would become, on either side of the window
            const float W = 1200.f, H = (float) ed.baseHeight();
            g.setColour (withA (C::win, 0.82f)); g.fillRect (0.f, 0.f, W, H);
            const bool only = ed.sampleEd != nullptr;                // (the recording's editor is open: that is what you want)
            for (int k = 0; k < (only ? 1 : 2); ++k)
            {
                const auto r = only ? juce::Rectangle<float> (24.f, 24.f, W - 48.f, H - 48.f) : juce::Rectangle<float> (24.f + (float) k * (W - 36.f) * 0.5f, 24.f, (W - 60.f) * 0.5f, H - 48.f);
                const auto c = sectionHue (k == 0 ? SSample : STimbre);
                const bool on = ed.dropSide == k;
                g.setColour (withA (c, on ? 0.16f : 0.04f)); g.fillRoundedRectangle (r, 18.f);
                g.setColour (withA (c, on ? 1.f : 0.35f)); g.drawRoundedRectangle (r.reduced (1.f), 18.f, on ? 2.f : 1.f);
                g.setFont (sans (24.f, 500)); g.setColour (on ? C::cream : C::sub);
                g.drawText (k == 0 ? "a sample" : "a wavetable", r.withTrimmedBottom (26.f), juce::Justification::centred, false);
                g.setFont (sans (13.f, 400)); g.setColour (on ? C::body : C::quiet);
                g.drawText (k == 0 ? "the recording itself: in keys, in grains, or its overtones" : "its cycles become the wave every node reads", r.withTrimmedTop (34.f), juce::Justification::centred, false);
            }
            return;
        }
        if (! ed.isDragAndDropActive()) return;
        const auto desc = ed.getCurrentDragDescription().toString();
        if (! desc.startsWith ("src:")) return;
        const int src = desc.substring (4).getIntValue();
        auto* chip = ed.dragSource.getComponent();
        if (chip == nullptr) return;
        const auto a = getLocalArea (chip, chip->getLocalBounds()).toFloat().getCentre();
        const auto m = getLocalPoint (nullptr, juce::Desktop::getMousePosition()).toFloat();
        juce::Path p;
        p.startNewSubPath (a);
        p.cubicTo (a.x, a.y - 80.f, m.x, m.y + 60.f, m.x, m.y);
        const auto col = srcColour (src);
        g.setColour (withA (col, 0.25f)); g.strokePath (p, juce::PathStrokeType (6.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (col); g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse (m.x - 4.f, m.y - 4.f, 8.f, 8.f);
    }
private:
    MajonezEditor& ed;
};
} // namespace ui

using namespace ui;

// ---------------------------------------------------------------- building the window
MajonezEditor::MajonezEditor (MajonezProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    defaultHelp = "point at anything: its colour tells you where it lives, what moves it, and which note it plays";
    help = defaultHelp;
    keyboardShown = settings->keyboard();
    colourBy = settings->colourBy();
    addAndMakeVisible (content);
    content.setBounds (0, 0, 1200, baseHeight());
    content.addAndMakeVisible (soundPage);
    content.addChildComponent (fxPageComp);
    for (auto* c : { &soundPage, &fxPageComp }) { c->setBounds (0, 0, 1200, 614); c->setInterceptsMouseClicks (false, true); }

    // the header: the name, two pages, the preset in the middle, the few buttons
    tabSound = std::make_unique<TextTab> (*this, "sound", "sound: the swarm, how it moves and what each node sounds like", [this] { setPage (false); });
    tabFx = std::make_unique<TextTab> (*this, "effects", "effects: the main chain and two sends, in any order you like", [this] { setPage (true); });
    content.addAndMakeVisible (*tabSound); content.addAndMakeVisible (*tabFx);
    tabSound->setBounds (150, 16, 46, 26); tabFx->setBounds (214, 16, 56, 26);
    prevB = std::make_unique<IconButton> (*this, iconLeft(), "previous preset", [this] {
        auto& pr = processor;
        if (pr.presets.empty()) return;
        pr.loadPreset ((pr.presetIndex - 1 + (int) pr.presets.size()) % (int) pr.presets.size());
    });
    nextB = std::make_unique<IconButton> (*this, iconRight(), "next preset", [this] {
        auto& pr = processor;
        if (pr.presets.empty()) return;
        pr.loadPreset ((pr.presetIndex + 1) % (int) pr.presets.size());
    });
    prevB->frame = nextB->frame = false;
    presetB = std::make_unique<PresetButton> (*this, [this] { openPresets(); });
    content.addAndMakeVisible (*prevB); content.addAndMakeVisible (*nextB); content.addAndMakeVisible (*presetB);
    prevB->setBounds (440, 14, 26, 28); presetB->setBounds (468, 14, 264, 28); nextB->setBounds (734, 14, 26, 28);
    undoB = std::make_unique<IconButton> (*this, iconUndo(), "undo (ctrl+z)", [this] { processor.undo(); });
    redoB = std::make_unique<IconButton> (*this, iconRedo(), "redo (ctrl+shift+z)", [this] { processor.redo(); });
    settingsB = std::make_unique<IconButton> (*this, iconGear(), "settings: voices, play mode, pitch bend, MPE, quality and window size", [this] { openSettings(); });
    undoB->frame = redoB->frame = settingsB->frame = false;
    content.addAndMakeVisible (*undoB); content.addAndMakeVisible (*redoB); content.addAndMakeVisible (*settingsB);
    undoB->setBounds (858, 15, 26, 26); redoB->setBounds (884, 15, 26, 26);
    // the one grid: everything that moves follows the song (a click), its feel and swing (the arrow)
    timeB = std::make_unique<Pill> (*this, "in time", [this] {
        const bool on = processor.value (P::InTime) < 0.5f;
        processor.setValue (P::InTime, on ? 1.f : 0.f);
        showHelp (on ? "in time: motion, spin, the LFOs, the sequencer and hits follow the song's grid. right-click one of them to keep it free"
                     : "free: everything runs at its own speed again (the rhythm lanes stay in time)");
    });
    timeB->setHelp ("in time: everything that moves follows the song's grid (motion, spin, the LFOs, the sequencer, hits). the arrow: feel and swing");
    timeMore = std::make_unique<Pill> (*this, juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")), [this] { openGrid(); });
    timeMore->setHelp ("the grid: its feel (straight, triplets, dotted), swing, and where hits land");
    content.addAndMakeVisible (*timeB); content.addAndMakeVisible (*timeMore);
    timeB->setBounds (776, 16, timeB->idealWidth(), 24);
    timeMore->setBounds (776 + timeB->idealWidth() + 2, 16, 22, 24);
    ab = std::make_unique<ABToggle> (*this);
    content.addAndMakeVisible (*ab);
    ab->setBounds (920, 15, 38, 26);
    settingsB->setBounds (966, 15, 26, 26);
    meter = std::make_unique<Meter> (*this);
    content.addAndMakeVisible (*meter);
    meter->setBounds (1006, 15, 172, 26);

    // the field, and the node lane under it
    field = std::make_unique<FieldView> (*this);
    soundPage.addAndMakeVisible (*field);
    field->setBounds (24, 64, 722, 420);
    field->onColourMode = [this] (int m) { colourBy = juce::jlimit (0, 2, m); settings->setColourBy (colourBy); };
    lane = std::make_unique<LaneEditor> (*this, true);
    lane->setSlim (true);
    soundPage.addAndMakeVisible (*lane);
    lane->setBounds (24, 494, 722, 68);
    lane->onSize = [this] { setBigLane (true); };
    bigLane = std::make_unique<LaneEditor> (*this, true);
    bigLane->setSlim (false);
    bigLane->onSize = [this] { setBigLane (false); };
    content.addChildComponent (*bigLane);
    rhythmEd = std::make_unique<RhythmEditor> (*this);
    rhythmEd->onClose = [this] { setRhythmEditor (false); };
    content.addChildComponent (*rhythmEd);
    // the seven sections
    sections = std::make_unique<Sections> (*this, *field);
    soundPage.addAndMakeVisible (*sections);
    sections->setBounds (774, 64, 402, 500);
    sections->onTouch = [this] (int prm) { const int t = nodeTargetOf (prm); if (t >= 0) { lane->setTarget (t); bigLane->setTarget (t); } };
    sections->onLoadTable = [this] (int which) { openTableBrowser (which); };
    sections->onLoadSample = [this] { loadSampleFile(); };
    sections->onEditSample = [this] { openSampleEditor(); };
    sections->onLanes = [this] { setRhythmEditor (! rhythmOpen); };
    sections->onLegato = [this] { openLegato(); };
    // the sources (on both pages: effects can be moved by them too), and the editor that opens over the field
    modStrip = std::make_unique<ModStrip> (*this);
    modStrip->setSlim (true);
    content.addAndMakeVisible (*modStrip);
    modStrip->setBounds (24, 574, 1152, 40);
    modEditor = std::make_unique<ModEditor> (*this);
    modEditor->onClose = [this] { selectSource (-1); };
    content.addChildComponent (*modEditor);
    placeModEditor();

    buildKeys();
    buildFx();
    overlay = std::make_unique<Overlay> (*this);
    content.addAndMakeVisible (*overlay);
    overlay->setBounds (0, 0, 1200, baseHeight());
    overlay->setAlwaysOnTop (true);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    // the size you last left any majonez window at (or this one's, the first time)
    setScale (settings->scale() > 0.f ? settings->scale() : processor.uiScale);
    setPage (false);
    startTimerHz (60);
}

MajonezEditor::~MajonezEditor() { stopTimer(); }

void MajonezEditor::dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&)
{
    dragSource = nullptr;
    if (overlay != nullptr) overlay->repaint();
}

void MajonezEditor::setScale (float s)
{
    s = juce::jlimit (0.75f, 2.f, s);
    processor.uiScale = s;
    if (auto* c = getConstrainer())
    {
        const double h = (double) baseHeight();
        c->setFixedAspectRatio (1200.0 / h);
        c->setSizeLimits (900, juce::roundToInt (h * 0.75), 2400, juce::roundToInt (h * 2.0));
    }
    setSize (juce::roundToInt (1200.f * s), juce::roundToInt ((float) baseHeight() * s));
}

void MajonezEditor::resized()
{
    // (a host can squeeze the window to nothing while it is minimized: that is no size to remember)
    if (getWidth() < 300) return;
    const float s = juce::jlimit (0.75f, 2.f, (float) getWidth() / 1200.f);
    content.setTransform (juce::AffineTransform::scale (s));
    processor.uiScale = s;
    settings->setScale (s);
}

// ---------------------------------------------------------------- how the window is drawn
void MajonezEditor::applyDrawing()
{
    // software: steady everywhere. The graphics card (Windows: Direct2D) is lighter on the processor, but some
    // hosts and drivers lose what it draws (a white window after the host is minimized)
    auto* peer = getPeer();
    if (peer == nullptr) return;
    const auto engines = peer->getAvailableRenderingEngines();
    if (engines.size() < 2) return;
    const bool wantSoft = settings->drawing() == 0;
    for (int i = 0; i < engines.size(); ++i)
    {
        const bool soft = engines[i].containsIgnoreCase ("software") || engines[i].containsIgnoreCase ("gdi");
        if (soft == wantSoft)
        {
            if (peer->getCurrentRenderingEngine() != i) peer->setCurrentRenderingEngine (i);
            return;
        }
    }
}

void MajonezEditor::setDrawing (int d)
{
    settings->setDrawing (d);
    applyDrawing();
    repaint();
}

// ---------------------------------------------------------------- the keyboard row
void MajonezEditor::setKeyboardShown (bool on)
{
    if (on == keyboardShown) return;
    keyboardShown = on;
    settings->setKeyboard (on);
    content.setSize (1200, baseHeight());
    overlay->setSize (1200, baseHeight());
    placeKeys();
    placeModEditor();
    placeBigLane();
    setScale (processor.uiScale);
    content.repaint();
}

void MajonezEditor::setBigLane (bool open)
{
    if (open == bigLaneOpen) return;
    if (open)
    {
        if (stripOpen) selectSource (-1);
        setRhythmEditor (false);
        if (fxPage) setPage (false);
        bigLane->setTarget (lane->target()); bigLane->setLayer (lane->layerNow());
    }
    else { lane->setTarget (bigLane->target()); lane->setLayer (bigLane->layerNow()); }
    bigLaneOpen = open;
    placeBigLane();
    placeKeys();
    if (open) { bigLane->toFront (false); overlay->toFront (false); }
    showHelp (open ? "the lane, bigger: draw each node exactly; shift-drag sets one node finely. smaller (or esc) puts it back" : juce::String());
}

void MajonezEditor::openTableBrowser (int which)
{
    if (tableBrowser != nullptr) { const bool same = tableBrowser->whichTable() == which; closeTableBrowser(); if (same) return; }
    closePopovers();
    closeSampleEditor();
    setBigLane (false);
    if (fxPage) setPage (false);
    tableBrowser = std::make_unique<TableBrowser> (*this, which);
    tableBrowser->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MajonezEditor> (this)] { if (safe != nullptr) safe->closeTableBrowser(); }); };
    tableBrowser->onFile = [this, which] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MajonezEditor> (this), which] { if (safe != nullptr) { safe->closeTableBrowser(); safe->loadTableFile (which); } }); };
    content.addAndMakeVisible (*tableBrowser);
    tableBrowser->setBounds (24, 64, 722, 500);
    tableBrowser->toFront (true);
    overlay->toFront (false);
    tableBrowser->grabKeyboardFocus();
    showHelp (juce::String (which == 1 ? "the second table" : "the tables") + ": choose one and it plays at once. up and down for the next, left and right for the next category, the star keeps a favourite");
}

void MajonezEditor::closeTableBrowser()
{
    if (tableBrowser == nullptr) return;
    tableBrowser.reset();
    showHelp ({});
    grabKeyboardFocus();
}

// ---------------------------------------------------------------- the recording
void MajonezEditor::openSampleEditor()
{
    if (sampleEd != nullptr) { closeSampleEditor(); return; }
    closePopovers();
    closeTableBrowser();
    if (fxPage) setPage (false);
    auto later = [this] (void (MajonezEditor::*f)()) {
        return [safe = juce::Component::SafePointer<MajonezEditor> (this), f] { juce::MessageManager::callAsync ([safe, f] { if (safe != nullptr) (safe.getComponent()->*f)(); }); };
    };
    sampleEd = std::make_unique<SampleEditor> (*this);
    sampleEd->onClose = later (&MajonezEditor::closeSampleEditor);
    sampleEd->onLoad = later (&MajonezEditor::loadSampleFile);
    sampleEd->onStep = [this] (int by) {
        processor.stepSample (by, [safe = juce::Component::SafePointer<MajonezEditor> (this)] (bool ok, const juce::String& err) { if (safe != nullptr) safe->sampleSaid (ok, err); });
    };
    sampleEd->onTouch = [this] (int prm) { const int t = nodeTargetOf (prm); if (t >= 0) { lane->setTarget (t); bigLane->setTarget (t); } };
    content.addAndMakeVisible (*sampleEd);
    sampleEd->setBounds (24, 64, 722, 420);              // (the lane stays in reach under it, and the keys)
    sampleEd->toFront (false);
    overlay->toFront (false);
    sampleEd->tick();
    showHelpIn ("the recording: play it while you set it. drag its handles; the wheel zooms", sectionHue (SSample));
}

void MajonezEditor::closeSampleEditor()
{
    if (sampleEd == nullptr) return;
    sampleEd.reset();
    showHelp ({});
}

void MajonezEditor::loadSampleFile()
{
    const juce::File last (processor.samplePath);
    const auto start = last.existsAsFile() ? last : (settings->sampleFolder().isNotEmpty() ? juce::File (settings->sampleFolder()) : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    chooser = std::make_unique<juce::FileChooser> ("a recording: a note, a drum, a voice, anything", start, "*.wav;*.wave;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    juce::Component::SafePointer<MajonezEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc) {
        if (safe == nullptr) return;
        const auto f = fc.getResult();
        if (f.existsAsFile()) safe->sampleChosen (f);
    });
}

void MajonezEditor::sampleChosen (const juce::File& f)
{
    settings->setSampleFolder (f.getParentDirectory().getFullPathName());
    sections->open (SSample);
    processor.chooseSample (f, [safe = juce::Component::SafePointer<MajonezEditor> (this)] (bool ok, const juce::String& err) { if (safe != nullptr) safe->sampleSaid (ok, err); });
}

void MajonezEditor::sampleSaid (bool ok, const juce::String& error)
{
    if (! ok) { showHelpIn (error, C::hot); return; }
    const auto s = processor.sample;
    if (s == nullptr) return;
    showHelpIn (s->name + ": " + (s->pitched ? "heard as " + noteText (juce::roundToInt (s->rootMidi)) + ", tuned to your keys" : juce::String ("no clear note, so C4 plays it as it was recorded"))
                + (s->loops ? ". it loops" : juce::String()) + ". it is kept with the sound", sectionHue (SSample));
}

void MajonezEditor::setRhythmEditor (bool open)
{
    if (open == rhythmOpen) return;
    if (open)
    {
        if (stripOpen) selectSource (-1);
        setBigLane (false);
        if (fxPage) setPage (false);
        rhythmEd->reload();
    }
    rhythmOpen = open;
    placeBigLane();
    placeKeys();
    if (open) { rhythmEd->toFront (false); overlay->toFront (false); }
    showHelp (open ? "the rhythm lanes: each lane hits a band of the swarm in time with the song. close (or esc) puts them away" : juce::String());
}

void MajonezEditor::placeBigLane()
{
    // (the rhythm lanes open in the same place)
    if (keyboardShown) rhythmEd->setBounds (24, 574, 1152, 170);
    else rhythmEd->setBounds (24, 494, 1152, 120);
    rhythmEd->setVisible (rhythmOpen);
    // in the keyboard's row and the sources' row above it; with the keyboard off, over the lane and the sources
    if (keyboardShown) bigLane->setBounds (24, 574, 1152, 170);
    else bigLane->setBounds (24, 494, 1152, 120);
    bigLane->setVisible (bigLaneOpen);
    modStrip->setVisible (! ((bigLaneOpen || rhythmOpen) && keyboardShown) || fxPage);
}

void MajonezEditor::placeKeys()
{
    // the keys hide while a source is open (its editor takes their place), and when you switch them off
    const bool show = keyboardShown && ! stripOpen && ! bigLaneOpen && ! rhythmOpen;
    for (juce::Component* c : { (juce::Component*) bendStrip.get(), (juce::Component*) wheelStrip.get(), (juce::Component*) keys.get(),
                                (juce::Component*) latchPill.get(), (juce::Component*) panicPill.get() })
        c->setVisible (show);
}

void MajonezEditor::buildKeys()
{
    bendStrip = std::make_unique<Strip> (*this, true);
    wheelStrip = std::make_unique<Strip> (*this, false);
    keys = std::make_unique<Keys> (*this);
    content.addAndMakeVisible (*bendStrip); content.addAndMakeVisible (*wheelStrip); content.addAndMakeVisible (*keys);
    bendStrip->setBounds (24, kKeysY, 16, kKeysH); wheelStrip->setBounds (44, kKeysY, 16, kKeysH);
    keys->setBounds (68, kKeysY, 1040, kKeysH);
    latchPill = std::make_unique<Pill> (*this, "latch", [this] { keys->latch = ! keys->latch; latchPill->setOn (keys->latch); });
    latchPill->setHelp ("latch: clicked notes stay on until you click them again");
    panicPill = std::make_unique<Pill> (*this, "panic", [this] { processor.engine.synth.panic(); processor.engine.rain.clearRequest.store (true); });
    panicPill->setHelp ("panic: stops every note and every tail");
    latchPill->setFontSize (10.f); panicPill->setFontSize (10.f);
    content.addAndMakeVisible (*latchPill); content.addAndMakeVisible (*panicPill);
    latchPill->setBounds (1118, kKeysY + 2, 58, 20); panicPill->setBounds (1118, kKeysY + 28, 58, 20);
    placeKeys();
}

void MajonezEditor::buildFx()
{
    routing = std::make_unique<RoutingView> (*this);
    fxPageComp.addAndMakeVisible (*routing);
    routing->setBounds (24, 64, 1152, 244);
    fxPanel = std::make_unique<FxPanel> (*this);
    fxPageComp.addAndMakeVisible (*fxPanel);
    fxPanel->setBounds (24, 316, 1152, 248);
    routing->onAdd = [this] (int chain, juce::Rectangle<int> a) { openAdd (chain, a.translated (24, 64)); };
    routing->onReplace = [this] (int slot, juce::Rectangle<int> a) { openAdd (chainOfSlot (slot), a.translated (24, 64), slot); };
    routing->onSavePreset = [this] (int slot) { routing->selected = slot; fxPanel->tick (slot); fxPanel->presets.saveAs (chimera::fxDisplayName (processor.slotType (slot))); };
    rainClear = std::make_unique<Pill> (*this, "clear", [this] { processor.engine.rain.clearRequest.store (true); });
    rainClear->setHelp ("clear: stops all rain at once");
    fxPageComp.addChildComponent (*rainClear);
    rainClear->setBounds (24 + 1152 - 190, 316 + 15, 52, 22);
}

void MajonezEditor::showPageForTests (bool fx, int slot)
{
    setPage (fx);
    routing->selected = slot;
}

void MajonezEditor::openPopoverForTests (int which)
{
    closePopovers();
    if (which == 0) openPresets();
    else if (which == 1) openSettings();
}

void MajonezEditor::setPage (bool effects)
{
    if (effects) { setBigLane (false); setRhythmEditor (false); closeTableBrowser(); closeSampleEditor(); }
    fxPage = effects;
    if (! fxPage) fxPanel->stopListening();             // (the open effect's picture stops listening)
    soundPage.setVisible (! fxPage);
    fxPageComp.setVisible (fxPage);
    tabSound->setOn (! fxPage); tabFx->setOn (fxPage);
    closePopovers();
    if (modEditor->isVisible()) modEditor->toFront (false);
    overlay->toFront (false);
    repaint();
}

void MajonezEditor::placeModEditor()
{
    // in the keyboard's row; with the keyboard off, over the lane and the sources row (never the field)
    const int y = keyboardShown ? kKeysY : 494;
    const float a = (float) juce::jlimit (0.0, 1.0, (clock - stripAt) / 0.2);
    const float e = 1.f - (1.f - a) * (1.f - a) * (1.f - a);
    const float shown = stripOpen ? e : 1.f - e;
    modEditor->setBounds (24, y + juce::roundToInt ((1.f - shown) * 18.f), 1152, kKeysH);
    modEditor->setAlpha (shown);
    modEditor->setVisible (shown > 0.01f);
}

// ---------------------------------------------------------------- a wavetable of your own
void MajonezEditor::loadTableFile (int which)
{
    const auto& mine = processor.userTablePaths[(size_t) which];
    auto start = mine.isNotEmpty() && ! mine.startsWith ("majonez:") ? juce::File (mine).getParentDirectory()
                                                       : (settings->tableFolder().isNotEmpty() ? juce::File (settings->tableFolder())
                                                                                                : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    chooser = std::make_unique<juce::FileChooser> ("a wavetable, a single cycle or any sound", start, "*.wav;*.wave;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    juce::Component::SafePointer<MajonezEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, which] (const juce::FileChooser& fc) {
        if (safe == nullptr) return;
        const auto f = fc.getResult();
        if (f.existsAsFile()) safe->tableLoaded (f, which);
    });
}

void MajonezEditor::tableLoaded (const juce::File& f, int which)
{
    juce::String err;
    if (processor.loadTable (f, err, which))
    {
        if (which == 1) processor.hearSecond();
        settings->setTableFolder (f.getParentDirectory().getFullPathName());
        sections->open (STimbre);
        const int n = processor.tableNow (which).frames();
        showHelpIn ((which == 1 ? "your second wavetable: " : "your wavetable: ") + processor.tableNow (which).name + ", " + juce::String (n) + (n == 1 ? " frame" : " frames")
                    + ". it is kept with the sound (and in presets you save)", sectionHue (STimbre));
    }
    else showHelpIn (err, C::hot);
}

bool MajonezEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files) if (MajonezProcessor::isAudioFile (juce::File (f))) return true;
    return false;
}

int MajonezEditor::dropSideAt (int x) const { return sampleEd != nullptr || x < getWidth() / 2 ? 0 : 1; }
void MajonezEditor::setDropping (bool on)
{
    dropping = on;
    overlay->toFront (false);
    overlay->repaint();
}

void MajonezEditor::fileDragEnter (const juce::StringArray&, int x, int)
{
    dropSide = dropSideAt (x);
    setDropping (true);
}

void MajonezEditor::fileDragMove (const juce::StringArray&, int x, int)
{
    const int s = dropSideAt (x);
    if (s != dropSide) { dropSide = s; overlay->repaint(); }
}

void MajonezEditor::filesDropped (const juce::StringArray& files, int x, int)
{
    setDropping (false);
    const int side = dropSideAt (x);
    for (const auto& f : files)
        if (MajonezProcessor::isAudioFile (juce::File (f))) { if (side == 0) sampleChosen (juce::File (f)); else tableLoaded (juce::File (f)); return; }
}

// ---------------------------------------------------------------- painting the frame
void MajonezEditor::paint (juce::Graphics& g) { g.fillAll (C::win); }

void MajonezEditor::paintContent (juce::Graphics& g)
{
    g.fillAll (C::win);
    grain (g, { 0.f, 0.f, 1200.f, (float) baseHeight() }, 0.3f);
    // the name
    g.setColour (C::gold); g.fillEllipse (24.f, 22.f, 12.f, 12.f);
    g.setFont (sans (18.f, 500)); g.setColour (C::cream);
    g.drawSingleLineText ("majonez", 45, 35);
    // the line that says what you are pointing at
    const float hy = (float) helpTop();
    g.setColour (C::line); g.fillRect (24.f, hy, 1152.f, 1.f);
    const float a = (float) juce::jlimit (0.0, 1.0, (clock - helpAt) / 0.12 * 0.8 + 0.2);
    g.setColour (withA (helpColour, a)); g.fillEllipse (24.f, hy + 14.f, 8.f, 8.f);
    g.setFont (sans (11.5f, 400));
    g.setColour (withA (help == defaultHelp ? C::quiet : C::body, a));
    g.drawText (help, juce::Rectangle<float> (40.f, hy + 8.f, 860.f, 20.f), juce::Justification::centredLeft, true);
    g.setFont (mono (11.f, 400)); g.setColour (C::quiet);
    const int q = processor.quality;
    g.drawText (juce::String ("quality ") + (q == 0 ? "eco" : (q == 2 ? "high" : "normal")) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + juce::String (processor.coresInUse())
                + (processor.coresInUse() == 1 ? " core" : " cores") + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + JucePlugin_VersionString,
                juce::Rectangle<float> (900.f, hy + 8.f, 276.f, 20.f), juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------- the host side of the widgets
void MajonezEditor::showHelpIn (const juce::String& s, juce::Colour c)
{
    const auto t = s.isEmpty() ? defaultHelp : s;
    if (t == help && c == helpColour) return;
    if (t != help) helpAt = clock;
    help = t;
    helpColour = s.isEmpty() ? C::sub : c;
    content.repaint (0, helpTop() + 2, 1200, 34);
}

void MajonezEditor::selectSource (int src)
{
    const bool was = stripOpen;
    selSource = src;
    if (src >= 0)
    {
        setBigLane (false);
        setRhythmEditor (false);
        modEditor->setSource (src);
        stripOpen = true;
        modEditor->toFront (false);
        overlay->toFront (false);
    }
    else stripOpen = false;
    if (stripOpen != was) stripAt = clock;
    placeModEditor();
    placeKeys();
    for (auto* k : sections->allBars()) k->repaint();
}

float MajonezEditor::sourceValue (int src) const
{
    auto& s = processor.engine.synth;
    const auto& v = synthView;
    const VoiceView* nv = v.newest >= 0 ? &v.voices[(size_t) v.newest] : nullptr;
    switch (src)
    {
        case Src::Field:
        {
            if (nv == nullptr || nv->nodes == 0) return 0.f;
            float m = 0.f;
            for (int i = 0; i < nv->nodes; ++i) m = std::max (m, nv->w[(size_t) i]);
            return m;
        }
        case Src::Hit:
        {
            if (nv == nullptr) return 0.f;
            float m = 0.f;
            for (int i = 0; i < nv->nodes; ++i) m = std::max (m, nv->hit[(size_t) i]);
            return m;
        }
        case Src::NodeX: case Src::NodeY: case Src::NodeRnd: return 0.f;
        case Src::Key: return nv != nullptr ? juce::jlimit (-1.f, 1.f, ((float) nv->note - 60.f) / 48.f) : 0.f;
        case Src::Vel: return nv != nullptr ? nv->vel : 0.f;
        case Src::Env2: return nv != nullptr ? nv->env2 : 0.f;
        case Src::Env3: return nv != nullptr ? nv->env3 : 0.f;
        case Src::Bend: return s.uiBend.load();
        case Src::Lift: case Src::NoteRnd: return 0.f;
        default: return s.uiSrc[(size_t) juce::jlimit (0, kSrcSlots - 1, src)].load();
    }
}


void MajonezEditor::linkDropped (int src, int param)
{
    const int i = processor.addLink (src, param);
    if (i < 0) return;
    // the new link drawn out once, from the source to the value it now moves
    if (auto* chip = dragSource.getComponent())
        for (auto* k : sections->allBars())
            if (k->getParam() == param && k->isShowing())
            {
                const auto a = content.getLocalArea (chip, chip->getLocalBounds()).toFloat().getCentre();
                const auto b = content.getLocalArea (k, k->getLocalBounds()).toFloat().getCentre();
                linkFx.push_back ({ a, b, srcColour (src), clock });
            }
    showHelpIn (juce::String (srcLabel (src)) + " now moves " + paramId (param) + ". its band on the bar shows how far; drag the value while the source is open to change it", srcColour (src));
    selectSource (src);
}

juce::Rectangle<int> MajonezEditor::anchorFor (juce::Component& c) { return content.getLocalArea (&c, c.getLocalBounds()); }

bool MajonezEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (k.getKeyCode() == juce::KeyPress::escapeKey) { closePopovers(); selectSource (-1); setBigLane (false); setRhythmEditor (false); closeTableBrowser(); closeSampleEditor(); return true; }
    if (mods.isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z'))
    {
        if (mods.isShiftDown()) processor.redo(); else processor.undo();
        return true;
    }
    if (mods.isCommandDown() && (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')) { processor.redo(); return true; }
    // the effects page: the selected effect
    if (fxPage)
    {
        const int s = routing->selected;
        const bool has = s >= 0 && s < kNumSlots && processor.slotType (s) != 0;
        const int kc = k.getKeyCode();
        if (has && (kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey) && ! mods.isAnyModifierKeyDown()) { routing->remove (s); return true; }
        if (mods.isCommandDown() && (kc == 'C' || kc == 'c') && has) { routing->copy (s); return true; }
        if (mods.isCommandDown() && (kc == 'V' || kc == 'v')) { routing->paste (has ? s : chainFirstSlot (0), has); return true; }
        if (mods.isCommandDown() && (kc == 'D' || kc == 'd') && has) { routing->duplicate (s); return true; }
    }
    return false;
}

// ---------------------------------------------------------------- every frame
void MajonezEditor::timerCallback()
{
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (lastTick == 0.0) lastTick = t;
    clock += testClock ? 1.0 / 60.0 : juce::jlimit (0.0, 0.1, t - lastTick);
    lastTick = t;
    processor.engine.synth.view.read (synthView);
    if (! fxPage)
    {
        field->highlight = bigLaneOpen && bigLane->hoverNode >= 0 ? bigLane->hoverNode : lane->hoverNode;
        field->tick();
        lane->tick();
        if (bigLaneOpen) bigLane->tick();
        sections->tick();
        if (sampleEd != nullptr) sampleEd->tick();
    }
    else
    {
        routing->tick();
        fxPanel->tick (routing->selected);
        rainClear->setVisible (processor.slotType (routing->selected) == chimera::FXRain);
    }
    modStrip->tick();
    if (modEditor->isVisible()) modEditor->tick();
    keys->tick(); bendStrip->tick(); wheelStrip->tick(); meter->tick(); ab->tick();
    timeB->setOn (processor.value (P::InTime) > 0.5f);
        undoB->dim = processor.canUndo() ? 1.f : 0.35f; redoB->dim = processor.canRedo() ? 1.f : 0.35f;
    undoB->repaint(); redoB->repaint();
    presetB->repaint();
    if (popover != nullptr && popover->onTick) popover->onTick();
    linkFx.erase (std::remove_if (linkFx.begin(), linkFx.end(), [this] (const LinkFx& f) { return clock - f.t > 0.6; }), linkFx.end());
    if (isDragAndDropActive() || ! linkFx.empty()) overlay->repaint();
    // MIDI learn: say what happened
    const int cc = processor.learnedCc.exchange (-1);
    if (cc >= 0) showHelp ("learned: MIDI CC " + juce::String (cc));
    const int lp = processor.learning.load();
    if (lp != lastLearn) { lastLearn = lp; if (lp >= 0) showHelp ("move a knob or fader on your MIDI controller to link it to " + paramId (lp)); }
    // the help line goes back to its hint after a while
    if (help != defaultHelp && clock - helpAt > 6.0 && ! isMouseOverOrDragging (true)) showHelp ({});
    if (clock - helpAt < 0.2) content.repaint (0, helpTop() + 2, 1200, 34);
    // the source editor sliding in or out
    if (clock - stripAt < 0.25) placeModEditor();
}

// ---------------------------------------------------------------- popovers
void MajonezEditor::closePopovers()
{
    if (popover == nullptr) return;
    // later: this is often called from inside one of its own buttons
    auto* raw = popover.release();
    content.removeChildComponent (raw);
    juce::MessageManager::callAsync ([raw] { delete raw; });
}

void MajonezEditor::openPresets()
{
    if (popover != nullptr) { closePopovers(); return; }
    processor.scanPresets();
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    // grouped by category
    std::vector<juce::String> cats;
    for (const auto& pi : processor.presets) if (std::find (cats.begin(), cats.end(), pi.category) == cats.end()) cats.push_back (pi.category);
    const int W = 440, colW = (W - 52) / 2;
    int colY[2] = { 18, 18 };
    for (const auto& c : cats)
    {
        const int col = colY[1] < colY[0] ? 1 : 0;
        const int x0 = 20 + col * (colW + 12);
        int y = colY[col];
        pp->headings.push_back ({ c, { x0, y } });
        y += 18;
        int x = x0;
        for (int i = 0; i < (int) processor.presets.size(); ++i)
        {
            const auto& pi = processor.presets[(size_t) i];
            if (pi.category != c) continue;
            auto* b = pp->add (new Pill (*this, pi.name, [this, i] { processor.loadPreset (i); closePopovers(); }));
            b->setHelp ("load " + pi.name);
            b->setOn (i == processor.presetIndex);
            const int w = std::min (colW, b->idealWidth());
            if (x > x0 && x + w > x0 + colW) { x = x0; y += 26; }
            b->setBounds (x, y, w, 22);
            x += w + 4;
        }
        colY[col] = y + 34;
    }
    int y = std::max (colY[0], colY[1]);
    // save, save as, init, folder
    auto* name = pp->add (new juce::TextEditor());
    name->setFont (sans (12.f, 500));
    name->setColour (juce::TextEditor::backgroundColourId, pal().wellC);
    name->setColour (juce::TextEditor::textColourId, pal().text);
    name->setColour (juce::TextEditor::outlineColourId, mute (0.3f));
    name->setTextToShowWhenEmpty ("name", pal().lab);
    name->setText (processor.presetName == "init" ? juce::String() : processor.presetName, false);
    name->setBounds (20, y, 170, 24);
    auto* save = pp->add (new Pill (*this, "save", [this, name] {
        const auto n = name->getText().trim();
        if (n.isEmpty()) { showHelp ("type a name first"); return; }
        if (processor.savePreset (n, "yours")) showHelp ("saved " + n + " in " + MajonezProcessor::presetDir().getFullPathName());
        else showHelp ("could not save it");
        closePopovers();
    }));
    save->setHelp ("save the sound as a preset of yours (Documents/majonez/Presets)");
    save->setBounds (196, y, 48, 24);
    auto* init = pp->add (new Pill (*this, "init", [this] { processor.loadPreset (0); closePopovers(); }));
    init->setHelp (MajonezProcessor::hasUserInit() ? "start from your init" : "start from a plain sound: one node, a saw, the filter open");
    init->setBounds (250, y, 42, 24);
    auto* folder = pp->add (new Pill (*this, "folder", [] { MajonezProcessor::presetDir().startAsProcess(); }));
    folder->setHelp ("open the folder your presets are in");
    folder->setBounds (298, y, 60, 24);
    y += 30;
    auto* mineInit = pp->add (new Pill (*this, "save as init", [this] {
        showHelp (processor.saveAsInit() ? "this sound is your init now: init and every new majonez start with it" : "could not save it");
        closePopovers();
    }));
    mineInit->setHelp ("make this sound your init: the init button and every new majonez start with it");
    mineInit->setBounds (20, y, 96, 24);
    if (MajonezProcessor::hasUserInit())
    {
        auto* plain = pp->add (new Pill (*this, "plain init", [this] {
            MajonezProcessor::clearUserInit();
            processor.loadPreset (0);
            showHelp ("back to the plain init");
            closePopovers();
        }));
        plain->setHelp ("forget your init: init goes back to the plain sound (one node, a saw, the filter open)");
        plain->setBounds (122, y, 80, 24);
    }
    y += 40;
    p->setBounds (600 - W / 2, 48, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}

void MajonezEditor::openLegato()
{
    if (popover != nullptr) { closePopovers(); return; }
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    const int W = 460;
    pp->headings.push_back ({ "poly legato", { 20, 18 } });
    int y = 40;
    // on or off (it is a way of playing), the presets, the style
    auto* on = pp->add (new Pill (*this, "on", [this] { processor.setValue (P::Mode, processor.value (P::Mode) > 2.5f ? 0.f : 3.f); }));
    on->setHelp ("poly legato on: chords, and each new note takes over from the nearest one you hold (off: back to poly)");
    on->setBounds (20, y, 40, 22);
    auto* presetsM = pp->add (new MenuPill (*this, [] { return juce::String ("presets"); },
        [] (juce::PopupMenu& m) {
            juce::String group;
            int i = 0;
            for (const auto& lp : legatoPresets())
            {
                if (lp.group != group) { group = lp.group; m.addSectionHeader (group); }
                m.addItem (++i, lp.name);
            }
        },
        [this] (int r) {
            const auto& all = legatoPresets();
            if (r < 1 || r > (int) all.size()) return;
            const auto& lp = all[(size_t) (r - 1)];
            for (int prm : legatoParams()) processor.setValue (prm, synthParam (prm).def);
            for (const auto& kv : lp.values) processor.setValue (kv.first, kv.second);
            if (processor.value (P::Mode) < 2.5f) processor.setValue (P::Mode, 3.f);
            showHelp ("poly legato: " + lp.name + ". " + lp.help);
        }));
    presetsM->setHelp ("presets: majonez's own for synths and pads, and the SIPS legato script's for orchestral lines (they bend)");
    presetsM->setBounds (66, y, std::max (80, presetsM->idealWidth()), 22);
    auto* style = pp->add (new ChoicePills (*this, P::LegStyle, { "glide", "bend" },
        { "glide: the new note starts at the old one's pitch and slides to its own", "bend: the new note starts near its own pitch, the old one bends toward it" }));
    style->setBounds (W - 20 - style->idealWidth(), y, style->idealWidth(), 22);
    y += 34;
    // two columns of bars, as in the sections
    const int colW = (W - 40 - 10) / 2;
    int i = 0;
    for (int prm : { P::LegTime, P::LegXfade, P::LegBend, P::LegSlope, P::LegWindow, P::LegRange, P::LegRelFade, P::LegAtkFade, P::LegNode })
    {
        auto* k = pp->add (new Knob (*this, prm, 30.f));
        k->setBar (C::gold);
        k->setBounds (20 + (i % 2) * (colW + 10), y + (i / 2) * Knob::kBarH, colW, Knob::kBarH);
        ++i;
    }
    y += ((i + 1) / 2) * Knob::kBarH + 10;
    pp->labels.push_back ({ "each new note takes over from the nearest one held (or let go within the window);", { 20, y, W - 40, 15 } });
    pp->labels.push_back ({ "a note you keep holding past the window stays, as a chord", { 20, y + 15, W - 40, 15 } });
    y += 38;
    auto* close = pp->add (new Pill (*this, "close", [this] { closePopovers(); }));
    close->setBounds (W - 76, y, 56, 22);
    y += 36;
    pp->onTick = [pp, on, this] {
        on->setOn (processor.value (P::Mode) > 2.5f);
        for (auto* c : pp->parts) { if (auto* k = dynamic_cast<Knob*> (c)) k->tick(); if (auto* cp = dynamic_cast<ChoicePills*> (c)) cp->tick(); }
    };
    p->setBounds (1200 - 24 - W, 48, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}

int MajonezEditor::barParamForTests (int base) const
{
    for (auto* k : sections->allBars()) { k->tick(); if (k->getParam() == base || k->getParam() == gridParamOf (base)) return k->getParam(); }
    return -1;
}

// the one grid: in time, the feel and swing, where hits land, and what follows it
void MajonezEditor::openGrid()
{
    if (popover != nullptr) { closePopovers(); return; }
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    const int W = 360;
    pp->headings.push_back ({ "in time", { 20, 18 } });
    int y = 40;
    auto* on = pp->add (new Pill (*this, "on", [this] { processor.setValue (P::InTime, processor.value (P::InTime) > 0.5f ? 0.f : 1.f); }));
    on->setHelp ("in time: motion, spin, the LFOs, the sequencer and hits follow the song's grid");
    on->setBounds (20, y, 40, 22);
    auto* feel = pp->add (new ChoicePills (*this, P::Feel, { "straight", "triplet", "dotted" },
        { "straight: steps of 1/4, 1/8, 1/16...", "triplet: three steps where there were two", "dotted: each step half as long again" }));
    feel->setBounds (W - 20 - feel->idealWidth(), y, feel->idealWidth(), 22);
    y += 34;
    const int colW = (W - 40 - 10) / 2;
    auto* sw = pp->add (new Knob (*this, P::Swing, 30.f));
    sw->setBar (C::gold);
    sw->setBounds (20, y, colW, Knob::kBarH);
    auto* hits = pp->add (new Knob (*this, P::HitsGrid, 30.f));
    hits->setBar (C::gold);
    hits->setBounds (30 + colW, y, colW, Knob::kBarH);
    y += Knob::kBarH + 10;
    // what follows the grid now, and what is kept free
    const juce::Rectangle<int> follows (20, y, W - 40, 15), kept (20, y + 15, W - 40, 15);
    pp->labels.push_back ({ {}, follows });
    pp->labels.push_back ({ {}, kept });
    y += 36;
    pp->labels.push_back ({ "a control kept free (right-click it) runs at its own speed.", { 20, y, W - 40, 15 } });
    pp->labels.push_back ({ "the rhythm lanes are always in time; swing moves them too", { 20, y + 15, W - 40, 15 } });
    y += 38;
    auto* close = pp->add (new Pill (*this, "close", [this] { closePopovers(); }));
    close->setBounds (W - 76, y, 56, 22);
    y += 36;
    pp->onTick = [pp, on, this] {
        const bool inTime = processor.value (P::InTime) > 0.5f;
        on->setOn (inTime);
        juce::StringArray f, k;
        const std::pair<int, const char*> ctl[] = { { P::Speed, "motion" }, { P::Spin, "spin" }, { P::Trig, "hits" }, { P::L1Rate, "lfo 1" },
                                                    { P::L2Rate, "lfo 2" }, { P::L3Rate, "lfo 3" }, { P::SeqRate, "sequencer" } };
        for (const auto& c : ctl) (processor.value (freeParamOf (c.first)) > 0.5f ? k : f).add (c.second);
        const auto a = inTime ? "follow the grid: " + (f.isEmpty() ? juce::String ("nothing") : f.joinIntoString (", "))
                              : juce::String ("off: everything runs at its own speed");
        const auto b = inTime ? "kept free: " + (k.isEmpty() ? juce::String ("nothing") : k.joinIntoString (", ")) : juce::String();
        if (pp->labels[0].first != a || pp->labels[1].first != b) { pp->labels[0].first = a; pp->labels[1].first = b; pp->repaint(); }
        for (auto* c : pp->parts) { if (auto* kn = dynamic_cast<Knob*> (c)) kn->tick(); if (auto* cp = dynamic_cast<ChoicePills*> (c)) cp->tick(); }
    };
    pp->onTick();
    p->setBounds (juce::jmin (1200 - 24 - W, 776 - 40), 48, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}

void MajonezEditor::openSettings()
{
    if (popover != nullptr) { closePopovers(); return; }
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    const int W = 340;
    pp->headings.push_back ({ "settings", { 20, 18 } });
    int y = 40;
    auto row = [&] (const juce::String& label, juce::StringArray opts, std::function<int()> cur, std::function<void (int)> pick, const juce::String& hlp) {
        pp->labels.push_back ({ label, { 20, y, 76, 22 } });
        int x = 98;
        std::vector<Pill*> group;
        for (int i = 0; i < opts.size(); ++i)
        {
            auto* b = pp->add (new Pill (*this, opts[i], {}));
            b->setHelp (hlp);
            const int w = b->idealWidth();
            if (x + w > W - 16) { x = 98; y += 25; }
            b->setBounds (x, y, w, 22);
            x += w + 3;
            group.push_back (b);
        }
        for (int i = 0; i < (int) group.size(); ++i) group[(size_t) i]->onClick = [pick, i] { pick (i); };
        auto refresh = [group, cur] { const int c = cur(); for (int i = 0; i < (int) group.size(); ++i) group[(size_t) i]->setOn (i == c); };
        refresh();
        y += 30;
        return refresh;
    };
    std::vector<std::function<void()>> refreshers;
    // (how notes play, voices to glide to poly legato, has its own section now: play)
    const int bends[] = { 2, 7, 12, 24 };
    refreshers.push_back (row ("pitch bend", { "2", "7", "12", "24" },
        [this, bends] { const int v = (int) processor.value (P::BendRange); for (int i = 0; i < 4; ++i) if (bends[i] == v) return i; return -1; },
        [this, bends] (int i) { processor.setValue (P::BendRange, (float) bends[i]); }, synthParam (P::BendRange).help));
    refreshers.push_back (row ("mpe", { "off", "on" }, [this] { return processor.value (P::Mpe) > 0.5f ? 1 : 0; },
        [this] (int i) { processor.setValue (P::Mpe, (float) i); }, synthParam (P::Mpe).help));
    refreshers.push_back (row ("quality", { "eco", "normal", "high" }, [this] { return processor.quality; },
        [this] (int i) { processor.setQuality (i); }, "quality: eco caps the swarm at 16 nodes; high runs the nodes at twice the sample rate (cleaner highs, twice the work). bounces always use high"));
    const int coreOpts[] = { 0, 1, 2, 4, 8 };
    refreshers.push_back (row ("cores", { "auto", "1", "2", "4", "8" },
        [this, coreOpts] { for (int i = 0; i < 5; ++i) if (coreOpts[i] == processor.cores) return i; return -1; },
        [this, coreOpts] (int i) { processor.setCores (coreOpts[i]); },
        "cores: how many of your computer's cores play the voices at once. auto uses all but one. if your DAW already spreads tracks over cores and you run many copies of majonez, try 1 or 2"));
    refreshers.push_back (row ("keyboard", { "shown", "hidden" }, [this] { return keyboardShown ? 0 : 1; },
        [this] (int i) { juce::MessageManager::callAsync ([this, i] { closePopovers(); setKeyboardShown (i == 0); }); },
        "keyboard: show the keys under the sources, or hide them for a smaller window (remembered for every copy of majonez)"));
    refreshers.push_back (row ("drawing", { "steady", "graphics card" }, [this] { return settings->drawing(); },
        [this] (int i) { setDrawing (i); },
        "drawing: steady draws the window in software, which works everywhere. graphics card is lighter on your processor, but some hosts lose the picture (a white window after you minimize)"));
    const float scales[] = { 0.75f, 1.f, 1.25f, 1.5f, 2.f };
    refreshers.push_back (row ("window", { "75%", "100%", "125%", "150%", "200%" },
        [this, scales] { for (int i = 0; i < 5; ++i) if (std::abs (scales[i] - processor.uiScale) < 0.02f) return i; return -1; },
        [this, scales] (int i) { juce::MessageManager::callAsync ([this, s = scales[i]] { setScale (s); }); }, "window: how big majonez is (you can also drag its corner)"));
    int x = 20;
    for (int prm : { P::VelSens, P::Master })
    {
        auto* k = pp->add (new Knob (*this, prm, 30.f));
        k->setBounds (x, y, k->cellWidth(), k->cellHeight());
        x += k->cellWidth() + 8;
    }
    auto* lim = pp->add (new ChoicePills (*this, P::Limiter, { "limiter off", "limiter on" }, { "no limiter at the end", "the limiter catches peaks at the very end" }));
    lim->setBounds (x + 6, y + 18, lim->idealWidth(), 22);
    y += 70;
    auto* close = pp->add (new Pill (*this, "close", [this] { closePopovers(); }));
    close->setBounds (W - 76, y, 56, 22);
    y += 36;
    pp->onTick = [refreshers, pp] {
        for (auto& r : refreshers) r();
        for (auto* c : pp->parts) { if (auto* k = dynamic_cast<Knob*> (c)) k->tick(); if (auto* cp = dynamic_cast<ChoicePills*> (c)) cp->tick(); }
    };
    p->setBounds (1200 - 24 - W, 48, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}

void MajonezEditor::openAdd (int chain, juce::Rectangle<int> anchor, int replaceSlot)
{
    closePopovers();
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    const int W = 380;
    pp->headings.push_back ({ replaceSlot >= 0 ? "replace " + chimera::fxDisplayName (processor.slotType (replaceSlot)) + " with"
                                               : juce::String ("add to ") + (chain == 0 ? "the main chain" : (chain == 1 ? "send A" : "send B")), { 20, 18 } });
    auto* close = pp->add (new Pill (*this, "close", [this] { closePopovers(); }));
    close->setBounds (W - 76, 12, 56, 22);
    int y = 44;
    auto group = [&] (const juce::String& title, std::initializer_list<int> types) {
        pp->labels.push_back ({ title, { 20, y, 200, 14 } });
        y += 18;
        int x = 20;
        for (int t : types)
        {
            if (t == chimera::FXRain && processor.rainSlot() >= 0 && processor.rainSlot() != replaceSlot) continue;
            auto* b = pp->add (new Pill (*this, chimera::fxShortName (t), [this, chain, t, replaceSlot] {
                const int first = chainFirstSlot (chain);
                if (replaceSlot >= 0)
                {
                    processor.replaceSlot (replaceSlot, t);
                    routing->selected = t == chimera::FXRain ? first : replaceSlot;
                    closePopovers();
                    return;
                }
                int slot = -1;
                for (int k = 0; k < chainSlots (chain); ++k) if (processor.slotType (first + k) == 0) { slot = first + k; break; }
                if (slot < 0) { showHelp ("this chain is full"); closePopovers(); return; }
                processor.setSlotType (slot, t);
                routing->selected = t == chimera::FXRain ? first : slot;
                closePopovers();
            }, t == chimera::FXRain ? Pill::Cyan : (chimera::fxTypeCategory (t) == chimera::FXCatGear ? Pill::Amber : Pill::Gold)));
            b->setHelp (chimera::fxDisplayName (t) + ": " + chimera::fxTypeHelp (t));
            const int w = b->idealWidth();
            if (x + w > W - 20) { x = 20; y += 26; }
            b->setBounds (x, y, w, 22);
            x += w + 4;
        }
        y += 34;
    };
    group ("majonez's own", { chimera::FXRain, chimera::FXSala });
    group ("classic", { chimera::FXAmbient, chimera::FXSpring, chimera::FXTape, chimera::FXChorus, chimera::FXStereo, chimera::FXIR,
                        chimera::FXComp, chimera::FXDrive, chimera::FXDelay, chimera::FXEq, chimera::FXLoFi, chimera::FXRing, chimera::FXGlitch });
    group ("real(ish) gear", { chimera::FXSwamp, chimera::FXOver, chimera::FXJurand, chimera::FXGon, chimera::FXKorale, chimera::FXWymiar });
    const int x = juce::jlimit (24, 1200 - 24 - W, anchor.getX() - 20);
    const int yy = juce::jlimit (48, baseHeight() - y - 10, anchor.getBottom() + 6);
    p->setBounds (x, yy, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}
} // namespace mz
