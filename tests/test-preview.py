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

    def configure(enabled, language='zh-cn'):
        hive = ctypes.c_void_p()
        status = REG.RegLoadAppKeyW(str(config / 'Settings.dat'), ctypes.byref(hive),
                                    winreg.KEY_ALL_ACCESS, 0, 0)
        if status:
            raise ctypes.WinError(status)
        try:
            with winreg.CreateKey(hive.value, r'Software\NSFW-Zip') as key:
                winreg.SetValueEx(key, 'Lang', 0, winreg.REG_SZ, language)
                if enabled is not None:
                    winreg.SetValueEx(key, 'MenuPreview', 0, winreg.REG_DWORD, enabled)
                with winreg.CreateKey(key, 'Options') as options:
                    winreg.SetValueEx(options, 'MenuIcons', 0, winreg.REG_DWORD, 1)
        finally:
            REG.RegCloseKey(hive)

    def menu(path):
        before = path.read_bytes()
        result = subprocess.check_output([PROBE, app / 'NSFW-ZipShell.dll', path,
                                          '--check-logo'], encoding='utf-8', timeout=5)
        assert before == path.read_bytes()
        assert 'NSFWZipOpen' in result, result
        rows = [r for r in result.splitlines() if '|NSFWZip.Preview.' in r]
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

    configure(None)
    pictures = make('测试', ['10.bmp', '2.bmp', '1.bmp', 'nested/5.bmp', '说明.txt'])
    rows = menu(pictures)
    print(rows)
    assert '5 个文件' in rows[0] and '232.0 B' in rows[0]
    assert rows[1:] == ['nested\\', '1.bmp', '2.bmp', '10.bmp', '说明.txt']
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
    assert 'Archive contents' in menu(pictures)[0]
    print('PASS: preview, ordering, limits, escapes, empty, damaged, 7z, locked, settings, language, icon')


def engine(lab, binary):
    work = lab / 'engine'
    work.mkdir()
    shutil.copy2(binary, work / 'preview-test.exe')
    shutil.copy2(lab / 'app/7z.dll', work)
    with zipfile.ZipFile(lab / '测试.zip') as z:
        entries = {entry: z.read(entry) for entry in z.namelist()}
    entries['nested/2.bmp'] = entries['10.bmp']
    for name, data in entries.items():
        file = work / name
        file.parent.mkdir(exist_ok=True)
        file.write_bytes(data)
    for fmt, args in [('zip', []), ('7z', ['-ms=on']), ('7z', ['-pPreviewTest', '-ms=on'])]:
        source = work / 'sample.7z'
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
        print('PASS: image contents, order, selection, duplicate names and filtering', fmt, args)
        shutil.rmtree(images)
        source.unlink()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='menu-preview-', dir=ROOT / 'build') as tmp:
        run(Path(tmp))
        if len(sys.argv) > 1:
            engine(Path(tmp), Path(sys.argv[1]))
