# LICHOMAT 0.1–0.15: hardware checklist (H1–H13, U1–U45, U50–U70, X4, optional X1–X3)

These are the checks of spec §13.2, written out as procedures for the LXR-02. Only the owner can run
them, on the real device; nothing here is ever marked as passed by an agent. Record every result in
the [run sheet](#run-sheet) at the end and report it back (a message, or the tracker).

The spec is `docs/superpowers/specs/2026-10-23-timing-core-design.md`, the decisions beyond it are in
`docs/superpowers/specs/2026-10-24-timing-core-implementation-notes.md` (N1–N21), and every change
against fw 1.7 is listed in section 2 of `docs/lichomat/reports/stage1-report.md`.

## Before you start

**Back up the SD card.** Copy the whole card to the computer. LICHOMAT 0.1 reads and writes the
same files as 1.7 (no format changes; 0.2 adds a block to the pattern files, see below), but it is
unofficial firmware.

**LICHOMAT 0.2.** For 0.2 install `LXR_V2_LICHOMAT_0.2.img` (its SHA-256 goes into the run sheet
when CI builds it); H1 then shows `v0.2 unofficial`. Run U4–U14 on it; the 0.1 checks need not be
repeated unless a check below says so (U7 repeats H1 and H2). U4–U9 are the device checks of the
emulator spec (`docs/superpowers/specs/2026-10-27-emulator-design.md` §12.4) for its firmware
changes F1–F12, which 0.2 ships; U10–U14 check the features of 0.2 (plan
`docs/superpowers/plans/2026-10-29-v0.2-polyrhythm-groove.md`). 0.2 writes a 34-byte block with the
track settings at the end of every pattern file (`.PAT` and `tmp.pat`); 1.7 and 0.1 ignore it.
Back up the card before you install 0.2, too. U8 compares sounds with 0.1: record them on 0.1
before you install 0.2.

**LICHOMAT 0.3.** For 0.3 install `LXR_V2_LICHOMAT_0.3.img` (its SHA-256 goes into the run sheet
when CI builds it); H1 then shows `v0.3 unofficial`. Run U15–U19 on it (plan
`docs/superpowers/plans/2026-10-30-v0.3-performance-acid.md`); 0.3 keeps everything of 0.2, so the
0.2 checks need not be repeated. 0.3 writes a 14-byte block with the mute scenes after the name in
each project's `prj.nfo`, keeps the slide flag in bit 7 of a step's probability byte and the slide
time in three kit bytes that 1.7 does not use; 1.7 and 0.2 ignore all three. Back up the card
before you install 0.3, too. 0.3 holds all of 0.1 and 0.2, so one session on 0.3 can run every check;
a proposed order, with H12 first, is in `docs/lichomat/test-session-v0.3.md` (Polish).

**LICHOMAT 0.4.** The whole of 0.4 is built (plan
`docs/superpowers/plans/2026-10-31-v0.4-atmosphere.md`, branch `v0.4`): a reverb after the FX slot with freeze, rumble (the reverb ducked by a chosen
voice), the tempo-synced delay and the DJ filter, and a 13-byte block after the parameters of every
kit file (`.SND` 255 → 268 B, and `tmp.snd`) that holds the new kit settings; 1.7 ignores the block,
and a kit saved by 1.7 loses it (U25). 0.4 is not released yet: there is no
`LXR_V2_LICHOMAT_0.4.img` to install, and its SHA-256 goes into the run sheet when CI builds the
release commit; H1 will then show `v0.4 unofficial`. **The reverb's rate waits for H12:** half rate, or
lean if H12 step 3's `pk` is above 63.28 (plan D41, tracker Q34). Run H12 on 0.3 first. A local
build for each outcome is ready in `build/images/po-H12/` (tracker E7.9), so U20 can follow H12 at
once on the file `pk` picks; CI builds the release file from the matching branch afterwards.
Test 0.4 (U21–U26) only on the build whose rate H12 and U20 have fixed. 0.4 keeps everything of
0.3. Back up the card before you install 0.4, too. `tools/demo_v04.sh` on branch `v0.4` renders the
synced delay, DJ filter sweeps, the reverb, freeze, rumble and the four kit recipes in the emulator
(`build/demo/v04-*.wav`), to compare by ear.

**LICHOMAT 0.5.** The whole of 0.5 is built (plan
`docs/superpowers/plans/2026-10-31-v0.5-sample-accurate.md`, spec
`docs/superpowers/specs/2026-10-31-sample-accurate-triggering.md`, branch `v0.5`): each voice starts
at the sample of its event, a constant 128 samples (2.90 ms) after it, where 0.4 started it with the
next audio block, 64 to 128 samples after it. The new global setting `trg` chooses `smp`, the new
timing and the default, or `blk`, the timing of 0.4. It is saved in byte 9 of `GLO.CFG`, which 1.7
writes as 0 and never reads; no file changes its size or format. 0.5 is built on 0.4 and is not
released yet: 0.4's remaining work (the reverb's rate after H12 and U20, and its release) is merged
into 0.5 first. So there is no `LXR_V2_LICHOMAT_0.5.img` to install yet; its SHA-256 goes into the
run sheet when CI builds the release commit, and H1 will then show `v0.5 unofficial`. Run U27–U32
on that file. 0.5 keeps everything of 0.4, so the 0.4 checks need not be repeated. U27–U29 read
onsets at sample level with the click of `docs/lichomat/kit-recipes-v0.5.md`. Back up the card
before you install 0.5, too. `tools/demo_v05.sh` on branch `v0.5` renders 0.4's demos in both
settings and two grooves in both (in the worktree `build/wt-v05`: `build/demo-v05/v05-*.wav`), to
compare by ear.

**LICHOMAT 0.6.** The whole of 0.6 is built (plan
`docs/superpowers/plans/2026-11-02-v0.6-microtiming-groove.md`, spec
`docs/superpowers/specs/2026-11-02-v0.6-microtiming-groove.md`, branch `v0.6`): each step has its own
timing `mic` in ticks, 1/96 of the track's step (1.30 ms at 120 BPM), each voice of a pattern can
follow one of seven groove templates with an amount (`tpl amt`), and live recording keeps the played
offset in the step's `mic` unless the new global setting `rqn` is `on`. Patterns that use `mic` or a
template get a 244-byte block after 0.2's block in their pattern file (`.PAT` and `tmp.pat`); 1.7 and
0.2–0.5 ignore it, and a pattern without them is 0.5's file byte for byte. `rqn` is saved in byte 19
of `GLO.CFG`, which 1.7 writes as 0 and never reads. 0.6 is built on 0.5 and is not released yet: it
follows 0.5's release, and what 0.5 still takes in before it (0.4's reverb rate) is merged into 0.6
first. So there is no `LXR_V2_LICHOMAT_0.6.img` to install yet; its SHA-256 goes into the run sheet
when CI builds the release commit, and H1 will then show `v0.6 unofficial`. Run U33–U37 on that
file. 0.6 keeps everything of 0.5, so the 0.5 checks need not be repeated. U33–U35 read onsets at
sample level with U27's setup. Back up the card before you install 0.6, too. `tools/demo_v06.sh` on
branch `v0.6` renders a closed hat with each template and a recorded take (in the worktree
`build/wt-v06`: `build/demo/v06-*.wav`), to compare by ear; `docs/lichomat/groove-recipes-v0.6.md`
(Polish) suggests which template goes on which track.

**LICHOMAT 0.7.** The whole of 0.7 is built (plan
`docs/superpowers/plans/2026-11-04-v0.7-groove-dynamics.md`, draft
`docs/superpowers/specs/2026-11-04-v0.7-draft.md`, branch `v0.7`): each voice of a pattern can follow
a velocity template (`vtp`, four templates measured on the reference album's hats, with a depth `vdp`
of 0–200 %), each project holds four own templates `us1`–`us4`, captured from a track as it plays
(`sav`; timing and velocity together, played through `tpl` and `vtp`), and the clear page sets a
track's microtiming back to the grid (`clear [micro]?`). **A velocity changes a voice's loudness only
with that voice's `vol` (velocity → volume) switch on** (see "Where things are on the LXR"); MIDI out
and the velocity modulation get it either way. A pattern with a velocity template gets a 20-byte third
block in its pattern file (`.PAT` and `tmp.pat`), and a project with own templates the file
`USERTPL.LCH` in its folder; 1.7 and 0.2–0.6 ignore both. A pattern whose tracks all have `vtp` `off`
and `vdp` 100 is 0.6's file byte for byte, and a project saved by 1.7 or 0.2–0.6 loses `USERTPL.LCH`.
0.7 is built on 0.6 and is not released yet: it follows 0.6's release. So there is no
`LXR_V2_LICHOMAT_0.7.img` to install yet; its SHA-256 goes into the run sheet when CI builds the
release commit, and H1 will then show `v0.7 unofficial`. Run U38–U41 on that file, in a session after
0.6's (U39 and U40 start from U35's setup, U41 from U37's). 0.7 keeps everything of 0.6, so the 0.6
checks need not be repeated.
U38 and U39 read levels and onsets at sample level with U27's setup. Back up the card before you
install 0.7, too. `tools/demo_v07.sh` on branch `v0.7` renders a closed hat with each velocity
template and a depth sweep (in the worktree `build/wt-v07`: `build/demo/v07-*.wav`), to compare by
ear.

**LICHOMAT 0.8.** The whole of 0.8 is built (plan
`docs/superpowers/plans/2026-11-11-v0.8-groove-generator.md`, spec
`docs/superpowers/specs/2026-11-11-groove-generator-design.md`, branch `v0.8`): a pattern generator on
the track page that writes ordinary steps into the selected voice's track of the shown pattern: hat
ghosts (`hat`), ghost kicks (`sub`), percussion figures (`prc`), rare hits (`rar`) and a copy of another
track's rhythm (`prp`). It has ten settings, `typ sty den lev var not sed und src shf`, kept in RAM per
track and never saved. **0.8 changes no file format:** what the generator wrote is steps, saved in the
pattern file as any steps, and 0.2–0.7 play it the same; fw 1.7 plays its conditional steps (`2:2`,
`1:2`, `4:4`, `1:4`) on every pass. Setting a parameter to the value it already has does nothing, so
hand edits stay; the generator cannot be controlled over MIDI or NRPN. When a generator writes a step
below velocity 127 it switches the voice's `vol` (velocity → volume) on, so save the kit too. 0.8 is
built on 0.7 and is not released yet: it follows 0.7's release. So there is no
`LXR_V2_LICHOMAT_0.8.img` to install yet; its SHA-256 goes into the run sheet when CI builds the
release commit, and H1 will then show `v0.8 unofficial`. Run U42–U45 on that file, in a session after
0.7's. 0.8 keeps everything of 0.7, so the 0.7 checks need not be repeated. **U42–U45 need no DAW and
no computer** except to copy the update file to the SD card: every step is done on the LXR and read on
its LEDs, its display and by ear. Back up the card before you install 0.8, too. `python3
tools/gen/gen.py hat` (and `sub`, `prc`, `rar`, `prp`; `--help` lists the settings) prints what a
setting should write, as a grid of 4 bars, if you want to compare; no step needs it.

