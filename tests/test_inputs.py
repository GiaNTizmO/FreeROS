import importlib.util
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('build', Path(__file__).resolve().parents[1]/'build.py')
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)

class Inputs(unittest.TestCase):
    def test_bad_input_before_commands(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)/'mikrotik-7.24.8-arm64.iso'
            for size in (0, 74801151, 74801152, 74801153):
                with self.subTest(size=size), p.open('wb') as f:
                    f.truncate(size)
                with patch('sys.argv',['build.py',str(p)]), patch.object(build.sp,'run') as run:
                    with self.assertRaises(SystemExit) as exc:
                        build.main()
                    self.assertEqual(exc.exception.code, 2)
                    run.assert_not_called()

    def test_boot_sources_are_pinned(self):
        for url, digest in (build.BOOT, build.DEB):
            self.assertTrue(url.startswith('https://'))
            self.assertEqual(len(bytes.fromhex(digest)),32)

    def test_actual_checksum(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'test'
            p.write_bytes(b'abc')
            build.verify(p,'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad')
            with self.assertRaises(ValueError):
                build.verify(p,build.ISO)
