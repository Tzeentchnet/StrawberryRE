/* padref.c - src/pad.c and src/input.c against the original's own pad code: Strawberry.exe's sections are mapped at
 * their address in this 32-bit process (nothing of it is started) and 0x4043a0, 0x484090 and 0x4840c0 are called on
 * random pads, bindings and frames, at the original's x87 precision (24 bits). Every value of the action table must be
 * equal bit for bit. Build and run: build.bat padref, then build\padref.exe game\Strawberry.exe [FRAMES]
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include "../src/input.c"
#include "../src/pad.c"

#define BASE 0x400000u

#define SPAN 0x400000u   /* more than the exe's SizeOfImage */

/* Windows may put a heap or a file view at 0x400000 before main runs, so the work is done in a child made suspended,
 * with that range reserved before it starts. Returns the child's exit code, -1 when this process is the child */
static int run_child(void)
{
    if (GetEnvironmentVariableA("PADREF_CHILD", NULL, 0)) return -1;
    SetEnvironmentVariableA("PADREF_CHILD", "1");
    STARTUPINFOA si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    char self[MAX_PATH];
    DWORD code = 2;
    GetModuleFileNameA(NULL, self, MAX_PATH);
    for (int i = 0;; i++) {   /* the stack and the PEB land there by chance too: another child then */
        if (!CreateProcessA(self, GetCommandLineA(), NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) return 2;
        if (VirtualAllocEx(pi.hProcess, (void *)BASE, SPAN, MEM_RESERVE, PAGE_EXECUTE_READWRITE)) break;
        TerminateProcess(pi.hProcess, 2);
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
        if (i == 200) return fprintf(stderr, "0x400000 cannot be reserved\n"), 2;
    }
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    return (int)code;
}

static int map_exe(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    static uint8_t d[8 << 20];
    size_t n = fread(d, 1, sizeof d, f);
    fclose(f);
    if (n < 0x1000 || memcmp(d, "MZ", 2)) return -1;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(d + ((IMAGE_DOS_HEADER *)d)->e_lfanew);
    if (nt->OptionalHeader.ImageBase != BASE) return -1;
    if (nt->OptionalHeader.SizeOfImage > SPAN ||
        !VirtualAlloc((void *)BASE, nt->OptionalHeader.SizeOfImage, MEM_COMMIT, PAGE_EXECUTE_READWRITE))
        return -2;
    const IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (s[i].PointerToRawData + s[i].SizeOfRawData <= n)
            memcpy((void *)(BASE + s[i].VirtualAddress), d + s[i].PointerToRawData, s[i].SizeOfRawData);
    return 0;
}

static uint32_t rnd(uint32_t n) { return (((uint32_t)rand() << 15) ^ (uint32_t)rand()) % n; }

typedef void(__attribute__((thiscall)) *PadFn)(void *app, void *pad, void *table, int set);
typedef void(__attribute__((thiscall)) *BeginFn)(void *table, float dt);
typedef void(__attribute__((thiscall)) *EndFn)(void *table);

int main(int argc, char **argv)
{
    int r = run_child();
    if (r >= 0) return r;
    r = argc > 1 ? map_exe(argv[1]) : -1;
    if (r) return fprintf(stderr, r == -2 ? "the exe does not fit at 0x400000\n" : "usage: padref Strawberry.exe [FRAMES]\n"), 2;
    int frames = argc > 2 ? atoi(argv[2]) : 1000000;
    static uint8_t app[0x100], settings[0x200], opad[0x80];
    static InputTable ot, pt;   /* the original's 0x218 bytes, the same layout */
    if (sizeof ot < 0x214) return 2;
    *(uint32_t *)opad = 0x4bee94;                       /* the pad's vtable */
    for (int k = 0; k < 8; k++) ((int32_t *)(opad + 0x60))[k] = k;   /* a device with all eight axes */
    *(void **)(app + 0xbc) = settings;
    InputBindings b;
    memset(&b, 0, sizeof b);
    Pad p;
    memset(&p, 0, sizeof p);
    p.pov = PAD_POV_NONE;
    long bad = 0, sets = 0;
    for (int f = 0; f < frames; f++) {
        if (f % 500 == 0) {   /* other bindings: Setup's, then any code */
            input_bindings_default(&b);
            if (f) for (int a = 0; a < 18; a++)
                for (int s = 0; s < 2; s++) {
                    static const uint32_t from[5] = { 0, 0x200, 0x280, 0x300, 0x400 }, len[5] = { 0x100, 34, 6, 18, 1 };
                    int c = (int)rnd(5);
                    b.key[a][s] = from[c] + rnd(len[c]);
                }
            memcpy(settings + 0x108, b.key, sizeof b.key);
        }
        if (rnd(3) == 0) {   /* the pad moves: any value, the edges of the dead zone, the ends, the middle */
            static const int32_t edge[9] = { 0, 1, -1, 1228, -1228, 1229, -1229, 4096, -4096 };
            for (int k = 0; k < 8; k++) p.axis[k] = rnd(2) ? edge[rnd(9)] : (int32_t)rnd(8193) - 4096;
            for (int k = 0; k < 32; k++) p.button[k] = rnd(4) ? 0 : 0x80;
            p.pov = rnd(3) ? rnd(8) * 4500 : rnd(2) ? PAD_POV_NONE : 0xffff;
            p.second = rnd(8) != 0;
        }
        memcpy(opad + 0xc, p.axis, 32);
        memcpy(opad + 0x2c, &p.pov, 4);
        memcpy(opad + 0x3c, p.button, 32);
        opad[0x5c] = p.second;
        float dt = (float)(1 + rnd(1000)) * 0.0001f;
        unsigned cw = _controlfp(0, 0);
        _controlfp(_PC_24, _MCW_PC);
        ((BeginFn)0x484090)(&ot, dt);
        ((PadFn)0x4043a0)(app, opad, &ot, 0);
        ((PadFn)0x4043a0)(app, opad, &ot, 1);
        ((EndFn)0x4840c0)(&ot);
        _controlfp(cw, _MCW_PC);
        input_begin(&pt, dt);
        input_pad(&pt, &b, &p);
        input_end(&pt);
        for (int a = 0; a < INPUT_NACT; a++) {
            sets += pt.a[a].state != 0;
            if (memcmp(&ot.a[a], &pt.a[a], sizeof(InputAct)) && bad++ < 10)
                printf("frame %d action %d: value %.9g / %.9g held %.9g / %.9g state %08x / %08x\n", f, a, ot.a[a].value,
                       pt.a[a].value, ot.a[a].held, pt.a[a].held, ot.a[a].state, pt.a[a].state);
        }
    }
    printf("%d frames, %ld actions down or let go, %ld entries differ\n", frames, sets, bad);
    return bad != 0;
}
