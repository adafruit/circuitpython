// an implementation of sqrtf for Thumb using hardware VFP instructions

#include <math.h>

// CIRCUITPY-CHANGE: only for FPUs with single precision, ef_sqrt.c covers the rest.
#if defined(__ARM_FP) && (__ARM_FP & 4)

float sqrtf(float x) {
    __asm__ volatile (
            "vsqrt.f32  %[r], %[x]\n"
            : [r] "=t" (x)
            : [x] "t"  (x));
    return x;
}

// CIRCUITPY-CHANGE
#endif
