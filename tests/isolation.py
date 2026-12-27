"""Shared Windows test boundary. No user setting values or credentials are read."""
import atexit
import csv
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
import winreg

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
PORTABLE = ROOT / 'dist/NSFW-Zip-x64-Portable'


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def local(path, parent=BUILD):
    """Reject redirected destinations before creating/copying/deleting anything."""
    path = Path(path).absolute()
    require(path.resolve() == path and path.is_relative_to(parent) and '..' not in path.parts,
            f'Outside the test workspace or redirected: {path}')
    return path


def stamps():
    result = {}
    for product in ('NSFW-Zip', '7-Zip'):
        for sub in ('', r'\Options', r'\FM', r'\Extraction', r'\Compression', r'\FM\Columns'):
            name = 'Software\\' + product + sub
            result[name] = None
    for product in ('NSFW-Zip','NSFW-Zip-Portable','7-Zip'):
        for entry in ('*', 'Directory', 'Folder', 'Drive'):
            result[fr'Software\Classes\{entry}\shellex\ContextMenuHandlers\{product}'] = None
        result[fr'Software\Microsoft\Windows\CurrentVersion\Uninstall\{product}'] = None
    for ext in ('zip','7z','rar'):
        for prefix in ('', 'NSFW-Zip', 'NSFW-Zip-Portable', '7-Zip'):
            result[fr'Software\Classes\{prefix}.{ext}'] = None
    for clsid in ('B17AAF26-905B-482A-ACAB-A9517E0682D0', '72E34D35-C36F-4A81-9458-D17DE7E8A4DA'):
        result[fr'Software\Classes\CLSID\{{{clsid}}}\InprocServer32'] = None
    for name in result:
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, name, 0, winreg.KEY_QUERY_VALUE) as key:
                result[name] = winreg.QueryInfoKey(key)
        except FileNotFoundError:
            pass
    for path in (Path(os.environ['LOCALAPPDATA'])/'NSFW-Zip/Passwords.dat',
                 PORTABLE/'Config/Settings.dat', PORTABLE/'Config/Passwords.dat'):
        try:
            info = path.stat()
            result[str(path)] = info.st_size, info.st_mtime_ns
        except FileNotFoundError:
            result[str(path)] = None
    return result


def verify():
    current = stamps()
    changed = [name for name in initial if current[name] != initial[name]]
    require(not changed, 'Host settings changed. Stop tests, do not restore automatically: ' + str(changed))


def on_exit():
    try:
        verify()
    except BaseException as exc:
        print('ISOLATION FAILURE:', exc, file=sys.stderr, flush=True)
        os._exit(2)  # exceptions from ordinary atexit handlers would report success


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_portable(binary):
    data = binary.read_bytes()
    require(b'RegLoadAppKeyW' in data and all(t.encode('utf-16le') in data
            for t in ('Settings.dat', '\\Config', 'NSFW-Zip Portable')),
            f'Not an isolated portable component: {binary.name}')


def copy_portable(dest, source=None, *, benchmark=False):
    dest = local(dest)
    source = Path(source or PORTABLE).absolute()
    require(source.resolve() == source, 'Redirected test source')
    if source != PORTABLE:
        local(source)
    # Never copy Config, plugins, file histories or an installed password vault.
    dest.mkdir()
    for name in ('NSFW-Zip.exe','NSFW-ZipG.exe','NSFW-ZipShell.dll','7z.exe','7z.dll',
                 'Lang/zh-cn.txt','Lang/en.ttt'):
        src, target = source/name, dest/name
        if benchmark and name not in ('NSFW-ZipG.exe','7z.dll'):
            continue
        require(src.resolve() == src and src.is_file(), f'Invalid component: {src}')
        target.parent.mkdir(exist_ok=True)
        shutil.copyfile(src, target)
        if name.startswith('NSFW-'):
            check_portable(target)
        if not benchmark and digest(target) != digest(PORTABLE/name):
            require(name == 'NSFW-ZipG.exe' and sys.argv[1:] == ['--faults'] and
                    re.fullmatch('faults-[a-f0-9]{32}',source.parent.name) and
                    source.parent.parent == BUILD and source.name == 'app' and
                    digest(target) == os.environ.get('NSFW_FAULT_ENGINE','').lower() and
                    'NSFW_TEST_LOG'.encode('utf-16le') in target.read_bytes(),
                    f'Unexpected replacement: {name}')
    if not benchmark and '--faults' in sys.argv:
        require(digest(dest/'NSFW-ZipG.exe') != digest(PORTABLE/'NSFW-ZipG.exe'),
                'Fault simulation requires scripts/test-batch.ps1 -Faults')
    (dest/'Config').mkdir()
    (dest/'.test-profile').write_bytes((str(dest)+'|portable').encode('utf-16le'))
    return dest


