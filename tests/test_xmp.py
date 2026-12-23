#!/usr/bin/env python3
"""Independent wire-format vectors, channel order, bounds and file semantics."""
import itertools
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/xmp'))
import filmviz_xmp as xmp
from export_xmp import export


class XmpTests(unittest.TestCase):
    def test_public_wire_vectors(self):
        identity, _ = xmp.make_raw(32, lambda rgb: rgb)
        self.assertEqual(len(identity), 196652)
        self.assertEqual(xmp.fingerprint(identity), '77BE64D4F82619186F4C957E220AE2F6')
        permutation, _ = xmp.make_raw(32, lambda rgb: (rgb[2], rgb[0], rgb[1]))
        self.assertEqual(xmp.fingerprint(permutation), 'E63A00FA144BDFE91B6842E2635885EF')
        predicted = bytearray(struct.pack('<4I', 1, 1, 3, 32))
        predicted.extend(b'\0' * (6 * 32 ** 3))
        predicted.extend(struct.pack('<3Idd', 0, 1, 0, 0., 2.))
        self.assertEqual(xmp.fingerprint(predicted), 'B0912F4FB35FF98830572B89E53DCA4F')
        self.assertEqual(xmp.encode85(b'\x01\x00\x00\x00'), '10000')
        self.assertEqual(xmp.decode85('01000'), b'\x55\x00\x00\x00')

    def test_independent_decode_and_predictor_wrap(self):
        for size in (2, 3, 17, 32):
            raw, _ = xmp.make_raw(size, lambda rgb: (rgb[2], rgb[0], rgb[1]))
            # Decode without the production raw decoder, including N=2's wrapped predictor.
            for offset, (r, g, b) in enumerate(itertools.product(range(size), repeat=3)):
                delta = struct.unpack_from('<3H', raw, 16 + 6 * offset)
                actual = tuple((d + (65535 * i + size // 2) // (size - 1)) % 65536
                               for d, i in zip(delta, (r, g, b)))
                expected = tuple(math.floor(i / (size - 1) * 65535 + .5) for i in (b, r, g))
                self.assertEqual(actual, expected)
            self.assertEqual(xmp.unwrap(xmp.wrap(raw)), raw)

    def test_adobergb_domain_metadata_and_nodes(self):
        cube = xmp.Cube(2, tuple((b, r, g) for b in range(2) for g in range(2) for r in range(2)))
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / 'adobe.xmp'
            paired = Path(temporary) / 'adobe.cube'
            report = export(cube, path, 'Adobe RGB fixture', matching_cube=paired, encoding='adobergb')
            value = xmp.inspect_file(path)
            # Independently inspect the pinned RGBTable wire fields.
            self.assertEqual(struct.unpack_from('<3I', value['raw'], 16 + 6 * 32**3), (1, 3, 0))
            self.assertEqual(report['input'], 'Gamma 2.2 Encoded AdobeRGB')
            self.assertEqual(report['output'], report['input'])
            table = xmp.read_cube(paired)
            for r, g, b in ((0, 0, 0), (3, 17, 29), (31, 31, 31)):
                self.assertLess(max(abs(a - v/65535) for a, v in zip(table.at(r,g,b), value['samples'][(r*32+g)*32+b])), 1e-9)
            srgb, _ = xmp.raw_from_cube(cube)
            self.assertNotEqual(xmp.fingerprint(srgb), value['fingerprint'])

    def test_author_metadata_preserves_table_and_uuid(self):
        raw, _ = xmp.make_raw(2, lambda rgb: rgb)
        identifier='1234567890ABCDEF1234567890ABCDEF'
        data=xmp.xmp_bytes(raw, 'Stock', profile_uuid=identifier,
                           copyright_notice='Copyright test', contact_info='https://example.test')
        value=xmp.inspect_bytes(data)
        self.assertEqual(value['copyright'],'Copyright test')
        self.assertEqual(value['contact'],'https://example.test')
        self.assertEqual(value['uuid'],identifier)
        self.assertEqual(value['raw'],raw)
        self.assertFalse(value['convert_to_grayscale'])

    def test_base85_and_compressed_bounds(self):
        for length in range(1, 101):
            data = bytes((n * 97 + length) % 256 for n in range(length))
            self.assertEqual(xmp.decode85(xmp.encode85(data)), data)
        for malformed in ('0', '000000', '~~~~~', '#####', '###'):
            with self.assertRaises(ValueError):
                xmp.decode85(malformed)
        raw, _ = xmp.make_raw(2, lambda rgb: rgb)
        for data in (struct.pack('<I', len(raw)) + zlib.compress(raw) + b'x',
                     struct.pack('<I', 44) + zlib.compress(b'A' * 1000000),
                     struct.pack('<I', len(raw)) + zlib.compress(raw)[:-1]):
            with self.assertRaises(ValueError):
                xmp.unwrap(xmp.encode85(data))
        for broken in (raw[:-1], struct.pack('<I', 2) + raw[4:], raw + b'\0',
                       raw[:-16] + struct.pack('<d', float('nan')) + raw[-8:]):
            with self.assertRaises(ValueError):
                xmp.parse_raw(broken)

    def test_xml_and_identifiers(self):
        raw, _ = xmp.make_raw(2, lambda rgb: rgb)
        first = xmp.xmp_bytes(raw, 'Épreuve & <Film>', description='Colour / 色')
        second = xmp.xmp_bytes(raw, 'Other name')
        a, b = xmp.inspect_bytes(first), xmp.inspect_bytes(second)
        self.assertEqual(a['name'], 'Épreuve & <Film>')
        self.assertEqual(a['raw'], raw)
        self.assertEqual(a['fingerprint'], b['fingerprint'])
        self.assertNotEqual(a['uuid'], b['uuid'])
        for broken in (b'<!DOCTYPE test><x/>', first.replace(b'RGBTable="', b'RGBTable="F', 1),
                       first.replace(b'Table_' + a['fingerprint'].encode(), b'Table_' + b'0' * 32)):
            with self.assertRaises(ValueError):
                xmp.inspect_bytes(broken)
        with self.assertRaises(ValueError):
            xmp.xmp_bytes(raw, 'bad\x00name')

    def test_explicit_extended_host_format(self):
        # An independently assembled predictor-zero table tests the opt-in
        # reader without changing conservative defaults or known 32-cubed vectors.
        size = 63
        raw = (struct.pack('<4I', 1, 1, 3, size) + bytes(6 * size ** 3)
               + struct.pack('<3Idd', 2, 2, 0, 0., 2.))
        with self.assertRaises(ValueError):
            xmp.parse_raw(raw)
        with self.assertRaises(ValueError):
            xmp.make_raw(63, lambda rgb: rgb)
        metadata, samples = xmp.parse_raw(raw, allow_extended=True)
        self.assertEqual((metadata['size'], metadata['primaries'], metadata['gamma']), (63, 2, 2))
        self.assertEqual(samples[-1], (65535,65535,65535))
        self.assertEqual(samples[(31*63+17)*63+5], tuple(xmp.ramp(i,63) for i in (31,17,5)))
        document = xmp.xmp_bytes(raw, 'Extended diagnostic', allow_extended=True)
        with self.assertRaises(ValueError):
            xmp.inspect_bytes(document)
        self.assertEqual(xmp.inspect_bytes(document, allow_extended=True)['raw'], raw)
        oversized = struct.pack('<I', xmp.MAX_RAW_EXTENDED+1) + zlib.compress(b'no allocation')
        with self.assertRaises(ValueError):
            xmp.unwrap(xmp.encode85(oversized), allow_extended=True)

    def test_prophoto_domain_metadata(self):
        cube = xmp.Cube(2, tuple((r,g,b) for b in range(2) for g in range(2) for r in range(2)))
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary)/'prophoto.xmp'
            matching = path.with_suffix('.cube')
            export(cube,path,'ProPhoto diagnostic',encoding='prophoto',matching_cube=matching)
            info=xmp.inspect_file(path)
            self.assertEqual((info['metadata']['primaries'],info['metadata']['gamma']), (2,2))
            self.assertIn('D50',matching.read_text())

    def test_clipping_cube_traversal_and_publication(self):
        cube = xmp.Cube(2, tuple((b - .1, r + .1, g) for b in range(2) for g in range(2) for r in range(2)))
        for actual, expected in zip(cube.sample((.2, .4, .7)), (.6, .3, .4)):
            self.assertAlmostEqual(actual, expected)
        raw, report = xmp.raw_from_cube(cube)
        self.assertGreater(report['clipped_samples'], 0)
        self.assertLessEqual(report['maximum_quantization_error'], .5 / 65535 + 1e-15)
        with tempfile.TemporaryDirectory() as temporary:
            destination = Path(temporary) / 'look.xmp'
            matching = Path(temporary) / 'look.cube'
            export(cube, destination, 'Test', matching_cube=matching)
            samples = xmp.inspect_file(destination)['samples']
            paired = xmp.read_cube(matching)
            for r, g, b in ((0, 0, 0), (3, 17, 29), (31, 31, 31)):
                self.assertLess(max(abs(a - v / 65535) for a, v in zip(paired.at(r, g, b), samples[(r * 32 + g) * 32 + b])), 1e-9)
            with self.assertRaises(FileExistsError):
                export(cube, destination, 'Replacement')
            self.assertEqual(xmp.inspect_file(destination)['name'], 'Test')
            for content in ('LUT_1D_SIZE 2\n0 0 0\n1 1 1',
                            'LUT_3D_SIZE 2\nDOMAIN_MIN -1 0 0',
                            'LUT_3D_SIZE 2\nnan 0 0',
                            'LUT_3D_SIZE 2\n0 0 0'):
                matching.write_text(content)
                with self.assertRaises(ValueError):
                    xmp.read_cube(matching)


if __name__ == '__main__':
    unittest.main()
