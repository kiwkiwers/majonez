// majonez: the table library. Wavetables you keep in a folder (Documents/majonez/Tables, or one you choose), listed by
// what they sound like: the ones majonez knows (the Echo Sound Works tables) in its own categories with its picks
// marked, the rest by their folder. Nothing is copied: a table is read when you choose it.
#pragma once
#include "engine/Wavetable.h"

namespace mz
{
namespace lib
{
struct Known { const char* file; const char* name; int cat; bool pick; };
struct Merged { const char* name; int cat; std::vector<const char*> members; std::vector<const char*> frameNames; };
const std::vector<juce::String>& categories();      // in the order the browser lists them
const std::vector<Known>& known();
const std::vector<Merged>& merged();
}

struct LibEntry
{
    juce::String id;              // "b:<n>" majonez's own, "f:<path>" a file, "m:<name>" made from single cycles
    juce::String name, category;
    bool pick = false;
    int factory = -1;             // majonez's own: its table index
    juce::File file;
    int merged = -1;
    std::vector<juce::File> members;
};

class TableLibrary
{
public:
    static juce::File defaultFolder();               // Documents/majonez/Tables
    static const juce::String& ownCategory();        // "majonez" (the tables built in)
    // looks through the folder (and its folders) for tables: names only, nothing is read
    void scan (const juce::File& folder);
    const std::vector<LibEntry>& entries() const noexcept { return all; }
    juce::StringArray categoriesInUse() const;       // majonez's own first, the known ones in order, then the folders
    const LibEntry* find (const juce::String& id) const;
    juce::File folder;
    int filesFound = 0, knownFound = 0, copiesFound = 0;
    // builds an entry's table (any thread); nullptr and why, if it can't
    static std::unique_ptr<WaveTable> build (const LibEntry& e, juce::String& error);
    // a small picture: a few frames across the table, each `points` long, -1..1 (any thread)
    static std::vector<std::vector<float>> picture (const LibEntry& e, int frames = 6, int points = 48);
    // a table file's samples (mono) and its frame length (Serum's "clm " chunk; 0 if it doesn't say)
    static bool readFile (const juce::File& f, std::vector<float>& mono, int& frameLen, juce::String& error);
private:
    std::vector<LibEntry> all;
};
} // namespace mz
