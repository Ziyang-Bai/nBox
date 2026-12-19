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
#include "inout.h"
#include "logging.h"
#include "video.h"
#include "vga.h"

extern bool vga_8bit_dac;

static bool palette_changed;

/*
3C6h (R/W):  PEL Mask
bit 0-7  This register is anded with the palette index sent for each dot.
         Should be set to FFh.

3C7h (R):  DAC State Register
bit 0-1  0 indicates the DAC is in Write Mode and 3 indicates Read mode.

3C7h (W):  PEL Address Read Mode
bit 0-7  The PEL data register (0..255) to be read from 3C9h.
Note: After reading the 3 bytes at 3C9h this register will increment,
      pointing to the next data register.

3C8h (R/W):  PEL Address Write Mode
bit 0-7  The PEL data register (0..255) to be written to 3C9h.
Note: After writing the 3 bytes at 3C9h this register will increment, pointing
      to the next data register.

3C9h (R/W):  PEL Data Register
bit 0-5  Color value
Note:  Each read or write of this register will cycle through first the
       registers for Red, Blue and Green, then increment the appropriate
       address register, thus the entire palette can be loaded by writing 0 to
       the PEL Address Write Mode register 3C8h and then writing all 768 bytes
       of the palette to this register.
*/

enum {DAC_READ,DAC_WRITE};

static inline uint8_t dacexpand(const uint8_t v,const uint8_t dacshl,const uint8_t dacshr) {
	/* NTS: Expand to int for shift. You never know if some processor might
	 *      limit the bit shift to the number of bits needed for the data
	 *      type. Intel processors for example which only pay attention to
	 *      the low 5 bits after the 8086 (6 bits for 64-bit).
	 *
	 *      In 6-bit mode, v is 6 bits wide. Caller is expected to mask v
	 *      to 6 bits
	 *
	 *      The algorithm here is (x << dacshift) | (x >> (8 - (dacshift * 2u))).
	 *
	 *      For dacshift == 0, the result is v.
	 *      For dacshift == 2, the result is (v << 2) | (v >> 4).
	 *
	 *      If dacshift 2, the idea is to take the top 2 bits and fill in
	 *      the low 2 bits of the result with them. This is equivalent to
	 *      computing (v * 255) / 63 but without a multiply and divide.
	 *      dacshl == 2, dacshr == 4.
	 *
	 *      With apologies to those on GitHub I may have confused explaining
	 *      this algorithm when I was more busy at work compared to a pull
	 *      request that hardcoded (x << dacshift) | (x >> (dacshift * 2)),
	 *      which would happen to work here, but would produce a wrong result
	 *      for anything other than dacshift == 0 or dacshift == 2.
	 *
	 *      ++--------------++
	 *      ||              ||
	 *      001010 -> 00101000
	 *      011001 -> 01000001
	 *      100101 -> 10010110
	 *      110011 -> 11001111
	 *      abcdef    abcdefab
	 */
	if (dacshl == 0)
		return v;
	else
		return	uint8_t((unsigned int)v << (unsigned int)dacshl) |
			uint8_t((unsigned int)v >> (unsigned int)dacshr);
}

static void VGA_DAC_SendColor( Bitu index, Bitu src ) {
    const uint8_t dacshift = vga_8bit_dac ? 0u : 2u;
    const uint8_t dacshl = dacshift;
    const uint8_t dacshr = 8u - (dacshift * 2u); /* take 8 - dacshift bit field and shift right by dacshift i.e. 6 bit field shift right by 4 to fill lower bits. */
    const uint8_t dacmask = (0x100 >> dacshift) - 1u; /* 8-bit = 0xFF 6-bit = 0x3F */
    const uint8_t red = dacexpand(vga.dac.rgb[src].red&dacmask,dacshl,dacshr);
    const uint8_t green = dacexpand(vga.dac.rgb[src].green&dacmask,dacshl,dacshr);
    const uint8_t blue = dacexpand(vga.dac.rgb[src].blue&dacmask,dacshl,dacshr);

    vga.dac.xlat16[index] = GFX_GetRGB(red, green, blue);
}

static void VGA_DAC_UpdateColor(Bitu index) {
    Bitu maskIndex = vga.dac.combine[index & 0x0f];
    if (vga.mode == M_VGA) {
        // IBM VGA sends both nibbles through the attribute palette.
        maskIndex = (maskIndex & 0x0f) | ((vga.dac.combine[index >> 4] & 0x0f) << 4);
    }
    VGA_DAC_SendColor(index, maskIndex & vga.dac.pel_mask);
}

void VGA_DAC_UpdateColorPalette() {
    for (Bitu i = 0; i < 256; i++) VGA_DAC_UpdateColor(i);
    palette_changed = false;
    vga.draw.must_complete_frame = true;
}

