/*
 * Minimal ZIP/JAR reader plus a small DEFLATE decoder.
 * The entry list is kept in metaspace; entries are read on demand.
 */
#include "vm.h"
#include "jar.h"
#include "../platform/platform.h"
#include <stdlib.h>
#include <stdio.h>

typedef struct {
    char    *name;
    uint32_t local_off;
    uint32_t csize, usize;
    uint16_t method;
} JarEntry;

typedef struct {
    char     path[256];
    JarEntry *entries;
    int      count;
} Jar;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static bool read_at(int h, uint32_t off, void *buf, uint32_t n) {
    if (plat_fs_seek(h, off) != 0) return false;
    uint32_t got = 0;
    while (got < n) {
        int32_t r = plat_fs_read(h, (uint8_t *)buf + got, n - got);
        if (r <= 0) return false;
        got += (uint32_t)r;
    }
    return true;
}

/* Everything here works with small fixed buffers or Java-heap memory: the C
 * malloc arena on the device is only a few tens of KB. */
void *jar_open(const char *path) {
    int h = plat_fs_open(path, PF_READ);
    if (h < 0) return NULL;
    int64_t size = plat_fs_size(h);
    if (size < 22) { plat_fs_close(h); return NULL; }
    /* find the end of central directory record, scanning backwards in
     * overlapping 512-byte windows (the zip comment can be up to 64KB) */
    uint8_t buf[512];
    uint32_t limit = size > 65557 ? (uint32_t)size - 65557 : 0;
    int64_t eocd = -1;
    for (int64_t end = size; eocd < 0 && end > (int64_t)limit; end -= (int64_t)sizeof buf - 21) {
        int64_t from = end - (int64_t)sizeof buf;
        if (from < (int64_t)limit) from = limit;
        uint32_t n = (uint32_t)(end - from);
        if (n < 22 || !read_at(h, (uint32_t)from, buf, n)) break;
        for (int i = (int)n - 22; i >= 0; i--)
            if (le32(buf + i) == 0x06054b50) { eocd = from + i; break; }
        if (from == (int64_t)limit) break;
    }
    if (eocd < 0 || !read_at(h, (uint32_t)eocd, buf, 22)) { plat_fs_close(h); return NULL; }
    uint16_t count = le16(buf + 10);
    uint32_t cd_size = le32(buf + 12);
    uint32_t cd_off = le32(buf + 16);

    Jar *j = meta_alloc(sizeof(Jar));
    snprintf(j->path, sizeof j->path, "%s", path);
    j->entries = meta_alloc(sizeof(JarEntry) * (count ? count : 1));
    uint32_t p = cd_off, cd_end = cd_off + cd_size;
    for (int i = 0; i < count && p + 46 <= cd_end; i++) {
        if (!read_at(h, p, buf, 46) || le32(buf) != 0x02014b50) break;
        uint16_t nl = le16(buf + 28), xl = le16(buf + 30), cl = le16(buf + 32);
        JarEntry *e = &j->entries[j->count];
        e->method = le16(buf + 10);
        e->csize = le32(buf + 20);
        e->usize = le32(buf + 24);
        e->local_off = le32(buf + 42);
        e->name = meta_alloc(nl + 1u);
        if (!read_at(h, p + 46, e->name, nl)) break;
        e->name[nl] = 0;
        j->count++;
        p += 46u + nl + xl + cl;
    }
    plat_fs_close(h);
    return j;
}

uint8_t *jar_read(void *jarp, const char *name, uint32_t *len, bool pinned) {
    Jar *j = jarp;
    JarEntry *e = NULL;
    for (int i = 0; i < j->count; i++)
        if (strcmp(j->entries[i].name, name) == 0) { e = &j->entries[i]; break; }
    if (!e) return NULL;
    int h = plat_fs_open(j->path, PF_READ);
    if (h < 0) return NULL;
    uint8_t lh[30];
    if (!read_at(h, e->local_off, lh, 30) || le32(lh) != 0x04034b50) { plat_fs_close(h); return NULL; }
    uint32_t data_off = e->local_off + 30 + le16(lh + 26) + le16(lh + 28);
    /* compressed data is read into the tail of the output buffer and inflated
     * in place towards the front (output never overtakes unread input since
     * the input starts at offset usize); the tail is released afterwards */
    uint32_t extra = e->method == 8 ? e->csize : 0;
    size_t total = (size_t)e->usize + 1 + extra;
    uint8_t *out = pinned ? gc_alloc_pinned(total) : malloc(total);
    if (!out) { plat_fs_close(h); return NULL; }
    bool ok;
    if (e->method == 0) {
        ok = read_at(h, data_off, out, e->usize);
    } else if (e->method == 8) {
        uint8_t *comp = out + e->usize + 1;
        ok = read_at(h, data_off, comp, e->csize) &&
             inflate_raw(comp, e->csize, out, e->usize) == (int)e->usize;
    } else ok = false;
    plat_fs_close(h);
    if (!ok) { if (!pinned) free(out); return NULL; }
    out[e->usize] = 0;
    if (pinned && extra) gc_pinned_shrink(out, (size_t)e->usize + 1);
    *len = e->usize;
    return out;
}

