/* Host tests for the parts of the helper app that touch no Wii U API:
 * the command parser, the install-folder order and plan, the skip rule, the
 * launch guard, the uninstall order, the TMD reader, the patch marker and the
 * status writer/reader. Plain asserts; main returns non-zero on any failure. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/command.h"
#include "../src/order.h"
#include "../src/patches.h"
#include "../src/plan.h"
#include "../src/status.h"
#include "../src/vendor/cJSON.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        checks++;                                                            \
        if (!(cond)) {                                                       \
            failures++;                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
        }                                                                    \
    } while (0)

static bool parse(const char *json, Command *c, char *err) {
    memset(c, 0xAB, sizeof(*c));
    err[0] = '\0';
    return command_parse(json, c, err, 256);
}

/* ---- command_parse ---------------------------------------------------- */

static void test_command_accepts_each_op(void) {
    static const struct { const char *name; Op op; } ops[] = {
        {"dryrun", OP_DRYRUN},   {"list", OP_LIST},     {"install", OP_INSTALL},
        {"menu", OP_MENU},       {"shutdown", OP_SHUTDOWN},
    };
    Command c;
    char err[256];
    char json[256];
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
        snprintf(json, sizeof(json), "{\"id\": \"job-%zu\", \"op\": \"%s\", \"titles\": []}", i,
                 ops[i].name);
        CHECK(parse(json, &c, err));
        CHECK(c.op == ops[i].op);
        CHECK(c.n_titles == 0);
        CHECK(strcmp(op_name(c.op), ops[i].name) == 0);
        char want[32];
        snprintf(want, sizeof(want), "job-%zu", i);
        CHECK(strcmp(c.id, want) == 0);
    }

    CHECK(parse("{\"id\": \"L1\", \"op\": \"launch\", \"titles\": [\"0005000010180600\"]}", &c, err));
    CHECK(c.op == OP_LAUNCH);
    CHECK(c.n_titles == 1);
    CHECK(c.titles[0] == 0x0005000010180600ULL);
    CHECK(strcmp(op_name(c.op), "launch") == 0);

    CHECK(parse("{\"id\": \"U1\", \"op\": \"uninstall\", \"titles\": "
                "[\"0005000010180600\", \"0005000E10180600\", \"0005000C10180600\"]}",
                &c, err));
    CHECK(c.op == OP_UNINSTALL);
    CHECK(c.n_titles == 3);
    CHECK(c.titles[0] == 0x0005000010180600ULL);
    CHECK(c.titles[1] == 0x0005000E10180600ULL);
    CHECK(c.titles[2] == 0x0005000C10180600ULL);
    CHECK(strcmp(op_name(c.op), "uninstall") == 0);

    /* titles may be left out for ops that take none */
    CHECK(parse("{\"id\": \"x\", \"op\": \"list\"}", &c, err));
    CHECK(c.n_titles == 0);
}

static void test_command_rejects_a_missing_id(void) {
    Command c;
    char err[256];
    CHECK(!parse("{\"op\": \"list\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "id") != NULL);
    CHECK(!parse("{\"id\": \"\", \"op\": \"list\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "id") != NULL);
    CHECK(!parse("{\"id\": 7, \"op\": \"list\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "id") != NULL);
}

static void test_command_rejects_an_unknown_op(void) {
    Command c;
    char err[256];
    CHECK(!parse("{\"id\": \"a\", \"op\": \"format\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "format") != NULL);
    /* the id is still known, so the status can name the job */
    CHECK(strcmp(c.id, "a") == 0);
    CHECK(!parse("{\"id\": \"a\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "op") != NULL);
}

static void test_command_rejects_a_launch_with_no_title(void) {
    Command c;
    char err[256];
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "launch") != NULL);
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\"}", &c, err));
    CHECK(strstr(err, "launch") != NULL);
    CHECK(!parse("{\"id\": \"a\", \"op\": \"uninstall\", \"titles\": []}", &c, err));
    CHECK(strstr(err, "uninstall") != NULL);
}

static void test_command_rejects_a_title_that_is_not_16_hex(void) {
    Command c;
    char err[256];
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": [\"000500001018060\"]}", &c, err));
    CHECK(strstr(err, "000500001018060") != NULL);
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": [\"00050000101806000\"]}", &c, err));
    CHECK(strstr(err, "00050000101806000") != NULL);
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": [\"000500001018060G\"]}", &c, err));
    CHECK(strstr(err, "000500001018060G") != NULL);
    /* lowercase is refused, naming the title */
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": [\"000500001014b700\"]}", &c, err));
    CHECK(strstr(err, "000500001014b700") != NULL);
    /* a non-string entry */
    CHECK(!parse("{\"id\": \"a\", \"op\": \"uninstall\", \"titles\": [5]}", &c, err));
    CHECK(strstr(err, "title") != NULL);
    /* titles that is not an array */
    CHECK(!parse("{\"id\": \"a\", \"op\": \"launch\", \"titles\": \"0005000010180600\"}", &c, err));
    CHECK(strstr(err, "titles") != NULL);
}

