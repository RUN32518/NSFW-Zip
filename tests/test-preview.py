"""Probe the portable shell extension with generated fixtures and a private hive."""
import ctypes
import isolation
import mmap
import uuid
import os
import time
import shutil
import struct
import subprocess
import sys
import tempfile
import winreg
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROBE = ROOT / 'build/shell-layout-portable.exe'
REG = ctypes.windll.advapi32


def run(lab):
    app = isolation.copy_portable(lab/'app')
    config = app/'Config'

    def configure(enabled, language='zh-cn', layout=None, tree=0, limit=6, icons=None):
        hive = ctypes.c_void_p()
        status = REG.RegLoadAppKeyW(str(config / 'Settings.dat'), ctypes.byref(hive),
                                    winreg.KEY_ALL_ACCESS, 0, 0)
        if status:
            raise ctypes.WinError(status)
        try:
            with winreg.CreateKey(hive.value, r'Software\NSFW-Zip') as key:
                winreg.SetValueEx(key, 'Lang', 0, winreg.REG_SZ, language)
                for option, value in [('MenuPreviewTree', tree), ('MenuPreviewLimit', limit)]:
                    if value is not None:
                        winreg.SetValueEx(key, option, 0, winreg.REG_DWORD, value)
                if enabled is not None:
                    winreg.SetValueEx(key, 'MenuPreview', 0, winreg.REG_DWORD, enabled)
                if layout is not None:
                    winreg.SetValueEx(key, 'MenuLayout1', 0, winreg.REG_BINARY, layout)
                if icons is not None:
                    with winreg.CreateKey(key, 'Options') as options:
                        if icons == 'reset':
                            winreg.DeleteValue(options, 'MenuIcons')
                        else:
                            winreg.SetValueEx(options, 'MenuIcons', 0, winreg.REG_DWORD, icons)
        finally:
            REG.RegCloseKey(hive)

    def probe(path, *args):
        before = path.read_bytes()
        result = subprocess.check_output([PROBE, app / 'NSFW-ZipShell.dll', path, *args],
                                         encoding='utf-8', timeout=5)
        assert before == path.read_bytes()
        return result

    def menu(path, raw=False, icons=True):
        result = probe(path, '--check-logo' if icons else '--check-no-icons')
        assert 'NSFWZipOpen' in result, result
        if raw:
            return result.splitlines()
        top = [r for r in result.splitlines() if r.startswith('0|')]
        rows = [r for r in top if '|NSFWZip.Preview.' in r]
        if rows:
            assert top[-1] == '0|--|' and top[-2] == rows[-1], top
            assert top[top.index(rows[0]) - 1] == '0|--|', top
        assert len(rows) <= 1, rows
        if not rows:
            return []
        assert rows[0].endswith('|NSFWZip.Preview.0'), rows
        return rows[0].split('|')[1].split('\t')

    def make(name, entries):
        path = lab / (name + '.zip')
        with zipfile.ZipFile(path, 'w') as z:
            for i, entry in enumerate(entries):
                # Actual 1x1 BMPs, each with a different colour.
                data = struct.pack('<2sIHHIIiiHHIIiiII4B', b'BM', 58, 0, 0, 54,
                                   40, 1, 1, 1, 24, 0, 4, 0, 0, 0, 0, i, 100, 50, 0)
                z.writestr(entry, data if entry.endswith('.bmp') else b'')
        return path

    configure(None, tree=None, limit=None)
    pictures = make('测试', ['10.bmp', '2.bmp', '1.bmp', 'nested/5.bmp', '说明.txt'])
    # Fresh profile and reset with an existing Options key both lack MenuIcons.
    caption = '压缩文件预览 · 5 个文件'
    assert menu(pictures)[0] == caption
    configure(1, icons=0)
    assert menu(pictures, icons=False)[0] == caption
    configure(1, icons=1)
    assert menu(pictures)[0] == caption
    configure(1, icons='reset', tree=1)
    assert menu(pictures)[0] == caption
    grouped = make('nested-33', [f'vpatch/vpatch_{i}/item.bmp' for i in range(33)])
    limited = menu(grouped)
    assert limited[0] == '压缩文件预览 · 33 个文件' and len(limited) == 7, limited
    print('PASS fresh icons, explicit off/on and reset', limited[0])
    # Each round uses a new context menu inside the same DLL host.
    # Disable only our disposable helper, then change the synthetic archive.
    def cache(mode):
        sample = make('cache-'+mode, ['cached.bmp'])
        helper = app / 'NSFW-Zip.exe'
        parked = app / 'parked.exe'
        with subprocess.Popen([PROBE, app / 'NSFW-ZipShell.dll', sample, '--cache-test'],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, encoding='utf-8') as proc:
            def rows():
                lines = []
                for line in proc.stdout:
                    if line.strip() == 'READY':
                        return ''.join(lines)
                    lines.append(line)
                raise AssertionError(lines)
            try:
                assert 'cached.bmp' in rows()
                helper.rename(parked)
                proc.stdin.write('1')
                proc.stdin.flush()
                assert 'cached.bmp' in rows()
                if mode == 'ttl':
                    time.sleep(30.1)
                elif mode == 'replace':
                    stamp = sample.stat()
                    replacement = sample.with_suffix('.tmp')
                    replacement.write_bytes(sample.read_bytes())
                    os.utime(replacement, ns=(stamp.st_atime_ns, stamp.st_mtime_ns))
                    replacement.replace(sample)
                elif mode == 'settings':
                    configure(1, tree=0, limit=2)
                else:
                    with zipfile.ZipFile(sample, 'a') as z:
                        z.writestr('added.txt', b'a')
                proc.stdin.write('2')
                proc.stdin.flush()
                assert 'cached.bmp' not in rows()
                assert proc.wait(5) == 0
            finally:
                if proc.poll() is None:
                    proc.kill()
                if parked.exists():
                    parked.rename(helper)
        if mode == 'update':
            assert 'added.txt' in menu(sample)
        print('PASS shell cache hit and invalidation', mode, flush=True)
    cache('update')
    cache('replace')
    if os.environ.get('NSFW_PREVIEW_TTL'):
        cache('ttl')
    cache('settings')
    configure(1, tree=1, limit=6)
    # A pre-upgrade DLL may still use the shorter V2 mapping. Verify that
    # the new reader returns rows without writing the additional depth array.
    tag = 'Local\\NSFWZipPreview2-' + str(uuid.uuid4())
    v2_size = 4096*2 + 4*4 + 8 + 30*80*2 + 4 + 30*20*2
    with mmap.mmap(-1, v2_size+32, tagname=tag) as view:
        path = str(pictures).encode('utf-16-le')
        view[:len(path)] = path
        view[v2_size:] = b'X'*32
        subprocess.run([app/'NSFW-Zip.exe','--menu-preview',tag],check=True,timeout=5)
        assert view[v2_size:] == b'X'*32
        assert '  5.bmp' in view[8216:13016].decode('utf-16-le')
    tree = menu(pictures)
    assert tree[1:3] == ['nested', '  5.bmp'] and len(tree) == 7, tree
    configure(1, tree=1, limit=3)
    tree = menu(make('tree', ['A/B/20.bmp', 'A/B/1.bmp', 'A/C/', 'Z.txt']))
    assert tree[1:] == ['A', '  B', 'Z.txt'] and tree[0] == '压缩文件预览 · 3 个文件', tree
    configure(1, tree=1, limit=6)
    tree = menu(lab / 'tree.zip')
    assert tree[1:] == ['A', '  B', '    1.bmp', '    20.bmp', '  C', 'Z.txt'], tree
    # Allocate the six slots by depth, but put children below their parents.
    def check_tree(name, paths, expected):
        preview = menu(make(name, paths))
        assert preview[1:] == expected, (name, preview)
    photos = [f'{i}.jpg' for i in range(1, 9)]
    check_tree('single-folder', ['Album/'+n for n in photos],
               ['Album'] + ['  '+n for n in photos[:5]])
    check_tree('mixed', ['新建文件夹/', '新建文件夹/30.jpg'] + photos, ['新建文件夹'] + photos[:5])
    check_tree('one-free', ['A/hidden.jpg'] + photos[:4], ['A','  hidden.jpg'] + photos[:4])
    check_tree('two-big', ['B/'+n for n in photos] + ['A/'+n for n in photos],
               ['A'] + ['  '+n for n in photos[:4]] + ['B'])
    check_tree('chain', ['A/B/C/'+n for n in photos],
               ['A','  B','    C','      1.jpg','      2.jpg','      3.jpg'])
    paths = ['A/B/C/D/hidden.jpg'] + ['Z/'+n for n in photos]
    for reverse in (False,True):
        check_tree('breadth'+str(reverse), paths[::-1] if reverse else paths,
                   ['A','  B','Z','  1.jpg','  2.jpg','  3.jpg'])
    check_tree('short', ['A/only.jpg'], ['A', '  only.jpg'])
    check_tree('natural', ['t.txt','A/10.jpg','A/2.jpg','A/1.jpg','Z/4.jpg'],
               ['A','  1.jpg','  2.jpg','  10.jpg','Z','t.txt'])
    print('PASS shallow selection, indented ordering, native icons and whole-item highlight')
    configure(1, limit=1)
    assert menu(pictures)[1:] == ['nested']
    configure(1, limit=30)
    assert len(menu(make('thirty', [f'{n}.bmp' for n in range(40)]))) == 31
    configure(None)
    rows = menu(pictures)
    print(rows)
    assert rows[0] == caption
    assert rows[1:] == ['nested', '1.bmp', '2.bmp', '10.bmp', '说明.txt']
    one = menu(make('single', ['作品/', '作品/10.bmp', '作品/2.bmp']))
    assert one[1:] == ['作品\\2.bmp', '作品\\10.bmp'], one
    many = menu(make('many', [f'{n}.bmp' for n in range(11, 0, -1)]))
    assert many[0] == '压缩文件预览 · 11 个文件'
    assert many[1:] == [f'{n}.bmp' for n in range(1, 7)], many
    assert menu(make('empty', [])) == ['空压缩包']
    assert '仅文件夹' in menu(make('dirs', ['a/', 'b/']))[0]
    odd = menu(make('odd', ['a&b\t\u202e' + '长' * 100 + '.bmp']))[1]
    assert odd.startswith('a&&b  ') and odd.endswith('…') and len(odd) < 60, odd
    bad = lab / 'bad.zip'
    bad.write_bytes(b'not an archive')
    assert not menu(bad)
    for locked in (False, True):
        archive = lab / ('locked.7z' if locked else 'plain.7z')
        args = ['-mhe=on', '-p'] if locked else []
        subprocess.run([app / '7z.exe', 'a', *args, archive, pictures.name], cwd=lab,
                       input=(uuid.uuid4().hex+'\n').encode()*2 if locked else None,
                       stdout=subprocess.DEVNULL, check=True, timeout=10)
        rows = menu(archive)
        assert (not rows if locked else rows[1:] == [pictures.name]), rows
    configure(0)
    assert not menu(pictures)
    configure(1, 'en')
    assert menu(pictures)[0] == 'Archive preview · 5 files'
    assert menu(make('one-file', ['a.bmp']))[0] == 'Archive preview · 1 file'
    configure(1)
    names = menu(make('long-photo', ['新建文件夹/', 'LongPhoto' + 'a' * 80 + '.jpg']))
    assert names[1] == '新建文件夹' and names[2].endswith('…')

    # Exercise registry layouts in the private portable hive. Root has ID 26,
    # Preview has ID 27 at both levels. Old layouts have neither preview ID.
    def level(enabled, order, sub=False, legacy=False):
        rest = [n for n in range(27 if legacy else 28)
                if n not in order and (not sub or n != 26)]
        seq = bytes(order + rest)
        return struct.pack('<II80s', sum(1 << n for n in enabled), len(seq), seq)

    old = level([16, 26], [16, 254, 26], legacy=True) + level([3], [3], True, True)
    configure(1, layout=old)
    entries = menu(pictures, True)
    assert entries[0].endswith('|NSFWZipOpen') and entries[1]=='0|--|' and 'Portable' in entries[2]
    assert any('|NSFWZip.Preview.0' in row for row in entries)
    configure(0, layout=old)
    assert not menu(pictures)
    # The old off switch must no longer override the editor.
    child = level([27, 16], [27, 254, 16], True)
    configure(0, layout=level([26], [26]) + child)
    entries = menu(pictures, True)
    assert not any('|NSFWZip.Preview.' in row for row in entries)
    assert entries[1] == '0|--|' and '|NSFWZip.SubPreview.0' in entries[2], entries
    assert entries[-1].endswith('|NSFWZipOpen'), entries
    configure(0, layout=level([26,27], [27,254,26]) + child)
    entries = menu(pictures, True)
    assert '|NSFWZip.Preview.0' in entries[0] and 'Portable' in entries[2], entries
    assert sum('Preview.' in row for row in entries)==2
    configure(1, layout=level([26], [26]) + level([16], [16], True))
    assert not any('Preview.' in row for row in menu(pictures, True))
    # Preview first, quick extraction, then the submenu, as in a customized Explorer menu.
    configure(1, layout=level([27, 11, 26], [27, 254, 11, 26]) + child)
    entries = menu(pictures, True)
    assert '|NSFWZip.Preview.0' in entries[0] and entries[1] == '0|--|', entries
    assert entries[2].endswith('|NSFWZip.Extract.11') and 'Portable' in entries[3], entries
    assert entries[4] == '0|--|' and entries[5].startswith('1|'), entries
    assert probe(pictures, '--existing-separator').splitlines() == entries
    # No submenu or preview. Trailing user separators cannot duplicate the boundary.
    configure(0, layout=level([11, 12], [11, 12, 254, 254]) + child)
    quick = probe(pictures).splitlines()
    assert [r.split('|')[-1] for r in quick] == ['NSFWZip.Extract.11', 'NSFWZip.Extract.12', ''], quick
    assert quick[-1] == '0|--|' and probe(pictures, '--existing-separator').splitlines() == quick
    configure(0, layout=level([], []) + child)
    assert not probe(pictures) and probe(pictures, '--existing-separator').splitlines() == ['0|--|']
    configure(1, layout=level([27], [27]) + child)
    assert not probe(bad)
    print('PASS: Explorer separator after submenu or quick commands, existing line, empty and skipped groups')
    print('PASS: migration, both levels, preview ordering, switches, separators and Windows icons')
    print('PASS: preview, ordering, limits, escapes, empty, damaged, 7z, locked, settings, language, icon')


