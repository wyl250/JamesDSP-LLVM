# Build and test the arm64 module

This branch builds one KernelSU ZIP for arm64 audio services. It contains two effect libraries, one platform LLVM 23 runtime and the [signed root manager](MANAGER.md). Only the effect matching the detected interface is installed. The original [v0.1.0 release](https://github.com/wyl250/JamesDSP-LLVM/releases/tag/v0.1.0) is an AIDL-only update.

## GitHub Actions

The [arm64 workflow](.github/workflows/arm64.yml) builds on a Linux runner. The module job downloads LLVM source and an unmodified, hash-pinned APK. It compiles the arm64 LLVM runtime, the EEL bitcode and both effects. It caches the target runtime and headers. EEL bitcode is regenerated even on cache hits. The test job runs interpreter comparisons, LiveProg and simulated installations. Check **both jobs** before using the `JamesDSP-LLVM-arm64` artifact. Extract the artifact and check `sha256sum -c SHA256SUMS` before selecting the inner module ZIP in KernelSU. The workflow never publishes a GitHub Release.

## Linux build without an Android source tree

Install Bash, Git, Python 3.10+, CMake, Ninja, rsync, curl, binutils, unzip, tar, xz, Android NDK r27c and LLVM 23 development tools. On an Ubuntu 24.04 runner [ci-llvm.sh](tools/ci-llvm.sh) installs the versioned LLVM packages. The [arm64 SDK](tools/android/SOURCES.md) contains platform headers, link-only stubs and notices. No effect or target LLVM binary is included in it.

Run from the root of the checkout in a fresh output directory.

```bash
export NDK_ROOT=/path/to/android-ndk-r27c
export JDSP_SYSROOT="$PWD/out/android-sdk" LLVM_DIR="$PWD/out/llvm"
export LLVM_BUILD_ROOT="$PWD/out/llvm-build" JOBS=4
mkdir -p "$JDSP_SYSROOT" dist/native
tar -xJf tools/android/arm64.tar.xz -C "$JDSP_SYSROOT"
(cd "$JDSP_SYSROOT" && sha256sum --quiet -c SHA256SUMS)
python3 tools/fetch_apk.py dist/JamesDSPManager.apk
bash jni/build_llvm23_platform.sh arm64-v8a
bash tools/build_effects.sh "$JDSP_SYSROOT" dist/native
cp "$LLVM_DIR/libLLVM-23.so" dist/native/
python3 tools/package.py
python3 -B tests/module/check_zip.py dist/*.zip
```

The first build fetches the [pinned LLVM 23.1.8 archive](jni/fetch_llvm23.sh) and verifies its SHA-256. For an offline build, set `LLVM_SRC` to the `llvm` subdirectory of the matching checkout and pass `--source /path/to/manager.apk` to the APK fetcher. The LLVM checkout needs its sibling `libc`, `cmake` and `third-party` directories. The packager will not overwrite an existing ZIP. Use `--output` to set another name.

## Host and installation tests

Run as an ordinary user on Linux with Landlock ABI 3 or later. Installation tests use a temporary root and mocked Android services. No device or root commands are required.

```bash
python3 -B tests/module/test_install.py
TEST_BUSYBOX=/path/to/busybox python3 -B tests/module/test_install.py
git clone https://github.com/anonymix007/JamesDSPManager.git ../jdsp-reference
git -C ../jdsp-reference switch --detach df9c7e83eb09b4c7b307db5fa106693c83aee396
bash jni/tests/eel/run.sh ../jdsp-reference
bash jni/tests/liveprog/run.sh
```

The tests exercise 200 registered names at compile time. Numerical tests cover a subset. Fast math permits either operand for NaNs and signed-zero ties in `min` and `max`. Assignment still checks the exact destination.

## Alternative AOSP build

Use an initialized AOSP environment with platform Clang `clang-r536225`, an arm64 vendor `libc++.so` and the frozen AIDL effect V2 and common V3 interfaces. Start in this repository.

```bash
unset JDSP_SYSROOT LLVM_DIR
export JDSP_ROOT="$PWD"
export NDK_ROOT=/path/to/android-ndk-r27c
cd /path/to/android
source build/envsetup.sh
lunch sdk_phone64_arm64-trunk_staging-userdebug
bash "$JDSP_ROOT/jni/build_llvm23_platform.sh" arm64-v8a
bash "$JDSP_ROOT/jni/stage_aosp.sh" "$JDSP_ROOT/aidl_v2"
m -j4 libjamesdspaidl_eel_jit23_v2 libjamesdsp_eel_jit23
cd "$JDSP_ROOT"
mkdir -p dist/native
cp "$ANDROID_PRODUCT_OUT/vendor/lib64/soundfx/"{libjamesdspaidl_eel_jit23_v2,libjamesdsp_eel_jit23}.so dist/native/
cp jni/jamesdsp/prebuilt/llvm23/arm64-v8a/libLLVM-23.so dist/native/
python3 tools/fetch_apk.py dist/JamesDSPManager.apk
python3 tools/package.py
```

## Candidate installation and recovery

- Use [KernelSU with a system mounting metamodule](https://kernelsu.org/guide/module.html), such as meta-overlayfs. A 64-bit ARM audio effect service and a compatible audio configuration are required. AIDL uses the V2 effect, audio common V3 and media audio types V3 NDK interfaces. The traditional HAL must expose an `IEffectsFactory` service.
- Keep a working module ZIP and a copy of your presets. Install the candidate in KernelSU Manager and reboot. The installer writes module-local copies of audio configuration files. It does not remove other effects. Check for conflicts with other audio overlays before enabling them together.
- The boot hook installs `james.dsp` for the primary user if absent, preserving an installed manager. If Android rejects installation, check `/data/adb/modules/ainur_jamesdsp/logs/manager.log`. The signed APK is available in the ZIP under `common/files/JamesDSPManager.apk`. Do not uninstall a differently signed app without backing up its data.
- The module includes a single `execmem` rule for `hal_audio_default`. The boot script provisions `/data/vendor/audio/jamesdsp-eel` privately for the HAL. Devices using a different SELinux domain or data label may need platform-specific policy. Leave SELinux enforcing. An unavailable cache disables disk reuse.
- To recover from audio problems, disable the module in KernelSU and reboot. Removing this module leaves the manager and user presets in place. The candidate still needs fresh-install and upgrade checks on actual AIDL and HIDL devices.
