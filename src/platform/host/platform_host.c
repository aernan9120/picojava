/*
 * Linux host platform: used to develop and test the VM on a PC.
 * The "SD card" is a directory (default: current directory, or --sd DIR).
 * The LCD is an in-memory framebuffer, saved as a PPM when PJVM_SCREENSHOT is set.
 */
#define _GNU_SOURCE
#include "../platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <errno.h>

static char sd_root[512] = ".";
static struct termios saved_tio;
static int tty_raw;
static uint16_t fb[320 * 320];

void host_raw_signals(void) {
    /* IDE: deliver Ctrl+C / Ctrl+Z / Ctrl+S as keys */
    if (!tty_raw) return;
    struct termios t;
    tcgetattr(0, &t);
    t.c_lflag &= ~(ISIG | IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL);
    tcsetattr(0, TCSANOW, &t);
}

void host_set_sd_root(const char *p) { snprintf(sd_root, sizeof sd_root, "%s", p); }

static void restore_tty(void) {
    if (tty_raw) tcsetattr(0, TCSANOW, &saved_tio);
    const char *shot = getenv("PJVM_SCREENSHOT");
    if (shot) {
        FILE *f = fopen(shot, "wb");
        if (f) {
            fprintf(f, "P6\n320 320\n255\n");
            for (int i = 0; i < 320 * 320; i++) {
                uint16_t c = fb[i];
                uint8_t rgb[3] = {(uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3)};
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
    }
}

void host_init(void) {
    if (isatty(0)) {
        struct termios t;
        tcgetattr(0, &saved_tio);
        t = saved_tio;
        t.c_lflag &= ~(ICANON | ECHO);
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        tcsetattr(0, TCSANOW, &t);
        tty_raw = 1;
    }
    fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
    atexit(restore_tty);
}

uint64_t plat_time_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}
uint64_t plat_wallclock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
void plat_idle(uint32_t us) { usleep(us); }

void plat_console_write(const char *s, size_t n) { fwrite(s, 1, n, stdout); }
void plat_console_flush(void) { fflush(stdout); }
void plat_debug_write(const char *s, size_t n) { fwrite(s, 1, n, stderr); }

/* ---- keyboard: stdin ---- */
static int pending = -1;
static int stdin_eof;
static int read_byte(void) {
    if (pending >= 0) { int c = pending; pending = -1; return c; }
    if (stdin_eof) return -1;
    unsigned char c;
    ssize_t r = read(0, &c, 1);
    if (r == 0) { if (!tty_raw) stdin_eof = 1; return -1; }   /* raw tty with VMIN=0: no data yet */
    if (r < 0) return -1;
    return c;
}
static int eof_reported;
int plat_key_event(void) {
    int c = read_byte();
    if (c < 0) {
        if (stdin_eof && !eof_reported) { eof_reported = 1; return 4; }  /* Ctrl-D */
        return -1;
    }
    if (c == '\r' || c == '\n') return PK_ENTER;
    if (c == 0x7f) return PK_BACKSPACE;
    if (c == 0x1b) {
        int a = read_byte();
        if (a < 0) { usleep(20000); a = read_byte(); }
        if (a == 'O') {
            int b = read_byte();
            if (b >= 'P' && b <= 'S') return 0x81 + (b - 'P');   /* F1-F4 */
            if (b == 'H') return PK_HOME;
            if (b == 'F') return PK_END;
            return PK_ESC;
        }
        if (a == '[') {
            int p1 = 0, p2 = 0, np = 0, b;
            for (;;) {
                b = read_byte();
                if (b >= '0' && b <= '9') { if (np == 0) np = 1; if (np == 1) p1 = p1 * 10 + (b - '0'); else p2 = p2 * 10 + (b - '0'); continue; }
                if (b == ';') { np = 2; continue; }
                break;
            }
            int mods = 0;
            if (p2 == 2) mods = KEV_SHIFT;
            else if (p2 == 5) mods = KEV_CTRL;
            switch (b) {
            case 'A': return PK_UP | mods;
            case 'B': return PK_DOWN | mods;
            case 'C': return PK_RIGHT | mods;
            case 'D': return PK_LEFT | mods;
            case 'H': return PK_HOME | mods;
            case 'F': return PK_END | mods;
            case 'Z': return PK_TAB | KEV_SHIFT;
            case '~':
                switch (p1) {
                case 1: case 7: return PK_HOME | mods;
                case 4: case 8: return PK_END | mods;
                case 2: return PK_INSERT;
                case 3: return PK_DEL;
                case 5: return PK_PAGE_UP;
                case 6: return PK_PAGE_DOWN;
                case 11: case 12: case 13: case 14: return (0x81 + p1 - 11) | mods;
                case 15: return 0x85 | mods;
                case 17: case 18: case 19: case 20: return (0x86 + p1 - 17) | mods;
                case 21: return 0x90;
                }
            }
            return PK_ESC;
        }
        if (a >= 0) pending = a;
        return PK_ESC;
    }
    if (c >= 1 && c <= 26 && c != 8 && c != 9 && c != 10) return (c + 'a' - 1) | KEV_CTRL;
    return c;
}
bool plat_key_down(int code) { (void)code; return false; }
bool plat_key_available(void) {
    if (pending >= 0) return true;
    int c = read_byte();
    if (c < 0) return stdin_eof && !eof_reported;
    pending = c;
    return true;
}
bool plat_break_pressed(void) { return false; }

/* ---- display ---- */
int plat_lcd_width(void) { return 320; }
int plat_lcd_height(void) { return 320; }
void plat_lcd_fill(int x, int y, int w, int h, uint16_t c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < 320 && j < 320) fb[j * 320 + i] = c;
}
void plat_lcd_blit565(int x, int y, int w, int h, const uint16_t *px, int stride) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (x + i < 320 && y + j < 320) fb[(y + j) * 320 + x + i] = px[j * stride + i];
}
void plat_lcd_set_scroll(int y) { (void)y; }
int plat_lcd_mem_height(void) { return 320; }
void plat_lcd_backlight(int level) { (void)level; }
void plat_kbd_backlight(int level) { (void)level; }
int plat_battery_percent(void) { return -1; }

