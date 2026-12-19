#include <os.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef BSS_KIB
#define BSS_KIB 0
#endif

#if BSS_KIB
static volatile unsigned char padding[BSS_KIB * 1024];
#endif

static unsigned largest_kib(void)
{
    unsigned low = 0, high = 64 * 1024; /* Physical RAM on CX and CX II */
    while (low + 1 < high) {
        unsigned mid = (low + high) / 2;
        volatile unsigned char *p = malloc(mid * 1024);
        if (p) {
            p[0] = 1;
            p[mid * 1024 - 1] = 1;
            free((void *)p);
            low = mid;
        } else {
            high = mid;
        }
    }
    return low;
}

static unsigned total_kib(unsigned block_kib)
{
    /* Keep the free list inside the blocks so bookkeeping needs no heap. */
    void *head = NULL;
    unsigned total = 0;
    void **block;
    while ((block = malloc(block_kib * 1024))) {
        *block = head;
        ((volatile unsigned char *)block)[block_kib * 1024 - 1] = 1;
        head = block;
        total += block_kib;
    }
    while (head) {
        block = head;
        head = *block;
        free(block);
    }
    return total;
}

int main(int argc, char **argv)
{
    if (!argc || enable_relative_paths(argv)) {
        show_msgbox("memprobe", "Cannot open program directory");
        return 1;
    }
#if BSS_KIB
    for (unsigned i = 0; i < sizeof padding; i += 4096) {
        if (padding[i] != 0) {
            show_msgbox("memprobe", "BSS initialization failed");
            return 1;
        }
        padding[i] = 1;
    }
    padding[sizeof padding - 1] = 1;
#endif
    unsigned before = largest_kib();
    unsigned large = total_kib(1024);
    unsigned medium = total_kib(256);
    unsigned small = total_kib(64);
    unsigned after = largest_kib();

    FILE *log = fopen("nbox-ram.txt.tns", "a");
    if (!log) {
        show_msgbox("memprobe", "Cannot open nbox-ram.txt.tns");
        return 1;
    }
    int written = fprintf(log, "KiB bss=%u largest=%u total_1024=%u "
                          "total_256=%u total_64=%u after=%u\n",
                          (unsigned)BSS_KIB, before, large, medium, small, after);
    if (fclose(log) || written < 0) {
        show_msgbox("memprobe", "Cannot save results");
        return 1;
    }
    refresh_osscr();
    return 0;
}
