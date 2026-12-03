#!/usr/bin/env python3
# comtables.py - vtable method names of the COM interfaces Strawberry.exe uses (D3D9, D3DX9, DirectInput8, DirectSound,
# DirectShow), the GUIDs it holds, and the D3D9 enum names for decoding render, texture-stage and sampler states.
# Written from the public SDK headers' declaration order (d3d9.h, d3dx9core.h, dinput.h, dsound.h, control.h/strmif.h).
# SPDX-License-Identifier: GPL-3.0-or-later

IUNKNOWN = ['QueryInterface', 'AddRef', 'Release']
IDISPATCH = IUNKNOWN + ['GetTypeInfoCount', 'GetTypeInfo', 'GetIDsOfNames', 'Invoke']

METHODS = {
    'IDirect3D9': IUNKNOWN + [
        'RegisterSoftwareDevice', 'GetAdapterCount', 'GetAdapterIdentifier', 'GetAdapterModeCount', 'EnumAdapterModes',
        'GetAdapterDisplayMode', 'CheckDeviceType', 'CheckDeviceFormat', 'CheckDeviceMultiSampleType',
        'CheckDepthStencilMatch', 'CheckDeviceFormatConversion', 'GetDeviceCaps', 'GetAdapterMonitor', 'CreateDevice'],
    'IDirect3DDevice9': IUNKNOWN + [
        'TestCooperativeLevel', 'GetAvailableTextureMem', 'EvictManagedResources', 'GetDirect3D', 'GetDeviceCaps',
        'GetDisplayMode', 'GetCreationParameters', 'SetCursorProperties', 'SetCursorPosition', 'ShowCursor',
        'CreateAdditionalSwapChain', 'GetSwapChain', 'GetNumberOfSwapChains', 'Reset', 'Present', 'GetBackBuffer',
        'GetRasterStatus', 'SetDialogBoxMode', 'SetGammaRamp', 'GetGammaRamp', 'CreateTexture', 'CreateVolumeTexture',
        'CreateCubeTexture', 'CreateVertexBuffer', 'CreateIndexBuffer', 'CreateRenderTarget',
        'CreateDepthStencilSurface', 'UpdateSurface', 'UpdateTexture', 'GetRenderTargetData', 'GetFrontBufferData',
        'StretchRect', 'ColorFill', 'CreateOffscreenPlainSurface', 'SetRenderTarget', 'GetRenderTarget',
        'SetDepthStencilSurface', 'GetDepthStencilSurface', 'BeginScene', 'EndScene', 'Clear', 'SetTransform',
        'GetTransform', 'MultiplyTransform', 'SetViewport', 'GetViewport', 'SetMaterial', 'GetMaterial', 'SetLight',
        'GetLight', 'LightEnable', 'GetLightEnable', 'SetClipPlane', 'GetClipPlane', 'SetRenderState',
        'GetRenderState', 'CreateStateBlock', 'BeginStateBlock', 'EndStateBlock', 'SetClipStatus', 'GetClipStatus',
        'GetTexture', 'SetTexture', 'GetTextureStageState', 'SetTextureStageState', 'GetSamplerState',
        'SetSamplerState', 'ValidateDevice', 'SetPaletteEntries', 'GetPaletteEntries', 'SetCurrentTexturePalette',
        'GetCurrentTexturePalette', 'SetScissorRect', 'GetScissorRect', 'SetSoftwareVertexProcessing',
        'GetSoftwareVertexProcessing', 'SetNPatchMode', 'GetNPatchMode', 'DrawPrimitive', 'DrawIndexedPrimitive',
        'DrawPrimitiveUP', 'DrawIndexedPrimitiveUP', 'ProcessVertices', 'CreateVertexDeclaration',
        'SetVertexDeclaration', 'GetVertexDeclaration', 'SetFVF', 'GetFVF', 'CreateVertexShader', 'SetVertexShader',
        'GetVertexShader', 'SetVertexShaderConstantF', 'GetVertexShaderConstantF', 'SetVertexShaderConstantI',
        'GetVertexShaderConstantI', 'SetVertexShaderConstantB', 'GetVertexShaderConstantB', 'SetStreamSource',
        'GetStreamSource', 'SetStreamSourceFreq', 'GetStreamSourceFreq', 'SetIndices', 'GetIndices',
        'CreatePixelShader', 'SetPixelShader', 'GetPixelShader', 'SetPixelShaderConstantF', 'GetPixelShaderConstantF',
        'SetPixelShaderConstantI', 'GetPixelShaderConstantI', 'SetPixelShaderConstantB', 'GetPixelShaderConstantB',
        'DrawRectPatch', 'DrawTriPatch', 'DeletePatch', 'CreateQuery'],
    'ID3DXFont': IUNKNOWN + [
        'GetDevice', 'GetDescA', 'GetDescW', 'GetTextMetricsA', 'GetTextMetricsW', 'GetDC', 'GetGlyphData',
        'PreloadCharacters', 'PreloadGlyphs', 'PreloadTextA', 'PreloadTextW', 'DrawTextA', 'DrawTextW', 'OnLostDevice',
        'OnResetDevice'],
    'IDirectInput8A': IUNKNOWN + [
        'CreateDevice', 'EnumDevices', 'GetDeviceStatus', 'RunControlPanel', 'Initialize', 'FindDevice',
        'EnumDevicesBySemantics', 'ConfigureDevices'],
    'IDirectInputDevice8A': IUNKNOWN + [
        'GetCapabilities', 'EnumObjects', 'GetProperty', 'SetProperty', 'Acquire', 'Unacquire', 'GetDeviceState',
        'GetDeviceData', 'SetDataFormat', 'SetEventNotification', 'SetCooperativeLevel', 'GetObjectInfo',
        'GetDeviceInfo', 'RunControlPanel', 'Initialize', 'CreateEffect', 'EnumEffects', 'GetEffectInfo',
        'GetForceFeedbackState', 'SendForceFeedbackCommand', 'EnumCreatedEffectObjects', 'Escape', 'Poll',
        'SendDeviceData', 'EnumEffectsInFile', 'WriteEffectToFile', 'BuildActionMap', 'SetActionMap', 'GetImageInfo'],
    'IDirectSound8': IUNKNOWN + [
        'CreateSoundBuffer', 'GetCaps', 'DuplicateSoundBuffer', 'SetCooperativeLevel', 'Compact', 'GetSpeakerConfig',
        'SetSpeakerConfig', 'Initialize', 'VerifyCertification'],
    'IDirectSoundBuffer': IUNKNOWN + [
        'GetCaps', 'GetCurrentPosition', 'GetFormat', 'GetVolume', 'GetPan', 'GetFrequency', 'GetStatus', 'Initialize',
        'Lock', 'Play', 'SetCurrentPosition', 'SetFormat', 'SetVolume', 'SetPan', 'SetFrequency', 'Stop', 'Unlock',
        'Restore', 'SetFX', 'AcquireResources', 'GetObjectInPath'],
    'IDirectSound3DListener': IUNKNOWN + [
        'GetAllParameters', 'GetDistanceFactor', 'GetDopplerFactor', 'GetOrientation', 'GetPosition',
        'GetRolloffFactor', 'GetVelocity', 'SetAllParameters', 'SetDistanceFactor', 'SetDopplerFactor',
        'SetOrientation', 'SetPosition', 'SetRolloffFactor', 'SetVelocity', 'CommitDeferredSettings'],
    'IDirectSound3DBuffer': IUNKNOWN + [
        'GetAllParameters', 'GetConeAngles', 'GetConeOrientation', 'GetConeOutsideVolume', 'GetMaxDistance',
        'GetMinDistance', 'GetMode', 'GetPosition', 'GetVelocity', 'SetAllParameters', 'SetConeAngles',
        'SetConeOrientation', 'SetConeOutsideVolume', 'SetMaxDistance', 'SetMinDistance', 'SetMode', 'SetPosition',
        'SetVelocity'],
    'IGraphBuilder': IUNKNOWN + [
        'AddFilter', 'RemoveFilter', 'EnumFilters', 'FindFilterByName', 'ConnectDirect', 'Reconnect', 'Disconnect',
        'SetDefaultSyncSource', 'Connect', 'Render', 'RenderFile', 'AddSourceFilter', 'SetLogFile', 'Abort',
        'ShouldOperationContinue'],
    'IMediaControl': IDISPATCH + [
        'Run', 'Pause', 'Stop', 'GetState', 'RenderFile', 'AddSourceFilter', 'get_FilterCollection',
        'get_RegFilterCollection', 'StopWhenReady'],
    'IMediaEventEx': IDISPATCH + [
        'GetEventHandle', 'GetEvent', 'WaitForCompletion', 'CancelDefaultHandling', 'RestoreDefaultHandling',
        'FreeEventParams', 'SetNotifyWindow', 'SetNotifyFlags', 'GetNotifyFlags'],
    'IMediaSeeking': IUNKNOWN + [
        'GetCapabilities', 'CheckCapabilities', 'IsFormatSupported', 'QueryPreferredFormat', 'GetTimeFormat',
        'IsUsingTimeFormat', 'SetTimeFormat', 'GetDuration', 'GetStopPosition', 'GetCurrentPosition',
        'ConvertTimeFormat', 'SetPositions', 'GetPositions', 'GetAvailable', 'SetRate', 'GetRate', 'GetPreroll'],
    'IBasicAudio': IDISPATCH + ['put_Volume', 'get_Volume', 'put_Balance', 'get_Balance'],
    'IVideoWindow': IDISPATCH + [
        'put_Caption', 'get_Caption', 'put_WindowStyle', 'get_WindowStyle', 'put_WindowStyleEx', 'get_WindowStyleEx',
        'put_AutoShow', 'get_AutoShow', 'put_WindowState', 'get_WindowState', 'put_BackgroundPalette',
        'get_BackgroundPalette', 'put_Visible', 'get_Visible', 'put_Left', 'get_Left', 'put_Width', 'get_Width',
        'put_Top', 'get_Top', 'put_Height', 'get_Height', 'put_Owner', 'get_Owner', 'put_MessageDrain',
        'get_MessageDrain', 'get_BorderColor', 'put_BorderColor', 'get_FullScreenMode', 'put_FullScreenMode',
        'SetWindowForeground', 'NotifyOwnerMessage', 'SetWindowPosition', 'GetWindowPosition',
        'GetMinIdealImageSize', 'GetMaxIdealImageSize', 'GetRestorePosition', 'HideCursor', 'IsCursorHidden'],
    'IBasicVideo': IDISPATCH + [
        'get_AvgTimePerFrame', 'get_BitRate', 'get_BitErrorRate', 'get_VideoWidth', 'get_VideoHeight',
        'put_SourceLeft', 'get_SourceLeft', 'put_SourceWidth', 'get_SourceWidth', 'put_SourceTop', 'get_SourceTop',
        'put_SourceHeight', 'get_SourceHeight', 'put_DestinationLeft', 'get_DestinationLeft', 'put_DestinationWidth',
        'get_DestinationWidth', 'put_DestinationTop', 'get_DestinationTop', 'put_DestinationHeight',
        'get_DestinationHeight', 'SetSourcePosition', 'GetSourcePosition', 'SetDefaultSourcePosition',
        'SetDestinationPosition', 'GetDestinationPosition', 'SetDefaultDestinationPosition', 'GetVideoSize',
        'GetVideoPaletteEntries', 'GetCurrentImage', 'IsUsingDefaultSource', 'IsUsingDefaultDestination'],
}