static void test_command_rejects_bad_json(void) {
    Command c;
    char err[256];
    CHECK(!parse("", &c, err));
    CHECK(err[0] != '\0');
    CHECK(c.id[0] == '\0');
    CHECK(!parse("{\"id\": \"a\", \"op\": ", &c, err));
    CHECK(err[0] != '\0');
    CHECK(!parse("[1, 2]", &c, err));
    CHECK(err[0] != '\0');
    CHECK(!parse(NULL, &c, err));
    CHECK(err[0] != '\0');
}

static void test_command_reads_report_and_stop_port(void) {
    Command c;
    char err[256];
    CHECK(parse("{\"id\": \"r1\", \"op\": \"list\", \"report\": \"192.0.2.20:4406\", \"stop_port\": 4407}", &c,
                err));
    CHECK(strcmp(c.report, "192.0.2.20:4406") == 0);
    CHECK(c.stop_port == 4407);
    CHECK(parse("{\"id\": \"r2\", \"op\": \"install\", \"report\": \"10.0.0.5:5000\", \"stop_port\": 5001}", &c,
                err));
    CHECK(strcmp(c.report, "10.0.0.5:5000") == 0);
    CHECK(c.stop_port == 5001);

    /* without them: nothing is reported, the stop port is 4407 */
    CHECK(parse("{\"id\": \"r3\", \"op\": \"list\"}", &c, err));
    CHECK(c.report[0] == '\0');
    CHECK(c.stop_port == 4407);
    CHECK(parse("{\"id\": \"r4\", \"op\": \"list\", \"report\": null, \"stop_port\": null}", &c, err));
    CHECK(c.report[0] == '\0');
    CHECK(c.stop_port == 4407);

    /* 63 characters is the most `report` may hold */
    char json[256];
    char addr[80];
    memset(addr, '1', 63);
    addr[63] = '\0';
    snprintf(json, sizeof(json), "{\"id\": \"r5\", \"op\": \"list\", \"report\": \"%s\"}", addr);
    CHECK(parse(json, &c, err));
    CHECK(strcmp(c.report, addr) == 0);
}

static void test_command_rejects_a_bad_report_or_stop_port(void) {
    Command c;
    char err[256];
    CHECK(!parse("{\"id\": \"r\", \"op\": \"list\", \"stop_port\": 70000}", &c, err));
    CHECK(strstr(err, "stop_port out of range") != NULL);
    CHECK(strcmp(c.id, "r") == 0);
    CHECK(!parse("{\"id\": \"r\", \"op\": \"list\", \"stop_port\": 0}", &c, err));
    CHECK(strstr(err, "stop_port out of range") != NULL);
    CHECK(!parse("{\"id\": \"r\", \"op\": \"list\", \"stop_port\": 4407.5}", &c, err));
    CHECK(strstr(err, "stop_port out of range") != NULL);
    CHECK(!parse("{\"id\": \"r\", \"op\": \"list\", \"stop_port\": \"4407\"}", &c, err));
    CHECK(strstr(err, "stop_port") != NULL);

    CHECK(!parse("{\"id\": \"r\", \"op\": \"list\", \"report\": 4406}", &c, err));
    CHECK(strstr(err, "report") != NULL);
    char json[256];
    char addr[80];
    memset(addr, '1', 64);
    addr[64] = '\0';
    snprintf(json, sizeof(json), "{\"id\": \"r\", \"op\": \"list\", \"report\": \"%s\"}", addr);
    CHECK(!parse(json, &c, err));
    CHECK(strstr(err, "report is too long") != NULL);
}

static void test_title_id_format(void) {
    char s[17];
    title_id_format(0x0005000E10180600ULL, s);
    CHECK(strcmp(s, "0005000E10180600") == 0);
    uint64_t t = 0;
    CHECK(title_id_parse("000500001014B700", &t));
    CHECK(t == 0x000500001014B700ULL);
    CHECK(!title_id_parse("000500001014b700", &t));
}

/* ---- order_install_dirs ----------------------------------------------- */

