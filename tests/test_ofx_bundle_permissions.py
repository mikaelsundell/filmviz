#!/usr/bin/env python3
"""Prevent administrator-owned OFX resources becoming unreadable after copying."""
from pathlib import Path
import os
import stat
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

@unittest.skipIf(os.name == 'nt', 'POSIX bundle permissions')
class BundlePermissions(unittest.TestCase):
    def test_private_resources_become_runtime_readable(self):
        with tempfile.TemporaryDirectory() as temporary:
            bundle = Path(temporary)/'FilmViz.ofx.bundle'
            binary = bundle/'Contents/MacOS/FilmViz.ofx'
            resource = bundle/'Contents/Resources/filmviz/profiles/native/catalog.json'
            for path in [binary, resource]:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b'fixture')
            binary.chmod(0o700)
            resource.chmod(0o600)
            resource.parent.chmod(0o700)
            subprocess.run(['/bin/sh', str(ROOT/'ofx/scripts/normalize_bundle_permissions.sh'), str(bundle)], check=True)
            self.assertEqual(resource.read_bytes(), b'fixture')
            self.assertEqual(stat.S_IMODE(resource.stat().st_mode), 0o644)
            self.assertEqual(stat.S_IMODE(resource.parent.stat().st_mode), 0o755)
            self.assertEqual(stat.S_IMODE(binary.stat().st_mode), 0o755)
            self.assertFalse(resource.stat().st_mode & (stat.S_IWGRP|stat.S_IWOTH))

if __name__ == '__main__':
    unittest.main()
