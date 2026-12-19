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
#include "logging.h"
#include "mem.h"
#include "vga.h"
#include "paging.h"
#include "cpu.h"

extern bool non_cga_ignore_oddeven_engage;
extern bool vga_ignore_extended_memory_bit;

static inline void vga_vram_write_trigger_update(void) {
	vga.draw.must_complete_frame = true;
}

/* how much delay to add to VGA memory I/O in nanoseconds */
int vga_memio_delay_ns = 450;
void VGAMEM_USEC_read_delay() {
	if (vga_memio_delay_ns > 0) {
		Bits delaycyc = (CPU_CycleMax * vga_memio_delay_ns) / 1000000;
//		if(GCC_UNLIKELY(CPU_Cycles < 3*delaycyc)) delaycyc = 0; //Else port access will set cycles to 0. which might trigger problem with games which read 16 bit values
		CPU_Cycles -= delaycyc;
		CPU_IODelayRemoved += delaycyc;
	}
}

void VGAMEM_USEC_write_delay() {
	if (vga_memio_delay_ns > 0) {
		Bits delaycyc = (CPU_CycleMax * vga_memio_delay_ns * 3) / (1000000 * 4);
//		if(GCC_UNLIKELY(CPU_Cycles < 3*delaycyc)) delaycyc = 0; //Else port access will set cycles to 0. which might trigger problem with games which read 16 bit values
		CPU_Cycles -= delaycyc;
		CPU_IODelayRemoved += delaycyc;
	}
}

//Nice one from DosEmu
INLINE static uint32_t RasterOp(uint32_t input,uint32_t mask) {
	switch (vga.config.raster_op) {
		case 0x00:	/* None */
			return (input & mask) | (vga.latch.d & ~mask);
		case 0x01:	/* AND */
			return (input | ~mask) & vga.latch.d;
		case 0x02:	/* OR */
			return (input & mask) | vga.latch.d;
		case 0x03:	/* XOR */
			return (input & mask) ^ vga.latch.d;
	}
	return 0;
}

INLINE static uint32_t ModeOperation(uint8_t val) {
	uint32_t full;
	switch (vga.config.write_mode) {
		case 0x00:
			// Write Mode 0: In this mode, the host data is first rotated as per the Rotate Count field, then the Enable Set/Reset mechanism selects data from this or the Set/Reset field. Then the selected Logical Operation is performed on the resulting data and the data in the latch register. Then the Bit Mask field is used to select which bits come from the resulting data and which come from the latch register. Finally, only the bit planes enabled by the Memory Plane Write Enable field are written to memory. 
			val=((val >> vga.config.data_rotate) | (val << (8-vga.config.data_rotate)));
			full=ExpandTable[val];
			full=(full & vga.config.full_not_enable_set_reset) | vga.config.full_enable_and_set_reset; 
			full=RasterOp(full,vga.config.full_bit_mask);
			break;
		case 0x01:
			// Write Mode 1: In this mode, data is transferred directly from the 32 bit latch register to display memory, affected only by the Memory Plane Write Enable field. The host data is not used in this mode. 
			full=vga.latch.d;
			break;
		case 0x02:
			//Write Mode 2: In this mode, the bits 3-0 of the host data are replicated across all 8 bits of their respective planes. Then the selected Logical Operation is performed on the resulting data and the data in the latch register. Then the Bit Mask field is used to select which bits come from the resulting data and which come from the latch register. Finally, only the bit planes enabled by the Memory Plane Write Enable field are written to memory. 
			full=RasterOp(FillTable[val&0xF],vga.config.full_bit_mask);
			break;
		case 0x03:
			// Write Mode 3: In this mode, the data in the Set/Reset field is used as if the Enable Set/Reset field were set to 1111b. Then the host data is first rotated as per the Rotate Count field, then logical ANDed with the value of the Bit Mask field. The resulting value is used on the data obtained from the Set/Reset field in the same way that the Bit Mask field would ordinarily be used. to select which bits come from the expansion of the Set/Reset field and which come from the latch register. Finally, only the bit planes enabled by the Memory Plane Write Enable field are written to memory.
			val=((val >> vga.config.data_rotate) | (val << (8-vga.config.data_rotate)));
			full=RasterOp(vga.config.full_set_reset,ExpandTable[val] & vga.config.full_bit_mask);
			break;
		default:
			LOG(LOG_VGAMISC,LOG_NORMAL)("VGA:Unsupported write mode %d",vga.config.write_mode);
			full=0;
			break;
	}
	return full;
}

