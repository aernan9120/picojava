/* Lookup of classes in the built-in runtime image (see tools/mkrt.py). */
#include "vm.h"

static uint32_t le32(const u1 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

const u1 *rt_find_class(const char *name, size_t nlen, uint32_t *len, const uint32_t **cpoffs, const uint16_t **cpslots) {
    const u1 *img = rt_image;
    uint32_t count = le32(img + 4);
    int lo = 0, hi = (int)count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const u1 *e = img + 8 + 24 * mid;
        uint32_t no = le32(e), nl = le32(e + 4);
        size_t m = nl < nlen ? nl : nlen;
        int c = memcmp(img + no, name, m);
        if (c == 0) c = (nl < nlen) ? -1 : (nl > nlen) ? 1 : 0;
        if (c == 0) {
            *len = le32(e + 12);
            if (cpoffs) *cpoffs = (const uint32_t *)(img + le32(e + 16));
            if (cpslots) *cpslots = (const uint16_t *)(img + le32(e + 20));
            return img + le32(e + 8);
        }
        if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}
