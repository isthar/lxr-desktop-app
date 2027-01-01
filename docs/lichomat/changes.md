<!--
Copyright (C) 2026 Tomasz Krzywicki
SPDX-License-Identifier: GPL-3.0-only

Licensed under the GNU General Public License version 3, with the additional
permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
the repository.
-->

# LICHOMAT, version by version

What each version of LICHOMAT changes against firmware 1.7: 0.4 to 0.15 first, then what 0.1–0.3 brought, then
the [fixed bugs of 1.7](#fixed-bugs-of-firmware-17) and [what older firmware does with the
files](#files-in-older-firmware). How to play it, with every page and setting, is in the manual in Polish
([instrukcja.md](instrukcja.md)).

This fork is **LICHOMAT**, unofficial custom firmware for the Erica Synths LXR-02. It is not made,
approved or supported by Erica Synths. It is based on the official firmware 1.7
([erica-synths/lxr-desktop-app](https://github.com/erica-synths/lxr-desktop-app) at commit `a43cd4f`)
and is aimed at groove techno: rolling percussion, swung hats over a straight kick, polymetric loops.

Version 0.4 adds atmosphere. A reverb runs after the FX slot, so the delay's echoes are
reverberated: level, size, decay, tone, predelay, modulation and freeze, on a new FX sub-page
(`lvl siz dec ton pre mod frz syn`; on the FX page SHIFT + step 15 steps from the slot's sub-page to
the reverb, then to `dck ddp djf djr`, then back). The tone goes from a dark low-pass of about 1.5 kHz
at 0, through flat at 64, to a gentle high-pass of about 400 Hz at 127. Freeze holds the tail, losing
about 0.3 dB a minute: SHIFT + step 3 in the performance mode, or NRPN 99. Rumble ducks the reverb by
one voice (`dck` picks it, `ddp` the depth). The delay can follow the tempo (`syn`, 1/16 triplet to
1/4 dotted); a time longer than the delay line is halved until it fits. A DJ filter on both outputs
(`djf`, `djr`, also on the performance page) is a low-pass to the left of the centre, flat at 63-65
and a high-pass to the right. The DJ filter, its resonance, the reverb level, freeze and decay are
reached by the menu and by NRPN 96-99 and 116; LFOs and velocity cannot target them. The other reverb
settings are menu-only. The reverb runs at half rate (decision Q34), with its early reflections and a
stereo wet signal; 0.12 computes it in about a third of the time.

Kits saved with 0.4 carry the new settings in a block after the 247 parameter bytes (a kit file
grows from 255 to 268 bytes). Firmware 1.7 loads them, ignores the block and plays the kit with its
own FX slot; a synced delay plays its free time there. A kit re-saved with 1.7 loses the block, and
0.4 then uses the defaults (reverb off, DJ filter flat). Kits from 1.7 and from 0.1-0.3 load with
those defaults too. A saved kit always stores the DJ filter flat and freeze off. `glo.cfg` stays 30
bytes.

Version 0.5 starts each voice at the sample of its event. Up to 0.4 a voice started with the next
audio block of 64 samples (1.45 ms), so a hit moved by up to a block against its time. Now the
shifts, the swing, humanize, ratchets and rolls, each track's own tempo, the MIDI notes coming in
over DIN and USB and the playing as a clock slave all land where they belong. From event to sound
there is a constant 2.9 ms (128 samples), on average 0.73 ms later than 0.4 against the MIDI out and
the clock out jack. The setting `trg` on the second sub-page of the global menu (hold SHIFT and
press step button 12; after `cko`) chooses `smp`, the new timing, or `blk`, the timing of 0.4. It is
saved in byte 9 of `glo.cfg`, which 1.7 ignores. If `trg` is switched from `smp` to `blk` while
playing, the hits already scheduled in `smp` (about 1.5 blocks, 2 ms) still start after the first
`blk` hits, so for that moment an older hit can restart a voice over its newer one.

Version 0.6 adds microtiming and groove templates. Each step has its own timing `mic`, in ticks of
1/96 of the track's step: on the step page's second screen (`flm shf mic`, after `shf`), `-84` …
`+84`, 0 on the grid. The encoder and the knob step it one tick at a time; in edit mode the top row
reads `Step` and `Micro`, and the bottom row shows the offset in ms at the current tempo and the
track's own tempo. `shf` is now the coarse view of `mic` (a unit of `shf` is 1/8 step, 12 ticks):
a v0.5 step with `shf` +2 shows `mic` +24, and a `shf` edit keeps the fine part. Each voice of a pattern
can also follow a groove template, on the third screen of the track page (select a voice, SHIFT +
the second mode button, then the encoder past `dly`): `tpl` and `amt`, 0–200 % of the template.
The templates move the sixteen 16ths of a bar, the quarters stay on the grid:

- `swg` (even swing): every second 16th 16 ticks late; at 56 % about 10 ms at 142 BPM;
- `lay` (lay back): the 16ths after each quarter 18 ticks late, the ones before it 5;
- `lyb` (lay bar): the same feel over the whole bar, each position its own value;
- `rlx` (relax bar): a relaxed bar with the "&" a little late too;
- `2bt` (two beat): beats 1 and 3 swung, beats 2 and 4 nearly straight;
- `psh` (push off): the offbeat 8ths 4 ticks early, a pushing hat;
- `drg` (drag off): the offbeat 8ths 6 ticks late, a laid-back hat.

`lay`, `lyb`, `rlx` and `2bt` are measured from reference tracks at 142–143 BPM. The step's
`mic`, its `shf` and the template add up and stop at 7/8 of a step either way; the shuffle, the
track delay and humanize come on top, as before. A step that would sound after the next step's first
hit on its track is cut by it. Recording places each note with its microtiming, less the track's
template, so the take plays back as it was played; `rqn` on the recording page (SHIFT + REC, after
`aut`) records onto the grid as 0.5 did. `rqn` is saved in byte 19 of `glo.cfg`. The template's
position restarts with the pattern, while the swing flips at each loop of a pattern of odd length, so
there the two can disagree.

Patterns saved with 0.6 carry the fine parts and the templates in a second block after 0.2's block,
only when they are used, so a pattern without them is the file of 0.5 byte for byte. 0.2–0.5 read
the first block and play each step at its coarse `shf`, the nearest 1/8 step; 1.7 plays the coarse
`shf` only and loses the tempo, humanize, delay, fine parts and templates. Files from 1.7 and from
0.2–0.5 load in 0.6 as they played there. Kits, projects, songs and `glo.cfg` keep their sizes.

Version 0.7 adds groove dynamics. Each voice of a pattern can follow a velocity template, on the
fourth screen of the track page (the encoder past `amt`, or SHIFT + the second mode button once more
from the third screen): `vtp` and `vdp`, 0–200 % of the template. A template lowers the sixteen 16ths
of a bar by a number of dB below the step's own volume; at 0 % nothing changes, at 200 % the dB
double. The four templates are measured on the hats of the reference album, and in each the offbeat
8ths are the loudest (0 or −1 dB):

- `of8` (offbeat 8th): the median of 8 tracks; the quarters 10 dB down, the 16ths between them
  13–16 dB down;
- `ful` (full 16th): two tracks of dense 16ths; the quarters 6–7 dB down, the 16ths 5–15 dB;
- `dep` (deep ghost): one track with deep ghosts; the quarters 13–15 dB down, the 16ths 11–21 dB;
- `qtr` (quarters): the quarters just below the offbeat 8ths, 5–6 dB down, the 16ths 15–20 dB.

The template scales each step once, so a step's ratchets share it, before humanize's volume (`hmv`);
it reaches the MIDI Note On velocity too, and a step of volume 0 stays silent. **A velocity changes a
voice's loudness only with that voice's `vol` (velocity → volume) on**, on the voice page's velocity
screen `dst amt vol`; the velocity modulation and MIDI out get it either way. Recording stores the
velocity as played and the template plays on top of it, so record with `vtp off`. Rolls play at their
fixed velocity, without the template.

Four own templates per project, `us1`–`us4`, hold a timing and a velocity value for each of the sixteen
positions. `sav`, on the same screen, captures the selected voice's track: in edit mode turn it to a
slot (the LCD reads `push: save`) and press the encoder; `sav` reads `---` again. It takes what steps
1–16 play: each step's `mic` and `shf` with the track's groove template at that position (up to ±84
ticks), and its volume through the track's velocity template, in dB below the loudest of those steps. A
step that is off, or past the track's length, leaves its position alone (0 ticks, 0 dB); a track with
no step on empties the slot. `tpl` and `vtp` list `us1`–`us4` after the built-in templates, so a take
recorded on one voice can play on any other. A capture is written to the card at once (`/tmp`) and so
survives switching off; a project save stores the four in `USERTPL.LCH` in the project folder, a
project load brings them back, and a new project starts with them empty. The clear page (SHIFT + COPY,
then the encoder) gains `clear [micro]?` after `autom. 2`: it sets every step of the selected track in
the shown pattern back to the grid (`shf` 0, `mic` 0), keeping its flams and templates.

Patterns saved with 0.7 carry the velocity templates in a third block of 20 bytes after the blocks of
0.2 and 0.6, only when a track's `vtp` or `vdp` is not at `off` and 100 %, so a pattern without them is
the file of 0.6 byte for byte. 0.6 plays a 0.7 pattern without its velocity templates and with a `tpl`
of `us1`–`us4` as `off`; 0.2–0.5 and 1.7 play it as they play a 0.6 pattern. The own templates live
only in `USERTPL.LCH`, which 1.7 and 0.2–0.6 never open: a project saved by them loses its own
templates. Kits, songs and `glo.cfg` keep their sizes.

Version 0.8 adds a pattern generator, for groove techno. It writes ordinary steps, so what it makes
you edit, save and play like any other pattern. It has ten parameters on three new screens of the track
page, after `vtp vdp sav`: turn the encoder on from `sav` (or SHIFT + the second mode button once more
from the fourth screen) to `typ sty den lev | var not sed und`, and on to `src shf`. `typ` picks what
the selected voice's track gets, `---` leaves the generator off:

- `hat` (hat ghosts): accents on the offbeats and quiet ghosts between them, the same in all four
  bars; styles 0–4 (0 keeps your own accents, the steps at velocity 64 or more);
- `sub` (`ghost kick` on the LCD): quiet kick-like hits on the syncopated 16ths between the kicks,
  four a bar at style 1 (`...g..G....g..G.`: soft on steps 4 and 12, accents on 7 and 15); styles 1–8. Give it a
  track with a short kick-like voice; the kick itself stays on its own track (`src`, voice 1 by
  default; hits never land on its steps);
- `prc` (percussion): a two-bar figure with ghosts before the accents, repeated in bars 3 and 4;
  styles 0–4;
- `rar` (rare hits): risers, booms and noise stutters on the phrase lines, mostly bars 8 and 16;
  styles 1–4;
- `prp` (propagate): carries the rhythm of the track `src` over to this one, shifted by `shf` steps;
  styles 1–4.

`sty` is the style of the type, `den` the density (ghosts or accents a bar, events in 16 bars; at
`sub` only style 8 uses it), `lev` the level of the ghosts below the accent (-30 … 0 dB), `var` the
change at the end of the phrase (`hat`: extra hits only in bars 5–8, or hits that play only in
bars 1–4; `sub` and `prc`: the same in bar 8 alone),
`not` shifts the note, `src` is the source track and `shf` the shift of the copy. `sed` (0–99) is
the seed: the same seed gives the same pattern, in the emulator and on the device, and turning it
browses variants; changing `den` adds or removes hits without reshuffling the others. Choosing a
`typ` loads that type's defaults into `sty den lev var not`.

While `typ` is not `---`, a change of any generator parameter of the track generates it again at
once, always 64 steps (four bars). Your edits to that track are replaced at the next change, so set
`typ` back to `---` when you want to keep them. Setting a parameter to the value it already has does
nothing, so a turn against the end of its range does not discard hand edits. The generator clears
the p-locks, flam, shift and fine timing of the steps it writes. When it writes a step below full
velocity it switches the voice's `vol` on (otherwise the ghosts would play at full volume). `und`
(push, turn to `und`, push) brings the track back from the pattern's last save; it works on the
pattern that is playing. The generator cannot be controlled over MIDI or NRPN. The settings belong to
the track, live in RAM and are not saved; the steps are.

A pattern made this way is a normal 0.7 pattern: 0.2–0.7 play it as 0.8 does. Firmware 1.7 plays the
trig conditions 1:2, 2:2, 4:4 and 1:4 that `var` and `rar` use on every pass.

Version 0.9 is for playing live. The performance mode (the second mode button) opens on a PLAY
screen, `djf ech sct scd`: the DJ filter, the send into the delay, and the scatter's type and depth,
one per knob; pressing the button again shows 1.7's `bpm rol mrp srt`. Scatter plays the steps in
another order for a while as the playhead runs on underneath, so `scd` back at `off` lands where the
pattern is: `rep` loops 8, 4, 2 or 1 steps, `rev` plays blocks backwards, `hlf` holds each step for 2
to 8 steps, `dbl` skips ahead, `gat` thins the steps down to the quarters or halves, and `rnd` shuffles
them. The lower-case types leave the kick (voice 1) alone, the upper-case ones (`Rep` … `Rnd`) take it
too; tracks with a tempo of their own are left alone. `ech` (0–127) sets how much goes into the delay
when the FX slot is the delay; the echoes already in it keep repeating, and 127 is 1.7's sound.
SHIFT + step 4 in the performance mode throws into the delay: the send is full while step 4 is held.
SHIFT + step 8 undoes it all: every track of the playing pattern goes back to its last save, the DJ
filter to flat, scatter and freeze off. The scene quantize `scn` has a page of its own in the global
menu, right after the CPU meter, and shuffle is on the global menu's first page. The PLAY values are
not saved, and 0.9 changes no file format.

Version 0.12 follows 0.9; 0.10 and 0.11 were trials that were never released. The second mode button
opens four PLAY screens, and each further press shows the next one: `djf dub voi drt`, `gst rol tri gap`,
`bpm rrt wrp mrp` and `srt`. 0.9's `ech`, `sct` and `scd` are gone. The effects work on the whole mix; at
0 an effect or a scatter knob does nothing, `djf` and `wrp` at 64:

- `djf`: the DJ filter of 0.4 with a character of its own: the further from the middle, the harder the mix
  is driven into it, with a resonance that is strongest on the way and calms down at the end;
- `dub`: a tape echo of the mix above the kick, a dotted 1/8 on the left and a straight 1/8 on the right,
  darker and dirtier with each repeat; past three quarters of the knob it feeds itself, under the mix;
- `voi`: a dark, slowly moving space behind the mix, which the kick pushes down and which swells up again
  before the next one; the mix itself stays as it is. It uses the kit's reverb, whose decay can get
  longer while `voi` is up;
- `drt`: the mix through a driven stage, with the low end kept apart;
- `wrp`: a frequency shifter; next to the middle an endless phaser, further out metal. With `dub` up,
  every repeat of the echo drifts further.

`rrt` is the rate of the held rolls (`rol` before 0.12), and a held roll now comes up in level over its
first beat. The scatter is new and has four parts, one knob each, 0–127. Each part plays in every bar,
starts with the knob's first steps and only grows:

- `gst` (ghosts): adds quiet 16ths, a hat in every beat first; from 9 soft strokes of the snare and the
  percussion one 16th before their own accents;
- `rol` (roll in): the last 16th of every beat in 1/32; from 9 a run of the snare into every one;
- `tri` (3 over 4): the percussion, then the hats, move to every third 16th;
- `gap` (gaps): every beat is eaten from its end; the backbeat goes from 73, the kick last, from 85.

The first 16th of every bar stays as it is. The parts go to the voices that can be heard: not muted, with
their fader up, with hits in the pattern and on the master tempo.

On the PLAY screens SHIFT + a step button does this:

- step 3: the reverb's freeze, as before;
- step 4, held: the throw, now into the `dub` echo, whatever its knob says;
- step 5: home at once: all effects and scatter off, their tails cut, the freeze off. `bpm`, `rrt`, `mrp` and
  `srt` stay as they are, here and in the steps below;
- step 6, held: the landing. The kick goes out and the groove tightens bar by bar; after the release the
  pattern comes back whole on the next bar line (released in a bar's last beat: one bar later), with the
  knobs home. It works while the LXR plays;
- step 7: the morph. The knobs glide home and arrive on the first bar of a four-bar phrase, at least two
  bars away; pressed again on the way, they arrive on the next bar line. A knob you turn meanwhile stays
  where you put it;
- step 8: undo: the steps and lengths of the playing pattern back to its last save, and the knobs home.
  Mutes, `tmp`, `swg` and the templates stay.

SHIFT + steps 1 and 2, the rotation, do nothing there, so that a slip does not shift a track unheard.

The track page is now the rhythm page: press the button of the voice that is already selected, and once
more to go back to its sound (SHIFT + the second mode button opens it as before). Its screens are
`clv len dst swg`, `hmt hmv dly rot`, `tpl amt tmp`, `vtp vdp sav` and the generator. `clv` picks one of 20 ready
rhythms of one bar: `4x4 ofb bck o16 gal rlb 3o4 tre cin s32 s23 r32 r23 bos shi suk gah sam dem hrd`;
`---` brings the track's own steps back, until a step is changed by hand on top of the clave. `len` cuts
the track to 1–64 steps and leaves the rhythm in place. `dst` spreads a number of hits evenly over the
length and takes the clave out. `swg`, 0–100, swings the voice (100 is a triplet); it sets the voice's
`tpl` and `amt`. `rot` turns a clave or a spread by up to 15 steps. The step buttons still set and clear
steps, on top of a clave too. What the page writes are ordinary steps, saved with the pattern. `mrp` is on
the PLAY screens only.

The guard looks after the CPU. When audio blocks come late, or the load reaches 96 %, it fades out `voi`,
then `wrp`, `drt` and `dub`, one at a time, until the rest fits, and brings each back when there has been
room for about two seconds. A lack of CPU is heard as a missing effect, not as a broken sound.

Voices, reverb and effects cost far less. In a cycle simulator a heavy kit with all effects took about
97 % of an audio block in the 0.11 trial and takes about 54 % in 0.12. On an LXR-02 the CPU page read
`CPU` 70 and `pk` 92 with `voi`, `dub`, `wrp` and `drt` at full. The kits sound as in 0.11: the voices compute
what they did there to the last bit, and the reverb differs in the last bit of a few samples.

Also fixed: a late audio block is no longer lost (one half of the buffer played on over and over, a loud
buzz), the kit's compressor limits instead of wrapping round when its make-up gain is high, and a sample
wave above 99 no longer writes past its place in the menu.

0.12 changes no file format. The effect and scatter knobs are not saved; after switching on they are home.
The new settings are in the menu only, without MIDI or NRPN. Saving a project while playing can buzz
briefly at the end, as in the original firmware.

Version 0.13 gives `voi` four kinds, puts the kick under a finger and says on the display what the buttons do.

- **Kinds of the void.** SHIFT + step 1 on the PLAY screens goes to the next one; it is also `vkd`, after `srt`.
  `room` (`rom`) is 0.12's dark space, to the last bit. `screech` (`scr`): a howl answers the hits, jumps up or
  down and slides back. `metal` (`met`): dark, out of tune, on another tone with each hit. `roar` (`roa`): the room
  torn into a growl that rises into the next kick. At the same knob each is about as loud as the room, and the mix
  itself stays as it is. A change takes about 50 ms, without a click, and the new kind's top opens in a third of
  a second. The ways home leave the kind alone; it is not
  saved, and after switching on it is `room`.
- **The kick out.** SHIFT + step 2, held: voice 1 is silent from the next 16th, all else plays on. Let go before
  the one, it is back on the one; let go in a bar's first 16th, on beat 2 (`kick on the 1`, `kick on the 2`). The mutes
  and the scenes stay as they are. While the LXR is stopped the display says `not playing`.
- **Words on the display.** While SHIFT is held on PLAY, steps 1–8 are lit, and 5 and 7 blink when a knob is away
  from home or the freeze is on. After 0.4 s the display names the keys, in turn `5home 6land / 7morph 8undo` and `1void
  2kick / 3freeze 4throw`. A press is confirmed in the top row (`home`, `undo`, `throw`, `freeze on`), and the
  morph counts its bars. A knob or the encoder brings the names back.
- PLAY and the rhythm page always open on their first screen. In 0.12 they opened on the second one when the page
  before was left on its second screen.
- **A lower CPU peak.** The 16th that starts the voices no longer prepares the next one too, the compressor and the
  RAT cost less, and the audio does not wait for the random generator. In the cycle simulator, in its
  pessimistic model with all effects up, the worst block of 29 kits fell from 93 to 78 % of the block time, by 5 to
  18 points a kit. The other kinds of `voi` cost about 1.5 points more than `room`. Kits, patterns and `room` sound as in
  0.12, bit for bit.
- An edit or a mute within 3.6 ms after a 16th now reaches the early hits (swing, humanize) of the next 16th too.

0.13 changes no file format and has no new MIDI or NRPN. It was a trial, played on one LXR-02 and not released.

Version 0.14 makes the PLAY page an instrument for what lies under the groove. The effects are on knobs, nothing of them
is behind SHIFT, and the pattern plays exactly as it is written. It has been played on one LXR-02, where `voi` sits at 20
to 30 and gets loud above that; the full checks on the device are still open.

- **Two screens, eight knobs.** `djf dub voi col`, and under the same four knobs `mov gat snd drt`. The second mode button
  opens the first and then goes between the two; its LED blinks on the second.
  - `voi`: how much bed. 0.13's `room`, 3 to 4 dB softer, there from the first steps of the knob on and with a longer tail,
    narrow at the bottom and wide over it. A chord stands in it that does not move: narrow resonances in the key of the
    kick, rung by what the groove leaves in the room. The mix itself stays as it is.
  - `col`: its colour, 64 in the middle: from a cellar whose floor rumbles alone, over the dark room, to one that is all
    air, at nearly the same loudness. It also says which sounds live in it, and how bright the echo of `dub` is.
  - `mov`: a tide of 16 bars. The top comes up to the last bars of the phrase and lets go within two from its first bar
    on, each time to another height, left and right apart from each other. The phrase counts from START, and from the bar
    in which the kick comes back after four bars or more without it.
  - `gat`: how the beat cuts the bed, never the groove. Up to the middle a pump on the beat, which goes on without the
    kick; from there to the end only the off-beat is left, and the sounds go in loops of three sixteenths. It is no volume
    knob.
  - `snd`: the chord comes forward, and four strings tuned to the kit's kick join it, far under the groove: a low tone, a
    wash into the line of eight bars, far tones, steel. Each kit has a score of its own, another one every 16 bars and the
    same way through from each START.
- **Home and back.** BAR < on PLAY has one rule. While something is heard, of the knobs or of the steps' own values, it
  takes all eight knobs, the freeze and the kit morph (`mrp`) home at once and cuts the tails. While nothing is, it
  brings back the whole setting that went home, its last turn included, and the steps: all but the filter, which stays
  open, the freeze and the morph, and nothing that was up for less than a bar. BAR > does the same as a glide to the
  next four-bar line, at least two bars away; the display counts the bars, a second press lands on the next bar line,
  and a knob you turn meanwhile stays with you. After power-up there is a quiet bed to come back to. The LED of BAR < is
  lit while there is something to take home, that of BAR > blinks on the way.
- **Without a kick** (muted, its fader down, or away for longer than its pattern has it) the bed opens, most of the way in
  the first bar and the rest by the fourth. When it is back the bed gives way at once and is as before two bars later. What
  you mute stays in it. Over a change of kit the room of the old one stays for three bars under the new groove and goes in
  two.
- **The knobs as targets.** `VOI COL SND DUB DJF` come at the end of the target lists of the LFOs, of the velocity and
  of a step; REC takes all five from the knobs, NRPN 119 to 122 turn `voi col snd dub`. A knob at 0 stays silent
  whatever an LFO or the velocity does to it. A step's own `voi`, `snd` or `dub` is heard with the knob at 0 too, until
  BAR < silences the steps as well (START, another pattern, or a hand on that knob lets them be heard again); it goes
  back to the knob with the next hit of its track, after a turn of the track at the latest, and when the track is muted,
  the sequencer stops or its clock goes away. NRPN 119 was the rate of the rolls until now.
- **LFOs of 8 and 16 bars**, `8B` and `16B` in `snc`. They always go with the sequencer's phrase, whatever `rtg` says
  and whatever moves their rate.
- **The tempo** is one step of the encoder to the left of `djf`, in the row `srt mrp rrt bpm`: push it and turn, one BPM
  a step. The encoder goes round all twelve knobs.
- **Behind SHIFT** on PLAY there are only step 8, the pattern's undo, which leaves the knobs alone now, and step 13, the
  reload of pattern and kit. The display says so while SHIFT is held.
- **Knobs that keep their word.** A knob counts as far as it was turned: 1.7 lost up to a third of a quick turn. The middle
  of `djf` holds for four steps, so that it is easy to find.
- **`dub` and the hats.** What goes into the echo passes two low-passes that follow `col`: at 64 the hats no longer fill
  the gaps between the hits with hiss, at the bright end it is what it was. The faders are before the echo, as with a
  desk's send: what goes in goes down with the loudest of them, where the echo stayed at a level of its own, and what
  rings in it stays. It is as loud as what plays: with the hats alone it comes down to them in two or three bars. While
  `djf` closes it goes on. Kits whose drive leaves a constant in the mix have as much of it as the others now.
- **Gone:** `gst rol tri gap`, `wrp`, the kinds of the void, the throw, the kick by hand, the landing, and freeze, home and
  morph on SHIFT + a step. Freeze is still `frz` on the reverb's page. Held rolls have the factory's even velocity again.
- **A held step with a knob** reads and writes the step of the voice you see, and gives back what the knobs had: 1.7 took
  the kick's step, the wrong parameter from number 128 on, and with a third parameter it cleared a place on all 64 steps
  of the kick or of drum 2.
- Turning the knobs of PLAY no longer writes the kit to the card.
- **Kits sound as on 1.7 again.** Two changes of this firmware could be heard in kits made on 1.7. The ping-pong delay
  crossed the echoes of voices in the middle since 0.6: `Pp` is 1.7's again, and the crossing one is a type of its own, `LR`,
  after it in the list. An LFO that a voice restarts went on with the audio block and not with the note since 0.5, which
  made each hit a little different: it goes with the note again. Kits saved with `Pp` on 0.6 to 0.13 sound as on 1.7 now;
  for the crossing echoes set them to `LR`.

0.14 changes the format of no file. In a kit or a pattern the new targets are numbers that older firmware plays as nothing,
and `LR`, `8B` and `16B` are values past the end of its lists.

Version 0.15 keeps the bed when everything above it changes, and gives the knobs of PLAY more way and a more even one. It
has been played on one LXR-02; the full checks on the device are still open.

- **The bed stays.** A bed that has been up for two bars stays when the pattern, the kit or the project changes while
  the sequencer runs: the same chord in the same key at about the same level, over as many changes as you make. The new
  kick ducks it, and `voi col mov gat snd` go on working on it, `snd` a little less. Nothing of the new groove goes into
  it; only a bed of something more than 10 dB softer, like an intro's hats, is filled anew, in its old key, by the whole
  groove.
  A new bed, made of what plays now, comes with BAR < twice (at once), with BAR > and, when the knobs have arrived, BAR >
  again (as a glide), or with `voi` to 0 and up again; on the page where the pattern is chosen these keys change the
  bank, so PERF first. STOP lets it ring out. A kit with a reverb of its own (`lvl` above 0) has the room to itself: of
  the old bed the key of the chord and the score of `snd` stay. In 0.14 the room of the old kit stayed for three bars.
- **`voi` goes evenly,** 1 dB for five steps. The middle of the knob is what 25 was in 0.14, and the loud end is as loud
  as it was. The same amount of bed:

  | `voi` in 0.14 | 20 | 25 | 30 | 40 | 50 | 64 | 80 | 100 | 127 |
  |---|---|---|---|---|---|---|---|---|---|
  | `voi` in 0.15 | 61 | 64 | 68 | 76 | 84 | 95 | 104 | 114 | 127 |

  A step with a `voi` of its own that was saved with 0.14 sounds softer now: the table says what to set for the old amount.
- **`mov`** goes deeper, and its tide comes down over six bars instead of two; only when the kick is back it still takes two.
- **`col`** reaches further at both ends: more weight and less else in the cellar, more air at the top.
- **`dub`** is louder from a third of the knob on, and wider the further it goes.
- **An LFO or the velocity on `voi col snd dub`** goes as far as the knob has room: up to a depth of 64 (`mod`, for
  velocity `amt`) it turns round at the end of the knob at the latest, above that it stands there longer and longer. In
  0.14 it stood there the sooner, the further the knob was from its middle, and on `djf` it still does.
- **The sounds of `snd`** are at their level from the start. In 0.14 they took the loudness of the groove from the one block
  they began in, and after BAR <, which lies on the beat, they were up to 11 dB too loud for eight bars.
- The bed that BAR < brings in after power-up is `voi` 64, `snd` 28, `mov` 40, `col` in the middle.
- From the rhythm page a select button opens that page of the same voice. In 0.14 it did nothing there.
- BAR > that lands together with another pattern also takes the values home that the last steps of the old pattern had set.
- An autosave that begins just as an audio block is asked for no longer plays the block before twice, as 1.7 does.

0.15 changes the format of no file.

It keeps everything of 0.4–0.14 but 0.9's `ech`, `sct` and `scd`, and of 0.3, which added tools for
playing live and for acid lines. In the performance mode (the second mode button) holding step 8 turns
the fill mode on, steps 9–16 recall eight mute scenes and COPY + a step stores one; the scenes are saved
with the project. Rolls go from a whole bar to 1/32, triplets included, on each track's own tempo. Drum
1–3 can slide: `sld` on the step page marks a step, and `slt` on the voice's first page sets the slide
time.

It keeps everything of 0.2, which added groove per track: a tempo of its own for each track
(polyrhythm), humanize and track delay, trig conditions and track rotation, together with the fixes
F1–F12 of firmware 1.7 found while building the emulator. And it keeps everything of 0.1, which gave
the step sequencer a new timing core and fixed the timing and MIDI problems of 1.7:

- Shuffle moves whole steps, ratchets and microshift included. MIDI clock out and the clock out jack
  stay straight.
- The master tempo is exact; 1.7 played up to 0.4 % fast.
- As a MIDI clock slave over DIN or USB no note is dropped, and Start, Stop, Continue and Song
  Position Pointer work.
- One track no longer swallows the ratchets of another, shifted notes keep their own parameter locks
  and velocity, and a note recorded slightly early no longer plays twice.
- Exactly one MIDI Note On per hit, and no hanging notes with a MIDI note override.
- A CPU meter on a new page of the global menu: hold SHIFT and press step button 12 until it
  appears, right after the page with the clock in and clock out PPQ.

Kits, patterns, projects, songs and global settings saved with 1.7 load unchanged. The start-up
screen shows `LICHOMAT` and `v0.15 unofficial`. The main changes of 0.1 are listed in its
[release notes](release-notes-v0.1.md), and every change against 1.7 in section 2 of the
[stage 1 report](reports/stage1-report.md). Each version has its release notes
(in Polish): [0.2](release-notes-v0.2.md), [0.3](release-notes-v0.3.md), [0.4](release-notes-v0.4.md),
[0.5](release-notes-v0.5.md), [0.6](release-notes-v0.6.md), [0.7](release-notes-v0.7.md),
[0.8](release-notes-v0.8.md), [0.9](release-notes-v0.9.md), [0.12](release-notes-v0.12.md),
[0.14](release-notes-v0.14.md) and [0.15](release-notes-v0.15.md).

## The official firmware 1.8

LICHOMAT is built on the official firmware 1.7. Erica Synths released 1.8 on 14 December 2026. Most of what it repairs
was repaired here already, see the next section. Not in LICHOMAT 0.15:

- **Saving a project can overwrite another kit.** It writes the sound that plays into the kit slot last shown under LOAD
  or SAVE, even if that kit was only looked at, and the kit in the slot is lost. Save your kit to its own slot first.
- **Voice 1 can play without its filter `drv`** when a kit comes with its pattern or at power-on, as in 1.7. A kit
  loaded with LOAD has it.
- **A new project** shows 120 BPM and the other settings of a new one, but the tempo, the clock and the MIDI channels of
  the old one go on until each is turned.
- **After switching on,** the old pattern can come back with the kit of the new one, when the power went off while
  playing or just after STOP.
- **The steadier knobs of 1.8:** a longer reading of each, and single wrong readings left out.
- A track length of 16 that an old file holds as 0 is shown as 0, and the pattern does not wait for that track.

1.8 changes no file format: its source loads and saves the files as 1.7 does.

## Fixed bugs of firmware 1.7

In 0.15: an autosave that began just as an audio block was asked for played the block before twice.

In 0.14:

- A pattern saved to another slot was played and shown, but what a knob wrote into its steps went to the pattern it was
  saved from, when the sequencer was stopped or the pattern ended while the page was still open.
- The display could show a wrong character, such as `*` or a small letter in a name in capitals, until the page was
  opened again: a page was drawn while the last one was still on its way to the display. A character goes out whole
  now, and only from a finished page.
- With the song page open, the end of a pattern under the screensaver could fill the display with garbage until the
  LXR was switched off, or stop everything: no key answered and the last 3 ms of sound went round as a tone.
- The text of a card error stayed when a card that could not be read was put in while playing. Under the screensaver
  it could come out as garbage, and with it all that followed.
- The first key, knob or turn of the encoder after the screensaver took effect up to half a second late.
- A kit that was loaded changed which NRPN MIDI had selected: from a controller that sends the number once and then only
  values, the next one went to something else. A kit has a number of its own now. And an NRPN that was recorded went into
  the steps as its value alone, which then turned whatever had been selected last; a step gets the parameter now.

In 0.12:

- A late audio block was lost and one half of the buffer played the same 1.45 ms over and over, a buzz over
  everything. No block is lost now.
- The compressor in the FX slot wrapped the signal round to the other side at a high make-up gain (a crackle). It
  limits now.
- A sample above number 99 as an oscillator's wave wrote one byte too many in the menu.
- A step pressed with SHIFT, or on another page, no longer toggles its hit on release. A step released on another
  page ends its roll and its automation.

In 0.6:

- Long names in edit mode wrote past the LCD's top row; they have at most 8 characters now, such as `Slide tm`,
  `SceneChg`, `DJ filtr`, `Trig tmg` (E4.10).
- The PWM oscillator read its saw table one past the row; only the highest row changes, from 14,080 Hz (E4.11).
- The ping-pong delay did not alternate the echoes of centred voices (E7.8). That is how 1.7 sounds, and since 0.14 `Pp`
  is so again; the one that alternates is `LR`.
- After a start from an empty card an LFO's `dst` with `voi` 0 offered only `off` and one target of another voice;
  now it has voice 1's targets (E4.13).
- A menu parameter set by NRPN beyond its list of names showed garbage, such as the roll from NRPN 119 = 14; now the
  first name of the list (E4.13).
- A broken USB MIDI message with a data byte of 128 or more wrote past the CC table; it is dropped now (E4.13).
- The reverb's DC offset (1.7's input filter) left a constant shift after the tail, which grew in freeze (E7.7).

In 0.1 and 0.2:

- Shuffle moved only the first hit of a ratchet, and MIDI clock out jumped with it. The tempo ran up to 0.4 % fast.
- Notes of one track swallowed another's ratchets. A shifted note took the p-locks and the velocity of the step next
  to it.
- Every note went out on MIDI twice, some without a Note Off. A note recorded just before its step played twice.
- As a slave: a tempo without fractions, notes lost on the swing, no Song Position Pointer. Damaged DIN messages,
  garbage and lost messages on USB MIDI out, a reset on the jack that got lost.
- Loading a kit and Bank Select wrote a byte into the pattern; Bank Select 64–127 could hang the LXR. Saving a project
  again changed the name of kit 0.
- Ping-pong switched on while playing wrote outside its memory. Pitch EG slope 127 took the tone away.
- The filters of the hat, cymbal and snare could run away and fall silent until power-off. That was seen in our own build
  of the source of 1.7; its test for it is there, and the official file may well have kept it.
- Smaller ones: the song page after a stop at position 255, p-locks and notes written into the next track (SHIFT + a
  select button, NRPN 121), a step without SHIFT in the global menu that changed the lengths of the tracks, morph
  without a card, garbage on the Euclid page.

## Files in older firmware

What older firmware does with files saved by 0.7. All of it loads them without errors. 0.8, 0.9 and 0.12 to 0.15 change
no file format, so the table holds for them too.

| File of 0.7 | 1.7 and 0.1 | 0.2–0.5 | 0.6 |
|---|---|---|---|
| Pattern, timing | coarse `shf` only; `tmp`, humanize, `dly`, `mic` and the templates are lost | `tmp`, humanize and `dly` stay; a step plays at its coarse `shf` (the nearest 1/8, a tie goes up); no templates | all but the own templates: `tpl` `us1`–`us4` plays as `off` |
| Pattern, velocity templates (0.7) | lost | lost | block 3 is skipped: lost |
| Trig conditions | play in every loop, as `prb` 100 | 0.2–0.5 know them | known |
| Slide | the step plays without the slide, on its note; with a condition as `prb` 100 | 0.2 as 1.7; 0.3–0.5 play it | known |
| Project, scenes | skipped | 0.2 skips them; 0.3–0.5 know them | known |
| Project, own templates (0.7) | `USERTPL.LCH` is ignored; a project save deletes it | as 1.7 | as 1.7 |
| Kit, the effects of 0.4 | the FX slot without reverb and DJ filter; `syn` plays the free time of `tim`/`rng` | 0.2–0.3 as 1.7; 0.4–0.5 know them | known |
| `glo.cfg` | `trg`, `rqn` and `scn` are skipped | `rqn` is skipped; 0.3–0.5 know `scn`, 0.5 knows `trg` | known |

- Do not touch `prb` there on steps with a condition or `sld`: the older editor sets it to 100 or less and takes the
  slide mark off.
- A save in older firmware loses what it does not know. A pattern comes back from 1.7 with its coarse `shf` only, from
  0.5 with that and the block of 0.2; one saved again in 0.6 loses block 3, and `tpl` `us1`–`us4` comes back as `off`.
  A project comes back from 1.7 without scenes, and from 1.7 and 0.2–0.6 without `USERTPL.LCH`, because their save
  empties the project folder first. A kit from 1.7 and 0.1–0.3 has its reverb off. `slt` survives a save in 1.7.
- Sizes: a pattern without `mic` and templates is the file of 0.5 byte for byte (3,697 B), with them it has 3,941 B. A
  pattern in which a track's `vtp` or `vdp` is not `off` and 100 has 20 B more (3,717 or 3,961 B). `USERTPL.LCH` has
  134 B and is there only when a template is not empty. Kits, songs and `glo.cfg` (30 B) are as in 0.5.
- Files from 1.7 play in LICHOMAT as in 1.7: `x1`, humanize and `dly` 0, `mic` equal to the file's `shf`, `tpl` `off`
  with `amt` 100, `vtp` `off` with `vdp` 100, reverb off, `trg` `smp`, `rqn` `off`. Files from 0.2–0.6 play as they did
  there; a project without `USERTPL.LCH` has empty own templates.
- The steps the generator writes are ordinary ones: 0.2–0.7 play them the same, 1.7 plays its conditions (`2:2`, `1:2`,
  `4:4`, `1:4`) in every loop.
- The rhythms of 0.12 are ordinary steps too, and `swg` is a `tpl` with its `amt`: 0.6–0.9 play them the same, 1.7 and
  0.1–0.5 play the steps without that swing.
