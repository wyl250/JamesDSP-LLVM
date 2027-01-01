#!/usr/bin/env bash
# Shared LLVM 23 host toolchain for EEL and LiveProg.
set -euo pipefail
llvm_bin=$(llvm-config-23 --bindir)
llvm_libs=($(llvm-config-23 --ldflags --libs --system-libs))

build_backend() (
    src=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../jamesdsp/jdsp/Effects/eel2" && pwd)
    out=${1:?Usage: build-backend.sh OUTPUT_DIR}
    bash "$src/llvm/build-bitcode.sh" "$out"
    "$llvm_bin/clang++" $(llvm-config-23 --cxxflags) -O1 -g -fno-rtti -fPIC \
        -I"$out" -c "$src/llvm/backend.cpp" -o "$out/backend.o"
)

if [[ ${BASH_SOURCE[0]} == "$0" ]]; then
    build_backend "$@"
fi
