#pragma once

#include <stdint.h>
#include <sys/stat.h>

#define VERSION "2026.12.01"
#define PACKAGE "dosbox-x"
#define C_TARGETCPU ARMV4LE
#define C_FPU 1
#define C_DYNREC 1
#define C_LIBPNG 1
#define C_SSHOT 1
#define C_PRINTER 1
#define le16toh(x) (x)
#define le32toh(x) (x)
#define le64toh(x) (x)
#define htole16(x) (x)
#define htole32(x) (x)
#define htole64(x) (x)
#define HAVE_STRINGS_H 1
#define HAVE_UNISTD_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_STAT_H 1
#define SIZEOF_INT_P __SIZEOF_POINTER__
#define INLINE inline
#define DB_FASTCALL
#define GCC_ATTRIBUTE(x) __attribute__((x))
#define GCC_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define GCC_LIKELY(x) __builtin_expect(!!(x), 1)

typedef uintptr_t Bitu;
typedef intptr_t Bits;

#ifdef __TINSPIRE__
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
#endif
