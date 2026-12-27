/* Applying and restoring the patches through libmocha. Written for this app;
 * the addresses and values are in patches_marker.c. */
#include "patches.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mocha/mocha.h>
#include <whb/log.h>

#include "ops.h"
#include "sys.h"

static bool g_active;
static uint32_t g_orig[PATCH_COUNT];
static bool g_atexit_set;

static bool write_all(const uint32_t values[PATCH_COUNT], char *err, size_t errlen) {
    bool ok = true;
    for (int i = 0; i < PATCH_COUNT; i++) {
        MochaUtilsStatus s = Mocha_IOSUKernelWrite32(PATCH_ADDRS[i], values[i]);
        if (s != MOCHA_RESULT_SUCCESS && ok) {
            ok = false;
            if (err) snprintf(err, errlen, "writing %08X: %s", (unsigned)PATCH_ADDRS[i], Mocha_GetStatusStr(s));
        }
    }
    return ok;
}

/* Reads the six words back: a restore counts only if IOSU holds the
 * originals again. */
static bool verify_all(const uint32_t values[PATCH_COUNT], char *err, size_t errlen) {
    for (int i = 0; i < PATCH_COUNT; i++) {
        uint32_t v = 0;
        MochaUtilsStatus s = Mocha_IOSUKernelRead32(PATCH_ADDRS[i], &v);
        if (s != MOCHA_RESULT_SUCCESS || v != values[i]) {
            if (err)
                snprintf(err, errlen, "%08X reads %08X, wanted %08X (%s)", (unsigned)PATCH_ADDRS[i],
                         (unsigned)v, (unsigned)values[i], Mocha_GetStatusStr(s));
            return false;
        }
    }
    return true;
}

static void delete_marker(void) {
    if (!file_delete(PATCHED_PATH)) WHBLogPrintf("retriobox: could not delete the patched marker");
}

/* The last line of defence on a normal exit: main returned (or exit() was
 * called) with the patches still on. libmocha may already be closed. */
static void restore_at_exit(void) {
    if (!g_active) return;
    WHBLogPrintf("retriobox: restoring the patches at exit");
    if (Mocha_InitLibrary() != MOCHA_RESULT_SUCCESS) return;
    patches_restore(NULL, 0);
    Mocha_DeInitLibrary();
}

bool patches_apply(char *err, size_t errlen) {
    if (g_active) return true;
    uint32_t orig[PATCH_COUNT];
    for (int i = 0; i < PATCH_COUNT; i++) {
        MochaUtilsStatus s = Mocha_IOSUKernelRead32(PATCH_ADDRS[i], &orig[i]);
        if (s != MOCHA_RESULT_SUCCESS) {
            snprintf(err, errlen, "reading %08X: %s", (unsigned)PATCH_ADDRS[i], Mocha_GetStatusStr(s));
            return false;
        }
    }
    char text[256];
    int n = patches_marker_format(orig, text, sizeof(text));
    if (n < 0 || !file_write_atomic(PATCHED_PATH, text, (size_t)n)) {
        snprintf(err, errlen, "cannot write install/.retrobox/patched");
        return false;
    }
    memcpy(g_orig, orig, sizeof(orig));
    /* Active from before the first write: a half-applied set is restored
     * the same way as a full one (writing an original over itself is
     * harmless). */
    g_active = true;
    if (!g_atexit_set) {
        atexit(restore_at_exit);
        g_atexit_set = true;
    }
    if (!write_all(PATCH_VALUES, err, errlen)) {
        char ignored[96];
        patches_restore(ignored, sizeof(ignored));
        return false;
    }
    WHBLogPrintf("retriobox: signature patches on");
    return true;
}

bool patches_active(void) { return g_active; }

bool patches_restore(char *err, size_t errlen) {
    if (!g_active) return true;
    if (!write_all(g_orig, err, errlen) || !verify_all(g_orig, err, errlen)) {
        WHBLogPrintf("retriobox: restoring the patches failed: %s", err ? err : "");
        return false; /* still active: the atexit handler tries again */
    }
    g_active = false;
    delete_marker();
    WHBLogPrintf("retriobox: signature patches off");
    return true;
}

PatchLeftover patches_restore_leftover(char *err, size_t errlen) {
    if (!file_exists(PATCHED_PATH)) return LEFTOVER_NONE;
    WHBLogPrintf("retriobox: an earlier run left the patched marker");
    char *text = file_read_text(PATCHED_PATH, 1024);
    uint32_t orig[PATCH_COUNT];
    bool parsed = text != NULL && patches_marker_parse(text, orig);
    free(text);
    if (!parsed) {
        snprintf(err, errlen,
                 "install/.retrobox/patched is unreadable: power-cycle the Wii U, then delete it");
        return LEFTOVER_STUCK;
    }
    MochaUtilsStatus ms = Mocha_InitLibrary();
    if (ms != MOCHA_RESULT_SUCCESS) {
        snprintf(err, errlen, "patches left on by an earlier run; libmocha: %s", Mocha_GetStatusStr(ms));
        return LEFTOVER_STUCK;
    }
    char why[96];
    bool ok = write_all(orig, why, sizeof(why)) && verify_all(orig, why, sizeof(why));
    Mocha_DeInitLibrary();
    if (!ok) {
        snprintf(err, errlen, "patches left on by an earlier run could not be undone: %s", why);
        return LEFTOVER_STUCK;
    }
    delete_marker();
    WHBLogPrintf("retriobox: patches left by an earlier run restored");
    return LEFTOVER_RESTORED;
}
