#!/usr/bin/env bash
# Build both arm64 effect libraries on Linux using the SDK from android_sysroot.py.
set -euo pipefail

if [[ $# != 2 ]]; then
    echo "Usage: NDK_ROOT=... [LLVM_DIR=...] bash tools/build_effects.sh SDK_DIR OUTPUT_DIR" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
src=$root/jni/jamesdsp
v2=$root/aidl_v2
sdk=$(realpath "$1")
llvm=$(realpath "${LLVM_DIR:-$src/prebuilt/llvm23/arm64-v8a}")
bin=$(realpath "${NDK_ROOT:?set NDK_ROOT to the Linux Android NDK r27c directory}/toolchains/llvm/prebuilt/linux-x86_64/bin")
jobs=${JOBS:-4}
(cd "$sdk" && sha256sum --quiet -c SHA256SUMS)
mkdir -p "$2"
out=$(realpath "$2")
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"

# Keep the common engine list in Android.bp. Build it once for both HALs.
mapfile -t engine < <(awk -F'"' '
    /name: "jdspCommonFile_eel_jit23"/ { group = 1 }
    group && /]/ { exit }
    group && $2 ~ /[.]c$/ { print $2 }
' "$src/Android.bp")
((${#engine[@]})) || { echo "Missing DSP filegroup in Android.bp" >&2; exit 1; }

target=(--target=aarch64-linux-android35 -flto=thin)
common=("${target[@]}" -c -fPIC -ffunction-sections -fdata-sections -fno-strict-aliasing
    -fstack-protector-strong -ftrivial-auto-var-init=zero -D_FORTIFY_SOURCE=2
    -DANDROID -DNDEBUG -D__ANDROID_VENDOR__ -D__ANDROID_VNDK__ -D__ANDROID_VENDOR_API__=202504
    -D__BIONIC_NO_PAGE_SIZE_MACRO -D__compiler_offsetof=__builtin_offsetof
    -DAOSP_SOONG_BUILD -DJAMESDSP_REFERENCE_IMPL -I"$src" -isystem "$sdk/include"
    "-ffile-prefix-map=$root=." "-ffile-prefix-map=$sdk=android-sdk" "-ffile-prefix-map=$llvm=llvm23")
opt=(-O3 -ffast-math)
cxx=(-nostdinc++ -isystem "$sdk/include/c++/v1" -fno-exceptions -fno-rtti -fvisibility-inlines-hidden)
mkdir engine aidl
(
    cd engine
    printf '%s\0' "${engine[@]/#/$src/}" | xargs -0 -n1 -P "$jobs" "$bin/clang" "${common[@]}" \
        "${opt[@]}" -std=gnu17 -Wno-deprecated-non-prototype
    "$bin/clang++" "${common[@]}" "${cxx[@]}" "${opt[@]}" -std=c++17 -I"$llvm" \
        -isystem "$llvm/include" "$src/jdsp/Effects/eel2/llvm/backend.cpp"
)
"$bin/clang" "${common[@]}" "${opt[@]}" -std=gnu17 -DBACKEND_NDK -fvisibility=hidden "$src/jamesdsp.c"
(
    cd aidl
    flags=("${common[@]}" "${cxx[@]}" -DBACKEND_NDK -I"$v2/include" -I"$v2/conversion/include")
    printf '%s\0' "$src/jamesdsp_aidl.cpp" "$v2"/Effect*.cpp |
        xargs -0 -n1 -P "$jobs" "$bin/clang++" "${flags[@]}" "${opt[@]}" -std=c++20
    # AOSP MediaDefs.cpp supplies the MIME constants used by AudioConfig conversion.
    printf '%s\0' "$v2"/conversion/*.cpp "$root/tools/android/MediaDefs.cpp" |
        xargs -0 -n1 -P "$jobs" "$bin/clang++" "${flags[@]}" -O2 -std=gnu++20 -DJDSP_AIDL_COMMON_V3
)

link_effect() {
    local name=$1
    shift
    "$bin/clang++" "${target[@]}" -shared -nostdlib++ -s -Wl,-soname,"$name" \
        -Wl,--no-undefined,--gc-sections,--icf=safe,-z,relro,-z,now,-z,max-page-size=16384 \
        engine/*.o "$llvm/libLLVM-23.so" -llog "$@" "$sdk/lib/libc++.so" -lc -lm -ldl -o "$name"
}

link_effect libjamesdsp_eel_jit23.so jamesdsp.o
link_effect libjamesdspaidl_eel_jit23_v2.so aidl/*.o "$sdk"/lib/android.*.so \
    "$sdk"/lib/lib{audioaidlcommon,audioutils,base}.so -lbinder_ndk "$sdk"/lib/lib{cutils,fmq,utils}.so
install -m 0644 libjamesdsp*.so "$out/"
