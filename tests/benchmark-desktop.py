"""Windows x64 desktop baseline. Run from the repository root with Python 3.14.
Only generated fixtures and the benchmark's own processes on a private desktop.
"""
import ctypes as c
import isolation
from ctypes import wintypes as w
import hashlib
import json
from pathlib import Path
import random
import secrets
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'build/fixtures-lib'))
import psutil
import py7zr
import pyzipper

now = time.perf_counter
MiB = 1 << 20
work = Path(tempfile.mkdtemp(prefix="desktop-perf-", dir=ROOT/"build")).resolve()
print(work, flush=True)
portable_only = '--portable-only' in sys.argv
app = isolation.copy_portable(work/'app')
stock = app if portable_only else isolation.upstream(work/'upstream')
extractors = [stock/'7zG.exe', app/'NSFW-ZipG.exe']
managers = [stock/'7zFM.exe', app/'NSFW-Zip.exe']
if portable_only:
    sys.argv.remove('--portable-only')


def order(rep):
    if portable_only:
        return [1]
    return [1, 0] if rep % 2 else [0, 1]


k, u = c.windll.kernel32, c.windll.user32
ptr = c.c_void_p
u.CreateDesktopW.restype = ptr
desktop = "ZipBenchmark" + secrets.token_hex(8)
desk = ptr(u.CreateDesktopW(desktop, None, None, 0, 0x1ff, None))
if not desk or not u.SetThreadDesktop(desk):
    raise c.WinError()
u.SetProcessDPIAware()
enum = c.WINFUNCTYPE(c.c_int, w.HWND, w.LPARAM)
send = u.SendMessageW
send.argtypes = [w.HWND, w.UINT, w.WPARAM, ptr]
send.restype = c.c_ssize_t
get = u.GetDlgItem
get.restype = w.HWND
get.argtypes = [w.HWND, c.c_int]


def handles(pid, parent=None):
    result = []
    @enum
    def collect(hwnd, _):
        owner = w.DWORD()
        u.GetWindowThreadProcessId(hwnd, c.byref(owner))
        if pid == owner.value and u.IsWindowVisible(hwnd):
            result.append(hwnd)
        return 1
    if parent:
        u.EnumChildWindows(parent, collect, 0)
    else:
        u.EnumDesktopWindows(desk, collect, 0)
    return result


def label(hwnd):
    buf = c.create_unicode_buffer(1024)
    send(hwnd, 13, len(buf), buf)
    return buf.value


class Startup(c.Structure):
    _fields_ = [('cb', w.DWORD), ('reserved', ptr), ('desktop', w.LPWSTR),
                ('title', ptr), ('flags', w.DWORD * 8), ('show', w.WORD),
                ('reserved2', w.WORD), ('data', ptr * 4)]


class Process(c.Structure):
    _fields_ = [('handle', ptr), ('thread', ptr), ('pid', w.DWORD), ('tid', w.DWORD)]

    def __init__(self, exe, *args):
        super().__init__()
        si = Startup(c.sizeof(Startup), None, desktop)
        cmd = c.create_unicode_buffer(subprocess.list2cmdline([exe, *args]))
        self.start = now()
        if not k.CreateProcessW(str(exe), cmd, None, None, False, 0, None, str(work),
                                c.byref(si), c.byref(self)):
            raise c.WinError()
        k.CloseHandle(ptr(self.thread))
        self.h = ptr(self.handle)
        self.proc = psutil.Process(self.pid)

    def wait_for(self, check, timeout=30):
        end = now() + timeout
        while now() < end and k.WaitForSingleObject(self.h, 0) == 258:
            result = check()
            if result:
                return result
            time.sleep(.005)
        raise TimeoutError((self.pid, len(handles(self.pid))))

    def finish(self, timeout=180):
        if k.WaitForSingleObject(self.h, timeout * 1000) != 0:
            raise TimeoutError(self.pid)
        elapsed = now() - self.start
        code = w.DWORD()
        if not k.GetExitCodeProcess(self.h, c.byref(code)) or code.value:
            raise RuntimeError(('exit', code.value))
        times = [c.c_uint64() for _ in range(4)]
        io = (c.c_uint64 * 6)()
        if not (k.GetProcessTimes(self.h, *map(c.byref, times))
                and k.GetProcessIoCounters(self.h, c.byref(io))):
            raise c.WinError()
        return dict(wall=round(elapsed, 5), cpu=round((times[2].value + times[3].value)/1e7, 4),
                    readMiB=round(io[3]/MiB, 2), writeMiB=round(io[4]/MiB, 2))

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if k.WaitForSingleObject(self.h, 0) == 258:
            k.TerminateProcess(self.h, 1)
            k.WaitForSingleObject(self.h, 5000)
        k.CloseHandle(self.h)


