#!/usr/bin/env python3
"""Write an RGB input ICC with explicit, LittleCMS-encoded D50 Lab PCS nodes."""
import ctypes as C
import ctypes.util


class Lab(C.Structure):
    _fields_ = [('L', C.c_double), ('a', C.c_double), ('b', C.c_double)]


def write_icc(table, path, description, lcms=None):
    library = lcms or ctypes.util.find_library('lcms2')
    if not library: raise ValueError('LittleCMS shared library is required')
    api=C.CDLL(str(library))
    def bind(name, result, *arguments):
        fn=getattr(api,name);fn.restype=result;fn.argtypes=list(arguments);return fn
    ptr=C.c_void_p;u=C.c_uint32;boolean=C.c_int
    bind('cmsCreate_sRGBProfile',ptr)
    bind('cmsCreateLab4Profile',ptr,ptr)
    bind('cmsCreateProfilePlaceholder',ptr,ptr)
    bind('cmsCreateTransform',ptr,ptr,u,ptr,u,u,u)
    bind('cmsDoTransform',None,ptr,ptr,ptr,u)
    bind('cmsFloat2LabEncoded',None,ptr,C.POINTER(Lab))
    bind('cmsSetProfileVersion',None,ptr,C.c_double)
    bind('cmsSetDeviceClass',None,ptr,u);bind('cmsSetColorSpace',None,ptr,u);bind('cmsSetPCS',None,ptr,u)
    bind('cmsSetHeaderRenderingIntent',None,ptr,u)
    bind('cmsPipelineAlloc',ptr,ptr,u,u)
    bind('cmsStageAllocCLut16bit',ptr,ptr,u,u,u,ptr)
    bind('cmsStageAllocToneCurves',ptr,ptr,u,ptr)
    bind('cmsPipelineInsertStage',boolean,ptr,C.c_int,ptr)
    bind('cmsWriteTag',boolean,ptr,u,ptr)
    bind('cmsD50_XYZ',ptr)
    bind('cmsMLUalloc',ptr,ptr,u)
    bind('cmsMLUsetASCII',boolean,ptr,C.c_char_p,C.c_char_p,C.c_char_p)
    bind('cmsMLUfree',None,ptr)
    bind('cmsSaveProfileToFile',boolean,ptr,C.c_char_p)
    bind('cmsPipelineFree',None,ptr);bind('cmsDeleteTransform',None,ptr);bind('cmsCloseProfile',boolean,ptr)
    source=api.cmsCreate_sRGBProfile();pcs=api.cmsCreateLab4Profile(None)
    profile=api.cmsCreateProfilePlaceholder(None);pipeline=None;transform=None
    signature=lambda text:int.from_bytes(text.encode('ascii'),'big')
    try:
        transform=api.cmsCreateTransform(source,(1<<22)|(4<<16)|(3<<3),
                                         pcs,(1<<22)|(10<<16)|(3<<3),1,0x0140)
        if not transform or not profile:raise ValueError('LittleCMS allocation failed')
        # LCMS CLUT storage has the last input channel varying fastest.
        values=[max(0.,min(1.,v)) for r in range(table.size) for g in range(table.size)
                for b in range(table.size) for v in table.at(r,g,b)]
        inputs=(C.c_double*len(values))(*values)
        labs=(Lab*(len(values)//3))()
        api.cmsDoTransform(transform,inputs,labs,len(labs))
        encoded=(C.c_uint16*len(values))()
        for i,lab in enumerate(labs):
            api.cmsFloat2LabEncoded(C.byref(encoded,6*i),C.byref(lab))
        api.cmsSetProfileVersion(profile,4.3)
        api.cmsSetDeviceClass(profile,signature('scnr'))
        api.cmsSetColorSpace(profile,signature('RGB '));api.cmsSetPCS(profile,signature('Lab '))
        api.cmsSetHeaderRenderingIntent(profile,1)
        pipeline=api.cmsPipelineAlloc(None,3,3)
        api.cmsPipelineInsertStage(pipeline,1,api.cmsStageAllocToneCurves(None,3,None))
        stage=api.cmsStageAllocCLut16bit(None,table.size,3,3,encoded)
        if not stage or not api.cmsPipelineInsertStage(pipeline,1,stage):
            raise ValueError('Cannot create ICC CLUT')
        api.cmsPipelineInsertStage(pipeline,1,api.cmsStageAllocToneCurves(None,3,None))
        if not api.cmsWriteTag(profile,signature('A2B0'),pipeline):raise ValueError('Cannot write ICC CLUT')
        api.cmsWriteTag(profile,signature('wtpt'),api.cmsD50_XYZ())
        for tag,text in [('desc',description),('cprt','Copyright Mikael Sundell. Independent film simulation.')]:
            mlu=api.cmsMLUalloc(None,1)
            api.cmsMLUsetASCII(mlu,b'en',b'US',text.encode('ascii','replace'))
            api.cmsWriteTag(profile,signature(tag),mlu);api.cmsMLUfree(mlu)
        if not api.cmsSaveProfileToFile(profile,str(path).encode()):raise ValueError('Cannot save ICC')
    finally:
        if pipeline:api.cmsPipelineFree(pipeline)
        if transform:api.cmsDeleteTransform(transform)
        for item in [source,pcs,profile]:
            if item:api.cmsCloseProfile(item)
