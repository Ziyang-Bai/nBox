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


#include <stdint.h>
#include <assert.h>
#include "dosbox.h"
#include "logging.h"
#include "mem.h"
#include "inout.h"
#include "setup.h"
#include "control.h"
#include "paging.h"
#include "cpu.h"
#include <new>
#include <string.h>

static struct MemoryBlock {
    Bitu reported_pages = 0;
    static constexpr Bitu mem_alias_pagemask = MEMMASK_FULL;
    Bitu mem_alias_pagemask_active = mem_alias_pagemask;
    Bitu rom_alias_page = TLB_SIZE;
    PageHandler **phandlers = nullptr;
    MemHandle *mhandles = nullptr;
    struct {
        bool enabled = true;
        uint8_t controlport = 0;
    } a20;
} memory;

uint32_t MEM_get_address_bits() {
    return 32;
}

uint32_t MEM_get_address_bits4GB() {
    return MEM_get_address_bits();
}

GuestRAM guest_ram;

class UnmappedPageHandler : public PageHandler {
public:
    UnmappedPageHandler() : PageHandler(PFLAG_INIT|PFLAG_NOCODE) {}
    uint8_t readb(PhysPt addr) override {
        (void)addr;//UNUSED
        return 0xFF; /* Real hardware returns 0xFF not 0x00 */
    } 
    void writeb(PhysPt addr,uint8_t val) override {
        (void)addr;//UNUSED
        (void)val;//UNUSED
    }
};

class RAMPageHandler : public PageHandler {
public:
    RAMPageHandler() : PageHandler(PFLAG_READABLE|PFLAG_WRITEABLE) {}
    HostPt GetHostReadPt(PageNum phys_page) override {
        return guest_ram.ptr((phys_page & memory.mem_alias_pagemask_active)*MEM_PAGESIZE);
    }
    HostPt GetHostWritePt(PageNum phys_page) override {
        return GetHostReadPt(phys_page);
    }
};

class ROMPageHandler : public PageHandler {
public:
    ROMPageHandler() : PageHandler(PFLAG_READABLE|PFLAG_HASROM) {}
    HostPt GetHostReadPt(PageNum phys_page) override {
        // The reset vector at the top of the 32-bit address space mirrors the low BIOS.
        return guest_ram.ptr((phys_page & 0xffu)*MEM_PAGESIZE);
    }
    void writeb(PhysPt addr,uint8_t val) override {
        LOG(LOG_CPU,LOG_ERROR)("Write %x to ROM at %x",(int)val,(int)addr);
    }
};

static UnmappedPageHandler unmapped_page_handler;
static RAMPageHandler ram_page_handler;
static ROMPageHandler rom_page_handler;

PageHandler &Get_ROM_page_handler(void) {
    return rom_page_handler;
}

PageHandler * MEM_GetPageHandler(Bitu phys_page) {
    phys_page &= memory.mem_alias_pagemask_active;
    if (phys_page < memory.reported_pages)
        return memory.phandlers[phys_page];
    if (phys_page >= memory.rom_alias_page)
        return &rom_page_handler;
    return &unmapped_page_handler;
}

void MEM_SetPageHandler(Bitu phys_page,Bitu pages,PageHandler *handler) {
    if (phys_page > memory.reported_pages || pages > memory.reported_pages-phys_page)
        E_Exit("Memory handler range outside guest RAM");
    while (pages--) memory.phandlers[phys_page++]=handler;
}

void MEM_ResetPageHandler_RAM(Bitu phys_page, Bitu pages) {
    MEM_SetPageHandler(phys_page,pages,&ram_page_handler);
}

void MEM_ResetPageHandler_Unmapped(Bitu phys_page, Bitu pages) {
    MEM_SetPageHandler(phys_page,pages,&unmapped_page_handler);
}

Bitu mem_strlen(LinearPt pt) {
    uint16_t x=0;
    while (x<1024) {
        if (!mem_readb_inline(pt+x)) return x;
        x++;
    }
    return 0;       //Hope this doesn't happen
}

