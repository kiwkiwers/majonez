# majonez

A swarm synthesizer (VST3, Windows), for personal use. Every note you play is a swarm of up to 48 nodes moving inside a
Boundary; an Observer you drag around decides which nodes the field reaches. Each node is a wavetable oscillator, a
recording of yours, or both, with its own fm, network coupling, fold and filter.

- **Wavetables**: 14 tables, band-limited per octave. *classic* is the first majonez's 18 shapes (unchanged);
  *basic, pulse width, hard sync, vowels, brightness, odd / even, organ, fm, fold, glass, digital, spectra* and
  *harmonics* morph smoothly through 32 frames each (hard sync through 128). Or load your own (the timbre section's
  load button, or drop a file on the right of the window): a Serum wavetable, any file of 2048-sample frames, a single
  cycle, or any sound at all (majonez finds its pitch and slices up to 32 cycles, lined up, out of it; a sound without
  a pitch is cut into looped windows). Your table is kept with the sound: in the session and in presets you save.
- **The second table** (the timbre section): another wavetable, any of majonez's, your library's or a file, for some of the
  nodes. *reads second* says how many: each node goes over at its own point along the bar, so half way up the two play side
  by side, about as loud as each alone. Draw it across the nodes or link it, and the swarm itself picks who reads which.
- **Samples** (the sample section; *load…*, or drop a file on the left of the window): a recording of your own, up to a
  minute, summed to mono (the swarm makes the width). majonez hears which note it is and tunes it to your keys, finds
  where the sound begins and ends, and gives a held one a loop (a loop saved in the file is kept). *blend* says how much
  of each node is the recording and how much the wave; draw it on the node lane and some nodes play one, some the
  other. Both go through the same fm, network, fold, filter and envelopes. Played as:
  - **keys**: every node plays it at its own pitch, from its start; *stagger* starts them a little apart, like players
    in a section. With hits on, each hit plays it from the start; poly legato carries on in the middle of it.
  - **grains**: short overlapping slices, each node from its own spot (*by place*: across the field, left the beginning,
    right the end, so the Observer picks which part you hear). *speed* moves through it whatever the pitch: 100% as
    recorded, 0 held still, below 0 backwards. On a recording with a note, slices join in step, so a held note stays whole.
  - **partials**: its strongest overtones, one a node, each as loud and as bent as in the recording at every moment.
    Spread, detune, fold, the lane and the Observer then work on the recording's own harmonics; time and pitch are apart.
  *edit…* opens it big, over the field, with the keys still in reach: drag start, end and the loop (the ends land on
  crossings, the loop end where it joins its start; alt: anywhere), zoom with the wheel, see the seam as it sounds, step
  through the files in its folder. Tune it by hand with *recorded note*, *tune* and *fine* (right-click to type A3 or
  0.512 s); *find its note* and *find a loop* set them again. *follows keys* down to 0 plays it the same on every key.
  *loop*: round, back and forth, or while held (let go and it plays to its end), with a crossfade. The recording is kept
  with the sound, packed (FLAC, 16 bit), in the session and in presets you save.
- **The table library**: put your wavetable folders in `Documents\majonez\Tables` (or choose another folder) and the
  *tables…* button opens a browser: majonez's own tables, your favourites and majonez's picks, then categories by what
  the tables sound like (basic shapes, vintage synths, soft & evolving, voices & choirs, keys & mallets, plucked, bowed
  strings, brass & winds, bells & metal, talking & robots, digital, fm & bright, modular & motion, spectral & strange,
  growls & harsh, noise & glitch, one shots). majonez knows the Echo Sound Works tables (Core and Modular, 440 of them,
  55 picked as the ones that suit a swarm best); any others are listed by their folder. A picture of each, search,
  a star for favourites; choosing one plays it at once (up / down for the next, left / right for the next category).
  Tables keep all their frames (up to 256); a table of a few key frames gets the frames in between morphed; the analog
  single cycles become three morphing tables (*vintage saws, squares, triangles & sines*: a node's position picks a
  synth). A big table is kept with the sound, packed.
- **Fm**: every overtone is bent alike, less on high notes and high ratios, so the knob goes from glassy to metallic
  without turning to noise. *soft* smooths the wave before it is bent, up to a pure tone (bells, glass, electric pianos),
  as loud as it was; it can be drawn node by node. *fm fade*: a note starts with all its fm and settles, or the fm comes in;
  with hits, each hit starts it. The timbre picture shows the wave they make. Sounds from before with fm in them keep the
  first fm (right-click the fm knob to switch; it moves to where it bends as deep).