void plat_term_clear(void) { fputs("\033[2J\033[H", stdout); }
void plat_term_goto(int col, int row) { printf("\033[%d;%dH", row + 1, col + 1); }
void plat_term_colors(uint16_t fg, uint16_t bg) { (void)fg; (void)bg; }
int plat_term_cols(void) { return 53; }
int plat_term_rows(void) { return 26; }
void plat_term_cursor(bool on) { fputs(on ? "\033[?25h" : "\033[?25l", stdout); }
void plat_gfx_begin(void) {}

void plat_tone(int ch, int hz, int ms) { (void)ch; (void)hz; (void)ms; }
void plat_pcm_play(const uint8_t *s, size_t n, int rate) { (void)s; (void)n; (void)rate; }
void plat_gpio_mode(int pin, int mode) { (void)pin; (void)mode; }
void plat_gpio_write(int pin, int v) { (void)pin; (void)v; }
int plat_gpio_read(int pin) { (void)pin; return 0; }
int plat_adc_read(int ch) { (void)ch; return 0; }

/* ---- filesystem ---- */
#define MAXH 32
static FILE *files[MAXH];
static DIR *dirs[MAXH];

static void full(const char *path, char *out, size_t n) {
    snprintf(out, n, "%s%s%s", sd_root, path[0] == '/' ? "" : "/", path);
}

