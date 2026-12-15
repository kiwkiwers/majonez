#pragma once
// majonez (from świeżo 2.15): presets for single effects. A preset is one effect's settings: its type and the real
// value of every parameter that makes its sound. Left out: IN / OUT / LINK (they calibrate the effect to what goes
// into it, so they stay as you set them) and the performance switches (freeze, hold, echo cancel, listen ...), which
// a loaded preset always switches off. Factory presets are compiled in; yours are small XML files, one per preset,
// in Documents/majonez/Effect Presets/<effect>/, so they can be copied and shared.
#include "FXTypes.h"

namespace chimera
{
struct FXPreset
{
    int type = 0;
    juce::String name;
    std::vector<std::pair<juce::String, float>> values;   // local parameter id -> real value
    juce::String irName;                                  // the IR loader: the IR's name (your IRs' ids differ between machines)
    juce::String bank;                                    // factory: the menu section it is listed under
    juce::String note;                                    // factory: where the settings come from, what they are for
    bool factory = false;
    juce::File file;                                      // yours: where it lives
    bool has (const juce::String& id) const { for (auto& v : values) if (v.first == id) return true; return false; }
};

// the factory table (FXPresetsFactory.cpp): one row per preset, values as "id=value" (a real value in the
// parameter's own units; "@0.4" = the knob at 40% of its travel, as a manual's clock positions give it)
struct FactoryFXRow { int type; juce::String bank, name, note, values; };
void buildFactoryFXRows (std::vector<FactoryFXRow>& rows);

// what a preset holds of a type's parameters
bool isPresetParam (int type, const FXParamDef& d);
// IN / OUT / LINK: never touched by a preset
bool isTrimParam (const FXParamDef& d);

// the factory presets, all types, in menu order
const std::vector<FXPreset>& factoryFXPresets();
std::vector<FXPreset> factoryFXPresets (int type);
bool findFactoryFXPreset (int type, const juce::String& name, FXPreset& out);
// problems found while reading the factory table (unknown ids, values out of range): empty when all is well
const juce::StringArray& factoryFXPresetProblems();

// yours
juce::File fxPresetRoot();                                  // Documents/majonez/Effect Presets
juce::File fxPresetFolder (int type);                       // ... /<effect name>
std::vector<FXPreset> userFXPresets (int type);            // sorted by name
juce::File userFXPresetFile (int type, const juce::String& name);
juce::String safeFXPresetName (const juce::String& name);   // what can be a file name
juce::String uniqueFXPresetName (int type, const juce::String& base);
bool writeFXPreset (const FXPreset& p, const juce::File& f);
bool readFXPreset (const juce::File& f, FXPreset& out);
constexpr const char* kFXPresetExtension = ".mzfx";
// (tests: a folder of their own)
juce::File& fxPresetRootForTests();

// the value a preset gives parameter k of its type (the type's default where it says nothing)
float fxPresetValue (const FXPreset& p, int k);
// does an effect with these real values (one per parameter of p.type) sound like the preset
bool fxPresetMatches (const FXPreset& p, const std::vector<float>& real, bool onSend = false);   // on a send: its wet / dry left out
} // namespace chimera
