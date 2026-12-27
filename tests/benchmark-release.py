"""Windows 10 x64. Compare matching desktop GUIs and validate every output."""
import ctypes as c
import isolation
import hashlib
import json
import locale
from pathlib import Path
import platform
import random
import subprocess
import sys
import tempfile
import time
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'build/fixtures-lib'))
import psutil

work = Path(tempfile.mkdtemp(prefix="performance-", dir=ROOT / "build"))
print(work, flush=True)
programs = {
    '7-Zip 26.06': isolation.upstream(work/'upstream')/'7zG.exe',
    'NSFW-Zip Portable': isolation.copy_portable(work/'app')/'NSFW-ZipG.exe',
}
report = {"system": platform.platform(), "locale": locale.getlocale(),
          "python": sys.version, "zip": "zipfile DEFLATE 1, ASCII names, unencrypted",
          "programs": {}, "samples": {}}


def digest(file):
    sha = hashlib.sha256()
    with file.open("rb") as stream:
        for block in iter(lambda: stream.read(1024**2), b""):
            sha.update(block)
    return sha.hexdigest()


for name, program in programs.items():
    report["programs"][name] = digest(program)


def measure(program, args):
    start = time.perf_counter()
    p = subprocess.Popen([program, *args], cwd=work)
    peak = 0
    proc = psutil.Process(p.pid)
    try:
        while p.poll() is None:
            try:
                peak = max(peak, proc.memory_info().peak_wset)
            except psutil.NoSuchProcess:
                break
            if time.perf_counter() - start > 240:
                raise TimeoutError(p.pid)
            time.sleep(.01)
        assert p.wait(5) == 0, p.returncode
        elapsed = time.perf_counter() - start
        times = [c.c_uint64() for _ in range(4)]
        assert c.windll.kernel32.GetProcessTimes(c.c_void_p(int(p._handle)), *map(c.byref, times))
        return dict(seconds=round(elapsed, 3),
                    cpuSeconds=round((times[2].value + times[3].value) / 1e7, 3),
                    peakWorkingSetMiB=round(peak / (1024**2), 1))
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()


def sample(name, archives, count, length):
    folder = work / name
    folder.mkdir()
    expected = {}
    rng = random.Random(607)
    for i in range(archives):
        with zipfile.ZipFile(folder / ("%04d.zip" % i), "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
            for j in range(count):
                entry = "group%03d/%05d.bin" % (i + j // 200, j)
                sha = hashlib.sha256()
                with z.open(entry, "w") as output:
                    chunk = min(length, 1024**2)
                    for _ in range(length // chunk):
                        data = rng.randbytes(chunk // 2) + bytes(chunk // 2)
                        output.write(data)
                        sha.update(data)
                expected[entry] = sha.hexdigest()
    sources = {p.name: digest(p) for p in folder.iterdir()}
    args = ["x", "-y", "-an", "-ai!" + name + r"\*.zip"]
    record = dict(archives=archives, files=archives * count, bytes=archives * count * length,
                  inputHash=hashlib.sha256(json.dumps(sources, sort_keys=True).encode()).hexdigest(),
                  outputHash=hashlib.sha256(json.dumps(expected, sort_keys=True).encode()).hexdigest(),
                  runs=[])
    report["samples"][name] = record
    for k, key in enumerate(list(programs) + list(reversed(programs))):
        out = work / (name + "-out-" + str(k))
        result = measure(programs[key], args + ["-o" + str(out)])
        actual = {p.relative_to(out).as_posix(): digest(p) for p in out.rglob("*") if p.is_file()}
        assert actual == expected, (out, len(actual), list(actual.keys() ^ expected.keys())[:5])
        assert sources == {p.name: digest(p) for p in folder.iterdir()}
        result.update(program=key, verified=len(actual))
        print(name, result, flush=True)
        record["runs"].append(result)
        (work / "report.json").write_text(json.dumps(report, indent=2), encoding="utf8")


if sys.argv[1:] == ['--smoke']:
    sample("smoke", 1, 2, 1024)
else:
    sample("large", 1, 1, 512 * 1024**2)
    sample("small", 1, 20000, 1024)
    sample("batch", 300, 4, 16384)
