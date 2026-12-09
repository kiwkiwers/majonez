// majonez: presets. The factory ones are built here; yours live in Documents/majonez/Presets as .majonez files.
#include "PluginProcessor.h"
#include "fx/FXTypes.h"

namespace mz
{
namespace
{
struct Builder
{
    MajonezProcessor& p;
    void set (const char* id, float v) { const int i = paramIndex (id); jassert (i >= 0); if (i >= 0) p.setValue (i, v); }
    void fx (int slot, int type, std::initializer_list<std::pair<const char*, float>> vals = {})
    {
        p.setSlotType (slot, type);
        const auto& d = chimera::fxTypeParams (type);
        for (const auto& kv : vals)
            for (int k = 0; k < (int) d.size(); ++k)
                if (d[(size_t) k].def.id == kv.first) { p.setNorm (pSlotP (slot, k), d[(size_t) k].toNorm (kv.second)); break; }
    }
    void link (int src, const char* target, float lo, float hi, CurveKind c = CurveKind::Linear)
    {
        const int t = paramIndex (target);
        jassert (t >= 0);
        const int i = p.addLink (src, t);
        if (i < 0) return;
        p.links[(size_t) i].lo = lo; p.links[(size_t) i].hi = hi; p.links[(size_t) i].setCurve (c);
        p.linksChanged();
    }
    void fxLink (int src, int slot, const char* fxParam, float lo, float hi)
    {
        const auto& d = chimera::fxTypeParams (p.slotType (slot));
        for (int k = 0; k < (int) d.size(); ++k)
            if (d[(size_t) k].def.id == fxParam)
            {
                const int i = p.addLink (src, pSlotP (slot, k));
                if (i >= 0) { p.links[(size_t) i].lo = lo; p.links[(size_t) i].hi = hi; p.linksChanged(); }
                return;
            }
    }
};
constexpr int A0 = kMainSlots, B0 = kMainSlots + kSendSlots;

struct Factory { const char* name; const char* cat; void (*build) (Builder&); };
const Factory kFactory[] = {
    { "init", "simple", [] (Builder&) {} },
    { "mayo cloud", "pad", [] (Builder& b) {
        b.set ("shape", 0.55f); b.set ("scale", 0.86f); b.set ("spin", 0.12f); b.set ("warp", 0.24f); b.set ("speed", 0.34f); b.set ("chaos", 0.26f);
        b.set ("nodes", 32); b.set ("reach", 0.42f); b.set ("position", 3.4f); b.set ("spread", 0.32f); b.set ("cutoff", 0.64f); b.set ("res", 0.24f);
        b.set ("att", 0.22f); b.set ("dec", 0.42f); b.set ("sus", 0.68f); b.set ("rel", 0.48f); b.set ("net", 0.22f); b.set ("fold", 0.12f); b.set ("fm", 0.16f);
        b.link (Src::Field, "position", 0.f, 0.32f);
        b.link (Src::Field, "cutoff", 0.f, 0.24f);
        b.link (Src::Lfo1, "cutoff", -0.12f, 0.12f);
        b.link (Src::Env2, "fold", 0.f, 0.35f);
        b.fx (0, chimera::FXRain, { { "mix", 0.38f }, { "intensity", 0.45f } });
        b.fx (1, chimera::FXTape, { { "mix", 1.f } });
        b.fx (2, chimera::FXAmbient, { { "mix", 0.28f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.45f } });
        b.fx (B0, chimera::FXJurand);
        b.set ("sendA", 0.32f); b.set ("sendB", 0.2f); } },
    { "first light", "keys", [] (Builder& b) {
        b.set ("shape", 1.f); b.set ("scale", 0.8f); b.set ("spin", 0.05f); b.set ("warp", 0.1f); b.set ("speed", 0.3f); b.set ("chaos", 0.12f);
        b.set ("nodes", 24); b.set ("position", 14.2f); b.set ("spread", 0.12f); b.set ("fm", 0.34f); b.set ("ratio", 3.5f);
        b.set ("att", 0.04f); b.set ("dec", 0.45f); b.set ("sus", 0.3f); b.set ("rel", 0.5f); b.set ("cutoff", 0.74f); b.set ("net", 0.08f); b.set ("snap", 0);
        b.link (Src::Vel, "fm", 0.f, 0.3f, CurveKind::Exp);
        b.link (Src::Env2, "cutoff", 0.f, 0.15f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.35f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.22f }, { "size", 0.45f } });
        b.set ("sendA", 0.f); } },
    { "ring runner", "sequence", [] (Builder& b) {
        b.set ("shape", 2.f); b.set ("scale", 0.92f); b.set ("spin", 0.32f); b.set ("warp", 0.1f); b.set ("speed", 0.62f); b.set ("chaos", 0.08f);
        b.set ("nodes", 16); b.set ("ring", 0.6f); b.set ("position", 5.2f); b.set ("spread", 0.5f); b.set ("att", 0.f); b.set ("dec", 0.2f);
        b.set ("sus", 0.f); b.set ("rel", 0.3f); b.set ("fold", 0.25f); b.set ("trig", 1); b.set ("snap", 2); b.set ("speedSync", 9);
        b.link (Src::Hit, "cutoff", 0.f, 0.25f);
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.5f } });
        b.fx (B0, chimera::FXSpring, { { "mix", 1.f } });
        b.set ("sendA", 0.4f); b.set ("sendB", 0.25f); } },
    { "federal static", "texture", [] (Builder& b) {
        b.set ("shape", 3.f); b.set ("scale", 0.76f); b.set ("warp", 0.8f); b.set ("speed", 0.85f); b.set ("chaos", 0.9f); b.set ("nodes", 48);
        b.set ("reach", 0.3f); b.set ("position", 16.5f); b.set ("net", 0.7f); b.set ("netMode", 1); b.set ("fold", 0.4f); b.set ("cutoff", 0.48f);
        b.set ("res", 0.5f); b.set ("snap", 0);
        b.link (Src::NodeX, "cutoff", -0.15f, 0.15f);
        b.link (Src::Lfo3, "obsY", -0.25f, 0.25f);
        b.fx (0, chimera::FXSwamp);
        b.fx (1, chimera::FXIR, { { "mix", 0.3f } }); } },
    { "slow goldenrod", "atmosphere", [] (Builder& b) {
        b.set ("shape", 1.6f); b.set ("scale", 0.86f); b.set ("spin", -0.2f); b.set ("speed", 0.12f); b.set ("chaos", 0.35f); b.set ("nodes", 36);
        b.set ("position", 12.4f); b.set ("spread", 0.24f); b.set ("att", 0.8f); b.set ("rel", 0.85f); b.set ("cutoff", 0.5f); b.set ("fm", 0.12f);
        b.link (Src::Field, "position", 0.f, 0.2f);
        b.link (Src::Lfo2, "obsX", -0.3f, 0.3f, CurveKind::S);
        b.fx (0, chimera::FXTape, { { "model", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 2.f }, { "mix", 0.4f }, { "bloom", 0.6f } }); } },
    { "hail keys", "keys", [] (Builder& b) {
        b.set ("position", 4.f); b.set ("att", 0.02f); b.set ("dec", 0.3f); b.set ("sus", 0.2f); b.set ("rel", 0.35f); b.set ("cutoff", 0.7f);
        b.set ("nodes", 20); b.set ("speed", 0.5f);
        b.fx (0, chimera::FXRain, { { "weather", 1.f }, { "mix", 0.45f }, { "octaves", 2.f }, { "intensity", 0.6f } });
        b.fx (1, chimera::FXSpring, { { "mix", 0.25f } }); } },
    { "drift choir", "pad", [] (Builder& b) {
        b.set ("position", 9.5f); b.set ("spread", 0.45f); b.set ("snap", 1); b.set ("speed", 0.2f); b.set ("chaos", 0.4f); b.set ("att", 0.6f);
        b.set ("rel", 0.7f); b.set ("cutoff", 0.58f); b.set ("focus", 0.5f); b.set ("nodes", 40);
        b.link (Src::Field, "position", 0.f, 0.06f);
        b.link (Src::Lfo1, "obsX", -0.35f, 0.35f);
        b.fx (A0, chimera::FXKorale);
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("sendA", 0.3f); } },
    { "glass orbit", "bell", [] (Builder& b) {
        b.set ("position", 15.f); b.set ("trig", 1); b.set ("ring", 0.5f); b.set ("att", 0.f); b.set ("dec", 0.5f); b.set ("sus", 0.05f);
        b.set ("rel", 0.6f); b.set ("anchor", 0.35f); b.set ("snap", 1); b.set ("spread", 0.6f); b.set ("speed", 0.4f); b.set ("nodes", 12);
        b.fx (0, chimera::FXChorus, { { "mix", 0.3f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 2.f } });
        b.set ("sendA", 0.3f); } },
    { "diode bass", "bass", [] (Builder& b) {
        b.set ("mode", 2); b.set ("glide", 0.25f); b.set ("fmodel", 3); b.set ("cutoff", 0.35f); b.set ("res", 0.45f); b.set ("anchor", 0.6f);
        b.set ("nodes", 16); b.set ("position", 3.f); b.set ("octave", -1); b.set ("att", 0.02f); b.set ("dec", 0.3f); b.set ("sus", 0.6f); b.set ("rel", 0.2f);
        b.set ("e2a", 0.f); b.set ("e2d", 0.35f); b.set ("e2s", 0.f);
        b.link (Src::Env2, "cutoff", 0.f, 0.35f, CurveKind::Exp);
        b.fx (0, chimera::FXDrive, { { "type", 1.f }, { "amt", 0.25f } });
        b.fx (1, chimera::FXComp, { { "character", 1.f } }); } },
    { "mist garden", "atmosphere", [] (Builder& b) {
        b.set ("position", 1.f); b.set ("att", 0.5f); b.set ("rel", 0.7f); b.set ("speed", 0.15f); b.set ("cutoff", 0.55f);
        b.fx (0, chimera::FXRain, { { "weather", 2.f }, { "mix", 0.55f }, { "gutter", 8.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.35f }, { "engine", 1.f } });
        b.fx (B0, chimera::FXGon);
        b.set ("sendB", 0.2f); } },
    { "pressure field", "expressive", [] (Builder& b) {
        b.set ("mpe", 1); b.set ("position", 6.f); b.set ("cutoff", 0.45f); b.set ("att", 0.1f);
        b.link (Src::Press, "cutoff", 0.f, 0.4f);
        b.link (Src::Slide, "position", -0.2f, 0.2f);
        b.link (Src::Press, "obsX", -0.2f, 0.2f);
        b.link (Src::Wheel, "chaos", 0.f, 0.5f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.25f } }); } },
};
} // namespace

