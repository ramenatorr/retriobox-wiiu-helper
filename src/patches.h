/* The IOSU signature patches applied only while installing. The
 * addresses and values are the ones NUSspli's cfw.c uses (read as a
 * reference; nothing copied): each pair is `mov r0, #0; bx lr` over the
 * start of a cert check, so the check returns success.
 *
 * The marker file install/.retrobox/patched holds the original values. It is
 * written before the first patch and deleted after the restore, so a run that
 * died with the patches on is undone by the next run's start. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PATCH_COUNT 6

/* Cached cert check, cert verification, IOSC_VerifyPubkeySign. */
extern const uint32_t PATCH_ADDRS[PATCH_COUNT];
/* 0xE3A00000 (mov r0, #0), 0xE12FFF1E (bx lr), alternating. */
extern const uint32_t PATCH_VALUES[PATCH_COUNT];

/* ---- the marker (host-testable, patches_marker.c) ---------------------- */

/* The marker's text: a header line, then one "AAAAAAAA VVVVVVVV" line per
 * patch address in table order. Returns its length, or -1 if it does not
 * fit. */
int patches_marker_format(const uint32_t orig[PATCH_COUNT], char *buf, size_t len);

/* Reads a marker back. False unless it has the header and exactly the six
 * table addresses in table order, each with 8 hex digits: a restore never
 * writes an address that is not in the table. */
bool patches_marker_parse(const char *text, uint32_t orig[PATCH_COUNT]);

/* ---- on the Wii U (patches.c, libmocha) -------------------------------- */

/* Needs Mocha_InitLibrary done. Reads the six originals, writes the marker,
 * then the patches. On any failure undoes what it wrote, deletes the marker
 * and returns false with the reason in `err`. Also registers an atexit
 * restore, once. */
bool patches_apply(char *err, size_t errlen);

/* True between a successful patches_apply and patches_restore. */
bool patches_active(void);

/* Writes the originals back and deletes the marker. A no-op when not active.
 * Needs Mocha_InitLibrary done. False (marker kept) if a write failed. */
bool patches_restore(char *err, size_t errlen);

typedef enum {
    LEFTOVER_NONE,     /* no marker */
    LEFTOVER_RESTORED, /* a marker was found and undone */
    LEFTOVER_STUCK,    /* a marker is there and could not be undone */
} PatchLeftover;

/* At app start: if the marker exists, write its originals back (libmocha
 * opened and closed here) and delete it. LEFTOVER_STUCK keeps the marker and
 * puts the reason in `err`; install then refuses to run. */
PatchLeftover patches_restore_leftover(char *err, size_t errlen);
