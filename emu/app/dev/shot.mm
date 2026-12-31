/*
 * shot.mm
 * lichomat-emu-shot's renderer (dev_shot.h): Dear ImGui on its Metal backend alone, into a texture instead of a
 * window, then ImageIO for the PNG. No Cocoa window, no platform backend: the display size, the pixel scale and the
 * frame time are set here, and no mouse or key reaches the panel. Objective-C++ with ARC.
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dev_shot.h"
#include "fonts.h"
#include "imgui.h"
#include "imgui_impl_metal.h"
#include "panel.h"

/* frames drawn for one capture: the first lays the windows out, the next ones draw them settled */
#define SHOT_FRAMES 3

static struct
{
	id<MTLDevice> device;
	id<MTLCommandQueue> queue;
	id<MTLTexture> target;
	panel_t panel;
	float width, height, scale;
	int started;
} G;

int dev_shotStart(int width, int height, double scale, char *err, size_t n)
{
	if (width < 760 || height < 420 || width > 4000 || height > 4000 || !(scale >= 1.0 && scale <= 3.0))
	{
		snprintf(err, n, "the size is %dx%d at %.2f: 760x420 to 4000x4000 points, 1 to 3 pixels a point", width,
			height, scale);
		return -1;
	}
	G.device = MTLCreateSystemDefaultDevice();
	if (G.device == nil)
	{
		snprintf(err, n, "no Metal device");
		return -1;
	}
	G.queue = [G.device newCommandQueue];
	const NSUInteger w = (NSUInteger)lround(width * scale), h = (NSUInteger)lround(height * scale);
	MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
		width:w height:h mipmapped:NO];
	d.usage = MTLTextureUsageRenderTarget;
	d.storageMode = MTLStorageModeShared;	/* Apple silicon: the CPU reads the pixels where the GPU wrote them */
	G.target = [G.device newTextureWithDescriptor:d];
	if (G.queue == nil || G.target == nil)
	{
		snprintf(err, n, "the Metal target of %lux%lu pixels could not be made", (unsigned long)w, (unsigned long)h);
		return -1;
	}
	G.width = (float)width;
	G.height = (float)height;
	G.scale = (float)scale;

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.IniFilename = NULL;
	io.LogFilename = NULL;
	if (!emu_loadFont())
	{
		snprintf(err, n, "the system font Menlo could not be loaded");
		ImGui::DestroyContext();
		return -1;
	}
	emu_loadDisplayFont();
	ImGui_ImplMetal_Init(G.device);
	panel_init(&G.panel);
	G.started = 1;
	return 0;
}

/* the texture's BGRA pixels as an sRGB PNG */
static int writePng(const char *path, char *err, size_t n)
{
	const size_t w = G.target.width, h = G.target.height, row = w * 4u;
	NSMutableData *pixels = [NSMutableData dataWithLength:row * h];
	[G.target getBytes:pixels.mutableBytes bytesPerRow:row fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
	CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	CGDataProviderRef data = CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);
	/* BGRA in memory is ARGB in a little-endian word; the alpha is the clear colour's 1, not needed */
	CGImageRef image = CGImageCreate(w, h, 8, 32, row, space, kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst,
		data, NULL, false, kCGRenderingIntentDefault);
	CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
	CGImageDestinationRef out = url != NULL ? CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL) : NULL;
	int ok = image != NULL && out != NULL;
	if (ok)
	{
		CGImageDestinationAddImage(out, image, NULL);
		ok = CGImageDestinationFinalize(out);
	}
	if (out != NULL)
		CFRelease(out);
	if (url != NULL)
		CFRelease(url);
	if (image != NULL)
		CGImageRelease(image);
	CGDataProviderRelease(data);
	CGColorSpaceRelease(space);
	if (!ok)
	{
		snprintf(err, n, "%s could not be written", path);
		return -1;
	}
	return 0;
}

int dev_shot(app_shell_t *s, const char *path, char *err, size_t n)
{
	if (!G.started)
	{
		snprintf(err, n, "the renderer has not started");
		return -1;
	}
	if (app_shellSnapshot(s) == NULL)
	{
		snprintf(err, n, "no snapshot yet: the panel would be empty");
		return -1;
	}
	ImGuiIO &io = ImGui::GetIO();
	for (int f = 0; f < SHOT_FRAMES; f++)
	{
		@autoreleasepool
		{
			io.DisplaySize = ImVec2(G.width, G.height);
			io.DisplayFramebufferScale = ImVec2(G.scale, G.scale);	/* ImGui 1.92 rasterises the fonts at this density */
			io.DeltaTime = 1.0f / 60.0f;
			MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
			pass.colorAttachments[0].texture = G.target;
			pass.colorAttachments[0].loadAction = MTLLoadActionClear;
			pass.colorAttachments[0].storeAction = MTLStoreActionStore;
			pass.colorAttachments[0].clearColor = MTLClearColorMake(0.098, 0.118, 0.149, 1.0);	/* the app's (main.mm) */
			id<MTLCommandBuffer> cb = [G.queue commandBuffer];
			ImGui_ImplMetal_NewFrame(pass);
			ImGui::NewFrame();
			panel_frame(&G.panel, s);
			ImGui::Render();
			id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
			ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
			[enc endEncoding];
			[cb commit];
			[cb waitUntilCompleted];
			if (cb.status != MTLCommandBufferStatusCompleted)
			{
				snprintf(err, n, "the GPU did not finish the frame");
				return -1;
			}
		}
		(void)panel_request(&G.panel, NULL);	/* nothing asks for a folder without a mouse; dropped all the same */
	}
	return writePng(path, err, n);
}

void dev_shotKnob(unsigned k, int degrees)
{
	if (k >= 1u && k <= PANEL_KNOBS)
		G.panel.knobAngle[k - 1u] = ((G.panel.knobAngle[k - 1u] + degrees) % 360 + 360) % 360;
}

void dev_shotStop(void)
{
	if (!G.started)
		return;
	ImGui_ImplMetal_Shutdown();
	ImGui::DestroyContext();
	G.started = 0;
}