void mem_strcpy(LinearPt dest,LinearPt src) {
    uint8_t r;
    while ( (r = mem_readb(src++)) ) mem_writeb_inline(dest++,r);
    mem_writeb_inline(dest,0);
}

void mem_memcpy(LinearPt dest,LinearPt src,Bitu size) {
    while (size--) mem_writeb_inline(dest++,mem_readb_inline(src++));
}

void MEM_BlockRead(LinearPt pt,void * data,Bitu size) {
    uint8_t * write=reinterpret_cast<uint8_t *>(data);
    while (size--) {
        *write++=mem_readb_inline(pt++);
    }
}

void MEM_BlockWrite(LinearPt pt, const void *data, size_t size) {
    const uint8_t* read = static_cast<const uint8_t *>(data);
    if (size==0)
        return;

    if ((pt >> 12) == ((pt+size-1)>>12)) { // Always same TLB entry
        HostPt tlb_addr=get_tlb_write(pt);
        if (!tlb_addr) {
            uint8_t val = *read++;
            get_tlb_writehandler(pt)->writeb(pt,val);
            tlb_addr=get_tlb_write(pt);
            pt++; size--;
            if (!tlb_addr) {
                // Slow path
                while (size--) {
                    mem_writeb_inline(pt++,*read++);
                }
                return;
            }
        }
        // Fast path
        memcpy(tlb_addr+pt, read, size);
    }
    else {
        const Bitu current = (((pt>>12)+1)<<12) - pt;
        Bitu remainder = size - current;
        MEM_BlockWrite(pt, data, current);
        MEM_BlockWrite((LinearPt)(pt + current), reinterpret_cast<uint8_t const*>(data) + current, remainder);
    }
}

void MEM_BlockRead32(LinearPt pt,void * data,Bitu size) {
    uint32_t * write=(uint32_t *) data;
    size>>=2;
    while (size--) {
        *write++=mem_readd_inline(pt);
        pt+=4;
    }
}

void MEM_BlockWrite32(LinearPt pt,void * data,Bitu size) {
    uint32_t * read=(uint32_t *) data;
    size>>=2;
    while (size--) {
        mem_writed_inline(pt,*read++);
        pt+=4;
    }
}

void MEM_BlockCopy(LinearPt dest,LinearPt src,Bitu size) {
    mem_memcpy(dest,src,size);
}

void MEM_StrCopy(LinearPt pt,char * data,Bitu size) {
    while (size--) {
        uint8_t r=mem_readb_inline(pt++);
        if (!r) break;
        *data++=(char)r;
    }
    *data=0;
}

Bitu MEM_TotalPages(void) {
    return memory.reported_pages;
}

Bitu MEM_FreeLargest(void) {
    Bitu size=0;Bitu largest=0;
    Bitu index=XMS_START;   
    while (index<memory.reported_pages) {
        if (!memory.mhandles[index]) {
            size++;
        } else {
            if (size>largest) largest=size;
            size=0;
        }
        index++;
    }
    if (size>largest) largest=size;
    return largest;
}

Bitu MEM_FreeTotal(void) {
    Bitu free=0;
    Bitu index=XMS_START;   
    while (index<memory.reported_pages) {
        if (!memory.mhandles[index]) free++;
        index++;
    }
    return free;
}

Bitu MEM_AllocatedPages(MemHandle handle) 
{
    Bitu pages = 0;
    while (handle>0) {
        pages++;
        handle=memory.mhandles[handle];
    }
    return pages;
}

// With A20 disabled only pages in even-numbered megabytes remain accessible.
static bool PageAvailable(Bitu index, bool a20_friendly) {
    return !memory.mhandles[index] && !(a20_friendly && (index & 0x100));
}