GUIDS = {
    '56a868a9-0ad4-11ce-b03a-0020af0ba770': 'IID_IGraphBuilder',
    '36b73880-c2c8-11cf-8b46-00805f6cef60': 'IID_IMediaSeeking',
    '56a868b1-0ad4-11ce-b03a-0020af0ba770': 'IID_IMediaControl',
    '56a868b2-0ad4-11ce-b03a-0020af0ba770': 'IID_IMediaPosition',
    '56a868b3-0ad4-11ce-b03a-0020af0ba770': 'IID_IBasicAudio',
    '56a868b4-0ad4-11ce-b03a-0020af0ba770': 'IID_IVideoWindow',
    '56a868b5-0ad4-11ce-b03a-0020af0ba770': 'IID_IBasicVideo',
    '56a868b6-0ad4-11ce-b03a-0020af0ba770': 'IID_IMediaEvent',
    '56a868c0-0ad4-11ce-b03a-0020af0ba770': 'IID_IMediaEventEx',
    'e436ebb3-524f-11ce-9f53-0020af0ba770': 'CLSID_FilterGraph',
    'c241333f-1c1b-11d2-94f5-00c04fc28aca': 'DS3DALG_NO_VIRTUALIZATION',
    'c2413340-1c1b-11d2-94f5-00c04fc28aca': 'DS3DALG_HRTF_FULL',
    'c2413342-1c1b-11d2-94f5-00c04fc28aca': 'DS3DALG_HRTF_LIGHT',
    '279afa83-4981-11ce-a521-0020af0be560': 'IID_IDirectSound',
    '279afa84-4981-11ce-a521-0020af0be560': 'IID_IDirectSound3DListener',
    '279afa85-4981-11ce-a521-0020af0be560': 'IID_IDirectSoundBuffer',
    '279afa86-4981-11ce-a521-0020af0be560': 'IID_IDirectSound3DBuffer',
    'c50a7e93-f395-4834-9ef6-7fa99de50966': 'IID_IDirectSound8',
    '6825a449-7524-4d82-920f-50e36ab3ab1e': 'IID_IDirectSoundBuffer8',
    'bf798030-483a-4da2-aa99-5d64ed369700': 'IID_IDirectInput8A',
    'bf798031-483a-4da2-aa99-5d64ed369700': 'IID_IDirectInput8W',
    '54d41080-dc15-4833-a41b-748f73a38179': 'IID_IDirectInputDevice8A',
    '6f1d2b60-d5a0-11cf-bfc7-444553540000': 'GUID_SysMouse',
    '6f1d2b61-d5a0-11cf-bfc7-444553540000': 'GUID_SysKeyboard',
    'a36d02e0-c9f3-11cf-bfc7-444553540000': 'GUID_XAxis',
    'a36d02e1-c9f3-11cf-bfc7-444553540000': 'GUID_YAxis',
    'a36d02e2-c9f3-11cf-bfc7-444553540000': 'GUID_ZAxis',
    'a36d02f4-c9f3-11cf-bfc7-444553540000': 'GUID_RxAxis',
    'a36d02f5-c9f3-11cf-bfc7-444553540000': 'GUID_RyAxis',
    'a36d02e3-c9f3-11cf-bfc7-444553540000': 'GUID_RzAxis',
    'a36d02e4-c9f3-11cf-bfc7-444553540000': 'GUID_Slider',
    'a36d02f0-c9f3-11cf-bfc7-444553540000': 'GUID_Button',
    '55728220-d33c-11cf-bfc7-444553540000': 'GUID_Key',
    'a36d02f2-c9f3-11cf-bfc7-444553540000': 'GUID_POV',
}

