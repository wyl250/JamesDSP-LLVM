# Building JamesDSP LLVM

The release target is the arm64 AIDL V2 engine. The repository contains its native source, V2 adapter, host tests and KernelSU update scripts. The installed JamesDSP application supplies the user interface.

## Build environment

Use a Linux x86-64 host with Bash, Git, Python 3, CMake, Ninja, rsync, curl, tar, xz and binutils. Install Clang, LLVM, LLVM development headers and LLD 23 together. The release used the 23.1.8 build for Debian 12 from [apt.llvm.org](https://apt.llvm.org/). The scripts call versioned tools including `clang-23`, `clang++-23`, `llvm-config-23`, `llvm-link-23`, `opt-23` and `llc-23`.

The Android build also needs an AOSP checkout with `aidlaudioeffectservice_defaults`, platform Clang `clang-r536225`, the frozen audio effect V2 and common V3 NDK interfaces, and Android NDK r27c (27.2.12479018). The tested Soong configuration was `sdk_phone64_arm64-trunk_staging-userdebug`, build ID `BP1A.250505.005`. Use a working tree with the vendor platform `libc++.so` already built.

## Host tests

Run these commands from the root of this repository. The first checkout supplies the unmodified interpreter used by the comparison tests.

```bash
git clone https://github.com/anonymix007/JamesDSPManager.git ../jdsp-reference
git -C ../jdsp-reference switch --detach df9c7e83eb09b4c7b307db5fa106693c83aee396
bash jni/tests/eel/run.sh ../jdsp-reference
bash jni/tests/liveprog/run.sh
```

The first command group compares two runners and checks object reuse across processes. The tests exercise 200 registered names at compile time. Numerical fixtures cover a subset. Fast math permits either operand for NaNs and signed-zero ties in `min` and `max`. Assignment through an lvalue still checks the exact destination.

## Android arm64

Set `AOSP` and `NDK_ROOT` to your local directories. Run the following in one Bash session, starting in this repository.

```bash
export AOSP=/path/to/android
export NDK_ROOT=/path/to/android-ndk-r27c
export JDSP_ROOT="$PWD"
cd "$AOSP"
source build/envsetup.sh
lunch sdk_phone64_arm64-trunk_staging-userdebug
export PRODUCT_OUT="$ANDROID_PRODUCT_OUT"
JOBS=6 bash "$JDSP_ROOT/jni/build_llvm23_platform.sh" arm64-v8a
bash "$JDSP_ROOT/jni/stage_aosp.sh" "$JDSP_ROOT/aidl_v2"
m -j4 libjamesdspaidl_eel_jit23_v2
```

The first build downloads the [LLVM source snapshot](jni/fetch_llvm23.sh), checks its SHA-256 digest and builds the target runtime. Set `LLVM_BUILD_ROOT` to change the build cache directory or `LLVM_SRC` to an existing matching LLVM source directory. The source tree must include the adjacent `libc`, `cmake` and `third-party` directories. Set `PLATFORM_LIBCXX` if the platform library lives outside `$PRODUCT_OUT/vendor/lib64/`.

The staging script writes to `$ANDROID_BUILD_TOP/vendor/jdsp_eel_jit23/`. Supplying `aidl_v2` enables the extra V2 target in that staging directory. The platform-default target is separate. When changing C built-ins, rerun the runtime build to regenerate the embedded bitcode, then stage and build again.

## Package the update

```bash
cd "$JDSP_ROOT"
python3 tools/package.py "$PRODUCT_OUT/vendor/lib64/soundfx/libjamesdspaidl_eel_jit23_v2.so"
```

The packager reads the matching `libLLVM-23.so` from `jni/jamesdsp/prebuilt/llvm23/arm64-v8a/`. The output is `dist/JamesDSP-LLVM-v0.1.0-AIDL-arm64.zip`. Use `--output` to choose a fresh name. Compression and timestamps can change the ZIP digest across builds.

## Deployment notes

The ZIP upgrades an existing `ainur_jamesdsp` AIDL module through KernelSU. It expects `android.hardware.audio.effect-V2-ndk.so`, `android.hardware.audio.common-V3-ndk.so` and `android.media.audio.common.types-V3-ndk.so` on the device. Android version alone does not establish HAL compatibility.

The installer retains the existing module policy and audio configuration. The audio HAL must already be permitted to allocate executable memory for JIT code. The tested installation used SELinux enforcing with this permission present. Keep the previous working module ZIP for recovery.

The audio HAL tries to create `/data/vendor/audio/jamesdsp-eel` with mode `0700`. Persistent caching requires a private directory owned and writable by the HAL user with an appropriate device-specific SELinux label. The test device had this directory provisioned separately. If the directory is unavailable, JIT compilation can still run without persistent caching.

The GitHub release tag identifies this public source distribution. The module retains its tested internal version `v6.5-llvm23-arm64-e3d5228` and version code `108`.