def open_hive(path):
    path = local(path)
    require(not path.exists(), 'Expected a fresh settings file')
    key = ctypes.c_void_p()
    rc = ctypes.windll.advapi32.RegLoadAppKeyW(str(path), ctypes.byref(key), winreg.KEY_ALL_ACCESS, 0, 0)
    if rc or not key.value:
        raise ctypes.WinError(rc)
    return key


def upstream(dest):
    dest = local(dest)
    choices = [p for p in BUILD.glob('test-upstream-*') if (p/'SHA256.csv').is_file()]
    require(choices, 'Run scripts/build-test-upstream.ps1 first')
    work = local(max(choices, key=lambda p:(p/'SHA256.csv').stat().st_mtime_ns))
    with (work/'SHA256.csv').open(encoding='utf-8-sig') as file:
        hashes = {row['File']:row['Hash'].lower() for row in csv.DictReader(file)}
    dest.mkdir()
    for name in ('7z.exe','7z.dll','7zG.exe','7zFM.exe','7-zip.dll'):
        path = Path(shutil.copyfile(local(work/'app'/name), dest/name))
        require(digest(path) == hashes[name], 'Upstream test files changed')
        if name not in ('7z.exe','7z.dll'):
            data = path.read_bytes()
            require(all(t.encode('utf-16le') in data for t in ('UpstreamTest.dat','7-Zip-UpstreamTest')),
                    'Upstream GUI lacks test profile support')
    (dest/'.test-profile').write_bytes((str(dest)+'|upstream').encode('utf-16le'))
    return dest


def release_lab():
    lab = local(os.environ['SANDBOX'])
    token = lab.name[8:]
    require(lab.parent == BUILD and re.fullmatch('release-[0-9a-f]{32}', lab.name)
            and (lab/'LAB').read_text() == token, 'Run scripts/test-release.ps1')
    for key, path in [('NSFW_LAB_SETUP',next((lab/'out').glob('*-x64.exe'))),
                      ('NSFW_LAB_PREVIOUS',lab/'previous-setup.exe')]:
        if path.exists():
            require(digest(local(path)) == os.environ.get(key,'').lower(), 'Unexpected installer')
    return lab


def preview_engine(path):
    path = local(path)
    lab = path.parents[5]
    require(lab.parent == BUILD and re.fullmatch('preview-engine-[0-9a-f]{32}',lab.name)
            and path == lab/'CPP/7zip/UI/FileManager/x64/NSFW-Zip.exe'
            and digest(path) == os.environ.get('NSFW_PREVIEW_ENGINE','').lower(),
            'Expected a disposable preview build')
    check_portable(path)
    return lab


require(__debug__, 'Never run tests with Python -O or PYTHONOPTIMIZE')
local(BUILD)
initial = stamps()
atexit.register(on_exit)
if __name__ == '__main__':
    if sys.argv[1:] == ['stamps']:
        print(json.dumps(initial, sort_keys=True))
    elif len(sys.argv) == 3 and sys.argv[1] == 'upstream':
        upstream(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'language':
        app = local(sys.argv[2])
        require(app.parent.parent == BUILD and re.fullmatch('window-test-[0-9a-f]{32}',app.parent.name)
                and app.name == 'app' and sys.argv[3] in ('zh-cn','-'), 'Expected a window test')
        check_portable(app/'NSFW-Zip.exe')
        path = local(app/'Config/Settings.dat')
        require(path.is_file() and path.stat().st_nlink == 1, 'Invalid settings path')
        handle = ctypes.c_void_p()
        rc = ctypes.windll.advapi32.RegLoadAppKeyW(str(path),ctypes.byref(handle),winreg.KEY_ALL_ACCESS,0,0)
        if rc or not handle.value:
            raise ctypes.WinError(rc)
        with winreg.CreateKey(handle.value,r'Software\NSFW-Zip') as key:
            winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,sys.argv[3])
        winreg.CloseKey(handle.value)
    elif len(sys.argv) == 3 and sys.argv[1] == 'portable':
        copy_portable(sys.argv[2])
    else:
        raise SystemExit('Expected stamps, upstream <dest> or portable <dest>')