/* Gonna assume that whoever maps vga memory, maps it on 32/64kb boundary */

#define VGA_PAGE_A0		(0xA0000/4096)
#define VGA_PAGE_B0		(0xB0000/4096)
#define VGA_PAGE_B8		(0xB8000/4096)

static Bitu window_mask;

static inline Bitu VGA_Generic_Read_Handler(PhysPt planeaddr,PhysPt rawaddr,unsigned char plane) {
	const unsigned char hobit_n = ((vga.seq.memory_mode&2/*Extended Memory*/) || (vga_ignore_extended_memory_bit && IS_VGA_ARCH)) ? 16u : 14u;

	/* Sequencer Memory Mode Register (04h)
	 * bits[3:3] = Chain 4 enable
	 * bits[2:2] = Odd/Even Host Memory Write Addressing Disable
	 * bits[1:1] = Extended memory (when EGA cards have > 64KB of RAM)
	 * 
	 * NTS: Real hardware experience says that despite the name, the Odd/Even bit affects reading as well */
	if (!(vga.seq.memory_mode&4) && !non_cga_ignore_oddeven_engage)/* Odd Even Host Memory Write Addressing Disable (is not set) */
		plane = (plane & ~1u) + (rawaddr & 1u);

	/* Graphics Controller: Miscellaneous Graphics Register register (06h)
	 * bits[3:2] = memory map select
	 * bits[1:1] = Chain Odd/Even Enable
	 * bits[0:0] = Alphanumeric Mode Disable
	 *
	 * http://www.osdever.net/FreeVGA/vga/graphreg.htm
	 *
	 * When enabled, address bit A0 (bit 0) becomes bit 0 of the plane index.
	 * Then when addressing VRAM A0 is replaced by a "higher order bit", which is
	 * probably A14 or A16 depending on Extended Memory bit 1 in Sequencer register 04h memory mode */
	if ((vga.gfx.miscellaneous&2) && !non_cga_ignore_oddeven_engage) {/* Odd/Even enable */
		const PhysPt mask = (vga.config.compatible_chain4 ? 0u : ~0xFFFFu) + (1u << hobit_n) - 2u;
		const PhysPt hobit = (planeaddr >> hobit_n) & 1u;
		/* 1 << 14 =     0x4000
		 * 1 << 14 - 1 = 0x3FFF
		 * 1 << 14 - 2 = 0x3FFE
		 * The point is to mask upper bit AND the LSB */
		planeaddr = (planeaddr & mask & (vga.mem.memmask >> 2u)) + hobit;
	}
	else {
		const PhysPt mask = (vga.config.compatible_chain4 ? 0u : ~0xFFFFu) + (1u << hobit_n) - 1u;
		planeaddr &= mask & (vga.mem.memmask >> 2u);
	}

	vga.latch.d=((uint32_t*)vga.mem.linear)[planeaddr];
	switch (vga.config.read_mode) {
		case 0:
			return (vga.latch.b[plane]);
		case 1:
			VGA_Latch templatch;
			templatch.d=(vga.latch.d & FillTable[vga.config.color_dont_care]) ^ FillTable[vga.config.color_compare & vga.config.color_dont_care];
			return (uint8_t)~(templatch.b[0] | templatch.b[1] | templatch.b[2] | templatch.b[3]);
	}

	return 0;
}

