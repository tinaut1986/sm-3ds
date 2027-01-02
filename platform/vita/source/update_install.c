/* Installing an update on the PS Vita (source/updater.c downloads it), after ../mzm's port_updater_console.c.
 *
 * The system does not let a running app replace its own eboot.bin, so the game unpacks the new VPK into
 * update/pkg, installs a small app (helper/main.c, SMTU00001, shipped in the VPK as app0:helper/) and opens it as it
 * closes. The helper puts the new version over the old one and opens the game, which uninstalls it the next time it starts. An install
 * that fails leaves the game as it was. */
#include "update_install.h"

#include <3ds.h>
#include <psp2/appmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "../pkg/pkg.h"
#include "vita_support.h"

#define VITA_TITLE_ID "SMTV00001"
#define HELPER_ID "SMTU00001"
#define UPDATER_APP_DIR "ux0:app/" VITA_TITLE_ID
#define UPDATE_DIR VITA_DATA_DIR "/update"
#define UPDATER_PKG_DIR UPDATE_DIR "/pkg"
#define UPDATER_MARK UPDATE_DIR "/install.txt"
#define HELPER_STAGE UPDATE_DIR "/helper"
#define HELPER_USED UPDATE_DIR "/helper-used.txt"
#define UPDATER_CHUNK (64 * 1024)
#define VPK_MAX_FILES 128
#define VPK_NAME_MAX 160

static bool sStaged; /* an update waits for the helper: VitaInstall_Launch opens it */

/* pkg.c's log (PkgLog.h): this app's log, through stderr. */
void log_line(const char* fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fprintf(stderr, "[UPDATER] pkg: %s\n", line);
}

typedef struct {
    char name[VPK_NAME_MAX];
    uint32_t offset; /* of the local header */
    uint32_t packedSize;
    uint32_t size;
    uint16_t method; /* 0 stored, 8 deflate */
} VpkEntry;

static uint32_t Le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t Le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

/* Reads the zip's central directory. Returns the entry count, or -1. */
static int VpkList(FILE* f, VpkEntry* out, int cap) {
    uint8_t tail[22 + 256];
    long size, at;
    int tailLen, i, n = 0;
    uint32_t cdOffset, cdCount;

    if (fseek(f, 0, SEEK_END) != 0) return -1;
    size = ftell(f);
    tailLen = size < (long)sizeof(tail) ? (int)size : (int)sizeof(tail);
    if (tailLen < 22 || fseek(f, size - tailLen, SEEK_SET) != 0 || fread(tail, 1, (size_t)tailLen, f) != (size_t)tailLen)
        return -1;
    for (i = tailLen - 22; i >= 0 && Le32(tail + i) != 0x06054b50u; --i) {}
    if (i < 0) return -1;
    cdCount = Le16(tail + i + 10);
    cdOffset = Le32(tail + i + 16);
    at = (long)cdOffset;
    for (uint32_t k = 0; k < cdCount; ++k) {
        uint8_t h[46];
        uint16_t nameLen, extraLen, commentLen;
        if (fseek(f, at, SEEK_SET) != 0 || fread(h, 1, sizeof(h), f) != sizeof(h) || Le32(h) != 0x02014b50u) return -1;
        nameLen = Le16(h + 28);
        extraLen = Le16(h + 30);
        commentLen = Le16(h + 32);
        if (n >= cap || nameLen >= VPK_NAME_MAX) return -1;
        if (fread(out[n].name, 1, nameLen, f) != nameLen) return -1;
        out[n].name[nameLen] = '\0';
        out[n].method = Le16(h + 10);
        out[n].packedSize = Le32(h + 20);
        out[n].size = Le32(h + 24);
        out[n].offset = Le32(h + 42);
        /* No path that climbs out of the folder. */
        if (out[n].name[0] == '/' || strstr(out[n].name, "..") || strchr(out[n].name, ':') || strchr(out[n].name, '\\') ||
            (out[n].method != 0 && out[n].method != 8))
            return -1;
        ++n;
        at += 46 + nameLen + extraLen + commentLen;
    }
    return n;
}

/* Makes every folder on the way to `path` (a file's path under UPDATER_PKG_DIR). */
static void MakeParents(const char* path) {
    char dir[VPK_NAME_MAX + 64];
    snprintf(dir, sizeof(dir), "%s", path);
    for (char* p = dir + strlen(UPDATER_PKG_DIR) + 1; *p; ++p) {
        if (*p != '/') continue;
        *p = '\0';
        sceIoMkdir(dir, 0777);
        *p = '/';
    }
}

