#pragma once
#include "FxShim.h"

namespace chimera
{
// Effect types for the modular slots and their own (local) parameter lists. A slot holds a type
// and kFXSlotParams generic normalised parameters whose meaning depends on the type.
// Types up to FXTape are Chimera's own ("classic"); the ones after are "real(ish) gear": effects modelled on
// existing hardware. New types are only ever appended, so saved chains keep their meaning.
enum FXType { FXEmpty = 0, FXDrive, FXChorus, FXPhaser, FXEq, FXComp, FXDelay, FXReverb, FXSpring, FXTape,
              FXSwamp, FXOver,
              FXStereo, FXIR,                 // 2.4, classic
              FXJurand, FXGon,                // 2.5, real(ish) gear
              FXKorale,                       // 2.6, real(ish) gear
              FXRing,                         // 2.10, classic
              FXWymiar,                       // 2.10, real(ish) gear
              FXAmbient,                      // 2.10, classic
              FXLoFi,                         // 2.11, classic
              FXGlitch, FXDistance,           // 2.12, classic (after Airwindows GlitchShifter and Distance3)
              FXRain,                         // majonez: drops of your notes (after deszcz)
              FXSala,                         // majonez: the room the swarm flies through
              NumFXTypes };
enum FXCategory { FXCatClassic = 0, FXCatGear, NumFXCategories };

// drive: 2.12 adds four Airwindows characters (Pafnuty2, Fracture2, Huge, Creature) and their own controls
namespace DrvP { enum : int { Type, Amt, Tone, Mix, Out, Crush,
                              H2, H3, H4, H5, H6, H7, H8, H9, H10,         // 2.12 PAFNUTY: the harmonics 2 - 10
                              Folds, Thresh,                               // 2.12 FRACTURE
                              Nasty,                                       // 2.12 HUGE
                              Depth,                                       // 2.12 CREATURE
                              Count }; }
namespace DrvType { enum : int { Soft, Tube, Hard, Fold, Crush, Pafnuty, Fracture, Huge, Creature, Count }; }
// chorus: 2.12 adds TAKE CARE (after Airwindows TakeCare): its randomness, buffer and derez
namespace ChoP { enum : int { Mode, Rate, Depth, Delay, Fb, Mix, Width, Rando, Buffer, Derez, Count }; }
namespace PhaP { enum : int { Stages, Rate, Depth, Center, Fb, Mix, Stereo, Count }; }
namespace EqP  { enum : int { LowCut, LowFreq, LowGain, MidFreq, MidGain, MidQ, HighFreq, HighGain, HighCut, Count }; }
// compressor: 2.12 adds BUTTER (after Airwindows ButterComp2) and its one knob
namespace CmpP { enum : int { Thresh, Ratio, Attack, Release, Knee, Makeup, Mix, Character, Butter, Count }; }
namespace DlyP { enum : int { Mode, Sync, TimeL, TimeR, DivL, DivR, Fb, Mix, LowCut, HighCut, ModDepth, ModRate, Sat, Diffuse, Width, Duck, Freeze, Count }; }
namespace RvbP { enum : int { Mode, Mix, Predelay, Size, Decay, Damp, Bass, Diffusion, ModDepth, ModRate, Shimmer, ShimPitch, LowCut, HighCut, Width, Duck, Freeze, Early, Count }; }
namespace SprP { enum : int { Mix, Decay, Tension, Length, Count_, Tone, Drip, Drive, Width, Count }; }
// tape: 2.12 adds a second machine, after Airwindows ToTape9, and its own controls
namespace TapP { enum : int { Drive, Sat, Bias, Speed, Wow, Flutter, Hiss, Age, Tone, Bump, Mix, Out, Model, Shape, FlutSpd, HeadFrq, Count }; }
// BAGNO (2.1-2.4: SWAMP), after the Fairfield Circuitry Shallow Water: the six panel knobs, then the controls inside the box
namespace SwmP { enum : int { Rate, Damp, Depth, Lpg, Mix, Volume, Boost, Pad, LpgAdjust, Count }; }
// PRZYJĄŁEM, ODBIÓR (2.2-2.4: FUCK THAT, OVER), after the Fairfield Circuitry Roger That: the five knobs, the R and
// F toggles, then NOISE (2.5): how much of the radio's own hiss and squeal gets through
namespace OvrP { enum : int { Tune, Shift, Drive, Wet, Dry, Range, Filter, Noise, Count }; }
// JURAND KOSMOS ECHO, after the Roland RE-201 Space Echo: the front panel (instrument volume, mode selector, bass,
// treble, reverb volume, repeat rate, intensity, echo volume), the jacks and switches (input jack, output level,
// echo cancel footswitch), the trimmers inside (recording current VR11, bias VR21, intensity adj VR12), the tape,
// and tempo sync (not on the machine)
namespace JurP { enum : int { InVol, Mode, Bass, Treble, RevVol, Rate, Intensity, EchoVol, Input, Output, Cancel,
                              RecLevel, Bias, IntAdj, Tape, Sync, Div,
                              TrimIn, TrimOut, TrimLink,                       // 2.9
                              Model, Mode301, EchoOn, Sos, ChorusOn, ChorusInt, // 2.10: the RE-301 Chorus Echo
                              RunOn,                                             // 2.13
                              Count }; }
// GOŃ ROZKOSZ RZYMSKICH ŁAŹNI, after the Chase Bliss Thermae: six knobs, three note toggles, the tap tempo (or host
// sync), the footswitch functions (hold, step), the 16 dip switches (+ slowdown) as one bit mask, then the second
// meaning of the knobs: RAMP (MIX), SPEED / DEPTH (INT 1 / INT 2) and the modulation wave (the toggles)
namespace GonP { enum : int { Mix, Lpf, Regen, Glide, Int1, Int2, Tog1, Tog2, Tog3, Time, Sync, Hold, Step, Dips,
                              Ramp, ModSpeed, ModDepth, ModWave, Count }; }
// KORALE, a port of Emilie Gillet's open-source texture synthesizer: the four big knobs, DENSITY, their four
// attenurandomizers, the three small knobs, the buttons (FREEZE, SEED and its latch), what drives SEED (notes, the
// song's tempo), QUALITY (the four recording qualities, x2 for mono) and the input gain (0 = automatic)
namespace KorP { enum : int { Time, Size, Shape, Pitch, Density, TimeRnd, SizeRnd, ShapeRnd, PitchRnd, Feedback, DryWet, Reverb,
                              Freeze, Seed, Latch, SeedIn, Quality, Gain, Count }; }
// the dip switches: left bank (what ramping moves, bounce, trails, momentary bypass), right bank (each ramped
// knob rises or falls, sweep top/bottom, step mode, modulation mode), and slowdown (both footswitches held)
namespace GonDip { enum : uint32_t { Lpf = 1u << 0, Regen = 1u << 1, Glide = 1u << 2, Int1 = 1u << 3, Int2 = 1u << 4,
                                     Bounce = 1u << 5, Trails = 1u << 6, MoToByp = 1u << 7,
                                     RiseLpf = 1u << 8, RiseRegen = 1u << 9, RiseGlide = 1u << 10, RiseInt1 = 1u << 11, RiseInt2 = 1u << 12,
                                     SweepTop = 1u << 13, Step = 1u << 14, Modulation = 1u << 15, Slowdown = 1u << 16,
                                     RampTargets = Lpf | Regen | Glide | Int1 | Int2, All = (1u << 17) - 1u }; }

// ring modulator (classic, 2.10): the carrier follows the note (x a ratio) or runs free, sine to square, the
// Airwindows "soar" (a geometric-mean multiplier: softer, denser), the Maestro's diode-ring bleed, Randy's Revenge's
// low-pass on the wet only
namespace RingP { enum : int { Track, Freq, Ratio, Snap, Fine, Shape, Soar, Bleed, Lpf, Mix, Spread, Out, Count }; }
// JURAND WYMIAR D (2.10), after the Roland SDD-320 Dimension D: the DIMENSION MODE buttons (which are down: 0 = OFF,
// bit per button 1 - 4; two at once as on the unit), BYPASS, the rear INPUT MODE switch, then the trims
namespace WymP { enum : int { Buttons, Bypass, InputMode, TrimIn, TrimOut, TrimLink, Count }; }
// ambient reverb (classic, 2.10): three tanks to choose from (LINES after Ghost Note Audio's open-source CloudSeedCore,
// GALACTIC and COSMOS after Airwindows Galactic and kCosmos), sharing one set of knobs; BLOOM holds the tail back while
// you play and lets it ring out when you stop (kCosmos's self-limiting regeneration), VARIATION picks another set of delay lengths
namespace AmbP { enum : int { Engine, Mix, Predelay, Size, Decay, Damp, Bass, Diffusion, Early, ModDepth, ModRate, Bloom,
                              LowCut, HighCut, Width, Variation, Freeze, Duck, Count }; }
// lo-fi (classic, 2.11): a retro sampler's converters, after Airwindows DeRez5 / DeBez / BitGlitter / Pockey2: the rate
// (points joined or held), the bits (with uLaw), rounded corners, the converters' own unevenness, a gate / roar offset,
// the filters around the converters
namespace LofP { enum : int { Rate, Bits, Ulaw, Square, Round, Glitter, Gate, Filter, Drive, Mix, Out, Count }; }
// stereo tool (classic)
namespace StrP { enum : int { Width, MonoBelow, Balance, Haas, InvL, InvR, Swap, Mono, Listen, Out,
                              ExTune, ExHarm, ExMix, BbTune, BbDrive, BbMix, Count }; }   // 2.9: exciter, big bottom
// IR loader (classic): the IR (by id), then the shaping of the IR, then the wet path
namespace IrP { enum : int { Ir, Mix, Predelay, Start, Length, Size, Reverse, LowCut, HighCut, Bass, Treble, Width, Level,
                             Fade,                                         // 2.12: how the shortened IR ends
                             Count }; }
// rain (majonez, after deszcz): drops cut from the notes you play fall again on the notes you hold
namespace RainP { enum : int { Weather, Intensity, Follow, Size, Variation, Mix, Length, Gutter, Octaves, Grid, Same, Hold, Count }; }
// rain's octaves: which of -2, -1, the note, +1, +2 the drops fall on (bits 0..4). The choice keeps the old ones in
// their place (none: 0, +-1: 16, +-2: 32 of 33), so a sound or preset from before falls the same
int rainOctMask (int index) noexcept;
int rainOctIndex (int mask) noexcept;
constexpr int kRainOctChoices = 33;
// glitch shifter (classic, 2.12), after Airwindows GlitchShifter: a pitch shifter that splices at zero crossings, no fades
namespace GlsP { enum : int { Note, Fine, Tight, Fb, Mix, Out, Count }; }
// distance (classic, 2.12), after Airwindows Distance3: air between you and the sound, three stages of it
namespace DstP { enum : int { Distance, Top, Mix, Out, Count }; }

struct FXParamDef
{
    ParamDef def;                    // id = short local id, name = display name
    juce::String legacyId;           // the 1.x global parameter id (for migrating old sounds)
    juce::NormalisableRange<float> range;
    juce::String help;               // hover explanation
    // 2.12: shown only while choice parameter showIf is at an index whose bit is in showMask (-1: always)
    int showIf = -1;
    uint32_t showMask = 0xffffffffu;
    float fromNorm (float n) const noexcept
    {
        float v = range.convertFrom0to1 (clamp01 (n));
        if (def.integer || def.type != PType::Float) v = std::round (v);
        return v;
    }
    float toNorm (float v) const noexcept { return range.convertTo0to1 (juce::jlimit (range.start, range.end, v)); }
};

const juce::StringArray& fxTypeNames();                 // "Empty", "Drive", ...
juce::String fxDisplayName (int type);                  // "drive" ... ; gear keeps its own capitals ("BAGNO")
juce::String fxShortName (int type);                    // fits a slot in the chain strip ("comp", "JURAND", "GOŃ")
int fxTypeFromName (const juce::String& name);          // current or former name (2.1-2.4 "SWAMP" ...) -> type, -1 if none
int fxTypeCategory (int type);                          // FXCatClassic or FXCatGear
const juce::StringArray& fxCategoryNames();             // "classic", "real(ish) gear"
juce::String fxGearOrigin (int type);                   // the hardware a gear effect is modelled on ("" for classic)
inline bool isLegacyFXType (int type) noexcept { return type >= FXDrive && type <= FXTape; }   // existed in 1.x
inline bool isSharedOnlyFX (int type) noexcept { return type == FXEq || type == FXComp; }        // never runs per note
const std::vector<FXParamDef>& fxTypeParams (int type);   // local parameters in order
juce::String fxTypeHelp (int type);
// real(ish) gear (2.9): where the trims sit among a type's parameters: IN (OUT and LINK follow). -1: none
int gearTrimIndex (int type);
juce::String fxLegacyPrefix (int type);                 // "drv_", "cho_" ...
bool isLegacyEffectId (const juce::String& id);         // a 1.x effect parameter id

// read access to one slot for the effect's process()
struct FXParams
{
    const ParamView* view = nullptr;
    int base = 0;           // parameter index of the slot's first generic parameter
    int type = FXEmpty;
    bool slotOn = true;     // the slot's switch (effects with trails keep running while it is off)
    inline float get (int k) const noexcept { return fxTypeParams (type)[(size_t) k].fromNorm (view->norm (base + k)); }
    inline int choice (int k) const noexcept { return (int) get (k); }
    inline bool on (int k) const noexcept { return get (k) > 0.5f; }
};
} // namespace chimera