template <const bool chained> static inline void VGA_Generic_Write_Handler(PhysPt planeaddr,PhysPt rawaddr,uint8_t val) {
	const unsigned char hobit_n = ((vga.seq.memory_mode&2/*Extended Memory*/) || (vga_ignore_extended_memory_bit && IS_VGA_ARCH)) ? 16u : 14u;
	uint32_t mask = vga.config.full_map_mask;

	/* Sequencer Memory Mode Register (04h)
	 * bits[3:3] = Chain 4 enable
	 * bits[2:2] = Odd/Even Host Memory Write Addressing Disable
	 * bits[1:1] = Extended memory (when EGA cards have > 64KB of RAM)
	 * 
	 * NTS: Real hardware experience says that despite the name, the Odd/Even bit affects reading as well */
	if (chained) {
		if (!(vga.seq.memory_mode&4) && !non_cga_ignore_oddeven_engage)/* Odd Even Host Memory Write Addressing Disable (is not set) */
			mask &= 0xFF00FFu << ((rawaddr & 1u) * 8u);
		else
			mask &= 0xFFu << ((rawaddr & 3u) * 8u);
	}
	else {
		if (!(vga.seq.memory_mode&4) && !non_cga_ignore_oddeven_engage)/* Odd Even Host Memory Write Addressing Disable (is not set) */
			mask &= 0xFF00FFu << ((rawaddr & 1u) * 8u);
	}

	/* Graphics Controller: Miscellaneous Graphics Register register (06h)
	 * bits[3:2] = memory map select
	 * bits[1:1] = Chain Odd/Even Enable
	 * bits[0:0] = Alphanumeric Mode Disable
	 *
	 * http://www.osdever.net/FreeVGA/vga/graphreg.htm
	 *
	 * When enabled, address bit A0 (bit 0) becomes bit 0 of the plane index.
	 * Then when addressing VRAM A0 is replaced by a "higher order bit", which is
	 * probably A14 or A16 depending on Extended Memory bit 1 in Sequencer register 04h memory mode */
	if ((vga.gfx.miscellaneous&2) && !non_cga_ignore_oddeven_engage) {/* Odd/Even enable */
		const PhysPt mask = (vga.config.compatible_chain4 ? 0u : ~0xFFFFu) + (1u << hobit_n) - 2u;
		const PhysPt hobit = (planeaddr >> hobit_n) & 1u;
		/* 1 << 14 =     0x4000
		 * 1 << 14 - 1 = 0x3FFF
		 * 1 << 14 - 2 = 0x3FFE
		 * The point is to mask upper bit AND the LSB */
		planeaddr = (planeaddr & mask & (vga.mem.memmask >> 2u)) + hobit;
	}
	else {
		const PhysPt mask = (vga.config.compatible_chain4 ? 0u : ~0xFFFFu) + (1u << hobit_n) - 1u;
		planeaddr &= mask & (vga.mem.memmask >> 2u);
	}

	uint32_t data=ModeOperation(val);
	VGA_Latch pixels;

	pixels.d =((uint32_t*)vga.mem.linear)[planeaddr];
	pixels.d&=~mask;
	pixels.d|=(data & mask);

	((uint32_t*)vga.mem.linear)[planeaddr]=pixels.d;
}

