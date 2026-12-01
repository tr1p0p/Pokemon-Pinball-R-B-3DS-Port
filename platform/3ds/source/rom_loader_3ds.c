/*
 * Pokémon Pinball RS — PLAYER lane ROM loader (3DS)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The embedded GBA data objects are zero-filled stubs in a PLAYER build. This
 * loader refills them from the player's own ROM at boot, after checking that
 * the file is a genuine base image (game code + size + strict SHA-1), found
 * by scanning SD folders rather than by a fixed filename. An optional .ips
 * sidecar (derived from the chosen ROM's basename) is overlaid both on the
 * patched hash and on the copied bytes; the RAW hash sees unpatched bytes.
 *
 * The first boot converts the needed ROM slice into an SD-side cache
 * (sdmc:/3ds/pinball/gamedata.bin). Later boots validate that cache (header
 * fields + SHA-1 of the payload) and replay its single contiguous buffer via
 * memcpy — no per-fixup fseek/fread. A corrupt/stale cache falls back to the
 * ROM; the player's ROM is never written.
 *
 * shortcut: an IPS that changes the ROM size (e.g. the PLUS 16 MB output) is
 * not representable — the raw file must be the genuine base size, upgrade =
 * stream a patch-aware reader that can append.
 */

#include <3ds.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rom_loader_3ds.h"

#if PORT_PLAYER

#define MAX_IPS        8192
#define IO_BUF         16384
#define MAX_CANDIDATES 64
#define MAX_HASHES     16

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
#define DSTART CAT(gPortRomDataStart, RSUF)
#define DEND   CAT(gPortRomDataEnd, RSUF)

extern u32 FIXUPS[];   /* { dest, dest_intra, romOff, size } × count */
extern u32 COUNT[];
extern u32 ESIZE[];
extern u32 ESHA1[];    /* 20 words */
extern u32 ECODE[];    /* { len, b0, b1, b2, b3 } */
extern u32 DSTART[];   /* min romOffset kept in the payload */
extern u32 DEND[];     /* max romOffset+size kept in the payload */

/* --- On-SD gamedata cache ------------------------------------------------- */
#define CACHE_PATH    "sdmc:/3ds/pinball/gamedata.bin"
#define CACHE_TMP     CACHE_PATH ".tmp"
#define CACHE_VERSION 1u

/* 68 bytes: 8 magic + 5*4 u32 + 20 + 20, all naturally aligned (no padding).
 * Written and read by this file only, so a single struct is enough. */
