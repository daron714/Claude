#ifndef POCKET_LIBRARY_H
#define POCKET_LIBRARY_H

typedef enum { K_PSP, K_PSN, K_PS1, K_EMU, K_APP } Kind;
typedef enum { TAB_PSP, TAB_PS1, TAB_EMU, TAB_APPS, TAB_COUNT } Tab;

typedef struct {
    char title[128];
    char path[256];      /* path used to launch (8.3 short path for ISOs) */
    char id[16];         /* DISC_ID from PARAM.SFO, if any */
    Kind kind;
    unsigned char *icon; /* ICON0.PNG bytes, or NULL */
    int icon_len;
    void *tex;           /* SDL_Texture*, created lazily on the UI thread */
} Game;

#define MAX_GAMES 400

/* root is "ms0:/" on the PSP. Scans in the background. */
void library_scan_async(const char *root, const char *skip_dir);
int  library_ready(void);           /* 1 when the scan has finished */
int  library_count(void);
Game *library_get(int i);
Tab  kind_tab(Kind k);

/* Exposed for tests: read TITLE/DISC_ID/CATEGORY from a PARAM.SFO blob. */
int  sfo_get(const unsigned char *sfo, int len, const char *key, char *out, int outlen);
/* Read a file out of an ISO/CSO image (path like "PSP_GAME/ICON0.PNG"). malloc'd. */
unsigned char *image_read_file(const char *image, const char *inner, int *len);

#endif
