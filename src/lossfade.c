/* lossfade.c - type 210's placement (0x45bea0). See lossfade.h.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <math.h>
#include "lossfade.h"

void lossfade_place(const DialogCam *c, float t, float len, int k, LossFadeObj *o)
{
    float u = t / len;
    float ang = u * 3.14159274f;                               /* 0x4bbddc */
    float cs = (float)cos(ang), sn = (float)sin(ang), nsn = -sn;
    /* fsin and fcos are not rounded by the precision control: each tangent is their extended quotient, rounded to a
     * float once by fdivp; the cosine and sine of the turn are stored as floats first */
    const double c175 = 0.30543258413672447;                   /* 0x4bd5b8: 17.5 degrees */
    float tan17 = (float)(sin(c175) / cos(c175));
    float x = c->fov * 0.00872664526f;                         /* 0x4bd59c: pi / 360 */
    float tx = (float)(sin(x) / cos(x)), s = tx / tan17;
    float a = 0, b = 0, d = 100.0f;                            /* [0x55861c], [0x558620], 0x4ce37c */
    float X[3], Y[3], Z[3];
    for (int r = 0; r < 3; r++) {
        float x0 = c->c[0][r] * -1.0f, y0 = c->c[2][r];       /* 0x4bbd94 */
        X[r] = (cs * x0 + nsn * y0) + 0.0f;
        Y[r] = (sn * x0 + cs * y0) + 0.0f;
        Z[r] = c->c[1][r];
    }
    if (k == 1) {
        const double pi = 3.1415927410125732;                   /* 0x4bd5b0 */
        float cp = (float)cos(pi), sp = (float)sin(pi), nsp = -sp;   /* cp stays on the stack: -(1 - 4e-15), the same
                                                                       * products as -1 in floats */
        for (int r = 0; r < 3; r++) {
            float y0 = Y[r], z0 = Z[r];
            Y[r] = (cp * y0 + nsp * z0) + 0.0f;
            Z[r] = (sp * y0 + cp * z0) + 0.0f;
        }
        b = ((1.0f - u) * 310.0f - 85.0f) + b;                 /* 0x4bd5a8, 0x4bd5a4 */
    } else {
        b = b - ((1.0f - u) * 320.0f - 85.0f);                 /* 0x4bd4d4 */
        a = k == 2 ? a - 28.0f : a + 28.0f;                    /* 0x4bd5a0 */
        d = d + 15.0f;                                         /* 0x4bbdf0 */
    }
    float sa = s * a, sb = s * b;
    o->scale = 0.09f * s;                                      /* 0x4ce380 */
    for (int r = 0; r < 3; r++) {
        float p = sa * c->c[0][r] + c->eye[r];
        p = sb * c->c[1][r] + p;
        p = d * c->c[2][r] + p;                                /* 0x45c470 */
        o->ax[0][r] = X[r], o->ax[1][r] = Y[r], o->ax[2][r] = Z[r], o->pos[r] = p;
    }
}
