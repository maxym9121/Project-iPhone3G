/* Independent A32 fixtures. No Apple code or system calls here. */
extern int add_one(int);
static int n=41;
static int *volatile ptr=&n;
int indirect(void) { return add_one(*ptr); }
unsigned strlen(const char *s) {
    unsigned i=0;
    while (*s++) ++i;
    return i;
}
void *memcpy(void *dst,const void *src,unsigned nbytes) {
    unsigned char *p=dst;
    const unsigned char *q=src;
    while(nbytes--) *p++=*q++;
    return dst;
}
void *memset(void *dst,int byte,unsigned nbytes) {
    unsigned char *p=dst;
    while(nbytes--) *p++=(unsigned char)byte;
    return dst;
}
double fabs(double x) {
    union { double d; unsigned u[2]; } bits={x};
    bits.u[1]&=0x7fffffffu;
    return bits.d;
}
extern int external_value;
int read_external(void) { return external_value; }
