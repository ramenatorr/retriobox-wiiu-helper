#include "sys.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <coreinit/filesystem.h>
#include <coreinit/foreground.h>
#include <mocha/mocha.h>
#include <proc_ui/procui.h>
#include <whb/log.h>

#include "ops.h"
#include "order.h"
#include "report.h"

bool sys_open(Sys *sys, bool need_mocha, Status *st) {
    memset(sys, 0, sizeof(*sys));
    WHBLogPrintf("retriobox: sys: FSAInit");
    if (FSAInit() != FS_ERROR_OK) {
        status_fail(st, "FSAInit failed");
        return false;
    }
    sys->fsa = FSAAddClient(NULL);
    if (sys->fsa < 0) {
        FSAShutdown();
        status_fail(st, "FSAAddClient failed (%d)", (int)sys->fsa);
        return false;
    }
    sys->fsa_open = true;
    WHBLogPrintf("retriobox: sys: FSA client %d; Mocha_InitLibrary", (int)sys->fsa);
    MochaUtilsStatus ms = Mocha_InitLibrary();
    if (ms == MOCHA_RESULT_SUCCESS) {
        sys->mocha = true;
        WHBLogPrintf("retriobox: sys: mocha up; Mocha_UnlockFSClientEx");
        ms = Mocha_UnlockFSClientEx(sys->fsa);
    }
    WHBLogPrintf("retriobox: sys: open, libmocha: %s", Mocha_GetStatusStr(ms));
    if (ms != MOCHA_RESULT_SUCCESS) {
        WHBLogPrintf("retriobox: libmocha: %s", Mocha_GetStatusStr(ms));
        if (need_mocha) {
            status_fail(st, "libmocha: %s", Mocha_GetStatusStr(ms));
            sys_close(sys);
            return false;
        }
    }
    return true;
}

void sys_close(Sys *sys) {
    if (sys->app_sd) FSAUnmount(sys->fsa, APP_SD, FSA_UNMOUNT_FLAG_BIND_MOUNT);
    if (sys->fsa_open) {
        WHBLogPrintf("retriobox: sys: FSADelClient");
        FSADelClient(sys->fsa);
        WHBLogPrintf("retriobox: sys: FSAShutdown");
        FSAShutdown();
    }
    if (sys->mocha) Mocha_DeInitLibrary();
    memset(sys, 0, sizeof(*sys));
}

/* A bind left over from a run that crashed is dropped first. */
bool sys_bind_sd(Sys *sys, Status *st) {
    FSAUnmount(sys->fsa, APP_SD, FSA_UNMOUNT_FLAG_BIND_MOUNT);
    FSError r = FSAMount(sys->fsa, "/vol/external01", APP_SD, FSA_MOUNT_FLAG_BIND_MOUNT, NULL, 0);
    if (r != FS_ERROR_OK) {
        status_fail(st, "cannot bind the SD card for MCP (%d)", (int)r);
        return false;
    }
    sys->app_sd = true;
    return true;
}

bool sys_free_space(Sys *sys, const char *path, uint64_t *out) {
    if (!sys->fsa_open) return false;
    uint64_t v = 0;
    if (FSAGetFreeSpaceSize(sys->fsa, path, &v) != FS_ERROR_OK) return false;
    *out = v;
    return true;
}

bool sys_usb_free_space(Sys *sys, uint64_t *out) {
    return sys_free_space(sys, "/vol/storage_usb01", out) || sys_free_space(sys, "/vol/storage_usb02", out);
}

/* The SD card through the FS layer, as any app asks: instant, where the same
 * question through the mocha-unlocked FSA client took 11 s.
 * Changed while bisecting console freezes and kept for the speed.
 * It was NOT the cause of the freezes seen then: those were the brain's FTP
 * polling of the card while the app ran. */
bool sys_sd_free_space(uint64_t *out) {
    FSClient *client = memalign(0x40, sizeof(FSClient));
    FSCmdBlock *cmd = memalign(0x40, sizeof(FSCmdBlock));
    if (client == NULL || cmd == NULL) {
        free(client);
        free(cmd);
        return false;
    }
    FSInit();
    bool ok = false;
    if (FSAddClient(client, FS_ERROR_FLAG_ALL) == FS_STATUS_OK) {
        FSInitCmdBlock(cmd);
        uint64_t v = 0;
        FSStatus r = FSGetFreeSpaceSize(client, cmd, "/vol/external01", &v, FS_ERROR_FLAG_ALL);
        WHBLogPrintf("retriobox: sys: FSGetFreeSpaceSize(/vol/external01) -> %d", (int)r);
        if (r == FS_STATUS_OK) {
            *out = v;
            ok = true;
        }
        FSDelClient(client, FS_ERROR_FLAG_ALL);
    }
    free(client);
    free(cmd);
    return ok;
}

