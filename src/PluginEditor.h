// majonez: the window. One calm screen: the field (the one big thing) with the node lane under it, seven sections
// on the right (one open at a time), the sources, the keys and a line that says what you are pointing at. Colour
// carries the meaning: a node's hue is its note, a control's hue its section, a band's hue the source moving it.
#pragma once
#include "PluginProcessor.h"
#include "ui/Widgets.h"
#include "ui/SoundViews.h"
#include "ui/ModViews.h"
#include "ui/PlayViews.h"
#include "ui/FxViews.h"
#include "ui/NodeViews.h"
#include "ui/Sections.h"
#include "ui/TableBrowser.h"
#include "ui/SampleViews.h"
#include "ui/RhythmViews.h"
#include "UserSettings.h"

namespace mz
{
namespace ui { class Popover; class PresetButton; class Overlay; class TextTab; class ABToggle; }

class MajonezEditor : public juce::AudioProcessorEditor, public ui::UiHost, public juce::DragAndDropContainer,
                      public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit MajonezEditor (MajonezProcessor&);
    ~MajonezEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override { applyDrawing(); }
    void visibilityChanged() override { applyDrawing(); }

    // ---- ui::UiHost
    MajonezProcessor& proc() override { return processor; }
    void showHelp (const juce::String& s) override { showHelpIn (s, ui::C::sub); }
    void showHelpIn (const juce::String& s, juce::Colour c) override;
    int selectedSource() const override { return selSource; }
    void selectSource (int src) override;
    float sourceValue (int src) const override;
    const SynthView& view() const override { return synthView; }
    double now() const override { return clock; }
    void linkDropped (int src, int param) override;
    juce::Rectangle<int> anchorFor (juce::Component& c) override;
    int colourMode() const override { return colourBy; }
    // the layout: the keyboard row (taller, all 88 keys), which the source editor takes while a source is open
    static constexpr int kKeysY = 624, kKeysH = 120;
    int baseHeight() const noexcept { return keyboardShown ? 800 : 666; }
    int helpTop() const noexcept { return keyboardShown ? kKeysY + kKeysH + 14 : kKeysY; }
    void setKeyboardShown (bool on);
    void setDrawing (int d);
    int hoverSource() const override { return hoverSrc; }
    void setHoverSource (int s) override { hoverSrc = s; }

    // ---- files dropped on the window: a recording (on the left), a wavetable of your own (on the right)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override { setDropping (false); }
    void filesDropped (const juce::StringArray& files, int, int) override;
    void showDropForTests (int side) { dropSide = side; setDropping (side >= 0); }

    void setScale (float s);
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails& d) override { dragSource = d.sourceComponent.get(); }
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override;
    juce::Component::SafePointer<juce::Component> dragSource;
    // tests: drive the window without a message loop
    void tickForTests() { testClock = true; timerCallback(); }
    void showPageForTests (bool fx, int slot);
    void openSectionForTests (int k) { sections->open (k); }
    int barParamForTests (int base) const;               // what the section bar for `base` moves now (in time: its division)
    void setColourModeForTests (int m) { colourBy = m; }
    void setKeyboardForTests (bool on) { setKeyboardShown (on); }
    bool keyboardShownForTests() const { return keyboardShown; }
    void setLaneForTests (int nodeTarget) { lane->setTarget (nodeTarget); }
    void hoverSourceForTests (int s) { hoverSrc = s; }
    void pointAtFieldForTests (float x, float y) { field->pointAtForTests ({ x, y }); }
    void openPopoverForTests (int which);
private:
    MajonezProcessor& processor;
    juce::SharedResourcePointer<UserSettings> settings;
    bool keyboardShown = true;
    double stripAt = -9.0;                  // when the source editor began sliding in (or out)
    bool stripOpen = false;
    SynthView synthView;
    double clock = 0.0, lastTick = 0.0;
    bool testClock = false;             // (tests: one frame is a 60th of a second, however fast they run)
    int selSource = -1, hoverSrc = -1, colourBy = 0;
    bool fxPage = false, dropping = false;
    int dropSide = 0;                   // a file over the window: 0 it would be the recording, 1 the wavetable
    int dropSideAt (int x) const;
    void setDropping (bool on);
    juce::String help, defaultHelp;
    juce::Colour helpColour { ui::C::sub };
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
    std::unique_ptr<ui::TextTab> tabSound, tabFx;
    std::unique_ptr<ui::ABToggle> ab;
    std::unique_ptr<ui::IconButton> undoB, redoB, settingsB, prevB, nextB;
    std::unique_ptr<ui::Pill> timeB, timeMore;            // the one grid: in time, and its pop-up (feel, swing, where hits land)
    std::unique_ptr<ui::PresetButton> presetB;
    std::unique_ptr<ui::Meter> meter;
    // the sound
    juce::Component soundPage, fxPageComp;
    std::unique_ptr<ui::FieldView> field;
    std::unique_ptr<ui::TableBrowser> tableBrowser;
    std::unique_ptr<ui::RhythmEditor> rhythmEd;          // the rhythm lanes, in the keyboard's row
    bool rhythmOpen = false;
public:
    void openTableBrowser (int which = 0);
    void closeTableBrowser();
    ui::TableBrowser* tableBrowserForTests() noexcept { return tableBrowser.get(); }
    void openSampleEditor();
    void closeSampleEditor();
    ui::SampleEditor* sampleEditorForTests() noexcept { return sampleEd.get(); }
private:
    std::unique_ptr<ui::SampleEditor> sampleEd;          // the recording, big, over the field
    void loadSampleFile();
    void sampleChosen (const juce::File& f);
    void sampleSaid (bool ok, const juce::String& error);
    std::unique_ptr<ui::LaneEditor> lane, bigLane;     // the slim lane under the field; the bigger one in the keyboard's row
    bool bigLaneOpen = false;
public:
    void setBigLane (bool open);
    void setRhythmEditor (bool open);
    bool rhythmOpenForTests() const noexcept { return rhythmOpen; }
    bool bigLaneOpenForTests() const noexcept { return bigLaneOpen; }
    ui::LaneEditor* bigLaneForTests() noexcept { return bigLane.get(); }
private:
    void placeBigLane();
    std::unique_ptr<ui::Sections> sections;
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
    // popovers, the cable while you drag a source, the file chooser
    std::unique_ptr<ui::Popover> popover;
    std::unique_ptr<ui::Overlay> overlay;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tips { this, 600 };
    int lastLearn = -1;
    // a new link: a line from the source to what it moves, drawn out once
    struct LinkFx { juce::Point<float> a, b; juce::Colour c; double t; };
    std::vector<LinkFx> linkFx;

    friend struct Content;
    friend class ui::Overlay;
    void paintContent (juce::Graphics& g);
    void timerCallback() override;
    void setPage (bool effects);
    void placeModEditor();
    void placeKeys();
    void applyDrawing();
    void closePopovers();
    void openPresets();
    void openSettings();
public:
    void openLegato();
    void openGrid();
    void closePopoversForTests() { closePopovers(); }
private:
    void openAdd (int chain, juce::Rectangle<int> anchor, int replaceSlot = -1);
    void loadTableFile (int which = 0);
    void tableLoaded (const juce::File& f, int which = 0);
    void buildKeys();
    void buildFx();
};
} // namespace mz
