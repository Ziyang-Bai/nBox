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

#include <string.h>
#include "dosbox.h"
#include "vga.h"
#include "render.h"

// A panned scanline can fetch an extra character or pair of planar blocks.
alignas(4) static uint16_t TempLine[1024 + 16];

static inline void EGA_Planar_Common_Block(uint16_t *temps, uint32_t pixels) {
    const uint32_t t1 = (pixels >> 4) & 0x0f0f0f0f;
    const uint32_t t2 = pixels & 0x0f0f0f0f;
    uint32_t tmp;

    tmp =   Expand16Table[0][(t1>>0)&0xFF] |
            Expand16Table[1][(t1>>8)&0xFF] |
            Expand16Table[2][(t1>>16)&0xFF] |
            Expand16Table[3][(t1>>24)&0xFF];
    temps[0] = vga.dac.xlat16[(tmp>> 0ul)&0xFFul];
    temps[1] = vga.dac.xlat16[(tmp>> 8ul)&0xFFul];
    temps[2] = vga.dac.xlat16[(tmp>>16ul)&0xFFul];
    temps[3] = vga.dac.xlat16[(tmp>>24ul)&0xFFul];

    tmp =   Expand16Table[0][(t2>>0)&0xFF] |
            Expand16Table[1][(t2>>8)&0xFF] |
            Expand16Table[2][(t2>>16)&0xFF] |
            Expand16Table[3][(t2>>24)&0xFF];
    temps[4] = vga.dac.xlat16[(tmp>> 0ul)&0xFFul];
    temps[5] = vga.dac.xlat16[(tmp>> 8ul)&0xFFul];
    temps[6] = vga.dac.xlat16[(tmp>>16ul)&0xFFul];
    temps[7] = vga.dac.xlat16[(tmp>>24ul)&0xFFul];
}

static inline void EGA_Planar2BPP_Common_Block(uint16_t *draw, VGA_Latch pixels) {
    uint16_t val,val2;

    /* CGA odd/even mode, first plane and maybe third plane */
    val=pixels.b[0]; val2=pixels.b[2]<<2;
    for (Bitu i=0;i < 4;i++,val <<= 2,val2 <<= 2)
        draw[i] = vga.dac.xlat16[((val>>6)&0x3)|((val2>>6)&0xC)];

    /* CGA odd/even mode, second plane and maybe fourth plane */
    val=pixels.b[1]; val2=pixels.b[3]<<2;
    for (Bitu i=0;i < 4;i++,val <<= 2,val2 <<= 2)
        draw[i+4] = vga.dac.xlat16[((val>>6)&0x3)|((val2>>6)&0xC)];
}

static const uint16_t *VGA_TEXT_Draw_Line(const uint8_t *vram, Bitu vidmask, Bitu vidstart, Bitu line) {
    const Bitu skip = 4u << vga.config.addr_shift;
    const Bitu blocks = vga.draw.blocks + (vga.draw.panning != 0);
    Bitu addr = vidstart << 2;
    uint16_t *draw = TempLine;
    for (Bitu i = 0; i < blocks; ++i, addr += skip) {
        const uint8_t *cell = vram + (addr & vidmask);
        const Bitu chr = cell[0], attr = cell[1];
        uint8_t font = vga.draw.font_tables[(attr >> 3)&1][((chr<<5)+(line&31))*4];
        Bitu background = attr >> 4;
        if (vga.draw.blinking) background &= 7;
        const Bitu foreground = (vga.draw.blink || !(attr & 0x80)) ? attr & 15 : background;
        if (((attr&0x77) == 0x01 && (vga.crtc.underline_location&0x1f) == line) ||
            (vga.draw.cursor.enabled && (vga.draw.cursor.count&8) &&
             line >= vga.draw.cursor.sline && line <= vga.draw.cursor.eline &&
             addr == (vga.draw.cursor.address << 2))) font = 0xff;
        const uint16_t fg = vga.dac.xlat16[foreground], bg = vga.dac.xlat16[background];
        for (unsigned bit = 0x80; bit; bit >>= 1)
            *draw++ = (font & bit) ? fg : bg;
    }
    return TempLine + vga.draw.panning;
}

