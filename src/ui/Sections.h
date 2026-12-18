// majonez: the seven sections (voices, timbre, filter, envelope, field, motion, trigger), one line each with its
// main value; one open at a time, with its picture and its values as bars in the section's colour.
#pragma once
#include "SoundViews.h"

namespace mz::ui
{
// the wavetable: its frames stacked, the one you set in front, and where each node reads
class FramesView : public Canvas
{
public:
    explicit FramesView (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void()> onLoad;
private:
    std::unique_ptr<Pill> load;
};

// the Observer: how much it hears at each distance (reach and focus), each node a dot on the curve
class ReachView : public Canvas
{
public:
    using Canvas::Canvas;
    void paint (juce::Graphics&) override;
};

// the path the nodes take, at their speed (and in stop frames, with strobe)
class MotionView : public Canvas
{
public:
    using Canvas::Canvas;
    void paint (juce::Graphics&) override;
};

// the last hits, each in the colour of the node that hit
class TriggerView : public Canvas
{
public:
    TriggerView (UiHost& h, FieldView& f);
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void()> onLanes;
private:
    FieldView& field;
    std::unique_ptr<Pill> lanes;
};

class Sections : public juce::Component
{
public:
    Sections (UiHost& h, FieldView& field);
    void tick();
    void open (int k);
    int openIndex() const noexcept { return openK; }
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int)> onTouch;              // a value grabbed (the lane follows the node controls)
    std::function<void()> onLoadTable;
    std::function<void()> onLanes;               // the rhythm lanes' editor
    std::vector<Knob*> allBars() const;
    static constexpr int kHead = 36, kViz = 52;
private:
    UiHost& host;
    struct Sec
    {
        int id;
        std::vector<int> params;
        juce::Component holder;
        Canvas* viz = nullptr;
        std::vector<std::unique_ptr<Knob>> bars;
        juce::Path glyph;
        int contentH = 0;
    };
    std::array<std::unique_ptr<Sec>, 7> secs;
    std::unique_ptr<PitchView> pitch;
    std::unique_ptr<FramesView> frames;
    std::unique_ptr<FilterView> filter;
    std::unique_ptr<AmpView> amp;
    std::unique_ptr<ReachView> reach;
    std::unique_ptr<MotionView> motion;
    std::unique_ptr<TriggerView> trigger;
    int openK = 1, closingK = -1, hoverK = -1;
    bool envTrig = false;
    double openAt = -9.0, closeAt = -9.0;
    std::array<float, 7> shownH {};
    juce::String mainValue (int k) const;
    int headAt (float y) const;
};
} // namespace mz::ui
