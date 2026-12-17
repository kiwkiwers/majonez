// majonez: the node lane (every node's value of one per-node control, drawn by hand across the swarm), the
// sequencer's steps, and a pill that opens a menu.
#pragma once
#include "Widgets.h"

namespace mz::ui
{
// a pill that opens a menu (a choice parameter, or anything)
class MenuPill : public juce::Component, protected Helped
{
public:
    MenuPill (UiHost& h, std::function<juce::String()> text, std::function<void (juce::PopupMenu&)> build, std::function<void (int)> picked);
    static MenuPill* forParam (UiHost& h, int param);       // a choice parameter: its choices, ticked
    void setHelp (const juce::String& s) { help = s; }
    void setFontSize (float px) { fontPx = px; }
    int idealWidth() const;
    void tick();
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
private:
    UiHost& host;
    std::function<juce::String()> textFn;
    std::function<void (juce::PopupMenu&)> build;
    std::function<void (int)> picked;
    juce::String shown;
    bool hover = false;
    float fontPx = 10.5f;
};

// a choice parameter as a menu, laid out like a knob (the pill where the knob would be, its name under it)
class MenuCell : public juce::Component
{
public:
    MenuCell (UiHost& h, int param, float knobSize, juce::String label = {});
    void tick() { pill->tick(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    int cellHeight() const noexcept { return (int) sz + 30; }
    const int param;
    std::unique_ptr<MenuPill> pill;
private:
    float sz;
    juce::String label;
};

// the sequencer's sixteen steps: draw them; the bright ones play
class SeqGrid : public juce::Component
{
public:
    explicit SeqGrid (UiHost& h) : host (h) {}
    void tick() { repaint(); }
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
private:
    UiHost& host;
    juce::Point<float> last;
    void setAt (juce::Point<float> p, bool line);
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (2.f, 4.f); }
};

// the node lane: one per-node control across every node. Its offset layer is what each node adds to the knob
// (draw a ramp, a scatter, one node pulled away; on tune, a chord from one key); its depth layer is how much of
// the knob's modulation reaches each node. The dots are what each node has right now.
class LaneEditor : public juce::Component
{
public:
    LaneEditor (UiHost& h, bool wide);
    void setTarget (int nodeTarget);
    int target() const noexcept { return tgt; }
    void tick();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    int hoverNode = -1;                      // the field rings this node
    // the slim lane under the field: one line of controls, the bars in their nodes' colours
    void setSlim (bool b) { slim = b; sizeP->setText (slim ? "bigger" : "smaller"); resized(); repaint(); }
    std::function<void()> onSize;            // the bigger / smaller button
    int layerNow() const noexcept { return layer; }
    void setLayer (int l) { layer = juce::jlimit (0, 1, l); changed(); }
private:
    bool slim = false;
    std::unique_ptr<Pill> sizeP;
    bool fine = false;                       // shift-drag: one node, slowly
    int fineNode = -1;
    float fineY0 = 0.f, fineYv = 0.f;
    float nodeShownY (int i) const;
    void paintReadout (juce::Graphics&);
    void paintSlim (juce::Graphics&);
    UiHost& host;
    bool wide;
    int tgt = NT::Tune, layer = 0;          // layer 0 offset, 1 depth
    std::unique_ptr<MenuPill> targetMenu, chordMenu;
    std::unique_ptr<Pill> offsetP, depthP;
    juce::OwnedArray<Pill> tools;
    juce::Point<float> last;
    bool drawing = false;
    int shownNodes = -1;
    juce::Rectangle<float> plot;
    int param() const noexcept { return kNodeTarget[tgt]; }
    bool isTune() const noexcept { return tgt == NT::Tune; }
    int nodes() const;
    int nodeAt (float x) const;
    float nodeX (int i) const;
    float yOf (float v) const;              // v: knob units (offset layer) or 0..1 (depth layer)
    float vOf (float y) const;
    void setNode (int i, float v, bool snap);
    void drawTo (juce::Point<float> p, bool snap);
    void apply (const std::function<void (int, int, float&)>& f);   // f (node, nodes, value) on the layer
    void chord (int kind);
    void changed();
    juce::String readout (int i) const;
};
} // namespace mz::ui
