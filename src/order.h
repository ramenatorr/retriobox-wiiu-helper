/* Which folders in sd:/install/ the app installs, and in what order.
 * No Wii U headers: this builds and is tested on the host. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { PART_BASE = 0, PART_UPDATE = 1, PART_DLC = 2 } Part;

/* High 32 bits of the title ID per part. */
#define TID_HIGH_BASE 0x00050000u
#define TID_HIGH_UPDATE 0x0005000Eu
#define TID_HIGH_DLC 0x0005000Cu

typedef enum {
    DIR_OTHER,       /* not the brain's pattern: ignored */
    DIR_OK,          /* the pattern, and the high half matches the part */
    DIR_MISLABELLED, /* the pattern, but the high half is another part's */
} DirKind;

/* The name against ^\d{3}-[0-9A-F]{16}-(base|update|dlc)$ and the part's
 * high half. The out-pointers (any may be NULL) are set for DIR_OK and
 * DIR_MISLABELLED. */
DirKind install_dir_classify(const char *name, unsigned *seq, uint64_t *tid, Part *part);

/* The high half a part's title ID needs. */
uint32_t part_high(Part part);

/* "base", "update", "dlc". */
const char *part_name(Part part);

/* A folder name the brain makes: ^\d{3}-[0-9A-F]{16}-(base|update|dlc)$,
 * and the title ID's high half must match the part. Any out-pointer may be
 * NULL. */
bool install_dir_parse(const char *name, unsigned *seq, uint64_t *tid, Part *part);

/* Copies the names that install_dir_parse accepts into `out` (room for `n`),
 * sorted by the numeric prefix, then base < update < dlc, then name. Returns
 * how many it copied. Everything else (.part folders, .retrobox, other names)
 * is left out. */
size_t order_install_dirs(const char **names, size_t n, const char **out);

/* As order_install_dirs; with `with_mislabelled` the DIR_MISLABELLED names
 * are kept too, sorted the same way. */
size_t order_install_dirs_ex(const char **names, size_t n, const char **out, bool with_mislabelled);

/* Reads a title.tmd: the title ID (big-endian u64 at 0x18C) and the title
 * version (big-endian u16 at 0x1DC). False if `len` is too short. */
bool tmd_read(const uint8_t *buf, size_t len, uint64_t *tid, uint16_t *version);
