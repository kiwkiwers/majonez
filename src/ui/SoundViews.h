// majonez: the moving pictures of the sound page: the field, and the little canvases that show what each part does.
#pragma once
#include "Widgets.h"
#include "../engine/Swarm.h"

namespace mz::ui
{
class Canvas : public juce::Component
{
public:
    explicit Canvas (UiHost& h, juce::String helpText = {}) : host (h), help (std::move (helpText)) {}
    virtual void tick() { repaint(); }
    void mouseEnter (const juce::MouseEvent&) override { if (help.isNotEmpty()) host.showHelp (help); }
protected:
    UiHost& host;
    juce::String help;
    float liveNorm (int p) const;          // the knob plus what global and per-voice links add (newest voice)
    bool linkedTo (int src, int p) const;
};

class FieldView : public Canvas, public juce::DragAndDropTarget
{
public:
    explicit FieldView (UiHost& h);
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHot = true; }
    void itemDragExit (const SourceDetails&) override { dropHot = false; }
    void itemDropped (const SourceDetails&) override;
    void tick() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resized() override { bg = {}; }
    int highlight = -1;                     // a node to ring (the node lane's hover)
private:
    static constexpr float kR = 150.f;
    juce::Image bg;
    float bgScale = 0.f;                    // the pixel scale the background was drawn at (the window's size can change it)
    Swarm idle;
    double lastT = 0.0;
    float idleTime = 0.f;
    bool grabbing = false, dropHot = false;
    struct Ripple { float x, y; double t; };
    std::vector<Ripple> ripples;
    std::array<std::array<juce::Point<float>, 8 * kMaxNodes>, kMaxVoices> trail {};
    std::array<int, kMaxVoices> trailNote {};
    std::array<int, kMaxVoices> trailCount {};
    std::array<std::array<float, kMaxNodes>, kMaxVoices> lastHit {};
    void setObserver (juce::Point<float> p);
    juce::Point<float> toPx (float x, float y) const { return { getWidth() * 0.5f + x * kR, getHeight() * 0.5f + y * kR }; }
};

class TimbreView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class PitchView : public Canvas
{
public:
    using Canvas::Canvas;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
};
class FmView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class NetView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class FoldView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class FilterView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class AmpView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
} // namespace mz::ui