juce::File MajonezProcessor::presetDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("majonez").getChildFile ("Presets");
    d.createDirectory();
    return d;
}

void MajonezProcessor::scanPresets()
{
    presets.clear();
    for (int i = 0; i < (int) (sizeof (kFactory) / sizeof (kFactory[0])); ++i) presets.push_back ({ kFactory[i].name, kFactory[i].cat, {}, i });
    for (const auto& f : presetDir().findChildFiles (juce::File::findFiles, true, "*.majonez"))
    {
        auto xml = juce::XmlDocument::parse (f);
        if (xml == nullptr || ! xml->hasTagName ("majonez-preset")) continue;
        presets.push_back ({ xml->getStringAttribute ("name", f.getFileNameWithoutExtension()), xml->getStringAttribute ("category", "yours"), f, -1 });
    }
}

void MajonezProcessor::initSound()
{
    for (int i = 0; i < kNumParams; ++i)
    {
        float v = i < P::NumSynth ? synthParam (i).def : (fieldOfParam (i) == 1 ? 1.f : (fieldOfParam (i) == 0 ? 0.f : 0.5f));
        // what belongs to the instrument, not the sound, stays
        if (i == P::Voices || i == P::Mpe || i == P::BendRange) continue;
        params[(size_t) i]->setValueNotifyingHost (params[(size_t) i]->convertTo0to1 (v));
    }
    links.clear();
    linksChanged();
    engine.syncSlots();
}

