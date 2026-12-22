/* gametext.c - text of ours in the game's own font. See gametext.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "gametext.h"
#include <string.h>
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
    { L"Affichage", L"HUD layout", L"Paneler", L"Paneler" },
    { L"Taille affichage", L"HUD size", L"Panelstørrelse", L"Panelstørrelse" },
    { L"Large", L"Wide", L"Bredt", L"Bredt" },
    { L"étiré", L"Stretched", L"Strakt", L"Strukket" },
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

/* the word each language's hints have for the key: Setup's defaults (fra, eng, dan, nor) */
static const wchar_t *const HINT_WORD[HINT_N][4] = {
    { L"(ESPACE)", L"(SPACE)", L"(MELLEMRUM)", L"(MELLOMROM)" },
    { L"(ALT)", L"(ALT)", L"(ALT)", L"(ALT)" },
    { L"(TAB)", L"(TAB)", L"(TAB)", L"(TAB)" },
    { L"(MAJ)", L"(SHIFT)", L"(SKIFT)", L"(SKIFT)" },
};

static int code_len(const uint16_t *s)
{
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

void gametext_hints_init(GameHints *g)
{
    memset(g, 0, sizeof *g);
    g->n = -1;
}

static void hints_find(GameHints *g, const TextBank *b)
{
    int lang = font_lang(b);
    uint16_t word[HINT_N][16];
    g->n = 0;
    for (int k = 0; k < HINT_N; k++) gametext_encode(b, HINT_WORD[k][lang], word[k], 16);
    for (uint32_t i = 0; i < b->nstr; i++) {
        int len = code_len(b->str[i]);
        for (int k = 0; k < HINT_N; k++) {
            int wl = code_len(word[k]);
            for (int at = 0; at + wl <= len; at++) {
                if (memcmp(b->str[i] + at, word[k], (size_t)wl * 2)) continue;
                if (g->n == (int)(sizeof g->h / sizeof g->h[0])) return;
                g->h[g->n].str = i, g->h[g->n].key = k, g->h[g->n].was = b->str[i];
                g->h[g->n].at = at + 1, g->h[g->n].len = wl - 2;
                g->n++;
                k = HINT_N;   /* no string has two */
                break;
            }
        }
    }
}

void gametext_hints(GameHints *g, TextBank *b, const wchar_t name[HINT_N][24])
{
    if (g->n >= 0 && !memcmp(g->name, name, sizeof g->name)) return;
    if (g->n < 0) hints_find(g, b);
    memcpy(g->name, name, sizeof g->name);
    for (int i = 0; i < g->n; i++) {
        const wchar_t *nm = name[g->h[i].key];
        const uint16_t *was = g->h[i].was;
        const int cap = (int)(sizeof g->h[i].text / sizeof g->h[i].text[0]);
        uint16_t code[24];
        gametext_encode(b, nm, code, 24);
        int at = g->h[i].at, n = code_len(code), rest = code_len(was) - at - g->h[i].len;
        b->str[g->h[i].str] = was;
        if (!nm[0] || at + n + rest >= cap) continue;
        memcpy(g->h[i].text, was, (size_t)at * 2);
        memcpy(g->h[i].text + at, code, (size_t)n * 2);
        memcpy(g->h[i].text + at + n, was + at + g->h[i].len, (size_t)(rest + 1) * 2);
        b->str[g->h[i].str] = g->h[i].text;
    }
}
