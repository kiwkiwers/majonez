// majonez: the ten sections (voices, timbre, sample, filter, envelope, field, motion, refract, rhythm, play), one line each with its
// main value; one open at a time (or none), with its picture and its values as bars in the section's colour. A bar that
// does nothing in the present setting is not shown (shape, size and spin with no Boundary; the poly legato controls).
#pragma once
#include "SoundViews.h"
#include "SampleViews.h"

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

// how notes play: one at a time or many, gliding or not, each taking over from the last (poly legato)
class PlayView : public Canvas
{
public:
    explicit PlayView (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    std::function<void()> onLegato;
private:
    std::unique_ptr<Pill> legato;
};

// refract: its five kinds as small pictures, side by side; a click picks one
class RefractView : public Canvas
{
public:
    using Canvas::Canvas;
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverK = -1; }
    void mouseUp (const juce::MouseEvent&) override;
private:
    static constexpr int kKinds = 5;
    int hoverK = -1;
    juce::Rectangle<float> cell (int k) const { return { (float) k * ((float) getWidth() + 4.f) / (float) kKinds, 2.f, ((float) getWidth() + 4.f) / (float) kKinds - 4.f, (float) getHeight() - 6.f }; }
    int cellAt (juce::Point<float> p) const { for (int k = 0; k < kKinds; ++k) if (cell (k).contains (p)) return k; return -1; }
};

class Sections : public juce::Component
{
public:
    Sections (UiHost& h, FieldView& field);
    void tick();
    void open (int k);
    int openIndex() const noexcept { return openK; }     // -1: all shut
    void toggle (int k);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int)> onTouch;              // a value grabbed (the lane follows the node controls)
    std::function<void (int)> onLoadTable;                 // 0 the table, 1 the second one
    std::function<void()> onLoadSample, onEditSample;   // the recording: a file, the editor
    std::function<void()> onLanes;               // the rhythm lanes' editor
    std::function<void()> onLegato;              // the poly legato pop-up (its presets and finer controls)
    std::vector<Knob*> allBars() const;
    static constexpr int kHead = 25, kViz = 52;
    static constexpr int kNum = 10;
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
    std::array<std::unique_ptr<Sec>, kNum> secs;
    std::unique_ptr<PitchView> pitch;
    std::unique_ptr<FramesView> frames;
    std::unique_ptr<SampleView> sample;
    std::unique_ptr<FilterView> filter;
    std::unique_ptr<AmpView> amp;
    std::unique_ptr<ReachView> reach;
    std::unique_ptr<MotionView> motion;
    std::unique_ptr<RefractView> refract;
    std::unique_ptr<TriggerView> trigger;
    std::unique_ptr<PlayView> play;
    int openK = 1, closingK = -1, hoverK = -1;
    bool envTrig = false, fmFirst = false;
    int netShown = 0;                      // 1 the first network fm, 2 pull, 3 the first ring
    double openAt = -9.0, closeAt = -9.0;
    std::array<float, kNum> shownH {};
    juce::String shownSig;                       // which bars are shown (they come and go with the setting)
    bool shown (int p) const;
    bool halfFirst (int p) const;                // it shares its cell with the one after it
    bool halfSecond (int p) const;
    juce::String shownNow() const;
    int heightOf (const Sec& s) const;
    juce::String mainValue (int k) const;
    int headAt (float y) const;
};
} // namespace mz::ui
