#!/bin/sh
# Stage 1.3. Run locally in a private directory on the target, after ConsoleHello.
# No installation, network access or changes to the device configuration.
set -eu
cd "${1:-.}"
for exe in MemoryStringTest DSPTest CryptoTest JpegTest LZ4Test StreamTest
do
    test -x "./$exe" || { echo "missing $exe" >&2; exit 2; }
    echo "cold $exe"
    "./$exe"
done
for run in 1 2 3 4 5
do
    for exe in MemoryStringTest DSPTest CryptoTest JpegTest LZ4Test StreamTest
    do
        echo "repeat $run $exe"
        "./$exe"
    done
done
# Optional alternate StreamTest binaries copied under unique names.
for run in 1 2 3 4 5
do
    case "$run" in
        2|4) order="j5 rev sw speed small a32 base" ;;
        *) order="base a32 small speed sw rev j5" ;;
    esac
    for profile in $order
    do
        exe="./StreamTest-$profile"
        if test -x "$exe"; then
            echo "profile $run $profile"
            "$exe"
        fi
    done
done