/* Inflates one entry into `dest`. */
static bool VpkExtract(FILE* f, const VpkEntry* e, const char* dest, uint8_t* inBuf, uint8_t* outBuf) {
    uint8_t h[30];
    z_stream zs;
    FILE* o;
    uint32_t left = e->packedSize, written = 0;
    bool ok = true;

    if (fseek(f, (long)e->offset, SEEK_SET) != 0 || fread(h, 1, sizeof(h), f) != sizeof(h) || Le32(h) != 0x04034b50u)
        return false;
    if (fseek(f, (long)(Le16(h + 26) + Le16(h + 28)), SEEK_CUR) != 0) return false;
    MakeParents(dest);
    o = fopen(dest, "wb");
    if (!o) {
        fprintf(stderr, "[UPDATER] cannot write %s\n", dest);
        return false;
    }
    memset(&zs, 0, sizeof(zs));
    if (e->method == 8 && inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        fclose(o);
        return false;
    }
    while (ok && left > 0) {
        size_t chunk = left < UPDATER_CHUNK ? left : UPDATER_CHUNK;
        if (fread(inBuf, 1, chunk, f) != chunk) { ok = false; break; }
        left -= (uint32_t)chunk;
        if (e->method == 0) {
            ok = fwrite(inBuf, 1, chunk, o) == chunk;
            written += (uint32_t)chunk;
            continue;
        }
        zs.next_in = inBuf;
        zs.avail_in = (uInt)chunk;
        do {
            int zr;
            size_t got;
            zs.next_out = outBuf;
            zs.avail_out = UPDATER_CHUNK;
            zr = inflate(&zs, Z_NO_FLUSH);
            if (zr != Z_OK && zr != Z_STREAM_END && zr != Z_BUF_ERROR) { /* BUF: the output ended just at the buffer's */
                fprintf(stderr, "[UPDATER] %s: inflate %d\n", e->name, zr);
                ok = false;
                break;
            }
            got = UPDATER_CHUNK - zs.avail_out;
            if (fwrite(outBuf, 1, got, o) != got) { ok = false; break; }
            written += (uint32_t)got;
        } while (zs.avail_out == 0);
    }
    if (e->method == 8) inflateEnd(&zs);
    if (fclose(o) != 0) ok = false;
    if (!ok || written != e->size)
        fprintf(stderr, "[UPDATER] %s: %u of %u bytes, %u not read\n", e->name, (unsigned)written, (unsigned)e->size, (unsigned)left);
    return ok && written == e->size;
}

static bool Exists(const char* path) {
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
}

/* The helper's install: its eboot.bin and param.sfo from `dir` (app0:helper, or the new
 * package's), the game's icon, a package header made from the game's own. A few seconds. */
static int InstallHelperFrom(const char* dir) {
    char from[96];
    int ret;

    pkg_remove_tree(HELPER_STAGE);
    sceIoMkdir(HELPER_STAGE, 0777);
    sceIoMkdir(HELPER_STAGE "/sce_sys", 0777);
    snprintf(from, sizeof(from), "%s/eboot.bin", dir);
    ret = pkg_copy_file(from, HELPER_STAGE "/eboot.bin");
    if (ret >= 0) {
        snprintf(from, sizeof(from), "%s/param.sfo", dir);
        ret = pkg_copy_file(from, HELPER_STAGE "/sce_sys/param.sfo");
    }
    pkg_copy_file("app0:sce_sys/icon0.png", HELPER_STAGE "/sce_sys/icon0.png");
    if (ret >= 0) ret = pkg_make_head_bin(HELPER_STAGE, UPDATER_APP_DIR "/sce_sys/package/head.bin");
    if (ret >= 0) ret = pkg_promote(HELPER_STAGE);
    if (ret < 0) pkg_remove_tree(HELPER_STAGE);
    return ret;
}

