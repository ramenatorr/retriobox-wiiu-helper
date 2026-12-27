/* The app's one job per run: read command.json, do the op, write status.json,
 * then hand over (Wii U Menu, a game, or power off). Wii U only. */
#pragma once
#include <stdint.h>

/* OPS_EXIT_NONE: the system asked the app to exit during the job; no
 * hand-over, and ProcUI is already shut down. */
typedef enum { OPS_EXIT_MENU, OPS_EXIT_TITLE, OPS_EXIT_SHUTDOWN, OPS_EXIT_NONE } OpsExitAction;

typedef struct {
    OpsExitAction action;
    uint64_t title; /* OPS_EXIT_TITLE only */
} OpsExit;

/* Paths on the SD card, through wut's fs: devoptab. */
#define SD_ROOT "fs:/vol/external01"
#define INSTALL_DIR SD_ROOT "/install"
/* Older spelling, kept: the brain writes its commands to this folder. */
#define CONTROL_DIR INSTALL_DIR "/.retrobox"
#define COMMAND_PATH CONTROL_DIR "/command.json"
#define STATUS_PATH CONTROL_DIR "/status.json"
#define PATCHED_PATH CONTROL_DIR "/patched"

/* The SD card as IOSU's MCP sees it once bind-mounted (as NUSspli does). */
#define APP_SD "/vol/app_sd"
#define MCP_INSTALL_DIR APP_SD "/install"

/* Restores patches an earlier run left on, reads the command, runs it,
 * deletes command.json, writes the final status. Returns what to hand over
 * to. With no command file and an answer (done/failed) already in
 * status.json, it leaves the status alone and goes to the menu. */
OpsExit ops_run(void);

/* The id of the command this run parsed ("" if none was): main sends the
 * `exited` datagram with it once ProcUI has exited. */
const char *ops_job_id(void);

/* Does the hand-over (SYSLaunchMenu / SYSLaunchTitle / OSShutdown). If
 * OSShutdown refuses, rewrites the status as failed and goes to the menu. */
void ops_hand_over(OpsExit ex);
