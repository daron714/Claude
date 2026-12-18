#ifndef POCKET_LIBRARY_H
#define POCKET_LIBRARY_H

/* What a library entry is, which decides how it is launched. */
typedef enum { K_PSP, K_PSN, K_PS1, K_EMU, K_APP, K_ROM } Kind;

/* Which shelf it sits on. Order here is the order consoles appear in. */
typedef enum {
    C_PSP, C_PS1,
    C_NES, C_SNES, C_N64, C_GB, C_GBC, C_GBA,
    C_MD, C_SMS, C_GG, C_PCE, C_NGP, C_WS,
    C_A2600, C_A7800, C_LYNX, C_ARCADE,
    C_EMUS, C_APPS,
    C_COUNT
} Console;

typedef struct {
    const char *name;       /* "Game Boy Advance" */
    const char *shortname;  /* "GBA" */
    unsigned char r, g, b;  /* shelf colour */
    const char *ra_system;  /* RetroArch thumbnail folder, or NULL */
} ConsoleInfo;
extern const ConsoleInfo CONSOLES[C_COUNT];

typedef struct {
    char title[96];
    char path[192];         /* what gets launched (8.3 short path for ISOs) */
    char src[192];          /* the real file; used for icons and "recently played" */
    char id[12];            /* DISC_ID from PARAM.SFO, if any */
    unsigned char kind;     /* Kind */
    unsigned char console;  /* Console */
    /* Icon / box art, loaded on demand in the background (see library_icon). */
    volatile int icon_state;   /* 0 not loaded, 1 loading, 2 bytes ready, -1 none */
    unsigned char *icon;
    int icon_len;
    void *tex;              /* SDL_Texture*, owned by the UI */
} Game;

#define MAX_GAMES 6000

/* root is "ms0:/" on the PSP. cache_path (may be NULL) is where titles read
   from ISOs/EBOOTs are remembered so later startups are fast. config_path
   (may be NULL) may hold "emu.<console>=<EBOOT path>" overrides.
   Scans in the background. */
void library_scan_async(const char *root, const char *skip_dir, const char *cache_path, const char *config_path);
int  library_ready(void);           /* 1 when the scan has finished */
int  library_progress(void);        /* entries found so far, while scanning */
int  library_count(void);
Game *library_get(int i);
Game *library_find_src(const char *src);

/* How a ROM for this console would start. Returns 1 with core (the RetroArch
   core or emulator EBOOT) and argv0 filled when the ROM itself can be opened;
   0 with *fallback set to an installed emulator app that can open it from its
   own menu (or NULL if none). */
int  library_rom_launcher(int console, const char **core, const char **argv0, Game **fallback);
int  library_has_retroarch(void);

/* "Play with": everything installed that can play this console, best first.
   key is a RetroArch core path or an emulator app's src; pass it to
   library_set_choice to make it the console's default (an empty key goes
   back to Pocket's pick). The choice wins over config.txt's emu.<console>. */
typedef struct { char label[64]; char note[48]; char key[300]; } LaunchOpt;
int  library_launch_options(int console, LaunchOpt *out, int max);
void library_set_choice(int console, const char *key);
const char *library_choice(int console);

/* Icons: call every frame a tile is visible. Returns 1 when g->icon holds bytes
   (PNG/JPEG). The UI turns them into a texture and then calls library_icon_done
   to free the bytes. library_icon_forget lets an icon be loaded again later. */
int  library_icon(Game *g);
void library_icon_done(Game *g);
void library_icon_forget(Game *g);

/* Exposed for tests. */
int  sfo_get(const unsigned char *sfo, int len, const char *key, char *out, int outlen);
unsigned char *image_read_file(const char *image, const char *inner, int *len);
int  rom_console(const char *path);           /* -1 if not a ROM we know */
void rom_title(const char *filename, char *out, int outlen);

#endif
