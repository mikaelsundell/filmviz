#!/usr/bin/env python3
"""Verify shipped downloads against manifests and paired embedded RGB tables."""
import hashlib
import json
from pathlib import Path
import sys
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/xmp'))
import filmviz_xmp as xmp


class CatalogueTests(unittest.TestCase):
    def test_artifacts_and_table_pairing(self):
        folder = ROOT / 'downloads/basic-v1'
        manifest = json.loads((folder / 'manifest.json').read_text())
        recipe = json.loads((ROOT / 'catalogue/basic-v1.json').read_text())
        self.assertEqual(recipe, manifest['catalogue'])
        looks = recipe['looks']
        self.assertEqual(len(looks), 8)
        self.assertEqual(len(manifest['archives']), 4)
        for line in (folder / 'SHA256SUMS').read_text().splitlines():
            digest, name = line.split('  ', 1)
            self.assertEqual(hashlib.sha256((folder / name).read_bytes()).hexdigest(), digest)
        table = (folder / 'DOWNLOADS.md').read_text()
        base = ''
        for key, variant in manifest['packs'].items():
            for item in variant['files']:
                self.assertIn(base + 'files/' + key + '/' + item['file'], table)
        for name in manifest['archives']:
            self.assertIn(base + name, table)
        embedded = {}
        paired = {}
        for name, archive in manifest['archives'].items():
            data = (folder / name).read_bytes()
            self.assertEqual(len(data), archive['bytes'])
            self.assertEqual(hashlib.sha256(data).hexdigest(), archive['sha256'])
            with zipfile.ZipFile(folder / name) as pack:
                subset = json.loads(pack.read('manifest.json'))
                self.assertEqual(len(subset['packs']), 1)
                key, variant = next(iter(subset['packs'].items()))
                self.assertEqual(variant, manifest['packs'][key])
                self.assertEqual(len(variant['files']), len(looks))
                for item in variant['files']:
                    payload = pack.read(item['file'])
                    self.assertEqual(hashlib.sha256(payload).hexdigest(), item['sha256'])
                    look = item['look']['id']
                    if key == 'adobe-srgb':
                        decoded = xmp.inspect_bytes(payload)
                        self.assertEqual(decoded['metadata']['gamma'], 1)
                        self.assertEqual(decoded['metadata']['primaries'], 0)
                        self.assertEqual(decoded['metadata']['size'], 32)
                        embedded[look] = decoded['samples']
                    elif key == 'resolve-srgb':
                        rows = [line.split() for line in payload.decode().splitlines() if line and line[0] in '-.0123456789']
                        self.assertEqual(len(rows), 32 ** 3)
                        paired[look] = [tuple(map(float, row)) for row in rows]
        self.assertEqual(set(embedded), set(paired))
        for look, samples in embedded.items():
            maximum_error = max(abs(value / 65535 - paired[look][(b * 32 + g) * 32 + r][c])
                                for r in range(32) for g in range(32) for b in range(32)
                                for c, value in enumerate(samples[(r * 32 + g) * 32 + b]))
            self.assertLess(maximum_error, 1e-9)


if __name__ == '__main__':
    unittest.main()