void VGA_DAC_DeferredUpdateColorPalette() {
    if (palette_changed) VGA_DAC_UpdateColorPalette();
}

void write_p3c6(Bitu port,Bitu val,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED

    if ( vga.dac.pel_mask != val ) {
        LOG(LOG_VGAMISC,LOG_NORMAL)("VGA:DCA:Pel Mask set to %X", (int)val);
        VGA_RenderOnDemandUpTo();
        vga.dac.pel_mask = (uint8_t)val;
        palette_changed = true;
    }
}


Bitu read_p3c6(Bitu port,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED

    return vga.dac.pel_mask;
}


void write_p3c7(Bitu port,Bitu val,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED

    vga.dac.pel_index=0;
    vga.dac.state=DAC_READ;
    vga.dac.read_index=(uint8_t)val;         /* NTS: Paradise SVGA behavior, read index = x, write index = x + 1 */
    vga.dac.write_index=(uint8_t)(val + 1);
}

Bitu read_p3c7(Bitu port,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED
    if (vga.dac.state==DAC_READ) return 0x3;
    else return 0x0;
}

void write_p3c8(Bitu port,Bitu val,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED

    vga.dac.pel_index=0;
    vga.dac.state=DAC_WRITE;
    vga.dac.write_index=(uint8_t)val;        /* NTS: Paradise SVGA behavior, this affects write index, but not read index */
    vga.dac.read_index = (uint8_t)(val - 1);
}

Bitu read_p3c8(Bitu port, Bitu iolen){
    (void)iolen;//UNUSED
    (void)port;//UNUSED
    return vga.dac.write_index;
}

static unsigned char tmp_dac[3] = {0,0,0};

void write_p3c9(Bitu port,Bitu val,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED

    // allow the full 8 bit ONLY if 8-bit DAC emulation is enabled AND 8-bit DAC mode is on.
    // masking to 6 bits is REQUIRED for some games like "Amulets and Armor", where apparently
    // the use of signed char with palette values can cause "overbright" effects if it can
    // read back the full 8 bits.
    if (!vga_8bit_dac)
        val&=0x3f;
    tmp_dac[vga.dac.pel_index++] = (uint8_t)val;
    if (vga.dac.pel_index == 3) {
        VGA_RenderOnDemandUpTo();
        vga.dac.rgb[vga.dac.write_index] = {tmp_dac[0], tmp_dac[1], tmp_dac[2]};
        vga.dac.read_index = vga.dac.write_index++;
        vga.dac.pel_index = 0;
        palette_changed = true;
    }
}

Bitu read_p3c9(Bitu port,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED
    uint8_t ret;
    switch (vga.dac.pel_index) {
    case 0:
        ret=vga.dac.rgb[vga.dac.read_index].red;
        vga.dac.pel_index=1;
        break;
    case 1:
        ret=vga.dac.rgb[vga.dac.read_index].green;
        vga.dac.pel_index=2;
        break;
    case 2:
        ret=vga.dac.rgb[vga.dac.read_index].blue;
        vga.dac.pel_index=0;
        vga.dac.read_index=vga.dac.write_index++;                           // NTS: Paradise SVGA behavior
        break;
    default:
        LOG(LOG_VGAMISC,LOG_NORMAL)("VGA:DAC:Illegal Pel Index");           //If this can actually happen that will be the day
        ret=0;
        break;
    }
    return ret;
}

void VGA_DAC_CombineColor(uint8_t attr,uint8_t pal) {
    vga.dac.combine[attr] = pal;
    for (unsigned i=attr; i<0x100; i+=0x10) VGA_DAC_UpdateColor(i);
    if (vga.mode == M_VGA) {
        for (unsigned i=0; i<0x10; i++) VGA_DAC_UpdateColor(i + (attr<<4));
    }
    vga.draw.must_complete_frame = true;
}

void VGA_SetupDAC(void) {
    vga.dac.first_changed=256;
    vga.dac.bits=6;
    vga.dac.pel_mask=0xff;
    vga.dac.pel_index=0;
    vga.dac.state=DAC_READ;
    vga.dac.read_index=0;
    vga.dac.write_index=0;
    IO_RegisterWriteHandler(0x3c6,write_p3c6,IO_MB);
    IO_RegisterReadHandler(0x3c6,read_p3c6,IO_MB);
    IO_RegisterWriteHandler(0x3c7,write_p3c7,IO_MB);
    IO_RegisterReadHandler(0x3c7,read_p3c7,IO_MB);
    IO_RegisterWriteHandler(0x3c8,write_p3c8,IO_MB);
    IO_RegisterReadHandler(0x3c8,read_p3c8,IO_MB);
    IO_RegisterWriteHandler(0x3c9,write_p3c9,IO_MB);
    IO_RegisterReadHandler(0x3c9,read_p3c9,IO_MB);
}
