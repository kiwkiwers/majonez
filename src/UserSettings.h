// majonez: your settings, the same in every project and every copy of majonez: whether the keyboard shows, the
// window's size, how the window is drawn, the field's "colour by", where you last loaded a wavetable from. Kept in
// a small file (Windows: %APPDATA%/majonez/majonez.settings; macOS: ~/Library/Application Support/majonez). What
// belongs to a sound stays with the sound.
#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace mz
{
class UserSettings
{
public:
    UserSettings();
    ~UserSettings();
    bool keyboard() const;                        // the keyboard under the sources
    void setKeyboard (bool on);
    int drawing() const;                          // 0 software (steady), 1 the graphics card (Windows: Direct2D)
    void setDrawing (int d);
    float scale() const;                          // the window's size (1 = 1200 wide); 0: never set
    void setScale (float s);
    int colourBy() const;                         // the field: 0 note, 1 voice, 2 level
    void setColourBy (int m);
    juce::String tableFolder() const;
    void setTableFolder (const juce::String& f);
    juce::String sampleFolder() const;                  // where you last loaded a recording from
    void setSampleFolder (const juce::String& f);
    juce::String libraryFolder() const;                 // where the table library is (empty: Documents/majonez/Tables)
    void setLibraryFolder (const juce::String& f);
    juce::StringArray tableFavourites() const;
    void setTableFavourites (const juce::StringArray& ids);
    juce::File file() const;
    static juce::File& fileForTests();            // (tests: a file of their own, set before the first window)
private:
    std::unique_ptr<juce::PropertiesFile> props;
    juce::InterProcessLock lock { "majonez settings" };
    void changed();
};
} // namespace mz
