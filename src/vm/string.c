/*
 * java.lang.String helpers. Strings hold a char[] 'value' and cached 'hash'.
 */
#include "vm.h"
#include <stdlib.h>

/* decode (modified) UTF-8 into UTF-16 code units */
size_t utf8_to_jchars(const char *s, size_t len, jchar *out) {
    const uint8_t *p = (const uint8_t *)s, *e = p + len;
    size_t n = 0;
    while (p < e) {
        uint32_t c = *p++;
        if (c >= 0x80) {
            if ((c & 0xE0) == 0xC0 && p < e) {
                c = ((c & 0x1F) << 6) | (*p++ & 0x3F);
            } else if ((c & 0xF0) == 0xE0 && p + 1 < e) {
                c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F);
                p += 2;
            } else if ((c & 0xF8) == 0xF0 && p + 2 < e) {
                c = ((c & 0x07) << 18) | ((p[0] & 0x3F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
                p += 3;
                c -= 0x10000;
                if (out) { out[n] = (jchar)(0xD800 + (c >> 10)); out[n + 1] = (jchar)(0xDC00 + (c & 0x3FF)); }
                n += 2;
                continue;
            } else c = '?';
        }
        if (out) out[n] = (jchar)c;
        n++;
    }
    return n;
}

size_t jchars_utf8_len(const jchar *c, size_t n) {
    size_t l = 0;
    for (size_t i = 0; i < n; i++) {
        jchar ch = c[i];
        if (ch < 0x80) l += 1;
        else if (ch < 0x800) l += 2;
        else if (ch >= 0xD800 && ch < 0xDC00 && i + 1 < n && c[i + 1] >= 0xDC00 && c[i + 1] < 0xE000) { l += 4; i++; }
        else l += 3;
    }
    return l;
}

size_t jchars_to_utf8(const jchar *c, size_t n, char *out) {
    uint8_t *o = (uint8_t *)out;
    for (size_t i = 0; i < n; i++) {
        uint32_t ch = c[i];
        if (ch < 0x80) *o++ = (uint8_t)ch;
        else if (ch < 0x800) { *o++ = (uint8_t)(0xC0 | (ch >> 6)); *o++ = (uint8_t)(0x80 | (ch & 0x3F)); }
        else if (ch >= 0xD800 && ch < 0xDC00 && i + 1 < n && c[i + 1] >= 0xDC00 && c[i + 1] < 0xE000) {
            ch = 0x10000 + ((ch - 0xD800) << 10) + (c[i + 1] - 0xDC00);
            i++;
            *o++ = (uint8_t)(0xF0 | (ch >> 18)); *o++ = (uint8_t)(0x80 | ((ch >> 12) & 0x3F));
            *o++ = (uint8_t)(0x80 | ((ch >> 6) & 0x3F)); *o++ = (uint8_t)(0x80 | (ch & 0x3F));
        } else {
            *o++ = (uint8_t)(0xE0 | (ch >> 12)); *o++ = (uint8_t)(0x80 | ((ch >> 6) & 0x3F));
            *o++ = (uint8_t)(0x80 | (ch & 0x3F));
        }
    }
    return (size_t)(o - (uint8_t *)out);
}

static inline Object **str_value_slot(Object *s) { return (Object **)((uint8_t *)s + vm.off_String_value); }

Object *str_new_chars(Thread *t, const jchar *c, jint len) {
    Object *arr = gc_alloc_array(vm.c_charArray, len);
    if (!arr) { if (t) t->exception = vm.oom_error; return NULL; }
    if (len) memcpy(ARRAY_DATA(arr), c, (size_t)len * 2);
    Object *s = gc_alloc_object(vm.c_String);
    if (!s) { if (t) t->exception = vm.oom_error; return NULL; }
    *str_value_slot(s) = arr;
    return s;
}

Object *str_new_utf8(Thread *t, const char *s, size_t len) {
    size_t n = utf8_to_jchars(s, len, NULL);
    Object *arr = gc_alloc_array(vm.c_charArray, (jint)n);
    if (!arr) { if (t) t->exception = vm.oom_error; return NULL; }
    utf8_to_jchars(s, len, ARRAY_DATA(arr));
    Object *str = gc_alloc_object(vm.c_String);
    if (!str) { if (t) t->exception = vm.oom_error; return NULL; }
    *str_value_slot(str) = arr;
    return str;
}

Object *str_new_c(Thread *t, const char *s) { return str_new_utf8(t, s, strlen(s)); }

jint str_length(Object *s) {
    Object *v = *str_value_slot(s);
    return v ? ARR_LEN(v) : 0;
}

const jchar *str_chars(Object *s) {
    Object *v = *str_value_slot(s);
    return v ? (const jchar *)ARRAY_DATA(v) : NULL;
}

char *str_to_cstr(Object *s, char *buf, size_t n) {
    if (!s) { if (n) { strncpy(buf, "null", n); buf[n - 1] = 0; } return buf; }
    jint len = str_length(s);
    const jchar *c = str_chars(s);
    size_t o = 0;
    for (jint i = 0; i < len; i++) {
        char tmp[4];
        size_t k = jchars_to_utf8(&c[i], 1, tmp);
        if (o + k >= n) break;
        memcpy(buf + o, tmp, k);
        o += k;
    }
    buf[o] = 0;
    return buf;
}

char *str_to_cstr_alloc(Object *s) {
    if (!s) return NULL;
    jint len = str_length(s);
    const jchar *c = str_chars(s);
    size_t ul = jchars_utf8_len(c, (size_t)len);
    char *buf = malloc(ul + 1);
    if (!buf) return NULL;
    jchars_to_utf8(c, (size_t)len, buf);
    buf[ul] = 0;
    return buf;
}

bool str_eq_c(Object *s, const char *cs) {
    jint len = str_length(s);
    const jchar *c = str_chars(s);
    for (jint i = 0; i < len; i++) {
        if (!cs[i] || (jchar)(uint8_t)cs[i] != c[i]) return false;
    }
    return cs[len] == 0;
}

/* ---------------- interning (open addressing) ---------------- */

static uint32_t jchars_hash(const jchar *c, jint n) {
    uint32_t h = 0;
    for (jint i = 0; i < n; i++) h = 31 * h + c[i];
    return h;
}

static void intern_grow(void) {
    uint32_t ns = vm.intern_size ? vm.intern_size * 2 : 1024;
    Object **nt = calloc(ns, sizeof(Object *));
    if (!nt) vm_fatal("intern table");
    for (uint32_t i = 0; i < vm.intern_size; i++) {
        Object *s = vm.intern_table[i];
        if (!s) continue;
        uint32_t h = jchars_hash(str_chars(s), str_length(s)) & (ns - 1);
        while (nt[h]) h = (h + 1) & (ns - 1);
        nt[h] = s;
    }
    free(vm.intern_table);
    vm.intern_table = nt;
    vm.intern_size = ns;
}

static Object *intern_lookup(const jchar *c, jint n, uint32_t *slot) {
    if (vm.intern_count * 2 >= vm.intern_size) intern_grow();
    uint32_t h = jchars_hash(c, n) & (vm.intern_size - 1);
    for (;;) {
        Object *s = vm.intern_table[h];
        if (!s) { *slot = h; return NULL; }
        if (str_length(s) == n && memcmp(str_chars(s), c, (size_t)n * 2) == 0) return s;
        h = (h + 1) & (vm.intern_size - 1);
    }
}

Object *str_intern(Thread *t, Object *s) {
    uint32_t slot;
    Object *e = intern_lookup(str_chars(s), str_length(s), &slot);
    if (e) return e;
    vm.intern_table[slot] = s;
    vm.intern_count++;
    (void)t;
    return s;
}

Object *str_intern_utf8(Thread *t, const char *s, size_t len) {
    jchar stackbuf[128];
    size_t n = utf8_to_jchars(s, len, NULL);
    jchar *buf = n <= 128 ? stackbuf : malloc(n * 2);
    if (!buf) { t->exception = vm.oom_error; return NULL; }
    utf8_to_jchars(s, len, buf);
    uint32_t slot;
    Object *e = intern_lookup(buf, (jint)n, &slot);
    if (!e) {
        e = str_new_chars(t, buf, (jint)n);
        if (e) {
            /* table may have been rehashed by nothing (alloc doesn't touch it) */
            intern_lookup(buf, (jint)n, &slot);
            vm.intern_table[slot] = e;
            vm.intern_count++;
        }
    }
    if (buf != stackbuf) free(buf);
    return e;
}