**LICHOMAT 0.9.** Built on 0.8, for playing live (branch `v0.9-perform`): the performance mode opens on a
PLAY screen `djf ech sct scd` (the DJ filter, the send into the delay, the scatter's type and depth),
SHIFT + step 4 throws into the delay while step 4 is held, and SHIFT + step 8 undoes it all. **0.9 changes
no file format** and saves none of the four PLAY values. U46–U49 were written for it; 0.12 replaces that
screen and those checks (see "U46–U49" below). 0.9 keeps everything of 0.8.

**LICHOMAT 0.12.** Follows 0.9 (0.10 and 0.11 were trials, never released), and is the first version with a
ready-made file, `LXR_V2_LICHOMAT_0.12.img`, in the GitHub release `v0.12`; H1 then shows `v0.12
unofficial`. New: the PLAY screens `djf dub voi drt`, `gst rol tri gap`, `bpm rrt wrp mrp` and `srt`,
SHIFT + steps 3–8 on them, the rhythm page, and a guard that takes an effect away when the CPU runs short. **0.12
changes no file format** and does not save the effect and scatter knobs. Run U50–U56 on it, **on a project
of your own**, with the LXR alone. On 31 December 2026 the owner installed it on one LXR-02 and played it;
what is confirmed by that stands in the run sheet, the rest is open. The checks before U50 name the screens
of their own version; where 0.12 moved something, "Where things are on the LXR" says so.

**LICHOMAT 0.13.** 0.12 with four kinds of `voi`, the kick out by hand, words on the display and a lower CPU peak.
Install `LXR_V2_LICHOMAT_0.13.img`; H1 then shows `v0.13 unofficial`. **0.13 changes no file format** and does not
save the kind. On 31 December 2026 the owner played it on one LXR-02; it was a trial and is not released. What the owner
said is in the run sheet, and 0.14 is the answer: the kinds, the kick by hand and the scatter are gone.

**LICHOMAT 0.14.** PLAY is two screens for the bed under the groove, `djf dub voi col` and `mov gat snd drt`; BAR < and
BAR > take them home and back; the display's wrong letters are fixed, and the ping-pong delay and the LFOs of kits made on
1.7 sound as there again. Install `LXR_V2_LICHOMAT_0.14.img`; H1 then shows `v0.14 unofficial`. **0.14 changes no file
format.** Run U62–U67 on it, on a project of your own. It takes the place of U50–U61, except U55 (the rhythm page) and U56.
On 1 January 2027 the owner played it on one LXR-02 and had it released; what the owner said is in the run sheet. The
steps of U62–U67 were not reported one by one, so they stay open.

**LICHOMAT 0.15.** 0.14 with a bed that stays over another pattern, kit or project, and with more even knobs on PLAY: the
middle of `voi` is what 25 was. Install `LXR_V2_LICHOMAT_0.15.img`; H1 then shows `v0.15 unofficial`. **0.15 changes no file
format.** Run U68–U70 on it first, on a project of your own, then what is open of U62–U67: U68 takes the place of step 3
of U65, and U70 has the figures for step 3 of U62. On 1 January 2027 the owner played it on one LXR-02 and had it
released; what the owner said is in the run sheet. The steps of U68–U70 were not reported one by one, so they stay open.

**What you need**

- The LXR-02, its SD card and a card reader.
- The update files of the [run sheet](#run-sheet): `LXR_V2_LICHOMAT_0.1.img`,
  `LXR_V2_LICHOMAT_0.2.img` and `LXR_V2_LICHOMAT_0.3.img` (LICHOMAT; 0.4, 0.5, 0.6, 0.7 and 0.8 once CI
  builds their release commits), and `LXR_V2_V1.7.img` (official 1.7, for H13, U12, U14, U16, U18,
  U25, U32, U36, U45 and for comparisons).
- A computer with a DAW that can record the LXR's audio output and send and receive MIDI over USB
  (and over DIN through a MIDI interface). U42–U45 do not need it.
- A MIDI monitor that shows time stamps, for example MIDI Monitor on macOS. Watch the LXR's MIDI
  out on DIN, through the MIDI interface: H5, H6, H8, H9, H10 and H11 are written for it. X4 checks
  the LXR's USB MIDI out.
- For H6: a MIDI clock master on DIN (the DAW through a MIDI interface, or a hardware sequencer).
- For H11: a synth on the LXR's DIN MIDI out, with its MIDI thru (or a MIDI thru box) on to the MIDI
  interface. Without a synth the monitor alone will do: a Note On without its Note Off is a hanging
  note.
- For H7, U2 (step 3), X4 and the optional step 8 of U3: SendMIDI, a command-line tool that sends
  MIDI messages to a port.
- For H10: a MIDI keyboard (or any other MIDI note source) on the LXR's MIDI in.
- For the optional X1–X3: a clock source for the clock in jack at 4 and 24 PPQ that can swing, a
  gate source for the reset input that can give a square wave or a burst of short triggers at 100 Hz
  or faster, and a scope or a clocked module on the clock out jack.

**Installing an update file** (as for any update; also in README.md)

1. Check the file first: `shasum -a 256 <file>` must print the SHA-256 in the run sheet (a local
   build in `build/release/` is a different file); if it does not, do not use it and report it. Copy the `.img`
   file to the top folder of the card without renaming it (the updater installs only files whose
   name starts with `LXR` and ends with `.img`). Delete every other `LXR*.img` file there: the
   updater installs the first one it finds.
2. Switch the LXR off, put the card in, hold down the encoder button and switch the LXR on. Keep
   holding the button until `LXR Updater` appears.
3. The display shows `Checking Firmware...`, then `Loading Firmware` with a percentage, then
   `Update OK!`, and the LXR restarts by itself.

If an update fails, switch off and install again; the updater itself is never changed. If LICHOMAT
misbehaves badly, go back to 1.7 with H13 and report what happened.

**Where things are on the LXR**

- Global menu: hold SHIFT and press step button 12. Each further SHIFT + step 12 moves on, in this
  order: the first sub-page (`bpm` BPM, `shu` shuffle, `ch` MIDI channel, `ssv` screensaver), its
  second screen (`mtx` MIDI transmit filter, `mrx` receive filter, `mrt` routing, `flw` follow), the
  second sub-page (`kcm` kit autoload, `Aut` or `off`; `cki` clock in PPQ; `cko` clock out PPQ;
  from 0.5 `trg`, see below), **the new CPU page**, and back to the first sub-page. Coming from the second screen of another
  page, the menu opens on the MIDI filter screen, so the CPU page is one press sooner.
- MIDI filters: `mtx` and `mrx` show the messages they pass: `N` notes, `R` realtime (clock, Start,
  Stop, Continue; received, also Song Position Pointer and MTC), `C` control changes, `P` Program
  Change, `all` for all four (the default). The checks need `mtx` with N and R (`RN`, `CRN`, `PRN`
  or `all`).
- Sync mode: the global menu's BPM value. Below 2 it shows `MID` (1: MIDI clock, DIN and USB) or
  `EXT` (0: clock in jack). 2 and above is the internal tempo.
- Step timing: in step mode select a step; its page shows velocity, note and probability, and its
  second screen flam (ratchet: `off`, `x2`, `x3`, `x4`, `x6`, `x8`) and shift (`-7`…`+7`, in 1/8
  of a step).
- Microtiming (0.6, `mic`): the step page's second screen reads `flm shf mic`; knob 3 sets `mic`, the
  step's own offset in ticks of 1/96 of the track's step, `-84`…`+84`, 0 on the grid. The knob and
  the encoder step it one tick per move. In edit mode the top row reads `Step` and `Micro`, and the
  bottom row shows the ticks and, to their left, the offset in ms at the current BPM and the track's
  tempo (+18 at 120 BPM: `23.4ms`). `shf` is now the coarse view of `mic`: one `shf` unit is 12 ticks,
  a `shf` edit keeps the fine part (and stops `mic` at ±84), and a `mic` edit sets `shf` to the
  nearest unit (+19 shows `shf` +2). A step from 0.5 with `shf` +2 shows `mic` +24. Turning the
  encoder past `mic` reaches the p-lock sub-page, as it passed `shf` before. Like the step's other
  values, `mic` belongs to the shown pattern and is saved with it.
- A voice's MIDI channel and note (the note override) are on the second screen of its MIX sub-page
  (select button 8).
- Shuffle belongs to the pattern: selecting a pattern loads the shuffle saved with it, and a value
  set in the global menu lasts until the next pattern change unless you save the pattern. Set the
  shuffle a check asks for after selecting its pattern. A pattern change also discards a pattern's
  unsaved edits: save a pattern before you select another one.
- Track length: lengths are saved with the pattern, and a pattern runs as long as its longest track
  (H7 step 2 makes one with 64 steps). Unless a check says otherwise, all tracks are 16 steps long:
  SHIFT + step 14 twice shows `Last Step All`; with the first bar shown (both page LEDs off), step 16
  sets every track to 16 steps.
- The track page (0.2): select a voice, hold SHIFT and press the second mode button. This opens the
  Euklid page (the pattern generator), `LEN stp rot mrp>`. Turn the encoder four slots to the
  right, past `mrp`, to its second screen, `tmp hmt hmv dly`: `tmp` the track tempo (`1/4`, `1/3`,
  `1/2`, `2/3`, `3/4`, ` x1`, `4/3`, `3/2`, ` x2`, ` x3`, ` x4`), `hmt` the humanize time (0–8
  ms), `hmv` the humanize volume (0–25 %), `dly` the track delay (−15 … +30 ms). The four knobs or
  the encoder push edit them. They belong to the selected voice (a voice button on the page selects
  another) in the shown pattern and are saved with it; like the pattern's other edits, a pattern
  change discards them unless you save the pattern first. A new pattern has ` x1` and 0 everywhere.
  From 0.6 the encoder turned on past `dly` reaches a third screen, `tpl amt` (knobs 1 and 2): `tpl`
  the groove template, `off swg lay lyb rlx 2bt psh drg` (edit mode shows the long names `even
  swing`, `lay back`, `lay bar`, `relax bar`, `two beat`, `push off`, `drag off`), and `amt` its
  amount, `0`…`200` %. A new pattern and a pattern from 0.5 have `off` and 100. The template moves
  the sixteen 16ths of each bar; the quarters stay on the grid in every template.
  From 0.7 `tpl` goes on past `drg` to the own templates `us1`–`us4` (edit mode: `user 1` …
  `user 4`), and the encoder turned on past `amt` (or SHIFT + the second mode button pressed four
  times) reaches a fourth screen, `vtp vdp sav` (knobs 1–3): `vtp` the velocity template, `off of8 ful
  dep qtr us1 us2 us3 us4` (edit mode: `offbeat 8th`, `full 16th`, `deep ghost`, `quarters`, `user 1`
  … `user 4`), `vdp` its depth, `0`…`200` %, and `sav`, `---` or `us1`…`us4`, which captures the track
  into an own template. A new pattern and a pattern from 0.6 have `vtp` `off` and `vdp` 100. To
  capture, turn the encoder to `sav`, press it (edit mode), turn it to a slot (the bottom row reads
  `push: save` and the slot) and press it again: steps 1–16 of the selected voice in the shown pattern,
  as they play (with the track's `tpl` and `vtp`), go into that slot, the card gets `USERTPL.LCH` in
  its working folder `/tmp`, and `sav` reads `---` again. A click on a dark screen (the screensaver)
  only wakes the screen. The own templates belong to the project: a project save stores them, a
  project load brings its own back, a new project starts with them empty.
  **From 0.12** this is the rhythm page, and in voice mode a press of the voice button that is already
  selected opens it too (once more: back to the sound). Its screens 1–4 are `clv len dst swg`, `hmt hmv dly
  rot`, `tpl amt tmp` and `vtp vdp sav`; the generator stays on screens 5–7. `stp` is now `dst` (hits spread
  evenly over `len`, 1–64), `mrp` is on the PLAY screens only.
- The pattern generator (0.8): three more screens on the track page, after `vtp vdp sav` (`sav`'s scroll
  marker is `*` now, since a screen follows). Turn the encoder on past `sav`, or press SHIFT + the second
  mode button: from another page the first press opens the page on `len stp rot mrp`, and the fifth,
  sixth and seventh show `typ sty den lev` (knobs 1–4), `var not sed und` (knobs 1–4) and `src shf`
  (knobs 1–2); the eighth press is back on the first screen, which the page opens on again after you
  leave it. The settings belong to the selected voice (a voice button on the page selects another).
  `typ`: `---` (the generator is off for this track), `hat`, `sub`, `prc`, `rar`, `prp`; in edit mode the
  bottom row names it: `hat ghosts`, `ghost kick`, `percussion`, `rare hits`, `propagate`. `sty` 0–8,
  `den` 0–16, `lev` −30…0 dB, `var` −4…+4, `not` −24…+24 semitones, `sed` 0–99, `src` the source track
  1–7, `shf` −8…+8 steps; `var`, `not` and `shf` show their sign (` +1`, `  0`, ` -3`). Choosing a `typ`
  loads its type's values into `sty den lev var not` (`sed`, `src` and `shf` stay): `hat` 1 7 −15 +1 0,
  `sub` 1 3 −8 0 0, `prc` 1 3 −13 +1 0, `rar` 1 2 0 0 0, `prp` 1 4 −15 0 0. As long as `typ` is not `---`
  every change of a parameter writes the track again, at once: 64 steps (4 bars) in the shown pattern,
  with the steps, their velocities and conditions of the settings; p-locks, flam, shift and fine of the
  steps it writes are cleared, the steps it does not write are off. Setting a parameter to the value it
  already has (a knob or the encoder at the end of its range) does nothing: no regeneration, so hand edits
  stay. The settings are kept per track, not per pattern, in RAM only: they are not saved, a power-off
  sets every `typ` to `---`, and after a pattern change the screens still show the track's last settings.
  `und` puts the track back as it was at the last save or load of the pattern: only from edit mode
  (turn the encoder onto `und`, push, turn one click so that the bottom row reads `push: undo`, push), and
  only on the pattern that plays (else the bottom row reads `not playing`); afterwards `und` is `---`,
  edit mode ends, `typ` stays and so does a `vol` the generator switched on. The generator cannot be
  controlled over MIDI or NRPN. A step written below velocity 127 switches the voice's `vol` on (both
  hats share one switch); the kit is not saved by itself.
- Velocity → volume (`vol`, a kit setting of 1.7): select button 3 opens a voice's modulation
  sub-page, and `dst amt vol` is its second screen for voices 1–4 and its first screen for voice 5
  and the hats. With `vol` `on` a step's velocity sets the voice's loudness; with `off` the voice
  plays every hit at the same level, and the velocity reaches only the velocity modulation (`dst`,
  `amt`) and MIDI out. Velocity templates (0.7) need it on to be heard. Not to be confused with `vol`,
  the voice's volume, on the MIX sub-page (select button 8).
- Clearing a track's microtiming (0.7): hold SHIFT and press COPY, the clear page (it opens on
  `clear [kit]?`, or on the target used last); turn the encoder to the last target, `clear [micro]?`
  (after `clear [autom. 2]`), press the encoder, then release SHIFT (releasing SHIFT first cancels).
  Every step (all 64) of the selected voice in the shown pattern gets `shf` 0 and `mic` 0; its flams
  and templates stay.
- Trig conditions (0.2): on the step page `prb` goes on past 100: 101–115 show `1:2 2:2 1:3 2:3
  3:3 1:4 2:4 3:4 4:4 Fil !Fl 1st !1s Pre !Pr`.
- Rotation (0.2): SHIFT + step 1 moves every step of the selected voice in the shown pattern one
  step earlier, SHIFT + step 2 one step later, within the track's length.
- The performance mode (0.3): press the second mode button without SHIFT (the first mode button
  goes back to voice mode). There the voice buttons mute and unmute the voices, steps 1–7 held roll
  voices 1–7, **step 8 held is the fill mode**, **steps 9–16 recall mute scenes 1–8**, and holding
  COPY while pressing step 9–16 stores the current mutes as scene 1–8. The display shows the
  performance page: `rol` (the roll rate) on its first screen, `scn` on its second screen, after
  `shu`. **From 0.9** the page opens on the PLAY screen `djf ech sct scd`, the second press shows `bpm
  rol mrp srt`, `scn` is on a page of its own after the CPU page of the global menu (the fifth SHIFT +
  step 12), `shu` only on the global menu's first page and `djr` only on the FX page.
  **From 0.12** it has four PLAY screens, one per press: `djf dub voi drt`, `gst rol tri gap`, `bpm rrt wrp
  mrp` and `srt`; the roll rate is `rrt`, and `rol` is a scatter knob. A held roll comes up in level over
  its first beat.
- PLAY (0.12): `djf` the DJ filter (64 off), `dub` the echo of the whole mix, `voi` the dark space behind
  it, `drt` the driven stage, `wrp` the frequency shifter (64 off), and the scatter in four parts: `gst`
  ghosts, `rol` roll in, `tri` 3 over 4, `gap` gaps; 0 is off for all but `djf` and `wrp`. SHIFT + a step
  button: 3 freeze, 4 held the throw into the echo, 5 home at once, 6 held the landing, 7 the morph home, 8
  the undo. "Home" is off for `djf dub voi drt`, `gst rol tri gap` and `wrp`; `bpm rrt mrp srt` stay as they
  are. SHIFT + steps 1 and 2 (the rotation) do nothing there. **In 0.13 only** SHIFT + step 1 is the next kind of
  `voi` (also `vkd`, after `srt`: `rom scr met roa`), SHIFT + step 2 held the kick out, SHIFT alone the help.
- PLAY (from 0.14): screen 1 `djf dub voi col`, screen 2 `mov gat snd drt` (the second mode button's LED blinks), the
  second mode button goes between them. `voi` how much bed, `col` its colour (64 the middle), `mov` its movement over 16
  bars, `gat` how the beat cuts it, `snd` soft sounds in it. BAR < all eight home at once, once more: back; BAR > the same as a
  glide to a line of four bars. SHIFT + step 8 the undo of the pattern, SHIFT + step 13 the reload. One step of the
  encoder to the left of `djf`: `srt mrp rrt bpm`. No scatter, no `wrp`, no throw, landing or freeze on the steps; the freeze
  is `frz` on the reverb's sub-page. A held roll has 1.7's even level again.
- PLAY (0.9 only): `djf` the DJ filter; `ech` 0–127, the send into the delay (only when the FX slot's `typ` is
  `del`, and only for voices with MIX `out` `FX`; 127 is 1.7's sound, echoes already in the delay keep
  repeating); `sct` the scatter type, `rep rev hlf dbl gat rnd` (the kick left alone) then `Rep Rev Hlf
  Dbl Gat Rnd` (the kick too), its long name in edit mode; `scd` `off`, 1–4. Scatter plays the steps of
  every track in another order while the playhead runs on underneath; tracks with their own `tmp` are
  left alone. In the performance mode SHIFT + step 4 held is the throw (the send at 127, step 4's LED on,
  until step 4 is released) and SHIFT + step 8 the undo (every track of the playing pattern back to its
  last save or load, `djf` 64, `scd` `off`, the freeze off).
- Roll rates (0.3, `rol`), from slow to fast: `One` (one hit per press), `1/1` (a hit per bar),
  `1/2`, `1/3`, `1/4`, `1/6`, `1/8`, `12`, `16`, `24`, `32`; `1/3`, `1/6`, `12` and `24` are
  triplets. A roll runs on its track's own step, so with `tmp` set it follows that tempo.
- `scn` (0.3, a global setting): `bar`, a recalled scene applies at the next bar of the master
  track (every 16 master steps), or `stp`, at the next master step. When stopped a scene applies
  at once.
- Slide (0.3): the step page has `sld` (`off`/`on`) after `prb`, before its second screen. Drum 1–3
  (voices 1–3) have `slt`, the slide time (0–127, × 4 ms), on the second screen of their oscillator
  page (select button 1). `slt` belongs to the kit.
- The FX page (0.4): SHIFT + step 15 opens it on the sub-page of the FX type, as in 1.7 (knob 1
  `typ`; with `del`, the delay, knob 4 is the delay type, `Del` or `Pp`, from 0.14 also `LR`, and the second screen is
  `tim rng ton fbk`). Each further SHIFT + step 15 moves on: the reverb sub-page, `lvl siz dec ton`
  and on its second screen `pre mod frz syn`; then `dck ddp djf djr`; then back to the FX type's
  sub-page. A select button leaves the FX page for voice mode.
- Delay sync (0.4, `syn`, a kit setting): `off`, `16t`, `16`, `8t`, `16d`, `8`, `4t`, `8d`, `4`,
  `4d` (t triplet, d dotted). With `off` the delay plays its own time (`tim`, `rng`); with a note
  value `tim` and `rng` have no effect. A time longer than the delay line is halved until it fits
  (the line holds 741 ms, 370 ms for `Pp`).
- The DJ filter (0.4): `djf` and `djr` (its resonance) are knobs 3 and 4 of the performance page's
  second screen, after `shu scn`, and also on the FX page's `dck ddp djf djr`. `djf` 0–62 is a
  low-pass that closes towards 0, 63–65 is flat, 66–127 a high-pass that opens towards 127. It
  filters stereo outputs 1 and 2, after the FX bus. NRPN 96 sets `djf` and NRPN 97 `djr`. A kit load
  keeps `djf` where it is (a kit save stores it as 64); `djr` belongs to the kit.
- Trigger timing (0.5, `trg`, a global setting): knob 4 of the global menu's second sub-page, after
  `kcm cki cko`. `smp` (the default) starts each voice at the sample of its event, a constant 128
  samples (2.90 ms) after it; `blk` starts it at the beginning of the next audio block, as 0.4 did.
  It is saved with the global settings (the save page's global type, as in 1.7), in byte 9 of
  `GLO.CFG`. A switch while playing takes effect at the next hit.
- Record quantize (0.6, `rqn`, a global setting): SHIFT + REC opens the recording page, `trk rqn` (`trk` is 1.7's automation track).
  `rqn` `off` (the default) records each note with its played offset into the step's `mic`, measured
  from where the step plays (the grid with the swing, the template and `dly`); `on` records onto the
  grid and leaves the step's timing as it was, as 0.5 did. It is saved with the global settings, in
  byte 19 of `GLO.CFG`, which 1.7 writes as 0 and never reads.

**Measuring times in a recording.** Record the LXR's main output at 48 kHz (H7 step 6 at 44.1
kHz). Find a hit's onset by zooming in on the waveform (or with the DAW's transient detection), and
measure from a reference hit.
One audio block of the LXR is 64 samples at 44.14 kHz, 1.45 ms: in fw 1.7 and in LICHOMAT a voice
starts at the beginning of the block after its event is due, so ±1.5 ms around the expected time is
on time. At 120 BPM a step (a 16th) is 125 ms, and 1/96 of a step (a tick) is 1.30 ms.
From 0.5 on, with `trg smp`, a voice starts a constant 128 samples (2.90 ms) after its event, within
one sample; with `trg blk` as before. U27–U29 therefore read onsets at sample level (see their
setup).

## H1: start-up screen

1. Install `LXR_V2_LICHOMAT_0.1.img`.
2. Watch the display while the LXR starts after `Update OK!`, and once more after switching it off
   and on.

**Expected:** for about a second line 1 shows `LICHOMAT` and line 2 `v0.1 unofficial`; then the
normal screen. Nothing says `Sonic Potions` or `LXR2 Drums`.

**Record:** both lines as shown; anything unexpected during the update.

## H2: files from 1.7

Use the card with your own projects saved by fw 1.7.

1. Switch on with LICHOMAT. The LXR loads the global settings and the last used project, as 1.7
   does.
2. Play a few patterns of that project, switch patterns while it plays, and check that the kits sound
   as before (exceptions under Expected; the kit of a pattern loads on the pattern change when kit
   autoload is on).
3. Load another project and play it.
4. Play a song in song mode: hold SHIFT and press START.

**Expected:** no `glo.cfg error` at start-up; the global settings are the ones you set in 1.7 (MIDI
channels, filters, sync mode); every pattern, kit, song and project loads and plays as in 1.7, with
these exceptions. Swing and ratchets may sound different where both are used together: that is D1,
see H4. A kit whose Drum 1–3 or snare has a pitch EG slope of 127 (or 0 with the pitch EG decay at
127) keeps the tone that 1.7 took away. An oscillator waveform of 6 or more, set by MIDI and saved
in a kit, is silent where 1.7 played other voices' sound or noise (B9, B10; U3 steps 7 and 8).

**Record:** project names used; any file that fails to load or sounds different (and how).

## H3: straight timing and exact tempo

1. LXR: internal sync, BPM **137**, shuffle 0. A pattern with all tracks 16 steps long and one short
   sound (e.g. the closed hat, short decay) on all 16 steps, nothing else.
2. DAW: tempo 137 BPM, record the LXR for at least 35 s while it plays (press START after the
   recording runs; hit 257 comes 28.03 s after hit 1).
3. Move the recording so that the first hit sits exactly on a bar line.
4. Measure the onset of hit 257 (16 bars later; the first hit is hit 1) against its grid line, and
   look at the hits in between.

**Expected:**
- Hit 257 is 28.029 s after hit 1 and lies on its grid line within ±5 ms: ±1.5 ms for the audio
  block, up to 2.8 ms for the difference between the clocks of the LXR and the audio interface (two
  ±50 ppm crystals differ by up to 100 ppm, 2.8 ms over 28 s), and some room for reading the onsets.
  fw 1.7 plays 137 BPM as 137.29 BPM, so with 1.7 hit 257 comes about 59 ms early (D3).
- Consecutive hits are 109.5 ms apart within ±1.5 ms (spread of one audio block). Against the DAW's
  grid the hits drift evenly from hit 1 to hit 257, so a hit can be off its grid line by up to
  1.5 ms plus the drift at that hit, which grows evenly to its value at hit 257. Put differently,
  every hit lies within ±1.5 ms of the straight line from hit 1 to hit 257.

**Record:** offset of hit 257 in ms; the shortest and the longest interval between consecutive hits.

## H4: shuffle with ratchets and shift

1. LXR: internal sync, BPM 120, shuffle **64** (first sub-page of the global menu).
2. Pattern:
   - voice 1 (kick): steps 1 and 9;
   - voice 6 (closed hat): all 16 steps;
   - voice 4 (snare): step 2 with flam `x4`;
   - voice 2: step 4 with shift `+3`.
3. Record the LXR in the DAW and measure from the kick on step 1.

**Expected** (shuffle 64 is a swing of 32 ticks, 41.7 ms; steps 2, 4, 6 … are the swung ones):
- hats on odd steps at 0, 250, 500 … ms; on even steps 41.7 ms late: 166.7, 416.7 … ms;
- the four snare hits at 166.7, 197.9, 229.2 and 260.4 ms: the whole ratchet moves with the swing and
  stays evenly spaced (31.25 ms). fw 1.7 played the first two together at about 167 ms and the other
  two at their unswung times, about 187.5 and 218.8 ms (D1);
- voice 2 at 463.5 ms (375 + 41.7 swing + 46.9 shift); fw 1.7 played it unswung, at about 421.9 ms;
- the kick on step 9 at 1000.0 ms: the straight steps do not move;
- each time within ±1.5 ms.

**Record:** the measured times of the four snare hits, of voice 2 and of the step 9 kick.

## H5: MIDI clock out with shuffle

1. LXR: internal sync, BPM 120, shuffle **127**, the pattern of H4 running (it has at most two voices
   on one step).
2. MIDI out of the LXR (DIN, through the interface) to the MIDI monitor and to a device or DAW that
   follows MIDI clock and shows the tempo it receives.
3. Watch for a minute; then stop the LXR and watch again.
4. Song end. A song of two entries, pattern A then pattern B (any two patterns with a few notes),
   with the song end after them (no loop). Hold SHIFT and press START, and let the song play to its
   end. Then hold SHIFT and press START once.

**Expected:**
- The receiving device shows a steady 120 BPM, without wobble. With fw 1.7 at these settings
  (120 BPM, shuffle 127) the clock intervals range from well under a millisecond (clocks back to
  back) to 104 ms (D1; 0.1 to 58 ms at 130 BPM and shuffle 64).
- In the MIDI monitor, on DIN through the MIDI interface, the clock (F8) intervals are 20.8 ms, nearly
  all within ±2 ms, and never below 15 or above 27 ms. A Note On that the LXR sends at the time of a
  clock goes out before that clock and delays it by about 1 ms on DIN (3 bytes at 31250 baud): with
  the H4 pattern the intervals at the LXR's output are 18.4 to 23.7 ms; a pattern with all seven
  voices on one step spreads them to about 13.6 to 28.5 ms, which is no fault.
- While stopped the clock keeps running, as in 1.7. START sends Start (FA) followed by a clock.
- 4: after B the LXR stops by itself, the monitor shows Stop (FC), and the START LED goes out. The
  one SHIFT + START starts the song at once (Start, FA): A plays once, then B, then it stops again.
  fw 1.7 sent no Stop at the song end, and its START button still counted the song as running. So
  its first press only stopped it (FC), and the second played A twice.

**Record:** the tempo the device shows; the smallest and largest F8 interval in the monitor; for 4,
what the monitor showed at the song end, how many presses the restart took, and the patterns played.

## H6: MIDI clock slave over DIN

H7 step 6 also sends clock pairs to DIN MIDI in: that run is N21's check of joined clocks under H6.

1. LXR: BPM set to `MID`; MIDI receive filter (`mrx`) with R, for example `all` (the default). The
   master's clock goes to the LXR's DIN MIDI in. The LXR's DIN MIDI out goes to the MIDI monitor,
   with MIDI routing (thru) off. The master's clock reaches the LXR on DIN only: nothing sends MIDI
   clock to its USB port (in the DAW, clock sync to Sonic Potions USB MIDI off).
2. Pattern: voice 1 on steps 1, 5, 9, 13 (quarter notes); voice 6 on all 16 steps; all tracks 16
   steps long.
3. Master at 120 BPM; if the master is a DAW, set its audio buffer to 64 samples. In the DAW record
   the LXR together with the master's click (or a reference track on the beats).
4. Press Start on the master; let it run 2 minutes; Stop.
5. Continue on the master (without moving its position).
6. Change the master's tempo while running, from 120 to 140 BPM (a ramp if it can do one).
7. Swung ratchets past the next clock (D7). Master back at 120 BPM, stopped. LXR: shuffle 127; voice 4
   on step 2 with flam `x8` and shift `+7`. Start the master and record 4 bars.
8. Thru (D8). Master stopped; the LXR stays in `MID`. Set MIDI routing (`mrt`) to `M2M`. If the
   master is a hardware sequencer, connect the MIDI interface's MIDI out to the LXR's DIN MIDI in in
   its place for this step; a DAW master sends no clock meanwhile. Through the MIDI interface, send
   to the LXR's DIN MIDI in a Note On on channel 16 (no voice and not the global channel use it), two
   beats of clock and the Note Off:
   `sendmidi dev "<name of the MIDI interface>" ch 16 on 60 100 clock 120 off 60 0`. Then set the
   routing back to off, and connect the master again.
9. Start the master. After a bar, press START on the LXR once; after another bar, press it again.
   Then Stop the master.

**Expected:**
- After Start, the LXR starts at step 1 on the master's first beat; its kicks stay on the master's
  beats for the 2 minutes, without drift, within ±2 ms around a constant MIDI delay. A DAW that
  sends the MIDI clocks of one audio buffer together (some do, see H7 step 6) delays each kick by 0
  to almost one buffer, because the LXR follows each clock when it arrives: up to about 0.9 ms at 64
  samples, 2.4 ms at 128, 3.5–4.7 ms at 256, 9–10 ms at 512 and 20–21 ms at 1024 (44.1–48 kHz), on
  top of the 1.45 ms block. With 64 samples the kicks stay within ±2 ms; if the DAW cannot go below
  128 samples, allow ±2.5 ms.
- Stop stops the LXR.
- Continue resumes where it stopped (the step after the last one played). fw 1.7 restarted from
  step 1 (an intended change, N4).
- The LXR follows the tempo change; no hat is missing: count the hats over 8 bars, 128.
- The monitor shows the LXR sending no Start, Stop or Continue of its own (N18.2; fw 1.7 answered
  a Start with Stop and Start). It sends no MIDI clock either.
- 7: all 8 hits of voice 4 play in every bar, 15.6 ms apart, the first 317.7 ms after step 1 (125 ms
  to step 2, 83.3 ms of swing, 109.4 ms of shift), the last 427.1 ms after it, inside step 4. fw 1.7
  dropped the hits that the next clock's step left unprocessed (D7).
- 8: the monitor shows the Note On (channel 16, note 60, velocity 100), then 48 clocks (F8) with
  nothing between them, then the Note Off. fw 1.7 sent each clock as `F8 3C 64`, which the monitor
  shows as a clock followed by another Note On, 48 times.
- 9: the first press stops the LXR at once, and it sends no Start, Stop or Continue. The second press
  starts it again from step 1 on the master's next 16th note. fw 1.7's START button did not follow
  the master's Start: its first press restarted the LXR from step 1 and sent a Start (FA), and only
  the second stopped it.

**Record:** the kick offsets at the start and after 2 minutes, and the master (for a DAW, its audio
buffer); Continue behaviour; hats counted during the tempo change; anything the LXR sent in the
monitor; in 7, the voice 4 hits counted per bar and the spread of their spacing; in 8, what came
between the clocks; in 9, what each press did.

## H7: MIDI clock slave over USB, Song Position Pointer, SD saves

The DAW sends MIDI clock and Song Position Pointer to the LXR's USB MIDI port (it still calls itself
`Sonic Potions USB MIDI`) and to no other port: switch the DAW's MIDI clock to the MIDI interface
off, and stop H6's hardware sequencer or take it off DIN MIDI in. In `MID` the LXR counts the clocks
of both ports, so clock on both runs it too fast. LXR BPM set to `MID`, shuffle 0 (set it after
selecting each pattern: H6 step 7 left it at 127). For steps 1 to 5 set the DAW's audio buffer to 64
samples, as in H6.

1. Start, Stop, Continue as in H6.
2. Locate in pattern mode. Make a 64-step pattern (all tracks 64 steps long, four bars): step 1
   voice 1, step 17 voice 4, step 33 voice 6, step 49 voice 5, nothing else. With the DAW stopped,
   put its playhead on bar 3, beat 1, and start the DAW from there.
3. Locate inside a step run: playhead on bar 2, beat 3, then start.
4. Locate in song mode. Song: pattern A (16 steps), A again, then pattern B (32 steps, voice 4 on its
   step 1). On the LXR hold SHIFT and press START, then hold SHIFT and press START again: it is now in
   song mode and stopped. Locate the DAW to bar 3, beat 1 and start the DAW.
5. Saving while synced: with the DAW playing and the LXR following, save the current pattern (and
   then a kit) to the SD card.
6. Tempo from a computer (N21). This checks that the tempo the LXR measures from MIDI clock stays
   within N21's limits. The LXR shows `MID` instead of a tempo, but its tempo-synced LFOs run at the
   tempo it measures, rounded to a whole BPM, so 16 LFO cycles show it. N21's case is a host that
   sends the MIDI clocks of one audio buffer together, in one USB transfer: a tempo measured per
   transfer instead of per clock would then read about 108 BPM for 120 with 1024-sample buffers. A
   host that sends each clock at its own time gives any estimator the right tempo. fw 1.7 passes the
   DAW runs too: it averaged the last 8 clock intervals (about 121 BPM here, 31.7 s), so a pass of
   them shows N21's limits, not a 1.7 defect fixed. The pairs below test the per-transfer case with
   any host.
   - DAW: sample rate 44.1 kHz for this step (not the 48 kHz of the other recordings: the figures
     here and under **Expected** hold for 44.1 kHz), audio buffer 1024 samples (the most clocks per
     transfer), 120 BPM, MIDI clock to the LXR's USB port only.
   - LXR: pattern mode (press START without SHIFT once and stop again: step 4 left it in song
     mode). A pattern with all tracks 16 steps long (not the 64-step one of step 2), voice 6 on all
     16 steps, nothing else. On voice 6's LFO page (select button 7): `snc` `1/1` (one cycle per
     bar), `rtg` `off`, `wav` `sup` or `sdn` (saws) or `sqr`, `voi` 6 and `dst` a parameter you hear
     well (for example the pitch or the decay), with a large `mod` (amount).
   - Start the DAW and record 18 bars. Measure the time of 16 LFO cycles: from the start of one
     cycle to the start of the cycle 16 cycles later, each to the nearest hat hit (125 ms). Also look
     at the hats against the DAW's grid: they show which kind of host you have (see **Expected**).
   - If the DAW's audio buffer can be set to 256 samples, do it again there, still at 44.1 kHz. With
     5.8 ms buffers every clock (20.8 ms apart) comes in a transfer of its own, so this run checks
     only how exact the measured tempo is.
   - Over DIN: once more with 1024 samples, with the DAW's clock going through the MIDI interface
     into the LXR's DIN MIDI in and no MIDI clock to its USB port. Connect the interface's MIDI out
     to the LXR's DIN MIDI in (where H6's hardware sequencer was), switch the DAW's MIDI clock to the
     interface back on, and its clock to the USB port off. An interface passes the clocks of
     one buffer on as a burst about 0.32 ms apart when the host sends them together.
   - Pairs (any DAW). Stop the DAW and switch its MIDI clock output off, to both ports; LXR as above.
     Make a file of 768 pairs of clocks, the two clocks of a pair sent one right after the other and
     the pairs 41.7 ms apart (16 bars at 120 BPM), and a second file whose two clocks of a pair are
     1 ms apart, so that their transfers fall in consecutive 1 ms frames (the host N21 names):

     `awk 'BEGIN { print "start"; for (i = 0; i < 768; i++) printf "00:00:%06.3f mc mc\n", i * 0.125 / 3; print "stop" }' > pairs.txt`

     `awk 'BEGIN { print "start"; for (i = 0; i < 768; i++) { t = i * 0.125 / 3; printf "00:00:%06.3f mc 00:00:%06.3f mc\n", t, t + 0.001 } print "stop" }' > frames.txt`

     Send `pairs.txt` to the LXR's USB port, then through the MIDI interface to its DIN MIDI in, and
     `frames.txt` to the USB port:

     `sendmidi dev "Sonic Potions USB MIDI" -- < pairs.txt`

     `sendmidi dev "<name of the MIDI interface>" -- < pairs.txt`

     `sendmidi dev "Sonic Potions USB MIDI" -- < frames.txt`

     Each time, count the LFO cycles against the hats while it plays (32 s, 256 hats), by ear or in a
     recording (the DAW can record while its transport runs, as long as it sends no clock).
   - These runs are N21's hardware check of transfers and of its 2 ms join (`SEQC_TEMPO_JOIN_MS`):
     the pairs come in one USB transfer or in transfers less than 2 ms apart, and on DIN 0.32 ms
     apart. The 2 ms value itself does not show here: at 120 BPM these sources read the same with
     or without the join. Host tests pin it.
