"""Shared image I/O and display preparation for runtime-only stock galleries."""
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess

INPUTS = (
    ('portrait', 'Helen / John portrait', 'ARRI_Helen_John_ALEXA_Mini_LF_AWG3_LogC3.tif'),
    ('digital-sg', 'Digital SG chart', 'logctool_LogC3_digitalsg_DCI_2K.exr'),
    ('stepchart', 'Neutral step chart', 'logctool_LogC3_stepchart_DCI_2K.exr'),
)


GAMMA = 'Gamma 2.4 Encoded Rec.709'


LINEAR = 'Linear Rec.709 (sRGB)'


SRGB = 'sRGB Encoded Rec.709 (sRGB)'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2, allow_nan=False)+'\n')


def run(command, log, env=None):
    with log.open('w') as stream:
        result = subprocess.run(list(map(str, command)), stdout=stream, stderr=subprocess.STDOUT, env=env)
    if result.returncode:
        raise RuntimeError(f'Command failed; inspect {log}')


def info(tool, path):
    text = subprocess.run([str(tool), '--info', '-v', '--stats', str(path)],
                          text=True, capture_output=True, check=True).stdout
    shape = re.search(r':\s+(\d+)\s+x\s+(\d+),\s+(\d+) channel,\s+(\w+)', text)
    if not shape or int(shape[3]) != 3:
        raise ValueError('Expected three-channel image: '+str(path))
    for key in ('NanCount', 'InfCount'):
        match = re.search(r'Stats '+key+r': ([^\n]+)', text)
        if not match or any(float(x) != 0 for x in match[1].split()):
            raise ValueError('Missing finite-pixel evidence: '+str(path))
    return dict(width=int(shape[1]), height=int(shape[2]), channels=int(shape[3]),
                type=shape[4], finite=True)


def find_oiiotool(executable):
    found = shutil.which('oiiotool')
    if found:
        return Path(found)
    cache = executable.parent.parent/'CMakeCache.txt'
    if cache.exists():
        match = re.search(r'^OpenImageIO_DIR:PATH=(.+)$', cache.read_text(), re.M)
        if match:
            prefix = Path(match[1]).parents[2]
            for name in ('oiiotool', 'oiiotool.exe'):
                if (prefix/'bin'/name).is_file():
                    return prefix/'bin'/name
    raise ValueError('Pass --oiiotool or put the OpenImageIO tool on PATH')


