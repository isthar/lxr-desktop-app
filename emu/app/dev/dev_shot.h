/*
 * dev_shot.h
 * lichomat-emu-shot: lichomat-emu-dev with the command `shot FILE.png`, which draws the GUI's panel (panel.cpp) from
 * the newest snapshot into an image without a window. The panel is the app's own code with the app's fonts, so a
 * capture is what the window shows at that size, from the same firmware state. A test and documentation tool: the
 * bundle does not hold it.
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef DEV_SHOT_H_
#define DEV_SHOT_H_

#include <stddef.h>

#include "app_shell.h"

#ifdef __cplusplus
extern "C" {
#endif

/** the Metal device, an offscreen target of width x height points at `scale` pixels a point, the ImGui context and the
 * fonts; 0, or -1 with the reason in err */
int dev_shotStart(int width, int height, double scale, char *err, size_t n);
/** the panel from the shell's newest snapshot, as a PNG at path; 0, or -1 with the reason in err */
int dev_shot(app_shell_t *s, const char *path, char *err, size_t n);
/** knob k (1-4) was turned by degrees: only for the drawing, as the window turns it under a hand */
void dev_shotKnob(unsigned k, int degrees);
void dev_shotStop(void);

#ifdef __cplusplus
}
#endif

#endif /* DEV_SHOT_H_ */
