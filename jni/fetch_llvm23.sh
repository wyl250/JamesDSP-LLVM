#!/usr/bin/env bash
set -euo pipefail

# Use the release archive so rebuilding does not depend on a rolling apt snapshot.
build=${LLVM_BUILD_ROOT:-"$HOME/build/jdsp-llvm23"}
archive=llvm-project-23.1.8.src.tar.xz
digest=3c29e3e3f31b01df916fabbbf3590bb1901e6e88f96daa1891f9722a33916433
mkdir -p "$build/source"
cd "$build"
curl -fL --retry 4 -C - "https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.8/$archive" -o "$archive"
echo "$digest  $archive" | sha256sum -c -
tar -xJf "$archive" -C source --strip-components=1 --wildcards \
    --exclude="*/llvm/test/*" --exclude="*/llvm/unittests/*" --exclude="*/llvm/docs/*" \
    --exclude="*/libc/test/*" "*/llvm/*" "*/cmake/*" "*/third-party/*" "*/libc/*"
