// majonez: the effects page. The signal (main chain, two sends, out) with its slots, and the open effect.
#pragma once
#include "Widgets.h"

namespace mz::ui
{
class RoutingView : public juce::Component
{
public:
    explicit RoutingView (UiHost& h);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverSlot = -1; hoverAdd = -1; }
    void tick();
    int selected = 0;                                  // the slot whose controls show below
    std::function<void (int chain, juce::Rectangle<int> anchor)> onAdd;
    std::function<void()> onSelect;
private:
    UiHost& host;
    juce::OwnedArray<Knob> knobs;
    struct Flow { int kind; float u, sp, off; };
    std::vector<Flow> flow;
    float flowAcc[3] {};
    double lastT = 0.0;
    float level = 0.f;
    int hoverSlot = -1, hoverAdd = -1, dragSlot = -1;
    float dragX = 0.f, dragStartX = 0.f;
    bool moved = false;
    std::array<double, kNumSlots> quiet {};
    juce::Rectangle<float> slotRect (int slot) const;
    juce::Rectangle<float> dotRect (int slot) const { auto r = slotRect (slot); return { r.getRight() - 17.f, r.getY() + 5.f, 12.f, 12.f }; }
    juce::Rectangle<float> addRect (int chain) const;
    int count (int chain) const;
    std::vector<juce::Point<float>> path (int kind) const;
    juce::Point<float> at (const std::vector<juce::Point<float>>& pts, float u) const;
    int slotAt (juce::Point<float> p) const;
};

class SkyView : public juce::Component
{
public:
    explicit SkyView (UiHost& h) : host (h) {}
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick (int slot);
    void clear() { drops.clear(); splashes.clear(); }
private:
    UiHost& host;
    struct Drop { int note; float x, fall, size; int kind; double landAt, born; };
    struct Splash { float x, y, r; double t; bool cream; };
    std::vector<Drop> drops;
    std::vector<Splash> splashes;
    juce::Image bg;
    float bgScale = 0.f;                    // the pixel scale the background was drawn at
    int slotNow = -1;
    float keyX (int note) const;
};

class FxVis : public juce::Component
{
public:
    explicit FxVis (UiHost& h) : host (h) {}
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick (int slot);
private:
    UiHost& host;
    int slot = -1;
    struct Pt { float x, y, vx, vy, a, r; };
    std::vector<Pt> pts;
    float level = 0.f, grS = 0.f;
    juce::Random rnd;
    float get (const char* id) const;               // the effect's setting (real units)
    int choice (const char* id) const;
};

class FxPanel : public juce::Component
{
public:
    explicit FxPanel (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (int slot);
private:
    UiHost& host;
    int slot = -1, type = -1;
    bool more = false;
    juce::String layoutSig;
    SkyView sky;
    FxVis vis;
    Pill onPill, removePill, morePill;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<Pill> pills;
    struct ChoiceRow { juce::String label; juce::Rectangle<int> area; };
    std::vector<ChoiceRow> rows;
    juce::Viewport view;
    juce::Component holder;
    juce::String helpText;
    void build();
    juce::String signature() const;
};
} // namespace mz::ui
