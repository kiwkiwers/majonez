# majonez

A swarm synthesizer (VST3, Windows), for personal use. Every note you play is a swarm of up to 48 nodes moving inside a
Boundary; an Observer you drag around decides which nodes the field reaches. Each node is a wavetable oscillator with
its own fm, network coupling, fold and filter.

- **Sound**: 18-shape band-limited wavetable, fm, network (fm / ring / drive between neighbours), an anti-aliased
  folder and a filter per node (svf, ladder, ob-xd, diode, from [sst-filters](https://github.com/surge-synthesizer/sst-filters)),
  an anchor oscillator, trigger mode, impact, tempo sync, seed lock.
- **Modulation**: 24 sources (swarm, shapes, playing, controllers). Every link has a range with two ends and its own
  response curve (shapes or drawn). Drag a source onto any knob.
- **Effects**: a main chain of six and two sends of three, from świeżo: ambient reverb,
  springs, tape, chorus, stereo tool, IR loader, compressor (clean or butter), drive, delay, BAGNO, PRZYJĄŁEM ODBIÓR,
  JURAND KOSMOS ECHO, GOŃ, KORALE, and rain (from deszcz).
- MPE, poly / mono / legato with glide, presets, undo / redo, A / B, MIDI learn, quality setting.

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
