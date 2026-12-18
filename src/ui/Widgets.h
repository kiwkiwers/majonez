// majonez: knobs, pills and the little things every panel uses.
#pragma once
#include "Theme.h"
#include "../PluginProcessor.h"

namespace mz::ui
{
class Knob;

// what the widgets ask of the editor
class UiHost
{
public:
    virtual ~UiHost() = default;
    virtual MajonezProcessor& proc() = 0;
    virtual void showHelp (const juce::String& s) = 0;
    virtual int selectedSource() const = 0;              // the source whose editor is open (-1 none)
    virtual void selectSource (int src) = 0;
    virtual float sourceValue (int src) const = 0;       // what it is right now (the newest voice for per-note sources)
    virtual const SynthView& view() const = 0;
    virtual double now() const = 0;                      // seconds (animation clock)
    virtual void linkDropped (int src, int param) = 0;   // a source chip dropped on a knob
    virtual juce::Rectangle<int> anchorFor (juce::Component& c) = 0;   // c's bounds in the editor
    // ---- the colours
    virtual int colourMode() const { return 0; }        // the field's "colour by": 0 note, 1 voice, 2 level
    juce::Colour nodeColour (int voice, int node) const;  // the colour a node wears (its note, its voice or its level)
    juce::Colour keyColour (int note) const;              // the colour a held note wears
    virtual int hoverSource() const { return -1; }      // the source under the pointer: what it moves lights up
    virtual void setHoverSource (int) {}
    virtual void showHelpIn (const juce::String& s, juce::Colour) { showHelp (s); }   // with its colour marker
    // a link's source as its target hears it: on something every note shares (an effect, a send), the one value
    // the engine makes of a per-note or per-node source; else as sourceValue
    float linkValue (const Link& l) const;
};

// hover help for anything
struct Helped
{
    juce::String help;
};

class Knob : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient, protected Helped
{
public:
    Knob (UiHost& h, int param, float size, juce::String label = {});
    void setHelp (const juce::String& s) { help = s; }
    void setParam (int p) { param = base = p; repaint(); }
    int getParam() const noexcept { return param; }
    void setCell (int w) { cellW = w; }
    int cellWidth() const noexcept { return cellW > 0 ? cellW : juce::jmax ((int) sz + 12, 48); }
    int cellHeight() const noexcept { return (int) sz + (showText ? 30 : 0); }
    void setShowText (bool b) { showText = b; }
    void setLabel (const juce::String& s) { label = s; repaint(); }
    int stepsParam() const noexcept;           // the steps switch of this control (-1: none)
    bool stepsOn() const noexcept;
    float stepNorm (float n) const noexcept;
    void setAccent (juce::Colour c) { accent = c; hasAccent = true; repaint(); }
    // the calm look: a value bar in its section's colour (label and value above, the sources' bands on it, a
    // tick per node under it). Every way of using a knob still works; drag sideways (or up and down)
    void setBar (juce::Colour sectionColour) { bar = true; accent = sectionColour; hasAccent = true; repaint(); }
    bool isBar() const noexcept { return bar; }
    static constexpr int kBarH = 36;
    std::function<void (int)> onTouch;                  // called with the parameter when the knob is grabbed
    std::function<void()> onLoad;                        // (the table's menu: load a file)
    void tick();                                         // the editor's frame: repaint if anything changed
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { hot = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { hot = false; repaint(); }
    void itemDropped (const SourceDetails&) override;
    float flash = 0.f;
private:
    UiHost& host;
    int param, base;                                     // base: the control itself; param: what it moves now (in time: its division)
    float sz;
    void follow();                                       // in time (and not kept free): the knob picks its division
    juce::String label;
    int cellW = 0;
    bool showText = true, dragging = false, hot = false, hover = false, modDrag = false, hasAccent = false;
    juce::Colour accent;
    bool bar = false, moved = false;
    float dragStart = 0.f, dragStartX = 0.f, startNorm = 0.f, startLo = 0.f, startHi = 0.f;
    float shownN = -1.f;                                 // the bar eases to a new value (a preset, A / B, undo)
    int linksSeen = 0;
    double linkGrowAt = -9.0;                            // a new link's band grows in
    int lastHover = -1;
    void paintBar (juce::Graphics&);
    void choiceMenu();
    bool isChoice() const;
    int modLink = -1;
    float lastNorm = -1.f, lastSig = 0.f;
    juce::String valueText() const;
    float normNow() const;
    float defaultNorm() const;
    bool hasLinks() const;
    void menu();
    void typeValue();
    juce::Rectangle<float> knobArea() const;
};

// a pill button: text, on or off
class Pill : public juce::Component, protected Helped
{
public:
    enum Style { Gold, Cyan, Amber };
    Pill (UiHost& h, juce::String text, std::function<void()> click = {}, Style s = Gold);
    void setHelp (const juce::String& s) { help = s; }
    void setOn (bool b) { if (b != on) { on = b; repaint(); } }
    bool isOn() const noexcept { return on; }
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void setEnabledLook (bool e) { if (e != enabledLook) { enabledLook = e; repaint(); } }
    void setFontSize (float px) { fontPx = px; }
    int idealWidth() const;
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
private:
    UiHost& host;
    juce::String text;
    Style style;
    bool on = false, hover = false, enabledLook = true;
    float fontPx = 10.5f;
};

// a row of pills for a choice (or bool) parameter
class ChoicePills : public juce::Component
{
public:
    ChoicePills (UiHost& h, int param, juce::StringArray labels = {}, juce::StringArray helps = {}, Pill::Style s = Pill::Gold);
    void tick();
    void resized() override;
    int idealWidth() const;
    int idealHeight (int width) const;              // wrapped into rows this wide
    void setGap (int g) { gap = g; }
    int param;
private:
    UiHost& host;
    juce::OwnedArray<Pill> pills;
    int gap = 3, last = -1;
};

// a small square icon button (undo, redo, settings, arrows)
class IconButton : public juce::Component, protected Helped
{
public:
    IconButton (UiHost& h, juce::Path p, juce::String helpText, std::function<void()> click);
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onClick;
    bool frame = true;
    float dim = 1.f;
private:
    UiHost& host;
    juce::Path icon;
    bool hover = false;
};

// a label that knows its help line (headings, captions)
class HelpArea : public juce::Component, protected Helped
{
public:
    HelpArea (UiHost& h, juce::String s) : host (h) { help = std::move (s); setInterceptsMouseClicks (true, false); }
    void mouseEnter (const juce::MouseEvent&) override { host.showHelp (help); }
private:
    UiHost& host;
};

juce::Path iconUndo();
juce::Path iconRedo();
juce::Path iconGear();
juce::Path iconLeft();
juce::Path iconRight();
juce::Path logoPath();
} // namespace mz::ui
