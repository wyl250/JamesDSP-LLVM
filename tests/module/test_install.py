#!/usr/bin/env python3
"""Run as a regular user on Linux/WSL: python3 -B tests/module/test_install.py.

Requires sh, unzip, standard Linux utilities and Landlock ABI 3+. The ZIP
contains the real module scripts and distinct synthetic payloads, so these
tests need neither an Android build nor a device.
"""

from pathlib import Path
import shutil
import tempfile
import unittest
import xml.etree.ElementTree as ET
from zipfile import ZipFile

from sandbox import run_script


MODULE = Path(__file__).resolve().parents[2] / "module"
ID = "ainur_jamesdsp"
UUID = "f27317f4-c984-4de6-9a90-545759495bf2"
TYPE = "f98765f4-c321-5de6-9a45-123459495ab2"
EFFECT = "soundfx/libjamesdsp.so"
LLVM = "libLLVM-23.so"
APK = "JamesDSPManager.apk"
AIDL_LIBS = ("android.hardware.audio.effect-V2-ndk.so",
             "android.hardware.audio.common-V3-ndk.so",
             "android.media.audio.common.types-V3-ndk.so")
PAYLOAD = {
    f"common/files/arm64/{hal}/libjamesdsp.so": hal for hal in ("aidl", "hidl")
}
PAYLOAD[f"common/files/arm64/{LLVM}"] = "runtime"
PAYLOAD[f"common/files/{APK}"] = "manager"

KSU = """
ui_print() { echo "$*"; }
abort() { echo "ABORT: $*" >&2; exit 42; }
set_perm() { chmod "$4" "$1"; }
set_perm_recursive() { :; }
. "$MODPATH/customize.sh"
"""

XML = """<audio_effects_conf xmlns="http://schemas.android.com/audio/audio_effects_conf/v2_0" version="2.0">
    <libraries>
        <library name="stock" path="libstock.so"/>
    </libraries>
    <effects>
        <effect name="music" library="stock" uuid="01234567-89ab-cdef-0123-456789abcdef"/>
    </effects>
    <postprocess><stream type="music"><apply effect="music"/></stream></postprocess>
</audio_effects_conf>
"""
CONF = """libraries {
  stock {
    path /vendor/lib64/soundfx/libstock.so
  }
}
effects {
  music {
    library stock
    uuid 01234567-89ab-cdef-0123-456789abcdef
  }
}
"""


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(data)


def snapshot(directory):
    return {p.relative_to(directory): p.read_bytes()
            for p in directory.rglob("*") if p.is_file()}


class InstallTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scripts = {path.relative_to(MODULE).as_posix(): path.read_bytes()
                       for path in MODULE.rglob("*")
                       if path.is_file() and path.suffix not in (".so", ".apk")}

    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="jdsp-", dir="/tmp")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "root"
        self.modules = self.root / "data/adb/modules"
        self.live = self.modules / ID
        self.stage = self.root / "data/adb/modules_update" / ID
        self.mirror = self.modules / "meta-overlayfs/mnt" / ID / "vendor/lib64"
        self.app = self.root / "data/app/james.dsp/base.apk"
        self.zip = self.root / "module.zip"
        for directory in ("tmp", "vendor/etc", "system/etc", "odm/etc",
                          "vendor/lib64/soundfx", "data/vendor/audio", "data/adb/modules"):
            (self.root / directory).mkdir(parents=True)
        for path in ("data/data/james.dsp/shared_prefs/settings.xml",
                     "data/user_de/0/james.dsp/state",
                     "storage/emulated/0/Android/data/james.dsp/files/preset",
                     "storage/emulated/0/JamesDSP/presets/preset",
                     "data/adb/modules/other/system/etc/audio_effects.xml"):
            put(self.root / path, "keep me")
        (self.root / "sdcard").symlink_to("storage/emulated/0")
        self.user_data = [self.root / p for p in ("data/data", "data/user_de", "storage")]
        for name in AIDL_LIBS:
            put(self.root / "vendor/lib64" / name, "dependency")
        self.package()

    def package(self, omit=None):
        with ZipFile(self.zip, "w") as out:
            for name, data in {**self.scripts, **PAYLOAD}.items():
                if name != omit:
                    out.writestr(name, data)

    def install(self, hal="aidl", abi="arm64-v8a", fail=False, real=False):
        self.stage.mkdir(parents=True)
        with ZipFile(self.zip) as archive:
            archive.extract("customize.sh", self.stage)
        protected = self.user_data + [self.live, self.modules / "other"]
        protected += [self.root / p for p in ("system", "vendor", "odm", "data/vendor", "data/app")]
        if fail:
            protected.append(self.mirror)
        before = [snapshot(d) for d in protected]
        result = run_script(self.root, "-c", KSU, MODPATH=self.stage, ZIPFILE=self.zip,
                            KSU="true", BOOTMODE="true", ARCH="arm64", IS64BIT="true",
                            TEST_ABI=abi, TEST_HAL=hal)
        for directory, expected in zip(protected, before):
            self.assertEqual(snapshot(directory), expected, str(directory))
        self.assertEqual(result.returncode, 42 if fail else 0, result.stdout)
        self.assertEqual(self.pm_changes(), [])
        if fail:
            return
        if hal == "list":
            hal = "aidl"
        lib = self.stage / "system/vendor/lib64"
        if real:
            with ZipFile(self.zip) as z:
                self.assertTrue((lib / EFFECT).read_bytes() == z.read(f"common/files/arm64/{hal}/libjamesdsp.so"))
                self.assertTrue((lib / LLVM).read_bytes() == z.read(f"common/files/arm64/{LLVM}"))
        else:
            self.assertEqual((lib / EFFECT).read_text(), hal)
            self.assertEqual((lib / LLVM).read_text(), "runtime")
        self.assertEqual(set(self.stage.rglob("*.so")), {lib / LLVM, lib / EFFECT})
        self.assertEqual((self.stage / ".AIDL").exists(), hal == "aidl")
        for item in (APK, "module.prop", "boot-completed.sh", "post-fs-data.sh",
                     "uninstall.sh", "sepolicy.rule"):
            self.assertTrue((self.stage / item).is_file(), item)

    def pm_changes(self):
        log = self.root / "pm.log"
        if not log.exists():
            return []
        return [line for line in log.read_text().splitlines()
                if not line.startswith(("path ", "list "))]

    def activate(self):
        # KernelSU promotes a successful staging tree on reboot.
        if self.live.exists():
            shutil.rmtree(self.live)
        self.stage.rename(self.live)

    def check_xml(self, path, hal):
        root = ET.parse(path).getroot()
        libraries = root.findall("{*}libraries/{*}library")
        effects = root.findall("{*}effects/{*}effect")
        self.assertCountEqual([e.get("name") for e in libraries], ["stock", "jdsp"])
        self.assertCountEqual([e.get("name") for e in effects], ["music", "jamesdsp"])
        lib = next(e for e in libraries if e.get("name") == "jdsp")
        effect = next(e for e in effects if e.get("name") == "jamesdsp")
        self.assertEqual(lib.get("path"), "libjamesdsp.so")
        self.assertEqual(effect.get("library"), "jdsp")
        self.assertEqual(effect.get("uuid"), UUID)
        self.assertEqual(effect.get("type"), TYPE if hal == "aidl" else None)
        self.assertIsNotNone(root.find(".//{*}apply[@effect='music']"))

    def run_hook(self, script="boot-completed.sh", expected=0):
        before = [snapshot(d) for d in self.user_data]
        result = run_script(self.root, self.live / script)
        self.assertEqual(result.returncode, expected, result.stdout)
        self.assertEqual([snapshot(d) for d in self.user_data], before)

    def test_sandbox_blocks_external_writes(self):
        # Both the simulated Android root and the outside canary are disposable.
        outside = self.root.parent / "canary"
        put(outside, "untouched")
        result = run_script(self.root, "-c", "echo changed > ../canary")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(outside.read_text(), "untouched")

    def test_aidl_sku_and_first_boot(self):
        put(self.root / "proc/123/exe", "\x7fELF\x02")
        config = "vendor/etc/audio/sku_demo/audio_effects.xml"
        put(self.root / config, XML)
        self.install()
        self.check_xml(self.stage / "system" / config, "aidl")
        self.assertFalse(self.mirror.exists())
        self.assertEqual((self.stage / APK).read_text(), "manager")
        self.activate()
        self.run_hook()
        self.assertEqual(self.app.read_text(), "manager")
        self.assertEqual((self.live / "logs/manager.log").read_text().strip(), "Success")
        self.run_hook()
        changes = self.pm_changes()
        self.assertEqual(len(changes), 1, changes)
        self.assertEqual(changes[0], "install --user 0 -S 7")

    def test_manager_retry_after_package_error(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        self.install()
        self.activate()
        reject = self.root / "reject-install"
        reject.touch()
        self.run_hook(expected=1)
        self.assertFalse(self.app.exists())
        self.assertFalse((self.live / ".manager-installed").exists())
        reject.unlink()
        self.run_hook()
        self.assertEqual(self.app.read_text(), "manager")
        self.assertTrue((self.live / ".manager-installed").exists())
        self.assertEqual([cmd.split()[0] for cmd in self.pm_changes()], ["install", "install"])

    def test_manager_signature_conflict(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.app, "different signer")
        # A package installed for another user is invisible to pm path --user 0.
        (self.root / "other-user").touch()
        self.install()
        self.activate()
        self.run_hook(expected=1)
        self.assertEqual(self.app.read_text(), "different signer")
        self.assertEqual([cmd.split()[0] for cmd in self.pm_changes()], ["install"])
        self.assertIn("INSTALL_FAILED_UPDATE_INCOMPATIBLE",
                      (self.live / "logs/manager.log").read_text())

    def test_commented_xml_does_not_consume_registration(self):
        config = "vendor/etc/audio_effects.xml"
        comment = "<!-- <libraries></libraries>\n<effects></effects> -->"
        put(self.root / config, XML.replace("<libraries>", comment + "\n<libraries>"))
        self.install()
        patched = self.stage / "system" / config
        self.check_xml(patched, "aidl")
        self.assertIn(comment, patched.read_text())

    def test_cache_and_legacy_service_cleanup(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        self.install()
        self.activate()
        cache = self.root / "data/vendor/audio/jamesdsp-eel"
        hooks = self.root / "data/adb/service.d"
        handler = hooks / "jdsp_app_handle.sh"
        fallback = hooks / f"{ID}-uninstall.sh"
        old = f'MODID="{ID}"\nPKG="james.dsp"\n'
        put(handler, old + 'cmd package uninstall "$PKG"\n')
        put(fallback, old + 'pm uninstall "$PKG"\n')
        self.run_hook("post-fs-data.sh")
        self.assertFalse(handler.exists())
        self.assertFalse(fallback.exists())
        self.assertTrue(cache.is_dir())
        self.assertIn(str(cache), (self.root / "chown.log").read_text())
        put(cache / "entry", "saved")
        put(handler, old + "echo keep me\n")
        put(fallback, "pm uninstall unrelated\n")
        before = snapshot(hooks)
        self.run_hook("post-fs-data.sh")
        self.assertEqual(snapshot(hooks), before)
        self.assertEqual((cache / "entry").read_text(), "saved")
        put(cache / "test.o", "old cache")
        put(self.app, "keep me")
        self.run_hook("uninstall.sh")
        self.assertEqual(self.app.read_text(), "keep me")
        self.assertEqual(snapshot(hooks), before)
        self.assertFalse((cache / "test.o").exists())
        self.assertEqual((cache / "entry").read_text(), "saved")
        self.assertEqual(self.pm_changes(), [])

    def test_existing_and_new_skus(self):
        old = "vendor/etc/audio/sku_old/audio_effects.xml"
        new = "vendor/etc/audio/sku_new/audio_effects.xml"
        put(self.live / old, XML)
        put(self.root / old, XML.replace("libstock.so", "libfallback.so"))
        put(self.root / new, XML)
        self.install()
        for name in (old, new):
            self.check_xml(self.stage / "system" / name, "aidl")

    def test_empty_xml_sections(self):
        path = "vendor/etc/audio_effects.xml"
        put(self.root / path, "<audio_effects_conf><libraries/><effects /></audio_effects_conf>")
        self.install()
        config = ET.parse(self.stage / "system" / path)
        self.assertEqual(config.find("libraries/library").get("path"), "libjamesdsp.so")
        self.assertEqual(config.find("effects/effect").get("type"), TYPE)

    def test_cache_uses_running_audio_uid(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.root / "proc/123/exe", "\x7fELF\x02")
        put(self.root / "proc/123/status", "Uid:\t1042 1042 1042 1042\nGid:\t1005 1005 1005 1005\n")
        self.install()
        self.activate()
        self.run_hook("post-fs-data.sh")
        self.assertIn("1042:1005", (self.root / "chown.log").read_text())

    def test_hidl_xml_reinstall(self):
        for name in AIDL_LIBS:
            (self.root / "vendor/lib64" / name).unlink()
        config = "vendor/etc/audio_effects.xml"
        put(self.root / config, XML.replace("\n", ""))
        self.install("hidl")
        self.check_xml(self.stage / "system" / config, "hidl")
        self.activate()
        self.install("hidl")
        self.check_xml(self.stage / "system" / config, "hidl")

    def test_hidl_conf(self):
        config = "vendor/etc/audio_effects.conf"
        put(self.root / config, CONF)
        self.install("hidl")
        text = (self.stage / "system" / config).read_text()
        self.assertEqual(text.count("/vendor/lib64/soundfx/libjamesdsp.so"), 1)
        self.assertEqual(text.count(UUID), 1)
        self.assertRegex(text, r"\bjdsp\s*\{\s*path /vendor/lib64/soundfx/libjamesdsp\.so\s*\}")
        self.assertRegex(text, rf"jamesdsp\s*\{{\s*library jdsp\s+uuid {UUID}\s*\}}")
        self.assertNotIn(TYPE, text)
        self.assertIn("libstock.so", text)

    def test_upgrade_legacy_config_app_and_mirror(self):
        config = "vendor/etc/audio_effects.xml"
        old = XML.replace("</libraries>", '<library name="jdsp" path="old.so"/>\n</libraries>')
        old = old.replace("</effects>", '<effect name="jamesdsp"\n library="jdsp" uuid="old"/>\n'
                          '<effect name="jamesdsp" library="jdsp" uuid="old"/>\n</effects>')
        put(self.root / config, XML.replace("libstock.so", "libfactory.so"))
        put(self.live / config, old)
        put(self.live / "uninstall.sh", "# legacy uninstaller")
        put(self.live / ".apkpbone", "")
        put(self.live / APK, "custom ui")
        put(self.app, "already installed")
        for name in (EFFECT, "libLLVM-14.so", "libc++_shared.so", "keep.so"):
            put(self.mirror / name, "old")
        self.install()
        patched = self.stage / "system" / config
        self.check_xml(patched, "aidl")
        self.assertIn("libstock.so", patched.read_text())
        self.assertNotIn("legacy uninstaller", (self.stage / "uninstall.sh").read_text())
        self.assertEqual(snapshot(self.mirror), {
            Path(EFFECT): b"aidl", Path(LLVM): b"runtime", Path("keep.so"): b"old"})
        self.activate()
        self.run_hook()
        self.assertEqual(self.app.read_text(), "already installed")
        self.assertEqual(self.pm_changes(), [])

    def test_old_aidl_marker_does_not_override_hidl(self):
        config = "system/vendor/etc/audio_effects.xml"
        put(self.live / ".AIDL", "")
        put(self.live / config, XML)
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        self.install("hidl")
        self.check_xml(self.stage / config, "hidl")

    def test_aidl_service_list_and_odm_libraries(self):
        (self.root / "odm/lib64").mkdir()
        for name in AIDL_LIBS:
            (self.root / "vendor/lib64" / name).rename(self.root / "odm/lib64" / name)
        config = "odm/etc/audio_effects.xml"
        put(self.root / config, XML)
        self.install("list")
        self.check_xml(self.stage / "system" / config, "aidl")

    def test_missing_aidl_v2(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        (self.root / "vendor/lib64" / AIDL_LIBS[0]).unlink()
        put(self.root / "vendor/lib64/android.hardware.audio.effect-V1-ndk.so", "v1")
        self.install(fail=True)

    def test_running_32_bit_audio_factory(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.root / "proc/123/exe", "\x7fELF\x01")
        self.install(fail=True)

    def test_running_32_bit_hidl_factory(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.root / "proc/123/exe", "\x7fELF\x01")
        put(self.root / "vendor/bin/hw/android.hardware.audio.service", "\x7fELF\x02")
        self.install("hidl", fail=True)

    def test_32_bit_audio_service(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        service = self.root / "vendor/bin/hw/android.hardware.audio.service"
        put(service, "\x7fELF\x01")
        service.chmod(0o755)
        self.install("hidl", fail=True)

    def test_wrong_abi(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        self.install(abi="x86_64", fail=True)

    def test_no_effects_factory(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        self.install(hal="none", fail=True)

    def test_missing_configuration(self):
        self.install(fail=True)

    def test_failed_mirror_staging_preserves_live_libraries(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.live / "vendor/etc/audio_effects.xml", XML)
        for name in (EFFECT, LLVM, "libLLVM-14.so", "libc++_shared.so"):
            put(self.mirror / name, "old")
        put(self.root / "fail-label", "fail on second library")
        self.install(fail=True)

    def test_incomplete_upgrade(self):
        put(self.root / "vendor/etc/audio_effects.xml", XML)
        put(self.live / "vendor/etc/audio_effects.xml", XML)
        put(self.mirror / EFFECT, "live")
        put(self.mirror / LLVM, "old runtime")
        put(self.app, "keep me")
        self.package(omit=f"common/files/arm64/{LLVM}")
        self.install(fail=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