int plat_fs_mounted(void) { return 1; }
int plat_fs_open(const char *path, int flags) {
    char p[1024];
    full(path, p, sizeof p);
    struct stat st;
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) return -1;
    const char *mode;
    if (flags & PF_WRITE) {
        if (flags & PF_APPEND) mode = (flags & PF_READ) ? "a+b" : "ab";
        else if (flags & PF_TRUNC) mode = (flags & PF_READ) ? "w+b" : "wb";
        else {
            FILE *t = fopen(p, "r+b");
            if (!t && (flags & PF_CREATE)) t = fopen(p, "w+b");
            if (!t) return -1;
            for (int i = 0; i < MAXH; i++) if (!files[i]) { files[i] = t; return i; }
            fclose(t);
            return -1;
        }
    } else mode = "rb";
    FILE *f = fopen(p, mode);
    if (!f) return -1;
    for (int i = 0; i < MAXH; i++) if (!files[i]) { files[i] = f; return i; }
    fclose(f);
    return -1;
}
int plat_fs_close(int h) { if (h < 0 || h >= MAXH || !files[h]) return -1; fclose(files[h]); files[h] = NULL; return 0; }
int32_t plat_fs_read(int h, void *buf, uint32_t n) {
    if (h < 0 || h >= MAXH || !files[h]) return -1;
    size_t r = fread(buf, 1, n, files[h]);
    if (r == 0 && ferror(files[h])) return -1;
    return (int32_t)r;
}
int32_t plat_fs_write(int h, const void *buf, uint32_t n) {
    if (h < 0 || h >= MAXH || !files[h]) return -1;
    return (int32_t)fwrite(buf, 1, n, files[h]);
}
int plat_fs_seek(int h, uint32_t pos) { if (h < 0 || h >= MAXH || !files[h]) return -1; return fseek(files[h], pos, SEEK_SET); }
int64_t plat_fs_tell(int h) { if (h < 0 || h >= MAXH || !files[h]) return -1; return ftell(files[h]); }
int64_t plat_fs_size(int h) {
    if (h < 0 || h >= MAXH || !files[h]) return -1;
    long cur = ftell(files[h]);
    fseek(files[h], 0, SEEK_END);
    long sz = ftell(files[h]);
    fseek(files[h], cur, SEEK_SET);
    return sz;
}
int plat_fs_flush(int h) { if (h < 0 || h >= MAXH || !files[h]) return -1; return fflush(files[h]); }
int plat_fs_stat(const char *path, PlatDirEntry *out) {
    char p[1024];
    full(path, p, sizeof p);
    struct stat st;
    if (stat(p, &st) != 0) return -1;
    const char *b = strrchr(path, '/');
    snprintf(out->name, sizeof out->name, "%s", b ? b + 1 : path);
    out->is_dir = S_ISDIR(st.st_mode);
    out->size = (uint32_t)st.st_size;
    out->mtime = (uint32_t)st.st_mtime;
    return 0;
}
int plat_fs_opendir(const char *path) {
    char p[1024];
    full(path, p, sizeof p);
    DIR *d = opendir(p);
    if (!d) return -1;
    for (int i = 0; i < MAXH; i++) if (!dirs[i]) { dirs[i] = d; return i; }
    closedir(d);
    return -1;
}
int plat_fs_readdir(int h, PlatDirEntry *out) {
    if (h < 0 || h >= MAXH || !dirs[h]) return -1;
    struct dirent *e = readdir(dirs[h]);
    if (!e) return 0;
    snprintf(out->name, sizeof out->name, "%s", e->d_name);
    out->is_dir = e->d_type == DT_DIR;
    out->size = 0;
    out->mtime = 0;
    return 1;
}
int plat_fs_closedir(int h) { if (h < 0 || h >= MAXH || !dirs[h]) return -1; closedir(dirs[h]); dirs[h] = NULL; return 0; }
int plat_fs_mkdir(const char *path) { char p[1024]; full(path, p, sizeof p); return mkdir(p, 0755); }
int plat_fs_remove(const char *path) {
    char p[1024];
    full(path, p, sizeof p);
    struct stat st;
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) return rmdir(p);
    return unlink(p);
}
int plat_fs_rename(const char *a, const char *b) {
    char p[1024], q[1024];
    full(a, p, sizeof p);
    full(b, q, sizeof q);
    return rename(p, q);
}
int64_t plat_fs_free_space(void) { struct statvfs s; if (statvfs(sd_root, &s)) return 0; return (int64_t)s.f_bavail * s.f_frsize; }
int64_t plat_fs_total_space(void) { struct statvfs s; if (statvfs(sd_root, &s)) return 0; return (int64_t)s.f_blocks * s.f_frsize; }

void plat_memory_regions(void **heap, size_t *heap_size, void **meta, size_t *meta_size) {
    static void *h, *m;
    size_t hs = 8 * 1024 * 1024;
    const char *e = getenv("PJVM_HEAP_KB");
    if (e) hs = (size_t)atoi(e) * 1024;
    size_t ms = 512 * 1024;
    const char *me = getenv("PJVM_META_KB");   /* small value = device-like shared heap */
    if (me) ms = (size_t)atoi(me) * 1024;
    if (!h) { h = malloc(hs); m = malloc(ms); }
    *heap = h; *heap_size = hs;
    *meta = m; *meta_size = ms;
}
size_t plat_psram_size(void) { return 0; }

/* the PicoCalc's PIO PSRAM, emulated (8MB, allocated on first use;
 * PJVM_XRAM_KB=0 makes it absent) */
static uint8_t *xram;
size_t plat_xram_size(void) {
    const char *e = getenv("PJVM_XRAM_KB");
    return e ? (size_t)atoi(e) * 1024 : 8u * 1024 * 1024;
}
static bool xram_ok(uint32_t addr, size_t n) {
    size_t sz = plat_xram_size();
    if (!sz || addr > sz || n > sz - addr) return false;
    if (!xram) xram = calloc(1, sz);
    return xram != NULL;
}
bool plat_xram_read(uint32_t addr, void *dst, size_t n) {
    if (!xram_ok(addr, n)) return false;
    memcpy(dst, xram + addr, n);
    return true;
}
const char *plat_xram_info(void) { return plat_xram_size() ? "emulated" : "disabled"; }
bool plat_xram_write(uint32_t addr, const void *src, size_t n) {
    if (!xram_ok(addr, n)) return false;
    memcpy(xram + addr, src, n);
    return true;
}
const char *plat_name(void) { return "Linux (PicoJVM host)"; }
void plat_reset(void) { exit(0); }