static Bitu BestMatch(Bitu pages, bool a20_friendly) {
    Bitu best_start = 0;
    Bitu best_size = memory.reported_pages;
    Bitu index = XMS_START;
    while (index < memory.reported_pages) {
        if (!PageAvailable(index, a20_friendly)) {
            ++index;
            continue;
        }
        const Bitu start = index;
        do {
            ++index;
        } while (index < memory.reported_pages && PageAvailable(index, a20_friendly));
        const Bitu size = index - start;
        if (size == pages) return start;
        if (size > pages && size < best_size) {
            best_start = start;
            best_size = size;
        }
    }
    return best_start;
}

static MemHandle AllocatePages(Bitu pages, bool sequence, bool a20_friendly) {
    MemHandle first = 0;
    MemHandle *next = &first;
    while (pages) {
        Bitu index = BestMatch(sequence ? pages : 1, a20_friendly);
        if (!index) {
            MEM_ReleasePages(first);
            return 0;
        }
        do {
            *next = (MemHandle)index;
            next = &memory.mhandles[index++];
            --pages;
        } while (pages && index < memory.reported_pages && PageAvailable(index, a20_friendly));
        *next = -1;
    }
    return first;
}

MemHandle MEM_AllocatePages(Bitu pages, bool sequence) {
    return AllocatePages(pages, sequence, false);
}

MemHandle MEM_AllocatePages_A20_friendly(Bitu pages, bool sequence) {
    return AllocatePages(pages, sequence, true);
}

MemHandle MEM_GetNextFreePage(void) {
    return (MemHandle)BestMatch(1, false);
}

void MEM_ReleasePages(MemHandle handle) {
    if (memory.mhandles == NULL) {
        LOG(LOG_MISC,LOG_WARN)("MEM_ReleasePages() called when mhandles==NULL, nothing to release");
        return;
    }

    while (handle>0) {
        MemHandle next=memory.mhandles[handle];
        memory.mhandles[handle]=0;
        handle=next;
    }
}

bool MEM_ReAllocatePages(MemHandle & handle,Bitu pages,bool sequence) {
    if (handle<=0) {
        if (!pages) return true;
        handle=MEM_AllocatePages(pages,sequence);
        return (handle>0);
    }
    if (!pages) {
        MEM_ReleasePages(handle);
        handle=-1;
        return true;
    }
    MemHandle index=handle;
    MemHandle last;Bitu old_pages=0;
    while (index>0) {
        old_pages++;
        last=index;
        index=memory.mhandles[index];
    }
    if (old_pages == pages) return true;
    if (old_pages > pages) {
        /* Decrease size */
        pages--;index=handle;old_pages--;
        while (pages) {
            index=memory.mhandles[index];
            pages--;old_pages--;
        }
        MemHandle next=memory.mhandles[index];
        memory.mhandles[index]=-1;
        index=next;
        while (old_pages) {
            next=memory.mhandles[index];
            memory.mhandles[index]=0;
            index=next;
            old_pages--;
        }
        return true;
    } else {
        /* Increase size, check for enough free space */
        Bitu need=pages-old_pages;
        if (sequence) {
            index=last+1;
            Bitu free=0;
            while ((index<(MemHandle)memory.reported_pages) && !memory.mhandles[index]) {
                index++;free++;
            }
            if (free>=need) {
                /* Enough space allocate more pages */
                index=last;
                while (need) {
                    memory.mhandles[index]=index+1;
                    need--;index++;
                }
                memory.mhandles[index]=-1;
                return true;
            } else {
                /* Not Enough space allocate new block and copy */
                MemHandle newhandle=MEM_AllocatePages(pages,true);
                if (!newhandle) return false;
                MEM_BlockCopy((unsigned int)newhandle*4096u,(unsigned int)handle*4096u,(unsigned int)old_pages*4096u);
                MEM_ReleasePages(handle);
                handle=newhandle;
                return true;
            }
        } else {
            MemHandle rem=MEM_AllocatePages(need,false);
            if (!rem) return false;
            memory.mhandles[last]=rem;
            return true;
        }
    }
    return 0;
}