def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def manifest(folder):
    return {p.name: sha(p) for p in folder.iterdir()}


def fingerprint(files):
    return hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


report = dict(binaries={p.name + ':' + str(i): sha(p)
                        for i, files in enumerate(zip(extractors, managers, [stock/'7z.dll', app/'7z.dll']))
                        if i or not portable_only for p in files}, windows=sys.getwindowsversion().build, python=sys.version,
              programs=['7-Zip', 'NSFW-Zip Portable'], portableOnly=portable_only, samples={}, runs=[])
password = secrets.token_hex(12)


def record(case, index, rep, metrics):
    row = dict(case=case, app=index, rep=rep, **metrics)
    report['runs'].append(row)
    (work/'report.json').write_text(json.dumps(report, indent=2), encoding='utf8')
    print({k: v for k, v in row.items() if k != 'cycles'}, flush=True)


def remove_generated(path):
    if path.resolve().parent != work or path.is_symlink() or path.is_junction():
        raise ValueError(path)
    shutil.rmtree(path)


def make_zip(name):
    folder = work/name
    folder.mkdir()
    number, entries = {'small': (1, 100000), 'batch': (1000, 4), 'merge': (1, 10000),
                       'large': (1, 1), 'warm': (1, 10)}[name]
    expected, flat, total = {}, {}, 0
    rng = random.Random(607)
    for i in range(number):
        path = folder/f'pack{i:04d}.zip'
        with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=1) as z:
            for j in range(entries):
                entry = f'{(j * 7919) % entries:06d}.bin'
                data = rng.randbytes(512 + j % 513)
                if name == 'large':
                    data = mixed(512)
                if name == 'batch':
                    entry = f'group{i:04d}/{entry}'
                    data = rng.randbytes(8192) + bytes(8192)
                if name == 'merge':
                    n, file = divmod(j, 100)
                    leaf = f'{file:03d}'
                    entry = f'root/group{n:03d}/{leaf}.bin'
                    flat['pack0000/' + leaf + (f' ({n})' if n else '') + '.bin'] = hashlib.sha256(data).hexdigest()
                z.writestr(entry, data)
                expected[entry] = hashlib.sha256(data).hexdigest()
                total += len(data)
                del data
    return folder, expected, flat, total