static void test_order_filters_and_sorts(void) {
    const char *names[] = {
        "002-000500001014B700-base",   "001-0005000E10180600-update",
        ".retrobox",                   "001-0005000010180600-base",
        "003-0005000010180600-base.part", "notes",
    };
    const char *out[6] = {0};
    size_t n = order_install_dirs(names, 6, out);
    CHECK(n == 3);
    CHECK(n >= 1 && strcmp(out[0], "001-0005000010180600-base") == 0);
    CHECK(n >= 2 && strcmp(out[1], "001-0005000E10180600-update") == 0);
    CHECK(n >= 3 && strcmp(out[2], "002-000500001014B700-base") == 0);
}

static void test_order_base_update_dlc_within_a_prefix(void) {
    const char *names[] = {
        "010-0005000C10180600-dlc",
        "010-0005000E10180600-update",
        "010-0005000010180600-base",
        "009-000500001014B700-base",
    };
    const char *out[4] = {0};
    size_t n = order_install_dirs(names, 4, out);
    CHECK(n == 4);
    CHECK(n == 4 && strcmp(out[0], "009-000500001014B700-base") == 0);
    CHECK(n == 4 && strcmp(out[1], "010-0005000010180600-base") == 0);
    CHECK(n == 4 && strcmp(out[2], "010-0005000E10180600-update") == 0);
    CHECK(n == 4 && strcmp(out[3], "010-0005000C10180600-dlc") == 0);
}

static void test_order_ignores_names_that_do_not_match(void) {
    const char *names[] = {
        "1-0005000010180600-base",          /* prefix not 3 digits */
        "0001-0005000010180600-base",       /* prefix 4 digits */
        "001-000500001018060-base",         /* 15 hex */
        "001-0005000010180600-Base",        /* case of the part */
        "001-000500001018060a-base",        /* lowercase hex */
        "001-0005000010180600-base ",       /* trailing space */
        "001-0005000010180600-demo",        /* unknown part */
        "001-0005000010180600",             /* no part */
        "001-0005000E10180600-base",        /* high half says update */
        "001-0005000010180600-dlc",         /* high half says base */
        "CaptainToad-1-base",
        "",
    };
    const char *out[12] = {0};
    CHECK(order_install_dirs(names, 12, out) == 0);
}

/* ---- tmd_read ---------------------------------------------------------- */

static void test_tmd_read(void) {
    uint8_t tmd[0x200];
    memset(tmd, 0, sizeof(tmd));
    const uint8_t tid[8] = {0x00, 0x05, 0x00, 0x0E, 0x10, 0x18, 0x06, 0x00};
    memcpy(tmd + 0x18C, tid, 8);
    tmd[0x1DC] = 0x00;
    tmd[0x1DD] = 0x50; /* v80 */
    uint64_t t = 0;
    uint16_t v = 0;
    CHECK(tmd_read(tmd, sizeof(tmd), &t, &v));
    CHECK(t == 0x0005000E10180600ULL);
    CHECK(v == 80);
    CHECK(!tmd_read(tmd, 0x1DD, &t, &v));
}

/* ---- status_to_json --------------------------------------------------- */

static cJSON *field(cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }

