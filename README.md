# LICHOMAT: custom firmware for the Erica Synths LXR-02

**Free, unofficial firmware that puts a living background under the groove of the Erica Synths LXR-02, on four
knobs.** One says how much of it there is, one what colour it has, from a cellar to all air; beside them a DJ filter
and a tape echo. Under the same knobs: how it moves over 16 bars, how the beat cuts it, soft sounds far behind, and
dirt. Your pattern plays exactly as you wrote it. Go to another pattern, kit or project: the drums change, the
background stays. Mute the kick and the room opens. Gone too far? One button takes it all home, pressed again it brings
it all back.

![LICHOMAT Emu on the PERF screen: voi, col and dub are turned up, then mov, gat and snd on the second page; BAR < takes it all home and brings it back](docs/lichomat/img/emu-play.gif)

LICHOMAT turns the drum machine into a groovebox for minimal groove techno. It is built on the source Erica
Synths published under the GPL, and not made, approved or supported by them. The same firmware also runs on
a Mac, as an app and as a VST3/AU plugin.

> **Status: in development, played on one LXR-02.** Versions 0.14 and 0.15 were installed and played on one real
> LXR-02 on 1 January 2027, 0.12 the day before. With 0.12 the CPU page of that device read 70 %, 92 % at its peak, with
> four effects at full; for 0.15 there is no reading yet. The full checks on the device are still open
> ([hardware checklist](docs/lichomat/hardware-checklist.md)). Installing it is safe to undo: the
> LXR's SD-card updater never changes, so the official firmware goes back on the same way.

