#!/usr/bin/env python3
"""Build experimental Capture One ICC/style sidecars from native runtime stocks.

The ICC device coordinates are encoded Adobe RGB (1998), NOT camera sensor RGB.
Capture One host rendering is unverified. No camera calibration is supplied.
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
from filmviz_xmp import cube_bytes


def style_bytes(name, profile, identifier):
    root = ET.Element('SL', Engine='1300')
    for key, value in [('Name', name), ('ICCProfile', profile), ('StyleSource', 'Styles'), ('UUID', identifier)]:
        ET.SubElement(root, 'E', K=key, V=value)
    return ET.tostring(root, encoding='utf-8', xml_declaration=True)


def build_pack(binary, resources, manifest, output, threads=4, lcms=None):
    """Return archive metadata; write only the requested generated pack."""
    from PIL import ImageCms
    before = tree_hash(resources)
    binary_hash=sha(Path(binary).read_bytes())
    metadata = dict(schema=1, filmviz_version=manifest['filmviz_version'],
                    settings=manifest['catalogue']['settings'], resource_tree_sha256=before,
                    sampler_binary_sha256=binary_hash,
                    icc_writer_sha256=sha(Path(__file__).with_name('icc_writer.py').read_bytes()), experimental=True, host_validation='not performed; Capture One unavailable',
                    input='Encoded Adobe RGB (1998), D65; not camera sensor RGB',
                    output='ICC PCS via native preview encoded sRGB',
                    limitations=['Not a universal RAW camera profile',
                                 'Select a linear response and disable extra tone adjustments for comparison',
                                 'ICC/style import and rendered-output agreement require Capture One verification'],
                    stock_calibration_changed=False, files=[])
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
            # Extra PCS nodes reduce Lab interpolation loss, without resampling
            # or calibrating the measured film curves.
            from filmviz_xmp import Cube
            pcs_table=Cube(65,tuple(table.sample((r/64,g/64,b/64))
                for b in range(65) for g in range(65) for r in range(65)))
            write_icc(pcs_table,profile,'Filmviz / '+look['name'],lcms)
            parsed = ImageCms.getOpenProfile(str(profile))
            if parsed.profile.xcolor_space.strip() != 'RGB':
                raise ValueError('Baker did not create an RGB ICC profile')
            identifier = str(uuid.uuid5(uuid.NAMESPACE_URL,
                'https://github.com/mikaelsundell/filmviz/captureone/'+manifest['filmviz_version']+'/'+look['id']))
            style.write_bytes(style_bytes(look['name'], profile_name, identifier))
            from validate_icc import compare_icc
            validation=compare_icc(profile,table,lcms)
            metadata['files'].append(dict(icc_validation=validation,look=look, style=style.relative_to(work).as_posix(),
                icc=profile.relative_to(work).as_posix(), icc_sha256=sha(profile.read_bytes()),
                style_sha256=sha(style.read_bytes()), grid=65, native_rgb_grid=33, native_cube_sha256=sha(cube.read_bytes())))
        cube.unlink()
        (work/'manifest.json').write_text(json.dumps(metadata, indent=2)+'\n')
        (work/'README.txt').write_text('Filmviz experimental Capture One styles\n\n'
            'ICC input: encoded Adobe RGB (1998), D65. These are not RAW camera calibrations.\n'
            'Import the .costylepack through Styles and Presets. Paired ICC sidecars are included.\n'
            'Capture One may require separate ICC installation; verify every style resolves its profile.\n'
            'Use an Adobe RGB rendered TIFF and a linear response for initial validation.\n'
            'Do not assume arbitrary RAW sensor data is Adobe RGB or that an output recipe selects look input.\n'
            'Styles intentionally do not reset exposure, white balance or camera tone curves.\n'
            'No Capture One host is available: import, curve placement and rendering remain UNVERIFIED.\n'
            'Not endorsed by Capture One or film manufacturers. See manifest.json for settings.\n')
        (work/'LICENSE.txt').write_bytes((ROOT/'LICENSE.txt').read_bytes())
        if tree_hash(resources) != before or sha(Path(binary).read_bytes()) != binary_hash:
            raise ValueError('Runtime resources changed during style sampling')
        output.write_bytes(zip_bytes(work))
    return dict(sha256=sha(output.read_bytes()), bytes=output.stat().st_size,
                looks=len(metadata['files']), host_validation=metadata['host_validation'],
                input=metadata['input'], writer='LittleCMS v4 input profile, D50 Lab PCS; 65-cubed PCS grid from native 33-cubed RGB samples')