static void test_status_round_trips(void) {
    StatusTitle titles[2] = {
        {.title = 0x0005000010180600ULL, .result = RESULT_OK, .code = 0, .version = 0},
        {.title = 0x0005000E10180600ULL, .result = RESULT_FAILED, .code = -265246, .version = 80},
    };
    snprintf(titles[0].dir, sizeof(titles[0].dir), "001-0005000010180600-base");
    snprintf(titles[1].dir, sizeof(titles[1].dir), "001-0005000E10180600-update");
    snprintf(titles[1].error, sizeof(titles[1].error), "install failed (0xFFFBF3E2)");
    StatusInstalled installed[2] = {
        {.title = 0x000500001014B700ULL, .version = 0},
        {.title = 0x0005000E1014B700ULL, .version = 32},
    };

    Status s;
    status_init(&s, "job-42", "install");
    s.state = STATE_FAILED;
    snprintf(s.error, sizeof(s.error), "%s", "a \"quoted\" error");
    s.titles = titles;
    s.n_titles = 2;
    s.has_progress = true;
    snprintf(s.progress_dir, sizeof(s.progress_dir), "001-0005000E10180600-update");
    s.progress_done = 123456789012ULL;
    s.progress_total = 234567890123ULL;
    s.has_installed = true;
    s.installed = installed;
    s.n_installed = 2;
    s.has_usb_free = true;
    s.usb_free = 400000000000ULL;
    s.has_sd_free = true;
    s.sd_free = 26000000000ULL;

    char buf[4096];
    int n = status_to_json(&s, buf, sizeof(buf));
    CHECK(n > 0);
    CHECK(n > 0 && (size_t)n == strlen(buf));
    cJSON *j = cJSON_Parse(buf);
    CHECK(j != NULL);
    if (j == NULL) return;

    CHECK(cJSON_IsString(field(j, "id")) && strcmp(field(j, "id")->valuestring, "job-42") == 0);
    CHECK(cJSON_IsString(field(j, "op")) && strcmp(field(j, "op")->valuestring, "install") == 0);
    CHECK(cJSON_IsString(field(j, "state")) && strcmp(field(j, "state")->valuestring, "failed") == 0);
    CHECK(cJSON_IsString(field(j, "error")) &&
          strcmp(field(j, "error")->valuestring, "a \"quoted\" error") == 0);
    CHECK(cJSON_IsString(field(j, "app")) &&
          strcmp(field(j, "app")->valuestring, "retriobox-wiiu 0.3.2") == 0);

    cJSON *ts = field(j, "titles");
    CHECK(cJSON_IsArray(ts) && cJSON_GetArraySize(ts) == 2);
    cJSON *t0 = cJSON_GetArrayItem(ts, 0);
    cJSON *t1 = cJSON_GetArrayItem(ts, 1);
    CHECK(t0 && strcmp(field(t0, "title")->valuestring, "0005000010180600") == 0);
    CHECK(t0 && strcmp(field(t0, "dir")->valuestring, "001-0005000010180600-base") == 0);
    CHECK(t0 && strcmp(field(t0, "result")->valuestring, "ok") == 0);
    CHECK(t0 && cJSON_IsNumber(field(t0, "code")) && field(t0, "code")->valuedouble == 0);
    CHECK(t0 && cJSON_IsNumber(field(t0, "version")) && field(t0, "version")->valuedouble == 0);
    CHECK(t1 && strcmp(field(t1, "title")->valuestring, "0005000E10180600") == 0);
    CHECK(t1 && strcmp(field(t1, "dir")->valuestring, "001-0005000E10180600-update") == 0);
    CHECK(t1 && strcmp(field(t1, "result")->valuestring, "failed") == 0);
    CHECK(t1 && field(t1, "code")->valuedouble == -265246);
    CHECK(t1 && field(t1, "version")->valuedouble == 80);
    CHECK(t0 && cJSON_IsString(field(t0, "error")) && field(t0, "error")->valuestring[0] == '\0');
    CHECK(t1 && cJSON_IsString(field(t1, "error")) &&
          strcmp(field(t1, "error")->valuestring, "install failed (0xFFFBF3E2)") == 0);

    cJSON *p = field(j, "progress");
    CHECK(cJSON_IsObject(p));
    CHECK(p && strcmp(field(p, "dir")->valuestring, "001-0005000E10180600-update") == 0);
    CHECK(p && field(p, "done")->valuedouble == 123456789012.0);
    CHECK(p && field(p, "total")->valuedouble == 234567890123.0);

    cJSON *in = field(j, "installed");
    CHECK(cJSON_IsArray(in) && cJSON_GetArraySize(in) == 2);
    cJSON *i1 = cJSON_GetArrayItem(in, 1);
    CHECK(i1 && strcmp(field(i1, "title")->valuestring, "0005000E1014B700") == 0);
    CHECK(i1 && field(i1, "version")->valuedouble == 32);

    CHECK(cJSON_IsNumber(field(j, "usb_free")) && field(j, "usb_free")->valuedouble == 400000000000.0);
    CHECK(cJSON_IsNumber(field(j, "sd_free")) && field(j, "sd_free")->valuedouble == 26000000000.0);
    cJSON_Delete(j);
}

