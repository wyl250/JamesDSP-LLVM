"""Run Android shell scripts unprivileged with writes confined to a temporary tree."""

import ctypes
import os
from pathlib import Path
import shutil
import struct
import subprocess


def restrict_writes(root):
    # Landlock ABI 3 covers write, remove, create, rename and truncate. The
    # rules survive exec and apply to shell subprocesses, including unzip.
    libc = ctypes.CDLL(None, use_errno=True)
    write_file = 1 << 1
    writes = write_file | sum(1 << i for i in range(4, 15))

    def check(result):
        if result < 0:
            raise OSError(ctypes.get_errno(), "Cannot enforce Landlock sandbox")
        return result

    # Linux syscall numbers for landlock_create_ruleset, add_rule and restrict_self.
    rules = check(libc.syscall(444, struct.pack("=Q", writes), 8, 0))
    for path, rights in [(root, writes), ("/dev/null", write_file)]:
        fd = os.open(path, os.O_PATH)
        check(libc.syscall(445, rules, 1, struct.pack("=Qi", rights, fd), 0))
        os.close(fd)
    check(libc.prctl(38, 1, 0, 0, 0))  # PR_SET_NO_NEW_PRIVS
    check(libc.syscall(446, rules, 0))
    os.close(rules)


def run_script(root, *args, **env):
    if os.geteuid() == 0:
        raise RuntimeError("Use a regular user, never root")
    if ctypes.CDLL(None).syscall(444, 0, 0, 1) < 3:
        raise RuntimeError("Tests need Linux with Landlock ABI 3+ (Linux 6.2+)")
    busybox = os.getenv("TEST_BUSYBOX")
    bindir = root / "bin"
    if not bindir.exists():
        bindir.mkdir()
        stub = bindir / "android"
        stub.write_bytes(Path(__file__).with_name("android.sh").read_bytes())
        stub.chmod(0o755)
        for name in "getprop service lshal dumpsys chcon chown pm cmd".split():
            (bindir / name).symlink_to(stub.name)
        # Expose only ordinary file and text utilities, never host mount, su,
        # service managers, Android clients or process-control tools.
        utilities = ("awk basename cat chmod cmp cp cut dirname echo find grep head ls "
                     "mkdir mv od readlink rm rmdir sed sh sort stat tail touch tr unzip wc")
        for name in utilities.split():
            (bindir / name).symlink_to(busybox or shutil.which(name, path="/usr/bin:/bin"))
    # BusyBox ash may prefer its built-in chown to the mock in PATH.
    if busybox and args[0] != "-c":
        args = ("-c", 'chown() { "$JDSP_ROOT/bin/chown" "$@"; }; . "$0"', *args)
    return subprocess.run(
        [str(bindir / "sh"), *args], cwd=root, stdin=subprocess.DEVNULL,
        env=dict(PATH=bindir, LC_ALL="C", HOME=root,
                 JDSP_ROOT=root, TMPDIR=root / "tmp", API="35", **env),
        preexec_fn=lambda: restrict_writes(root), timeout=15,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
    )
