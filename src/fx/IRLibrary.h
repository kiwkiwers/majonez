#pragma once
#include "Common.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <mutex>
#include <set>

namespace chimera
{
// Impulse responses for the IR loader: the factory set (shipped inside the plugin: swiezo.vst3/Contents/Resources/IRs)
// and your own, imported once and kept in Documents/świeżo/IRs, so they are there in every project without
// browsing for files. An IR is picked by its id: factory ids are 1..999 and never change, yours start at 1000.
struct IRInfo
{
    int id = 0;
    juce::String name, author, pack, category;    // category: caves, tunnels, pool, unusual, yours
    juce::File file;
    float seconds = 0.f;
    bool slowed = false, user = false;
    juce::String hash;                            // yours: identifies the audio when a project travels
};

struct IRAudio
{
    juce::AudioBuffer<float> buffer;              // 1 or 2 channels, as recorded
    double sampleRate = 48000.0;
};

class IRLibrary
{
public:
    static IRLibrary& get();
    static constexpr int kFirstUserId = 1000;

    std::vector<IRInfo> all();                    // factory first, then yours
    bool find (int id, IRInfo& out);
    int version() const noexcept { return ver.load(); }
    static juce::StringArray categories();       // the browser's chips: all, caves, tunnels, pool, unusual, slowed, yours

    // decoded audio (cached); nullptr if missing
    std::shared_ptr<const IRAudio> audio (int id);

    // your IRs
    int importFile (const juce::File& f, juce::String& error);                                   // returns the new id (or the existing one)
    int importAudio (const juce::String& name, const juce::AudioBuffer<float>& b, double sr, juce::String& error);
    bool rename (int id, const juce::String& newName);
    bool remove (int id);
    juce::File userDir();
    juce::File factoryDir();

    // a project carries the IRs of yours it uses, so it opens on another machine
    juce::ValueTree embed (const std::set<int>& ids);
    std::map<int, int> restoreEmbedded (const juce::ValueTree& t);       // embedded id -> id here

    // tests
    static void setFactoryDirForTests (const juce::File& d);

private:
    IRLibrary();
    void loadFactory();
    void loadUser();
    void saveUser();
    static juce::String hashOf (const juce::AudioBuffer<float>& b);
    std::recursive_mutex lock;
    std::vector<IRInfo> factory, user;
    int nextUserId = kFirstUserId;
    std::atomic<int> ver { 1 };
    struct Cached { std::shared_ptr<const IRAudio> a; juce::uint32 used = 0; };
    std::map<int, Cached> cache;
    juce::uint32 tick = 0;
    juce::AudioFormatManager formats;
};
} // namespace chimera
