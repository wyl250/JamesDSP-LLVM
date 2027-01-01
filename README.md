# JamesDSP LLVM

Run LiveProg scripts in JamesDSP with lower CPU usage using LLVM JIT compilation.

## Features

In LiveProg playback tests, JamesDSP LLVM used as little as **one quarter of the CPU time** of the original JamesDSP.

## Installation

> [!NOTE]
> Recommended for ARM64 devices running Android 15 or later with a 64-bit AIDL V2 or HIDL audio service. For other devices, [build from source](BUILD.md).

1. Download the arm64 module ZIP from [Releases](https://github.com/wyl250/JamesDSP-LLVM/releases).
2. Install it in KernelSU Manager with a mounting provider such as meta-overlayfs enabled.
3. Reboot, open JamesDSP and enable LiveProg.

The ZIP includes the [JamesDSP app](MANAGER.md). Upgrading keeps your existing app and presets.

## Known limitations

- Loading a complex script for the first time can take several seconds. Changing its parameters may trigger recompilation.
- Persistent caching requires a writable private cache directory for the audio HAL.
- Fast floating-point optimizations may introduce minor numerical differences.

## Building

See [BUILD.md](BUILD.md) for local builds and GitHub Actions.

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
