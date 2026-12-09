// majonez: what every synth parameter is (range, default, text, where modulation acts on it, its help line).
#pragma once
#include "Defs.h"
#include <functional>

namespace mz
{
enum class PKind : uint8_t { Float, Int, Choice, Bool };

struct ParamInfo
{
    juce::String id, name, group, help;
    PKind kind = PKind::Float;
    float min = 0.f, max = 1.f, def = 0.f;
    juce::StringArray choices;
    std::function<juce::String (float)> text;       // real value -> text ("1.2 kHz")
    Scope scope = Scope::None;                      // None: not a modulation target
    bool automatable = true;
    bool bipolar = false;                           // its knob draws from the middle
    float toNorm (float v) const noexcept { return max > min ? clamp01 ((v - min) / (max - min)) : 0.f; }
    float fromNorm (float n) const noexcept
    {
        float v = min + clamp01 (n) * (max - min);
        if (kind != PKind::Float) v = std::round (v);
        return v;
    }
    juce::String format (float v) const { return text ? text (v) : juce::String (v, 2); }
};

// the synth's own parameters, index = P::
const std::vector<ParamInfo>& synthParams();
const ParamInfo& synthParam (int p);

// the names of the 18 wavetable shapes
const juce::StringArray& waveNames();

// text helpers shared with the editor
juce::String timeText (float seconds);
juce::String hzText (float hz);
juce::String pctText (float v01);

// a parameter's host id: synth params by their id, slots as "m1_type", "m1_on", "m1_p0" .. ("a1": send A, "b1": send B)
juce::String paramId (int p);
juce::String slotPrefix (int slot);    // "m1" .. "m6", "a1" .. "a3", "b1" .. "b3"
int paramIndex (const juce::String& id);   // -1 if none

Scope targetScope (int p) noexcept;    // where modulation of parameter p acts (slot type / on: None)
} // namespace mz
