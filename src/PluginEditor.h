// majonez: the window.
#pragma once
#include "PluginProcessor.h"
#include "ui/Widgets.h"
#include "ui/SoundViews.h"
#include "ui/ModViews.h"
#include "ui/PlayViews.h"
#include "ui/FxViews.h"
#include "ui/NodeViews.h"

namespace mz
{
namespace ui { class Popover; class NodesBox; class PresetButton; class Overlay; }

class MajonezEditor : public juce::AudioProcessorEditor, public ui::UiHost, public juce::DragAndDropContainer, private juce::Timer
{
public:
    explicit MajonezEditor (MajonezProcessor&);
    ~MajonezEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // ---- ui::UiHost
    MajonezProcessor& proc() override { return processor; }
    void showHelp (const juce::String& s) override;
    int selectedSource() const override { return selSource; }
    void selectSource (int src) override;
    float sourceValue (int src) const override;
    const SynthView& view() const override { return synthView; }
    double now() const override { return clock; }
    void linkDropped (int src, int param) override;
    juce::Rectangle<int> anchorFor (juce::Component& c) override;

    void setScale (float s);
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails& d) override { dragSource = d.sourceComponent.get(); }
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override;
    juce::Component::SafePointer<juce::Component> dragSource;
    // tests: drive the window without a message loop
    void tickForTests() { timerCallback(); }
    void showPageForTests (bool fx, int slot);
    void showNodesForTests() { setPage (1); }
    void setLayoutForTests (bool compact) { setLayout (compact); }
    void showCompactPageForTests (int k) { selectCompact (k); }
    void showFieldRowForTests (int k) { setFieldRow (k); }
    void setLaneForTests (int nodeTarget) { lane->setTarget (nodeTarget); }
    void openPopoverForTests (int which);
private:
    MajonezProcessor& processor;
    SynthView synthView;
    double clock = 0.0, lastTick = 0.0;
    int selSource = -1;
    int page = 0;                       // 0 sound, 1 nodes, 2 effects
    bool fxPage = false, compact = false;
    int fieldRow = 0, compactSel = 0;
    juce::String help, defaultHelp;
    double helpAt = 0.0;

    struct Content : public juce::Component
    {
        explicit Content (MajonezEditor& e) : ed (e) {}
        MajonezEditor& ed;
        void paint (juce::Graphics& g) override { ed.paintContent (g); }
        void mouseDown (const juce::MouseEvent&) override { ed.closePopovers(); }
    };
    Content content { *this };

    // header
    std::unique_ptr<ui::Pill> tabSound, tabNodes, tabFx, pickA, pickB;
    std::unique_ptr<ui::IconButton> undoB, redoB, settingsB, prevB, nextB;
    std::unique_ptr<ui::PresetButton> presetB;
    std::unique_ptr<ui::Meter> meter;
    // sound page: the field on the left; on the right the sound's panels, or the nodes' (lane and per-node controls)
    juce::Component soundPage, fxPageComp, soundRight, nodesRight, rowMotion, rowForces, compactPage;
    std::unique_ptr<ui::FieldView> field;
    std::unique_ptr<ui::TimbreView> timbre;
    std::unique_ptr<ui::PitchView> pitch;
    std::unique_ptr<ui::FmView> fm;
    std::unique_ptr<ui::NetView> net;
    std::unique_ptr<ui::FoldView> fold;
    std::unique_ptr<ui::FilterView> filter;
    std::unique_ptr<ui::AmpView> amp;
    juce::OwnedArray<ui::Knob> knobs;
    juce::OwnedArray<ui::ChoicePills> choices;
    juce::OwnedArray<ui::MenuCell> menus;
    std::unique_ptr<ui::Pill> trigPill, trigPill2, seedPill, rowMotionP, rowForcesP;
    std::unique_ptr<ui::LaneEditor> lane;
    // the compact layout: seven main controls, each with its own row of controls under it
    struct CompactPage { juce::Component* holder; ui::Canvas* view; };
    juce::OwnedArray<juce::Component> compactHolders;
    juce::OwnedArray<ui::Pill> compactTabs;
    std::vector<ui::Canvas*> compactViews;
    std::unique_ptr<ui::PitchView> cPitch;
    std::unique_ptr<ui::TimbreView> cTimbre;
    std::unique_ptr<ui::FilterView> cFilter;
    std::unique_ptr<ui::AmpView> cAmp, cAmpTrig;
    std::unique_ptr<ui::NodesBox> nodesBox;
    std::unique_ptr<ui::ModStrip> modStrip;
    std::unique_ptr<ui::ModEditor> modEditor;
    // keys
    std::unique_ptr<ui::Strip> bendStrip, wheelStrip;
    std::unique_ptr<ui::Keys> keys;
    std::unique_ptr<ui::Pill> latchPill, panicPill;
    // effects page
    std::unique_ptr<ui::RoutingView> routing;
    std::unique_ptr<ui::FxPanel> fxPanel;
    std::unique_ptr<ui::Pill> rainClear;
    // popovers
    std::unique_ptr<ui::Popover> popover;
    std::unique_ptr<ui::Overlay> overlay;
    juce::TooltipWindow tips { this, 600 };
    int lastLearn = -1;

    friend struct Content;
    friend class ui::Overlay;
    void paintContent (juce::Graphics& g);
    void timerCallback() override;
    void setPage (int p);
    void setLayout (bool compactLayout);
    void setFieldRow (int k);
    void selectCompact (int k);
    void placeModEditor();
    void buildNodes();
    void buildCompact();
    ui::MenuCell* menuCell (int param, float size, int x, int y, int w, juce::Component& parent, const juce::String& label = {});
    void closePopovers();
    void openPresets();
    void openSettings();
    void openAdd (int chain, juce::Rectangle<int> anchor);
    ui::Knob* knob (int param, float size, int x, int y, juce::Component& parent, const juce::String& label = {}, int cell = 0);
    void buildSound();
    void buildKeys();
    void buildFx();
};
} // namespace mz
