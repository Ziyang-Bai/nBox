/* Modified for nBOX-X on 2026-12-25. */

#ifndef DOSBOX_FPU_HELPERS_H
#define DOSBOX_FPU_HELPERS_H

#include <cfenv>

namespace fpu_detail {

enum class InputClass {
    Unsupported,
    NaN,
    Normal,
    Infinity,
    Zero,
    Denormal,
};

enum class RemainderMode {
    Truncate,
    Nearest,
};

bool CheckException();
bool IsRealMode();
bool UsesPacked16BitRealEnvironment();
bool UsesLinearRealModePointers();
uint16_t GetTag();
InputClass ClassifyInput(int op);
bool StackValid(int pos);
void SetQNaN(int pos);
void SetInfinity(int pos, bool negative);
bool InputIsInfinity(int op);
bool InputIsNegative(int op);
bool InputIsNaN(int op);
bool InputIsZero(int op);
bool CheckInputDenormals(int op);
bool CheckInputDenormals(int op1, int op2);
bool CheckInputs(int op);
bool CheckInputs(int op1, int op2, bool propagate_nan = true);
void PartialRemainder(double& dividend, double divisor, RemainderMode mode);
#ifdef HAS_LONG_DOUBLE
void PartialRemainder(long double& dividend,
                      long double divisor,
                      RemainderMode mode);
#endif
void RaiseLoadExceptions(bool denormal, bool signaling_nan);
bool Compare(int op1, int op2, bool ordered);
void CompareToCpuFlags(int op1, int op2, bool ordered);

inline bool NormalOperand(int op)
{
    // Widening a denormal memory operand can make the register value normal.
    if (!fpu.regvalid[op] || (op == 8 && fpu.ea_denormal)) return false;
#ifndef HAS_LONG_DOUBLE
    if (!fpu.use80[op]) return IsNormal(fpu.regs[op]);
#endif
    return IsNormal(fpu.regs_80[op]);
}

// ARM soft-float newlib declares the fenv functions but has no exception flags.
inline void ClearHostExceptions()
{
#if FE_ALL_EXCEPT
    std::feclearexcept(FE_ALL_EXCEPT);
#endif
}

inline void SetStatusFromHostExceptions()
{
#if FE_ALL_EXCEPT
    const auto exceptions = std::fetestexcept(FE_ALL_EXCEPT);

    if (exceptions & FE_INVALID)   fpu.sw.IE = 1;
    if (exceptions & FE_DIVBYZERO) fpu.sw.ZE = 1;
    if (exceptions & FE_OVERFLOW)  fpu.sw.OE = 1;
    if (exceptions & FE_UNDERFLOW) fpu.sw.UE = 1;
    if (exceptions & FE_INEXACT)   fpu.sw.PE = 1;
#endif
}

} // namespace fpu_detail

#endif