MemHandle MEM_NextHandle(MemHandle handle) {
    return memory.mhandles[handle];
}

MemHandle MEM_NextHandleAt(MemHandle handle,Bitu where) {
    while (where) {
        where--;    
        handle=memory.mhandles[handle];
    }
    return handle;
}


bool MEM_A20_Enabled(void) {
    return memory.a20.enabled;
}

void MEM_A20_Enable(bool enabled) {
    if (memory.a20.enabled == enabled) return;
    memory.a20.enabled = enabled;
    memory.mem_alias_pagemask_active = enabled ? memory.mem_alias_pagemask : (memory.mem_alias_pagemask & ~0x100u);
    PAGING_ClearTLB();
}

/* Memory access functions */
uint16_t mem_unalignedreadw(LinearPt address) {
    uint16_t ret = (uint16_t)mem_readb_inline(address);
    ret       |= (uint16_t)mem_readb_inline(address+1u) << 8u;
    return ret;
}

uint32_t mem_unalignedreadd(LinearPt address) {
    uint32_t ret = (uint32_t)mem_readb_inline(address   );
    ret       |= (uint32_t)mem_readb_inline(address+1u) << 8u;
    ret       |= (uint32_t)mem_readb_inline(address+2u) << 16u;
    ret       |= (uint32_t)mem_readb_inline(address+3u) << 24u;
    return ret;
}


void mem_unalignedwritew(LinearPt address,uint16_t val) {
    mem_writeb_inline(address,   (uint8_t)val);val>>=8u;
    mem_writeb_inline(address+1u,(uint8_t)val);
}

void mem_unalignedwrited(LinearPt address,uint32_t val) {
    mem_writeb_inline(address,   (uint8_t)val);val>>=8u;
    mem_writeb_inline(address+1u,(uint8_t)val);val>>=8u;
    mem_writeb_inline(address+2u,(uint8_t)val);val>>=8u;
    mem_writeb_inline(address+3u,(uint8_t)val);
}


bool mem_unalignedreadw_checked(LinearPt address, uint16_t * val) {
    uint8_t rval1,rval2;
    if (mem_readb_checked(address+0, &rval1)) return true;
    if (mem_readb_checked(address+1, &rval2)) return true;
    *val=(uint16_t)(rval1 | (rval2 << 8));
    return false;
}

bool mem_unalignedreadd_checked(LinearPt address, uint32_t * val) {
    uint8_t rval1,rval2,rval3,rval4;
    if (mem_readb_checked(address+0, &rval1)) return true;
    if (mem_readb_checked(address+1, &rval2)) return true;
    if (mem_readb_checked(address+2, &rval3)) return true;
    if (mem_readb_checked(address+3, &rval4)) return true;
    *val=(uint32_t)(rval1 | (rval2 << 8) | (rval3 << 16) | (rval4 << 24));
    return false;
}

bool mem_unalignedwritew_checked(LinearPt address,uint16_t val) {
    if (mem_writeb_checked(address,(uint8_t)(val & 0xff))) return true;
    val>>=8;
    if (mem_writeb_checked(address+1,(uint8_t)(val & 0xff))) return true;
    return false;
}

bool mem_unalignedwrited_checked(LinearPt address,uint32_t val) {
    if (mem_writeb_checked(address,(uint8_t)(val & 0xff))) return true;
    val>>=8;
    if (mem_writeb_checked(address+1,(uint8_t)(val & 0xff))) return true;
    val>>=8;
    if (mem_writeb_checked(address+2,(uint8_t)(val & 0xff))) return true;
    val>>=8;
    if (mem_writeb_checked(address+3,(uint8_t)(val & 0xff))) return true;
    return false;
}

uint8_t mem_readb(const LinearPt address) {
    return mem_readb_inline(address);
}

uint16_t mem_readw(const LinearPt address) {
    return mem_readw_inline(address);
}

