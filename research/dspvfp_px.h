#ifndef RESEARCH_DSPVFP_PX_H
#define RESEARCH_DSPVFP_PX_H

/* pixman ARMv6 composite kernels, all eighteen (MIT; provenance and
 * adaptation list in research/vendor/pixman/README.md). The A32 entries
 * come from research/dspvfp_px.s (generated, symbols _dsp_px_*); the
 * functions below are project-own C references with the exact upstream
 * pixman semantics.
 *
 * Shared ABI (pixman generate_composite_function entry):
 *   width, height, dst, dst_stride, src, src_stride - the first four
 *   arguments in r0-r3, the rest on the stack. Strides are whole-row
 *   strides in pixels (the kernels advance one row by stride - width
 *   pixels). Formats: 0565 = r5g6b5 little-endian halfwords; 8888 =
 *   premultiplied a8r8g8b8 little-endian words; 8 = a8 bytes. For the
 *   solid-source kernels ("_n_" and the over/over_reverse solid pairs)
 *   the "src" argument is the pixel VALUE (pixman passes the color
 *   directly), followed by an unused stride; masked kernels append
 *   mask, mask_stride. Call only with positive dimensions, naturally
 *   aligned pixels (including mask), strides >= width and disjoint
 *   buffers unless exact aliasing has been tested. Empty rectangles
 *   must be skipped by callers, as in pixman.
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

/* ---- pass 2 (Stage 1.2j-2) ---- */

/* Plain copies (pixman blt): width pixels per row, format-preserving. */
void dsp_px_src_8888_8888_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_8888_8888(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_0565_0565_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_0565_0565(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_8_8_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_8_8(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* Solid fills (pixman fill): dst = color, width pixels per row. The
 * kernels replicate the value; only the low src_bpp/8 bytes are used
 * upstream (callers pass pre-masked colors; the C refs mask too). */
void dsp_px_src_n_8888_c(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_src_n_8888(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_src_n_0565_c(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_src_n_0565(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_src_n_8_c(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_src_n_8(unsigned, unsigned, void *, unsigned, unsigned);

/* src_x888_8888: copy with alpha forced to 0xFF (upstream orr #0xFF000000). */
void dsp_px_src_x888_8888_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_src_x888_8888(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* over_8888_n_8888: premultiplied OVER of an 8888 source with a SOLID
 * mask color (pixman "n" = solid mask; only the mask alpha byte multiplies
 * the source, exactly as pixman combine_over_u with a mask: per-pixel
 * s = mul_round(src_lane, mask_a), then dst = sat8(s + mul_round(dst_lane,
 * 255 - mul_round(src_a, mask_a))). Zero source word = identity. */
void dsp_px_over_8888_n_8888_c(unsigned, unsigned, void *, unsigned,
                               const void *, unsigned, unsigned);
void dsp_px_over_8888_n_8888(unsigned, unsigned, void *, unsigned,
                             const void *, unsigned, unsigned);

/* over_n_8_8888: solid source through an a8 mask (alpha-only mask):
 * per pixel m = mask byte; zero m leaves dst untouched; else
 * se = mul_round(src_lane, m), dst = sat8(mul_round(dst_lane, 255 -
 * mul_round(src_a, m)) + se) per lane. */
void dsp_px_over_n_8_8888_c(unsigned, unsigned, void *, unsigned,
                            unsigned, unsigned, const void *, unsigned);
void dsp_px_over_n_8_8888(unsigned, unsigned, void *, unsigned,
                          unsigned, unsigned, const void *, unsigned);

/* over_reverse_n_8888: dst OVER src, i.e. result = dst + src * (1 -
 * dst_alpha). Per pixel: dst == 0 -> dst = src; else ia = 255 -
 * dst_alpha; ia == 0 -> unchanged; else dst = sat8(dst + mul_round(src, ia)). */
void dsp_px_over_reverse_n_8888_c(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_over_reverse_n_8888(unsigned, unsigned, void *, unsigned, unsigned);

/* over_white_8888_8888_ca: solid WHITE source through an a8r8g8b8 mask
 * (per-channel mask). Per pixel ma = mask word: ma == 0 -> unchanged;
 * ma == 0xFFFFFFFF -> dst = white; else per lane
 * dst = sat8(mul_round(dst_lane, 255 - ma_lane) + ma_lane).
 * Only reached with src == white (the over_n_..._ca entry dispatches). */
void dsp_px_over_white_8888_8888_ca_c(unsigned, unsigned, void *, unsigned,
                                      unsigned, unsigned, const void *, unsigned);
void dsp_px_over_white_8888_8888_ca(unsigned, unsigned, void *, unsigned,
                                    unsigned, unsigned, const void *, unsigned);

/* over_n_8888_8888_ca: solid source through an a8r8g8b8 mask (pixman
 * fast_composite_over_n_8888_8888_ca). Per pixel ma: 0 -> unchanged;
 * 0xFFFFFFFF -> src opaque ? dst = src : dst = sat8(src + mul_round(dst,
 * 255 - src_a)); else per lane se = mul_round(src_lane, ma_lane),
 * dst = sat8(se + mul_round(dst_lane, 255 - mul_round(ma_lane, src_a))).
 * The A32 entry tail-branches to over_white when the color is 0xFFFFFFFF,
 * exactly like upstream. */
void dsp_px_over_n_8888_8888_ca_c(unsigned, unsigned, void *, unsigned,
                                  unsigned, unsigned, const void *, unsigned);
void dsp_px_over_n_8888_8888_ca(unsigned, unsigned, void *, unsigned,
                                unsigned, unsigned, const void *, unsigned);

/* in_reverse_8888_8888: dst IN src (reverse): only the source ALPHA byte
 * is read (src pointer offset by 3 upstream); per pixel a = src_alpha:
 * a == 0 -> dst = 0; a == 255 -> unchanged; else dst = mul_round(dst, a). */
void dsp_px_in_reverse_8888_8888_c(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_in_reverse_8888_8888(unsigned, unsigned, void *, unsigned, const void *, unsigned);

/* over_n_8888: premultiplied solid OVER: with a = 255 - src_alpha,
 * dst = sat8(src + mul_round(dst_lane, a)) per lane. No zero shortcut
 * (a == 255 is an exact identity through the multiply, like upstream). */
void dsp_px_over_n_8888_c(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_over_n_8888(unsigned, unsigned, void *, unsigned, unsigned);

/* Prefetch-distance-zero twins. Same arguments as the standard kernels. */
void dsp_px_over_8888_8888_nopl(unsigned, unsigned, void *, unsigned, const void *, unsigned);
void dsp_px_over_n_8_8888_nopl(unsigned, unsigned, void *, unsigned, unsigned, unsigned,
                               const void *, unsigned);
void dsp_px_over_reverse_n_8888_nopl(unsigned, unsigned, void *, unsigned, unsigned);
void dsp_px_over_n_8888_nopl(unsigned, unsigned, void *, unsigned, unsigned);

#endif
