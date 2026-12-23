#ifndef RESEARCH_MEMOPT_DIV_H
#define RESEARCH_MEMOPT_DIV_H

/* Stage 1.2j-4: CLZ-normalized A32 division (research/memopt_div.s),
 * same semantics as divstd.c: division by zero yields quotient 0 /
 * remainder = dividend; INT_MIN / -1 wraps to INT_MIN; truncating
 * division and modulo. Compiled as guest assembly; this header is for
 * the host validation harness and the guest tests. */

unsigned memopt_udivsi3(unsigned num, unsigned den);
int memopt_divsi3(int a, int b);
unsigned memopt_umodsi3(unsigned a, unsigned b);
int memopt_modsi3(int a, int b);
unsigned memopt_udivmodsi4(unsigned num, unsigned den, unsigned *rem);
int memopt_divmodsi4(int a, int b, int *rem);
#endif
