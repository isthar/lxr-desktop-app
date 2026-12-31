# LICHOMAT: custom firmware for the Erica Synths LXR-02

**Free, unofficial firmware that makes the Erica Synths LXR-02 something to play: one knob, one effect, on
the whole mix.** A tape echo, a huge dark space that every kick pushes down, dirt and a DJ filter. One screen
on, the same knobs put ghosts, rolls, threes and holes into every bar. Gone too far? Hold SHIFT + step 6 and
the kick drops out; let go, and the whole pattern lands on the one with the effects off.

![LICHOMAT Emu on the PLAY screen: the knobs voi, dub, drt and djf come up one after another and go back while the pattern runs](docs/lichomat/img/emu-play.gif)

LICHOMAT turns the drum machine into a groovebox for minimal groove techno. It is built on the source Erica
Synths published under the GPL, and not made, approved or supported by them. The same firmware also runs on
a Mac, as an app and as a VST3/AU plugin.

> **Status: in development, played on one LXR-02.** Version 0.12 passes its tests in the emulator, and
> on 31 December 2026 it was installed and played on one real LXR-02: it starts, the echo, the dark
> space, the dirt and the four scatter knobs work, and the CPU page read 70 %, 92 % at its peak, with
> four effects at full. The full checks on the device are still open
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
- **Playing live** (0.3, 0.12): a DJ filter, a dub echo, a dark space behind the mix, dirt, a frequency
  shifter and scatter in four parts, one knob each; a throw into the echo, a landing on the one, all
  effects off at once and undo on the step buttons; fill mode, mute scenes, rolls down to 1/32, slides on Drum 1–3.
- **Timing** (0.1, 0.5): an exact tempo, a shuffle that moves whole steps, no dropped notes as a MIDI
  clock slave, one Note On per hit, every voice starting at its own sample.
- **Kits**: twelve kits in slots 52–63, most of them for groove techno, with demos
  ([kits](kits/README.md), in Polish).

Kits, patterns, projects and songs from firmware 1.7 load unchanged, and 1.7 still loads what
LICHOMAT saves, without the new settings. Every change, version by version: [changes](docs/lichomat/changes.md).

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
0.2.0 (both with firmware 0.7, so without the pattern generator), is in the
[releases](https://github.com/isthar/lxr-desktop-app/releases); builds with newer firmware and the
Audio Unit are made from source for now.

## On the LXR-02

Version 0.12 is the first with a ready-made update file: `LXR_V2_LICHOMAT_0.12.img`, in the
[releases](https://github.com/isthar/lxr-desktop-app/releases).

Back up the SD card first. Copy the file to its top folder and delete any other `LXR*.img` there. Hold
the encoder while switching the LXR on, until "LXR Updater" appears; after "Update OK!" it starts
LICHOMAT, and the start-up screen shows `LICHOMAT` and `v0.12 unofficial`. The official update file,
`LXR_V2_V1.7.img`, goes back on the same way.

For a first try, start a pattern, press the second mode button until the display shows `djf dub voi drt`, and
turn knob 3 (`voi`, the dark space): quiet up to about 40, most of it from 64 to 100.

To build the file yourself on a Mac, run `tools/setup-toolchain.sh` once, then `tools/check.sh`. This source
is version 0.13, which has not run on a device yet: `voi` in four kinds, the kick out by hand, and a display that
says what the buttons do.
Everything about building, installing, going back and troubleshooting:
[building and installing](docs/building.md).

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
