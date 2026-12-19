/* Modified for nBOX-X on 2026-12-18. */

/*
 *  Copyright (C) 2002-2021  The DOSBox Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include "dosbox.h"
#include "render.h"
#include "vga.h"
#include <string.h>

Render_t render;
static uint8_t *pixels;
static Bitu pitch, run;
static bool redraw;
// A VGA vertical display end register has ten bits. The first run is unchanged.
static uint16_t changedLines[1024 + 1];

void RENDER_EndUpdate(bool abort) {
    if (!render.updating) return;
    render.updating = false;
    GFX_EndUpdate(abort ? nullptr : changedLines);
    redraw = abort;
}

static void RENDER_CallBack(GFX_CallBackFunctions_t function) {
    RENDER_EndUpdate(true);
    if (function != GFX_CallBackStop) {
        redraw = true;
        vga.draw.must_complete_frame = true;
    }
}

void RENDER_SetSize(Bitu width, Bitu height) {
    RENDER_EndUpdate(true);
    GFX_SetSize(width, height, GFX_CAN_16, 1, 1, RENDER_CallBack);
    render.frameskip.count = 0;
    redraw = true;
}

bool RENDER_StartUpdate() {
    if (render.frameskip.count) {
        --render.frameskip.count;
        return false;
    }
    if (!vga.draw.must_complete_frame) return false;
    if (!GFX_StartUpdate(pixels, pitch)) return false;
    render.frameskip.count = render.frameskip.max;
    render.updating = true;
    run = 0;
    changedLines[0] = 0;
    return true;
}

void RENDER_DrawLine(const uint16_t *src) {
    // The zoom surface doubles as our RGB565 scanline cache.
    const bool changed = redraw || memcmp(pixels, src, pitch) != 0;
    if (changed) memcpy(pixels, src, pitch);
    if (changed != (run & 1u)) changedLines[++run] = 0;
    ++changedLines[run];
    pixels += pitch;
}