// Fast version especially for 256-color mode.
// In most cases all the remapping, bit operations, and such are unnecessary, and having an alternate
// path for this case hopefully addresses complaints by other DOSBox forks and users about "worse VGA
// performance"
class VGA_ChainedVGA_Handler : public PageHandler {
public:
	VGA_ChainedVGA_Handler() : PageHandler(PFLAG_NOCODE) {}
	template <typename T> static INLINE bool withinplanes(const PhysPt a) {
		/* NTS: Comparing against template parameter is optimized down to the line of code matching size of type T with no runtime compare */
		if (sizeof(T) == 4) return (a & 3u) == 0;
		if (sizeof(T) == 2) return (a & 1u) == 0;
		return true;
	}
	static INLINE PhysPt chain4remap(const PhysPt addr) {
		/* This is how chained 256-color mode actually works when mapping to planar memory underneath.
		 * This is why 256-color mode needs the DWORD mode of the CRTC and why switching to BYTE mode
		 * messes up the display (except on Tseng Labs ET3000/ET4000 cards). */
		// planar byte offset = addr & ~3u      (discard low 2 bits)
		// planer index = addr & 3u             (use low 2 bits as plane index)
		return ((addr & ~3u) << 2u) + (addr & 3u);
	}
	static INLINE PhysPt map(const PhysPt addr) {
		return chain4remap((PAGING_GetPhysicalAddress(addr)&window_mask))&vga.mem.memmask;
	}
	template <typename T=uint8_t> static INLINE T do_read_aligned(const PhysPt a) {
		return *((T*)(&vga.mem.linear[a]));
	}
	template <typename T=uint8_t> static INLINE T do_read(const PhysPt a) {
		if (withinplanes<T>(a)) /* aligned, do a fast typecast read */
			return do_read_aligned<T>(map(a));
		else if (sizeof(T) == 4) /* not aligned, split 32-bit to two 16-bit */
			return (uint32_t)do_read<uint16_t>(a) + ((uint32_t)do_read<uint16_t>(a+2) << (uint32_t)16u);
		else if (sizeof(T) == 2) /* not aligned, split 16-bit to two 8-bit */
			return (uint16_t)do_read<uint8_t>(a) + ((uint16_t)do_read<uint8_t>(a+1) << (uint32_t)8u);
		else
			return 0xFF; /* should not happen, byte I/O is always aligned */
	}
	template <typename T=uint8_t> static INLINE void do_write_aligned(const PhysPt a,const T v) {
		vga_vram_write_trigger_update();
		*((T*)(&vga.mem.linear[a])) = v;
	}
	template <typename T=uint8_t> static INLINE void do_write(const PhysPt a,const T v) {
		if (withinplanes<T>(a)) /* aligned, do a fast typecast write */
			do_write_aligned<T>(map(a),v);
		else if (sizeof(T) == 4) /* not aligned, split 32-bit to two 16-bit */
			{ do_write<uint16_t>(a,uint16_t(v)); do_write<uint16_t>(a+2,uint16_t(v >> (T)16u)); }
		else if (sizeof(T) == 2) /* not aligned, split 16-bit to two 8-bit */
			{ do_write<uint8_t>(a,uint8_t(v)); do_write<uint8_t>(a+1,uint8_t(v >> (T)8u)); }
	}

	uint8_t readb(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint8_t>(addr);
	}
	uint16_t readw(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint16_t>(addr);
	}
	uint32_t readd(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint32_t>(addr);
	}
	void writeb(PhysPt addr, uint8_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint8_t>(addr,val);
	}
	void writew(PhysPt addr,uint16_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint16_t>(addr,val);
	}
	void writed(PhysPt addr,uint32_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint32_t>(addr,val);
	}
};

// Slow accurate emulation.
// This version takes the Graphics Controller bitmask and ROPs into account.
// This is needed for demos that use the bitmask to do color combination or bitplane "page flipping" tricks.
// This code will kick in if running in a chained VGA mode and the graphics controller bitmask register is
// changed to anything other than 0xFF.
//
// Impact Studios "Legend"
//  - The rotating objects, rendered as dots, needs this hack because it uses a combination of masking off
//    bitplanes using the VGA DAC pel mask and drawing on the hidden bitplane using the Graphics Controller
//    bitmask. It also relies on loading the VGA latches with zeros as a form of "overdraw". Without this
//    version the effect will instead become a glowing ball of flickering yellow/red.
class VGA_ChainedVGA_Slow_Handler : public PageHandler {
public:
	VGA_ChainedVGA_Slow_Handler() : PageHandler(PFLAG_NOCODE) {}
	static INLINE PhysPt map(const PhysPt addr) {
		return (PAGING_GetPhysicalAddress(addr)&window_mask); /* masking with vga.mem.memmask not necessary */
	}

	// planar byte offset = addr & ~3u      (discard low 2 bits)
	// planer index = addr & 3u             (use low 2 bits as plane index)
	static INLINE uint8_t readHandler8(PhysPt addr) {
		// FIXME: Does chained mode use the lower 2 bits of the CPU address or does it use the read mode select???
		return VGA_Generic_Read_Handler(addr&~3u, addr, (uint8_t)(addr&3u));
	}
	static INLINE void writeHandler8(PhysPt addr, uint8_t val) {
		vga_vram_write_trigger_update();
		return VGA_Generic_Write_Handler<true/*chained*/>(addr&~3u, addr, (uint8_t)val);
	}

