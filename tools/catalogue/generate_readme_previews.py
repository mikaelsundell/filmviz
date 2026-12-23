#!/usr/bin/env python3
"""Generate just two README strips, opt-in. No downloadable gallery."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'tools/xmp'), str(ROOT/'tools/profile_import')]
from export_xmp import sample_native, DEFAULTS
from filmviz_xmp import cube_bytes
from review_images import GAMMA, SRGB, find_oiiotool, run


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--filmviz', type=Path, required=True)
    p.add_argument('--resources', type=Path, default=ROOT/'resources')
    p.add_argument('--output', type=Path, default=ROOT/'working/readme-previews')
    args = p.parse_args()
    from PIL import Image, ImageCms, ImageDraw, ImageFont, ImageOps
    args.output.mkdir(parents=True, exist_ok=True)
    binary = args.filmviz.resolve()
    tool = find_oiiotool(binary)
    config = args.resources.resolve()/'configs/studio-config-v4.0.0_aces-v2.0_ocio-v2.5.ocio'
    icc = ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes()
    looks = [('VISION3 500T + 2383','kodak-500t','kodak-2383'),
             ('Ektachrome 64T 7280','kodakektachrome64t7280','none'),
             ('Double-X + 2302','double-x-5222','kodak-2302')]
    for source, asset, ev in [('jonas','ARRI_jonas.dpx',0),('horse','ARRi_horse.dpx',2)]:
        prepared = args.output/(source+'.exr')
        run([tool,args.resources/'references/images'/asset,'--colorconfig',config,
             '--colorconvert','ARRI LogC3 (EI800)','Linear ARRI Wide Gamut 3',
             '--resize:filter=triangle','960x0','--colorconvert','Linear ARRI Wide Gamut 3','ARRI LogC3 (EI800)',
             '-d','float','-o',prepared],args.output/(source+'-prepare.log'))
        canvas = Image.new('RGB',(2000,524),'#0d1728')
        draw = ImageDraw.Draw(canvas)
        font = ImageFont.load_default(size=24)
        for i,(label,negative,printing) in enumerate(looks):
            cube = args.output/(source+'-'+str(i)+'.cube')
            table = sample_native(binary,args.resources,negative,printing,dict(DEFAULTS,exposure=ev),
                                  'ARRI LogC3 (EI800)',GAMMA,33,4,preview_output=True)
            cube.write_bytes(cube_bytes(table,label))
            transform = args.output/(source+'-'+str(i)+'.ocio')
            transform.write_text('''ocio_profile_version: 2
roles: {default: passthrough}
file_rules:
  - !<Rule> {name: Default, colorspace: passthrough}
colorspaces:
  - !<ColorSpace> {name: passthrough, isdata: true}
displays:
  passthrough:
    - !<View> {name: passthrough, colorspace: passthrough}
named_transforms:
  - !<NamedTransform>
    name: preview
    transform: !<FileTransform> {src: '''+json.dumps(str(cube.resolve()))+''', interpolation: tetrahedral}
''')
            png=args.output/(source+'-'+str(i)+'.png')
            run([tool,prepared,'--colorconfig',transform,'--ocionamedtransform','preview',
                 '--colorconfig',config,'--colorconvert',GAMMA,SRGB,'--clamp','-d','uint8','-o',png],
                args.output/(source+'-'+str(i)+'.log'))
            canvas.paste(ImageOps.fit(Image.open(png).convert('RGB'),(640,412)),(20+i*660,20))
            draw.text((20+i*660,446),['Negative to print','Colour reversal','B&W'][i],font=font,fill='#8fc7ef')
            draw.text((20+i*660,475),label+(' (+2 EV)' if ev else ''),font=font,fill='white')
        canvas.save(args.output/(source+'-families.jpg'),quality=93,subsampling=0,icc_profile=icc)


if __name__ == '__main__': main()
