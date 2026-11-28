/*
 * fonts.h
 * The two fonts of the panel, read from the system at run time (E23, E33): nothing is embedded in a binary. The app
 * (main.mm) and lichomat-emu-shot (dev/shot.mm) load them the same way, so a capture shows what the window shows.
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef EMU_FONTS_H_
#define EMU_FONTS_H_

/** Menlo, the first font of the atlas of the current ImGui context; false if the system has none */
bool emu_loadFont(void);
/** the display font of the wordmark (panel.cpp), the atlas's second font, if the system has one of the candidates */
void emu_loadDisplayFont(void);

#endif /* EMU_FONTS_H_ */
