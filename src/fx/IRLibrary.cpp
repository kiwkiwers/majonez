#include "IRLibrary.h"
#include <set>

namespace chimera
{
namespace
{
juce::File& testFactoryDir() { static juce::File f; return f; }
constexpr int kMaxSeconds = 30;
}

void IRLibrary::setFactoryDirForTests (const juce::File& d) { testFactoryDir() = d; }

IRLibrary& IRLibrary::get()
{
    static IRLibrary lib;
    return lib;
}

IRLibrary::IRLibrary()
{
    formats.registerBasicFormats();
    loadFactory();
    loadUser();
}

juce::StringArray IRLibrary::categories() { return { "all", "caves", "tunnels", "pool", "unusual", "slowed", "yours" }; }

juce::File IRLibrary::factoryDir()
{
    if (testFactoryDir() != juce::File()) return testFactoryDir();
    const auto env = juce::SystemStats::getEnvironmentVariable ("MAJONEZ_IRS", {});
    if (env.isNotEmpty()) return juce::File (env);
    // inside the bundle: swiezo.vst3/Contents/x86_64-win/swiezo.vst3 -> swiezo.vst3/Contents/Resources/IRs
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto d = exe.getParentDirectory(); d.exists() && ! d.isRoot(); d = d.getParentDirectory())
    {
        const auto r = d.getChildFile ("Resources").getChildFile ("IRs");
        if (r.getChildFile ("irs.tsv").existsAsFile()) return r;
        if (d.getFileName().endsWithIgnoreCase (".vst3")) break;
    }
   #ifdef MAJONEZ_DEV_IRS
    return juce::File (MAJONEZ_DEV_IRS);
   #else
    return exe.getParentDirectory().getChildFile ("IRs");
   #endif
}

juce::File IRLibrary::userDir()
{
    auto d = appDataDir().getChildFile ("IRs");
    d.createDirectory();
    return d;
}

void IRLibrary::loadFactory()
{
    factory.clear();
    const auto dir = factoryDir();
    juce::StringArray lines;
    dir.getChildFile ("irs.tsv").readLines (lines);
    for (auto& l : lines)
    {
        if (l.startsWith ("#") || l.trim().isEmpty()) continue;
        auto c = juce::StringArray::fromTokens (l, "\t", "");
        if (c.size() < 8) continue;
        IRInfo i;
        i.id = c[0].getIntValue(); i.author = c[1]; i.pack = c[2]; i.category = c[3]; i.name = c[4];
        i.file = dir.getChildFile (c[5]); i.seconds = c[6].getFloatValue(); i.slowed = c[7].getIntValue() != 0;
        if (i.id > 0 && i.id < kFirstUserId) factory.push_back (i);
    }
}

void IRLibrary::loadUser()
{
    user.clear();
    auto xml = juce::XmlDocument::parse (userDir().getChildFile ("index.xml"));
    if (xml == nullptr) return;
    nextUserId = juce::jmax (kFirstUserId, xml->getIntAttribute ("next", kFirstUserId));
    for (auto* e : xml->getChildWithTagNameIterator ("IR"))
    {
        IRInfo i;
        i.id = e->getIntAttribute ("id");
        i.name = e->getStringAttribute ("name");
        i.file = userDir().getChildFile (e->getStringAttribute ("file"));
        i.seconds = (float) e->getDoubleAttribute ("seconds");
        i.hash = e->getStringAttribute ("hash");
        i.author = "you"; i.pack = "yours"; i.category = "yours"; i.user = true;
        if (i.id >= kFirstUserId && i.file.existsAsFile()) { user.push_back (i); nextUserId = juce::jmax (nextUserId, i.id + 1); }
    }
}

void IRLibrary::saveUser()
{
    juce::XmlElement x ("SwiezoIRs");
    x.setAttribute ("next", nextUserId);
    for (auto& i : user)
    {
        auto* e = x.createNewChildElement ("IR");
        e->setAttribute ("id", i.id); e->setAttribute ("name", i.name); e->setAttribute ("file", i.file.getFileName());
        e->setAttribute ("seconds", (double) i.seconds); e->setAttribute ("hash", i.hash);
    }
    x.writeTo (userDir().getChildFile ("index.xml"));
    ver.fetch_add (1);
}

std::vector<IRInfo> IRLibrary::all()
{
    std::lock_guard<std::recursive_mutex> g (lock);
    auto v = factory;
    v.insert (v.end(), user.begin(), user.end());
    return v;
}

bool IRLibrary::find (int id, IRInfo& out)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    for (auto* list : { &factory, &user })
        for (auto& i : *list) if (i.id == id) { out = i; return true; }
    return false;
}

std::shared_ptr<const IRAudio> IRLibrary::audio (int id)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    ++tick;
    auto it = cache.find (id);
    if (it != cache.end()) { it->second.used = tick; return it->second.a; }
    IRInfo info;
    if (! find (id, info)) return nullptr;
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (info.file));
    if (r == nullptr) return nullptr;
    auto a = std::make_shared<IRAudio>();
    const int n = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * kMaxSeconds));
    a->buffer.setSize ((int) juce::jlimit (1u, 2u, r->numChannels), n);
    r->read (&a->buffer, 0, n, 0, true, a->buffer.getNumChannels() > 1);
    a->sampleRate = r->sampleRate;
    if (cache.size() >= 16)
    {
        auto oldest = cache.begin();
        for (auto c = cache.begin(); c != cache.end(); ++c) if (c->second.used < oldest->second.used) oldest = c;
        cache.erase (oldest);
    }
    cache[id] = { a, tick };
    return a;
}

