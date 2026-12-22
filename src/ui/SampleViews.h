// majonez: the recording. Its picture with its handles (start, end, the loop), small in the sample section and big in
// the editor that opens over the field, where it can be tuned by hand and looped closely.
#pragma once
#include "SoundViews.h"

namespace mz::ui
{
// the recording: drag its ends and its loop; the dots are the nodes, each where it reads. Big, it zooms
class WaveView : public Canvas
{
public:
    WaveView (UiHost& h, bool isBig);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void show (double a, double b);                        // the stretch it shows (0..1 of the recording)
    double shownFrom() const noexcept { return from; }
    double shownTo() const noexcept { return to; }
    juce::Rectangle<float> waveArea() const;
    float xOf (double u) const;
    double uAt (float x) const;
private:
    enum Grab { None, Start, End, LoopA, LoopB, Loop, Pan };
    const bool big;
    double from = 0.0, to = 1.0;
    Grab grab = None, hot = None;
    double grabU = 0.0, grabA = 0.0, grabB = 0.0;
    uint64_t shownHash = 0;
    juce::Path wave;
    juce::String waveSig, toneSig;
    juce::Image tones;                                     // partials: each a line, brighter where louder
    Grab grabAt (juce::Point<float> p) const;
    void buildWave (const Sample& s, juce::Rectangle<float> r);
    void buildTones (const Sample& s, juce::Rectangle<float> r);
    void move (Grab g, double u, bool anywhere);
    void say (Grab g);
};

// the seam: the last moments before the loop end run into the first after its start, as they sound (the crossfade in)
class SeamView : public Canvas
{
public:
    explicit SeamView (UiHost& h);
    void paint (juce::Graphics&) override;
};

// the sample section's picture: the recording, and the ways into it
class SampleView : public Canvas
{
public:
    explicit SampleView (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick() override;
    std::function<void()> onLoad, onEdit;
private:
    WaveView wave;
    std::unique_ptr<Pill> load, edit;
};

// the editor
class SampleEditor : public juce::Component
{
public:
    explicit SampleEditor (UiHost& h);
    void tick();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    std::function<void()> onClose, onLoad;
    std::function<void (int)> onStep;                      // the next (1) or last (-1) sound in its folder
    std::function<void (int)> onTouch;
    WaveView& waveForTests() noexcept { return wave; }
private:
    UiHost& host;
    WaveView wave;
    SeamView seam;
    std::unique_ptr<IconButton> prev, next;
    std::unique_ptr<Pill> load, away, closeP, note, loop, all, whole;
    std::vector<std::unique_ptr<Knob>> bars;
    juce::Rectangle<int> overviewR;
    double grabbed = 0.0;
    int modeSeen = -1, loopSeen = -1;
    juce::String told;
    void place();
    juce::String about() const;
};
} // namespace mz::ui
