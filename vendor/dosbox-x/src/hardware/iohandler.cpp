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

#include <assert.h>
#include "dosbox.h"
#include "inout.h"
#include "setup.h"
#include "cpu.h"
#include <new>

// Only the port banks with installed devices need storage.
struct IO_Port {
	IO_ReadHandler *read[3];
	IO_WriteHandler *write[3];
};
static IO_Port *banks[256] = {};

static IO_Port *IO_GetPort(Bitu port,bool allocate) {
	auto &bank = banks[port >> 8];
	if (!bank) {
		if (!allocate) return nullptr;
		bank = new(std::nothrow) IO_Port[256]();
		if (!bank) E_Exit("Cannot allocate I/O ports");
	}
	return bank + (port & 0xff);
}

void IO_RegisterReadHandler(Bitu port,IO_ReadHandler *handler,Bitu mask,Bitu range) {
	assert(port + range <= 0x10000);
	while (range--) {
		auto *p = IO_GetPort(port++,handler != nullptr);
		if (!p) continue;
		if (mask & IO_MB) p->read[0]=handler;
		if (mask & IO_MW) p->read[1]=handler;
		if (mask & IO_MD) p->read[2]=handler;
	}
}

void IO_RegisterWriteHandler(Bitu port,IO_WriteHandler *handler,Bitu mask,Bitu range) {
	assert(port + range <= 0x10000);
	while (range--) {
		auto *p = IO_GetPort(port++,handler != nullptr);
		if (!p) continue;
		if (mask & IO_MB) p->write[0]=handler;
		if (mask & IO_MW) p->write[1]=handler;
		if (mask & IO_MD) p->write[2]=handler;
	}
}

void IO_FreeReadHandler(Bitu port,Bitu mask,Bitu range) {
	IO_RegisterReadHandler(port,nullptr,mask,range);
}

void IO_FreeWriteHandler(Bitu port,Bitu mask,Bitu range) {
	IO_RegisterWriteHandler(port,nullptr,mask,range);
}

// Split unsupported word/dword transfers without repeating VM86 checks or delays.
template <unsigned index> static Bitu IO_ReadPort(Bitu port) {
	constexpr unsigned size = 1u << index;
	if (port <= 0xffff) {
		auto *p = IO_GetPort(port,false);
		if (p && p->read[index]) return p->read[index](port,size);
	}
	if constexpr (index == 0) {
		return 0xff;
	} else {
		const Bitu low = IO_ReadPort<index-1>(port);
		return low | (IO_ReadPort<index-1>(port+size/2) << (size*4));
	}
}

template <unsigned index> static void IO_WritePort(Bitu port,Bitu val) {
	constexpr unsigned size = 1u << index;
	if (port > 0xffff) return;
	auto *p = IO_GetPort(port,false);
	if (p && p->write[index]) {
		p->write[index](port,val,size);
	} else if constexpr (index > 0) {
		IO_WritePort<index-1>(port,val & ((1u << (size*4))-1));
		IO_WritePort<index-1>(port+size/2,val >> (size*4));
	}
}

void IO_ReadHandleObject::Install(Bitu port,IO_ReadHandler * handler,Bitu mask,Bitu range) {
	if(!installed) {
		installed=true;
		m_port=port;
		m_mask=mask;
		m_range=range;
		IO_RegisterReadHandler(port,handler,mask,range);
	} else E_Exit("IO_readHandler already installed port %x",(int)port);
}

void IO_ReadHandleObject::Uninstall(){
	if(!installed) return;
	IO_FreeReadHandler(m_port,m_mask,m_range);
	installed=false;
}

IO_ReadHandleObject::~IO_ReadHandleObject(){
	Uninstall();
}

void IO_WriteHandleObject::Install(Bitu port,IO_WriteHandler * handler,Bitu mask,Bitu range) {
	if(!installed) {
		installed=true;
		m_port=port;
		m_mask=mask;
		m_range=range;
		IO_RegisterWriteHandler(port,handler,mask,range);
	} else E_Exit("IO_writeHandler already installed port %x",(int)port);
}

