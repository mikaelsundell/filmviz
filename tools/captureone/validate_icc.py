#!/usr/bin/env python3
"""Compare a generated ICC against its independently sampled native RGB cube."""
import ctypes as C
import ctypes.util
import math
from pathlib import Path


def compare_icc(profile, table, lcms=None, *, device_to_native=None, device_max=1.0):
    """Use LittleCMS RGB16 -> sRGB double on off-node holdouts; return errors."""
    library = lcms or ctypes.util.find_library('lcms2')
    if not library:
        raise ValueError('LittleCMS is required for ICC numerical validation')
    api = C.CDLL(str(library))
    api.cmsOpenProfileFromFile.argtypes = [C.c_char_p, C.c_char_p]
    api.cmsOpenProfileFromFile.restype = C.c_void_p
    api.cmsCreate_sRGBProfile.restype = C.c_void_p
    api.cmsCreateTransform.argtypes = [C.c_void_p,C.c_uint32,C.c_void_p,C.c_uint32,C.c_uint32,C.c_uint32]
    api.cmsCreateTransform.restype = C.c_void_p
    api.cmsDoTransform.argtypes = [C.c_void_p,C.c_void_p,C.c_void_p,C.c_uint32]
    api.cmsDeleteTransform.argtypes = [C.c_void_p]
    api.cmsCloseProfile.argtypes = [C.c_void_p]
    source = api.cmsOpenProfileFromFile(str(Path(profile).resolve()).encode(), b'r')
    target = api.cmsCreate_sRGBProfile()
    transform = None
    if not source or not target:
        raise ValueError('Cannot open ICC profiles')
    try:
        # LittleCMS lcms2.h: RGB16, RGB double, relative colorimetric, no cache/optimization.
        transform = api.cmsCreateTransform(source, (4<<16)|(3<<3)|2,
                                           target, (1<<22)|(4<<16)|(3<<3), 1, 0x0140)
        if not transform:
            raise ValueError('LittleCMS rejected the generated ICC transform')
        samples = [(i+.371)/7 for i in range(7)]
        inputs = [(r,g,b) for r in samples for g in samples for b in samples]
        inputs += [(v,v,v) for v in [0,.001,.005,.01,.03,.05,.1,.18,.3,.5,.75,1]]
        encoded = [tuple(round(c * device_max * 65535) for c in rgb) for rgb in inputs]
        pixels = (C.c_uint16*(3*len(inputs)))(*(v for rgb in encoded for v in rgb))
        result = (C.c_double*(3*len(inputs)))()
        api.cmsDoTransform(transform, pixels, result, len(inputs))
        differences=[]
        worst=None
        for i,rgb in enumerate(encoded):
            device = tuple(v/65535 for v in rgb)
            reference = table.sample(device_to_native(device) if device_to_native else device)
            for c in range(3):
                value=result[3*i+c]
                if not math.isfinite(value):raise ValueError('Nonfinite ICC result')
                delta=abs(value-max(0,min(1,reference[c])))
                differences.append(delta)
                if worst is None or delta>worst['error']:
                    worst=dict(input=[v/65535 for v in rgb],channel=c,icc=value,reference=reference[c],error=delta)
        return dict(points=len(inputs), worst_sample=worst, maximum_absolute=max(differences),
                    rms=math.sqrt(sum(v*v for v in differences)/len(differences)),
                    encoding='sRGB code values; same quantized device input',
                    device_max=device_max,
                    method='LittleCMS relative colorimetric, no optimization; independent tetrahedral cube reference')
    finally:
        if transform:api.cmsDeleteTransform(transform)
        api.cmsCloseProfile(source);api.cmsCloseProfile(target)
