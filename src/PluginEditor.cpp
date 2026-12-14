#include "PluginEditor.h"
#include "fx/FXTypes.h"

namespace mz
{
namespace ui
{
// ---------------------------------------------------------------- small parts of the window
class NodesBox : public juce::Component
{
public:
    explicit NodesBox (UiHost& h) : host (h) {}
    void paint (juce::Graphics& g) override
    {
        const auto& Pl = pal();
        well (g, getLocalBounds().toFloat().reduced (0.5f), 8.f);
        g.setFont (mono (10.f, 500)); g.setColour (Pl.text);
        g.drawText (juce::String ((int) host.proc().value (P::Nodes)) + " nodes", getLocalBounds(), juce::Justification::centred, false);
    }
    void mouseEnter (const juce::MouseEvent&) override { host.showHelp (synthParam (P::Nodes).help + ". drag up or down"); }
    void mouseDown (const juce::MouseEvent&) override { start = (int) host.proc().value (P::Nodes); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int v = juce::jlimit (1, kMaxNodes, start - e.getDistanceFromDragStartY() / 4);
        if (v != (int) host.proc().value (P::Nodes)) { host.proc().setValue (P::Nodes, (float) v); repaint(); }
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        const int v = juce::jlimit (1, kMaxNodes, (int) host.proc().value (P::Nodes) + (w.deltaY > 0 ? 1 : -1));
        host.proc().setValue (P::Nodes, (float) v); repaint();
    }
    void tick() { const int v = (int) host.proc().value (P::Nodes); if (v != shown) { shown = v; repaint(); } }
private:
    UiHost& host;
    int start = 32, shown = -1;
};

class PresetButton : public juce::Component
{
public:
    PresetButton (UiHost& h, std::function<void()> click) : host (h), onClick (std::move (click)) {}
    void paint (juce::Graphics& g) override
    {
        const auto& Pl = pal();
        auto& pr = host.proc();
        juce::String cat;
        if (pr.presetIndex >= 0 && pr.presetIndex < (int) pr.presets.size()) cat = pr.presets[(size_t) pr.presetIndex].category;
        g.setFont (sans (13.f, 500)); g.setColour (hover ? Pl.gold : Pl.text);
        const float tw = juce::GlyphArrangement::getStringWidth (sans (13.f, 500), pr.presetName);
        const float total = tw + 8.f + juce::GlyphArrangement::getStringWidth (sans (10.f, 500), cat);
        const float x0 = std::max (4.f, ((float) getWidth() - total) * 0.5f);
        g.drawText (pr.presetName, juce::Rectangle<float> (x0, 0.f, tw + 2.f, (float) getHeight()), juce::Justification::centredLeft, true);
        g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
        g.drawText (cat, juce::Rectangle<float> (x0 + tw + 8.f, 1.f, 120.f, (float) getHeight()), juce::Justification::centredLeft, false);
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
        const auto& Pl = pal();
        const auto r = getLocalBounds().toFloat().reduced (6.f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (r.translated (0.f, 6.f), 16.f);
        g.setColour (Pl.pop); g.fillRoundedRectangle (r, 14.f);
        g.setColour (withA (Pl.gold, 0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 14.f, 1.f);
        for (const auto& hd : headings) heading (g, hd.first, (float) hd.second.x, (float) hd.second.y);
        g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
        for (const auto& l : labels) g.drawText (l.first, l.second, juce::Justification::centredLeft, true);
    }
    std::vector<std::pair<juce::String, juce::Point<int>>> headings;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> labels;
    juce::OwnedArray<juce::Component> parts;
    template <typename T> T* add (T* c) { parts.add (c); addAndMakeVisible (c); return c; }
    std::function<void()> onTick;
};

// the cable from a source to where you drag it
class Overlay : public juce::Component
{
public:
    explicit Overlay (MajonezEditor& e) : ed (e) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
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
    defaultHelp = "hover anything to learn what it does. drag a source from the bottom strip onto any knob to link it";
    help = defaultHelp;
    addAndMakeVisible (content);
    content.setBounds (0, 0, 1200, 740);
    content.addAndMakeVisible (soundPage);
    content.addChildComponent (fxPageComp);
    content.addChildComponent (compactPage);
    for (auto* c : { &soundPage, &fxPageComp, &compactPage }) { c->setBounds (0, 0, 1200, 740); c->setInterceptsMouseClicks (false, true); }
    for (auto* c : { &soundRight, &nodesRight, &rowMotion, &rowForces })
    {
        soundPage.addChildComponent (*c);
        c->setBounds (0, 0, 1200, 740);
        c->setInterceptsMouseClicks (false, true);
    }
    soundRight.setVisible (true); rowMotion.setVisible (true);

    // header
    tabSound = std::make_unique<Pill> (*this, "sound", [this] { setPage (0); });
    tabSound->setHelp ("sound: the swarm, how it moves and what each node sounds like");
    tabNodes = std::make_unique<Pill> (*this, "nodes", [this] { setPage (1); });
    tabNodes->setHelp ("nodes: the node lane (every node's own value of a control, drawn by hand) and each node's pitch and place");
    tabFx = std::make_unique<Pill> (*this, "effects", [this] { setPage (2); });
    tabFx->setHelp ("effects: the main chain and two sends, in any order you like");
    tabSound->setFontSize (12.f); tabNodes->setFontSize (12.f); tabFx->setFontSize (12.f);
    content.addAndMakeVisible (*tabSound); content.addAndMakeVisible (*tabNodes); content.addAndMakeVisible (*tabFx);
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
    prevB->setBounds (440, 14, 24, 30); presetB->setBounds (466, 14, 270, 30); nextB->setBounds (738, 14, 24, 30);
    undoB = std::make_unique<IconButton> (*this, iconUndo(), "undo (ctrl+z)", [this] { processor.undo(); });
    redoB = std::make_unique<IconButton> (*this, iconRedo(), "redo (ctrl+shift+z)", [this] { processor.redo(); });
    settingsB = std::make_unique<IconButton> (*this, iconGear(), "settings: voices, play mode, pitch bend, MPE, quality and window size", [this] { openSettings(); });
    content.addAndMakeVisible (*undoB); content.addAndMakeVisible (*redoB); content.addAndMakeVisible (*settingsB);
    undoB->setBounds (906, 14, 30, 30); redoB->setBounds (942, 14, 30, 30);
    pickA = std::make_unique<Pill> (*this, "A", [this] { processor.selectAB (0); });
    pickB = std::make_unique<Pill> (*this, "B", [this] { processor.selectAB (1); });
    pickA->setHelp ("A / B: keep two versions of the sound and flip between them to compare");
    pickB->setHelp ("A / B: keep two versions of the sound and flip between them to compare");
    content.addAndMakeVisible (*pickA); content.addAndMakeVisible (*pickB);
    pickA->setBounds (982, 16, 26, 26); pickB->setBounds (1010, 16, 26, 26);
    settingsB->setBounds (1044, 14, 30, 30);
    meter = std::make_unique<Meter> (*this);
    content.addAndMakeVisible (*meter);
    meter->setBounds (1082, 14, 104, 30);

    buildSound();
    buildNodes();
    buildCompact();
    buildKeys();
    buildFx();
    overlay = std::make_unique<Overlay> (*this);
    content.addAndMakeVisible (*overlay);
    overlay->setBounds (0, 0, 1200, 740);
    overlay->setAlwaysOnTop (true);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    if (auto* c = getConstrainer()) { c->setFixedAspectRatio (1200.0 / 740.0); c->setSizeLimits (900, 555, 2400, 1480); }
    setScale (processor.uiScale);
    setLayout (processor.compactLayout);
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
    setSize (juce::roundToInt (1200.f * s), juce::roundToInt (740.f * s));
}

void MajonezEditor::resized()
{
    const float s = (float) getWidth() / 1200.f;
    content.setTransform (juce::AffineTransform::scale (s));
    processor.uiScale = s;
}

Knob* MajonezEditor::knob (int param, float size, int x, int y, juce::Component& parent, const juce::String& label, int cell)
{
    auto* k = knobs.add (new Knob (*this, param, size, label));
    if (cell > 0) k->setCell (cell);
    k->setBounds (x, y, k->cellWidth(), k->cellHeight());
    parent.addAndMakeVisible (k);
    return k;
}

MenuCell* MajonezEditor::menuCell (int param, float size, int x, int y, int w, juce::Component& parent, const juce::String& label)
{
    auto* m = menus.add (new MenuCell (*this, param, size, label));
    m->setBounds (x, y, w, m->cellHeight());
    parent.addAndMakeVisible (m);
    return m;
}

void MajonezEditor::buildSound()
{
    auto& sp = soundPage;
    auto& sr = soundRight;
    // the field
    field = std::make_unique<FieldView> (*this);
    sp.addAndMakeVisible (*field);
    field->setBounds (16, 98, 568, 330);
    nodesBox = std::make_unique<NodesBox> (*this);
    sp.addAndMakeVisible (*nodesBox);
    nodesBox->setBounds (440, 70, 70, 20);
    seedPill = std::make_unique<Pill> (*this, "seed", [this] { processor.setValue (P::SeedLock, processor.value (P::SeedLock) > 0.5f ? 0.f : 1.f); });
    seedPill->setHelp ("seed: lock it and the swarm moves the same way every time a note starts, so a bounce sounds like what you heard");
    sp.addAndMakeVisible (*seedPill);
    seedPill->setBounds (516, 69, 56, 22);
    // the controls under the field: shape and motion, or forces and the trigger's grid
    const int ky = 456;
    int x = 30;
    for (int p : { P::Shape, P::Scale, P::Spin, P::Warp }) { knob (p, 32.f, x, ky, rowMotion, {}, 44); x += 44; }
    x = 214;
    for (int p : { P::Speed, P::Chaos, P::Impact }) { knob (p, 32.f, x, ky, rowMotion, {}, 44); x += 44; }
    knobs.getLast()->setHelp (synthParam (P::Impact).help);
    x = 354;
    for (int p : { P::Reach, P::Focus }) { knob (p, 32.f, x, ky, rowMotion, {}, 44); x += 44; }
    trigPill = std::make_unique<Pill> (*this, "off", [this] { processor.setValue (P::Trig, processor.value (P::Trig) > 0.5f ? 0.f : 1.f); });
    trigPill->setHelp ("trigger: when on, a node only sounds as it crosses the ring, so the swarm plays itself like a sequencer");
    rowMotion.addAndMakeVisible (*trigPill);
    trigPill->setBounds (448, ky + 6, 42, 22);
    knob (P::Ring, 32.f, 494, ky, rowMotion, {}, 44);
    // forces
    menuCell (P::Path, 32.f, 30, ky, 84, rowForces);
    x = 124;
    for (int p : { P::Orbit, P::Scatter, P::Gravity, P::Repel, P::Strobe }) { knob (p, 32.f, x, ky, rowForces, {}, 44); x += 44; }
    trigPill2 = std::make_unique<Pill> (*this, "off", [this] { processor.setValue (P::Trig, processor.value (P::Trig) > 0.5f ? 0.f : 1.f); });
    trigPill2->setHelp ("trigger: when on, a node only sounds as it crosses the ring, so the swarm plays itself like a sequencer");
    rowForces.addAndMakeVisible (*trigPill2);
    trigPill2->setBounds (360, ky + 6, 42, 22);
    menuCell (P::TrigSync, 32.f, 408, ky, 72, rowForces, "sync");
    knob (P::Ring, 32.f, 486, ky, rowForces, {}, 44);
    // which of the two rows: a pill at the end of the headings
    rowMotionP = std::make_unique<Pill> (*this, juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xb9 motion")), [this] { setFieldRow (0); });
    rowMotionP->setHelp ("back to the Boundary, motion, the Observer and the trigger");
    rowForcesP = std::make_unique<Pill> (*this, juce::String (juce::CharPointer_UTF8 ("forces \xe2\x80\xba")), [this] { setFieldRow (1); });
    rowForcesP->setHelp ("forces: the path the nodes take, what pushes and pulls them, stop-frame motion, and the trigger in time with the song");
    for (auto* p : { rowMotionP.get(), rowForcesP.get() }) { p->setFontSize (9.5f); sp.addAndMakeVisible (*p); p->setBounds (514, 431, 62, 18); }
    rowMotionP->setVisible (false);
    for (auto* k : knobs) { if (k->getParam() == P::Speed) k->setHelp (synthParam (P::Speed).help + ". right-click to lock it to the song's tempo"); if (k->getParam() == P::Spin) k->setHelp (synthParam (P::Spin).help + ". right-click to lock it to the song's tempo"); }

    // timbre
    timbre = std::make_unique<TimbreView> (*this, "the wavetable: 18 shapes from sine to fracture. gold is the wave you set; amber lines are what nodes read when position is linked to the field");
    sr.addAndMakeVisible (*timbre);
    timbre->setBounds (606, 92, 286, 110);
    knob (P::Position, 46.f, 898, 108, sr, {}, 72);
    // pitch
    auto* snap = choices.add (new ChoicePills (*this, P::Snap, { "free", "harm", "scale" },
        { "free: nodes drift to any pitch", "harmonic: nodes jump only to octaves and fifths", "scale: nodes stay on a scale (click the name in the picture to pick it)" }));
    sr.addAndMakeVisible (snap);
    snap->setBounds (1184 - 10 - snap->idealWidth(), 67, snap->idealWidth(), 20);
    pitch = std::make_unique<PitchView> (*this, "each dot is a node's pitch around the note you play. the faint lines are where they snap");
    sr.addAndMakeVisible (*pitch);
    pitch->setBounds (998, 94, 172, 48);
    x = 992;
    for (int p : { P::Spread, P::Tune, P::Octave, P::Fine }) { knob (p, 28.f, x, 150, sr, {}, 44); x += 46; }
    // fm, network, fold
    fm = std::make_unique<FmView> (*this, "fm: the bars are the overtones it adds. more amount, more bars");
    sr.addAndMakeVisible (*fm); fm->setBounds (606, 256, 161, 50);
    knob (P::Fm, 30.f, 606, 314, sr, "amount"); knob (P::Ratio, 30.f, 658, 314, sr);
    net = std::make_unique<NetView> (*this, "network: every node reaches into its nearest neighbour. the pulses show how hard");
    sr.addAndMakeVisible (*net); net->setBounds (803, 256, 161, 50);
    knob (P::Net, 30.f, 803, 314, sr, "amount");
    auto* nm = choices.add (new ChoicePills (*this, P::NetMode, { "fm", "ring", "drive" },
        { "fm: each node bends its neighbour's pitch", "ring: each node multiplies with its neighbour", "drive: each node pushes its neighbour into saturation" }));
    sr.addAndMakeVisible (nm); nm->setBounds (857, 322, nm->idealWidth(), 20);
    fold = std::make_unique<FoldView> (*this, "fold: the line is what the folder does to the wave; the dot is the wave passing through it");
    sr.addAndMakeVisible (*fold); fold->setBounds (1000, 256, 170, 50);
    knob (P::Fold, 30.f, 1000, 314, sr, "amount"); knob (P::Anchor, 30.f, 1052, 314, sr);
    // filter
    auto* fmode = choices.add (new ChoicePills (*this, P::FMode, { "lp", "bp", "hp", "notch", "comb", "formant" },
        { "low pass: keeps the lows", "band pass: keeps a band around the cutoff", "high pass: keeps the highs", "notch: takes out a band around the cutoff",
          "comb: a ringing echo tuned by the cutoff (resonance: how long it rings; character: its colour)", "formant: a voice. the cutoff walks through the vowels a e i o u" }));
    fmode->setGap (2);
    sr.addAndMakeVisible (fmode);
    fmode->setBounds (932 - 10 - fmode->idealWidth(), 393, fmode->idealWidth(), 20);
    filter = std::make_unique<FilterView> (*this, "the filter on every node: gold is its curve, the faint amber curves are nodes whose cutoff the links move");
    sr.addAndMakeVisible (*filter); filter->setBounds (606, 420, 312, 48);
    x = 606;
    for (int p : { P::Cutoff, P::Res, P::KeyTrack, P::Noise }) { knob (p, 28.f, x, 476, sr, p == P::Res ? juce::String ("res") : juce::String(), 44); x += 44; }
    menuCell (P::FModel, 28.f, 786, 476, 70, sr);
    menuCell (P::FQuant, 28.f, 860, 476, 60, sr, "steps");
    // amp
    amp = std::make_unique<AmpView> (*this, "the amp envelope. each dot is a note travelling along it");
    sr.addAndMakeVisible (*amp); amp->setBounds (954, 418, 216, 50);
    x = 954;
    for (int p : { P::Att, P::Dec, P::Sus, P::Rel }) { knob (p, 28.f, x, 476, sr, {}, 50); x += 54; }
    // modulation: on both pages (effects can be moved by the shared sources too)
    modStrip = std::make_unique<ModStrip> (*this);
    content.addAndMakeVisible (*modStrip);
    modStrip->setBounds (16, 548, 1168, 70);
    modEditor = std::make_unique<ModEditor> (*this);
    modEditor->onClose = [this] { selectSource (-1); };
    content.addChildComponent (*modEditor);
    modEditor->setBounds (16, 238, 848, 304);
}

void MajonezEditor::buildNodes()
{
    auto& nr = nodesRight;
    lane = std::make_unique<LaneEditor> (*this, true);
    nr.addAndMakeVisible (*lane);
    lane->setBounds (606, 70, 564, 300);
    // each node's pitch: the lane's most musical place
    auto* snap = choices.add (new ChoicePills (*this, P::Snap, { "free", "harm", "scale" },
        { "free: tune and spread land anywhere", "harmonic: spread on octaves and fifths, tune on semitones", "scale: every node on the scale (pick it on the sound page's pitch picture)" }));
    nr.addAndMakeVisible (snap);
    snap->setBounds (880 - 12 - snap->idealWidth(), 393, snap->idealWidth(), 20);
    auto touch = [this] (int p) { const int t = nodeTargetOf (p); if (t >= 0) lane->setTarget (t); };
    int x = 606;
    for (int p : { P::Tune, P::Detune, P::Doppler, P::Spread, P::Fine }) { knob (p, 32.f, x, 432, nr, {}, 52)->onTouch = touch; x += 54; }
    x = 902;
    for (int p : { P::Level, P::Pan, P::Width, P::Anchor }) { knob (p, 32.f, x, 432, nr, {}, 64)->onTouch = touch; x += 68; }
}

void MajonezEditor::buildCompact()
{
    auto& cp = compactPage;
    // the seven main controls (Nodes' voices, timbre, filter, envelope, field, motion and trigger): each opens its own row
    struct Main { const char* name; int param; const char* help; std::vector<int> subs; };
    static const std::vector<Main> mains = {
        { "voices", P::Nodes, "voices: how many nodes, and how each is tuned", { P::Spread, P::Snap, P::Tune, P::Detune, P::Octave, P::Doppler, P::Level, P::Pan, P::Width } },
        { "timbre", P::Position, "timbre: the wavetable, fm, the network and the fold", { P::Fm, P::Ratio, P::Net, P::NetMode, P::Fold, P::Anchor } },
        { "filter", P::Cutoff, "filter: on every node, with its mode, character and steps", { P::Res, P::KeyTrack, P::Noise, P::FMode, P::FModel, P::FQuant } },
        { "envelope", P::Att, "envelope: how each note starts and ends", { P::Dec, P::Sus, P::Rel, P::VelSens, P::Glide, P::Impact } },
        { "field", P::Focus, "field: the Observer and the Boundary", { P::Reach, P::ObsX, P::ObsY, P::Shape, P::Scale, P::Spin, P::Warp } },
        { "motion", P::Speed, "motion: how the nodes move, and the forces on them", { P::Chaos, P::Path, P::Orbit, P::Scatter, P::Gravity, P::Repel, P::Strobe, P::SeedLock } },
        { "trigger", P::Ring, "trigger: nodes sound as they cross the ring, in time with the song if you like", { P::Trig, P::TrigSync, P::Att, P::Dec, P::Sus } } };
    auto touch = [this] (int p) { const int t = nodeTargetOf (p); if (t >= 0) lane->setTarget (t); };
    const int cw = 84, x0 = 592 + 2;
    for (int k = 0; k < 7; ++k)
    {
        const auto& m = mains[(size_t) k];
        auto* tab = compactTabs.add (new Pill (*this, m.name, [this, k] { selectCompact (k); }));
        tab->setHelp (m.help);
        tab->setFontSize (10.5f);
        cp.addAndMakeVisible (tab);
        const int tw = tab->idealWidth();
        tab->setBounds (x0 + k * cw + (cw - tw) / 2, 68, tw, 20);
        auto* kn = knob (m.param, 40.f, x0 + k * cw + (cw - 64) / 2, 96, cp, {}, 64);
        kn->onTouch = [this, k, touch] (int p) { selectCompact (k); touch (p); };
        // its row
        auto* holder = compactHolders.add (new juce::Component());
        cp.addChildComponent (holder);
        holder->setBounds (0, 0, 1200, 740);
        holder->setInterceptsMouseClicks (false, true);
        Canvas* view = nullptr;
        if (k == 0) { cPitch = std::make_unique<PitchView> (*this, "each dot is a node's pitch around the note you play"); view = cPitch.get(); }
        if (k == 1) { cTimbre = std::make_unique<TimbreView> (*this, "the wavetable: gold is the wave you set"); view = cTimbre.get(); }
        if (k == 2) { cFilter = std::make_unique<FilterView> (*this, "the filter on every node"); view = cFilter.get(); }
        if (k == 3) { cAmp = std::make_unique<AmpView> (*this, "the amp envelope"); view = cAmp.get(); }
        if (k == 6) { cAmpTrig = std::make_unique<AmpView> (*this, "each hit's envelope: attack and decay from the amp"); view = cAmpTrig.get(); }
        compactViews.push_back (view);
        int y = 296;
        if (view != nullptr) { holder->addAndMakeVisible (view); view->setBounds (606, 226, 564, 80); y = 326; }
        // the controls: knobs, and menus for the choices (as wide as their longest choice)
        const int n = (int) m.subs.size();
        const int cell = n > 8 ? 58 : 64;
        auto widthOf = [&] (int p) {
            const auto& d = synthParam (p);
            if (d.kind != PKind::Choice && d.kind != PKind::Bool) return cell;
            float w = 0.f;
            for (const auto& c : (d.kind == PKind::Bool ? juce::StringArray { "off", "on" } : d.choices)) w = std::max (w, juce::GlyphArrangement::getStringWidth (sans (10.5f, 500), c));
            return std::max (cell, (int) w + 38);
        };
        int total = 0;
        for (int p : m.subs) total += widthOf (p);
        int x = 606 + std::max (0, (564 - total) / 2);
        for (int p : m.subs)
        {
            const auto& d = synthParam (p);
            const int w = widthOf (p);
            if (d.kind == PKind::Choice || d.kind == PKind::Bool) menuCell (p, 32.f, x + 3, y, w - 6, *holder);
            else knob (p, 32.f, x, y, *holder, {}, w)->onTouch = touch;
            x += w;
        }
    }
}

void MajonezEditor::buildKeys()
{
    bendStrip = std::make_unique<Strip> (*this, true);
    wheelStrip = std::make_unique<Strip> (*this, false);
    keys = std::make_unique<Keys> (*this);
    content.addAndMakeVisible (*bendStrip); content.addAndMakeVisible (*wheelStrip); content.addAndMakeVisible (*keys);
    bendStrip->setBounds (28, 636, 22, 58); wheelStrip->setBounds (56, 636, 22, 58);
    keys->setBounds (94, 636, 1012, 58);
    latchPill = std::make_unique<Pill> (*this, "latch", [this] { keys->latch = ! keys->latch; latchPill->setOn (keys->latch); });
    latchPill->setHelp ("latch: clicked notes stay on until you click them again");
    panicPill = std::make_unique<Pill> (*this, "panic", [this] { processor.engine.synth.panic(); processor.engine.rain.clearRequest.store (true); });
    panicPill->setHelp ("panic: stops every note and every tail");
    content.addAndMakeVisible (*latchPill); content.addAndMakeVisible (*panicPill);
    latchPill->setBounds (1120, 640, 50, 22); panicPill->setBounds (1120, 668, 50, 22);
}

void MajonezEditor::buildFx()
{
    routing = std::make_unique<RoutingView> (*this);
    fxPageComp.addAndMakeVisible (*routing);
    routing->setBounds (16, 58, 1168, 244);
    fxPanel = std::make_unique<FxPanel> (*this);
    fxPageComp.addAndMakeVisible (*fxPanel);
    fxPanel->setBounds (16, 310, 1168, 230);
    routing->onAdd = [this] (int chain, juce::Rectangle<int> a) { openAdd (chain, a.translated (16, 58)); };
    rainClear = std::make_unique<Pill> (*this, "clear", [this] { processor.engine.rain.clearRequest.store (true); });
    rainClear->setHelp ("clear: stops all rain at once");
    fxPageComp.addChildComponent (*rainClear);
    rainClear->setBounds (16 + 1168 - 190, 310 + 15, 52, 22);
}

void MajonezEditor::showPageForTests (bool fx, int slot)
{
    setPage (fx ? 2 : 0);
    routing->selected = slot;
}

void MajonezEditor::openPopoverForTests (int which)
{
    closePopovers();
    if (which == 0) openPresets();
    else if (which == 1) openSettings();
}

void MajonezEditor::setPage (int p)
{
    if (compact && p == 1) p = 0;
    page = p;
    fxPage = p == 2;
    soundPage.setVisible (! fxPage && ! compact);
    compactPage.setVisible (! fxPage && compact);
    soundRight.setVisible (p == 0);
    nodesRight.setVisible (p == 1);
    fxPageComp.setVisible (fxPage);
    closePopovers();
    if (modEditor->isVisible()) modEditor->toFront (false);
    repaint();
}

void MajonezEditor::setLayout (bool c)
{
    compact = c;
    processor.compactLayout = c;
    // the field, its header and the lane move to the layout's page
    juce::Component& home = c ? compactPage : soundPage;
    for (juce::Component* comp : { (juce::Component*) field.get(), (juce::Component*) nodesBox.get(), (juce::Component*) seedPill.get() }) home.addAndMakeVisible (comp);
    if (c) { compactPage.addAndMakeVisible (*lane); lane->setBounds (30, 448, 1140, 88); }
    else { nodesRight.addAndMakeVisible (*lane); lane->setBounds (606, 70, 564, 300); }
    tabNodes->setVisible (! c);
    if (c) { tabSound->setBounds (183, 17, 64, 26); tabFx->setBounds (250, 17, 70, 26); }
    else { tabSound->setBounds (183, 17, 62, 26); tabNodes->setBounds (247, 17, 62, 26); tabFx->setBounds (311, 17, 68, 26); }
    selectCompact (compactSel);
    setPage (page == 1 && c ? 0 : page);
    if (modEditor->isVisible()) modEditor->toFront (false);
    overlay->toFront (false);
}

void MajonezEditor::setFieldRow (int k)
{
    fieldRow = k;
    rowMotion.setVisible (k == 0);
    rowForces.setVisible (k == 1);
    rowMotionP->setVisible (k == 1); rowForcesP->setVisible (k == 0);
    content.repaint (16, 430, 568, 24);
}

void MajonezEditor::selectCompact (int k)
{
    compactSel = juce::jlimit (0, 6, k);
    for (int i = 0; i < compactHolders.size(); ++i) compactHolders[i]->setVisible (i == compactSel);
    for (int i = 0; i < compactTabs.size(); ++i) compactTabs[i]->setOn (i == compactSel);
    content.repaint (592, 58, 592, 482);
}

void MajonezEditor::placeModEditor()
{
    const int h = modEditor->idealHeight();
    modEditor->setBounds (16, 542 - h, 848, h);
}

// ---------------------------------------------------------------- painting the frame
void MajonezEditor::paint (juce::Graphics& g) { g.fillAll (pal().deep); }

void MajonezEditor::paintContent (juce::Graphics& g)
{
    const auto& Pl = pal();
    background (g, { 0.f, 0.f, 1200.f, 740.f });
    // the logo and the tabs' well
    {
        auto lp = logoPath();
        lp.applyTransform (juce::AffineTransform::translation (16.f, 16.f));
        g.setColour (Pl.gold); g.fillPath (lp);
        juce::Path smile = juce::Drawable::parseSVGPath ("M9.4 9.6c.8-1.6 2.3-2.5 4.1-2.5");
        smile.applyTransform (juce::AffineTransform::translation (16.f, 16.f));
        g.setColour (withA (Pl.text, 0.85f)); g.strokePath (smile, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (sans (21.f, 700)); g.setColour (Pl.text);
        g.drawSingleLineText ("majonez", 50, 36);
    }
    well (g, { 180.f, 14.f, compact ? 143.f : 202.f, 32.f }, 16.f);
    well (g, { 436.f, 12.f, 330.f, 34.f }, 10.f);
    well (g, { 980.f, 14.f, 58.f, 30.f }, 9.f);
    if (! fxPage)
    {
        // the field's panel (shorter in the compact layout: the lane sits under it)
        panel (g, { 16.f, 58.f, 568.f, compact ? 376.f : 482.f });
        heading (g, "field", 30.f, 70.f);
        g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
        const int nv = synthView.nVoices;
        g.drawSingleLineText (nv == 0 ? juce::String ("no notes") : juce::String (nv) + (nv == 1 ? " voice" : " voices"), 78, 79);
        // the notes sounding
        {
            static const char* nn[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            float xx = 140.f;
            int shown = 0;
            for (const auto& vv : synthView.voices)
            {
                if (vv.note < 0 || vv.released || shown >= 6) continue;
                const juce::String s = juce::String (nn[vv.note % 12]) + juce::String (vv.note / 12 - 1);
                const float w = juce::GlyphArrangement::getStringWidth (mono (10.f, 500), s) + 12.f;
                g.setColour (Pl.gold); g.fillRoundedRectangle (xx, 69.f, w, 18.f, 6.f);
                g.setFont (mono (10.f, 500)); g.setColour (Pl.ink);
                g.drawText (s, juce::Rectangle<float> (xx, 69.f, w, 18.f), juce::Justification::centred, false);
                xx += w + 4.f; ++shown;
            }
        }
        if (! compact)
        {
            if (fieldRow == 0)
            {
                heading (g, "boundary", 30.f, 438.f);
                heading (g, "motion", 214.f, 438.f);
                heading (g, "observer", 354.f, 438.f);
                heading (g, "trigger", 448.f, 438.f);
            }
            else
            {
                heading (g, "path", 30.f, 438.f);
                heading (g, "forces", 124.f, 438.f);
                heading (g, "trigger", 360.f, 438.f);
            }
        }
    }
    if (! fxPage && ! compact && page == 0)
    {
        // the panels of the sound page
        panel (g, { 592.f, 58.f, 384.f, 158.f });
        heading (g, "timbre", 606.f, 72.f);
        {
            const float pos = processor.value (P::Position);
            const int a = juce::jlimit (0, 17, (int) pos);
            juce::String nm = waveNames()[a];
            if (pos - (float) a > 0.04f && a < 17) nm += juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x92 ")) + waveNames()[a + 1];
            g.setFont (sans (10.f, 500)); g.setColour (Pl.text);
            g.drawText (nm, juce::Rectangle<float> (700.f, 68.f, 262.f, 14.f), juce::Justification::centredRight, false);
        }
        panel (g, { 984.f, 58.f, 200.f, 158.f }); heading (g, "pitch", 998.f, 72.f);
        panel (g, { 592.f, 222.f, 189.f, 156.f }); heading (g, "fm", 606.f, 236.f);
        panel (g, { 789.f, 222.f, 189.f, 156.f }); heading (g, "network", 803.f, 236.f);
        panel (g, { 986.f, 222.f, 198.f, 156.f }); heading (g, "fold", 1000.f, 236.f);
        panel (g, { 592.f, 384.f, 340.f, 156.f }); heading (g, "filter", 606.f, 398.f);
        panel (g, { 940.f, 384.f, 244.f, 156.f }); heading (g, "amp", 954.f, 398.f);
    }
    if (! fxPage && ! compact && page == 1)
    {
        // the nodes page: the lane, and each node's pitch and place
        panel (g, { 592.f, 58.f, 592.f, 320.f });
        panel (g, { 592.f, 384.f, 288.f, 156.f }); heading (g, "node pitch", 606.f, 398.f);
        panel (g, { 888.f, 384.f, 296.f, 156.f }); heading (g, "node mix", 902.f, 398.f);
        g.setFont (sans (10.f, 500)); g.setColour (Pl.lab);
        g.drawFittedText ("grab a knob and the lane shows it", juce::Rectangle<int> (902, 506, 270, 24), juce::Justification::centredLeft, 1);
    }
    if (! fxPage && compact)
    {
        // the compact layout: the main controls, the open one's row, the lane across the bottom
        panel (g, { 592.f, 58.f, 592.f, 136.f });
        panel (g, { 592.f, 200.f, 592.f, 234.f });
        {
            static const char* names[] = { "voices", "timbre", "filter", "envelope", "field", "motion", "trigger" };
            heading (g, names[juce::jlimit (0, 6, compactSel)], 606.f, 214.f - (compactViews[(size_t) compactSel] != nullptr ? 0.f : 0.f));
            // the open one, joined to its row
            const auto* t = compactTabs[compactSel];
            g.setColour (withA (Pl.gold, 0.5f));
            g.fillRect ((float) t->getX() + 4.f, 194.f, (float) t->getWidth() - 8.f, 2.f);
        }
        panel (g, { 16.f, 440.f, 1168.f, 100.f });
    }
    // the keys' panel and the help line
    panel (g, { 16.f, 626.f, 1168.f, 78.f });
    {
        juce::Path info;
        info.addEllipse (25.f, 716.f, 10.f, 10.f);
        g.setColour (Pl.hd); g.strokePath (info, juce::PathStrokeType (1.2f));
        g.fillRect (29.4f, 720.f, 1.2f, 3.5f); g.fillRect (29.4f, 717.8f, 1.2f, 1.f);
        g.setFont (sans (11.f, 500));
        g.setColour (help == defaultHelp ? Pl.lab : Pl.text);
        g.drawText (help, juce::Rectangle<float> (42.f, 712.f, 850.f, 20.f), juce::Justification::centredLeft, true);
        g.setColour (withA (Pl.lab, 0.8f));
        const int q = processor.quality;
        g.drawText (juce::String ("quality: ") + (q == 0 ? "eco" : (q == 2 ? "high" : "normal")) + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  cores: ")) + juce::String (processor.coresInUse())
                    + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + JucePlugin_VersionString,
                    juce::Rectangle<float> (896.f, 712.f, 280.f, 20.f), juce::Justification::centredRight, false);
    }
}

// ---------------------------------------------------------------- the host side of the widgets
void MajonezEditor::showHelp (const juce::String& s)
{
    if (s == help) return;
    help = s.isEmpty() ? defaultHelp : s;
    helpAt = clock;
    content.repaint (0, 706, 1200, 34);
}

void MajonezEditor::selectSource (int src)
{
    selSource = src;
    if (src >= 0)
    {
        modEditor->setSource (src);
        placeModEditor();
        modEditor->setVisible (true);
        modEditor->toFront (false);
    }
    else modEditor->setVisible (false);
    for (auto* k : knobs) k->repaint();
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
    if (i >= 0) selectSource (src);
}

juce::Rectangle<int> MajonezEditor::anchorFor (juce::Component& c) { return content.getLocalArea (&c, c.getLocalBounds()); }

bool MajonezEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (k.getKeyCode() == juce::KeyPress::escapeKey) { closePopovers(); selectSource (-1); return true; }
    if (mods.isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z'))
    {
        if (mods.isShiftDown()) processor.redo(); else processor.undo();
        return true;
    }
    if (mods.isCommandDown() && (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')) { processor.redo(); return true; }
    return false;
}

// ---------------------------------------------------------------- every frame
void MajonezEditor::timerCallback()
{
    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (lastTick == 0.0) lastTick = t;
    clock += juce::jlimit (0.0, 0.1, t - lastTick);
    lastTick = t;
    processor.engine.synth.view.read (synthView);
    if (! fxPage)
    {
        field->highlight = lane->hoverNode;
        field->tick();
        if (! compact && page == 0) { timbre->tick(); pitch->tick(); fm->tick(); net->tick(); fold->tick(); filter->tick(); amp->tick(); }
        if (compact) if (auto* cv = compactViews[(size_t) compactSel]) cv->tick();
        if (compact || page == 1) lane->tick();
        auto shown = [this] (juce::Component* c) {
            for (auto* p = c; p != nullptr && p != &content; p = p->getParentComponent()) if (! p->isVisible()) return false;
            return true;
        };
        for (auto* k : knobs) if (shown (k)) k->tick();
        for (auto* c : choices) if (shown (c)) c->tick();
        for (auto* m : menus) if (shown (m)) m->tick();
        nodesBox->tick();
        const bool trig = processor.value (P::Trig) > 0.5f;
        for (auto* tp : { trigPill.get(), trigPill2.get() }) { tp->setOn (trig); tp->setText (trig ? "on" : "off"); }
        const bool lock = processor.value (P::SeedLock) > 0.5f;
        seedPill->setOn (lock); seedPill->setText (lock ? "seed 427" : "seed");
        // the notes sounding (header chips) and the voice count
        content.repaint (16, 58, 568, 40);
        if (! compact && page == 0) content.repaint (700, 64, 270, 22);
    }
    else
    {
        routing->tick();
        fxPanel->tick (routing->selected);
        rainClear->setVisible (processor.slotType (routing->selected) == chimera::FXRain);
    }
    modStrip->tick();
    if (modEditor->isVisible()) modEditor->tick();
    keys->tick(); bendStrip->tick(); wheelStrip->tick(); meter->tick();
    tabSound->setOn (page == 0); tabNodes->setOn (page == 1); tabFx->setOn (page == 2);
    pickA->setOn (processor.abNow == 0); pickB->setOn (processor.abNow == 1);
    undoB->dim = processor.canUndo() ? 1.f : 0.35f; redoB->dim = processor.canRedo() ? 1.f : 0.35f;
    undoB->repaint(); redoB->repaint();
    presetB->repaint();
    if (popover != nullptr && popover->onTick) popover->onTick();
    if (isDragAndDropActive() || overlay->isVisible()) overlay->repaint();
    // MIDI learn: say what happened
    const int cc = processor.learnedCc.exchange (-1);
    if (cc >= 0) showHelp ("learned: MIDI CC " + juce::String (cc));
    const int lp = processor.learning.load();
    if (lp != lastLearn) { lastLearn = lp; if (lp >= 0) showHelp ("move a knob or fader on your MIDI controller to link it to " + paramId (lp)); }
    // the help line goes back to its hint after a while
    if (help != defaultHelp && clock - helpAt > 6.0 && ! isMouseOverOrDragging (true)) showHelp ({});
    if (! fxPage) content.repaint (0, 706, 1200, 34);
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
    init->setHelp ("start from a plain sound");
    init->setBounds (250, y, 42, 24);
    auto* folder = pp->add (new Pill (*this, "folder", [] { MajonezProcessor::presetDir().startAsProcess(); }));
    folder->setHelp ("open the folder your presets are in");
    folder->setBounds (298, y, 60, 24);
    y += 40;
    p->setBounds (600 - W / 2, 48, W, y);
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
    const int voiceOpts[] = { 1, 2, 4, 6, 8, 12, 16 };
    refreshers.push_back (row ("voices", { "1", "2", "4", "6", "8", "12", "16" },
        [this, voiceOpts] { const int v = (int) processor.value (P::Voices); int best = 0; for (int i = 0; i < 7; ++i) if (voiceOpts[i] <= v) best = i; return best; },
        [this, voiceOpts] (int i) { processor.setValue (P::Voices, (float) voiceOpts[i]); }, synthParam (P::Voices).help));
    refreshers.push_back (row ("play", { "poly", "mono", "legato" }, [this] { return (int) processor.value (P::Mode); },
        [this] (int i) { processor.setValue (P::Mode, (float) i); }, synthParam (P::Mode).help));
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
    const float scales[] = { 0.75f, 1.f, 1.25f, 1.5f, 2.f };
    refreshers.push_back (row ("window", { "75%", "100%", "125%", "150%", "200%" },
        [this, scales] { for (int i = 0; i < 5; ++i) if (std::abs (scales[i] - processor.uiScale) < 0.02f) return i; return -1; },
        [this, scales] (int i) { juce::MessageManager::callAsync ([this, s = scales[i]] { setScale (s); }); }, "window: how big majonez is (you can also drag its corner)"));
    refreshers.push_back (row ("layout", { "full", "compact" }, [this] { return compact ? 1 : 0; },
        [this] (int i) { juce::MessageManager::callAsync ([this, i] { setLayout (i == 1); }); },
        "layout: full shows every panel at once; compact is like Nodes: seven main controls, each opening its row, with the node lane under the field"));
    int x = 20;
    for (int prm : { P::Glide, P::VelSens, P::Master })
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
    p->setBounds (1200 - 16 - W, 48, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}

void MajonezEditor::openAdd (int chain, juce::Rectangle<int> anchor)
{
    closePopovers();
    auto p = std::make_unique<Popover>();
    auto* pp = p.get();
    const int W = 380;
    pp->headings.push_back ({ juce::String ("add to ") + (chain == 0 ? "the main chain" : (chain == 1 ? "send A" : "send B")), { 20, 18 } });
    auto* close = pp->add (new Pill (*this, "close", [this] { closePopovers(); }));
    close->setBounds (W - 76, 12, 56, 22);
    int y = 44;
    auto group = [&] (const juce::String& title, std::initializer_list<int> types) {
        pp->labels.push_back ({ title, { 20, y, 200, 14 } });
        y += 18;
        int x = 20;
        for (int t : types)
        {
            if (t == chimera::FXRain && processor.rainSlot() >= 0) continue;
            auto* b = pp->add (new Pill (*this, chimera::fxShortName (t), [this, chain, t] {
                const int first = chainFirstSlot (chain);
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
    group ("rain", { chimera::FXRain });
    group ("classic", { chimera::FXAmbient, chimera::FXSpring, chimera::FXTape, chimera::FXChorus, chimera::FXStereo, chimera::FXIR,
                        chimera::FXComp, chimera::FXDrive, chimera::FXDelay });
    group ("real(ish) gear", { chimera::FXSwamp, chimera::FXOver, chimera::FXJurand, chimera::FXGon, chimera::FXKorale });
    const int x = juce::jlimit (16, 1200 - 16 - W, anchor.getX() - 20);
    const int yy = juce::jlimit (48, 740 - y - 10, anchor.getBottom() + 6);
    p->setBounds (x, yy, W, y);
    content.addAndMakeVisible (*p);
    popover = std::move (p);
}
} // namespace mz
