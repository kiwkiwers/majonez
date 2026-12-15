# majonez

A swarm synthesizer (VST3, Windows), for personal use. Every note you play is a swarm of up to 48 nodes moving inside a
Boundary; an Observer you drag around decides which nodes the field reaches. Each node is a wavetable oscillator with
its own fm, network coupling, fold and filter.

- **Wavetables**: 14 tables, band-limited per octave. *classic* is the first majonez's 18 shapes (unchanged);
  *basic, pulse width, hard sync, vowels, brightness, odd / even, organ, fm, fold, glass, digital, spectra* and
  *harmonics* morph smoothly through 32 frames each (hard sync through 128). Or load your own (the timbre section's
  load button, or drop a file anywhere on the window): a Serum wavetable, any file of 2048-sample frames, a single
  cycle, or any sound at all (majonez finds its pitch and slices up to 32 cycles, lined up, out of it; a sound without
  a pitch is cut into looped windows). Your table is kept with the sound: in the session and in presets you save.
- **Sound**: fm, network (fm / ring / drive between neighbours), an anti-aliased folder and a filter per node: low / band / high pass and notch (svf, ladder, ob-xd, diode, from
  [sst-filters](https://github.com/surge-synthesizer/sst-filters)), comb and formant, with noise, key tracking and
  cutoff steps (notes or the scale). An anchor oscillator, impact, tempo sync, seed lock.
- **Each node its own**: tune (in semitones, on the scale if you like), detune, doppler (pitch bends as a node moves to
  or from the Observer), level and pan, plus width for the swarm.
- **The node lane** (under the field): any per-node control across all 48 nodes, each bar in its node's colour. Draw what each node adds (a ramp, a scatter, one node pulled away; on tune, a chord from one key), or how
  much of the knob's modulation reaches each node.
- **Motion**: paths (orbit, figure 8, spiral, swing, wander), orbit direction, scatter, gravity towards the Observer,
  repel, strobe (stop-frame motion). The trigger ring can wait for the song's grid (1/8, 1/16, triplets, dotted);
  each hit is about as loud as a note, and rings on through the filter (a comb plucks).
- **Modulation**: 30 sources (swarm, shapes, playing, controllers), among them drift (smooth random per node), a
  16-step sequencer (one for all, per note, or per node a step apart), an envelope follower and two MIDI CCs of your
  choice. Every link has a range with two ends and its own response curve (shapes or drawn). Drag a source onto any
  knob, the effects' knobs too: there a per-note source follows the newest note, a per-node one the whole swarm (its
  mean or its centre), and the envelopes and hits the loudest voice. Clicking a source opens its editor in the keyboard's
  row, so the screen above stays in view. Double-click any control to reset it; on the node lane, double-click a bar
  to reset that node, or the lane's name to reset them all.
- **Effects**: a main chain of six and two sends of three, from świeżo: ambient reverb,
  springs, tape, chorus, stereo tool, IR loader, compressor (clean or butter), drive, delay, BAGNO, PRZYJĄŁEM ODBIÓR,
  JURAND KOSMOS ECHO, GOŃ, KORALE, WYMIAR D (after the Dimension D), a four-band EQ, lo-fi (sample rate, bits,
  glitter), a ring modulator (its carrier can follow the note) and a glitch pitch shifter, and rain (from deszcz).
  The chain is drawn plainly. Right-click an effect for its presets, copy, paste, duplicate, move to another chain,
  replace, reset or remove (or select it and use Delete, Ctrl+C, Ctrl+V, Ctrl+D).
- **Effect presets**: every effect has its own presets, with a bar on its panel (previous, the list, next, save):
  173 factory presets from świeżo plus 7 for rain, and yours, saved to `Documents\majonez\Effect Presets` (świeżo's
  preset files load too). A star marks a preset you have changed.
- **One calm screen**: the field is the big thing, the node lane under it; seven sections on the right (voices,
  timbre, filter, envelope, field, motion, trigger), one line each with its main value, one open at a time with its
  picture and its values as bars. The sources live in a row under them, moving; the keys under that; one line at the
  bottom says what you are pointing at.
- **Colour says what things are**: a node's hue is the note it plays (on the circle of fifths, so a chord's notes sit
  close and a clash stands apart), or its voice, or its level ("colour by" on the field); its brightness is how much
  you hear it; white is a hit. Every control wears its section's colour; a source's colour shows on everything it moves
  (a band on the bar from where it can take it to where it can bring it, a dot where it is now, a tick per node), and
  pointing at a source lights up all it moves. The keys you hold wear their notes' colours, and a node under the pointer
  shows its card (its note and cents, how much the Observer hears it, its cutoff and its frame).
- **The keyboard** shows all 88 keys, A0 to C8, and can be hidden in the settings (the window gets shorter).
- **Settings that stay with you**, in every project: the keyboard shown or hidden, the window size, "colour by", the
  folder you load tables from, and drawing: *steady* (the default, drawn by the processor, which survives Ableton being
  minimised) or *graphics card*. They live in `%APPDATA%\majonez\majonez.settings`.
- **Envelope with the trigger on**: attack fades the note in (hits included), decay becomes how fast each hit falls
  back, sustain how much the nodes sound between hits, and release ends the note.
- MPE, poly / mono / legato with glide, 56 presets, undo / redo, A / B, MIDI learn, quality setting.

## Building

GitHub Actions builds it on every push (`.github/workflows/build.yml`): the plugin is the `majonez-vst3-windows`
artifact of a run. Unzip it and put `majonez.vst3` in `C:\Program Files\Common Files\VST3`.

By hand (Visual Studio 2022 or newer, CMake 3.22+):

```
cmake -S . -B build -A x64
cmake --build build --config Release --target majonez_VST3
```

JUCE 9.0.7, sst-filters and sst-basic-blocks are fetched while configuring. `-DMAJONEZ_TESTS=ON` adds two offline
test programs (`majonez_enginetest`, `majonez_tests`).

## Licences

JUCE is used under the AGPLv3; sst-filters and sst-basic-blocks are GPLv3; the effects' third-party DSP keeps its own
licences (see `third_party`). DM Sans and DM Mono are under the SIL Open Font Licence.