def mixed(size):
    rng = random.Random(3245)
    return b''.join(rng.randbytes(MiB//2) + bytes([i % 251])*(MiB//2) for i in range(size))


def encrypted(name):
    folder = work/name
    folder.mkdir()
    data = mixed(512)
    expected = {'file.bin': hashlib.sha256(data).hexdigest()}
    if name == 'aes7z':
        filters = [{'id': py7zr.FILTER_LZMA2, 'preset': 1},
                   {'id': py7zr.FILTER_CRYPTO_AES256_SHA256}]
        with py7zr.SevenZipFile(folder/'test.7z', 'w', password=password, filters=filters) as z:
            z.writestr(data, 'file.bin')
    else:
        with pyzipper.AESZipFile(folder/'test.zip', 'w', encryption=pyzipper.WZ_AES,
                                 compression=8, compresslevel=1) as z:
            z.setpassword(password.encode())
            if name == 'aesmulti':
                expected.clear()
                for i in range(512):
                    part = data[i*MiB:(i+1)*MiB]
                    entry = f'{i:04d}.bin'
                    z.writestr(entry, part)
                    expected[entry] = hashlib.sha256(part).hexdigest()
            else:
                z.writestr('file.bin', data)
    return folder, expected, {}, len(data)


def extract(name, folder, expected, index, rep, mode=None):
    out = work/'output'
    if out.exists():
        raise FileExistsError(out)
    args = ['x', '-y', '-an', '-ai!' + folder.name + r'\*', '-o' + str(out)]
    if mode:
        args = [mode, next(folder.iterdir()), '--output', out]
    with Process(extractors[index], *args) as p:
        delay = 0
        if name.startswith('aes'):
            dialog = p.wait_for(lambda: next((h for h in handles(p.pid) if get(h, 3803) and get(h, 120)), None), 10)
            if not send(get(dialog, 120), 12, 0, c.c_wchar_p(password)):
                raise RuntimeError('password control')
            delay = now() - p.start
            u.PostMessageW(dialog, 273, 1, 0)
        peak = 0
        while k.WaitForSingleObject(p.h, 10) == 258:
            if now() - p.start > 240:
                raise TimeoutError(p.pid)
            try:
                peak = max(peak, p.proc.memory_info().peak_wset)
            except psutil.NoSuchProcess:
                break
        result = p.finish()
        result.update(seconds=round(result['wall'] - delay, 5), prompt=round(delay, 5),
                      peakMiB=round(peak/MiB, 1))
    actual = {p.relative_to(out).as_posix(): sha(p) for p in out.rglob('*') if p.is_file()}
    if actual != expected:
        raise AssertionError((len(actual), len(expected), list(actual.keys() ^ expected.keys())[:4]))
    record(name + (mode or ''), index, rep, dict(result, verified=len(actual)))
    remove_generated(out)


def run_extract(name):
    isolation.require(name in ('warm','batch','large','aeszip','aesmulti','aes7z','merge','small'),
                      'Unknown benchmark case')
    print('Preparing', name, flush=True)
    folder, expected, flat, total = encrypted(name) if name.startswith('aes') else make_zip(name)
    before = manifest(folder)
    report['samples'][name] = dict(input=fingerprint(before), output=fingerprint(expected),
                                   archives=len(before), files=len(expected), bytes=total,
                                   packed=sum(p.stat().st_size for p in folder.iterdir()))
    repetitions = 1 if name == 'warm' else 3 if name in ('small','batch','merge') else 5
    for rep in range(repetitions):
        for i in order(rep):
            extract(name, folder, expected, i, rep)
        if flat:
            extract(name, folder, flat, 1, rep, '--rename-merge')
    if manifest(folder) != before:
        raise AssertionError('input changed')
    if name not in ('small', 'batch'):
        remove_generated(folder)



def create_images():
    """Use two distinct pixel markers to distinguish first screen and End."""
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    folder = work/'pictures'
    images = work/'png'
    folder.mkdir()
    images.mkdir()
    rng = random.Random(607)
    expected = {}
    prefix = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 256, 192, 8, 2, 0, 0, 0))
    with zipfile.ZipFile(folder/'a.zip', 'w', zipfile.ZIP_STORED) as z:
        for j in range(10000):
            path = images/f'{j:05d}.png'
            color = MARKERS[int(j >= 5000)]
            pixels = (b'\0' + color[::-1]*256)*176 + b''.join(b'\0'+rng.randbytes(768) for _ in range(16))
            data = prefix + chunk(b'IDAT', zlib.compress(pixels, 1)) + chunk(b'IEND', b'')
            path.write_bytes(data)
            z.writestr(path.name, data)
            expected[path.name] = hashlib.sha256(data).hexdigest()
    cli = stock/'7z.exe'
    seven = folder/'b.7z'
    subprocess.run([cli, 'a', '-mx=1', '-ms=1g', '-mmt=1', seven, '*.png'],
                   cwd=images, stdout=subprocess.DEVNULL, check=True)
    listing = subprocess.check_output([cli, 'l', '-slt', seven])
    if b'Blocks = 1' not in listing.splitlines() or listing.count(b'Block = 0') != len(expected):
        raise AssertionError('Expected one solid block')
    remove_generated(images)
    report['samples']['pictures'] = dict(input=manifest(folder), files=len(expected),
                                         output=fingerprint(expected), packed=[f.stat().st_size for f in folder.iterdir()])
    return folder


