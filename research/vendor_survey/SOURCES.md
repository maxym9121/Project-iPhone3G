# Vendor survey — SOURCES

Единый файл источников сёрвея: каждый саб-сёрвей дописывает свою секцию `## <имя> survey` в конец файла (чужие секции не трогать).

Дата: 2026-12-22. Секция ниже ведена агентом codec-survey (крипто/DSP/сжатие/VFP-math). Каждый проект — свой каталог `.local/vendor_survey/<project>/` со своим `SOURCES.md` и SHA-256 (сводный список хэшей: `.local/vendor_survey/_analysis/all_hashes.txt`). Полный каталог: `research/vendor_survey/codec_catalog.md`, машиночитаемо: `out/research/vendor_survey/codec_catalog.json` (platform: desk_research_no_measurements).

## Codec survey

| Проект | Источник (загружено 2026-12-22) | Лицензия | Файлы |
|---|---|---|---|
| openssl (1.1.1w) | https://github.com/openssl/openssl tag OpenSSL_1_1_1w | OpenSSL+SSLeay (осторожно) | crypto/{aes,chacha,sha,poly1305}/asm/*.pl, crypto/mem_clr.c, LICENSE |
| openssl3 (3.5) | https://github.com/openssl/openssl branch openssl-3.5 | Apache-2.0 | те же .pl + crypto/bn/asm/armv4-mont.pl, LICENSE.txt |
| cryptogams | https://github.com/dot-asm/cryptogams (master) | CRYPTOGAMS (BSD-2-style) | arm/{chacha,poly1305,sha1}-armv4*.pl, keccak1600, ctmult, arm_arch.h, arm-xlate.pl, LICENSE |
| netbsd-pregen | https://github.com/NetBSD/src trunk .../libcrypto/arch/arm/ | Apache-2.0 | готовые .S: aes-armv4, chacha-armv4, sha1-armv4-large, sha256/512-armv4, poly1305-armv4, armv4-mont, ghash-armv4, keccak1600, armv4cpuid + arm_asm.h, inc-файлы |
| mbedtls 3.6.4 | https://github.com/Mbed-TLS/mbedtls tag mbedtls-3.6.4 | Apache-2.0 OR GPL-2.0+ | library/aes.c, chacha20.c, bn_mul.h, aesni.h, LICENSE |
| bearssl | https://www.bearssl.org/git/BearSSL (клон depth 1) | MIT | aes_ct.c/.h, aes_ct64.c/.h, chacha20_ct.c, sha1.c, sha2small.c, LICENSE.txt |
| tiny-aes | https://github.com/kokke/tiny-AES-c | Public domain (README) | aes.c, aes.h, README |
| libtomcrypt | https://github.com/libtom/libtomcrypt (develop) | LibTom = public domain | LICENSE, aes.c, tomcrypt_cfg.h (ARM asm отсутствует) |
| pixman | https://github.com/aseprite/pixman (зеркало gitlab.freedesktop.org/pixman/pixman, master) | MIT | pixman-arm-simd-asm.S (1179), -scaled.S (156), -asm.h (966), pixman-arm-asm.h (37), -common.h (419), pixman-arm-simd.c (291), pixman-arm.c (256), COPYING, configure.ac |
| skia | https://github.com/google/skia blob 4f55d39a / c55f699e | BSD-style | SkBlitRow_opts_arm_2012.cpp, SkBlitRow_opts_arm_2016.cpp, SkBlitRow_D32_2012.cpp, SkBitmapProcState_opts_arm_2012.cpp |
| ffmpeg | https://github.com/FFmpeg/FFmpeg master | LGPL-2.1+ (только справочник) | idctdsp_armv6.S, pixblockdsp_armv6.S, hpeldsp_armv6.S, ac3dsp_armv6.S, vp8dsp_armv6.S, vp8_armv6.S, jrevdct_arm.S, simple_idct_arm.S, simple_idct_armv5te.S, videodsp_armv5te.S, flacdsp_arm.S, libavutil/arm/asm.S, LICENSE.md, COPYING.LGPLv2.1 |
| x264 | https://github.com/mirror/x264 master | GPL-2.0+ (только справочник) | common/arm/{asm.S,pixel-a.S,mc-a.S,dct-a.S,quant-a.S,deblock-a.S,predict-a.S,bitstream-a.S,cpu-a.S,mc-c.c}, COPYING |
| stb | https://github.com/nothings/stb master | Public domain | stb_image.h v2.34, README.md |
| libjpeg-turbo | https://github.com/libjpeg-turbo/libjpeg-turbo master | BSD/IJG (не копировал файлы лицензий) | simd/CMakeLists.txt (подтверждение: SIMD = только NEON) |
| libyuv | https://github.com/lemenkov/libyuv main | BSD-3 (файл лицензии не копировал) | source/row_common.cc (0 ARMv6-инструкций, 27 NEON) |
| zlib-ng | https://github.com/zlib-ng/zlib-ng develop | zlib | arch/arm/slide_hash_armv6.c (__uqsub16), arch/arm/arm_features.c, LICENSE.md |
| miniz | https://github.com/richgel999/miniz master | MIT | LICENSE |
| linux-crc32 | https://raw.githubusercontent.com/torvalds/linux/v4.19/lib/crc32.c | GPL-2.0 (справочник) | crc32_v4.19.c |
| optimized-routines | https://github.com/ARM-software/optimized-routines (master + v25.01) | MIT OR Apache-2.0 WITH LLVM-exception | math/{README.md, math_config.h}, sinf/cosf/expf/logf/exp2f/powf.c (v25.01) |
| softfloat | https://github.com/ucb-bar/berkeley-softfloat-3 master | Berkeley permissive | COPYING.txt |

