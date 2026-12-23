"""One-shot converter: pixman ARMv6 (pixman-arm-simd-asm.S + its two macro
headers) -> LLVM IAS / Mach-O A32 for the project pipeline. Pass 1 (Stage
1.2i-2) ported four composite functions; pass 2 (Stage 1.2j-2) ports the
remaining fourteen (18 total). See research/vendor/pixman/README.md for the
documented adaptation list and provenance. Run from the repo root:
  ~/miniconda3/python.exe -I research/pixman_port/convert_pixman.py
A rerun must reproduce research/dspvfp_px.s byte-for-byte.

LLVM-IAS facts this converter relies on (all verified with the pinned
clang 15 against out/exp/pixprobe and out/exp/j2_dsp/probe):
  - `.altmacro` enables GNU-style `%expr` evaluation in macro arguments,
    including invocations nested inside other macro bodies;
  - macro parameters must be referenced as \\param (bare names are left
    alone, and `\\&name` concatenation is NOT supported - plain backslash
    concatenation `WK\\reg` is);
  - .irp iterator names are NOT substituted bare even under .altmacro ->
    rewritten to \\NAME;
  - literal pools (`ldr =imm` + `.ltorg`) work and the assembler emits
    data-in-code entries, which native/isa.py skips;
  - `.set` symbols may be redefined; `.req`/`.unreq` cycles inside macro
    bodies work; `ldr rX, [rY, #SYMBOL]` with a negative .set value works;
  - conditional multi-register transfers need the modern form
    `ldmia{cond}`/`stmia{cond}`/`ldmdb{cond}` (GNU's combined
    `ldm{cond}ia` spellings such as `ldmnedb` are rejected);
  - `push`/`pop`, `ldrd`, `teqeq`, `smlatt`, `smlabb`, `movcs`, `eors #imm`,
    `mvns .. asr`, `strh{cond}`, `strb{cond}`, `ldrb{cond}` all assemble.
"""
import argparse
import hashlib
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
UPSTREAM = ROOT / ".local/vendor_survey/pixman"
SRC = UPSTREAM / "pixman-arm-simd-asm.S"
HDR = UPSTREAM / "pixman-arm-simd-asm.h"
ASM = UPSTREAM / "pixman-arm-asm.h"
OUT = ROOT / "research/dspvfp_px.s"
DIGESTS = {
    SRC: "83433543f31d5303ff2df6a7d3802c8df9fde70d0fb32d7db10116d0105a2bf7",
    HDR: "b51b075ca6ad6e936b81dc00a70c15c09585ba8421d3dec7a30d846731d9de37",
    ASM: "fd886363f34f6c8c2ce2ab11f822da7fef7f72431ddfdbd7cbda92f6efd8f7ea",
}


def read_upstream(path):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != DIGESTS[path]:
        raise ValueError(f"{path.name}: unexpected upstream SHA-256")
    return data.decode("utf-8")


