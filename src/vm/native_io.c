/*
 * Natives for console and file I/O (class picocalc.internal.NativeIO).
 */
#include "native.h"
#include "../platform/platform.h"
#include <stdio.h>
#include <stdlib.h>

/* ---------------- open handle tracking ---------------- */

static int open_handles[PJVM_MAX_FILES];
static int n_open;

static void track(int h) { if (n_open < PJVM_MAX_FILES) open_handles[n_open++] = h; }
static void untrack(int h) {
    for (int i = 0; i < n_open; i++)
        if (open_handles[i] == h) { open_handles[i] = open_handles[--n_open]; return; }
}

void io_close_all(void) {
    for (int i = 0; i < n_open; i++) plat_fs_close(open_handles[i]);
    n_open = 0;
}

/* normalise an absolute path: collapse //, ., .. */
static void path_norm(const char *in, char *out, size_t n) {
    char tmp[512];
    if (in[0] != '/') snprintf(tmp, sizeof tmp, "%s/%s", vm.user_dir ? vm.user_dir : "", in);
    else snprintf(tmp, sizeof tmp, "%s", in);
    char *parts[64];
    int np = 0;
    char *save = NULL;
    for (char *tok = strtok_r(tmp, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
        if (!strcmp(tok, ".")) continue;
        if (!strcmp(tok, "..")) { if (np) np--; continue; }
        if (np < 64) parts[np++] = tok;
    }
    size_t o = 0;
    if (np == 0) { snprintf(out, n, "/"); return; }
    for (int i = 0; i < np && o < n - 1; i++) {
        int w = snprintf(out + o, n - o, "/%s", parts[i]);
        if (w < 0) break;
        o += (size_t)w;
    }
}

static bool jpath(Thread *t, Object *s, char *out, size_t n) {
    if (!s) { throw_npe(t); return false; }
    char raw[512];
    str_to_cstr(s, raw, sizeof raw);
    path_norm(raw, out, n);
    return true;
}

static bool check_range(Thread *t, Object *arr, jint off, jint len) {
    if (!arr) { throw_npe(t); return false; }
    if (off < 0 || len < 0 || (int64_t)off + len > ARR_LEN(arr)) {
        throw_new(t, "java/lang/IndexOutOfBoundsException", NULL);
        return false;
    }
    return true;
}

/* ---------------- files ---------------- */

NATIVE(IO_open) {
    UNUSED_NATIVE_ARGS;
    char p[512];
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    int h = plat_fs_open(p, args[1].i);
    if (h >= 0) track(h);
    ret->i = h;
    return NAT_OK;
}

NATIVE(IO_close) {
    UNUSED_NATIVE_ARGS;
    untrack(args[0].i);
    plat_fs_close(args[0].i);
    return NAT_OK;
}

NATIVE(IO_read) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[1].ref;
    jint off = args[2].i, len = args[3].i;
    if (!check_range(t, a, off, len)) return NAT_EXC;
    if (len == 0) { ret->i = 0; return NAT_OK; }
    int32_t r = plat_fs_read(args[0].i, (uint8_t *)ARRAY_DATA(a) + off, (uint32_t)len);
    if (r < 0) { throw_new(t, "java/io/IOException", "read error"); return NAT_EXC; }
    ret->i = r == 0 ? -1 : r;
    return NAT_OK;
}

NATIVE(IO_write) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[1].ref;
    jint off = args[2].i, len = args[3].i;
    if (!check_range(t, a, off, len)) return NAT_EXC;
    int32_t r = plat_fs_write(args[0].i, (uint8_t *)ARRAY_DATA(a) + off, (uint32_t)len);
    if (r != len) { throw_new(t, "java/io/IOException", "write error (disk full?)"); return NAT_EXC; }
    return NAT_OK;
}

NATIVE(IO_seek) {
    UNUSED_NATIVE_ARGS;
    if (plat_fs_seek(args[0].i, (uint32_t)slot_get_long(&args[1])) != 0) {
        throw_new(t, "java/io/IOException", "seek error");
        return NAT_EXC;
    }
    return NAT_OK;
}
NATIVE(IO_tell) { UNUSED_NATIVE_ARGS; slot_set_long(ret, plat_fs_tell(args[0].i)); return NAT_OK; }
NATIVE(IO_size) { UNUSED_NATIVE_ARGS; slot_set_long(ret, plat_fs_size(args[0].i)); return NAT_OK; }
NATIVE(IO_flush) { UNUSED_NATIVE_ARGS; plat_fs_flush(args[0].i); return NAT_OK; }

