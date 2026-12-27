#include "command.h"

#include <stdio.h>
#include <string.h>

#include "vendor/cJSON.h"

static const char *const OP_NAMES[] = {
    [OP_DRYRUN] = "dryrun",
    [OP_LIST] = "list",
    [OP_INSTALL] = "install",
    [OP_UNINSTALL] = "uninstall",
    [OP_LAUNCH] = "launch",
    [OP_MENU] = "menu",
    [OP_SHUTDOWN] = "shutdown",
};
#define N_OPS (sizeof(OP_NAMES) / sizeof(OP_NAMES[0]))

const char *op_name(Op op) {
    if ((size_t)op < N_OPS) return OP_NAMES[op];
    return "";
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool title_id_parse(const char *s, uint64_t *out) {
    if (s == NULL || strlen(s) != 16) return false;
    uint64_t v = 0;
    for (int i = 0; i < 16; i++) {
        int d = hex_digit(s[i]);
        if (d < 0) return false;
        v = (v << 4) | (uint64_t)d;
    }
    *out = v;
    return true;
}

void title_id_format(uint64_t tid, char out[17]) {
    static const char HEX[] = "0123456789ABCDEF";
    for (int i = 15; i >= 0; i--) {
        out[i] = HEX[tid & 0xF];
        tid >>= 4;
    }
    out[16] = '\0';
}

static bool fail(char *err, size_t errlen, const char *msg, const char *arg) {
    if (err != NULL && errlen > 0) {
        if (arg != NULL)
            snprintf(err, errlen, "%s: %.80s", msg, arg);
        else
            snprintf(err, errlen, "%s", msg);
    }
    return false;
}

bool command_parse(const char *json, Command *out, char *err, size_t errlen) {
    out->id[0] = '\0';
    out->op = OP_MENU;
    out->n_titles = 0;
    out->report[0] = '\0';
    out->stop_port = COMMAND_STOP_PORT_DEFAULT;
    if (err != NULL && errlen > 0) err[0] = '\0';

    if (json == NULL) return fail(err, errlen, "no command", NULL);
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) return fail(err, errlen, "command is not valid JSON", NULL);
    bool ok = false;

    if (!cJSON_IsObject(root)) {
        fail(err, errlen, "command is not a JSON object", NULL);
        goto done;
    }

    const cJSON *id = cJSON_GetObjectItemCaseSensitive(root, "id");
    if (!cJSON_IsString(id) || id->valuestring == NULL || id->valuestring[0] == '\0') {
        fail(err, errlen, "command has no id", NULL);
        goto done;
    }
    if (strlen(id->valuestring) >= COMMAND_ID_MAX) {
        fail(err, errlen, "command id is too long", NULL);
        goto done;
    }
    snprintf(out->id, sizeof(out->id), "%s", id->valuestring);

    const cJSON *op = cJSON_GetObjectItemCaseSensitive(root, "op");
    if (!cJSON_IsString(op) || op->valuestring == NULL) {
        fail(err, errlen, "command has no op", NULL);
        goto done;
    }
    size_t k = 0;
    while (k < N_OPS && strcmp(op->valuestring, OP_NAMES[k]) != 0) k++;
    if (k == N_OPS) {
        fail(err, errlen, "unknown op", op->valuestring);
        goto done;
    }
    out->op = (Op)k;

    const cJSON *titles = cJSON_GetObjectItemCaseSensitive(root, "titles");
    if (titles != NULL && !cJSON_IsNull(titles)) {
        if (!cJSON_IsArray(titles)) {
            fail(err, errlen, "titles is not a list", NULL);
            goto done;
        }
        const cJSON *t;
        cJSON_ArrayForEach(t, titles) {
            if (!cJSON_IsString(t) || t->valuestring == NULL) {
                fail(err, errlen, "a title is not a string", NULL);
                goto done;
            }
            if (out->n_titles >= COMMAND_MAX_TITLES) {
                fail(err, errlen, "too many titles", NULL);
                goto done;
            }
            uint64_t tid;
            if (!title_id_parse(t->valuestring, &tid)) {
                fail(err, errlen, "title is not 16 uppercase hex digits", t->valuestring);
                goto done;
            }
            out->titles[out->n_titles++] = tid;
        }
    }

    const cJSON *report = cJSON_GetObjectItemCaseSensitive(root, "report");
    if (report != NULL && !cJSON_IsNull(report)) {
        if (!cJSON_IsString(report) || report->valuestring == NULL) {
            fail(err, errlen, "report is not a string", NULL);
            goto done;
        }
        if (strlen(report->valuestring) >= COMMAND_REPORT_MAX) {
            fail(err, errlen, "report is too long", NULL);
            goto done;
        }
        snprintf(out->report, sizeof(out->report), "%s", report->valuestring);
    }

    const cJSON *stop_port = cJSON_GetObjectItemCaseSensitive(root, "stop_port");
    if (stop_port != NULL && !cJSON_IsNull(stop_port)) {
        if (!cJSON_IsNumber(stop_port)) {
            fail(err, errlen, "stop_port is not a number", NULL);
            goto done;
        }
        double v = stop_port->valuedouble;
        if (!(v >= 1 && v <= 65535) || v != (double)(int)v) {
            fail(err, errlen, "stop_port out of range", NULL);
            goto done;
        }
        out->stop_port = (uint16_t)v;
    }

    if ((out->op == OP_LAUNCH || out->op == OP_UNINSTALL) && out->n_titles == 0) {
        fail(err, errlen, "this op needs a title", op_name(out->op));
        goto done;
    }
    ok = true;

done:
    cJSON_Delete(root);
    return ok;
}
