/*
 * Pokémon Pinball RS — PLAYER lane ROM loader (3DS)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The embedded GBA data objects are zero-filled stubs in a PLAYER build. This
 * loader refills them from the player's own ROM at boot, after checking that
 * the file is a genuine base image (game code + size + strict SHA-1). An
 * optional rom.ips patch is overlaid both on the patched hash and on the
 * copied chunks; the RAW hash always sees the unpatched bytes.
 *
 * shortcut: an IPS that changes the ROM size (e.g. the PLUS 16 MB output) is
 * not representable — the raw file must be the genuine base size, upgrade =
 * stream a patch-aware reader that can append.
 */

#include <3ds.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rom_loader_3ds.h"

#if PORT_PLAYER

#define ROM_PATH "sdmc:/3ds/pinball/rom.gba"
#define IPS_PATH "sdmc:/3ds/pinball/rom.ips"
#define BPS_PATH "sdmc:/3ds/pinball/rom.bps"
#define MAX_IPS  8192
#define IO_BUF   16384

/* The generated table spells its symbols with the generator's base id. */
#ifdef PORT_BASE_EU
#define RSUF eu
#else
#define RSUF usa
#endif
#define CAT2(a, b) a##b
#define CAT(a, b)  CAT2(a, b)
#define FIXUPS CAT(gPortRomFixups, RSUF)
#define COUNT  CAT(gPortRomFixupsCount, RSUF)
#define ESIZE  CAT(gPortRomExpectedSize, RSUF)
#define ESHA1  CAT(gPortRomSha1, RSUF)
#define ECODE  CAT(gPortRomGameCode, RSUF)

extern u32 FIXUPS[];   /* { dest, dest_intra, romOff, size } × count */
extern u32 COUNT[];
extern u32 ESIZE[];
extern u32 ESHA1[];    /* 20 words */
extern u32 ECODE[];    /* { len, b0, b1, b2, b3 } */

static char sErrBuf[256];
static const char *sErr;
static const char *sNote;

static int fail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(sErrBuf, sizeof(sErrBuf), fmt, ap);
    va_end(ap);
    sErr = sErrBuf;
    return 1;
}

const char *Port_RomLoaderError(void) { return sErr; }
const char *Port_RomLoaderNote(void)  { return sNote; }

/* --- Small self-contained SHA-1 (FIPS 180-4) ----------------------------- */
typedef struct {
    u32 h[5];
    u64 total;
    u8 buf[64];
    u32 used;
} Sha1;

static u32 rol32(u32 x, int n) { return (x << n) | (x >> (32 - n)); }