# interface an IID asks for in QueryInterface
IID_IFACE = {
    'IID_IGraphBuilder': 'IGraphBuilder', 'IID_IMediaSeeking': 'IMediaSeeking', 'IID_IMediaControl': 'IMediaControl',
    'IID_IBasicAudio': 'IBasicAudio', 'IID_IVideoWindow': 'IVideoWindow', 'IID_IBasicVideo': 'IBasicVideo',
    'IID_IMediaEventEx': 'IMediaEventEx', 'IID_IMediaEvent': 'IMediaEventEx',
    'IID_IDirectSound3DListener': 'IDirectSound3DListener', 'IID_IDirectSound3DBuffer': 'IDirectSound3DBuffer',
    'IID_IDirectSoundBuffer8': 'IDirectSoundBuffer', 'IID_IDirectSoundBuffer': 'IDirectSoundBuffer',
    'IID_IDirectInput8A': 'IDirectInput8A',
}

# ---- D3D9 enums
D3DRS = {
    7: 'ZENABLE', 8: 'FILLMODE', 9: 'SHADEMODE', 14: 'ZWRITEENABLE', 15: 'ALPHATESTENABLE', 16: 'LASTPIXEL',
    19: 'SRCBLEND', 20: 'DESTBLEND', 22: 'CULLMODE', 23: 'ZFUNC', 24: 'ALPHAREF', 25: 'ALPHAFUNC', 26: 'DITHERENABLE',
    27: 'ALPHABLENDENABLE', 28: 'FOGENABLE', 29: 'SPECULARENABLE', 34: 'FOGCOLOR', 35: 'FOGTABLEMODE', 36: 'FOGSTART',
    37: 'FOGEND', 38: 'FOGDENSITY', 48: 'RANGEFOGENABLE', 52: 'STENCILENABLE', 53: 'STENCILFAIL', 54: 'STENCILZFAIL',
    55: 'STENCILPASS', 56: 'STENCILFUNC', 57: 'STENCILREF', 58: 'STENCILMASK', 59: 'STENCILWRITEMASK',
    60: 'TEXTUREFACTOR', 128: 'WRAP0', 129: 'WRAP1', 130: 'WRAP2', 131: 'WRAP3', 132: 'WRAP4', 133: 'WRAP5',
    134: 'WRAP6', 135: 'WRAP7', 136: 'CLIPPING', 137: 'LIGHTING', 139: 'AMBIENT', 140: 'FOGVERTEXMODE',
    141: 'COLORVERTEX', 142: 'LOCALVIEWER', 143: 'NORMALIZENORMALS', 145: 'DIFFUSEMATERIALSOURCE',
    146: 'SPECULARMATERIALSOURCE', 147: 'AMBIENTMATERIALSOURCE', 148: 'EMISSIVEMATERIALSOURCE', 151: 'VERTEXBLEND',
    152: 'CLIPPLANEENABLE', 154: 'POINTSIZE', 155: 'POINTSIZE_MIN', 156: 'POINTSPRITEENABLE', 157: 'POINTSCALEENABLE',
    158: 'POINTSCALE_A', 159: 'POINTSCALE_B', 160: 'POINTSCALE_C', 161: 'MULTISAMPLEANTIALIAS',
    162: 'MULTISAMPLEMASK', 163: 'PATCHEDGESTYLE', 165: 'DEBUGMONITORTOKEN', 166: 'POINTSIZE_MAX',
    167: 'INDEXEDVERTEXBLENDENABLE', 168: 'COLORWRITEENABLE', 170: 'TWEENFACTOR', 171: 'BLENDOP',
    172: 'POSITIONDEGREE', 173: 'NORMALDEGREE', 174: 'SCISSORTESTENABLE', 175: 'SLOPESCALEDEPTHBIAS',
    176: 'ANTIALIASEDLINEENABLE', 178: 'MINTESSELLATIONLEVEL', 179: 'MAXTESSELLATIONLEVEL', 180: 'ADAPTIVETESS_X',
    181: 'ADAPTIVETESS_Y', 182: 'ADAPTIVETESS_Z', 183: 'ADAPTIVETESS_W', 184: 'ENABLEADAPTIVETESSELLATION',
    185: 'TWOSIDEDSTENCILMODE', 186: 'CCW_STENCILFAIL', 187: 'CCW_STENCILZFAIL', 188: 'CCW_STENCILPASS',
    189: 'CCW_STENCILFUNC', 190: 'COLORWRITEENABLE1', 191: 'COLORWRITEENABLE2', 192: 'COLORWRITEENABLE3',
    193: 'BLENDFACTOR', 194: 'SRGBWRITEENABLE', 195: 'DEPTHBIAS', 206: 'SEPARATEALPHABLENDENABLE',
    207: 'SRCBLENDALPHA', 208: 'DESTBLENDALPHA', 209: 'BLENDOPALPHA',
}
D3DTSS = {1: 'COLOROP', 2: 'COLORARG1', 3: 'COLORARG2', 4: 'ALPHAOP', 5: 'ALPHAARG1', 6: 'ALPHAARG2',
          7: 'BUMPENVMAT00', 8: 'BUMPENVMAT01', 9: 'BUMPENVMAT10', 10: 'BUMPENVMAT11', 11: 'TEXCOORDINDEX',
          22: 'BUMPENVLSCALE', 23: 'BUMPENVLOFFSET', 24: 'TEXTURETRANSFORMFLAGS', 26: 'COLORARG0', 27: 'ALPHAARG0',
          28: 'RESULTARG', 32: 'CONSTANT'}
