#include "order.h"

#include <stdlib.h>
#include <string.h>

#include "command.h"

static const char *const PART_NAMES[] = {"base", "update", "dlc"};
static const uint32_t PART_HIGH[] = {TID_HIGH_BASE, TID_HIGH_UPDATE, TID_HIGH_DLC};

uint32_t part_high(Part part) { return PART_HIGH[part]; }

const char *part_name(Part part) { return PART_NAMES[part]; }

DirKind install_dir_classify(const char *name, unsigned *seq, uint64_t *tid, Part *part) {
    if (name == NULL) return DIR_OTHER;
    /* "NNN-" + 16 hex + "-" + part */
    size_t len = strlen(name);
    if (len < 4 + 16 + 1 + 3) return DIR_OTHER;
    for (int i = 0; i < 3; i++)
        if (name[i] < '0' || name[i] > '9') return DIR_OTHER;
    if (name[3] != '-' || name[20] != '-') return DIR_OTHER;

    char hex[17];
    memcpy(hex, name + 4, 16);
    hex[16] = '\0';
    uint64_t t;
    if (!title_id_parse(hex, &t)) return DIR_OTHER;

    const char *p = name + 21;
    int k = 0;
    while (k < 3 && strcmp(p, PART_NAMES[k]) != 0) k++;
    if (k == 3) return DIR_OTHER;

    if (seq) *seq = (unsigned)((name[0] - '0') * 100 + (name[1] - '0') * 10 + (name[2] - '0'));
    if (tid) *tid = t;
    if (part) *part = (Part)k;
    return (uint32_t)(t >> 32) == PART_HIGH[k] ? DIR_OK : DIR_MISLABELLED;
}

bool install_dir_parse(const char *name, unsigned *seq, uint64_t *tid, Part *part) {
    unsigned s;
    uint64_t t;
    Part p;
    if (install_dir_classify(name, &s, &t, &p) != DIR_OK) return false;
    if (seq) *seq = s;
    if (tid) *tid = t;
    if (part) *part = p;
    return true;
}

typedef struct {
    const char *name;
    unsigned seq;
    Part part;
} Entry;

static int entry_cmp(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if (x->seq != y->seq) return x->seq < y->seq ? -1 : 1;
    if (x->part != y->part) return x->part < y->part ? -1 : 1;
    return strcmp(x->name, y->name);
}

size_t order_install_dirs(const char **names, size_t n, const char **out) {
    return order_install_dirs_ex(names, n, out, false);
}

size_t order_install_dirs_ex(const char **names, size_t n, const char **out, bool with_mislabelled) {
    if (n == 0) return 0;
    Entry *e = malloc(n * sizeof(*e));
    if (e == NULL) return 0;
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned seq;
        Part part;
        DirKind k = install_dir_classify(names[i], &seq, NULL, &part);
        if (k == DIR_OK || (with_mislabelled && k == DIR_MISLABELLED)) {
            e[m].name = names[i];
            e[m].seq = seq;
            e[m].part = part;
            m++;
        }
    }
    qsort(e, m, sizeof(*e), entry_cmp);
    for (size_t i = 0; i < m; i++) out[i] = e[i].name;
    free(e);
    return m;
}

bool tmd_read(const uint8_t *buf, size_t len, uint64_t *tid, uint16_t *version) {
    if (buf == NULL || len < 0x1DE) return false;
    uint64_t t = 0;
    for (int i = 0; i < 8; i++) t = (t << 8) | buf[0x18C + i];
    if (tid) *tid = t;
    if (version) *version = (uint16_t)((buf[0x1DC] << 8) | buf[0x1DD]);
    return true;
}
