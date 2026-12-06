/* aviref.c - the reference for src/avi.c: decodes a game video with the codecs Windows itself has, the ones the
 * DirectShow graph of Strawberry.exe ends up using (Video::Play 0x432fb0): iccvid.dll (Cinepak, through the AVIFile
 * API) and msadp32.acm (MS-ADPCM, through ACM). Both are 32-bit only on Windows 11 (SysWOW64), so this is a 32-bit
 * tool: build.bat aviref -> build\aviref.exe.
 *   aviref FILE.avi OUT   writes OUT.rgb (every frame, BGRA top-down, alpha 255) and OUT.pcm (16-bit PCM, interleaved)
 * StrawberryRE.exe --avi-dump writes the same two files from src/avi.c; tools/videocmp.py compares them.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>
#include <vfw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int video(const wchar_t *path, const wchar_t *out)
{
    PAVISTREAM ps;
    if (AVIStreamOpenFromFileW(&ps, path, streamtypeVIDEO, 0, OF_READ, NULL)) {
        fwprintf(stderr, L"%ls: no video stream\n", path);
        return 1;
    }
    AVISTREAMINFOW si;
    AVIStreamInfoW(ps, &si, sizeof si);
    int w = (int)(si.rcFrame.right - si.rcFrame.left), h = (int)(si.rcFrame.bottom - si.rcFrame.top);
    BITMAPINFOHEADER bi;
    memset(&bi, 0, sizeof bi);
    bi.biSize = sizeof bi, bi.biWidth = w, bi.biHeight = h, bi.biPlanes = 1, bi.biBitCount = 24;
    bi.biCompression = BI_RGB;
    PGETFRAME g = AVIStreamGetFrameOpen(ps, &bi);
    if (!g) {
        fwprintf(stderr, L"%ls: no decoder for 24-bit output\n", path);
        return 1;
    }
    FILE *f = _wfopen(out, L"wb");
    if (!f) return 1;
    long n = AVIStreamLength(ps), first = AVIStreamStart(ps);
    unsigned char *row = malloc((size_t)w * 4);
    for (long i = 0; i < n; i++) {
        BITMAPINFOHEADER *b = AVIStreamGetFrame(g, first + i);
        if (!b) {
            fwprintf(stderr, L"frame %ld: no picture\n", i);
            return 1;
        }
        const unsigned char *bits = (const unsigned char *)b + b->biSize + b->biClrUsed * 4;
        int stride = ((w * 3) + 3) & ~3;
        for (int y = 0; y < h; y++) {   /* bottom-up -> top-down */
            const unsigned char *s = bits + (size_t)(h - 1 - y) * stride;
            for (int x = 0; x < w; x++) row[x * 4] = s[x * 3], row[x * 4 + 1] = s[x * 3 + 1], row[x * 4 + 2] = s[x * 3 + 2],
                                        row[x * 4 + 3] = 255;
            fwrite(row, 4, (size_t)w, f);
        }
    }
    fclose(f);
    AVIStreamGetFrameClose(g);
    AVIStreamRelease(ps);
    wprintf(L"video: %dx%d, %ld frames, %lu/%lu fps\n", w, h, n, si.dwRate, si.dwScale);
    return 0;
}

static int audio(const wchar_t *path, const wchar_t *out)
{
    PAVISTREAM ps;
    if (AVIStreamOpenFromFileW(&ps, path, streamtypeAUDIO, 0, OF_READ, NULL)) {
        wprintf(L"audio: none\n");
        return 0;
    }
    LONG fsz = 0;
    AVIStreamReadFormat(ps, AVIStreamStart(ps), NULL, &fsz);
    WAVEFORMATEX *src = calloc(1, fsz + 64);
    AVIStreamReadFormat(ps, AVIStreamStart(ps), src, &fsz);
    LONG bytes = 0, samples = 0, n = AVIStreamLength(ps);
    AVIStreamRead(ps, AVIStreamStart(ps), n, NULL, 0, &bytes, &samples);
    unsigned char *in = malloc(bytes ? bytes : 1);
    AVIStreamRead(ps, AVIStreamStart(ps), n, in, bytes, &bytes, &samples);
    WAVEFORMATEX dst;
    memset(&dst, 0, sizeof dst);
    dst.wFormatTag = WAVE_FORMAT_PCM, dst.nChannels = src->nChannels, dst.nSamplesPerSec = src->nSamplesPerSec;
    dst.wBitsPerSample = 16, dst.nBlockAlign = (WORD)(2 * src->nChannels);
    dst.nAvgBytesPerSec = dst.nSamplesPerSec * dst.nBlockAlign;
    HACMSTREAM has;
    MMRESULT r = acmStreamOpen(&has, NULL, src, &dst, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    if (r) {
        fwprintf(stderr, L"acmStreamOpen: %u\n", r);
        return 1;
    }
    DWORD osz = 0;
    acmStreamSize(has, (DWORD)bytes, &osz, ACM_STREAMSIZEF_SOURCE);
    unsigned char *o = malloc(osz + 4096);
    ACMSTREAMHEADER sh;
    memset(&sh, 0, sizeof sh);
    sh.cbStruct = sizeof sh, sh.pbSrc = in, sh.cbSrcLength = (DWORD)bytes, sh.pbDst = o, sh.cbDstLength = osz + 4096;
    acmStreamPrepareHeader(has, &sh, 0);
    r = acmStreamConvert(has, &sh, ACM_STREAMCONVERTF_START | ACM_STREAMCONVERTF_END);
    if (r) {
        fwprintf(stderr, L"acmStreamConvert: %u\n", r);
        return 1;
    }
    FILE *f = _wfopen(out, L"wb");
    if (!f) return 1;
    fwrite(o, 1, sh.cbDstLengthUsed, f);
    fclose(f);
    wprintf(L"audio: %u Hz, %u channels, %lu frames (%ld bytes of %ld blocks in)\n", (unsigned)dst.nSamplesPerSec,
            (unsigned)dst.nChannels, sh.cbDstLengthUsed / dst.nBlockAlign, bytes, samples);
    acmStreamUnprepareHeader(has, &sh, 0);
    acmStreamClose(has, 0);
    AVIStreamRelease(ps);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    if (argc != 3) {
        fwprintf(stderr, L"usage: aviref FILE.avi OUT  (writes OUT.rgb and OUT.pcm)\n");
        return 2;
    }
    wchar_t rgb[MAX_PATH], pcm[MAX_PATH];
    _snwprintf(rgb, MAX_PATH - 1, L"%ls.rgb", argv[2]), rgb[MAX_PATH - 1] = 0;
    _snwprintf(pcm, MAX_PATH - 1, L"%ls.pcm", argv[2]), pcm[MAX_PATH - 1] = 0;
    AVIFileInit();
    int rc = video(argv[1], rgb) || audio(argv[1], pcm);
    AVIFileExit();
    return rc;
}
