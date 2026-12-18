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
    void mouseExit (const juce::MouseEvent&) override { hoverSlot = -1; hoverAdd = -1; repaint(); }
    void tick();
    int selected = 0;                                  // the slot whose controls show below
    std::function<void (int chain, juce::Rectangle<int> anchor)> onAdd;
    std::function<void (int slot, juce::Rectangle<int> anchor)> onReplace;   // the picker, to put another effect in its place
    std::function<void (int slot)> onSavePreset;                            // the open effect's preset bar: save as
    std::function<void()> onSelect;
    // the right-click menu (and the keys: delete, ctrl+C / V / D) on the effect in `slot`
    void contextMenu (int slot, juce::Point<float> at);
    void copy (int slot);
    void paste (int slot, bool after);
    void duplicate (int slot);
    void remove (int slot);
private:
    UiHost& host;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<Pill> place;                      // send A, B: by place (each node sends as much as it is near the send's marker)
    juce::String lastSig;                              // what the chain looked like when last drawn
    int hoverSlot = -1, hoverAdd = -1, dragSlot = -1;
    float dragX = 0.f, dragStartX = 0.f;
    bool moved = false;
    juce::Rectangle<float> slotRect (int slot) const;
    juce::Rectangle<float> dotRect (int slot) const { auto r = slotRect (slot); return { r.getRight() - 17.f, r.getY() + 5.f, 12.f, 12.f }; }
    juce::Rectangle<float> addRect (int chain) const;
    int count (int chain) const;
    std::vector<juce::Point<float>> path (int kind) const;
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

// the open effect's picture: what it is doing to the sound now. It listens to the effect's own input and output (and,
// where the effect keeps them, its inner workings: BAGNO's random steps, OVER's receiver, GON's delay, the compressor)
class FxVis : public juce::Component
{
public:
    explicit FxVis (UiHost& h);
    ~FxVis() override;
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick (int slot);
    void stopListening();                              // (the effects page is not shown)
    static constexpr int kBands = 48;
private:
    UiHost& host;
    int slot = -1;
    struct Pt { float x, y, vx, vy, a, r; };
    std::vector<Pt> pts;
    float level = 0.f, grS = 0.f;
    juce::Random rnd;
    float get (const char* id) const;               // the effect's setting (real units)
    int choice (const char* id) const;
    // what it hears
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> work;
    std::array<float, kBands> specIn {}, specOut {}, resp {};    // dB: in, out, and out against in (where something goes in)
    std::array<float, 512> envIn {}, envOut {};                  // how loud, in and out, over the last seconds (oldest first)
    std::vector<juce::Point<float>> scope;                       // the last moments of the output, left against right
    float srNow = 48000.f;
    bool heard = false;                                          // anything came through lately
    void listen();
    bool paintLive (juce::Graphics& g, int type, float w, float h);
};

// an effect's presets: previous / next, the menu (the factory's by bank, then yours), save. A dot: one of the
// factory's; a star: changed since it was loaded
class FxPresetBar : public juce::Component
{
public:
    explicit FxPresetBar (UiHost& h) : host (h) {}
    void setSlot (int s) { if (s != slot) { slot = s; cacheKey.clear(); tick(); } }
    void tick();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;
    void menu();
    void step (int dir);
    void save();
    void saveAs (const juce::String& suggestion, const juce::File& replacing = {});
    void rename();
    void remove();
    void load (const chimera::FXPreset& p);
    // every preset for one effect: the factory's, then yours
    static std::vector<chimera::FXPreset> listFor (int type);
    // the presets as menu items (ids from `base`), with the factory's banks as headers; the one in use ticked
    static void addItems (juce::PopupMenu& m, const std::vector<chimera::FXPreset>& list, const MajonezProcessor::FXPresetTag& tag, int base);
    std::function<void()> onLoaded;
private:
    UiHost& host;
    int slot = -1, hover = -1;
    juce::String name, cacheKey;
    bool factory = false, modified = false, found = false;
    chimera::FXPreset cached;
    juce::Rectangle<int> prevR, nameR, nextR, saveR;
    bool currentPreset (chimera::FXPreset& out);
    int partAt (juce::Point<int> p) const;
    void writeAndTag (chimera::FXPreset p, const juce::File& f, const juce::File& replacing);
};

class FxPanel : public juce::Component
{
public:
    explicit FxPanel (UiHost& h);
    FxPresetBar presets;
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick (int slot);
    void stopListening() { vis.stopListening(); }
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