# The eighteen upstream functions in upstream file order. Each entry:
# (macro prefix, upstream symbol, project symbol, normalized invocation
# arguments, explicit macro names defined for this function in upstream
# file order). Functions marked variants=True are additionally emitted a
# second time as _nopl copies (prefetch distance 0) for the Stage 1.3
# physical benchmark; Unicorn hook counts cannot choose between them.
FUNCTIONS = [
    # --- pass 1 (Stage 1.2i-2) ---
    ("src_0565_8888", "pixman_composite_src_0565_8888_asm_armv6", "_dsp_px_src_0565_8888",
     "16, 0, 32, FLAG_DST_WRITEONLY | FLAG_BRANCH_OVER, 3,"
     " src_0565_8888_init, nop_macro, nop_macro,"
     " src_0565_8888_process_head, src_0565_8888_process_tail",
     ["src_0565_8888_init", "src_0565_8888_2pixels", "src_0565_8888_1pixel",
      "src_0565_8888_process_head", "src_0565_8888_process_tail"], False),
    ("src_x888_0565", "pixman_composite_src_x888_0565_asm_armv6", "_dsp_px_src_x888_0565",
     "32, 0, 16, FLAG_DST_WRITEONLY | FLAG_BRANCH_OVER |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS |"
     " FLAG_PROCESS_CORRUPTS_SCRATCH, 3,"
     " src_x888_0565_init, nop_macro, nop_macro,"
     " src_x888_0565_process_head, src_x888_0565_process_tail",
     ["src_x888_0565_init", "src_x888_0565_1pixel", "src_x888_0565_2pixels",
      "src_x888_0565_process_head", "src_x888_0565_process_tail"], False),
    ("add_8_8", "pixman_composite_add_8_8_asm_armv6", "_dsp_px_add_8_8",
     "8, 0, 8, FLAG_DST_READWRITE | FLAG_BRANCH_OVER |"
     " FLAG_PROCESS_PRESERVES_SCRATCH, 2,"
     " nop_macro, nop_macro, nop_macro,"
     " add_8_8_process_head, add_8_8_process_tail",
     ["add_8_8_8pixels", "add_8_8_4pixels", "add_8_8_process_head",
      "add_8_8_process_tail"], False),
    ("over_8888_8888", "pixman_composite_over_8888_8888_asm_armv6", "_dsp_px_over_8888_8888",
     "32, 0, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER |"
     " FLAG_PROCESS_CORRUPTS_PSR | FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS, 2,"
     " over_8888_8888_init, nop_macro, nop_macro,"
     " over_8888_8888_process_head, over_8888_8888_process_tail",
     ["over_8888_8888_init", "over_8888_8888_process_head",
      "over_8888_8888_check_transparent", "over_8888_8888_prepare",
      "over_8888_8888_1pixel", "over_8888_8888_process_tail"], True),
    # --- pass 2 (Stage 1.2j-2), upstream file order ---
    ("src_8888_8888", "pixman_composite_src_8888_8888_asm_armv6", "_dsp_px_src_8888_8888",
     "32, 0, 32, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_SPILL_LINE_VARS_WIDE |"
     " FLAG_PROCESS_PRESERVES_SCRATCH, 4, blit_init, nop_macro, nop_macro,"
     " blit_process_head, nop_macro, blit_inner_loop", [], False),
    ("src_0565_0565", "pixman_composite_src_0565_0565_asm_armv6", "_dsp_px_src_0565_0565",
     "16, 0, 16, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_SPILL_LINE_VARS_WIDE |"
     " FLAG_PROCESS_PRESERVES_SCRATCH, 4, blit_init, nop_macro, nop_macro,"
     " blit_process_head, nop_macro, blit_inner_loop", [], False),
    ("src_8_8", "pixman_composite_src_8_8_asm_armv6", "_dsp_px_src_8_8",
     "8, 0, 8, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_SPILL_LINE_VARS_WIDE |"
     " FLAG_PROCESS_PRESERVES_SCRATCH, 3, blit_init, nop_macro, nop_macro,"
     " blit_process_head, nop_macro, blit_inner_loop", [], False),
    ("src_n_8888", "pixman_composite_src_n_8888_asm_armv6", "_dsp_px_src_n_8888",
     "0, 0, 32, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_PROCESS_PRESERVES_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_PROCESS_PRESERVES_SCRATCH, 0,"
     " src_n_8888_init, nop_macro, nop_macro, nop_macro, fill_process_tail",
     ["src_n_8888_init"], False),
    ("src_n_0565", "pixman_composite_src_n_0565_asm_armv6", "_dsp_px_src_n_0565",
     "0, 0, 16, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_PROCESS_PRESERVES_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_PROCESS_PRESERVES_SCRATCH, 0,"
     " src_n_0565_init, nop_macro, nop_macro, nop_macro, fill_process_tail",
     ["src_n_0565_init"], False),
    ("src_n_8", "pixman_composite_src_n_8_asm_armv6", "_dsp_px_src_n_8",
     "0, 0, 8, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_PROCESS_PRESERVES_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_PROCESS_PRESERVES_SCRATCH, 0,"
     " src_n_8_init, nop_macro, nop_macro, nop_macro, fill_process_tail",
     ["src_n_8_init"], False),
    ("src_x888_8888", "pixman_composite_src_x888_8888_asm_armv6", "_dsp_px_src_x888_8888",
     "32, 0, 32, FLAG_DST_WRITEONLY | FLAG_COND_EXEC | FLAG_PROCESS_PRESERVES_SCRATCH, 3,"
     " nop_macro, nop_macro, nop_macro,"
     " pixman_composite_src_x888_8888_process_head,"
     " pixman_composite_src_x888_8888_process_tail",
     ["src_x888_8888_pixel", "pixman_composite_src_x888_8888_process_head",
      "pixman_composite_src_x888_8888_process_tail"], False),
    ("over_8888_n_8888", "pixman_composite_over_8888_n_8888_asm_armv6", "_dsp_px_over_8888_n_8888",
     "32, 0, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS, 2,"
     " over_8888_n_8888_init, nop_macro, nop_macro,"
     " over_8888_n_8888_process_head, over_8888_n_8888_process_tail",
     ["over_8888_n_8888_init", "over_8888_n_8888_process_head",
      "over_8888_n_8888_1pixel", "over_8888_n_8888_process_tail"], False),
    ("over_n_8_8888", "pixman_composite_over_n_8_8888_asm_armv6", "_dsp_px_over_n_8_8888",
     "0, 8, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS, 2,"
     " over_n_8_8888_init, over_n_8_8888_newline, nop_macro,"
     " over_n_8_8888_process_head, over_n_8_8888_process_tail",
     ["over_n_8_8888_init", "over_n_8_8888_newline", "over_n_8_8888_process_head",
      "over_n_8_8888_1pixel", "over_n_8_8888_process_tail"], True),
    ("over_reverse_n_8888", "pixman_composite_over_reverse_n_8888_asm_armv6",
     "_dsp_px_over_reverse_n_8888",
     "0, 0, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS | FLAG_PROCESS_CORRUPTS_SCRATCH, 3,"
     " over_reverse_n_8888_init, over_reverse_n_8888_newline, nop_macro,"
     " over_reverse_n_8888_process_head, over_reverse_n_8888_process_tail",
     ["over_reverse_n_8888_init", "over_reverse_n_8888_newline",
      "over_reverse_n_8888_process_head", "over_reverse_n_8888_1pixel",
      "over_reverse_n_8888_tail", "over_reverse_n_8888_process_tail"], True),
    ("over_white_8888_8888_ca", "pixman_composite_over_white_8888_8888_ca_asm_armv6",
     "_dsp_px_over_white_8888_8888_ca",
     "0, 32, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS | FLAG_PROCESS_CORRUPTS_SCRATCH, 2,"
     " over_white_8888_8888_ca_init, nop_macro, over_white_8888_8888_ca_cleanup,"
     " over_white_8888_8888_ca_process_head, over_white_8888_8888_ca_process_tail",
     ["over_white_8888_8888_ca_init", "over_white_8888_8888_ca_cleanup",
      "over_white_8888_8888_ca_combine", "over_white_8888_8888_ca_1pixel_head",
      "over_white_8888_8888_ca_1pixel_tail", "over_white_8888_8888_ca_2pixels_head",
      "over_white_8888_8888_ca_2pixels_tail", "over_white_8888_8888_ca_process_head",
      "over_white_8888_8888_ca_process_tail"], False),
    ("over_n_8888_8888_ca", "pixman_composite_over_n_8888_8888_ca_asm_armv6_helper",
     "_dsp_px_over_n_8888_8888_ca_helper",
     "0, 32, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS | FLAG_PROCESS_CORRUPTS_SCRATCH |"
     " FLAG_PROCESS_CORRUPTS_WK0, 2,"
     " over_n_8888_8888_ca_init, nop_macro, over_n_8888_8888_ca_cleanup,"
     " over_n_8888_8888_ca_process_head, over_n_8888_8888_ca_process_tail",
     ["over_n_8888_8888_ca_init", "over_n_8888_8888_ca_cleanup",
      "over_n_8888_8888_ca_1pixel_head", "over_n_8888_8888_ca_1pixel_tail",
      "over_n_8888_8888_ca_process_head", "over_n_8888_8888_ca_process_tail"], False),
    ("in_reverse_8888_8888", "pixman_composite_in_reverse_8888_8888_asm_armv6",
     "_dsp_px_in_reverse_8888_8888",
     "32, 0, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_CORRUPTS_PSR |"
     " FLAG_PROCESS_DOES_STORE | FLAG_SPILL_LINE_VARS | FLAG_PROCESS_CORRUPTS_SCRATCH |"
     " FLAG_NO_PRELOAD_DST, 2,"
     " in_reverse_8888_8888_init, nop_macro, nop_macro,"
     " in_reverse_8888_8888_process_head, in_reverse_8888_8888_process_tail",
     ["in_reverse_8888_8888_init", "in_reverse_8888_8888_head",
      "in_reverse_8888_8888_process_head", "in_reverse_8888_8888_1pixel",
      "in_reverse_8888_8888_tail", "in_reverse_8888_8888_process_tail"], False),
    ("over_n_8888", "pixman_composite_over_n_8888_asm_armv6", "_dsp_px_over_n_8888",
     "0, 0, 32, FLAG_DST_READWRITE | FLAG_BRANCH_OVER | FLAG_PROCESS_DOES_STORE, 2,"
     " over_n_8888_init, nop_macro, nop_macro,"
     " over_n_8888_process_head, over_n_8888_process_tail",
     ["over_n_8888_init", "over_n_8888_process_head", "over_n_8888_1pixel",
      "over_n_8888_process_tail"], True),
]

