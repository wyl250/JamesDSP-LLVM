# JamesDSP manager for rooted Android devices

This module bundles Tim Schneeberger’s (ThePBone) unmodified [JamesDSP 1.6.14 APK](https://nightly.timschneeberger.me/jamesdsp-rootfull/JamesDSP-v1.6.14-51-root-full-universal-release-signed.apk), version code 51. The `rootFullRelease` variant installs as `james.dsp` and requires Android 8.0 (API 26) or later. The [upstream root build instructions](https://github.com/timschneeb/RootlessJamesDSP/blob/eff31a6da995d6b90463a87b2512dd955e3c66a6/BUILD_ROOT.md) point to this distribution server. The `rootless` variant has a separate application ID.

The module targets arm64. The signed universal APK includes arm64-v8a, armeabi-v7a, x86 and x86_64. Removing ABIs would invalidate the signature. Keep any existing `james.dsp` installation when upgrading the module. Android requires a compatible signer for an in-place app update.

## Get and verify the signed APK

From the module source directory, run one of the following commands. Both require the same SHA-256 digest.

```sh
python3 tools/fetch_apk.py dist/JamesDSPManager.apk
python3 tools/fetch_apk.py dist/JamesDSPManager.apk --source /path/to/manager.apk
```

- APK SHA-256 `52d41c310dafe82709221afa4f8ea85a82ca37de97eaeca5af51b92f4e5ac6dc`
- Signer certificate SHA-256 `45af95004f7305b80b7f6da2ed1cba6df7bb262056eac99fdd93cadec00236ef`

Run `apksigner verify --verbose --print-certs dist/JamesDSPManager.apk` to check the v2 and v3 signatures and compare the certificate digest. The signer matches the ThePBone APK in [JamesDSP v6.0](https://github.com/james34602/JamesDSPManager/releases/tag/28Nov2023).

## Corresponding source and licenses

- [Manager source](https://github.com/timschneeb/RootlessJamesDSP/tree/eff31a6da995d6b90463a87b2512dd955e3c66a6) at the revision recorded in the APK’s `META-INF/version-control-info.textproto`. The upstream project is named RootlessJamesDSP and builds both variants. See the [GNU GPL v3](LICENSES/manager-GPL-3.0.txt).
- [JamesDSP native submodule](https://github.com/timschneeb/JamesDSPManager/tree/1b9f89dbd4b332a07724beb41d58bc2ffcb05395/Main) by James Fung and contributors, pinned by the manager source. Its [GNU GPL v2](https://github.com/timschneeb/JamesDSPManager/blob/1b9f89dbd4b332a07724beb41d58bc2ffcb05395/Main/LICENSE) matches the module’s [license text](LICENSE).
- The [full build](https://github.com/timschneeb/RootlessJamesDSP/blob/eff31a6da995d6b90463a87b2512dd955e3c66a6/app/build.gradle.kts) includes Firebase Analytics and Crashlytics. Third-party components retain their respective terms.

To build the same variant, use JDK 17, Android SDK 35, the Android NDK and CMake 3.22.1. See the [upstream build workflow](https://github.com/timschneeb/RootlessJamesDSP/blob/eff31a6da995d6b90463a87b2512dd955e3c66a6/.github/workflows/build.yml).

```sh
git clone https://github.com/timschneeb/RootlessJamesDSP.git manager-source
cd manager-source
git checkout --detach eff31a6da995d6b90463a87b2512dd955e3c66a6
git submodule update --init --recursive
./gradlew :app:assembleRootFullRelease
```

The author signs the release separately. A local build will have a different digest. When redistributing the binary, keep the license texts and provide equivalent access to the corresponding sources alongside the download.