def engine(lab, binary, viewer):
    source = isolation.preview_engine(binary)
    isolation.require(viewer == source/'viewer.exe' and
                      isolation.digest(viewer) == os.environ.get('NSFW_PREVIEW_VIEWER','').lower(),
                      'Unverified viewer stub')
    work = lab / 'engine'
    work.mkdir()
    (work/'Config').mkdir()
    shutil.copy2(binary, work / 'preview-test.exe')
    shutil.copy2(viewer, work / 'Honeyview.exe')
    shutil.copy2(lab / 'app/7z.dll', work)
    with zipfile.ZipFile(lab / '测试.zip') as z:
        entries = {entry: z.read(entry) for entry in z.namelist()}
    entries['nested/2.bmp'] = entries['10.bmp']
    for name, data in entries.items():
        file = work / name
        file.parent.mkdir(exist_ok=True)
        file.write_bytes(data)
    for fmt, args in [('zip', []), ('zip', ['-p', '-mem=ZipCrypto']),
                      ('zip', ['-p', '-mem=AES256']),
                      ('7z', ['-ms=on']), ('7z', ['-p', '-ms=on'])]:
        source = work / ('sample.' + fmt)
        subprocess.run([lab / 'app/7z.exe', 'a', '-t' + fmt, *args, source, *entries],
                       input=b'PreviewTest\n'*2 if '-p' in args else None, cwd=work, check=True, timeout=15, stdout=subprocess.DEVNULL)
        images = work / 'images'
        images.mkdir()
        subprocess.run([work / 'preview-test.exe', '--menu-preview'], cwd=work,
                       check=True, timeout=15)
        order = ['1.bmp', '2.bmp', '10.bmp', 'nested/2.bmp', 'nested/5.bmp']
        expected = {f'{i:010d} - {Path(name).name}': entries[name] for i, name in enumerate(order, 1)}
        actual = {p.name: p.read_bytes() for p in images.iterdir()}
        assert actual == expected, list(actual)
        print('PASS: direct preview without temp directory or password arguments, fallback contents and order', fmt, args)
        shutil.rmtree(images)
        source.unlink()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='menu-preview-', dir=ROOT / 'build') as tmp:
        run(Path(tmp))
        if len(sys.argv) > 1:
            engine(Path(tmp), Path(sys.argv[1]), Path(sys.argv[2]))
