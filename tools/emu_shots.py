#!/usr/bin/env python3
"""The screenshots of LICHOMAT Emu in the documentation, made by lichomat-emu-shot.

    python3 tools/emu_shots.py [--build DIR] [--out DIR] [--work DIR]

--build is the emulator's build folder (default build/emu), which holds lichomat-emu-shot
and lichomat-render; --out is where the PNGs go (default docs/lichomat/img).

The card is kit 52 ECHO with the demo pattern 'ghost' of kits/README.md, made as
tools/kit_build.py makes a demo card: an init card from lichomat-render, the pattern put
in by the step buttons, kit 0 replaced by kits/card/PROJ00/52-ECHO.SND. lichomat-emu-shot
then runs it in a folder of its own (LICHOMAT_EMU_HOME), never in the app's folder, with
no audio and no MIDI, presses the panel's buttons and turns its knobs from a script, and
draws the app's panel at 1100x640 points, 2 pixels a point:

- emu-splash.png: the start-up screen;
- emu-play.png: playing, the PLAY screen with the four effects up;
- emu-scatter.png: playing, its second screen with the four scatter knobs up;
- emu-groove.png: playing, the hihat track's page with the groove template 'swg';
- emu-generator.png: playing, the generator's page with 'hat' on the hihat track;
- emu-reverb.png: playing, the reverb's page.

Each shot is checked against the LCD line the tool printed just before it, so a change of
the menu that moves a page fails here instead of capturing the wrong one.

Copyright (C) 2026 Tomasz Krzywicki
SPDX-License-Identifier: GPL-3.0-only

Licensed under the GNU General Public License version 3, with the additional
permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
the repository.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import kit_build  # noqa: E402  (the demo card, as the kits' demos are made)

# the panel's buttons (emu/app/gui/panel_layout.c)
SHIFT, PLAY, VOICE, PERF, CL_HH = 32, 33, 24, 25, 6
STEP5, STEP15 = 31, 13


def shift(button, at):
    """SHIFT held, the button pressed, SHIFT let go"""
    return ['%.1f down %d' % (at, SHIFT), '%.1f press %d' % (at + 0.1, button), '%.1f up %d' % (at + 0.3, SHIFT)]


# (file, the start of the LCD's two rows at the shot, the script lines before it); the track page's screens
# follow SHIFT + the second mode button (docs/lichomat/instrukcja.md: LEN, TMP, TPL, VTP, TYP, ...), and a
# knob moves a list one entry each 20 degrees
SCENES = [
    ('emu-splash.png', ('LICHOMAT', 'v'), []),
    # the shots of PLAY are taken just after a beat (120 BPM from 2.0 on), when the play LED is lit
    ('emu-play.png', ('DJF dub voi drt', ''), ['2.0 press %d' % PLAY, '2.4 press %d' % PERF, '2.7 knob 1 40',
     '2.8 knob 2 124', '2.9 knob 3 200', '3.0 knob 4 96']),
    ('emu-scatter.png', ('GST rol tri gap', ''), ['3.9 press %d' % PERF, '4.2 knob 1 140', '4.3 knob 2 96',
     '4.4 knob 3 104', '4.5 knob 4 60']),
    # everything home, and back to the track's pages
    ('emu-groove.png', ('TPL amt', 'swg'), shift(STEP5, 5.4) + ['6.0 press %d' % VOICE, '6.4 press %d' % CL_HH]
     + shift(PERF, 7.0) + shift(PERF, 7.6) + shift(PERF, 8.2) + ['8.8 knob 1 20']),
    ('emu-generator.png', ('TYP sty den lev', 'hat'), shift(PERF, 10.0) + shift(PERF, 10.6) + ['11.2 knob 1 20']),
    ('emu-reverb.png', ('LVL siz dec ton', ''), shift(STEP15, 12.4) + shift(STEP15, 13.0)),
]
SHOT_AT = {'emu-splash.png': 0.5, 'emu-play.png': 3.6, 'emu-scatter.png': 5.1, 'emu-groove.png': 9.6,
           'emu-generator.png': 12.0, 'emu-reverb.png': 13.8}
END = 14.3
SIZE = '1100x640'  # points: the app's first window is 1100x730, the panel's foot is empty below 640


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--build', default=os.path.join(ROOT, 'build', 'emu'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'docs', 'lichomat', 'img'))
    ap.add_argument('--work', help='the working folder (default: a temporary one, removed at the end)')
    a = ap.parse_args()
    shot, render = (os.path.join(a.build, n) for n in ('lichomat-emu-shot', 'lichomat-render'))
    for path in (shot, render):
        if not os.access(path, os.X_OK):
            sys.exit('%s is missing: build the emulator first (emu/README.md)' % path)
    work = a.work or tempfile.mkdtemp(prefix='emu_shots-')
    os.makedirs(work, exist_ok=True)
    os.makedirs(a.out, exist_ok=True)
    try:
        r = kit_build.Renderer(render, work)
        pat = kit_build.pattern_card(r, kit_build.GHOST_PATTERN, 'pattern-ghost')
        card = kit_build.demo_card(r, pat, 'echo', os.path.join(ROOT, 'kits', 'card', 'PROJ00', '52-ECHO.SND'))
        lines, temp = [], {}
        for name, _, before in SCENES:
            temp[name] = os.path.join(work, name)
            lines += before + ['%.1f shot %s' % (SHOT_AT[name], temp[name])]
        script = os.path.join(work, 'shots.txt')
        with open(script, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        home = os.path.join(work, 'home')
        p = subprocess.run([shot, '--card', card, '--no-audio', '--no-midi', '--seconds', '%.1f' % END,
                            '--size', SIZE, '--script', script], stdin=subprocess.DEVNULL, capture_output=True, text=True,
                           timeout=120, env=dict(os.environ, LICHOMAT_EMU_HOME=home))
        if p.returncode != 0 or 'error:' in p.stdout:
            sys.exit('lichomat-emu-shot failed (exit %d):\n%s%s' % (p.returncode, p.stdout, p.stderr))
        # the LCD at each shot: the last lcd line printed before the shot's own line
        lcd = None
        seen = {}
        for line in p.stdout.splitlines():
            m = re.match(r'^lcd \S+ \|(.{16})\|(.{16})\|$', line)
            if m:
                lcd = (m.group(1).rstrip(), m.group(2).rstrip())
            m = re.match(r'^shot \S+ (.+)$', line)
            if m:
                seen[os.path.basename(m.group(1))] = lcd
        for name, want, _ in SCENES:
            got = seen.get(name)
            if got is None or not got[0].startswith(want[0]) or not got[1].startswith(want[1]):
                sys.exit('%s: the LCD shows %r, not %r:\n%s' % (name, got, want, p.stdout))
            shutil.copyfile(temp[name], os.path.join(a.out, name))
            print('%s  |%s|%s|' % (os.path.join(a.out, name), got[0].ljust(16), got[1].ljust(16)))
    finally:
        if not a.work:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    main()
