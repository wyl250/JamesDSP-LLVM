#!/usr/bin/env python3
"""Install the real ZIP under both simulated audio factories, without a device."""
from pathlib import Path
import shutil
import sys
from zipfile import ZipFile

from test_install import APK, EFFECT, LLVM, XML, InstallTest, put


def trial(path, backend):
    t = InstallTest()
    t.setUp()
    try:
        shutil.copyfile(path, t.zip)
        config = "vendor/etc/audio/sku_demo/audio_effects.xml"
        put(t.root / config, XML)
        t.install(backend, real=True)
        t.check_xml(t.stage / "system" / config, backend)
        t.activate()
        t.run_hook()
        t.run_hook()
        t.assertEqual(len(t.pm_changes()), 1)
        with ZipFile(path) as z:
            t.assertTrue(t.app.read_bytes() == z.read(f"common/files/{APK}"))
        t.run_hook("uninstall.sh")
        t.assertTrue(t.app.exists())
        print(backend, "installation verified")
    finally:
        t.doCleanups()


if __name__ == "__main__":
    InstallTest.setUpClass()
    archive = Path(sys.argv[1])
    for hal in ("aidl", "hidl"):
        trial(archive, hal)
