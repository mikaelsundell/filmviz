#!/usr/bin/env python3
"""Verify generated packs in temporary storage; no checked-in downloads required."""
import hashlib
import os
import ctypes.util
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
    def test_captureone_icc_and_style_controls(self):
        sys.path.insert(0,str(ROOT/'tools/captureone'))
        from export_styles import capture_one_device_to_adobe_rgb, style_bytes
        import xml.etree.ElementTree as ET
        style=ET.fromstring(style_bytes('Test stock','test.icc','test-uuid'))
        self.assertEqual(style.tag,'SL')
        settings={item.attrib['K']:item.attrib['V'] for item in style}
        self.assertEqual(settings['ICCProfile'],'test.icc')
        self.assertNotIn('Exposure',settings)
        for channel in ('Red', 'Green', 'Blue'):
            self.assertEqual(settings['GradationCurve'+channel], '0,0;1,0.92')
        self.assertEqual(capture_one_device_to_adobe_rgb((0, 0, 0)), (0, 0, 0))
        for guarded, full in zip(capture_one_device_to_adobe_rgb((0.23, 0.46, 0.69)),
                                 capture_one_device_to_adobe_rgb((0.25, 0.5, 0.75))):
            self.assertGreater(full, guarded)
        expected = (0.373436767, 0.564364695, 0.767838928)
        for actual, value in zip(capture_one_device_to_adobe_rgb((0.23, 0.46, 0.69)), expected):
            self.assertAlmostEqual(actual, value, places=6)
        library=os.environ.get('FILMVIZ_LCMS_LIBRARY') or ctypes.util.find_library('lcms2')
        if not library:self.skipTest('Set FILMVIZ_LCMS_LIBRARY for ICC numerical controls')
        from icc_writer import write_icc
        from validate_icc import compare_icc
        with tempfile.TemporaryDirectory() as temporary:
            for label, fn in [('identity',lambda r,g,b:(r,g,b)),
                              ('permutation',lambda r,g,b:(b,r,g))]:
                table=xmp.Cube(33,tuple(fn(r/32,g/32,b/32)
                    for b in range(33) for g in range(33) for r in range(33)))
                path=Path(temporary)/(label+'.icc')
                write_icc(table,path,label,library)
                report=compare_icc(path,table,library)
                # Functional ICC control bound includes Lab CLUT interpolation,
                # not a changed spectral/backend comparison tolerance.
                self.assertLess(report['maximum_absolute'],0.003)

    def test_packages_only_upload_and_checksums(self):
        import generate_packs
        with tempfile.TemporaryDirectory() as temporary:
            out=Path(temporary)
            catalogue=out/'catalogue';catalogue.mkdir()
            names=['filmviz-0.2.0-luts.zip','filmviz-0.2.0-xmp.zip',
                   'filmviz-0.2.0-captureone.costylepack']
            manifest=dict(filmviz_version='0.2.0',archives={},packs={},
                          download_base='https://example.test/filmviz/0.2.0')
            for name in names:
                payload=('fixture '+name).encode()
                (catalogue/name).write_bytes(payload)
                manifest['archives'][name]=dict(bytes=len(payload),sha256=generator.sha(payload))
            (catalogue/'DOWNLOADS.md').write_text('Local browsing only')
            (catalogue/'files').mkdir()
            (catalogue/'files/look.xmp').write_text('Local asset')
            upload=out/'upload';upload.mkdir()
            (upload/'stale.txt').write_text('Previous generated output')
            with self.assertRaises(FileExistsError):
                generate_packs.publish_upload(out,catalogue,manifest)
            generate_packs.publish_upload(out,catalogue,manifest,overwrite=True)
            expected=set(names+['manifest.json','SHA256SUMS'])
            self.assertEqual({p.name for p in upload.iterdir()},expected)
            sums=(upload/'SHA256SUMS').read_text().splitlines()
            self.assertEqual(len(sums),4)
            self.assertEqual({line.split('  ',1)[1] for line in sums},expected-{'SHA256SUMS'})
            for line in sums:
                digest,name=line.split('  ',1)
                self.assertEqual(digest,generator.sha((upload/name).read_bytes()))
            self.assertTrue((catalogue/'files/look.xmp').exists())
            self.assertEqual(json.loads((upload/'manifest.json').read_text())['upload_layout'],'packages-only')
            with zipfile.ZipFile(out/'filmviz-0.2.0-upload.zip') as archive:
                self.assertEqual(set(archive.namelist()),expected)
                for name in expected:self.assertEqual(archive.read(name),(upload/name).read_bytes())
            previous=(upload/'SHA256SUMS').read_bytes()
            (catalogue/names[0]).write_bytes(b'corrupted')
            with self.assertRaises(ValueError):
                generate_packs.publish_upload(out,catalogue,manifest,overwrite=True)
            self.assertEqual((upload/'SHA256SUMS').read_bytes(),previous)

    def test_legacy_upload_migrates_to_local_catalogue(self):
        import generate_packs
        with tempfile.TemporaryDirectory() as temporary:
            out=Path(temporary);upload=out/'upload'
            (upload/'files').mkdir(parents=True)
            (upload/'manifest.json').write_text('{}')
            (upload/'files/look.cube').write_bytes(b'fixture')
            catalogue=generate_packs.local_catalogue(out)
            self.assertEqual((catalogue/'files/look.cube').read_bytes(),b'fixture')
            self.assertTrue((upload/'files/look.cube').exists())

    def test_public_link_check_uses_upload_prefix(self):
        import generate_packs
        import urllib.request
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            names=['filmviz-0.2.0-luts.zip','filmviz-0.2.0-xmp.zip',
                   'filmviz-0.2.0-captureone.costylepack']
            (root/'manifest.json').write_text(json.dumps(dict(
                archives={name:{} for name in names},download_base='https://example.test/filmviz/0.2.0/')))
            class Response:
                status=200
                def __enter__(self):return self
                def __exit__(self,*args):pass
            def head(request,timeout):
                self.assertEqual(request.get_method(),'HEAD')
                self.assertTrue(request.full_url.startswith('https://example.test/filmviz/0.2.0/'))
                return Response()
            with patch.object(urllib.request,'urlopen',side_effect=head):
                result=generate_packs.check_download_links(root)
            self.assertEqual(len(result),5)
            self.assertTrue(all(row['status']==200 for row in result))

    def test_artifacts_and_table_pairing(self):
        recipe = copy.deepcopy(json.loads((ROOT / 'catalogue/basic-v1.json').read_text()))
        self.assertEqual(len(recipe['looks']), 8)
        recipe['looks'] = recipe['looks'][:1]
        recipe['id'] = 'synthetic-test'

        def synthetic_sampler(binary, resources, negative, printing, settings, input_space, output_space, size, threads, **options):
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

    def test_showcase_bundles_and_adobe_sampling(self):
        recipe = json.loads((ROOT / 'catalogue/showcase-v1.json').read_text())
        recipe['looks'] = recipe['looks'][:1]
        recipe.pop('include_inventory', None)
        calls = []
        def sampler(binary, resources, negative, printing, settings, source, output, size, threads, **options):
            calls.append((source, output))
            return xmp.Cube(size, tuple((b/(size-1), r/(size-1), g/(size-1))
                for b in range(size) for g in range(size) for r in range(size)))
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            native = root/'resources/profiles/native'
            native.mkdir(parents=True)
            (native/'catalog.json').write_text('{}')
            config = root/'recipe.json'
            config.write_text(json.dumps(recipe))
            binary = root/'sampler'
            binary.write_text('fixture'); binary.chmod(0o755)
            output = root/'upload'
            argv = ['generate_catalogue', '--filmviz', str(binary), '--resources', str(root/'resources'),
                    '--catalogue', str(config), '--output', str(output)]
            with patch.object(sys, 'argv', argv), patch.object(generator, 'sample_native', sampler):
                generator.main()
            self.assertIn(('Gamma 2.2 Encoded AdobeRGB', 'Gamma 2.2 Encoded AdobeRGB'), calls)
            manifest = json.loads((output/'manifest.json').read_text())
            self.assertEqual(len(manifest['archives']), 2)
            self.assertNotIn('adobe-srgb', manifest['packs'])
            b = xmp.inspect_file(output/'files/adobe-adobergb/vision3-50d-to-kodak-2383-adobergb.xmp')
            self.assertEqual(b['name'], recipe['looks'][0]['name'])
            self.assertIn('Mikael Sundell', b['copyright'])
            self.assertEqual(b['contact'], 'https://github.com/mikaelsundell/filmviz')
            self.assertFalse(b['description'].startswith('{'))
            self.assertEqual(b['name'], recipe['looks'][0]['name'])
            self.assertEqual((b['metadata']['primaries'], b['metadata']['gamma']), (1, 3))
            with zipfile.ZipFile(output/generator.archive_name(recipe, 'xmp', generator.filmviz_version())) as archive:
                self.assertFalse(any(name.startswith('adobe-srgb/') for name in archive.namelist()))
                self.assertIn('vision3-50d-to-kodak-2383-adobergb.xmp', archive.namelist())
                self.assertEqual(len(json.loads(archive.read('manifest.json'))['packs']), 1)
            links = (output/'DOWNLOADS.md').read_text()
            self.assertIn(recipe['publish_base'].replace('{version}', generator.filmviz_version())+'/files/adobe-adobergb/vision3-50d-to-kodak-2383-adobergb.xmp', links)
            for line in (output/'SHA256SUMS').read_text().splitlines():
                digest, name = line.split('  ', 1)
                self.assertEqual(hashlib.sha256((output/name).read_bytes()).hexdigest(), digest)

    def test_gallery_upload_excludes_stale_outputs(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest = dict(archives={}, packs={}, gallery_archive='filmviz-gallery.zip')
            for name in ['manifest.json', 'DOWNLOADS.md', 'SHA256SUMS', 'filmviz-gallery.zip',
                         'gallery/index.html', 'gallery/logo.png', 'gallery/jonas-families.jpg',
                         'gallery/images/jonas.jpg', 'gallery/horse-families.jpg',
                         'unpacked-old-xmp/stale.xmp']:
                path = root/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('fixture')
            (root/'gallery/manifest.json').write_text(json.dumps(dict(
                strips=['jonas-families.jpg'], images=[dict(file='images/jonas.jpg')])))
            paths = generator.showcase_files(root, manifest)
            names = [path.relative_to(root).as_posix() for path in paths]
            self.assertIn('filmviz-gallery.zip', names)
            self.assertIn('gallery/images/jonas.jpg', names)
            self.assertNotIn('gallery/horse-families.jpg', names)
            self.assertNotIn('unpacked-old-xmp/stale.xmp', names)
            import io
            with zipfile.ZipFile(io.BytesIO(generator.zip_bytes(root, paths))) as archive:
                self.assertEqual(set(archive.namelist()), set(names))

    def test_lut_names_identify_print_and_domain(self):
        look = dict(id='vision3-500t', negative='kodak-500t', print='kodak-2383')
        self.assertEqual(generator.asset_filename(look, 'resolve-logc3-rec709'),
                         'vision3-500t-to-kodak-2383-logc3-rec709.cube')
        self.assertEqual(generator.asset_filename(look, 'adobe-srgb'),
                         'vision3-500t-to-kodak-2383-srgb.xmp')
        self.assertEqual(generator.asset_filename(look, 'adobe-adobergb'),
                         'vision3-500t-to-kodak-2383-adobergb.xmp')
        self.assertNotEqual(generator.asset_filename(look, 'resolve-logc3-rec709'),
                            generator.asset_filename(look, 'resolve-logc3-ap0'))
        reversal = dict(id='ektachrome-100d', negative='ekt100d5285', print='none')
        self.assertEqual(generator.asset_filename(reversal, 'resolve-logc3-ap0'),
                         'ektachrome-100d-no-print-logc3-ap0.cube')
        printing = dict(id='print-kodak-2393', negative='verita-200d', print='kodak-2393', family='Colour print')
        self.assertEqual(generator.asset_filename(printing, 'resolve-logc3-rec709'),
                         'verita-200d-to-kodak-2393-logc3-rec709.cube')

    def test_archives_exclude_local_metadata(self):
        import io
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder/'look.cube').write_bytes(b'fixture')
            (folder/'.DS_Store').write_bytes(b'local metadata')
            hidden=folder/'.local'
            hidden.mkdir()
            (hidden/'scratch').write_bytes(b'local metadata')
            with zipfile.ZipFile(io.BytesIO(generator.zip_bytes(folder))) as archive:
                self.assertEqual(archive.namelist(), ['look.cube'])

    def test_upload_excludes_unpacked_copies(self):
        import io
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            manifest = dict(archives={'pack.zip': {}}, packs={})
            for name in ('manifest.json', 'DOWNLOADS.md', 'SHA256SUMS', 'pack.zip', 'unpacked/old.xmp'):
                path=folder/name
                path.parent.mkdir(parents=True,exist_ok=True)
                path.write_bytes(b'fixture')
            files=generator.showcase_files(folder,manifest)
            with zipfile.ZipFile(io.BytesIO(generator.zip_bytes(folder,files))) as archive:
                self.assertNotIn('unpacked/old.xmp',archive.namelist())
                self.assertIn('pack.zip',archive.namelist())

    def test_inventory_coverage_and_pairings(self):
        recipe = json.loads((ROOT / 'catalogue/showcase-v1.json').read_text())
        expanded = generator.resolve_catalogue(recipe, ROOT / 'resources')
        stocks = json.loads((ROOT / 'resources/profiles/native/catalog.json').read_text())['profiles']
        policies = json.loads((ROOT / 'resources/profiles/renderer-policies.json').read_text())['policies']
        printing = {p['identifier']: p['stock'] for p in policies
                    if any(s['id'] == p['stock'] and s['function'] == 'print' for s in stocks)}
        represented = {look['stock'] for look in expanded['looks']}
        represented.update(printing[look['print']] for look in expanded['looks'] if look['print'] != 'none')
        self.assertEqual(represented, {stock['id'] for stock in stocks})
        self.assertEqual(len(expanded['looks']), len({look['id'] for look in expanded['looks']}))
        for stock in stocks:
            if stock['function'] == 'print':
                continue
            look = next(l for l in expanded['looks'] if l['stock'] == stock['id'])
            expected = ('none' if stock['function'] == 'reversal' else
                        'kodak-2302' if stock['image_type'] == 'monochrome' else 'kodak-2383')
            self.assertEqual(look['print'], expected)
            default = min((p for p in policies if p['stock'] == stock['id']), key=lambda p:p['selector_index'])
            self.assertEqual(look['negative'], default['identifier'])
        with tempfile.TemporaryDirectory() as temporary:
            cmake = Path(temporary)/'CMakeLists.txt'
            cmake.write_text('project(\n filmviz\n VERSION 3.12.7\n LANGUAGES CXX\n)')
            version = generator.filmviz_version(cmake)
            self.assertEqual(version, '3.12.7')
            self.assertEqual(generator.archive_name(recipe, 'luts', version), 'filmviz-3.12.7-luts.zip')


if __name__ == '__main__':
    unittest.main()
