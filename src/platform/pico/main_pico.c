/*
 * PicoJVM firmware entry point and SD card file browser.
 *
 * Core 0: keyboard polling, USB serial input, terminal rendering.
 * Core 1: the launcher and the Java VM (with a large dedicated stack).
 */
#include "pico_hw.h"
#include "../platform.h"
#include "../../vm/vm.h"
#include "../../vm/jar.h"
#include "../../launcher/classinfo.h"
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include "../../ide/ide.h"
#include <string.h>
#include <strings.h>
#include <stdarg.h>

extern size_t g_psram_size;
extern volatile int diag_core1_step;
extern volatile const char *diag_core1_what;
void diag_text(int x, int y, const char *s, uint16_t fg, uint16_t bg);
void diag_install_fault_handler(void);
static volatile bool boot_done;
volatile const char *c0_stage = "init";
volatile uint32_t c0_loops;
static volatile uint32_t diag_sub;
static repeating_timer_t hb_timer;
static bool hb_cb(repeating_timer_t *rt) {
    (void)rt;
    static uint32_t n;
    if (stdio_usb_connected())
        printf("[hb %lu] c0=%s loops=%lu | c1 step=%d what=%s sub=%lu\n", (unsigned long)n++, (const char *)c0_stage,
               (unsigned long)c0_loops, diag_core1_step, (const char *)diag_core1_what, (unsigned long)diag_sub);
    return true;
}
#include "pico/mutex.h"
bool lcd_try_lock(uint32_t ms);

/* core 1 draws its own status line, independent of core 0 */
static void c1_status(void) {
    char msg[80];
    snprintf(msg, sizeof msg, "C1:%d %-14.14s C0:%-14.14s n=%lu   ", diag_core1_step, (const char *)diag_core1_what,
             (const char *)c0_stage, (unsigned long)c0_loops);
    if (lcd_try_lock(300)) {
        diag_text(0, 308, msg, 0x0000, 0xFFE0);
        lcd_unlock();
    }
}

static void c1_status(void);
static void out(const char *s);
static void step(int n, const char *what) {
    diag_core1_step = n;
    diag_core1_what = what;

    if (stdio_usb_connected()) { printf("[boot %d] %s\n", n, what); fflush(stdout); }
}

/* ---------------- memory ---------------- */

/* small fast metaspace; it overflows into the Java heap as needed */
#define META_SIZE (16 * 1024)
static uint8_t meta_block[META_SIZE] __attribute__((aligned(8)));
static uint32_t vm_stack[32 * 1024 / 4];   /* C stack of core 1 */
#define VM_STACK_CANARY 0xDEADBEEFu
static void *sram_heap;
static size_t sram_heap_size;

void plat_memory_regions(void **heap, size_t *heap_size, void **meta, size_t *meta_size) {
    if (g_psram_size) {
        *heap = (void *)PSRAM_BASE;
        *heap_size = g_psram_size;
    } else {
        if (!sram_heap) {
            /* use all free SRAM between the current break and the end of the
             * malloc arena, leaving ~40KB for the C library, the GC mark stack, the string
             * intern table and monitors (Java thread stacks live in the heap) */
            extern char __HeapLimit;
            extern void *sbrk(ptrdiff_t);
            size_t avail = (size_t)(&__HeapLimit - (char *)sbrk(0));
            size_t keep = avail > 112 * 1024 ? avail - 40 * 1024 : avail / 2;
            keep &= ~(size_t)4095;
            sram_heap = malloc(keep);
            while (!sram_heap && keep > 32 * 1024) { keep -= 8 * 1024; sram_heap = malloc(keep); }
            sram_heap_size = sram_heap ? keep : 0;
        }
        *heap = sram_heap;
        *heap_size = sram_heap_size;
    }
    *meta = meta_block;
    *meta_size = META_SIZE;
}

/* ---------------- UI helpers ---------------- */

static void out(const char *s) { plat_console_write(s, strlen(s)); }
#ifndef PJVM_TAG
#define PJVM_TAG ""
#endif
static void outf(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    out(buf);
}

static void c1_status(void);
static int wait_key(void) {
    uint32_t n = 0;
    for (;;) {
        int ev = plat_key_event();
        if (ev >= 0 && !(ev & KEV_RELEASE)) return ev;
        plat_break_pressed();
        sleep_ms(5);
        (void)n;
    }
}