static const uint16_t *VGA_DrawLine(Bitu vidstart, Bitu line) {
    if (vga.attr.disabled) {
        memset(TempLine, 0, vga.draw.line_length);
        return TempLine;
    }
    // CRTC address bits 13 and 14 can come from the scanline counter for CGA compatibility.
    if (vga.crtc.maximum_scan_line & 0x80) line >>= 1;
    const Bitu offset = ((line & vga.tandy.line_mask) << (2+vga.tandy.line_shift)) & vga.draw.linear_mask;
    const uint8_t *vram = vga.draw.linear_base + offset;
    const Bitu vidmask = vga.draw.linear_mask & ~(vga.tandy.line_mask << 15);
    const Bitu skip = 4u << vga.config.addr_shift;
    if (vga.mode == M_TEXT) return VGA_TEXT_Draw_Line(vram, vidmask, vidstart, line);

    uint16_t *draw = TempLine;
    if (vga.mode == M_VGA) {
        const Bitu poff = vidstart & 3u;
        vidstart &= ~3u;
        const Bitu count = vga.draw.blocks + (poff != 0);
        for (Bitu i = 0; i < count; ++i, vidstart += skip) {
            const uint8_t *p = &vram[vidstart & vidmask];
            *draw++ = vga.dac.xlat16[p[0]];
            *draw++ = vga.dac.xlat16[p[1]];
            *draw++ = vga.dac.xlat16[p[2]];
            *draw++ = vga.dac.xlat16[p[3]];
        }
        return TempLine + poff;
    }

    const bool cga = vga.gfx.mode & 0x20;
    const bool odd_even = !cga && vga.config.addr_shift && (vga.seq.clocking_mode & 4) && (vga.crtc.mode_control & 8);
    if (odd_even && (vidstart & (vidmask + 1u))) vidstart += 4;
    const Bitu count = vga.draw.blocks + (vga.draw.panning != 0);
    for (Bitu i = 0; i < count; ++i) {
        const uint32_t pixels = *(const uint32_t*)&vram[vidstart & vidmask];
        if (cga) EGA_Planar2BPP_Common_Block(draw, pixels);
        else EGA_Planar_Common_Block(draw, pixels);
        vidstart += skip;
        draw += 8;
        if (odd_even) {
            EGA_Planar_Common_Block(draw, (pixels >> 8) | (pixels << 24));
            draw += 8;
            ++i;
            if (!(vidstart & vidmask & ~4u)) vidstart ^= 4u;
        }
    }
    return TempLine + vga.draw.panning;
}

static void VGA_ProcessSplit() {
    vga.draw.has_split = true;
    if (vga.attr.mode_control&0x20) {
        vga.draw.address=0;
        // reset panning to 0 here so we don't have to check for
        // it in the character draw functions. It will be set back
        // to its proper value in v-retrace
        vga.draw.panning=0;
    } else {
        // In text mode only the characters are shifted by panning, not the address;
        // this is done in the text line draw function. EGA/VGA planar is handled the same way.
        vga.draw.address = vga.draw.byte_panning_shift*vga.draw.bytes_skip;
        if (vga.mode == M_VGA) vga.draw.address += vga.draw.panning;
    }
    vga.draw.address_line=0;
}

static void VGA_Update_SplitLineCompare() {
    vga.draw.split_line = (vga.config.line_compare + 1) / vga.draw.render_max;
    vga.draw.split_line -= vga.draw.vblank_skip;
}

void VGA_SetBlinking(Bitu enabled) {
    vga.draw.blinking = enabled != 0;
    if (enabled) vga.attr.mode_control |= 0x08;
    else vga.attr.mode_control &= ~0x08;
}

static void VGA_RenderLines(Bitu scanline) {
    VGA_DAC_DeferredUpdateColorPalette();
    VGA_Update_SplitLineCompare();
    while (vga.draw.lines_done < vga.draw.lines_total && vga.draw.hsync_events < scanline) {
        RENDER_DrawLine(VGA_DrawLine(vga.draw.address, vga.draw.address_line));
        vga.draw.hsync_events += vga.draw.render_max;
        vga.draw.address_line += vga.draw.render_max;
        if (vga.draw.address_line >= vga.draw.address_line_total) {
            vga.draw.address_line -= vga.draw.address_line_total;
            vga.draw.address += vga.draw.address_add;
        }
        if (++vga.draw.lines_done == vga.draw.split_line) VGA_ProcessSplit();
    }
    if (vga.draw.lines_done == vga.draw.lines_total) RENDER_EndUpdate(false);
}

void VGA_RenderOnDemandUpTo() {
    // Finish the part of the raster that used the old register values.
    vga.draw.must_complete_frame = true;
    if (!render.updating) return;
    const double dt = PIC_FullIndex() - vga.draw.delay.framestart;
    const int line = int(dt / vga.draw.delay.htotal + 0.75);
    if (line > 0) VGA_RenderLines(line);
}

static void VGA_VertInterrupt(Bitu) {
    if ((vga.crtc.vertical_retrace_end & 0x30) == 0x10) vga.draw.vret_triggered = true;
}

static void VGA_DisplayStartLatch(Bitu) {
    if (render.updating) VGA_RenderLines(vga.draw.lines_total * vga.draw.render_max);
    const Bitu addr = vga.config.display_start & vga.mem.memmask;
    if (vga.config.real_start != addr || vga.draw.bytes_skip != vga.config.bytes_skip)
        vga.draw.must_complete_frame = true;
    vga.config.real_start = addr;
    vga.draw.bytes_skip = vga.config.bytes_skip;
}

