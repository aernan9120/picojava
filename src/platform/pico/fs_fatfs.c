/*
 * FatFs glue: block device (diskio) + the platform file API used by the VM.
 * Supports FAT12/16/32 and exFAT, long file names (UTF-8).
 */
#include "pico_hw.h"
#include "../platform.h"
#include "ff.h"
#include "diskio.h"
#include <string.h>
#include <stdio.h>

/* ---------------- diskio ---------------- */

DSTATUS disk_status(BYTE pdrv) { return (pdrv == 0 && sd_present()) ? 0 : STA_NOINIT; }
DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv) return STA_NOINIT;
    if (!sd_present() && sd_init() != 0) return STA_NOINIT;
    return 0;
}
DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv || !sd_present()) return RES_NOTRDY;
    return sd_read_blocks((uint32_t)sector, buff, count) == 0 ? RES_OK : RES_ERROR;
}
DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv || !sd_present()) return RES_NOTRDY;
    return sd_write_blocks((uint32_t)sector, buff, count) == 0 ? RES_OK : RES_ERROR;
}
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv) return RES_PARERR;
    switch (cmd) {
    case CTRL_SYNC: return RES_OK;
    case GET_SECTOR_COUNT: *(LBA_t *)buff = sd_sector_count(); return RES_OK;
    case GET_SECTOR_SIZE: *(WORD *)buff = 512; return RES_OK;
    case GET_BLOCK_SIZE: *(DWORD *)buff = 1; return RES_OK;
    }
    return RES_PARERR;
}

/* ---------------- mount ---------------- */

static FATFS fatfs;
static bool mounted;

int fs_mount(void) {
    if (mounted) return 0;
    if (sd_init() != 0) return -1;
    if (f_mount(&fatfs, "", 1) != FR_OK) return -2;
    mounted = true;
    return 0;
}
void fs_unmount(void) {
    if (mounted) f_unmount("");
    mounted = false;
}
int plat_fs_mounted(void) { return mounted; }

/* ---------------- files ---------------- */

#define MAXF 16
#define MAXD 8
static FIL files[MAXF];
static bool fused[MAXF];
static DIR dirs[MAXD];
static bool dused[MAXD];

int plat_fs_open(const char *path, int flags) {
    if (!mounted) return -1;
    BYTE mode = 0;
    if (flags & PF_READ) mode |= FA_READ;
    if (flags & PF_WRITE) {
        mode |= FA_WRITE;
        if (flags & PF_APPEND) mode |= FA_OPEN_APPEND;
        else if (flags & PF_TRUNC) mode |= FA_CREATE_ALWAYS;
        else if (flags & PF_CREATE) mode |= FA_OPEN_ALWAYS;
    }
    for (int i = 0; i < MAXF; i++) {
        if (fused[i]) continue;
        if (f_open(&files[i], path, mode) != FR_OK) return -1;
        fused[i] = true;
        return i;
    }
    return -1;
}
int plat_fs_close(int h) {
    if (h < 0 || h >= MAXF || !fused[h]) return -1;
    f_close(&files[h]);
    fused[h] = false;
    return 0;
}
int32_t plat_fs_read(int h, void *buf, uint32_t n) {
    if (h < 0 || h >= MAXF || !fused[h]) return -1;
    UINT br;
    if (f_read(&files[h], buf, n, &br) != FR_OK) return -1;
    return (int32_t)br;
}
int32_t plat_fs_write(int h, const void *buf, uint32_t n) {
    if (h < 0 || h >= MAXF || !fused[h]) return -1;
    UINT bw;
    if (f_write(&files[h], buf, n, &bw) != FR_OK) return -1;
    return (int32_t)bw;
}
int plat_fs_seek(int h, uint32_t pos) {
    if (h < 0 || h >= MAXF || !fused[h]) return -1;
    return f_lseek(&files[h], pos) == FR_OK ? 0 : -1;
}
int64_t plat_fs_tell(int h) { if (h < 0 || h >= MAXF || !fused[h]) return -1; return (int64_t)f_tell(&files[h]); }
int64_t plat_fs_size(int h) { if (h < 0 || h >= MAXF || !fused[h]) return -1; return (int64_t)f_size(&files[h]); }
int plat_fs_flush(int h) { if (h < 0 || h >= MAXF || !fused[h]) return -1; return f_sync(&files[h]) == FR_OK ? 0 : -1; }

static uint32_t fat_time(WORD d, WORD t) {
    /* days since epoch (approximate, good enough for File.lastModified) */
    int y = 1980 + (d >> 9), m = (d >> 5) & 15, day = d & 31;
    static const int cum[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    if (m < 1 || m > 12) return 0;
    long days = (y - 1970) * 365L + (y - 1969) / 4 + cum[m - 1] + day - 1 + ((m > 2 && y % 4 == 0) ? 1 : 0);
    return (uint32_t)(days * 86400 + (t >> 11) * 3600 + ((t >> 5) & 63) * 60 + (t & 31) * 2);
}

int plat_fs_stat(const char *path, PlatDirEntry *out) {
    if (!mounted) return -1;
    if (!strcmp(path, "/") || !path[0]) {
        strcpy(out->name, "/");
        out->is_dir = true;
        out->size = 0;
        out->mtime = 0;
        return 0;
    }
    FILINFO fi;
    if (f_stat(path, &fi) != FR_OK) return -1;
    snprintf(out->name, sizeof out->name, "%s", fi.fname);
    out->is_dir = (fi.fattrib & AM_DIR) != 0;
    out->size = (uint32_t)fi.fsize;
    out->mtime = fat_time(fi.fdate, fi.ftime);
    return 0;
}
int plat_fs_opendir(const char *path) {
    if (!mounted) return -1;
    for (int i = 0; i < MAXD; i++) {
        if (dused[i]) continue;
        if (f_opendir(&dirs[i], path) != FR_OK) return -1;
        dused[i] = true;
        return i;
    }
    return -1;
}
int plat_fs_readdir(int d, PlatDirEntry *out) {
    if (d < 0 || d >= MAXD || !dused[d]) return -1;
    FILINFO fi;
    for (;;) {
        if (f_readdir(&dirs[d], &fi) != FR_OK) return -1;
        if (!fi.fname[0]) return 0;
        if (fi.fattrib & (AM_HID | AM_SYS)) continue;
        break;
    }
    snprintf(out->name, sizeof out->name, "%s", fi.fname);
    out->is_dir = (fi.fattrib & AM_DIR) != 0;
    out->size = (uint32_t)fi.fsize;
    out->mtime = fat_time(fi.fdate, fi.ftime);
    return 1;
}
int plat_fs_closedir(int d) {
    if (d < 0 || d >= MAXD || !dused[d]) return -1;
    f_closedir(&dirs[d]);
    dused[d] = false;
    return 0;
}
int plat_fs_mkdir(const char *path) { return mounted && f_mkdir(path) == FR_OK ? 0 : -1; }
int plat_fs_remove(const char *path) { return mounted && f_unlink(path) == FR_OK ? 0 : -1; }
int plat_fs_rename(const char *a, const char *b) { return mounted && f_rename(a, b) == FR_OK ? 0 : -1; }
int64_t plat_fs_free_space(void) {
    if (!mounted) return 0;
    DWORD fre;
    FATFS *fs;
    if (f_getfree("", &fre, &fs) != FR_OK) return 0;
    return (int64_t)fre * fs->csize * 512;
}
int64_t plat_fs_total_space(void) {
    if (!mounted) return 0;
    return (int64_t)(fatfs.n_fatent - 2) * fatfs.csize * 512;
}
