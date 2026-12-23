/* Stage 1.2g-7: project-owned 32-bit division helpers. ARM1176JZF-S has no
 * integer division instruction, so clang lowers divisions that cannot be
 * strength-reduced (Debug -O0, variable divisors) to compiler-rt calls
 * __divsi3/__udivsi3/__modsi3/__umodsi3 and the combined __udivmodsi4 /
 * __divmodsi4. Defining them here keeps freestanding guest builds
 * self-contained; dyld binds them locally, no libc import is created.
 *
 * Compiled with -fno-builtin (see "no_builtin_sources"). Restoring division
 * by shift-subtract doubling: no floating point, no NEON, no recursion.
 * Division by zero yields 0 like the compiler-rt ARM paths; INT_MIN / -1
 * returns INT_MIN without trapping, matching compiler-rt semantics. */

#include "divstd.h"

unsigned __udivsi3(unsigned num, unsigned den)
{
    if (!den) return 0;
    unsigned quot = 0;
    while (num >= den) {
        unsigned scaled = den;
        unsigned mult = 1;
        /* (scaled << 1) > scaled guards the 2^31 overflow of the shift. */
        while ((scaled << 1) > scaled && (scaled << 1) <= num) {
            scaled <<= 1;
            mult <<= 1;
        }
        num -= scaled;
        quot += mult;
    }
    return quot;
}

int __divsi3(int a, int b)
{
    if (b == 0) return 0;
    unsigned ua = a < 0 ? 0U - (unsigned)a : (unsigned)a;
    unsigned ub = b < 0 ? 0U - (unsigned)b : (unsigned)b;
    unsigned mag = __udivsi3(ua, ub);
    return (int)(((a < 0) != (b < 0)) ? 0U - mag : mag);
}

unsigned __umodsi3(unsigned a, unsigned b) { return a - __udivsi3(a, b) * b; }

int __modsi3(int a, int b) { return (int)((unsigned)a - (unsigned)__divsi3(a, b) * (unsigned)b); }

unsigned __udivmodsi4(unsigned num, unsigned den, unsigned *rem)
{
    unsigned quot = __udivsi3(num, den);
    if (rem) *rem = num - quot * den;
    return quot;
}

int __divmodsi4(int a, int b, int *rem)
{
    int quot = __divsi3(a, b);
    if (rem) *rem = (int)((unsigned)a - (unsigned)quot * (unsigned)b);
    return quot;
}