juce::String IRLibrary::hashOf (const juce::AudioBuffer<float>& b)
{
    juce::MemoryOutputStream m;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i) m.writeShort ((short) juce::roundToInt (juce::jlimit (-1.f, 1.f, b.getSample (c, i)) * 32000.f));
    // FNV-1a, 64 bit, over the 16-bit samples (robust to a 24-bit FLAC round trip), plus the length
    juce::uint64 h = 0xcbf29ce484222325ull;
    auto* d = static_cast<const juce::uint8*> (m.getData());
    for (size_t i = 0; i < m.getDataSize(); ++i) { h ^= d[i]; h *= 0x100000001b3ull; }
    return juce::String::toHexString ((juce::int64) h) + "-" + juce::String ((int) m.getDataSize());
}

int IRLibrary::importFile (const juce::File& f, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f));
    if (r == nullptr) { error = "can't read " + f.getFileName(); return -1; }
    juce::AudioBuffer<float> b ((int) juce::jlimit (1u, 2u, r->numChannels),
                                (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * kMaxSeconds)));
    r->read (&b, 0, b.getNumSamples(), 0, true, b.getNumChannels() > 1);
    return importAudio (f.getFileNameWithoutExtension(), b, r->sampleRate, error);
}

int IRLibrary::importAudio (const juce::String& nameIn, const juce::AudioBuffer<float>& b, double sr, juce::String& error)
{
    if (b.getNumSamples() < 8 || sr <= 0) { error = "that file has no audio"; return -1; }
    const auto h = hashOf (b);
    std::lock_guard<std::recursive_mutex> g (lock);
    for (auto& i : user) if (i.hash == h) return i.id;              // already here
    IRInfo i;
    i.id = nextUserId++;
    i.name = nameIn.trim().isEmpty() ? juce::String ("ir ") + juce::String (i.id) : nameIn.trim();
    i.file = userDir().getChildFile (juce::String (i.id) + ".flac");
    i.seconds = (float) (b.getNumSamples() / sr);
    i.hash = h;
    i.author = "you"; i.pack = "yours"; i.category = "yours"; i.user = true;
    i.file.deleteFile();
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::FileOutputStream> os (i.file.createOutputStream());
        if (os == nullptr) { error = "can't write to " + userDir().getFullPathName(); return -1; }
        std::unique_ptr<juce::AudioFormatWriter> w (flac.createWriterFor (os.get(), juce::jlimit (8000.0, 192000.0, sr), (unsigned) b.getNumChannels(), 24, {}, 0));
        if (w == nullptr) { error = "can't encode the IR"; return -1; }
        os.release();
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    user.push_back (i);
    saveUser();
    return i.id;
}

bool IRLibrary::rename (int id, const juce::String& newName)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    for (auto& i : user)
        if (i.id == id && newName.trim().isNotEmpty()) { i.name = newName.trim(); saveUser(); return true; }
    return false;
}

bool IRLibrary::remove (int id)
{
    std::lock_guard<std::recursive_mutex> g (lock);
    for (size_t k = 0; k < user.size(); ++k)
        if (user[k].id == id)
        {
            user[k].file.deleteFile();
            user.erase (user.begin() + (std::ptrdiff_t) k);
            cache.erase (id);
            saveUser();
            return true;
        }
    return false;
}

juce::ValueTree IRLibrary::embed (const std::set<int>& ids)
{
    juce::ValueTree t ("UserIRs");
    std::lock_guard<std::recursive_mutex> g (lock);
    for (int id : ids)
        for (auto& i : user)
            if (i.id == id)
            {
                juce::MemoryBlock mb;
                if (! i.file.loadFileAsData (mb)) continue;
                juce::ValueTree e ("IR");
                e.setProperty ("id", i.id, nullptr); e.setProperty ("name", i.name, nullptr); e.setProperty ("hash", i.hash, nullptr);
                e.setProperty ("flac", mb.toBase64Encoding(), nullptr);
                t.appendChild (e, nullptr);
            }
    return t;
}

std::map<int, int> IRLibrary::restoreEmbedded (const juce::ValueTree& t)
{
    std::map<int, int> m;
    for (auto e : t)
    {
        const int id = e.getProperty ("id", 0);
        const auto hash = e.getProperty ("hash").toString();
        int here = -1;
        {
            std::lock_guard<std::recursive_mutex> g (lock);
            for (auto& i : user) if (i.hash == hash) here = i.id;
        }
        if (here < 0)
        {
            juce::MemoryBlock mb;
            if (! mb.fromBase64Encoding (e.getProperty ("flac").toString())) continue;
            juce::FlacAudioFormat flac;
            std::unique_ptr<juce::AudioFormatReader> r (flac.createReaderFor (new juce::MemoryInputStream (mb, false), true));
            if (r == nullptr) continue;
            juce::AudioBuffer<float> b ((int) juce::jlimit (1u, 2u, r->numChannels), (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, b.getNumChannels() > 1);
            juce::String err;
            here = importAudio (e.getProperty ("name").toString(), b, r->sampleRate, err);
        }
        if (here > 0) m[id] = here;
    }
    return m;
}
} // namespace chimera