D3DSAMP = {1: 'ADDRESSU', 2: 'ADDRESSV', 3: 'ADDRESSW', 4: 'BORDERCOLOR', 5: 'MAGFILTER', 6: 'MINFILTER',
           7: 'MIPFILTER', 8: 'MIPMAPLODBIAS', 9: 'MAXMIPLEVEL', 10: 'MAXANISOTROPY', 11: 'SRGBTEXTURE',
           12: 'ELEMENTINDEX', 13: 'DMAPOFFSET'}
D3DTOP = {1: 'DISABLE', 2: 'SELECTARG1', 3: 'SELECTARG2', 4: 'MODULATE', 5: 'MODULATE2X', 6: 'MODULATE4X', 7: 'ADD',
          8: 'ADDSIGNED', 9: 'ADDSIGNED2X', 10: 'SUBTRACT', 11: 'ADDSMOOTH', 12: 'BLENDDIFFUSEALPHA',
          13: 'BLENDTEXTUREALPHA', 14: 'BLENDFACTORALPHA', 15: 'BLENDTEXTUREALPHAPM', 16: 'BLENDCURRENTALPHA',
          17: 'PREMODULATE', 18: 'MODULATEALPHA_ADDCOLOR', 19: 'MODULATECOLOR_ADDALPHA',
          20: 'MODULATEINVALPHA_ADDCOLOR', 21: 'MODULATEINVCOLOR_ADDALPHA', 22: 'BUMPENVMAP',
          23: 'BUMPENVMAPLUMINANCE', 24: 'DOTPRODUCT3', 25: 'MULTIPLYADD', 26: 'LERP'}
