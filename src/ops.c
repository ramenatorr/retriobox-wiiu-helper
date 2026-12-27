#include "ops.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <coreinit/launch.h>
#include <coreinit/mcp.h>
#include <nn/acp/client.h>
#include <nn/acp/title.h>
#include <sysapp/launch.h>
#include <sysapp/title.h>
#include <whb/log.h>

#include "command.h"
#include "install.h"
#include "patches.h"
#include "plan.h"
#include "report.h"
#include "status.h"
#include "sys.h"

#define COMMAND_MAX_BYTES (64 * 1024)

/* The run's command and status live here so ops_hand_over can rewrite the
 * status if the shutdown is refused. */
static Command g_cmd;
static Status g_st;
static StatusTitle g_title; /* launch's one title */
static MCPTitleListType g_launch_info; /* launch: the title's MCP entry, for ACPAssignTitlePatch */
static StatusInstalled *g_installed; /* malloc'd by list, freed by ops_run */

static OpsExit to_menu(void) { return (OpsExit){.action = OPS_EXIT_MENU}; }

/* list: every title on USB (base, update, DLC, anything) with its version,
 * USB and SD free bytes. MCP_TitleList filtered on indexedDevice "usb". */
static void op_list(void) {
    Sys sys;
    if (!sys_open(&sys, false, &g_st)) return;

    int mcp = MCP_Open();
    WHBLogPrintf("retriobox: list: MCP_Open -> %d", mcp);
    if (mcp < 0) {
        status_fail(&g_st, "MCP_Open failed (%d)", mcp);
        sys_close(&sys);
        return;
    }
    uint32_t count = 0;
    MCPTitleListType *list = sys_title_list(mcp, &count, &g_st);
    WHBLogPrintf("retriobox: list: title list %s, %u entries", list ? "ok" : "failed", (unsigned)count);
    if (list != NULL) {
        g_installed = malloc((count ? count : 1) * sizeof(StatusInstalled));
        if (g_installed == NULL) {
            status_fail(&g_st, "out of memory for %u titles", (unsigned)count);
        } else {
            size_t n = 0;
            for (uint32_t i = 0; i < count; i++) {
                if (strncmp(list[i].indexedDevice, "usb", 3) != 0) continue;
                g_installed[n].title = list[i].titleId;
                g_installed[n].version = list[i].titleVersion;
                n++;
            }
            g_st.has_installed = true;
            g_st.installed = g_installed;
            g_st.n_installed = n;
            WHBLogPrintf("retriobox: list: %u on usb; reading USB free space", (unsigned)n);
            g_st.has_usb_free = sys_usb_free_space(&sys, &g_st.usb_free);
            WHBLogPrintf("retriobox: list: USB free %s; reading SD free space", g_st.has_usb_free ? "ok" : "unknown");
            g_st.has_sd_free = sys_sd_free_space(&g_st.sd_free);
            WHBLogPrintf("retriobox: list: SD free %s", g_st.has_sd_free ? "ok" : "unknown");
            g_st.state = STATE_DONE;
        }
        free(list);
    }
    MCP_Close(mcp);
    WHBLogPrintf("retriobox: list: MCP closed; sys_close");
    sys_close(&sys);
    WHBLogPrintf("retriobox: list: sys closed");
}

/* launch: a game's base ID only, then SYSCheckTitleExists and the
 * title's MCP entry, then hand over to a DIRECT launch (ops_hand_over).
 * Anything else → failed, Wii U Menu. */
static OpsExit op_launch(void) {
    uint64_t tid = g_cmd.titles[0];
    memset(&g_title, 0, sizeof(g_title));
    g_title.title = tid;
    g_st.titles = &g_title;
    g_st.n_titles = 1;
    char err[STATUS_ERROR_MAX];
    if (!launch_check(tid, err, sizeof(err))) {
        g_title.result = RESULT_FAILED;
        status_fail(&g_st, "%s", err);
        return to_menu();
    }
    if (!SYSCheckTitleExists(tid)) {
        g_title.result = RESULT_MISSING;
        status_fail(&g_st, "title not installed");
        return to_menu();
    }
    int mcp = MCP_Open();
    MCPError e = mcp < 0 ? mcp : MCP_GetTitleInfo(mcp, tid, &g_launch_info);
    if (mcp >= 0) MCP_Close(mcp);
    WHBLogPrintf("retriobox: launch: MCP_Open %d, MCP_GetTitleInfo -> %d", mcp, (int)e);
    if (e != 0) {
        g_title.result = RESULT_FAILED;
        status_fail(&g_st, "MCP_GetTitleInfo failed (%d)", (int)e);
        return to_menu();
    }
    g_title.result = RESULT_OK;
    g_st.state = STATE_DONE;
    return (OpsExit){.action = OPS_EXIT_TITLE, .title = tid};
}