void MajonezProcessor::loadPreset (int index)
{
    if (index < 0 || index >= (int) presets.size()) return;
    const auto& pi = presets[(size_t) index];
    if (pi.factoryIndex >= 0)
    {
        initSound();
        Builder b { *this };
        kFactory[pi.factoryIndex].build (b);
    }
    else
    {
        auto xml = juce::XmlDocument::parse (pi.file);
        if (xml == nullptr) return;
        auto t = juce::ValueTree::fromXml (*xml);
        initSound();
        applySound (t.getChildWithName ("sound"));
    }
    presetName = pi.name;
    presetIndex = index;
    engine.syncSlots();
}

bool MajonezProcessor::savePreset (const juce::String& name, const juce::String& category)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    juce::ValueTree t ("majonez-preset");
    t.setProperty ("name", name.trim(), nullptr);
    t.setProperty ("category", category.isEmpty() ? juce::String ("yours") : category, nullptr);
    t.setProperty ("version", 1, nullptr);
    t.appendChild (captureSound(), nullptr);
    auto xml = t.createXml();
    if (xml == nullptr) return false;
    const auto f = presetDir().getChildFile (clean + ".majonez");
    if (! xml->writeTo (f)) return false;
    scanPresets();
    for (int i = 0; i < (int) presets.size(); ++i) if (presets[(size_t) i].file == f) presetIndex = i;
    presetName = name.trim();
    return true;
}
} // namespace mz
