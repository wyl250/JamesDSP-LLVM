#!/usr/bin/env python3
"""Export an arm64 Android 15 build SDK from an existing Soong build.

    NDK_ROOT=... python3 tools/android_sysroot.py "$AOSP" "$SDK" --archive dist/android-sdk.tar.xz

Requires the sdk_phone64_arm64 vendor targets built from jni/stage_aosp.sh
with the aidl_v2 adapter. Only this export step uses an Android checkout.
"""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile


CLANG = "prebuilts/clang/host/linux-x86/clang-r536225"
MODULE = "vendor/jdsp_eel_jit23"
TARGETS = (
    "libjamesdspimpl_eel_jit23", "libjamesdsp_eel_jit23",
    "libjdsp_eel_jit23_conversion_v3", "libjamesdspaidl_eel_jit23_v2",
)
AIDL = (
    "android.hardware.audio.effect-V2-ndk", "android.hardware.audio.common-V3-ndk",
    "android.media.audio.common.types-V3-ndk", "android.hardware.common-V2-ndk",
    "android.hardware.common.fmq-V1-ndk",
)
PLATFORM = ("libc++", "libaudioaidlcommon", "libaudioutils", "libbase", "libcutils", "libfmq", "libutils")
PROJECTS = (
    "frameworks/av", "frameworks/native", "hardware/interfaces", "hardware/libhardware",
    "system/core/libcutils", "system/core/libsystem", "system/core/libutils",
    "system/hardware/interfaces", "system/libbase", "system/libfmq", "system/logging/liblog",
    "system/media", CLANG,
)


def headers(top):
    # Query a private copy. Ninja may repair a truncated database even for -t deps.
    objects = []
    for target in TARGETS:
        root = top / "out/soong/.intermediates" / MODULE / target
        matches = sorted(root.glob(f"android_vendor_arm64_armv8-a_*/obj/{MODULE}/**/*.o"))
        if not matches:
            raise SystemExit(f"Missing arm64 object files for {target}")
        objects.extend(path.relative_to(top) for path in matches)
    with tempfile.TemporaryDirectory() as tmp:
        shutil.copyfile(top / "out/.ninja_deps", Path(tmp) / ".ninja_deps")
        (Path(tmp) / "build.ninja").write_text("\n")
        deps = subprocess.check_output(
            [top / "prebuilts/build-tools/linux-x86/bin/ninja", "-t", "deps", *objects],
            cwd=tmp, text=True,
        )
    if deps.count(": #deps ") != len(objects):
        raise SystemExit("Missing Ninja dependency records for the arm64 targets")

    for line in sorted(set(deps.splitlines())):
        if not line.startswith("    ") or not line.endswith(".h"):
            continue
        path = line.strip()
        if path.startswith("out/soong/.intermediates/"):
            if not any(f"/{lib}-source/gen/include/aidl/" in path for lib in AIDL):
                continue
        elif not any(path.startswith(p + "/") for p in PROJECTS if p != CLANG):
            continue
        if ".." in Path(path).parts or not (top / path).resolve().is_relative_to(top):
            raise SystemExit(f"Unexpected dependency path {path}")
        _, name = re.split(r"/(?:include(?:_\w+)?|base)/", path, maxsplit=1)
        yield path, name


def export(top, sdk, ndk):
    inc = sdk / "include"
    lib = sdk / "lib"
    lib.mkdir(parents=True)
    sources = []
    for source, name in headers(top):
        dest = inc / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.exists():
            raise SystemExit(f"Conflicting SDK headers for {name}")
        shutil.copyfile(top / source, dest)
        sources.append(f"include/{name} <- {source}")

    # LLVM itself needs more of libc++ than the two adapters. Use Android ABI
    # configuration in place of the host __config_site symlink.
    clang = top / CLANG
    cxx = inc / "c++/v1"
    shutil.copytree(clang / "include/c++/v1", cxx, ignore=shutil.ignore_patterns("__config_site"))
    shutil.copyfile(clang / "android_libc++/platform/aarch64/include/c++/v1/__config_site",
                    cxx / "__config_site")
    sources.append(f"include/c++/v1 <- {CLANG}/include/c++/v1")
    sources.append(f"include/c++/v1/__config_site <- {CLANG}/android_libc++/platform/aarch64/include/c++/v1/__config_site")

    # Only a symbol table and SONAME are needed by lld. libc, libm, libdl,
    # liblog and libbinder_ndk already have public NDK stubs.
    ifs = ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ifs"
    vendor = top / "out/target/product/emu64a/vendor/lib64"
    for name in AIDL + PLATFORM:
        soname = name + ".so"
        subprocess.run([ifs, "--strip-needed", "--strip-undefined", vendor / soname,
                        f"--output-elf={lib / soname}"], check=True)
        sources.append(f"lib/{soname} <- llvm-ifs {vendor.relative_to(top) / soname}")

    notices = {}
    for project in PROJECTS:
        notice = top / project / "NOTICE"
        if project in ("system/core/libsystem", "system/libfmq"):
            notice = top / "build/soong/licenses/LICENSE"
        notices.setdefault(notice.read_text(), []).append(project)
    with (sdk / "NOTICE").open("w") as output:
        print("Android arm64 SDK inputs", "", *sources, "", sep="\n", file=output)
        for text, projects in notices.items():
            print(*projects, "", text, sep="\n", file=output)

    files = sorted(path for path in sdk.rglob("*") if path.is_file())
    with (sdk / "SHA256SUMS").open("w") as sums:
        for path in files:
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            print(f"{digest}  {path.relative_to(sdk)}", file=sums)
            path.chmod(0o444)
    (sdk / "SHA256SUMS").chmod(0o444)


def archive(sdk, output):
    output.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(output, "x:xz") as tar:
        for path in sorted(sdk.rglob("*")):
            if path.is_file():
                info = tarfile.TarInfo(path.relative_to(sdk).as_posix())
                info.size = path.stat().st_size
                info.mode = 0o444
                with path.open("rb") as f:
                    tar.addfile(info, f)
    print(hashlib.sha256(output.read_bytes()).hexdigest(), output.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("aosp", type=Path)
    parser.add_argument("sdk", type=Path, help="new SDK directory outside the checkout")
    parser.add_argument("--archive", type=Path, help="also create a deterministic .tar.xz")
    args = parser.parse_args()
    top = args.aosp.resolve()
    if args.sdk.resolve().is_relative_to(top) or (args.archive and args.archive.resolve().is_relative_to(top)):
        parser.error("choose output paths outside the Android checkout")
    if args.archive and args.archive.resolve().is_relative_to(args.sdk.resolve()):
        parser.error("choose an archive path outside the SDK")
    if not os.environ.get("NDK_ROOT"):
        parser.error("set NDK_ROOT to the Linux Android NDK r27c directory")
    args.sdk.mkdir(parents=True)
    export(top, args.sdk, Path(os.environ["NDK_ROOT"]))
    if args.archive:
        archive(args.sdk, args.archive)
