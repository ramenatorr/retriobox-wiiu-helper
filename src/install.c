#include "install.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <coreinit/energysaver.h>
#include <coreinit/mcp.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <whb/log.h>

#include "ops.h"
#include "patches.h"
#include "plan.h"
#include "report.h"
#include "sys.h"

#define MAX_DIRS 128
#define MAX_RESULTS (MAX_DIRS > COMMAND_MAX_TITLES ? MAX_DIRS : COMMAND_MAX_TITLES)
#define POLL_MS 100
#define STATUS_EVERY_MS 1000 /* the brain expects one at least every 2 s */

static Result g_res[MAX_RESULTS];
static StatusTitle g_out[MAX_RESULTS];
static size_t g_n;

/* The finished results (pending ones are not reported) into st->titles. */
static void publish(Status *st) {
    size_t k = 0;
    for (size_t i = 0; i < g_n; i++)
        if (!g_res[i].pending) g_out[k++] = g_res[i].st;
    st->titles = g_out;
    st->n_titles = k;
}

__attribute__((format(printf, 3, 4))) static void title_fail(Result *r, int32_t code, const char *fmt, ...) {
    r->pending = false;
    r->st.result = RESULT_FAILED;
    r->st.code = code;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->st.error, sizeof(r->st.error), fmt, ap);
    va_end(ap);
}

static unsigned hex32(MCPError e) { return (unsigned)(uint32_t)e; }

/* ---- the folders --------------------------------------------------------- */

static char *g_names[MAX_DIRS];
static size_t g_n_names;

