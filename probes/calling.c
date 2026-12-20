#include "legacy.h"
struct Pair { int a,b; };
struct Pair pair(int,int,int,int,int);
int delta(int);
void *identity(void *);
float sum_vfp(float,float);
double select_double(int,double,double);
_Static_assert(sizeof(void *)==4 && sizeof(long)==4 && sizeof(double)==8,"ILP32");
_Static_assert(_Alignof(double)==4,"Apple ARM alignment");
int main(void) {
    int *p=malloc(4);
    if (!p) return 7;
    struct Pair r=pair(2,3,4,10,3);
    *p=delta(r.a);
    union { double d; unsigned int u[2]; } value;
    value.d=select_double(0,1.5,2.5);
    union { float f; unsigned int u; } result;
    result.f=sum_vfp(1.25f,2.5f);
    int fail=(*p!=27 || r.b!=7 || identity(p)!=p || value.u[0]!=0 ||
              value.u[1]!=0x40040000 || result.u!=0x40700000);
    free(p);
    return fail;
}