7. Program Change just before a Start (N14). DAW stopped, LXR stopped on pattern 1 (in `MID`).
   - Pattern 1: voice 1 on step 1 only. Pattern 3: voice 4 on step 1 only.
   - The global MIDI channel (`ch`, first sub-page of the global menu) is the channel you send on;
     the receive filter (`mrx`) has P, for example `all` (the default).
   - Send a Program Change 2 (the third pattern), a Start and two beats of clock to the LXR's USB
     port, one right after the other, so that they usually share a USB transfer:
     `sendmidi dev "Sonic Potions USB MIDI" ch <global channel> pc 2 start clock 120 stop`
     (`clock 120` sends two beats of MIDI clock at 120 BPM).
   - Repeat it 5 times, with `pc 0` in between to go back to pattern 1.

**Expected:**
- 1: as in H6 (audio buffer 64 samples).
- 2: the first sound is voice 6 (step 33) exactly on the DAW's bar 3.
- 3: nothing for 2 beats, then voice 6 on bar 3 in time: the LXR started at step 25 of the pattern.
- 4: pattern B starts on bar 3 with voice 4 on its first step (A and A last 32 steps together).
- 5: the LXR stays in time with the DAW during and after the save; no drift and no stutter in the
  clock (D8: in 1.7 USB clock stalled while the card was written).
- 6: 16 LFO cycles take 32.0 s: within ±1.0 s with 1024-sample buffers, over USB and over DIN (2.8%,
  the worst case of N21 for them, plus one hat hit of reading), and within ±0.45 s with 256 samples
  (1%, plus one hit). The LFOs follow the measured tempo rounded to a whole BPM, so the results come
  in steps: 32.0 s at 120 BPM, 31.7 s at 121, 32.3 s at 119. A tempo measured per transfer would
  read 107.67 BPM with 1024-sample buffers, which the LFOs round to 108: 35.6 s; but only if the DAW
  sends the clocks of one buffer together. Nothing on the LXR shows which kind of host you have, but
  the 1024-sample recording does: hats that wobble against the DAW's grid by up to a buffer (up to
  about 20 ms) mean the host sends a buffer's clocks together, and the run tests N21's case; hats
  steady within ±2 ms mean it does not, and then the run gives 32.0 s whether the tempo is measured
  per clock or per transfer. The 256-sample run and 48 kHz (a per-transfer tempo of 117 BPM, 32.8 s)
  do not test it either.
- 6, pairs and frames, over USB and over DIN: 16 LFO cycles in the 32 s, one per 16 hats. A tempo
  that followed the pairs instead of the clocks, as one measured per transfer does when the two
  clocks of a pair share a transfer, reads 60 BPM: 8 cycles, one per 32 hats.
- 7: every time, the first sound is voice 4 (pattern 3's step 1), never voice 1, and pattern 3 stays
  selected. The Program Change acts before the Start, also when both come in one USB transfer, as
  in fw 1.7 (N14: the Program Change now travels with the Start in the sync queues).

**Record:** for 2–4 what played first and where; for 5 any drift you hear or measure; for 6 the time
of 16 LFO cycles in each DAW run, the DAW's buffer size and sample rate, whether the hats wobbled
against the DAW's grid, the LFO cycles counted with `pairs.txt` over USB and over DIN and with
`frames.txt`, and the DAW (with its version) and the operating system; for 7 the first sound of each
try.

## H8: per-track choke (D2)

1. Internal sync, BPM 120, shuffle 0. Set each voice to its own MIDI channel (voice n on channel n)
   and watch the LXR's MIDI out in the MIDI monitor; record the audio as well.
2. Scenario a: voice 6 (closed hat) step 1 with flam `x4`; voice 4 (snare) step 2 with shift `-2`.
   Nothing else.
3. Scenario b: voice 1 (kick) step 4; voice 6 step 3 with flam `x2` and shift `+4`. Nothing else.

**Expected:**
- a: four hat hits at 0, 31.25, 62.5 and 93.75 ms, and the snare together with the fourth hat hit
  (93.75 ms). In fw 1.7 the snare swallowed the fourth hat hit.
- b: hat hits at 312.5 and 375.0 ms after step 1, the second together with the kick on step 4. In
  fw 1.7 the kick swallowed the second hat hit.
- The monitor shows one Note On per hit on the hat's channel: 4 per loop in a, 2 in b.

**Record:** hits counted per voice in each scenario.

## H9: pattern change with shifted first and last steps (D5)

1. Internal sync, BPM 120. Select pattern A, then set shuffle 0 (first sub-page of the global menu).
   The shuffle is saved with each pattern and selecting a pattern loads it; with shuffle on, A's step
   16 (a swung step) moves later, from shuffle 23 on to the bar line or past it.
2. Pattern A, all tracks 16 steps long: voice 2 step 16, shift `+7`, with a parameter lock that
   changes its sound clearly (e.g. a much higher pitch) and velocity 127. Save A.
3. Pattern B, all tracks 16 steps long: voice 3 step 1, shift `-7`, with a different, clearly
   audible parameter lock, and velocity 40. Save B.
4. Play A, select B during the first half of A, and let A end. Record, and watch MIDI out.

**Expected:**
- Voice 3's note from B plays 109.4 ms before the bar line (7/8 of a step early), already while A
  is playing, with B's parameter lock and MIDI velocity 40.
- Voice 2's note from A plays 15.6 ms before the bar line with A's parameter lock and velocity 127.
- Each plays exactly once. Then B continues normally.
- Repeat with A looping (no pattern change): voice 3 does not play.

**Record:** order and times of the two notes before the bar line; whether each had its own sound and
velocity.

## H10: live recording (D6) and the MIDI echo

1. Internal sync, BPM 100, shuffle 0, a pattern running with voice 6 on all steps as a guide; voice
   1's track empty. Voice 1 on a MIDI channel of its own that is not the global MIDI channel (as in
   H8, voice n on channel n, and the global channel on one no voice uses, for example 9); voice 1's
   note override `any` (MIX page, second screen; with a note set there, only that note triggers the
   voice, and the default is `C 4`, note 48); MIDI routing (`mrt`) off. The keyboard sends on voice
   1's channel. Turn recording on (REC).
2. Play voice 1 slightly **before** step 5, in the second half of step 4, a few times on different
   loops:
   - from the LXR: press the second mode button (performance mode), set the roll rate on its page
     to `One`, and press step button 1, which plays voice 1 once;
   - from a MIDI keyboard on voice 1's channel.
3. Watch the LXR's MIDI out in the monitor in play mode and in record mode while you play notes from
   the keyboard.
4. Stop the LXR. Still in performance mode with the roll rate `One`, press step button 1 a few
   times, and play a few notes from the keyboard; watch MIDI out.
5. Repeating roll. Remove the notes recorded on voice 1 in 2: in voice mode press voice button 1
   first, then their step buttons (programming the guide may have left voice 6 selected). Running,
   REC on. On the performance page set the roll rate to `1/8`, hold step button 1
   for about a bar, then let go.

**Expected:**
- The note is recorded on step 5 and you hear it once when you play it; the sequencer does not play
  step 5 again right after it in the same loop (in fw 1.7 it played twice). From the next loop on,
  step 5 plays from the pattern.
- Every incoming note that triggers a voice comes back on MIDI out exactly once, as one Note On on the
  voice's channel, in play mode and in record mode, and its Note Off follows about 6 ms later (one
  pulse, 1/24 of a step, at 100 BPM), as for the sequencer's own notes. fw 1.7 sent it twice and
  sent its Note Off only with the voice's next note, a mute, a stop press or a pattern change.
- 4: each press of step button 1 and each note from the keyboard gives one Note On and its Note Off
  about 6 ms later, also while stopped; no note stays on.
- 5: while the button is held, voice 1 plays on every second step (1, 3, 5 …). The monitor shows one
  Note On per roll hit on voice 1's channel, velocity 100 (the note, or its override), each followed
  by its Note Off. From the next loop on, those steps play from the pattern. fw 1.7 sent two Note
  Ons per roll hit.

**Record:** doubled notes heard (yes or no); echoes per incoming note in each mode; for 3 and 4,
whether each Note On had its Note Off and about how much later; for 5, Note Ons per roll hit, their
velocity, and the steps recorded.

## H11: MIDI out with a note override (D4)

1. Voice 1: MIDI channel 1, note override `C 3`, which is MIDI note 36 (MIX page, second screen,
   `nte`; the LXR counts octaves from note 0, `C 0`, so 36 is `C 3` and 60 is `C 5`, one or two
   octaves above the names most DAWs use). Its steps keep their own note (default `C 5`, note 60).
2. Pattern: voice 1 on steps 1 and 9, step 5 with flam `x4`, step 13 with shift `+3`. Internal
   sync, BPM 120. LXR MIDI out (DIN) to the synth, and the synth's MIDI thru (or a MIDI thru box) on
   to the MIDI interface, so that the MIDI monitor still watches DIN.
3. Run for a few loops, mute and unmute voice 1 while it plays (in voice mode: SHIFT + voice
   button 1), then STOP.
4. Two voices on one channel. Voice 2: MIDI channel 1 as well, note override `D 3` (note 38, MIX
   page); pattern: voice 2 on steps 1 and 9 too. START, run a few loops, STOP.

**Expected:**
- Exactly one Note On per hit, all with note 36: 7 per loop (1 + 4 + 1 + 1). fw 1.7 sent two per hit
  (60 and 36) and never sent a Note Off for the 60.
- Every Note On is followed by a Note Off for note 36 before the next Note On on that channel.
- After muting and after STOP no note keeps sounding on the synth, and the monitor shows no Note On
  without its Note Off.
- 4: per loop, 7 Note Ons with note 36 and 2 with note 38. Every Note On is followed by a Note Off of
  the same note before that note's next Note On, also on steps 1 and 9, where both voices play:
  there the monitor shows both Note Ons, then both Note Offs about 5 ms later. fw 1.7 kept one note
  per channel, so a voice's Note Off went to the note the channel sent last: on steps 1 and 9 voice
  2's hit turned off voice 1's 36 at once (in the first loop not at all), and voice 2's 38 sounded
  until voice 1's next hit; every hit also sent a 60 that never got its Note Off (D4).

**Record:** Note Ons per loop; any hanging note; for 4, any Note On without its Note Off.

## H12: CPU meter

1. Open the CPU page: SHIFT + step 12 until the page after clock in and clock out PPQ. It shows

   ```
   CPU  ..% pk  ..%
   Qmax ... ovf ...
   ```

   `CPU` is the mean load of the audio work (sequencer and sound) over the last second, in percent of
   the time one audio block lasts; `pk` the highest load of a single block in that second; `Qmax` the
   most events the sequencer had queued; `ovf` events rejected because the queue was full. The page
   updates twice a second; the knobs and the encoder do nothing on it. `ovf` counts the event queue
   only, not the input queues of MIDI and the clock jack (owner question Q9). On the sub-page before
   it (kit autoload, clock in and out PPQ) the scroll marker is `*`, since a page follows. Turn the
   encoder both ways and each of the four knobs, and press the encoder.
2. Read the values stopped, with the kit you use most.
3. Heavy case: a kit with all 7 voices busy (distortion and filters on), the delay effect on, all 7
   tracks playing 16ths with several `x8` ratchets, BPM 140. Read the values for 30 s. A ready project
   for it is `build/images/h12/PROJ62` (`H12 CPU`, tracker E8.9; `build/images/README.txt`, point 6):
   the DLC kit Faders and pattern 0, and BPM 140 in the project's own global settings (those of the
   init card: load your own project afterwards to get yours back).
4. The same with the delay off.
5. Change the pattern while it plays, with kit autoload on.

**Expected:** in step 1 the display stays on the CPU page and its values go on updating twice a
second; nothing can be selected or edited, and on the sub-page before it, kit autoload and the clock
in and clock out PPQ keep their values. `CPU` and `pk` below 100 in steps 2–4, and `ovf` 0. In step
5 the values stay plausible: the meter leaves the kit load itself out. These numbers are the input
for stage 3 (effects); there is no pass mark beyond `ovf` 0 and no audible dropouts.

**Record:** in step 1, whether the display stayed on the CPU page and what, if anything, the encoder
and the knobs changed; `CPU`, `pk`, `Qmax`, `ovf` for steps 2–5, with the kit name, the effect
settings and the BPM.

## H13: back to the official firmware

1. Install `LXR_V2_V1.7.img`.
2. Start the LXR, load the project from H2 and play it.
3. Afterwards install `LXR_V2_LICHOMAT_0.1.img` again if you want to keep using LICHOMAT.

**Expected:** the start-up screen shows `Sonic Potions` and `LXR2 Drums V 1.7`; the project loads and
plays as before; nothing written by LICHOMAT disturbs 1.7.

**Record:** the start-up screen; whether the project played normally.

## U1: step buttons in the global menu

Not in the spec's list: a 1.7 bug that LICHOMAT fixes (tracker E2.7). In 1.7 a step button pressed
without SHIFT while the global menu was open set the length of every track. The check changes track
lengths and sets them back; use a pattern you can spare.

1. Internal sync, BPM 120, voice mode (not performance mode, where a voice button mutes its voice).
   Pattern: every track 16 steps long, voice 1 (kick) on step 1 only, voice 6 (closed hat) on step
   16 only. Then press voice button 1, so that voice 1 is the selected voice for the rest of the
   check, and press START.
2. Hold SHIFT and press step 12: the global menu opens (BPM, shuffle, …) and step 12 blinks.
   Release SHIFT.
3. Press page up, then page down.
4. Press step 4, then step 8, without SHIFT. Listen for two bars.
5. Hold SHIFT and press step 14.
6. Press step 8 without SHIFT and listen. Then hold SHIFT and press step 14 again, and press step 16
   without SHIFT.
7. Press the first of the four mode buttons (voice mode; the third and fourth are LOAD and SAVE),
   then step 5.

**Expected** (the remarks on 1.7 are for the same steps run on 1.7):
- 3: step 12 keeps blinking, and after page down the step 1 LED is lit (voice 1's step). With 1.7
  page up stopped the blinking, and page down made step 16 blink, the last step of track 1.
- 4: the display stays on the global menu, step 12 keeps blinking, and the kick and the hat still
  play once per bar each. With 1.7 the first press made every track 4 steps long (the kick on every
  4th step, the hat silent) and step 4 blink, the second made them 8 steps long and step 8 blink.
- 5: the Last Step page shows `Last Step Trk: 1` and `Current:  16`: step 4 changed no length. 1.7
  shows `Current:   8`.
- 6: as in 1.7: step 8 makes track 1 eight steps long (two kicks per bar, the hat unchanged); the
  second SHIFT + step 14 shows `Last Step All`, and step 16 makes every track 16 steps long again.
  With 1.7 every track is 8 steps long already before step 8.
- 7: as in 1.7: the voice page returns, and step 5 adds a kick on step 5 (press step 5 again to
  remove it).

**Record:** whether step 12 kept blinking in step 3; whether a length changed in step 4; what the
Last Step page showed in step 5.

## U2: kit loads and Bank Select leave the patterns alone

Not in the spec's list: a 1.7 bug that LICHOMAT fixes (tracker E4.5). In 1.7 every kit load, and
every MIDI Bank Select (CC 0) the LXR acted on, wrote one byte 64 KB past a table into the pattern
memory; after a kit load that byte holds the kit's parameter 127, which is 0 in practically every
kit. In our build of the official 1.7 sources that byte is the number of the first parameter lock
of step 52 of voice 3 in the 18th pattern; a pattern save kept it on the card. Steps 1–4 check that
kit loads and Bank Selects change no pattern. They do not show the 1.7 bug: a project load is a kit
load too, so 1.7 writes the byte before the save of step 1, and both of its saves hold the same
value. Steps 5 and 6 show it: every step of a new project has the values of an empty step, and 1.7
changes one of them. Use a project you can spare, or a copy, and a project slot shown as `Empty`.

1. With LICHOMAT and kit autoload on (`kcm` `Aut`, second sub-page of the global menu; the
   default): load the project and save it (project save). Switch off, put the card in the computer
   and copy the project's folder (`PROJnn`, nn = the project's slot) to the computer as `before`.
   Put the card back and switch on.
2. Load the kit that the LOAD page offers now 10 times (LOAD, the kit, confirm): with kit autoload
   on it is the active pattern's kit. A kit load from the menu also stores the kit's number in the
   active pattern, so load that same kit: then the pattern keeps its kit number.