MCPTitleListType *sys_title_list(int mcp, uint32_t *count, Status *st) {
    *count = 0;
    int32_t n = MCP_TitleCount(mcp);
    WHBLogPrintf("retriobox: sys: MCP_TitleCount -> %d; MCP_TitleList", (int)n);
    if (n < 0) {
        status_fail(st, "MCP_TitleCount failed (%d)", (int)n);
        return NULL;
    }
    uint32_t cap = n > 0 ? (uint32_t)n : 1;
    MCPTitleListType *list = memalign(0x40, cap * sizeof(MCPTitleListType));
    if (list == NULL) {
        status_fail(st, "out of memory for %d titles", (int)n);
        return NULL;
    }
    uint32_t got = 0;
    MCPError r = MCP_TitleList(mcp, &got, list, cap * sizeof(MCPTitleListType));
    if (r < 0) {
        free(list);
        status_fail(st, "MCP_TitleList failed (%d)", (int)r);
        return NULL;
    }
    *count = got < cap ? got : cap;
    return list;
}

/* FAT's rename does not replace an existing file, so the old one is removed
 * first: a reader may briefly find no file, never a half-written one. */
bool file_write_atomic(const char *path, const char *data, size_t len) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        return false;
    }
    remove(path);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return false;
    }
    return true;
}

char *file_read_text(const char *path, size_t max) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) return NULL;
    char *buf = malloc(max + 1);
    size_t n = buf ? fread(buf, 1, max + 1, f) : 0;
    fclose(f);
    if (buf == NULL || n == 0 || n > max) {
        free(buf);
        return NULL;
    }
    buf[n] = '\0';
    return buf;
}

bool file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

bool file_delete(const char *path) {
    remove(path);
    return !file_exists(path);
}

/* A status too large for one datagram goes out without `installed` and with
 * "file": true; the brain reads status.json for it once the app is gone. */
static void report_trimmed(const Status *s, int repeat) {
    size_t cap = REPORT_MAX_BYTES + 1;
    char *buf = malloc(cap);
    if (buf == NULL) return;
    int n = status_to_json_trimmed(s, buf, cap);
    if (n >= 0)
        report_status(buf, (size_t)n, repeat);
    else
        WHBLogPrintf("retriobox: report: the trimmed status is still too large; not sent");
    free(buf);
}

/* The file first, exactly as before; then the same JSON to the brain,
 * once for running and three times for a final status. */
bool status_save(const Status *s) {
    int repeat = s->state == STATE_RUNNING ? 1 : 3;
    for (size_t cap = 4096; cap <= STATUS_MAX_BYTES; cap *= 2) {
        char *buf = malloc(cap);
        if (buf == NULL) return false;
        int n = status_to_json(s, buf, cap);
        if (n >= 0) {
            bool ok = file_write_atomic(STATUS_PATH, buf, (size_t)n);
            if (!ok) WHBLogPrintf("retriobox: status write failed");
            if (report_enabled()) {
                if ((size_t)n <= REPORT_MAX_BYTES)
                    report_status(buf, (size_t)n, repeat);
                else
                    report_trimmed(s, repeat);
            }
            free(buf);
            return ok;
        }
        free(buf);
    }
    WHBLogPrintf("retriobox: status too large");
    return false;
}

bool tmd_read_dir(const char *dir, uint64_t *tid, uint16_t *version) {
    static uint8_t tmd[0x200];
    char path[256];
    snprintf(path, sizeof(path), INSTALL_DIR "/%s/title.tmd", dir);
    FILE *f = fopen(path, "rb");
    if (f == NULL) return false;
    size_t got = fread(tmd, 1, sizeof(tmd), f);
    fclose(f);
    return tmd_read(tmd, got, tid, version);
}

/* ProcUI driven directly, the way WUP Installer GX2 and NUSspli do. libwhb's
 * WHBProc layer is not used: depending on the title ID the app runs under, its
 * WHBProcShutdown() can fire SYSRelaunchTitle() on top of our SYSLaunchMenu().
 * Changed while bisecting console freezes and kept because it removes
 * that title-ID-dependent behaviour. It was NOT the cause of the
 * Wii U Menu that never finished starting: that was the brain's FTP polling
 * of the card while the app ran. */
static bool g_proc_running;

static uint32_t proc_save_callback(void *context) {
    (void)context;
    OSSavesDone_ReadyToRelease();
    return 0;
}

void proc_init(void) {
    ProcUIInitEx(&proc_save_callback, NULL);
    g_proc_running = true;
}

bool proc_running(void) {
    if (!g_proc_running) return false;
    ProcUIStatus status = ProcUIProcessMessages(TRUE);
    if (status == PROCUI_STATUS_EXITING) {
        g_proc_running = false;
        ProcUIShutdown();
    } else if (status == PROCUI_STATUS_RELEASE_FOREGROUND) {
        ProcUIDrawDoneRelease();
    }
    return g_proc_running;
}

static bool g_exit_requested;

void proc_pump(void) {
    if (g_exit_requested) return;
    if (!proc_running()) {
        g_exit_requested = true;
        WHBLogPrintf("retriobox: the system asked the app to exit");
    }
}

bool proc_exit_requested(void) { return g_exit_requested; }