- **The network** links each node to its nearest neighbour, and nodes change partners as they fly. *fm*: bent by the
  neighbour's plain tone, clear up to the top. *ring* multiplies it by that tone, and *drive* pushes the two into each other,
  both about as loud all the way up. *pull*: as two
  nodes come close they fall into tune, a detuned swarm onto the note, a free spread onto clean intervals (whole-number
  ratios), and into step, so they sound as one; as they part they let go. The amount is how far it reaches, all the way up
  the whole swarm; the field shows the bonds. Sounds from before keep the first network fm,
  ring and drive (right-click network to switch).
- **Sound**: an anti-aliased folder and a filter per node: low / band / high pass and notch (svf, ladder, ob-xd, diode, from
  [sst-filters](https://github.com/surge-synthesizer/sst-filters)), comb and formant, with noise, key tracking and
  cutoff steps (notes or the scale). An anchor oscillator, impact, seed lock (in the play section).
- **Clean and even**: where fm or fold would make overtones the sample rate can't hold (they come back as notes that
  aren't there), those nodes run two or four times faster inside, their table softened to what fits; gentle settings and
  low notes cost nothing extra. Nodes at one pitch add up or cancel by where each starts in its cycle: a new note picks
  those places so every harmonic has its usual strength, and slowly corrects what drift does to its level, so the same
  key comes out equally loud each time and the beating stays.
- **The filter's own envelope** (in the filter section): how far the filter opens (or, below 0, closes) as a note
  starts, in octaves, less when you play softly, with its attack, decay, sustain and release. With hits on, each hit
  opens its own node's filter; the cutoff's lane says how much of it each node takes.
- **Each node its own**: tune (in semitones, on the scale if you like), detune, doppler (pitch bends as a node moves to
  or from the Observer), spring (a new note, a hit or a bounce off the Boundary knocks its pitch off, and it wobbles back at
  its own pace; harder playing knocks further), level and pan, plus width for the swarm. Spread has two ranges, up and down: at 0 down, the
  nodes that would go down stay on the note, so the swarm only rises.
- **Refract**: nodes split in two, as light does. The twin slides out of its node, circles it (*distance*, *turn*) and is
  heard from where it is; the field shows them. *splits*: near the Observer (whole far away, split as they come into its
  reach) or everywhere. How far each is split can be drawn on the lane and linked. Five kinds: *pool*, the twin is one pure
  overtone of its node that flares up and turns into others as it goes round (*overtones*: about where they ring); *stones*, it
  sings a clean interval above (*crystal* none, *water* a fourth, *glass* a fifth, *diamond* an octave and a minor third; on the
  scale with that snap); *soap*, no twin but a slow *sweep* through the node's overtones, the whole swarm nearly together;
  *prism*, the high half of the sound leaves the low half (*cut*: where, in overtones above the note); *mirrors*, a trail of
  soft copies from C5 up, each later and further out, flickering like stars with *twinkle* up. Only split nodes cost
  anything, at most about what the node itself does.
- **Snap**: *free*, *intervals* (the nodes land on the intervals you pick from the note: harmonic, the default, is
  octaves and the fifth over the octave, as before; or octaves, fifths, a major or minor chord, or any you click in the
  voices picture) or *scale* (any scale, or your own). The voices picture is a keyboard: one octave for a scale (its
  notes lit, the root ringed; click a key and a named scale becomes your own, starting from its notes), two octaves up
  from your note for intervals. A dot on a key for each node sounding there.
- **Steps** (right-click the bar): tune on whole semitones, the fm ratio on simple ratios (1, 1.5, 2, 3...), position on
  whole frames; the knob, its links and the lane alike.
- **The node lane** (under the field): any per-node control across all 48 nodes, each bar in its node's colour. Draw what each node adds (a ramp, a scatter, one node pulled away; on tune, a chord from one key), or how
  much of the knob's modulation reaches each node. *bigger* opens it in the keyboard's row; shift-drag sets one node
  finely, and its value shows while you set it.
- **Motion**: paths (orbit, figure 8, spiral, swing, wander), orbit direction, scatter, gravity towards the Observer,
  repel, strobe (stop-frame motion).
- **The Observer moves on its own** (*moves*): wander, orbit round where you put it, follow the swarm, keep away from
  it, follow your playing (right for high notes, up for hard ones), hunt (one node after another) or **your path**: drag
  in the field to draw a loop and it goes round it (drag the ring in its middle to move the loop), at its *pace* (in
  time: a lap a step of the grid). A *beam* makes it hear one way only, pointing where it heads (still: at the swarm)
  or sweeping round in time.
- **The Boundary**: shape, size and spin, or none (*boundary: off*): the nodes roam the whole field and bounce off its
  edges, their paths stretched to fill it. Its walls can be the hits: a node sounds as it bounces off them, and a
  turning triangle, square or star knocks the swarm in rhythm.
- **Node attack and release** (the envelope section): how each node fades in as the Observer comes to hear it and out
  as it leaves (with hits: each hit's own rise and ring), without touching the note's envelope.
- **Node length** (beside them): *held*, a node sounds as long as the note; turned down, each dies away in its own time, from
  20 s to 50 ms, the high ones sooner, as on strings and bells, and each a little by its own luck. With hits, each hit starts
  it over. The anchor stays under it all.
- **Node start**: the nodes come in one after another, the last one 10 ms to 10 s after the note: a strum, or a slow bloom. Each
  has the note's own attack, decay, filter envelope and recording from there. *first in*: the low ones, the high ones, those
  near the Observer, those far from it, by chance, or as drawn on the node lane. Let go early, and the rest never come in.
- **Sees** (the rhythm section): all the time, or the Observer takes in the swarm once a step (1 bar to 1/32, with the
  grid's feel and swing) and holds it till the next: the nodes come and go on the beat, by their attack and release.
- **Hits** (the rhythm section): off, the walls, or the **rhythm lanes**: four rows
  of up to 16 steps (drawn, or Euclidean with hits and a turn), each with a chance and ratchets per step, each playing a
  band of the swarm (all, or the nearest, near, far or farthest quarter from the Observer). *lanes…* opens them in the
  keyboard's row; they show as rings round the Observer. Each hit is about as loud as a note, and rings on through the
  filter (a comb plucks).
- **In time** (the top bar): everything that moves follows the song's grid: motion, spin, the Observer's pace, the
  LFOs, the sequencer, and hits wait for the next step. Each of those controls then picks a division instead of a
  speed; right-click one to keep it free. The arrow beside it holds the feel (straight, triplets, dotted), swing (it
  moves the lanes, the sequencer and hits) and where hits land. Sounds from before keep their timing (their own syncs
  become in time).
- **Modulation**: 33 sources (swarm, shapes, playing, controllers), among them rush (how fast each node comes at the
  Observer or flies from it: what the doppler hears, for any knob), flight (how fast it goes), drift (smooth random per node), a
  16-step sequencer (one for all, per note, or per node a step apart), an envelope follower and two MIDI CCs of your
  choice. Every link has a range with two ends and its own response curve (shapes or drawn). Drag a source onto any
  knob, the effects' knobs too: there a per-note source follows the newest note, a per-node one the whole swarm (its
  mean or its centre), and the envelopes and hits the loudest voice. Clicking a source opens its editor in the keyboard's
  row, so the screen above stays in view. Double-click any control to reset it; on the node lane, double-click a bar
  to reset that node, or the lane's name to reset them all.
- **Effects**: a main chain of six and two sends of three, from świeżo: ambient reverb,
  springs, tape, chorus, stereo tool, IR loader, compressor (clean or butter), drive, delay, BAGNO, PRZYJĄŁEM ODBIÓR,
  JURAND KOSMOS ECHO, GOŃ, KORALE, WYMIAR D (after the Dimension D), a four-band EQ, lo-fi (sample rate, bits,
  glitter), a ring modulator (its carrier can follow the note) and a glitch pitch shifter, rain (from deszcz) and
  **sala**: the room the swarm flies through. Nodes near the Observer sound close and dry, far ones darker, later and
  deeper in the room (depth, air); held notes open into it the longer you hold them, so quick notes stay clear (bloom).
  In the main chain it hears every node's distance; 6 presets (one of them, *kwiat*, only blooms).
  Each send can listen **by place** (its switch on the effects page): it hears the nodes near its marker in the field
  (drag it), each as much as it is close, so one corner of the swarm goes to the delay and another to the reverb.
  Rain falls on the octaves you pick (two down, one down, the note, one up, two up: any of them).
  Each effect's picture shows what it is doing to the sound now, from what goes in and comes out of it: BAGNO its
  random steps, the wobble they make and its gate; PRZYJĄŁEM ODBIÓR its receiver and how well it locks; GOŃ its delay
  as the sequence steps it, and the echoes; the compressor what it turns down; reverbs, IRs, sala and the delay how
  long they ring; the phaser, distance and lo-fi what they do to each frequency; the ring modulator and glitch shifter
  the frequencies in and out; the stereo tool left against right; drive where the sound hits its curve.
  The chain is drawn plainly. Right-click an effect for its presets, copy, paste, duplicate, move to another chain,
  replace, reset or remove (or select it and use Delete, Ctrl+C, Ctrl+V, Ctrl+D).
- **Effect presets**: every effect has its own presets, with a bar on its panel (previous, the list, next, save):
  173 factory presets from świeżo plus 7 for rain, and yours, saved to `Documents\majonez\Effect Presets` (świeżo's
  preset files load too). A star marks a preset you have changed.
- **One calm screen**: the field is the big thing, the node lane under it; ten sections on the right (voices,
  timbre, sample, filter, envelope, field, motion, refract, rhythm, play), one line each with its main value, one open at a time (click
  it again to close it) with its picture and its values as bars; a bar that does nothing in the present setting is not
  shown. The sources live in a row under them, moving; the keys under that; one line at the
  bottom says what you are pointing at.
- **Colour says what things are**: a node's hue is the note it plays (on the circle of fifths, so a chord's notes sit
  close and a clash stands apart), or its voice, or its level ("colour by" on the field); its brightness is how much
  you hear it; white is a hit. Every control wears its section's colour; a source's colour shows on everything it moves
  (a band on the bar from where it can take it to where it can bring it, a dot where it is now, a tick per node), and
  pointing at a source lights up all it moves. The keys you hold wear their notes' colours, and a node under the pointer
  shows its card (its note and cents, how much the Observer hears it, its cutoff and its frame).
- **The keyboard** shows all 88 keys, A0 to C8, and can be hidden in the settings (the window gets shorter).
- **Settings that stay with you**, in every project: the keyboard shown or hidden, the window size, "colour by", the
  folders you load tables and samples from, and drawing: *steady* (the default, drawn by the processor, which survives Ableton being
  minimised) or *graphics card*. They live in `%APPDATA%\majonez\majonez.settings`.
- **Envelope with hits on**: attack fades the note in, sustain is how much the nodes sound between hits, and release
  ends the note; each hit rises and rings by the node attack and release.
- **Rytmikon** (in the rhythm section, after Henry Cowell): every note pulses at its own rate, the chord's pitch ratios
  as rhythm. The lowest note held keeps the beat (1/1 to 1/16 of the song); a fifth pulses three against two, a major
  chord four, five and six. *pure* ratios meet again on the beat, *real* ones drift apart and back; octaves fold or
  double. The pulse is also a source (per note), so it can open a filter instead of gating the sound.
- **Poly legato** (after świeżo): chords, and each new note takes over from the nearest one held (or just let go)
  without a new attack, gliding from its pitch or bending toward it, over a crossfade; the swarm carries over, so the
  nodes stay where they were. 24 presets (majonez's own for synths and pads, and the SIPS legato script's). Glide can
  also be only between notes that overlap (fingered portamento).
- **One swarm for the whole chord** (*swarm: shared* in the play section): the notes of a chord fly as one swarm, and
  a later note joins it where it is (its impact kicks the lot).
- **The play section**: poly, mono, legato or poly legato, the voices, glide (and whether only between notes that
  overlap), one swarm each or one for all, seed lock; in poly legato its style, time, crossfade and window, and
  *legato…* for its presets and finer controls.
- **A plain init**: one node, a saw, the filter open, nothing moving the sound. *save as init* makes the sound you have
  your init (and every new majonez starts with it); *plain init* forgets it.
- MPE, poly / mono / legato / poly legato with glide, 56 presets (matched in loudness), undo / redo, A / B, MIDI learn, quality setting.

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
The table library only lists and reads tables you keep on your own computer; none are part of majonez. The Echo Sound
Works tables are free from echosoundworks.com (royalty free); majonez only knows their names.
