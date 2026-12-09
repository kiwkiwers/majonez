// What the świeżo effects need from świeżo's parameter system, and nothing more: majonez keeps every effect
// slot's settings as 28 normalised numbers (with the modulation already added) and hands each effect a view of them.
#pragma once
#include "Common.h"

namespace chimera
{
constexpr int kFXSlotParams = 28;

enum class PType { Float, Choice, Bool };

struct ParamDef
{
    juce::String id, name, shortName, group;
    PType type = PType::Float;
    float min = 0.f, max = 1.f, def = 0.f, centre = 0.f;   // centre != 0 -> skewed range
    juce::StringArray choices;
    juce::String unit;          // "", "%", "dB", "Hz", "ms", "s", "st", "ct", "x", "bipolar%"
    bool modulatable = true;
    bool randomizable = true;
    bool integer = false;
    bool fx = false;
    bool pops = false;
};

// a slot's parameters, normalised 0..1
struct ParamView
{
    const float* n = nullptr;
    inline float norm (int p) const noexcept { return clamp01 (n[p]); }
};
} // namespace chimera
