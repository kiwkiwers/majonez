// majonez: the rhythm lanes' editor (in the keyboard's row). Four lanes: on, which band of the swarm, how fast, how
// many steps, drawn or Euclidean; then the 16 steps: click for a hit, again for an accent, again for none; drag up or
// down on a step for its chance; right-click (or shift-click) for a ratchet.
#pragma once
#include "Widgets.h"
#include "../engine/Rhythm.h"

namespace mz::ui
{
class RhythmEditor : public juce::Component, private juce::Timer
{
public:
    explicit RhythmEditor (UiHost& h);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    std::function<void()> onClose;
    void reload();                                   // from the engine (a preset, undo)
private:
    UiHost& host;
    RhythmLanes r;
    std::unique_ptr<Pill> useP, closeP;
    juce::Rectangle<float> rowR (int l) const;
    juce::Rectangle<float> cellR (int l, int i) const;
    // the parts of a lane's row: on, band, rate, steps, mode, hits, turn
    juce::Rectangle<float> partR (int l, int part) const;
    int hoverL = -1, hoverI = -1, hoverPart = -1;
    int dragL = -1, dragI = -1;
    float dragY0 = 0.f; int dragC0 = 100;
    bool dragged = false;
    void push();
    void partMenu (int l, int part);
    void timerCallback() override;
    juce::String lastSig;
};
} // namespace mz::ui
