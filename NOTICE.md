# Sources and notices

- The native engine in `jni/` derives from [JamesDSPManager by james34602](https://github.com/james34602/JamesDSPManager) via the [AIDL implementation by anonymix007](https://github.com/anonymix007/JamesDSPManager/tree/df9c7e83eb09b4c7b307db5fa106693c83aee396/Main/libjamesdsp/jni). See [the original license](LICENSE).
- This distribution modifies the EEL compiler, built-in function registration, FFT table linkage, LiveProg lifecycle, diagnostics and Android build. It includes an LLVM backend and test harness. The engine revision used for the first binary release was `e3d522883f3868c74b92a9a3f23b965009c0d379`.
- The module scripts and artwork in `module/` derive from [ShadoV90/JamesDSPManager, tests](https://github.com/ShadoV90/JamesDSPManager/tree/dc2b25104e869d37d5529cb3fc18573d22de376a). Credits include james34602, Zackptg5, ahrion, anonymix007 and ShadoV90. The installer and mount scripts were adapted for the arm64 module.
- The audio adapter and conversion sources under `aidl_v2/` include modified [Android Open Source Project](https://source.android.com/) code. See [Apache License 2.0](LICENSES/Apache-2.0.txt).
- The release includes an arm64 build of LLVM 23.1.8. See [Apache License 2.0 with LLVM Exceptions](LICENSES/LLVM.txt) and the [pinned source download and digest](jni/fetch_llvm23.sh).
- WDL/EEL2, dr_libs, stb, libsamplerate and other embedded libraries retain their source notices. The HPA library by Ivano Primi and Daniel A. Atkinson is covered by [LGPL 2.1 or later](LICENSES/LGPL-2.1.txt). Its manual includes its own terms.

- [Manager source and redistribution details](MANAGER.md) cover the separately signed APK.
- [Android platform SDK sources](tools/android/SOURCES.md) identify the headers and link stubs. The SDK includes a NOTICE file.

Upstream authors retain their respective copyrights. This is an independent distribution.
