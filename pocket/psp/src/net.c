#include "net.h"
#include <SDL.h>
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <psputility.h>
#include <pspaudio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

Config g_cfg = { "192.168.1.50", 8765, "change-me", 1, 1 };

/* ---------- config ---------- */
int config_load(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
        if (line[0] == '#' || !strchr(line, '=')) continue;
        char *v = strchr(line, '='); *v++ = 0;
        if (!strcmp(line, "bridge"))       snprintf(g_cfg.host, sizeof g_cfg.host, "%s", v);
        else if (!strcmp(line, "port"))    g_cfg.port = atoi(v);
        else if (!strcmp(line, "token"))   snprintf(g_cfg.token, sizeof g_cfg.token, "%s", v);
        else if (!strcmp(line, "profile")) g_cfg.profile = atoi(v);
        else if (!strcmp(line, "tune_retroarch")) g_cfg.tune = !(v[0] == '0' || !strcasecmp(v, "off") || !strcasecmp(v, "no"));
    }
    fclose(f);
    return 0;
}

/* ---------- WiFi ---------- */
static volatile int s_state = 0;
static char s_ip[32] = "";

int net_modules_load(void) {
    if (sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON) < 0) return -1;
    if (sceUtilityLoadNetModule(PSP_NET_MODULE_INET) < 0) return -2;
    if (sceNetInit(128 * 1024, 42, 4 * 1024, 42, 4 * 1024) < 0) return -3;
    if (sceNetInetInit() < 0) return -4;
    if (sceNetApctlInit(0x8000, 48) < 0) return -5;
    return 0;
}

static int connect_thread(void *unused) {
    (void)unused;
    s_state = 1;
    if (sceNetApctlConnect(g_cfg.profile) < 0) { s_state = -1; return 0; }
    int last = -1;
    for (int tries = 0; tries < 300; tries++) {          /* ~15 s */
        int st;
        if (sceNetApctlGetState(&st) < 0) break;
        if (st == PSP_NET_APCTL_STATE_GOT_IP) {
            union SceNetApctlInfo info;
            if (sceNetApctlGetInfo(PSP_NET_APCTL_INFO_IP, &info) == 0)
                snprintf(s_ip, sizeof s_ip, "%s", info.ip);
            s_state = 2;
            return 0;
        }
        if (st == PSP_NET_APCTL_STATE_DISCONNECTED && last > PSP_NET_APCTL_STATE_DISCONNECTED) break;
        last = st;
        SDL_Delay(50);
    }
    s_state = -1;
    return 0;
}

void net_connect_async(void) {
    if (s_state == 1 || s_state == 2) return;
    sceNetApctlDisconnect();
    SDL_Thread *t = SDL_CreateThread(connect_thread, "wifi", NULL);
    if (t) SDL_DetachThread(t);
}
int net_state(void) { return s_state; }

/* Notice when Wi-Fi drops (sleep mode, walking out of range) and reconnect. */
void net_watch(void) {
    static Uint32 next;
    Uint32 now = SDL_GetTicks();
    if (now < next) return;
    next = now + 4000;
    if (s_state != 2) return;
    int st;
    if (sceNetApctlGetState(&st) == 0 && st != PSP_NET_APCTL_STATE_GOT_IP) {
        s_state = 0;
        net_connect_async();
    }
}

/* Wait until fd is readable (or writable) for up to ms milliseconds. */
static int wait_fd(int fd, int for_write, int ms) {
    fd_set fs; FD_ZERO(&fs); FD_SET(fd, &fs);
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    return select(fd + 1, for_write ? NULL : &fs, for_write ? &fs : NULL, NULL, &tv);
}
const char *net_ip(void) { return s_ip; }

/* ---------- HTTP (plain, LAN only) ---------- */
static int send_all(int fd, const char *p, int n) {
    while (n > 0) {
        int k = send(fd, p, n, 0);
        if (k <= 0) return -1;
        p += k; n -= k;
    }
    return 0;
}

static int http(const char *method, const char *path, const void *body, int blen,
                const char *ctype, char **out, int *outlen) {
    *out = NULL; *outlen = 0;
    if (s_state != 2) return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(g_cfg.port);
    a.sin_addr.s_addr = inet_addr(g_cfg.host);
    /* connect with a 3 s limit, so a switched-off bridge can't freeze every request behind it */
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        if (wait_fd(fd, 1, 3000) <= 0) { close(fd); return -1; }
        int err = 0; socklen_t el = sizeof err;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) < 0 || err) { close(fd); return -1; }
    }
    fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    /* Claude can take a while to think; everything else should answer quickly */
    int limit_ms = strncmp(path, "/claude", 7) == 0 ? 90000 : 12000;
    Uint32 deadline = SDL_GetTicks() + limit_ms;

    char hdr[512];
    int hl = snprintf(hdr, sizeof hdr,
        "%s %s HTTP/1.0\r\nHost: %s\r\nX-Pocket-Token: %s\r\n"
        "Content-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
        method, path, g_cfg.host, g_cfg.token, ctype ? ctype : "text/plain; charset=utf-8", blen);
    if (send_all(fd, hdr, hl) < 0 || (blen > 0 && send_all(fd, body, blen) < 0)) { close(fd); return -1; }

    int cap = 8192, n = 0;
    char *buf = malloc(cap);
    if (!buf) { close(fd); return -1; }
    for (;;) {
        int left = (int)(deadline - SDL_GetTicks());
        if (left <= 0 || wait_fd(fd, 0, left) <= 0) { n = 0; break; }      /* timed out */
        if (n + 2048 > cap) { cap *= 2; char *nb = realloc(buf, cap); if (!nb) break; buf = nb; }
        int k = recv(fd, buf + n, cap - n - 1, 0);
        if (k <= 0) break;
        n += k;
    }
    close(fd);
    buf[n] = 0;

    int status = -1;
    sscanf(buf, "HTTP/%*s %d", &status);
    char *sep = strstr(buf, "\r\n\r\n");
    if (!sep) { free(buf); return -1; }
    sep += 4;
    *outlen = n - (int)(sep - buf);
    *out = malloc(*outlen + 1);
    memcpy(*out, sep, *outlen);
    (*out)[*outlen] = 0;
    free(buf);
    return status;
}