# Macros shared by several functions, emitted once each (upstream order).
SHARED = ["blit_init", "blit_process_head", "blit_inner_loop",
          "fill_process_tail", "mul_8888_8"]

# The solid-CA dispatch: upstream defines a tiny entry that tail-branches
# to over_white when the solid color is -1 (white) and otherwise falls
# through into the generate_composite_function helper (upstream keeps the
# comment "# else drop through..."; .endfunc dropped as everywhere else).
CA_DISPATCH = """\
pixman_asm_function _dsp_px_over_n_8888_8888_ca
        ldr     ip, [sp]
        cmp     ip, #-1
        beq     _dsp_px_over_white_8888_8888_ca
        /* else drop through... */
generate_composite_function _dsp_px_over_n_8888_8888_ca_helper, {args}
"""

# GNU combined mnemonics our pinned IAS rejects (order of suffix letters).
COMBINED = [(r"\badceqs\b", "adcseq"), (r"\bldmnedb\b", "ldmdbne")]

REDESIGNED = {
    "pixldst": """\
.macro pixldst op, opm, cond, numbytes, reg0, reg1, reg2, reg3, base, unaligned=0
 .if \\numbytes == 16
  .if \\unaligned == 1
        \\op\\cond    WK\\reg0, [\\base], #4
        \\op\\cond    WK\\reg1, [\\base], #4
        \\op\\cond    WK\\reg2, [\\base], #4
        \\op\\cond    WK\\reg3, [\\base], #4
  .else
        \\opm\\cond \\base!, {WK\\reg0, WK\\reg1, WK\\reg2, WK\\reg3}
  .endif
 .elseif \\numbytes == 8
  .if \\unaligned == 1
        \\op\\cond    WK\\reg0, [\\base], #4
        \\op\\cond    WK\\reg1, [\\base], #4
  .else
        \\opm\\cond \\base!, {WK\\reg0, WK\\reg1}
  .endif
 .elseif \\numbytes == 4
        \\op\\cond    WK\\reg0, [\\base], #4
 .elseif \\numbytes == 2
        \\op\\cond WK\\reg0, [\\base], #2
 .elseif \\numbytes == 1
        \\op\\cond WK\\reg0, [\\base], #1
 .else
  .error "unsupported size: numbytes"
 .endif
.endm
""",
    "pixld": """\
.macro pixld cond, numbytes, firstreg, base, unaligned
 .if \\numbytes == 2
        pixldst ldrh, ldmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base, \\unaligned
 .elseif \\numbytes == 1
        pixldst ldrb, ldmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base, \\unaligned
 .else
        pixldst ldr, ldmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base, \\unaligned
 .endif
.endm
""",
    "pixst": """\
.macro pixst cond, numbytes, firstreg, base
 .if (flags) & FLAG_DST_READWRITE
        pixst_baseupdated \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base
 .else
 .if \\numbytes == 2
        pixldst strh, stmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base,
 .elseif \\numbytes == 1
        pixldst strb, stmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base,
 .else
        pixldst str, stmia, \\cond, \\numbytes, %(\\firstreg+0), %(\\firstreg+1), %(\\firstreg+2), %(\\firstreg+3), \\base,
 .endif
 .endif
.endm
""",
    "pixst_baseupdated": """\
.macro pixst_baseupdated cond, numbytes, reg0, reg1, reg2, reg3, base
 .if \\numbytes == 16
  .ifc "\\cond",""
        stmdb \\base, {WK\\reg0, WK\\reg1, WK\\reg2, WK\\reg3}
  .else
   .error "conditional stmdb is unreachable: FLAG_BRANCH_OVER"
  .endif
 .elseif \\numbytes == 8
  .ifc "\\cond",""
        stmdb \\base, {WK\\reg0, WK\\reg1}
  .else
   .error "conditional stmdb is unreachable: FLAG_BRANCH_OVER"
  .endif
 .elseif \\numbytes == 4
        str\\cond WK\\reg0, [\\base, #-4]
 .elseif \\numbytes == 2
        strh\\cond WK\\reg0, [\\base, #-2]
 .elseif \\numbytes == 1
        strb\\cond WK\\reg0, [\\base, #-1]
 .else
  .error "unsupported size: numbytes"
 .endif
.endm
""",
    "pixman_asm_function": """\
.macro pixman_asm_function fname
        .globl \\fname
\\fname:
.endm
""",
}