	/* Your C++ compiler can probably optimize this down to just the optimal calls to based on type T... at least GCC does! */
	template <typename T=uint8_t> static INLINE T do_read(const PhysPt a) {
		if (sizeof(T) == 4) /* 32-bit to two 16-bit */
			return (uint32_t)do_read<uint16_t>(a) + ((uint32_t)do_read<uint16_t>(a+2) << (uint32_t)16u);
		else if (sizeof(T) == 2) /* 16-bit to two 8-bit */
			return (uint16_t)do_read<uint8_t>(a) + ((uint16_t)do_read<uint8_t>(a+1) << (uint32_t)8u);
		else
			return (T)readHandler8(map(a));
	}
	template <typename T=uint8_t> static INLINE void do_write(const PhysPt a,const T v) {
		if (sizeof(T) == 4) /* split 32-bit to two 16-bit */
			{ do_write<uint16_t>(a,uint16_t(v)); do_write<uint16_t>(a+2,uint16_t(v >> (T)16u)); }
		else if (sizeof(T) == 2) /* split 16-bit to two 8-bit */
			{ do_write<uint8_t>(a,uint8_t(v)); do_write<uint8_t>(a+1,uint8_t(v >> (T)8u)); }
		else
			writeHandler8(map(a),v);
	}

	uint8_t readb(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint8_t>(addr);
	}
	uint16_t readw(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint16_t>(addr);
	}
	uint32_t readd(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint32_t>(addr);
	}
	void writeb(PhysPt addr, uint8_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint8_t>(addr,val);
	}
	void writew(PhysPt addr,uint16_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint16_t>(addr,val);
	}
	void writed(PhysPt addr,uint32_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint32_t>(addr,val);
	}
};

class VGA_UnchainedVGA_Handler : public PageHandler {
public:
	VGA_UnchainedVGA_Handler() : PageHandler(PFLAG_NOCODE) {}
	static INLINE PhysPt map(const PhysPt addr) {
		return (PAGING_GetPhysicalAddress(addr)&window_mask); /* masking with vga.mem.memmask>>2 not necessary */
	}

	static INLINE uint8_t readHandler8(PhysPt addr) {
		return VGA_Generic_Read_Handler(addr, addr, vga.config.read_map_select);
	}
	static INLINE void writeHandler8(PhysPt addr, uint8_t val) {
		vga_vram_write_trigger_update();
		VGA_Generic_Write_Handler<false/*chained*/>(addr, addr, val);
	}

	/* Your C++ compiler can probably optimize this down to just the optimal calls to based on type T... at least GCC does! */
	template <typename T=uint8_t> static INLINE T do_read(const PhysPt a) {
		if (sizeof(T) == 4) /* 32-bit to two 16-bit */
			return (uint32_t)do_read<uint16_t>(a) + ((uint32_t)do_read<uint16_t>(a+2) << (uint32_t)16u);
		else if (sizeof(T) == 2) /* 16-bit to two 8-bit */
			return (uint16_t)do_read<uint8_t>(a) + ((uint16_t)do_read<uint8_t>(a+1) << (uint32_t)8u);
		else
			return (T)readHandler8(map(a));
	}
	template <typename T=uint8_t> static INLINE void do_write(const PhysPt a,const T v) {
		if (sizeof(T) == 4) /* split 32-bit to two 16-bit */
			{ do_write<uint16_t>(a,uint16_t(v)); do_write<uint16_t>(a+2,uint16_t(v >> (T)16u)); }
		else if (sizeof(T) == 2) /* split 16-bit to two 8-bit */
			{ do_write<uint8_t>(a,uint8_t(v)); do_write<uint8_t>(a+1,uint8_t(v >> (T)8u)); }
		else
			writeHandler8(map(a),v);
	}

	uint8_t readb(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint8_t>(addr);
	}
	uint16_t readw(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint16_t>(addr);
	}
	uint32_t readd(PhysPt addr) override {
		VGAMEM_USEC_read_delay(); return do_read<uint32_t>(addr);
	}
	void writeb(PhysPt addr, uint8_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint8_t>(addr,val);
	}
	void writew(PhysPt addr,uint16_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint16_t>(addr,val);
	}
	void writed(PhysPt addr,uint32_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint32_t>(addr,val);
	}
};

