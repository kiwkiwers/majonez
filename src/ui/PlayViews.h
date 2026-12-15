// majonez: the keys at the bottom, the bend and mod wheel strips, the level meter.
#pragma once
#include "Widgets.h"

namespace mz::ui
{
class Strip : public juce::Component
{
public:
    Strip (UiHost& h, bool isBend);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick();
private:
    UiHost& host;
    bool bend;
    float value = 0.f, shown = -1.f;
    void set (float y);
};

class Keys : public juce::Component, private juce::MidiKeyboardState::Listener
{
public:
    explicit Keys (UiHost& h);
    ~Keys() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick();
    bool latch = false;
    static constexpr int kLow = 21, kHigh = 108;          // all 88: A0 to C8
private:
    UiHost& host;
    int dragNote = -1;
    std::array<float, 128> flash {};
    std::array<bool, 128> latched {};
    std::array<bool, 128> soundingPrev {};
    int keyAt (juce::Point<float> p, float& velOut) const;
    juce::Rectangle<float> keyRect (int n) const;
    static bool isBlack (int n) { const int m = n % 12; return m == 1 || m == 3 || m == 6 || m == 8 || m == 10; }
    static int whiteIndex (int n);
    // (called on the audio thread for notes from the host, on this one for clicks: only an atomic flag is set)
    void handleNoteOn (juce::MidiKeyboardState*, int, int n, float) override { if (n >= 0 && n < 128) pressed[(size_t) n].store (true, std::memory_order_relaxed); }
    std::array<std::atomic<bool>, 128> pressed {};
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override {}
};

class Meter : public juce::Component
{
public:
    explicit Meter (UiHost& h) : host (h) {}
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void tick();
private:
    UiHost& host;
    float lv[2] {}, pk[2] {}, cpu = 0.f;
    double limitAt = -9.0;
};
} // namespace mz::ui
