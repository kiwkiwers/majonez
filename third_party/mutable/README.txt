Third-party code: the DSP of Emilie Gillet's Beads (texture synthesizer) and Rings (resonator), and the parts of stmlib
they use.

Source: https://github.com/pichenettes/eurorack (commit f4cfa7697095a28d292bff758beb51deb49b5a86, beads/ and rings/)
        https://github.com/pichenettes/stmlib   (commit d18def816c51d1da0c108236928b2bbd25c17481)
Licence: MIT (see the header of every file, and LICENSE below). Copyright Emilie Gillet.

Only the DSP is used (beads/dsp, beads/resources). The hardware layer (drivers, UI, CV reading, settings) is not;
the parts of it that shape the sound (the pot laws, the input gain control, the order things happen in) are
re-implemented in src/KoraleFX.cpp, which says where each piece comes from.
Compiled with TEST defined (the portable versions of the few ARM instructions stmlib uses).
Changes to these files, marked [świeżo.]: beads/dsp/processor.h/.cc count the grain triggers (num_triggers()), for the
panel's display; beads/dsp/delay_line.h keeps GCC's bitfield layout under MinGW (gcc_struct), so the 12-bit items stay
three bytes (MinGW's default, the Microsoft layout, makes them four and they overflow the buffer);
beads/dsp/delay_controller.cc (2.13) keeps a clocked slice at least one sample long and the slice count at least one
(seeds a few samples apart divided by zero). The sound is untouched.

In świeżo. this is the effect KORALE. Per the authors' guidelines for derivative works, it does not carry the
names "Mutable Instruments" or "Beads".

Rings (2.11): rings/resources.*, rings/dsp (part, resonator, string, fm_voice, plucker, note_filter, limiter, follower, the
reverb and fx engine), unchanged. Not used: the hardware layer, the onset detector and strummer, the "Disastrous Peace"
string synth. In świeżo. this is the lane engine "Strings" (src/StringsEngine.*); per the authors' guidelines it does not
carry the names "Mutable Instruments" or "Rings".