static void test_status_nulls_and_each_result(void) {
    static const struct { TitleResult r; const char *s; } results[] = {
        {RESULT_OK, "ok"},           {RESULT_FAILED, "failed"},
        {RESULT_SKIPPED, "skipped"}, {RESULT_MISSING, "missing"},
        {RESULT_WOULD_INSTALL, "would_install"},
    };
    StatusTitle titles[5];
    memset(titles, 0, sizeof(titles));
    for (size_t i = 0; i < 5; i++) {
        titles[i].title = 0x0005000010180600ULL + i;
        titles[i].result = results[i].r;
    }
    Status s;
    status_init(&s, "q", "dryrun");
    s.state = STATE_RUNNING;
    s.titles = titles;
    s.n_titles = 5;

    char buf[4096];
    CHECK(status_to_json(&s, buf, sizeof(buf)) > 0);
    cJSON *j = cJSON_Parse(buf);
    CHECK(j != NULL);
    if (j == NULL) return;
    CHECK(strcmp(field(j, "state")->valuestring, "running") == 0);
    CHECK(cJSON_IsString(field(j, "error")) && field(j, "error")->valuestring[0] == '\0');
    CHECK(cJSON_IsNull(field(j, "progress")));
    CHECK(cJSON_IsNull(field(j, "installed")));
    CHECK(cJSON_IsNull(field(j, "usb_free")));
    CHECK(cJSON_IsNull(field(j, "sd_free")));
    cJSON *ts = field(j, "titles");
    CHECK(cJSON_GetArraySize(ts) == 5);
    for (int i = 0; i < 5; i++) {
        cJSON *t = cJSON_GetArrayItem(ts, i);
        CHECK(t && strcmp(field(t, "result")->valuestring, results[i].s) == 0);
        CHECK(t && cJSON_IsString(field(t, "dir")) && field(t, "dir")->valuestring[0] == '\0');
    }
    cJSON_Delete(j);

    /* an empty installed list is [] not null */
    s.has_installed = true;
    s.n_installed = 0;
    s.state = STATE_DONE;
    CHECK(status_to_json(&s, buf, sizeof(buf)) > 0);
    j = cJSON_Parse(buf);
    CHECK(j && cJSON_IsArray(field(j, "installed")) && cJSON_GetArraySize(field(j, "installed")) == 0);
    CHECK(j && strcmp(field(j, "state")->valuestring, "done") == 0);
    cJSON_Delete(j);
}

static void test_status_too_small_a_buffer(void) {
    Status s;
    status_init(&s, "job", "list");
    char buf[16];
    CHECK(status_to_json(&s, buf, sizeof(buf)) < 0);
}


/* ---- install_dir_classify / plan_install ------------------------------ */

static void test_classify_tells_mislabelled_from_other(void) {
    unsigned seq = 0;
    uint64_t tid = 0;
    Part part = PART_DLC;
    CHECK(install_dir_classify("001-0005000010180600-base", &seq, &tid, &part) == DIR_OK);
    CHECK(seq == 1 && tid == 0x0005000010180600ULL && part == PART_BASE);
    /* the name matches the pattern, the high half does not match the part */
    CHECK(install_dir_classify("002-0005000E10180600-base", &seq, &tid, &part) == DIR_MISLABELLED);
    CHECK(seq == 2 && tid == 0x0005000E10180600ULL && part == PART_BASE);
    CHECK(install_dir_classify("003-0005000010180600-dlc", NULL, NULL, NULL) == DIR_MISLABELLED);
    CHECK(install_dir_classify("003-0005000110180600-update", NULL, NULL, NULL) == DIR_MISLABELLED);
    /* anything that does not match the pattern is just another name */
    CHECK(install_dir_classify("003-0005000010180600-base.part", NULL, NULL, NULL) == DIR_OTHER);
    CHECK(install_dir_classify(".retrobox", NULL, NULL, NULL) == DIR_OTHER);
    CHECK(install_dir_classify("001-000500001018060a-base", NULL, NULL, NULL) == DIR_OTHER);
    CHECK(install_dir_classify(NULL, NULL, NULL, NULL) == DIR_OTHER);
    /* install_dir_parse still accepts only DIR_OK */
    CHECK(!install_dir_parse("002-0005000E10180600-base", NULL, NULL, NULL));
}

static void test_plan_reports_mislabelled_folders_as_failed(void) {
    const char *names[] = {
        "002-000500001014B700-base",
        "001-0005000E10180600-update",
        "001-0005000010180600-base",
        "001-0005000010180600-dlc",      /* mislabelled: dlc with a base ID */
        "003-0005000E1014B700-base",     /* mislabelled: base with an update ID */
        "004-0005000010180600-base.part",
        ".retrobox",
    };
    Result r[8];
    size_t n = plan_install(names, 7, r, 8);
    CHECK(n == 5);
    if (n != 5) return;
    /* install order: number, then base < update < dlc */
    CHECK(strcmp(r[0].st.dir, "001-0005000010180600-base") == 0);
    CHECK(strcmp(r[1].st.dir, "001-0005000E10180600-update") == 0);
    CHECK(strcmp(r[2].st.dir, "001-0005000010180600-dlc") == 0);
    CHECK(strcmp(r[3].st.dir, "002-000500001014B700-base") == 0);
    CHECK(strcmp(r[4].st.dir, "003-0005000E1014B700-base") == 0);

    CHECK(r[0].pending && r[0].part == PART_BASE && r[0].st.title == 0x0005000010180600ULL);
    CHECK(r[1].pending && r[1].part == PART_UPDATE && r[1].st.title == 0x0005000E10180600ULL);
    CHECK(r[3].pending && r[3].st.error[0] == '\0');

    CHECK(!r[2].pending && r[2].st.result == RESULT_FAILED);
    CHECK(r[2].st.title == 0x0005000010180600ULL && r[2].part == PART_DLC);
    CHECK(strstr(r[2].st.error, "dlc") != NULL);
    CHECK(strstr(r[2].st.error, "0005000C") != NULL);
    CHECK(!r[4].pending && r[4].st.result == RESULT_FAILED);
    CHECK(strstr(r[4].st.error, "base") != NULL);
    CHECK(strstr(r[4].st.error, "00050000") != NULL);
}