static void sha1Block(Sha1 *s, const u8 *p) {
    u32 w[80], a, b, c, d, e;
    for (int i = 0; i < 16; i++)
        w[i] = ((u32)p[i*4] << 24) | ((u32)p[i*4+1] << 16) |
               ((u32)p[i*4+2] << 8) | (u32)p[i*4+3];
    for (int i = 16; i < 80; i++)
        w[i] = rol32(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4];
    for (int i = 0; i < 80; i++) {
        u32 f, k;
        if (i < 20)      { f = (b & c) | (~b & d); k = 0x5a827999u; }
        else if (i < 40) { f = b ^ c ^ d;          k = 0x6ed9eba1u; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdcu; }
        else             { f = b ^ c ^ d;          k = 0xca62c1d6u; }
        u32 t = rol32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol32(b, 30); b = a; a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}

static void sha1Init(Sha1 *s) {
    s->h[0] = 0x67452301u; s->h[1] = 0xefcdab89u; s->h[2] = 0x98badcfeu;
    s->h[3] = 0x10325476u; s->h[4] = 0xc3d2e1f0u;
    s->total = 0; s->used = 0;
}

static void sha1Update(Sha1 *s, const u8 *p, u32 n) {
    s->total += n;
    if (s->used) {
        u32 take = 64 - s->used;
        if (take > n) take = n;
        memcpy(s->buf + s->used, p, take);
        s->used += take; p += take; n -= take;
        if (s->used == 64) { sha1Block(s, s->buf); s->used = 0; }
    }
    while (n >= 64) { sha1Block(s, p); p += 64; n -= 64; }
    if (n) { memcpy(s->buf, p, n); s->used = n; }
}

static void sha1Final(Sha1 *s, u8 out[20]) {
    u64 bits = s->total * 8;
    u8 pad[72], len[8];
    u32 z = (s->used < 56) ? (55 - s->used) : (119 - s->used);
    memset(pad, 0, sizeof(pad));
    pad[0] = 0x80;
    sha1Update(s, pad, 1 + z);
    for (int i = 0; i < 8; i++) len[i] = (u8)(bits >> (56 - i * 8));
    sha1Update(s, len, 8);
    for (int i = 0; i < 5; i++) {
        out[i*4+0] = (u8)(s->h[i] >> 24); out[i*4+1] = (u8)(s->h[i] >> 16);
        out[i*4+2] = (u8)(s->h[i] >> 8);  out[i*4+3] = (u8)s->h[i];
    }
}

/* --- IPS sidecar (offset/size records, normal + RLE) --------------------- */
typedef struct {
    u32 off, len;
    u8 *data;      /* NULL for an RLE record */
    u16 count;     /* nonzero only for RLE */
    u8 value;
} IpsRec;

typedef struct { IpsRec *v; int n; } Ips;

static void ipsFree(Ips *ips) {
    for (int i = 0; i < ips->n; i++) free(ips->v[i].data);
    free(ips->v);
    ips->v = NULL; ips->n = 0;
}

static int be16(FILE *f, u16 *out) {
    u8 b[2];
    if (fread(b, 1, 2, f) != 2) return 0;
    *out = (u16)(((u16)b[0] << 8) | b[1]);
    return 1;
}

/* 0 = no sidecar (fine), 1 = loaded, -1 = malformed (sErr set). */
static int ipsLoad(const char *path, Ips *ips) {
    FILE *f = fopen(path, "rb");
    u8 magic[5];
    IpsRec *r;
    int n = 0;
    if (f == NULL) return 0;
    if (fread(magic, 1, 5, f) != 5 || memcmp(magic, "PATCH", 5)) {
        fclose(f);
        fail("rom.ips: bad magic (expected PATCH)");
        return -1;
    }
    r = malloc(sizeof(*r) * MAX_IPS);
    if (r == NULL) { fclose(f); fail("rom.ips: out of memory"); return -1; }
    ips->v = r; ips->n = 0; /* so ipsFree() can clean a partial parse */
    for (;;) {
        u8 b[3];
        u16 sz;
        IpsRec *rec;
        if (fread(b, 1, 3, f) != 3) { fail("rom.ips: truncated offset"); goto bad; }
        u32 off = ((u32)b[0] << 16) | ((u32)b[1] << 8) | b[2];
        if (off == 0xFFFFFFu) break; /* terminator; optional EOF record ignored */
        if (!be16(f, &sz)) { fail("rom.ips: truncated record size"); goto bad; }
        if (n >= MAX_IPS) { fail("rom.ips: too many records (cap %d)", MAX_IPS); goto bad; }
        rec = &r[n++];
        ips->n = n;
        rec->off = off; rec->data = NULL; rec->count = 0; rec->value = 0;
        if (sz == 0) {
            u16 cnt;
            if (!be16(f, &cnt) || cnt == 0 || fread(&rec->value, 1, 1, f) != 1) {
                fail("rom.ips: truncated RLE record"); goto bad;
            }
            rec->count = cnt; rec->len = cnt;
        } else {
            rec->data = malloc(sz);
            if (rec->data == NULL || fread(rec->data, 1, sz, f) != sz) {
                fail("rom.ips: truncated data record"); goto bad;
            }
            rec->len = sz;
        }
    }
    fclose(f);
    return 1;
bad:
    fclose(f);
    ipsFree(ips);
    return -1;
}

/* Overlay every record intersecting [romOff, romOff+len) onto dst.
 * Records are applied in file order, so a later record wins on overlap. */
static void ipsApply(const Ips *ips, u8 *dst, u32 romOff, u32 len) {
    u32 end = romOff + len;
    for (int i = 0; i < ips->n; i++) {
        const IpsRec *r = &ips->v[i];
        u32 a = r->off > romOff ? r->off : romOff;
        u32 b = (r->off + r->len < end) ? (r->off + r->len) : end;
        for (u32 p = a; p < b; p++)
            dst[p - romOff] = r->count ? r->value : r->data[p - r->off];
    }
}

static int fileExists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) return 0;
    fclose(f);
    return 1;
}

