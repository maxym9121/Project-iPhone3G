#ifndef RESEARCH_DIVSTD_H
#define RESEARCH_DIVSTD_H

/* Freestanding 32-bit division helpers; see divstd.c. Compiled with
 * -fno-builtin. Signatures mirror compiler-rt's int_div_impl. */
typedef __SIZE_TYPE__ size_t;

unsigned __udivsi3(unsigned, unsigned);
int __divsi3(int, int);
unsigned __umodsi3(unsigned, unsigned);
int __modsi3(int, int);
unsigned __udivmodsi4(unsigned, unsigned, unsigned *);
int __divmodsi4(int, int, int *);
#endif
