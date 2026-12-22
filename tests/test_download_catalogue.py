#!/usr/bin/env python3
"""Verify generated packs in temporary storage; no checked-in downloads required."""
import hashlib
import copy
import tempfile
from unittest.mock import patch
import json
from pathlib import Path
import sys
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/xmp'))
import filmviz_xmp as xmp
sys.path.insert(0, str(ROOT / 'tools/catalogue'))
import generate_catalogue as generator


class CatalogueTests(unittest.TestCase):
    def test_artifacts_and_table_pairing(self):
        recipe = copy.deepcopy(json.loads((ROOT / 'catalogue/basic-v1.json').read_text()))
        self.assertEqual(len(recipe['looks']), 8)
        recipe['looks'] = recipe['looks'][:1]
        recipe['id'] = 'synthetic-test'

        def synthetic_sampler(binary, resources, negative, printing, settings, input_space, output_space, size, threads):
            # Asymmetric channels expose traversal errors; no film renderer runs.
            return xmp.Cube(size, tuple((b/(size-1), r/(size-1), g/(size-1))
                for b in range(size) for g in range(size) for r in range(size)))

        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            resources = root/'resources/profiles/native'
            resources.mkdir(parents=True)
            (resources/'catalog.json').write_text('{}')
            config = root/'recipe.json'
            config.write_text(json.dumps(recipe))
            binary = root/'fixture-sampler'
            binary.write_text('fixture only; never executed')
            binary.chmod(0o755)
            folder = root/'downloads'
            argv = ['generate_catalogue', '--filmviz', str(binary), '--resources', str(root/'resources'),
                    '--catalogue', str(config), '--output', str(folder)]
            with patch.object(sys, 'argv', argv), patch.object(generator, 'sample_native', synthetic_sampler):
                generator.main()
            manifest = json.loads((folder / 'manifest.json').read_text())
            self.assertEqual(recipe, manifest['catalogue'])
            looks = recipe['looks']
            self.assertEqual(len(looks), 1)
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
