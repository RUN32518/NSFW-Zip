"""Probe the portable shell extension with generated fixtures and a private hive."""
import ctypes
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
    app = Path(shutil.copytree(ROOT / 'dist/NSFW-Zip-x64-Portable', lab / 'app',
                               ignore=shutil.ignore_patterns('Config')))
    config = app / 'Config'
    config.mkdir()

    def configure(enabled, language='zh-cn', layout=None, tree=0, limit=6):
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
                with winreg.CreateKey(key, 'Options') as options:
                    winreg.SetValueEx(options, 'MenuIcons', 0, winreg.REG_DWORD, 1)
        finally:
            REG.RegCloseKey(hive)

    def menu(path, raw=False):
        before = path.read_bytes()
        result = subprocess.check_output([PROBE, app / 'NSFW-ZipShell.dll', path,
                                          '--check-logo'], encoding='utf-8', timeout=5)
        assert before == path.read_bytes()
        assert 'NSFWZipOpen' in result, result
        if raw:
            return result.splitlines()
        top = [r for r in result.splitlines() if r.startswith('0|')]
        rows = [r for r in top if '|NSFWZip.Preview.' in r]
        if rows:
            assert top[-1] == '0|--|' and top[-2] == rows[-1], top
            assert top[top.index(rows[0]) - 1] == '0|--|', top
        for i, row in enumerate(rows):
            assert row.startswith('0|') and row.endswith('|NSFWZip.Preview.' + str(i)), row
        return [row.split('|')[1].strip() for row in rows]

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
    tree = menu(pictures)
    assert tree[1:3] == ['nested', '└─ 5.bmp'] and len(tree) == 7, tree
    configure(1, tree=1, limit=3)
    tree = menu(make('tree', ['A/B/20.bmp', 'A/B/1.bmp', 'A/C/', 'Z.txt']))
    assert tree[1:] == ['A', '└─ B', '└─ 1.bmp'] and '…' in tree[0], tree
    configure(1, tree=1, limit=6)
    tree = menu(lab / 'tree.zip')
    assert tree[1:] == ['A', '├─ B', '│  ├─ 1.bmp', '│  └─ 20.bmp', '└─ C', 'Z.txt'], tree
    configure(1, limit=1)
    assert menu(pictures)[1:] == ['nested']
    configure(1, limit=30)
    assert len(menu(make('thirty', [f'{n}.bmp' for n in range(40)]))) == 31
    configure(None)
    rows = menu(pictures)
    print(rows)
    assert rows[0].startswith('压缩文件预览 · 5 个文件') and '232.0 B' in rows[0]
    assert rows[1:] == ['nested', '1.bmp', '2.bmp', '10.bmp', '说明.txt']
    one = menu(make('single', ['作品/', '作品/10.bmp', '作品/2.bmp']))
    assert one[1:] == ['作品\\2.bmp', '作品\\10.bmp'], one
    many = menu(make('many', [f'{n}.bmp' for n in range(11, 0, -1)]))
    assert '11 个文件' in many[0] and '…' in many[0]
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
        args = ['-mhe=on', '-pTestPreview'] if locked else []
        subprocess.run([app / '7z.exe', 'a', *args, archive, pictures.name], cwd=lab,
                       stdout=subprocess.DEVNULL, check=True, timeout=10)
        rows = menu(archive)
        assert (not rows if locked else rows[1:] == [pictures.name]), rows
    configure(0)
    assert not menu(pictures)
    configure(1, 'en')
    assert 'Archive preview' in menu(pictures)[0]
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
    assert '|NSFWZip.SubPreview.0' in entries[1] and entries[-1].endswith('|NSFWZipOpen'), entries
    configure(0, layout=level([26,27], [27,254,26]) + child)
    entries = menu(pictures, True)
    assert '|NSFWZip.Preview.0' in entries[0] and 'Portable' in entries[7], entries
    assert sum('Preview.' in row for row in entries)==12
    configure(1, layout=level([26], [26]) + level([16], [16], True))
    assert not any('Preview.' in row for row in menu(pictures, True))
    print('PASS: migration, both levels, preview ordering, switches, separators and Windows icons')
    print('PASS: preview, ordering, limits, escapes, empty, damaged, 7z, locked, settings, language, icon')


def engine(lab, binary, viewer):
    work = lab / 'engine'
    work.mkdir()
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
    for fmt, args in [('zip', []), ('zip', ['-pPreviewTest', '-mem=ZipCrypto']),
                      ('zip', ['-pPreviewTest', '-mem=AES256']),
                      ('7z', ['-ms=on']), ('7z', ['-pPreviewTest', '-ms=on'])]:
        source = work / ('sample.' + fmt)
        subprocess.run([lab / 'app/7z.exe', 'a', '-t' + fmt, *args, source, *entries],
                       cwd=work, check=True, timeout=15, stdout=subprocess.DEVNULL)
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
