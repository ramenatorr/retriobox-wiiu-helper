#include <stdio.h>
#include <string.h>

#include "patches.h"

const uint32_t PATCH_ADDRS[PATCH_COUNT] = {
    0x05054D6C, 0x05054D70, /* cached cert check */
    0x05052A90, 0x05052A94, /* cert verification */
    0x05052C44, 0x05052C48, /* IOSC_VerifyPubkeySign */
};

#define MOV_R0_0 0xE3A00000u
#define BX_LR 0xE12FFF1Eu
const uint32_t PATCH_VALUES[PATCH_COUNT] = {MOV_R0_0, BX_LR, MOV_R0_0, BX_LR, MOV_R0_0, BX_LR};

/* Older spelling, kept so a marker left by an earlier build still parses. */
#define MARKER_HEADER "retrobox-wiiu patched: address original\n"

int patches_marker_format(const uint32_t orig[PATCH_COUNT], char *buf, size_t len) {
    size_t used = 0;
    int w = snprintf(buf, len, "%s", MARKER_HEADER);
    if (w < 0 || (size_t)w >= len) return -1;
    used = (size_t)w;
    for (int i = 0; i < PATCH_COUNT; i++) {
        w = snprintf(buf + used, len - used, "%08X %08X\n", (unsigned)PATCH_ADDRS[i], (unsigned)orig[i]);
        if (w < 0 || (size_t)w >= len - used) return -1;
        used += (size_t)w;
    }
    return (int)used;
}

static bool hex8(const char *s, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 8; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            return false;
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return true;
}

bool patches_marker_parse(const char *text, uint32_t orig[PATCH_COUNT]) {
    if (text == NULL) return false;
    size_t hl = strlen(MARKER_HEADER);
    if (strncmp(text, MARKER_HEADER, hl) != 0) return false;
    const char *p = text + hl;
    uint32_t got[PATCH_COUNT];
    for (int i = 0; i < PATCH_COUNT; i++) {
        /* "AAAAAAAA VVVVVVVV\n" */
        if (strlen(p) < 18) return false;
        uint32_t addr;
        if (!hex8(p, &addr) || addr != PATCH_ADDRS[i]) return false;
        if (p[8] != ' ' || !hex8(p + 9, &got[i]) || p[17] != '\n') return false;
        p += 18;
    }
    if (*p != '\0') return false;
    memcpy(orig, got, sizeof(got));
    return true;
}