/* Unpacks the VPK into UPDATER_PKG_DIR and hands it to the helper. */
bool VitaInstall_Stage(const char* vpkPath, volatile int* progress, char* error, size_t errorSize) {
    static VpkEntry entries[VPK_MAX_FILES];
    char dest[VPK_NAME_MAX + 64], title[16];
    uint8_t *inBuf, *outBuf;
    FILE* f;
    int n, i, ret;
    bool ok = true;

    f = fopen(vpkPath, "rb");
    if (!f) {
        snprintf(error, errorSize, "CANNOT READ VPK");
        return false;
    }
    pkg_remove_tree(UPDATER_PKG_DIR);
    sceIoMkdir(UPDATER_PKG_DIR, 0777);
    n = VpkList(f, entries, VPK_MAX_FILES);
    inBuf = (uint8_t*)malloc(UPDATER_CHUNK);
    outBuf = (uint8_t*)malloc(UPDATER_CHUNK);
    if (n <= 0 || !inBuf || !outBuf) ok = false;
    for (i = 0; ok && i < n; ++i) {
        size_t len = strlen(entries[i].name);
        if (len == 0 || entries[i].name[len - 1] == '/') continue; /* a folder */
        snprintf(dest, sizeof(dest), "%s/%s", UPDATER_PKG_DIR, entries[i].name);
        ok = VpkExtract(f, &entries[i], dest, inBuf, outBuf);
        *progress = 70 + (25 * (i + 1)) / n;
    }
    fclose(f);
    free(inBuf);
    free(outBuf);
    /* It is this game: an eboot.bin and a param.sfo with our title. */
    if (ok && (!Exists(UPDATER_PKG_DIR "/eboot.bin") || pkg_title_id(UPDATER_PKG_DIR, title, sizeof(title)) < 0 ||
               strcmp(title, VITA_TITLE_ID) != 0))
        ok = false;
    if (!ok) {
        pkg_remove_tree(UPDATER_PKG_DIR);
        snprintf(error, errorSize, "%s", n <= 0 ? "BAD VPK" : "CANNOT UNPACK VPK");
        return false;
    }

    /* The helper (the new package's own if it has one, else ours) installs it once the game
     * is closed. */
    {
        const char* src = Exists(UPDATER_PKG_DIR "/helper/eboot.bin") ? UPDATER_PKG_DIR "/helper" : "app0:helper";
        FILE* mark = fopen(UPDATER_MARK, "w");
        sceIoRemove(HELPER_USED); /* this helper is a new one */
        if (mark) {
            fputs("pkg\n", mark);
            fclose(mark);
        }
        ret = mark ? InstallHelperFrom(src) : -1;
        fprintf(stderr, "[UPDATER] helper from %s: 0x%08X\n", src, (unsigned)ret);
    }
    if (ret < 0) {
        sceIoRemove(UPDATER_MARK);
        pkg_remove_tree(UPDATER_PKG_DIR);
        /* The system installer refused (no unsafe homebrew access?): VitaShell can still do it. */
        snprintf(error, errorSize, "INSTALL IT WITH VITASHELL: UX0:DATA/SUPERMETROID");
        return false;
    }
    sStaged = true;
    return true;
}

/* The helper is only needed for the install. Uninstalling it in the run it has just opened sends the system to the home
 * screen (seen on 3.60), so that run only notes it (HELPER_USED) and the next one removes it. */
static void RemoveHelper(void* arg) {
    int closed, ret;
    (void)arg;
    sceKernelDelayThread(2 * 1000 * 1000);
    closed = sceAppMgrDestroyOtherApp();
    sceKernelDelayThread(500 * 1000);
    ret = pkg_uninstall(HELPER_ID);
    pkg_remove_tree(HELPER_STAGE);
    fprintf(stderr, "[UPDATER] helper removed: 0x%08X (closed 0x%08X)\n", (unsigned)ret, (unsigned)closed);
}

/* At boot: what an update left behind, and the helper if it is still installed. */
void VitaInstall_Boot(void) {
    sceIoRemove(UPDATER_MARK);
    pkg_remove_tree(UPDATER_PKG_DIR);
    if (Exists(HELPER_STAGE)) pkg_remove_tree(HELPER_STAGE);
    if (!Exists("ux0:app/" HELPER_ID)) return;
    if (Exists(HELPER_USED)) {
        sceIoRemove(HELPER_USED);
        threadCreate(RemoveHelper, NULL, 64 * 1024, 0x30, -2, true);
    } else {
        FILE* mark = fopen(HELPER_USED, "w");
        if (mark) fclose(mark);
    }
}

void VitaInstall_Launch(void) {
    if (!sStaged) return;
    const int ret = sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=" HELPER_ID);
    fprintf(stderr, "[UPDATER] the helper installs the new version: 0x%08X\n", (unsigned)ret);
    if (ret >= 0) sceKernelExitProcess(0);
}
