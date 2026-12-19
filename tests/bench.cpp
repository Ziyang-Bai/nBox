#include "nbox.h"
#include "control.h"
#include "cpu.h"
#include "mem.h"
#include "regs.h"
#include <SDL.h>
#include <cstdio>

#ifdef NBOX_X
void IO_Init(), CPU_PreInit(), Init_RAM(), Init_PIC(), PAGING_Init(), FPU_Init();
#endif

// Time a fixed amount of guest work with the calculator clock, outside the PIC throttle.
static unsigned run(unsigned ip, unsigned repeat, unsigned expected)
{
    const auto decoder = cpudecoder;
    const uint32_t start = SDL_GetTicks();
    while (repeat--) {
        reg_eip = ip;
        reg_ax = reg_dx = 0;
        reg_cx = 50000;
        CPU_CycleLeft = 0;
        CPU_Cycles = 1000000;
        if (cpudecoder() != 1 || reg_ax != expected)
            E_Exit("Benchmark failed at %x: AX=%x", ip, unsigned(reg_ax));
    }
    if (decoder != cpudecoder) E_Exit("CPU core changed during benchmark");
    return SDL_GetTicks() - start;
}

// Close each measurement before starting the next one, so a reset preserves progress.
static void report(const char *core, const char *work, unsigned ms)
{
    FILE *out = fopen(NBOX_NAME "-bench.csv.tns", core ? "a" : "w");
    if (!out) E_Exit("Cannot open benchmark report");
    int written = core ? fprintf(out, "%s,%s,%u\n", core, work, ms)
                       : fprintf(out, "core,work,ms\n");
    if (fclose(out) || written < 0) E_Exit("Cannot save benchmark report");
}

void RunBenchmark(Config &config)
{
    report(nullptr, nullptr, 0);
#ifdef NBOX_X
    IO_Init();
    CPU_PreInit();
    Init_RAM();
    Init_PIC();
    PAGING_Init();
    FPU_Init();
#else
    config.GetSection("cpu")->HandleInputline("cputype=486_slow");
    config.Init();
#endif
    SegSet16(cs, 0x2000);
    SegSet16(ds, 0x3000);
    // add ax,3; xor dx,ax; dec cx; jnz loop; DOSBox callback 1
    static const uint8_t integer[] = {0x05,3,0, 0x31,0xc2, 0x49, 0x75,0xf8, 0xfe,0x38,1,0};
    // fld1; fld1; faddp; fistp [0]; dec cx; jnz loop; mov ax,[0]; callback 1
    static const uint8_t floating[] = {0xd9,0xe8, 0xd9,0xe8, 0xde,0xc1, 0xdf,0x1e,0,0,
                                       0x49, 0x75,0xf3, 0xa1,0,0, 0xfe,0x38,1,0};
    uint8_t block[] = {0x05,3,0, 0x31,0xc2, 0xeb,1, 0x90};
    static const uint8_t stop[] = {0xfe,0x38,1,0};
    const unsigned blocks = 2048;
    MEM_BlockWrite(SegPhys(cs), integer, sizeof integer);
    MEM_BlockWrite(SegPhys(cs) + 64, floating, sizeof floating);
    // Jump over each page tail so neither core needs the cross-page interpreter.
    unsigned pos = 4096;
    for (unsigned i = 0; i < blocks; ++i) {
        block[6] = (pos & 4095) == 4096 - 24 ? 17 : 1;
        MEM_BlockWrite(SegPhys(cs) + pos, block, sizeof block);
        pos += 7 + block[6];
    }
    MEM_BlockWrite(SegPhys(cs) + pos, stop, sizeof stop);

    for (int i = 0; i < 2; ++i) {
        const char *core = i ? "dynamic" : "normal";
#ifdef NBOX_X
        if (i) CPU_Core_Dynrec_Init();
#endif
        cpudecoder = i ? CPU_Core_Dynrec_Run : CPU_Core_Normal_Run;
        run(0, 1, uint16_t(3 * 50000));
        report(core, "integer", run(0, 10, uint16_t(3 * 50000)));
        report(core, "x87", run(64, 2, 2));
        report(core, "first", run(4096, 1, blocks * 3));
        report(core, "repeat8", run(4096, 8, blocks * 3));
    }
}
