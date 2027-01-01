#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dsp="$here/../../jamesdsp/jdsp"
eel="$dsp/Effects/eel2"
work=$(mktemp -d "${TMPDIR:-/tmp}/jdsp-liveprog.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cd "$work"
export TMPDIR="$work" JDSP_EEL_CACHE_DIR="$work/cache"

source "$here/../eel/build-backend.sh"
build_backend "$work"
"$llvm_bin/clang" -std=gnu11 -O1 -fno-strict-aliasing -ffp-contract=off -ffunction-sections -fdata-sections \
    -Wno-visibility -Wno-incompatible-pointer-types-discards-qualifiers -pthread -c \
    "$eel"/{nseel-compiler,nseel-ram,fft,s_str,y.tab}.c \
    "$eel"/numericSys/{*.c,FilterDesign/*.c,HPFloat/*.c,SolveLinearSystem/*.c,libsamplerate/*.c} \
    "$dsp"/jdspController.c "$dsp"/Effects/liveprogWrapper.c "$here/liveprog_test.c"
"$llvm_bin/clang++" -Wl,--gc-sections,--wrap=NSEEL_code_compile ./*.o -pthread -lm \
    "${llvm_libs[@]}" -o liveprog-test
timeout 60 ./liveprog-test
