/* vsout.c - runs one vertex program of build/shaders/shaders_dxbc.h on the D3D11 WARP device and writes what it
 * outputs, captured with stream output: the HLSL side of tools/shadercmp.py, which runs the original vs.1.1
 * assembly on the same inputs and compares. build.bat vsout -> build\vsout.exe.
 *   vsout PROGRAM CONSTANTS.bin VERTICES.bin OUT.bin
 * PROGRAM: skin2 cartoon xyz straight lightsource toon outline. CONSTANTS.bin goes as it is into the program's
 * constant buffer (skin2/cartoon b0, xyz b1, the node programs b2). VERTICES.bin is one stream of records:
 *   skin2, cartoon: pos f3, normal f3, weights f4, slots D3DCOLOR, colour D3DCOLOR, uv f2 (56 bytes)
 *   xyz:            pos f3, colour, uv (24 bytes, FVF 0x142)
 *   node programs:  pos f3, normal f3, colour, uv (36 bytes, FVF 0x152)
 * OUT.bin: per vertex 12 floats = SV_Position, COLOR0, TEXCOORD0.xy, TEXCOORD1.xy.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../build/shaders/shaders_dxbc.h"

#define EL(sem, fmt, off) { sem, 0, fmt, 0, off, D3D11_INPUT_PER_VERTEX_DATA, 0 }
static const D3D11_INPUT_ELEMENT_DESC el_skin[] = {
    EL("POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0),
    EL("NORMAL", DXGI_FORMAT_R32G32B32_FLOAT, 12),
    EL("BLENDWEIGHT", DXGI_FORMAT_R32G32B32A32_FLOAT, 24),
    EL("BLENDINDICES", DXGI_FORMAT_B8G8R8A8_UNORM, 40),
    EL("COLOR", DXGI_FORMAT_B8G8R8A8_UNORM, 44),
    EL("TEXCOORD", DXGI_FORMAT_R32G32_FLOAT, 48),
};
static const D3D11_INPUT_ELEMENT_DESC el_xyz[] = {
    EL("POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0),
    EL("COLOR", DXGI_FORMAT_B8G8R8A8_UNORM, 12),
    EL("TEXCOORD", DXGI_FORMAT_R32G32_FLOAT, 16),
};
static const D3D11_INPUT_ELEMENT_DESC el_node[] = {
    EL("POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0),
    EL("NORMAL", DXGI_FORMAT_R32G32B32_FLOAT, 12),
    EL("COLOR", DXGI_FORMAT_B8G8R8A8_UNORM, 24),
    EL("TEXCOORD", DXGI_FORMAT_R32G32_FLOAT, 28),
};

static const struct {
    const char *name;
    const unsigned char *code;
    size_t size;
    const D3D11_INPUT_ELEMENT_DESC *el;
    UINT nel, stride, cb;
} progs[] = {
    { "skin2", sm4_vs_skin2, sizeof sm4_vs_skin2, el_skin, 6, 56, 0 },
    { "cartoon", sm4_vs_cartoon, sizeof sm4_vs_cartoon, el_skin, 6, 56, 0 },
    { "xyz", sm4_vs_xyz, sizeof sm4_vs_xyz, el_xyz, 3, 24, 1 },
    { "straight", sm4_vs_straight, sizeof sm4_vs_straight, el_node, 4, 36, 2 },
    { "lightsource", sm4_vs_lightsource, sizeof sm4_vs_lightsource, el_node, 4, 36, 2 },
    { "toon", sm4_vs_toon, sizeof sm4_vs_toon, el_node, 4, 36, 2 },
    { "outline", sm4_vs_outline, sizeof sm4_vs_outline, el_node, 4, 36, 2 },
};

static void *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *b = malloc((size_t)n + 16);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static int die(const char *what, HRESULT hr)
{
    fprintf(stderr, "vsout: %s failed (0x%08lx)\n", what, (unsigned long)hr);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: vsout PROGRAM CONSTANTS.bin VERTICES.bin OUT.bin\n");
        return 2;
    }
    int p = -1;
    for (int i = 0; i < (int)(sizeof progs / sizeof progs[0]); i++)
        if (!strcmp(argv[1], progs[i].name)) p = i;
    if (p < 0) { fprintf(stderr, "vsout: unknown program %s\n", argv[1]); return 2; }
    size_t cbn, vn;
    void *cbdata = read_file(argv[2], &cbn), *vdata = read_file(argv[3], &vn);
    if (!cbdata || !vdata) { fprintf(stderr, "vsout: cannot read the inputs\n"); return 1; }
    UINT nv = (UINT)(vn / progs[p].stride);
    if (!nv) { fprintf(stderr, "vsout: no vertices\n"); return 1; }

    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    D3D_FEATURE_LEVEL lv = D3D_FEATURE_LEVEL_11_0, got;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &lv, 1, D3D11_SDK_VERSION, &dev, &got, &ctx);
    if (FAILED(hr)) return die("D3D11CreateDevice (WARP)", hr);

    ID3D11VertexShader *vs;
    ID3D11InputLayout *il;
    if (FAILED(hr = ID3D11Device_CreateVertexShader(dev, progs[p].code, progs[p].size, NULL, &vs)))
        return die("CreateVertexShader", hr);
    if (FAILED(hr = ID3D11Device_CreateInputLayout(dev, progs[p].el, progs[p].nel, progs[p].code, progs[p].size, &il)))
        return die("CreateInputLayout", hr);
    static const D3D11_SO_DECLARATION_ENTRY so[] = {
        { 0, "SV_POSITION", 0, 0, 4, 0 }, { 0, "COLOR", 0, 0, 4, 0 },
        { 0, "TEXCOORD", 0, 0, 2, 0 }, { 0, "TEXCOORD", 1, 0, 2, 0 },
    };
    UINT so_stride = 48;
    ID3D11GeometryShader *gs;
    if (FAILED(hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(dev, progs[p].code, progs[p].size, so, 4,
                                                                      &so_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                      NULL, &gs)))
        return die("CreateGeometryShaderWithStreamOutput", hr);

    UINT cbsize = (UINT)((cbn + 15) & ~(size_t)15);
    memset((char *)cbdata + cbn, 0, cbsize - cbn);
    D3D11_BUFFER_DESC bd = { cbsize, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
    D3D11_SUBRESOURCE_DATA init = { cbdata, 0, 0 };
    ID3D11Buffer *cb, *vb, *sob, *st;
    if (FAILED(hr = ID3D11Device_CreateBuffer(dev, &bd, &init, &cb))) return die("constant buffer", hr);
    D3D11_BUFFER_DESC vbd = { nv * progs[p].stride, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
    init.pSysMem = vdata;
    if (FAILED(hr = ID3D11Device_CreateBuffer(dev, &vbd, &init, &vb))) return die("vertex buffer", hr);
    D3D11_BUFFER_DESC sbd = { nv * so_stride, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0 };
    if (FAILED(hr = ID3D11Device_CreateBuffer(dev, &sbd, NULL, &sob))) return die("stream-output buffer", hr);
    sbd.Usage = D3D11_USAGE_STAGING;
    sbd.BindFlags = 0;
    sbd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(hr = ID3D11Device_CreateBuffer(dev, &sbd, NULL, &st))) return die("staging buffer", hr);

    UINT off = 0;
    ID3D11DeviceContext_IASetInputLayout(ctx, il);
    ID3D11DeviceContext_IASetVertexBuffers(ctx, 0, 1, &vb, &progs[p].stride, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(ctx, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    ID3D11DeviceContext_VSSetShader(ctx, vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(ctx, progs[p].cb, 1, &cb);
    ID3D11DeviceContext_GSSetShader(ctx, gs, NULL, 0);
    ID3D11DeviceContext_SOSetTargets(ctx, 1, &sob, &off);
    ID3D11DeviceContext_Draw(ctx, nv, 0);
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)st, (ID3D11Resource *)sob);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(hr = ID3D11DeviceContext_Map(ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) return die("Map", hr);
    FILE *f = fopen(argv[4], "wb");
    if (!f || fwrite(m.pData, so_stride, nv, f) != nv) { fprintf(stderr, "vsout: cannot write %s\n", argv[4]); return 1; }
    fclose(f);
    ID3D11DeviceContext_Unmap(ctx, (ID3D11Resource *)st, 0);
    return 0;
}
