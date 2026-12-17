// majonez: poly legato presets (after świeżo 2.16: the SIPS legato script's built-in settings, and świeżo's own)
#pragma once
#include "engine/Defs.h"

namespace mz
{
struct LegatoPreset
{
    juce::String name, group, help;
    std::vector<std::pair<int, float>> values;      // P:: and the real value; the other legato settings go to their defaults
};
const std::vector<LegatoPreset>& legatoPresets();
const std::vector<int>& legatoParams();
} // namespace mz
