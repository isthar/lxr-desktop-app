/*
 * fonts.mm
 * The panel's fonts from the system (fonts.h). Moved here from main.mm unchanged, for lichomat-emu-shot.
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#import <CoreText/CoreText.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "fonts.h"
#include "imgui.h"

/* Menlo, from the system, at run time (E23): no font is embedded in the binary */
bool emu_loadFont(void)
{
	CTFontRef font = CTFontCreateWithName(CFSTR("Menlo-Regular"), 14.0, NULL);
	if (font == NULL)
		return false;
	CFURLRef url = (CFURLRef)CTFontCopyAttribute(font, kCTFontURLAttribute);
	char path[PATH_MAX];
	const bool ok = url != NULL && CFURLGetFileSystemRepresentation(url, true, (UInt8 *)path, sizeof path);
	if (url != NULL)
		CFRelease(url);
	CFRelease(font);
	if (!ok)
		return false;
	ImFontConfig cfg;
	cfg.FontNo = 0;	/* Menlo.ttc holds the regular face first */
	return ImGui::GetIO().Fonts->AddFontFromFileTTF(path, 15.0f, &cfg) != NULL;
}

/* How many faces a TrueType collection holds, 1 for a plain font, 0 if it cannot be read */
static unsigned emu_faces(const char *path)
{
	FILE *f = fopen(path, "rb");
	unsigned char h[12];
	unsigned n = 0;
	if (f != NULL && fread(h, 1u, sizeof h, f) == sizeof h)
		n = memcmp(h, "ttcf", 4) == 0 ? ((unsigned)h[8] << 24 | (unsigned)h[9] << 16 | (unsigned)h[10] << 8 | h[11]) : 1u;
	if (f != NULL)
		fclose(f);
	return n;
}

/* The display font of the wordmark (panel.cpp), the first of these that the system has (E33). Nothing is embedded: like
 * Menlo it is read from the system at run time. If none is there, the wordmark is written in the LCD's dots. */
void emu_loadDisplayFont(void)
{
	static const struct { const char *path; unsigned face; } candidates[] = {
		{ "/System/Library/Fonts/Supplemental/DIN Condensed Bold.ttf", 0u },
		{ "/System/Library/Fonts/Supplemental/Futura.ttc", 4u },	/* Condensed ExtraBold on macOS 26; any face if not */
		{ "/System/Library/Fonts/Supplemental/Impact.ttf", 0u },
	};
	for (const auto &c : candidates)
	{
		const unsigned faces = emu_faces(c.path);
		if (faces == 0u)
			continue;
		ImFontConfig cfg;
		cfg.FontNo = c.face < faces ? c.face : 0u;
		if (ImGui::GetIO().Fonts->AddFontFromFileTTF(c.path, 48.0f, &cfg) != NULL)
			return;
	}
}