// This version assumes that no raster ops, bit shifts, bit masking, or complicated stuff is enabled
// so that DOS games using 256-color unchained mode in a simple way, or games with simple handling
// of 16-color planar modes, can see a performance improvement. Reading still uses the slower generic
// code because it's uncommon to read back and the unchained mode has planar actions to it.
class VGA_UnchainedVGA_Fast_Handler : public VGA_UnchainedVGA_Handler {
public:
	VGA_UnchainedVGA_Fast_Handler() : VGA_UnchainedVGA_Handler() {}

	/* must mask for writing because the write handler does array lookup */
	static INLINE PhysPt map(const PhysPt addr) {
		return ((PAGING_GetPhysicalAddress(addr)&window_mask))&(vga.mem.memmask>>2u);
	}

	static INLINE void writeHandler8(PhysPt addr, uint8_t val) {
		vga_vram_write_trigger_update();
		((uint32_t*)vga.mem.linear)[addr] =
			(((uint32_t*)vga.mem.linear)[addr] & vga.config.full_not_map_mask) + (ExpandTable[val] & vga.config.full_map_mask);
	}

	template <typename T=uint8_t> static INLINE void do_write(const PhysPt a,const T v) {
		if (sizeof(T) == 4) /* split 32-bit to two 16-bit */
			{ do_write<uint16_t>(a,uint16_t(v)); do_write<uint16_t>(a+2,uint16_t(v >> (T)16u)); }
		else if (sizeof(T) == 2) /* split 16-bit to two 8-bit */
			{ do_write<uint8_t>(a,uint8_t(v)); do_write<uint8_t>(a+1,uint8_t(v >> (T)8u)); }
		else
			writeHandler8(map(a),v);
	}

	void writeb(PhysPt addr, uint8_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint8_t>(addr,val);
	}
	void writew(PhysPt addr,uint16_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint16_t>(addr,val);
	}
	void writed(PhysPt addr,uint32_t val) override {
		VGAMEM_USEC_write_delay(); do_write<uint32_t>(addr,val);
	}
};

static VGA_ChainedVGA_Handler cvga;
static VGA_ChainedVGA_Slow_Handler cvga_slow;
static VGA_UnchainedVGA_Handler uvga;
static VGA_UnchainedVGA_Fast_Handler uvga_fast;

void VGA_SetupHandlers() {
	if (vga.mode == M_ERROR) return;
	non_cga_ignore_oddeven_engage = (vga.seq.memory_mode & 8) != 0;
	PageHandler *handler;
	if (vga.config.chained)
		handler = vga.complexity.flags ? static_cast<PageHandler*>(&cvga_slow) : &cvga;
	else
		handler = vga.complexity.flags || vga.mode == M_TEXT ? &uvga : &uvga_fast;

	const Bitu map = (vga.gfx.miscellaneous >> 2) & 3;
	const Bitu base = map == 3 ? VGA_PAGE_B8 : map == 2 ? VGA_PAGE_B0 : VGA_PAGE_A0;
	const Bitu pages = map == 0 ? 32 : map == 1 ? 16 : 8;
	window_mask = map < 2 ? 0xffff : 0x7fff;
	if (base > VGA_PAGE_A0) MEM_ResetPageHandler_Unmapped(VGA_PAGE_A0, base - VGA_PAGE_A0);
	MEM_SetPageHandler(base, pages, handler);
	const Bitu end = base + pages;
	if (end < 0xc0) MEM_ResetPageHandler_Unmapped(end, 0xc0 - end);
	PAGING_ClearTLB();
}

void VGA_SetupMemory() {
	alignas(16) static uint8_t vram[256 * 1024];
	memset(vram, 0, sizeof(vram));
	vga.mem.linear = vga.draw.linear_base = vram;
	vga.mem.memsize = vga.mem.memsize_original = vga.mem.vbe_memsize = sizeof(vram);
	vga.mem.memmask = vga.draw.linear_mask = sizeof(vram) - 1;
	vga.draw.planar_mask = vga.mem.memmask >> 2;
	vga.draw.font_tables[0] = vga.draw.font_tables[1] = vram + 2;
	MEM_ResetPageHandler_Unmapped(VGA_PAGE_A0, 32);
	PAGING_ClearTLB();
}