NATIVE(IO_exists) {
    UNUSED_NATIVE_ARGS;
    char p[512]; PlatDirEntry e;
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    ret->i = plat_fs_stat(p, &e) == 0;
    return NAT_OK;
}
NATIVE(IO_isDirectory) {
    UNUSED_NATIVE_ARGS;
    char p[512]; PlatDirEntry e;
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    ret->i = plat_fs_stat(p, &e) == 0 && e.is_dir;
    return NAT_OK;
}
NATIVE(IO_length) {
    UNUSED_NATIVE_ARGS;
    char p[512]; PlatDirEntry e;
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    slot_set_long(ret, plat_fs_stat(p, &e) == 0 && !e.is_dir ? (jlong)e.size : 0);
    return NAT_OK;
}
NATIVE(IO_lastModified) {
    UNUSED_NATIVE_ARGS;
    char p[512]; PlatDirEntry e;
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    slot_set_long(ret, plat_fs_stat(p, &e) == 0 ? (jlong)e.mtime * 1000 : 0);
    return NAT_OK;
}
NATIVE(IO_delete) {
    UNUSED_NATIVE_ARGS;
    char p[512];
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    ret->i = plat_fs_remove(p) == 0;
    return NAT_OK;
}
NATIVE(IO_mkdir) {
    UNUSED_NATIVE_ARGS;
    char p[512];
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    ret->i = plat_fs_mkdir(p) == 0;
    return NAT_OK;
}
NATIVE(IO_rename) {
    UNUSED_NATIVE_ARGS;
    char a[512], b[512];
    if (!jpath(t, args[0].ref, a, sizeof a) || !jpath(t, args[1].ref, b, sizeof b)) return NAT_EXC;
    ret->i = plat_fs_rename(a, b) == 0;
    return NAT_OK;
}
NATIVE(IO_list) {
    UNUSED_NATIVE_ARGS;
    char p[512];
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    int d = plat_fs_opendir(p);
    if (d < 0) { ret->ref = NULL; return NAT_OK; }
    /* collect names into a growable String[] */
    int cap = 16, n = 0;
    Object *arr = make_string_array(t, cap);
    if (!arr) { plat_fs_closedir(d); return NAT_EXC; }
    PlatDirEntry *e = malloc(sizeof *e);
    while (e && plat_fs_readdir(d, e) == 1) {
        if (!strcmp(e->name, ".") || !strcmp(e->name, "..")) continue;
        if (n == cap) {
            Object *na = make_string_array(t, cap * 2);
            if (!na) break;
            memcpy(ARRAY_DATA(na), ARRAY_DATA(arr), sizeof(Object *) * n);
            arr = na;
            cap *= 2;
        }
        Object *s = str_new_c(t, e->name);
        if (!s) break;
        ((Object **)ARRAY_DATA(arr))[n++] = s;
    }
    free(e);
    plat_fs_closedir(d);
    if (t->exception) return NAT_EXC;
    Object *res = make_string_array(t, n);
    if (!res) return NAT_EXC;
    memcpy(ARRAY_DATA(res), ARRAY_DATA(arr), sizeof(Object *) * n);
    ret->ref = res;
    return NAT_OK;
}
NATIVE(IO_freeSpace) { UNUSED_NATIVE_ARGS; slot_set_long(ret, plat_fs_free_space()); return NAT_OK; }
NATIVE(IO_totalSpace) { UNUSED_NATIVE_ARGS; slot_set_long(ret, plat_fs_total_space()); return NAT_OK; }
NATIVE(IO_normalize) {
    UNUSED_NATIVE_ARGS;
    char p[512];
    if (!jpath(t, args[0].ref, p, sizeof p)) return NAT_EXC;
    ret->ref = str_new_c(t, p);
    return ret->ref ? NAT_OK : NAT_EXC;
}

/* ---------------- console ---------------- */

NATIVE(IO_consoleWrite) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[0].ref;
    jint off = args[1].i, len = args[2].i;
    if (!check_range(t, a, off, len)) return NAT_EXC;
    plat_console_write((const char *)ARRAY_DATA(a) + off, (size_t)len);
    return NAT_OK;
}

NATIVE(IO_consoleFlush) { UNUSED_NATIVE_ARGS; plat_console_flush(); return NAT_OK; }

/* cooked line input with echo and backspace */
static char line_buf[512];
static int  line_len;
static char ready_buf[520];
static int  ready_len, ready_pos;
static bool console_eof;

void io_console_reset(void) { line_len = ready_len = ready_pos = 0; console_eof = false; }