uint32_t mem_readd(const LinearPt address) {
    return mem_readd_inline(address);
}

void mem_writeb(LinearPt address,uint8_t val) {
    mem_writeb_inline(address,val);
}

void mem_writew(LinearPt address,uint16_t val) {
    mem_writew_inline(address,val);
}

void mem_writed(LinearPt address,uint32_t val) {
    mem_writed_inline(address,val);
}

void phys_writes(PhysPt addr, const char* string, Bitu length) {
    for (Bitu i = 0; i < length && addr < guest_ram.size(); ++i)
        phys_writeb(addr++, (uint8_t)string[i]);
}

unsigned char CMOS_GetShutdownByte();
void CPU_Snap_Back_To_Real_Mode();
void CPU_Snap_Back_Forget();
uint16_t CPU_Pop16(void);

static bool cmos_reset_type_9_sarcastic_win31_comments=true;

void On_Software_286_int15_block_move_return(unsigned char code) {
    uint16_t vec_seg,vec_off;

    /* make CPU core stop immediately */
    CPU_Cycles = 0;

    /* force CPU back to real mode */
    CPU_Snap_Back_To_Real_Mode();
    CPU_Snap_Back_Forget();

    /* read the reset vector from the BIOS data area. this time, it's a stack pointer */
    vec_off = phys_readw(0x400 + 0x67);
    vec_seg = phys_readw(0x400 + 0x69);

    if (cmos_reset_type_9_sarcastic_win31_comments) {
        cmos_reset_type_9_sarcastic_win31_comments=false;
        LOG_MSG("CMOS Shutdown byte 0x%02x says to do INT 15 block move reset %04x:%04x. Only weirdos like Windows 3.1 use this... NOT WELL TESTED!",code,vec_seg,vec_off);
    }

    /* set stack pointer. prepare to emulate BIOS returning from INT 15h block move, 286 style */
    CPU_SetSegGeneral(cs,0xF000);
    CPU_SetSegGeneral(ss,vec_seg);
    reg_esp = vec_off;

    /* WARNING! WARNING! This is based on what Windows 3.1 standard mode (cputype=286) expects.
     * We need more comprehensive documentation on what actual 286 BIOSes do.
     * This code, order-wise, is a guess! No documentation exists on what actually happens!
     * But so far, this allows Windows 3.1 to run in full Standard Mode when cputype=286 without crashing.
     * Be warned that while it works DOSBox-X will spit a shitload of messages about the triple-fault reset trick it's using. */
    CPU_SetSegGeneral(es,CPU_Pop16());  /* FIXME: ES? or DS? */
    CPU_SetSegGeneral(ds,CPU_Pop16());  /* FIXME: ES? or DS? */
    /* probably the stack frame of POPA */
    reg_di=CPU_Pop16();reg_si=CPU_Pop16();reg_bp=CPU_Pop16();CPU_Pop16();//Don't save SP
    reg_bx=CPU_Pop16();reg_dx=CPU_Pop16();reg_cx=CPU_Pop16();reg_ax=CPU_Pop16();
    /* and then finally what looks like an IRET frame */
    CPU_IRET(false,0);

    /* force execution change (FIXME: Is there a better way to do this?) */
    throw int(4);
    /* does not return */
}

