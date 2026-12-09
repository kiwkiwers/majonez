#include "FxShim.h"

namespace chimera
{
// Documents/majonez: presets and your own IRs
juce::File appDataDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("majonez");
    d.createDirectory();
    return d;
}
} // namespace chimera
