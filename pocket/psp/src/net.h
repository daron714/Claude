#ifndef POCKET_NET_H
#define POCKET_NET_H

typedef struct {
    char host[64];      /* bridge IP, e.g. 192.168.1.50 */
    int  port;          /* bridge port, default 8765 */
    char token[64];     /* shared secret, must match bridge */
    int  profile;       /* PSP network profile slot (1 = first in Network Settings) */
    int  tune;          /* 1 = keep RetroArch's emulator settings tuned for the PSP */
} Config;

extern Config g_cfg;

int  config_load(const char *path);

/* WiFi */
int  net_modules_load(void);
void net_connect_async(void);   /* starts connecting in background */
int  net_state(void);           /* 0 = off, 1 = connecting, 2 = connected, -1 = failed */
const char *net_ip(void);
void net_watch(void);          /* call every frame: reconnects if Wi-Fi dropped */

/* Jobs: requests to the bridge, done on a worker thread. */
typedef struct {
    int   tag;          /* caller-defined, echoed in the result */
    int   status;       /* HTTP status, or -1 on network failure */
    char *body;         /* NUL-terminated, malloc'd; caller frees */
    int   len;
} Result;

void jobs_start(void);
/* body may be NULL. Body is copied. */
void job_submit(int tag, const char *method, const char *path, const void *body, int len, const char *ctype);
int  job_poll(Result *out);     /* 1 if a result was returned */
int  jobs_pending(void);

/* Microphone (PSP-3000 built-in mic), 11025 Hz mono s16le */
#define MIC_RATE 11025
void mic_start(void);
void mic_stop(void);            /* stop recording; data ready after */
int  mic_recording(void);
int  mic_take(short **pcm, int *bytes);   /* 1 if a finished clip is ready; caller frees */
float mic_level(void);          /* 0..1, for the waveform UI */

#endif