OpsExit ops_run(void) {
    mkdir(INSTALL_DIR, 0777);
    mkdir(CONTROL_DIR, 0777);

    /* First: patches a crashed run left on. */
    char blocked[STATUS_ERROR_MAX];
    bool install_blocked = patches_restore_leftover(blocked, sizeof(blocked)) == LEFTOVER_STUCK;
    if (install_blocked) WHBLogPrintf("retriobox: %s", blocked);

    char err[STATUS_ERROR_MAX];
    bool had_file = file_exists(COMMAND_PATH);
    char *json = file_read_text(COMMAND_PATH, COMMAND_MAX_BYTES);
    bool ok;
    if (json == NULL) {
        memset(&g_cmd, 0, sizeof(g_cmd));
        snprintf(err, sizeof(err), had_file ? "command file is empty or too large" : "no command file");
        ok = false;
    } else {
        ok = command_parse(json, &g_cmd, err, sizeof(err));
        free(json);
    }

    if (!ok) {
        WHBLogPrintf("retriobox: bad command: %s", err);
        if (!had_file) {
            /* The app was sent again with no new command (a second push of
             * the same job): the earlier answer stays for the brain to read. */
            char *old = file_read_text(STATUS_PATH, STATUS_MAX_BYTES);
            bool answered = old != NULL && status_json_is_final(old);
            free(old);
            if (answered) {
                WHBLogPrintf("retriobox: status.json already holds an answer; left alone");
                return to_menu();
            }
        }
        status_init(&g_st, g_cmd.id, "");
        status_fail(&g_st, "%s", err);
        if (had_file && !file_delete(COMMAND_PATH)) WHBLogPrintf("retriobox: could not delete the command file");
        status_save(&g_st);
        return to_menu();
    }

    /* From here every status also goes to the brain over UDP. A command
     * that did not parse has no address: its status.json is the only record. */
    report_init(g_cmd.report, g_cmd.stop_port);
    WHBLogPrintf("retriobox: %s %s", g_cmd.id, op_name(g_cmd.op));
    status_init(&g_st, g_cmd.id, op_name(g_cmd.op));
    status_save(&g_st); /* running */

    OpsExit ex = to_menu();
    switch (g_cmd.op) {
    case OP_LIST:
        op_list();
        break;
    case OP_DRYRUN:
        op_dryrun(&g_st);
        break;
    case OP_INSTALL:
        op_install(&g_st, install_blocked ? blocked : NULL);
        break;
    case OP_UNINSTALL:
        op_uninstall(&g_cmd, &g_st);
        break;
    case OP_LAUNCH:
        ex = op_launch();
        break;
    case OP_MENU:
        g_st.state = STATE_DONE;
        break;
    case OP_SHUTDOWN:
        g_st.state = STATE_DONE;
        ex.action = OPS_EXIT_SHUTDOWN;
        break;
    }
    /* The system asked the app to exit during the job: it is already on its
     * way somewhere else (power off, another app); no hand-over. */
    if (proc_exit_requested()) ex.action = OPS_EXIT_NONE;

    /* The command goes before the final status: once the brain reads done or
     * failed it may write the next command, which must not be deleted. */
    if (!file_delete(COMMAND_PATH)) {
        WHBLogPrintf("retriobox: could not delete the command file");
        if (g_st.state == STATE_DONE) status_note(&g_st, "command.json could not be deleted");
    }
    status_save(&g_st);
    free(g_installed);
    g_installed = NULL;
    g_st.installed = NULL;
    return ex;
}

const char *ops_job_id(void) { return g_cmd.id; }

void ops_hand_over(OpsExit ex) {
    switch (ex.action) {
    case OPS_EXIT_NONE:
        return;
    case OPS_EXIT_TITLE: {
        /* A direct launch, the way NUSspli launches a title it installed:
         * assign the title's update (the Wii U Menu does this before it
         * launches a game), then load the game without the Menu in between.
         * SYSLaunchTitle instead relays through the Wii U Menu, and that
         * relay wedged the console on 2026-11-12 (Menu background, no UI,
         * no network) with no FTP traffic at all. */
        ACPInitialize();
        ACPResult ar = ACPAssignTitlePatch(&g_launch_info);
        WHBLogPrintf("retriobox: launch: ACPAssignTitlePatch -> %d", (int)ar);
        _SYSLaunchTitleWithStdArgsInNoSplash(ex.title, NULL);
        ACPFinalize();
        return;
    }
    case OPS_EXIT_SHUTDOWN:
        if (OSShutdown()) return;
        status_fail(&g_st, "OSShutdown refused");
        status_save(&g_st);
        SYSLaunchMenu();
        return;
    case OPS_EXIT_MENU:
    default:
        SYSLaunchMenu();
        return;
    }
}
