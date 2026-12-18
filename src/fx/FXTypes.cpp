#include "FXTypes.h"

namespace chimera
{
namespace
{
struct TB
{
    std::vector<FXParamDef> v;
    juce::String prefix;
    FXParamDef& add (PType t, const juce::String& id, const juce::String& name, float mn, float mx, float def, const juce::String& unit,
                     float centre, const juce::String& legacy, const juce::String& help)
    {
        FXParamDef p;
        p.def.id = id; p.def.name = name; p.def.type = t; p.def.min = mn; p.def.max = mx; p.def.def = def; p.def.unit = unit; p.def.centre = centre;
        p.def.fx = true;
        p.legacyId = prefix + legacy;
        p.help = help;
        p.range = juce::NormalisableRange<float> (mn, mx);
        if (centre > mn && centre < mx) p.range.setSkewForCentre (centre);
        v.push_back (p);
        return v.back();
    }
    FXParamDef& f (const juce::String& id, const juce::String& name, float mn, float mx, float def, const juce::String& unit, float centre,
                   const juce::String& legacy, const juce::String& help)
    { return add (PType::Float, id, name, mn, mx, def, unit, centre, legacy, help); }
    FXParamDef& c (const juce::String& id, const juce::String& name, const juce::StringArray& ch, int def, const juce::String& legacy, const juce::String& help)
    {
        auto& p = add (PType::Choice, id, name, 0.f, (float) (ch.size() - 1), (float) def, "", 0.f, legacy, help);
        p.def.choices = ch; p.def.integer = true;
        return p;
    }
    FXParamDef& b (const juce::String& id, const juce::String& name, bool def, const juce::String& legacy, const juce::String& help)
    { auto& p = add (PType::Bool, id, name, 0.f, 1.f, def ? 1.f : 0.f, "", 0.f, legacy, help); p.def.randomizable = false; return p; }
};

// real(ish) gear (2.9): the trims around the unit, not on the hardware. IN drives it harder or softer, OUT sets what
// comes out, and with LINK on, turning one moves the other the opposite way: the unit is driven differently, the
// level stays put
void addGearTrims (TB& t)
{
    t.f ("trimIn", "IN", -24.f, 24.f, 0.f, "dB", 0.f, "trimIn",
         "not on the hardware: the level going into the unit. more drives it harder (tape, springs and chips saturate sooner)").def.randomizable = false;
    t.f ("trimOut", "OUT", -24.f, 24.f, 0.f, "dB", 0.f, "trimOut", "not on the hardware: the level coming out of the unit").def.randomizable = false;
    t.b ("trimLink", "LINK", false, "trimLink",
         "IN and OUT move together the opposite way: +5 dB in trims the output by 5 dB, so you hear the unit driven harder, not louder");
}

// 2.13: every other effect gets the same IN / OUT / LINK around it (some only come alive driven hard)
void addEffectTrims (TB& t)
{
    t.f ("trimIn", "IN", -24.f, 24.f, 0.f, "dB", 0.f, "trimIn",
         "the level going into the effect: more drives it harder (whatever saturates, compresses or reacts to level does so sooner)").def.randomizable = false;
    t.f ("trimOut", "OUT", -24.f, 24.f, 0.f, "dB", 0.f, "trimOut", "the level coming out of the effect").def.randomizable = false;
    t.b ("trimLink", "LINK", false, "trimLink",
         "IN and OUT move together the opposite way: +5 dB in trims the output by 5 dB, so you hear the effect driven harder, not louder");
}

std::vector<std::vector<FXParamDef>> buildAll()
{
    std::vector<std::vector<FXParamDef>> all ((size_t) NumFXTypes);
    {
        TB t; t.prefix = "drv_";
        t.c ("type", "character", { "Soft", "Tube", "Hard", "Fold", "Crush", "Pafnuty", "Fracture", "Huge", "Creature" }, 0, "type",
             "soft clip, tube warmth, hard clip, wavefolding, bit/rate crushing; after Airwindows: PAFNUTY (pick the harmonics), "
             "FRACTURE (folds upon folds), HUGE (a dirty, dirty loudenator), CREATURE (a soft slew beast)");
        t.f ("amt", "drive", 0.f, 1.f, 0.3f, "%", 0.f, "amt", "how hard the signal is pushed (PAFNUTY: how much of the harmonics is added)");
        t.f ("tone", "tone", -1.f, 1.f, 0.f, "bipolar%", 0.f, "tone", "darker (left) or brighter (right) after the drive");
        t.f ("mix", "mix", 0.f, 1.f, 1.f, "%", 0.f, "mix", "dry / driven balance");
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level after the drive").def.randomizable = false;
        t.f ("crush", "crush", 0.f, 1.f, 0.5f, "%", 0.f, "crush", "bit and sample-rate reduction (crush character)");
        // 2.12: PAFNUTY's harmonics (Chebyshev polynomials: each knob adds or subtracts exactly that harmonic)
        for (int h = 2; h <= 10; ++h)
            t.f ("h" + juce::String (h), juce::String (h) + (h == 2 ? "nd" : h == 3 ? "rd" : "th"), -1.f, 1.f, h == 2 ? 0.35f : h == 3 ? 0.5f : 0.f,
                 "bipolar%", 0.f, "h" + juce::String (h),
                 "PAFNUTY: the " + juce::String (h) + (h == 2 ? "nd" : h == 3 ? "rd" : "th")
                 + " harmonic: right adds it, left adds it upside down (which can take away what is already there)");
        t.f ("folds", "folds", 0.f, 8.f, 0.f, "", 0.f, "folds", "FRACTURE: how many times the wave is folded over itself before it is wrapped").def.integer = true;
        t.f ("thresh", "threshold", 0.f, 1.f, 0.5f, "%", 0.f, "thresh", "FRACTURE: past the fold, how much of the wrapped wave comes back (left: flat, right: the full fold)");
        t.f ("nasty", "nasty", 0.f, 1.f, 0.2f, "%", 0.f, "nasty", "HUGE: how close to aliasing the high harmonics may wiggle before they are cut off");
        t.f ("depth", "depth", 0.f, 1.f, 0.26f, "%", 0.f, "depth", "CREATURE: how many slew stages the sound goes through: more is darker and woollier");
        auto& d = t.v;
        d[DrvP::Crush].showIf = DrvP::Type; d[DrvP::Crush].showMask = 1u << DrvType::Crush;
        for (int k = DrvP::H2; k <= DrvP::H10; ++k) { d[(size_t) k].showIf = DrvP::Type; d[(size_t) k].showMask = 1u << DrvType::Pafnuty; }
        for (int k : { (int) DrvP::Folds, (int) DrvP::Thresh }) { d[(size_t) k].showIf = DrvP::Type; d[(size_t) k].showMask = 1u << DrvType::Fracture; }
        d[DrvP::Nasty].showIf = DrvP::Type; d[DrvP::Nasty].showMask = 1u << DrvType::Huge;
        d[DrvP::Depth].showIf = DrvP::Type; d[DrvP::Depth].showMask = 1u << DrvType::Creature;
        addEffectTrims (t);                              // 2.13
        all[FXDrive] = t.v;
    }
    {
        TB t; t.prefix = "cho_";
        t.c ("mode", "mode", { "Chorus", "Ensemble", "Flanger", "Vibrato", "Take Care" }, 0, "mode",
             "chorus, lush 3-voice ensemble, flanger, pitch vibrato, or TAKE CARE (after Airwindows): a lush chorus ensemble universe");
        t.f ("rate", "rate", 0.01f, 10.f, 0.6f, "Hz", 1.f, "rate", "modulation speed");
        t.f ("depth", "depth", 0.f, 1.f, 0.5f, "%", 0.f, "depth", "modulation amount");
        t.f ("delay", "delay", 0.5f, 30.f, 7.f, "ms", 7.f, "delay", "base delay time");
        t.f ("fb", "feedback", -0.95f, 0.95f, 0.f, "bipolar%", 0.f, "fb", "feedback (the flanger's resonance)");
        t.f ("mix", "mix", 0.f, 1.f, 0.5f, "%", 0.f, "mix", "dry / wet balance");
        t.f ("width", "width", 0.f, 1.f, 1.f, "%", 0.f, "width", "stereo spread");
        // 2.12: TAKE CARE, after Airwindows TakeCare: nine chorus lines in three Householder grids, fed back
        t.f ("rando", "random", 0.f, 1.f, 0.5f, "%", 0.f, "rando", "TAKE CARE: every turn of the sweep at a new, random speed");
        t.f ("buffer", "buffer", 0.f, 1.f, 0.3f, "%", 0.f, "buffer", "TAKE CARE: how long the lines are: small is a lush ensemble, large an illbient sea (and with feedback it can howl)");
        t.f ("derez", "derez", 0.f, 1.f, 0.5f, "%", 0.f, "derez", "TAKE CARE: the inside runs at a lower rate: left in steps, centre full rate, right smoothly lower").def.pops = true;
        {
            auto& d = t.v;
            const uint32_t classic = (1u << 4) - 1u, care = 1u << 4;
            d[ChoP::Delay].showIf = ChoP::Mode; d[ChoP::Delay].showMask = classic;
            for (int k : { (int) ChoP::Rando, (int) ChoP::Buffer, (int) ChoP::Derez }) { d[(size_t) k].showIf = ChoP::Mode; d[(size_t) k].showMask = care; }
        }
        addEffectTrims (t);                              // 2.13
        all[FXChorus] = t.v;
    }
    {
        TB t; t.prefix = "pha_";
        t.c ("stages", "stages", { "4", "6", "8", "12" }, 1, "stages", "number of allpass stages (more notches)");
        t.f ("rate", "rate", 0.01f, 10.f, 0.3f, "Hz", 0.5f, "rate", "sweep speed");
        t.f ("depth", "depth", 0.f, 1.f, 0.7f, "%", 0.f, "depth", "sweep range");
        t.f ("center", "center", 100.f, 8000.f, 800.f, "Hz", 1000.f, "center", "centre of the sweep");
        t.f ("fb", "feedback", -0.95f, 0.95f, 0.3f, "bipolar%", 0.f, "fb", "resonance of the notches");
        t.f ("mix", "mix", 0.f, 1.f, 0.5f, "%", 0.f, "mix", "dry / wet balance");
        t.f ("stereo", "stereo", 0.f, 1.f, 0.5f, "%", 0.f, "stereo", "phase offset between left and right");
        addEffectTrims (t);                              // 2.13
        all[FXPhaser] = t.v;
    }
    {
        TB t; t.prefix = "eq_";
        t.f ("lowcut", "low cut", 20.f, 1000.f, 20.f, "Hz", 100.f, "lowcut", "removes everything below");
        t.f ("lowfreq", "low freq", 30.f, 1000.f, 120.f, "Hz", 150.f, "lowfreq", "low shelf frequency");
        t.f ("lowgain", "low gain", -18.f, 18.f, 0.f, "dB", 0.f, "lowgain", "low shelf boost / cut");
        t.f ("midfreq", "mid freq", 100.f, 10000.f, 1000.f, "Hz", 1000.f, "midfreq", "mid band frequency");
        t.f ("midgain", "mid gain", -18.f, 18.f, 0.f, "dB", 0.f, "midgain", "mid band boost / cut");
        t.f ("midq", "mid q", 0.2f, 8.f, 0.8f, "", 1.f, "midq", "mid band width (higher = narrower)");
        t.f ("highfreq", "high freq", 1000.f, 18000.f, 6000.f, "Hz", 5000.f, "highfreq", "high shelf frequency");
        t.f ("highgain", "high gain", -18.f, 18.f, 0.f, "dB", 0.f, "highgain", "high shelf boost / cut");
        t.f ("highcut", "high cut", 1000.f, 20000.f, 20000.f, "Hz", 6000.f, "highcut", "removes everything above");
        addEffectTrims (t);                              // 2.13
        all[FXEq] = t.v;
    }
    {
        TB t; t.prefix = "cmp_";
        t.f ("thresh", "threshold", -60.f, 0.f, -18.f, "dB", 0.f, "thresh", "level above which the compressor reduces gain");
        t.f ("ratio", "ratio", 1.f, 20.f, 3.f, "x", 4.f, "ratio", "how strongly levels above the threshold are reduced");
        t.f ("attack", "attack", 0.1f, 100.f, 10.f, "ms", 10.f, "attack", "how fast it clamps down");
        t.f ("release", "release", 10.f, 2000.f, 150.f, "ms", 200.f, "release", "how fast it lets go");
        t.f ("knee", "knee", 0.f, 24.f, 6.f, "dB", 0.f, "knee", "softens the transition around the threshold");
        t.f ("makeup", "makeup", 0.f, 24.f, 0.f, "dB", 0.f, "makeup", "gain added after compression").def.randomizable = false;
        t.f ("mix", "mix", 0.f, 1.f, 1.f, "%", 0.f, "mix", "parallel compression: dry / compressed balance");
        // 2.12: BUTTER, after Airwindows ButterComp2: the two halves of the wave compressed apart, on alternate samples
        t.c ("character", "character", { "Clean", "Butter" }, 0, "character",
             "CLEAN: threshold, ratio and times. BUTTER (after Airwindows ButterComp2): one knob, the top and bottom of the wave compressed on their own, soft and glued");
        t.f ("butter", "compress", 0.f, 1.f, 0.4f, "%", 0.f, "butter", "BUTTER: how much it compresses (and how far the level is pushed into it)");
        {
            auto& d = t.v;
            for (int k = CmpP::Thresh; k <= CmpP::Knee; ++k) { d[(size_t) k].showIf = CmpP::Character; d[(size_t) k].showMask = 1u; }
            d[CmpP::Butter].showIf = CmpP::Character; d[CmpP::Butter].showMask = 2u;
        }
        addEffectTrims (t);                              // 2.13
        all[FXComp] = t.v;
    }
    {
        TB t; t.prefix = "dly_";
        t.c ("mode", "mode", { "Stereo", "Ping-pong", "Diffuse" }, 0, "mode", "clean stereo, ping-pong or smeared diffuse echoes");
        t.b ("sync", "sync", true, "sync", "times follow the song tempo");
        t.f ("timeL", "time l", 1.f, 2000.f, 375.f, "ms", 300.f, "timeL", "left delay time (sync off)");
        t.f ("timeR", "time r", 1.f, 2000.f, 500.f, "ms", 300.f, "timeR", "right delay time (sync off)");
        t.c ("divL", "div l", tempoDivisionNames(), 12, "divL", "left delay as a note value (sync on)");
        t.c ("divR", "div r", tempoDivisionNames(), 7, "divR", "right delay as a note value (sync on)");
        t.f ("fb", "feedback", 0.f, 1.f, 0.4f, "%", 0.f, "fb", "how many repeats");
        t.f ("mix", "mix", 0.f, 1.f, 0.3f, "%", 0.f, "mix", "dry / echo balance");
        t.f ("lowcut", "low cut", 20.f, 2000.f, 80.f, "Hz", 200.f, "lowcut", "thins the repeats");
        t.f ("highcut", "high cut", 500.f, 20000.f, 8000.f, "Hz", 4000.f, "highcut", "darkens the repeats");
        t.f ("moddepth", "mod", 0.f, 1.f, 0.15f, "%", 0.f, "moddepth", "pitch wobble of the repeats");
        t.f ("modrate", "mod rate", 0.05f, 5.f, 0.4f, "Hz", 0.5f, "modrate", "wobble speed");
        t.f ("sat", "saturation", 0.f, 1.f, 0.1f, "%", 0.f, "sat", "warmth that builds up with every repeat");
        t.f ("diffuse", "diffusion", 0.f, 1.f, 0.f, "%", 0.f, "diffuse", "smears the echoes towards a reverb");
        t.f ("width", "width", 0.f, 1.f, 1.f, "%", 0.f, "width", "stereo spread of the echoes");
        t.f ("duck", "ducking", 0.f, 1.f, 0.f, "%", 0.f, "duck", "echoes get quieter while you play");
        t.b ("freeze", "freeze", false, "freeze", "loops what is in the delay forever");
        // majonez: the times in ms while free, the note values while synced
        for (int k : { (int) DlyP::TimeL, (int) DlyP::TimeR }) { t.v[(size_t) k].showIf = DlyP::Sync; t.v[(size_t) k].showMask = 1u; }
        for (int k : { (int) DlyP::DivL, (int) DlyP::DivR }) { t.v[(size_t) k].showIf = DlyP::Sync; t.v[(size_t) k].showMask = 2u; }
        addEffectTrims (t);                              // 2.13
        all[FXDelay] = t.v;
    }
    {
        TB t; t.prefix = "rvb_";
        t.c ("mode", "mode", { "Room", "Hall", "Plate", "Cloud", "Shimmer" }, 1, "mode", "space character: room, hall, plate, endless cloud or pitched shimmer");
        t.f ("mix", "mix", 0.f, 1.f, 0.25f, "%", 0.f, "mix", "dry / reverb balance");
        t.f ("predelay", "pre-delay", 0.f, 500.f, 20.f, "ms", 50.f, "predelay", "gap before the reverb starts");
        t.f ("size", "size", 0.f, 1.f, 0.6f, "%", 0.f, "size", "size of the space").def.pops = true;     // new line lengths: clicks
        t.f ("decay", "decay", 0.2f, 60.f, 3.5f, "s", 4.f, "decay", "how long the tail lasts");
        t.f ("damp", "damping", 0.f, 1.f, 0.4f, "%", 0.f, "damp", "how quickly highs die away in the tail");
        t.f ("bass", "bass decay", 0.5f, 2.f, 1.1f, "x", 1.f, "bass", "lows decay shorter (<1) or longer (>1)");
        t.f ("diffusion", "diffusion", 0.f, 1.f, 0.8f, "%", 0.f, "diffusion", "smoothness: low = grainy echoes, high = creamy");
        t.f ("moddepth", "mod", 0.f, 1.f, 0.4f, "%", 0.f, "moddepth", "gentle movement inside the tail");
        t.f ("modrate", "mod rate", 0.05f, 5.f, 0.5f, "Hz", 0.6f, "modrate", "speed of that movement");
        t.f ("shimmer", "shimmer", 0.f, 1.f, 0.4f, "%", 0.f, "shimmer", "amount of pitch-shifted tail (shimmer mode)");
        t.c ("shimpitch", "shimmer pitch", { "+12", "+7", "+19", "+24", "-12" }, 0, "shimpitch", "interval of the shimmer");
        t.f ("lowcut", "low cut", 20.f, 1000.f, 60.f, "Hz", 150.f, "lowcut", "removes lows from the reverb");
        t.f ("highcut", "high cut", 1000.f, 20000.f, 12000.f, "Hz", 6000.f, "highcut", "removes highs from the reverb");
        t.f ("width", "width", 0.f, 1.f, 1.f, "%", 0.f, "width", "stereo width of the tail");
        t.f ("duck", "ducking", 0.f, 1.f, 0.f, "%", 0.f, "duck", "the tail gets quieter while you play");
        t.b ("freeze", "freeze", false, "freeze", "holds the tail forever");
        t.f ("early", "early", 0.f, 1.f, 0.3f, "%", 0.f, "early", "early reflections (the room's first bounces)");
        addEffectTrims (t);                              // 2.13
        all[FXReverb] = t.v;
    }
    {
        TB t; t.prefix = "spr_";
        t.f ("mix", "mix", 0.f, 1.f, 0.35f, "%", 0.f, "mix", "dry / spring balance");
        t.f ("decay", "decay", 0.5f, 10.f, 2.5f, "s", 2.5f, "decay", "how long the springs ring");
        t.f ("tension", "tension", 0.f, 1.f, 0.5f, "%", 0.f, "tension", "spring tightness (the 'boing' character)").def.pops = true;      // the tank is rebuilt
        t.f ("length", "length", 0.f, 1.f, 0.5f, "%", 0.f, "length", "spring length (longer = slower echoes)").def.pops = true;      // the tank is rebuilt
        t.c ("count", "springs", { "1", "2", "3" }, 2, "count", "number of springs");
        t.f ("tone", "tone", 0.f, 1.f, 0.5f, "%", 0.f, "tone", "dark to bright");
        t.f ("drip", "drip", 0.f, 1.f, 0.5f, "%", 0.f, "drip", "the metallic 'drip' of the springs").def.pops = true;      // the tank is rebuilt
        t.f ("drive", "drive", 0.f, 1.f, 0.2f, "%", 0.f, "drive", "overdrives the spring tank input");
        t.f ("width", "width", 0.f, 1.f, 0.7f, "%", 0.f, "width", "stereo spread");
        addEffectTrims (t);                              // 2.13
        all[FXSpring] = t.v;
    }
    {
        TB t; t.prefix = "tap_";
        t.f ("drive", "drive", 0.f, 1.f, 0.4f, "%", 0.f, "drive", "how hard the tape is hit");
        t.f ("sat", "saturation", 0.f, 1.f, 0.5f, "%", 0.f, "sat", "magnetic saturation (compression and harmonics)");
        t.f ("bias", "bias", 0.f, 1.f, 0.5f, "%", 0.f, "bias", "under-biased (gritty) to over-biased (soft)");
        t.c ("speed", "speed", { "7.5 ips", "15 ips", "30 ips" }, 1, "speed", "tape speed: slower = darker, bigger head bump");
        t.f ("wow", "wow", 0.f, 1.f, 0.2f, "%", 0.f, "wow", "slow pitch drift");
        t.f ("flutter", "flutter", 0.f, 1.f, 0.2f, "%", 0.f, "flutter", "fast pitch flutter");
        t.f ("hiss", "hiss", 0.f, 1.f, 0.05f, "%", 0.f, "hiss", "tape noise");
        t.f ("age", "age", 0.f, 1.f, 0.f, "%", 0.f, "age", "worn tape: dropouts and lost highs");
        t.f ("tone", "tone", -1.f, 1.f, 0.f, "bipolar%", 0.f, "tone", "darker or brighter");
        t.f ("bump", "head bump", 0.f, 1.f, 0.5f, "%", 0.f, "bump", "low-end bump of the playback head");
        t.f ("mix", "mix", 0.f, 1.f, 1.f, "%", 0.f, "mix", "dry / tape balance");
        t.f ("out", "output", -12.f, 12.f, 0.f, "dB", 0.f, "out", "level after the tape").def.randomizable = false;
        // 2.12: a second machine, after Airwindows ToTape9
        t.c ("model", "machine", { "Hysteresis", "ToTape9" }, 0, "model",
             "HYSTERESIS: magnetisation modelled, with wow and speed. TOTAPE9 (after Airwindows): Dubly encode and decode, flutter, "
             "bias as slew, a head bump you can tune, and a clipper that treats the peaks gently");
        t.f ("shape", "dubly shape", 0.f, 1.f, 0.5f, "%", 0.f, "shape", "TOTAPE9: where the Dubly noise reduction's emphasis sits (with TONE as how much of it)");
        t.f ("flutspd", "flutter speed", 0.f, 1.f, 0.5f, "%", 0.f, "flutspd", "TOTAPE9: how fast the flutter goes");
        t.f ("headfrq", "head freq", 0.f, 1.f, 0.5f, "%", 0.f, "headfrq", "TOTAPE9: where the head bump sits (25 - 200 Hz)");
        {
            auto& d = t.v;
            for (int k : { (int) TapP::Sat, (int) TapP::Speed, (int) TapP::Wow }) { d[(size_t) k].showIf = TapP::Model; d[(size_t) k].showMask = 1u; }
            for (int k : { (int) TapP::Shape, (int) TapP::FlutSpd, (int) TapP::HeadFrq }) { d[(size_t) k].showIf = TapP::Model; d[(size_t) k].showMask = 2u; }
            d[TapP::Tone].help = "darker or brighter (TOTAPE9: the tilt of the Dubly emphasis)";
        }
        addEffectTrims (t);                              // 2.13
        all[FXTape] = t.v;
    }
    {
        // real(ish) gear: names as printed on the hardware
        TB t; t.prefix = "swamp_";
        t.f ("rate", "RATE", 0.15f, 30.f, 1.6f, "Hz", 2.f, "rate",
             "rate of change: how often the random pitch moves come, from rare to nervous (average moves per second)");
        t.f ("damp", "DAMP", 1.f, 1500.f, 45.f, "ms", 60.f, "damp",
             "modulation slope: low = sudden jumps and glitches, high = slow drifts you hear as chorus (add some dry)");
        t.f ("depth", "DEPTH", 0.f, 1.f, 0.55f, "%", 0.f, "depth",
             "modulation depth: how far the delay time is pushed around. tuned for subtle moves, less is more");
        t.f ("lpg", "LPG", 0.f, 1.f, 0.55f, "%", 0.f, "lpg",
             "envelope amount into the low pass gate: low = dark, chokes soft notes, less sustain. high = brighter, longer, more BBD hiss");
        t.f ("mix", "MIX", 0.f, 1.f, 1.f, "%", 0.f, "mix", "dry / wet: full wet is vibrato, blend in dry for chorus");
        t.f ("volume", "VOLUME", -60.f, 12.f, 0.f, "dB", 0.f, "volume", "output level, unity around noon").def.randomizable = false;
        t.b ("boost", "BOOST", true, "boost", "inside jumper: +6 dB into the circuit (on as shipped). off = cleaner, quieter");
        t.b ("pad", "PAD", true, "pad", "inside jumper: -6 dB for line-level sources like this synth (the manual's line-level setting). off = hotter, grittier");
        t.f ("lpgadj", "LPG ADJUST", 300.f, 3000.f, 850.f, "Hz", 950.f, "lpgadj",
             "inside trimpot: where the low pass gate rests. lower = darker, and it takes more level to open").def.randomizable = false;
        addGearTrims (t);
        all[FXSwamp] = t.v;
    }
    {
        TB t; t.prefix = "ovr_";
        t.f ("tune", "TUNE", 0.f, 10.f, 5.f, "dial", 0.f, "tune",
             "like the dial of a receiver: sweeps the demodulator through stations, squeals, crackle and noise. very fine, very non-linear. a modulator dragged here is the T input");
        t.f ("shift", "SHIFT", 0.f, 1.f, 0.3f, "%", 0.f, "shift",
             "how accurately the receiver tracks the signal. often acts like a crude filter that darkens as you turn it up; depends a lot on TUNE");
        t.f ("drive", "DRIVE", 0.f, 1.f, 0.25f, "%", 0.f, "drive",
             "JFET preamp, clean to dirty, on both wet and dry. pushed, it drives the radio out of lock: the more drive, the more artifacts");
        t.f ("wet", "WET", -60.f, 12.f, 0.f, "dB", 0.f, "wet", "how much of the radio reaches the output (it comes out phase-inverted)").def.randomizable = false;
        t.f ("dry", "DRY", -60.f, 12.f, -60.f, "dB", 0.f, "dry", "how much of the driven dry signal reaches the output").def.randomizable = false;
        t.c ("range", "R", { "1", "2" }, 0, "range", "range of TUNE: 1 = normal, 2 = extended (wilder, fizzier)").def.randomizable = false;
        t.c ("filter", "F", { "0", "1" }, 0, "filter", "voice filter on the wet signal: 0 = off, 1 = on (about 300 Hz to 3 kHz)").def.randomizable = false;
        t.f ("noise", "NOISE", -60.f, 12.f, 0.f, "dB", 0.f, "noise",
             "the radio's own sound: its hiss, and the squeal and crackle it makes while you are not playing. noon = the pedal as it is, "
             "all the way down = silent between notes and no hiss, up = more of it").def.randomizable = false;
        addGearTrims (t);
        all[FXOver] = t.v;
    }
    {
        TB t; t.prefix = "str_";
        t.f ("width", "width", 0.f, 2.f, 1.f, "%", 1.f, "width", "stereo width: 0% is mono, 100% as it is, 200% twice as wide (the sides turned up)");
        t.f ("monobelow", "bass mono", 20.f, 500.f, 20.f, "Hz", 120.f, "monobelow", "below this frequency the sound is made mono (tight, centred lows). all the way left: off");
        t.f ("balance", "balance", -1.f, 1.f, 0.f, "bipolar%", 0.f, "balance", "turns one side down: left of centre quietens the right, and the other way round");
        t.f ("haas", "haas", -30.f, 30.f, 0.f, "ms", 0.f, "haas", "delays one side by a few milliseconds: width from a mono sound. right of centre delays the right, left the left");
        t.b ("invl", "invert L", false, "invl", "flips the polarity of the left channel");
        t.b ("invr", "invert R", false, "invr", "flips the polarity of the right channel");
        t.b ("swap", "swap L/R", false, "swap", "left becomes right and right becomes left");
        t.b ("mono", "mono", false, "mono", "sums everything to mono");
        t.c ("listen", "listen", { "stereo", "mid", "side" }, 0, "listen", "hear only the middle (what both sides share) or only the sides (what differs)").def.randomizable = false;
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level after the stereo tool").def.randomizable = false;
        // 2.9: the Aphex Aural Exciter and Big Bottom (after the Type B circuit and the Model 204), before the stereo work
        t.f ("exTune", "exciter tune", 800.f, 6000.f, 3000.f, "Hz", 2400.f, "exTune",
             "aural exciter: where the excitement starts. lower picks up the mids and presence, higher is airier");
        t.f ("exHarm", "harmonics", 0.f, 1.f, 0.f, "%", 0.f, "exHarm",
             "aural exciter: how rich the generated harmonics are. low is natural (voices, mixes), high gives edge (drums, guitars, synths). transients get the most");
        t.f ("exMix", "exciter mix", 0.f, 1.f, 0.f, "%", 0.f, "exMix", "aural exciter: how much of it is added. a little goes a long way; too much turns harsh. all the way down: off");
        t.f ("bbTune", "bottom tune", 50.f, 190.f, 110.f, "Hz", 100.f, "bbTune",
             "big bottom: which bass it works on. lower for the deepest lows, higher to take in more of the bass");
        t.f ("bbDrive", "bottom drive", 0.f, 1.f, 0.5f, "%", 0.f, "bbDrive",
             "big bottom: how hard the bass hits its dynamics processor. more is longer bass sustain (the dot lights on the peaks when it works)");
        t.f ("bbMix", "bottom mix", 0.f, 1.f, 0.f, "%", 0.f, "bbMix",
             "big bottom: how much of it is added: more bass and sustain without the peaks growing. all the way down: off");
        addEffectTrims (t);                              // 2.13
        all[FXStereo] = t.v;
    }
    {
        TB t; t.prefix = "ir_";
        auto& ir = t.f ("ir", "IR", 0.f, 65535.f, 1.f, "", 0.f, "ir", "which impulse response (pick it in the browser)");
        ir.def.integer = true; ir.def.randomizable = false;
        t.f ("mix", "mix", 0.f, 1.f, 0.3f, "%", 0.f, "mix", "dry / convolved balance");
        t.f ("predelay", "pre-delay", 0.f, 300.f, 0.f, "ms", 40.f, "predelay", "gap before the IR starts");
        t.f ("start", "start", 0.f, 1000.f, 0.f, "ms", 150.f, "start", "skips the beginning of the IR (drop the direct sound, start in the tail)").def.pops = true;      // the IR is rebuilt
        t.f ("length", "length", 0.02f, 1.f, 1.f, "%", 0.f, "length", "how much of the IR is used: shorter fades it out sooner (and costs less CPU)").def.pops = true;      // the IR is rebuilt
        t.f ("size", "size", 0.5f, 2.f, 1.f, "%", 1.f, "size", "stretches the IR: bigger is longer and darker, smaller is shorter and brighter").def.pops = true;      // the IR is rebuilt
        t.b ("reverse", "reverse", false, "reverse", "plays the IR backwards: the swell before the sound");
        t.f ("lowcut", "low cut", 20.f, 2000.f, 20.f, "Hz", 200.f, "lowcut", "removes lows from the convolved sound. all the way left: off");
        t.f ("highcut", "high cut", 500.f, 20000.f, 20000.f, "Hz", 5000.f, "highcut", "removes highs from the convolved sound. all the way right: off");
        t.f ("bass", "bass", -12.f, 12.f, 0.f, "dB", 0.f, "bass", "low shelf at 250 Hz on the convolved sound");
        t.f ("treble", "treble", -12.f, 12.f, 0.f, "dB", 0.f, "treble", "high shelf at 4 kHz on the convolved sound");
        t.f ("width", "width", 0.f, 2.f, 1.f, "%", 1.f, "width", "stereo width of the convolved sound");
        t.f ("level", "level", -24.f, 12.f, 0.f, "dB", 0.f, "level", "level of the convolved sound (IRs are matched in loudness)").def.randomizable = false;
        t.f ("fade", "fade out", 0.f, 1.f, 0.35f, "%", 0.f, "fade", "how the shortened IR ends: 0 stops dead at LENGTH, more fades it out over that much of what is left").def.pops = true;      // the IR is rebuilt
        addEffectTrims (t);                              // 2.13
        all[FXIR] = t.v;
    }
    {
        // the RE-201's panel prints 0 - 10 under every knob
        TB t; t.prefix = "jur_";
        t.f ("invol", "INSTRUMENT VOLUME", 0.f, 10.f, 6.f, "dial", 0.f, "invol",
             "how hard the machine is hit: the dry sound, the record level (watch the VU meter: around 0 is clean, past it the tape saturates) and the reverb send");
        t.c ("mode", "MODE SELECTOR", { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "REVERB ONLY" }, 3, "mode",
             "which playback heads (1 short, 2 medium, 3 long) and whether the springs are on: 1-4 echo only, 5-11 echo and reverb, 12 reverb only");
        t.f ("bass", "BASS", 0.f, 10.f, 5.f, "dial", 0.f, "bass", "bass of the echoes (+-10 dB at 100 Hz), not the dry sound");
        t.f ("treble", "TREBLE", 0.f, 10.f, 5.f, "dial", 0.f, "treble", "treble of the echoes (+-10 dB at 5 kHz), not the dry sound");
        t.f ("revvol", "REVERB VOLUME", 0.f, 10.f, 3.f, "dial", 0.f, "revvol", "level of the three springs (modes 5 - 12)");
        t.f ("rate", "REPEAT RATE", 0.f, 10.f, 5.f, "dial", 0.f, "rate",
             "motor speed: clockwise runs the tape faster, so the echoes come sooner and brighter. the motor takes its time to get there, so turning it bends the pitch of what is on the tape");
        t.f ("intensity", "INTENSITY", 0.f, 10.f, 4.f, "dial", 0.f, "intensity",
             "how much of the echo goes back onto the tape: more repeats. past 6 - 7 it runs away into oscillation");
        t.f ("echovol", "ECHO VOLUME", 0.f, 10.f, 5.f, "dial", 0.f, "echovol", "level of the echoes (straight to echo)");
        t.c ("input", "INPUT", { "INSTRUMENT", "FROM PA" }, 0, "input",
             "which jack: INSTRUMENT keeps the dry sound in the output, FROM PA (a mixer's send) gives echo and reverb only").def.randomizable = false;
        t.c ("output", "OUTPUT", { "L", "M", "H" }, 1, "output", "output level switch: L -12 dB, M unity, H +8 dB").def.randomizable = false;
        t.b ("cancel", "ECHO CANCEL", false, "cancel", "the footswitch: stops recording, so the echoes on the tape play out once and stop");
        t.f ("reclevel", "REC CURRENT", -12.f, 12.f, 0.f, "dB", 0.f, "reclevel",
             "inside, VR11: how much current reaches the record head for the same VU reading. up = more tape saturation and squash").def.randomizable = false;
        t.f ("bias", "BIAS", -1.f, 1.f, 0.f, "bipolar%", 0.f, "bias",
             "inside, VR21: set for the most output (centre). under-biased (left) is brighter and grittier, over-biased (right) cleaner and darker").def.randomizable = false;
        t.f ("intadj", "INTENSITY ADJ", 5.f, 9.f, 6.75f, "dial", 0.f, "intadj",
             "inside, VR12: where on the INTENSITY dial the loop starts to run away").def.randomizable = false;
        t.c ("tape", "TAPE", { "new", "used", "worn" }, 1, "tape",
             "the tape loop: new is brighter and steadier, worn is darker, wobblier and has a splice that passes the heads").def.randomizable = false;
        t.b ("sync", "SYNC", false, "sync", "not on the machine: the motor follows the song tempo so that the longest head in use lands on the note value");
        t.c ("div", "NOTE", tempoDivisionNames(), 12, "div", "the note value for the longest head in use (sync on)");
        addGearTrims (t);
        // 2.10: the second machine. The RE-301 Chorus Echo shares the motor, the tape, the tone and the springs;
        // these are its own
        t.c ("model", "MODEL", { "RE-201 SPACE ECHO", "RE-301 CHORUS ECHO" }, 0, "model",
             "not on the machine: which machine. the RE-301 has heads closer together, a sound on sound head a whole loop away, and a chorus").def.randomizable = false;
        t.c ("mode301", "MODE", { "1", "2", "3", "1+2", "2+3", "1+3", "1+2+3" }, 3, "mode301",
             "RE-301: which playback heads (1 short, 2 medium, 3 long), alone or together");
        t.b ("echoOn", "ECHO", true, "echoOn", "RE-301: the echoes on or off (the tape keeps running)");
        t.b ("sos", "S on S", false, "sos",
             "RE-301 sound on sound: the erase head stops and a fourth head a whole loop away (10 - 35 s) plays back: every pass records on top of the last, as a looper");
        t.b ("chorusOn", "CHORUS", false, "chorusOn",
             "RE-301: the bucket brigade chorus on the dry sound (the direct level drops a little to make room), and its LFOs wobble the motor, so the echoes shimmer too");
        t.f ("chorusInt", "CHORUS INTENSITY", 0.f, 10.f, 5.f, "dial", 0.f, "chorusInt",
             "RE-301: how deep the chorus goes: its delay from 2 to 12 ms, its sweep with it");
        // 2.13: past INTENSITY ADJ the loop runs away. The machine keeps howling with nothing going in; here it dies
        // away once the input has been quiet for a second, unless RUN ON is on
        t.b ("runon", "RUN ON", false, "runon",
             "not on the machine: a runaway (INTENSITY past INTENSITY ADJ) keeps howling with nothing coming in, as on the machine. "
             "off: once the input has been quiet for a second, the runaway dies away").def.randomizable = false;
        all[FXJurand] = t.v;
    }
    {
        TB t; t.prefix = "gon_";
        t.f ("mix", "MIX", 0.f, 1.f, 0.5f, "%", 0.f, "mix", "clean to delayed: all the way clockwise is only the echoes, a little louder");
        t.f ("lpf", "LPF", 250.f, 12000.f, 4000.f, "Hz", 2000.f, "lpf",
             "resonant low-pass on the repeats, inside the loop: open for the noise and artifacts, closed for a mellow hump. it can push the loop into oscillation");
        t.f ("regen", "REGEN", 0.f, 1.f, 0.3f, "%", 0.f, "regen",
             "how many repeats: turned up they smear into a saturated blur, near the top they last forever, past it they oscillate. with the intervals, older notes keep getting shifted");
        t.f ("glide", "GLIDE", 0.f, 2.f, 0.f, "s", 0.3f, "glide",
             "slides between the steps instead of jumping. long glides never quite arrive before the next step");
        const juce::StringArray iv { "-2 oct", "-oct -5th", "-1 oct", "-5th", "-4th", "off", "+4th", "+5th", "+1 oct", "+oct +5th", "+2 oct" };
        t.c ("int1", "INT 1", iv, 3, "int1", "the first step of the sequence: how far the delay time (and the pitch of what is in the delay) moves. noon skips the step");
        t.c ("int2", "INT 2", iv, 5, "int2", "the second step, counted from the first (two -5ths make an octave and a second). noon skips the step");
        const juce::StringArray nv { "1/4", "1/8 dotted", "1/8" };
        t.c ("tog1", "BASE STEP", nv, 0, "tog1", "how long the base step lasts. with both intervals off it divides the tap tempo: the delay time");
        t.c ("tog2", "INT 1 STEP", nv, 0, "tog2", "how long the first interval lasts (in modulation mode: the randomness)");
        t.c ("tog3", "INT 2 STEP", nv, 0, "tog3", "how long the second interval lasts (in modulation mode: the shape)");
        t.f ("time", "TAP", 30.f, 40000.f, 500.f, "ms", 500.f, "time",
             "the tapped tempo: the base delay time and the length of a quarter step. long taps push the chips far past their range (up to 40 s, very degraded)").def.randomizable = false;
        t.b ("sync", "SYNC", false, "sync", "follow the song tempo instead of the tap (like MIDI clock): one tap = one beat").def.randomizable = false;
        t.b ("hold", "HOLD", false, "hold", "hold the tap footswitch: runaway oscillation, as if REGEN were all the way up").def.randomizable = false;
        t.b ("step", "STEP", false, "step", "in step mode, each press moves to the next step").def.randomizable = false;
        auto& dp = t.f ("dips", "DIPS", 0.f, (float) GonDip::All, 0.f, "", 0.f, "dips", "the dip switches on top of the pedal");
        dp.def.integer = true; dp.def.randomizable = false;
        t.f ("ramp", "RAMP", 0.2f, 20.f, 3.f, "s", 2.f, "ramp", "with ramping on, the MIX knob sets how long one ramp takes");
        t.f ("speed", "SPEED", 0.05f, 15.f, 1.f, "Hz", 1.f, "speed", "modulation mode: how fast the pitch moves");
        t.f ("depth", "DEPTH", 0.f, 1.f, 0.3f, "%", 0.f, "depth", "modulation mode: how far the pitch moves (and how much the randomness wanders)");
        t.c ("wave", "WAVE", { "triangle, steady", "triangle, twitchy", "triangle, abrupt", "sine, steady", "sine, twitchy", "sine, abrupt",
                               "square, steady", "square, twitchy", "square, abrupt" }, 3, "wave",
             "modulation mode: the shape (right toggle) and what happens to the second half of every cycle (middle toggle)");
        addGearTrims (t);
        all[FXGon] = t.v;
    }
    {
        TB t; t.prefix = "kor_";
        t.f ("time", "TIME", 0.f, 1.f, 0.3f, "%", 0.f, "time",
             "where the grains come from: how far back into the recording. in delay mode: the delay time");
        t.f ("size", "SIZE", 0.f, 1.f, 0.55f, "%", 0.f, "size",
             "how long each grain is (in the first third of its travel they play backwards). all the way clockwise: delay mode, no grains, a delay line whose taps SHAPE and DENSITY set");
        t.f ("shape", "SHAPE", 0.f, 1.f, 0.45f, "%", 0.f, "shape", "the grains' envelope: from a click through a smooth bell to a slow swell");
        t.f ("pitch", "PITCH", 0.f, 1.f, 0.5f, "", 0.f, "pitch", "the grains' pitch: it settles on unison, a semitone, minor and major thirds, a fifth, an octave and two");
        t.f ("density", "DENSITY", 0.f, 1.f, 0.7f, "%", 0.f, "density",
             "how often grains are born: left of noon regularly, right of noon at random, faster towards the ends, none at noon. with SEED IN and the latch on: left divides the clock, right drops pulses at random");
        const char* rnd = "randomness, grain by grain (left of noon and right of noon are two different kinds)";
        t.f ("timeRnd", "TIME RANDOM", 0.f, 1.f, 0.5f, "", 0.f, "timeRnd", juce::String ("TIME: ") + rnd);
        t.f ("sizeRnd", "SIZE RANDOM", 0.f, 1.f, 0.5f, "", 0.f, "sizeRnd", juce::String ("SIZE: ") + rnd);
        t.f ("shapeRnd", "SHAPE RANDOM", 0.f, 1.f, 0.5f, "", 0.f, "shapeRnd", juce::String ("SHAPE: ") + rnd);
        t.f ("pitchRnd", "PITCH RANDOM", 0.f, 1.f, 0.5f, "", 0.f, "pitchRnd", juce::String ("PITCH: ") + rnd);
        t.f ("feedback", "FEEDBACK", 0.f, 1.f, 0.f, "%", 0.f, "feedback", "what comes out goes back into the recording");
        t.f ("drywet", "DRY/WET", 0.f, 1.f, 0.5f, "%", 0.f, "drywet", "the balance of what goes in and the grains");
        t.f ("reverb", "REVERB", 0.f, 1.f, 0.25f, "%", 0.f, "reverb", "the reverb at the end: more and longer");
        t.b ("freeze", "FREEZE", false, "freeze", "stop recording: the grains keep playing what is in the buffer");
        t.b ("seed", "SEED", false, "seed", "a grain now (held: grains for as long as you hold it, at the DENSITY rate)").def.randomizable = false;
        t.b ("latch", "LATCH", true, "latch", "SEED latched: grains are born on their own, at the DENSITY rate (with SEED IN: on its clock)");
        auto& si = t.c ("seedIn", "SEED IN", { "off", "notes", "1/4", "1/8", "1/16", "1/8 T", "1/16 T" }, 0, "seedIn",
                        "what plays the SEED input: your notes (a grain at every note, grains while you hold it), or the song's tempo");
        si.def.randomizable = false;
        auto& q = t.c ("quality", "QUALITY", { "dirty tape", "clean tape", "32 kHz 12-bit", "48 kHz 16-bit",
                                               "dirty tape, mono", "clean tape, mono", "32 kHz 12-bit, mono", "48 kHz 16-bit, mono" }, 3, "quality",
                       "how it records: from 48 kHz 16-bit down to 24 kHz 8-bit tape with wow and flutter. mono: twice the recording time");
        q.def.randomizable = false;
        t.f ("gain", "IN GAIN", 0.f, 1.f, 0.f, "", 0.f, "gain",
             "all the way down: automatic, it finds the right level by itself. turned up: a fixed gain, which pushes the tape qualities into saturation").def.randomizable = false;
        addGearTrims (t);
        all[FXKorale] = t.v;
    }
    {
        TB t; t.prefix = "ring_";
        t.c ("track", "carrier", { "free", "note" }, 1, "track",
             "note: the carrier follows the note you play (per-note effects: each note its own, with its bends), times the ratio. free: the frequency knob");
        t.f ("freq", "frequency", 0.5f, 5000.f, 440.f, "Hz", 200.f, "freq",
             "the carrier when it runs free: below about 20 Hz a tremolo, chopped or slow; above, bells, tuned intervals and robots");
        t.f ("ratio", "ratio", 0.25f, 8.f, 2.f, "x", 1.5f, "ratio",
             "the carrier against the note. with snap on, simple ratios keep everything in tune (2x adds an octave's worth of harmonics, 1.5x a fifth's)");
        t.b ("snap", "snap", true, "snap", "snaps the ratio to the ones that stay musical: 1/4 1/3 1/2 2/3 3/4 1 4/3 3/2 2 5/2 3 4 5 6 7 8");
        t.f ("fine", "fine", -50.f, 50.f, 0.f, "ct", 0.f, "fine", "detunes the carrier a little: slow beating and movement instead of a frozen tone");
        t.f ("shape", "shape", 0.f, 1.f, 0.f, "%", 0.f, "shape", "the carrier from a pure sine (cleanest) towards a square (buzzier, more sidebands, like a diode ring driven hard)");
        t.f ("soar", "soar", 0.f, 1.f, 0.25f, "%", 0.f, "soar",
             "after Airwindows RingModulator: a geometric-mean multiplier instead of a plain one. quiet parts come up, the clang softens and thickens");
        t.f ("bleed", "bleed", 0.f, 1.f, 0.15f, "%", 0.f, "bleed",
             "after the Maestro's diode ring: some of the input and the carrier leak through, and the diodes round the carrier off. follows your playing");
        t.f ("lpf", "low-pass", 200.f, 20000.f, 8000.f, "Hz", 2000.f, "lpf",
             "after Randy's Revenge: a low-pass on the modulated sound only, to tame the high sidebands. the dry sound stays as it is");
        t.f ("mix", "mix", 0.f, 1.f, 0.6f, "%", 0.f, "mix", "dry to modulated");
        t.f ("spread", "spread", 0.f, 1.f, 0.3f, "%", 0.f, "spread", "the right carrier a little ahead and a hair apart: width that moves");
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level after the ring modulator").def.randomizable = false;
        addEffectTrims (t);                              // 2.13
        all[FXRing] = t.v;
    }
    {
        TB t; t.prefix = "wym_";
        // the buttons: bit 0 = 1 ... bit 3 = 4 (0: OFF). The names list what is down
        juce::StringArray b;
        for (int m = 0; m < 16; ++m)
        {
            juce::StringArray on;
            for (int k = 0; k < 4; ++k) if ((m >> k) & 1) on.add (juce::String (k + 1));
            b.add (m == 0 ? juce::String ("OFF") : on.joinIntoString ("+"));
        }
        t.c ("buttons", "DIMENSION MODE", b, 2, "buttons",
             "which buttons are down: 1 the subtlest, 4 the strongest; 2 and 3 about as strong, 2 slower and deeper, 3 faster. shift-click a second button to hold two down at once, as on the unit");
        t.b ("bypass", "BYPASS", false, "bypass", "the unit's own bypass button: straight through");
        t.c ("inmode", "INPUT MODE", { "STEREO", "MONO" }, 0, "inmode",
             "rear panel: STEREO keeps left and right apart, MONO feeds the left input to both sides (a mono source made wide)").def.randomizable = false;
        addGearTrims (t);
        all[FXWymiar] = t.v;
    }
    {
        TB t; t.prefix = "amb_";
        t.c ("engine", "tank", { "Lines", "Galactic", "Cosmos", "Verbity" }, 0, "engine",
             "LINES: a dozen lines each with its own diffusion, slowly drifting: lush and huge. GALACTIC: three crossed matrices, dark and vast. "
             "COSMOS: a 50-line hall, dense and even. VERBITY (after Airwindows Verbity2): five 5x5 matrices in a row, soft and smooth, its feedback self-limiting");
        t.f ("mix", "mix", 0.f, 1.f, 0.3f, "%", 0.f, "mix", "dry / reverb balance");
        t.f ("predelay", "pre-delay", 0.f, 500.f, 10.f, "ms", 50.f, "predelay", "gap before the reverb starts");
        t.f ("size", "size", 0.f, 1.f, 0.45f, "%", 0.f, "size", "size of the space: the length of the lines").def.pops = true;
        t.f ("decay", "decay", 0.3f, 60.f, 6.f, "s", 6.f, "decay", "how long the tail lasts");
        t.f ("damp", "damping", 0.f, 1.f, 0.35f, "%", 0.f, "damp", "how much sooner the highs die than the rest");
        t.f ("bass", "bass decay", 0.5f, 2.f, 1.f, "x", 1.f, "bass", "lows decay shorter (<1) or longer (>1)");
        t.f ("diffusion", "diffusion", 0.f, 1.f, 0.75f, "%", 0.f, "diffusion", "smearing: low = a cloud of separate echoes, high = smooth from the start");
        t.f ("early", "early", 0.f, 1.f, 0.3f, "%", 0.f, "early", "the first reflections, before the tail (LINES, COSMOS, VERBITY)");
        t.f ("moddepth", "mod", 0.f, 1.f, 0.35f, "%", 0.f, "moddepth", "how far the lines drift: chorusing inside the tail");
        t.f ("modrate", "mod rate", 0.02f, 3.f, 0.15f, "Hz", 0.3f, "modrate", "how fast they drift");
        t.f ("bloom", "bloom", 0.f, 1.f, 0.f, "%", 0.f, "bloom", "holds the tail back while you play, so it doesn't wash over the notes; when you stop it rings out in full");
        t.f ("lowcut", "low cut", 20.f, 1000.f, 80.f, "Hz", 150.f, "lowcut", "removes lows from what goes in");
        t.f ("highcut", "high cut", 1000.f, 20000.f, 11000.f, "Hz", 6000.f, "highcut", "removes highs from what goes in");
        t.f ("width", "width", 0.f, 1.f, 1.f, "%", 0.f, "width", "stereo width of the tail");
        t.c ("variation", "variation", { "1", "2", "3", "4", "5", "6", "7", "8" }, 0, "variation", "another set of delay lengths: the same space, another room in it (LINES)");
        t.b ("freeze", "freeze", false, "freeze", "holds the tail forever");
        t.f ("duck", "ducking", 0.f, 1.f, 0.f, "%", 0.f, "duck", "the tail gets quieter while you play");
        t.v[AmbP::Early].showIf = AmbP::Engine; t.v[AmbP::Early].showMask = 1u | 4u | 8u;           // not GALACTIC
        t.v[AmbP::Variation].showIf = AmbP::Engine; t.v[AmbP::Variation].showMask = 1u | 2u;        // LINES, GALACTIC
        addEffectTrims (t);                              // 2.13
        all[FXAmbient] = t.v;
    }
    {
        TB t; t.prefix = "lof_";
        t.f ("rate", "rate", 500.f, 48000.f, 16000.f, "Hz", 8000.f, "rate", "the sampler's rate: below about 20 kHz the highs fold back down (aliasing)");
        t.f ("bits", "bits", 2.f, 16.f, 12.f, "bit", 8.f, "bits", "the converter's resolution (in between too): 12 is the classic drum sampler, 8 the early ones, below that it falls apart");
        t.f ("ulaw", "ulaw", 0.f, 1.f, 0.f, "%", 0.f, "ulaw", "after Pockey2: the bits spent where the sound is quiet (uLaw), so the noise follows the sound and the grit is in the loud parts");
        t.f ("square", "square", 0.f, 1.f, 0.75f, "%", 0.f, "square", "after DeRez5: the points joined by lines (left) or held as steps (right): steps are buzzier");
        t.f ("round", "round", 0.f, 1.f, 0.2f, "%", 0.f, "round", "after DeRez5's Bright and DeBez: the corners rounded off with Bezier curves, darker and softer");
        t.f ("glitter", "glitter", 0.f, 1.f, 0.2f, "%", 0.f, "glitter", "after BitGlitter: an old converter's unevenness: uneven steps, a wobbling clock");
        t.f ("gate", "gate / roar", -1.f, 1.f, 0.f, "bipolar%", 0.f, "gate", "after DeBez / HipCrush: left, quiet parts gate out; right, the noise floor comes up and roars");
        t.f ("filter", "filter", 0.f, 1.f, 0.3f, "%", 0.f, "filter", "the converters' filters: 0 none (all the aliasing), 1 a steep low pass at half the rate");
        t.f ("drive", "drive", 0.f, 24.f, 0.f, "dB", 0.f, "drive", "how hard the converter is hit: past full scale it clips");
        t.f ("mix", "mix", 0.f, 1.f, 1.f, "%", 0.f, "mix", "dry / crushed");
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level out").def.randomizable = false;
        addEffectTrims (t);                              // 2.13
        all[FXLoFi] = t.v;
    }
    {
        TB t; t.prefix = "gls_";
        t.f ("note", "note", -24.f, 24.f, 12.f, "st", 0.f, "note", "the shift in semitones").def.integer = true;
        t.f ("fine", "fine", -100.f, 100.f, 0.f, "ct", 0.f, "fine", "fine tune in cents");
        t.f ("tight", "tighten", 0.f, 1.f, 0.5f, "%", 0.f, "tight", "how short the splicing buffer is: high tracks tightly and then breaks into a nasty bitscrunch; low smooths into legato and then loses track and chops the sound up like a delay");
        t.f ("fb", "feedback", 0.f, 1.f, 0.f, "%", 0.f, "fb", "the shifted sound fed back in: stacked shifts, layers of pitch delay");
        t.f ("mix", "mix", 0.f, 1.f, 0.5f, "%", 0.f, "mix", "dry / shifted");
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level out").def.randomizable = false;
        addEffectTrims (t);                              // 2.13
        all[FXGlitch] = t.v;
    }
    {
        TB t; t.prefix = "dst_";
        t.f ("distance", "distance", 0.f, 10.f, 3.f, "mi", 2.f, "distance", "how much air between you and the sound: darker, softer and further away");
        t.f ("top", "top dB", 70.f, 140.f, 105.f, "dB", 0.f, "top", "how loud the sound is out there: louder makes the air distort more (the nonlinearity of a long way)");
        t.f ("mix", "mix", 0.f, 1.f, 1.f, "%", 0.f, "mix", "dry / distant");
        t.f ("out", "output", -24.f, 24.f, 0.f, "dB", 0.f, "out", "level out").def.randomizable = false;
        addEffectTrims (t);                              // 2.13
        all[FXDistance] = t.v;
    }
    {
        TB t; t.prefix = "rain_";
        t.c ("weather", "weather", { "rain", "hail", "mist" }, 0, "weather",
             "rain: drops of every size; hail: short, hard and bright; mist: many soft, long, quiet drops that blur together");
        t.f ("intensity", "intensity", 0.f, 1.f, 0.55f, "%", 0.f, "intensity", "how much it rains (the mod wheel adds to it)");
        t.b ("follow", "follow", true, "follow", "follow: play harder and it rains harder");
        t.f ("size", "size", 0.f, 1.f, 0.5f, "%", 0.f, "size", "bigger drops are longer, louder and darker");
        t.f ("variation", "variation", 0.f, 1.f, 0.32f, "%", 0.f, "variation", "how different each drop is: length, level, tone, pan and timing");
        t.f ("mix", "mix", 0.f, 1.f, 0.5f, "%", 0.f, "mix",
             "up to the middle your playing stays full and the rain comes up under it; past the middle your playing fades out");
        t.f ("length", "length", 0.02f, 2.f, 0.1f, "s", 0.15f, "length", "how long each drop lasts");
        t.f ("gutter", "gutter", 0.f, 15.f, 4.5f, "s", 3.f, "gutter", "after you let go, drops keep dripping for this long");
        juce::StringArray octs;
        for (int i = 0; i < kRainOctChoices; ++i)
        {
            juce::StringArray on;
            static const char* nm[] = { "-2", "-1", "note", "+1", "+2" };
            for (int b = 0; b < 5; ++b) if ((rainOctMask (i) >> b) & 1) on.add (nm[b]);
            octs.add (on.joinIntoString (" "));
        }
        t.c ("octs", "octaves", octs, 16, "octaves",
             "octaves: which octaves the drops fall on: two down, one down, the note itself, one up, two up (any of them)");
        t.c ("grid", "grid", { "off", "1/4", "1/8", "1/8T", "1/16", "1/32" }, 0, "grid", "drops land on the song's tempo grid");
        t.c ("same", "same rain", { "off", "1 bar", "2 bars", "4 bars" }, 0, "same",
             "while the song plays, every bar (or 2, or 4) rains exactly the same way");
        t.b ("hold", "hold", false, "hold", "the notes keep raining after you let go, until you play new ones");
        all[FXRain] = t.v;
    }
    {
        // (the order is SalaP's, in engine/Sala.h)
        TB t; t.prefix = "sala_";
        t.f ("mix", "room", 0.f, 1.f, 0.35f, "%", 0.f, "room", "how loud the room is (the near nodes stay as they are)");
        t.f ("size", "size", 0.f, 1.f, 0.55f, "%", 0.f, "size", "how big the room is");
        t.f ("decay", "decay", 0.3f, 15.f, 2.6f, "s", 3.f, "decay", "how long the room rings");
        t.f ("damp", "damping", 0.f, 1.f, 0.4f, "%", 0.f, "damp", "how much sooner the highs die away in the room");
        t.f ("depth", "depth", 0.f, 1.f, 0.6f, "%", 0.f, "depth",
             "how deep the room is: nodes far from the Observer move to the back (quieter direct, later, more of the room). 0: the swarm stays at the front");
        t.f ("air", "air", 0.f, 1.f, 0.5f, "%", 0.f, "air", "how much darker the far nodes are (the air between)");
        t.f ("bloom", "bloom", 0.f, 1.f, 0.5f, "%", 0.f, "bloom",
             "bloom: held notes open into the room the longer you hold them; quick notes stay clear. 0: everything reaches the room alike");
        t.f ("bloomtime", "bloom time", 0.2f, 10.f, 2.f, "s", 2.f, "bloom time", "how long a held note takes to open fully into the room");
        t.f ("early", "early", 0.f, 1.f, 0.4f, "%", 0.f, "early", "the room's first reflections: how close its walls sound");
        t.f ("width", "width", 0.f, 1.f, 1.f, "%", 0.f, "width", "how wide the room is");
        t.f ("out", "output", -24.f, 12.f, 0.f, "dB", 0.f, "out", "level out").def.randomizable = false;
        all[FXSala] = t.v;
    }
    for (int ty = 1; ty < NumFXTypes; ++ty) jassert ((int) all[(size_t) ty].size() <= kFXSlotParams);
    return all;
}
} // namespace

const juce::StringArray& fxTypeNames()
{
    static juce::StringArray n { "Empty", "Drive", "Chorus", "Phaser", "EQ", "Compressor", "Delay", "Reverb", "Spring", "Tape",
                                 "BAGNO",                                                         // 2.1 - 2.4: SWAMP
                                 u8 ("PRZYJ\xc4\x84\xc5\x81" "EM, ODBI\xc3\x93R"),           // 2.2 - 2.4: FUCK THAT, OVER
                                 "Stereo Tool", "IR Loader",
                                 "JURAND KOSMOS ECHO",
                                 u8 ("GO\xc5\x83 ROZKOSZ RZYMSKICH \xc5\x81" "A\xc5\xb9NI"),
                                 "KORALE",
                                 "Ring Modulator", "JURAND WYMIAR D", "Ambient Reverb", "Lo-Fi",
                                 "Glitch Shifter", "Distance", "Rain", "Sala" };
    jassert (n.size() == NumFXTypes);
    return n;
}

int fxTypeFromName (const juce::String& name)
{
    const int t = fxTypeNames().indexOf (name);
    if (t >= 0) return t;
    if (name == "SWAMP") return FXSwamp;
    if (name == "FUCK THAT, OVER") return FXOver;
    return -1;
}

juce::String fxShortName (int type)
{
    switch (type)
    {
        case FXComp:   return "comp";
        case FXOver:   return u8 ("PRZYJ\xc4\x84\xc5\x81" "EM");
        case FXJurand: return "JURAND";
        case FXGon:    return u8 ("GO\xc5\x83");
        case FXRing:   return "ring mod";
        case FXWymiar: return "WYMIAR D";
        case FXAmbient: return "ambient";
        case FXLoFi: return "lo-fi";
        case FXGlitch: return "glitch";
        default:       return fxDisplayName (type);
    }
}

int rainOctMask (int index) noexcept
{
    static const auto table = [] {
        std::array<int, kRainOctChoices> t {};
        t[0] = 0b00100; t[16] = 0b01110; t[32] = 0b11111;
        int m = 1;
        for (int i = 0; i < kRainOctChoices; ++i)
        {
            if (i == 0 || i == 16 || i == 32) continue;
            while (m == 0b00100 || m == 0b01110 || m == 0b11111) ++m;
            t[(size_t) i] = m <= 31 ? m : 0b00100;
            ++m;
        }
        return t;
    }();
    return table[(size_t) juce::jlimit (0, kRainOctChoices - 1, index)];
}
int rainOctIndex (int mask) noexcept
{
    for (int i = 0; i < kRainOctChoices; ++i) if (rainOctMask (i) == mask) return i;
    return 0;
}

juce::String fxDisplayName (int type)
{
    const auto& n = fxTypeNames()[juce::jlimit (0, NumFXTypes - 1, type)];
    if (type == FXIR) return "IR loader";
    return fxTypeCategory (type) == FXCatGear ? n : n.toLowerCase();
}

int fxTypeCategory (int type)
{
    switch (type)
    {
        case FXSwamp: case FXOver: case FXJurand: case FXGon: case FXKorale: case FXWymiar: return FXCatGear;
        default: return FXCatClassic;
    }
}

const juce::StringArray& fxCategoryNames()
{
    static juce::StringArray n { "classic", "real(ish) gear" };
    return n;
}

juce::String fxGearOrigin (int type)
{
    switch (type)
    {
        case FXSwamp: return "after the Fairfield Circuitry Shallow Water";
        case FXOver:  return "after the Fairfield Circuitry Roger That";
        case FXJurand: return "after the Roland RE-201 Space Echo and RE-301 Chorus Echo";
        case FXGon:   return "after the Chase Bliss Thermae";
        case FXKorale: return "a port of Emilie Gillet's open-source texture synthesizer";
        case FXWymiar: return "after the Roland SDD-320 Dimension D";
        default: return {};
    }
}

const std::vector<FXParamDef>& fxTypeParams (int type)
{
    static const auto all = buildAll();
    return all[(size_t) juce::jlimit (0, NumFXTypes - 1, type)];
}

int gearTrimIndex (int type)
{
    static const std::array<int, NumFXTypes> idx = [] {
        std::array<int, NumFXTypes> a {};
        for (int t = 0; t < NumFXTypes; ++t)
        {
            a[(size_t) t] = -1;
            const auto& d = fxTypeParams (t);
            for (int k = 0; k < (int) d.size(); ++k) if (d[(size_t) k].def.id == "trimIn") { a[(size_t) t] = k; break; }
        }
        return a;
    }();
    return type >= 0 && type < NumFXTypes ? idx[(size_t) type] : -1;
}

juce::String fxTypeHelp (int type)
{
    static const char* h[] = { "an empty slot",
        "saturation, wavefolding and crushing, and four characters after Airwindows", "chorus, ensemble, flanger, vibrato and take care (after Airwindows)", "classic sweeping phaser",
        "3-band EQ with low and high cut", "compressor with a gain reduction display (or butter, after Airwindows)", "tempo-synced delay with tape and diffuse modes",
        "smooth algorithmic reverb, from rooms to endless clouds and shimmer", "spring reverb tank", "two tape machines (hysteresis, or after Airwindows ToTape9): saturation, wow, flutter, hiss",
        "k-field modulator: a bucket brigade delay pushed around at random, into a low pass gate that follows your playing",
        "fm demodulator: your signal sent out on a radio carrier and caught again by a receiver you can mistune",
        "width, bass mono, balance, haas, polarity, a goniometer, and an aural exciter and big bottom",
        "convolution with real spaces (caves, tunnels, a pool) or your own IRs, with tone shaping",
        "tape echo: a loop of tape past three playback heads, a motor you can speed up and slow down, and three springs",
        "analog timeshifter: bucket brigade chips whose clock is sequenced in musical intervals, so the echoes change pitch",
        "granular texture synthesizer: grains of what you play, frozen, smeared, pitched, played backwards, or a delay",
        "ring modulator that can stay musical: a carrier tuned to your notes, soft or diode-ring multiplying, a low-pass on the wet",
        "dimension: two bucket brigade lines swept against each other and crossed over, for width and air without a chorus wobble",
        "big lush reverb: four tanks (after CloudSeedCore, Airwindows Galactic, kCosmos and Verbity2), drifting lines, a tail that can bloom",
        "retro sampler converters: rate and bit crush with uLaw, held or joined points, rounded corners, glitter (after Airwindows)",
        "a raw, gnarly pitch shifter that splices at zero crossings instead of fading: tight and robotic, or loose and chopping (after Airwindows GlitchShifter)",
        "far away: the highs and the edges taken off by miles of air, which distorts a little on the way (after Airwindows Distance3)",
        "drops of each note you play fall again on the notes you hold. it always sits first in its chain and takes its drops straight from the voices",
        "the room the swarm flies through: nodes near the Observer close and dry, far ones darker, later and deeper in the room; held notes bloom into it. in the main chain it hears every node's distance" };
    static_assert (sizeof (h) / sizeof (h[0]) == NumFXTypes, "one help line per effect type");
    return h[juce::jlimit (0, NumFXTypes - 1, type)];
}

juce::String fxLegacyPrefix (int type)
{
    static const char* p[] = { "", "drv_", "cho_", "pha_", "eq_", "cmp_", "dly_", "rvb_", "spr_", "tap_", "swamp_", "ovr_", "str_", "ir_", "jur_", "gon_", "kor_", "ring_", "wym_", "amb_", "lof_", "gls_", "dst_", "rain_", "sala_" };
    static_assert (sizeof (p) / sizeof (p[0]) == NumFXTypes, "one prefix per effect type");
    return p[juce::jlimit (0, NumFXTypes - 1, type)];
}

bool isLegacyEffectId (const juce::String& id)
{
    for (int t = 1; t < NumFXTypes; ++t) if (isLegacyFXType (t) && id.startsWith (fxLegacyPrefix (t))) return true;
    return false;
}
} // namespace chimera
