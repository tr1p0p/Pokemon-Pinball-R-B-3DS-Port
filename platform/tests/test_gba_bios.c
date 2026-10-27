/*
 * Pokémon Pinball RS — port 3DS/DS
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Banc de test hôte : vérifie que Sqrt et ArcTan2 reproduisent bit-à-bit
 * le BIOS GBA.
 *
 * Les valeurs de référence proviennent des dumps matériels publiés par
 * retrointernals (https://github.com/retrointernals/gba-bios-reference) :
 *   - results/arctan2_boundary_dump.csv : balayage des 393 216 points de
 *     frontière d'ArcTan2 (6 familles de rayons, k de 0 à 0xFFFF).
 *
 * On compile le VRAI platform/common/port/gba_bios.c en natif : les
 * buffers mémoire GBA viennent de gba_mem.c, et port_WaitForNextFrame
 * d'un stub local.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gba_bios.h"

/* Stub de synchronisation de frame : ce test n'a pas besoin de frame. */
volatile uint32_t gPortFrameCounter = 0;
uint32_t port_WaitForNextFrame(void) {
    return ++gPortFrameCounter;
}

/* --- Lecture du dump ArcTan2 ---------------------------------------- */

/* Chaque famille de rayons du dump correspond à une relation entre x, y
 * et le paramètre k. Le paramètre est un entier 16 bits SIGNÉ : k=0x8000
 * vaut -32768 (et non +32768). Les offsets k+1 / k-1 sont calculés en
 * 32 bits.
 *
 * Le BIOS lit r0/r1 comme des s32, ce qui autorise des coordonnées
 * comme +32768 (cas « anti » avec k=-32768). Le cœur s32
 * port_ArcTan2S32 est donc testé sur ce domaine complet. */
typedef void (*LineFn)(int32_t k, int32_t* x, int32_t* y);

static void line_diag(int32_t k, int32_t* x, int32_t* y) {
    *x = k;
    *y = k;
}
static void line_anti(int32_t k, int32_t* x, int32_t* y) {
    *x = k;
    *y = -k;
}
static void line_xaxis(int32_t k, int32_t* x, int32_t* y) {
    *x = k;
    *y = 0;
}
static void line_yaxis(int32_t k, int32_t* x, int32_t* y) {
    *x = 0;
    *y = k;
}
static void line_diag_above(int32_t k, int32_t* x, int32_t* y) {
    *x = k;
    *y = k + 1;
}
static void line_diag_below(int32_t k, int32_t* x, int32_t* y) {
    *x = k;
    *y = k - 1;
}

static int test_arctan2_dump(const char* path) {
    FILE* f = fopen(path, "r");
    char line[256];
    unsigned long checked = 0;
    unsigned long mismatches = 0;
    unsigned long skipped = 0;

    if (f == NULL) {
        fprintf(stderr, "Impossible d'ouvrir %s\n", path);
        return 1;
    }

    if (fgets(line, sizeof(line), f) == NULL) {
        fprintf(stderr, "Fichier vide\n");
        fclose(f);
        return 1;
    }

    while (fgets(line, sizeof(line), f) != NULL) {
        char kind[32];
        unsigned long k;
        unsigned long expected;
        LineFn fn = NULL;
        int32_t x = 0;
        int32_t y = 0;

        if (sscanf(line, "%31[^,],%lx,%lx", kind, &k, &expected) != 3) {
            continue;
        }

        /* k est un entier 16 bits signé : 0x8000 vaut -32768. */
        int32_t ks = (int32_t)(int16_t)(uint16_t)k;

        if (strcmp(kind, "diag") == 0) {
            fn = line_diag;
        } else if (strcmp(kind, "anti") == 0) {
            fn = line_anti;
        } else if (strcmp(kind, "xaxis") == 0) {
            fn = line_xaxis;
        } else if (strcmp(kind, "yaxis") == 0) {
            fn = line_yaxis;
        } else if (strcmp(kind, "diag_above") == 0) {
            fn = line_diag_above;
        } else if (strcmp(kind, "diag_below") == 0) {
            fn = line_diag_below;
        }

        if (fn == NULL) {
            skipped++;
            continue;
        }

        fn(ks, &x, &y);

        const uint16_t got = (uint16_t)port_ArcTan2S32(x, y);
        if (got != (uint16_t)expected) {
            if (mismatches < 20) {
                fprintf(stderr,
                        "  MISMATCH port_ArcTan2S32(%d, %d) [k=0x%04lX, %s] = 0x%04X, "
                        "attendu 0x%04lX\n",
                        x, y, k, kind, got, expected);
            }
            mismatches++;
        }
        checked++;
    }

    fclose(f);
    printf("ArcTan2 (dump hardware)   : %lu points verifies, %lu ecarts\n",
           checked, mismatches);
    if (skipped != 0) {
        printf("                          : %lu lignes non reconnues (ignorees)\n",
               skipped);
    }
    return mismatches == 0 ? 0 : 1;
}