/* ---------- job queue ---------- */
typedef struct {
    int tag; char method[8]; char path[192]; char ctype[48];
    char *body; int len;
} Job;

#define QN 16
static Job q_in[QN]; static int qi_head, qi_tail;
static Result q_out[QN]; static int qo_head, qo_tail;
static SDL_mutex *mx; static SDL_cond *cv;
static volatile int pending;

static int worker(void *unused) {
    (void)unused;
    for (;;) {
        SDL_LockMutex(mx);
        while (qi_head == qi_tail) SDL_CondWait(cv, mx);
        Job j = q_in[qi_head]; qi_head = (qi_head + 1) % QN;
        SDL_UnlockMutex(mx);

        Result r = { j.tag, -1, NULL, 0 };
        r.status = http(j.method, j.path, j.body, j.len, j.ctype[0] ? j.ctype : NULL, &r.body, &r.len);
        free(j.body);

        SDL_LockMutex(mx);
        int next = (qo_tail + 1) % QN;
        if (next != qo_head) { q_out[qo_tail] = r; qo_tail = next; }
        else free(r.body);
        pending--;
        SDL_UnlockMutex(mx);
    }
    return 0;
}

void jobs_start(void) {
    mx = SDL_CreateMutex(); cv = SDL_CreateCond();
    SDL_Thread *t = SDL_CreateThread(worker, "http", NULL);
    if (t) SDL_DetachThread(t);
}

void job_submit(int tag, const char *method, const char *path, const void *body, int len, const char *ctype) {
    Job j; memset(&j, 0, sizeof j);
    j.tag = tag;
    snprintf(j.method, sizeof j.method, "%s", method);
    snprintf(j.path, sizeof j.path, "%s", path);
    if (ctype) snprintf(j.ctype, sizeof j.ctype, "%s", ctype);
    if (body && len > 0) { j.body = malloc(len); memcpy(j.body, body, len); j.len = len; }
    SDL_LockMutex(mx);
    int next = (qi_tail + 1) % QN;
    if (next == qi_head) { SDL_UnlockMutex(mx); free(j.body); return; } /* full: drop */
    q_in[qi_tail] = j; qi_tail = next; pending++;
    SDL_CondSignal(cv);
    SDL_UnlockMutex(mx);
}

int job_poll(Result *out) {
    int got = 0;
    SDL_LockMutex(mx);
    if (qo_head != qo_tail) { *out = q_out[qo_head]; qo_head = (qo_head + 1) % QN; got = 1; }
    SDL_UnlockMutex(mx);
    return got;
}
int jobs_pending(void) { return pending; }

/* ---------- microphone ---------- */
#define MIC_CHUNK 1024
#define MIC_MAX_SAMPLES (MIC_RATE * 20)     /* 20 s cap */
static volatile int mic_on, mic_done;
static short *mic_buf; static int mic_n;
static volatile float mic_lvl;

static int mic_thread(void *unused) {
    (void)unused;
    static short chunk[MIC_CHUNK] __attribute__((aligned(64)));
    sceAudioInputInit(0, 2048, 0);
    while (mic_on && mic_n + MIC_CHUNK <= MIC_MAX_SAMPLES) {
        if (sceAudioInputBlocking(MIC_CHUNK, MIC_RATE, chunk) < 0) break;
        memcpy(mic_buf + mic_n, chunk, sizeof chunk);
        mic_n += MIC_CHUNK;
        int peak = 0;
        for (int i = 0; i < MIC_CHUNK; i++) { int v = abs(chunk[i]); if (v > peak) peak = v; }
        mic_lvl = peak / 32768.f;
    }
    mic_on = 0;
    mic_done = 1;
    return 0;
}

void mic_start(void) {
    if (mic_on) return;
    free(mic_buf);
    mic_buf = malloc(MIC_MAX_SAMPLES * sizeof(short));
    if (!mic_buf) return;
    mic_n = 0; mic_done = 0; mic_on = 1; mic_lvl = 0;
    SDL_Thread *t = SDL_CreateThread(mic_thread, "mic", NULL);
    if (t) SDL_DetachThread(t); else mic_on = 0;
}
void mic_stop(void) { mic_on = 0; }
int mic_recording(void) { return mic_on; }
float mic_level(void) { return mic_lvl; }
int mic_take(short **pcm, int *bytes) {
    if (!mic_done) return 0;
    mic_done = 0;
    *pcm = mic_buf; *bytes = mic_n * (int)sizeof(short);
    mic_buf = NULL;
    return 1;
}
