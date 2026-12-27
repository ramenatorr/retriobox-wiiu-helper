/* What the ops share on the Wii U: the libmocha-unlocked FSA client and the
 * SD bind mount, the files under sd:/install/.retrobox/, the status write,
 * the title list, and ProcUI during a long job. Wii U only. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <coreinit/filesystem_fsa.h>
#include <coreinit/mcp.h>

#include "status.h"

#define STATUS_MAX_BYTES (1024 * 1024)

typedef struct {
    FSAClientHandle fsa;
    bool fsa_open;
    bool mocha;
    bool app_sd;
} Sys;

/* Opens an FSA client and unlocks it through libmocha (needed for the USB
 * volume and the bind mount). `need_mocha` → false with `st` failed if it
 * cannot. */
bool sys_open(Sys *sys, bool need_mocha, Status *st);

/* Drops the bind mount, the client and libmocha. The patches must already be
 * restored: this closes libmocha. */
void sys_close(Sys *sys);

/* Binds /vol/external01 at /vol/app_sd so MCP can read sd:/install/. */
bool sys_bind_sd(Sys *sys, Status *st);

bool sys_free_space(Sys *sys, const char *path, uint64_t *out);

/* The Wii U names its USB drive storage_usb01 or _usb02 (port order). */
bool sys_usb_free_space(Sys *sys, uint64_t *out);

/* The SD card's free bytes through the FS layer (never through the unlocked
 * FSA client: that froze the console). */
bool sys_sd_free_space(uint64_t *out);

/* Every title MCP knows (memalign'd, the caller frees), or NULL with `st`
 * failed. */
MCPTitleListType *sys_title_list(int mcp, uint32_t *count, Status *st);

/* temp name + rename. */
bool file_write_atomic(const char *path, const char *data, size_t len);

/* NULL if missing, empty or too large. */
char *file_read_text(const char *path, size_t max);

bool file_exists(const char *path);

/* remove(), and true if the file is gone afterwards. */
bool file_delete(const char *path);

/* status.json through file_write_atomic. */
bool status_save(const Status *s);

/* The title ID and version in sd:/install/<dir>/title.tmd. */
bool tmd_read_dir(const char *dir, uint64_t *tid, uint16_t *version);

/* ProcUI, driven directly (never libwhb's WHBProc: see sys.c). proc_init()
 * once at start, after OSEnableHomeButtonMenu; proc_running() pumps one
 * round and is false once the system said EXITING (ProcUI is then shut). */
void proc_init(void);
bool proc_running(void);

/* One ProcUI pump during a long job (proc_running). Once the system asks
 * the app to exit, ProcUI is shut down and proc_exit_requested() turns true:
 * the job finishes the title it is on, starts no other, and the app ends
 * with no hand-over. */
void proc_pump(void);
bool proc_exit_requested(void);
