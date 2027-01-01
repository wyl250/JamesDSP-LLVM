#!/usr/bin/env python3
"""Assemble one arm64 KernelSU ZIP for AIDL V2 and legacy audio effects."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import zipfile

from fetch_apk import SHA256

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "module"
SCRIPTS = ("module.prop", "customize.sh", "service.sh", "post-fs-data.sh",
           "boot-completed.sh", "uninstall.sh", "sepolicy.rule", "common/audio.awk",
           "JDSP_banner.png", "META-INF/com/google/android/update-binary",
           "META-INF/com/google/android/updater-script")


def elf(path, needed, exports=()):
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x02\x01" or data[16:20] != b"\x03\x00\xb7\x00":
        raise ValueError(f"Expected arm64 shared library: {path}")
    output = subprocess.check_output(["llvm-readelf-23", "-W", "-d", "-l", "--dyn-syms", path], text=True)
    deps = {line.split("[")[-1].rstrip("]") for line in output.splitlines() if "NEEDED" in line}
    if not set(needed) <= deps or "libc++_shared.so" in deps:
        raise ValueError(f"Unexpected runtime dependencies for {path}: {deps}")
    if "AELI" in exports and any(s.startswith("android.hardware.audio.effect-V") for s in deps):
        raise ValueError("Legacy library depends on an AIDL effect interface")
    defined = {line.split()[7].split("@")[0] for line in output.splitlines()
               if " GLOBAL " in line and " UND " not in line and len(line.split()) >= 8}
    if set(exports) - defined:
        raise ValueError(f"Missing entry points in {path}: {set(exports) - defined}")
    if any(int(line.split()[-1], 0) < 16384 for line in output.splitlines() if line.strip().startswith("LOAD ")):
        raise ValueError(f"Expected 16 KiB load segment alignment: {path}")
    return data


def symbols(path, mode):
    lines = subprocess.check_output(["llvm-nm-23", "-D", mode, "--just-symbol-name", path], text=True)
    return {s.partition("@")[0] for s in lines.splitlines()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, default=ROOT / "dist/native")
    parser.add_argument("--apk", type=Path, default=ROOT / "dist/JamesDSPManager.apk")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    apk = args.apk.read_bytes()
    if hashlib.sha256(apk).hexdigest() != SHA256:
        parser.error("Manager APK does not match the pinned release")
    version = dict(line.split("=", 1) for line in (MODULE / "module.prop").read_text().splitlines() if "=" in line)["version"]
    dest = args.output or ROOT / f"dist/JamesDSP-LLVM-{version}-arm64.zip"
    common = ["libLLVM-23.so", "libc++.so"]
    libs = {
        "libLLVM-23.so": elf(args.native / "libLLVM-23.so", ["libc++.so"]),
        "aidl/libjamesdsp.so": elf(args.native / "libjamesdspaidl_eel_jit23_v2.so",
            common + ["android.hardware.audio.effect-V2-ndk.so", "android.hardware.audio.common-V3-ndk.so",
                      "android.media.audio.common.types-V3-ndk.so"], ["createEffect", "queryEffect", "destroyEffect"]),
        "hidl/libjamesdsp.so": elf(args.native / "libjamesdsp_eel_jit23.so", common, ["AELI"]),
    }
    provided = symbols(args.native / "libLLVM-23.so", "--defined-only")
    for name in ("libjamesdspaidl_eel_jit23_v2.so", "libjamesdsp_eel_jit23.so"):
        imports = symbols(args.native / name, "--undefined-only")
        missing = {s for s in imports if "4llvm" in s or s.startswith("LLVMInitialize")} - provided
        if missing:
            parser.error(f"{name} requires missing LLVM symbols: {sorted(missing)}")
    payload = {name: (MODULE / name).read_bytes() for name in SCRIPTS}
    payload["common/files/JamesDSPManager.apk"] = apk
    payload.update({"common/files/arm64/" + name: lib for name, lib in libs.items()})
    for name in ["LICENSE", "NOTICE.md", "MANAGER.md"]:
        payload[name] = (ROOT / name).read_bytes()
    for file in sorted((ROOT / "LICENSES").glob("*.txt")):
        payload["LICENSES/" + file.name] = file.read_bytes()
    dest.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(dest, "x") as out:
        for name, data in payload.items():
            info = zipfile.ZipInfo(name)
            info.external_attr = (0o100755 if name.endswith((".sh", "update-binary")) else 0o100644) << 16
            method = zipfile.ZIP_STORED if name.endswith(".apk") else zipfile.ZIP_DEFLATED
            out.writestr(info, data, compress_type=method)
    print(hashlib.sha256(dest.read_bytes()).hexdigest(), dest)


if __name__ == "__main__":
    main()
