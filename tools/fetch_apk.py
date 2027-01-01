#!/usr/bin/env python3
"""Fetch the signed JamesDSP root manager pinned in MANAGER.md."""
import argparse
import hashlib
from http.client import HTTPException
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import urlopen

URL = (
    "https://nightly.timschneeberger.me/jamesdsp-rootfull/"
    "JamesDSP-v1.6.14-51-root-full-universal-release-signed.apk"
)
SHA256 = "52d41c310dafe82709221afa4f8ea85a82ca37de97eaeca5af51b92f4e5ac6dc"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, metavar="OUTPUT.apk")
    parser.add_argument("--source", type=Path, help="use a local copy of the pinned APK")
    args = parser.parse_args()

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.output.parent) as directory:
        apk = Path(directory) / "manager.apk"
        digest = hashlib.sha256()
        source = args.source.open("rb") if args.source else urlopen(URL, timeout=60)
        with source, apk.open("wb") as out:
            while chunk := source.read(1024 * 1024):
                digest.update(chunk)
                out.write(chunk)
        if digest.hexdigest() != SHA256:
            parser.error(f"APK SHA-256 mismatch (got {digest.hexdigest()}, expected {SHA256})")
        apk.replace(args.output)
    print(SHA256, args.output)


if __name__ == "__main__":
    try:
        main()
    except (OSError, HTTPException) as exc:
        raise SystemExit(f"Cannot fetch APK: {exc}") from exc