D3DBLEND = {1: 'ZERO', 2: 'ONE', 3: 'SRCCOLOR', 4: 'INVSRCCOLOR', 5: 'SRCALPHA', 6: 'INVSRCALPHA', 7: 'DESTALPHA',
            8: 'INVDESTALPHA', 9: 'DESTCOLOR', 10: 'INVDESTCOLOR', 11: 'SRCALPHASAT', 12: 'BOTHSRCALPHA',
            13: 'BOTHINVSRCALPHA', 14: 'BLENDFACTOR', 15: 'INVBLENDFACTOR'}
D3DCMP = {1: 'NEVER', 2: 'LESS', 3: 'EQUAL', 4: 'LESSEQUAL', 5: 'GREATER', 6: 'NOTEQUAL', 7: 'GREATEREQUAL',
          8: 'ALWAYS'}
D3DCULL = {1: 'NONE', 2: 'CW', 3: 'CCW'}
D3DTEXF = {0: 'NONE', 1: 'POINT', 2: 'LINEAR', 3: 'ANISOTROPIC'}
D3DTADDRESS = {1: 'WRAP', 2: 'MIRROR', 3: 'CLAMP', 4: 'BORDER', 5: 'MIRRORONCE'}
D3DPT = {1: 'POINTLIST', 2: 'LINELIST', 3: 'LINESTRIP', 4: 'TRIANGLELIST', 5: 'TRIANGLESTRIP', 6: 'TRIANGLEFAN'}
D3DTS = {2: 'VIEW', 3: 'PROJECTION', 16: 'TEXTURE0', 17: 'TEXTURE1', 18: 'TEXTURE2', 19: 'TEXTURE3', 256: 'WORLD'}
D3DFILL = {1: 'POINT', 2: 'WIREFRAME', 3: 'SOLID'}
D3DSHADE = {1: 'FLAT', 2: 'GOURAUD', 3: 'PHONG'}
D3DFOG = {0: 'NONE', 1: 'EXP', 2: 'EXP2', 3: 'LINEAR'}
D3DMCS = {0: 'MATERIAL', 1: 'COLOR1', 2: 'COLOR2'}
D3DSTENCILOP = {1: 'KEEP', 2: 'ZERO', 3: 'REPLACE', 4: 'INCRSAT', 5: 'DECRSAT', 6: 'INVERT', 7: 'INCR', 8: 'DECR'}
D3DZB = {0: 'FALSE', 1: 'TRUE', 2: 'USEW'}
D3DBLENDOP = {1: 'ADD', 2: 'SUBTRACT', 3: 'REVSUBTRACT', 4: 'MIN', 5: 'MAX'}