MARKERS = [bytes((25, 41, 212)), bytes((229, 141, 32))]


def pixels(view, marker):
    """Count only the synthetic panel's marker pixels. Never capture the desktop."""
    gdi = c.windll.gdi32
    r = w.RECT()
    u.GetClientRect(view, c.byref(r))
    x, y = r.right, r.bottom
    dc = u.GetDC(view)
    mem = gdi.CreateCompatibleDC(dc)
    bmp = gdi.CreateCompatibleBitmap(dc, x, y)
    old = gdi.SelectObject(mem, bmp)
    try:
        if not u.PrintWindow(view, mem, 3):
            raise c.WinError()
        gdi.SelectObject(mem, old)
        size = x*y*4
        buf = c.create_string_buffer(size)
        info = struct.pack('<IiiHHIIiiII', 40, x, y, 1, 32, 0, size, 0, 0, 0, 0)
        if not gdi.GetDIBits(mem, bmp, 0, y, buf, info, 0):
            raise c.WinError()
        return buf.raw.count(marker)
    finally:
        gdi.SelectObject(mem, old)
        gdi.DeleteObject(bmp)
        gdi.DeleteDC(mem)
        u.ReleaseDC(view, dc)


def list_ready(p, count):
    buf = c.create_unicode_buffer(80)
    for h in handles(p.pid):
        for view in handles(p.pid, h):
            u.GetClassNameW(view, buf, len(buf))
            if buf.value == 'SysListView32' and send(view, 0x1004, 0, None) in (count, count+1):
                return h, view


def stats(p):
    info = p.proc.memory_info()
    return dict(peakMiB=round(info.peak_wset/MiB, 1), rssMiB=round(info.rss/MiB, 1),
                handles=p.proc.num_handles(), threads=p.proc.num_threads(),
                readMiB=round(p.proc.io_counters().read_bytes/MiB, 1))


def key(view, vk):
    u.PostMessageW(view, 256, vk, 0)
    u.PostMessageW(view, 257, vk, 0)


def browser(path, count, index, rep):
    with Process(managers[index], path) as p:
        h, view = p.wait_for(lambda: list_ready(p, count))
        result = dict(open=round(now()-p.start, 4))
        send(h, 273, 703, None)
        u.ShowWindow(h, 9)
        u.MoveWindow(h, 0, 0, 1000, 700, True)
        for command, metric in [(713, 'size'), (710, 'name')]:
            start = now()
            send(h, 273, command, None)
            result[metric] = round(now()-start, 5)
        result.update(stats(p))
        if count == 10000:
            key(view, 36)
            time.sleep(.1)
            for i, metric in enumerate(('first', 'end')):
                start = now()
                if i == 0:
                    send(h, 273, 700, None)
                    result['iconsCommand'] = round(now()-start, 4)
                    if not index:
                        break
                else:
                    key(view, 35)
                # Find the first visible group and 95% of the settled marker area.
                history = []
                def sample():
                    area = pixels(view, MARKERS[i])
                    history.append((now()-start, area))
                    return area >= 16000
                p.wait_for(sample, 90)
                result[metric] = round(history[-1][0], 4)
                until = now() + .40
                while now() < until:
                    time.sleep(.02)
                    sample()
                final = max(area for _, area in history)
                result[metric+'95'] = round(next(t for t, area in history if area >= final*.95), 4)
                result[metric+'Pixels'] = final
                result[metric+'Stats'] = stats(p)
            start = now()
            send(h, 273, 703, None)
            result['detailsCommand'] = round(now()-start, 4)
        close_manager(p, h, index)
        record('browse-' + path.name, index, rep, result)


