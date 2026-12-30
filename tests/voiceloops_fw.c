/*
 * voiceloops_fw.c: the firmware's loops for test_voiceloops, in strict IEEE arithmetic (the
 * other tests build these files with -ffast-math, which may give other last bits).
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "../Core/Src/Soundengine/DSPAudio/1PoleLp.c"
#include "../Core/Src/Soundengine/DSPAudio/distortion.c"
#include "../Core/Src/Soundengine/DSPAudio/ResonantFilter.c"
#include "../Core/Src/Soundengine/DSPAudio/Oscillator.c"
#include "../Core/Src/Soundengine/DSPAudio/FX/Delay.c"
