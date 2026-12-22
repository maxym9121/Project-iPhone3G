#ifndef RESEARCH_DSPVFP_PX_H
#define RESEARCH_DSPVFP_PX_H

/* pixman ARMv6 composite kernels, first pass (MIT; provenance and
 * adaptation list in research/vendor/pixman/README.md). The A32 entries
 * come from research/dspvfp_px.s (generated, symbols _dsp_px_*); the
 * functions below are project-own C references with the exact upstream
 * pixman semantics.
 *
 * Shared ABI (pixman generate_composite_function entry):
 *   width, height, dst, dst_stride, src, src_stride - the first four
 *   arguments in r0-r3, the last two on the stack. Strides are whole-row
 *   strides in pixels (the kernels advance one row by stride - width
 *   pixels). Formats: 0565 = r5g6b5 little-endian halfwords; 8888 =
 *   premultiplied a8r8g8b8 little-endian words; 8 = a8 bytes.
 */
typedef __SIZE_TYPE__ px_size;

/* src_0565_8888: RGB565 -> ARGB8888, each channel replicated to 8 bits
 * as (c << 3 | c >> 2), (c << 2 | c >> 4) etc; alpha forced to 0xFF. */
void dsp_px_src_0565_8888_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_0565_8888(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* src_x888_0565: xRGB8888 -> RGB565, alpha discarded, channels truncated
 * (r >> 3, g >> 2, b >> 3), two pixels packed per output word. */
void dsp_px_src_x888_0565_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_x888_0565(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* add_8_8: dst[i] = sat8(dst[i] + src[i]), read-modify-write in place. */
void dsp_px_add_8_8_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_add_8_8(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* over_8888_8888: premultiplied OVER. A zero source word leaves the four
 * destination bytes untouched (upstream per-chunk shortcut; for mixed
 * chunks a zero pixel is an exact identity through the multiply path).
 * Otherwise dst = sat8(src + mul_round(dst, 255 - src_alpha)) per byte,
 * where mul_round(v, m) = ((v*m + 0x80) * 257) >> 16 as the lane-wise
 * uxtab16 approximation of division by 255. */
void dsp_px_over_8888_8888_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_over_8888_8888(unsigned, unsigned, void *, unsigned, const void *, unsigned);

#endif