static void test_plan_respects_max(void) {
    const char *names[] = {"001-0005000010180600-base", "002-000500001014B700-base"};
    Result r[1];
    CHECK(plan_install(names, 2, r, 1) == 1);
    CHECK(strcmp(r[0].st.dir, "001-0005000010180600-base") == 0);
    CHECK(plan_install(names, 0, r, 1) == 0);
}

/* ---- mark_skips -------------------------------------------------------- */

static Result pending_result(const char *dir) {
    Result r;
    memset(&r, 0, sizeof(r));
    snprintf(r.st.dir, sizeof(r.st.dir), "%s", dir);
    install_dir_classify(dir, NULL, &r.st.title, &r.part);
    r.pending = true;
    return r;
}

static void test_mark_skips_after_a_failed_base(void) {
    Result r[5] = {
        pending_result("001-0005000010180600-base"),
        pending_result("001-0005000E10180600-update"),
        pending_result("001-0005000C10180600-dlc"),
        pending_result("002-000500001014B700-base"),
        pending_result("002-0005000E1014B700-update"),
    };
    r[0].pending = false;
    r[0].st.result = RESULT_FAILED;
    r[0].st.code = -263157;
    mark_skips(r, 5);
    CHECK(!r[1].pending && r[1].st.result == RESULT_SKIPPED);
    CHECK(!r[2].pending && r[2].st.result == RESULT_SKIPPED);
    CHECK(strstr(r[1].st.error, "0005000010180600") != NULL);
    CHECK(r[1].st.code == 0);
    /* another game is left alone */
    CHECK(r[3].pending && r[4].pending);
    /* the failed base keeps its own result */
    CHECK(r[0].st.result == RESULT_FAILED && r[0].st.code == -263157);
}

static void test_mark_skips_leaves_finished_titles_and_ok_bases(void) {
    Result r[3] = {
        pending_result("001-0005000010180600-base"),
        pending_result("001-0005000E10180600-update"),
        pending_result("001-0005000C10180600-dlc"),
    };
    /* a base that installed skips nothing */
    r[0].pending = false;
    r[0].st.result = RESULT_OK;
    mark_skips(r, 3);
    CHECK(r[1].pending && r[2].pending);
    /* an update already done is not rewritten when the base is failed */
    r[0].st.result = RESULT_FAILED;
    r[1].pending = false;
    r[1].st.result = RESULT_OK;
    mark_skips(r, 3);
    CHECK(r[1].st.result == RESULT_OK);
    CHECK(!r[2].pending && r[2].st.result == RESULT_SKIPPED);
    /* a failed update skips nothing */
    Result u[2] = {
        pending_result("001-0005000E10180600-update"),
        pending_result("001-0005000C10180600-dlc"),
    };
    u[0].pending = false;
    u[0].st.result = RESULT_FAILED;
    mark_skips(u, 2);
    CHECK(u[1].pending);
}

/* ---- launch_check ------------------------------------------------------ */

static void test_launch_check_wants_a_game_id(void) {
    char err[96];
    err[0] = '\0';
    CHECK(launch_check(0x0005000010180600ULL, err, sizeof(err)));
    CHECK(err[0] == '\0');
    CHECK(!launch_check(0x0005000E10180600ULL, err, sizeof(err)));
    CHECK(strcmp(err, "not a game title ID: 0005000E10180600") == 0);
    CHECK(!launch_check(0x0005000C10180600ULL, err, sizeof(err)));
    CHECK(strcmp(err, "not a game title ID: 0005000C10180600") == 0);
    CHECK(!launch_check(0x0005001010040100ULL, err, sizeof(err))); /* a system title */
    CHECK(strstr(err, "0005001010040100") != NULL);
}

/* ---- uninstall_order --------------------------------------------------- */

