#ifndef RESEARCH_DSP_H
#define RESEARCH_DSP_H

typedef __SIZE_TYPE__ dsp_size;
typedef unsigned int dsp_u32;

dsp_u32 dsp_sad8_c(const unsigned char *, const unsigned char *, dsp_size);
dsp_u32 dsp_sad8_a32(const unsigned char *, const unsigned char *, dsp_size);
dsp_u32 dsp_sad8_intrinsic(const unsigned char *, const unsigned char *, dsp_size);
void *dsp_swap_rb_c(unsigned char *, const unsigned char *, dsp_size);
void *dsp_swap_rb_a32(unsigned char *, const unsigned char *, dsp_size);
dsp_u32 dsp_dot16_c(const short *, const short *, dsp_size);
dsp_u32 dsp_dot16_a32(const short *, const short *, dsp_size);
void *dsp_rgb565_c(unsigned char *, const unsigned char *, dsp_size);
void *dsp_rgb565_a32(unsigned char *, const unsigned char *, dsp_size);
void *dsp_sat8_c(unsigned char *, const unsigned char *, const unsigned char *, dsp_size);
void *dsp_sat8_a32(unsigned char *, const unsigned char *, const unsigned char *, dsp_size);
void *dsp_blend_rgba_c(unsigned char *, const unsigned char *, const unsigned char *, dsp_size, unsigned int);
void *dsp_blend_rgba_a32(unsigned char *, const unsigned char *, const unsigned char *, dsp_size, unsigned int);
#endif
