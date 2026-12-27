/* The command the brain leaves in install/.retrobox/command.json.
 * No Wii U headers: this builds and is tested on the host. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define COMMAND_ID_MAX 64      /* bytes, with the NUL */
#define COMMAND_MAX_TITLES 256
#define COMMAND_REPORT_MAX 64  /* bytes, with the NUL */
#define COMMAND_STOP_PORT_DEFAULT 4407

typedef enum {
    OP_DRYRUN,
    OP_LIST,
    OP_INSTALL,
    OP_UNINSTALL,
    OP_LAUNCH,
    OP_MENU,
    OP_SHUTDOWN,
} Op;

typedef struct {
    char id[COMMAND_ID_MAX];
    Op op;
    size_t n_titles;
    uint64_t titles[COMMAND_MAX_TITLES];
    char report[COMMAND_REPORT_MAX]; /* "host:port" for the status datagrams, "" for none */
    uint16_t stop_port;              /* where the app listens for a stop datagram */
} Command;

/* Parse `json` into `out`. On failure returns false and writes the reason to
 * `err`; `out->id` then holds the id if it was read before the failure, else
 * "". Rules: `id` a non-empty string; `op` one of the seven names; `titles`
 * (optional, default []) an array of 16-digit uppercase hex strings;
 * `launch` and `uninstall` need at least one title; `report` (optional,
 * default "") a string of at most 63 characters, kept as written; `stop_port`
 * (optional, default 4407) an integer from 1 to 65535. */
bool command_parse(const char *json, Command *out, char *err, size_t errlen);

/* "dryrun", "list", ... for an Op. */
const char *op_name(Op op);

/* Exactly 16 characters of 0-9 A-F. */
bool title_id_parse(const char *s, uint64_t *out);

/* 16 uppercase hex digits and a NUL. */
void title_id_format(uint64_t tid, char out[17]);
