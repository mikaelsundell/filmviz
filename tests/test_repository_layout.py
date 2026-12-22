#!/usr/bin/env python3
"""Public runtime boundaries, portable metadata and first-party source banners."""
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]


class RepositoryLayout(unittest.TestCase):
    def test_analysis_directories_are_not_public_inputs(self):
        for name in ['working', 'archive', 'reviews', 'analysis', 'downloads', 'gallery/stock-families']:
            self.assertEqual(subprocess.run(['git', 'check-ignore', '-q', '--no-index', name+'/example.tmp'], cwd=ROOT).returncode, 0)
        self.assertFalse((ROOT/'tools/profile_import/import_profiles.py').exists())
        gallery = (ROOT/'tools/profile_import/review_stock_families.py').read_text()
        self.assertNotIn('--source-root', gallery)

    def test_runtime_packages_have_no_source_file_pointers(self):
        spec = importlib.util.spec_from_file_location('fixture_codec', ROOT/'tests/compact_profile_fixture.py')
        codec = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(codec)
        for path in (ROOT/'resources/profiles/native').glob('*.fvprofile'):
            metadata = codec.decode(path.read_bytes())[2]
            self.assertNotIn('sources', metadata)
            self.assertNotIn('audit_ref', metadata)
            text = json.dumps(metadata)
            self.assertNotRegex(text, r'/(?:Users|Volumes|private/var|home)/')
            self.assertNotIn('file'+':/'+'/', text)
            for group in metadata['measurement_groups']:
                self.assertNotIn('axis_evidence_ref', group)
                for series in group['series']:
                    self.assertNotIn('source_refs', series)

    def test_first_party_cpp_banners(self):
        for base in ['sources', 'ofx', 'python', 'examples', 'tests']:
            for path in (ROOT/base).rglob('*'):
                if path.suffix not in ['.cpp', '.h', '.hpp', '.mm', '.cxx', '.metal', '.cl']:
                    continue
                lines = path.read_text().splitlines()
                with self.subTest(path=str(path.relative_to(ROOT))):
                    self.assertEqual(lines[0], '// SPDX-License-Identifier: BSD-3-Clause')
                    self.assertRegex(lines[1], r'^// Copyright \(c\) \d{4}(?: - (?:present|\d{4}))? Mikael Sundell$')
                    self.assertEqual(lines[2], '// https://github.com/mikaelsundell/filmviz')


if __name__ == '__main__':
    unittest.main()
