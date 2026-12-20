#!/usr/bin/env bash
set -euo pipefail
export PATH="$PWD/.local/bin:$PATH"
: "${SDK:?Set SDK to an absolute iPhoneOS4.2.sdk path}"
test -f "$SDK/usr/lib/crt1.o"
mkdir -p out/Lab.app
compile() {
  local name=$1 source=$2
  shift 2
  clang-14 -target armv6-apple-ios4.2 -mcpu=arm1176jzf-s -marm -Os -isysroot "$SDK" -fno-stack-protector -c "$source" -o "$name.o"
  arm-apple-darwin11-ld -arch armv6 -iphoneos_version_min 4.2 -syslibroot "$SDK" -o "$name" "$SDK/usr/lib/crt1.o" "$name.o" "$@" -lSystem
  ldid -S "$name"
  python3 check.py "$name"
  llvm-objdump-14 --macho --private-headers --dylibs-used --disassemble "$name" > "$name.audit"
}
compile out/hello hello.c
compile out/bench bench.c
compile out/Lab main.m -lobjc -framework Foundation -framework UIKit -framework CoreGraphics -framework QuartzCore
install out/Lab out/Lab.app/Lab
python3 - <<'PY'
import plistlib
with open('out/Lab.app/Info.plist','wb') as f:
    plistlib.dump(dict(CFBundleExecutable='Lab',CFBundleIdentifier='local.legacy.Lab',
        CFBundleName='Lab',CFBundleVersion='1',CFBundlePackageType='APPL',
        MinimumOSVersion='4.2',UIDeviceFamily=[1]),f)
PY
tar -C out -czf out/Lab.tar.gz Lab.app hello bench