3. The receive filter (`mrx`) has C, for example `all` (the default). Send 10 Bank Select messages
   on the LXR's global MIDI channel (`ch`, first sub-page of the global menu) to its USB port:
   `sendmidi dev "Sonic Potions USB MIDI" ch <global channel> cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0 cc 0 0`.
   If the kit of step 2 is not kit 0, the LOAD page now offers kit 0: the messages arrived.
4. Save the project again, copy the folder to the computer as `after`, and compare every pattern
   file: `for f in before/*.PAT; do cmp "$f" "after/${f#before/}"; done`.
5. With the sequencer stopped: LOAD, PROJECT, the `Empty` slot, confirm. The LXR makes a new
   project there, with empty patterns and the default global settings. Save it to that slot
   (project save) before you select a pattern, switch off and copy its folder to the computer as
   `new`.
6. List the steps of `new` that differ from an empty step (velocity 127, probability 100, note 60,
   no parameter locks), then put the card back, switch on and load your own project again:

   ```
   python3 -c 'import sys, glob
   for p in sorted(glob.glob(sys.argv[1] + "/*.PAT")):
       d = open(p, "rb").read()[14:]
       for t in range(7):
           for s in range(64):
               r = d[t*512 + 7*s : t*512 + 7*s + 7]
               if r[0] & 127 != 127 or r[1:] != bytes([100, 60, 255, 0, 255, 0]):
                   print(p, "track", t + 1, "step", s + 1, r.hex())' new
   ```

**Expected:** 4: `cmp` prints nothing: every `.PAT` file of `after` is byte for byte the same as in
`before`. A Bank Select loads the kit of its value (here kit 0) into the sound engine without
changing a pattern, so the sound may change and the kit files may differ; they are not checked.
1.7 gives the same result. 6: the command prints nothing. Our 1.7 build (`LXR_V2_V1.7.img` of the
run sheet) prints one line, `new/17-….PAT track 3 step 52 7f643c0000ff00`: the first parameter lock
of that step points at parameter 0.

**Record:** the number of pattern files compared and the output of `cmp`; the output of step 6.

## U3: the night's fixes of fw 1.7 bugs

Not in the spec's list: fw 1.7 bugs that LICHOMAT fixes (tracker E4.6–E4.9), B1–B10 of a sanitizer
sweep of the firmware on a Mac (`docs/lichomat/reports/sanitizer-sweep-2026-10-27.md`, B1–B19).
These steps cover B2, B3, B5 and B8–B10; B1, B4, B6 and B7 have host tests only. The remarks on
1.7 are for the same steps run on 1.7. The check takes about 20 minutes. It works in a new project in
an `Empty` slot and changes its kit and songs, so your own projects stay as they are.

1. Kit 0's name (B3). With the sequencer stopped: LOAD, `Project`, an `Empty` slot, confirm (as in
   U2 step 5). Then LOAD, `Kit`, slot `0`: note the name it shows, and leave the page without
   confirming (press the first mode button).
2. Save the project twice: SAVE, `Project`, the same slot, confirm (press the encoder, and once
   more at `Edit Name? [y/N]`); then the same once more. The load of step 1 made the project's
   folder, empty, so the first save has nothing to delete; the second save deletes the first save's
   files first. Then LOAD, `Kit`, slot `0` again, and leave the page without confirming.
3. Song page after a stop (B5). Make a pattern with all tracks 16 steps long: voice 1 (kick) on
   steps 1, 5, 9 and 13, voice 4 (snare) on steps 5 and 13, voice 6 (closed hat) on all 16 steps.
   Internal sync, BPM 120: in the global menu (SHIFT + step 12) turn `bpm` to 121 and back to 120,
   also when it shows 120 already. A new project shows the default global settings, but the LXR
   keeps the sync mode and the tempo of the project before it until the value changes (as in 1.7).
   Press START, STOP and START again. While it plays, hold SHIFT and press step 10: the song page.
   Read line 1. Press STOP. Both page LEDs must be off (the first 16 patterns): press page down
   until they are. Then press step 5 (the pattern of step 5 goes into the song). Turn the encoder
   one step to the left, without pressing it.
4. Song 3 (B5). LOAD, `Song`, slot `3`, confirm. Hold SHIFT and press step 10, and turn the encoder
   to the right until it stops at entry `[063]`, the last one. Then LOAD, `Song`, slot `0`, confirm.
5. Ping-pong delay (B2). Voice 4: MIX sub-page (select button 8), second screen, `out` `FX`. Open
   the FX page: SHIFT + step 15. Knob 1 (`typ`) `del`, `out` `St1`, `d/w` about 50, knob 4 (`typ`,
   the delay type) `Del`. Turn the encoder to the second screen (`tim rng ton fbk`) and set `tim`
   about 60, `rng` 127, `ton` about 100 and `fbk` about 60, so that the snare's echoes are clear: a
   new project keeps `rng`, `ton` and `fbk` of the kits before it, and with `rng` or `ton` low there
   are no echoes. Turn the encoder back to the first screen, where knob 4 is the delay type. Press
   START. While it plays, turn knob 4 from `Del` to `Pp` and back, about 1 s on each, 20 times.
   Press STOP, then START once more.
6. Hi-hat filter (B8). Voice button 6, select button 6 (the filter): knob 1 `frq`, knob 2 `res`,
   knob 3 `typ`, knob 4 `drv`. Note the four values. With the pattern playing, set `typ` `HP`,
   `drv` 127, `res` 127, and then `frq` 125 (122 to 126 do the same). Listen for 2 bars. Then set
   `frq` back to its noted value, then the other three, and listen for 2 bars.
7. Pitch EG slope (B9). Voice button 1, select button 3 (modulation): knob 1 `dec` (the pitch EG
   decay), knob 2 `slp` (its slope). Note both values. With the pattern playing, turn `slp` to 127
   and listen for 2 bars, then to 126. Then `slp` 0 with `dec` 127, 2 bars. Set both back to their
   noted values.
8. Optional, with a DAW or SendMIDI at hand: waveform 6 or more (B10). The panel's waveforms are 0–5
   (`Sin` to `PWM`); a MIDI CC or a kit can set more. In the global menu set `ch` to 1, and set
   `mrx` to another value and back to `all`: a new project shows `ch` 0 and `mrx` `all`, but the LXR
   keeps the global channel and the receive filter of the project before it until they change. Note
   Drum 1's `wav` (voice button 1, select button 1, knob 3). With the pattern playing, send CC 2
   (Drum 1's waveform) on channel 1 with the value 6, then 127, each for 2 bars, then 0:
   `sendmidi dev "Sonic Potions USB MIDI" ch 1 cc 2 6`, then `cc 2 127`, then `cc 2 0`. Set `wav`
   back to its noted value.
9. Press STOP and load your own project again (LOAD, `Project`, its slot, confirm).

**Expected** (the remarks on 1.7 are for the same steps run on 1.7):
- 2: kit slot `0` shows the name of step 1 after both saves. With 1.7 the second save renames it:
  the name turns into the end of a file name of the folder, such as `.SND` or `.SNG`, and the save
  stores kit 0 under that name (a file such as `00-_SND.SND`).
- 3: line 1 shows `[000]`, the song's first entry. After step 5 the page moves on to `[001]`, and one
  step to the left shows `[000]` with `p04`, the pattern of step 5. With 1.7 the page opens at
  `[255]`, past the song's 64 entries, and step 5 writes `p04` into another song.
- 4: entry `[063]` of song 3 shows `END`, as every entry of the new project's songs except entry
  `[000]` of song 0. With 1.7 it shows `p04`: in step 3 the press went into the last entry of the
  song three slots up.
- 5: the LXR plays on through all 20 switches, the echoes change between one line and left-right
  ping-pong, and nothing else changes: no freeze, no noise that stays, no other sound changed. The
  display and the buttons respond afterwards, and START plays again. With 1.7 about every second
  switch writes past the delay's memory: from no effect to a changed sound, noise, or a freeze
  until power-off. Do not try step 5 on 1.7 with a card you need: the stray write can also hit the
  card driver's memory, and the next save can then damage files on the card.
- 6: while `frq` is at 125 the hat sounds broken, for example a harsh buzz on each hit, or drops
  out (1.7 falls silent there). Within a hit after `frq` goes back the hat plays again (in about 8
  audio blocks, 12 ms), loud and ringing while `res` and `drv` are still at 127; once all four
  values are back it sounds as at the start. With 1.7 the hat stays silent until power-off,
  whatever `frq`, `res` and `drv` are set to afterwards, also after a kit load; only the filter
  types `LP2` and `off`, which bypass the broken filter state, let it play.
- 7: at `slp` 127 Drum 1 keeps its tone and sounds practically as at 126 (its pitch stays high a
  few milliseconds longer); at `slp` 0 with `dec` 127 it keeps its tone too, without a pitch sweep.
  Apart from that case, 0 to 126 sound as in 1.7. With 1.7 Drum 1 loses its tone at `slp` 127 and
  at `slp` 0 with `dec` 127 until the value changes. In this new project, whose init kit sets Drum
  1's transient and FM to 0, it falls practically silent: at most a dull click is left on each
  hit.
- 8: with 6 and 127 Drum 1 loses its tone: at most its transient click is left, and no other voice's
  sound and no noise comes out of it. 0 gives the `Sin` tone again. With 1.7 Drum 1 plays what its
  buffer held before: other voices' sound (crosstalk) or noise, up to full scale. Turn the volume
  down before you try this on 1.7.

**Record:** for 1 and 2, kit slot 0's name before and after the saves; for 3 and 4, the entry the song
page opened at and what entry `[063]` of song 3 showed; for 5, any freeze, noise or changed sound,
and at which switch; for 6, whether the hat played again after `frq` went back, and how soon; for 7,
whether Drum 1 kept its tone at `slp` 127 and at `slp` 0 with `dec` 127; for 8 (or SKIPPED), what
Drum 1 played with the values 6 and 127.

## U4–U9: the firmware changes of the emulator work (F1–F12)

Not in the spec's list: the device checks of the emulator spec's §12.4 for its firmware changes
F1–F12 (§7 there describes each), which 0.2 ships (R6). They are copied here as they are. Run them
on 0.2; U8 needs your recordings of 0.1 (see "Before you start").

F5–F8, F6b, F10 and F11 have none: their images are byte-identical or equivalent, or, for F11, the
value whose read moves is discarded (§7).

| ID | Check |
|---|---|
| U4 | A kit with LFO and velocity modulation targets loads and modulates as in v0.1. CC 1 (the mod wheel) from a keyboard sounds as in v0.1 (F1) |
| U5 | Boot without a card, then turn the morph knob: no noise and no crash (F2) |
| U6 | The clear-automation pages show 'clear [autom. 1]' and 'clear [autom. 2]' as in v0.1 (F3) |
| U7 | H1 and H2 again (F4) |
| U8 | Listening check against v0.1 (F9). Voice 1 with a saw wavetable oscillator at its highest coarse pitch (note 127), pitch modulation amount 127, pitch EG decay 64 or more and pitch slope 64; then the same with the triangle; then a rect wavetable oscillator at coarse notes 97, 109 and 121 (about 2.2, 4.4 and 8.9 kHz, rows 7, 8 and 9) without pitch modulation. 16 hits of each sound as in v0.1; then a PWM oscillator with a nonzero PWM amount, at a low and a very high pitch (B13, B14) |
| U9 | In the pattern generator (hold SHIFT and press the second mode button), press voice button 3 and give voice 3 a length, steps and rotation unlike voice 1's. Hold SHIFT and press step button 16, select another pattern with a step button, then open the pattern generator again: it shows voice 3's length, steps and rotation, and turning the length knob changes voice 3's steps, as in v0.1 (F12) |

**Record:** for each, PASS or FAIL and anything that differed from v0.1; for U8, which sound
differed and how.

## U10: track tempo

0.2's tempo per track (`tmp` on the track page). Use a project you can spare, or a new one in an
`Empty` slot (as in U2 step 5); the check writes patterns A and B (the patterns of step buttons 1
and 2) and the song.

1. Internal sync, BPM 120, shuffle 0, voice mode, all tracks 16 steps long. Pattern A: voice 1
   (kick) on steps 1, 5, 9 and 13; voice 2 on steps 1, 5, 9 and 13; voice 4 (snare) on step 1
   only; voice 6 (closed hat) on all 16 steps.
2. On the track page set `tmp` to `3/4` for voice 2 and for voice 4, and to ` x2` for voice 6. Save
   A.
3. Pattern B: voice 1 on steps 1, 5, 9 and 13, voice 4 on step 1 only with `tmp` `3/4`, nothing
   else. Save B.
4. Select A and press START. Record the main output for 12 s while A loops, with the MIDI monitor on
   DIN out (with `mtx` passing R). Press voice button 2 and watch the step LEDs for a bar, then voice
   button 1. Watch the start/stop LED.
5. While A plays, select B; when B plays, select A again. Record.
6. Press STOP. Make a song of four entries A, B, A, B (song page: SHIFT + step 10, then the step
   buttons 1, 2, 1, 2, as in U3 step 3) and play it in song mode (hold SHIFT and press START). Record.

**Expected:**
- 4: voice 2's hits are 666.7 ms apart (±1.5 ms): three against voice 1's four in a bar, together
  with voice 1 every 2 s. Voice 6 plays 1/32 notes, 62.5 ms apart. Voice 4 plays every 2.667 s (its
  16 steps of 166.7 ms), with voice 1's hit only every 8 s. With voice 2 selected the step LEDs
  chase at its own pace, 166.7 ms a step (with voice 1, 125 ms). MIDI clock out stays at 120 BPM:
  F8 every 20.8 ms. The start/stop LED blinks on the master quarters, every 500 ms.
- 5 and 6: at each pattern change every track starts again at its step 1: voice 4 plays with voice
  1's first kick of the bar after each change (in 5; then it runs free again while the pattern
  loops), and in the song, where each entry is one bar, with the first kick of every bar, every 2 s.

**Record:** the smallest and largest interval of 8 hits of voice 2 and of voice 6; voice 4's
intervals while A loops and across the pattern changes; the smallest and largest F8 interval;
whether the step LEDs followed voice 2's own steps.

## U11: humanize and delay

0.2's `hmt`, `hmv` and `dly` (the track page). Use a pattern you can spare, every voice at ` x1`
and 0 (a new pattern has these), all tracks 16 steps long. Every voice sends on its own MIDI
channel, voice n on channel n, as in H8. A hit due before the start is not played (as in 0.1), so
measure from the second bar on.

1. Internal sync, BPM 120, shuffle 0. Voice 1 (kick) on steps 1, 5, 9 and 13; voice 6 (closed hat)
   on all 16 steps. Voice 6: `hmt` 8. Press START and record 3 bars.
2. Voice 6: `hmt` 0, `hmv` 25. Watch the velocities of voice 6's Note Ons (channel 6) in the MIDI
   monitor for 2 bars, and listen.
3. Voice 6: `hmv` 0, `dly` +4. Record 2 bars.
4. Voice 6: `dly` 0. Voice 4 (snare) on steps 5 and 13, `dly` −15. Record 2 bars.
5. BPM 255. Voice 4 on steps 1, 5, 9 and 13, each with shift `-7` (step page, second screen),
   `tmp` ` x4`, `dly` −15. Count voice 4's Note Ons (channel 4) in the MIDI monitor over 4 bars,
   from the second bar on.

**Expected:**
- 1: voice 6's hits move around their places on the 125 ms grid by up to about ±9 ms (±8 ms in
  whole ticks of 1.30 ms, plus the audio block), differently in each bar; voice 1 stays straight.
- 2: the hats vary in level, with velocities from 95 to 127 (127 − 25 %, at most 127); their timing
  stays straight.
- 3: each hit of voice 6 comes 3.9 ms (±1.5 ms) after its place, so on step 1 after voice 1's hit:
  +4 ms is 3 whole ticks.
- 4: voice 4 plays 15.6 ms (±1.5 ms) before voice 1's hits on steps 5 and 13 (12 ticks).
- 5: 64 Note Ons in the 4 bars, 58.8 ms apart, none lost: at ×4 a step is 14.7 ms, and the whole
  offset stops at 7/8 of it (12.9 ms early), the earliest shift `-7` alone reaches, so `dly` −15
  adds nothing there.

**Record:** for 1, the largest offset seen in 16 hits of voice 6; for 2, the smallest and largest
velocity; for 3 and 4, the measured offsets; for 5, the count and the spacing.

## U12: trig conditions

0.2's conditions in the step probability (`prb` past 100 on the step page). Use a pattern you can
spare, all tracks 16 steps long; each bar is one loop of the tracks. Count the bars from START (bar
1).

1. Internal sync, BPM 120. Voice 6 (closed hat) on step 1 (it marks each bar); voice 1 (kick) on
   steps 1 and 3. Voice 1's step 1: `prb` `1:2`; its step 3: `prb` `!Pr`. Save the pattern. Press
   START and listen for 8 bars.
2. Voice 1's step 1: `3:4`. Listen for 8 bars.
3. Step 1: `1st`. Save the pattern. Press STOP and START, 3 bars. Then, while it plays, select an
   empty pattern, and when that one plays select this one again: 3 bars.
4. Step 1: `Fil`, 4 bars; then `!Fl`, 4 bars.
5. Step 1 `1:2` again, step 3 `!Pr`; save the pattern. Install `LXR_V2_V1.7.img` (H13 step 1),
   select the pattern and play it for 4 bars without touching `prb` (1.7's editor sets it to 100
   or less). Then install `LXR_V2_LICHOMAT_0.2.img` again, select the pattern, look at `prb` of
   steps 1 and 3, and play 4 bars.

**Expected:**
- 1: step 1 plays in bars 1, 3, 5 and 7; step 3 plays in the bars where step 1 is silent (2, 4, 6,
  8).
- 2: step 1 in bars 3 and 7 only; step 3 in the other bars.
- 3: step 1 only in the first bar after START and in the first bar after the pattern change; step 3
  in every bar but those.
- 4: with `Fil` step 1 never plays (0.2 has no fill mode; 0.3's is U15) and step 3 plays in every
  bar; with `!Fl` step 1 plays in every bar and step 3 in none.
- 5: under 1.7 steps 1 and 3 play in every bar (1.7 plays probabilities above 100 like 100). Back on
  0.2, `prb` shows `1:2` and `!Pr`, and the steps alternate as in 1.

**Record:** for 1–4, the bars in which steps 1 and 3 played; for 5, what played under 1.7 and what
`prb` showed back on 0.2.

## U13: rotation

0.2's SHIFT + step 1 and SHIFT + step 2. Use a pattern you can spare.

1. Internal sync, BPM 120, all tracks 16 steps long. Voice 1 (kick) on steps 1, 5, 9 and 13, with a
   ratchet `x3` on step 1 (step page, second screen) and a parameter lock on step 5 that changes its
   sound clearly (e.g. a much higher pitch). Press voice button 1 and START.
2. Hold SHIFT, press step 2, release both. Watch the step LEDs and listen for 2 bars.
3. Hold SHIFT and press step 1 twice. Watch and listen.
4. Make track 1 five steps long (SHIFT + step 14: `Last Step Trk: 1`, then step 5, as in U1 step 6).
   Hold SHIFT and press step 2 twice. Then make it 16 steps long again (SHIFT + step 14, step 16).

**Expected:**
- 2: voice 1 is on steps 2, 6, 10 and 14 (LEDs and sound), the ratchet on step 2, the lock on step
  6.
- 3: steps 16, 4, 8 and 12: the ratchet wrapped round to step 16, the lock is on step 4.
- 4: within the length of 5, step 4 moves to 5 and then wraps round to 1, and steps 8, 12 and 16,
  beyond the length, stay where they are. At 16 steps again: steps 1 (with the lock), 8, 12 and 16
  (with the ratchet).
- In 1.7 and 0.1 SHIFT + step 1 and SHIFT + step 2 do nothing.

**Record:** the lit steps after 2, 3 and 4, and where the ratchet and the lock sounded.

## U14: files

0.2's block of track settings in the pattern files, and 1.7 with it. Use a project you can spare
(slot P) and the card with your projects saved by 1.7 (H2).

1. In project P, a pattern F: voice 1 (kick) on steps 1, 5, 9 and 13; voice 2 on steps 1, 5, 9 and
   13 with `tmp` `3/4` and `hmv` 9. Save the pattern. Switch off and on, select F and open voice 2's
   track page; play it.
2. Save the project (SAVE, `Project`, slot P). Load another project, then P again; select F and look
   at voice 2's track page.
3. Set voice 2's `hmt` to 5 without saving the pattern. Press START and STOP, and wait 5 s (the LXR
   writes the autosave `tmp.pat` about 2 s after a stop). Switch off and on, and look at voice 2's
   track page.
4. Load a project saved by 1.7, select a few of its patterns and look at the track page of every
   voice (voice buttons 1–7 on the page).
5. Install `LXR_V2_V1.7.img` (H13 step 1), load P, select F and play it; save F there. Install
   `LXR_V2_LICHOMAT_0.2.img` again, load P, select F and look at voice 2's track page.

**Expected:**
- 1 and 2: voice 2 shows `tmp` `3/4` and `hmv` 9, and plays three against four as in U10.
- 3: voice 2 shows `hmt` 5 as well.
- 4: every voice shows ` x1`, `hmt` 0, `hmv` 0 and `dly` 0, and the patterns play as before.
- 5: under 1.7, F loads without an error and voice 2 plays at ×1 with voice 1, without humanize.
  Back on 0.2 voice 2 shows ` x1` and 0 everywhere: 1.7's save does not keep the block.

**Record:** what the track page showed after each load in 1–5, and how F played under 1.7.

## U15: fill

0.3's fill mode, step 8 held in the performance mode. Use a pattern you can spare, all tracks 16
steps long.

1. Internal sync, BPM 120, shuffle 0, voice mode. Voice 6 (closed hat) on steps 1, 5, 9 and 13 (it
   marks the beats). Voice 1 (kick) on steps 1 and 9; step 1 `prb` `Fil`, step 9 `prb` `!Fl`. Press
   START and listen for 2 bars.
2. Press the second mode button (the performance mode). Hold step 8 for about 2 bars, then release
   it; listen for 2 more bars. Do it twice, once pressing step 8 just after a kick on step 9 and once
   just before the bar's first step.
3. Hold step 8, then hold SHIFT, release step 8, then release SHIFT. Listen for a bar. Do the same
   with LOAD instead of SHIFT.