static void test_uninstall_order_removes_add_ons_before_the_base(void) {
    const uint64_t ids[] = {
        0x0005000010180600ULL, /* base */
        0x0005000E10180600ULL, /* update */
        0x000500001014B700ULL, /* another base */
        0x0005000C10180600ULL, /* dlc */
        0x0005000E10180600ULL, /* the update again */
    };
    size_t idx[5];
    bool dup[5];
    size_t n = uninstall_order(ids, 5, idx, dup);
    CHECK(n == 4);
    CHECK(n == 4 && idx[0] == 1 && idx[1] == 3 && idx[2] == 0 && idx[3] == 2);
    CHECK(!dup[0] && !dup[1] && !dup[2] && !dup[3] && dup[4]);
    CHECK(uninstall_order(ids, 0, idx, dup) == 0);
}

/* ---- the patch marker -------------------------------------------------- */

static void test_patch_table(void) {
    CHECK(PATCH_COUNT == 6);
    static const uint32_t want[6] = {0x05054D6C, 0x05054D70, 0x05052A90,
                                     0x05052A94, 0x05052C44, 0x05052C48};
    for (int i = 0; i < 6; i++) {
        CHECK(PATCH_ADDRS[i] == want[i]);
        CHECK(PATCH_VALUES[i] == (i % 2 == 0 ? 0xE3A00000u : 0xE12FFF1Eu));
    }
}

static void test_patch_marker_round_trips(void) {
    uint32_t orig[PATCH_COUNT] = {0xE92D4FF0, 0xE24DD01C, 0x12345678, 0x9ABCDEF0, 0, 0xFFFFFFFF};
    char buf[512];
    int n = patches_marker_format(orig, buf, sizeof(buf));
    CHECK(n > 0 && (size_t)n == strlen(buf));
    CHECK(strstr(buf, "05054D6C E92D4FF0") != NULL);
    uint32_t back[PATCH_COUNT];
    memset(back, 0xAA, sizeof(back));
    CHECK(patches_marker_parse(buf, back));
    CHECK(memcmp(orig, back, sizeof(orig)) == 0);
    CHECK(patches_marker_format(orig, buf, 8) < 0);
}

static void test_patch_marker_refuses_anything_else(void) {
    uint32_t orig[PATCH_COUNT] = {1, 2, 3, 4, 5, 6};
    char good[512];
    CHECK(patches_marker_format(orig, good, sizeof(good)) > 0);
    uint32_t back[PATCH_COUNT];
    CHECK(!patches_marker_parse(NULL, back));
    CHECK(!patches_marker_parse("", back));
    CHECK(!patches_marker_parse("garbage", back));

    /* an address that is not in the table */
    char bad[512];
    snprintf(bad, sizeof(bad), "%s", good);
    char *p = strstr(bad, "05052C48");
    CHECK(p != NULL);
    if (p) memcpy(p, "05052C4C", 8);
    CHECK(!patches_marker_parse(bad, back));

    /* a line missing (truncated file) */
    snprintf(bad, sizeof(bad), "%s", good);
    p = strstr(bad, "05052C48");
    if (p) *p = '\0';
    CHECK(!patches_marker_parse(bad, back));

    /* a value that is not 8 hex digits */
    snprintf(bad, sizeof(bad), "%s", good);
    p = strstr(bad, "05052A90 ");
    if (p) p[9] = 'X';
    CHECK(!patches_marker_parse(bad, back));
}

/* A list status with `n` installed titles; the caller frees `*installed`. */
static void list_status(Status *s, size_t n, StatusInstalled **installed) {
    *installed = calloc(n ? n : 1, sizeof(StatusInstalled));
    for (size_t i = 0; *installed != NULL && i < n; i++) {
        (*installed)[i].title = 0x0005000010100000ULL + i;
        (*installed)[i].version = (uint32_t)(i * 16);
    }
    status_init(s, "list-7", "list");
    s->state = STATE_DONE;
    s->has_installed = true;
    s->installed = *installed;
    s->n_installed = n;
    s->has_usb_free = true;
    s->usb_free = 400000000000ULL;
    s->has_sd_free = true;
    s->sd_free = 26000000000ULL;
}