def close_manager(p, h, index):
    u.PostMessageW(h, 16, 0, 0)
    p.finish(10)


def browse_repeated(path, count):
    for rep in range(3):
        for index in order(rep):
            browser(path, count, index, rep)


def exclusive(path):
    k.CreateFileW.restype = ptr
    h = k.CreateFileW(str(path), 0x80000000, 0, None, 3, 0, None)
    if h == ptr(-1).value:
        return False
    k.CloseHandle(ptr(h))
    return True


def cycles(folder, index, rep):
    """Open and leave 20 archives in one process; check handles before process exit."""
    files = sorted(folder.iterdir())
    with Process(managers[index], files[0]) as p:
        h, view = p.wait_for(lambda: list_ready(p, 10000))
        send(h, 273, 703, None)
        send(h, 273, 735, None)
        p.wait_for(lambda: list_ready(p, 2))
        send(h, 273, 713, None)
        send(h, 273, 710, None)
        before = stats(p)
        samples = []
        for j in range(20):
            target = files[j % 2]
            key(view, 35)
            if not j % 2:
                key(view, 38)
            start = now()
            u.PostMessageW(h, 273, 541, 0)
            p.wait_for(lambda: list_ready(p, 10000) and target.name in label(h))
            opened = now()
            send(h, 273, 735, None)
            p.wait_for(lambda: list_ready(p, 2) and exclusive(target))
            samples.append(dict(open=round(opened-start, 4), close=round(now()-opened, 4), **stats(p)))
        time.sleep(.5)
        after = stats(p)
        close_manager(p, h, index)
    record('cycles', index, rep, dict(before=before, after=after, cycles=samples,
                                     medianOpen=statistics.median(v['open'] for v in samples),
                                     medianClose=statistics.median(v['close'] for v in samples)))


def navigation(folder, rep, count=20):
    """Large-list state and stage-four navigation while thumbnails are active."""
    files = sorted(folder.iterdir())
    with Process(managers[1], files[0]) as p:
        h, view = p.wait_for(lambda: list_ready(p, 10000))
        send(h, 273, 703, None)
        u.ShowWindow(h, 9)
        u.MoveWindow(h, 0, 0, 1000, 700, True)
        send(h, 273, 713, None)
        key(view, 35)
        def state():
            return (send(view, 0x1004, 0, None), send(view, 0x100c, -1, 1),
                    send(view, 0x1042, 0, None), send(view, 0x1032, 0, None))
        p.wait_for(lambda: state()[1] >= 9999)
        send(h, 273, 600, None)
        selected = state()
        if selected[3] != 10000:
            raise AssertionError(selected)
        for command in (700, 703):
            send(h, 273, command, None)
            if state() != selected:
                raise AssertionError((command, selected, state()))
        send(h, 273, 601, None)
        send(h, 273, 710, None)
        key(view, 36)
        p.wait_for(lambda: state()[1] == 0)
        send(h, 273, 700, None)
        p.wait_for(lambda: pixels(view, MARKERS[0]) > 16000)
        before = stats(p)
        samples = []
        for j in range(count):
            old, new = files[j % 2], files[1-j % 2]
            start = now()
            send(h, 273, 741 if j % 2 else 742, None)
            p.wait_for(lambda: new.name in label(h) and list_ready(p, 10000) and exclusive(old))
            samples.append(dict(switch=round(now()-start, 4), **stats(p)))
            time.sleep(.06)
        time.sleep(.5)
        after = stats(p)
        send(h, 273, 703, None)
        close_manager(p, h, 1)
    record('navigation', 1, rep, dict(before=before, after=after, cycles=samples,
                                     medianSwitch=statistics.median(v['switch'] for v in samples)))