/* --- Boot entry ---------------------------------------------------------- */
int Port_RomLoaderInit(void) {
    static const u8 USA_CODE[4] = {'B', 'P', 'P', 'E'};
    static const u8 EU_CODE[4]  = {'B', 'P', 'P', 'P'};
    /* rom_profiles.toml [mod.*].output_sha1 — informational note only. */
    static const u8 PLUS_OUT[20] = {
        0xed,0xba,0x55,0xcd,0xc8,0x4c,0xd0,0xd9,0x94,0x76,
        0x2d,0x61,0xed,0x80,0x7f,0x33,0x94,0x6c,0xd3,0x54};
    static const u8 DX_OUT[20] = {
        0x7d,0xa7,0xd7,0x1d,0x23,0xd6,0x30,0xf5,0x5e,0x10,
        0xd1,0x37,0x99,0x1a,0x00,0x47,0xec,0x02,0x3f,0x76};
#ifdef PORT_BASE_EU
    const int builtEu = 1;
#else
    const int builtEu = 0;
#endif
    FILE *f = NULL;
    Ips ips = {NULL, 0};
    u8 *raw = NULL, *work = NULL, hdr[0x200], rawHash[20], patchedHash[20];
    u8 expectedHash[20];
    Sha1 sr, sp;
    u32 expected, count, pos = 0;
    long fsize;
    int rc = 1, isUsa, isEu, got;

    sErr = NULL; sNote = NULL;
    archiveMountSdmc();

    if (fileExists(BPS_PATH)) {
        fail("BPS not supported yet: convert rom.bps to rom.ips (base ROM required)");
        goto out;
    }
    f = fopen(ROM_PATH, "rb");
    if (f == NULL) {
        fail("ROM missing: put rom.gba in sdmc:/3ds/pinball/");
        goto out;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (fsize = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fail("ROM seek failed: %s", ROM_PATH);
        goto out;
    }
    expected = ESIZE[0];
    if ((u32)fsize != expected) {
        fail("ROM size %lu, expected %u bytes", (unsigned long)fsize,
             (unsigned)expected);
        goto out;
    }
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
        fail("ROM too short: cannot read 0x200 header");
        goto out;
    }
    isUsa = memcmp(hdr + 0xAC, USA_CODE, 4) == 0;
    isEu  = memcmp(hdr + 0xAC, EU_CODE, 4) == 0;
    if (!isUsa && !isEu) {
        fail("unrecognized ROM: game code at 0xAC is not BPPE/BPPP");
        goto out;
    }
    if ((isUsa && builtEu) || (isEu && !builtEu)) {
        fail(builtEu ? "ROM is USA, build is EU (use BASE=us or an EU ROM)"
                     : "ROM is EU, build is USA (use BASE=eu or a USA ROM)");
        goto out;
    }
    /* The table stores each game-code byte as its own .word, not packed. */
    {
        const u8 *builtCode = builtEu ? EU_CODE : USA_CODE;
        if (ECODE[0] != 4 ||
            (u8)ECODE[1] != builtCode[0] || (u8)ECODE[2] != builtCode[1] ||
            (u8)ECODE[3] != builtCode[2] || (u8)ECODE[4] != builtCode[3]) {
            fail("fixup table game code inconsistent with this build");
            goto out;
        }
    }

    if (ipsLoad(IPS_PATH, &ips) < 0) goto out;

    /* One streaming pass: raw SHA-1 on untouched bytes, patched SHA-1 on a
     * per-block working copy with the overlapping records overlaid. */
    raw = malloc(IO_BUF);
    work = malloc(IO_BUF);
    if (raw == NULL || work == NULL) {
        fail("ROM loader: out of memory"); goto out;
    }
    sha1Init(&sr); sha1Init(&sp);
    if (fseek(f, 0, SEEK_SET) != 0) { fail("ROM rewind failed"); goto out; }
    while ((got = (int)fread(raw, 1, IO_BUF, f)) > 0) {
        sha1Update(&sr, raw, (u32)got);
        memcpy(work, raw, (size_t)got);
        ipsApply(&ips, work, pos, (u32)got);
        sha1Update(&sp, work, (u32)got);
        pos += (u32)got;
    }
    if (ferror(f) || pos != expected) {
        fail("ROM read error at 0x%x", pos); goto out;
    }
    sha1Final(&sr, rawHash);
    sha1Final(&sp, patchedHash);
    for (int i = 0; i < 20; i++) expectedHash[i] = (u8)ESHA1[i];
    if (memcmp(rawHash, expectedHash, 20)) {
        fail("ROM SHA-1 mismatch: not a genuine base image"); goto out;
    }
    if (!memcmp(patchedHash, PLUS_OUT, 20))
        sNote = "mod detected: PLUS";
    else if (!memcmp(patchedHash, DX_OUT, 20))
        sNote = "mod detected: DX";
    else if (ips.n > 0)
        sNote = "unknown patch accepted";

    /* Replay the generated fixups; each chunk is read straight into its stub. */
    count = COUNT[0];
    if (count == 0 || count > MAX_IPS) {
        fail("fixup table count invalid (%u)", (unsigned)count); goto out;
    }
    for (u32 i = 0; i < count; i++) {
        u32 *e = FIXUPS + i * 4;
        u32 romOff = e[2], len = e[3];
        u8 *dst = (u8 *)e[0] + e[1]; /* symbol + intra-block offset */
        if (len == 0 || romOff + len > expected) {
            fail("fixup %u out of range (romOff 0x%x size 0x%x)",
                 (unsigned)i, (unsigned)romOff, (unsigned)len);
            goto out;
        }
        if (fseek(f, (long)romOff, SEEK_SET) != 0 ||
            fread(dst, 1, len, f) != len) {
            fail("fixup %u: short read at 0x%x", (unsigned)i, (unsigned)romOff);
            goto out;
        }
        ipsApply(&ips, dst, romOff, len);
    }

    /* Cheap post-check: first 16 bytes of the first chunk must match the file
     * (with the same IPS overlay applied), so a silent short replay is caught. */
    {
        u32 *e = FIXUPS;
        u32 n = e[3] < 16 ? e[3] : 16;
        u8 probe[16];
        if (fseek(f, (long)e[2], SEEK_SET) != 0 ||
            fread(probe, 1, n, f) != n) {
            fail("post-check: short read"); goto out;
        }
        ipsApply(&ips, probe, e[2], n);
        if (memcmp(probe, (u8 *)e[0] + e[1], n)) {
            fail("post-check: first chunk mismatch"); goto out;
        }
    }

    rc = 0;
out:
    if (f != NULL) fclose(f);
    free(raw);
    free(work);
    ipsFree(&ips);
    return rc;
}

#endif /* PORT_PLAYER */
