/* The install plan, the skip rule, the launch guard and the uninstall order.
 * No Wii U headers: this builds and is tested on the host. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "order.h"
#include "status.h"

/* One folder of an install (or one title of an uninstall). `st` is what goes
 * into status.json once `pending` is false; a pending one is not reported. */
typedef struct {
    StatusTitle st;
    Part part;
    bool pending; /* not tried yet */
} Result;

/* The folders of sd:/install/ as an install plan, in install order (number,
 * then base < update < dlc, then name), at most `max`. A well-named folder
 * comes back pending. A folder whose name matches the pattern but whose
 * title ID's high half is not its part's (install_dir_classify →
 * DIR_MISLABELLED) comes back failed with an error naming the part and the
 * high half it needs. Other names are left out. Returns the count. */
size_t plan_install(const char **names, size_t n, Result *out, size_t max);

/* For every base in `r` that failed, each still-pending update or DLC of
 * the same game (same low half of the title ID) becomes skipped, its error
 * naming the base. Finished titles are never rewritten. */
void mark_skips(Result *r, size_t n);

/* launch: only a game's base title ID (high half 00050000). Otherwise false
 * and `err` = "not a game title ID: <id>". */
bool launch_check(uint64_t tid, char *err, size_t errlen);

/* uninstall: the order to remove the listed IDs in. Updates and DLC first
 * (in listed order), then bases (in listed order). A repeated ID is left out
 * of `idx` and flagged in `dup[i]` (for its position i in `ids`). Returns how
 * many indices it wrote. `idx` and `dup` have room for `n`. */
size_t uninstall_order(const uint64_t *ids, size_t n, size_t *idx, bool *dup);
