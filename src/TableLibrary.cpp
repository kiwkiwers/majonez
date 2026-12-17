#include "TableLibrary.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

namespace mz
{
juce::File TableLibrary::defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("majonez").getChildFile ("Tables");
}

const juce::String& TableLibrary::ownCategory() { static const juce::String s ("majonez"); return s; }

bool TableLibrary::readFile (const juce::File& file, std::vector<float>& mono, int& frameLen, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr) { error = "majonez can't read " + file.getFileName(); return false; }
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, 1 << 21);
    if (n < 8) { error = file.getFileName() + " is empty"; return false; }
    juce::AudioBuffer<float> buf ((int) r->numChannels, n);
    r->read (&buf, 0, n, 0, true, true);
    mono.assign ((size_t) n, 0.f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < n; ++i) mono[(size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
    // a Serum table says how long its frames are, in a "clm " chunk: "<!>2048 ..."
    frameLen = 0;
    if (file.hasFileExtension ("wav;wave"))
    {
        juce::FileInputStream in (file);
        if (in.openedOk())
        {
            juce::MemoryBlock head;
            in.readIntoMemoryBlock (head, 1 << 16);
            const auto* d = (const char*) head.getData();
            const size_t sz = head.getSize();
            for (size_t i = 0; i + 24 < sz; ++i)
                if (d[i] == 'c' && d[i + 1] == 'l' && d[i + 2] == 'm' && d[i + 3] == ' ')
                {
                    const juce::String text (juce::CharPointer_ASCII (d + i + 8), 12);
                    if (text.startsWith ("<!>")) frameLen = text.substring (3).getIntValue();
                    break;
                }
        }
        if (frameLen < 16 || frameLen > 8192) frameLen = 0;
    }
    return true;
}

void TableLibrary::scan (const juce::File& dir)
{
    folder = dir;
    all.clear();
    filesFound = knownFound = copiesFound = 0;
    // majonez's own
    const auto& names = Wavetables::names();
    for (int i = 0; i < Wavetables::get().count(); ++i)
    {
        LibEntry e;
        e.id = "b:" + juce::String (i); e.name = names[i]; e.category = ownCategory(); e.factory = i;
        all.push_back (std::move (e));
    }
    if (! dir.isDirectory()) return;
    // the catalogue, by file name
    std::map<juce::String, const lib::Known*> byName;
    for (const auto& k : lib::known()) byName[juce::String (k.file).trim().toLowerCase()] = &k;
    std::map<juce::String, juce::File> seen;            // the known ones found (for the tables made from them)
    std::vector<LibEntry> files;
    for (const auto& f : dir.findChildFiles (juce::File::findFiles, true, "*.wav;*.wave;*.aif;*.aiff;*.flac"))
    {
        if (f.getFileName().startsWithChar ('.')) continue;
        ++filesFound;
        const auto key = f.getFileNameWithoutExtension().trim().toLowerCase();
        LibEntry e;
        e.id = "f:" + f.getFullPathName();
        e.file = f;
        if (auto it = byName.find (key); it != byName.end())
        {
            const auto& k = *it->second;
            if (seen.count (key) != 0) continue;            // the same table twice
            ++knownFound;
            if (k.cat < 0) { ++copiesFound; continue; }      // a copy of another
            seen[key] = f;
            e.name = k.name; e.category = lib::categories()[(size_t) k.cat]; e.pick = k.pick;
        }
        else
        {
            // not known: its folder's name, and its own (without the maker's prefix)
            e.name = f.getFileNameWithoutExtension().replace ("_", " ").trim();
            const auto parent = f.getParentDirectory();
            e.category = parent == dir ? juce::String ("yours") : parent.getFileName().toLowerCase();
        }
        files.push_back (std::move (e));
    }
    // the tables made from single cycles (when their cycles are there)
    for (int m = 0; m < (int) lib::merged().size(); ++m)
    {
        const auto& mg = lib::merged()[(size_t) m];
        LibEntry e;
        for (const char* mem : mg.members)
            if (auto it = seen.find (juce::String (mem).trim().toLowerCase()); it != seen.end()) e.members.push_back (it->second);
        if (e.members.size() < 2) continue;
        e.id = juce::String ("m:") + mg.name; e.name = mg.name; e.category = lib::categories()[(size_t) mg.cat]; e.pick = true; e.merged = m;
        all.push_back (std::move (e));
    }
    // in each category: the picks first, then by name
    std::stable_sort (files.begin(), files.end(), [] (const LibEntry& a, const LibEntry& b) {
        if (a.category != b.category) return a.category < b.category;
        if (a.pick != b.pick) return a.pick;
        return a.name.compareNatural (b.name) < 0;
    });
    for (auto& e : files) all.push_back (std::move (e));
}

juce::StringArray TableLibrary::categoriesInUse() const
{
    juce::StringArray out, others;
    out.add (ownCategory());
    for (const auto& c : lib::categories())
        for (const auto& e : all) if (e.category == c) { out.add (c); break; }
    for (const auto& e : all) if (! out.contains (e.category) && ! others.contains (e.category)) others.add (e.category);
    others.sortNatural();
    out.addArray (others);
    return out;
}

const LibEntry* TableLibrary::find (const juce::String& id) const
{
    for (const auto& e : all) if (e.id == id) return &e;
    return nullptr;
}

std::unique_ptr<WaveTable> TableLibrary::build (const LibEntry& e, juce::String& error)
{
    if (e.factory >= 0) { error = "built in"; return nullptr; }
    if (e.merged >= 0)
    {
        // one cycle from each synth, turned to start alike, morphed one into the next
        const auto& mg = lib::merged()[(size_t) e.merged];
        std::vector<std::vector<float>> keys;
        juce::StringArray names;
        for (size_t k = 0; k < e.members.size(); ++k)
        {
            std::vector<float> mono; int fl = 0;
            juce::String err;
            if (! readFile (e.members[k], mono, fl, err)) continue;
            const int len = fl > 0 ? fl : (int) std::min<size_t> (mono.size(), (size_t) WaveTable::kSize);
            if ((int) mono.size() < len || len < 16) continue;
            keys.emplace_back (mono.begin(), mono.begin() + len);
            const auto stem = e.members[k].getFileNameWithoutExtension().trim().toLowerCase();
            juce::String fn;
            for (size_t i = 0; i < mg.members.size(); ++i) if (juce::String (mg.members[i]).trim().toLowerCase() == stem) fn = mg.frameNames[i];
            names.add (fn.isNotEmpty() ? fn.replace ("  ", " ") : stem);
        }
        if (keys.size() < 2) { error = "the cycles for " + e.name + " are missing"; return nullptr; }
        const int per = std::max (1, 63 / ((int) keys.size() - 1));
        auto t = WaveTable::morphOf (e.name, keys, per * ((int) keys.size() - 1) + 1, true, true);
        if (t == nullptr) { error = "could not make " + e.name; return nullptr; }
        // each frame named by the synth nearest to it
        const int n = t->frames();
        for (int f = 0; f < n; ++f)
            t->frameNames.add (names[juce::jlimit (0, names.size() - 1, (int) std::lround ((double) f / std::max (1, n - 1) * (names.size() - 1)))]);
        return t;
    }
    std::vector<float> mono; int frameLen = 0;
    if (! readFile (e.file, mono, frameLen, error)) return nullptr;
    auto t = WaveTable::fromAudio (e.name.isNotEmpty() ? e.name : e.file.getFileNameWithoutExtension(), mono.data(), (int) mono.size(), frameLen);
    if (t == nullptr) error = "no wavetable in " + e.file.getFileName();
    return t;
}

std::vector<std::vector<float>> TableLibrary::picture (const LibEntry& e, int frames, int points)
{
    std::vector<std::vector<float>> out;
    auto addCycle = [&] (const float* c, int len) {
        std::vector<float> p ((size_t) points);
        float pk = 1e-6f;
        for (int i = 0; i < points; ++i) { p[(size_t) i] = c[(int) ((double) i / points * len)]; pk = std::max (pk, std::abs (p[(size_t) i])); }
        for (auto& v : p) v /= pk;
        out.push_back (std::move (p));
    };
    if (e.factory >= 0)
    {
        const auto& t = Wavetables::get()[e.factory];
        std::vector<float> c ((size_t) points);
        for (int k = 0; k < frames; ++k)
        {
            t.preview (frames > 1 ? (float) k / (float) (frames - 1) : 0.f, c.data(), points);
            addCycle (c.data(), points);
        }
        return out;
    }
    if (e.merged >= 0)
    {
        for (size_t k = 0; k < e.members.size() && (int) out.size() < frames; ++k)
        {
            std::vector<float> mono; int fl = 0; juce::String err;
            if (readFile (e.members[k], mono, fl, err)) addCycle (mono.data(), fl > 0 ? std::min (fl, (int) mono.size()) : std::min ((int) mono.size(), WaveTable::kSize));
        }
        return out;
    }
    std::vector<float> mono; int fl = 0; juce::String err;
    if (! readFile (e.file, mono, fl, err)) return out;
    const int len = fl > 0 ? fl : ((int) mono.size() % WaveTable::kSize == 0 ? WaveTable::kSize : (int) mono.size());
    const int n = std::max (1, (int) mono.size() / std::max (1, len));
    for (int k = 0; k < std::min (frames, n); ++k)
    {
        const int f = n <= 1 ? 0 : (int) std::lround ((double) k / std::max (1, std::min (frames, n) - 1) * (n - 1));
        addCycle (mono.data() + (size_t) f * (size_t) len, len);
    }
    return out;
}
} // namespace mz
