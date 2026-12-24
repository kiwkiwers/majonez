// majonez: presets. The factory ones are built here; yours live in Documents/majonez/Presets as .majonez files.
#include "PluginProcessor.h"
#include "fx/FXTypes.h"
#include "UserSettings.h"

namespace mz
{
namespace
{
struct Builder
{
    MajonezProcessor& p;
    juce::ValueTree legacy { "params" };                  // what the preset says, in the words of its time (soundFromOld reads it)
    void set (const char* id, float v)
    {
        const int i = paramIndex (id);
        legacy.setProperty (id, v, nullptr);
        if (i < 0 && juce::StringArray { "speedSync", "spinSync", "trigSync", "seqSync", "seqDiv", "trig", "ring" }.contains (id)) return;
        jassert (i >= 0);
        if (i >= 0) p.setValue (i, v);
        if (i == P::Spread) p.setValue (P::SpreadDn, v);      // both ways alike, unless the preset says otherwise after
    }
    void lanes (const std::function<void (RhythmLanes&)>& f) { RhythmLanes r; f (r); p.engine.setRhythm (r); }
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
    // a node lane: f (node, of n) gives each node's offset (in the control's own units: semitones for tune);
    // depth, how much of the control's modulation reaches it
    template <typename F>
    void lane (const char* target, F&& f, int nodes = kMaxNodes)
    {
        const int p0 = paramIndex (target);
        const int k = nodeTargetOf (p0);
        jassert (k >= 0);
        if (k < 0) return;
        const auto& d = synthParam (p0);
        for (int i = 0; i < kMaxNodes; ++i) p.lanes[(size_t) k].offset[(size_t) i] = juce::jlimit (-1.f, 1.f, f (i, nodes) / (d.max - d.min));
        p.linksChanged();
    }
    template <typename F>
    void depth (const char* target, F&& f, int nodes = kMaxNodes)
    {
        const int k = nodeTargetOf (paramIndex (target));
        jassert (k >= 0);
        if (k < 0) return;
        for (int i = 0; i < kMaxNodes; ++i) p.lanes[(size_t) k].depth[(size_t) i] = juce::jlimit (0.f, 1.f, f (i, nodes));
        p.linksChanged();
    }
    void seq (std::initializer_list<float> steps)
    {
        int i = 0;
        for (float s : steps) if (i < kSeqSteps) p.seqSteps[(size_t) i++] = s;
        set ("seqSteps", (float) std::max (1, i));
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
    { "init", "simple", [] (Builder& b) {
        // plain: one node, a saw, the filter open, nothing moving the sound until you bring it in
        b.set ("nodes", 1); b.set ("width", 0.f); b.set ("focus", 0.f); b.set ("spread", 0.f); b.set ("detune", 0.f);
        b.set ("fm", 0.f); b.set ("net", 0.f); b.set ("fold", 0.f); b.set ("anchor", 0.f); b.set ("position", 3.f);
        b.set ("cutoff", 1.f); b.set ("res", 0.f); b.set ("att", 0.05f); b.set ("dec", 0.42f); b.set ("sus", 1.f); b.set ("rel", 0.45f);
        b.set ("master", -6.3f); } },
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
        b.set ("sendA", 0.32f); b.set ("sendB", 0.2f);
        b.set ("master", -10.4f); } },
    { "first light", "keys", [] (Builder& b) {
        b.set ("shape", 1.f); b.set ("scale", 0.8f); b.set ("spin", 0.05f); b.set ("warp", 0.1f); b.set ("speed", 0.3f); b.set ("chaos", 0.12f);
        b.set ("nodes", 24); b.set ("position", 14.2f); b.set ("spread", 0.12f); b.set ("fm", 0.34f); b.set ("ratio", 3.5f);
        b.set ("att", 0.04f); b.set ("dec", 0.45f); b.set ("sus", 0.3f); b.set ("rel", 0.5f); b.set ("cutoff", 0.74f); b.set ("net", 0.08f); b.set ("snap", 0);
        b.link (Src::Vel, "fm", 0.f, 0.3f, CurveKind::Exp);
        b.link (Src::Env2, "cutoff", 0.f, 0.15f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.35f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.22f }, { "size", 0.45f } });
        b.set ("sendA", 0.f);
        b.set ("master", -0.6f); } },
    { "ring runner", "sequence", [] (Builder& b) {
        b.set ("shape", 2.f); b.set ("scale", 0.92f); b.set ("spin", 0.32f); b.set ("warp", 0.1f); b.set ("speed", 0.62f); b.set ("chaos", 0.08f);
        b.set ("nodes", 16); b.set ("ring", 0.6f); b.set ("position", 5.2f); b.set ("spread", 0.5f); b.set ("att", 0.f); b.set ("dec", 0.2f);
        b.set ("sus", 0.f); b.set ("rel", 0.3f); b.set ("fold", 0.25f); b.set ("trig", 1); b.set ("trigSync", 14); b.set ("snap", 2); b.set ("speedSync", 4);
        b.link (Src::Hit, "cutoff", 0.f, 0.25f);
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.5f } });
        b.fx (B0, chimera::FXSpring, { { "mix", 1.f } });
        b.set ("sendA", 0.4f); b.set ("sendB", 0.25f);
        b.set ("master", -9.8f); } },
    { "federal static", "texture", [] (Builder& b) {
        b.set ("shape", 3.f); b.set ("scale", 0.76f); b.set ("warp", 0.8f); b.set ("speed", 0.85f); b.set ("chaos", 0.9f); b.set ("nodes", 48);
        b.set ("reach", 0.3f); b.set ("position", 16.5f); b.set ("net", 0.7f); b.set ("netMode", 1); b.set ("fold", 0.4f); b.set ("cutoff", 0.48f);
        b.set ("res", 0.5f); b.set ("snap", 0);
        b.link (Src::NodeX, "cutoff", -0.15f, 0.15f);
        b.link (Src::Lfo3, "obsY", -0.25f, 0.25f);
        b.fx (0, chimera::FXSwamp);
        b.fx (1, chimera::FXIR, { { "mix", 0.3f } });
        b.set ("master", -4.4f); } },
    { "slow goldenrod", "atmosphere", [] (Builder& b) {
        b.set ("shape", 1.6f); b.set ("scale", 0.86f); b.set ("spin", -0.2f); b.set ("speed", 0.12f); b.set ("chaos", 0.35f); b.set ("nodes", 36);
        b.set ("position", 12.4f); b.set ("spread", 0.24f); b.set ("att", 0.8f); b.set ("rel", 0.85f); b.set ("cutoff", 0.5f); b.set ("fm", 0.12f);
        b.link (Src::Field, "position", 0.f, 0.2f);
        b.link (Src::Lfo2, "obsX", -0.3f, 0.3f, CurveKind::S);
        b.fx (0, chimera::FXTape, { { "model", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 2.f }, { "mix", 0.4f }, { "bloom", 0.6f } });
        b.set ("master", -1.9f); } },
    { "hail keys", "keys", [] (Builder& b) {
        b.set ("position", 4.f); b.set ("att", 0.02f); b.set ("dec", 0.3f); b.set ("sus", 0.2f); b.set ("rel", 0.35f); b.set ("cutoff", 0.7f);
        b.set ("nodes", 20); b.set ("speed", 0.5f);
        b.fx (0, chimera::FXRain, { { "weather", 1.f }, { "mix", 0.45f }, { "octaves", 2.f }, { "intensity", 0.6f } });
        b.fx (1, chimera::FXSpring, { { "mix", 0.25f } });
        b.set ("master", 0.7f); } },
    { "drift choir", "pad", [] (Builder& b) {
        b.set ("position", 9.5f); b.set ("spread", 0.45f); b.set ("snap", 1); b.set ("speed", 0.2f); b.set ("chaos", 0.4f); b.set ("att", 0.6f);
        b.set ("rel", 0.7f); b.set ("cutoff", 0.58f); b.set ("focus", 0.5f); b.set ("nodes", 40);
        b.link (Src::Field, "position", 0.f, 0.06f);
        b.link (Src::Lfo1, "obsX", -0.35f, 0.35f);
        b.fx (A0, chimera::FXKorale);
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("sendA", 0.3f);
        b.set ("master", -3.6f); } },
    { "glass orbit", "bell", [] (Builder& b) {
        b.set ("position", 15.f); b.set ("trig", 1); b.set ("ring", 0.5f); b.set ("att", 0.f); b.set ("dec", 0.5f); b.set ("sus", 0.05f);
        b.set ("rel", 0.6f); b.set ("anchor", 0.35f); b.set ("snap", 1); b.set ("spread", 0.6f); b.set ("speed", 0.4f); b.set ("nodes", 12);
        b.fx (0, chimera::FXChorus, { { "mix", 0.3f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 2.f } });
        b.set ("sendA", 0.3f);
        b.set ("master", 0.6f); } },
    { "diode bass", "bass", [] (Builder& b) {
        b.set ("mode", 2); b.set ("glide", 0.25f); b.set ("fmodel", 3); b.set ("cutoff", 0.35f); b.set ("res", 0.45f); b.set ("anchor", 0.6f);
        b.set ("nodes", 16); b.set ("position", 3.f); b.set ("octave", -1); b.set ("att", 0.02f); b.set ("dec", 0.3f); b.set ("sus", 0.6f); b.set ("rel", 0.2f);
        b.set ("e2a", 0.f); b.set ("e2d", 0.35f); b.set ("e2s", 0.f);
        b.link (Src::Env2, "cutoff", 0.f, 0.35f, CurveKind::Exp);
        b.fx (0, chimera::FXDrive, { { "type", 1.f }, { "amt", 0.25f } });
        b.fx (1, chimera::FXComp, { { "character", 1.f } });
        b.set ("master", 3.0f); } },
    { "mist garden", "atmosphere", [] (Builder& b) {
        b.set ("position", 1.f); b.set ("att", 0.5f); b.set ("rel", 0.7f); b.set ("speed", 0.15f); b.set ("cutoff", 0.55f);
        b.fx (0, chimera::FXRain, { { "weather", 2.f }, { "mix", 0.55f }, { "gutter", 8.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.35f }, { "engine", 1.f } });
        b.fx (B0, chimera::FXGon);
        b.set ("sendB", 0.2f);
        b.set ("master", -8.4f); } },
    { "pressure field", "expressive", [] (Builder& b) {
        b.set ("mpe", 1); b.set ("position", 6.f); b.set ("cutoff", 0.45f); b.set ("att", 0.1f);
        b.link (Src::Press, "cutoff", 0.f, 0.4f);
        b.link (Src::Slide, "position", -0.2f, 0.2f);
        b.link (Src::Press, "obsX", -0.2f, 0.2f);
        b.link (Src::Wheel, "chaos", 0.f, 0.5f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.25f } });
        b.set ("master", 4.2f); } },

    // ---------------------------------------------------------------- after the Nodes playthrough: one key, a small
    // ensemble or a swarm; the field does the moving (proximity is brightness, loudness, timbre, pitch); the ring
    // turns motion into rhythm; the mod wheel is the one hand on it all
    { "civic hum", "pad", [] (Builder& b) {             // a few breathy band-passed nodes, wheel opens the throat
        b.set ("nodes", 4); b.set ("snap", 0); b.set ("spread", 0.12f); b.set ("position", 9.6f); b.set ("fmode", 1); b.set ("cutoff", 0.42f);
        b.set ("res", 0.55f); b.set ("focus", 0.55f); b.set ("reach", 0.5f); b.set ("speed", 0.2f); b.set ("chaos", 0.35f);
        b.set ("att", 0.55f); b.set ("dec", 0.6f); b.set ("sus", 0.8f); b.set ("rel", 0.7f); b.set ("fm", 0.05f); b.set ("net", 0.1f);
        b.link (Src::Field, "cutoff", 0.f, 0.18f);
        b.link (Src::Wheel, "cutoff", 0.f, 0.22f);
        b.link (Src::Wheel, "res", 0.f, 0.25f);
        b.link (Src::Lfo2, "obsX", -0.25f, 0.25f, CurveKind::S);
        b.fx (0, chimera::FXTape, { { "hiss", 0.3f }, { "wow", 0.25f }, { "mix", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 1.f }, { "mix", 0.32f }, { "decay", 7.f } });
        b.set ("master", -5.6f); } },
    { "home again", "keys", [] (Builder& b) {           // two nodes an octave or a fifth apart over a steady root
        b.set ("nodes", 2); b.set ("anchor", 0.5f); b.set ("snap", 1); b.set ("spread", 0.55f); b.set ("position", 2.f); b.set ("fmodel", 1);
        b.set ("cutoff", 0.64f); b.set ("res", 0.15f); b.set ("att", 0.3f); b.set ("dec", 0.6f); b.set ("sus", 0.7f); b.set ("rel", 0.62f);
        b.set ("focus", 0.2f); b.set ("speed", 0.15f); b.set ("chaos", 0.15f); b.set ("fm", 0.f); b.set ("net", 0.f); b.set ("fold", 0.05f);
        b.link (Src::Field, "fine", 0.f, 0.05f);
        b.link (Src::Wheel, "cutoff", 0.f, 0.15f);
        b.link (Src::Wheel, "fold", 0.f, 0.2f);
        b.fx (0, chimera::FXTape, { { "wow", 0.3f }, { "flutter", 0.15f }, { "mix", 1.f } });
        b.fx (1, chimera::FXStereo, { { "width", 0.6f } });
        b.fx (2, chimera::FXAmbient, { { "mix", 0.25f }, { "decay", 4.f } });
        b.set ("master", -2.6f); } },
    { "minor weather", "pad", [] (Builder& b) {         // four nodes on the minor scale, drifting through the light
        b.set ("nodes", 4); b.set ("snap", 2); b.set ("scaleType", 0); b.set ("spread", 0.4f); b.set ("position", 2.f); b.set ("fmodel", 1);
        b.set ("cutoff", 0.53f); b.set ("res", 0.2f); b.set ("att", 0.5f); b.set ("dec", 0.7f); b.set ("sus", 0.75f); b.set ("rel", 0.75f);
        b.set ("chaos", 0.3f); b.set ("speed", 0.25f); b.set ("focus", 0.35f); b.set ("fm", 0.04f); b.set ("net", 0.1f);
        b.link (Src::Field, "cutoff", 0.f, 0.2f);
        b.link (Src::Lfo1, "obsY", -0.3f, 0.3f);
        b.link (Src::Wheel, "spread", 0.f, 0.3f);
        b.fx (0, chimera::FXChorus, { { "mode", 1.f }, { "mix", 0.3f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 2.f }, { "mix", 0.35f }, { "decay", 8.f } });
        b.set ("master", -0.1f); } },
    { "rope bridge", "pad", [] (Builder& b) {           // three bowed saws; the wheel sets them swinging
        b.set ("nodes", 3); b.set ("position", 3.f); b.set ("fmodel", 1); b.set ("cutoff", 0.62f); b.set ("res", 0.1f); b.set ("snap", 1);
        b.set ("spread", 0.2f); b.set ("chaos", 0.5f); b.set ("speed", 0.3f); b.set ("att", 0.45f); b.set ("dec", 0.6f); b.set ("sus", 0.85f);
        b.set ("rel", 0.6f); b.set ("velsens", 0.5f); b.set ("fm", 0.f); b.set ("net", 0.12f); b.set ("fold", 0.f);
        b.link (Src::Wheel, "speed", 0.f, 0.4f);
        b.link (Src::Wheel, "chaos", 0.f, 0.3f);
        b.link (Src::Field, "cutoff", 0.f, 0.15f);
        b.link (Src::Field, "fine", -0.04f, 0.04f);
        b.fx (0, chimera::FXChorus, { { "mode", 1.f }, { "mix", 0.4f } });
        b.fx (1, chimera::FXTape, { { "mix", 1.f } });
        b.fx (2, chimera::FXAmbient, { { "mix", 0.2f } });
        b.set ("master", -0.5f); } },
    { "high aerial", "atmosphere", [] (Builder& b) {    // glass up high, the wheel adds the shimmer
        b.set ("nodes", 12); b.set ("position", 15.f); b.set ("snap", 1); b.set ("spread", 0.45f); b.set ("octave", 1); b.set ("fm", 0.12f);
        b.set ("ratio", 2.f); b.set ("cutoff", 0.78f); b.set ("res", 0.1f); b.set ("att", 0.7f); b.set ("dec", 0.7f); b.set ("sus", 0.8f);
        b.set ("rel", 0.85f); b.set ("speed", 0.4f); b.set ("chaos", 0.2f); b.set ("spin", 0.3f); b.set ("focus", 0.4f);
        b.link (Src::Field, "position", 0.f, 0.1f);
        b.link (Src::Lfo1, "fm", 0.f, 0.1f);
        b.link (Src::Wheel, "fm", 0.f, 0.3f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.3f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 1.f }, { "mix", 0.45f }, { "size", 0.8f }, { "decay", 12.f } });
        b.fx (A0, chimera::FXKorale);
        b.set ("sendA", 0.25f);
        b.set ("master", -8.6f); } },
    { "warm bath", "atmosphere", [] (Builder& b) {      // slow sine bowls, beating, as wide as it goes
        b.set ("nodes", 6); b.set ("position", 0.f); b.set ("fold", 0.15f); b.set ("snap", 1); b.set ("spread", 0.35f); b.set ("octave", -1);
        b.set ("anchor", 0.4f); b.set ("att", 0.8f); b.set ("dec", 0.8f); b.set ("sus", 1.f); b.set ("rel", 0.9f); b.set ("cutoff", 0.6f);
        b.set ("speed", 0.12f); b.set ("chaos", 0.2f); b.set ("focus", 0.3f); b.set ("fm", 0.f); b.set ("net", 0.05f);
        b.link (Src::NodeRnd, "fine", -0.04f, 0.04f);
        b.link (Src::Field, "fold", 0.f, 0.15f);
        b.link (Src::Wheel, "fold", 0.f, 0.25f);
        b.fx (0, chimera::FXStereo, { { "width", 2.f }, { "haas", 12.f }, { "monobelow", 120.f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 2.f }, { "mix", 0.5f }, { "decay", 14.f } });
        b.set ("master", -19.1f); } },

    { "chain link", "sequence", [] (Builder& b) {       // the ring as a sequencer: a triangle turning through it, minor
        b.set ("nodes", 16); b.set ("trig", 1); b.set ("trigSync", 12); b.set ("ring", 0.55f); b.set ("shape", 1.f); b.set ("scale", 0.9f); b.set ("speed", 0.45f);
        b.set ("chaos", 0.1f); b.set ("snap", 2); b.set ("scaleType", 0); b.set ("spread", 0.6f); b.set ("position", 4.f); b.set ("cutoff", 0.5f);
        b.set ("res", 0.3f); b.set ("att", 0.12f); b.set ("dec", 0.5f); b.set ("sus", 0.f); b.set ("rel", 0.3f); b.set ("focus", 0.3f);
        b.link (Src::Hit, "cutoff", 0.f, 0.2f);
        b.link (Src::Field, "position", 0.f, 0.15f);
        b.link (Src::Wheel, "chaos", 0.f, 0.4f);
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.4f } });
        b.fx (0, chimera::FXAmbient, { { "mix", 0.2f } });
        b.set ("sendA", 0.3f);
        b.set ("master", -2.7f); } },
    { "fuse", "sequence", [] (Builder& b) {             // a bright square, quick, sync-wave ticks
        b.set ("nodes", 8); b.set ("trig", 1); b.set ("trigSync", 14); b.set ("ring", 0.6f); b.set ("shape", 2.f); b.set ("speed", 0.6f); b.set ("chaos", 0.05f);
        b.set ("snap", 2); b.set ("scaleType", 8); b.set ("spread", 0.7f); b.set ("octave", 1); b.set ("position", 7.f); b.set ("fm", 0.2f);
        b.set ("cutoff", 0.75f); b.set ("res", 0.35f); b.set ("fmodel", 2); b.set ("att", 0.12f); b.set ("dec", 0.45f); b.set ("sus", 0.f); b.set ("rel", 0.25f);
        b.link (Src::Hit, "fm", 0.f, 0.2f);
        b.link (Src::Wheel, "speed", 0.f, 0.3f);
        b.fx (0, chimera::FXStereo, { { "width", 1.3f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.35f } });
        b.set ("sendA", 0.35f);
        b.set ("master", 3.1f); } },
    { "figure eight", "sequence", [] (Builder& b) {     // a turning star of fm sines; the wheel pulls the ratio out of tune
        b.set ("nodes", 32); b.set ("trig", 1); b.set ("trigSync", 16); b.set ("ring", 0.5f); b.set ("shape", 3.f); b.set ("spin", 0.25f); b.set ("speed", 0.55f);
        b.set ("chaos", 0.15f); b.set ("snap", 2); b.set ("scaleType", 0); b.set ("spread", 0.65f); b.set ("position", 0.f); b.set ("fm", 0.35f);
        b.set ("ratio", 3.f); b.set ("cutoff", 0.7f); b.set ("att", 0.12f); b.set ("dec", 0.5f); b.set ("sus", 0.f); b.set ("rel", 0.4f); b.set ("focus", 0.5f);
        b.link (Src::Field, "fm", 0.f, 0.25f);
        b.link (Src::Wheel, "ratio", 0.f, 0.2f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.25f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.25f } });
        b.set ("master", -6.8f); } },
    { "dorian skip", "sequence", [] (Builder& b) {      // reedy steps in dorian, bouncing off a half-square
        b.set ("nodes", 8); b.set ("trig", 1); b.set ("trigSync", 11); b.set ("ring", 0.62f); b.set ("shape", 1.5f); b.set ("speed", 0.5f); b.set ("chaos", 0.2f);
        b.set ("snap", 2); b.set ("scaleType", 2); b.set ("spread", 0.55f); b.set ("position", 12.f); b.set ("cutoff", 0.55f); b.set ("res", 0.25f);
        b.set ("att", 0.12f); b.set ("dec", 0.45f); b.set ("sus", 0.f); b.set ("rel", 0.25f); b.set ("impact", 0.5f);
        b.link (Src::Wheel, "speed", 0.f, 0.35f);
        b.link (Src::Field, "cutoff", 0.f, 0.2f);
        b.fx (0, chimera::FXSpring, { { "mix", 0.3f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.3f } });
        b.set ("sendA", 0.25f);
        b.set ("master", -2.6f); } },
    { "cube walk", "sequence", [] (Builder& b) {        // a low square walking the minor pentatonic, squelched
        b.set ("nodes", 8); b.set ("trig", 1); b.set ("trigSync", 14); b.set ("ring", 0.5f); b.set ("shape", 2.f); b.set ("speed", 0.4f); b.set ("chaos", 0.05f);
        b.set ("snap", 2); b.set ("scaleType", 8); b.set ("spread", 0.5f); b.set ("octave", -1); b.set ("position", 5.f); b.set ("fmodel", 3);
        b.set ("cutoff", 0.48f); b.set ("res", 0.5f); b.set ("att", 0.12f); b.set ("dec", 0.45f); b.set ("sus", 0.f); b.set ("rel", 0.2f);
        b.link (Src::Hit, "cutoff", 0.f, 0.25f);
        b.link (Src::Wheel, "res", 0.f, 0.3f);
        b.fx (0, chimera::FXDrive, { { "type", 1.f }, { "amt", 0.3f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.3f } });
        b.set ("sendA", 0.22f);
        b.set ("master", 5.3f); } },
    { "talk box", "sequence", [] (Builder& b) {         // saws through the formant filter: every node says its own vowel, the wheel opens the mouth
        b.set ("nodes", 16); b.set ("trig", 1); b.set ("trigSync", 12); b.set ("ring", 0.55f); b.set ("shape", 3.f); b.set ("speed", 0.5f); b.set ("snap", 2);
        b.set ("scaleType", 8); b.set ("spread", 0.5f); b.set ("position", 3.f); b.set ("fmode", 5); b.set ("cutoff", 0.3f); b.set ("res", 0.55f); b.set ("keytrack", 0.25f);
        b.set ("att", 0.12f); b.set ("dec", 0.5f); b.set ("sus", 0.f); b.set ("rel", 0.3f);
        b.link (Src::Field, "position", 0.f, 0.06f);
        b.link (Src::NodeY, "cutoff", -0.25f, 0.25f);
        b.link (Src::Wheel, "cutoff", 0.f, 0.2f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.25f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.35f } });
        b.set ("sendA", 0.25f);
        b.set ("master", -0.1f); } },
    { "carousel", "sequence", [] (Builder& b) {         // a slowly turning triangle of soft notes, warped tape
        b.set ("nodes", 12); b.set ("trig", 1); b.set ("trigSync", 11); b.set ("ring", 0.58f); b.set ("shape", 1.f); b.set ("speed", 0.42f); b.set ("chaos", 0.f);
        b.set ("spin", 0.4f); b.set ("snap", 2); b.set ("scaleType", 0); b.set ("spread", 0.5f); b.set ("position", 1.f); b.set ("cutoff", 0.5f);
        b.set ("att", 0.12f); b.set ("dec", 0.55f); b.set ("sus", 0.f); b.set ("rel", 0.5f);
        b.link (Src::Wheel, "spin", 0.f, 0.3f);
        b.fx (0, chimera::FXTape, { { "wow", 0.45f }, { "flutter", 0.25f }, { "mix", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("master", -4.9f); } },
    { "bop", "sequence", [] (Builder& b) {              // round folded sines, pentatonic, gently
        b.set ("nodes", 24); b.set ("trig", 1); b.set ("trigSync", 15); b.set ("ring", 0.5f); b.set ("shape", 0.5f); b.set ("speed", 0.35f); b.set ("chaos", 0.1f);
        b.set ("snap", 2); b.set ("scaleType", 7); b.set ("spread", 0.45f); b.set ("position", 0.f); b.set ("fold", 0.2f); b.set ("cutoff", 0.5f);
        b.set ("att", 0.12f); b.set ("dec", 0.5f); b.set ("sus", 0.f); b.set ("rel", 0.35f); b.set ("focus", 0.6f);
        b.link (Src::Field, "fold", 0.f, 0.2f);
        b.link (Src::Wheel, "speed", 0.f, 0.3f);
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.4f } });
        b.fx (0, chimera::FXAmbient, { { "mix", 0.22f } });
        b.set ("sendA", 0.3f);
        b.set ("master", 2.0f); } },

    { "tumbler", "bell", [] (Builder& b) {              // glass, wandering, now and then across the ring
        b.set ("nodes", 16); b.set ("trig", 1); b.set ("ring", 0.7f); b.set ("shape", 0.55f); b.set ("speed", 0.3f); b.set ("chaos", 0.6f);
        b.set ("snap", 2); b.set ("scaleType", 0); b.set ("spread", 0.7f); b.set ("octave", 1); b.set ("position", 15.f); b.set ("cutoff", 0.6f);
        b.set ("att", 0.12f); b.set ("dec", 0.62f); b.set ("sus", 0.f); b.set ("rel", 0.8f);
        b.link (Src::Hit, "position", 0.f, 0.05f);
        b.link (Src::Wheel, "chaos", 0.f, 0.3f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.35f } });
        b.fx (A0, chimera::FXKorale);
        b.set ("sendA", 0.2f);
        b.set ("master", -1.1f); } },
    { "tin box", "bell", [] (Builder& b) {              // a music box: bells in major, the loud ones near the Observer
        b.set ("nodes", 24); b.set ("trig", 1); b.set ("ring", 0.5f); b.set ("shape", 1.f); b.set ("speed", 0.3f); b.set ("chaos", 0.3f);
        b.set ("snap", 2); b.set ("scaleType", 1); b.set ("spread", 0.6f); b.set ("octave", 1); b.set ("position", 14.f); b.set ("fm", 0.1f);
        b.set ("ratio", 4.f); b.set ("cutoff", 0.68f); b.set ("focus", 0.7f); b.set ("att", 0.12f); b.set ("dec", 0.62f); b.set ("sus", 0.f); b.set ("rel", 0.7f);
        b.link (Src::Wheel, "speed", 0.f, 0.3f);
        b.fx (0, chimera::FXTape, { { "wow", 0.35f }, { "flutter", 0.2f }, { "mix", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.25f } });
        b.set ("master", -4.6f); } },
    { "dew", "bell", [] (Builder& b) {                  // many small drops, major, the field picks their wave
        b.set ("nodes", 40); b.set ("trig", 1); b.set ("ring", 0.45f); b.set ("shape", 0.6f); b.set ("speed", 0.25f); b.set ("chaos", 0.45f);
        b.set ("snap", 2); b.set ("scaleType", 1); b.set ("spread", 0.75f); b.set ("position", 0.f); b.set ("fold", 0.f); b.set ("cutoff", 0.7f);
        b.set ("att", 0.12f); b.set ("dec", 0.55f); b.set ("sus", 0.f); b.set ("rel", 0.6f); b.set ("focus", 0.6f);
        b.link (Src::Field, "position", 0.f, 0.12f);
        b.link (Src::Wheel, "fold", 0.f, 0.2f);
        b.fx (A0, chimera::FXDelay, { { "mode", 2.f }, { "fb", 0.45f } });
        b.fx (0, chimera::FXAmbient, { { "mix", 0.4f } });
        b.set ("sendA", 0.25f);
        b.set ("master", -3.8f); } },

    { "bowed iron", "texture", [] (Builder& b) {        // four metal voices rubbed: fm, network, wheel for pressure
        b.set ("nodes", 4); b.set ("position", 13.f); b.set ("fm", 0.14f); b.set ("ratio", 3.f); b.set ("net", 0.18f); b.set ("netMode", 0);
        b.set ("fold", 0.06f); b.set ("cutoff", 0.7f); b.set ("res", 0.35f); b.set ("att", 0.6f); b.set ("dec", 0.8f); b.set ("sus", 0.85f);
        b.set ("rel", 0.75f); b.set ("speed", 0.3f); b.set ("chaos", 0.4f); b.set ("focus", 0.3f); b.set ("snap", 1); b.set ("spread", 0.2f);
        b.link (Src::Wheel, "fm", 0.f, 0.2f);
        b.link (Src::Wheel, "net", 0.f, 0.2f);
        b.link (Src::Field, "cutoff", 0.f, 0.2f);
        b.link (Src::Lfo2, "ratio", -0.01f, 0.01f);
        b.fx (0, chimera::FXStereo, { { "width", 1.5f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 3.f }, { "mix", 0.35f } });
        b.set ("master", -7.9f); } },
    { "odd tines", "keys", [] (Builder& b) {            // two struck tines and a root, harder is brighter
        b.set ("nodes", 2); b.set ("position", 14.f); b.set ("fm", 0.25f); b.set ("ratio", 3.5f); b.set ("att", 0.f); b.set ("dec", 0.55f);
        b.set ("sus", 0.f); b.set ("rel", 0.55f); b.set ("velsens", 0.8f); b.set ("snap", 1); b.set ("spread", 0.3f); b.set ("anchor", 0.3f);
        b.set ("cutoff", 0.7f); b.set ("speed", 0.2f); b.set ("net", 0.f);
        b.link (Src::Vel, "fm", 0.f, 0.25f, CurveKind::Exp);
        b.link (Src::Field, "ratio", 0.f, 0.03f);
        b.link (Src::Wheel, "dec", 0.f, 0.3f);
        b.fx (0, chimera::FXSpring, { { "mix", 0.3f } });
        b.fx (1, chimera::FXStereo, { { "width", 0.5f } });
        b.set ("master", 1.3f); } },
    { "gong field", "texture", [] (Builder& b) {        // three inharmonic voices ringing into each other
        b.set ("nodes", 3); b.set ("position", 0.f); b.set ("fm", 0.3f); b.set ("ratio", 1.41f); b.set ("fold", 0.05f); b.set ("net", 0.12f);
        b.set ("netMode", 1); b.set ("cutoff", 0.65f); b.set ("att", 0.01f); b.set ("dec", 0.9f); b.set ("sus", 0.2f); b.set ("rel", 0.85f);
        b.set ("speed", 0.2f); b.set ("chaos", 0.3f); b.set ("octave", -1); b.set ("snap", 0); b.set ("spread", 0.15f);
        b.set ("e2a", 0.f); b.set ("e2d", 0.6f); b.set ("e2s", 0.f);
        b.link (Src::Field, "fm", 0.f, 0.12f);
        b.link (Src::Env2, "fm", 0.f, 0.15f);
        b.link (Src::Vel, "fold", 0.f, 0.2f);
        b.link (Src::Wheel, "net", 0.f, 0.3f);
        b.fx (0, chimera::FXStereo, { { "width", 1.4f } });
        b.fx (1, chimera::FXAmbient, { { "engine", 2.f }, { "mix", 0.35f }, { "decay", 10.f } });
        b.set ("master", -4.1f); } },
    { "starburst", "bell", [] (Builder& b) {            // a star of bells all wired together, struck
        b.set ("nodes", 24); b.set ("net", 0.35f); b.set ("netMode", 0); b.set ("position", 14.f); b.set ("snap", 2); b.set ("scaleType", 8);
        b.set ("spread", 0.6f); b.set ("att", 0.f); b.set ("dec", 0.5f); b.set ("sus", 0.05f); b.set ("rel", 0.6f); b.set ("chaos", 0.15f);
        b.set ("shape", 3.f); b.set ("ratio", 2.76f); b.set ("fm", 0.2f); b.set ("cutoff", 0.6f);
        b.link (Src::Field, "net", 0.f, 0.15f);
        b.link (Src::Wheel, "fm", 0.f, 0.3f);
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.4f } });
        b.fx (0, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("sendA", 0.25f);
        b.set ("master", -0.6f); } },

    { "one eye", "bass", [] (Builder& b) {              // one voice, ten folded sines; the wheel folds harder
        b.set ("mode", 1); b.set ("glide", 0.15f); b.set ("nodes", 10); b.set ("position", 0.f); b.set ("fold", 0.35f); b.set ("snap", 0);
        b.set ("spread", 0.1f); b.set ("octave", -1); b.set ("cutoff", 0.55f); b.set ("fmodel", 1); b.set ("res", 0.25f); b.set ("att", 0.01f);
        b.set ("dec", 0.4f); b.set ("sus", 0.8f); b.set ("rel", 0.2f); b.set ("fm", 0.f); b.set ("net", 0.05f);
        b.link (Src::Wheel, "fold", 0.f, 0.45f);
        b.link (Src::Field, "fold", 0.f, 0.15f);
        b.fx (0, chimera::FXDrive, { { "type", 0.f }, { "amt", 0.2f } });
        b.fx (1, chimera::FXComp, { { "character", 1.f } });
        b.set ("master", 4.5f); } },
    { "rave tower", "lead", [] (Builder& b) {           // eight saws stacked in octaves and fifths, detuned: a stab
        b.set ("nodes", 8); b.set ("position", 3.f); b.set ("snap", 1); b.set ("spread", 0.7f); b.set ("cutoff", 0.8f); b.set ("res", 0.2f);
        b.set ("fmodel", 2); b.set ("att", 0.f); b.set ("dec", 0.5f); b.set ("sus", 0.7f); b.set ("rel", 0.3f); b.set ("focus", 0.1f);
        b.set ("speed", 0.3f); b.set ("chaos", 0.2f); b.set ("fm", 0.f); b.set ("net", 0.f);
        b.link (Src::NodeRnd, "fine", -0.06f, 0.06f);
        b.link (Src::Wheel, "cutoff", 0.f, 0.2f);
        b.fx (0, chimera::FXChorus, { { "mode", 1.f }, { "mix", 0.5f } });
        b.fx (1, chimera::FXDrive, { { "type", 1.f }, { "amt", 0.2f } });
        b.fx (2, chimera::FXAmbient, { { "mix", 0.2f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.3f } });
        b.set ("sendA", 0.2f);
        b.set ("master", -5.0f); } },
    { "chapel fm", "keys", [] (Builder& b) {            // three organ nodes through a notch that the field moves
        b.set ("nodes", 3); b.set ("position", 11.f); b.set ("fm", 0.08f); b.set ("ratio", 2.f); b.set ("snap", 1); b.set ("spread", 0.4f);
        b.set ("anchor", 0.5f); b.set ("fmode", 0); b.set ("cutoff", 0.5f); b.set ("res", 0.3f); b.set ("att", 0.05f); b.set ("dec", 0.5f);
        b.set ("sus", 1.f); b.set ("rel", 0.25f); b.set ("speed", 0.1f); b.set ("chaos", 0.1f); b.set ("net", 0.f);
        b.link (Src::Field, "cutoff", -0.1f, 0.1f);
        b.link (Src::Lfo1, "cutoff", -0.04f, 0.04f);
        b.link (Src::Wheel, "fm", 0.f, 0.25f);
        b.fx (0, chimera::FXChorus, { { "mode", 3.f }, { "mix", 0.4f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.2f } });
        b.set ("master", -4.7f); } },

    { "breeze", "texture", [] (Builder& b) {            // noise-bright fm through a whistling band pass
        b.set ("nodes", 3); b.set ("position", 17.f); b.set ("fm", 0.5f); b.set ("ratio", 7.3f); b.set ("fmode", 1); b.set ("cutoff", 0.42f);
        b.set ("res", 0.6f); b.set ("att", 0.8f); b.set ("dec", 0.7f); b.set ("sus", 1.f); b.set ("rel", 0.85f); b.set ("speed", 0.2f);
        b.set ("chaos", 0.6f); b.set ("snap", 0);
        b.link (Src::Field, "cutoff", 0.f, 0.25f);
        b.link (Src::Lfo1, "cutoff", -0.1f, 0.1f);
        b.link (Src::Wheel, "res", 0.f, 0.3f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.4f } });
        b.set ("master", -9.9f); } },
    { "far sirens", "texture", [] (Builder& b) {        // nodes bend away from the note as they pass the Observer
        b.set ("nodes", 4); b.set ("position", 2.f); b.set ("spread", 0.8f); b.set ("snap", 0); b.set ("speed", 0.6f); b.set ("chaos", 0.2f);
        b.set ("focus", 0.6f); b.set ("reach", 0.5f); b.set ("cutoff", 0.6f); b.set ("res", 0.3f); b.set ("att", 0.5f); b.set ("sus", 0.9f);
        b.set ("rel", 0.7f);
        b.link (Src::Wheel, "speed", 0.f, 0.3f);
        b.fx (A0, chimera::FXDelay, { { "mode", 2.f }, { "fb", 0.5f } });
        b.fx (0, chimera::FXAmbient, { { "mix", 0.45f } });
        b.set ("sendA", 0.3f);
        b.set ("master", -12.1f); } },

    // ---------------------------------------------------------------- the node lane, the grid, the new sources and forces
    { "chord engine", "sequence", [] (Builder& b) {     // one key: the tune lane spreads a major 7th over the nodes, sixteenths
        b.set ("nodes", 16); b.set ("trig", 1); b.set ("trigSync", 14); b.set ("ring", 0.5f); b.set ("shape", 1.f); b.set ("scale", 0.9f);
        b.set ("speed", 0.45f); b.set ("chaos", 0.12f); b.set ("snap", 2); b.set ("scaleType", 1); b.set ("spread", 0.f); b.set ("position", 1.f);
        b.set ("fm", 0.12f); b.set ("ratio", 2.f); b.set ("cutoff", 0.62f); b.set ("res", 0.2f); b.set ("att", 0.05f); b.set ("dec", 0.42f);
        b.set ("sus", 0.f); b.set ("rel", 0.35f); b.set ("focus", 0.35f); b.set ("detune", 0.05f);
        b.lane ("tune", [] (int i, int) { static const float c[] = { 0.f, 4.f, 7.f, 11.f, 12.f, 16.f, 19.f, 23.f }; return c[i % 8]; });
        b.lane ("pan", [] (int i, int) { return i % 2 == 0 ? -0.5f : 0.5f; });
        b.link (Src::Hit, "cutoff", 0.f, 0.18f);
        b.link (Src::Wheel, "speed", 0.f, 0.3f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.2f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.4f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.22f } });
        b.set ("sendA", 0.3f);
        b.set ("master", 0.4f); } },
    { "string swarm", "pluck", [] (Builder& b) {        // every hit is a breath of noise into a comb tuned to the node: plucked strings
        // (hits from the lanes: the nearest and the near quarter of the swarm, each on its own euclidean pattern)
        b.set ("nodes", 16); b.set ("hits", 2); b.set ("shape", 0.4f); b.set ("speed", 0.6f);
        b.lanes ([] (RhythmLanes& r) { r.lane[0].on = false; r.lane[1].on = true; r.lane[2].on = true; });
        b.set ("chaos", 0.32f); b.set ("snap", 2); b.set ("scaleType", 7); b.set ("spread", 0.55f); b.set ("position", 0.f);
        b.set ("noise", 1.f); b.set ("fmode", 4); b.set ("fmodel", 2); b.set ("keytrack", 1.f); b.set ("fquant", 1);
        b.set ("cutoff", std::log (261.63f / 20.f) / std::log (1000.f)); b.set ("res", 0.95f);
        b.set ("att", 0.f); b.set ("dec", 0.12f); b.set ("sus", 0.f); b.set ("rel", 0.6f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f);
        b.link (Src::NodeRnd, "res", -0.04f, 0.04f);
        b.link (Src::Wheel, "res", 0.f, 0.05f);
        b.link (Src::Field, "level", -0.3f, 0.f);
        b.fx (0, chimera::FXStereo, { { "width", 1.4f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.25f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.35f } });
        b.set ("sendA", 0.22f);
        b.set ("master", -4.8f); } },
    { "vowel choir", "pad", [] (Builder& b) {           // saws through the formant filter, every node drifting between vowels
        b.set ("nodes", 24); b.set ("position", 3.f); b.set ("fmode", 5); b.set ("cutoff", 0.3f); b.set ("res", 0.6f); b.set ("keytrack", 0.3f);
        b.set ("spread", 0.3f); b.set ("snap", 1); b.set ("speed", 0.18f); b.set ("chaos", 0.35f); b.set ("att", 0.55f); b.set ("dec", 0.5f);
        b.set ("sus", 0.8f); b.set ("rel", 0.65f); b.set ("detune", 0.15f); b.set ("noise", 0.12f); b.set ("fold", 0.f); b.set ("net", 0.1f);
        b.set ("driftRate", 0.3f); b.set ("driftSmooth", 1.f);
        b.link (Src::Drift, "cutoff", -0.22f, 0.22f);
        b.link (Src::Wheel, "cutoff", 0.f, 0.3f);
        b.link (Src::Field, "level", -0.2f, 0.f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.3f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.35f }, { "size", 0.7f } });
        b.set ("master", 1.1f); } },
    { "doppler road", "atmosphere", [] (Builder& b) {   // nodes swinging past the Observer, bending as they come and go
        b.set ("nodes", 10); b.set ("path", 3); b.set ("speed", 0.55f); b.set ("chaos", 0.1f); b.set ("doppler", 0.75f); b.set ("obsX", 0.5f);
        b.set ("obsY", 0.5f); b.set ("reach", 0.5f); b.set ("focus", 0.6f); b.set ("position", 12.f); b.set ("cutoff", 0.55f); b.set ("res", 0.25f);
        b.set ("spread", 0.f); b.set ("width", 1.f); b.set ("att", 0.4f); b.set ("sus", 0.8f); b.set ("rel", 0.6f); b.set ("detune", 0.1f);
        b.link (Src::Field, "cutoff", 0.f, 0.2f);
        b.link (Src::Wheel, "doppler", 0.f, 0.25f);
        b.fx (0, chimera::FXTape, { { "mix", 1.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("master", -12.8f); } },
    { "gravity well", "texture", [] (Builder& b) {      // an lfo breathes the Observer's pull in and out; the nodes keep their distance
        b.set ("nodes", 40); b.set ("speed", 0.35f); b.set ("chaos", 0.3f); b.set ("repel", 0.35f); b.set ("position", 15.f);
        b.set ("spread", 0.35f); b.set ("snap", 1); b.set ("fold", 0.1f); b.set ("cutoff", 0.6f); b.set ("focus", 0.5f); b.set ("att", 0.5f);
        b.set ("rel", 0.7f); b.set ("l1rate", 0.25f);
        b.link (Src::Lfo1, "gravity", -0.3f, 0.45f);
        b.link (Src::Field, "fold", 0.f, 0.3f);
        b.link (Src::Field, "position", 0.f, 0.08f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.4f } });
        b.fx (A0, chimera::FXKorale);
        b.set ("sendA", 0.2f);
        b.set ("master", -7.9f); } },
    { "stop motion", "sequence", [] (Builder& b) {      // the swarm moves in stop-frames: the ring is crossed in bursts
        b.set ("nodes", 24); b.set ("trig", 1); b.set ("ring", 0.5f); b.set ("strobe", 0.42f); b.set ("path", 4); b.set ("speed", 0.65f);
        b.set ("chaos", 0.45f); b.set ("snap", 2); b.set ("scaleType", 8); b.set ("spread", 0.6f); b.set ("position", 7.f); b.set ("cutoff", 0.6f);
        b.set ("res", 0.3f); b.set ("fmodel", 2); b.set ("att", 0.05f); b.set ("dec", 0.38f); b.set ("sus", 0.f); b.set ("rel", 0.3f);
        b.link (Src::Hit, "cutoff", 0.f, 0.2f);
        b.link (Src::Wheel, "strobe", 0.f, -0.3f);
        b.fx (0, chimera::FXDrive, { { "amt", 0.2f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.3f } });
        b.set ("sendA", 0.25f);
        b.set ("master", 3.4f); } },
    { "step garden", "pad", [] (Builder& b) {           // the sequencer walks every node through the wavetable, a step apart
        b.set ("nodes", 16); b.set ("position", 9.f); b.set ("spread", 0.25f); b.set ("snap", 1); b.set ("speed", 0.2f); b.set ("chaos", 0.3f);
        b.set ("att", 0.35f); b.set ("sus", 0.85f); b.set ("rel", 0.6f); b.set ("cutoff", 0.58f); b.set ("res", 0.3f);
        b.set ("seqSync", 1); b.set ("seqDiv", 10); b.set ("seqGlide", 0.35f); b.set ("seqShift", 3);
        b.seq ({ 0.8f, -0.4f, 0.2f, -0.9f, 0.5f, 0.f, -0.3f, 0.9f });
        b.link (Src::NodeSeq, "position", -0.1f, 0.1f);
        b.link (Src::Seq, "cutoff", -0.08f, 0.08f);
        b.link (Src::Wheel, "position", 0.f, 0.15f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.25f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("master", -5.2f); } },
    { "self listener", "texture", [] (Builder& b) {     // the follower hears the swarm: louder, it darkens and hurries
        b.set ("nodes", 32); b.set ("position", 5.f); b.set ("speed", 0.3f); b.set ("chaos", 0.4f); b.set ("net", 0.35f); b.set ("netMode", 2);
        b.set ("cutoff", 0.7f); b.set ("res", 0.35f); b.set ("att", 0.3f); b.set ("rel", 0.5f); b.set ("folAtt", 0.3f); b.set ("folRel", 0.55f);
        b.set ("folGain", 12.f);
        b.link (Src::Follow, "cutoff", 0.f, -0.3f);
        b.link (Src::Follow, "speed", 0.f, 0.35f);
        b.link (Src::Field, "net", 0.f, 0.3f);
        b.fx (0, chimera::FXComp);
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("master", 0.1f); } },

    // ---------------------------------------------------------------- the wavetables, and the effects that came with them
    // (table: 0 classic, 1 basic, 2 pulse width, 3 hard sync, 4 vowels, 5 brightness, 6 odd even, 7 organ, 8 fm, 9 fold,
    // 10 glass, 11 digital, 12 spectra, 13 harmonics; position in the table's own 0..17, left to right)
    { "vowel garden", "pad", [] (Builder& b) {         // every node a vowel of its own: nearer the Observer, further along a e i o u
        b.set ("table", 4); b.set ("position", 4.f); b.set ("nodes", 28); b.set ("spread", 0.28f); b.set ("snap", 1); b.set ("speed", 0.16f);
        b.set ("chaos", 0.3f); b.set ("att", 0.5f); b.set ("dec", 0.5f); b.set ("sus", 0.85f); b.set ("rel", 0.68f); b.set ("cutoff", 0.78f);
        b.set ("res", 0.1f); b.set ("detune", 0.12f); b.set ("focus", 0.35f); b.set ("fold", 0.f); b.set ("net", 0.05f); b.set ("fm", 0.f);
        b.link (Src::Field, "position", 0.f, 0.55f);
        b.link (Src::Lfo2, "obsX", -0.3f, 0.3f, CurveKind::S);
        b.link (Src::Wheel, "position", 0.f, 0.3f);
        b.fx (0, chimera::FXWymiar, { { "buttons", 2.f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.32f }, { "size", 0.6f } });
        b.set ("master", -6.0f); } },
    { "sync sweep", "lead", [] (Builder& b) {          // hard sync opened by each note's own envelope, one voice gliding
        b.set ("table", 3); b.set ("position", 1.f); b.set ("mode", 2); b.set ("glide", 0.22f); b.set ("nodes", 6); b.set ("spread", 0.f);
        b.set ("detune", 0.14f); b.set ("snap", 0); b.set ("speed", 0.4f); b.set ("chaos", 0.15f); b.set ("cutoff", 0.82f); b.set ("res", 0.15f);
        b.set ("att", 0.02f); b.set ("dec", 0.4f); b.set ("sus", 0.75f); b.set ("rel", 0.25f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f);
        b.set ("e2a", 0.08f); b.set ("e2d", 0.62f); b.set ("e2s", 0.25f); b.set ("e2r", 0.4f);
        b.link (Src::Env2, "position", 0.f, 0.62f);
        b.link (Src::Wheel, "position", 0.f, 0.3f);
        b.fx (0, chimera::FXDrive, { { "amt", 0.22f } });
        b.fx (1, chimera::FXEq, { { "lowcut", 90.f }, { "midfreq", 2500.f }, { "midgain", 2.f }, { "highgain", -3.f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.35f } });
        b.set ("sendA", 0.22f);
        b.set ("master", -3.3f); } },
    { "drawbar loft", "keys", [] (Builder& b) {        // an organ: the mod wheel pulls the drawbars out
        b.set ("table", 7); b.set ("position", 4.f); b.set ("nodes", 12); b.set ("spread", 0.f); b.set ("snap", 0); b.set ("speed", 0.25f);
        b.set ("chaos", 0.08f); b.set ("detune", 0.06f); b.set ("att", 0.01f); b.set ("dec", 0.4f); b.set ("sus", 0.92f); b.set ("rel", 0.18f);
        b.set ("cutoff", 0.85f); b.set ("res", 0.f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f); b.set ("focus", 0.15f);
        b.link (Src::Wheel, "position", 0.f, 0.6f);
        b.link (Src::Field, "pan", -0.4f, 0.4f);
        b.fx (0, chimera::FXWymiar, { { "buttons", 4.f } });
        b.fx (1, chimera::FXEq, { { "lowgain", 2.f }, { "highfreq", 5000.f }, { "highgain", -3.f } });
        b.fx (2, chimera::FXSpring, { { "mix", 0.18f } });
        b.set ("master", -8.2f); } },
    { "glass bell ring", "keys", [] (Builder& b) {     // glass partials, rung by a carrier a fifth up that follows each note
        b.set ("table", 10); b.set ("position", 6.f); b.set ("nodes", 16); b.set ("spread", 0.2f); b.set ("snap", 1); b.set ("speed", 0.3f);
        b.set ("chaos", 0.2f); b.set ("att", 0.f); b.set ("dec", 0.62f); b.set ("sus", 0.08f); b.set ("rel", 0.62f); b.set ("cutoff", 0.8f);
        b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f);
        b.link (Src::Vel, "position", 0.f, 0.4f);
        b.link (Src::Field, "position", 0.f, 0.15f);
        b.fx (0, chimera::FXRing, { { "track", 1.f }, { "ratio", 1.5f }, { "shape", 0.f }, { "mix", 0.32f }, { "soar", 0.3f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.35f }, { "size", 0.7f } });
        b.fx (2, chimera::FXComp, { { "thresh", -26.f }, { "ratio", 8.f }, { "attack", 0.5f }, { "release", 120.f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.4f } });
        b.set ("sendA", 0.18f);
        b.set ("master", 6.0f);
        b.fx (5, chimera::FXStereo, { { "out", 6.5f } }); } },
    { "eight bit letters", "pluck", [] (Builder& b) {  // stepped digital shapes through an old sampler, on tape
        b.set ("table", 11); b.set ("position", 9.f); b.set ("nodes", 8); b.set ("spread", 0.f); b.set ("snap", 0); b.set ("speed", 0.35f);
        b.set ("chaos", 0.1f); b.set ("att", 0.f); b.set ("dec", 0.36f); b.set ("sus", 0.35f); b.set ("rel", 0.3f); b.set ("cutoff", 0.9f);
        b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f); b.set ("l1rate", 0.3f);
        b.link (Src::Lfo1, "position", -0.15f, 0.15f);
        b.link (Src::NodeRnd, "position", -0.1f, 0.1f);
        b.fx (0, chimera::FXLoFi, { { "rate", 11025.f }, { "bits", 8.f }, { "glitter", 0.3f }, { "filter", 0.4f } });
        b.fx (1, chimera::FXTape, { { "mix", 1.f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.3f } });
        b.set ("sendA", 0.2f);
        b.set ("master", -2.9f); } },
    { "fold canyon", "bass", [] (Builder& b) {         // a sine folded harder as each note opens, one voice
        b.set ("table", 9); b.set ("position", 2.f); b.set ("mode", 1); b.set ("glide", 0.1f); b.set ("nodes", 6); b.set ("spread", 0.f); b.set ("octave", -1);
        b.set ("detune", 0.08f); b.set ("snap", 0); b.set ("speed", 0.3f); b.set ("chaos", 0.1f); b.set ("cutoff", 0.62f); b.set ("res", 0.25f);
        b.set ("att", 0.f); b.set ("dec", 0.45f); b.set ("sus", 0.6f); b.set ("rel", 0.2f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f);
        b.set ("e2a", 0.f); b.set ("e2d", 0.5f); b.set ("e2s", 0.15f);
        b.link (Src::Env2, "position", 0.f, 0.55f);
        b.link (Src::Vel, "position", 0.f, 0.2f);
        b.fx (0, chimera::FXComp);
        b.fx (1, chimera::FXEq, { { "lowcut", 30.f }, { "lowfreq", 90.f }, { "lowgain", 3.f }, { "highcut", 9000.f } });
        b.set ("master", 5.9f); } },
    { "spectral drift", "atmosphere", [] (Builder& b) { // every node its own frame of the spectra, wandering; an octave above on a send
        b.set ("table", 12); b.set ("position", 8.5f); b.set ("nodes", 40); b.set ("spread", 0.3f); b.set ("snap", 1); b.set ("speed", 0.14f);
        b.set ("chaos", 0.4f); b.set ("att", 0.85f); b.set ("dec", 0.5f); b.set ("sus", 0.8f); b.set ("rel", 0.85f); b.set ("cutoff", 0.66f);
        b.set ("res", 0.15f); b.set ("fold", 0.f); b.set ("net", 0.1f); b.set ("fm", 0.f); b.set ("driftRate", 0.25f); b.set ("driftSmooth", 1.f);
        b.link (Src::NodeRnd, "position", -0.45f, 0.45f);
        b.link (Src::Drift, "position", -0.12f, 0.12f);
        b.link (Src::Field, "cutoff", 0.f, 0.15f);
        b.fx (0, chimera::FXAmbient, { { "mix", 0.42f }, { "size", 0.8f } });
        b.fx (A0, chimera::FXGlitch, { { "note", 12.f }, { "tight", 0.3f }, { "fb", 0.35f }, { "mix", 1.f } });
        b.set ("sendA", 0.25f);
        b.set ("master", -6.8f); } },
    { "pulse choir", "pad", [] (Builder& b) {          // pulse width swept by an lfo, every node a little apart
        b.set ("table", 2); b.set ("position", 5.f); b.set ("nodes", 24); b.set ("spread", 0.25f); b.set ("snap", 1); b.set ("detune", 0.2f);
        b.set ("speed", 0.2f); b.set ("chaos", 0.3f); b.set ("att", 0.45f); b.set ("dec", 0.5f); b.set ("sus", 0.8f); b.set ("rel", 0.6f);
        b.set ("cutoff", 0.6f); b.set ("res", 0.2f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f); b.set ("l1rate", 0.3f);
        b.link (Src::Lfo1, "position", -0.25f, 0.25f);
        b.link (Src::NodeRnd, "position", -0.12f, 0.12f);
        b.link (Src::Field, "cutoff", 0.f, 0.18f);
        b.fx (0, chimera::FXChorus, { { "mix", 0.3f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.3f } });
        b.set ("master", -9.9f); } },
    { "harmonic ladder", "sequence", [] (Builder& b) { // one harmonic at a time: the nearer the Observer, the higher up the ladder
        b.set ("table", 13); b.set ("position", 0.f); b.set ("nodes", 16); b.set ("trig", 1); b.set ("trigSync", 14); b.set ("ring", 0.55f);
        b.set ("snap", 2); b.set ("spread", 0.f); b.set ("speed", 0.5f); b.set ("chaos", 0.15f); b.set ("att", 0.f); b.set ("dec", 0.28f);
        b.set ("sus", 0.f); b.set ("rel", 0.3f); b.set ("cutoff", 0.85f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f); b.set ("focus", 0.3f);
        b.link (Src::Field, "position", 0.f, 0.45f, CurveKind::Steps);
        b.link (Src::Wheel, "position", 0.f, 0.3f);
        b.fx (0, chimera::FXEq, { { "lowcut", 80.f }, { "highgain", -2.f } });
        b.fx (A0, chimera::FXDelay, { { "mode", 1.f }, { "fb", 0.42f } });
        b.fx (1, chimera::FXAmbient, { { "mix", 0.2f } });
        b.set ("sendA", 0.3f);
        b.set ("master", -0.3f); } },
    { "slow brass", "lead", [] (Builder& b) {          // brightness swells in with each note, the way brass opens
        b.set ("table", 5); b.set ("position", 1.f); b.set ("nodes", 10); b.set ("spread", 0.f); b.set ("snap", 0); b.set ("detune", 0.16f);
        b.set ("speed", 0.25f); b.set ("chaos", 0.12f); b.set ("att", 0.18f); b.set ("dec", 0.5f); b.set ("sus", 0.85f); b.set ("rel", 0.35f);
        b.set ("cutoff", 0.9f); b.set ("fold", 0.f); b.set ("net", 0.f); b.set ("fm", 0.f);
        b.set ("e2a", 0.35f); b.set ("e2d", 0.55f); b.set ("e2s", 0.55f); b.set ("e2r", 0.4f);
        b.link (Src::Env2, "position", 0.f, 0.7f);
        b.link (Src::Vel, "position", 0.f, 0.2f);
        b.fx (0, chimera::FXEq, { { "midfreq", 1200.f }, { "midgain", 2.f }, { "highcut", 12000.f } });
        b.fx (1, chimera::FXSpring, { { "mix", 0.2f } });
        b.set ("master", -8.2f); } },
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
    setIntervals (kHarmonicIntervals);
    setCustomScale (kMajorMask);
    engine.setRhythm (RhythmLanes());
    engine.setObsPath (ObsPath());
    setUserTable (nullptr); setUserTable (nullptr, {}, 1);
    setSample (nullptr);
    sampleWanted.clear(); samplePending = false;            // (one still being read is for the sound before)
    for (auto& ln : lanes) ln = NodeLane();
    seqSteps = defaultSeq();
    linksChanged();
    engine.syncSlots();
}

