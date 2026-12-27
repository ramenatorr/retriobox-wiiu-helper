#include "status.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vendor/cJSON.h"

static const char *const STATE_NAMES[] = {"running", "done", "failed"};
static const char *const RESULT_NAMES[] = {"ok", "failed", "skipped", "missing", "would_install"};

void status_init(Status *s, const char *id, const char *op) {
    memset(s, 0, sizeof(*s));
    snprintf(s->id, sizeof(s->id), "%s", id ? id : "");
    snprintf(s->op, sizeof(s->op), "%s", op ? op : "");
    s->state = STATE_RUNNING;
}

static cJSON *tid_string(uint64_t tid) {
    char hex[17];
    title_id_format(tid, hex);
    return cJSON_CreateString(hex);
}

/* cJSON numbers are doubles: exact up to 2^53, plenty for bytes and codes. */
static cJSON *build(const Status *s, bool trimmed) {
    cJSON *o = cJSON_CreateObject();
    if (o == NULL) return NULL;
    cJSON_AddStringToObject(o, "id", s->id);
    cJSON_AddStringToObject(o, "op", s->op);
    cJSON_AddStringToObject(o, "state", STATE_NAMES[s->state]);
    cJSON_AddStringToObject(o, "error", s->error);
    cJSON_AddStringToObject(o, "app", STATUS_APP);

    cJSON *ts = cJSON_AddArrayToObject(o, "titles");
    for (size_t i = 0; ts != NULL && i < s->n_titles; i++) {
        const StatusTitle *t = &s->titles[i];
        cJSON *e = cJSON_CreateObject();
        if (e == NULL) goto oom;
        cJSON_AddItemToObject(e, "title", tid_string(t->title));
        cJSON_AddStringToObject(e, "dir", t->dir);
        cJSON_AddStringToObject(e, "result", RESULT_NAMES[t->result]);
        cJSON_AddNumberToObject(e, "code", (double)t->code);
        cJSON_AddNumberToObject(e, "version", (double)t->version);
        cJSON_AddStringToObject(e, "error", t->error);
        cJSON_AddItemToArray(ts, e);
    }

    if (s->has_progress) {
        cJSON *p = cJSON_AddObjectToObject(o, "progress");
        if (p == NULL) goto oom;
        cJSON_AddStringToObject(p, "dir", s->progress_dir);
        cJSON_AddNumberToObject(p, "done", (double)s->progress_done);
        cJSON_AddNumberToObject(p, "total", (double)s->progress_total);
    } else {
        cJSON_AddNullToObject(o, "progress");
    }

    if (s->has_installed && !trimmed) {
        cJSON *in = cJSON_AddArrayToObject(o, "installed");
        for (size_t i = 0; in != NULL && i < s->n_installed; i++) {
            cJSON *e = cJSON_CreateObject();
            if (e == NULL) goto oom;
            cJSON_AddItemToObject(e, "title", tid_string(s->installed[i].title));
            cJSON_AddNumberToObject(e, "version", (double)s->installed[i].version);
            cJSON_AddItemToArray(in, e);
        }
    } else {
        cJSON_AddNullToObject(o, "installed");
    }

    if (s->has_usb_free)
        cJSON_AddNumberToObject(o, "usb_free", (double)s->usb_free);
    else
        cJSON_AddNullToObject(o, "usb_free");
    if (s->has_sd_free)
        cJSON_AddNumberToObject(o, "sd_free", (double)s->sd_free);
    else
        cJSON_AddNullToObject(o, "sd_free");
    if (trimmed) cJSON_AddTrueToObject(o, "file");
    return o;

oom:
    cJSON_Delete(o);
    return NULL;
}

static int to_json(const Status *s, bool trimmed, char *buf, size_t len) {
    cJSON *o = build(s, trimmed);
    if (o == NULL) return -1;
    char *text = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (text == NULL) return -1;
    size_t n = strlen(text);
    int rc = -1;
    if (n + 1 <= len) {
        memcpy(buf, text, n + 1);
        rc = (int)n;
    }
    free(text);
    return rc;
}

int status_to_json(const Status *s, char *buf, size_t len) { return to_json(s, false, buf, len); }

int status_to_json_trimmed(const Status *s, char *buf, size_t len) { return to_json(s, true, buf, len); }

void status_fail(Status *s, const char *fmt, ...) {
    s->state = STATE_FAILED;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->error, sizeof(s->error), fmt, ap);
    va_end(ap);
}

void status_note(Status *s, const char *note) {
    size_t used = strlen(s->error);
    if (used == 0) {
        snprintf(s->error, sizeof(s->error), "%s", note);
        return;
    }
    if (used + 2 >= sizeof(s->error)) return;
    snprintf(s->error + used, sizeof(s->error) - used, "; %s", note);
}

bool status_json_is_final(const char *json) {
    if (json == NULL) return false;
    cJSON *o = cJSON_Parse(json);
    if (o == NULL) return false;
    const cJSON *st = cJSON_GetObjectItemCaseSensitive(o, "state");
    bool final = cJSON_IsObject(o) && cJSON_IsString(st) &&
                 (strcmp(st->valuestring, "done") == 0 || strcmp(st->valuestring, "failed") == 0);
    cJSON_Delete(o);
    return final;
}
