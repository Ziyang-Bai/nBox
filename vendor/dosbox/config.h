#pragma once

#define VERSION "0.74-3"
#define PACKAGE "dosbox"
#define C_CORE_INLINE 1
#define C_DYNREC 1
#define C_TARGETCPU ARMV4LE
#define C_FPU 1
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

typedef double Real64;
typedef unsigned char Bit8u;
typedef signed char Bit8s;
typedef unsigned short Bit16u;
typedef signed short Bit16s;
typedef unsigned int Bit32u;
typedef signed int Bit32s;
typedef unsigned long long Bit64u;
typedef signed long long Bit64s;
typedef __UINTPTR_TYPE__ Bitu;
typedef __INTPTR_TYPE__ Bits;
#ifdef __TINSPIRE__
static_assert(sizeof(Bitu) == 4, "The ARM backend requires 32-bit pointers");
#endif
