#!/usr/bin/env python3
"""Build experimental Capture One ICC/style sidecars from native runtime stocks.

The paired style and ICC target rendered Adobe RGB (1998) input in Capture One.
"""
import json
from pathlib import Path
import tempfile
import uuid
import xml.etree.ElementTree as ET
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'tools/catalogue'), str(ROOT/'tools/xmp')]
from generate_catalogue import sha, tree_hash, zip_bytes
from export_xmp import sample_native, ADOBERGB, SRGB
from filmviz_xmp import Cube, cube_bytes

CAPTURE_ONE_HEADROOM = 0.92
CAPTURE_ONE_DEVICE_GAMMA = 1.8
ADOBE_RGB_GAMMA = 563 / 256
# Inverse of the RGB matrix fitted from an identity ICC probe in Capture One
# 16.9.3.21 with an Adobe RGB TIFF. The 729-patch probe was independent of the
# film looks. These coefficients belong to the host adapter.
CAPTURE_ONE_LINEAR_TO_ADOBE_RGB = (
    (0.8472592899168145, 0.159773312912164, -0.0019276237689456425),
    (0.034613266747566054, 0.9634936871807487, 0.007813948139650273),
    (0.014819779456758803, 0.10393933843230857, 0.8866524693600685),
)


def capture_one_device_to_adobe_rgb(rgb):
    """Undo the style scale and measured device encoding before sampling Filmviz."""
    linear = tuple(min(v / CAPTURE_ONE_HEADROOM, 1.0) ** CAPTURE_ONE_DEVICE_GAMMA for v in rgb)
    return tuple(
        min(1.0, max(0.0, sum(coefficient * value for coefficient, value in zip(row, linear))))
        ** (1 / ADOBE_RGB_GAMMA)
        for row in CAPTURE_ONE_LINEAR_TO_ADOBE_RGB
    )


def style_bytes(name, profile, identifier):
    root = ET.Element('SL', Engine='1300')
    for key, value in [('Name', name), ('ICCProfile', profile), ('StyleSource', 'Styles'), ('UUID', identifier)]:
        ET.SubElement(root, 'E', K=key, V=value)
    for channel in ('Red', 'Green', 'Blue'):
        ET.SubElement(root, 'E', K='GradationCurve' + channel, V=f'0,0;1,{CAPTURE_ONE_HEADROOM}')
    return ET.tostring(root, encoding='utf-8', xml_declaration=True)


