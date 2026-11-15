/*
 * Pokémon Pinball RS — 3DS/DS port
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Host test bench: checks that Sqrt and ArcTan2 reproduce the GBA BIOS
 * bit-for-bit.
 *
 * The reference values come from hardware dumps published by
 * retrointernals (https://github.com/retrointernals/gba-bios-reference) :
 *   - results/arctan2_boundary_dump.csv : sweep of the 393 216
 *     ArcTan2 boundary points (6 radius families, k from 0 to 0xFFFF).
 *
 * We compile the REAL platform/common/port/gba_bios.c natively: the GBA
 * memory buffers come from gba_mem.c, and port_WaitForNextFrame
 * from a local stub.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/gba_bios.h"

/* Frame synchronization stub: this test needs no frames. */
volatile uint32_t gPortFrameCounter = 0;
uint32_t port_WaitForNextFrame(void) {
    return ++gPortFrameCounter;
}

/* --- Reading the ArcTan2 dump --------------------------------------- */

/* Each radius family in the dump corresponds to a relation between x, y
 * and the parameter k. The parameter is a SIGNED 16-bit integer: k=0x8000
 * means -32768 (not +32768). The k+1 / k-1 offsets are computed in
 * 32 bits.
 *
 * The BIOS reads r0/r1 as s32, which allows coordinates
 * such as +32768 ("anti" case with k=-32768). The s32
 * core port_ArcTan2S32 is therefore tested over this full domain. */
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
        fprintf(stderr, "Cannot open %s\n", path);
        return 1;
    }

    if (fgets(line, sizeof(line), f) == NULL) {
        fprintf(stderr, "Empty file\n");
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

        /* k is a signed 16-bit integer: 0x8000 means -32768. */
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
                        "expected 0x%04lX\n",
                        x, y, k, kind, got, expected);
            }
            mismatches++;
        }
        checked++;
    }

    fclose(f);
    printf("ArcTan2 (hardware dump)   : %lu points checked, %lu mismatches\n",
           checked, mismatches);
    if (skipped != 0) {
        printf("                          : %lu unrecognized lines (skipped)\n",
               skipped);
    }
    return mismatches == 0 ? 0 : 1;
}

/* --- ArcTan2 test on reference cases -------------------------------- */
typedef struct {
    int16_t x;
    int16_t y;
    uint16_t expected;
} Arctan2Case;

/* Values documented in docs/swi_0A_arctan2.md of the reference
 * repository (verified on real hardware). */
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
            fprintf(stderr, "  MISMATCH ArcTan2(%d, %d) = 0x%04X, expected 0x%04X\n",
                    c->x, c->y, got, c->expected);
            mismatches++;
        }
    }

    printf("ArcTan2 (reference cases) : %zu checked, %lu mismatches\n", n, mismatches);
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

    printf("Sqrt                       : %lu mismatches\n", mismatches);
    return mismatches == 0 ? 0 : 1;
}

/* --- LZ77 test ------------------------------------------------------ */
/* A minimal LZ77 stream: a literal 'A', then a copy at distance 1
 * of length 4, then a literal 'B'.
 *
 * Flag 0x40: bit 6 is the first flag read (MSB first), so
 * the first item is a literal, the second a copy. */
static int test_lz77(void) {
    static const uint8_t kStream[] = {
        0x10, 0x06, 0x00, 0x00, /* LZ77 header, decompressed size 6 */
        0x40,                   /* flag : literal then copy */
        'A',                    /* literal */
        0x10, 0x00,             /* length 4, distance 1 */
        'B',                    /* literal */
    };
    uint8_t out[16];
    int mismatches = 0;

    memset(out, 0xCC, sizeof(out));
    LZ77UnCompWram(kStream, out);

    /* 'A' + 4×'A' + 'B' = 6 bytes: the announced size is reached
     * exactly, the decompressor stops there. */
    static const uint8_t kExpected[] = { 'A', 'A', 'A', 'A', 'A', 'B' };
    if (memcmp(out, kExpected, sizeof(kExpected)) != 0) {
        fprintf(stderr, "  MISMATCH LZ77 : expected %02X %02X %02X %02X %02X %02X, "
                        "got %02X %02X %02X %02X %02X %02X\n",
                kExpected[0], kExpected[1], kExpected[2], kExpected[3],
                kExpected[4], kExpected[5],
                out[0], out[1], out[2], out[3], out[4], out[5]);
        mismatches++;
    }

    printf("LZ77                       : %d mismatch(es)\n", mismatches);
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
        printf("ArcTan2 (hardware dump)   : no dump provided "
               "(pass it as an argument)\n");
    }

    if (rc == 0) {
        printf("ALL TESTS PASS\n");
    } else {
        printf("ERRORS DETECTED\n");
    }
    return rc;
}
