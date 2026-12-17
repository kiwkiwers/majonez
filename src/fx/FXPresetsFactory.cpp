// majonez: the factory effect presets, from świeżo 2.17 (2.15's table) for the effects majonez has, and rain's own. Values are real values in each parameter's own units (choices by their
// index); "@x" is a knob at x of its travel (0 = fully counter-clockwise, 0.5 = noon), for settings a manual
// gives as clock positions: on a knob that turns from 7 to 5 o'clock, 9:00 = @0.2, 10:00 = @0.3, 11:00 = @0.4,
// 1:00 = @0.6, 2:00 = @0.7, 3:00 = @0.8. Anything a preset leaves out is at the type's default.
//
// Where the numbers come from is in each note. In short: the real gear's presets come from the makers'
// manuals and articles (Roland, Chase Bliss, Fairfield Circuitry, Mutable Instruments' Beads patch ideas);
// the Airwindows ones are the plugins' defaults (as they ship) and the uses Chris Johnson describes in the
// Airwindopedia, translated through our controls; the CloudSeed ones are CloudSeed's own factory programs
// (v1, and CloudSeedCore 2.0's Dark Plate), read through the plugin's scaling into real units and mapped onto
// the Lines tank; the rest are ours.
#include "FXPresets.h"

namespace chimera
{
void buildFactoryFXRows (std::vector<FactoryFXRow>& rows)
{
    // (majonez: only the effects it offers; its delay has no tape mode, so tape echoes are plain stereo ones, with the
    // wear their saturation and wobble give them, and diffuse is the third mode)
    auto add = [&rows] (int type, const char* bank, const char* name, const char* note, juce::String values) {
        if (type == FXReverb || type == FXPhaser || type == FXDistance) return;
        if (type == FXDelay)
        {
            if (values.contains ("mode=2")) values = values.replace ("mode=2", "mode=0");
            else if (values.contains ("mode=3")) values = values.replace ("mode=3", "mode=2");
        }
        rows.push_back ({ type, juce::String::fromUTF8 (bank), juce::String::fromUTF8 (name), juce::String::fromUTF8 (note), values });
    };
    const char* sw = "\xc5\x9bwie\xc5\xbco";             // "świeżo": ours
    const char* aw = "Airwindows: as it ships, and as Chris uses it";

    //------------------------------------------------------------------ drive
    add (FXDrive, sw, "warm glue", "a little tube on everything: barely there until you play harder",
         "type=1 amt=0.18 tone=-0.1 mix=1 out=-1");
    add (FXDrive, sw, "tube push", "a tube stage leaned on: thicker, a bit of bark on the peaks",
         "type=1 amt=0.45 tone=0.05 mix=1 out=-4");
    add (FXDrive, sw, "soft clip", "rounds off the peaks, keeps the tone",
         "type=0 amt=0.3 tone=0 mix=1 out=-2");
    add (FXDrive, sw, "parallel grit", "hard clipping mixed under the clean sound: edge without losing the body",
         "type=2 amt=0.7 tone=0.25 mix=0.35 out=-2");
    add (FXDrive, sw, "wavefold bells", "folds the waveform back on itself: hollow, bell-like overtones",
         "type=3 amt=0.55 tone=-0.2 mix=0.6 out=-5");
    add (FXDrive, sw, "crushed sampler", "saturation into a bit crusher, rounded off",
         "type=4 amt=0.35 crush=0.55 tone=-0.3 mix=1 out=-6");
    add (FXDrive, aw, "Pafnuty2: even warmth", "Pafnuty2 adds exact harmonics (Chebyshev polynomials): here only the 2nd and 4th, the even, octave-ish warmth",
         "type=5 amt=0.5 h2=0.5 h3=0 h4=0.2 h5=0 h6=0 h7=0 h8=0 h9=0 h10=0 mix=1 out=-1");
    add (FXDrive, aw, "Pafnuty2: odd edge", "Pafnuty2 with only odd harmonics (3rd, 5th, 7th): the hollow, reedy edge of a square wave",
         "type=5 amt=0.45 h2=0 h3=0.5 h4=0 h5=0.25 h6=0 h7=0.1 h8=0 h9=0 h10=0 mix=1 out=-2");
    add (FXDrive, aw, "Pafnuty2: octave up", "Pafnuty2's 2nd harmonic alone: a sine in, its octave out. Mixed in under the dry",
         "type=5 amt=0.7 h2=1 h3=0 h4=0 h5=0 h6=0 h7=0 h8=0 h9=0 h10=0 mix=0.5 out=-2");
    add (FXDrive, aw, "Fracture2 as it ships", "Fracture2's defaults: Drive 0.1 (unity gain, says Chris), Fracture 0, Threshold 0.5: a simple soft clip",
         "type=6 amt=0.077 folds=0 thresh=0.5 mix=1 out=0");
    add (FXDrive, aw, "Fracture2 folding", "two folds at half threshold: the fold comes out of the clipping, from the flat top down to the middle",
         "type=6 amt=0.2 folds=2 thresh=0.5 mix=0.7 out=-8");
    add (FXDrive, aw, "Fracture2 full fold", "Threshold 1.0 is a full-amplitude wavefold (Airwindopedia); four folds, half wet",
         "type=6 amt=0.3 folds=4 thresh=1 mix=0.5 out=-6");
    add (FXDrive, aw, "Huge as it ships", "Huge's defaults: Huge 0.2 (roughly unity, where Chris finds it good) and Nasty 0.2",
         "type=7 amt=0.158 nasty=0.2 mix=1 out=0");
    add (FXDrive, aw, "Huge, louder", "the dirty loudenator pushed: more Huge, more Nasty, the output brought back down",
         "type=7 amt=0.4 nasty=0.45 mix=1 out=-4");
    add (FXDrive, aw, "Creature as it ships", "Creature's defaults: Drive 0.26, Depth 0.26, fully wet: the soft slew saturator at its gentle setting",
         "type=8 amt=0.26 depth=0.26 mix=1 out=0");
    add (FXDrive, aw, "Creature, monster", "more drive and depth (it gets harder to control as it goes up, says Chris), half wet",
         "type=8 amt=0.6 depth=0.5 mix=0.5 out=-13");

    //------------------------------------------------------------------ chorus
    add (FXChorus, sw, "classic chorus", "one slow voice, a little doubling", "mode=0 rate=0.6 depth=0.45 delay=7 fb=0 mix=0.5 width=1");
    add (FXChorus, sw, "slow and wide", "a long, slow sweep spread across the stereo field", "mode=0 rate=0.25 depth=0.6 delay=10 fb=0 mix=0.45 width=1");
    add (FXChorus, sw, "string ensemble", "three voices at once, as on string machines", "mode=1 rate=0.7 depth=0.5 fb=0 mix=0.55 width=1");
    add (FXChorus, sw, "thick ensemble", "faster, shallower, denser", "mode=1 rate=1.3 depth=0.35 fb=0 mix=0.6 width=1");
    add (FXChorus, sw, "jet flanger", "a slow sweep with strong feedback: the jet plane", "mode=2 rate=0.12 depth=0.8 delay=2 fb=0.65 mix=0.5 width=1");
    add (FXChorus, sw, "negative flange", "the feedback inverted: hollow, nasal", "mode=2 rate=0.25 depth=0.7 delay=1.5 fb=-0.6 mix=0.5 width=1");
    add (FXChorus, sw, "vibrato", "pitch wobble only, no dry", "mode=3 rate=5.5 depth=0.25 mix=1 width=1");
    add (FXChorus, sw, "tape warble", "a slow, small pitch drift, like a tired tape transport", "mode=3 rate=0.9 depth=0.18 mix=1 width=1");
    add (FXChorus, aw, "Take Care as it ships", "TakeCare's defaults: Speed 0.15 (a very slow sweep), Random, Depth, Regen, Derez and Buffer at 0.5, fully wet",
         "mode=4 rate=0.03 rando=0.5 depth=0.5 fb=0.475 buffer=0.5 derez=0.5 mix=1 width=1");
    add (FXChorus, aw, "Take Care, Rhodes ensemble", "Chris's tip: kept calm, less regen, very small buffers, depth not too extreme, it is a gorgeous chorus ensemble on a Rhodes",
         "mode=4 rate=0.5 rando=0.35 depth=0.3 fb=0.15 buffer=0.08 derez=0.2 mix=0.6 width=1");
    add (FXChorus, aw, "Take Care, noise machine", "the other end (Airwindopedia): high regen at a small buffer feeds back into deliberately horrible noises. Mixed low",
         "mode=4 rate=0.8 rando=0.6 depth=0.6 fb=0.85 buffer=0.05 derez=0.5 mix=0.18 width=1");

    //------------------------------------------------------------------ phaser
    add (FXPhaser, sw, "classic 4-stage", "the small stompbox kind: four stages, a gentle sweep", "stages=0 rate=0.4 depth=0.7 center=700 fb=0.2 mix=0.5 stereo=0.3");
    add (FXPhaser, sw, "slow 12-stage sweep", "twelve stages, deep and slow", "stages=3 rate=0.08 depth=0.9 center=900 fb=0.55 mix=0.5 stereo=0.6");
    add (FXPhaser, sw, "funk phase", "quick, bouncy, for chords", "stages=1 rate=1.8 depth=0.6 center=1100 fb=0.35 mix=0.5 stereo=0.4");
    add (FXPhaser, sw, "resonant whoosh", "high feedback: a whistling, vocal sweep", "stages=2 rate=0.15 depth=0.85 center=1500 fb=0.8 mix=0.5 stereo=0.5");
    add (FXPhaser, sw, "stereo swirl", "the two sides sweep against each other", "stages=1 rate=0.3 depth=0.7 center=800 fb=0.3 mix=0.5 stereo=1");
    add (FXPhaser, sw, "barely there", "movement you feel more than hear", "stages=0 rate=0.2 depth=0.4 center=600 fb=0.1 mix=0.3 stereo=0.3");

    //------------------------------------------------------------------ eq
    add (FXEq, sw, "low cut 80", "clears the rumble below the music", "lowcut=80");
    add (FXEq, sw, "air lift", "a high shelf up for sparkle", "lowcut=30 highfreq=10000 highgain=3");
    add (FXEq, sw, "mud cut", "takes out the boxy low mids", "lowcut=40 midfreq=300 midgain=-3 midq=1");
    add (FXEq, sw, "presence", "brings it forward in a mix", "midfreq=3000 midgain=2.5 midq=0.8");
    add (FXEq, sw, "warm", "a little more low end, a little less top", "lowfreq=120 lowgain=3 highfreq=8000 highgain=-1.5");
    add (FXEq, sw, "telephone", "the narrow band of a phone line", "lowcut=400 highcut=3200 midfreq=1500 midgain=4 midq=1.2");
    add (FXEq, sw, "radio", "a small speaker's band", "lowcut=250 highcut=5000 midfreq=2000 midgain=3 midq=0.9");
    add (FXEq, sw, "dark tape tone", "rolled-off top, a bump in the lows", "lowfreq=100 lowgain=1.5 highfreq=6000 highgain=-3 highcut=9000");

    //------------------------------------------------------------------ compressor
    add (FXComp, sw, "gentle glue", "a low ratio, slow attack: holds things together", "character=0 thresh=-18 ratio=2 attack=30 release=200 knee=6 makeup=2 mix=1");
    add (FXComp, sw, "lead leveller", "evens out a melody line", "character=0 thresh=-20 ratio=3.5 attack=8 release=120 knee=6 makeup=4 mix=1");
    add (FXComp, sw, "punchy", "lets the attack through, then clamps", "character=0 thresh=-16 ratio=4 attack=25 release=80 knee=3 makeup=3 mix=1");
    add (FXComp, sw, "parallel smash", "squashed hard and mixed under the dry", "character=0 thresh=-35 ratio=10 attack=2 release=100 knee=3 makeup=10 mix=0.35");
    add (FXComp, sw, "pad pump", "a slow release that breathes with the notes", "character=0 thresh=-24 ratio=6 attack=5 release=400 knee=6 makeup=5 mix=1");
    add (FXComp, sw, "peak catcher", "only the loudest moments", "character=0 thresh=-8 ratio=20 attack=0.5 release=60 knee=0 makeup=2 mix=1");
    add (FXComp, aw, "Butter, light", "ButterComp2 ships at Compress 0 (doing nothing); a light touch of its bi-polar, interleaved compression",
         "character=1 butter=0.3 makeup=0 mix=1");
    add (FXComp, aw, "Butter, floating", "more: Chris hears it float things in space in a holographic way", "character=1 butter=0.55 makeup=1 mix=1");
    add (FXComp, aw, "Butter, parallel squash", "nearly all the way, half wet", "character=1 butter=0.9 makeup=2 mix=0.5");

    //------------------------------------------------------------------ delay
    add (FXDelay, sw, "dotted eighth", "the classic: dotted eighths on the song tempo", "mode=0 sync=1 divL=12 divR=12 fb=0.35 mix=0.25 lowcut=120 highcut=6000 moddepth=0.1");
    add (FXDelay, sw, "ping-pong eighths", "eighth notes bouncing left and right", "mode=1 sync=1 divL=10 divR=10 fb=0.45 mix=0.25 lowcut=120 highcut=7000");
    add (FXDelay, sw, "slapback", "one quick repeat, as on old records", "mode=0 sync=0 timeL=95 timeR=110 fb=0.05 mix=0.25 highcut=5000 sat=0.2 moddepth=0");
    add (FXDelay, sw, "tape echo quarter", "quarter notes, worn and wobbly", "mode=2 sync=1 divL=7 divR=7 fb=0.45 mix=0.3 lowcut=150 highcut=4500 moddepth=0.3 modrate=0.5 sat=0.35");
    add (FXDelay, sw, "dub throw", "dotted quarters, dark and saturated, ducking under the dry", "mode=2 sync=1 divL=9 divR=9 fb=0.52 mix=0.35 lowcut=300 highcut=2500 sat=0.5 duck=0.3");
    add (FXDelay, sw, "diffuse wash", "echoes smeared into a cloud", "mode=3 sync=1 divL=9 divR=7 fb=0.55 mix=0.3 diffuse=0.7 highcut=5000");
    add (FXDelay, sw, "doubler", "two very short, moving copies: wider, thicker", "mode=0 sync=0 timeL=18 timeR=27 fb=0 mix=0.35 moddepth=0.25 modrate=0.8 highcut=12000");
    add (FXDelay, sw, "ducked quarter", "quarter-note echoes that stay out of the way while you play", "mode=0 sync=1 divL=7 divR=7 fb=0.35 mix=0.3 duck=0.7");

    //------------------------------------------------------------------ reverb
    add (FXReverb, sw, "small room", "a close, natural room", "mode=0 mix=0.2 predelay=5 size=0.3 decay=0.8 damp=0.5 diffusion=0.8 early=0.5");
    add (FXReverb, sw, "vocal plate", "a plate with a little pre-delay, cut low", "mode=2 mix=0.22 predelay=30 size=0.5 decay=2.2 damp=0.35 lowcut=150 highcut=9000");
    add (FXReverb, sw, "bright plate", "short and shiny", "mode=2 mix=0.2 predelay=10 size=0.45 decay=1.6 damp=0.2 highcut=14000");
    add (FXReverb, sw, "concert hall", "a big, warm hall", "mode=1 mix=0.25 predelay=25 size=0.75 decay=3.2 damp=0.45 bass=1.2");
    add (FXReverb, sw, "dark hall", "long, dim and distant", "mode=1 mix=0.3 predelay=40 size=0.8 decay=5 damp=0.7 highcut=6000");
    add (FXReverb, sw, "cloud pad", "an endless, moving cloud for pads", "mode=3 mix=0.4 predelay=20 size=0.9 decay=12 damp=0.4 moddepth=0.5");
    add (FXReverb, sw, "shimmer octave", "the tail rises an octave", "mode=4 mix=0.35 size=0.85 decay=8 shimmer=0.45 shimpitch=0");
    add (FXReverb, sw, "shimmer fifth", "the tail rises a fifth", "mode=4 mix=0.3 size=0.8 decay=7 shimmer=0.35 shimpitch=1");
    add (FXReverb, sw, "ducked hall", "the hall swells in the gaps", "mode=1 mix=0.3 size=0.7 decay=3 duck=0.6");

    //------------------------------------------------------------------ spring
    add (FXSpring, sw, "surf drip", "three springs, lots of drip", "mix=0.35 decay=3 tension=0.4 length=0.6 count=2 tone=0.55 drip=0.85 drive=0.3");
    add (FXSpring, sw, "amp spring", "the tank in a guitar amp", "mix=0.25 decay=2 tension=0.5 length=0.5 count=1 tone=0.5 drip=0.4 drive=0.15");
    add (FXSpring, sw, "short and tight", "one short spring", "mix=0.25 decay=1 tension=0.7 length=0.3 count=0 drip=0.3");
    add (FXSpring, sw, "dub spring", "long, dark, splashy", "mix=0.32 decay=4 tension=0.35 length=0.7 count=2 tone=0.4 drip=0.6 drive=0.4");
    add (FXSpring, sw, "dark long tank", "a long, mellow tail", "mix=0.28 decay=6 tone=0.25 drip=0.3");

    //------------------------------------------------------------------ tape
    add (FXTape, sw, "gentle 15 ips", "a good machine at 15 ips, lightly driven", "model=0 drive=0.3 sat=0.4 bias=0.5 speed=1 wow=0.1 flutter=0.1 hiss=0.02 age=0 tone=0 bump=0.5");
    add (FXTape, sw, "30 ips clean", "the fastest speed: clean, tight lows", "model=0 drive=0.25 sat=0.3 speed=2 wow=0.05 flutter=0.05 hiss=0.01 bump=0.6");
    add (FXTape, sw, "cassette warble", "a cassette deck: slow, wobbly, dull", "model=0 drive=0.45 sat=0.55 speed=0 wow=0.45 flutter=0.35 hiss=0.15 age=0.5 tone=-0.3 bump=0.4");
    add (FXTape, sw, "hot slam", "driven into saturation", "model=0 drive=0.75 sat=0.7 bias=0.4 speed=1 wow=0.1 flutter=0.1 hiss=0.03 out=-4");
    add (FXTape, sw, "worn VHS", "old, stretched tape", "model=0 speed=0 wow=0.6 flutter=0.5 age=0.8 hiss=0.2 tone=-0.5");
    add (FXTape, aw, "ToTape9 as it ships", "ToTape9 with every control at its default (0.5): Input, Tilt, Shape, Flutter and its speed, Bias, Head Bump and its frequency",
         "model=1 drive=0.5 tone=0 shape=0.5 flutter=0.5 flutspd=0.5 bias=0.5 bump=0.5 headfrq=0.5 hiss=0");
    add (FXTape, aw, "ToTape9 slam", "the input pushed for 'slam' (you don't have to, says Chris, but it is made to take it)",
         "model=1 drive=0.85 tone=0 shape=0.5 flutter=0.3 flutspd=0.5 bias=0.5 bump=0.5 headfrq=0.5 hiss=0 out=-3");
    add (FXTape, aw, "ToTape9 dark and round", "Tilt towards darkness, Shape towards the old-school sonority, more head bump",
         "model=1 drive=0.5 tone=-0.4 shape=0.3 flutter=0.4 flutspd=0.5 bias=0.5 bump=0.7 headfrq=0.4 hiss=0");

    //------------------------------------------------------------------ BAGNO (Fairfield Circuitry Shallow Water)
    const char* swm = "from the Shallow Water manual";
    add (FXSwamp, swm, "vibrato", "the manual: MIX fully wet is a vibrato; DEPTH less is more; VOLUME at noon is unity",
         "mix=1 depth=0.45 rate=1.6 damp=45 lpg=0.6 volume=0");
    add (FXSwamp, swm, "chorus", "the manual: chorus comes from adding dry (MIX back), and a high DAMP makes the movement too slow to hear as pitch: it is heard as chorus",
         "mix=0.5 depth=0.5 rate=4 damp=700 lpg=0.65 volume=0");
    add (FXSwamp, swm, "LPG pluck", "the manual: LPG low is darker, chokes the quiet notes and shortens the sustain: for plucks",
         "mix=1 depth=0.35 rate=2 damp=60 lpg=0.25 volume=0");
    add (FXSwamp, sw, "seasick", "slow, deep, smooth", "mix=1 depth=0.75 rate=0.5 damp=250 lpg=0.7 volume=0");
    add (FXSwamp, sw, "nervous", "RATE towards nervous, DAMP short: quick, jumpy pitch", "mix=0.8 depth=0.3 rate=18 damp=6 lpg=0.55 volume=0");
    add (FXSwamp, sw, "warm wobble", "gentle and half dry", "mix=0.7 depth=0.45 rate=0.9 damp=150 lpg=0.75 volume=0");

    //------------------------------------------------------------------ PRZYJĄŁEM (Fairfield Circuitry Roger That)
    add (FXOver, sw, "clean catch", "the receiver in tune: the signal comes back close to itself, with the radio's colour",
         "tune=5 shift=0.3 drive=0.25 wet=-8 dry=-60 range=0 filter=0 noise=0");
    add (FXOver, sw, "radio fuzz", "driven hard into the demodulator", "tune=4.5 shift=0.2 drive=0.75 wet=-12 dry=-60 range=0 filter=0 noise=0");
    add (FXOver, sw, "mistuned voice", "the receiver slightly off: it warbles and breaks", "tune=6.6 shift=0.55 drive=0.35 wet=0 dry=-60 range=0 filter=0 noise=-60");
    add (FXOver, sw, "parallel grit", "the dry kept, the radio under it", "tune=5 shift=0.3 drive=0.6 wet=-16 dry=-16 range=0 filter=0 noise=0");
    add (FXOver, sw, "broken receiver", "far off tune, the other range and filter, noise up", "tune=8 shift=0.8 drive=0.4 wet=8 dry=-60 range=1 filter=1 noise=-14");

    //------------------------------------------------------------------ stereo tool
    add (FXStereo, sw, "bass mono 120", "everything below 120 Hz in the middle", "monobelow=120");
    add (FXStereo, sw, "wider", "the sides up, the bass kept centred", "width=1.4 monobelow=150");
    add (FXStereo, sw, "narrower", "towards the middle", "width=0.6");
    add (FXStereo, sw, "mono", "both sides the same: to check how it holds up", "mono=1");
    add (FXStereo, sw, "exciter air", "added harmonics on the top end", "exTune=4500 exHarm=0.5 exMix=0.3");
    add (FXStereo, sw, "big bottom", "a fuller low end, kept mono", "bbTune=80 bbDrive=0.5 bbMix=0.35 monobelow=100");
    add (FXStereo, sw, "haas spread", "one side 12 ms late: wide, but check it in mono", "haas=12 monobelow=150");

    //------------------------------------------------------------------ IR loader (the factory IRs)
    add (FXIR, sw, "the pool, long", "Pool of the Black Star (Hainbach): everything centred", "ir=1 mix=0.25 lowcut=120");
    add (FXIR, sw, "cave A", "Underworlds (Benn Jordan): a cave", "ir=13 mix=0.16 predelay=10");
    add (FXIR, sw, "tunnel hill", "Underworlds: a tunnel through a hill", "ir=69 mix=0.08");
    add (FXIR, sw, "rock tunnel, short", "Underworlds: a short, close rocky space", "ir=113 mix=0.16");
    add (FXIR, sw, "tunnel spring", "Underworlds: a tunnel that rings like a spring", "ir=117 mix=0.18");
    add (FXIR, sw, "cave clap, slowed", "a cave's clap slowed four times: a huge dark space", "ir=25 mix=0.11 lowcut=100");
    add (FXIR, sw, "tunnel thump, slowed", "a 22 s tail: for drones", "ir=93 mix=0.25 lowcut=200");
    add (FXIR, sw, "balloon particles", "Underworlds' unusual one: grainy, glittering", "ir=129 mix=0.19");

    //------------------------------------------------------------------ JURAND KOSMOS ECHO (Roland RE-201 / RE-301)
    const char* rol = "from Roland and the manuals";
    add (FXJurand, rol, "standard echo", "the standard setting: MODE 3, REPEAT RATE and INTENSITY where they start",
         "model=0 mode=2 rate=5 intensity=4 echovol=5 revvol=3 bass=5 treble=5 invol=6");
    add (FXJurand, rol, "syncopated eighths", "Roland's tip for drums: mode 3, 1/8 on the tempo, intensity until the echoes balance, bass down, treble up",
         "model=0 mode=2 sync=1 div=10 intensity=4.5 echovol=5.5 revvol=0 bass=3.5 treble=6.5 invol=6");
    add (FXJurand, rol, "dub snare", "Roland's dub snare: mode 6, 1/16 dotted, reverb about 3 o'clock, intensity up to the edge of oscillation, the tape worn for grunge",
         "model=0 mode=5 sync=1 div=15 intensity=6.4 echovol=5 revvol=7.5 tape=2 bass=5 treble=5 invol=6");
    add (FXJurand, rol, "tight pitch slap", "Roland's tight pitch delay: mode 1, 1/32, bright (new tape), bass down, treble up",
         "model=0 mode=0 sync=1 div=16 intensity=3 echovol=5 revvol=0 tape=0 bass=3.5 treble=7 invol=6");
    add (FXJurand, rol, "single slaps", "MusicRadar's 'delays 1, 2 and 3': repeat rate a third up, intensity zero, echo volume full (try modes 1, 2, 3)",
         "model=0 mode=0 rate=3.3 intensity=0 echovol=10 revvol=0 bass=5 treble=5 invol=6");
    add (FXJurand, rol, "saturated pair", "mode 4 (two heads) with the input pushed into the pre-amp", "model=0 mode=3 rate=5 intensity=3.5 echovol=4.5 revvol=0 invol=9.5 output=0");
    add (FXJurand, rol, "haunted dancehall", "mode 8, the reverb up, intensity around half: instant dub", "model=0 mode=7 rate=5 intensity=5 echovol=5 revvol=6 invol=6");
    add (FXJurand, rol, "space", "the RE-20's 'Space': all three heads and the springs, intensity high", "model=0 mode=10 rate=4 intensity=6.3 echovol=5 revvol=5 invol=6");
    add (FXJurand, rol, "multi slap", "the RE-20's 'Multi Slap': two heads, fast, a few repeats", "model=0 mode=3 rate=8 intensity=2.5 echovol=6 revvol=0 invol=6");
    add (FXJurand, rol, "springs only", "mode 12: the reverb alone", "model=0 mode=11 revvol=6 invol=6");
    add (FXJurand, rol, "RE-301 chorus echo", "the RE-301: heads 1 and 2 with its chorus on", "model=1 mode301=3 echoOn=1 chorusOn=1 chorusInt=5 intensity=4 echovol=5 revvol=2 invol=6");
    add (FXJurand, rol, "RE-301 chorus only", "the RE-301's chorus by itself, echo off", "model=1 echoOn=0 chorusOn=1 chorusInt=6 revvol=0 invol=6");

    //------------------------------------------------------------------ GOŃ (Chase Bliss Thermae)
    const char* cb = "from the Thermae manual";
    add (FXGon, cb, "plain analog delay", "both INT knobs at noon: no steps, a straight analog delay on the song's quarter note",
         "int1=5 int2=5 tog1=0 tog2=0 tog3=0 sync=1 regen=0.35 mix=0.45 lpf=3500 glide=0");
    add (FXGon, cb, "octave cascade", "the manual's example: tap 1 s, both INTs +1 oct, all toggles on quarter notes: 1000, 500, 250 ms, the echoes climbing in octaves",
         "int1=8 int2=8 tog1=0 tog2=0 tog3=0 sync=0 time=1000 regen=0.4 mix=0.5 lpf=5000 glide=0");
    add (FXGon, cb, "modulated", "the manual's modulation setting: MODULATION dip on, triangle, the random position, DEPTH about 11:00, SPEED about 10:00",
         "dips=" + juce::String ((int) GonDip::Modulation) + " wave=2 depth=@0.4 speed=@0.3 sync=0 time=450 regen=0.35 mix=0.4 lpf=4000");
    add (FXGon, cb, "bendy soup", "GLIDE near the top: the pitch never arrives before it is sent elsewhere",
         "int1=2 int2=7 tog1=0 tog2=0 tog3=0 sync=1 glide=1.8 regen=0.5 mix=0.5 lpf=4000");
    add (FXGon, sw, "fifths up", "a fifth, then an octave, on dotted and straight eighths", "int1=7 int2=8 tog1=1 tog2=2 tog3=2 sync=1 glide=0.05 regen=0.45 mix=0.45 lpf=4500");
    add (FXGon, sw, "sub drop", "down an octave, then two: dark", "int1=2 int2=0 tog1=0 tog2=0 tog3=0 sync=1 regen=0.3 mix=0.45 lpf=1800");
    add (FXGon, sw, "slow bells", "a slow clock: the repeats degrade and darken into bell-like, ring-mod tones",
         "int1=8 int2=10 tog1=0 tog2=0 tog3=0 sync=0 time=2600 regen=0.5 mix=0.5 lpf=2500");

    //------------------------------------------------------------------ KORALE (Mutable Instruments Beads)
    const char* mi = "from the Beads patch ideas";
    add (FXKorale, mi, "scorched cassette grains", "the patch 'tape-lofi frozen loop' without the freeze (TIME near the start, so the grains are of what you just played): SIZE 3:00, SHAPE 2:00, DENSITY 2:00, REVERB 10:00, dirty tape, wet only",
         "quality=0 time=0.08 size=@0.8 shape=@0.7 density=@0.7 drywet=1 reverb=@0.3");
    add (FXKorale, mi, "octave-up shimmer pad", "the patch 'frozen octave-up shimmer pad' without the freeze: SIZE 1:00, SHAPE 3:00, PITCH +12, DENSITY 2:00, REVERB 3:00 (some dry kept)",
         "quality=3 time=0.15 size=@0.6 shape=@0.8 pitch=0.9292 density=@0.7 drywet=0.6 reverb=@0.8");
    add (FXKorale, mi, "granular delay", "the patch 'granular delay with feedback': TIME 10:00, SIZE noon, DENSITY 2:00, FEEDBACK about 2:00, DRY/WET 1:00, REVERB 11:00, clean tape",
         "quality=1 time=@0.3 size=@0.5 density=@0.7 feedback=0.62 drywet=@0.6 reverb=@0.4");
    add (FXKorale, mi, "clocked stutter", "the patch 'probability-gated stutter', the gates from the song's 1/16: TIME 9:00, SIZE 11:00, SHAPE noon, DENSITY 1:00 (some pulses dropped)",
         "quality=3 time=@0.2 size=@0.4 shape=@0.5 density=@0.6 seedIn=4 latch=1 drywet=0.55 reverb=0");
    add (FXKorale, mi, "reverb drone", "the patch 'self-seeding reverb drone' without the freeze: SIZE 2:00, SHAPE fully clockwise, FEEDBACK 11:00, REVERB 3:00",
         "quality=3 size=@0.7 shape=1 pitch=0.5 feedback=@0.4 drywet=0.8 reverb=@0.8");
    add (FXKorale, mi, "Beads as a delay", "SIZE fully clockwise: no grains, a delay line (the manual's delay mode)", "quality=1 size=1 time=0.5 density=0.7 feedback=0.45 drywet=0.4 reverb=0.2");
    add (FXKorale, mi, "just the reverb", "DENSITY at noon (no grains) and DRY/WET at dry: what is left is Beads' reverb", "quality=3 density=0.5 drywet=0 reverb=0.55");
    add (FXKorale, sw, "drifting cloud", "random times and pitches, long smooth grains", "quality=1 time=0.2 size=0.65 shape=0.75 density=0.8 timeRnd=0.7 pitchRnd=0.6 drywet=0.5 reverb=0.5");

    //------------------------------------------------------------------ ring mod
    add (FXRing, sw, "octave up, in tune", "the carrier follows your notes an octave up: it stays musical", "track=1 ratio=2 snap=1 soar=0.25 bleed=0.15 mix=0.6");
    add (FXRing, sw, "fifth bell", "the carrier a fifth up: bells", "track=1 ratio=1.5 snap=1 mix=0.5 lpf=6000");
    add (FXRing, sw, "sub growl", "the carrier an octave down", "track=1 ratio=0.5 snap=1 shape=0.3 mix=0.45 lpf=3000");
    add (FXRing, sw, "440 clang", "a fixed carrier: everything clangs against A", "track=0 freq=440 mix=0.5");
    add (FXRing, sw, "dalek", "a fixed 30 Hz carrier: the classic robot voice", "track=0 freq=30 mix=0.85");
    add (FXRing, sw, "ring tremolo", "a carrier slow enough to hear as a throb", "track=0 freq=5 bleed=0.3 mix=0.5");
    add (FXRing, sw, "metallic shimmer", "an inharmonic ratio, wide", "track=1 ratio=3.5 snap=0 shape=0.5 soar=0.6 lpf=9000 mix=0.35 spread=0.7");

    //------------------------------------------------------------------ WYMIAR D (Roland SDD-320)
    const char* dd = "the SDD-320's buttons";
    add (FXWymiar, dd, "mode 1", "button 1, the subtlest", "buttons=1");
    add (FXWymiar, dd, "mode 2", "button 2", "buttons=2");
    add (FXWymiar, dd, "mode 3", "button 3", "buttons=4");
    add (FXWymiar, dd, "mode 4", "button 4, the most obvious", "buttons=8");
    add (FXWymiar, dd, "modes 1+4", "buttons 1 and 4 together: Roland's own models of the unit offer 1, 2, 3, 4, 1+4, 2+4 and 3+4", "buttons=9");
    add (FXWymiar, dd, "modes 2+4", "buttons 2 and 4 together", "buttons=10");
    add (FXWymiar, dd, "modes 3+4", "buttons 3 and 4 together", "buttons=12");

    //------------------------------------------------------------------ ambient reverb
    // CloudSeed's programs: line delay -> SIZE (25 * 16^size ms), line decay -> DECAY, the in-loop shelves and
    // cutoff -> DAMPING and BASS DECAY (their loss per pass against the decay's), diffusion feedback and stages ->
    // DIFFUSION, line modulation -> MOD (2.5 ms = 1.25) and MOD RATE, early level -> EARLY, cross seed -> WIDTH,
    // dry and late levels -> MIX (where the program has no dry at all, kept a little for a slot)
    const char* cs = "CloudSeed's factory programs";
    add (FXAmbient, cs, "Chorus Delay", "CloudSeed v1: 12 lines of 242 ms, 6.6 s decay, heavily modulated, 70 ms pre-delay",
         "engine=0 mix=0.2 predelay=70 size=0.819 decay=6.57 damp=0.38 bass=1 diffusion=0.64 early=0.71 moddepth=0.74 modrate=0.39 lowcut=20 highcut=20000 width=0.55");
    add (FXAmbient, cs, "Dull Echoes", "CloudSeed v1: short lines, 1 s decay, the input low-passed at 2 kHz",
         "engine=0 mix=0.15 predelay=70 size=0.307 decay=1.04 damp=0.29 bass=1 diffusion=0.5 early=0.71 moddepth=0.42 modrate=0.12 lowcut=20 highcut=1961 width=0.78");
    add (FXAmbient, cs, "Hyperplane", "CloudSeed v1: very short lines (38 ms) ringing for 14.5 s, the highs and lows dying fast",
         "engine=0 mix=0.25 predelay=0 size=0.151 decay=14.55 damp=0.9 bass=0.5 diffusion=0.47 early=0.68 moddepth=0.67 modrate=0.35 lowcut=272 highcut=14900 width=0.91");
    add (FXAmbient, cs, "Medium Space", "CloudSeed v1: a short, dense space", "engine=0 mix=0.24 predelay=0 size=0.662 decay=0.45 damp=0.04 bass=0.93 diffusion=0.86 early=0.3 moddepth=0.07 modrate=0.09 lowcut=20 highcut=6592 width=0.9");
    add (FXAmbient, cs, "Noise in the Hallway", "CloudSeed v1: no modulation, dark, 2 s (the program is all wet; some dry kept here)",
         "engine=0 mix=0.4 predelay=0 size=0.328 decay=2.02 damp=0.76 bass=1 diffusion=0.28 early=0 moddepth=0 modrate=0.02 lowcut=20 highcut=5997 width=1");
    add (FXAmbient, cs, "Rubi-Ka Fields", "CloudSeed v1: long lines, an 18.5 s field", "engine=0 mix=0.35 predelay=0 size=0.819 decay=18.53 damp=0.57 bass=1 diffusion=0.86 early=0 moddepth=0.07 modrate=0.09 lowcut=20 highcut=20000 width=0.74");
    add (FXAmbient, cs, "Small Room", "CloudSeed v1: a small room", "engine=0 mix=0.32 predelay=0 size=0.546 decay=0.47 damp=0 bass=1 diffusion=0.55 early=0.49 moddepth=0.24 modrate=0.1 lowcut=20 highcut=9393 width=0.74");
    add (FXAmbient, cs, "The 90s Are Back", "CloudSeed v1: long modulated lines, little diffusion, 4.7 s", "engine=0 mix=0.15 predelay=0 size=0.819 decay=4.65 damp=0.41 bass=1 diffusion=0.24 early=0 moddepth=0.79 modrate=0.17 lowcut=20 highcut=7352 width=0.91");
    add (FXAmbient, cs, "Through the Looking Glass", "CloudSeed v1: the longest lines (664 ms, past our 400), 16 s, fully diffused (the program is all wet; some dry kept here)",
         "engine=0 mix=0.45 predelay=0 size=1 decay=16.14 damp=0.38 bass=1 diffusion=0.91 early=0 moddepth=0.58 modrate=0.17 lowcut=20 highcut=8975 width=1");
    add (FXAmbient, cs, "Dark Plate", "CloudSeedCore 2.0's program: 96 ms lines, 4.8 s, a high shelf down 4.6 dB at 4.5 kHz in the loop, low cut 340 Hz",
         "engine=0 mix=0.24 predelay=0 size=0.485 decay=4.81 damp=0.74 bass=1 diffusion=0.3 early=0 moddepth=0.34 modrate=0.09 lowcut=340 highcut=20000 width=0.78");
    add (FXAmbient, aw, "Galactic pad field", "Galactic for pads (Chris's tip): Replace higher than endless, Bigness and Brightness to taste, Detune to chorus the pad out",
         "engine=1 mix=0.35 size=0.85 decay=8 damp=0.35 moddepth=0.6 modrate=0.2 lowcut=80 highcut=11000");
    add (FXAmbient, aw, "Galactic deep space", "what Galactic was made for: deep space ambient, huge and endless", "engine=1 mix=0.4 size=1 decay=30 damp=0.45 moddepth=0.4 modrate=0.15");
    add (FXAmbient, aw, "kCosmos infinite", "kCosmos: infinite space ambient, layered on all day", "engine=2 mix=0.35 size=0.9 decay=60 damp=0.3 moddepth=0.3");
    add (FXAmbient, aw, "kCosmos titanic hall", "kCosmos' other face: a titanic hall", "engine=2 mix=0.3 size=0.75 decay=7 damp=0.45 early=0.3");
    add (FXAmbient, aw, "Verbity2 room picture", "Verbity2 at a moderate tail: a giant room picture behind your sounds (Airwindopedia)", "engine=3 mix=0.25 size=0.55 decay=3 damp=0.4");
    add (FXAmbient, aw, "Verbity2 deep", "long tails end up a totally stereo wash", "engine=3 mix=0.35 size=0.9 decay=12 damp=0.5");
    add (FXAmbient, sw, "bloom swell", "the tail holds back while you play and blooms when you stop", "engine=0 mix=0.4 size=0.7 decay=9 damp=0.4 moddepth=0.45 bloom=0.7");
    add (FXAmbient, sw, "ducked wash", "a big wash that ducks under the notes", "engine=0 mix=0.45 size=0.8 decay=10 damp=0.4 duck=0.6");

    //------------------------------------------------------------------ lo-fi
    add (FXLoFi, sw, "26 kHz 12-bit", "the numbers of the classic 80s drum sampler: 26.04 kHz, 12 bits, held steps", "rate=26040 bits=12 ulaw=0 square=1 round=0.1 glitter=0.25 filter=0.5 gate=0 drive=0");
    add (FXLoFi, sw, "40 kHz 12-bit", "a later 12-bit sampler: cleaner top", "rate=40000 bits=12 ulaw=0 square=0.8 round=0.15 glitter=0.15 filter=0.7 gate=0 drive=0");
    add (FXLoFi, sw, "phone line", "8 kHz, 8 bits, uLaw: a telephone", "rate=8000 bits=8 ulaw=1 square=0.75 round=0.2 glitter=0.1 filter=0.8");
    add (FXLoFi, sw, "toy keyboard", "a cheap chip at 11 kHz, 6 bits", "rate=11025 bits=6 ulaw=0 square=1 round=0 glitter=0.3 filter=0.2");
    add (FXLoFi, aw, "Pockey2 as it ships", "Pockey2's defaults: DeFreq 0 (full rate), DeRez 0.66 (12 bits), uLaw", "rate=48000 bits=12 ulaw=1 square=0.75 round=0.2 glitter=0 filter=0 gate=0 drive=0");
    add (FXLoFi, aw, "BitGlitter punch", "BitGlitter's darker regions: ridiculous midrange punch, the retro hip-hop way (Airwindopedia)", "rate=22050 bits=10 glitter=0.8 round=0.4 filter=0.5 drive=4");
    add (FXLoFi, aw, "DeBez gate", "DeBez / HipCrush to the left: the crush offset so quiet parts cut out", "rate=16000 bits=8 gate=-0.6");
    add (FXLoFi, aw, "DeBez roar", "DeBez / HipCrush to the right: the noise floor comes up and roars", "rate=16000 bits=6 gate=0.7 mix=0.6");
    add (FXLoFi, sw, "a touch of 16-bit", "barely there: 16 bits, a whisper of converter", "rate=44100 bits=16 ulaw=0 square=1 round=0 glitter=0.1 filter=1");

    //------------------------------------------------------------------ glitch shifter
    add (FXGlitch, aw, "octave up, smooth", "Tighten low: the larger buffer finds seamless joins, smooth legato (Airwindopedia)", "note=12 fine=0 tight=0.2 fb=0 mix=0.4");
    add (FXGlitch, aw, "octave down", "the same, an octave down", "note=-12 fine=0 tight=0.25 fb=0 mix=0.45");
    add (FXGlitch, aw, "detuned double", "Note at unison, Trim off a little: the detuned effect Chris warns about, on purpose", "note=0 fine=12 tight=0.3 fb=0 mix=0.45");
    add (FXGlitch, aw, "robot tracking", "Tighten up: tightly tracked, robotic, nasty artifacts", "note=12 fine=0 tight=0.85 fb=0 mix=0.5");
    add (FXGlitch, aw, "glitch out", "Tighten nearly all the way: the buffer too short to loop, it crunches into bits", "note=5 fine=0 tight=0.97 fb=0.35 mix=0.5");
    add (FXGlitch, sw, "fifth harmony", "a fifth above, mixed in", "note=7 fine=0 tight=0.3 fb=0 mix=0.35");
    add (FXGlitch, sw, "shimmer spiral", "octaves fed back: each pass higher", "note=12 fine=0 tight=0.3 fb=0.5 mix=0.35");

    //------------------------------------------------------------------ distance
    add (FXDistance, aw, "Distance3 as it ships", "Distance3's defaults: Distance 0.5 (5 miles), Top dB 0.5 (105 dB); the output made up by 5 dB", "distance=5 top=105 mix=1 out=5");
    add (FXDistance, sw, "next room", "just out of sight", "distance=0.8 top=105 mix=1");
    add (FXDistance, sw, "across the field", "far, but clear", "distance=2.5 top=105 mix=1 out=2");
    add (FXDistance, aw, "thunder far away", "where Distance began: the highs gone, the rumble kept, a sound as its own thunder", "distance=10 top=90 mix=1 out=11");

    //------------------------------------------------------------------ rain (majonez, after deszcz)
    const char* mz = "majonez";
    //------------------------------------------------------------------ sala (majonez): the room the swarm flies through
    add (FXSala, mz, "the swarm's hall", "a hall the swarm flies through: near nodes in front, far ones at the back; held notes open into it",
         "mix=0.35 size=0.6 decay=2.8 damp=0.4 depth=0.65 air=0.5 bloom=0.4 bloomtime=2 early=0.4 width=1 out=0");
    add (FXSala, mz, "kwiat", "only bloom: quick notes stay dry and clear, held ones open slowly into a big room",
         "mix=0.5 size=0.75 decay=5 damp=0.35 depth=0 air=0.3 bloom=1 bloomtime=3 early=0.25 width=1 out=0");
    add (FXSala, mz, "far field", "deep and airy: nodes away from the Observer far off, dark and late",
         "mix=0.3 size=0.7 decay=3.5 damp=0.5 depth=1 air=0.85 bloom=0.2 bloomtime=2 early=0.2 width=1 out=0");
    add (FXSala, mz, "small room", "a close room with hard walls: depth without a long tail",
         "mix=0.25 size=0.22 decay=0.8 damp=0.3 depth=0.5 air=0.35 bloom=0.2 bloomtime=1 early=0.75 width=0.8 out=0");
    add (FXSala, mz, "cathedral bloom", "a long stone space that held chords fill slowly",
         "mix=0.45 size=0.95 decay=9 damp=0.45 depth=0.5 air=0.5 bloom=0.8 bloomtime=4 early=0.3 width=1 out=-1");
    add (FXSala, mz, "close and clear", "a touch of room and a little depth, nothing in the way",
         "mix=0.15 size=0.4 decay=1.4 damp=0.4 depth=0.3 air=0.3 bloom=0.25 bloomtime=1.5 early=0.45 width=0.9 out=0");

    add (FXRain, mz, "summer shower", "drops of every size on the notes you hold, and a little on the octaves",
         "weather=0 intensity=0.55 follow=1 size=0.5 variation=0.35 mix=0.45 length=0.12 gutter=4 octaves=1 grid=0 same=0 hold=0");
    add (FXRain, mz, "hail on tin", "short, hard, bright: hail",
         "weather=1 intensity=0.7 follow=1 size=0.3 variation=0.25 mix=0.5 length=0.05 gutter=2 octaves=1 grid=0 same=0 hold=0");
    add (FXRain, mz, "morning mist", "many soft, long drops that blur into a haze around what you play",
         "weather=2 intensity=0.6 follow=1 size=0.7 variation=0.5 mix=0.55 length=0.6 gutter=9 octaves=2 grid=0 same=0 hold=0");
    add (FXRain, mz, "sixteenth drizzle", "small drops landing on the song's sixteenths",
         "weather=0 intensity=0.5 follow=1 size=0.35 variation=0.2 mix=0.4 length=0.08 gutter=3 octaves=0 grid=4 same=0 hold=0");
    add (FXRain, mz, "the same storm", "a heavy rain on eighths that falls the same way every two bars while the song plays",
         "weather=0 intensity=0.8 follow=1 size=0.55 variation=0.4 mix=0.5 length=0.15 gutter=6 octaves=1 grid=2 same=2 hold=0");
    add (FXRain, mz, "long gutter", "a light rain that keeps dripping for a long time after you let go",
         "weather=0 intensity=0.35 follow=1 size=0.6 variation=0.3 mix=0.35 length=0.25 gutter=14 octaves=1 grid=0 same=0 hold=0");
    add (FXRain, mz, "only rain", "your playing fades out and only the drops are left",
         "weather=0 intensity=0.6 follow=1 size=0.5 variation=0.35 mix=0.9 length=0.2 gutter=6 octaves=1 grid=0 same=0 hold=0");
}
} // namespace chimera