IS_END_OF_GROUP = "(((256/128*dst_w_bpp/\\bpp)) < 2 || ((SUBBLOCK) & ~((SUBBLOCK)+1)) & ((256/128*dst_w_bpp/\\bpp)/2))"


def strip_comments(text):
    """Drop /* */ (multi-line) and @-to-EOL comments; collapse blank runs."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = "\n".join(re.sub(r"@.*", "", ln) for ln in text.splitlines())
    text = re.sub(r"\n{3,}", "\n\n", text)
    return text


def parse_macros(text):
    """name -> (decl line joined across `\\` continuations, [body lines])."""
    blocks, cur, decl, body = {}, None, None, None
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        ln = lines[i]
        m = re.match(r"\s*\.macro\s+(\w+)\s*(.*)$", ln)
        if m and cur is None:
            cur = m.group(1)
            full = ln.rstrip()
            while full.rstrip().endswith("\\") and i + 1 < len(lines):
                i += 1
                full += " " + lines[i].strip()
            full = re.sub(r"\\\s*", " ", full)
            decl, body = " ".join(full.split()), []
            i += 1
            continue
        if ln.strip() == ".endm" and cur is not None:
            blocks[cur] = (decl, body)
            cur = None
            i += 1
            continue
        if cur is not None:
            body.append(ln)
        i += 1
    return blocks


def macro_params(decl):
    m = re.match(r"\s*\.macro\s+\w+\s*(.*)$", decl)
    names = []
    for part in m.group(1).split(","):
        part = part.strip()
        if not part:
            continue
        part = part.split(":")[0].split("=")[0].strip()
        names.append(part)
    return names


def escape_body(body, params):
    """Backslash-escape signature parameters (and .irp iterators); GNU
    whole-token substitution and `&param` glue both become \\param. The
    iterator name on its own .irp line is left intact."""
    names = list(params)
    out = []
    for ln in body:
        s = re.sub(r"&(\w+)", r"\\\1", ln)  # WK&reg1 -> WK\reg1 (glue)
        for p in sorted(set(names), key=len, reverse=True):
            s = re.sub(rf"(?<![\w\\]){re.escape(p)}(?![\w])", lambda m, _p=p: "\\" + _p, s)
        out.append(s)
        m = re.match(r"\s*\.irp\s+(\w+)\s*,", ln)
        if m:
            names.append(m.group(1))
    return out


def render_macro(decl, body, extra_params=()):
    body = fix_upstream_quirks(body)
    lines = [decl] + escape_body(body, macro_params(decl) + list(extra_params)) + [".endm"]
    return "\n".join(lines) + "\n"


def fix_upstream_quirks(body):
    """Targeted, order-dependent rewrites inside macro bodies."""
    out = []
    for ln in body:
        if re.match(r"\s*\.(func|endfunc)\b", ln):
            continue
        for pat, rep in COMBINED:
            ln = re.sub(pat, rep, ln)
        # inline the C-preprocessor IS_END_OF_GROUP helper (files ship as .s)
        ln = ln.replace("IS_END_OF_GROUP(SUBBLOCK,256/128*dst_w_bpp/bpp)",
                        IS_END_OF_GROUP)
        # bare .set symbol passed as a macro argument: force GNU %eval form
        ln = re.sub(r"over_8888_8888_1pixel\s+%\((4)\+PROCESS_REG\), %\((0)\+PROCESS_REG\), PROCESS_OFF, %\((5)\+PROCESS_REG\)",
                    r"over_8888_8888_1pixel %(\1+PROCESS_REG), %(\2+PROCESS_REG), %(PROCESS_OFF), %(\3+PROCESS_REG)", ln)
        # pixldst gained an opm parameter (see README, adaptation 4)
        ln = ln.replace("pixldst ld,, 8, ",
                        "pixldst ldr, ldmia, , 8, ")
        out.append(ln)
    return out


def generate():
    src = read_upstream(SRC)
    hdr_text = strip_comments(read_upstream(HDR))
    src_text = strip_comments(src)
    h_blocks = parse_macros(hdr_text)
    s_blocks = parse_macros(src_text)

    # resolve the C preprocessor conditionals of generate_composite_function
    genfn = h_blocks["generate_composite_function"][1]
    genfn = re.sub(r"#ifdef DEBUG_PARAMS.*?#endif\n?", "", "\n".join(genfn), flags=re.S).splitlines()

    # Keep both complete upstream notices, including the warranty clauses.
    parts = [text.split("*/", 1)[0] + "*/" for text in (src, read_upstream(ASM))]
    parts += ["""\