/* --- Test ArcTan2 sur cas de reference ----------------------------- */
typedef struct {
    int16_t x;
    int16_t y;
    uint16_t expected;
} Arctan2Case;

/* Valeurs documentées dans docs/swi_0A_arctan2.md du dépôt de référence
 * (vérifiées sur matériel réel). */
static const Arctan2Case kArctan2Cases[] = {
    {  0,     0,     0x0000 },
    {  1,     0,     0x0000 },
    { -1,     0,     0x8000 },
    {  0,     1,     0x4000 },
    {  0,    -1,     0xC000 },
    {  1,     1,     0x2000 },
    { -1,     1,     0x6000 },
    { -1,    -1,     0xA000 },
    {  1,    -1,     0xE000 },
    { 100,   50,     0x12E4 },
    {  50,  100,     0x2D1C },
    {  0x1000, 0x3000, 0x32E5 },
    {  0x4000, 0x4000, 0x2000 },
    { -0x4000, -0x4000, 0xA000 },
};

static int test_arctan2_cases(void) {
    unsigned long mismatches = 0;
    const size_t n = sizeof(kArctan2Cases) / sizeof(kArctan2Cases[0]);

    for (size_t i = 0; i < n; i++) {
        const Arctan2Case* c = &kArctan2Cases[i];
        const uint16_t got = (uint16_t)ArcTan2(c->x, c->y);
        if (got != c->expected) {
            fprintf(stderr, "  MISMATCH ArcTan2(%d, %d) = 0x%04X, attendu 0x%04X\n",
                    c->x, c->y, got, c->expected);
            mismatches++;
        }
    }

    printf("ArcTan2 (cas de reference) : %zu verifies, %lu ecarts\n", n, mismatches);
    return mismatches == 0 ? 0 : 1;
}

/* --- Test Sqrt ------------------------------------------------------ */
static int test_sqrt(void) {
    unsigned long mismatches = 0;

    for (uint32_t i = 0; i < 70000; i++) {
        const uint32_t r = (uint32_t)Sqrt(i);
        if (r * r > i || (r + 1) * (r + 1) <= i) {
            if (mismatches < 10) {
                fprintf(stderr, "  MISMATCH Sqrt(%u) = %u\n", i, r);
            }
            mismatches++;
        }
    }

    for (uint32_t r = 0; r < 256; r++) {
        if (Sqrt(r * r) != (uint16_t)r) {
            fprintf(stderr, "  MISMATCH Sqrt(%u^2) = %u\n", r, Sqrt(r * r));
            mismatches++;
        }
    }

    printf("Sqrt                       : %lu ecarts\n", mismatches);
    return mismatches == 0 ? 0 : 1;
}

/* --- Test LZ77 ------------------------------------------------------ */
/* Un flux LZ77 minimal : un littéral 'A', puis une copie à distance 1
 * de longueur 4, puis un littéral 'B'.
 *
 * Drapeau 0x40 : le bit 6 est le premier drapeau lu (MSB d'abord), donc
 * le premier élément est un littéral, le second une copie. */
static int test_lz77(void) {
    static const uint8_t kStream[] = {
        0x10, 0x06, 0x00, 0x00, /* en-tête LZ77, taille décompressée 6 */
        0x40,                   /* drapeau : littéral puis copie */
        'A',                    /* littéral */
        0x10, 0x00,             /* longueur 4, distance 1 */
        'B',                    /* littéral */
    };
    uint8_t out[16];
    int mismatches = 0;

    memset(out, 0xCC, sizeof(out));
    LZ77UnCompWram(kStream, out);

    /* 'A' + 4×'A' + 'B' = 6 octets : la taille annoncée est atteinte
     * exactement, le décompresseur s'arrête là. */
    static const uint8_t kExpected[] = { 'A', 'A', 'A', 'A', 'A', 'B' };
    if (memcmp(out, kExpected, sizeof(kExpected)) != 0) {
        fprintf(stderr, "  MISMATCH LZ77 : attendu %02X %02X %02X %02X %02X %02X, "
                        "obtenu %02X %02X %02X %02X %02X %02X\n",
                kExpected[0], kExpected[1], kExpected[2], kExpected[3],
                kExpected[4], kExpected[5],
                out[0], out[1], out[2], out[3], out[4], out[5]);
        mismatches++;
    }

    printf("LZ77                       : %d ecart(s)\n", mismatches);
    return mismatches == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
    int rc = 0;

    rc |= test_arctan2_cases();
    rc |= test_sqrt();
    rc |= test_lz77();

    if (argc > 1) {
        rc |= test_arctan2_dump(argv[1]);
    } else {
        printf("ArcTan2 (dump hardware)   : dump non fourni "
               "(passe-le en argument)\n");
    }

    if (rc == 0) {
        printf("TOUS LES TESTS PASSENT\n");
    } else {
        printf("ECHECS DETECTES\n");
    }
    return rc;
}
