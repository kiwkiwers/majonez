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
    void mouseEnter (const juce::MouseEvent&) override { if (help.isNotEmpty()) host.showHelpIn (help, accent); }
    // inside a section: drawn straight on the window in the section's colour (no box of its own)
    void setLook (juce::Colour c, bool bareLook) { accent = c; bare = bareLook; repaint(); }
protected:
    juce::Colour accent { 0xffFFD60A };
    bool bare = false;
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
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resized() override { bg = {}; }
    int highlight = -1;                     // a node to ring (the node lane's hover)
    std::function<void (int)> onColourMode; // the "colour by" switch
    // the hits of the last seconds (for the trigger's picture): when, and in which colour
    struct HitMark { double t; juce::Colour c; };
    std::vector<HitMark> hits;
    void pointAtForTests (juce::Point<float> p) { mouse = p; }
private:
    float kR() const noexcept { return 150.f * (float) getWidth() / 568.f; }   // pixels per field unit (the engine's field is 568 x 330 of them at 150)
    juce::Image bg;
    float bgScale = 0.f;                    // the pixel scale the background was drawn at (the window's size can change it)
    Swarm idle;
    VoiceView idleSplit;                    // ... and how it is split (refract), with nothing playing
    std::array<float, kMaxNodes> idlePsi {};
    int splitsShown = 0;                    // how many are split just now, all notes together
    void splitIdle (float dt);
    void drawSplit (juce::Graphics& g, int voice, const VoiceView& vv, int i, juce::Point<float> p, juce::Colour hue, float level, bool isIdle);
    double lastT = 0.0;
    float idleTime = 0.f;
    bool grabbing = false, dropHot = false;
    int dragMark = -1;                                   // sends by place: the marker being dragged (0 A, 1 B)
    bool drawing = false;                                // moves: your path, a new loop being drawn
    std::vector<juce::Point<float>> stroke;              // ... as drawn (knob units)
    bool onPathMiddle (juce::Point<float> p) const;
    int markAt (juce::Point<float> p) const;
    struct Ripple { float x, y; double t; juce::Colour c; };
    std::vector<Ripple> ripples;
    std::array<std::array<juce::Point<float>, 8 * kMaxNodes>, kMaxVoices> trail {};
    std::array<int, kMaxVoices> trailNote {};
    std::array<int, kMaxVoices> trailCount {};
    std::array<std::array<float, kMaxNodes>, kMaxVoices> lastHit {};
    std::array<std::array<double, kMaxNodes>, kMaxVoices> hitAt {};
    // the node under the pointer, and its card
    juce::Point<float> mouse { -1.f, -1.f };
    int cardV = -1, cardN = -1, cardNote = -1;
    double cardAt = -9.0;
    std::array<juce::Rectangle<float>, 3> modeBox {};
    void setObserver (juce::Point<float> p);
    juce::Point<float> toPx (float x, float y) const { return { getWidth() * 0.5f + x * kR(), getHeight() * 0.5f + y * kR() }; }
    void findCard();
};

class PitchView : public Canvas
{
public:
    using Canvas::Canvas;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
private:
    int hoverStep = -100;
    bool hovering = false;
    int stepAt (float x) const;
    struct Key { int step, midi; bool black, inRange; juce::Rectangle<float> r; };
    std::vector<Key> keys() const;                // the picker's keys (scale: C to B; intervals: two octaves up from the note)
    int keyAt (juce::Point<float> p) const;       // its step (-100: none)
    bool lit (int step) const;                    // a note the nodes can land on
};
class FilterView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
class AmpView : public Canvas { public: using Canvas::Canvas; void paint (juce::Graphics&) override; };
} // namespace mz::ui