/* pixman ARMv6 composite kernels, all eighteen functions (pass 1: four,
 * Stage 1.2i-2; pass 2: the remaining fourteen, Stage 1.2j-2), ported to
 * the project Mach-O pipeline (LLVM IAS / ld64 / ldid, ARM1176, A32).
 *
 * Provenance (MIT, see research/vendor/pixman/README.md):
 *   upstream: pixman-arm-simd-asm.S + pixman-arm-simd-asm.h +
 *             pixman-arm-asm.h, https://github.com/aseprite/pixman
 *             (mirror of gitlab.freedesktop.org/pixman/pixman),
 *             author Ben Avison (RISC OS Open / Raspberry Pi Foundation)
 *
 * Adapted by research/pixman_port/convert_pixman.py; do not edit the
 * macros by hand. Adaptation list (full text in the vendor README):
 *   - merged three GNU-as sources into one file; C preprocessor blocks
 *     resolved (#ifdef __ELF__/.note.GNU-stack false, DEBUG_PARAMS off,
 *     #define IS_END_OF_GROUP inlined at its single use);
 *   - GNU whole-token parameter substitution rewritten to the LLVM
 *     backslash form, including `&param` glue (`WK&reg1` -> `WK\\reg1`);
 *   - .irp iterator names made explicit (\\SAVED_REG); LLVM does not
 *     substitute them bare even under .altmacro;
 *   - pixldst/pixld/pixst/pixst_baseupdated carry whole mnemonics in
 *     parameters (op/opm) instead of GNU `op&m&cond&ia` letter glue;
 *     conditional multi-register transfers use the modern LLVM spelling
 *     ldmia{cond}/stmia{cond} (GNU's ldm{cond}ia is rejected); the
 *     conditional stmdb paths stay asserted empty because every
 *     FLAG_DST_READWRITE function runs under FLAG_BRANCH_OVER;
 *   - combined GNU mnemonics split: adceqs -> adcseq, ldmnedb -> ldmdbne;
 *   - ELF-only directives dropped (.func/.endfunc/.type/.size/.hidden,
 *     .arch armv6/.object_arch armv4 kept implicit via -mcpu flag);
 *   - the over_8888_8888 per-pixel loop passes the stride counter as
 *     %(PROCESS_OFF) (forced GNU %eval, LLVM evaluates %expr only in
 *     argument positions);
 *   - symbols renamed: pixman_composite_<op>_asm_armv6 -> _dsp_px_<op>;
 *     the solid-CA entry keeps upstream's dispatch prologue (color == -1
 *     tail-branches to over_white) and generates the body as
 *     _dsp_px_over_n_8888_8888_ca_helper;
 *   - _nopl copies of four cache-resident kernels are emitted with
 *     prefetch distance 0 (PREFETCH_TYPE_NONE) as separate symbols for
 *     the Stage 1.3 physical benchmark.
 */
    .text
    .arm
    .altmacro
    .p2align 2