void On_Software_286_reset_vector(unsigned char code) {
    uint16_t vec_seg,vec_off;

    /* make CPU core stop immediately */
    CPU_Cycles = 0;

    /* force CPU back to real mode */
    CPU_Snap_Back_To_Real_Mode();
    CPU_Snap_Back_Forget();

    /* read the reset vector from the BIOS data area */
    vec_off = phys_readw(0x400 + 0x67);
    vec_seg = phys_readw(0x400 + 0x69);

    /* TODO: If cputype=386 or cputype=486, and A20 gate disabled, treat it as an intentional trick
     * to trigger a reset + invalid opcode exception through which the program can then read the
     * CPU stepping ID register */

    LOG_MSG("CMOS Shutdown byte 0x%02x says to jump to reset vector %04x:%04x",code,vec_seg,vec_off);

    /* following CPU reset, and coming from the BIOS, CPU registers are trashed */
    reg_eax = 0x2010000;
    reg_ebx = 0x2111;
    reg_ecx = 0;
    reg_edx = 0xABCD;
    reg_esi = 0;
    reg_edi = 0;
    reg_ebp = 0;
    reg_esp = 0x4F8;
    CPU_SetSegGeneral(ds,0x0040);
    CPU_SetSegGeneral(es,0x0000);
    CPU_SetSegGeneral(ss,0x0000);
    /* redirect CPU instruction pointer */
    CPU_SetSegGeneral(cs,vec_seg);
    reg_eip = vec_off;

    /* force execution change (FIXME: Is there a better way to do this?) */
    throw int(4);
    /* does not return */
}

void CPU_Exception_Level_Reset();

void On_Software_CPU_Reset() {
    CPU_Exception_Level_Reset();
    const unsigned char c = CMOS_GetShutdownByte();
    switch (c) {
        case 0x05:  /* JMP double word pointer with EOI */
        case 0x0A:  /* JMP double word pointer without EOI */
            On_Software_286_reset_vector(c);
            return;
        case 0x09:  /* INT 15h block move return to real mode */
            On_Software_286_int15_block_move_return(c);
            return;
    }
    throw int(3);
}

static void write_p92(Bitu port,Bitu val,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED
    memory.a20.controlport = (uint8_t)(val & ~2u);
    MEM_A20_Enable((val & 2u)>0);

    // Bit 0 = system reset (switch back to real mode)
    if (val & 1) On_Software_CPU_Reset();
}

static Bitu read_p92(Bitu port,Bitu iolen) {
    (void)iolen;//UNUSED
    (void)port;//UNUSED
    return (Bitu)memory.a20.controlport | (memory.a20.enabled ? 0x02u : 0);
}

bool MEM_unmap_physmem(Bitu start,Bitu end) {
    if (start > end || end >= guest_ram.size()) return false;
    MEM_ResetPageHandler_Unmapped(start >> 12,(end >> 12)-(start >> 12)+1);
    PAGING_ClearTLB();
    return true;
}

static bool MEM_map_physmem(Bitu start,Bitu end,PageHandler *handler) {
    if (start > end || end >= guest_ram.size()) return false;
    start >>= 12;
    end >>= 12;
    for (Bitu p=start;p<=end;p++) {
        if (memory.phandlers[p] != &unmapped_page_handler && memory.phandlers[p] != handler)
            return false;
    }
    MEM_SetPageHandler(start,end-start+1,handler);
    PAGING_ClearTLB();
    return true;
}

bool MEM_map_RAM_physmem(Bitu start,Bitu end) {
    return MEM_map_physmem(start,end,&ram_page_handler);
}

bool MEM_map_ROM_physmem(Bitu start,Bitu end) {
    return MEM_map_physmem(start,end,&rom_page_handler);
}

bool MEM_map_ROM_alias_physmem(Bitu start,Bitu end) {
    if (start < 0xfff00000u || end != 0xffffffffu || start > end) return false;
    memory.rom_alias_page = start >> 12;
    PAGING_ClearTLB();
    return true;
}

static void ShutDownRAM(Section *) {
    paging.tlb.reset(nullptr);
    delete [] memory.phandlers;
    delete [] memory.mhandles;
    memory = {};
    guest_ram = {};
}