4. Press the first mode button (voice mode), select voice 1 and press step 8, then press it again.

**Expected:**
- 1: step 1 never plays and step 9 plays in every bar.
- 2: while step 8 is held its LED is lit, step 1 plays and step 9 is silent; after the release step
  1 is silent and step 9 plays again. The change comes with the first step that has not started
  yet: a press just before the bar's first step already makes that step 1 play. (A step shifted
  earlier, with a negative shift or `dly`, is decided one step before its place.)
- 3: both times the release of step 8 ends the fill, although SHIFT or LOAD is still held.
- 4: in voice mode step 8 turns voice 1's step 8 on and off as before; there is no fill.

**Record:** for 2, how many steps after the press and after the release the sound changed, and
whether step 8's LED followed the fill; for 3, whether the fill ended.

## U16: mute scenes

0.3's scenes on steps 9–16 of the performance mode. Use a project you can spare (slot P), with
its patterns 16 steps long.

1. Internal sync, BPM 120, voice mode. In a pattern of P: voice 1 (kick) on steps 1, 5, 9 and 13;
   voice 4 (snare) on steps 5 and 13; voice 6 (closed hat) on all 16 steps. Save the pattern.
2. Press the second mode button (the performance mode). On the performance page's second screen
   set `scn` to `bar`.
3. Store three scenes: press voice button 6 (voice 6 muted), hold COPY, press step 9, release COPY;
   press voice button 6 again. Press voice buttons 1 and 4, hold COPY, press step 10, release COPY;
   press voice buttons 1 and 4 again. Hold COPY, press step 11 (nothing muted), release COPY.
4. Press START. In the middle of a bar press step 9; two bars later, in the middle of a bar, step
   10; then step 11. Record and watch the step and voice LEDs.
5. Set `scn` to `stp` and do 4 again.
6. Press STOP. Press step 9, then step 11. Press step 12 (an empty scene).
7. Save the project (SAVE, `Project`, slot P). Switch off and on, and load P if the LXR does not
   load it at start-up. In the performance mode press START, then step 10.
8. Install `LXR_V2_V1.7.img` (H13 step 1), load P and play it; save the project there (slot P).
   Install `LXR_V2_LICHOMAT_0.3.img` again, load P, enter the performance mode and press step 9.

**Expected:**
- 4: each recall applies at the first step of the next bar, not at the press: the step LED of the
  recalled scene blinks until then, then the voice LEDs show the scene. Scene 1: the hats stop;
  scene 2: kick and snare stop, the hats come back; scene 3: all three play.
- 5: each recall applies at the next step, within 125 ms.
- 6: when stopped each recall applies at once (the voice LEDs change with the press); step 12
  changes nothing.
- 7: the scenes are back after the restart: step 10 mutes kick and snare at the next bar.
- 8: under 1.7, P loads without an error and plays as before. Back on 0.3 after 1.7's save, step 9
  changes nothing: 1.7's project save does not keep the scenes.

**Record:** for 4 and 5, when each change was heard (bar or step) and whether the LEDs blinked and
then showed the scene; for 6–8, what happened.

## U17: rolls

0.3's roll rates. Use a pattern you can spare, all tracks 16 steps long.

1. Internal sync, BPM 120, shuffle 0, voice mode. Voice 1 (kick) on steps 1, 5, 9 and 13 (the
   reference). Press the second mode button (the performance mode) and set `rol` to `32`.
2. Press START. Hold step 6 (voice 6, the closed hat) for about a bar and record.
3. The same with `rol` at `24`, `12` and `16`.
4. Voice 6's track page (voice mode, select voice 6, SHIFT + the second mode button, the second
   screen): `tmp` `3/4`. Back in the performance mode, `rol` `12`: hold step 6 and record.
5. `rol` `One`: press step 6 briefly three times.

**Expected:**
- 2 and 3: at `32` the hat hits are 62.5 ms apart, at `24` 83.3 ms, at `12` 166.7 ms and at `16`
  125 ms (±1.5 ms in a recording); a roll's hits line up with the kick on the beats.