/* ---------------- file browser ---------------- */

#define MAX_ENTRIES 256
typedef struct { char name[64]; bool dir; uint32_t size; } Entry;
/* the listing lives in the (idle) Java heap block while browsing, so it costs
 * no RAM while a program runs; it is re-read after every program */
static Entry *entries;
static int n_entries;
static char cwd[256] = "/";
static bool show_all;

static bool runnable(const char *n) {
    size_t l = strlen(n);
    return (l > 6 && !strcasecmp(n + l - 6, ".class")) || (l > 4 && !strcasecmp(n + l - 4, ".jar"));
}

static int cmp_entries(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static void scan_dir(void) {
    n_entries = 0;
    if (!entries) {
        void *h, *m; size_t hs, ms;
        plat_memory_regions(&h, &hs, &m, &ms);
        if (h && hs >= sizeof(Entry) * MAX_ENTRIES && !g_psram_size) entries = h;
        else entries = malloc(sizeof(Entry) * MAX_ENTRIES);
        if (!entries) return;
    }
    if (strcmp(cwd, "/") != 0) {
        strcpy(entries[0].name, "..");
        entries[0].dir = true;
        n_entries = 1;
    }
    diag_core1_what = "opendir";
    int d = plat_fs_opendir(cwd);
    diag_core1_what = "opendir done";
    if (d < 0) return;
    PlatDirEntry e;
    for (;;) {
        diag_core1_what = "readdir";
        int rr = n_entries < MAX_ENTRIES ? plat_fs_readdir(d, &e) : 0;
        diag_core1_what = "readdir done";
        diag_sub++;
        if (rr != 1) break;
        if (e.name[0] == '.') continue;
        if (!e.is_dir && !show_all && !runnable(e.name)) continue;
        if (!e.is_dir && strchr(e.name, '$')) continue;   /* hide inner classes */
        snprintf(entries[n_entries].name, sizeof entries[n_entries].name, "%s", e.name);
        entries[n_entries].dir = e.is_dir;
        entries[n_entries].size = e.size;
        n_entries++;
    }
    diag_core1_what = "closedir";
    plat_fs_closedir(d);
    diag_core1_what = "qsort";
    int start = strcmp(cwd, "/") != 0 ? 1 : 0;
    qsort(entries + start, (size_t)(n_entries - start), sizeof(Entry), cmp_entries);
}

static void path_join(char *outp, size_t n, const char *dir, const char *name) {
    if (!strcmp(dir, "/")) snprintf(outp, n, "/%s", name);
    else snprintf(outp, n, "%s/%s", dir, name);
}

static void go_up(void) {
    char *s = strrchr(cwd, '/');
    if (s && s != cwd) *s = 0;
    else strcpy(cwd, "/");
}

/* same look as the IDE's file list (Java Lab dark colours) */
#define L_TEXT "\033[38;2;171;178;191;48;2;40;44;52m"
#define L_DIR  "\033[38;2;97;175;239;48;2;40;44;52m"
#define L_DIM  "\033[38;2;92;99;112;48;2;40;44;52m"
#define L_SEL  "\033[38;2;255;255;255;48;2;75;82;99m"
#define L_BAR  "\033[38;2;255;255;255;48;2;92;99;112m"
#define L_SEP  "\033[38;2;171;178;191;48;2;92;99;112m"

static void hint_row(int row, const char *const *items, int n, int cols) {
    int w = 0;
    for (int i = 0; i < n; i++) w += (int)strlen(items[i]) + (i ? 3 : 0);
    int pad = w < cols ? (cols - w) / 2 : 0;
    outf("\033[%d;1H" L_BAR "%*s", row, pad, "");
    for (int i = 0; i < n; i++) {
        if (i) out(L_SEP " | " L_BAR);
        out(items[i]);
    }
    if (cols - pad - w > 0) outf("%*s", cols - pad - w, "");
}

static void draw_browser(int sel, int scroll, int rows) {
    diag_core1_what = "draw_browser";
    int cols = plat_term_cols(), trows = plat_term_rows();
    out(L_TEXT "\033[2J");
    for (int i = 0; i < rows; i++) {
        int k = scroll + i;
        if (k >= n_entries) break;
        Entry *e = &entries[k];
        bool s = k == sel;
        outf("\033[%d;1H", i + 1);
        char name[80];
        snprintf(name, sizeof name, " %s%s", e->name, e->dir ? "/" : "");
        int nw = cols - 8;
        if (e->dir) outf("%s%-*.*s%8s", s ? L_SEL : L_DIR, nw, nw, name, "");
        else outf("%s%-*.*s%s%5luK  ", s ? L_SEL : L_TEXT, nw, nw, name, s ? "" : L_DIM,
                  (unsigned long)((e->size + 1023) / 1024));
    }
    static const char *const h1[] = {"Enter: run", "Back: up", "A: all files", "R: rescan"};
    static const char *const h2[] = {"F10 IDE"};
    hint_row(trows - 2, h1, 4, cols);
    hint_row(trows - 1, h2, 1, cols);
    char st[64];
    int bat = plat_battery_percent();
    if (bat >= 0) snprintf(st, sizeof st, "Bat %d%%", bat); else st[0] = 0;
    int left = cols - (int)strlen(st) - 1;
    outf("\033[%d;1H" L_BAR "%-*.*s%s ", trows, left, left, cwd, st);
    out("\033[0m");
}

/* ---------------- running programs ---------------- */

static void run_program(const char *path) {
    char cp[300], main_class[256], user_dir[256];
    size_t l = strlen(path);
    VMOptions o = {0};
    plat_memory_regions(&o.heap_base, &o.heap_size, &o.meta_base, &o.meta_size);

    snprintf(user_dir, sizeof user_dir, "%s", path);
    char *sl = strrchr(user_dir, '/');
    if (sl && sl != user_dir) *sl = 0; else strcpy(user_dir, "/");

    if (l > 4 && !strcasecmp(path + l - 4, ".jar")) {
        /* the manifest is read with a temporary meta/heap setup; vm_run_main reinitialises */
        meta_init(o.meta_base, o.meta_size);
        heap_init(o.heap_base, o.heap_size);
        void *j = jar_open(path);
        if (!j || !jar_main_class(j, main_class, sizeof main_class)) {
            out("\033[0m\033[2J\033[HNo Main-Class in the jar manifest.\nPress any key.");
            wait_key();
            return;
        }
        snprintf(cp, sizeof cp, "%s", path);
    } else {
        if (!classinfo_name_of_file(path, main_class, sizeof main_class)) {
            out("\033[0m\033[2J\033[HNot a valid class file.\nPress any key.");
            wait_key();
            return;
        }
        classinfo_root_for(path, main_class, cp, sizeof cp);
    }
    out("\033[0m\033[2J\033[H");
    o.classpath = cp;
    o.user_dir = user_dir;
    o.main_stack_slots = PJVM_MAIN_STACK_SLOTS;
    while (plat_key_event() >= 0) {}
    plat_break_pressed();
    if (stdio_usb_connected()) {
        struct mallinfo mi = mallinfo();
        extern char __HeapLimit;
        extern void *sbrk(ptrdiff_t);
        printf("[mem] arena %u used %u free %u top-room %u heap %u\n", (unsigned)mi.arena, (unsigned)mi.uordblks,
               (unsigned)mi.fordblks, (unsigned)(&__HeapLimit - (char *)sbrk(0)), (unsigned)o.heap_size);
    }
    int rc = vm_run_main(&o, main_class, 0, NULL);
    plat_tone(2, 0, 0);
    outf("\n\033[0m\033[96m[program exited with code %d] press any key\033[0m", rc);
    wait_key();
    plat_term_clear();
}

static void launcher(void);

/* IDE: run a compiled main class from its folder */
static void ide_run(const char *dir, const char *main_class) {
    VMOptions o = {0};
    plat_memory_regions(&o.heap_base, &o.heap_size, &o.meta_base, &o.meta_size);
    out("\033[0m\033[2J\033[H");
    o.classpath = dir;
    o.user_dir = dir;
    o.main_stack_slots = PJVM_MAIN_STACK_SLOTS;
    while (plat_key_event() >= 0) {}
    plat_break_pressed();
    int rc = vm_run_main(&o, main_class, 0, NULL);
    plat_tone(2, 0, 0);
    outf("\n\033[0m\033[96m[program exited with code %d] press any key\033[0m", rc);
    wait_key();
    plat_term_clear();
    entries = NULL;      /* the heap block was reused */
}

static void core1_main(void) {
    diag_install_fault_handler();
    step(1, "core1 started");
    out("\033[2J\033[H");
    step(2, "banner");
    outf("PicoJVM %s - Java for the PicoCalc\n", PJVM_VERSION);
    step(3, "psram line");
    if (g_psram_size) outf("PSRAM: %u KB (Java heap)\n", (unsigned)(g_psram_size / 1024));
    if (plat_xram_size()) outf("PicoCalc PSRAM: %u KB (picocalc.PSRAM)\n", (unsigned)(plat_xram_size() / 1024));
    else { void *hb; size_t hs; void *mb; size_t ms; plat_memory_regions(&hb, &hs, &mb, &ms);
           outf("Java heap: %u KB (internal SRAM)\n", (unsigned)(hs / 1024)); }
    step(4, "sd mount");
    out("Mounting SD card... ");
    int m = fs_mount();
    step(5, "sd mount returned");
    if (m != 0) {
        outf("failed (%d).\nInsert a FAT32/exFAT card and press any key.\n", m);
        while (fs_mount() != 0) { wait_key(); out("retrying...\n"); }
    }
    out("ok\n");
    step(7, "ide");
    boot_done = true;
    static const IdeHooks hooks = {ide_run};
    for (;;) {
        ide_main(&hooks);
        launcher();
    }
}

/* the file browser / program launcher; returns to the IDE on F10 */
static void launcher(void) {
    int sel = 0, scroll = 0;
    const int rows = plat_term_rows() - 3;
    scan_dir();
    for (;;) {
        if (sel >= n_entries) sel = n_entries ? n_entries - 1 : 0;
        if (sel < scroll) scroll = sel;
        if (sel >= scroll + rows) scroll = sel - rows + 1;
        draw_browser(sel, scroll, rows);
        int ev = wait_key();
        int k = ev & 0xff;
        if ((k == PK_F1 + 4 && (ev & KEV_SHIFT)) || k == PK_F10) return;
        switch (k) {
        case PK_UP: if (sel > 0) sel--; break;
        case PK_DOWN: if (sel + 1 < n_entries) sel++; break;
        case PK_PAGE_UP: sel -= rows; if (sel < 0) sel = 0; break;
        case PK_PAGE_DOWN: sel += rows; break;
        case PK_HOME: sel = 0; break;
        case PK_END: sel = n_entries - 1; break;
        case PK_BACKSPACE: case PK_LEFT: case PK_ESC:
            if (strcmp(cwd, "/") != 0) { go_up(); sel = 0; scroll = 0; scan_dir(); }
            break;
        case 'a': case 'A': show_all = !show_all; scan_dir(); break;
        case 'r': case 'R':
            fs_unmount();
            if (fs_mount() != 0) { out("\033[2J\033[HSD card not found. Press any key."); wait_key(); }
            strcpy(cwd, "/");
            sel = scroll = 0;
            scan_dir();
            break;
        case PK_ENTER: case PK_RIGHT: {
            if (!n_entries) break;
            Entry *e = &entries[sel];
            if (e->dir) {
                if (!strcmp(e->name, "..")) go_up();
                else {
                    char np[256];
                    path_join(np, sizeof np, cwd, e->name);
                    snprintf(cwd, sizeof cwd, "%s", np);
                }
                sel = scroll = 0;
                scan_dir();
            } else if (runnable(e->name)) {
                char full[300];
                path_join(full, sizeof full, cwd, e->name);
                run_program(full);
                scan_dir();
            }
            break;
        }
        }
    }
}

/* ---------------- core 0 service loop ---------------- */

/* Ctrl+T over USB: dump Java thread stacks (read racily from core 0) */
static void dump_java_stacks(void) {
    printf("\r\n=== core1 step=%d what=%s ===\r\n", diag_core1_step, (const char *)diag_core1_what);
    extern volatile const char *vm_where;
    size_t untouched = 0;
    while (untouched < sizeof vm_stack / 4 && vm_stack[untouched] == VM_STACK_CANARY) untouched++;
    printf("core1 C stack: %u of %u bytes used (peak)\r\n", (unsigned)(sizeof vm_stack - untouched * 4), (unsigned)sizeof vm_stack);
    printf("vm_where=%s gc_count=%u heap_free=%u\r\n", vm_where ? (const char *)vm_where : "-", (unsigned)vm.gc_count,
           (unsigned)heap_free_bytes());
    int nt = 0;
    for (Thread *t = vm.threads; t && nt < 8; t = t->next, nt++) {
        printf("thread %u state %d%s\r\n", (unsigned)t->id, t->state, t == vm.current ? " (current)" : "");
        int nf = 0;
        for (Frame *f = t->frame; f && nf < 12; f = f->prev, nf++) {
            Method *m = f->m;
            int pc = m->code ? (int)(f->pc - m->code) : -1;
            printf("  %.*s.%.*s pc=%d line=%d\r\n", m->cls->name->len, m->cls->name->str, m->name->len, m->name->str,
                   pc, pc >= 0 ? method_line_number(m, (uint32_t)pc) : -1);
        }
    }
    fflush(stdout);
}

static void usb_input(void) {
    static int esc, pnum, pnum_first;
    for (int i = 0; i < 16; i++) {
        int c = getchar_timeout_us(0);
        if (c == PICO_ERROR_TIMEOUT || c < 0) return;
        if (esc == 1) {
            if (c == 'O') { esc = 3; continue; }
            esc = (c == '[') ? 2 : 0;
            pnum = 0;
            if (!esc) { kbd_push_char(PK_ESC); kbd_push_char(c); }
            continue;
        }
        if (esc == 2 && c == ';') pnum_first = pnum;
        if (esc == 2) {
            esc = 0;
            if ((c >= '0' && c <= '9') || c == ';') {
                if (c == ';') pnum = 100; else pnum = (pnum >= 100 ? 100 + (pnum - 100) * 10 : pnum * 10) + (c - '0');
                esc = 2;
                continue;
            }
            int mods = (pnum >= 100 && pnum - 100 == 2) ? KEV_SHIFT : 0;
            int p1 = pnum >= 100 ? pnum_first : pnum;
            pnum = 0;
            switch (c) {
            case 'A': kbd_push_event(PK_UP | mods); break;
            case 'B': kbd_push_event(PK_DOWN | mods); break;
            case 'C': kbd_push_event(PK_RIGHT | mods); break;
            case 'D': kbd_push_event(PK_LEFT | mods); break;
            case 'H': kbd_push_char(PK_HOME); break;
            case 'F': kbd_push_char(PK_END); break;
            case '~':
                if (p1 == 15) kbd_push_char(PK_F1 + 4);
                else if (p1 >= 17 && p1 <= 20) kbd_push_char(PK_F1 + 5 + (p1 - 17));
                else if (p1 == 21) kbd_push_char(PK_F10);
                else if (p1 == 3) kbd_push_char(PK_DEL);
                else if (p1 == 5) kbd_push_char(PK_PAGE_UP);
                else if (p1 == 6) kbd_push_char(PK_PAGE_DOWN);
                break;
            }
            continue;
        }
        if (esc == 3) { esc = 0; if (c >= 'P' && c <= 'S') kbd_push_char(PK_F1 + (c - 'P')); continue; }
        if (c == 27) { esc = 1; continue; }
        if (c == 0x14) { dump_java_stacks(); continue; }
        kbd_push_char(c);
    }
}

int main(void) {
    stdio_init_all();
    diag_install_fault_handler();
    lcd_init();
    term_init();
    kbd_init();
    audio_init();
#ifndef PJVM_NO_PSRAM
    g_psram_size = psram_init(PSRAM_CS_PIN);
    xram_init();
#endif
    term_render(true);

#ifdef PJVM_DIAG
    add_repeating_timer_ms(1000, hb_cb, NULL, &hb_timer);
#endif
    for (size_t i = 0; i < sizeof vm_stack / 4; i++) vm_stack[i] = VM_STACK_CANARY;
    multicore_launch_core1_with_stack(core1_main, vm_stack, sizeof vm_stack);
    uint64_t last_beat = 0, last_step_change = time_us_64();
    int last_step = -1;
    bool beat = false, stuck_shown = false;
    for (;;) {
        c0_loops++;
        c0_stage = "kbd_poll";
#ifndef PJVM_NO_KBD
        kbd_poll();
#endif
        c0_stage = "usb";
        usb_input();
        c0_stage = "render";
        term_render(false);
        c0_stage = "loop";
        uint64_t now = time_us_64();
        (void)now; (void)last_beat; (void)beat; (void)last_step; (void)last_step_change; (void)stuck_shown;
        sleep_us(500);
    }
}
