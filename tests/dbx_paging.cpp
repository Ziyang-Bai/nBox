#include "paging.h"
#include "src/cpu/core_dynrec/paged_stack.h"
#include <cassert>

PagingBlock paging;
GuestRAM guest_ram;
CPU_Regs cpu_regs;
Segments Segs;

int main()
{
    constexpr unsigned bytes = 2 * 1024 * 1024;
    if (!guest_ram.allocate(bytes)) return 1;
    constexpr unsigned edge = GuestRAM::low_size + GuestRAM::chunk_size;
    guest_ram.fill(edge - 1, 0x5a, GuestRAM::chunk_size + 2);
    assert(phys_readw(edge - 2) == 0x5a00);
    assert(phys_readw(edge + GuestRAM::chunk_size) == 0x005a);
    phys_writew(edge - 1, 0xbeef);
    assert(phys_readb(edge - 1) == 0xef && phys_readb(edge) == 0xbe);
    assert(phys_readw(edge - 1) == 0xbeef);
    for (unsigned i = 1; i <= 3; ++i) {
        phys_writed(edge - i, 0x12345678);
        assert(phys_readd(edge - i) == 0x12345678);
        assert(phys_readb(edge) == (0x12345678u >> (8 * i) & 0xff));
    }
    phys_writed(bytes - 4, 0xabcdef01);
    phys_writew(bytes - 1, 0);
    phys_writed(bytes - 3, 0);
    assert(phys_readd(bytes - 4) == 0xabcdef01);
    assert(phys_readw(bytes - 1) == 0xffff);
    assert(phys_readd(bytes - 3) == 0xffffffffu);
    assert(phys_readd(0xffffffffu) == 0xffffffffu);

    for (unsigned offset = 0; offset < bytes; offset += MEM_PAGE_SIZE) {
        auto &entry = paging.tlb[offset >> 12];
        entry.read = entry.write = guest_ram.ptr(offset) - offset;
        entry.phys_page = offset >> 12;
        mem_writeb_inline(offset, offset >> 12);
    }
    mem_writeb_inline(0xfffff, 0x35);
    mem_writeb_inline(0x100000, 0xa6);
    assert(mem_readb_inline(0xfffff) == 0x35);
    assert(mem_readb_inline(0x100000) == 0xa6);
    assert(phys_readw(0xfffff) == 0xa635);

    // A read-only TLB entry (including cached code) must trap the entire push.
    Segs.phys[ss] = 0x100000;
    reg_esp = 0x1004;
    auto &stack = paging.tlb[0x101];
    stack.write = nullptr;
    const auto old = phys_readd(0x101000);
    assert(paged_push_dword(0x12345678, UINT32_MAX));
    assert(reg_esp == 0x1004 && phys_readd(0x101000) == old);
    stack.write = stack.read;
    assert(!paged_push_dword(0x12345678, UINT32_MAX));
    assert(reg_esp == 0x1000 && phys_readd(0x101000) == 0x12345678);
    stack.read = nullptr;
    reg_eip = 0x87654321;
    assert(paged_pop_dword(&reg_eip, UINT32_MAX));
    assert(reg_esp == 0x1000 && reg_eip == 0x87654321);
    stack.read = stack.write;
    assert(!paged_pop_dword(&reg_esp, UINT32_MAX));
    assert(reg_esp == 0x12345678);

    // Even with two direct mappings, split accesses belong to the interpreter.
    reg_esp = 0x1002;
    const auto split = phys_readd(0x100ffe);
    assert(paged_push_dword(0, UINT32_MAX));
    assert(reg_esp == 0x1002 && phys_readd(0x100ffe) == split);
    reg_esp = 0xffe;
    assert(paged_pop_dword(&reg_eip, UINT32_MAX));
    assert(reg_esp == 0xffe && reg_eip == 0x87654321);

    reg_esp = 0xabcd0000;
    assert(!paged_push_dword(0x1234, 0xffff));
    assert(reg_esp == 0xabcdfffc && phys_readd(0x10fffc) == 0x1234);
    assert(!paged_pop_dword(&reg_eip, 0xffff));
    assert(reg_esp == 0xabcd0000 && reg_eip == 0x1234);

    // The last linear page aliases the last page of guest RAM.
    auto &last = paging.tlb[0xfffff];
    last.phys_page = (bytes - 1) >> 12;
    assert(PAGING_GetPhysicalAddress(0xffffffffu) == bytes - 1);
    assert(PAGING_GetPhysicalAddress(0xfffffu) == 0xfffffu);
    assert(!get_tlb_read(0xfffff000u));
    assert(mem_readb_inline(0x1ff000) == 0xff);

    paging.tlb.reset(nullptr);
    assert(!get_tlb_write(0x100000));
    assert(!get_tlb_read(0xfffff));
    assert(PAGING_GetPhysicalPageNumber(0xffffffffu) == 0);
    guest_ram = {};
    assert(phys_readd(0) == 0xffffffffu);
    return 0;
}