static void VGA_PanningLatch(Bitu) {
    if (vga.draw.panning != vga.config.pel_panning) vga.draw.must_complete_frame = true;
    vga.draw.panning = vga.config.pel_panning;
}


static void VGA_VerticalTimer(Bitu) {
    if (render.updating) VGA_RenderLines(vga.draw.lines_total * vga.draw.render_max);
    vga.draw.delay.framestart = PIC_GetCurrentEventTime();
    PIC_AddEvent(VGA_VerticalTimer, vga.draw.delay.vtotal);
    PIC_AddEvent(VGA_DisplayStartLatch, vga.draw.delay.vrstart);
    PIC_AddEvent(VGA_PanningLatch, vga.draw.delay.vrend);
    PIC_AddEvent(VGA_VertInterrupt, vga.draw.delay.vdend + 0.005);
    ++vga.draw.cursor.count;
    if (vga.mode == M_TEXT && (vga.draw.cursor.enabled || vga.draw.blinking) && !(vga.draw.cursor.count & 7))
        vga.draw.must_complete_frame = true;
    if (!RENDER_StartUpdate()) return;

    vga.draw.must_complete_frame = false;
    vga.draw.hsync_events = vga.draw.lines_done = 0;
    vga.draw.linear_mask = vga.mem.memmask;
    if (!(vga.seq.memory_mode & 2) && !vga_ignore_extended_memory_bit) vga.draw.linear_mask &= 0xffff;
    vga.draw.planar_mask = vga.draw.linear_mask >> 2;
    vga.draw.byte_panning_shift = vga.mode == M_TEXT ? 2 : 4;
    vga.draw.address = vga.config.real_start + vga.draw.bytes_skip;
    if (vga.mode == M_TEXT) {
        vga.draw.cursor.address = vga.config.cursor_start << vga.config.addr_shift;
        vga.draw.blink = !vga.draw.blinking || (vga.draw.cursor.count & 16);
    } else {
        vga.draw.address *= 4;
    }
    vga.draw.address <<= vga.config.addr_shift;
    if (vga.mode == M_VGA) vga.draw.address += vga.draw.panning;
    vga.draw.address_line = vga.config.hlines_skip + vga.draw.vblank_skip;
    vga.draw.address += vga.draw.address_add * (vga.draw.address_line / vga.draw.address_line_total);
    vga.draw.address_line %= vga.draw.address_line_total;
    VGA_Update_SplitLineCompare();
    if ((Bits)vga.draw.split_line <= 0) {
        VGA_ProcessSplit();
        const Bitu skip = 0u - vga.draw.split_line;
        vga.draw.address_line = skip % vga.draw.address_line_total;
        vga.draw.address += vga.draw.address_add * (skip / vga.draw.address_line_total);
    }
}

void VGA_KillDrawing() {
    PIC_RemoveEvents(VGA_VerticalTimer);
    PIC_RemoveEvents(VGA_DisplayStartLatch);
    PIC_RemoveEvents(VGA_PanningLatch);
    PIC_RemoveEvents(VGA_VertInterrupt);
    RENDER_EndUpdate(true);
}

void VGA_CheckScanLength() {
    const Bitu bytes = vga.mode == M_TEXT ? 2u : 8u;
    vga.draw.address_add = vga.config.scan_len * (bytes << vga.config.addr_shift);
}