.set FLAG_DST_WRITEONLY,         0
.set FLAG_DST_READWRITE,         1
.set FLAG_COND_EXEC,             0
.set FLAG_BRANCH_OVER,           2
.set FLAG_PROCESS_PRESERVES_PSR, 0
.set FLAG_PROCESS_CORRUPTS_PSR,  4
.set FLAG_PROCESS_DOESNT_STORE,  0
.set FLAG_PROCESS_DOES_STORE,    8
.set FLAG_NO_SPILL_LINE_VARS,        0
.set FLAG_SPILL_LINE_VARS_WIDE,      16
.set FLAG_SPILL_LINE_VARS_NON_WIDE,  32
.set FLAG_SPILL_LINE_VARS,           48
.set FLAG_PROCESS_CORRUPTS_SCRATCH,  0
.set FLAG_PROCESS_PRESERVES_SCRATCH, 64
.set FLAG_PROCESS_PRESERVES_WK0,     0
.set FLAG_PROCESS_CORRUPTS_WK0,      128
.set FLAG_PRELOAD_DST,               0
.set FLAG_NO_PRELOAD_DST,            256

.set DST_PRELOAD_BIAS, 0
.set ARGS_STACK_OFFSET, (9*4)
.set LOCALS_STACK_OFFSET, 0

