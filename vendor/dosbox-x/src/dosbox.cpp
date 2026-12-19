/* Modified for nBOX-X on 2026-12-19. */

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
#include "callback.h"
#include "bios_disk.h"
#include "control.h"
#include "cpu.h"
#include "lazyflags.h"
#include "logging.h"
#include "paging.h"
#include "pic.h"
#include "timer.h"
#include "video.h"
#include <algorithm>
#include <climits>
#include <cstdarg>

Config *control;
ClockDomain clockdom_PCI_BCLK(100000000,3);
ClockDomain clockdom_ISA_OSC(315000000ULL * 4,88);
ClockDomain clockdom_ISA_BCLK(25000000,3);
Bitu VGA_BIOS_SEG = 0xC000;
Bitu VGA_BIOS_SEG_END = 0xC800;
Bitu VGA_BIOS_Size = 0x8000;
bool ignore_opcode_63 = true;
bool mono_cga;
bool jp_ega;
bool dbg_zero_on_xms_allocmem, dbg_zero_on_ems_allocmem;

void DEBUG_ShowMsg(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void LOG::operator()(const char *format, ...) {
    if (d_severity < LOG_WARN) return;
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

signed long long time_to_clockdom(ClockDomain &src,double t) {
    signed long long lt = (signed long long)t;

    lt *= (signed long long)src.freq;
    lt /= (signed long long)src.freq_div;
    return lt;
}

unsigned long long update_clockdom_from_now(ClockDomain &dst) {
    signed long long s;

    /* PIC_Ticks (if I read the code correctly) is millisecond ticks, units of 1/1000 seconds.
     * PIC_TickIndexND() units of submillisecond time in units of 1/CPU_CycleMax. */
    s  = (signed long long)((unsigned long long)PIC_Ticks * dst.freq);
    s += (signed long long)(((unsigned long long)PIC_TickIndexND() * dst.freq) / (unsigned long long)CPU_CycleMax);
    /* convert down to frequency counts, not freq x 1000 */
    s /= (signed long long)(1000ULL * dst.freq_div);

    /* guard against time going backwards slightly (as PIC_TickIndexND() will do sometimes by tiny amounts) */
    if (dst.counter < (unsigned long long)s) dst.counter = (unsigned long long)s;

    return dst.counter;
}

extern unsigned int last_callback;
void NBOX_Delay(unsigned ms);
static uint32_t lastTick;
bool CPU_CycleAutoAdjust;
static uint32_t sampleStart, guestStart, slept;
static int64_t idleCycles;

void NBOX_ResumeClock() {
    sampleStart = lastTick = GetTicks();
    guestStart = PIC_Ticks;
    slept = 0;
    idleCycles = CPU_IODelayRemoved = 0;
}

static void adjustCycles(uint32_t now) {
    idleCycles += CPU_IODelayRemoved;
    const uint32_t elapsed = now - sampleStart;
    if (elapsed < 250) return;

    const uint32_t ticks = PIC_Ticks - guestStart;
    const uint32_t busy = elapsed - slept;
    const int64_t current = CPU_CycleMax;
    const int64_t budget = current * ticks;
    // HLT and BIOS keyboard waits aren't spare CPU capacity. Leave 10% for input and redraws.
    if (ticks && idleCycles < budget / 2) {
        const int64_t target = busy ? budget * 9 / (10LL * busy) : 2 * current;
        if (target > current + current / 20)
            CPU_CycleMax = std::min<int64_t>(INT_MAX, current + std::min(current / 4 + 1, (target - current + 1) / 2));
        else if (target < current - current / 20)
            CPU_CycleMax = std::max<int64_t>(1, (current + target) / 2);
    }
    sampleStart = now;
    guestStart = PIC_Ticks;
    slept = 0;
    idleCycles = 0;
}

static Bitu Normal_Loop() {
    const bool saved_allow = dosbox_allow_nonrecursive_page_fault;
    try {
        while (PIC_RunQueue()) {
            CPU_Check_NMI();
            dosbox_allow_nonrecursive_page_fault = true;
            const Bits ret = cpudecoder();
            dosbox_allow_nonrecursive_page_fault = saved_allow;
            if (ret < 0) return 1;
            if (!ret) continue;
            if (Bitu(ret) >= CB_MAX) E_Exit("Invalid callback %d", int(ret));
            const auto previous = last_callback;
            last_callback = ret;
            dosbox_allow_nonrecursive_page_fault = false;
            const Bitu result = CallBack_Handlers[ret]();
            dosbox_allow_nonrecursive_page_fault = saved_allow;
            last_callback = previous;
            if (result) return result;
        }
        GFX_Events();
        const uint32_t now = GetTicks();
        const uint32_t elapsed = now - lastTick;
        if (!elapsed) {
            NBOX_Delay(1);
            if (CPU_CycleAutoAdjust) slept += GetTicks() - now;
        } else {
            if (CPU_CycleAutoAdjust) adjustCycles(now);
            CPU_IODelayRemoved = 0;
            // Bound catch-up after a slow LCD update or disk access.
            lastTick += elapsed > 20 ? elapsed : 1;
            TIMER_AddTick();
        }
    } catch (const GuestPageFaultException &pf) {
        PAGING_ClearTLB();
        FillFlags();
        paging.cr2 = pf.lin_addr;
        dosbox_allow_nonrecursive_page_fault = false;
        CPU_Exception(EXCEPTION_PF, pf.faultcode);
        dosbox_allow_nonrecursive_page_fault = saved_allow;
    } catch (const GuestGenFaultException &) {
        FillFlags();
        dosbox_allow_nonrecursive_page_fault = false;
        CPU_Exception(EXCEPTION_GP, 0);
        dosbox_allow_nonrecursive_page_fault = saved_allow;
    }
    return 0;
}

static LoopHandler *loop = Normal_Loop;
LoopHandler *DOSBOX_GetLoop(void) {
    return loop;
}

void DOSBOX_SetLoop(LoopHandler * handler) {
    loop=handler;
}

void DOSBOX_SetNormalLoop() {
    loop=Normal_Loop;
}

void DOSBOX_RunMachine() {
    const auto previous = last_callback;
    last_callback = 0;
    while (!loop()) {}
    last_callback = previous;
}

void IO_Init(), CPU_PreInit(), Init_A20_Gate(), Init_PS2_Port_92h(), Init_RAM();
void Init_DMA(), Init_PIC(), TIMER_Init(), PAGING_Init(), CMOS_Init();
void ROMBIOS_Init(), CALLBACK_Init(), CPU_Init(), FPU_Init(), VGA_Init();
void KEYBOARD_Init(), BIOS_Init(), MOUSE_Init(), XMS_Init(), EMS_Init();
void PROGRAMS_Init(), DOS_Init(), Init_MemHandles(), SHELL_Init(), SHELL_Run(), DOS_InitClock();
void DOS_Startup(Section *), AUTOEXEC_Startup(Section *), MOUSE_Startup(Section *);
void XMS_Startup(Section *), EMS_Startup(Section *);

bool VM_Boot_DOSBox_Kernel() {
    DispatchVMEvent(VM_EVENT_DOS_BOOT);
    PROGRAMS_Init();
    DOS_Init();
    DOS_Startup(control->GetSection("dos"));
    DispatchVMEvent(VM_EVENT_DOS_INIT_KERNEL_READY);
    XMS_Startup(nullptr);
    EMS_Startup(nullptr);
    DispatchVMEvent(VM_EVENT_DOS_INIT_CONFIG_SYS_DONE);
    AUTOEXEC_Startup(control->GetSection("autoexec"));
    SHELL_Init();
    DOS_InitClock();
    DispatchVMEvent(VM_EVENT_DOS_INIT_SHELL_READY);
    MOUSE_Startup(nullptr);
    DispatchVMEvent(VM_EVENT_DOS_INIT_AUTOEXEC_BAT_DONE);
    DispatchVMEvent(VM_EVENT_DOS_INIT_AT_PROMPT);
    SHELL_Run();
    return true;
}

void DOSBOX_Start() {
    IO_Init();
    CPU_PreInit();
    auto *cpuSection = static_cast<Section_prop *>(control->GetSection("cpu"));
    CPU_CycleLeft = CPU_CycleMax = cpuSection->Get_int("cycles");
    CPU_CycleAutoAdjust = cpuSection->Get_bool("autocycles");
    Init_A20_Gate();
    Init_PS2_Port_92h();
    Init_RAM();
    Init_DMA();
    Init_PIC();
    TIMER_Init();
    PAGING_Init();
    CMOS_Init();
    ROMBIOS_Init();
    guest_ram.fill(VGA_BIOS_SEG << 4, 0, VGA_BIOS_Size);
    CALLBACK_Init();
    CPU_Init();
    FPU_Init();
    VGA_Init();
    KEYBOARD_Init();
    BIOS_Init();
    MOUSE_Init();
    XMS_Init();
    EMS_Init();
    Init_MemHandles();
    DispatchVMEvent(VM_EVENT_POWERON);
    DispatchVMEvent(VM_EVENT_RESET);
    DispatchVMEvent(VM_EVENT_RESET_END);
    if (!strcasecmp(cpuSection->Get_string("core"), "dynamic"))
        CPU_Core_Dynrec_Init();
    NBOX_ResumeClock();
    try {
        DOSBOX_RunMachine();
    } catch (const BootSector &boot) {
        // Leave the nested DOS program and shell callbacks before tearing down DOS.
        void DOS_ShutDown(Section *);
        void DOS_GetMemory_unmap();
        last_callback = 0;
        DispatchVMEvent(VM_EVENT_DOS_EXIT_BEGIN);
        DOS_ShutDown(nullptr);
        DOS_GetMemory_unmap();
        DispatchVMEvent(VM_EVENT_DOS_EXIT_KERNEL);
        MEM_A20_Enable(false);
        RealSetVec(0x33, 0);
        MEM_BlockWrite(0x7c00, boot.data, sizeof boot.data);
        SegSet16(cs, 0);
        SegSet16(ds, 0);
        SegSet16(es, 0);
        SegSet16(ss, 0);
        reg_eip = 0x7c00;
        reg_esp = 0x7c00;
        reg_eax = reg_esi = reg_edi = reg_ebp = 0;
        reg_ebx = 0x7c00;
        reg_ecx = 1;
        reg_edx = boot.drive;
        CPU_SetFlags(FLAG_IF, FMASK_ALL);
        DispatchVMEvent(VM_EVENT_GUEST_OS_BOOT);
        DOSBOX_RunMachine();
    }
}
