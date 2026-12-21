/* gametext.c - text of ours in the game's own font. See gametext.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "gametext.h"
#include <wctype.h>

/* the letters of each common bank's font, code 1 first (docs/FORMAT_RCK.md 4, tools/rckparse.py FONT_CHARS). Each
 * language has its own order; the number of glyphs tells them apart */
static const struct { uint32_t nglyph; const wchar_t *chars; } FONT[4] = {
    { 103, L"0123456789@XOCT°]`|[I%=/:+'\".-a QuiterEsû?onNSLRUApylchvJdBégVmfMqbjxP,(DHK®)FêàGkèY’z!âîç;ÊÀÈôœ_Ww&ëZ©" },   /* fra */
    { 94, L"0123456789@XOCT°]`|[I%=/:+'\".-a QuitAreyos?nYNSELBKPhRbkwdvFGcplgmVfMjD,(UH®)!™’WJxz…q;_&ëéôZ©" },   /* eng */
    { 101, L"0123456789@XOCT°]`|[I%=/:+'\".-a AfslutErdike?FoæJNjVÆLGBypåSRnvhmbgMéØK,Dc(UH®)øPYw!™Å…’Wê;Ê_x&ëôZzQ©" },   /* dan */
    { 99, L"0123456789@XOCT°]`|[I%=/:+'\".-a SluteErdsik?FoJNVgBAKypåRnvhfmLMbj,(DUH®)æøcPYw™!ÅéG…ØÆ; _Wx&ëôZzQ©" },   /* nor */
};

/* the action names are Detect.exe's own (its strings 0x87 .. 0x92) */
static const wchar_t *const TEXT[GT_END - GT_FIRST][4] = {   /* fra, eng, dan, nor */
    { L"Graphismes", L"Graphics", L"Grafik", L"Grafikk" },
    { L"Contrôles", L"Controls", L"Styring", L"Kontroller" },
    { L"Résolution", L"Resolution", L"Opløsning", L"Oppløsning" },
    { L"Plein écran", L"Full screen", L"Fuld skærm", L"Fullskjerm" },
    { L"Synchro verticale", L"Vertical sync", L"Vertikal synk.", L"Vertikal synk." },
    { L"Anticrénelage", L"Antialiasing", L"Kantudjævning", L"Kantutjevning" },
    { L"Clavier", L"Keyboard", L"Tastatur", L"Tastatur" },
    { L"Manette", L"Controller", L"Controller", L"Kontroller" },
    { L"Par défaut", L"Defaults", L"Standard", L"Standard" },
    { L"Appuyez sur un bouton", L"Press a button", L"Tryk på en knap", L"Trykk på en knapp" },
    { L"Haut", L"Up", L"Op", L"Opp" },
    { L"Bas", L"Down", L"Ned", L"Ned" },
    { L"Gauche", L"Left", L"Venstre", L"Venstre" },
    { L"Droite", L"Right", L"Højre", L"Høyre" },
    { L"Sauter", L"Jump", L"Hop", L"Hopp" },
    { L"Utiliser rêve", L"Use dream", L"Brug drøm", L"Bruk drøm" },
    { L"Rêve suivant", L"Next dream", L"Næste drøm", L"Neste drøm" },
    { L"Rêve précédent", L"Previous dream", L"Forrige drøm", L"Tidligere drøm" },
    { L"Retour", L"Back", L"Tilbage", L"Tilbake" },
    { L"Pause", L"Pause", L"Pause", L"Pause" },
};

static int font_lang(const TextBank *b)
{
    for (int i = 0; i < 4; i++)
        if (b->nglyph == FONT[i].nglyph) return i;
    return 1;
}

static int code_of(const wchar_t *chars, wchar_t c)
{
    const wchar_t *p = c ? wcschr(chars, c) : NULL;
    return p ? (int)(p - chars) + 1 : 0;
}

void gametext_encode(const TextBank *b, const wchar_t *s, uint16_t *out, int cap)
{
    const wchar_t *chars = FONT[font_lang(b)].chars;
    int n = 0;
    for (; *s && n < cap - 1; s++) {
        int c = code_of(chars, *s);
        if (!c) c = code_of(chars, (wchar_t)towupper(*s));
        if (!c) c = code_of(chars, (wchar_t)towlower(*s));
        out[n++] = (uint16_t)(c ? c : code_of(chars, L'?'));
    }
    out[n] = 0;
}

const uint16_t *gametext_string(const TextBank *b, uint32_t ref)
{
    static uint16_t buf[16][64];
    static int k;
    if (ref < GT_FIRST || ref >= GT_END) return text_string(b, ref);
    k = (k + 1) & 15;
    gametext_encode(b, TEXT[ref - GT_FIRST][font_lang(b)], buf[k], 64);
    return buf[k];
}