def d3dta(v):
    base = {0: 'DIFFUSE', 1: 'CURRENT', 2: 'TEXTURE', 3: 'TFACTOR', 4: 'SPECULAR', 5: 'TEMP', 6: 'CONSTANT'}
    s = base.get(v & 0xf, str(v & 0xf))
    if v & 0x10:
        s += '|COMPLEMENT'
    if v & 0x20:
        s += '|ALPHAREPLICATE'
    return s


RS_VALUES = {'SRCBLEND': D3DBLEND, 'DESTBLEND': D3DBLEND, 'SRCBLENDALPHA': D3DBLEND, 'DESTBLENDALPHA': D3DBLEND,
             'ZFUNC': D3DCMP, 'ALPHAFUNC': D3DCMP, 'STENCILFUNC': D3DCMP, 'CULLMODE': D3DCULL, 'FILLMODE': D3DFILL,
             'SHADEMODE': D3DSHADE, 'FOGTABLEMODE': D3DFOG, 'FOGVERTEXMODE': D3DFOG, 'BLENDOP': D3DBLENDOP,
             'DIFFUSEMATERIALSOURCE': D3DMCS, 'SPECULARMATERIALSOURCE': D3DMCS, 'AMBIENTMATERIALSOURCE': D3DMCS,
             'EMISSIVEMATERIALSOURCE': D3DMCS, 'ZENABLE': D3DZB, 'STENCILFAIL': D3DSTENCILOP,
             'STENCILZFAIL': D3DSTENCILOP, 'STENCILPASS': D3DSTENCILOP, 'CCW_STENCILFAIL': D3DSTENCILOP,
             'CCW_STENCILZFAIL': D3DSTENCILOP, 'CCW_STENCILPASS': D3DSTENCILOP, 'CCW_STENCILFUNC': D3DCMP}
