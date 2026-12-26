#include "paging.h"
#include "regs.h"

// A miss returns to the interpreter with the entire instruction uncommitted.
// In particular, never call a code-page write handler from generated code.
static inline bool paged_push_dword(uint32_t value,uint32_t mask) {
	const uint32_t sp=(reg_esp-4)&mask;
	const PhysPt addr=SegPhys(ss)+sp;
	const HostPt ptr=get_tlb_write(addr);
	if (!ptr || (addr&4095)>4092) return true;
	host_writed(ptr+addr,value);
	reg_esp=(reg_esp&~mask)|sp;
	return false;
}

static inline bool paged_pop_dword(uint32_t *dest,uint32_t mask) {
	const PhysPt addr=SegPhys(ss)+(reg_esp&mask);
	const HostPt ptr=get_tlb_read(addr);
	if (!ptr || (addr&4095)>4092) return true;
	const uint32_t value=host_readd(ptr+addr);
	reg_esp=(reg_esp&~mask)|((reg_esp+4)&mask);
	*dest=value; // POP ESP replaces the incremented pointer.
	return false;
}