- 4: at `3/4` the `12` roll hits are 222.2 ms apart (three in every four of the track's steps).
- 5: one hit per press.

**Record:** the smallest and largest interval of 8 roll hits at each rate in 2–4, and the hits per
press in 5.

## U18: slide

0.3's slide on Drum 1–3. Use a pattern and a kit you can spare, all tracks 16 steps long.

1. Internal sync, BPM 120, voice mode. Voice 1 (Drum 1) with a long, clearly pitched sound (a long
   amplitude decay, little pitch envelope). Voice 1's MIDI note (MIX sub-page, second screen) at 0,
   so that MIDI out sends the step notes. Voice 1 on steps 1, 5, 9 and 13 with step notes (`not` on
   the step page): step 1 a low note, step 5 an octave higher, step 9 the low note, step 13 a fifth
   above it.
2. Steps 5 and 13: `sld` `on`. Voice 1's oscillator page, second screen: `slt` 15. Press START and
   record 2 bars, with the MIDI monitor on DIN out.
3. `slt` 127, record 2 bars; `slt` 0, record 2 bars. Then `slt` 15 again.
4. Step 5: velocity (`vel`) 60. Record a bar with `sld` on step 5, then a bar with it `off`.
5. Voice 4 (snare) on step 1 with `sld` `on`, then `off`: listen.
6. Save the pattern and the kit. Install `LXR_V2_V1.7.img` (H13 step 1), load the kit and select
   the pattern; play it with the MIDI monitor on. Save the kit there (the same slot). Install
   `LXR_V2_LICHOMAT_0.3.img` again, load the kit and look at voice 1's `slt`.

**Expected:**
- 2: step 5 starts at step 1's pitch and glides up to its own note in about 60 ms; step 13 glides
  from step 9's note up to its own; steps 1 and 9 start at their own notes. Every hit restarts the
  envelopes as before. MIDI out sends each step's own note, one Note On per hit, as before.
- 3: at `slt` 127 the glide takes about 0.5 s (508 ms), the whole time to the next hit; at 0 there
  is no glide.
- 4: step 5 has the same level with `sld` on and off; only the pitch glides.
- 5: no difference: voices 4–7 ignore `sld`.
- 6: under 1.7 the pattern plays without glides, every step at its own note, and MIDI out sends the
  same notes as on 0.3. (In 1.7 a slide step with a probability plays at 100 %; this check gives
  none.) Back on 0.3 voice 1 shows `slt` 15: the kit keeps it through 1.7's load and save.

**Record:** the measured glide times in 2 and 3, whether the level changed in 4, and what 1.7
played and sent in 6.

## U19: version and kits

1. Switch the LXR on with 0.3 installed and look at the start-up screen. Check the update file's
   name on the card.
2. Load each factory kit and each kit of your own, one after the other, and write down `slt` of
   voices 1, 2 and 3 (their oscillator page, second screen).

**Expected:**
- 1: `LICHOMAT` and `v0.3 unofficial`; the file is `LXR_V2_LICHOMAT_0.3.img`.
- 2: values from 0 to 127. A kit saved before 0.3 may hold values from older firmware there
  (these bytes once held the voices' MIDI notes); they act only on slide steps, which only 0.3
  makes.

**Record:** the start-up screen, and `slt` of voices 1–3 for each kit.

## U20: CPU with the reverb

0.4's CPU load with the reverb on (plan v0.4 D41, amended by tracker Q34). Run H12 on 0.3 first. Its
step 3 `pk` (the highest of the 30 s, the heavy pattern with the delay on) is P, and P picks the
reverb's rate:

- **half rate if P ≤ 63.28;**
- **else half rate and lean** (no early reflections, and the wet right channel is the left).

The limit is 85 % less the reverb's estimated cost at half rate (18.03 %) and the DJ filter's
(3.69 %), `docs/lichomat/reports/v0.4-reverb-cost.md`. D41 also allowed the full rate for P ≤ 46.24
(its cost 35.07 %); since Q34 (2026-11-04) the reverb stays at half rate there too: at full rate the
tank's bass tail leans left (6–7 dB on a kick) and every kit and recipe is tuned at half rate. The
full-rate build exists (branch `v0.4-full`) in case the owner prefers it by ear.

A build for each outcome is ready, with the reverb's DC offset fix (E7.7): `build/images/po-H12/`
(tracker E7.9; `build/images/README.txt`). Install the one P picks and run U20 on it at once; no
other build is needed. Use H12 step 3's kit, pattern and BPM (140), on 0.4.

1. Open the FX page (SHIFT + step 15), then SHIFT + step 15 again for the reverb sub-page (first
   screen `lvl siz dec ton`, second screen `pre mod frz syn`): `lvl` 100, `siz` 127, `dec` 127.
   Keep the delay on in the slot as in H12. Press START, open the CPU page (SHIFT + step 12, as in
   H12 step 1) and read the values for 30 s.
2. The same with the DJ filter at 30: the performance mode (the second mode button), second screen,
   `djf` (knob 3) 30; then the CPU page again for 30 s.
3. The same with freeze on: in the performance mode SHIFT + step 3 (step 3's LED lights while SHIFT
   is held); then the CPU page again for 30 s.
4. Freeze off (SHIFT + step 3 again), `djf` 64, and `lvl` 0 on the reverb sub-page. Read the CPU
   page for 30 s.

**Expected:** `pk` below 95 and `ovf` 0 in steps 1–3, and no dropouts or clicks. In step 4 the
values match H12 step 3 within 2 points: at `lvl` 0 the reverb is not computed, nor the DJ filter at
64. If `pk` reaches 95 in steps 1–3, the next mode down (half rate → lean) is a fix-up before the
release: install the lean file from `build/images/po-H12/` and run U20 again on it.

**Record:** `CPU` and `pk` for each step, `Qmax` and `ovf`, the BPM, H12 step 3's `pk` (P), and the
rate of the build (the folder of `build/images/po-H12/` it came from, with its SHA-256).

## U21: reverb and freeze

0.4's reverb and freeze (plan v0.4 D36, D37). Use a pattern and a kit you can spare. Leave `syn`
`off`.

1. Internal sync, BPM 125, voice mode. Voice 4 (snare) on steps 5 and 13; voice 4's MIX sub-page
   (select button 8), second screen, `out` `FX`. On the FX page knob 1 (`typ`) `off`, `out` `St1`.
   On the reverb sub-page: `lvl` 100, `siz` 100, `dec` 90, `ton` 64, `pre` 10, `mod` 40. Press START
   and listen for 2 bars. Then turn `ton` slowly to 0, to 127 and back to 64, and `siz` and `pre`
   over their range.
2. While a tail rings, in the performance mode SHIFT + step 3. Keep SHIFT held for a moment and look
   at step 3's LED. Press STOP, then wait 60 s. Press START for 2 bars, then STOP.
3. SHIFT + step 3 again.
4. On the reverb sub-page, second screen: `frz` (knob 3) `on`, wait 10 s, then `off`.
5. From a controller or SendMIDI (as in U24 step 4: `ch` 1, `mrx` `all`): NRPN 99 = 127, wait 10 s,
   then NRPN 99 = 0. Then NRPN 98 = 40 and 100 (the level), and NRPN 116 = 20 and 110 (the decay),
   about 2 bars apart. A controller sends CC 99 = 0, CC 98 = the number, then CC 6 = the value,
   without CC 38.
6. Freeze on (SHIFT + step 3). Load another kit, look at `frz` on the reverb sub-page, then thaw.

**Expected:**
- 1: each hit leaves a stereo tail that dies away over about 6 s at `dec` 90. `ton` 0 is dark (a
  low-pass of about 1.5 kHz), 64 flat, 127 thin (a gentle high-pass of about 400 Hz); turning it
  gives no click, and the level stays about the same.
- 2: the tail holds with slow movement, with no growth, noise or clicks, for the whole 60 s (it
  loses about 0.3 dB a minute, too little to hear). Hits played while frozen are heard dry and do
  not enter the tail. With SHIFT held, step 3's LED is on while frozen.
- 3: the tail decays as set in 1; with SHIFT held, step 3's LED is off.
- 4: `frz` freezes and thaws as SHIFT + step 3 does, and SHIFT + step 3's LED follows it.
- 5: NRPN 99 = 127 freezes, 0 thaws; NRPN 98 sets `lvl` and NRPN 116 sets `dec`, and the display
  follows each.
- 6: `frz` stays `on` through the load (a live control, plan v0.4 D33). If that kit's `lvl` is 0,
  the tail goes silent: level 0 turns the reverb off.

**Record:** what was heard in 1–4, the LED in 2–4, the controller or command used in 5, and `frz`
after the load in 6.

## U22: rumble

0.4's rumble, the reverb ducked by a chosen voice (plan v0.4 D40). Use a pattern and a kit you can
spare.

1. Internal sync, BPM 125, voice mode. Voice 1 (kick) on steps 1, 5, 9 and 13, the other voices
   off; voice 1's MIX sub-page, second screen, `out` `FX`. On the FX page `typ` `off` (no delay).
   On the reverb sub-page: `lvl` 120, `siz` 110, `dec` 80, `ton` 20. SHIFT + step 15 once more for
   the next sub-page: `dck` (knob 1) `dr1`, `ddp` (knob 2) 110. Press START for 4 bars.
2. `ddp` 0 for 2 bars, then 127 for 2 bars, then 110.
3. BPM 140 for 4 bars.
4. `dck` `snr` (the snare is not playing) for 2 bars, then `off`.

**Expected:**
- 1 and 3: the tail swells between the kicks and ducks under each kick; no click where it ducks.
- 2: at `ddp` 0 a steady wash without ducking; at 127 the deepest ducking.
- 4: with `snr` (silent) and with `off` the tail does not duck.

**Record:** by ear, at 125 and at 140 BPM; compare with `build/demo/v04-7-rumble-stopa.wav`.

## U23: synced delay

0.4's tempo-synced delay (plan v0.4 D38). Use a pattern and a kit you can spare, all tracks 16
steps long. Leave the reverb's `lvl` at 0.

1. Internal sync, BPM 125, shuffle 0, voice mode. Voice 4 (snare) on step 1 only. Voice 4: MIX
   sub-page (select button 8), second screen, `out` `FX`. Open the FX page: SHIFT + step 15. Knob 1
   (`typ`) `del`, `out` `St1`, `d/w` about 50, knob 4 (`typ`, the delay type) `Del`; on the second
   screen `ton` about 100 and `fbk` about 60. SHIFT + step 15 once more (the reverb sub-page),
   second screen: `syn` (knob 4) `8d`. Press START and record 2 bars.
2. `syn` `off` for a bar, then `8d` again. SHIFT + step 15 twice (back to the delay's sub-page),
   second screen: turn `tim` and `rng` slowly over their range while it plays, for 2 bars.
3. External clock: BPM set to `MID`, the master's clock into DIN MIDI in as in H6 step 1. Master at
   125 BPM; start it and record. While it runs, change the master's tempo in steps of 1 BPM from 125
   to 130 and back to 125, about 2 bars per step.
4. Internal sync, BPM 120, `syn` `4d` (a 1/4 dotted, 750 ms, does not fit the line). Record 2 bars.
5. Knob 4 of the delay's sub-page `Pp` (ping-pong), BPM 130, `syn` `4` (461.5 ms, does not fit the
   ping-pong line). Record 2 bars.

**Expected:**
- 1: the echoes come 360 ms apart (a 1/8 dotted at 125 BPM, three steps; ±1.5 ms in a recording),
  the first 360 ms after the hit, so they fall on steps 4, 7, 10 and 13.
- 2: with `off` the echo time follows `tim` and `rng`; with `8d` it is 360 ms again, and turning
  `tim` and `rng` changes nothing. Switching `syn` gives no click.
- 3: the echoes stay three steps behind their hit at every tempo (360 ms at 125 BPM, 346.2 ms at
  130 BPM). They follow each tempo step with no zipper noise, no clicks and no wobble, while the
  clock settles and while it runs steady.
- 4: the time is halved to a 1/8 dotted: 375 ms apart.
- 5: the time is halved to a 1/8: the echoes are on a 230.8 ms grid.

**Record:** the smallest and largest interval of 8 echoes in 1, 4 and 5 (by a recording, or by ear
against the steps), what 2 did, and what was heard during the tempo steps in 3.

## U24: DJ filter

0.4's DJ filter on stereo outputs 1 and 2 (plan v0.4 D39). Use a pattern you can spare, all tracks
16 steps long. Record both outputs (or listen to each in turn).

1. Internal sync, BPM 125, voice mode. Voice 1 (kick) on steps 1, 5, 9 and 13, voice 4 (snare) on
   steps 5 and 13, voice 6 (closed hat) on all 16 steps. Voice 6: MIX sub-page (select button 8),
   second screen, `out` `St2`; the others stay on `St1`. Press START.
2. The performance mode (the second mode button), second screen: `djf` (knob 3), `djr` (knob 4).
   With `djr` 0, turn `djf` slowly from 64 to 0, back to 64, on to 127 and back to 64, about 4 bars
   each way. Then the same with `djr` 100.
3. `djr` 0. Turn `djf` quickly, in about half a second, from about 20 to about 110 and back, 10
   times.
4. NRPN 96 from SendMIDI or a controller. In the global menu note `ch` and set it to 1, `mrx`
   `all`. Send `sendmidi dev "Sonic Potions USB MIDI" ch 1 cc 99 0 cc 98 96 cc 6 20`, then, about
   2 bars apart, `sendmidi dev "Sonic Potions USB MIDI" ch 1 cc 6 64`, `cc 6 110` and `cc 6 64` the
   same way. A controller sends a 7-bit NRPN: CC 99 = 0, CC 98 = 96, then CC 6 = the value, without
   CC 38 (the LXR takes CC 38 as Drum 1's filter frequency). Set `ch` back.
5. `djf` 30. Load another kit, then the first one again.

Not in this build: the LFOs, velocity and p-locks cannot reach `djf` (it is not in their target
lists), so this check has no LFO step.

**Expected:**
- 2: left of the centre a low-pass that closes towards 0 (at 0 only the lowest bass is left), right
  of it a high-pass that opens towards 127 (at 127 almost nothing is left); 63, 64 and 65 sound as
  the unfiltered pattern. No click when `djf` enters or leaves 63–65. With `djr` 100 a resonant peak
  follows the cutoff. Output 2 (the hats) is filtered exactly like output 1.
- 3: no clicks; a jump from one side to the other passes through flat (about 3 ms).
- 4: each NRPN value acts as the knob would: 20 a low-pass, 64 flat, 110 a high-pass.
- 5: `djf` stays at 30 through both loads (a live control); `djr` takes each kit's value.

**Record:** by ear: the sound of each output in 2–4, any click, whether the display's `djf`
followed the NRPN in 4, and the controller or command used.

## U25: compatibility with fw 1.7

0.4's kit block and `GLO.CFG` against 1.7 (plan v0.4 D33–D35). Use a project and a kit slot you can
spare, and copy the project's folder (`PROJnn`) to the computer first.

1. On 0.4: voice 4 to the FX bus and on a few steps; on the FX page `typ` `del`, `tim` about 60,
   `fbk` about 60; on the reverb sub-page `lvl` 80, `siz` 50, `dec` 20, `ton` 30, `pre` 80, `mod` 0
   and `syn` `8d`; on the next sub-page `dck` `dr1` and `ddp` 50; on the performance page `djr` 90
   and `djf` 30. Save the kit (its slot) and the project. On the computer note the sizes of the
   kit's `.SND` file and of `GLO.CFG` in `PROJnn`.
2. Install `LXR_V2_V1.7.img` (H13 step 1). Load the kit and play the pattern.
3. Save the kit there (the same slot). Note the `.SND` file's size.
4. Install the 0.4 file again. Load the kit, play the pattern, and look at the reverb sub-page,
   `dck ddp`, and `djr`.

**Expected:**
- 1: the `.SND` file is 268 B, `GLO.CFG` 30 B (as with 0.3 and 1.7).
- 2: 1.7 starts without `glo.cfg error`, loads the kit and plays it with its own effect: the delay
  at its free time (`tim`), not synced, with no reverb and no DJ filter.
- 3: the `.SND` file is 255 B: 1.7 dropped the block.
- 4: the kit has the defaults again, because the block is gone: `lvl` 0, `siz` 100, `dec` 64, `ton`
  64, `pre` 10, `mod` 40, `syn` `off`, `dck` `off`, `ddp` 100, `djr` 0. The delay plays its free
  time. `djf` stays where the knob is.

**Record:** the file sizes (`.SND` after the 0.4 save and after the 1.7 save, `GLO.CFG`), what 1.7
played, and the values shown back on 0.4.

## U26: version and kit recipes

1. Switch the LXR on with 0.4 installed and look at the start-up screen. Check the update file's
   name on the card.
2. Build each of the four recipes of `docs/lichomat/kit-recipes-v0.4.md` (branch `timing-core`)
   from the text alone, play it and save it in a kit slot you can spare. Compare each with its
   render: `build/demo/v04-8-przepis-noise-wash.wav`, `v04-9-przepis-fm-drone.wav`,
   `v04-10-przepis-rumble-kick.wav` and `v04-11-przepis-dub-stab.wav`.

**Expected:**
- 1: `LICHOMAT` and `v0.4 unofficial`; the file is `LXR_V2_LICHOMAT_0.4.img`.
- 2: each recipe can be built with the names the display shows, and sounds like its render. The
  renders step the recipes' LFOs every 80 ms (the emulator's renderer cannot set an LFO target), so
  on the device the sweeps are smoother.

**Record:** the start-up screen, and a short note per recipe: how it sounded, and any name or value
in the text that did not match the device.

## U27–U32: sample-accurate triggering (0.5)

0.5 starts each voice at the sample of its event (spec
`docs/superpowers/specs/2026-10-31-sample-accurate-triggering.md` §10.1, tracker E6.10). Run these
checks on `LXR_V2_LICHOMAT_0.5.img`. U27–U29 need the same setup:

- the LXR's main output (output 1, stereo) recorded into a DAW at 44.1 or 48 kHz;
- for the MIDI checks (U28, U29), the DAW's MIDI on the same interface as the recording;
- the **click** on Drum 1 (voice 1), and for U27 step 2 its copy on Drum 2, built from
  `docs/lichomat/kit-recipes-v0.5.md`: oscillator `Sin`, `atk` 0, `dec` 0 (the shortest decay),
  the transient `Clk` at `vol` 127, the filter `off`, `vol` 127, `pan` −63, `out` `St1`, every
  other voice on `St2`. The click lasts about 2.9 ms. Save it in a kit slot you can spare.

Read the offsets at sample level in the DAW: zoom in until single samples show, and take the first
sample of each onset that rises clearly above the noise. With `trg smp` an onset is within one
sample of its place, a constant 128 samples (2.90 ms) after its event; with `trg blk` it is 64 to
128 samples after, a different amount at each hit, as in 0.4. `trg` is knob 4 of the global menu's
second sub-page (hold SHIFT and press step 12 until `kcm cki cko trg` shows).

## U27: sequencer onsets

0.5's onsets from the sequencer (spec S3, S4). Use a pattern you can spare, all tracks 16 steps long,
with the click kit.

1. Internal sync, BPM 120, shuffle 0. Voice 1 (the click) on all 16 steps, every other voice off.
   Set `trg` `smp`. Press START and record 2 bars. Then set `trg` `blk` and record 2 bars.
2. Voice 2 (the click's copy: `pan` +64, `out` `St1`, so it is the right channel of output 1) on
   steps 1, 5, 9 and 13, with `dly` +1 on the track page (select voice 2, SHIFT + the second mode
   button, the second screen `tmp hmt hmv dly`): one tick, 1.30 ms at 120 BPM (the core rounds the
   track delay to whole ticks). Voice 1 stays as in step 1. Record 2 bars with `smp`, then 2 bars
   with `blk`, and listen.

**Expected:**
- 1: with `smp`, the 15 intervals between 16 consecutive onsets are 125.0 ms within 2 samples, at
  either recording rate. With `blk` the intervals vary by up to about 64 samples (1.45 ms).
- 2: with `smp`, each of voice 2's hits comes 56–58 samples (at 44.1 kHz; 61–63 at 48 kHz, that is
  1.27–1.31 ms) after voice 1's, and the flam sounds the same on every hit. With `blk` the gap jumps
  between about 0 and 64 samples, and the flam flutters.

**Record:** the largest and the smallest of the 15 intervals in step 1, for `smp` and for `blk`;
the eight gaps of step 2 (two bars of four), for both.

## U28: MIDI in

0.5 starts a voice for a MIDI Note On at the arrival of its last byte (DIN) or of its USB transfer
(spec S9). The click kit, the LXR stopped, every voice on its own MIDI channel (voice n on channel n,
as in H8; `ch` on the voice's MIX sub-page, second screen). Voice 1's `nte` (the same screen) set to
`any`, or the clip's notes at the note it shows: a voice with a note set plays only that note.

1. The DAW plays a clip of 16 notes on voice 1's channel to the LXR's DIN MIDI in, through the MIDI
   interface, with uneven gaps of 30–200 ms. Record the LXR with `trg smp`, then play the clip again
   with `trg blk`.
2. The same over USB (the DAW's MIDI to the LXR's USB port, `Sonic Potions USB MIDI`).

**Expected:** with `smp`, every onset comes the same time after its note in the DAW: the spread of
(onset − note) is within the interface's own MIDI jitter, about 0.3 ms for DIN and about 1 ms for
USB (USB carries notes in 1 ms frames; every note of a transfer shares its time). With `blk` the
spread is about 1.45 ms larger.

**Record:** the spread for each of the four runs, and the mean offset (onset − note) with `smp`. The
DAW's MIDI offset can be set to that mean.

## U29: clock slave

0.5 as a MIDI clock slave (spec §4.5: a constant 2.90 ms behind the incoming clock). The click kit,
voice 1 on all 16 steps, every other voice off, BPM set to `MID`, `mrx` with R (for example `all`).

1. The DAW sends MIDI clock at 128 BPM to the LXR's DIN MIDI in, through the MIDI interface, and
   nothing to its USB port. If the DAW sends the clocks of one audio buffer together, set its buffer
   to 64 samples (see H6). Start from the DAW and record 4 bars with `trg smp`, then 4 bars with
   `trg blk`.
2. The same over USB: the clock to the LXR's USB port only.

**Expected:** with `smp`, from bar 2 on, the onsets lie on the DAW's 16th grid with a constant offset
and a spread at the level of U28's. With `blk` the spread is about 1.45 ms larger.

**Record:** the spread and the offset for each of the four runs, and the DAW's buffer size.

## U30: CPU with E6.10

0.5's CPU cost (spec §6, S19, S20). A note that does not start on a block boundary runs a control
step inside every block while it sounds, so both the mean and the peak rise. Use H12 step 3's kit,
pattern and BPM 140, with the reverb at the rate the 0.4 release chose (U20) and the delay in the
slot.

1. `trg` `blk`. Press START, open the CPU page (SHIFT + step 12, the page after `kcm cki cko trg`)
   and read the values for 30 s.
2. `trg` `smp`, the CPU page for 30 s.
3. Again with `smp`, after turning on LFO retrigger on voices 1–6, each LFO retriggered by its own
   voice: on voice n's LFO page (select button 7) `rtg` `vn` (`v1` for voice 1, … `v6` for voice 6).
   The CPU page for 30 s.

**Expected:** `pk` in step 2 at most about 3.7 points above step 1, and in step 3 at most about 4.7
above it. `pk` below 95 and `ovf` 0 in every step, with no dropouts or clicks. `CPU` (the mean) in
step 2 up to about 1.2 points above step 1. If `pk` goes past these limits or reaches 95, the fix-up
is a build that caps the splits at 3 (`-DVSCHED_SPLIT_CAP=3`, spec S20), and U30 runs again on it.
In that build a block in which more than three voices start a hit off the block boundary starts
those hits at the block, as 0.4 does; the voices that are only sounding go on unchanged. Your own
fallback is `trg blk`.

**Record:** `CPU` and `pk` for each step, `Qmax` and `ovf`, the BPM, and the reverb's rate of the
build (the release notes name it).

## U31: sound

0.5 must sound as 0.4, only on time. Listen with `trg smp`, then with `trg blk`, to:

1. a kick with the snap transient (`wav` `Snp` on the transient page, select button 5) at a high
   transient pitch (`frq` on the same page);
2. a Drum 1 acid line with slide steps (`sld` on the step page, `slt` on the oscillator page's second
   screen);
3. an LFO retriggered by its voice (`rtg`), as a pitch envelope;
4. the open and the closed hat on the same step, and on neighbouring steps;
5. p-locks on every step of a track;
6. humanize 8 ms on the hats (`hmt` on the track page).

Then switch `trg` while it plays, several times.

**Expected:** the same timbre in both modes: the snap and the attack unchanged, no clicks at
retriggers, the open hat choked by the closed one as in 0.4. Switching makes no glitch, with one
known exception: for about 1.5 blocks after a switch from `smp` to `blk`, a hit posted in `smp` can
retrigger a voice after a newer `blk` hit of the same voice, once, at the switch. One known
difference: an LFO retriggered by its voice whose target is applied when the LFO sends its value,
such as the drum filter cutoff, moves by up to 62 samples (1.4 ms) against the onset from hit to hit
(spec §4.5); a target the voice reads at its control step, such as the pitch EG's amount, does not.

**Record:** anything that differs between `smp` and `blk`, with the item number.

## U32: setting, files, card access

0.5's setting in `GLO.CFG` and its timing around card access (spec S18, §8).

1. Set `trg` `blk` and save the global settings as in 1.7 (the save page's global type). Power off
   and on, and look at `trg`.
2. Install `LXR_V2_V1.7.img` (H13's way back) and start it with the card, without saving the global
   settings there; then install the 0.5 file again, start it and look at `trg`. Set `smp` and save
   the global settings again.
3. While a pattern plays, save the pattern, the kit and the project. Then change the pattern while
   it plays, with kit autoload on (`kcm` `Aut`).

**Expected:**
- 1: `trg` shows `blk` after the restart.
- 2: 1.7 starts without `glo.cfg error` and loads everything; 0.5 loads everything again, and `trg`
  shows `blk`, as 0.5 saved it. (Had 1.7 saved the global settings, `trg` would show `smp`: 1.7
  writes 0 into that byte.)
- 3: no dropout or stuck note, and the timing before and after the saves as in U27. During a kit
  load a hit may start at the block, as in 0.4 (the voice scheduler counts such a hit as late,
  spec §5.3); the hits after it are on time again.

**Record:** pass or fail per step, and what `trg` showed in 1 and 2.

## U33–U37: microtiming and groove templates (0.6)

0.6 gives each step its own timing in ticks, each track a groove template, and keeps the played
offset when it records (spec `docs/superpowers/specs/2026-11-02-v0.6-microtiming-groove.md` §11.1,
tracker E6.2, E6.4, E6.5). Run these checks on `LXR_V2_LICHOMAT_0.6.img`, with `trg smp` unless a
step says otherwise. The setup is U27's: the LXR's main output (output 1, stereo) recorded into a DAW
at 44.1 or 48 kHz. U33 uses the click of `docs/lichomat/kit-recipes-v0.5.md` on Drum 1 (voice 1); U34
and U35 name their voices. At 120 BPM one tick is 1.302 ms (57.4 samples at 44.1 kHz, 62.5 at 48 kHz);
at 142 BPM it is 1.100 ms (48.5 samples at 44.1 kHz, 52.8 at 48 kHz). Read the onsets at sample
level, as in U27. A step's offset is
its onset minus its grid time; the grid time is the onset of a step that is not moved, plus the 16ths
between them (125.0 ms at 120 BPM, 105.6 ms at 142). `mic`, `tpl amt` and `rqn` are described under
"Where things are on the LXR".

## U33: microtiming

0.6's step microtiming `mic` (spec M1–M3, M14, M16). Use a pattern you can spare, all tracks 16 steps
long, with the click kit.

1. BPM 120, `trg smp`, shuffle 0, Drum 1 (the click) on all 16 steps, every other voice off. Set
   `mic` on steps 2, 4, 6, 8, 10, 12, 14 and 16 to +1, −1, +6, −6, +18, −18, +47 and −47. Press
   START and record 2 bars.
2. On step 6, turn `shf` from +1 to +2 and back. `mic` reads +18, then +6.
3. Set `trg blk` and record 2 bars.

**Expected:**
- 1: each of those steps sits at its tick count × 1.302 ms from its grid time (step 2 at +1.30 ms,
  step 12 at −23.4 ms, step 14 at +61.2 ms), within 2 samples; the odd steps sit on the grid.
- 2: as written.
- 3: the same offsets within 64 samples.
- In edit mode the bottom row shows the ms value (+18 = `23.4ms`).

**Record:** the eight offsets in 1 and 3.

## U34: templates

0.6's groove templates (spec M4–M6, §4.2). Any kit with a kick on voice 1 and a closed hat on voice 6
will do.

1. BPM 142, `trg smp`, shuffle 0. The kick on steps 1, 5, 9 and 13 (`tpl` `off`), the closed hat on
   all 16 steps with `tpl` `lay`, `amt` 100 (the track page's third screen of voice 6). Record 2
   bars.
2. `amt` 50, then 150; record 2 bars each.
3. Listen to every template on the hats with your own groove, with the kick straight.

**Expected:**
- 1: the hat's "e" (steps 2, 6, 10, 14) is 19.8 ms late and its "a" (steps 4, 8, 12, 16) 5.5 ms (18
  and 5 ticks); the other steps sit on the kick's grid. All within 2 samples.
- 2: at 50 %, 9.9 and 3.3 ms (9 and 3 ticks); at 150 %, 29.7 and 8.8 ms (27 and 8 ticks).
- 3: no clicks, no missing hats, and the kick unchanged.

**Record:** the offsets in 1 and 2, and which templates and amounts suit your tracks. They feed
`docs/lichomat/groove-recipes-v0.6.md` and maybe a later change of the template table (spec §4.2).

## U35: recording

0.6 records a note with its played offset (spec M19–M23, §7). The note's time is its arrival at the
LXR, and its offset is measured from where its step plays: the grid with the swing, the template and
`dly`.

1. BPM 142. For the DAW's grid to be the LXR's, run the LXR as a MIDI clock slave of the DAW over DIN,
   as in U29 (BPM `MID`, `mrx` with N and R, for example `all`). Voice 3 with a short sound (the
   click's values of the recipe on Drum 3 read best), on its own MIDI channel with `nte` `any` (as in
   U28), `mrt` off, its track empty, `tpl` `off`, `dly` 0 and shuffle 0. The DAW
   sends a clip of 16th notes on voice 3's channel over DIN, with steps 2, 6, 10 and 14 12 ms late,
   steps 4, 8, 12 and 16 6 ms early, and the rest on the grid. With `rqn off`, turn REC on, record
   one bar into the empty track and turn REC off. Then mute the clip, play the take back and record
   the audio.
2. The same with `rqn on`, into the empty track again: first remove the steps recorded in 1 (voice
   button 3, then each lit step button). Recording overdubs, and with `rqn on` it leaves a step's
   timing as it was.
3. The same with `rqn off` and `tpl` `lay` at 100 % on that track.
4. Play the hats by hand for a few bars with `rqn off`, and listen. The panel records through the
   performance mode's one-shot roll, as in H10: the roll rate `One`, and step button 6 plays voice 6
   (the closed hat) once per press.

**Expected:**
- 1: `mic` reads +11 on the late steps and −5 on the early ones (12.10 ms and −5.50 ms), each ±1 tick:
  at 142 BPM 12 ms is 10.9 ticks and 6 ms is 5.45, close to the rounding boundary, and a DIN Note On takes
  about 1 ms to arrive. The playback reproduces the clip within 0.7 ms plus the interface's MIDI jitter.
- 2: the steps on the grid, with `mic` 0.
- 3: `mic` −7 and −10, each ±1 tick (the played offset less `lay`'s 18 and 5 ticks), and the playback still
  matches the clip.
- 4: the take sounds as played.

**Record:** the `mic` values and the playback offsets of 1–3, and an impression of 4.

## U36: files and fw 1.7

0.6's pattern files (spec M11–M13, §5.4).

1. Save a pattern with `mic` values, a template and `amt` 70. Switch off and on: they are back.
   Repeat with a project save and load, and with the autosave `tmp.pat`.
2. Install fw 1.7 (H13). The pattern loads and plays each step at its nearest 1/8 step; `shf` shows
   the coarse values. Save it there and go back to 0.6: coarse only, template `off` (and `amt` 100).
3. Install 0.5 (`LXR_V2_LICHOMAT_0.5.img`). The 0.6 pattern of step 1 loads with its tempo,
   humanize and delay, and plays coarse.
4. A pattern without microtiming saved in 0.6 has the same size as in 0.5 (3,697 B on the card). With
   `mic` or a template it is 3,941 B.

**Expected:** as written. **Record:** pass or fail per step.

## U37: CPU

0.6's CPU cost (spec §8, M25). H12 step 3's kit, pattern and BPM 140, with the reverb at the rate the
0.4 release chose (U20) and `trg smp`. Read the CPU page for 30 s:

1. as in U30 step 2;
2. with a template on tracks 2–7 and `mic` set on every step (a value other than 0 on every step
   that plays). Do not save the pattern afterwards, or save it in a slot you can spare.

**Expected:** `pk` in 2 is at most 1.5 points above 1, below 95, with `ovf` 0 and no dropouts. (The
static count of the new code gives about 1.45 points for the worst block, all seven tracks stepping
at one boundary; the code the LXR runs is shorter.)

**Record:** `CPU` and `pk` for both.

## U38–U41: groove dynamics (0.7)

0.7 gives each track a velocity template and each project four own templates captured from a track,
and clears a track's microtiming (plan `docs/superpowers/plans/2026-11-04-v0.7-groove-dynamics.md`
V7-1–V7-24, tracker E6.26–E6.36). Run these checks on `LXR_V2_LICHOMAT_0.7.img`, with `trg smp`. The
setup is U27's: the LXR's main output (output 1, stereo) recorded into a DAW at 44.1 or 48 kHz, and
for U38 also the LXR's MIDI out on DIN. U38 uses the click of `docs/lichomat/kit-recipes-v0.5.md` on
Drum 1 (voice 1); U39 and U40 build on U35's setup. A velocity template lowers each of the sixteen
16ths of a bar by its value in dB times the depth `vdp` (0 % none, 200 % twice the dB), from the step's
own volume; the velocity is `127 × 10^(dB/20)` for a step at 127, rounded, at least 1. `vtp vdp sav`,
`us1`–`us4`, `clear [micro]?` and the `vol` switch are described under "Where things are on the
LXR".

## U38: velocity templates

0.7's velocity templates (plan v0.7 V7-2, V7-4). A step's velocity changes a voice's loudness only when
the voice's `vol` (velocity → volume, the voice's modulation sub-page, screen `dst amt vol`) is on;
MIDI out and the velocity modulation get it either way. Setup as U33: the click on Drum 1, the main
output and the LXR's MIDI out recorded into the DAW.

1. BPM 120, `trg smp`, shuffle 0. Drum 1 (the click) with `vol` on, velocity modulation `amt` 0, and on
   its MIX sub-page (select button 8) the volume `vol` at 64 and `drv` 0, on all 16 steps at volume
   127, every other voice off. (At the volume 127 of the recipe the click's loudest hit reaches the
   clip, 32,750 of 32,767 in the emulator, and would read the soft hits too loud; at 64 it peaks at
   about half.) On its track page's fourth screen set `vtp` `of8`, `vdp` 100. Press START and record 2
   bars of audio and MIDI.
2. `vdp` 50, then 200; record 2 bars each.
3. The closed hat (voice 6) with your own sound on all 16 steps, `vol` on (on output 1, MIX `out` `St1`;
   voice 7, the open hat, off: on the shared hat voice it replaces the closed hat): listen to `of8`, `ful`,
   `dep` and `qtr` at 100 %, then turn `vdp` from 0 to 200 while it plays.
4. Switch voice 6's `vol` off: the template no longer changes the hats' loudness.
5. Save the pattern. Install 0.6: it loads and plays at the steps' own volume (no velocity template). Go
   back to 0.7.

**Expected:**
- 1: each hit's peak, against step 3's, is the `of8` row within 0.5 dB: steps 1, 5, 9, 13 −10 dB, step 2
  −15, 3 0, 4 −14, 6 −14, 7 0, 8 −13, 10 −16, 11 0, 12 −14, 14 −15, 15 0, 16 −13. The MIDI Note On
  velocities are 40, 23, 127, 25, 40, 25, 127, 28, 40, 20, 127, 25, 40, 23, 127, 28.
- 2: at 50 %: 71, 54, 127, 57, 71, 57, 127, 60, 71, 51, 127, 57, 71, 54, 127, 60 (−5, −7.5 … dB); at 200 %:
  13, 4, 127, 5, 13, 5, 127, 6, 13, 3, 127, 5, 13, 4, 127, 6. Each level within 0.5 dB of
  20·log10(velocity / 127). (At 200 % the table's −32 dB of step 10 is velocity 3, −32.5 dB: the
  integer velocity counts.)
- 1, 2: the soft hits may read up to about 0.15 dB below these values: fw 1.7's drive stage is a slight
  expander even at `drv` 0. The emulator measured each hit at most 0.12 dB (100 %), 0.08 dB (50 %) and
  0.15 dB (200 %) from `20·log10(velocity / 127)`, and at most 0.24 dB (100 %) and 0.11 dB (50 %) from
  the table.
- 3: no clicks, no missing hats; the sweep changes smoothly, a step at a time. A hat with its distortion
  up squeezes the soft hits: the emulator's init hat reads them up to 3 dB louder than the table.
- 4, 5: as written.

**Record:** the levels and velocities of one bar in 1 and 2, and which template and depth suit your hats.

## U39: own templates from a recording

0.7's own templates (V7-6–V7-12, decision Q36: the capture takes what plays).

1. As U35 step 1 (BPM 142, the LXR a MIDI clock slave of the DAW, voice 3 with the click and `vol` on, its
   track empty, `tpl` and `vtp` `off`, `rqn off`), but the clip's late steps 2, 6, 10, 14 at velocity 60,
   its early steps 4, 8, 12, 16 at velocity 90 and the rest at 127. Record one bar.
2. On voice 3's track page, fourth screen, with the pattern playing: turn the encoder to `sav`, press it,
   turn it to `us1` (the bottom row reads `push: save` and `us1`) and press it again. `sav` reads `---`.
   Listen while you press: the capture writes the card while the pattern plays.
3. Mute voice 3 (the performance mode: the second mode button, then voice button 3; the first mode button
   goes back), so that its take does not sound on top of voice 4. Voice 4 (a short sound with little or no
   noise, `vol` on, on output 1: MIX second screen `out` `St1`) on all 16 steps at volume 127, `tpl` `us1`
   at 100 % and `vtp` `us1` at 100 %. Record 2 bars, and watch voice 4's Note Ons on the LXR's MIDI out in
   the MIDI monitor.
4. Save the pattern, switch off and on: voice 4 plays the same. Save the project, load another and this
   one again: the same.
5. Install 0.6: the pattern loads; voice 4 plays on the grid at 127 (`tpl` reads `off`). Go back to 0.7.

**Expected:**
- 1: `mic` as U35 1 (+11 on the late steps, −5 on the early ones, each ±1 tick).
- 2: the capture while the pattern plays: no gap or stutter in the sound, and no new `ovf` on the CPU
  page.
- 3: voice 4 plays the clip's timing (late steps 12.10 ms, early −5.50 ms, ±1 tick) and its levels, each
  within 0.5 dB: the late steps −7 dB, the early −3 dB, the rest 0 dB; its Note On velocities are 57, 90
  and 127.
- 4, 5: as written.

**Record:** the offsets, levels and MIDI velocities of 3, pass or fail of 2, 4 and 5.

## U40: clearing a track's microtiming

0.7's clear page (V7-14).

1. After U39 step 1 (voice 3's take with `mic` +11 and −5), set voice 3's `tpl` to `lay`.
2. Hold SHIFT, press COPY, turn the encoder until the LCD reads `clear [micro]?` (the other targets clear
   the kit, the track, the pattern or an automation track), press the encoder. Release SHIFT.
3. Look at voice 3's steps on the step page, then play.

**Expected:** every step of voice 3 reads `mic` 0 and `shf` 0; `tpl` still `lay`, `vtp` and the flams
unchanged; the take plays on `lay`'s grid; voice 4's `tpl us1` is unchanged.

**Record:** pass or fail.

## U41: CPU

0.7's CPU cost (V7-21, decision Q37). H12 step 3's kit, pattern and BPM 140, with the reverb at the rate
the 0.4 release chose (U20) and `trg smp`. Read the CPU page for 30 s:

1. as in U37 step 2 (a template on tracks 2–7, `mic` on every step);
2. the same with `vtp` `of8` on all 7 tracks and `tpl` `us1` on tracks 2–7 (after loading H12's project its
   own templates are empty: first capture track 2, which has `mic` on every step, into `us1` with `sav`).
   Do not save the pattern afterwards, or save it in a slot you can spare.

**Expected:** `pk` in 2 at most 1.5 points above 1, below 95, with `ovf` 0 and no dropouts. (The static
count of the new code's longest path gives about 1.10 points for the worst block, all seven tracks
stepping at one boundary; the code the LXR runs is shorter.)

**Record:** `CPU` and `pk` for both.

## U42–U45: the pattern generator (0.8)

0.8's generator writes ordinary steps into the track of the selected voice (plan
`docs/superpowers/plans/2026-11-11-v0.8-groove-generator.md`, spec
`docs/superpowers/specs/2026-11-11-groove-generator-design.md` §3–§10, tracker E10.2–E10.16). Run these
checks on `LXR_V2_LICHOMAT_0.8.img`. **They need the LXR alone**: no DAW, no computer; you read the step
LEDs, the display and the sound. The generator's screens and rules are under "Where things are on the
LXR".

Setup for U42–U44, and for U45 where it says so:

- Internal sync, BPM 128 (a bar is 1.875 s), shuffle 0, `trg smp`. A pattern you can spare, empty, every
  track 16 steps long. Select it, and do not save it until U45.
- Voice 1 (kick) on steps 1, 5, 9 and 13 (the first mode button, then the step buttons). It stays the
  source of the generator's `src` 1 in every check: the generator keeps `sub` and `prc` off these four
  steps.
- Voice 6 (closed hat): check its `vol` (velocity → volume; select button 3, screen `dst amt vol`) and
  switch it off, so that you see the generator switch it on. Voice 7 (the open hat) shares that switch
  and stays empty.
- Voice 2 needs a short, kick-like sound for U43: the new kit ECHO (slot 52 of the kits; its Drum 2 is
  one), or any kit whose Drum 2 is tuned like a soft kick. Voices 3, 4 and 5 can keep any sound; voice 5
  should be a long one (noise, a riser).
- "Screen 5" is `typ sty den lev`, "screen 6" `var not sed und`, "screen 7" `src shf`. With a voice
  selected, SHIFT + the second mode button opens the track page on `len stp rot mrp`; the fifth press is
  screen 5. To change a value: knob 1–4 of its screen, or turn the encoder onto it, push (edit mode),
  turn, push.
- "Lit steps" are the step LEDs of bar 1 on the track page. Every bar of a generated track shows the
  same steps, except where a step has a condition; the LEDs show it, the sound tells whether it plays.
  Bars are counted from START (bar 1); against the kick there are four hits to a bar.

## U42: hats from the generator

The generator's live editing, the same-value rule and `und` (G2, G4, G11–G13; spec §3, §4.1, §10 addendum).

1. Select voice 6 and open screen 5. It reads `TYP sty den lev` over `--- 0 0 0`. Push on `typ`, turn to
   `hat` (the bottom row reads `hat ghosts`), push. Press START and listen for 8 bars. Turn the encoder on
   to screen 6 and look at it.
2. While it plays, one change at a time, each back to the value it had (screen 6 for `sed` and `var`,
   screen 5 for `den` and `lev`):
   - `sed` 0 → 10 → 0;
   - `den` 7 → 3 → 7;
   - `lev` −15 → −25 → −15;
   - `var` +1 → +2 → −2 → +1; let each play for 8 bars.
3. Same value, then a different one. Set `den` to 16 (all steps of the bar are lit). On the step page (the
   first mode button) press step 2 of bar 1: it goes off and the LED goes dark. Back on screen 5 (SHIFT +
   the second mode button, five times), turn `den` one click further to the right (it is at its end).
   Then on screen 6 turn `sed` 0 → 1 and back to 0, and turn the encoder back onto `den` (screen 5) and
   set it to 7.
4. Turn the encoder on to `und` (screen 6), push, turn one click (the bottom row reads `push: undo`),
   push. Do not save the pattern before this step.
5. Style 0 on your own accents. Voice 6 is empty after 4 and `typ` still reads `hat`: set `typ` to `---`
   (push, turn, push). On the step page draw voice 6 on steps 3, 7, 11 and 15 of bar 1 (velocity 127; set it
   on the step page if a new step comes lower). Back on screen 5 set `typ` to `hat` again. Then on screen 6
   turn `sed` 0 → 3 → 0.

**Expected:**
- 1: screen 5 shows `hat 1 7 -15`, screen 6 ` +1 0 0 ---`. Lit steps 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 14 and
  15 (12 of 16): the offbeats 3, 7, 11 and 15 are the loud hits, the rest soft ghosts (velocity 16–25).
  Page up and page down show bars 2–4 with the same steps. Voice 6 plays 11 hits a bar in bars 1–4 and
  12 in bars 5–8 (step 8 has the condition `2:2`), the same every 8 bars. Voice 6's `vol` is on now.
- 2: the changes are written at once, without a gap or a stutter in the sound:
  - `sed` 10: lit steps 2, 3, 5, 6, 7, 8, 10, 11, 12, 13, 15 and 16 (steps 2, 5, 6, 8, 10, 12, 13 and 16
    are the ghosts, step 5 plays only in bars 5–8); back at 0 the first layout is back, step for step.
  - `den` 3: lit steps 3, 6, 7, 10, 11, 12, 14 and 15 (8 of them): the ghosts 6, 10 and 12 are three of
    the seven ghosts of `den` 7, and the conditional ghost is now step 14 (bars 5–8 only); 7 hits a bar
    in bars 1–4, 8 in bars 5–8. Back at 7 the ghosts return at their places.
  - `lev` −25: the same lit steps, the ghosts much quieter (velocity 5–8), the loud hits unchanged; back
    at −15 as before.
  - `var` +2: step 9 is lit too (13 lit steps), a second conditional ghost: bars 5–8 and 13–16 have 13
    hits, bars 1–4 and 9–12 have 11. `var` −2: steps 4 and 5 play only in bars 1–4 and 9–12: 11 hits in
    those, 9 in bars 5–8 and 13–16. `var` +1: as in 1.
- 3: with `den` 16 all 16 steps are lit; step 2 off by hand stays off after the extra click on `den`
  (no regeneration, and the LED stays dark). `sed` 1 writes the track again: step 2 is lit again and the
  ghosts have other velocities. After `sed` 0 and `den` 7 the layout of 1 is back.
- 4: voice 6 has no steps (the step LEDs are dark, voice 6 is silent), `und` reads `---`, edit mode is
  over, `typ` still reads `hat`, and voice 6's `vol` is still on.
- 5: after `typ` `hat` screen 5 reads `hat 0 7 -15`: style 0, not 1, because the track has your accents.
  Lit steps 2–8, 11, 12, 14, 15 and 16: your steps 3, 7, 11 and 15 stay at 127, the others are ghosts
  (velocity 16–28), and step 5 plays only in bars 5–8 (`2:2`). `sed` 3: lit steps 2, 3, 4, 6, 7, 9, 10, 11,
  12, 14, 15 and 16, your four still the only loud ones. Back at `sed` 0 exactly the layout of the first
  `hat`, step for step (the generator does not take its own steps for your accents).

**Record:** pass or fail of 1–5; the `sty den lev` you like; whether −15 dB is too loud or too soft.

## U43: ghost kicks, percussion, propagation

The other four types (spec §4.3, §4.5, §10), with the kick of U42's setup on voice 1.

1. Voice 6: `sty` 1 (screen 5; `sed` is 0 after U42): it writes the hats of U42 step 1 again.
   Voice 2 (a short kick-like sound): `typ` `sub` (the bottom row reads `ghost kick`; screen 5 reads
   `sub 1 3 -8`). Press START. Look at the lit steps and listen for 4 bars.
2. Then `sty` 2, 3, 4, 5, 6, 7 and 8 in turn, 2 bars each; in 8 also `den` 5, back to 3.
3. `sty` 1 again, `var` +2 for 16 bars, then `var` −1 for 16 bars, then `var` 0.
4. Voice 3: `typ` `prc` (`prc 1 3 -13`), 8 bars; then `var` −1 for 8 bars, and `var` +1.
5. Voice 4: `typ` `prp` (`prp 1 4 -15`, `src` 1: screen 7 reads `1 0`), 4 bars; then `src` 6 and `shf` +5
   (screen 7), 8 bars.

**Expected:**
- 1: lit steps 4, 7, 12 and 15 in every bar, never 1, 5, 9 or 13; steps 4 and 12 are soft ghost kicks
  (velocity 51, −8 dB), steps 7 and 15 full (127). Voice 2's `vol` is on.
- 2, lit steps (`sed` 0; the soft hits, then the loud ones):

  | `sty` | soft | loud |
  |---|---|---|
  | 2 | 12 | 15 |
  | 3 | 7 | 15 |
  | 4 | 4 | 12 |
  | 5 | 8 | 16 |
  | 6 | 4, 7, 8, 12 | 15, 16 |
  | 7 | bars 1, 3: as `sty` 1; bars 2, 4: 4, 10, 12 | bars 2, 4: 7, 15, 16 |
  | 8 (`den` 3) | 4, 7 | 8 |
  | 8, `den` 5 | 4, 7, 8, 12 | 14 |

  In 1–7 turning `den` changes nothing. In 7 bars 2 and 4 have 6 hits and bars 1 and 3 have 4.
- 3: `var` +2: bar 4 gets soft hits on steps 14 and 16 (lit), played only in bars 8 and 16: 6 hits in
  those bars, 4 in the others. `var` −1: step 4 of bar 4 plays in bars 4 and 12 and not in 8 and 16:
  3 hits there. `var` 0: all 4 hits in every bar.
- 4: lit steps 3, 4, 7, 8 and 10 in bars 1 and 3; 3, 4, 7, 8 and 16 in bars 2 and 4 (an accent moved from
  step 10 to step 16 in the second bar); steps 4, 8, 10 and 16 are loud, steps 3 and 7 soft (the step
  before an accent, none before the accent on 10, since step 9 is a kick step). Bar 4 also has step 15
  (`var` +1), played in bar 8 only: 6 hits in bar 8, 5 in the others. `var` −1: step 16 in bar 4 is silent
  in bar 8, 4 hits there. Voice 3's `vol` is on.
- 5: first `prp 1 4 -15`: voice 4 plays the kick: lit steps 1, 5, 9 and 13, all loud. After `src` 6 and
  `shf` +5: voice 4 plays voice 6's rhythm 5 steps later, at the hat's velocities: lit steps 1, 3, 4, 7, 8,
  9, 10, 11, 12, 13, 15 and 16, loud on 4, 8, 12 and 16, step 13 played in bars 5–8 only; voice 4's `vol`
  is on.

**Record:** pass or fail of 1–5; which styles are worth keeping.

## U44: rare hits over 16 bars

The rare hits of a phrase (spec §4.4; tracker E10.2). Voice 5 should be a long sound (noise, a riser).
Mute voices 2–4 and 6 if they hide it (the performance mode, the second mode button: the voice buttons
mute and unmute; the first mode button goes back).

1. Voice 5: `typ` `rar` (`rar 1 2 0`). Press START and count 16 bars (64 kicks, 30 s).
2. `den` 3 for 16 bars, then `den` 4 for 16 bars (screen 5).
3. `sty` 2, `den` 1 (screen 5): 16 bars. Press STOP and START, 16 bars again.

**Expected:**
- 1: one lit step on voice 5, step 1 of bar 4 (page to bar 4); it sounds at the start of bar 8 and at the
  start of bar 16, and nothing else in the 16 bars.
- 2: `den` 3: bar 8 as before, and in bar 16 a fast stutter on beat 3 on top of the hit at its start: steps
  9–12 of bar 4 are lit too, each a ratchet ×4 (16 fast hits). `den` 4: the stutter plays in bar 8 too.
- 3: one lit step on voice 5, step 1 of bar 1; one hit at the start of bar 1 and nothing in bars 2–16.
  After STOP and START the count begins again: the hit comes at the start of the first bar.

**Record:** pass or fail of 1–3; the bars in which voice 5 sounded.

## U45: saving, other firmware, CPU

The generated tracks are plain steps (spec §1, §3 "Zapis"; plan Draft deviations 3 and 4, G4, G11).

1. After U42–U44 save the pattern (a slot you can spare) and the kit (the generator switched on `vol`
   of voices 2, 3, 4 and 6). Select another pattern, then this one again. (A 4-bar track makes a pattern
   change wait for the end of the loop.)
2. Select a third, empty pattern. Voice 6: the screens still read `hat`; turn `sed` 0 → 1. Do not save.
   Select the saved pattern, then this third one again.
3. Switch the LXR off and on and load the saved pattern and the kit (or let kit autoload do it); play it.
   Look at screen 5 of voice 6.
4. Install `LXR_V2_LICHOMAT_0.7.img` and play the saved pattern; then `LXR_V2_V1.7.img` (H13 step 1) and
   play it, saving nothing (its editor turns a condition into 100, U12); then 0.8 again and play it.
5. Back on 0.8: all seven tracks play (voice 7: `typ` `hat`); BPM 140. Turn `sed` quickly back and forth
   on voice 7 for 10 s (every click writes a track). Then open the CPU page (SHIFT + step 12, as in H12
   step 1) and read it for 30 s.

**Expected:**
- 1: after the change and back, every generated track plays as before; the kit's `vol` of those voices
  is on (voice page, `dst amt vol`).
- 2: the screens of voice 6 still show the last settings, and the first `sed` change writes the hats into
  the third pattern. After the pattern change and back that pattern's voice 6 is empty again: an
  unsaved track is gone (as an unsaved edit is in fw 1.7). The saved pattern still plays as in 1.
- 3: the saved pattern plays as before; screen 5 of every voice reads `---` (the settings are not saved).
- 4: 0.7 plays the pattern the same (it has no generator screens: the encoder stops at `sav`). fw 1.7
  plays the conditional steps on every pass: voice 6's step 8 in every bar (12 hits a bar), and voice 5's
  hit of `rar` every 4 bars instead of every 16. 0.8 plays it as in 1 again.
- 5: no dropout, click or stutter while turning; on the CPU page `ovf` 0, no dropouts. The CPU page cannot
  be open while you turn (the knobs do nothing on it), so `pk` shows the second after the turning at
  best: it is not a limit here; `Qmax` shows whether the turning queued events.

**Record:** pass or fail of 1–5; `CPU`, `pk`, `Qmax` and `ovf` of 5, with the BPM.

## U46–U49: what they became

They checked 0.9's PLAY screen `djf ech sct scd`, which 0.12 replaces. Do not run them any more; their
place is taken by:

| 0.9 | Checked | Now |
|---|---|---|
| U46 | the PLAY screen, the DJ filter, `scn` after the CPU page | U51 |
| U47 | scatter, `sct` and `scd` | U52 (new scatter, four knobs) |
| U48 | the delay send `ech` and the throw | U53 (the throw goes into `dub`; `ech` is gone) |
| U49 | undo | U54 |

## U50–U56: playing live (0.12)

Run these on `LXR_V2_LICHOMAT_0.12.img` with **a project of your own** and its kits; the LXR alone, no DAW.
Before U50 save the project and the pattern you play (U54 goes back to that save). Internal sync, any BPM.
"PLAY" is the second mode button without SHIFT. What the owner has already confirmed is in the run sheet.

## U50: start, CPU and the guard

1. Install the file. The start-up screen shows `LICHOMAT` and `v0.12 unofficial`; your project plays as before.
2. On PLAY turn `voi`, `dub` and `drt` to 127, then `wrp` (third screen) to 127. SHIFT + step 12 until the
   display shows `CPU ..% pk ..%`; read it for 30 s.
3. If an effect goes away by itself for about two seconds or more, that is the guard. The beat goes on
   without a crack, and the effect comes back by itself.

**Record:** pass or fail of 1–3; `CPU`, `pk`, the kit and the BPM; which effect the guard took, if any.

## U51: the PLAY screens and the effects

1. Press the second mode button four times: `djf dub voi drt`, `gst rol tri gap`, `bpm rrt wrp mrp`, `srt`. Once
   more: the first screen again.
2. `djf` to the left: darker; to the right: thinner; 64: flat. No clicks.
3. `voi`, `dub`, `drt`, `wrp`, one at a time, from off to the end and back: the beat stays in front all the
   time; at 0 (`wrp`: 64) the sound is as it was. `dub` past 96 keeps repeating by itself but stays under
   the mix.
4. SHIFT + step 12, five times from another page: `SCN` with `bar` (or your setting).

**Record:** pass or fail of 1–4; what you like, what not.

## U52: scatter in four parts

1. `gst`, `rol`, `tri`, `gap`, one at a time, from 0 to 127 over a few bars: each is heard from its first
   steps on and in every bar. The first 16th of each bar stays; the kick stays until `gap` 85.
2. Back to 0: the pattern plays as written from the next 16th on.
3. Mute the hats, then the snare, and turn each knob again: another voice takes the part over.

**Record:** pass or fail of 1–3; what sounds useful, what does not.

## U53: the throw and the freeze

1. `dub` 0. Hold SHIFT, press and hold step 4 on one snare hit (its LED on), release both: only what
   played meanwhile echoes, and the echoes fade.
2. SHIFT + step 3 with some reverb or `voi`: the tail stands still. Again: it fades.

**Record:** pass or fail of 1–2; any click when the throw starts or ends.

## U54: the ways home

Turn several knobs of the first two screens and `wrp` up before each step. Only they go home; `bpm`, `rrt`, `mrp`
and `srt` stay as they are.

1. SHIFT + step 5: those knobs home at once, the tails cut, the freeze off.
2. SHIFT + step 6, held for four bars: the kick goes out and the groove tightens. Release: a short hole,
   then the whole pattern with the kick on the one, the knobs home. Released in a bar's last beat, it lands one
   bar later.
3. SHIFT + step 7: the knobs move home by themselves and arrive at the start of a phrase. Once more, on
   the way: they arrive at the next bar.
4. Change a few steps of a voice without saving, turn some knobs up, then SHIFT + step 8: the pattern is
   back at its last save, the knobs home; mutes, `tmp`, `swg` and the templates stay.
5. SHIFT + steps 1 and 2 on PLAY: nothing moves. Step 8 alone still holds the fill.

**Record:** pass or fail of 1–5.

## U55: the rhythm page

1. In voice mode press the button of the voice that is already selected: `clv len dst swg`. Again: its sound.
2. `clv` through the list: each rhythm plays, the step LEDs show it. `---`: your own steps are back.
3. `len` 12, then 16; `dst` 5; `swg` 60; on the second screen `rot` 3. The kick stays in place.
4. A step button on top of a clave sets or clears that step. Save the pattern, select another one, come
   back: it plays as you left it.

**Record:** pass or fail of 1–4.

## U56: saving while playing

On a spare project, not on yours: play with some effects up and save the project.

**Expected:** at the end of the save it can buzz briefly, as in fw 1.7; then it plays on, and the project
loads as saved.

**Record:** pass or fail; how long the buzz was.

## U57–U61: kinds of the void, the kick by hand, the CPU peak (0.13)

Run these on `LXR_V2_LICHOMAT_0.13.img` with **the project, kit and pattern that gave 70 and 92 on 0.12**; the LXR
alone. Save the pattern first.

## U57: CPU and pk against 0.12

1. The start-up screen shows `v0.13 unofficial`; your project plays as before.
2. On PLAY turn `voi`, `dub`, `drt` and `wrp` to 127. SHIFT + step 12 until the display shows `CPU ..% pk ..%`;
   read it for 30 s. 0.12 showed 70 and 92; the simulator expects less, above all in `pk`.
3. Back to PLAY, SHIFT + step 1, and read it again; so for `screech`, `metal` and `roar`. About 1 point more
   than `room` is expected.

**Record:** `CPU` and `pk` for each of the four kinds, the kit and the BPM; whether an effect went away by itself.

## U58: the kinds of the void

1. `voi` at 90, then SHIFT + step 1 four times: `void: screech`, `metal`, `roar`, `room`. Each change is without a
   click or a jump in level, and `room` sounds as in 0.12.
2. Each kind for a minute at 64, 90 and 127, once with your darkest kit: the beat stays in front, nothing hurts.
3. A kind other than `room`, then SHIFT + step 5: the knobs go home, the kind stays. After switching off and on: `room`.

**Record:** pass or fail of 1–3; for each kind keep, change or drop, and what is wrong with it.

## U59: the kick out by hand

1. Playing, SHIFT + step 2, hold step 2 for two bars, let go a moment before the one: `kick out`, only the kick is
   silent; `kick on the 1`, and it is back exactly on the one.
2. The same, let go just after the one (in the first 16th): `kick on the 2`, and it is back on beat 2 of that bar.
3. Stopped, SHIFT + step 2: `not playing`; after START the kick plays.

**Record:** pass or fail of 1–3; whether the way it comes back suits you.

## U60: the help and the words

1. On PLAY hold SHIFT alone: steps 1–8 are lit, soon `5home 6land / 7morph 8undo`, about 2 s later `1void 2kick /
   3freeze 4throw`, and so in turn. Let go: the names of the knobs.
2. Turn `voi` up, hold SHIFT: steps 5 and 7 blink. SHIFT + step 7: `morph .. bars` counts down to `home`; a knob
   turned meanwhile brings the names back.
3. Leave a voice page on its second screen (`slt`): PLAY opens on `djf dub voi drt`, the rhythm page on `clv len
   dst swg`.

**Record:** pass or fail of 1–3; whether the help comes too soon, too late or in the way.

## U61: buttons, LEDs and jacks after a card load

0.13 has a new handler for the timer behind the buttons, the LEDs and the trigger pulses.

1. While playing, load a kit, then save a kit to a spare slot, three times each.
2. After each: the step LEDs run and blink at their usual speed, a tap and a hold of a button do what they did, the
   display is clean. With something on the clock out: the pulses are as before.
3. Play for ten minutes with noisy voices (hats, snare): no click, no gap.

**Record:** pass or fail of 1–3; what was odd and after which load.

## U62–U67: the bed on the knobs (0.14)

Run these on `LXR_V2_LICHOMAT_0.14.img` with **a project of your own** and the kits you know best; the LXR alone. Save the
pattern first.

## U62: the display and the CPU

1. The start-up screen shows `v0.14 unofficial`; your project plays as before.
2. Playing, press the second mode button 30 times, slowly and fast, and hold SHIFT in between: the names are always whole
   (`DJF dub voi col`, `MOV gat snd drt`), never `jf` or `*.F`.
3. SHIFT + step 12 until `CPU ..% pk ..%`, on the heaviest kit, 30 s each: all knobs home (the simulator says
   38–41/49–53); `voi` 64, `snd` 40, `mov` 40 (57–60/70–74); all but `djf` at 127 (68–71/81–86); `djf` at 30 too (73–76/85–90).
4. The same with rolls: `rrt` 16; on PLAY hold as many of steps 1–7 as one hand can, keep them down, and with the other
   hand SHIFT + step 12 until the CPU page shows: the rolls go on and `pk` has them (on that page the steps start none).
   Then the same at `rrt` 32. Listen for a click or a late hit.

**Record:** pass or fail of 1–2 and 4, and what a wrong display looked like; `CPU` and `pk` of each, the kit and the BPM.

## U63: `voi` and `col`

1. `voi` from 0 to 127 over a few bars: it is there from the first steps on and grows evenly, and the kick stays in front.
2. `voi` 64, `col` from end to end: dark and low, the middle, all air. No click, no whistle.
3. The same on three kits: is 64 the right amount on each?

**Record:** pass or fail of 1–2; where `voi` stands when it is right for you, per kit.

## U64: home and back

1. From power-up, playing, on PLAY (the second mode button): BAR < brings in a quiet bed, once more and it is gone. Then
   a few knobs up for two bars, `djf` too, and BAR <: dry at once. BAR < again: all is back but `djf`, which stays open.
2. BAR >: the bars count down in the display's right corner, and on the line of four bars the knobs are home. BAR >
   again: they come back in the same way. Pressed twice: on the next bar line.
3. Turn one knob while the others go home: it stays where you put it.

**Record:** pass or fail of 1–3; whether the keys lie well in the hand.

## U65: the break and the change of kit

1. `voi` 64. Mute voice 1 on a bar line: the bed opens, most of the way within a bar. Unmute it: the kick is in front at
   once, and two bars later the bed is as before.
2. Mute everything but the hats: what was muted hangs on in the bed.
3. Change the kit while it plays: the old room stays for three bars and goes; no gap, no click.

**Record:** pass or fail of 1–3; whether the opening is too much or too little.

## U66: `mov`, `gat`, `snd`, `drt`

1. `voi` 64, `mov` 64, 32 bars: the bed gets brighter towards the end of 16 bars and lets go after it.
2. `gat` from 0 to 64: it bends under each beat; to 127: only the off-beat is left. The groove itself does not change.
3. `snd` 40, then 80, 32 bars each: a still chord behind the groove, and soft sounds that come and go in it.

**Record:** for each knob keep, change or drop, and what is wrong with it.

## U67: the hats, the kits and the modulation

1. Nothing up (the LED of BAR < is dark) and your brightest kit: do the hats hiss? Then `dub` 64, `col` 64, and `col` 127.
2. A kit with a ping-pong delay that you know from 1.7: it sounds as you remember it.
3. LFO of any voice: `snc` `16B`, `mod` 40, on its second screen `dst` `COL` (at the end of the list); then on PLAY
   `voi` 64: the bed opens and closes with the phrase. `voi` 0 on PLAY: silence.
4. `dub` 64, then all faders slowly down and up again: the echo goes down with the mix, what rang in it rings out, and it
   comes back with the faders.

**Record:** pass or fail of 1–4; the kit that hisses with all knobs home.

## U68–U70: the bed that stays (0.15)

Run these on `LXR_V2_LICHOMAT_0.15.img` with **a project of your own**; the LXR alone. Save the pattern first.

## U68: another pattern, kit and project

1. Playing, on PLAY (the second mode button), all knobs home: BAR < brings in the bed. Give it four bars, then go to another
   pattern with its kit (SHIFT + step 16, then the pattern's step), and after eight bars to a third: the drums change, the
   bed stays as it is, no gap, no click, and the new kick ducks it.
2. PERF, then BAR < twice: the old bed is gone and a new one comes in, in the key of the kit that plays now. (On the page
   where the pattern is chosen BAR < and BAR > change the bank.)
3. Load another project while it plays (LOAD held, step 11): the same as in 1.
4. `voi` down to about 10, another pattern, and `voi` back to where it was: the bed is as loud as it was before.
5. Play on for ten minutes, a new pattern every 8 or 16 bars, without touching the bed.

**Record:** pass or fail of 1–4; the kits under which the old chord sounds wrong; whether the bed of 5 gets boring, and when.

## U69: the knobs

1. `voi` from 0 to 127 over eight bars: it grows evenly all the way. Is the middle the right amount under the groove? Is the
   first third too little to be of use? In a break, `voi` at the end: big enough for a finale, and not broken?
2. `voi` 64, `mov` 64 and then 127, 32 bars each: a tide, no event. `col` from end to end: no rumble into the kick on the left,
   no hiss on the right.
3. `dub` 40, 64, 90 over the whole groove. When it seems weak: where do the faders stand? The echo is as loud as what goes
   through them.
4. LFO of any voice: `snc` `16B`, `dst` `COL`, `mod` 64, with `voi` 64: the colour goes up and down with the phrase and turns
   round at the ends. `mod` 127: it stands at each end for a while.

**Record:** for each knob keep, more or less; the place of `voi` you like, per kit.

## U70: the display, the CPU and the small things

1. Playing, SHIFT + step 12 until `CPU ..% pk ..%`, on the heaviest kit, 30 s each: all knobs home (the simulator says
   36–41, 47–53); BAR <, the bed as it comes in after power-up (55–60, 67–74); all but `djf` at 127 (67–72, 79–86);
   `djf` at 30 too (72–77, 84–91).
2. The rhythm page of a voice, then any select button: that page of the same voice's sound, on its first screen.

**Record:** `CPU` and `pk` of each, the kit and the BPM; pass or fail of 2.

## X4: USB MIDI out

Not in the spec's list: 1.7 defects of the USB MIDI out that LICHOMAT fixes (tracker E2.8).

Setup:
- The LXR is connected to the computer by USB.
- MIDI Monitor shows the LXR's USB port, `Sonic Potions USB MIDI`, with time stamps.
- A DAW records MIDI from that port.
- Every voice sends on its own MIDI channel: voice n on channel n, as in H8.

1. Internal sync, BPM 120, a pattern with all tracks 16 steps long and voice 1 on steps 1, 5, 9 and
   13 only. Leave the LXR stopped for 10 s, then press START, wait 30 s, and press STOP.
2. A long stream that wraps the transmit buffer many times: all 7 voices on all 16 steps, and on
   voice 1 every step with flam `x8`; BPM 180. Record the LXR's USB MIDI in the DAW for 16 bars
   (about 8700 messages), and during bars 5-12 save the pattern and then the kit to the card, as in
   H7 step 5. Then STOP.
3. System common and SysEx passed from DIN to USB:
   - Set the routing (`mrt`, second screen of the global menu's first sub-page) to `M2U`.
   - With the LXR stopped, send from the computer, through the MIDI interface, to the LXR's DIN
     MIDI in: a Song Position Pointer of 32 (`F2 20 00`), a Song Select 5 (`F3 05`), a Tune
     Request (`F6`), an MTC quarter frame (`F1 13`), and the SysEx
     `F0 7D 01 02 03 04 05 06 07 08 09 F7`.
   - With SendMIDI, for example:
     `sendmidi dev "<name of the MIDI interface>" spp 32 ss 5 tun tc 1 3 hex syx 7D 01 02 03 04 05 06 07 08 09`.
   - A DAW can send the SPP (locate while stopped) to the interface as well, with its MTC output
     off. Send the MTC quarter frame with SendMIDI only: a DAW sends a stream of them, and one that
     starts at 00:00:00:00 starts the LXR (its MTC start, as in 1.7).
4. Play the pattern of step 1. Pull the USB cable, wait 10 s, plug it in again, and select the
   port in MIDI Monitor again.
5. Play the pattern of step 1. Quit MIDI Monitor and the DAW, so that no program uses the LXR's
   port, wait 10 s, and start MIDI Monitor again.
6. A Tune Request after a Note On, passed on from DIN (N20). Routing `M2U` as in 3, the LXR
   stopped. Send to the LXR's DIN MIDI in, on a channel that no voice and not the global MIDI
   channel uses (16 here), a Note On, a Tune Request and the Note Off:
   `sendmidi dev "<name of the MIDI interface>" ch 16 on 60 100 tun off 60 0`.

**Expected:**
- 1: while stopped, only Clock (F8) messages, 20.8 ms apart. START gives Start (FA), then a Note
  On and its Note Off on channel 1 every 500 ms between the clocks. STOP gives Stop (FC). No
  message of any other type appears at any time. 1.7 sent 128 bytes of its memory every 32
  messages; a host drops most of them, but any it delivers show up here as stray messages.
- 2: in the DAW, channel 1 has 8 evenly spaced short notes (about 3.5 ms long) on every step, 128
  per bar, and channels 2-7 one note per step, 16 per bar. Zoom to one bar at a time and look
  through all 16: no note is missing, and none is long (stuck). This holds through the saves as
  well.
- 3: MIDI Monitor shows each of the five once, with exactly the bytes sent, between the LXR's own
  clocks. With 1.7 the SPP, the Song Select and the quarter frame arrived without their data, and
  the SysEx garbled.
- 4: the LXR plays on while the cable is out. After plugging in, the clock and the notes come back
  at their normal rate, with no group of old messages sharing one time stamp.
- 5: when MIDI Monitor runs again, at most 15 old messages share its first time stamp (the
  transfer that was under way when the computer stopped reading), then the clock and the notes go
  on at their normal rate. If the computer kept reading the port while no program used it, there
  are no old messages at all.
- 6: MIDI Monitor shows the Note On (channel 16, note 60, velocity 100), then the Tune Request,
  `F6`, then the Note Off. fw 1.7 shows the same: it sent every system message to USB as a one-byte
  packet (CIN 0xF), so the data bytes it put after F6 never reached the computer. This step only
  shows that the Tune Request still arrives. The rest of N20's change (F4, F5 and F6 passed on
  alone, and stray data bytes after them) has no hardware check: on DIN a receiver ignores data
  bytes after F6, as MIDI 1.0 asks, and a computer cannot send stray data bytes to the LXR (USB MIDI
  carries whole messages; on macOS, SendMIDI's `raw` sends a series of several messages as one
  empty packet).

**Record:** for 1, any message of another type; for 2, any missing or long note (bar and channel),
and the bars in which the saves ran; for 3, what MIDI Monitor showed for each message; for 4 and 5,
what came first, and how many messages shared the first time stamp; for 6, what MIDI Monitor showed.

## Optional: clock jacks

Not in the spec's list, but stage 1 changed how the jacks are driven (tracker E2.5).

- **X1, clock out.** Internal sync, shuffle 127, clock out PPQ 4 and then 24. On a scope or a
  clocked module the pulses are evenly spaced (at 120 BPM: 125 ms at 4 PPQ, 20.8 ms at 24 PPQ),
  shuffle or not, and only while running. Then clock out PPQ 2, in internal sync and with BPM `MID`
  following the DAW's MIDI clock as in H6. Both give one pulse every second step (250 ms at 120
  BPM); fw 1.7 gave 4 PPQ in the slave modes. Record the clock out on a second DAW input together
  with the hats of H6's pattern: each pulse comes with the hat of an odd step (1, 3, 5 …), also
  after Stop and Continue on the master (H6 steps 4 and 5).
- **X2, clock in.** BPM set to `EXT`, clock in PPQ 4, a 4 PPQ clock (16ths) into the clock in jack:
  the LXR follows within one pulse and plays every step. Again with 24 PPQ. At 4 PPQ the LXR plays
  each step when its pulse arrives or when its measured tempo says the pulse is due, whichever comes
  first, so a late pulse no longer delays its step (owner question Q11; fw 1.7 played each step at
  its pulse). So a swung 4 PPQ clock plays straight, and when the clock stops without a reset, one
  more step plays than pulses arrived.
- **X3, reset input.** In `EXT` mode, while a high gate is at the reset input the LXR stays stopped at
  the start; when the gate goes low it starts with the next clock pulse (the reset input works as a
  run gate, as in 1.7). Then quick edges: with the clock running, drive the reset input for a second
  with a fast square wave or a burst of short triggers (100 Hz or faster), and end the burst with
  the gate held high; then end one with the gate held low. Do each 10 times. Every time, once the
  edges stop, the LXR is stopped while the gate stays high and runs from step 1 while it stays
  low: no edge is lost (`ac08e38`; fw 1.7 could lose one and stay stopped, or running, against the
  gate's level).

**Record:** what you saw for X1–X3: for X1 at 2 PPQ, the pulse spacing in internal sync and in
`MID`, and whether the pulses stayed on the odd steps after the Continue; for X2 at 4 PPQ, whether a
swung clock played straight and how many steps played after the clock stopped; for X3, how many of
the quick-edge tries ended in the wrong state.

## Run sheet

Update files under test (filled in when the files were built):

| File | SHA-256 | Built from | Where |
|---|---|---|---|
| `LXR_V2_LICHOMAT_0.1.img` | `55091864fff78c641a681636f056449caa1fcb3cb68d09baa5cd3e9e6759a262` | `timing-core` at `3527cbc`, built by CI (`.github/workflows/build.yml`; later commits that change only documents build the same file) | the artifact `lichomat-firmware-3527cbc935eac5d629f08c1970336a45e4a5606f` of CI run 40435442579 (300780 B) |
| `LXR_V2_V1.7.img` | `cdb1ca371599149083bd0b61564d6864f031b599ccdcead2047a711e0b679db4` | `a43cd4f`, the official 1.7 sources | `build/official-1.7/src/build/release/` |
| `LXR_V2_LICHOMAT_0.2.img` | `f99cb713d7f92cbc13d54084cd9603ee71e8bfcb81fa20594a55991ecda5ad7f` | `v0.2` at `4b63f2d`, built by CI | the artifact `lichomat-firmware-4b63f2db6e15e5845599bf554598e6611377d14f` of CI run 41016102539 (kept until 2027-01-28) |
| `LXR_V2_LICHOMAT_0.3.img` | `d630eabc990fe19a6dca1d620162f3f4af5efde970e975ccaff914574604aee9` | `v0.3` at `813aaf6`, built by CI; `a9865dc` (F14–F18 and the emulator's goldens) builds the same file, CI run 41140852554 (a later firmware change on `v0.3` replaces this row) | the artifact `lichomat-firmware-813aaf665353f9c7c2004f803cf7e08a4273049e` of CI run 41126736959 (kept until 2027-01-28) |
| `LXR_V2_LICHOMAT_0.4.img` | filled in when CI builds the release commit | `v0.4`, the release commit, built by CI, once H12 and U20 have fixed the reverb's rate | the artifact of that CI run (filled in then) |
| `LXR_V2_LICHOMAT_0.5.img` | filled in when CI builds the release commit | `v0.5`, the release commit, built by CI, once 0.4's release is merged in | the artifact of that CI run (filled in then) |
| `LXR_V2_LICHOMAT_0.6.img` | filled in when CI builds the release commit | `v0.6`, the release commit, built by CI, once 0.5's release is merged in | the artifact of that CI run (filled in then) |
| `LXR_V2_LICHOMAT_0.7.img` | filled in when CI builds the release commit | `v0.7`, the release commit, built by CI, once 0.6's release is merged in | the artifact of that CI run (filled in then) |
| `LXR_V2_LICHOMAT_0.8.img` | filled in when CI builds the release commit | `v0.8`, the release commit, built by CI, once 0.7's release is merged in | the artifact of that CI run (filled in then) |
| `LXR_V2_LICHOMAT_0.12.img` | `94fda7e164387b5de464fbb4c65f8f56b5e41516d864f437b390a40759479187` | `8c329ba`, the code of the tag `v0.12`, built on a Mac; this is the file the owner installed on 31 December 2026 | the GitHub release `v0.12`; the checksum is in its notes |
| `LXR_V2_LICHOMAT_0.13.img` | a trial, not released | ebe7f26 | the owner's trial folder |
| `LXR_V2_LICHOMAT_0.14.img` | `20aa12450073c1315dc1faa65a8265a9757e1c86997d448e53ac591967d2c1d3` | `403065b`, the tag `v0.14`, built on a Mac | the GitHub release `v0.14` |
| `LXR_V2_LICHOMAT_0.15.img` | `b3b98c9164dd7e10b41187fae66a686ce7be4207102c6e7a364f6b26f343caa4` | the tag `v0.15`, built on a Mac; the same file as the trial of `7585d88` | the GitHub release `v0.15` |

The LICHOMAT file is the one CI builds, the file the release attaches (spec §14). Download it with
`gh run download 40435442579 --repo isthar/lxr-desktop-app -n lichomat-firmware-3527cbc935eac5d629f08c1970336a45e4a5606f`
or from the run's page on GitHub (Actions); GitHub keeps the artifact until 2027-01-25, after that
run the workflow again. A local build in `build/release/` is a different file, `0f8621a3…`: the
macOS toolchain links newlib's members in another order. Do not use it for these checks. The earlier
file `9a7aff2a…` (CI run 40416804934) lacks the fixes of U3: do not test it any more.
For 0.2 and 0.3 the same holds: test the file CI builds from branch `v0.2` or `v0.3`, whose SHA-256
is in its row above, not a local build. Download them with
`gh run download 41016102539 --repo isthar/lxr-desktop-app -n lichomat-firmware-4b63f2db6e15e5845599bf554598e6611377d14f`
(0.2) and
`gh run download 41126736959 --repo isthar/lxr-desktop-app -n lichomat-firmware-813aaf665353f9c7c2004f803cf7e08a4273049e`
(0.3). For 0.12 test the file attached to the release, not a CI artifact.

Results (PASS, FAIL or SKIPPED, with the date and the values asked for under **Record**):

| Check | Result | Date | Values and notes |
|---|---|---|---|
| H1 | | | |
| H2 | | | |
| H3 | | | |
| H4 | | | |
| H5 | | | |
| H6 | | | |
| H7 | | | |
| H8 | | | |
| H9 | | | |
| H10 | | | |
| H11 | | | |
| H12 | | | |
| H13 | | | |
| U1 | | | |
| U2 | | | |
| U3 | | | |
| U4 | | | |
| U5 | | | |
| U6 | | | |
| U7 | | | |
| U8 | | | |
| U9 | | | |
| U10 | | | |
| U11 | | | |
| U12 | | | |
| U13 | | | |
| U14 | | | |
| U15 | | | |
| U16 | | | |
| U17 | | | |
| U18 | | | |
| U19 | | | |
| U20 | | | |
| U21 | | | |
| U22 | | | |
| U23 | | | |
| U24 | | | |
| U25 | | | |
| U26 | | | |
| U27 | | | |
| U28 | | | |
| U29 | | | |
| U30 | | | |
| U31 | | | |
| U32 | | | |
| U33 | | | |
| U34 | | | |
| U35 | | | |
| U36 | | | |
| U37 | | | |
| U38 | | | |
| U39 | | | |
| U40 | | | |
| U41 | | | |
| U42 | | | |
| U43 | | | |
| U44 | | | |
| U45 | | | |
| U46 | replaced by U51 | | 0.9 only |
| U47 | replaced by U52 | | 0.9 only |
| U48 | replaced by U53 | | 0.9 only |
| U49 | replaced by U54 | | 0.9 only |
| U50 | | 2026-12-31 | the owner's report: it starts and plays; `CPU` 70, `pk` 92 with `voi`, `dub`, `wrp`, `drt` at full. The guard was not reported |
| U51 | | 2026-12-31 | the owner's report: `voi` and `dub` very good, `drt` acceptable. Open: steps 1, 2 and 4, `wrp` by itself |
| U52 | | 2026-12-31 | the owner's report: `gst`, `rol`, `tri` and `gap` are all heard. Open: steps 2 and 3 |
| U53 | | | |
| U54 | | | |
| U55 | | | |
| U56 | | | |
| U57 | | 2026-12-31 | the owner's report on 0.13: it plays; no reading of the CPU page. Replaced by U62 |
| U58 | | 2026-12-31 | the owner's report on 0.13: `voi` liked, a little too loud, wants amount and colour on two knobs; the other kinds dropped. Replaced by U63 |
| U59 | |  | dropped with 0.14 |
| U60 | | 2026-12-31 | the owner's report on 0.13: the display shows `jf` or `*.F` for `DJF` at times, the second press repairs it (fixed in 0.14). Replaced by U62 |
| U61 | | | |
| U62 | | 2027-01-01 | the owner's report: it starts and plays, good on the whole; no wrong display reported, no reading of the CPU page. Open: all steps |
| U63 | | 2027-01-01 | the owner's report: `voi` is still loud, it plays well up to 20–30, the loud end may serve a finale; `col` could do a little more. Open: steps 1 and 2 |
| U64 | | | |
| U65 | | 2027-01-01 | the owner asks whether the bed can be kept over a change of kit, pattern and so on. Open: all steps |
| U66 | | 2027-01-01 | the owner's report: the modulations could do a little more. Open: all steps |
| U67 | | 2027-01-01 | the owner's report: `dub` and the modulations could do a little more; no word of hissing hats or changed kits. Open: all steps |
| U68 | | 2027-01-01 | the owner's report on 0.15: very good, nothing to repair. Open: all steps |
| U69 | | 2027-01-01 | the same report; no place of `voi` named. Open: all steps |
| U70 | | 2027-01-01 | no reading of the CPU page. Open: all steps |
| X1 | | | |
| X2 | | | |
| X3 | | | |
| X4 | | | |
