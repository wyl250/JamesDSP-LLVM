"""Compile the registry without running its side effects. Exercise real process restarts."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


runner = Path(sys.argv[1]).resolve()
eel = Path(__file__).resolve().parents[2] / "jamesdsp/jdsp/Effects/eel2"
registry = (eel / "nseel-compiler.c").read_text()
entries = re.findall(r'BUILTIN\("([^"]+)", (\d+)[^,]*, (\w+),', registry)
assert len(entries) == 200 and sum(fn != "NULL" for _, _, fn in entries) == 194
calls = []
for name, arity, _ in entries:
    args = ",".join(f"v{i}" for i in range(int(arity)))
    calls.append(f"result={name}({args});")


def run(directory, *args):
    env = dict(os.environ, JDSP_EEL_CACHE_DIR=str(directory))
    return subprocess.check_output([runner, *args], env=env, text=True, timeout=60)


with tempfile.TemporaryDirectory() as tmp:
    cache = Path(tmp) / "objects"
    run(cache, "--compile", "".join(calls))
    # Exercise relocation of both a math call and the per-process FFT tables.
    script = "b=64; b[0]=1; fft(b,16); x=b[0]+sin(v);"
    args = ("0", "", script, "v=0.5", "x")
    before = set(cache.glob("*.o"))
    expected = run(cache, *args)
    obj, = set(cache.glob("*.o")) - before
    assert obj.read_bytes()[:4] == b"\x7fELF"
    os.utime(obj, (1, 1))
    assert run(cache, *args) == expected and obj.stat().st_mtime == 1
    raw = bytearray(obj.read_bytes())
    raw[len(raw) // 2] ^= 1
    obj.write_bytes(raw)
    assert run(cache, *args) == expected and obj.read_bytes() != raw
    assert run(os.devnull, *args) == expected
    other = run(cache, "0", "", script, "v=0", "x")
    assert expected != other and len(set(cache.glob("*.o")) - before) == 1
print(f"{len(entries)} builtins linked. Disk reuse, corruption, disabled cache and rebinding passed.")