static void echo(const char *s) { plat_console_write(s, strlen(s)); plat_console_flush(); }

NATIVE(IO_consoleRead) {
    UNUSED_NATIVE_ARGS;
    Object *a = args[0].ref;
    jint off = args[1].i, len = args[2].i;
    if (!check_range(t, a, off, len)) return NAT_EXC;
    for (;;) {
        if (ready_pos < ready_len) {
            int n = ready_len - ready_pos;
            if (n > len) n = len;
            memcpy((uint8_t *)ARRAY_DATA(a) + off, ready_buf + ready_pos, (size_t)n);
            ready_pos += n;
            ret->i = n;
            return NAT_OK;
        }
        if (console_eof) { console_eof = false; ret->i = -1; return NAT_OK; }
        int ev = plat_key_event();
        if (ev < 0) {
            if (t->interrupted) {
                t->interrupted = 0;
                throw_new(t, "java/io/InterruptedIOException", NULL);
                return NAT_EXC;
            }
            if (vm.exit_requested) { ret->i = -1; return NAT_OK; }
            t->state = TS_IOWAIT;
            t->wake_time = vm_time_us() + 20000;
            return NAT_BLOCK;
        }
        if (ev & KEV_RELEASE) continue;
        int k = ev & 0xff;
        if ((ev & KEV_CTRL) && (k == 'd' || k == 'D' || k == 4)) k = 4;
        if (k == 4) {
            if (line_len == 0) { console_eof = true; continue; }
            continue;
        }
        if (k == PK_BACKSPACE || k == 0x7f) {
            if (line_len > 0) {
                /* remove a whole UTF-8 sequence */
                do { line_len--; } while (line_len > 0 && (line_buf[line_len] & 0xC0) == 0x80);
                echo("\b \b");
            }
            continue;
        }
        if (k == PK_ENTER || k == '\r') {
            echo("\n");
            memcpy(ready_buf, line_buf, (size_t)line_len);
            ready_buf[line_len] = '\n';
            ready_len = line_len + 1;
            ready_pos = 0;
            line_len = 0;
            continue;
        }
        if (k == PK_TAB) k = ' ';
        if (k >= 0x20 && k < 0x7f) {
            if (line_len < (int)sizeof line_buf - 1) {
                line_buf[line_len++] = (char)k;
                char s[2] = {(char)k, 0};
                echo(s);
            }
        }
    }
}

NATIVE(IO_consoleAvailable) {
    UNUSED_NATIVE_ARGS;
    ret->i = ready_len - ready_pos;
    return NAT_OK;
}

const NativeEntry natives_io[] = {
    {"picocalc/internal/NativeIO", "open", NULL, IO_open},
    {"picocalc/internal/NativeIO", "close", NULL, IO_close},
    {"picocalc/internal/NativeIO", "read", NULL, IO_read},
    {"picocalc/internal/NativeIO", "write", NULL, IO_write},
    {"picocalc/internal/NativeIO", "seek", NULL, IO_seek},
    {"picocalc/internal/NativeIO", "tell", NULL, IO_tell},
    {"picocalc/internal/NativeIO", "size", NULL, IO_size},
    {"picocalc/internal/NativeIO", "flush", NULL, IO_flush},
    {"picocalc/internal/NativeIO", "exists", NULL, IO_exists},
    {"picocalc/internal/NativeIO", "isDirectory", NULL, IO_isDirectory},
    {"picocalc/internal/NativeIO", "length", NULL, IO_length},
    {"picocalc/internal/NativeIO", "lastModified", NULL, IO_lastModified},
    {"picocalc/internal/NativeIO", "delete", NULL, IO_delete},
    {"picocalc/internal/NativeIO", "mkdir", NULL, IO_mkdir},
    {"picocalc/internal/NativeIO", "rename", NULL, IO_rename},
    {"picocalc/internal/NativeIO", "list", NULL, IO_list},
    {"picocalc/internal/NativeIO", "freeSpace", NULL, IO_freeSpace},
    {"picocalc/internal/NativeIO", "totalSpace", NULL, IO_totalSpace},
    {"picocalc/internal/NativeIO", "normalize", NULL, IO_normalize},
    {"picocalc/internal/NativeIO", "consoleWrite", NULL, IO_consoleWrite},
    {"picocalc/internal/NativeIO", "consoleFlush", NULL, IO_consoleFlush},
    {"picocalc/internal/NativeIO", "consoleRead", NULL, IO_consoleRead},
    {"picocalc/internal/NativeIO", "consoleAvailable", NULL, IO_consoleAvailable},
    {NULL, NULL, NULL, NULL}
};