def build_pack(binary, resources, manifest, output, threads=4, lcms=None):
    """Return archive metadata; write only the requested generated pack."""
    from PIL import ImageCms
    before = tree_hash(resources)
    binary_hash=sha(Path(binary).read_bytes())
    metadata = dict(schema=1, filmviz_version=manifest['filmviz_version'],
                    settings=manifest['catalogue']['settings'], resource_tree_sha256=before,
                    sampler_binary_sha256=binary_hash,
                    icc_writer_sha256=sha(Path(__file__).with_name('icc_writer.py').read_bytes()),
                    exporter_sha256=sha(Path(__file__).read_bytes()), experimental=True,
                    host_validation='Shared adapter piloted in Capture One 16.9.3.21 on Adobe RGB TIFF '
                                    'with VISION3 50D, F-64D and Reala 500D through Kodak 2383; '
                                    'the complete style pack is not host-verified',
                    input='Encoded Adobe RGB (1998) D65 rendered TIFF via the paired style',
                    output='ICC PCS via native preview encoded sRGB',
                    captureone_adapter=dict(rgb_scale=CAPTURE_ONE_HEADROOM,
                                            device_gamma=CAPTURE_ONE_DEVICE_GAMMA,
                                            adobe_rgb_gamma=ADOBE_RGB_GAMMA,
                                            linear_device_to_adobe_rgb=CAPTURE_ONE_LINEAR_TO_ADOBE_RGB,
                                            icc_input='Capture One device RGB after the shared style scale'),
                    limitations=['RAW inputs are unverified',
                                 'Keep the paired ICC and RGB curves enabled',
                                 'Numeric ICC validation does not model Capture One rendering'],
                    stock_calibration_changed=False, files=[])
    device_grid = [
        capture_one_device_to_adobe_rgb((r/64, g/64, b/64))
        for b in range(65) for g in range(65) for r in range(65)
    ]
    with tempfile.TemporaryDirectory(prefix='filmviz-captureone-') as temporary:
        work = Path(temporary)
        for item in manifest['packs']['adobe-adobergb']['files']:
            look = item['look']
            base = item['file'].removesuffix('-adobergb.xmp')
            family = look.get('family', 'Film')
            folder = work/'Filmviz'/family
            folder.mkdir(parents=True, exist_ok=True)
            profile_name = base+'.icc'
            style = folder/(base+'.costyle')
            # Capture One's sidecar convention associates the ICC with the style.
            profile = folder/(style.name+'.'+profile_name)
            print('Capture One: '+look['name'], flush=True)
            table = sample_native(binary, resources, look['negative'], look['print'],
                                  manifest['catalogue']['settings'], ADOBERGB, SRGB, 33, threads,
                                  preview_output=True)
            cube = work/'sample.cube'
            cube.write_bytes(cube_bytes(table, look['name']))
            from icc_writer import write_icc
            # The 65³ ICC grid samples the unchanged native 33³ table
            # through the inverse Capture One device mapping.
            pcs_table = Cube(65, tuple(table.sample(rgb) for rgb in device_grid))
            write_icc(pcs_table,profile,'Filmviz / '+look['name'],lcms)
            parsed = ImageCms.getOpenProfile(str(profile))
            if parsed.profile.xcolor_space.strip() != 'RGB':
                raise ValueError('Baker did not create an RGB ICC profile')
            identifier = str(uuid.uuid5(uuid.NAMESPACE_URL,
                'https://github.com/mikaelsundell/filmviz/captureone/'+manifest['filmviz_version']+'/'+look['id']))
            style.write_bytes(style_bytes(look['name'], profile_name, identifier))
            from validate_icc import compare_icc
            validation = compare_icc(profile, table, lcms,
                                     device_to_native=capture_one_device_to_adobe_rgb,
                                     device_max=CAPTURE_ONE_HEADROOM)
            metadata['files'].append(dict(icc_validation=validation,look=look, style=style.relative_to(work).as_posix(),
                icc=profile.relative_to(work).as_posix(), icc_sha256=sha(profile.read_bytes()),
                style_sha256=sha(style.read_bytes()), grid=65, native_rgb_grid=33, native_cube_sha256=sha(cube.read_bytes())))
        cube.unlink()
        (work/'manifest.json').write_text(json.dumps(metadata, indent=2)+'\n')
        (work/'README.txt').write_text('Filmviz experimental Capture One styles\n\n'
            'Input: Adobe RGB (1998) rendered TIFF. RAW inputs are unverified.\n'
            'Import the .costylepack through Styles and Presets. Paired ICC sidecars are included.\n'
            'Keep the style ICC and its shared 0.92 RGB curves enabled together. The ICC reverses\n'
            'the scale before applying the Filmviz look. The RGB curves replace existing curves.\n'
            'Use a normal Capture One Adobe RGB or sRGB TIFF export for comparison.\n'
            'Styles leave exposure, white balance and camera tone curve selection as set.\n'
            + metadata['host_validation'] + '.\n'
            'Not endorsed by Capture One or film manufacturers. See manifest.json for settings.\n')
        (work/'LICENSE.txt').write_bytes((ROOT/'LICENSE.txt').read_bytes())
        if tree_hash(resources) != before or sha(Path(binary).read_bytes()) != binary_hash:
            raise ValueError('Runtime resources changed during style sampling')
        output.write_bytes(zip_bytes(work))
    return dict(sha256=sha(output.read_bytes()), bytes=output.stat().st_size,
                looks=len(metadata['files']), host_validation=metadata['host_validation'],
                input=metadata['input'], writer='LittleCMS v4 input profile, D50 Lab PCS; 65-cubed PCS grid from native 33-cubed RGB samples')
