#include "classinfo.h"
#include "../platform/platform.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>


/* small buffered reader: the launcher must not need RAM proportional to the
 * class file size (the C malloc arena is only a few tens of KB) */
typedef struct { int h; uint32_t pos, base, len; uint8_t buf[256]; } Rd;

static int rd_byte(Rd *r) {
    if (r->pos < r->base || r->pos >= r->base + r->len) {
        if (plat_fs_seek(r->h, r->pos) != 0) return -1;
        int32_t got = plat_fs_read(r->h, r->buf, sizeof r->buf);
        if (got <= 0) return -1;
        r->base = r->pos;
        r->len = (uint32_t)got;
    }
    return r->buf[r->pos++ - r->base];
}
static int rd_u2(Rd *r) {
    int a = rd_byte(r), b = rd_byte(r);
    return (a < 0 || b < 0) ? -1 : (a << 8) | b;
}

bool classinfo_name_of_file(const char *path, char *out, size_t n) {
    Rd *r = malloc(sizeof(Rd));
    if (!r) return false;
    r->h = plat_fs_open(path, PF_READ);
    r->pos = r->base = r->len = 0;
    bool ok = false;
    uint32_t *off = NULL;
    if (r->h < 0) goto done;
    if (rd_byte(r) != 0xCA || rd_byte(r) != 0xFE || rd_byte(r) != 0xBA || rd_byte(r) != 0xBE) goto done;
    r->pos = 8;
    int count = rd_u2(r);
    if (count <= 1) goto done;
    off = calloc((size_t)count, sizeof(uint32_t));
    if (!off) goto done;
    for (int i = 1; i < count; i++) {
        off[i] = r->pos;
        int tag = rd_byte(r);
        switch (tag) {
        case 1: { int l = rd_u2(r); if (l < 0) goto done; r->pos += (uint32_t)l; break; }
        case 3: case 4: case 9: case 10: case 11: case 12: case 17: case 18: r->pos += 4; break;
        case 5: case 6: r->pos += 8; i++; break;
        case 7: case 8: case 16: case 19: case 20: r->pos += 2; break;
        case 15: r->pos += 3; break;
        default: goto done;
        }
    }
    r->pos += 2;                       /* access flags */
    int this_idx = rd_u2(r);
    if (this_idx <= 0 || this_idx >= count) goto done;
    r->pos = off[this_idx] + 1;
    int ni = rd_u2(r);
    if (ni <= 0 || ni >= count) goto done;
    r->pos = off[ni] + 1;
    int l = rd_u2(r);
    if (l < 0 || (size_t)l >= n) goto done;
    for (int i = 0; i < l; i++) {
        int c = rd_byte(r);
        if (c < 0) goto done;
        out[i] = (char)c;
    }
    out[l] = 0;
    ok = true;
done:
    free(off);
    if (r->h >= 0) plat_fs_close(r->h);
    free(r);
    return ok;
}

void classinfo_root_for(const char *path, const char *cls, char *out, size_t n) {
    char p[512];
    snprintf(p, sizeof p, "%s", path);
    size_t pl = strlen(p);
    if (pl > 6 && !strcmp(p + pl - 6, ".class")) p[pl - 6] = 0;
    pl = strlen(p);
    size_t cl = strlen(cls);
    if (pl > cl && !strcmp(p + pl - cl, cls) && p[pl - cl - 1] == '/') {
        p[pl - cl - 1] = 0;
        snprintf(out, n, "%s", p[0] ? p : "/");
        return;
    }
    /* fall back to the file's directory */
    char *slash = strrchr(p, '/');
    if (slash && slash != p) *slash = 0;
    else strcpy(p, "/");
    snprintf(out, n, "%s", p);
}