typedef struct {
    char magic[8];           /* "PPBDAT" + zero pad */
    u32  version;
    u32  start;              /* ROM offset of the first kept byte */
    u32  size;               /* number of kept bytes */
    u32  count;              /* fixup count this cache was built for */
    u32  romSize;            /* ESIZE of the build */
    u8   expectedRomSha1[20];/* ESHA1 of the build */
    u8   payloadSha1[20];    /* SHA-1 of the kept bytes */
} CacheHeader;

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
        fail("IPS: bad magic (expected PATCH)");
        return -1;
    }
    r = malloc(sizeof(*r) * MAX_IPS);
    if (r == NULL) { fclose(f); fail("IPS: out of memory"); return -1; }
    ips->v = r; ips->n = 0; /* so ipsFree() can clean a partial parse */
    for (;;) {
        u8 b[3];
        u16 sz;
        IpsRec *rec;
        if (fread(b, 1, 3, f) != 3) { fail("IPS: truncated offset"); goto bad; }
        u32 off = ((u32)b[0] << 16) | ((u32)b[1] << 8) | b[2];
        if (off == 0xFFFFFFu) break; /* terminator; optional EOF record ignored */
        if (!be16(f, &sz)) { fail("IPS: truncated record size"); goto bad; }
        if (n >= MAX_IPS) { fail("IPS: too many records (cap %d)", MAX_IPS); goto bad; }
        rec = &r[n++];
        ips->n = n;
        rec->off = off; rec->data = NULL; rec->count = 0; rec->value = 0;
        if (sz == 0) {
            u16 cnt;
            if (!be16(f, &cnt) || cnt == 0 || fread(&rec->value, 1, 1, f) != 1) {
                fail("IPS: truncated RLE record"); goto bad;
            }
            rec->count = cnt; rec->len = cnt;
        } else {
            rec->data = malloc(sz);
            if (rec->data == NULL || fread(rec->data, 1, sz, f) != sz) {
                fail("IPS: truncated data record"); goto bad;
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

/* --- Progress UI ---------------------------------------------------------- */
/* Draw straight into the bottom framebuffer. A console bound to GFX_BOTTOM
 * cannot be unbound (libctru has no consoleExit) and collides with the
 * presenter's C2D bottom target, so a successful boot stays console-free.
 * The default bottom format is BGR8 = 3 bytes/pixel, memory order B,G,R;
 * both colors below have R==B, so the B/R byte order is immaterial here. */
static void progress(int pct) {
    const int SEG = 20;
    u16 w = 0, h = 0;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    int filled;
    size_t x0, barW, y0, y1;

    if (fb == NULL) return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    filled = pct * SEG / 100;

    memset(fb, 0, (size_t)w * h * 3);
    x0 = w / 10;
    barW = (size_t)w - 2 * x0;
    y0 = h / 2 - 8;
    y1 = h / 2 + 8;
    for (int i = 0; i < SEG; i++) {
        int on = i < filled;
        u8 g = on ? 255 : 48; /* green : dark gray */
        size_t a = x0 + (size_t)i * barW / SEG + 1;
        size_t b = x0 + (size_t)(i + 1) * barW / SEG - 1;
        for (size_t y = y0; y < y1; y++) {
            for (size_t x = a; x < b; x++) {
                u8 *p = fb + (y * (size_t)w + x) * 3;
                p[0] = on ? 0 : g; /* B */
                p[1] = g;          /* G */
                p[2] = on ? 0 : g; /* R */
            }
        }
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}

/* Hand a clean bottom screen to the presenter after a successful boot. */
static void clearBottom(void) {
    u16 w = 0, h = 0;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    if (fb) memset(fb, 0, (size_t)w * h * 3);
    gfxFlushBuffers();
    gfxSwapBuffers();
}

/* --- Cache read / write --------------------------------------------------- */
/* On a valid cache, return 1 and hand back a heap buffer (header.size bytes).
 * On miss/corruption/staleness, return 0 — caller falls back to the ROM. */
static int cacheLoad(CacheHeader *outH, u8 **out, u32 start, u32 size,
                     u32 count, u32 romSize, const u8 expectedHash[20]) {
    FILE *f = fopen(CACHE_PATH, "rb");
    CacheHeader h;
    Sha1 s;
    u8 sha[20];
    u8 *buf = NULL;
    int ok = 0;

    if (f == NULL) return 0;
    if (fread(&h, 1, sizeof(h), f) != sizeof(h)) goto done;
    if (memcmp(h.magic, "PPBDAT\0\0", 8) != 0) goto done;
    if (h.version != CACHE_VERSION || h.count != count || size == 0 ||
        h.start != start || h.size != size || h.romSize != romSize ||
        memcmp(h.expectedRomSha1, expectedHash, 20) != 0) goto done;
    buf = malloc(size);
    if (buf == NULL) goto done;
    if (fread(buf, 1, size, f) != size) goto done;
    sha1Init(&s); sha1Update(&s, buf, size); sha1Final(&s, sha);
    if (memcmp(sha, h.payloadSha1, 20) != 0) goto done;
    memcpy(outH, &h, sizeof(h));
    *out = buf;
    ok = 1;
done:
    fclose(f);
    if (!ok) free(buf);
    return ok;
}

/* Atomic: write <path>.tmp then rename. A failure removes the temp file;
 * boot still continues from the in-memory payload. */
static void cacheWrite(const CacheHeader *h, const u8 *payload) {
    FILE *f = fopen(CACHE_TMP, "wb");
    int ok;
    if (f == NULL) return;
    ok = fwrite(h, 1, sizeof(*h), f) == sizeof(*h) &&
         fwrite(payload, 1, h->size, f) == h->size;
    if (fclose(f) != 0) ok = 0;
    if (ok && rename(CACHE_TMP, CACHE_PATH) == 0) return;
    remove(CACHE_TMP);
}

/* --- Replay: one memcpy per fixup, from the single validated buffer ------ */
static int replay(const u8 *buf, u32 start, u32 end, u32 count) {
    for (u32 i = 0; i < count; i++) {
        u32 *e = FIXUPS + i * 4;
        u32 romOff = e[2], len = e[3];
        u8 *dst;
        if ((i & 63) == 0) progress((int)(i * 100 / count));
        if (len == 0 || romOff < start || romOff > end || len > end - romOff) {
            fail("fixup %u out of range (romOff 0x%x size 0x%x)",
                 (unsigned)i, (unsigned)romOff, (unsigned)len);
            return 1;
        }
        dst = (u8 *)e[0] + e[1]; /* symbol + intra-block offset */
        memcpy(dst, buf + (romOff - start), len);
    }
    /* Cheap post-check: first 16 bytes must equal the validated payload. */
    {
        u32 *e = FIXUPS;
        u32 n = e[3] < 16 ? e[3] : 16;
        if (memcmp((u8 *)e[0] + e[1], buf + (e[2] - start), n)) {
            fail("post-check: first chunk mismatch");
            return 1;
        }
    }
    progress(100);
    return 0;
}

/* --- Content-based ROM discovery ----------------------------------------- */
/* Search order: the game's own folder first, then the two parent levels.
 * Scanning is non-recursive and bounded (MAX_CANDIDATES files, MAX_HASHES
 * full-file hashes), so a cluttered SD card cannot stall boot. */
static const char *const SEARCH_DIRS[] = {
    "sdmc:/3ds/pinball/",
    "sdmc:/3ds/",
    "sdmc:/",
};

typedef struct {
    int wrongRegion;
    const char *wrongRegionName;
    int wrongSize;
    int wrongHash;
} RomDiag;

static int hasGbaExt(const char *name) {
    size_t n = strlen(name);
    return n >= 4 && name[n-4] == '.' &&
           (name[n-3] | 0x20) == 'g' &&
           (name[n-2] | 0x20) == 'b' &&
           (name[n-1] | 0x20) == 'a';
}

/* Raw SHA-1 of an open file, with the size gate folded in. */
static int hashCandidate(FILE *f, u32 expected, u8 out[20]) {
    static u8 buf[IO_BUF];
    Sha1 s;
    u32 pos = 0;
    int got;
    sha1Init(&s);
    if (fseek(f, 0, SEEK_SET) != 0) return 0;
    while ((got = (int)fread(buf, 1, IO_BUF, f)) > 0) {
        sha1Update(&s, buf, (u32)got);
        pos += (u32)got;
    }
    if (ferror(f) || pos != expected) return 0;
    sha1Final(&s, out);
    return 1;
}

/* Returns 1 on a full identity match, with the matching FILE* left open in
 * *outF (so the caller can stream the payload from the same handle). */
static int findRom(FILE **outF, char *outPath, size_t outPathCap,
                   u32 expected, const u8 expectedHash[20], int builtEu,
                   RomDiag *diag) {
    static const u8 USA_CODE[4] = {'B', 'P', 'P', 'E'};
    static const u8 EU_CODE[4]  = {'B', 'P', 'P', 'P'};
    u8 hdr[0x200], hash[20];
    int candidates = 0, hashes = 0;

    memset(diag, 0, sizeof(*diag));

    for (size_t d = 0; d < sizeof(SEARCH_DIRS) / sizeof(SEARCH_DIRS[0]); d++) {
        const char *dir = SEARCH_DIRS[d];
        DIR *dp = opendir(dir);
        struct dirent *e;
        if (dp == NULL) continue;
        while ((e = readdir(dp)) != NULL) {
            char full[256];
            FILE *f;
            long fsize;
            int isUsa, isEu;
            if (candidates >= MAX_CANDIDATES) break;
            if (!hasGbaExt(e->d_name)) continue;
#ifdef DT_DIR
            if (e->d_type == DT_DIR) continue;
#endif
            candidates++;
            snprintf(full, sizeof(full), "%s%s", dir, e->d_name);
            f = fopen(full, "rb");
            if (f == NULL) continue;
            if (fseek(f, 0, SEEK_END) != 0 || (fsize = ftell(f)) < 0) {
                fclose(f); continue;
            }
            if ((u32)fsize != expected) {
                diag->wrongSize = 1; /* same-region code unknown at this point */
                fclose(f); continue;
            }
            if (fseek(f, 0, SEEK_SET) != 0 ||
                fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
                fclose(f); continue;
            }
            isUsa = memcmp(hdr + 0xAC, USA_CODE, 4) == 0;
            isEu  = memcmp(hdr + 0xAC, EU_CODE, 4) == 0;
            if (!isUsa && !isEu) { fclose(f); continue; }
            if ((isUsa && builtEu) || (isEu && !builtEu)) {
                diag->wrongRegion = 1;
                diag->wrongRegionName = isUsa ? "USA" : "EU";
                fclose(f); continue;
            }
            if (hashes >= MAX_HASHES) { fclose(f); continue; }
            hashes++;
            if (!hashCandidate(f, expected, hash)) { fclose(f); continue; }
            if (memcmp(hash, expectedHash, 20) != 0) {
                diag->wrongHash = 1;
                fclose(f); continue;
            }
            snprintf(outPath, outPathCap, "%s", full);
            *outF = f;
            closedir(dp);
            return 1;
        }
        closedir(dp);
    }
    return 0;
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
    u8 *raw = NULL, *work = NULL, *payload = NULL;
    u8 rawHash[20], patchedHash[20], expectedHash[20];
    Sha1 sr, sp;
    u32 expected, count, start, end, size, pos = 0, blk = 0;
    int rc = 1, got, fromCache = 0;
    CacheHeader h;
    char romPath[256], ipsPath[264], bpsPath[264], diagMsg[128];
    size_t pathLen;
    RomDiag diag;

    sErr = NULL; sNote = NULL;
    archiveMountSdmc();

    expected = ESIZE[0];
    for (int i = 0; i < 20; i++) expectedHash[i] = (u8)ESHA1[i];

    count = COUNT[0];
    start = DSTART[0];
    end   = DEND[0];
    if (count == 0 || count > MAX_IPS || start >= end || end > expected) {
        fail("fixup table bounds invalid (count %u, range 0x%x..0x%x / 0x%x)",
             (unsigned)count, (unsigned)start, (unsigned)end, (unsigned)expected);
        goto out;
    }
    size = end - start;

    /* The table stores each game-code byte as its own .word, not packed.
     * Build-static sanity check — keep it on every boot, cache or ROM. */
    {
        const u8 *builtCode = builtEu ? EU_CODE : USA_CODE;
        if (ECODE[0] != 4 ||
            (u8)ECODE[1] != builtCode[0] || (u8)ECODE[2] != builtCode[1] ||
            (u8)ECODE[3] != builtCode[2] || (u8)ECODE[4] != builtCode[3]) {
            fail("fixup table game code inconsistent with this build");
            goto out;
        }
    }

    /* 1. Valid SD cache: one fread, then replay with memcpy. */
    if (cacheLoad(&h, &payload, start, size, count, expected, expectedHash))
        fromCache = 1;

    if (!fromCache) {
        /* 2. Cache miss/invalid: find the ROM (strict identity, BPS refusal). */
        if (!findRom(&f, romPath, sizeof(romPath), expected, expectedHash,
                     builtEu, &diag)) {
            size_t dn = 0;
            diagMsg[0] = '\0';
            if (diag.wrongRegion)
                dn += snprintf(diagMsg + dn, sizeof(diagMsg) - dn,
                               " Found %s ROM but this build is %s.",
                               diag.wrongRegionName, builtEu ? "EU" : "USA");
            else if (diag.wrongSize)
                dn += snprintf(diagMsg + dn, sizeof(diagMsg) - dn,
                               " A *.gba candidate had the wrong size.");
            else if (diag.wrongHash)
                dn += snprintf(diagMsg + dn, sizeof(diagMsg) - dn,
                               " A same-region ROM had the wrong SHA-1.");
            fail("No matching ROM: scanned %s, %s, %s (*.gba, cap %d). "
                 "Need %s base: %u bytes, SHA-1 %02x%02x%02x%02x...%s",
                 SEARCH_DIRS[0], SEARCH_DIRS[1], SEARCH_DIRS[2], MAX_CANDIDATES,
                 builtEu ? "EU" : "USA", (unsigned)expected,
                 expectedHash[0], expectedHash[1], expectedHash[2], expectedHash[3],
                 diagMsg);
            goto out;
        }

        /* Sidecars follow the chosen ROM's basename (foo.gba -> foo.ips/.bps). */
        pathLen = strlen(romPath);
        snprintf(ipsPath, sizeof(ipsPath), "%.*s.ips", (int)(pathLen - 4), romPath);
        snprintf(bpsPath, sizeof(bpsPath), "%.*s.bps", (int)(pathLen - 4), romPath);
        if (fileExists(bpsPath)) {
            fail("BPS not supported yet: convert %s to %s (base ROM required)",
                 bpsPath, ipsPath);
            goto out;
        }

        if (ipsLoad(ipsPath, &ips) < 0) goto out;

        /* One streaming pass: raw SHA-1 on untouched bytes, patched SHA-1 on
         * a per-block working copy, and the [start,end) slice (also patched)
         * copied into the single payload buffer used by both cache and replay. */
        raw = malloc(IO_BUF);
        work = malloc(IO_BUF);
        payload = malloc(size);
        if (raw == NULL || work == NULL || payload == NULL) {
            fail("ROM loader: out of memory"); goto out;
        }
        sha1Init(&sr); sha1Init(&sp);
        if (fseek(f, 0, SEEK_SET) != 0) { fail("ROM rewind failed"); goto out; }
        progress(0);
        while ((got = (int)fread(raw, 1, IO_BUF, f)) > 0) {
            u32 a, b;
            sha1Update(&sr, raw, (u32)got);
            memcpy(work, raw, (size_t)got);
            ipsApply(&ips, work, pos, (u32)got);
            sha1Update(&sp, work, (u32)got);
            a = pos > start ? pos : start;
            b = pos + (u32)got < end ? pos + (u32)got : end;
            if (a < b)
                memcpy(payload + (a - start), work + (a - pos), b - a);
            pos += (u32)got;
            if ((++blk & 63) == 0) progress((int)(pos * 100 / expected));
        }
        if (ferror(f) || pos != expected) {
            fail("ROM read error at 0x%x", pos); goto out;
        }
        sha1Final(&sr, rawHash);
        sha1Final(&sp, patchedHash);
        if (memcmp(rawHash, expectedHash, 20)) {
            fail("ROM SHA-1 mismatch: not a genuine base image"); goto out;
        }
        if (!memcmp(patchedHash, PLUS_OUT, 20))
            sNote = "mod detected: PLUS";
        else if (!memcmp(patchedHash, DX_OUT, 20))
            sNote = "mod detected: DX";
        else if (ips.n > 0)
            sNote = "unknown patch accepted";

        /* Build and atomically publish the cache; a write failure is not
         * fatal — the in-memory payload is still good for this boot. */
        memset(&h, 0, sizeof(h));
        memcpy(h.magic, "PPBDAT", 6);
        h.version = CACHE_VERSION;
        h.start = start; h.size = size; h.count = count; h.romSize = expected;
        memcpy(h.expectedRomSha1, expectedHash, 20);
        { Sha1 sc; sha1Init(&sc); sha1Update(&sc, payload, size); sha1Final(&sc, h.payloadSha1); }
        cacheWrite(&h, payload);
        fclose(f); f = NULL; /* no more ROM reads */
    }

    /* 3. Same replay path for cache hit and first-run conversion. */
    rc = replay(payload, start, end, count);

out:
    if (f != NULL) fclose(f);
    free(raw);
    free(work);
    free(payload);
    ipsFree(&ips);
    if (rc == 0) clearBottom(); /* no console/bar overlay during gameplay */
    return rc;
}

#endif /* PORT_PLAYER */
