#!/usr/bin/env bash
set -euo pipefail

# The signed apt.llvm.org Bookworm source matching the 23.1.8 host tools.
build=${LLVM_BUILD_ROOT:-"$HOME/build/jdsp-llvm23"}
archive='llvm-toolchain-23_23.1.8~++20261201073712+07d1eed783f3.orig.tar.xz'
digest=2a6c2fc6b5bf1b652af2a87c8845e8c48dd8af6bf67e768217bcc57ec15e6587
mkdir -p "$build/source"
cd "$build"
curl -fL --retry 4 -C - "https://apt.llvm.org/bookworm/pool/main/l/llvm-toolchain-23/$archive" -o src.tar.xz
echo "$digest  src.tar.xz" | sha256sum -c -
tar -xJf src.tar.xz -C source --strip-components=1 --wildcards \
    --exclude="*/llvm/test/*" --exclude="*/llvm/unittests/*" --exclude="*/llvm/docs/*" \
    --exclude="*/libc/test/*" "*/llvm/*" "*/cmake/*" "*/third-party/*" "*/libc/*"
