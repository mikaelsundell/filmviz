#!/usr/bin/env python3
"""Create a tagged 16-bit encoded RGB ramp for controlled export/host tests."""
import argparse
from array import array
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/profile_import'))
from review_images import find_oiiotool


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--encoding', choices=['srgb', 'adobergb', 'rec2020-linear'], default='srgb')
    parser.add_argument('--icc', type=Path, help='Matching ICC profile; required for Adobe RGB')
    parser.add_argument('--comparer', type=Path, required=True)
    parser.add_argument('--width',type=int,default=512)
    parser.add_argument('--rows-per-band',type=int,default=4)
    parser.add_argument('--off-grid',action='store_true',help='Use 4913 interior RGB holdouts instead of axis ramps')
    args = parser.parse_args()
    if not 2 <= args.width <= 4096 or not 1 <= args.rows_per_band <= 16:
        parser.error('Width must be 2..4096 and rows per band 1..16')
    if args.encoding == 'adobergb' and args.icc is None:
        parser.error('Adobe RGB requires its matching --icc profile')
    out = args.output.resolve()
    if out.exists():
        raise ValueError('Use a new ramp output directory')
    out.mkdir(parents=True)
    icc = out / 'input.icc'
    if args.encoding=='rec2020-linear':
        pass
    elif args.icc:
        icc.write_bytes(args.icc.read_bytes())
    else:
        from PIL import ImageCms
        icc.write_bytes(ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes())
    # Encoded values: neutral, primary and secondary ramps, plus a denser
    # neutral shadow ramp. No scene image or camera-log interpretation is used.
    bands = [(1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1),
             (0, 1, 1), (1, 0, 1), (1, 1, 0), (1, 1, 1)]
    width, height = (289, 17) if args.off_grid else (args.width, args.rows_per_band*8)
    pixels = array('f')
    for y in range(height - 1, -1, -1):
        for x in range(width):
            if args.off_grid:
                pixels.extend((i+.371)/17 for i in (x%17,x//17,y))
            else:
                band = y // args.rows_per_band
                value = x / (width - 1)
                if band == 7:
                    value = value ** 4
                pixels.extend(value * c for c in bands[band])
    pfm = out / 'encoded-ramp.pfm'
    with pfm.open('wb') as stream:
        stream.write(('PF\n%d %d\n%s\n' %
                      (width, height, '-1' if sys.byteorder == 'little' else '1')).encode())
        stream.write(pixels.tobytes())
    if args.encoding=='rec2020-linear':
        (out/'recipe.json').write_text(json.dumps(dict(schema=1,encoding='Linear Rec.2020',off_grid=args.off_grid,width=width,height=height,
            note='Native-only gamut stress ramp; explicit encoding, no ICC tag or Adobe host claim.'),indent=2)+'\n')
        print(pfm)
        return
    png = out / ('ramp-' + args.encoding + '.png')
    tool = find_oiiotool(args.comparer.resolve())
    subprocess.run([str(tool), str(pfm), '--iccread', str(icc),
                    '-d', 'uint16', '-o', str(png)], check=True)
    (out / 'recipe.json').write_text(json.dumps({
        'schema': 1, 'encoding': args.encoding, 'bits': 16, 'off_grid': args.off_grid,
        'layout': '17-cubed interior lattice, coordinates (i+.371)/17' if args.off_grid else 'eight axis/shadow bands',
        'bands_top_to_bottom': None if args.off_grid else ['neutral', 'red', 'green', 'blue', 'cyan',
                                'magenta', 'yellow', 'neutral-shadow-x^4'],
        'note': 'Encoded-domain samples; ICC must match encoding. No exposure or film look baked in.'
    }, indent=2) + '\n')
    print(png)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
