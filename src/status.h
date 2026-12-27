/* The status the app leaves in install/.retrobox/status.json.
 * No Wii U headers: this builds and is tested on the host. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "command.h"

#define STATUS_APP "retriobox-wiiu 0.3.2"
#define STATUS_DIR_MAX 64
#define STATUS_ERROR_MAX 160
#define STATUS_TITLE_ERROR_MAX 128

typedef enum { STATE_RUNNING, STATE_DONE, STATE_FAILED } State;

typedef enum {
    RESULT_OK,
    RESULT_FAILED,
    RESULT_SKIPPED,
    RESULT_MISSING,
    RESULT_WOULD_INSTALL,
} TitleResult;

typedef struct {
    uint64_t title;
    char dir[STATUS_DIR_MAX]; /* "" when the op has no folder */
    TitleResult result;
    int32_t code;             /* the Wii U's error code, 0 if none */
    uint32_t version;
    char error[STATUS_TITLE_ERROR_MAX]; /* "" if none */
} StatusTitle;

typedef struct {
    uint64_t title;
    uint32_t version;
} StatusInstalled;

typedef struct {
    char id[COMMAND_ID_MAX];
    char op[16];
    State state;
    char error[STATUS_ERROR_MAX];

    StatusTitle *titles; /* not owned */
    size_t n_titles;

    bool has_progress; /* false → "progress": null */
    char progress_dir[STATUS_DIR_MAX];
    uint64_t progress_done;
    uint64_t progress_total;

    bool has_installed; /* false → "installed": null */
    StatusInstalled *installed; /* not owned */
    size_t n_installed;

    bool has_usb_free;
    uint64_t usb_free;
    bool has_sd_free;
    uint64_t sd_free;
} Status;

/* Zeroes `s` and sets id, op and state running; every optional field null. */
void status_init(Status *s, const char *id, const char *op);

/* Writes `s` as one line of JSON (with a NUL) into `buf`. Returns the length
 * without the NUL, or -1 if it does not fit or memory ran out. */
int status_to_json(const Status *s, char *buf, size_t len);

/* The same JSON with `"installed": null` and an extra `"file": true`: the
 * datagram for a status too large for one; the brain then reads
 * status.json for the list. Same return as status_to_json. */
int status_to_json_trimmed(const Status *s, char *buf, size_t len);

/* state failed, error = the formatted reason. */
__attribute__((format(printf, 2, 3))) void status_fail(Status *s, const char *fmt, ...);

/* Adds a note to `error` without touching the state ("a; b" when there is
 * one already; cut short rather than overflow). */
void status_note(Status *s, const char *note);

/* True if `json` is a status object whose state is "done" or "failed": an
 * answer the brain may still have to read. */
bool status_json_is_final(const char *json);