void MajonezProcessor::loadPreset (int index)
{
    if (index < 0 || index >= (int) presets.size()) return;
    const auto& pi = presets[(size_t) index];
    std::unique_ptr<juce::XmlElement> mine;
    if (pi.factoryIndex == 0 && hasUserInit()) mine = juce::XmlDocument::parse (userInitFile());
    if (mine != nullptr)
    {
        initSound();
        applySound (juce::ValueTree::fromXml (*mine).getChildWithName ("sound"));
    }
    else if (pi.factoryIndex >= 0)
    {
        initSound();
        Builder b { *this };
        kFactory[pi.factoryIndex].build (b);
        soundFromOld (b.legacy);
        // (a factory sound with only a touch of fm, and nothing moving it, takes the new fm at the same depth: it sounds the
        // same, and its fm knob is the good one. The ones made of fm keep the first)
        if (value (P::FmFirst) > 0.5f && value (P::Fm) <= 0.2f)
        {
            bool moved = ! lanes[NT::Fm].isFlat();
            for (const auto& l : links) moved = moved || l.target == P::Fm;
            if (! moved) setFmFirst (false);
        }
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

juce::File MajonezProcessor::userInitFile()
{
    juce::SharedResourcePointer<UserSettings> s;
    return s->file().getSiblingFile ("init.majonez");
}

bool MajonezProcessor::saveAsInit()
{
    juce::ValueTree t ("majonez-preset");
    t.setProperty ("name", "init", nullptr);
    t.setProperty ("version", 1, nullptr);
    t.appendChild (captureSound (true), nullptr);
    auto xml = t.createXml();
    const auto f = userInitFile();
    f.getParentDirectory().createDirectory();
    return xml != nullptr && xml->writeTo (f);
}

bool MajonezProcessor::savePreset (const juce::String& name, const juce::String& category)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    juce::ValueTree t ("majonez-preset");
    t.setProperty ("name", name.trim(), nullptr);
    t.setProperty ("category", category.isEmpty() ? juce::String ("yours") : category, nullptr);
    t.setProperty ("version", 1, nullptr);
    t.appendChild (captureSound (true), nullptr);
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
