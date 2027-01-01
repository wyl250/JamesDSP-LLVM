# JamesDSP LLVM

An experimental JamesDSP audio processing engine with a native LLVM JIT compiler for EEL2 and LiveProg.

This project replaces the original EEL bytecode execution backend with LLVM-generated native machine code while retaining the original EEL parser, optimizer, runtime environment and DSP functionality.

## Features

Up to **4× more CPU-efficient** than the original JamesDSP in LiveProg playback tests, using approximately one quarter of the CPU time.

## Installation

> [!NOTE]
> The prebuilt module is currently recommended only for ARM64 devices running Android 15 or later. For other devices, please build from source.

1. Download the arm64 module ZIP from [Releases](https://github.com/wyl250/JamesDSP-LLVM/releases).
2. Install it through KernelSU Manager with a system mounting provider such as meta-overlayfs.
3. Reboot. The module keeps an existing JamesDSP app or installs the bundled [signed manager](MANAGER.md) for the primary user if needed.
4. Open JamesDSP Manager and enable LiveProg.

The same ZIP supports fresh installs and upgrades on compatible 64-bit AIDL V2 and legacy HIDL audio services. HIDL has passed build and installer tests but still needs hardware testing.

## Known limitations

- Initial compilation of complex scripts may take several seconds.
- Changing script parameters through the existing JamesDSP application may trigger recompilation.
- Persistent caching requires a writable private cache directory for the audio HAL.
- Aggressive floating-point optimizations may introduce minor numerical differences.
- The original bytecode interpreter is not included as a fallback.
- Device compatibility testing is currently limited.

## Building

The build environment requires an AOSP source tree, Android NDK, Clang/LLVM 23, CMake and Ninja.

Build instructions are available in [BUILD.md](BUILD.md).

## Credits

- [james34602](https://github.com/james34602/JamesDSPManager) — Original JamesDSP engine.
- [anonymix007](https://github.com/anonymix007/JamesDSPManager) — AIDL implementation.
- [ShadoV90](https://github.com/ShadoV90/JamesDSPManager) — JamesDSP module integration.
- [Cockos](https://www.cockos.com/wdl/) — WDL and EEL2.
- [LLVM Project](https://llvm.org/) — Compiler infrastructure.
- All original JamesDSP contributors and third-party library authors.

## License

The original JamesDSP source is distributed under the GNU General Public License v2. LLVM is distributed under the Apache License 2.0 with LLVM Exceptions.

Third-party components retain their respective licenses.

This project is an independent community modification of JamesDSP.
