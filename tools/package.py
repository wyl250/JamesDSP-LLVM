#!/usr/bin/env python3
"""Pack the arm64 AIDL V2 update without pulling other ABIs or local build files into the ZIP."""
import argparse
import hashlib
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "module"
RUNTIME = ROOT / "jni/jamesdsp/prebuilt/llvm23/arm64-v8a/libLLVM-23.so"
INSTALL = (
    "module.prop", "customize.sh", "service.sh", "post-fs-data.sh", "aml.sh",
    "JDSP_banner.png", "META-INF/com/google/android/update-binary",
    "META-INF/com/google/android/updater-script",
)


def arm64(path, dependencies):
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x02\x01" or data[16:20] != b"\x03\x00\xb7\x00":
        raise ValueError(f"Expected an AArch64 shared object in {path}")
    if b"libc++_shared.so\0" in data or not all(d + b"\0" in data for d in dependencies):
        raise ValueError(f"Unexpected Android ABI or runtime in {path}")
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("effect", type=Path, help="Soong output for libjamesdspaidl_eel_jit23_v2")
    parser.add_argument("--runtime", type=Path, default=RUNTIME)
    parser.add_argument("--output", type=Path, default=ROOT / "dist" / "JamesDSP-LLVM-v0.1.0-AIDL-arm64.zip")
    args = parser.parse_args()
    runtime = arm64(args.runtime, [b"libLLVM-23.so", b"libc++.so"])
    effect = arm64(args.effect, [b"libLLVM-23.so", b"libc++.so",
                                b"android.hardware.audio.effect-V2-ndk.so",
                                b"android.media.audio.common.types-V3-ndk.so"])
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(args.output, "x", compression=zipfile.ZIP_DEFLATED) as out:
        for path in INSTALL:
            out.write(MODULE / path, path)
        out.writestr("system/vendor/lib64/soundfx/libjamesdsp.so", effect)
        out.writestr("system/vendor/lib64/libLLVM-23.so", runtime)
    print(hashlib.sha256(args.output.read_bytes()).hexdigest(), args.output)


if __name__ == "__main__":
    main()
