"""Boundary tests. No GUI, installer or real shell handler is launched."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import winreg

import isolation as lab


class IsolationTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(dir=lab.BUILD, prefix='isolation-unit-')
        self.addCleanup(temp.cleanup)
        self.tmp = Path(temp.name)

    def test_no_profile_inheritance(self):
        source = lab.copy_portable(self.tmp/'source')
        (source/'Config/Passwords.dat').write_bytes(b'synthetic')
        (source/'Config/Settings.dat').write_bytes(b'synthetic')
        (source/'Codecs').mkdir()
        target = lab.copy_portable(self.tmp/'copy', source)
        self.assertEqual(list((target/'Config').iterdir()), [])
        self.assertFalse((target/'Codecs').exists())
        self.assertNotEqual((source/'.test-profile').read_bytes(), (target/'.test-profile').read_bytes())

    def test_reject_installed_and_mixed_payloads(self):
        desktop = lab.ROOT/'dist/NSFW-Zip-x64'
        with self.assertRaises(RuntimeError):
            lab.copy_portable(self.tmp/'bad', desktop)
        for i, name in enumerate(('NSFW-Zip.exe','NSFW-ZipG.exe','NSFW-ZipShell.dll')):
            source = lab.copy_portable(self.tmp/f'source{i}')
            shutil.copyfile(desktop/name, source/name)
            with self.subTest(name=name), self.assertRaises(RuntimeError):
                lab.copy_portable(self.tmp/f'copy{i}', source)
            if i == 1:
                with self.assertRaises(RuntimeError):
                    lab.copy_portable(self.tmp/'bench', source, benchmark=True)

    def test_missing_lab_and_wrong_engine(self):
        with patch.dict(os.environ, SANDBOX=str(self.tmp)), self.assertRaises(RuntimeError):
            lab.release_lab()
        with self.assertRaises(RuntimeError):
            lab.preview_engine(lab.PORTABLE/'NSFW-Zip.exe')
        with patch.object(sys, 'argv', ['test-batch.py', '--faults']), self.assertRaises(RuntimeError):
            lab.copy_portable(self.tmp/'no-faults')

    def test_no_fallback_when_hive_unavailable(self):
        path = self.tmp/'profile.dat'
        with self.assertRaises(OSError):
            lab.open_hive(self.tmp/'nonexistent'/'settings.dat')
        handle = lab.open_hive(path)
        try:
            with winreg.CreateKey(handle.value, r'Software\NSFW-Zip') as key:
                winreg.SetValueEx(key, 'FileCP', 0, winreg.REG_DWORD, 932)
            lab.verify()
        finally:
            winreg.CloseKey(handle.value)
        with self.assertRaises(RuntimeError):
            lab.open_hive(path)

    def test_invalid_directory(self):
        with self.assertRaises(RuntimeError):
            lab.local(self.tmp/'..'/'..'/'dist')
        with self.assertRaises(FileExistsError):
            lab.copy_portable(self.tmp)

    def test_monitor_on_error(self):
        # Simulate a difference in memory, without changing any real value.
        command = 'import isolation; isolation.initial["synthetic"]=1; raise SystemExit(0)'
        run = subprocess.run([sys.executable, '-B', '-c', command], cwd=Path(__file__).parent,
                             capture_output=True)
        self.assertEqual(run.returncode, 2)
        self.assertIn(b'ISOLATION FAILURE', run.stderr)

    def test_optimized_python_blocked(self):
        run = subprocess.run([sys.executable, '-B', '-O', str(Path(lab.__file__)), 'stamps'],
                             capture_output=True)
        self.assertNotEqual(run.returncode, 0)
        self.assertIn(b'PYTHONOPTIMIZE', run.stderr)


if __name__ == '__main__':
    unittest.main()