void Init_RAM() {
    const auto *section = static_cast<Section_prop *>(control->GetSection("dosbox"));
    const int mb = section->Get_int("memsize");
    if (mb < 1 || mb > 63) E_Exit("Invalid memory size: %d MiB",mb);

    memory.reported_pages = size_t(mb) * 1024 * 1024 / MEM_PAGESIZE;
    memory.phandlers = new(std::nothrow) PageHandler*[memory.reported_pages];
    memory.mhandles = new(std::nothrow) MemHandle[memory.reported_pages];
    if (!memory.phandlers || !memory.mhandles || !guest_ram.allocate(mb)) {
        ShutDownRAM(nullptr);
        E_Exit("Can't allocate %d MiB of guest RAM",mb);
    }
    AddExitFunction(AddExitFunctionFuncPair(ShutDownRAM));

    guest_ram.fill(0xA0000,0xFF,0x50000);
    MEM_ResetPageHandler_RAM(0,memory.reported_pages);
    MEM_ResetPageHandler_Unmapped(0xA0,0x60);
}

static IO_ReadHandleObject PS2_Port_92h_ReadHandler;
static IO_WriteHandleObject PS2_Port_92h_WriteHandler;

static void A20Gate_OnReset(Section *) {
    memory.a20.controlport = 0;
    MEM_A20_Enable(true);
}

void Init_A20_Gate() {
    LOG(LOG_MISC,LOG_DEBUG)("Initializing A20 gate emulation");

    AddVMEventFunction(VM_EVENT_RESET,AddVMEventFunctionFuncPair(A20Gate_OnReset));
}

static void PS2Port92_OnReset(Section *) {
    PS2_Port_92h_WriteHandler.Uninstall();
    PS2_Port_92h_ReadHandler.Uninstall();
    PS2_Port_92h_WriteHandler.Install(0x92,write_p92,IO_MB);
    PS2_Port_92h_ReadHandler.Install(0x92,read_p92,IO_MB);
}

void Init_PS2_Port_92h() {
    LOG(LOG_MISC,LOG_DEBUG)("Initializing PS/2 port 92h emulation");

    AddVMEventFunction(VM_EVENT_RESET,AddVMEventFunctionFuncPair(PS2Port92_OnReset));
}

void Init_MemHandles() {
    memset(memory.mhandles,0,memory.reported_pages * sizeof(MemHandle));
}

Bitu MEM_PageMask(void) {
    return memory.mem_alias_pagemask;
}

Bitu MEM_PageMaskActive(void) {
    return memory.mem_alias_pagemask_active;
}

// Physical DEVICE access. This is different from phys_readb/phys_writeb because
// those functions can only access system RAM, and is not affected by any device
// mappings or page tables.

uint8_t physdev_readb(const PhysPt64 addr) {
	const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
	PageHandler *ph = MEM_GetPageHandler(pagenum);

	if (ph->flags & PFLAG_READABLE)
		return *((uint8_t*)(ph->GetHostReadPt(pagenum)+((unsigned int)addr&0xFFFu)));

	/* This hack is necessary because of the weird way that CPU linear addresses
	 * make their way down to the hardware read/write callbacks */
	const uint32_t orig = paging.tlb[pagenum].phys_page;
	paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
	const uint8_t ch = ph->readb((PhysPt)addr); /* WARNING: 4GB wraparound here */
	paging.tlb[pagenum].phys_page = orig;
	return ch;
}

uint16_t physdev_readw(const PhysPt64 addr) {
	if (((unsigned int)addr&0xFFFu) <= 0xFFEu) {
		const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
		PageHandler *ph = MEM_GetPageHandler(pagenum);

		if (ph->flags & PFLAG_READABLE)
			return host_readw(ph->GetHostReadPt(pagenum)+(addr&0xFFFu));

		/* This hack is necessary because of the weird way that CPU linear addresses
		 * make their way down to the hardware read/write callbacks */
		const uint32_t orig = paging.tlb[pagenum].phys_page;
		paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
		const uint16_t ch = ph->readw((PhysPt)addr); /* WARNING: 4GB wraparound here */
		paging.tlb[pagenum].phys_page = orig;
		return ch;
	}
	else {
		return	 (uint16_t)physdev_readb(addr) +
			((uint16_t)physdev_readb(addr+1u) << (uint16_t)8u);
	}
}

