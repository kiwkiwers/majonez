# majonez

A swarm synthesizer (VST3, Windows), for personal use. Every note you play is a swarm of up to 48 nodes moving inside a
Boundary; an Observer you drag around decides which nodes the field reaches. Each node is a wavetable oscillator with
its own fm, network coupling, fold and filter.

- **Sound**: 18-shape band-limited wavetable, fm, network (fm / ring / drive between neighbours), an anti-aliased
  folder and a filter per node: low / band / high pass and notch (svf, ladder, ob-xd, diode, from
  [sst-filters](https://github.com/surge-synthesizer/sst-filters)), comb and formant, with noise, key tracking and
  cutoff steps (notes or the scale). An anchor oscillator, impact, tempo sync, seed lock.
- **Each node its own**: tune (in semitones, on the scale if you like), detune, doppler (pitch bends as a node moves to
  or from the Observer), level and pan, plus width for the swarm.
- **The node lane** (the nodes page, or under the field in the compact layout): any per-node control across all 48
  nodes. Draw what each node adds (a ramp, a scatter, one node pulled away; on tune, a chord from one key), or how
  much of the knob's modulation reaches each node.
- **Motion**: paths (orbit, figure 8, spiral, swing, wander), orbit direction, scatter, gravity towards the Observer,
  repel, strobe (stop-frame motion). The trigger ring can wait for the song's grid (1/8, 1/16, triplets, dotted);
  each hit is about as loud as a note, and rings on through the filter (a comb plucks).
- **Modulation**: 30 sources (swarm, shapes, playing, controllers), among them drift (smooth random per node), a
  16-step sequencer (one for all, per note, or per node a step apart), an envelope follower and two MIDI CCs of your
  choice. Every link has a range with two ends and its own response curve (shapes or drawn). Drag a source onto any
  knob.
- **Effects**: a main chain of six and two sends of three, from świeżo: ambient reverb,
  springs, tape, chorus, stereo tool, IR loader, compressor (clean or butter), drive, delay, BAGNO, PRZYJĄŁEM ODBIÓR,
  JURAND KOSMOS ECHO, GOŃ, KORALE, and rain (from deszcz).
- Two layouts (settings): full, or compact like Nodes (seven main controls, each opening its own row).
- MPE, poly / mono / legato with glide, 46 presets, undo / redo, A / B, MIDI learn, quality setting.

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
