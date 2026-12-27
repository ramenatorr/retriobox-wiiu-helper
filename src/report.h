/* Status to the brain over UDP, and the brain's stop request back.
 * The brain must not read the SD card while the app runs, so every status the
 * app writes also goes to the command's `report` address as one datagram.
 * Wii U only. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A status larger than this goes out trimmed (status_to_json_trimmed). */
#define REPORT_MAX_BYTES 60000

/* `report` is the command's "host:port", or "" (then nothing is ever sent and
 * report_enabled() is false). Opens one UDP socket, bound to `stop_port` for
 * the stop datagram, non-blocking. False if `report` is set but unusable (the
 * app carries on, unreported, and status.json stays the record). */
bool report_init(const char *report, uint16_t stop_port);

bool report_enabled(void);

/* Sends `json` to the brain `repeat` times (1 for running, 3 for a final
 * status). A JSON over REPORT_MAX_BYTES is not sent. */
void report_status(const char *json, size_t len, int repeat);

/* {"id":"<id>","event":"exited"}, once: the app is about to return. */
void report_exited(const char *id);

/* {"id":"<id>","event":"alive"}, once: sent about every second while the app
 * waits without writing a status (the hand-over, an uninstall), so the brain's
 * silence rule does not take it for gone. */
void report_alive(const char *id);

/* Reads any queued datagrams without waiting. True once one parsed as
 * {"id": "<id>", "stop": true} has arrived, and from then on; a datagram for
 * another id is ignored. */
bool report_stop_requested(const char *id);

void report_close(void);