void VGA_SetupDrawing(Bitu) {
	VGA_KillDrawing();
	vga.draw.resizing = false;
	if (vga.mode == M_ERROR) return;

	/* Calculate the FPS for this screen */
	Bitu oscclock = 0, clock;
	Bitu htotal, hdend, hbstart, hbend, hrstart, hrend;
	Bitu vtotal, vdend, vbstart, vbend, vrstart, vrend;
	const Bitu hbend_mask = 0x3f, vbend_mask = 0xff;

	htotal = vga.crtc.horizontal_total;
	hdend = vga.crtc.horizontal_display_end;
	hbend = vga.crtc.end_horizontal_blanking&0x1F;
	hbstart = vga.crtc.start_horizontal_blanking;
	hrstart = vga.crtc.start_horizontal_retrace;

	vtotal= vga.crtc.vertical_total | ((vga.crtc.overflow & 1u) << 8u);
	vdend = vga.crtc.vertical_display_end | ((vga.crtc.overflow & 2u) << 7u);
	vbstart = vga.crtc.start_vertical_blanking | ((vga.crtc.overflow & 0x08u) << 5u);
	vrstart = vga.crtc.vertical_retrace_start + ((vga.crtc.overflow & 0x04u) << 6u);
	hbend |= (vga.crtc.end_horizontal_retrace & 0x80u) >> 2u;
	vtotal |= (vga.crtc.overflow & 0x20u) << 4u;
	vdend |= (vga.crtc.overflow & 0x40u) << 3u;
	vbstart |= (vga.crtc.maximum_scan_line & 0x20u) << 4u;
	vrstart |= ((vga.crtc.overflow & 0x80u) << 2u);
	htotal += 5;
	vtotal += 2;
	hdend += 1;
	vdend += 1;

	// horizontal blanking
	if (hbend <= (hbstart & hbend_mask)) hbend += hbend_mask + 1;
	hbend += hbstart - (hbstart & hbend_mask);

	// horizontal retrace
	hrend = vga.crtc.end_horizontal_retrace & 0x1f;
	if (hrend <= (hrstart&0x1f)) hrend += 32;
	hrend += hrstart - (hrstart&0x1f);

	// vertical retrace
	vrend = vga.crtc.vertical_retrace_end & 0xf;
	if (vrend <= (vrstart&0xf)) vrend += 16;
	vrend += vrstart - (vrstart&0xf);

	// vertical blanking
	vbend = vga.crtc.end_vertical_blanking & vbend_mask;
	if (vbstart != 0) {
		vbstart += 1;
		if (vbend <= (vbstart & vbend_mask)) vbend += vbend_mask + 1;
		vbend += vbstart - (vbstart & vbend_mask);
	}
	vbend++;

	oscclock = ((vga.misc_output >> 2) & 3) ? 28322000 : 25175000;
	clock = oscclock / ((vga.seq.clocking_mode & 1) ? 8 : 9);
	if (vga.seq.clocking_mode & 8) clock /= 2;
	if (hbstart < hdend) hdend = hbstart;
	if (vdend > vtotal) vdend = vtotal;

	// Horizontal total (that's how long a line takes with whistles and bells)
	vga.draw.delay.htotal = htotal*1000.0/clock; //in milliseconds
	// Start and End of horizontal blanking
	vga.draw.delay.hblkstart = hbstart*1000.0/clock; //in milliseconds
	vga.draw.delay.hblkend = hbend*1000.0/clock;
	// Start and End of horizontal retrace
	vga.draw.delay.hrstart = hrstart*1000.0/clock;
	vga.draw.delay.hrend = hrend*1000.0/clock;
	// Start and End of vertical blanking
	vga.draw.delay.vblkstart = vbstart * vga.draw.delay.htotal;
	vga.draw.delay.vblkend = vbend * vga.draw.delay.htotal;
	// Start and End of vertical retrace pulse
	vga.draw.delay.vrstart = vrstart * vga.draw.delay.htotal;
	vga.draw.delay.vrend = vrend * vga.draw.delay.htotal;

	Bitu vblank_skip = 0;
	if (vbstart < vtotal) {
		if (vbend > vtotal) {
			vblank_skip = vbend & 0x7f;
			if (vblank_skip == 1) vblank_skip = 0;
			if (vbstart < vdend) vdend = vbstart;
		} else if (vbstart <= 1) {
			vblank_skip = vbend;
		} else if (vbstart < vdend && vbend >= vdend) {
			vdend = vbstart;
		}
	}
	if (vblank_skip >= vdend) return;
	vdend -= vblank_skip;
	vga.draw.vblank_skip = vblank_skip;
	vga.draw.delay.vdend = vdend * vga.draw.delay.htotal;
	vga.draw.delay.vtotal = vtotal * vga.draw.delay.htotal;

	// The LCD scales 80 columns as 640 pixels; omit the ninth spacing dot.
	const Bitu width = hdend * (vga.mode == M_VGA ? 4 : 8);
	vga.draw.address_line_total = (vga.crtc.maximum_scan_line & 31) + 1;
	if (vga.crtc.maximum_scan_line & 0x80) vga.draw.address_line_total *= 2;
	vga.draw.render_max = (vga.mode != M_TEXT && !(vga.draw.address_line_total & 1)) ? 2 : 1;
	const Bitu height = vdend / vga.draw.render_max;
	if (!width || !height || width > vga.max_svga_width || height > vga.max_svga_height) return;

	vga.draw.blocks = hdend;
	vga.draw.lines_total = height;
	vga.draw.line_length = width * sizeof(uint16_t);
	vga.draw.oscclock = oscclock;
	vga.draw.clock = clock;
	vga.draw.bpp = 16;
	vga.draw.vret_triggered = false;
	VGA_CheckScanLength();
	VGA_DAC_UpdateColorPalette();
	if (width != vga.draw.width || height != vga.draw.height) {
		vga.draw.width = width;
		vga.draw.height = height;
		RENDER_SetSize(width, height);
	}
	VGA_VerticalTimer(0);
}