static void plan_from_card(void) {
    g_n_names = 0;
    DIR *d = opendir(INSTALL_DIR);
    if (d != NULL) {
        struct dirent *e;
        while (g_n_names < MAX_DIRS && (e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.') continue;
            g_names[g_n_names] = strdup(e->d_name);
            if (g_names[g_n_names] != NULL) g_n_names++;
        }
        closedir(d);
    }
    g_n = plan_install((const char **)g_names, g_n_names, g_res, MAX_RESULTS);
}

static void free_names(void) {
    for (size_t i = 0; i < g_n_names; i++) free(g_names[i]);
    g_n_names = 0;
}

/* The version from title.tmd; false (r failed) if title.tmd names another
 * title than the folder. A missing title.tmd is left to MCP to report. */
static bool tmd_check(Result *r) {
    uint64_t tid;
    uint16_t version;
    if (!tmd_read_dir(r->st.dir, &tid, &version)) return true;
    r->st.version = version;
    if (tid == r->st.title) return true;
    char got[17], want[17];
    title_id_format(tid, got);
    title_id_format(r->st.title, want);
    title_fail(r, 0, "title.tmd is %s, the folder name says %s", got, want);
    return false;
}

/* ---- MCP's async calls ----------------------------------------------------
 * MCP_InstallTitleAsync / MCP_UninstallTitleAsync take a 0x40-aligned info
 * block whose first two words are the completion callback and its argument
 * (the layout NUSspli and the WUP installers use). The main thread polls
 * until the callback has run, pumping ProcUI and rewriting the status. */

static MCPInstallTitleInfo g_info __attribute__((aligned(0x40)));
static volatile bool g_busy;
static volatile MCPError g_err;

static void mcp_done(MCPError err, void *arg) {
    (void)arg;
    g_err = err;
    g_busy = false;
}

static void glue(void) {
    memset(&g_info, 0, sizeof(g_info));
    g_err = 0;
    g_busy = true;
    uint32_t *w = (uint32_t *)&g_info;
    w[0] = (uint32_t)(uintptr_t)&mcp_done;
    w[1] = 0;
}

/* Waits for the call glue() armed. With `st`, the install progress goes into
 * st->progress and the status is rewritten every STATUS_EVERY_MS. Without
 * (an uninstall), an `alive` datagram goes out every STATUS_EVERY_MS instead,
 * so the brain does not take a long removal for a gone app. */
static MCPError wait_mcp(int mcp, Status *st) {
    static MCPInstallProgress prog __attribute__((aligned(0x40)));
    OSTime last = OSGetSystemTime();
    while (g_busy) {
        if (st != NULL) {
            memset(&prog, 0, sizeof(prog));
            if (MCP_InstallGetProgress(mcp, &prog) == 0 && prog.inProgress == 1 && prog.sizeTotal != 0) {
                st->progress_done = prog.sizeProgress;
                st->progress_total = prog.sizeTotal;
            }
        }
        OSTime now = OSGetSystemTime();
        if (OSTicksToMilliseconds(now - last) >= STATUS_EVERY_MS) {
            if (st != NULL)
                status_save(st);
            else
                report_alive(ops_job_id());
            last = now;
        }
        proc_pump();
        OSSleepTicks(OSMillisecondsToTicks(POLL_MS));
    }
    return g_err;
}

/* ---- dryrun ------------------------------------------------------------- */

void op_dryrun(Status *st) {
    Sys sys;
    if (!sys_open(&sys, true, st)) return;
    if (!sys_bind_sd(&sys, st)) {
        sys_close(&sys);
        return;
    }
    int mcp = MCP_Open();
    if (mcp < 0) {
        status_fail(st, "MCP_Open failed (%d)", mcp);
        sys_close(&sys);
        return;
    }
    plan_from_card();
    static MCPInstallInfo info __attribute__((aligned(0x40)));
    for (size_t i = 0; i < g_n; i++) {
        Result *r = &g_res[i];
        if (!r->pending || !tmd_check(r)) continue;
        char path[256];
        snprintf(path, sizeof(path), MCP_INSTALL_DIR "/%s", r->st.dir);
        MCPError e = MCP_InstallGetInfo(mcp, path, &info);
        r->pending = false;
        r->st.code = e;
        r->st.result = e == 0 ? RESULT_WOULD_INSTALL : RESULT_FAILED;
        if (e != 0) snprintf(r->st.error, sizeof(r->st.error), "MCP_InstallGetInfo failed (0x%08X)", hex32(e));
        WHBLogPrintf("retriobox: dryrun %s -> %d", r->st.dir, e);
    }
    publish(st);
    st->state = STATE_DONE;
    free_names();
    MCP_Close(mcp);
    sys_close(&sys);
}

/* ---- install ------------------------------------------------------------ */

/* One pending folder. False only for a failure that is not about this title
 * (it then fails the op and leaves the title pending). */
static bool install_one(int mcp, Status *st, Result *r) {
    static MCPInstallInfo info __attribute__((aligned(0x40)));
    if (!tmd_check(r)) return true;

    char path[256];
    snprintf(path, sizeof(path), MCP_INSTALL_DIR "/%s", r->st.dir);
    MCPError e = MCP_InstallGetInfo(mcp, path, &info);
    if (e != 0) {
        title_fail(r, e, "MCP_InstallGetInfo failed (0x%08X)", hex32(e));
        return true;
    }
    e = MCP_InstallSetTargetDevice(mcp, MCP_INSTALL_TARGET_USB);
    if (e != 0) {
        status_fail(st, "cannot target the USB drive (0x%08X)", hex32(e));
        return false;
    }

    st->has_progress = true;
    snprintf(st->progress_dir, sizeof(st->progress_dir), "%s", r->st.dir);
    st->progress_done = 0;
    st->progress_total = 0;
    status_save(st);

    WHBLogPrintf("retriobox: installing %s", r->st.dir);
    glue();
    e = MCP_InstallTitleAsync(mcp, path, &g_info);
    if (e != 0) {
        g_busy = false;
        title_fail(r, e, "could not start the install (0x%08X)", hex32(e));
    } else {
        e = wait_mcp(mcp, st);
        if (e != 0) {
            title_fail(r, e, "install failed (0x%08X)", hex32(e));
        } else {
            r->pending = false;
            r->st.result = RESULT_OK;
            r->st.code = 0;
        }
    }
    WHBLogPrintf("retriobox: %s -> %d", r->st.dir, e);
    st->has_progress = false;
    return true;
}

void op_install(Status *st, const char *blocked) {
    if (blocked != NULL) {
        status_fail(st, "%s", blocked);
        return;
    }
    Sys sys;
    if (!sys_open(&sys, true, st)) return;
    uint64_t usb_free;
    if (!sys_free_space(&sys, "/vol/storage_usb01", &usb_free)) {
        status_fail(st, "no USB drive");
        sys_close(&sys);
        return;
    }

    plan_from_card();
    mark_skips(g_res, g_n); /* a mislabelled base skips its game */
    publish(st);
    status_save(st);
    size_t pending = 0;
    for (size_t i = 0; i < g_n; i++) pending += g_res[i].pending;

    int mcp = -1;
    uint32_t apd = 0;
    bool apd_off = false, stopped = false;
    size_t tried = 0;
    char why[STATUS_ERROR_MAX];
    if (pending == 0) goto finish; /* nothing to install: no patches */
    if (!sys_bind_sd(&sys, st)) goto finish;
    mcp = MCP_Open();
    if (mcp < 0) {
        status_fail(st, "MCP_Open failed (%d)", mcp);
        goto finish;
    }
    if (!patches_apply(why, sizeof(why))) {
        status_fail(st, "signature patches would not apply: %s", why);
        goto finish;
    }
    /* Nobody touches a controller during a batch: the 1-hour auto power-down
     * must not cut it. Put back as found. */
    if (IMIsAPDEnabled(&apd) == 0 && apd) apd_off = IMDisableAPD() == 0;

    for (size_t i = 0; i < g_n; i++) {
        Result *r = &g_res[i];
        if (!r->pending) continue;
        /* between titles: never mid-title */
        if (proc_exit_requested()) break;
        if (report_stop_requested(st->id)) {
            stopped = true;
            break;
        }
        tried++;
        if (!install_one(mcp, st, r)) break;
        if (r->part == PART_BASE && r->st.result == RESULT_FAILED) mark_skips(g_res, g_n);
        publish(st);
        status_save(st);
        proc_pump();
    }

finish:;
    /* Every path out of the op comes through here: done, failed, stop, exit
     * request. The patches go first, before libmocha is closed. */
    bool restored = patches_restore(why, sizeof(why));
    if (apd_off) IMEnableAPD();
    if (mcp >= 0) MCP_Close(mcp);
    st->has_usb_free = sys_usb_free_space(&sys, &st->usb_free);
    sys_close(&sys);
    free_names();
    publish(st);
    st->has_progress = false;

    if (st->state != STATE_FAILED) {
        if (proc_exit_requested()) {
            status_fail(st, "stopped: the Wii U asked the app to exit (after %u of %u titles)", (unsigned)tried,
                        (unsigned)pending);
        } else {
            st->state = STATE_DONE;
            if (stopped) status_note(st, "stopped by the brain");
        }
    }
    if (!restored) {
        char msg[STATUS_ERROR_MAX];
        snprintf(msg, sizeof(msg), "the signature patches could not be restored (%.80s): power-cycle the Wii U", why);
        if (st->state == STATE_FAILED)
            status_note(st, msg);
        else
            status_fail(st, "%s", msg);
    }
}

/* ---- uninstall ---------------------------------------------------------- */

static const MCPTitleListType *find_on_usb(const MCPTitleListType *list, uint32_t n, uint64_t tid) {
    for (uint32_t i = 0; i < n; i++) {
        if (list[i].titleId != tid) continue;
        if (strncmp(list[i].indexedDevice, "usb", 3) != 0) continue;
        if (strncmp(list[i].path, "/vol/storage_usb", 16) != 0) continue;
        return &list[i];
    }
    return NULL;
}

void op_uninstall(const Command *cmd, Status *st) {
    static size_t idx[COMMAND_MAX_TITLES];
    static bool dup[COMMAND_MAX_TITLES];
    g_n = cmd->n_titles;
    for (size_t i = 0; i < g_n; i++) {
        memset(&g_res[i], 0, sizeof(g_res[i]));
        g_res[i].st.title = cmd->titles[i];
        g_res[i].pending = true;
    }
    size_t m = uninstall_order(cmd->titles, g_n, idx, dup);
    for (size_t i = 0; i < g_n; i++) {
        if (!dup[i]) continue;
        g_res[i].pending = false;
        g_res[i].st.result = RESULT_SKIPPED;
        snprintf(g_res[i].st.error, sizeof(g_res[i].st.error), "listed twice");
    }

    int mcp = MCP_Open();
    if (mcp < 0) {
        status_fail(st, "MCP_Open failed (%d)", mcp);
        publish(st);
        return;
    }
    uint32_t count = 0;
    MCPTitleListType *list = sys_title_list(mcp, &count, st);
    if (list == NULL) {
        MCP_Close(mcp);
        publish(st);
        return;
    }
    publish(st);
    status_save(st);

    for (size_t k = 0; k < m; k++) {
        Result *r = &g_res[idx[k]];
        if (proc_exit_requested()) break;
        const MCPTitleListType *t = find_on_usb(list, count, r->st.title);
        if (t == NULL) {
            r->pending = false;
            r->st.result = RESULT_SKIPPED;
            snprintf(r->st.error, sizeof(r->st.error), "not installed on USB");
            continue;
        }
        r->st.version = t->titleVersion;
        WHBLogPrintf("retriobox: uninstalling %s", t->path);
        glue();
        MCPError e = MCP_UninstallTitleAsync(mcp, t->path, &g_info);
        if (e != 0) {
            g_busy = false;
            title_fail(r, e, "could not start the uninstall (0x%08X)", hex32(e));
        } else {
            e = wait_mcp(mcp, NULL);
            if (e != 0) {
                title_fail(r, e, "uninstall failed (0x%08X)", hex32(e));
            } else {
                r->pending = false;
                r->st.result = RESULT_OK;
            }
        }
        publish(st);
        status_save(st);
    }
    free(list);
    MCP_Close(mcp);

    Sys sys;
    Status ignored;
    if (sys_open(&sys, false, &ignored)) {
        st->has_usb_free = sys_usb_free_space(&sys, &st->usb_free);
        sys_close(&sys);
    }
    publish(st);
    if (proc_exit_requested())
        status_fail(st, "stopped: the Wii U asked the app to exit");
    else
        st->state = STATE_DONE;
}