SAMP_VALUES = {'ADDRESSU': D3DTADDRESS, 'ADDRESSV': D3DTADDRESS, 'ADDRESSW': D3DTADDRESS, 'MAGFILTER': D3DTEXF,
               'MINFILTER': D3DTEXF, 'MIPFILTER': D3DTEXF}


def fmt_value(table, state, v):
    """Readable value of a render / texture-stage / sampler state."""
    if v is None:
        return '?'
    if not isinstance(v, int):
        return str(v)
    if table == 'rs':
        t = RS_VALUES.get(state)
        if t and v in t:
            return t[v]
        if state.startswith('COLORWRITEENABLE'):
            return '|'.join(n for b, n in ((1, 'R'), (2, 'G'), (4, 'B'), (8, 'A')) if v & b) or '0'
        if state.endswith(('ENABLE', 'CLIPPING', 'LIGHTING', 'LOCALVIEWER', 'NORMALIZENORMALS', 'COLORVERTEX')) and v in (0, 1):
            return 'TRUE' if v else 'FALSE'
        if state in ('FOGSTART', 'FOGEND', 'FOGDENSITY', 'POINTSIZE', 'POINTSIZE_MIN', 'POINTSIZE_MAX', 'DEPTHBIAS',
                     'SLOPESCALEDEPTHBIAS') and v > 0xffff:
            import struct
            return '%gf' % struct.unpack('<f', struct.pack('<I', v))[0]
    elif table == 'tss':
        if state in ('COLOROP', 'ALPHAOP') and v in D3DTOP:
            return D3DTOP[v]
        if 'ARG' in state:
            return d3dta(v)
    elif table == 'samp':
        t = SAMP_VALUES.get(state)
        if t and v in t:
            return t[v]
    return '0x%x' % v if v > 9 else str(v)


def fvf(v):
    """D3DFVF flags as text (e.g. 0x142 = XYZ|DIFFUSE|TEX1)."""
    if not isinstance(v, int):
        return str(v)
    pos = {0x2: 'XYZ', 0x4: 'XYZRHW', 0x6: 'XYZB1', 0x8: 'XYZB2', 0xa: 'XYZB3', 0xc: 'XYZB4', 0xe: 'XYZB5',
           0x4002: 'XYZW'}.get(v & 0x400e, '')
    parts = [pos] if pos else []
    for b, n in ((0x10, 'NORMAL'), (0x20, 'PSIZE'), (0x40, 'DIFFUSE'), (0x80, 'SPECULAR')):
        if v & b:
            parts.append(n)
    t = (v >> 8) & 0xf
    if t:
        parts.append('TEX%d' % t)
    if v & 0x1000:
        parts.append('LASTBETA_UBYTE4')
    return '%#x = %s' % (v, '|'.join(parts))