static void test_status_trimmed_drops_installed_and_says_file(void) {
    static char buf[1024 * 1024];
    StatusInstalled *installed;
    Status s;
    list_status(&s, 300, &installed);
    CHECK(installed != NULL);
    if (installed == NULL) return;

    int n = status_to_json_trimmed(&s, buf, sizeof(buf));
    CHECK(n > 0 && n < 60000);
    CHECK(n > 0 && (size_t)n == strlen(buf));
    cJSON *j = cJSON_Parse(buf);
    CHECK(j != NULL);
    if (j != NULL) {
        CHECK(cJSON_IsTrue(field(j, "file")));
        CHECK(cJSON_IsNull(field(j, "installed")));
        CHECK(strcmp(field(j, "id")->valuestring, "list-7") == 0);
        CHECK(strcmp(field(j, "op")->valuestring, "list") == 0);
        CHECK(strcmp(field(j, "state")->valuestring, "done") == 0);
        CHECK(cJSON_IsNumber(field(j, "usb_free")) && field(j, "usb_free")->valuedouble == 400000000000.0);
        CHECK(cJSON_IsNumber(field(j, "sd_free")) && field(j, "sd_free")->valuedouble == 26000000000.0);
        CHECK(status_json_is_final(buf));
        cJSON_Delete(j);
    }

    /* the normal form keeps the list and has no `file` key */
    n = status_to_json(&s, buf, sizeof(buf));
    CHECK(n > 0);
    j = cJSON_Parse(buf);
    CHECK(j != NULL);
    if (j != NULL) {
        CHECK(field(j, "file") == NULL);
        CHECK(cJSON_IsArray(field(j, "installed")) && cJSON_GetArraySize(field(j, "installed")) == 300);
        cJSON_Delete(j);
    }
    free(installed);

    /* a list too large for one datagram is small once trimmed */
    list_status(&s, 3000, &installed);
    CHECK(installed != NULL);
    if (installed == NULL) return;
    CHECK(status_to_json(&s, buf, sizeof(buf)) > 60000);
    n = status_to_json_trimmed(&s, buf, sizeof(buf));
    CHECK(n > 0 && n < 60000);
    free(installed);

    /* too small a buffer still fails */
    status_init(&s, "job", "list");
    char tiny[16];
    CHECK(status_to_json_trimmed(&s, tiny, sizeof(tiny)) < 0);
}

/* ---- status helpers ---------------------------------------------------- */

static void test_status_json_is_final(void) {
    CHECK(status_json_is_final("{\"id\":\"a\",\"state\":\"done\"}"));
    CHECK(status_json_is_final("{\"id\":\"a\",\"state\":\"failed\",\"error\":\"x\"}"));
    CHECK(!status_json_is_final("{\"id\":\"a\",\"state\":\"running\"}"));
    CHECK(!status_json_is_final("{\"id\":\"a\"}"));
    CHECK(!status_json_is_final("{\"id\":\"a\",\"state\":7}"));
    CHECK(!status_json_is_final("{\"state\":\"done\""));
    CHECK(!status_json_is_final(""));
    CHECK(!status_json_is_final(NULL));
}

static void test_status_note_and_fail(void) {
    Status s;
    status_init(&s, "a", "install");
    s.state = STATE_DONE;
    status_note(&s, "command.json could not be deleted");
    CHECK(s.state == STATE_DONE);
    CHECK(strcmp(s.error, "command.json could not be deleted") == 0);
    status_note(&s, "stopped");
    CHECK(strcmp(s.error, "command.json could not be deleted; stopped") == 0);

    status_fail(&s, "no USB drive");
    CHECK(s.state == STATE_FAILED && strcmp(s.error, "no USB drive") == 0);
    status_fail(&s, "MCP_Open failed (%d)", -5);
    CHECK(strcmp(s.error, "MCP_Open failed (-5)") == 0);

    /* a note never overflows the error buffer */
    status_init(&s, "a", "install");
    for (int i = 0; i < 40; i++) status_note(&s, "0123456789");
    CHECK(strlen(s.error) < sizeof(s.error));
}

int main(void) {
    test_command_accepts_each_op();
    test_command_rejects_a_missing_id();
    test_command_rejects_an_unknown_op();
    test_command_rejects_a_launch_with_no_title();
    test_command_rejects_a_title_that_is_not_16_hex();
    test_command_rejects_bad_json();
    test_command_reads_report_and_stop_port();
    test_command_rejects_a_bad_report_or_stop_port();
    test_title_id_format();
    test_order_filters_and_sorts();
    test_order_base_update_dlc_within_a_prefix();
    test_order_ignores_names_that_do_not_match();
    test_tmd_read();
    test_status_round_trips();
    test_status_nulls_and_each_result();
    test_status_too_small_a_buffer();
    test_classify_tells_mislabelled_from_other();
    test_plan_reports_mislabelled_folders_as_failed();
    test_plan_respects_max();
    test_mark_skips_after_a_failed_base();
    test_mark_skips_leaves_finished_titles_and_ok_bases();
    test_launch_check_wants_a_game_id();
    test_uninstall_order_removes_add_ons_before_the_base();
    test_patch_table();
    test_patch_marker_round_trips();
    test_patch_marker_refuses_anything_else();
    test_status_json_is_final();
    test_status_note_and_fail();
    test_status_trimmed_drops_installed_and_says_file();
    if (failures) {
        fprintf(stderr, "%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("all passed (%d checks)\n", checks);
    return 0;
}