uint32_t physdev_readd(const PhysPt64 addr) {
	if (((unsigned int)addr&0xFFFu) <= 0xFFCu) {
		const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
		PageHandler *ph = MEM_GetPageHandler(pagenum);

		if (ph->flags & PFLAG_READABLE)
			return host_readd(ph->GetHostReadPt(pagenum)+(addr&0xFFFu));

		/* This hack is necessary because of the weird way that CPU linear addresses
		 * make their way down to the hardware read/write callbacks */
		const uint32_t orig = paging.tlb[pagenum].phys_page;
		paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
		const uint32_t ch = ph->readd((PhysPt)addr); /* WARNING: 4GB wraparound here */
		paging.tlb[pagenum].phys_page = orig;
		return ch;
	}
	else {
		return	 (uint32_t)physdev_readb(addr) +
			((uint32_t)physdev_readb(addr+1u) << (uint32_t)8u) +
			((uint32_t)physdev_readb(addr+2u) << (uint32_t)16u) +
			((uint32_t)physdev_readb(addr+3u) << (uint32_t)24u);
	}
}

void physdev_writeb(const PhysPt64 addr,const uint8_t val) {
	const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
	PageHandler *ph = MEM_GetPageHandler(pagenum);

	if (ph->flags & PFLAG_WRITEABLE) {
		host_writeb(ph->GetHostWritePt(pagenum)+(addr&0xFFFu),val);
	}
	else {
		/* This hack is necessary because of the weird way that CPU linear addresses
		 * make their way down to the hardware read/write callbacks */
		const uint32_t orig = paging.tlb[pagenum].phys_page;
		paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
		ph->writeb((PhysPt)addr,val); /* WARNING: 4GB wraparound here */
		paging.tlb[pagenum].phys_page = orig;
	}
}

void physdev_writew(const PhysPt64 addr,const uint16_t val) {
	if (((unsigned int)addr&0xFFFu) <= 0xFFEu) {
		const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
		PageHandler *ph = MEM_GetPageHandler(pagenum);

		if (ph->flags & PFLAG_WRITEABLE) {
			host_writew(ph->GetHostWritePt(pagenum)+(addr&0xFFFu),val);
		}
		else {
			/* This hack is necessary because of the weird way that CPU linear addresses
			 * make their way down to the hardware read/write callbacks */
			const uint32_t orig = paging.tlb[pagenum].phys_page;
			paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
			ph->writew((PhysPt)addr,val); /* WARNING: 4GB wraparound here */
			paging.tlb[pagenum].phys_page = orig;
		}
	}
	else {
		physdev_writeb(addr+0u,val);
		physdev_writeb(addr+1u,val >> 8u);
	}
}

void physdev_writed(const PhysPt64 addr,const uint32_t val) {
	if (((unsigned int)addr&0xFFFu) <= 0xFFCu) {
		const PageNum pagenum = (PageNum)(addr >> (PhysPt64)12u);
		PageHandler *ph = MEM_GetPageHandler(pagenum);

		if (ph->flags & PFLAG_WRITEABLE) {
			host_writed(ph->GetHostWritePt(pagenum)+(addr&0xFFFu),val);
		}
		else {
			/* This hack is necessary because of the weird way that CPU linear addresses
			 * make their way down to the hardware read/write callbacks */
			const uint32_t orig = paging.tlb[pagenum].phys_page;
			paging.tlb[pagenum].phys_page = (uint32_t)pagenum;
			ph->writed((PhysPt)addr,val); /* WARNING: 4GB wraparound here */
			paging.tlb[pagenum].phys_page = orig;
		}
	}
	else {
		physdev_writeb(addr+0u,val);
		physdev_writeb(addr+1u,val >> 8u);
		physdev_writeb(addr+2u,val >> 16u);
		physdev_writeb(addr+3u,val >> 24u);
	}
}
