// majonez: modulation. The strip of sources (in four tabs), and the editor that opens above it: the source's own
// settings, every link it has with both ends of its range, and the response curve of the link you pick.
#pragma once
#include "Widgets.h"
#include "NodeViews.h"

namespace mz::ui
{
// a source to drag onto knobs
class Chip : public juce::Component
{
public:
    Chip (UiHost& h, int src);
    int src;
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); if (host.hoverSource() == src) host.setHoverSource (-1); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void tick();
    bool slim = false;
private:
    UiHost& host;
    bool hover = false, dragged = false;
    std::array<float, 48> hist {};
    int histPos = 0;
    float lastVel = -1.f;
    std::array<float, 8> vels {};
    void drawMini (juce::Graphics& g, juce::Rectangle<float> r);
};

class ModStrip : public juce::Component
{
public:
    explicit ModStrip (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    void showTab (int t);
    int tab = 0;
    // one quiet row: "sources", which group, and the group's sources, alive
    void setSlim (bool b);
private:
    UiHost& host;
    bool slim = false;
    std::unique_ptr<MenuPill> group;
    juce::OwnedArray<Pill> tabs;
    juce::OwnedArray<Chip> chips;
    int lastSel = -2;
};

// one link: both ends of the range, around where the knob is
class RangeBar : public juce::Component
{
public:
    RangeBar (UiHost& h, int linkIndex) : host (h), index (linkIndex) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    int index;
private:
    UiHost& host;
    int grab = 0;                     // 1 lo, 2 hi, 3 both
    float grabX = 0.f, startLo = 0.f, startHi = 0.f;
    float xOf (float v) const { return 6.f + (v + 1.f) * 0.5f * ((float) getWidth() - 12.f); }
    float vOf (float x) const { return (x - 6.f) / ((float) getWidth() - 12.f) * 2.f - 1.f; }
};

// the response curve of a link: pick a shape or draw one
class CurveEditor : public juce::Component
{
public:
    explicit CurveEditor (UiHost& h) : host (h) {}
    void setLink (int i) { index = i; repaint(); }
    int link() const noexcept { return index; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
private:
    UiHost& host;
    int index = -1;
    juce::Point<float> last;
    bool drawing = false;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (8.f, 8.f); }
    void paintAt (juce::Point<float> p);
};

class LinkRow : public juce::Component
{
public:
    LinkRow (UiHost& h, int linkIndex, juce::String targetName, std::function<void (int)> pickCurve);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    void mouseEnter (const juce::MouseEvent&) override;
    int index;
    bool selected = false;
    int nameW = 142;
private:
    UiHost& host;
    juce::String name;
    RangeBar bar;
    Pill curve, bypass, remove;
};

class ModEditor : public juce::Component
{
public:
    explicit ModEditor (UiHost& h);
    void setSource (int src);
    int source() const noexcept { return src; }
    int idealHeight() const noexcept { return 120; }
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    std::function<void()> onClose;
private:
    UiHost& host;
    int src = -1, linkSel = -1, builtLinks = -1, builtVersion = -1;
    juce::OwnedArray<juce::Component> sourceControls;
    juce::String sourceHelp;
    int linksX = 420, curveX = 800, rowW = 360;
    juce::OwnedArray<Knob> sourceKnobs;
    juce::OwnedArray<ChoicePills> sourcePills;
    juce::OwnedArray<LinkRow> rows;
    CurveEditor curve;
    juce::OwnedArray<Pill> curvePills;
    std::unique_ptr<Pill> close;
    juce::Viewport rowsView;
    juce::Component rowsHolder;
    std::unique_ptr<SeqGrid> grid;
    Pill* learnPill = nullptr;
    int learnWhich = 0;
    void rebuildSource();
    void rebuildRows();
    juce::String targetName (int p) const;
};
} // namespace mz::ui