void IO_WriteHandleObject::Uninstall() {
	if(!installed) return;
	IO_FreeWriteHandler(m_port,m_mask,m_range);
	installed=false;
}

IO_WriteHandleObject::~IO_WriteHandleObject(){
	Uninstall();
	//LOG_MSG("FreeWritehandler called with port %X",m_port);
}


/* Some code to make io operations take some virtual time. Helps certain
 * games with their timing of certain operations
 */

/* how much delay to add to I/O in nanoseconds */
static int io_delay_ns[3];

/* nonzero if we're in a callback */
extern unsigned int last_callback;

inline void IO_USEC_read_delay(const unsigned int szidx) {
	if (io_delay_ns[szidx] > 0 && last_callback == 0/*NOT running within a callback function*/) {
		Bits delaycyc = (CPU_CycleMax * io_delay_ns[szidx]) / 1000000;
		CPU_Cycles -= delaycyc;
		CPU_IODelayRemoved += delaycyc;
	}
}

inline void IO_USEC_write_delay(const unsigned int szidx) {
	if (io_delay_ns[szidx] > 0 && last_callback == 0/*NOT running within a callback function*/) {
		Bits delaycyc = (CPU_CycleMax * io_delay_ns[szidx] * 3) / (1000000 * 4);
		CPU_Cycles -= delaycyc;
		CPU_IODelayRemoved += delaycyc;
	}
}

void IO_WriteB(Bitu port,uint8_t val) {
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,1)))) {
		CPU_ForceV86FakeIO_Out(port,val,1);
	}
	else {
		IO_USEC_write_delay(0);
		IO_WritePort<0>(port,val);
	}
}

void IO_WriteW(Bitu port,uint16_t val) {
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,2)))) {
		CPU_ForceV86FakeIO_Out(port,val,2);
	}
	else {
		IO_USEC_write_delay(1);
		IO_WritePort<1>(port,val);
	}
}

void IO_WriteD(Bitu port,uint32_t val) {
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,4)))) {
		CPU_ForceV86FakeIO_Out(port,val,4);
	}
	else {
		IO_USEC_write_delay(2);
		IO_WritePort<2>(port,val);
	}
}

uint8_t IO_ReadB(Bitu port) {
	uint8_t retval;
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,1)))) {
		return (uint8_t)CPU_ForceV86FakeIO_In(port,1);
	}
	else {
		IO_USEC_read_delay(0);
		retval = (uint8_t)IO_ReadPort<0>(port);
	}
	return retval;
}

uint16_t IO_ReadW(Bitu port) {
	uint16_t retval;
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,2)))) {
		return (uint16_t)CPU_ForceV86FakeIO_In(port,2);
	}
	else {
		IO_USEC_read_delay(1);
		retval = (uint16_t)IO_ReadPort<1>(port);
	}
	return retval;
}

uint32_t IO_ReadD(Bitu port) {
	uint32_t retval;
	if (GCC_UNLIKELY(GETFLAG(VM) && (CPU_IO_Exception(port,4)))) {
		return (uint32_t)CPU_ForceV86FakeIO_In(port,4);
	}
	else {
		IO_USEC_read_delay(2);
		retval = (uint32_t)IO_ReadPort<2>(port);
	}
	return retval;
}

static void IO_Shutdown(Section *) {
	for (auto &bank : banks) {
		delete [] bank;
		bank = nullptr;
	}
}

void IO_Init() {
	// ISA: 4 wait states for 8-bit transfers, 1 for 16-bit, two words for 32-bit.
	const double period = 1000000000.0 * clockdom_ISA_BCLK.freq_div / clockdom_ISA_BCLK.freq;
	io_delay_ns[0] = int(period * 8.5);
	io_delay_ns[1] = int(period * 5.5);
	io_delay_ns[2] = int(period * 11);
	AddExitFunction(AddExitFunctionFuncPair(IO_Shutdown));
}
