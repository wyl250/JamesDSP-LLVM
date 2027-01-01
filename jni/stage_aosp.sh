#!/usr/bin/env bash
set -euo pipefail

# Usage after lunch: bash stage_aosp.sh [path/to/aidl_v2]
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/jamesdsp" && pwd)
dst="${ANDROID_BUILD_TOP:?source build/envsetup.sh and lunch first}/vendor/jdsp_eel_jit23"
mkdir -p "$dst"
rsync -rc --exclude=/prebuilt/llvm/ "$src/" "$dst/"

# An explicit adapter source enables an extra target only in the AOSP copy.
if [[ -z ${1:-} ]]; then
    exit 0
fi
mkdir -p "$dst/aidl_v2"
cp -R "$1/." "$dst/aidl_v2/"
cat >> "$dst/Android.bp" <<'BP'

cc_library_static {
    name: "libjdsp_eel_jit23_conversion_v3",
    vendor: true,
    srcs: [
        "aidl_v2/conversion/AidlConversionCppNdk.cpp",
        "aidl_v2/conversion/AidlConversionNdk.cpp",
    ],
    export_include_dirs: ["aidl_v2/conversion/include"],
    header_libs: [
        "libaudio_aidl_conversion_common_util_ndk",
        "libaudio_system_headers",
        "libhardware_headers",
        "libstagefright_foundation_headers",
    ],
    shared_libs: [
        "android.hardware.audio.common-V3-ndk",
        "android.media.audio.common.types-V3-ndk",
        "libbinder_ndk",
    ],
    static_libs: ["libaudioaidlcommon"],
    cflags: ["-DBACKEND_NDK", "-DJDSP_AIDL_COMMON_V3"],
}

cc_library_shared {
    name: "libjamesdspaidl_eel_jit23_v2",
    vendor: true,
    cpp_std: "c++20",
    local_include_dirs: ["aidl_v2/include"],
    relative_install_path: "soundfx",
    defaults: ["jdspEffectDefaults_eel_jit23"],
    srcs: [
        "jamesdsp_aidl.cpp",
        "aidl_v2/EffectContext.cpp",
        "aidl_v2/EffectThread.cpp",
        "aidl_v2/EffectImplV2.cpp",
    ],
    static_libs: [
        "libjdsp_eel_jit23_conversion_v3",
        "libstagefright_foundation",
    ],
    shared_libs: [
        "android.hardware.audio.effect-V2-ndk",
        "android.hardware.audio.common-V3-ndk",
        "android.media.audio.common.types-V3-ndk",
        "android.hardware.common-V2-ndk",
        "android.hardware.common.fmq-V1-ndk",
        "libaudioaidlcommon",
        "libaudioutils",
        "libbase",
        "libbinder_ndk",
        "libcutils",
        "libfmq",
        "libutils",
    ],
    header_libs: [
        "libaudioaidl_headers",
        "libaudio_system_headers",
        "libsystem_headers",
        "liberror_headers",
    ],
}
BP
