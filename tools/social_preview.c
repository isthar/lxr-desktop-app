/*
 * social_preview.c
 * The repository's social preview (docs/lichomat/img/social-preview.png, 1280x640, the image GitHub shows when the
 * repository is linked): the panel's upper part from the emulator screenshot docs/lichomat/img/emu-generator.png
 * (made by tools/emu_shots.py), three lines of text below. GitHub has no API for it: the owner uploads the PNG in
 * the repository's Settings, Social preview.
 *
 *   clang -O1 -o build/social_preview tools/social_preview.c -framework CoreGraphics -framework CoreText \
 *       -framework ImageIO -framework CoreFoundation
 *   build/social_preview docs/lichomat/img/emu-generator.png docs/lichomat/img/social-preview.png
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <stdio.h>
#include <string.h>

static CGImageRef load(const char *p)
{
	CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)p, strlen(p), false);
	CGImageSourceRef s = CGImageSourceCreateWithURL(u, NULL);
	CGImageRef i = s ? CGImageSourceCreateImageAtIndex(s, 0, NULL) : NULL;
	if (s) CFRelease(s);
	CFRelease(u);
	return i;
}

static void text(CGContextRef c, const char *str, CTFontRef f, CGFloat r, CGFloat g, CGFloat b, CGFloat x, CGFloat y, int center, CGFloat W)
{
	CGColorRef col = CGColorCreateSRGB(r, g, b, 1);
	CFStringRef s = CFStringCreateWithCString(NULL, str, kCFStringEncodingUTF8);
	const void *k[] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
	const void *v[] = {f, col};
	CFDictionaryRef a = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFAttributedStringRef as = CFAttributedStringCreate(NULL, s, a);
	CTLineRef l = CTLineCreateWithAttributedString(as);
	double w = CTLineGetTypographicBounds(l, NULL, NULL, NULL);
	CGContextSetTextPosition(c, center ? (W - w) / 2 : x, y);
	CTLineDraw(l, c);
	CFRelease(l); CFRelease(as); CFRelease(a); CFRelease(s); CGColorRelease(col);
}

int main(int argc, char **argv)
{
	if (argc != 3) { fprintf(stderr, "usage: compose IN.png OUT.png\n"); return 1; }
	CGImageRef src = load(argv[1]);
	if (!src) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
	const size_t W = 1280, H = 640;
	CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	CGContextRef c = CGBitmapContextCreate(NULL, W, H, 8, 0, cs, kCGImageAlphaPremultipliedLast);
	CGContextSetRGBFillColor(c, 0.098, 0.118, 0.149, 1);	/* the app's background */
	CGContextFillRect(c, CGRectMake(0, 0, W, H));
	/* source 2200x1280 (1100x640 points at 2x): below the menu bar, down to the bar/voice buttons */
	CGImageRef crop = CGImageCreateWithImageInRect(src, CGRectMake(10, 52, 2180, 700));
	const CGFloat pw = 1200, ph = pw * 700.0 / 2180.0, px = 40, py = H - 40 - ph;	/* CG origin bottom-left */
	CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
	CGContextDrawImage(c, CGRectMake(px, py, pw, ph), crop);
	CTFontRef big = CTFontCreateUIFontForLanguage(kCTFontUIFontEmphasizedSystem, 38, NULL);
	CTFontRef mid = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 27, NULL);
	CTFontRef small = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 21, NULL);
	text(c, "Custom firmware for the Erica Synths LXR-02", big, 0.93, 0.94, 0.96, 0, 128, 1, W);
	text(c, "A groovebox for minimal groove techno \xC2\xB7 Mac emulator \xC2\xB7 VST3/AU plugin", mid, 0.70, 0.74, 0.80, 0, 82, 1, W);
	text(c, "Unofficial \xC2\xB7 GPL-3.0 \xC2\xB7 not yet tested on hardware", small, 1.0, 0.69, 0.0, 0, 42, 1, W);
	CGImageRef out = CGBitmapContextCreateImage(c);
	CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)argv[2], strlen(argv[2]), false);
	CGImageDestinationRef d = CGImageDestinationCreateWithURL(u, CFSTR("public.png"), 1, NULL);
	CGImageDestinationAddImage(d, out, NULL);
	int ok = CGImageDestinationFinalize(d);
	printf("%s %zux%zu panel %.0fx%.0f\n", ok ? "ok" : "FAILED", W, H, pw, ph);
	return ok ? 0 : 1;
}