**Where to start:** [on a Mac](#on-a-mac), with no device needed, or [on the LXR-02](#on-the-lxr-02);
then [Praca z LICHOMAT](docs/lichomat/praca-z-lichomat.md), a groove in five minutes (in Polish).

## What it adds

- **Pattern generator** (0.8): hat ghosts, ghost kicks, percussion figures, rare hits on the phrase
  lines and a copy of one track's rhythm onto another. It writes ordinary steps you can edit and save.
- **Groove** (0.6, 0.7): microtiming per step, groove and velocity templates per track, and four own
  templates captured from what plays.
- **Groove per track** (0.2, 0.12): each track's own tempo, humanize, track delay, trig conditions,
  rotation, and a rhythm page: 20 ready rhythms, hits spread evenly, swing.
- **Atmosphere** (0.4): a reverb with freeze and ducking by one voice, a delay synced to the tempo
  and a DJ filter.
- **Playing live** (0.3, 0.14, 0.15): a background under the groove with its amount, colour, movement, gate and sounds
  on a knob each, which stays over a change of pattern, kit or project; a DJ filter, a dub echo and dirt; two buttons
  that take it all home and back, at once or as a glide to the next four bars. LFOs, velocity and steps reach the same
  knobs. Fill mode, mute scenes, rolls down to 1/32, slides on Drum 1–3.
- **Timing** (0.1, 0.5): an exact tempo, a shuffle that moves whole steps, no dropped notes as a MIDI
  clock slave, one Note On per hit, every voice starting at its own sample.
- **Kits**: twelve kits to copy to slots 52–63 of the card, most of them for groove techno, with demos
  ([kits](kits/README.md), in Polish).

Kits, patterns, projects and songs from the official firmware 1.7 and 1.8 load unchanged, and both still load what
LICHOMAT saves, without the new settings. LICHOMAT is built on 1.7; what 1.8 repairs and LICHOMAT does not yet, and
every change, version by version: [changes](docs/lichomat/changes.md#the-official-firmware-18).

## On a Mac

- **LICHOMAT Emu** runs the whole firmware with a virtual panel, CoreAudio and CoreMIDI: the menu,
  the sequencer, MIDI sync and the sound engine. `lichomat-render` renders the same firmware into
  WAV files. [More](emu/README.md).
- **The plugin** (VST3 and Audio Unit, a prototype) is LICHOMAT as an instrument for Ableton Live,
  Logic and other hosts. It follows the host's tempo and transport, plays the host's notes, has the
  device's two stereo outputs as two buses and 36 automatable parameters, and keeps its card and
  settings in the set. Each instance runs the firmware in a process of its own, so a firmware fault
  ends that process, not the host. It has no window yet: the host shows its parameters. It passes its
  tests in its own test hosts; the checks in Live and Logic are still to come. [More](plugin/README.md).

Both need macOS 13 or later on Apple silicon. A first build, LICHOMAT Emu 0.7 and the VST3 plugin
0.2.0 (both with firmware 0.7: no background, no pattern generator), is in the
[releases](https://github.com/isthar/lxr-desktop-app/releases); builds with newer firmware and the
Audio Unit are made from source for now.

## On the LXR-02

The ready-made update file, `LXR_V2_LICHOMAT_0.15.img`, is in the
[releases](https://github.com/isthar/lxr-desktop-app/releases), with sound examples.

Back up the SD card first. Copy the file to its top folder and delete any other `LXR*.img` there. Hold
the encoder while switching the LXR on, until "LXR Updater" appears; after "Update OK!" it starts
LICHOMAT, and the start-up screen shows `LICHOMAT` and `v0.15 unofficial`. The official update file,
[`LXR_V2_V1.8.img`](https://github.com/erica-synths/lxr-desktop-app/releases/tag/v1.8), goes back on the same way.

For a first try, switch the LXR on, start a pattern, press PERF, the second mode button, until the display shows
`DJF dub voi col`, and press BAR <: a quiet ready-made background comes in, with knob 3 (`voi`, how much of it) in the
middle. Turn that one up to taste, to the end for a break or a finale, and knob 4 (`col`, its colour) from end to end.
A few bars later go to another pattern: SHIFT and step 16, then the pattern's step. The drums change, the background
stays.

Before you save a project, save your kit to its own slot: saving a project also writes the sound that plays into the kit
slot last shown under LOAD or SAVE, even if you only looked at it. 1.7 does the same, 1.8 no longer.

To build the file yourself on a Mac, run `tools/setup-toolchain.sh` once, then `tools/check.sh`. Everything about
building, installing, going back and troubleshooting: [building and installing](docs/building.md).

## Documentation

In Polish:

- [Praca z LICHOMAT](docs/lichomat/praca-z-lichomat.md): a groove in five minutes and what differs
  from firmware 1.7;
- [Instrukcja](docs/lichomat/instrukcja.md): the full manual, with release notes per version in
  `docs/lichomat/release-notes-v0.*.md`.

## Licence, trademarks and hardware

Copyright (C) 2012-2026 Erica Synths.

**Firmware licence.** The firmware, the bootloader and the build system are licensed under the
[GNU General Public License version 3](LICENSE) (GPL-3.0-only), with an additional permission for
the STMicroelectronics libraries and the additional terms in [NOTICE.md](NOTICE.md). In short:

- You may use, study and change the firmware, for example to build your own updates for your device.
- If you share or distribute the firmware, or a modified version of it, including pre-installed on a
  device, you must provide the complete source code under the same licence, and the people you give it
  to may install their own modified versions.
- Modified firmware must be marked as modified (its start-up screen must show this, e.g. with a
  different name or version text) and must not be presented as official Erica Synths firmware.
- The firmware comes **without any warranty**. Building and installing your own or modified firmware is
  entirely at your own risk, and Erica Synths provides no support for it.

**Trademarks.** "Erica Synths", "LXR" and "LXR-02" and the associated logos are trademarks of
Erica Synths. The GPL licence does **not** grant any right to use them. They may not be used for any
product, firmware release, service or commercial activity without prior written permission from
Erica Synths. Truthful references such as "custom firmware for the Erica Synths LXR-02" are fine.

**Hardware.** The LXR hardware (schematics, circuit board layouts, front panel, enclosure and industrial
design) is the intellectual property of Erica Synths and is protected by copyright and design rights.
It is **not** part of this repository and is **not** licensed under the GPL or any other licence. It may
not be copied, manufactured or sold, in whole or in part, without prior written permission from
Erica Synths.

**Third-party code.** The repository includes components from STMicroelectronics, Arm and ChaN (FatFs)
under their own licences. See [NOTICE.md](NOTICE.md#third-party-components).
