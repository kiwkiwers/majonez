#include "FXPresets.h"
#include "IRLibrary.h"

namespace chimera
{
// the factory table (FXPresetsFactory.cpp): one row per preset, values as "id=value" (a real value in the
// parameter's own units; "@0.4" = the knob at 40% of its travel, as a manual's clock positions give it)

bool isTrimParam (const FXParamDef& d)
{
    return d.def.id == "trimIn" || d.def.id == "trimOut" || d.def.id == "trimLink";
}

bool isPresetParam (int type, const FXParamDef& d)
{
    if (isTrimParam (d)) return false;
    const auto& id = d.def.id;
    // things you do while playing, not settings: a loaded preset starts with them off
    if (id == "freeze") return false;
    if (type == FXJurand && (id == "cancel" || id == "sos")) return false;
    if (type == FXGon && (id == "hold" || id == "step")) return false;
    if (type == FXKorale && id == "seed") return false;
    if (type == FXStereo && id == "listen") return false;
    if (type == FXWymiar && id == "bypass") return false;
    return true;
}

namespace
{
int indexOfId (int type, const juce::String& id)
{
    const auto& defs = fxTypeParams (type);
    for (int k = 0; k < (int) defs.size(); ++k) if (defs[(size_t) k].def.id == id) return k;
    return -1;
}

struct Factory
{
    std::vector<FXPreset> all;
    juce::StringArray problems;
    Factory()
    {
        std::vector<FactoryFXRow> rows;
        buildFactoryFXRows (rows);
        for (auto& r : rows)
        {
            FXPreset p;
            p.type = r.type; p.name = r.name; p.bank = r.bank; p.note = r.note; p.factory = true;
            const auto& defs = fxTypeParams (r.type);
            const auto where = fxTypeNames()[juce::jlimit (0, NumFXTypes - 1, r.type)] + " / " + r.name;
            for (auto& tok : juce::StringArray::fromTokens (r.values, " \t\n", ""))
            {
                if (tok.isEmpty()) continue;
                const auto id = tok.upToFirstOccurrenceOf ("=", false, false).trim();
                auto val = tok.fromFirstOccurrenceOf ("=", false, false).trim();
                const int k = indexOfId (r.type, id);
                if (k < 0 || ! tok.containsChar ('=')) { problems.add (where + ": no parameter '" + id + "'"); continue; }
                const auto& d = defs[(size_t) k];
                if (! isPresetParam (r.type, d)) { problems.add (where + ": '" + id + "' is not kept in presets"); continue; }
                float v;
                if (val.startsWithChar ('@'))
                {
                    const float n = val.substring (1).getFloatValue();
                    if (n < -1e-4f || n > 1.0001f) problems.add (where + ": knob position " + val + " for '" + id + "'");
                    v = d.fromNorm (clamp01 (n));
                }
                else
                {
                    v = val.getFloatValue();
                    if (! val.containsAnyOf ("0123456789")) problems.add (where + ": '" + val + "' for '" + id + "' is not a number");
                    if (v < d.def.min - 1e-4f * std::abs (d.def.max - d.def.min) || v > d.def.max + 1e-4f * std::abs (d.def.max - d.def.min))
                        problems.add (where + ": " + val + " is outside " + id + "'s " + juce::String (d.def.min) + " .. " + juce::String (d.def.max));
                    if (d.def.type != PType::Float && std::abs (v - std::round (v)) > 1e-4f) problems.add (where + ": '" + id + "' takes whole numbers");
                }
                if (p.has (id)) problems.add (where + ": '" + id + "' given twice");
                p.values.emplace_back (id, v);
            }
            for (auto& q : all) if (q.type == p.type && q.name == p.name) problems.add (where + ": the name is used twice");
            if (p.name.trim().isEmpty()) problems.add (where + ": no name");
            all.push_back (std::move (p));
        }
    }
};

const Factory& factory()
{
    static const Factory f;
    return f;
}
} // namespace

const std::vector<FXPreset>& factoryFXPresets() { return factory().all; }
const juce::StringArray& factoryFXPresetProblems() { return factory().problems; }

std::vector<FXPreset> factoryFXPresets (int type)
{
    std::vector<FXPreset> r;
    for (auto& p : factory().all) if (p.type == type) r.push_back (p);
    return r;
}

bool findFactoryFXPreset (int type, const juce::String& name, FXPreset& out)
{
    for (auto& p : factory().all) if (p.type == type && p.name == name) { out = p; return true; }
    return false;
}

//==============================================================================
juce::File& fxPresetRootForTests() { static juce::File f; return f; }

juce::File fxPresetRoot()
{
    auto d = fxPresetRootForTests() != juce::File() ? fxPresetRootForTests()
                                                    : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("majonez").getChildFile ("Effect Presets");
    d.createDirectory();
    return d;
}

juce::File fxPresetFolder (int type)
{
    auto d = fxPresetRoot().getChildFile (safeFXPresetName (fxTypeNames()[juce::jlimit (0, NumFXTypes - 1, type)]));
    d.createDirectory();
    return d;
}

juce::String safeFXPresetName (const juce::String& name)
{
    auto s = juce::File::createLegalFileName (name.trim()).trim();
    while (s.endsWithChar ('.')) s = s.dropLastCharacters (1).trim();      // Windows drops trailing dots
    return s.isEmpty() ? juce::String ("preset") : s;
}

juce::File userFXPresetFile (int type, const juce::String& name)
{
    return fxPresetFolder (type).getChildFile (safeFXPresetName (name) + kFXPresetExtension);
}

std::vector<FXPreset> userFXPresets (int type)
{
    std::vector<FXPreset> r;
    for (auto& f : fxPresetFolder (type).findChildFiles (juce::File::findFiles, false, juce::String ("*") + kFXPresetExtension))
    {
        FXPreset p;
        if (readFXPreset (f, p) && p.type == type) r.push_back (std::move (p));
    }
    std::sort (r.begin(), r.end(), [] (const FXPreset& a, const FXPreset& b) { return a.name.compareNatural (b.name) < 0; });
    return r;
}

juce::String uniqueFXPresetName (int type, const juce::String& base)
{
    auto b = base.trim().isEmpty() ? juce::String ("my preset") : base.trim();
    auto taken = [type] (const juce::String& n) {
        if (userFXPresetFile (type, n).existsAsFile()) return true;
        FXPreset f;
        return findFactoryFXPreset (type, n, f);
    };
    if (! taken (b)) return b;
    // "dub echo 2" -> "dub echo 3"
    auto stem = b;
    int n = 2;
    const auto last = b.fromLastOccurrenceOf (" ", false, false);
    if (last.containsOnly ("0123456789") && last.isNotEmpty()) { stem = b.upToLastOccurrenceOf (" ", false, false); n = last.getIntValue() + 1; }
    for (;; ++n) if (! taken (stem + " " + juce::String (n))) return stem + " " + juce::String (n);
}

bool writeFXPreset (const FXPreset& p, const juce::File& f)
{
    juce::XmlElement x ("MAJONEZ_FX_PRESET");
    x.setAttribute ("version", 1);
    x.setAttribute ("effect", fxTypeNames()[juce::jlimit (0, NumFXTypes - 1, p.type)]);
    x.setAttribute ("name", p.name);
    if (p.irName.isNotEmpty()) x.setAttribute ("irName", p.irName);
    for (auto& [id, v] : p.values)
    {
        auto* e = x.createNewChildElement ("P");
        e->setAttribute ("id", id);
        e->setAttribute ("v", juce::String (v, 6));
    }
    f.getParentDirectory().createDirectory();
    return x.writeTo (f);
}

bool readFXPreset (const juce::File& f, FXPreset& out)
{
    auto x = juce::XmlDocument::parse (f);
    // (świeżo's own preset files read too)
    if (x == nullptr || ! (x->hasTagName ("MAJONEZ_FX_PRESET") || x->hasTagName ("SWIEZO_FX_PRESET"))) return false;
    const int type = fxTypeFromName (x->getStringAttribute ("effect"));
    if (type <= FXEmpty || type >= NumFXTypes) return false;
    FXPreset p;
    p.type = type;
    p.name = x->getStringAttribute ("name", f.getFileNameWithoutExtension());
    p.irName = x->getStringAttribute ("irName");
    p.file = f;
    for (auto* e : x->getChildWithTagNameIterator ("P"))
    {
        auto id = e->getStringAttribute ("id");
        if (type == FXRain && id == "octaves")
        {
            // (from before the octaves were picked one by one: none, +-1, +-2)
            id = "octs";
            e->setAttribute ("v", (double) (juce::jlimit (0, 2, (int) std::lround (e->getDoubleAttribute ("v"))) * 16));
        }
        const int k = indexOfId (type, id);
        if (k < 0 || ! isPresetParam (type, fxTypeParams (type)[(size_t) k])) continue;     // a newer or older version's: skip
        if (! p.has (id)) p.values.emplace_back (id, (float) e->getDoubleAttribute ("v"));
    }
    out = std::move (p);
    return true;
}

float fxPresetValue (const FXPreset& p, int k)
{
    const auto& defs = fxTypeParams (p.type);
    if (k < 0 || k >= (int) defs.size()) return 0.f;
    const auto& d = defs[(size_t) k];
    for (auto& [id, v] : p.values) if (id == d.def.id) return juce::jlimit (d.def.min, d.def.max, v);
    return d.def.def;
}

bool fxPresetMatches (const FXPreset& p, const std::vector<float>& real, bool onSend)
{
    const auto& defs = fxTypeParams (p.type);
    if (real.size() < defs.size()) return false;
    for (int k = 0; k < (int) defs.size(); ++k)
    {
        const auto& d = defs[(size_t) k];
        if (! isPresetParam (p.type, d)) continue;
        if (onSend && (d.def.id == "mix" || d.def.id == "drywet" || (p.type == FXOver && d.def.id == "dry"))) continue;
        // as the parameter stores it: the preset's value through the slot's normalised range and back
        const float want = d.fromNorm (d.toNorm (fxPresetValue (p, k)));
        const float tol = d.def.type == PType::Float ? 1e-3f * juce::jmax (1e-6f, d.def.max - d.def.min) : 0.5f;
        if (std::abs (real[(size_t) k] - want) > tol) return false;
    }
    return true;
}
} // namespace chimera
