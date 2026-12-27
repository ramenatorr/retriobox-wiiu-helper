#include "report.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <whb/log.h>

#include "vendor/cJSON.h"

#define STOP_DATAGRAM_MAX 1024
#define SEND_TRIES 10     /* the socket is non-blocking: a full send buffer is retried */
#define SEND_RETRY_MS 5
#define SEND_BUFFER (64 * 1024) /* room for one REPORT_MAX_BYTES datagram */

/* wut's runtime has already started the socket library (WHBLogUdpInit uses
 * the same standard sockets), so there is no socket_lib_init here. */
static int g_sock = -1;
static struct sockaddr_in g_brain;
static bool g_enabled;
static bool g_stop;

/* "a.b.c.d:port" into `out`; false on anything else. */
static bool parse_addr(const char *s, struct sockaddr_in *out) {
    const char *colon = strrchr(s, ':');
    if (colon == NULL || colon == s) return false;
    char host[32];
    size_t hl = (size_t)(colon - s);
    if (hl >= sizeof(host)) return false;
    memcpy(host, s, hl);
    host[hl] = '\0';
    char *end = NULL;
    long port = strtol(colon + 1, &end, 10);
    if (colon[1] == '\0' || end == NULL || *end != '\0' || port < 1 || port > 65535) return false;
    memset(out, 0, sizeof(*out));
    out->sin_family = AF_INET;
    out->sin_port = htons((uint16_t)port);
    return inet_aton(host, &out->sin_addr) != 0;
}

bool report_init(const char *report, uint16_t stop_port) {
    report_close();
    g_stop = false;
    if (report == NULL || report[0] == '\0') {
        WHBLogPrintf("retriobox: report: no address in the command; nothing is sent");
        return true;
    }
    if (!parse_addr(report, &g_brain)) {
        WHBLogPrintf("retriobox: report: bad address \"%s\"; nothing is sent", report);
        return false;
    }
    g_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (g_sock < 0) {
        WHBLogPrintf("retriobox: report: socket failed");
        return false;
    }
    int one = 1;
    if (setsockopt(g_sock, SOL_SOCKET, SO_NONBLOCK, &one, sizeof(one)) != 0)
        WHBLogPrintf("retriobox: report: SO_NONBLOCK failed; receives use MSG_DONTWAIT only");
    int sndbuf = SEND_BUFFER;
    if (setsockopt(g_sock, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf)) != 0)
        WHBLogPrintf("retriobox: report: SO_SNDBUF %d failed", sndbuf);
    struct sockaddr_in me;
    memset(&me, 0, sizeof(me));
    me.sin_family = AF_INET;
    me.sin_port = htons(stop_port);
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(g_sock, (struct sockaddr *)&me, sizeof(me)) != 0)
        /* Statuses still go out; only the stop request cannot arrive. */
        WHBLogPrintf("retriobox: report: bind to %u failed; no stop over UDP", (unsigned)stop_port);
    g_enabled = true;
    WHBLogPrintf("retriobox: report: to %s, stop on %u", report, (unsigned)stop_port);
    return true;
}

bool report_enabled(void) { return g_enabled; }

static void send_once(const char *data, size_t len) {
    for (int i = 0; i < SEND_TRIES; i++) {
        if (sendto(g_sock, data, len, 0, (struct sockaddr *)&g_brain, sizeof(g_brain)) >= 0) return;
        OSSleepTicks(OSMillisecondsToTicks(SEND_RETRY_MS));
    }
    WHBLogPrintf("retriobox: report: sendto of %u bytes failed", (unsigned)len);
}

void report_status(const char *json, size_t len, int repeat) {
    if (!g_enabled || json == NULL) return;
    if (len > REPORT_MAX_BYTES) {
        WHBLogPrintf("retriobox: report: %u bytes is too large for a datagram; not sent", (unsigned)len);
        return;
    }
    for (int i = 0; i < repeat; i++) send_once(json, len);
}

/* {"id":"<id>","event":"<event>"}, once. False if it could not be built. */
static bool send_event(const char *id, const char *event) {
    if (!g_enabled) return false;
    cJSON *o = cJSON_CreateObject();
    if (o == NULL) return false;
    cJSON_AddStringToObject(o, "id", id ? id : "");
    cJSON_AddStringToObject(o, "event", event);
    char *text = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (text == NULL) return false;
    send_once(text, strlen(text));
    free(text);
    return true;
}

void report_exited(const char *id) {
    if (send_event(id, "exited")) WHBLogPrintf("retriobox: report: exited sent");
}

void report_alive(const char *id) { (void)send_event(id, "alive"); }

static bool is_stop_for(const char *buf, const char *id) {
    cJSON *o = cJSON_Parse(buf);
    if (o == NULL) return false;
    const cJSON *did = cJSON_GetObjectItemCaseSensitive(o, "id");
    const cJSON *stop = cJSON_GetObjectItemCaseSensitive(o, "stop");
    bool match = cJSON_IsObject(o) && cJSON_IsString(did) && did->valuestring != NULL &&
                 strcmp(did->valuestring, id) == 0 && cJSON_IsTrue(stop);
    cJSON_Delete(o);
    return match;
}

bool report_stop_requested(const char *id) {
    if (g_stop || !g_enabled || id == NULL) return g_stop;
    char buf[STOP_DATAGRAM_MAX + 1];
    for (;;) {
        struct sockaddr_in from;
        socklen_t fromlen = sizeof(from);
        ssize_t n = recvfrom(g_sock, buf, STOP_DATAGRAM_MAX, MSG_DONTWAIT, (struct sockaddr *)&from, &fromlen);
        if (n < 0) break; /* EWOULDBLOCK / EAGAIN: nothing queued */
        buf[n] = '\0';
        if (is_stop_for(buf, id)) {
            WHBLogPrintf("retriobox: report: stop received");
            g_stop = true;
            break;
        }
        WHBLogPrintf("retriobox: report: ignored a %d-byte datagram", (int)n);
    }
    return g_stop;
}

void report_close(void) {
    if (g_sock >= 0) close(g_sock);
    g_sock = -1;
    g_enabled = false;
}