def task_list():
    folder, expected, _, _ = make_zip('batch')
    original = manifest(folder)
    report['samples']['expanded'] = dict(input=fingerprint(original), output=fingerprint(expected),
                                       archives=len(original), files=len(expected))
    out = work/'output'
    for rep in range(3):
        with Process(extractors[1], 'x', '-an', r'-ai!batch\*', '-o' + str(out)) as p:
            h = p.wait_for(lambda: next((w for w in handles(p.pid) if get(w, 6500)), None))
            start = now()
            send(get(h, 6500), 245, 0, None)
            view = get(h, 6504)
            p.wait_for(lambda: u.IsWindowVisible(view) and send(view, 0x1004, 0, None) == 1000)
            expand = now() - start
            latency = []
            while now() - p.start < 30 and k.WaitForSingleObject(p.h, 0) == 258:
                start = now()
                send(view, 0x1004, 0, None)
                latency.append((now() - start)*1000)
                if '1000/1000' in label(get(h, 6501)) and label(get(h, 2)).replace('&','').startswith(('关闭','Close')):
                    break
                time.sleep(.01)
            else:
                raise TimeoutError(('batch completion', label(get(h, 6501)), label(get(h, 2))))
            elapsed = now()-p.start
            start = now()
            for n in (0, 1000):
                send(get(h, 6508), 245, 0, None)
                if send(view, 0x1004, 0, None) != n:
                    raise AssertionError('filtered row count')
            toggle = now()-start
            result = stats(p)
            u.PostMessageW(h, 16, 0, 0)
            p.finish(10)
        actual = {f.relative_to(out).as_posix(): sha(f) for f in out.rglob('*') if f.is_file()}
        if actual != expected or manifest(folder) != original:
            raise AssertionError('task list output')
        record('expanded', 1, rep, dict(result, total=elapsed, expand=expand, toggle=toggle,
                                        medianMs=statistics.median(latency), maxMs=max(latency), verified=len(actual)))
        remove_generated(out)


def verify_images(folder, expected):
    # Outside the timed runs. Validate each member independently, including names.
    with zipfile.ZipFile(folder/'a.zip') as z:
        actual = {f.filename: hashlib.sha256(z.read(f)).hexdigest() for f in z.infolist()}
        if len(z.infolist()) != 10000 or fingerprint(actual) != expected:
            raise AssertionError('ZIP image manifest')
        target = work/'verify-png'
        subprocess.run([stock/'7z.exe', 'x', '-y', '-o' + str(target), folder/'b.7z'],
                       stdout=subprocess.DEVNULL, check=True)
        if manifest(target) != actual:
            raise AssertionError('7z image manifest')
        remove_generated(target)


def run_browser():
    folder = create_images()
    for path in sorted(folder.iterdir()):
        browse_repeated(path, 10000)
    for rep in range(3):
        for index in order(rep):
            cycles(folder, index, rep)
    small = work/'small'
    if not small.exists():
        make_zip('small')
    browse_repeated(small/'pack0000.zip', 100000)
    if '--navigation' in sys.argv:
        for rep in range(3):
            navigation(folder, rep)
    verify_images(folder, report['samples']['pictures']['output'])


if __name__ == '__main__':
    for case in [arg for arg in sys.argv[1:] if arg != '--navigation'] or ['warm','batch','large','aeszip','aesmulti','aes7z','merge','small','browse','expanded']:
        if case == 'browse':
            run_browser()
        elif case == 'expanded':
            if (work/'batch').exists():
                remove_generated(work/'batch')
            task_list()
        else:
            run_extract(case)
    for name in ('app', 'batch', 'pictures', 'small'):
        if (work/name).exists():
            remove_generated(work/name)
