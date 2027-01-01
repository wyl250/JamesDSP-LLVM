#!/usr/bin/env bash
set -euo pipefail

JNI_ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
LLVM_BUILD_ROOT=${LLVM_BUILD_ROOT:-"$HOME/build/jdsp-llvm23"}
LLVM_SRC=${LLVM_SRC:-"$LLVM_BUILD_ROOT/source/llvm"}
AOSP_TOP=${ANDROID_BUILD_TOP:-${AOSP_TOP:-}}
NDK_ROOT=${NDK_ROOT:-"$HOME/Android/Sdk/ndk/27.2.12479018"}
LLVM_TABLEGEN=${LLVM_TABLEGEN:-$(llvm-config-23 --bindir)/llvm-tblgen}
JOBS=${JOBS:-6}
ABI=${1:-}

if [[ -z "$ABI" ]]; then
    echo "Usage: bash $0 <arm64-v8a|x86_64>" >&2
    exit 2
fi
if [[ ! -f "$LLVM_SRC/CMakeLists.txt" ]]; then
    LLVM_BUILD_ROOT="$LLVM_BUILD_ROOT" bash "$JNI_ROOT/fetch_llvm23.sh"
fi

if [[ -n ${JDSP_SYSROOT:-} ]]; then
    cxx_headers="$JDSP_SYSROOT/include/c++/v1"
    PLATFORM_LIBCXX="$JDSP_SYSROOT/lib/libc++.so"
else
    cxx_headers="${AOSP_TOP:?Set ANDROID_BUILD_TOP or JDSP_SYSROOT}/prebuilts/clang/host/linux-x86/clang-r536225/include/c++/v1"
    PRODUCT_OUT=${PRODUCT_OUT:-${ANDROID_PRODUCT_OUT:-"$AOSP_TOP/out/target/product/${TARGET_PRODUCT:-}"}}
    PLATFORM_LIBCXX=${PLATFORM_LIBCXX:-"$PRODUCT_OUT/vendor/lib64/libc++.so"}
fi
if [[ ! -d "$cxx_headers" || ! -f "$PLATFORM_LIBCXX" ]]; then
    echo "Missing Android platform libc++ headers or library" >&2
    exit 2
fi

case "$ABI" in
    arm64-v8a)
        target=AArch64
        triple=aarch64-linux-android26
        target_components="aarch64codegen;aarch64desc;aarch64info"
        ;;
    x86_64)
        target=X86
        triple=x86_64-linux-android26
        target_components="x86codegen;x86desc;x86info;x86asmparser"
        ;;
    *)
        echo "Unsupported ABI: $ABI" >&2
        exit 2
        ;;
esac

build_root="$LLVM_BUILD_ROOT/$ABI"
prebuilt_dir=${LLVM_DIR:-"$JNI_ROOT/jamesdsp/prebuilt/llvm23/$ABI"}
output="$prebuilt_dir/libLLVM-23.so"
platform_lib_dir=$(dirname -- "$PLATFORM_LIBCXX")
components="passes;linker;bitreader;bitwriter;mcjit;executionengine;support;nativecodegen;$target_components"

cmake_args=(
    -G Ninja
    "-DCMAKE_PROJECT_LLVM_INCLUDE=$JNI_ROOT/llvm23-soname.cmake"
    -S "$LLVM_SRC"
    -B "$build_root"
    -DCMAKE_TOOLCHAIN_FILE="$NDK_ROOT/build/cmake/android.toolchain.cmake"
    -DANDROID_ABI="$ABI"
    -DANDROID_PLATFORM=android-26
    -DANDROID_STL=none
    -DCMAKE_C_COMPILER="$NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
    -DCMAKE_CXX_COMPILER="$NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++"
    -DCMAKE_C_COMPILER_TARGET="$triple"
    -DCMAKE_CXX_COMPILER_TARGET="$triple"
    "-DCMAKE_CXX_FLAGS=-nostdinc++ -isystem $cxx_headers"
    "-DCMAKE_CXX_STANDARD_LIBRARIES=-L$platform_lib_dir -Wl,-rpath-link,$platform_lib_dir -lc++"
    "-DCMAKE_EXE_LINKER_FLAGS=-L$platform_lib_dir -Wl,-rpath-link,$platform_lib_dir"
    "-DCMAKE_SHARED_LINKER_FLAGS=-L$platform_lib_dir -Wl,-rpath-link,$platform_lib_dir -Wl,-z,max-page-size=16384"
    -DCMAKE_BUILD_TYPE=MinSizeRel
    "-DLLVM_TABLEGEN=$LLVM_TABLEGEN"
    "-DLLVM_TABLEGEN_EXE=$LLVM_TABLEGEN"
    "-DLLVM_TARGETS_TO_BUILD=$target"
    "-DLLVM_HOST_TRIPLE=$triple"
    "-DLLVM_DEFAULT_TARGET_TRIPLE=$triple"
    -DLLVM_ENABLE_ASSERTIONS=OFF
    -DLLVM_ENABLE_RTTI=OFF
    -DLLVM_ENABLE_EH=OFF
    -DLLVM_ENABLE_PIC=ON
    -DLLVM_ENABLE_ZSTD=OFF
    -DLLVM_ENABLE_ZLIB=OFF
    -DLLVM_ENABLE_LIBXML2=OFF
    -DLLVM_ENABLE_LIBEDIT=OFF
    -DLLVM_ENABLE_FFI=OFF
    -DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=OFF
    -DLLVM_BUILD_TOOLS=OFF
    -DLLVM_INCLUDE_TOOLS=ON
    -DLLVM_INCLUDE_UTILS=OFF
    -DLLVM_INCLUDE_TESTS=OFF
    -DLLVM_BUILD_EXAMPLES=OFF
    -DLLVM_INCLUDE_EXAMPLES=OFF
    -DLLVM_INCLUDE_BENCHMARKS=OFF
    -DLLVM_INCLUDE_DOCS=OFF
    -DLLVM_ENABLE_BINDINGS=OFF
    -DLLVM_INCLUDE_RUNTIMES=OFF
    -DLLVM_BUILD_LLVM_DYLIB=ON
    -DLLVM_LINK_LLVM_DYLIB=ON
    "-DLLVM_DYLIB_COMPONENTS=$components"
)

cmake "${cmake_args[@]}"
cmake --build "$build_root" --target LLVM llvm-headers -j"$JOBS"
cmake --install "$build_root" --component llvm-headers --prefix "$build_root/export"
mkdir -p "$prebuilt_dir/include"
rsync -rt "$build_root/export/include/" "$prebuilt_dir/include/"

tmp="$build_root/lib/libLLVM-23.stripped.so"
"$NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded -o "$tmp" "$build_root/lib/libLLVM-23.so"
if readelf -d "$tmp" | grep -q "libc++_shared.so"; then
    echo "LLVM unexpectedly depends on libc++_shared.so" >&2
    exit 1
fi
cp "$tmp" "$output"
sysroot="$NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/sysroot"
bash "$JNI_ROOT/jamesdsp/jdsp/Effects/eel2/llvm/build-bitcode.sh" "$prebuilt_dir" \
    --target="$triple" --sysroot="$sysroot" -DAOSP_SOONG_BUILD -DJAMESDSP_REFERENCE_IMPL
echo "Built $output and $prebuilt_dir/eel-builtins.h for $triple with platform libc++.so"