bool jar_main_class(void *jar, char *buf, size_t n) {
    uint32_t len;
    uint8_t *m = jar_read(jar, "META-INF/MANIFEST.MF", &len, false);
    if (!m) return false;
    bool found = false;
    char *s = (char *)m;
    while (*s) {
        char *eol = strpbrk(s, "\r\n");
        size_t ll = eol ? (size_t)(eol - s) : strlen(s);
        if (ll > 11 && strncmp(s, "Main-Class:", 11) == 0) {
            char *v = s + 11;
            while (*v == ' ') v++;
            size_t vl = ll - (size_t)(v - s);
            if (vl >= n) vl = n - 1;
            memcpy(buf, v, vl);
            buf[vl] = 0;
            found = true;
            break;
        }
        if (!eol) break;
        s = eol + 1;
        if (*s == '\n') s++;
    }
    free(m);
    return found;
}

/* ------------------------------------------------------------------ */
/* DEFLATE decoder (RFC 1951)                                          */
/* ------------------------------------------------------------------ */

typedef struct {
    const uint8_t *src, *src_end;
    uint32_t bitbuf;
    int      bitcnt;
    uint8_t *dst, *dst_start, *dst_end;
    int      err;
} Inf;

typedef struct {
    uint16_t counts[16];
    uint16_t symbols[288];
} Huff;

static int getbit(Inf *s) {
    if (s->bitcnt == 0) {
        if (s->src >= s->src_end) { s->err = 1; return 0; }
        s->bitbuf = *s->src++;
        s->bitcnt = 8;
    }
    int b = s->bitbuf & 1;
    s->bitbuf >>= 1;
    s->bitcnt--;
    return b;
}

static uint32_t getbits(Inf *s, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)getbit(s) << i;
    return v;
}

static void build(Huff *h, const uint8_t *lens, int n) {
    uint16_t offs[16];
    memset(h->counts, 0, sizeof h->counts);
    for (int i = 0; i < n; i++) h->counts[lens[i]]++;
    h->counts[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->counts[i];
    for (int i = 0; i < n; i++) if (lens[i]) h->symbols[offs[lens[i]]++] = (uint16_t)i;
}

static int decode(Inf *s, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= getbit(s);
        int count = h->counts[len];
        if (code - count < first) return h->symbols[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
        if (s->err) return -1;
    }
    s->err = 1;
    return -1;
}

static const uint16_t len_base[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t  len_extra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t dist_base[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t  dist_extra[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

static int inflate_block(Inf *s, const Huff *lt, const Huff *dt) {
    for (;;) {
        int sym = decode(s, lt);
        if (s->err) return -1;
        if (sym < 256) {
            if (s->dst >= s->dst_end) return -1;
            *s->dst++ = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -1;
            int len = len_base[sym] + (int)getbits(s, len_extra[sym]);
            int ds = decode(s, dt);
            if (ds < 0 || ds >= 30) return -1;
            int dist = dist_base[ds] + (int)getbits(s, dist_extra[ds]);
            if (dist > s->dst - s->dst_start || s->dst + len > s->dst_end) return -1;
            for (int i = 0; i < len; i++, s->dst++) *s->dst = s->dst[-dist];
        }
    }
}

int inflate_raw(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen) {
    Inf s = { src, src + srclen, 0, 0, dst, dst, dst + dstlen, 0 };
    Huff *lt = malloc(sizeof(Huff) * 2);
    if (!lt) return -1;
    Huff *dt = lt + 1;
    int final;
    do {
        final = getbit(&s);
        int type = (int)getbits(&s, 2);
        if (type == 0) {
            s.bitcnt = 0;
            if (s.src + 4 > s.src_end) goto fail;
            uint16_t len = (uint16_t)(s.src[0] | (s.src[1] << 8));
            s.src += 4;
            if (s.src + len > s.src_end || s.dst + len > s.dst_end) goto fail;
            memcpy(s.dst, s.src, len);
            s.src += len;
            s.dst += len;
        } else if (type == 1) {
            uint8_t lens[320];
            int i = 0;
            for (; i < 144; i++) lens[i] = 8;
            for (; i < 256; i++) lens[i] = 9;
            for (; i < 280; i++) lens[i] = 7;
            for (; i < 288; i++) lens[i] = 8;
            build(lt, lens, 288);
            for (i = 0; i < 30; i++) lens[i] = 5;
            build(dt, lens, 30);
            if (inflate_block(&s, lt, dt)) goto fail;
        } else if (type == 2) {
            static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            int hlit = (int)getbits(&s, 5) + 257, hdist = (int)getbits(&s, 5) + 1, hclen = (int)getbits(&s, 4) + 4;
            uint8_t lens[320];
            memset(lens, 0, sizeof lens);
            for (int i = 0; i < hclen; i++) lens[order[i]] = (uint8_t)getbits(&s, 3);
            build(lt, lens, 19);
            int n = 0;
            while (n < hlit + hdist) {
                int sym = decode(&s, lt);
                if (sym < 0) goto fail;
                if (sym < 16) lens[n++] = (uint8_t)sym;
                else {
                    int rep, val = 0;
                    if (sym == 16) { if (!n) goto fail; val = lens[n - 1]; rep = 3 + (int)getbits(&s, 2); }
                    else if (sym == 17) rep = 3 + (int)getbits(&s, 3);
                    else rep = 11 + (int)getbits(&s, 7);
                    if (n + rep > hlit + hdist) goto fail;
                    while (rep--) lens[n++] = (uint8_t)val;
                }
            }
            build(lt, lens, hlit);
            build(dt, lens + hlit, hdist);
            if (inflate_block(&s, lt, dt)) goto fail;
        } else goto fail;
        if (s.err) goto fail;
    } while (!final);
    free(lt);
    return (int)(s.dst - s.dst_start);
fail:
    free(lt);
    return -1;
}
