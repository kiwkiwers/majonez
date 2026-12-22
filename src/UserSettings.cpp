#include "UserSettings.h"

namespace mz
{
UserSettings::UserSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "majonez";
    o.filenameSuffix = ".settings";
    o.folderName = "majonez";
    o.osxLibrarySubFolder = "Application Support";
    o.storageFormat = juce::PropertiesFile::storeAsXML;
    o.millisecondsBeforeSaving = 400;
    o.processLock = &lock;
    // (tests keep theirs apart)
    if (fileForTests() != juce::File()) props = std::make_unique<juce::PropertiesFile> (fileForTests(), o);
    else props = std::make_unique<juce::PropertiesFile> (o);
}

juce::File& UserSettings::fileForTests() { static juce::File f; return f; }

UserSettings::~UserSettings() { if (props != nullptr) props->saveIfNeeded(); }

void UserSettings::changed() { if (props != nullptr) props->setNeedsToBeSaved (true); }
juce::File UserSettings::file() const { return props != nullptr ? props->getFile() : juce::File(); }

bool UserSettings::keyboard() const { return props == nullptr || props->getBoolValue ("keyboard", true); }
void UserSettings::setKeyboard (bool on) { if (props != nullptr) { props->setValue ("keyboard", on); changed(); } }
int UserSettings::drawing() const { return props != nullptr ? juce::jlimit (0, 1, props->getIntValue ("drawing", 0)) : 0; }
void UserSettings::setDrawing (int d) { if (props != nullptr) { props->setValue ("drawing", juce::jlimit (0, 1, d)); changed(); } }
float UserSettings::scale() const { return props != nullptr ? (float) props->getDoubleValue ("scale", 0.0) : 0.f; }
void UserSettings::setScale (float s) { if (props != nullptr && s >= 0.75f && s <= 2.f) { props->setValue ("scale", (double) s); changed(); } }
int UserSettings::colourBy() const { return props != nullptr ? juce::jlimit (0, 2, props->getIntValue ("colourBy", 0)) : 0; }
void UserSettings::setColourBy (int m) { if (props != nullptr) { props->setValue ("colourBy", juce::jlimit (0, 2, m)); changed(); } }
juce::String UserSettings::tableFolder() const { return props != nullptr ? props->getValue ("tableFolder", {}) : juce::String(); }
juce::String UserSettings::sampleFolder() const { return props != nullptr ? props->getValue ("sampleFolder", {}) : juce::String(); }
void UserSettings::setSampleFolder (const juce::String& f) { if (props != nullptr) { props->setValue ("sampleFolder", f); changed(); } }
void UserSettings::setTableFolder (const juce::String& f) { if (props != nullptr) { props->setValue ("tableFolder", f); changed(); } }
juce::String UserSettings::libraryFolder() const { return props != nullptr ? props->getValue ("libraryFolder", {}) : juce::String(); }
void UserSettings::setLibraryFolder (const juce::String& f) { if (props != nullptr) { props->setValue ("libraryFolder", f); changed(); } }
juce::StringArray UserSettings::tableFavourites() const
{
    return props != nullptr ? juce::StringArray::fromTokens (props->getValue ("tableFavourites", {}), "|", "") : juce::StringArray();
}
void UserSettings::setTableFavourites (const juce::StringArray& ids) { if (props != nullptr) { props->setValue ("tableFavourites", ids.joinIntoString ("|")); changed(); } }
} // namespace mz
