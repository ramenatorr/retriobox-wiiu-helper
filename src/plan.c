#include "plan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command.h"

#define LOW(t) ((uint32_t)((t) & 0xFFFFFFFFu))
#define HIGH(t) ((uint32_t)((t) >> 32))

size_t plan_install(const char **names, size_t n, Result *out, size_t max) {
    if (n == 0 || max == 0) return 0;
    const char **ordered = malloc(n * sizeof(*ordered));
    if (ordered == NULL) return 0;
    size_t m = order_install_dirs_ex(names, n, ordered, true);
    if (m > max) m = max;
    for (size_t i = 0; i < m; i++) {
        Result *r = &out[i];
        memset(r, 0, sizeof(*r));
        snprintf(r->st.dir, sizeof(r->st.dir), "%s", ordered[i]);
        DirKind k = install_dir_classify(ordered[i], NULL, &r->st.title, &r->part);
        if (k == DIR_OK) {
            r->pending = true;
            continue;
        }
        r->st.result = RESULT_FAILED;
        snprintf(r->st.error, sizeof(r->st.error),
                 "mislabelled folder: a %s needs a title ID starting %08X, this one starts %08X",
                 part_name(r->part), (unsigned)part_high(r->part), (unsigned)HIGH(r->st.title));
    }
    free(ordered);
    return m;
}

void mark_skips(Result *r, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (r[i].pending || r[i].part != PART_BASE || r[i].st.result != RESULT_FAILED) continue;
        char base[17];
        title_id_format(r[i].st.title, base);
        for (size_t j = 0; j < n; j++) {
            if (!r[j].pending || r[j].part == PART_BASE) continue;
            if (LOW(r[j].st.title) != LOW(r[i].st.title)) continue;
            r[j].pending = false;
            r[j].st.result = RESULT_SKIPPED;
            r[j].st.code = 0;
            snprintf(r[j].st.error, sizeof(r[j].st.error), "skipped: its base %s failed", base);
        }
    }
}

bool launch_check(uint64_t tid, char *err, size_t errlen) {
    if (HIGH(tid) == TID_HIGH_BASE) return true;
    char hex[17];
    title_id_format(tid, hex);
    snprintf(err, errlen, "not a game title ID: %s", hex);
    return false;
}

size_t uninstall_order(const uint64_t *ids, size_t n, size_t *idx, bool *dup) {
    for (size_t i = 0; i < n; i++) {
        dup[i] = false;
        for (size_t j = 0; j < i; j++)
            if (ids[j] == ids[i]) {
                dup[i] = true;
                break;
            }
    }
    size_t m = 0;
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 0; i < n; i++) {
            if (dup[i]) continue;
            bool base = HIGH(ids[i]) == TID_HIGH_BASE;
            if ((pass == 0) != base) idx[m++] = i;
        }
    return m;
}
