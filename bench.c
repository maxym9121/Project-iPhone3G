#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
static double now(void){LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);return (double)t.QuadPart/f.QuadPart;}
#define HOST "windows"
#elif defined(__APPLE__)
#include <mach/mach_time.h>
static double now(void){mach_timebase_info_data_t f;mach_timebase_info(&f);return mach_absolute_time()*(double)f.numer/f.denom/1e9;}
#define HOST "darwin"
#else
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
#define HOST "linux"
#endif
#include "stream.h"
static volatile uint32_t sink;
static void count(void *ctx,int tag,const char *s){(void)ctx;sink+=tag+strlen(s);}
static void report(const char *test,int units,double start){
    printf("%s,%s,%d,%.6f,%u\n",HOST,test,units,(now()-start)*1000,sink);
}
enum {N=320*480};
static uint32_t frame[N];
static unsigned char rgb[N*3+15];
static int decode(const unsigned char *src,size_t len){
    if(len!=sizeof rgb || memcmp(src,"P6\n320 480\n255\n",15))return 0;
    src+=15;
    for(int i=0;i<N;i++,src+=3)frame[i]=0xff000000u|(src[0]<<16)|(src[1]<<8)|src[2];
    return 1;
}
static void consume(void){for(int i=0;i<N;i++)sink+=frame[i];}
int main(void){
    puts("platform,test,units,ms,checksum");
    double t=now();
    uint32_t x=1;
    for(int i=0;i<2000000;i++)x=x*1664525u+1013904223u;
    sink=x;report("cpu_iterations",2000000,t);
    volatile unsigned char *mem=rgb;
    t=now();
    for(int j=0;j<20;j++)for(size_t i=0;i<sizeof rgb;i++)mem[i]=(unsigned char)(i+j);
    report("memory_bytes_written",20*sizeof rgb,t);
    t=now();
    for(int y=0;y<480;y++)for(int col=0;col<320;col++)frame[y*320+col]=0xff000000u|(y<<8)|col;
    consume();report("software_gradient_checksum_pixels",N,t);
    memcpy(rgb,"P6\n320 480\n255\n",15);
    t=now();if(!decode(rgb,sizeof rgb))return 1;
    consume();report("ppm_checksum_pixels",N,t);
    
#ifdef _WIN32
    int fd=_open("bench.tmp",_O_RDWR|_O_BINARY|_O_CREAT|_O_EXCL|_O_TEMPORARY,_S_IREAD|_S_IWRITE);
    FILE *f=fd<0?NULL:_fdopen(fd,"w+b");
#else
    FILE *f=tmpfile();
#endif
    if(!f){perror("tmpfile");return 2;}
    t=now();
    if(fwrite(rgb,1,sizeof rgb,f)!=sizeof rgb || fflush(f) || fseek(f,0,SEEK_SET) ||
        fread(rgb,1,sizeof rgb,f)!=sizeof rgb || fclose(f))return 3;
#ifdef _WIN32

#endif
    report("buffered_roundtrip_bytes",sizeof rgb*2,t);
    Parser p={0};
    const char html[]="<p>Hello <a href='a>b'>world</a></p>";
    t=now();
    for(int i=0;i<10000;i++)feed(&p,html,sizeof html-1,count,NULL);
    report("html_bytes",10000*(sizeof html-1),t);
    return 0;
}