Отсутствующее/не найденное (фиксация 2026-12-22): LZ4 ARM asm — не существует; CRC32 ARMv6 asm — не существует; libjpeg-turbo/libyuv ARMv6-пути — отсутствуют (NEON-only); полный ARM OpenMAX DL sample — живой источник не найден (chromium FFT-подмножество armv7/arm64 только); pixman-armv6.S старый тег — 404 (файл переименован в pixman-arm-simd-asm.S); tiny-AES LICENSE-файла в дереве нет.

## Mem/Str survey

Дата: 2026-12-22 (агент open-source-survey). Каталог: `research/vendor_survey/memstr_catalog.md`, машиночитаемо: `out/research/vendor_survey/memstr_catalog.json` (platform: desk_research_no_measurements). Локальные копии: `.local/vendor_survey/{fastarm,linux,glibc,bionic,netbsd,freebsd,newlib,picolibc,musl,rpi}/`, в каждом — свой SOURCES.md. Инструменты парсинга: `.local/vendor_survey/_tools/`.

| Проект | Источник (загружено 2026-12-22) | Лицензия | Файлы |
|---|---|---|---|
| arm-mem (главный кандидат) | https://github.com/bavison/arm-mem master | BSD-2 (RPi Foundation + ROOL, шапки файлов; LICENSE-файла нет) | memcpymove-v6l.S, memset-v6l.S, memcmp-v6l.S, memcmp-v7l.S, memcpymove-v7l.S, memset-v7l.S, strlen-v7l.S, arm-mem.h, Makefile, README.md |
| fastarm | https://github.com/hglm/fastarm master (tree 5672faadc092) | MIT (шапки; LICENSE нет) + Linaro BSD-3 (memcpy-hybrid.S) | arm_asm.S, new_arm.S, arm_asm.h, memcpy-hybrid.S/h, README(.md), Makefile |
| linux | https://github.com/torvalds/linux master + история copy_template (создание 7549423000fc, Pitre 2005-11-01) | GPL-2.0-only (справочник) | arch/arm/lib/{memcpy,copy_template,memmove,memset,csumpartialcopy,csumpartialcopyuser}.S + asm/assembler.h (PLD-гейтинг `__LINUX_ARM_ARCH__>=5`) |
| glibc | https://github.com/bminor/glibc master (история: f5ad94e02ab6 2013-03-07 armv6 string routines; CVE-2020-6096 fix 79a4fa341b8a) | LGPL-2.1+ (справочник) | sysdeps/arm/{memcpy,memset,strlen}.S, armv6/{strlen,strcpy}.S, armv6t2/{memchr,strlen}.S |
| bionic (историч.) | https://android.googlesource.com/platform/bionic теги android-1.6_r1 (fde8642fc4), 2.0_r1 (5c32826841), 2.2.1_r2 (9163872132), 2.3.7_r1 (3f14ff34dfb), shallow-fetch | Apache-2.0 | libc/arch-arm/bionic/{memcpy.S,memset.S,strlen.c,memcmp.S} ×4 эры (ARMv6-путь memcpy не менялся с 2008) |
| netbsd | https://github.com/NetBSD/src trunk common/lib/libc/arch/arm/string | BSD-2 (NF) / BSD-3 (ARM Ltd) / BSD-4 (Wasabi memcmp — не вендорить) | memcpy.S(+_arm,_xscale), memmove.S, memset.S(+_arm), strlen.S(+_arm), memcmp.S, strcmp.S, strcpy.S(+_arm), strncmp.S, strnlen.S |
| freebsd | https://github.com/freebsd/freebsd-src main lib/libc/arm/string | как NetBSD-2003 | memcpy.S (=xscaled 2003), memmove, memset, bzero, memcmp, strcmp, strlen (Houchard 2005), strncmp, bcopy — дубль NetBSD, отклонено |
| newlib | https://github.com/mirror/newlib-cygwin master newlib/libc/machine/arm | BSD-3 (ARM Ltd) | memcpy.S (диспетчер v7-only asm), strcmp-armv6/armv4/armv4t.S, arm_asm.h, aeabi-обёртки |
| picolibc | https://github.com/picolibc/picolibc main libc/machine/arm | BSD-3 (ARM Ltd) | strcmp-armv6.S (11810), memcpy.S, memchr.S, memset-arm.S, arm_asm.h |
| musl | https://git.musl-libc.org/cgit/musl (cgit /plain/) master | MIT | src/string/*.c — C-only подтверждено (memcpy.c не докачался из-за таймаутов cgit, остальные 9 файлов локально) |
| libcofi (copies-and-fills) | https://github.com/simonjhall/copies-and-fills master (2012; AUR: 0.13.7313fbe, «ARM11 used in Raspberry Pi») | LGPL-2.1 (справочник; misaligned-loop из glibc) | memcpy.S, memset.S, README.md (факты single-issue ARM1176), Makefile |
| circle | https://github.com/rsta2/circle master | BSD | lib/memory.cpp (MMU), lib/string.cpp — memcpy компиляторные; отклонено |
| прочее | aur-archive/libcofi_rpi-git (PKGBUILD); visenri/memcpy_armv6m (ARMv6M Thumb — не A32, отклонено); ssvb-membench (упомянут в README libcofi); raspberrypi.stackexchange.com/questions/43396; archlinuxarm.org/forum/viewtopic.php?f=31&t=5684 | — | — |

Ключевые выводы: короткий список на порт — arm-mem v6l (BSD-2, rank 1), fastarm RPI-конфиг (MIT, rank 2), bionic donut memcpy/memset (Apache-2.0, rank 3), NetBSD strlen_arm/strcpy_arm (BSD-2, rank 4), newlib strcmp-armv6 (BSD-3, rank 5); Linux/glibc/libcofi — справочники (GPL/LGPL). Замечания по сети: raw.githubusercontent.com и api.github.com лимитировались (загрузки с паузами и ретраями); cgit musl — таймауты (memcpy.c не докачался, зафиксировано 2026-12-22).