.set PREFETCH_TYPE_NONE,       0
.set PREFETCH_TYPE_STANDARD,   1
"""]

    for name in ("pixman_asm_function", "pixldst", "pixld", "pixst", "pixst_baseupdated"):
        parts.append(REDESIGNED[name])

    MACHINERY = [
        "PF", "preload_leading_step1", "preload_leading_step2", "preload_middle",
        "preload_trailing", "preload_line", "conditional_process1_helper",
        "conditional_process1", "conditional_process2", "test_bits_1_0_ptr",
        "test_bits_3_2_ptr", "leading_15bytes", "test_bits_3_2_pix",
        "test_bits_1_0_pix", "trailing_15bytes", "wide_case_inner_loop",
        "wide_case_inner_loop_and_trailing_pixels",
        "medium_case_inner_loop_and_trailing_pixels",
        "narrow_case_inner_loop_and_trailing_pixels", "switch_on_alignment",
        "end_of_line", "generate_composite_function", "line_saved_regs",
        "nop_macro",
    ]
    for name in MACHINERY:
        if name == "generate_composite_function":
            decl, body = h_blocks[name][0], genfn
        else:
            decl, body = h_blocks[name]
        parts.append(render_macro(decl, body))

    for name in SHARED:
        decl, body = s_blocks[name]
        parts.append(render_macro(decl, fix_upstream_quirks(body)))

    for prefix, upstream, project, args, macros, variants in FUNCTIONS:
        for mname in macros:
            decl, body = s_blocks[mname]
            parts.append(render_macro(decl, fix_upstream_quirks(body)))

    # normalized generate_composite_function invocations (comments dropped,
    # argument separators normalized to commas, symbols renamed)
    for prefix, upstream, project, args, macros, variants in FUNCTIONS:
        if prefix == "over_n_8888_8888_ca":
            parts.append(CA_DISPATCH.format(args=args))
        else:
            parts.append(f"generate_composite_function {project}, {args}\n")
        if variants:
            # the prefetch distance is the argument right before the init
            # macro; the _nopl copy sets it to 0 (PREFETCH_TYPE_NONE)
            nopl_args = re.sub(r", (\d+), ((?:nop_macro|blit_init|[a-z_0-9]+_init)),",
                               lambda m: ", 0, %s," % m.group(2), args, count=1)
            parts.append(f"generate_composite_function {project}_nopl, {nopl_args}\n")

    lines = "\n".join(parts).splitlines()
    return ("\n".join(line.rstrip() for line in lines).rstrip() + "\n").encode("utf-8")


def check_generated():
    if generate() != OUT.read_bytes():
        raise ValueError(f"{OUT}: mismatched Pixman assembly")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare without rewriting")
    if parser.parse_args().check:
        check_generated()
        print("Pixman assembly reproduced byte-for-byte")
    else:
        OUT.write_bytes(generate())
        print(f"wrote {OUT}")
