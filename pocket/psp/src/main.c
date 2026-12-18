/*
 * Pocket: a calm, glanceable home-screen app for the PSP.
 * Talks to a small "bridge" server on your home network, which does the
 * heavy lifting (Claude, TV control, calendar, weather).
 */
#include <pspkernel.h>
#include <pspctrl.h>
#include <psppower.h>
#include <psprtc.h>
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <strings.h>
#include <ctype.h>
#include "gfx.h"
#include "net.h"
#include "library.h"
#include "launch.h"
#include "music.h"
#include "retrotune.h"
#include <SDL_image.h>

/* Module info and main-thread attributes come from SDL2main. */
PSP_HEAP_SIZE_KB(-1024);

enum { T_TODAY = 1, T_TODO, T_TV, T_ASK, T_VOICE, T_PING, T_RESET, T_SP_NOW, T_SP_CMD, T_SP_ART, T_SP_LIST };
enum { S_HOME, S_TODAY, S_REMOTE, S_CLAUDE, S_SETTINGS, S_GAMES, S_MUSIC, S_WALL };
/* app ids (icon index) and the dock order */
enum { A_TODAY, A_REMOTE, A_CLAUDE, A_SETTINGS, A_GAMES, A_MUSIC };
static const int APP_SCREEN[] = { S_TODAY, S_REMOTE, S_CLAUDE, S_SETTINGS, S_GAMES, S_MUSIC };

static char data_dir[160] = "";      /* where assets/, config.txt and recent.txt live */
static char ark_dir[160] = "ms0:/PSP/SAVEDATA/ARK_01234/";
static int launcher_mode;            /* 1 when ARK started us in place of the XMB */


/* ---------- colors ---------- */
#define WHITE    rgba(255, 255, 255, 255)
#define DIM      rgba(255, 255, 255, 165)
#define FAINT    rgba(255, 255, 255, 95)
#define GLASS    rgba(255, 255, 255, 30)
#define GLASS_HI rgba(255, 255, 255, 56)
#define EDGE     rgba(255, 255, 255, 46)
#define BLUE     rgba(10, 132, 255, 255)
#define GREEN    rgba(48, 209, 88, 255)
#define RED      rgba(255, 69, 58, 255)
#define ORANGE   rgba(217, 119, 87, 255)
#define INK      rgba(28, 28, 30, 255)

/* ---------- input ---------- */
static unsigned btn, prev_btn, pressed, released;
static unsigned repeat_mask; static Uint32 repeat_at;

static void input_update(void) {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    prev_btn = btn;
    btn = pad.Buttons;
    /* analog stick acts as a d-pad */
    if (pad.Lx < 40)  btn |= PSP_CTRL_LEFT;
    if (pad.Lx > 215) btn |= PSP_CTRL_RIGHT;
    if (pad.Ly < 40)  btn |= PSP_CTRL_UP;
    if (pad.Ly > 215) btn |= PSP_CTRL_DOWN;
    pressed = btn & ~prev_btn;
    released = prev_btn & ~btn;
    /* key repeat for directions */
    unsigned dirs = PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT;
    Uint32 now = SDL_GetTicks();
    if (pressed & dirs) { repeat_mask = pressed & dirs; repeat_at = now + 380; }
    else if ((btn & repeat_mask) && now >= repeat_at) { pressed |= btn & repeat_mask; repeat_at = now + 110; }
    else if (!(btn & repeat_mask)) repeat_mask = 0;
}
#define P(b) (pressed & PSP_CTRL_##b)

/* ---------- app state ---------- */
static int screen = S_HOME;
static float anim_t;                 /* screen transition 0..1 */

typedef struct { char time[16]; char title[96]; } Event;
typedef struct { int id, done; char text[96]; } Todo;
static struct {
    char temp[16], cond[48], hilo[32];
    Event ev[6]; int nev;
    Todo td[24]; int ntd;
    int loaded; char err[160]; Uint32 fetched_at;
    int focus, scroll;
} today;

typedef struct { int role; char *text; } Msg;   /* role 0 = you, 1 = Claude, 2 = notice */
#define MAXMSG 30
static Msg chat[MAXMSG]; static int nchat;
static int chat_scroll, chat_waiting;

static char remote_status[160] = "Ready";
static int remote_flash = -1; static Uint32 remote_flash_until;
static int remote_ok = 1;

static char bridge_status[200] = "Not checked yet";
static int bridge_setup;          /* 0 while config.txt still has the example token */
static int bridge_ok = -1;

static enum { IN_NONE, IN_TODO, IN_CLAUDE } input_target = IN_NONE;
static char input_buf[1024]; static int input_len;

/* ---------- helpers ---------- */
static void chat_push(int role, const char *text) {
    if (nchat == MAXMSG) { free(chat[0].text); memmove(chat, chat + 1, sizeof(Msg) * (MAXMSG - 1)); nchat--; }
    chat[nchat].role = role; chat[nchat].text = strdup(text); nchat++;
    chat_scroll = 0;
}

static void url_int(char *out, int n, const char *fmt, int v) { snprintf(out, n, fmt, v); }

static void fetch_today(void) { job_submit(T_TODAY, "GET", "/today", NULL, 0, NULL); today.fetched_at = SDL_GetTicks(); }

static void now_time(ScePspDateTime *t) { sceRtcGetCurrentClockLocalTime(t); }

static const char *WEEKDAY[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

static void fmt_clock(char *out, int n, ScePspDateTime *t) {
    int h = t->hour % 12; if (h == 0) h = 12;
    snprintf(out, n, "%d:%02d", h, t->minute);
}

/* PSP face-button glyph + label, used in hint bars */
static int draw_hint(int x, int y, char b, const char *label) {
    if (b == '-') { text_draw(F_SMALL, label, x, y + 1, DIM); return text_width(F_SMALL, label) + 14; }
    int cx = x + 7, cy = y + 7;
    fill_circle(cx, cy, 7, rgba(255, 255, 255, 40));
    Rgba w = rgba(255, 255, 255, 230);
    switch (b) {
    case 'x': thick_line(cx - 3, cy - 3, cx + 3, cy + 3, 2, w); thick_line(cx - 3, cy + 3, cx + 3, cy - 3, 2, w); break;
    case 'o': stroke_circle(cx, cy, 3, w); stroke_circle(cx, cy, 4, w); break;
    case 't': thick_line(cx, cy - 4, cx - 4, cy + 3, 1, w); thick_line(cx, cy - 4, cx + 4, cy + 3, 1, w);
              thick_line(cx - 4, cy + 3, cx + 4, cy + 3, 1, w); break;
    case 's': stroke_rrect(cx - 3, cy - 3, 7, 7, 1, w); break;
    default: break;
    }
    text_draw(F_SMALL, label, x + 18, y + 1, DIM);
    return 18 + text_width(F_SMALL, label) + 14;
}
static void hint_bar(const char *spec[][2], int n) {
    int total = 0;
    for (int i = 0; i < n; i++) total += 18 + text_width(F_SMALL, spec[i][1]) + 14;
    int x = (SCREEN_W - total) / 2 + 7;
    for (int i = 0; i < n; i++) x += draw_hint(x, SCREEN_H - 18, spec[i][0][0], spec[i][1]);
}

/* ---------- status bar ---------- */
static void draw_status_bar(int show_time) {
    ScePspDateTime t; now_time(&t);
    char clk[16]; fmt_clock(clk, sizeof clk, &t);
    if (show_time) text_draw(F_BODY_B, clk, 14, 4, WHITE);

    /* now playing (local music keeps going while you use other apps) */
    int ti = music_current();
    if (ti >= 0 && music_playing()) {
        Track *tr = music_track(ti);
        char line[160], fit[160];
        snprintf(line, sizeof line, "%s · %s", tr->title, tr->artist);
        text_fit(F_SMALL, line, 200, fit, sizeof fit);
        int w = text_width(F_SMALL, fit);
        int x = 240 - (w + 16) / 2;
        for (int i = 0; i < 3; i++) {
            int bh = 3 + (int)(6 * fabsf(sinf(SDL_GetTicks() / 160.f + i * 1.3f)));
            fill_rect(x + i * 4, 14 - bh, 3, bh, rgba(255, 55, 95, 255));
        }
        text_draw(F_SMALL, fit, x + 16, 4, DIM);
    }

    /* battery */
    int pct = scePowerGetBatteryLifePercent();
    if (pct < 0) pct = 100;
    int bx = SCREEN_W - 36, by = 6;
    stroke_rrect(bx, by, 22, 11, 3, rgba(255, 255, 255, 140));
    fill_rect(bx + 22, by + 3, 2, 5, rgba(255, 255, 255, 140));
    Rgba fillc = pct <= 20 ? RED : (scePowerIsBatteryCharging() ? GREEN : WHITE);
    fill_rrect(bx + 2, by + 2, (18 * pct) / 100 < 2 ? 2 : (18 * pct) / 100, 7, 1, fillc);
    char p[16]; snprintf(p, sizeof p, "%d%%", pct);
    text_draw_right(F_SMALL, p, bx - 5, by - 1, DIM);

    /* wifi: four bars */
    int st = net_state();
    int wx = bx - 56;
    for (int i = 0; i < 4; i++) {
        int h = 3 + i * 2;
        Rgba c = st == 2 ? WHITE : rgba(255, 255, 255, st == 1 && ((SDL_GetTicks() / 300) % 4) >= (Uint32)i ? 200 : 60);
        fill_rect(wx + i * 4, by + 10 - h, 3, h, c);
    }
}

/* ---------- app icons ---------- */
static void draw_icon(int idx, int x, int y, int s) {
    int cx = x + s / 2, cy = y + s / 2, r = s / 4;
    ScePspDateTime t; now_time(&t);
    switch (idx) {
    case 0: { /* Today */
        int hh = s * 3 / 10;
        fill_rrect(x, y, s, s, r, WHITE);
        fill_rrect(x, y, s, 2 * hh, r, RED);           /* rounded top band... */
        fill_rect(x, y + hh, s, hh, WHITE);            /* ...squared off below */
        char wd[4]; snprintf(wd, sizeof wd, "%.3s", WEEKDAY[sceRtcGetDayOfWeek(t.year, t.month, t.day)]);
        text_draw_center(F_SMALL, wd, cx, y + (hh - text_height(F_SMALL)) / 2, WHITE);
        char d[8]; snprintf(d, sizeof d, "%d", t.day);
        FontId df = s >= 60 ? F_HEAD : F_TITLE;
        text_draw_center(df, d, cx, y + hh + (s - hh - text_height(df)) / 2, INK);
        break; }
    case 1: /* Remote */
        fill_rrect(x, y, s, s, r, rgba(44, 44, 52, 255));
        stroke_rrect(x, y, s, s, r, rgba(255, 255, 255, 40));
        fill_circle(cx, cy, s / 3, rgba(70, 70, 80, 255));
        stroke_circle(cx, cy, s / 3, rgba(255, 255, 255, 150));
        fill_circle(cx, cy, s / 8, WHITE);
        break;
    case 2: /* Claude */
        fill_rrect(x, y, s, s, r, ORANGE);
        for (int a = 0; a < 4; a++) {
            float ang = a * 3.14159f / 4.f;
            int dx = (int)(cosf(ang) * s * 0.28f), dy = (int)(sinf(ang) * s * 0.28f);
            thick_line(cx - dx, cy - dy, cx + dx, cy + dy, 4, rgba(255, 246, 238, 255));
        }
        break;
    case 3: /* Settings */
        fill_rrect(x, y, s, s, r, rgba(142, 142, 147, 255));
        for (int a = 0; a < 8; a++) {
            float ang = a * 3.14159f / 4.f;
            thick_line(cx + (int)(cosf(ang) * s * .2f), cy + (int)(sinf(ang) * s * .2f),
                       cx + (int)(cosf(ang) * s * .34f), cy + (int)(sinf(ang) * s * .34f), 5, rgba(58, 58, 60, 255));
        }
        fill_circle(cx, cy, s / 4, rgba(58, 58, 60, 255));
        fill_circle(cx, cy, s / 9, rgba(142, 142, 147, 255));
        break;
    case 5: /* Music */
        fill_rrect(x, y, s, s, r, rgba(255, 55, 95, 255));
        fill_rrect(x, y + s / 2, s, s / 2, r, rgba(250, 45, 120, 255));
        fill_rect(x, y + s / 2, s, s / 4, rgba(250, 45, 120, 255));
        fill_circle(cx - s / 8, cy + s / 7, s / 9 + 1, WHITE);
        fill_circle(cx + s / 5, cy + s / 10, s / 9 + 1, WHITE);
        thick_line(cx - s / 8 + s / 9, cy + s / 7, cx - s / 8 + s / 9, cy - s / 4, 2, WHITE);
        thick_line(cx + s / 5 + s / 9, cy + s / 10, cx + s / 5 + s / 9, cy - s / 3 + 2, 2, WHITE);
        thick_line(cx - s / 8 + s / 9, cy - s / 4, cx + s / 5 + s / 9, cy - s / 3 + 2, 3, WHITE);
        break;
    case 4: /* Games */
        fill_rrect(x, y, s, s, r, rgba(94, 92, 230, 255));
        fill_rrect(x + s / 8, cy - s / 6, s - s / 4, s / 3 + 2, s / 6, rgba(255, 255, 255, 240));
        fill_rect(x + s / 4 - 1, cy - 1, s / 5, 3, rgba(94, 92, 230, 255));
        fill_rect(x + s / 4 + s / 10 - 2, cy - s / 10, 3, s / 5, rgba(94, 92, 230, 255));
        fill_circle(x + s - s / 3, cy - 2, 2, rgba(255, 69, 58, 255));
        fill_circle(x + s - s / 4 + 1, cy + 3, 2, rgba(48, 209, 88, 255));
        break;
    }
}

static const char *APP_NAMES[] = { "Today", "Remote", "Claude", "Settings", "Games", "Music" };

/* ---------- images -> textures ---------- */
/* Decode an image and scale it down (area average) to fit w x h. square=1
   stretches to exactly w x h. PSP textures must be <= 512px, hence the scaling. */
static SDL_Texture *tex_scaled(const unsigned char *bytes, int len, int w, int h, int square) {
    SDL_Surface *img = IMG_Load_RW(SDL_RWFromConstMem(bytes, len), 1);
    if (!img) return NULL;
    if (!square) {
        if (img->w * h > img->h * w) h = img->h * w / img->w; else w = img->w * h / img->h;
        if (w > img->w || h > img->h) { w = img->w; h = img->h; }
        if (w < 1) w = 1;
        if (h < 1) h = 1;
    }
    SDL_Surface *dst = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ABGR8888);
    SDL_Texture *t = NULL;
    SDL_Surface *src = dst ? SDL_ConvertSurfaceFormat(img, SDL_PIXELFORMAT_ABGR8888, 0) : NULL;
    if (src) {
        const Uint8 *sp = src->pixels; Uint8 *dp = dst->pixels;
        for (int y = 0; y < h; y++) {
            int y0 = y * src->h / h, y1 = (y + 1) * src->h / h; if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < w; x++) {
                int x0 = x * src->w / w, x1 = (x + 1) * src->w / w; if (x1 <= x0) x1 = x0 + 1;
                unsigned acc[4] = { 0, 0, 0, 0 }, n = 0;
                for (int yy = y0; yy < y1; yy++) {
                    const Uint8 *row = sp + yy * src->pitch + x0 * 4;
                    for (int xx = x0; xx < x1; xx++, row += 4) { acc[0] += row[0]; acc[1] += row[1]; acc[2] += row[2]; acc[3] += row[3]; n++; }
                }
                Uint8 *o = dp + y * dst->pitch + x * 4;
                for (int c = 0; c < 4; c++) o[c] = (Uint8)(acc[c] / n);
            }
        }
        SDL_FreeSurface(src);
        t = SDL_CreateTextureFromSurface(g_ren, dst);
    }
    if (dst) SDL_FreeSurface(dst);
    SDL_FreeSurface(img);
    return t;
}
static SDL_Texture *tex_from_image(const unsigned char *bytes, int len, int size) { return tex_scaled(bytes, len, size, size, 1); }
static int art_budget;   /* decode at most one image per frame to keep scrolling smooth */

/* ---------- game library glue ---------- */
#define MAX_RECENT 20
static char recents[MAX_RECENT][192];
static int nrecent;
static Game *recent_g[MAX_RECENT];
static int nrecent_g;

static void resolve_recents(void) {
    nrecent_g = 0;
    if (!library_ready()) return;
    for (int i = 0; i < nrecent; i++) { Game *g = library_find_src(recents[i]); if (g) recent_g[nrecent_g++] = g; }
}

static void save_recent(const Game *g) {
    int j = 0;
    char keep[MAX_RECENT][192];
    snprintf(keep[j++], 192, "%s", g->src);
    for (int i = 0; i < nrecent && j < MAX_RECENT; i++) if (strcasecmp(recents[i], g->src)) snprintf(keep[j++], 192, "%s", recents[i]);
    memcpy(recents, keep, sizeof keep); nrecent = j;
    char p[200]; snprintf(p, sizeof p, "%srecent.txt", data_dir);
    FILE *f = fopen(p, "w");
    if (f) { for (int i = 0; i < nrecent; i++) fprintf(f, "%s\n", recents[i]); fclose(f); }
    resolve_recents();
}
static void load_recent(void) {
    char p[200]; snprintf(p, sizeof p, "%srecent.txt", data_dir);
    FILE *f = fopen(p, "r"); if (!f) return;
    char line[256];
    while (nrecent < MAX_RECENT && fgets(line, sizeof line, f)) {
        char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
        if (line[0]) snprintf(recents[nrecent++], 192, "%s", line);
    }
    fclose(f);
}

static Rgba console_rgba(int c, Uint8 a) { return rgba(CONSOLES[c].r, CONSOLES[c].g, CONSOLES[c].b, a); }
/* A console-coloured tile that darkens gently towards the bottom. */
static void console_tile(int c, int x, int y, int w, int h, int r) {
    fill_rrect(x, y, w, h, r, console_rgba(c, 255));
    for (int k = 1; k < 6; k++) fill_rrect(x, y + h * k / 6, w, h - h * k / 6, r, rgba(0, 0, 0, 9));
}

static SDL_Texture *game_tex(Game *g) {
    if (g->tex) return (SDL_Texture *)g->tex;
    if (!library_icon(g) || art_budget <= 0) return NULL;
    art_budget--;
    if (g->kind == K_ROM) g->tex = tex_scaled(g->icon, g->icon_len, 160, 160, 0);   /* box art: keep its shape */
    else { SDL_RWops *rw = SDL_RWFromConstMem(g->icon, g->icon_len); g->tex = IMG_LoadTexture_RW(g_ren, rw, 1); }
    library_icon_done(g);                 /* bytes no longer needed */
    return (SDL_Texture *)g->tex;
}
static void game_tex_drop(Game *g) {
    if (g->tex) { SDL_DestroyTexture((SDL_Texture *)g->tex); g->tex = NULL; }
    library_icon_forget(g);
}

/* Icon / box art (or a styled placeholder) in a box. */
static void draw_game_art(Game *g, int x, int y, int w, int h) {
    SDL_Texture *t = game_tex(g);
    if (t && g->kind != K_ROM) { SDL_Rect d = { x, y, w, h }; SDL_RenderCopy(g_ren, t, NULL, &d); return; }
    if (t) {                               /* box art: letterbox on the console colour */
        int tw, th; SDL_QueryTexture(t, NULL, NULL, &tw, &th);
        fill_rrect(x, y, w, h, 8, console_rgba(g->console, 120));
        int dw = w, dh = th * w / tw;
        if (dh > h) { dh = h; dw = tw * h / th; }
        SDL_Rect d = { x + (w - dw) / 2, y + (h - dh) / 2, dw, dh };
        SDL_RenderCopy(g_ren, t, NULL, &d);
        return;
    }
    console_tile(g->console, x, y, w, h, 8);
    if (h >= 100) {
        int lh = text_draw_wrapped(F_TITLE, g->title, x + 12, y + 14, w - 24, WHITE, 1);
        (void)lh;
        text_draw(F_SMALL, CONSOLES[g->console].name, x + 12, y + h - 22, DIM);
        return;
    }
    char line[96]; text_fit(F_BODY_B, g->title, w - 14, line, sizeof line);
    text_draw(F_BODY_B, line, x + 7, y + h / 2 - 13, WHITE);
    text_draw(F_SMALL, CONSOLES[g->console].shortname, x + 7, y + h / 2 + 4, DIM);
}

static char launch_msg[200], launch_sub[200];
static Game *launch_pending;
static const char *launch_core, *launch_argv0;
static int launch_frames, launch_blocked, launch_nosave;

static void start_game(Game *g) {
    launch_core = launch_argv0 = NULL; launch_blocked = 0; launch_nosave = 0; launch_sub[0] = 0;
    launch_frames = 0;
    if (g->kind == K_ROM) {
        Game *fb;
        if (library_rom_launcher(g->console, &launch_core, &launch_argv0, &fb)) {
            snprintf(launch_msg, sizeof launch_msg, "Starting %s…", g->title);
        } else if (fb) {
            snprintf(launch_msg, sizeof launch_msg, "Opening %s…", fb->title);
            snprintf(launch_sub, sizeof launch_sub, "Pick \"%s\" from its menu.", g->title);
            save_recent(g);          /* remember the ROM, not the emulator */
            launch_nosave = 1;
            g = fb;
        } else {
            launch_blocked = 1;
            snprintf(launch_msg, sizeof launch_msg, "Nothing installed can play %s games", CONSOLES[g->console].name);
            snprintf(launch_sub, sizeof launch_sub, library_has_retroarch()
                     ? "RetroArch is installed but has no core for this console."
                     : "Install RetroArch for PSP to play ROMs from here.");
        }
    } else snprintf(launch_msg, sizeof launch_msg, "Starting %s…", g->title);
    launch_pending = g;
}

static void draw_launch_overlay(void) {
    if (!launch_pending) return;
    fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 200));
    text_draw_center(F_TITLE, launch_msg, 240, launch_sub[0] ? 112 : 124, WHITE);
    if (launch_sub[0]) text_draw_center(F_BODY, launch_sub, 240, 140, DIM);
    if (launch_blocked) {
        text_draw_center(F_SMALL, "Press ○ to go back", 240, 172, FAINT);
        if (launch_frames++ > 0 && (P(CIRCLE) || P(CROSS))) launch_pending = NULL;
        return;
    }
    /* draw the message for a couple of frames, then hand over to ARK */
    if (++launch_frames == 3) {
        int r;
        if (!launch_nosave) save_recent(launch_pending);
        if (launch_pending->kind == K_ROM && launch_core) {
            /* a RetroArch core (not an emulator app): keep its settings right for the PSP */
            if (g_cfg.tune && launch_argv0 != launch_core) {
#ifdef __PSP__
                retro_tune("ms0:/PSP/RETROARCH/", launch_core);
#else
                retro_tune("ms0/PSP/RETROARCH/", launch_core);
#endif
            }
            r = launch_rom(launch_core, launch_argv0, launch_pending->path);
        }
        else r = launch_game(launch_pending);
        if (r < 0) { snprintf(launch_msg, sizeof launch_msg, "Couldn't start that. Press ○."); launch_sub[0] = 0; }
    }
    if (launch_frames > 3 && P(CIRCLE)) launch_pending = NULL;
}


/* defined with the Games screens below */
static void build_shelves(void);
static int game_total(void);
static void fmt_count(char *out, int len, int n);
static int nshelves;

/* ---------- "Play with" picker ---------- */
static int pick_console = -1, pick_n, pick_sel;
static LaunchOpt pick_opts[8];
static char how_cache[C_COUNT][96];

static void save_choices(void) {
    char p[200]; snprintf(p, sizeof p, "%semulators.txt", data_dir);
    FILE *f = fopen(p, "w");
    if (!f) return;
    for (int c = 0; c < C_COUNT; c++) if (library_choice(c)[0]) fprintf(f, "%s=%s\n", CONSOLES[c].shortname, library_choice(c));
    fclose(f);
}
static void load_choices(void) {
    char p[200]; snprintf(p, sizeof p, "%semulators.txt", data_dir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[360];
    while (fgets(line, sizeof line, f)) {
        char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        for (int c = 0; c < C_COUNT; c++) if (!strcasecmp(line, CONSOLES[c].shortname)) library_set_choice(c, eq + 1);
    }
    fclose(f);
}

/* "Plays in snes9x2002 · Fastest" — how a game will open. Cached per console. */
static const char *how_text(Game *g) {
    if (g->kind != K_ROM) return g->kind == K_EMU ? "Emulator" : g->kind == K_APP ? "App" : CONSOLES[g->console].name;
    if (!library_ready()) return "";
    char *h = how_cache[g->console];
    if (h[0]) return h;
    const char *core, *argv0; Game *fb;
    if (library_rom_launcher(g->console, &core, &argv0, &fb)) {
        LaunchOpt o[8]; int n = library_launch_options(g->console, o, 8);
        for (int i = 0; i < n; i++) if (!strcmp(o[i].key, core)) { snprintf(h, 96, "Plays in %s · %s", o[i].label, o[i].note); return h; }
        const char *slash = strrchr(core, '/');
        char name[64]; snprintf(name, sizeof name, "%s", slash ? slash + 1 : core);
        char *u = strstr(name, "_libretro"); if (u) *u = 0; else { char *d = strrchr(name, '.'); if (d) *d = 0; }
        snprintf(h, 96, "Plays in %s", name);
    } else if (fb) snprintf(h, 96, "Opens %s", fb->title);
    else snprintf(h, 96, "No emulator for this yet");
    return h;
}

static void open_picker(int console) {
    if (console < 0 || console >= C_COUNT || console == C_PSP || console == C_PS1 || console == C_EMUS || console == C_APPS) return;
    pick_n = library_launch_options(console, pick_opts, 7);
    pick_console = console;
    pick_sel = 0;
    for (int i = 0; i < pick_n; i++) if (!strcmp(pick_opts[i].key, library_choice(console))) pick_sel = i + 1;
}

static void focus_ring(int x, int y, int w, int h, int r) {
    stroke_rrect(x - 3, y - 3, w + 6, h + 6, r + 3, WHITE);
    stroke_rrect(x - 4, y - 4, w + 8, h + 8, r + 4, WHITE);
}

static void draw_picker(void) {
    if (pick_console < 0) return;
    fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 170));
    int rows = pick_n + 1, rh = 30, w = 320, h = 52 + rows * rh + 10;
    int x = (SCREEN_W - w) / 2, y = (SCREEN_H - 22 - h) / 2;
    fill_rrect(x, y, w, h, 16, rgba(22, 26, 40, 245)); stroke_rrect(x, y, w, h, 16, EDGE);
    char t[80]; snprintf(t, sizeof t, "Play %s games with", CONSOLES[pick_console].name);
    text_draw(F_BODY_B, t, x + 16, y + 12, WHITE);
    text_draw(F_SMALL, "Your pick is remembered for this console.", x + 16, y + 30, FAINT);
    for (int i = 0; i < rows; i++) {
        int ry = y + 52 + i * rh, on = i == pick_sel;
        const char *label = i ? pick_opts[i - 1].label : "Automatic";
        const char *note = i ? pick_opts[i - 1].note : "Pocket picks the fastest";
        int cur = i ? !strcmp(pick_opts[i - 1].key, library_choice(pick_console)) : !library_choice(pick_console)[0];
        if (on) fill_rrect(x + 8, ry, w - 16, rh - 3, 9, WHITE);
        Rgba fg = on ? INK : WHITE, sub = on ? rgba(28, 28, 30, 170) : DIM;
        char line[64]; text_fit(F_BODY_B, label, 120, line, sizeof line);
        text_draw(F_BODY_B, line, x + 20, ry + 6, fg);
        text_fit(F_SMALL, note, 136, line, sizeof line);
        text_draw(F_SMALL, line, x + 146, ry + 8, sub);
        if (cur) { thick_line(x + w - 34, ry + 14, x + w - 29, ry + 19, 2, on ? INK : BLUE); thick_line(x + w - 29, ry + 19, x + w - 20, ry + 8, 2, on ? INK : BLUE); }
    }
    if (!pick_n) text_draw(F_SMALL, "Nothing installed plays these yet.", x + 20, y + 52 + rh + 6, DIM);
    fill_rect(0, SCREEN_H - 24, SCREEN_W, 24, rgba(0, 0, 0, 230));   /* cover the screen's own hints */
    const char *hb[][2] = { { "x", "Use this" }, { "o", "Cancel" } };
    hint_bar(hb, 2);
}

/* Returns 1 while the picker is open (it takes the input). */
static int update_picker(void) {
    if (pick_console < 0) return 0;
    if (P(UP) && pick_sel > 0) pick_sel--;
    if (P(DOWN) && pick_sel < pick_n) pick_sel++;
    if (P(CROSS)) {
        library_set_choice(pick_console, pick_sel ? pick_opts[pick_sel - 1].key : "");
        how_cache[pick_console][0] = 0;
        save_choices();
        pick_console = -1;
    } else if (P(CIRCLE)) pick_console = -1;
    return 1;
}

/* ---------- HOME ---------- */
/* A console-style home: a row of tiles along the top (your recent games, or
   your apps), the focused one's artwork filling the screen behind, and its
   title with a big Play button. L / R switch between Games and Apps. */
static const int HOME_APPS[] = { A_MUSIC, A_TODAY, A_REMOTE, A_CLAUDE, A_SETTINGS };
#define NHOME_APPS 5
#define HT_S 50          /* tile */
#define HT_B 70          /* focused tile */
#define HT_GAP 8
#define HT_Y 30
#define HOME_MAX_GAMES 12
static int home_tab, home_sel[2];
static float home_scroll[2];
static Game *hero_g, *hero_prev;
static float hero_t = 1.f;

static int home_count(void) {
    if (home_tab == 1) return NHOME_APPS;
    return (nrecent_g < HOME_MAX_GAMES ? nrecent_g : HOME_MAX_GAMES) + 1;   /* + Game Library */
}
/* Focused recent game, or NULL on the Game Library tile / Apps tab. */
static Game *home_game(void) {
    if (home_tab != 0) return NULL;
    int n = home_count() - 1;
    return home_sel[0] < n ? recent_g[home_sel[0]] : NULL;
}

/* Artwork covering the screen, softened by drawing it a few times slightly
   offset, then darkened so white text on top always reads. */
static void hero_art(Game *g, Uint8 alpha) {
    SDL_Texture *t = g ? (SDL_Texture *)g->tex : NULL;
    if (!t || !alpha) return;
    int tw, th; SDL_QueryTexture(t, NULL, NULL, &tw, &th);
    if (tw < 2 || th < 2) return;
    float sc = fmaxf(480.f / tw, 272.f / th);
    SDL_Rect src = { 0, 0, (int)(480 / sc), (int)(272 / sc) };
    src.x = (tw - src.w) / 2; src.y = (th - src.h) / 3;
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    static const int off[5][2] = { { 0, 0 }, { -9, -4 }, { 9, 4 }, { -6, 7 }, { 6, -7 } };
    for (int i = 0; i < 5; i++) {
        SDL_SetTextureAlphaMod(t, (Uint8)(alpha * (i ? 0.30f : 0.55f)));
        SDL_Rect d = { off[i][0] - 12, off[i][1] - 8, 504, 288 };
        SDL_RenderCopy(g_ren, t, &src, &d);
    }
    SDL_SetTextureAlphaMod(t, 255);
}

static void hero_shade(Rgba tint) {
    fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(tint.r / 4, tint.g / 4, tint.b / 4 + 8, 110));
    for (int i = 0; i < 14; i++) {                 /* darker towards the bottom, where the text is */
        int y = 96 + i * 13;
        fill_rect(0, y, SCREEN_W, SCREEN_H - y, rgba(4, 8, 22, 15));
    }
    for (int i = 0; i < 8; i++) fill_rect(0, 110, 300 - i * 34, SCREEN_H - 110, rgba(4, 8, 22, 12));
    fill_rect(0, 0, SCREEN_W, 24, rgba(0, 0, 0, 60));
}

static void draw_tile_art(Game *g, int x, int y, int s) {
    SDL_Texture *t = game_tex(g);
    if (!t) { console_tile(g->console, x, y, s, s, 8); char l[8]; snprintf(l, sizeof l, "%s", CONSOLES[g->console].shortname);
              text_draw_center(F_SMALL, l, x + s / 2, y + s / 2 - 7, rgba(255, 255, 255, 200)); return; }
    int tw, th; SDL_QueryTexture(t, NULL, NULL, &tw, &th);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    /* fill the square with the art (cropped, faint), then the whole art on top */
    SDL_Rect src = { 0, 0, tw, th };
    if (tw > th) { src.w = th; src.x = (tw - th) / 2; } else { src.h = tw; src.y = (th - tw) / 2; }
    SDL_Rect d = { x, y, s, s };
    fill_rect(x, y, s, s, rgba(10, 12, 20, 255));
    SDL_SetTextureAlphaMod(t, 90); SDL_RenderCopy(g_ren, t, &src, &d); SDL_SetTextureAlphaMod(t, 255);
    int dw = s, dh = th * s / tw;
    if (dh > s) { dh = s; dw = tw * s / th; }
    SDL_Rect f = { x + (s - dw) / 2, y + (s - dh) / 2, dw, dh };
    SDL_RenderCopy(g_ren, t, NULL, &f);
}

static void draw_library_tile(int x, int y, int s) {
    fill_rrect(x, y, s, s, 9, rgba(255, 255, 255, 34)); stroke_rrect(x, y, s, s, 9, EDGE);
    int c = s / 5, g = s / 12, ox = x + (s - 3 * c - 2 * g) / 2, oy = y + (s - 3 * c - 2 * g) / 2;
    for (int i = 0; i < 9; i++) fill_rrect(ox + (i % 3) * (c + g), oy + (i / 3) * (c + g), c, c, 2, rgba(255, 255, 255, 220));
}

static void play_button(int x, int y, const char *label) {
    int w = text_width(F_BODY_B, label) + 56;
    fill_rrect(x, y, w, 30, 15, WHITE);
    text_draw(F_BODY_B, label, x + 30, y + 6, INK);
    /* the × glyph, in ink */
    int cx = x + 17, cy = y + 15;
    thick_line(cx - 4, cy - 4, cx + 4, cy + 4, 2, INK); thick_line(cx - 4, cy + 4, cx + 4, cy - 4, 2, INK);
}
static void more_button(int x, int y) {
    fill_circle(x + 15, y + 15, 15, rgba(255, 255, 255, 46));
    for (int i = -1; i <= 1; i++) fill_circle(x + 15 + i * 6, y + 15, 2, WHITE);
}

static void life_cards(void) {
    int x = 314, w = 150;
    fill_rrect(x, 132, w, 48, 12, rgba(10, 14, 30, 150)); stroke_rrect(x, 132, w, 48, 12, EDGE);
    if (today.loaded && today.temp[0]) {
        text_draw(F_TITLE, today.temp, x + 12, 138, WHITE);
        char c[48]; text_fit(F_SMALL, today.cond, w - 70, c, sizeof c);
        text_draw_right(F_SMALL, c, x + w - 12, 141, DIM);
        text_draw_right(F_SMALL, today.hilo, x + w - 12, 157, FAINT);
    } else text_draw(F_SMALL, !bridge_setup ? "Bridge not set up" : today.err[0] ? "Bridge offline" : "Loading weather…", x + 12, 148, DIM);
    fill_rrect(x, 186, w, 48, 12, rgba(10, 14, 30, 150)); stroke_rrect(x, 186, w, 48, 12, EDGE);
    text_draw(F_SMALL, "UP NEXT", x + 12, 191, FAINT);
    char line[96];
    if (today.nev > 0) {
        text_fit(F_BODY_B, today.ev[0].title, w - 24, line, sizeof line);
        text_draw(F_BODY_B, line, x + 12, 205, WHITE);
        text_draw_right(F_SMALL, today.ev[0].time, x + w - 12, 191, BLUE);
    } else text_draw(F_SMALL, today.loaded ? "Nothing else today" : "—", x + 12, 208, DIM);
}

static void draw_home(void) {
    art_budget = 1;
    int n = home_count();
    if (home_sel[home_tab] >= n) home_sel[home_tab] = n - 1;
    int sel = home_sel[home_tab];

    /* backdrop: the focused game's art, cross-faded */
    Game *g = home_game();
    if (g != hero_g) { hero_prev = hero_g; hero_g = g; hero_t = 0; }
    if (hero_t < 1.f) hero_t = fminf(1.f, hero_t + 0.08f);
    if (g) game_tex(g);
    Rgba tint = g ? console_rgba(g->console, 255) : home_tab ? rgba(40, 60, 140, 255) : rgba(30, 50, 120, 255);
    if (home_tab == 1) {
        static const Rgba APPC[] = { { 255, 55, 95, 255 }, { 255, 69, 58, 255 }, { 90, 90, 110, 255 }, { 217, 119, 87, 255 }, { 142, 142, 147, 255 } };
        tint = APPC[sel];
        for (int i = 0; i < 10; i++) fill_rect(0, 0, SCREEN_W, 150 - i * 12, rgba(tint.r, tint.g, tint.b, 10));
    }
    if (hero_prev && hero_t < 1.f) hero_art(hero_prev, (Uint8)(255 * (1.f - hero_t)));
    hero_art(g, (Uint8)(255 * hero_t));
    hero_shade(tint);

    /* top bar: tabs, clock, Wi-Fi, battery */
    draw_status_bar(0);
    text_draw(F_BODY_B, "Games", 16, 4, home_tab == 0 ? WHITE : FAINT);
    text_draw(F_BODY_B, "Apps", 16 + text_width(F_BODY_B, "Games") + 16, 4, home_tab == 1 ? WHITE : FAINT);
    ScePspDateTime t; now_time(&t);
    char clk[16]; fmt_clock(clk, sizeof clk, &t);
    text_draw_right(F_BODY_B, clk, SCREEN_W - 104, 4, WHITE);

    /* tile row */
    float target = sel > 3 ? (sel - 3) * (float)(HT_S + HT_GAP) : 0;
    home_scroll[home_tab] += (target - home_scroll[home_tab]) * 0.3f;
    int x = 16 - (int)home_scroll[home_tab];
    for (int i = 0; i < n; i++) {
        int on = i == sel, s = on ? HT_B : HT_S, y = on ? HT_Y : HT_Y + (HT_B - HT_S) / 2;
        const char *name; char buf[96];
        if (home_tab == 1) name = APP_NAMES[HOME_APPS[i]];
        else if (i < n - 1) name = recent_g[i]->title;
        else name = "Game Library";
        if (x + s > -10 && x < SCREEN_W + 10) {
            if (home_tab == 1) draw_icon(HOME_APPS[i], x, y, s);
            else if (i < n - 1) draw_tile_art(recent_g[i], x, y, s);
            else draw_library_tile(x, y, s);
            if (on) focus_ring(x, y, s, s, home_tab == 1 ? s / 4 : 8);
        } else if (home_tab == 0 && i < n - 1) game_tex_drop(recent_g[i]);
        x += s + HT_GAP;
        if (on) {                                  /* its name sits beside it */
            text_fit(F_BODY_B, name, 150, buf, sizeof buf);
            text_draw(F_BODY_B, buf, x + 4, HT_Y + HT_B / 2 - 9, WHITE);
            x += text_width(F_BODY_B, buf) + 22;
        }
    }

    /* the focused item */
    char line[120];
    if (home_tab == 0 && g) {
        text_draw(F_SMALL, CONSOLES[g->console].name, 18, 122, FAINT);
        text_fit(F_HEAD, g->title, 290, line, sizeof line);
        text_draw(F_HEAD, line, 16, 136, WHITE);
        text_fit(F_SMALL, how_text(g), 290, line, sizeof line);
        text_draw(F_SMALL, line, 18, 170, DIM);
        play_button(16, 196, "Play");
        if (g->kind == K_ROM) more_button(16 + text_width(F_BODY_B, "Play") + 66, 196);
    } else if (home_tab == 0) {
        text_draw(F_SMALL, "ALL YOUR GAMES", 18, 122, FAINT);
        text_draw(F_HEAD, "Game Library", 16, 136, WHITE);
        if (library_ready()) {
            build_shelves();
            char cnt[40]; fmt_count(cnt, sizeof cnt, game_total());
            snprintf(line, sizeof line, "%s · %d %s", cnt, nshelves, nshelves == 1 ? "shelf" : "shelves");
        } else snprintf(line, sizeof line, "Finding your games… %d so far", library_progress());
        text_draw(F_SMALL, nrecent_g || !library_ready() ? line : "Play something and it shows up here.", 18, 170, DIM);
        play_button(16, 196, "Open");
    } else {
        static const char *SUB[] = { "Your music, and Spotify", "Calendar, reminders, weather", "Your TCL TV", "Ask anything", "Wi-Fi, bridge, wallpaper" };
        text_draw(F_SMALL, "APP", 18, 122, FAINT);
        text_draw(F_HEAD, APP_NAMES[HOME_APPS[sel]], 16, 136, WHITE);
        const char *sub = SUB[sel];
        int ti = music_current();
        if (HOME_APPS[sel] == A_MUSIC && ti >= 0) { Track *tr = music_track(ti); snprintf(line, sizeof line, "%s %s · %s", music_playing() ? "Playing" : "Paused", tr->title, tr->artist); sub = line; }
        char fit[120]; text_fit(F_SMALL, sub, 290, fit, sizeof fit);
        text_draw(F_SMALL, fit, 18, 170, DIM);
        play_button(16, 196, "Open");
    }
    life_cards();

    if (home_tab == 0 && g && g->kind == K_ROM) {
        const char *h[][2] = { { "x", "Play" }, { "s", "Play with" }, { "-", "L / R  Games · Apps" } };
        hint_bar(h, 3);
    } else {
        const char *h[][2] = { { "x", home_tab == 0 && g ? "Play" : "Open" }, { "-", "L / R  Games · Apps" } };
        hint_bar(h, 2);
    }
}

static void open_app(int app) {
    screen = APP_SCREEN[app]; anim_t = 0;
    if (screen == S_TODAY) fetch_today();
    if (screen == S_SETTINGS) job_submit(T_PING, "GET", "/ping", NULL, 0, NULL);
}

static void update_home(void) {
    if (P(LTRIGGER) && home_tab != 0) { home_tab = 0; return; }
    if (P(RTRIGGER) && home_tab != 1) { home_tab = 1; return; }
    int n = home_count(), *sel = &home_sel[home_tab];
    if (P(LEFT) && *sel > 0) (*sel)--;
    if (P(RIGHT) && *sel < n - 1) (*sel)++;
    Game *g = home_game();
    if (P(SQUARE) && g && g->kind == K_ROM) open_picker(g->console);
    if (P(CROSS)) {
        if (g) start_game(g);
        else if (home_tab == 0) { screen = S_GAMES; anim_t = 0; }
        else open_app(HOME_APPS[*sel]);
    }
}

/* ---------- common header ---------- */
static void header(const char *title, const char *sub) {
    draw_status_bar(1);
    text_draw(F_HEAD, title, 16, 20, WHITE);
    if (sub) text_draw(F_BODY, sub, 18 + text_width(F_HEAD, title) + 10, 31, FAINT);
}

/* ---------- TODAY ---------- */
static void draw_today(void) {
    header("Today", today.loaded ? NULL : (today.err[0] ? today.err : "Loading…"));

    fill_rrect(14, 56, 200, 84, 16, GLASS); stroke_rrect(14, 56, 200, 84, 16, EDGE);
    text_draw(F_SMALL, "WEATHER", 28, 64, FAINT);
    if (today.temp[0]) {
        text_draw(F_HEAD, today.temp, 28, 80, WHITE);
        text_draw(F_BODY, today.cond, 28, 112, DIM);
        text_draw_right(F_SMALL, today.hilo, 200, 88, FAINT);
    }

    fill_rrect(14, 148, 200, 98, 16, GLASS); stroke_rrect(14, 148, 200, 98, 16, EDGE);
    text_draw(F_SMALL, "CALENDAR", 28, 156, FAINT);
    if (!today.nev) text_draw(F_BODY, "No more events today", 28, 176, DIM);
    SDL_Rect evclip = { 14, 148, 196, 98 };
    SDL_RenderSetClipRect(g_ren, &evclip);
    for (int i = 0; i < today.nev && i < 3; i++) {
        int y = 174 + i * 22;
        fill_rect(28, y + 2, 3, 14, BLUE);
        text_draw(F_BODY_B, today.ev[i].time, 36, y, BLUE);
        text_draw(F_BODY, today.ev[i].title, 104, y, WHITE);
    }
    SDL_RenderSetClipRect(g_ren, NULL);

    fill_rrect(222, 56, 244, 190, 16, GLASS); stroke_rrect(222, 56, 244, 190, 16, EDGE);
    text_draw(F_SMALL, "REMINDERS", 236, 64, FAINT);
    if (!today.ntd) text_draw(F_BODY, "All clear. Press △ to add one.", 236, 84, DIM);
    const int rows = 7;
    if (today.focus < today.scroll) today.scroll = today.focus;
    if (today.focus >= today.scroll + rows) today.scroll = today.focus - rows + 1;
    for (int i = today.scroll; i < today.ntd && i < today.scroll + rows; i++) {
        int y = 80 + (i - today.scroll) * 23;
        if (i == today.focus) fill_rrect(228, y - 2, 232, 22, 8, GLASS_HI);
        if (today.td[i].done) { fill_circle(244, y + 9, 7, ORANGE); thick_line(240, y + 9, 243, y + 12, 2, WHITE); thick_line(243, y + 12, 248, y + 6, 2, WHITE); }
        else stroke_circle(244, y + 9, 7, rgba(255, 255, 255, 120));
        text_draw(F_BODY, today.td[i].text, 258, y + 1, today.td[i].done ? FAINT : WHITE);
    }

    const char *h[][2] = { { "x", "Done" }, { "t", "New" }, { "s", "Refresh" }, { "o", "Home" } };
    hint_bar(h, 4);
}

static void update_today(void) {
    if (P(CIRCLE)) { screen = S_HOME; return; }
    if (P(UP) && today.focus > 0) today.focus--;
    if (P(DOWN) && today.focus < today.ntd - 1) today.focus++;
    if (P(SQUARE)) fetch_today();
    if (P(CROSS) && today.ntd) {
        char path[64]; url_int(path, sizeof path, "/todo/toggle?id=%d", today.td[today.focus].id);
        today.td[today.focus].done ^= 1;           /* optimistic */
        job_submit(T_TODO, "GET", path, NULL, 0, NULL);
    }
    if (P(TRIANGLE)) { input_target = IN_TODO; input_len = 0; input_buf[0] = 0; SDL_StartTextInput(); }
    if (SDL_GetTicks() - today.fetched_at > 5 * 60 * 1000) fetch_today();
}

static void parse_today(const char *body) {
    memset(today.ev, 0, sizeof today.ev); today.nev = 0; today.ntd = 0;
    today.temp[0] = today.cond[0] = today.hilo[0] = 0;
    char *copy = strdup(body), *save = NULL;
    for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *f[4] = { 0 }; int n = 0; char *s2 = NULL;
        for (char *p = strtok_r(line, "\t", &s2); p && n < 4; p = strtok_r(NULL, "\t", &s2)) f[n++] = p;
        if (n == 4 && !strcmp(f[0], "weather")) {
            snprintf(today.temp, sizeof today.temp, "%s", f[1]);
            snprintf(today.cond, sizeof today.cond, "%s", f[2]);
            snprintf(today.hilo, sizeof today.hilo, "%s", f[3]);
        } else if (n == 3 && !strcmp(f[0], "event") && today.nev < 6) {
            snprintf(today.ev[today.nev].time, 16, "%s", f[1]);
            snprintf(today.ev[today.nev].title, 96, "%s", f[2]);
            today.nev++;
        } else if (n == 4 && !strcmp(f[0], "todo") && today.ntd < 24) {
            today.td[today.ntd].id = atoi(f[1]);
            today.td[today.ntd].done = atoi(f[2]);
            snprintf(today.td[today.ntd].text, 96, "%s", f[3]);
            today.ntd++;
        }
    }
    free(copy);
    if (today.focus >= today.ntd) today.focus = today.ntd ? today.ntd - 1 : 0;
    today.loaded = 1; today.err[0] = 0;
}

/* ---------- REMOTE ---------- */
enum { K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_HOME, K_PLAY, K_VOLUP, K_VOLDN, K_POWER, K_MUTE, K_N };
static const char *KEY_PATH[K_N] = { "up", "down", "left", "right", "ok", "back", "home", "playpause", "volup", "voldown", "power", "mute" };
static const char *KEY_NAME[K_N] = { "Up", "Down", "Left", "Right", "OK", "Back", "Home", "Play/Pause", "Volume Up", "Volume Down", "Power", "Mute" };

static void send_key(int k) {
    char path[48]; snprintf(path, sizeof path, "/tv/%s", KEY_PATH[k]);
    job_submit(T_TV, "GET", path, NULL, 0, NULL);
    remote_flash = k; remote_flash_until = SDL_GetTicks() + 180;
    snprintf(remote_status, sizeof remote_status, "%s", KEY_NAME[k]);
}

static void pill_button(int x, int y, int w, const char *label, const char *btnlabel, int lit) {
    fill_rrect(x, y, w, 34, 17, lit ? rgba(255, 255, 255, 90) : GLASS);
    stroke_rrect(x, y, w, 34, 17, EDGE);
    text_draw(F_BODY_B, label, x + 14, y + 4, WHITE);
    text_draw(F_SMALL, btnlabel, x + 14, y + 19, FAINT);
}

static void draw_remote(void) {
    header("Remote", "TCL Frame TV");
    Uint32 now = SDL_GetTicks();
    int lit = now < remote_flash_until ? remote_flash : -1;

    /* status pill */
    int sw = text_width(F_SMALL, remote_status) + 26;
    fill_rrect(SCREEN_W - sw - 14, 26, sw, 18, 9, remote_ok ? GLASS : rgba(255, 69, 58, 90));
    fill_circle(SCREEN_W - sw - 4, 35, 3, remote_ok ? GREEN : RED);
    text_draw(F_SMALL, remote_status, SCREEN_W - sw + 4, 29, DIM);

    /* d-pad */
    int cx = 240, cy = 150, R = 64;
    fill_circle(cx, cy, R, rgba(255, 255, 255, 34));
    stroke_circle(cx, cy, R, EDGE);
    int dirs[4][3] = { { 0, -1, K_UP }, { 0, 1, K_DOWN }, { -1, 0, K_LEFT }, { 1, 0, K_RIGHT } };
    for (int i = 0; i < 4; i++) {
        int px = cx + dirs[i][0] * 44, py = cy + dirs[i][1] * 44;
        if (lit == dirs[i][2]) fill_circle(px, py, 15, rgba(255, 255, 255, 80));
        int ax = dirs[i][0], ay = dirs[i][1];
        /* chevron */
        thick_line(px - ay * 6 - ax * 3, py - ax * 6 - ay * 3, px + ax * 3, py + ay * 3, 2, WHITE);
        thick_line(px + ay * 6 - ax * 3, py + ax * 6 - ay * 3, px + ax * 3, py + ay * 3, 2, WHITE);
    }
    fill_circle(cx, cy, 25, lit == K_OK ? rgba(255, 255, 255, 120) : rgba(255, 255, 255, 60));
    text_draw_center(F_BODY_B, "OK", cx, cy - 8, WHITE);

    pill_button(20, 70, 120, "Back", "○ Circle", lit == K_BACK);
    pill_button(20, 112, 120, "Home", "△ Triangle", lit == K_HOME);
    pill_button(20, 154, 120, "Play / Pause", "□ Square", lit == K_PLAY);
    pill_button(20, 196, 120, "Power", "SELECT", lit == K_POWER);
    pill_button(340, 70, 120, "Volume +", "R trigger", lit == K_VOLUP);
    pill_button(340, 112, 120, "Volume −", "L trigger", lit == K_VOLDN);
    pill_button(340, 154, 120, "Mute", "Hold L + R", lit == K_MUTE);

    text_draw_center(F_SMALL, "D-pad navigates  ·  × selects  ·  START returns home", 240, SCREEN_H - 16, FAINT);
}

static void update_remote(void) {
    if (P(START)) { screen = S_HOME; return; }
    if (P(UP)) send_key(K_UP);
    if (P(DOWN)) send_key(K_DOWN);
    if (P(LEFT)) send_key(K_LEFT);
    if (P(RIGHT)) send_key(K_RIGHT);
    if (P(CROSS)) send_key(K_OK);
    if (P(CIRCLE)) send_key(K_BACK);
    if (P(TRIANGLE)) send_key(K_HOME);
    if (P(SQUARE)) send_key(K_PLAY);
    if (P(SELECT)) send_key(K_POWER);
    if ((btn & PSP_CTRL_LTRIGGER) && (btn & PSP_CTRL_RTRIGGER) && (pressed & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER))) send_key(K_MUTE);
    else {
        if (P(RTRIGGER)) send_key(K_VOLUP);
        if (P(LTRIGGER)) send_key(K_VOLDN);
    }
}

/* ---------- CLAUDE ---------- */
static void draw_claude(void) {
    draw_status_bar(1);
    draw_icon(2, 14, 22, 24);
    text_draw(F_HEAD, "Claude", 46, 20, WHITE);
    const char *st = mic_recording() ? "Listening…" : chat_waiting ? "Thinking…" : NULL;
    if (st) text_draw_right(F_BODY, st, SCREEN_W - 16, 28, ORANGE);

    const int top = 52, bottom = SCREEN_H - 24, maxw = 300;
    SDL_Rect clip = { 0, top, SCREEN_W, bottom - top };
    SDL_RenderSetClipRect(g_ren, &clip);

    if (!nchat && !chat_waiting) {
        text_draw_center(F_TITLE, "Ask me anything.", 240, 112, WHITE);
        text_draw_center(F_BODY, "Press × to type, or hold □ and talk.", 240, 138, DIM);
    } else {
        /* measure total height, then lay out from the bottom */
        int total = 0, gap = 8;
        for (int i = 0; i < nchat; i++) total += text_draw_wrapped(F_BODY, chat[i].text, 0, 0, maxw, WHITE, 0) + 16 + gap;
        if (chat_waiting) total += 30 + gap;
        int view = bottom - top;
        int maxscroll = total > view ? total - view : 0;
        if (chat_scroll > maxscroll) chat_scroll = maxscroll;
        int y = bottom - total + chat_scroll;
        for (int i = 0; i < nchat; i++) {
            int th = text_draw_wrapped(F_BODY, chat[i].text, 0, 0, maxw, WHITE, 0);
            int tw = maxw;
            if (th <= text_height(F_BODY) + 2) tw = text_width(F_BODY, chat[i].text);
            int bh = th + 16, bw = tw + 24;
            if (y + bh >= top && y <= bottom) {
                if (chat[i].role == 0) {
                    int x = SCREEN_W - 14 - bw;
                    fill_rrect(x, y, bw, bh, 14, BLUE);
                    text_draw_wrapped(F_BODY, chat[i].text, x + 12, y + 8, maxw, WHITE, 1);
                } else if (chat[i].role == 1) {
                    fill_rrect(14, y, bw, bh, 14, rgba(255, 255, 255, 40));
                    text_draw_wrapped(F_BODY, chat[i].text, 26, y + 8, maxw, WHITE, 1);
                } else {
                    text_draw_wrapped(F_BODY, chat[i].text, 26, y + 8, maxw, rgba(255, 159, 10, 255), 1);
                }
            }
            y += bh + gap;
        }
        if (chat_waiting) {
            fill_rrect(14, y, 64, 30, 14, rgba(255, 255, 255, 40));
            for (int d = 0; d < 3; d++) {
                float ph = SDL_GetTicks() / 180.f - d * 0.9f;
                int a = 110 + (int)(110 * (0.5f + 0.5f * sinf(ph)));
                fill_circle(32 + d * 14, y + 15, 4, rgba(255, 255, 255, a));
            }
        }
    }
    SDL_RenderSetClipRect(g_ren, NULL);

    if (mic_recording()) {
        fill_rect(0, 52, SCREEN_W, SCREEN_H - 76, rgba(0, 0, 0, 120));
        fill_rrect(130, SCREEN_H - 62, 220, 40, 20, rgba(20, 20, 24, 240));
        fill_circle(152, SCREEN_H - 42, 6, RED);
        float lv = mic_level();
        for (int b = 0; b < 16; b++) {
            float j = 0.35f + 0.65f * fabsf(sinf(SDL_GetTicks() / 90.f + b * 1.7f));
            int h = 4 + (int)(lv * 60 * j); if (h > 26) h = 26;
            fill_rect(172 + b * 10, SCREEN_H - 42 - h / 2, 4, h, WHITE);
        }
    }

    const char *h[][2] = { { "x", "Type" }, { "s", "Hold to talk" }, { "t", "New chat" }, { "o", "Home" } };
    hint_bar(h, 4);
}

static void ask_claude(const char *text) {
    chat_push(0, text);
    chat_waiting = 1;
    job_submit(T_ASK, "POST", "/claude/ask", text, (int)strlen(text), NULL);
}

static void update_claude(void) {
    if (P(CIRCLE) && !mic_recording()) { screen = S_HOME; return; }
    if (P(UP)) chat_scroll += 24;
    if (P(DOWN)) { chat_scroll -= 24; if (chat_scroll < 0) chat_scroll = 0; }
    if (P(TRIANGLE) && !chat_waiting) {
        for (int i = 0; i < nchat; i++) free(chat[i].text);
        nchat = 0; chat_scroll = 0;
        job_submit(T_RESET, "GET", "/claude/reset", NULL, 0, NULL);
    }
    if (P(CROSS) && !chat_waiting) { input_target = IN_CLAUDE; input_len = 0; input_buf[0] = 0; SDL_StartTextInput(); }
    if (P(SQUARE) && !chat_waiting) mic_start();
    if ((released & PSP_CTRL_SQUARE) && mic_recording()) mic_stop();

    short *pcm; int bytes;
    if (mic_take(&pcm, &bytes)) {
        if (bytes > MIC_RATE / 2 * 2) {          /* ignore taps under 0.5 s */
            chat_waiting = 1;
            job_submit(T_VOICE, "POST", "/claude/voice", pcm, bytes, "audio/L16; rate=11025");
        }
        free(pcm);
    }
}

/* ---------- GAMES ---------- */
/* Two levels: a home (Recently Played + a card per console) and a shelf per
   console. PSP/PS1/Emulators/Apps shelves are icon grids; ROM shelves are an
   A–Z list with box art beside it, which works far better for hundreds of ROMs. */
enum { GV_HOME, GV_SHELF };
static int gv = GV_HOME;
static int *shelf[C_COUNT], shelf_n[C_COUNT];
static int shelves[C_COUNT], nshelves, shelves_built;
static int gh_row;                 /* 0 = recents, 1 = console cards */
static int gh_recent, gh_card;
static float gh_scroll, gh_rscroll;
static int g_con;                  /* current shelf's console */
static int g_sel[C_COUNT];
static float g_scroll;
static Game *g_preview;

static void build_shelves(void) {
    if (shelves_built || !library_ready()) return;
    for (int c = 0; c < C_COUNT; c++) { shelf_n[c] = 0; free(shelf[c]); shelf[c] = NULL; }
    int n = library_count();
    for (int i = 0; i < n; i++) shelf_n[library_get(i)->console]++;
    for (int c = 0; c < C_COUNT; c++) { if (shelf_n[c]) shelf[c] = malloc(shelf_n[c] * sizeof(int)); shelf_n[c] = 0; }
    for (int i = 0; i < n; i++) { int c = library_get(i)->console; if (shelf[c]) shelf[c][shelf_n[c]++] = i; }
    nshelves = 0;
    for (int c = 0; c < C_COUNT; c++) if (shelf_n[c]) shelves[nshelves++] = c;
    resolve_recents();
    gh_row = nrecent_g ? 0 : 1;
    shelves_built = 1;
}

static int is_grid_shelf(int c) { return c == C_PSP || c == C_PS1 || c == C_EMUS || c == C_APPS; }

static void fmt_count(char *out, int len, int n) {
    if (n >= 1000) snprintf(out, len, "%d,%03d %s", n / 1000, n % 1000, "games");
    else snprintf(out, len, n == 1 ? "%d game" : "%d games", n);
}

static int game_total(void) {
    int t = 0;
    for (int c = 0; c < C_COUNT; c++) if (c != C_EMUS && c != C_APPS) t += shelf_n[c];
    return t;
}

/* -- home -- */
#define GH_TW 92
#define GH_TH 51
#define GH_CW 104
#define GH_CH 40
#define GH_CARDS_Y 158
#define GH_CROWH 48

static void draw_games_home(void) {
    char sub[40]; fmt_count(sub, sizeof sub, game_total());
    header("Games", sub);
    SDL_Rect clip = { 0, 49, SCREEN_W, SCREEN_H - 24 - 49 };
    SDL_RenderSetClipRect(g_ren, &clip);

    float target = 0;
    if (gh_row == 1) { int r = gh_card / 4; target = r >= 1 ? (r - 1) * GH_CROWH + 108 : 0; if (!nrecent_g && r < 2) target = 0; }
    gh_scroll += (target - gh_scroll) * 0.25f;
    int oy = -(int)gh_scroll;

    text_draw(F_SMALL, "RECENTLY PLAYED", 20, 52 + oy, FAINT);
    if (!nrecent_g) {
        text_draw(F_BODY, "Games you play show up here.", 20, 84 + oy, DIM);
    } else {
        float rt = gh_recent > 3 ? (gh_recent - 3) * (GH_TW + 12) : 0;
        gh_rscroll += (rt - gh_rscroll) * 0.25f;
        for (int i = 0; i < nrecent_g; i++) {
            Game *g = recent_g[i];
            int x = 20 + i * (GH_TW + 12) - (int)gh_rscroll, y = 70 + oy;
            if (x + GH_TW < 0 || x > SCREEN_W) { game_tex_drop(g); continue; }
            int on = gh_row == 0 && i == gh_recent;
            draw_game_art(g, x, y, GH_TW, GH_TH);
            if (on) focus_ring(x, y, GH_TW, GH_TH, 8);
            char line[96]; text_fit(F_SMALL, g->title, GH_TW, line, sizeof line);
            text_draw(F_SMALL, line, x, y + GH_TH + 6, on ? WHITE : DIM);
        }
    }

    text_draw(F_SMALL, "LIBRARY", 20, GH_CARDS_Y - 17 + oy, FAINT);
    for (int k = 0; k < nshelves; k++) {
        int c = shelves[k], r = k / 4, col = k % 4;
        int x = 20 + col * (GH_CW + 8), y = GH_CARDS_Y + r * GH_CROWH + oy;
        if (y > SCREEN_H || y + GH_CH < 40) continue;
        int on = gh_row == 1 && k == gh_card;
        console_tile(c, x, y, GH_CW, GH_CH, 10);
        if (on) focus_ring(x, y, GH_CW, GH_CH, 10);
        const char *nm = text_width(F_BODY_B, CONSOLES[c].name) <= GH_CW - 16 ? CONSOLES[c].name : CONSOLES[c].shortname;
        char line[48]; text_fit(F_BODY_B, nm, GH_CW - 16, line, sizeof line);
        text_draw(F_BODY_B, line, x + 9, y + 5, WHITE);
        char cnt[32];
        if (c == C_EMUS || c == C_APPS) snprintf(cnt, sizeof cnt, "%d", shelf_n[c]);
        else fmt_count(cnt, sizeof cnt, shelf_n[c]);
        text_draw(F_SMALL, cnt, x + 9, y + 23, rgba(255, 255, 255, 200));
    }
    SDL_RenderSetClipRect(g_ren, NULL);
    const char *h[][2] = { { "x", gh_row == 0 ? "Play" : "Open" }, { "o", "Home" } };
    hint_bar(h, 2);
}

static void open_shelf(int c) {
    gv = GV_SHELF; g_con = c; g_scroll = 0;
    if (g_sel[c] >= shelf_n[c]) g_sel[c] = 0;
}

static void update_games_home(void) {
    if (P(CIRCLE)) { screen = S_HOME; return; }
    if (!nshelves) return;
    if (gh_row == 0) {
        if (P(LEFT) && gh_recent > 0) gh_recent--;
        if (P(RIGHT) && gh_recent < nrecent_g - 1) gh_recent++;
        if (P(DOWN)) gh_row = 1;
        if (P(CROSS) && nrecent_g) start_game(recent_g[gh_recent]);
    } else {
        if (P(LEFT) && gh_card > 0) gh_card--;
        if (P(RIGHT) && gh_card < nshelves - 1) gh_card++;
        if (P(DOWN)) { if (gh_card + 4 < nshelves) gh_card += 4; else if (gh_card / 4 < (nshelves - 1) / 4) gh_card = nshelves - 1; }
        if (P(UP)) { if (gh_card >= 4) gh_card -= 4; else if (nrecent_g) gh_row = 0; }
        if (P(CROSS)) open_shelf(shelves[gh_card]);
    }
}

/* -- one console -- */
#define G_COLS 3
#define G_TW 140
#define G_TH 78
#define G_ROWH 100
#define G_TOP 58
#define L_ROWH 24
#define L_TOP 50
#define L_ROWS 8

static void shelf_switch(int dir) {
    int k = 0;
    for (int i = 0; i < nshelves; i++) if (shelves[i] == g_con) k = i;
    k = (k + dir + nshelves) % nshelves;
    if (g_preview) { game_tex_drop(g_preview); g_preview = NULL; }
    open_shelf(shelves[k]);
    gh_card = k; gh_row = 1;
}

static void draw_shelf_grid(int n, const int *list, int sel) {
    int row = sel / G_COLS;
    float target = row > 0 ? (row - 0.5f) * G_ROWH : 0;
    float maxs = ((n - 1) / G_COLS - 1) * (float)G_ROWH; if (maxs < 0) maxs = 0;
    if (target > maxs) target = maxs;
    g_scroll += (target - g_scroll) * 0.25f;
    SDL_Rect clip = { 0, G_TOP - 8, SCREEN_W, SCREEN_H - 24 - (G_TOP - 8) };
    SDL_RenderSetClipRect(g_ren, &clip);
    for (int k = 0; k < n; k++) {
        Game *g = library_get(list[k]);
        int r = k / G_COLS, c = k % G_COLS;
        int gx = 18 + c * (G_TW + 12), gy = G_TOP + r * G_ROWH - (int)g_scroll;
        if (gy + G_ROWH < G_TOP - 10 || gy > SCREEN_H) { if (g->tex || g->icon_state) game_tex_drop(g); continue; }
        draw_game_art(g, gx, gy, G_TW, G_TH);
        if (k == sel) focus_ring(gx, gy, G_TW, G_TH, 8);
        char line[96]; text_fit(F_SMALL, g->title, G_TW, line, sizeof line);
        text_draw_center(F_SMALL, line, gx + G_TW / 2, gy + G_TH + 6, k == sel ? WHITE : DIM);
    }
    SDL_RenderSetClipRect(g_ren, NULL);
}

static char letter_of(const char *t) {
    char c = (char)toupper((unsigned char)t[0]);
    return (c >= 'A' && c <= 'Z') ? c : '#';
}

static void draw_shelf_list(int n, const int *list, int sel) {
    float target = sel - L_ROWS / 2;
    if (target > n - L_ROWS) target = (float)(n - L_ROWS);
    if (target < 0) target = 0;
    g_scroll += (target - g_scroll) * 0.3f;
    int first = (int)g_scroll;
    float frac = g_scroll - first;
    SDL_Rect clip = { 0, L_TOP - 2, 290, L_ROWS * L_ROWH + 4 };
    SDL_RenderSetClipRect(g_ren, &clip);
    for (int r = -1; r <= L_ROWS; r++) {
        int k = first + r; if (k < 0 || k >= n) continue;
        Game *g = library_get(list[k]);
        int y = L_TOP + (int)((r - frac) * L_ROWH);
        char line[96];
        if (k == sel) {
            fill_rrect(12, y, 268, L_ROWH - 2, 8, WHITE);
            text_fit(F_BODY_B, g->title, 248, line, sizeof line);
            text_draw(F_BODY_B, line, 22, y + 4, INK);
        } else {
            text_fit(F_BODY, g->title, 248, line, sizeof line);
            text_draw(F_BODY, line, 22, y + 4, WHITE);
        }
    }
    SDL_RenderSetClipRect(g_ren, NULL);
    /* scroll bar with the current letter */
    if (n > L_ROWS) {
        int track = L_ROWS * L_ROWH - 4, th = track * L_ROWS / n; if (th < 14) th = 14;
        int ty = L_TOP + (int)((track - th) * (g_scroll / (n - L_ROWS)));
        fill_rrect(284, L_TOP, 3, track, 1, rgba(255, 255, 255, 30));
        fill_rrect(284, ty, 3, th, 1, rgba(255, 255, 255, 140));
    }

    /* preview: box art and how it will open */
    Game *g = library_get(list[sel]);
    if (g_preview && g_preview != g) game_tex_drop(g_preview);
    g_preview = g;
    draw_game_art(g, 300, L_TOP, 164, 128);
    char line[96];
    text_fit(F_BODY_B, g->title, 164, line, sizeof line);
    text_draw(F_BODY_B, line, 300, L_TOP + 136, WHITE);
    text_fit(F_SMALL, how_text(g), 164, line, sizeof line);
    text_draw(F_SMALL, line, 300, L_TOP + 156, DIM);
    char pos[32]; snprintf(pos, sizeof pos, "%c  ·  %d of %d", letter_of(g->title), sel + 1, n);
    text_draw(F_SMALL, pos, 300, L_TOP + 172, FAINT);
}

static void draw_shelf(void) {
    int c = g_con, n = shelf_n[c];
    char sub[40];
    if (c == C_EMUS || c == C_APPS) snprintf(sub, sizeof sub, "%d", n); else fmt_count(sub, sizeof sub, n);
    header(CONSOLES[c].name, sub);
    if (!n) return;
    if (g_sel[c] >= n) g_sel[c] = n - 1;
    if (is_grid_shelf(c)) draw_shelf_grid(n, shelf[c], g_sel[c]);
    else draw_shelf_list(n, shelf[c], g_sel[c]);
    if (is_grid_shelf(c)) {
        const char *h[][2] = { { "x", c == C_EMUS || c == C_APPS ? "Open" : "Play" }, { "-", "L / R  Console" }, { "o", "Back" } };
        hint_bar(h, 3);
    } else {
        const char *h[][2] = { { "x", "Play" }, { "s", "Play with" }, { "-", "← →  A–Z" }, { "-", "L / R" }, { "o", "Back" } };
        hint_bar(h, 5);
    }
}

static void update_shelf(void) {
    int c = g_con, n = shelf_n[c], *sel = &g_sel[c];
    if (P(CIRCLE)) {
        if (g_preview) { game_tex_drop(g_preview); g_preview = NULL; }
        gv = GV_HOME; return;
    }
    if (P(LTRIGGER)) { shelf_switch(-1); return; }
    if (P(RTRIGGER)) { shelf_switch(1); return; }
    if (!n) return;
    if (is_grid_shelf(c)) {
        if (P(LEFT) && *sel > 0) (*sel)--;
        if (P(RIGHT) && *sel < n - 1) (*sel)++;
        if (P(UP) && *sel >= G_COLS) *sel -= G_COLS;
        if (P(DOWN) && *sel + G_COLS < n) *sel += G_COLS;
        else if (P(DOWN) && *sel / G_COLS < (n - 1) / G_COLS) *sel = n - 1;
    } else {
        if (P(UP) && *sel > 0) (*sel)--;
        if (P(DOWN) && *sel < n - 1) (*sel)++;
        /* ←/→ jump to the previous / next letter */
        if (P(RIGHT)) {
            char cur = letter_of(library_get(shelf[c][*sel])->title);
            int k = *sel; while (k < n - 1 && letter_of(library_get(shelf[c][k])->title) == cur) k++;
            *sel = k;
        }
        if (P(LEFT) && *sel > 0) {
            char cur = letter_of(library_get(shelf[c][*sel])->title);
            int k = *sel;
            if (k > 0 && letter_of(library_get(shelf[c][k - 1])->title) != cur) cur = letter_of(library_get(shelf[c][--k])->title);
            while (k > 0 && letter_of(library_get(shelf[c][k - 1])->title) == cur) k--;
            *sel = k;
        }
    }
    if (P(CROSS)) start_game(library_get(shelf[c][*sel]));
    if (P(SQUARE) && !is_grid_shelf(c)) open_picker(c);
}

static void draw_games(void) {
    art_budget = 1;
    if (!library_ready()) {
        header("Games", NULL);
        text_draw_center(F_TITLE, "Finding your games…", 240, 112, WHITE);
        char m[64]; snprintf(m, sizeof m, "%d found so far", library_progress());
        text_draw_center(F_BODY, m, 240, 140, DIM);
        text_draw_center(F_SMALL, "The first scan of a big collection takes a while. After that it's quick.", 240, 166, FAINT);
        return;
    }
    build_shelves();
    if (!nshelves) {
        header("Games", NULL);
        text_draw_center(F_TITLE, "No games found", 240, 100, WHITE);
        text_draw_center(F_BODY, "PSP games go in ISO/, homebrew in PSP/GAME/,", 240, 130, DIM);
        text_draw_center(F_BODY, "and ROMs in ROMS/ (one folder per console).", 240, 148, DIM);
        const char *h[][2] = { { "o", "Home" } };
        hint_bar(h, 1);
        return;
    }
    if (gv == GV_HOME) draw_games_home(); else draw_shelf();
}

static void update_games(void) {
    if (!library_ready() || !shelves_built) { if (P(CIRCLE)) screen = S_HOME; return; }
    if (gv == GV_HOME) update_games_home(); else update_shelf();
}

/* ---------- MUSIC ---------- */
#define PINK rgba(255, 55, 95, 255)
enum { MV_ALBUMS, MV_ALBUM, MV_NOW };
static int m_tab;                    /* 0 = On this PSP, 1 = Spotify */
static int m_view = MV_ALBUMS, m_album_sel, m_track_sel, m_track_scroll;
static float m_scroll;

static SDL_Texture *album_tex(Album *a) {
    if (a->tex || art_budget <= 0) return (SDL_Texture *)a->tex;
    if (music_album_art(a)) {
        art_budget--;
        a->tex = tex_from_image(a->art, a->art_len, 160);
        free(a->art); a->art = NULL; a->art_len = 0;      /* keep memory low; reload if needed */
        if (!a->tex) a->art_state = -1;
    }
    return (SDL_Texture *)a->tex;
}

static void draw_note(int cx, int cy, int s, Rgba c) {
    fill_circle(cx - s / 4, cy + s / 4, s / 6 + 1, c);
    thick_line(cx - s / 4 + s / 6, cy + s / 4, cx - s / 4 + s / 6, cy - s / 3, 2, c);
    thick_line(cx - s / 4 + s / 6, cy - s / 3, cx + s / 4, cy - s / 5, 2, c);
}

static void draw_art(SDL_Texture *t, int x, int y, int s) {
    if (t) { SDL_Rect d = { x, y, s, s }; SDL_RenderCopy(g_ren, t, NULL, &d); return; }
    fill_rrect(x, y, s, s, s / 10, rgba(70, 70, 82, 255));
    draw_note(x + s / 2, y + s / 2, s / 2, rgba(255, 255, 255, 120));
}

static void fmt_time(char *o, int n, double sec) {
    if (sec < 0) sec = 0;
    int t = (int)sec; snprintf(o, n, "%d:%02d", t / 60, t % 60);
}

/* animated "now playing" bars */
static void eq_bars(int x, int y, int h, Rgba c, int moving) {
    for (int i = 0; i < 3; i++) {
        float ph = moving ? fabsf(sinf(SDL_GetTicks() / 160.f + i * 1.3f)) : 0.4f;
        int bh = 3 + (int)((h - 3) * ph);
        fill_rect(x + i * 4, y + h - bh, 3, bh, c);
    }
}

/* Shared transport-controls row. playing toggles the play/pause glyph. */
static void draw_transport(int cx, int y, int playing) {
    Rgba w = WHITE;
    /* previous */
    fill_rect(cx - 74, y - 7, 3, 14, w);
    thick_line(cx - 70, y, cx - 58, y - 7, 2, w); thick_line(cx - 70, y, cx - 58, y + 7, 2, w); thick_line(cx - 58, y - 7, cx - 58, y + 7, 2, w);
    /* play / pause */
    fill_circle(cx, y, 20, w);
    if (playing) { fill_rect(cx - 7, y - 8, 5, 16, INK); fill_rect(cx + 2, y - 8, 5, 16, INK); }
    else for (int i = 0; i < 14; i++) fill_rect(cx - 5 + i, y - 8 + i / 2, 1, 16 - i, INK);
    /* next */
    thick_line(cx + 58, y - 7, cx + 70, y, 2, w); thick_line(cx + 58, y + 7, cx + 70, y, 2, w); thick_line(cx + 58, y - 7, cx + 58, y + 7, 2, w);
    fill_rect(cx + 72, y - 7, 3, 14, w);
}

static void draw_progress(int x, int y, int w, double pos, double len) {
    fill_rrect(x, y, w, 4, 2, rgba(255, 255, 255, 60));
    int fw = len > 0 ? (int)(w * (pos / len)) : 0; if (fw > w) fw = w;
    if (fw > 0) fill_rrect(x, y, fw, 4, 2, WHITE);
    char a[16], b[16]; fmt_time(a, sizeof a, pos); fmt_time(b, sizeof b, len > 0 ? len : 0);
    text_draw(F_SMALL, a, x, y + 8, FAINT);
    if (len > 0) text_draw_right(F_SMALL, b, x + w, y + 8, FAINT);
}

static void music_tabs(void) {
    static const char *names[] = { "On this PSP", "Spotify" };
    int x = 110;
    for (int t = 0; t < 2; t++) {
        int w = text_width(F_SMALL, names[t]) + 20;
        fill_rrect(x, 24, w, 20, 10, t == m_tab ? WHITE : GLASS);
        text_draw_center(F_SMALL, names[t], x + w / 2, 28, t == m_tab ? INK : DIM);
        x += w + 6;
    }
}

/* mini player shown at the bottom of the album screens */
static void draw_mini_player(void) {
    int ti = music_current();
    if (ti < 0) return;
    Track *t = music_track(ti);
    fill_rrect(14, 222, 452, 28, 12, rgba(30, 30, 36, 235));
    draw_art(album_tex(music_album(t->album_idx)), 18, 225, 22);
    char line[160], fit[160];
    snprintf(line, sizeof line, "%s · %s", t->title, t->artist);
    text_fit(F_BODY, line, 330, fit, sizeof fit);
    text_draw(F_BODY, fit, 48, 228, WHITE);
    eq_bars(400, 229, 13, PINK, music_playing());
    text_draw_right(F_SMALL, "SELECT", 458, 230, FAINT);
}

static void draw_music_local(void) {
    if (!music_ready()) { text_draw_center(F_TITLE, "Loading your music…", 240, 120, WHITE); return; }
    if (!music_album_count()) {
        text_draw_center(F_TITLE, "No music yet", 240, 104, WHITE);
        text_draw_center(F_BODY, "Copy MP3 or OGG files into the MUSIC folder on your", 240, 132, DIM);
        text_draw_center(F_BODY, "memory stick. Folders per album work best.", 240, 150, DIM);
        return;
    }
    int has_mini = music_current() >= 0;
    int bottom = has_mini ? 218 : 250;

    if (m_view == MV_ALBUMS) {
        const int cols = 5, art = 78, gap = 16, rowh = 112, top = 56, x0 = 13;
        int row = m_album_sel / cols;
        float target = row > 0 ? (row - 0.4f) * rowh : 0;
        m_scroll += (target - m_scroll) * 0.25f;
        SDL_Rect clip = { 0, top - 6, SCREEN_W, bottom - top + 6 };
        SDL_RenderSetClipRect(g_ren, &clip);
        for (int i = 0; i < music_album_count(); i++) {
            Album *a = music_album(i);
            int x = x0 + (i % cols) * (art + gap), y = top + (i / cols) * rowh - (int)m_scroll;
            if (y + rowh < top - 10 || y > bottom) {
                if (a->tex) { SDL_DestroyTexture((SDL_Texture *)a->tex); a->tex = NULL; }
                continue;
            }
            if (i == m_album_sel) fill_rrect(x - 4, y - 4, art + 8, art + 8, 10, rgba(255, 255, 255, 230));
            draw_art(album_tex(a), x, y, art);
            char f[96];
            text_fit(F_SMALL, a->title, art + 6, f, sizeof f); text_draw(F_SMALL, f, x, y + art + 6, i == m_album_sel ? WHITE : DIM);
            text_fit(F_SMALL, a->artist, art + 6, f, sizeof f); text_draw(F_SMALL, f, x, y + art + 18, FAINT);
        }
        SDL_RenderSetClipRect(g_ren, NULL);
        draw_mini_player();
        const char *h[][2] = { { "x", "Open" }, { "t", "Shuffle all" }, { "-", "L / R  Source" }, { "o", "Home" } };
        hint_bar(h, 4);
    } else if (m_view == MV_ALBUM) {
        Album *a = music_album(m_album_sel);
        draw_art(album_tex(a), 18, 56, 120);
        char f[96];
        int th = text_draw_wrapped(F_BODY_B, a->title, 18, 184, 124, WHITE, 1);
        text_fit(F_BODY, a->artist, 124, f, sizeof f); text_draw(F_BODY, f, 18, 186 + th, PINK);
        const int rows = has_mini ? 7 : 8, rh = 21, top = 56;
        if (m_track_sel < m_track_scroll) m_track_scroll = m_track_sel;
        if (m_track_sel >= m_track_scroll + rows) m_track_scroll = m_track_sel - rows + 1;
        int cur = music_current();
        for (int k = m_track_scroll; k < a->count && k < m_track_scroll + rows; k++) {
            Track *t = music_track(a->first + k);
            int y = top + (k - m_track_scroll) * rh;
            if (k == m_track_sel) fill_rrect(152, y - 2, 314, rh, 8, GLASS_HI);
            if (a->first + k == cur) eq_bars(160, y + 3, 11, PINK, music_playing());
            else { char n[8]; snprintf(n, sizeof n, "%d", t->trackno ? t->trackno : k + 1); text_draw_right(F_SMALL, n, 172, y + 3, FAINT); }
            text_fit(F_BODY, t->title, 270, f, sizeof f);
            text_draw(F_BODY, f, 184, y + 1, a->first + k == cur ? PINK : WHITE);
        }
        draw_mini_player();
        const char *h[][2] = { { "x", "Play" }, { "t", "Shuffle" }, { "o", "Back" } };
        hint_bar(h, 3);
    } else {
        int ti = music_current();
        if (ti < 0) { m_view = MV_ALBUMS; return; }
        Track *t = music_track(ti);
        draw_art(album_tex(music_album(t->album_idx)), 24, 58, 150);
        char f[128];
        text_fit(F_TITLE, t->title, 264, f, sizeof f); text_draw(F_TITLE, f, 196, 70, WHITE);
        text_fit(F_BODY, t->artist, 264, f, sizeof f); text_draw(F_BODY, f, 196, 94, PINK);
        text_fit(F_SMALL, t->album, 264, f, sizeof f); text_draw(F_SMALL, f, 196, 112, FAINT);
        draw_progress(196, 142, 264, music_pos(), music_len());
        draw_transport(328, 196, music_playing());
        /* shuffle + repeat state */
        text_draw(F_SMALL, music_shuffle() ? "Shuffle on" : "Shuffle off", 196, 226, music_shuffle() ? PINK : FAINT);
        static const char *rep[] = { "Repeat off", "Repeat all", "Repeat one" };
        text_draw_right(F_SMALL, rep[music_repeat()], 460, 226, music_repeat() ? PINK : FAINT);
        const char *h[][2] = { { "x", "Play/Pause" }, { "-", "← →  Skip" }, { "s", "Shuffle" }, { "t", "Repeat" }, { "o", "Back" } };
        hint_bar(h, 5);
    }
}

static void play_album(int album, int start, int shuffle) {
    Album *a = music_album(album);
    static int q[MAX_TRACKS];
    for (int k = 0; k < a->count; k++) q[k] = a->first + k;
    music_set_shuffle(shuffle);
    music_play(q, a->count, start);
}

static void update_music_local(void) {
    if (!music_ready() || !music_album_count()) { if (P(CIRCLE)) screen = S_HOME; return; }
    if (P(SELECT) && music_current() >= 0) { m_view = m_view == MV_NOW ? MV_ALBUMS : MV_NOW; return; }
    if (m_view == MV_ALBUMS) {
        int n = music_album_count(), cols = 5;
        if (P(CIRCLE)) { screen = S_HOME; return; }
        if (P(LEFT) && m_album_sel > 0) m_album_sel--;
        if (P(RIGHT) && m_album_sel < n - 1) m_album_sel++;
        if (P(UP) && m_album_sel >= cols) m_album_sel -= cols;
        if (P(DOWN)) m_album_sel = m_album_sel + cols < n ? m_album_sel + cols : n - 1;
        if (P(CROSS)) { m_view = MV_ALBUM; m_track_sel = 0; m_track_scroll = 0; }
        if (P(TRIANGLE)) {
            static int q[MAX_TRACKS];
            int nt = music_track_count();
            for (int i = 0; i < nt; i++) q[i] = i;
            music_set_shuffle(1);
            music_play(q, nt, rand() % nt);
            m_view = MV_NOW;
        }
    } else if (m_view == MV_ALBUM) {
        Album *a = music_album(m_album_sel);
        if (P(CIRCLE)) { m_view = MV_ALBUMS; return; }
        if (P(UP) && m_track_sel > 0) m_track_sel--;
        if (P(DOWN) && m_track_sel < a->count - 1) m_track_sel++;
        if (P(CROSS)) { play_album(m_album_sel, m_track_sel, 0); m_view = MV_NOW; }
        if (P(TRIANGLE)) { play_album(m_album_sel, rand() % a->count, 1); m_view = MV_NOW; }
    } else {
        if (P(CIRCLE)) { m_view = MV_ALBUMS; return; }
        if (P(CROSS)) music_toggle();
        if (P(LEFT)) music_prev();
        if (P(RIGHT)) music_next();
        if (P(SQUARE)) music_set_shuffle(!music_shuffle());
        if (P(TRIANGLE)) music_cycle_repeat();
    }
}

/* ----- Spotify remote ----- */
static struct {
    int loaded, idle, playing, shuffle, volume;
    double progress, duration; Uint32 fetched_at, next_poll;
    char title[128], artist[128], album[128], device[64], art_id[48], err[200];
    SDL_Texture *art;
    int sheet;                     /* 0 none, 1 devices, 2 playlists */
    char items[30][96]; char sub[30][48]; int nitems, sel, active[30], sheet_loading;
} sp;

static void sp_poll(void) { job_submit(T_SP_NOW, "GET", "/spotify/now", NULL, 0, NULL); sp.next_poll = SDL_GetTicks() + 3000; }
static void sp_cmd(const char *c) {
    char p[64]; snprintf(p, sizeof p, "/spotify/cmd/%s", c);
    job_submit(T_SP_CMD, "GET", p, NULL, 0, NULL);
    sp.next_poll = SDL_GetTicks() + 700;           /* refresh soon after */
}

static void sp_parse_now(char *body) {
    sp.loaded = 1; sp.idle = 0; sp.err[0] = 0;
    char *save = NULL;
    for (char *line = strtok_r(body, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *f[6] = { 0 }; int n = 0; char *s2 = NULL;
        for (char *p = strtok_r(line, "\t", &s2); p && n < 6; p = strtok_r(NULL, "\t", &s2)) f[n++] = p;
        if (!n) continue;
        if (!strcmp(f[0], "idle")) { sp.idle = 1; sp.playing = 0; snprintf(sp.device, sizeof sp.device, "%s", n > 1 ? f[1] : ""); }
        else if (!strcmp(f[0], "state") && n == 6) {
            sp.playing = atoi(f[1]); sp.progress = atof(f[2]) / 1000.0; sp.duration = atof(f[3]) / 1000.0;
            sp.shuffle = atoi(f[4]); sp.volume = atoi(f[5]); sp.fetched_at = SDL_GetTicks();
        } else if (!strcmp(f[0], "track") && n >= 2) {
            snprintf(sp.title, sizeof sp.title, "%s", f[1]);
            snprintf(sp.artist, sizeof sp.artist, "%s", n > 2 ? f[2] : "");
            snprintf(sp.album, sizeof sp.album, "%s", n > 3 ? f[3] : "");
        } else if (!strcmp(f[0], "device")) snprintf(sp.device, sizeof sp.device, "%s", n > 1 ? f[1] : "");
        else if (!strcmp(f[0], "art") && n > 1 && strcmp(f[1], sp.art_id)) {
            snprintf(sp.art_id, sizeof sp.art_id, "%s", f[1]);
            job_submit(T_SP_ART, "GET", "/spotify/art", NULL, 0, NULL);
        }
    }
}

static void sp_parse_list(char *body) {
    sp.nitems = 0; sp.sel = 0; sp.sheet_loading = 0;
    char *save = NULL;
    for (char *line = strtok_r(body, "\n", &save); line && sp.nitems < 30; line = strtok_r(NULL, "\n", &save)) {
        char *f[5] = { 0 }; int n = 0; char *s2 = NULL;
        for (char *p = strtok_r(line, "\t", &s2); p && n < 5; p = strtok_r(NULL, "\t", &s2)) f[n++] = p;
        if (n < 3) continue;
        int i = sp.nitems++;
        snprintf(sp.items[i], sizeof sp.items[i], "%s", f[2]);
        if (!strcmp(f[0], "dev")) { snprintf(sp.sub[i], sizeof sp.sub[i], "%s", n > 3 ? f[3] : ""); sp.active[i] = n > 4 && atoi(f[4]); }
        else { snprintf(sp.sub[i], sizeof sp.sub[i], "%s songs", n > 3 ? f[3] : "0"); sp.active[i] = 0; }
    }
}

static void draw_music_spotify(void) {
    if (!sp.loaded && !sp.err[0]) { text_draw_center(F_BODY, "Connecting to Spotify…", 240, 130, DIM); return; }
    if (sp.err[0] && !sp.title[0]) {
        fill_circle(240, 100, 22, rgba(30, 215, 96, 255));
        for (int i = 0; i < 3; i++) thick_line(228, 93 + i * 7, 252, 91 + i * 7 - i, 3 - (i == 2), INK);
        int h = text_draw_wrapped(F_BODY, sp.err, 90, 136, 300, DIM, 0);
        (void)h;
        text_draw_wrapped(F_BODY, sp.err, 90, 136, 300, DIM, 1);
    } else if (sp.idle) {
        text_draw_center(F_TITLE, "Nothing playing", 240, 104, WHITE);
        text_draw_center(F_BODY, "Press △ for your playlists or □ to choose a device.", 240, 132, DIM);
    } else {
        draw_art(sp.art, 24, 58, 150);
        char f[160];
        text_fit(F_TITLE, sp.title, 264, f, sizeof f); text_draw(F_TITLE, f, 196, 66, WHITE);
        text_fit(F_BODY, sp.artist, 264, f, sizeof f); text_draw(F_BODY, f, 196, 90, rgba(30, 215, 96, 255));
        text_fit(F_SMALL, sp.album, 264, f, sizeof f); text_draw(F_SMALL, f, 196, 108, FAINT);
        double pos = sp.progress + (sp.playing ? (SDL_GetTicks() - sp.fetched_at) / 1000.0 : 0);
        if (pos > sp.duration) pos = sp.duration;
        draw_progress(196, 134, 264, pos, sp.duration);
        draw_transport(328, 184, sp.playing);
        char dev[120];
        snprintf(dev, sizeof dev, "Playing on %s%s", sp.device[0] ? sp.device : "Spotify", sp.volume >= 0 ? "" : "");
        text_fit(F_SMALL, dev, 200, f, sizeof f);
        text_draw(F_SMALL, f, 196, 214, rgba(30, 215, 96, 255));
        if (sp.volume >= 0) { char v[24]; snprintf(v, sizeof v, "Volume %d%%", sp.volume); text_draw_right(F_SMALL, v, 460, 214, FAINT); }
        if (sp.err[0]) text_draw_center(F_SMALL, sp.err, 240, 232, rgba(255, 159, 10, 255));
    }
    if (sp.sheet) {
        fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 120));
        fill_rrect(80, 40, 320, 200, 16, rgba(36, 36, 42, 250));
        text_draw(F_BODY_B, sp.sheet == 1 ? "Play on…" : "Your playlists", 96, 50, WHITE);
        if (sp.sheet_loading) text_draw(F_BODY, "Loading…", 96, 80, DIM);
        else if (!sp.nitems) text_draw(F_BODY, sp.sheet == 1 ? "No devices. Open Spotify somewhere." : "No playlists found.", 96, 80, DIM);
        int rows = 7, top = sp.sel >= rows ? sp.sel - rows + 1 : 0;
        for (int i = top; i < sp.nitems && i < top + rows; i++) {
            int y = 74 + (i - top) * 23;
            if (i == sp.sel) fill_rrect(88, y - 2, 304, 22, 8, GLASS_HI);
            char f[96]; text_fit(F_BODY, sp.items[i], 210, f, sizeof f);
            text_draw(F_BODY, f, 98, y + 1, sp.active[i] ? rgba(30, 215, 96, 255) : WHITE);
            text_draw_right(F_SMALL, sp.sub[i], 384, y + 3, FAINT);
        }
        const char *h[][2] = { { "x", "Choose" }, { "o", "Close" } };
        hint_bar(h, 2);
        return;
    }
    const char *h[][2] = { { "x", "Play/Pause" }, { "-", "←→ Skip  ↑↓ Volume" }, { "s", "Devices" }, { "t", "Playlists" }, { "o", "Home" } };
    hint_bar(h, 5);
}

static void update_music_spotify(void) {
    if (sp.sheet) {
        if (P(CIRCLE)) { sp.sheet = 0; return; }
        if (P(UP) && sp.sel > 0) sp.sel--;
        if (P(DOWN) && sp.sel < sp.nitems - 1) sp.sel++;
        if (P(CROSS) && sp.nitems) {
            char p[64];
            snprintf(p, sizeof p, sp.sheet == 1 ? "/spotify/transfer?i=%d" : "/spotify/playlist?i=%d", sp.sel);
            job_submit(T_SP_CMD, "GET", p, NULL, 0, NULL);
            sp.sheet = 0; sp.next_poll = SDL_GetTicks() + 1200;
        }
        return;
    }
    if (P(CIRCLE)) { screen = S_HOME; return; }
    if (SDL_GetTicks() >= sp.next_poll) sp_poll();
    if (P(CROSS)) { sp.playing = !sp.playing; sp.progress += (SDL_GetTicks() - sp.fetched_at) / 1000.0; sp.fetched_at = SDL_GetTicks(); sp_cmd("toggle"); }
    if (P(LEFT)) sp_cmd("prev");
    if (P(RIGHT)) sp_cmd("next");
    if (P(UP)) { if (sp.volume >= 0) sp.volume = sp.volume + 10 > 100 ? 100 : sp.volume + 10; sp_cmd("volup"); }
    if (P(DOWN)) { if (sp.volume >= 0) sp.volume = sp.volume - 10 < 0 ? 0 : sp.volume - 10; sp_cmd("voldown"); }
    if (P(SELECT)) sp_cmd("shuffle");
    if (P(SQUARE)) { sp.sheet = 1; sp.sheet_loading = 1; sp.nitems = 0; job_submit(T_SP_LIST, "GET", "/spotify/devices", NULL, 0, NULL); }
    if (P(TRIANGLE)) { sp.sheet = 2; sp.sheet_loading = 1; sp.nitems = 0; job_submit(T_SP_LIST, "GET", "/spotify/playlists", NULL, 0, NULL); }
}

static void handle_spotify_result(Result *r, const char *e) {
    switch (r->tag) {
    case T_SP_NOW:
        if (e) { sp.loaded = 1; snprintf(sp.err, sizeof sp.err, "%s", (r->status > 0 && r->body && r->body[0]) ? r->body : e); }
        else sp_parse_now(r->body);
        break;
    case T_SP_CMD:
        if (e) snprintf(sp.err, sizeof sp.err, "%s", (r->status > 0 && r->body && r->body[0]) ? r->body : e);
        else sp.err[0] = 0;
        break;
    case T_SP_ART:
        if (sp.art) { SDL_DestroyTexture(sp.art); sp.art = NULL; }
        if (!e && r->len > 0) sp.art = tex_from_image((unsigned char *)r->body, r->len, 160);
        break;
    case T_SP_LIST:
        sp.sheet_loading = 0;
        if (e) { sp.sheet = 0; snprintf(sp.err, sizeof sp.err, "%s", (r->status > 0 && r->body && r->body[0]) ? r->body : e); }
        else sp_parse_list(r->body);
        break;
    }
}

static void draw_music(void) {
    header("Music", NULL);
    music_tabs();
    art_budget = 1;
    if (m_tab == 0) draw_music_local(); else draw_music_spotify();
}

static void update_music(void) {
    if (!sp.sheet && (P(LTRIGGER) || P(RTRIGGER))) {
        m_tab = !m_tab;
        if (m_tab == 1) sp_poll();
        return;
    }
    if (m_tab == 0) update_music_local(); else update_music_spotify();
}

/* ---------- SETTINGS ---------- */
/* ---------- WALLPAPER ---------- */
typedef struct { const char *name; Wall w; } WallPreset;
static const WallPreset WALLS[] = {
    { "Cosmos",   { {  2,  8, 30 }, {  6, 26, 78 }, {  0, 70, 160 }, { 30, 30, 130 } } },
    { "Midnight", { { 14, 18, 48 }, { 44, 26, 88 }, { 10, 70, 90 },  { 110, 20, 80 } } },
    { "Ocean",    { {  6, 22, 44 }, {  8, 40, 72 }, {  0, 90, 110 }, { 20, 60, 140 } } },
    { "Aurora",   { {  6, 16, 30 }, { 20, 24, 60 }, { 30, 120, 80 }, { 80, 40, 130 } } },
    { "Forest",   { {  8, 26, 20 }, { 16, 44, 30 }, { 40, 90, 40 },  { 10, 70, 60 } } },
    { "Sunset",   { { 40, 16, 40 }, { 84, 28, 40 }, { 100, 46, 8 },  { 110, 28, 56 } } },
    { "Ember",    { { 24, 10,  8 }, { 54, 18, 10 }, { 130, 60, 0 },  { 110, 20, 10 } } },
    { "Rose",     { { 40, 14, 30 }, { 70, 24, 50 }, { 110, 40, 70 }, { 90, 30, 110 } } },
    { "Graphite", { { 18, 18, 20 }, { 34, 34, 38 }, { 40, 40, 46 },  { 30, 30, 36 } } },
};
#define NWALLS ((int)(sizeof WALLS / sizeof *WALLS))
#define W_CUSTOM NWALLS                       /* last swatch */

static int wall_sel;                          /* preset index, or W_CUSTOM */
static int cust_hue[3] = { 230, 180, 320 };   /* background, glow 1, glow 2 (degrees) */
static int cust_bright = 3;                   /* 1..5 */
static int w_row;                             /* 0 = swatches, 1..4 = custom sliders */
static SDL_Texture *wall_thumb[NWALLS + 1];
static int wall_dirty;

static void hsv(float h, float s, float v, Uint8 out[3]) {
    h = fmodf(h, 360.f); if (h < 0) h += 360.f;
    float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.f, 2) - 1)), m = v - c, r, g, b;
    if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; } else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
    out[0] = (Uint8)((r + m) * 255); out[1] = (Uint8)((g + m) * 255); out[2] = (Uint8)((b + m) * 255);
}

/* Custom colours, kept dark enough that white text always reads well. */
static Wall custom_wall(void) {
    float k = 0.60f + 0.12f * cust_bright;          /* 0.72 .. 1.2 */
    Wall w;
    hsv((float)cust_hue[0], 0.75f, 0.17f * k, w.top);
    hsv((float)cust_hue[0] + 15, 0.70f, 0.32f * k, w.bot);
    hsv((float)cust_hue[1], 0.85f, 0.34f * k, w.g1);
    hsv((float)cust_hue[2], 0.85f, 0.38f * k, w.g2);
    return w;
}
static Wall current_wall(void) { return wall_sel == W_CUSTOM ? custom_wall() : WALLS[wall_sel].w; }
static const char *current_wall_name(void) { return wall_sel == W_CUSTOM ? "Custom" : WALLS[wall_sel].name; }

static void save_wall(void) {
    char p[200]; snprintf(p, sizeof p, "%swallpaper.txt", data_dir);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "wall=%s\ncustom=%d,%d,%d,%d\n", current_wall_name(), cust_hue[0], cust_hue[1], cust_hue[2], cust_bright);
    fclose(f);
}
static void load_wall(void) {
    char p[200]; snprintf(p, sizeof p, "%swallpaper.txt", data_dir);
    FILE *f = fopen(p, "r");
    if (f) {
        char line[96];
        while (fgets(line, sizeof line, f)) {
            int a, b, c, d;
            /* older versions saved a number: 0-7 were Midnight..Graphite, 8 Custom */
            if (sscanf(line, "wallpaper=%d", &a) == 1 && a >= 0 && a <= 8) wall_sel = a == 8 ? W_CUSTOM : a + 1;
            if (!strncmp(line, "wall=", 5)) {
                char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
                if (!strcmp(line + 5, "Custom")) wall_sel = W_CUSTOM;
                for (int i = 0; i < NWALLS; i++) if (!strcmp(line + 5, WALLS[i].name)) wall_sel = i;
            }
            if (sscanf(line, "custom=%d,%d,%d,%d", &a, &b, &c, &d) == 4) {
                cust_hue[0] = ((a % 360) + 360) % 360; cust_hue[1] = ((b % 360) + 360) % 360; cust_hue[2] = ((c % 360) + 360) % 360;
                cust_bright = d < 1 ? 1 : d > 5 ? 5 : d;
            }
        }
        fclose(f);
    }
    Wall w = current_wall();
    gfx_set_wallpaper(&w);
}

#define TH_W 40
#define TH_H 26
static SDL_Texture *thumb(int i) {
    if (!wall_thumb[i]) { Wall w = i == W_CUSTOM ? custom_wall() : WALLS[i].w; wall_thumb[i] = gfx_wall_preview(&w, TH_W, TH_H); }
    return wall_thumb[i];
}

static void hue_bar(int x, int y, int w, int value, int on) {
    for (int i = 0; i < w; i += 4) { Uint8 c[3]; hsv(360.f * i / w, 0.85f, 0.9f, c); fill_rect(x + i, y, 4, 6, rgba(c[0], c[1], c[2], 255)); }
    int kx = x + value * w / 360;
    Uint8 c[3]; hsv((float)value, 0.85f, 0.9f, c);
    fill_circle(kx, y + 3, on ? 8 : 6, WHITE);
    fill_circle(kx, y + 3, on ? 6 : 4, rgba(c[0], c[1], c[2], 255));
}

static void draw_wall(void) {
    if (wall_dirty) {                         /* rebuild at most once a frame */
        Wall w = current_wall(); gfx_set_wallpaper(&w);
        if (wall_thumb[W_CUSTOM]) { SDL_DestroyTexture(wall_thumb[W_CUSTOM]); wall_thumb[W_CUSTOM] = NULL; }
        wall_dirty = 0;
    }
    header("Wallpaper", current_wall_name());
    int custom = wall_sel == W_CUSTOM;
    int py = custom ? 96 : 176, ph = custom ? 150 : 70;
    fill_rrect(16, py, 448, ph, 16, rgba(0, 0, 0, 90)); stroke_rrect(16, py, 448, ph, 16, EDGE);
    /* swatches */
    int n = NWALLS + 1, gap = 4, sx = 240 - (n * TH_W + (n - 1) * gap) / 2, sy = py + 12;
    for (int i = 0; i < n; i++) {
        int x = sx + i * (TH_W + gap);
        if (i == wall_sel) fill_rrect(x - 3, sy - 3, TH_W + 6, TH_H + 6, 8, w_row == 0 ? WHITE : rgba(255, 255, 255, 120));
        SDL_Texture *t = thumb(i);
        if (t) { SDL_Rect d = { x, sy, TH_W, TH_H }; SDL_RenderCopy(g_ren, t, NULL, &d); }
        if (i == W_CUSTOM) text_draw_center(F_SMALL, "+", x + TH_W / 2, sy + 7, WHITE);
    }
    char nm[64]; snprintf(nm, sizeof nm, "%s", current_wall_name());
    text_draw_center(F_SMALL, nm, 240, sy + TH_H + 8, w_row == 0 ? WHITE : DIM);
    if (custom) {
        static const char *L[] = { "Background", "Glow 1", "Glow 2" };
        for (int r = 0; r < 3; r++) {
            int y = py + 66 + r * 20, on = w_row == r + 1;
            text_draw(F_SMALL, L[r], 34, y - 4, on ? WHITE : DIM);
            hue_bar(120, y, 320, cust_hue[r], on);
        }
        int y = py + 126, on = w_row == 4;
        text_draw(F_SMALL, "Brightness", 34, y - 4, on ? WHITE : DIM);
        for (int i = 1; i <= 5; i++) fill_rrect(120 + (i - 1) * 66, y - 1, 60, 8, 4, i <= cust_bright ? (on ? WHITE : DIM) : rgba(255, 255, 255, 40));
    }
    if (w_row == 0) { const char *h[][2] = { { "-", "← →  Choose" }, { "x", "Done" }, { "o", "Back" } }; hint_bar(h, 3); }
    else { const char *h[][2] = { { "-", "↑ ↓  Colour" }, { "-", "← →  Adjust" }, { "x", "Done" }, { "o", "Back" } }; hint_bar(h, 4); }
}

static int wall_saved_sel, wall_saved_hue[3], wall_saved_bright;
static void open_wall(void) {
    screen = S_WALL; w_row = 0;
    wall_saved_sel = wall_sel; memcpy(wall_saved_hue, cust_hue, sizeof cust_hue); wall_saved_bright = cust_bright;
}
static void close_wall(int keep) {
    if (keep) save_wall();
    else {                                    /* ○ puts back what was there */
        wall_sel = wall_saved_sel; memcpy(cust_hue, wall_saved_hue, sizeof cust_hue); cust_bright = wall_saved_bright;
        Wall w = current_wall(); gfx_set_wallpaper(&w);
    }
    for (int i = 0; i <= NWALLS; i++) if (wall_thumb[i]) { SDL_DestroyTexture(wall_thumb[i]); wall_thumb[i] = NULL; }
    screen = S_SETTINGS;
}
static void update_wall(void) {
    if (P(CROSS)) { close_wall(1); return; }
    if (P(CIRCLE)) { close_wall(0); return; }
    int custom = wall_sel == W_CUSTOM;
    if (P(UP) && w_row > 0) w_row--;
    if (P(DOWN) && custom && w_row < 4) w_row++;
    int d = P(RIGHT) ? 1 : P(LEFT) ? -1 : 0;
    if (!d) return;
    if (w_row == 0) wall_sel = (wall_sel + d + NWALLS + 1) % (NWALLS + 1);
    else if (w_row <= 3) cust_hue[w_row - 1] = (cust_hue[w_row - 1] + d * 10 + 360) % 360;
    else { cust_bright += d; if (cust_bright < 1) cust_bright = 1; if (cust_bright > 5) cust_bright = 5; }
    wall_dirty = 1;
}

static void setting_row(int y, const char *k, const char *v, Rgba vc) {
    text_draw(F_BODY, k, 32, y, WHITE);
    text_draw_right(F_BODY, v, 448, y, vc);
}

static void draw_settings(void) {
    header("Settings", NULL);
    fill_rrect(16, 50, 448, 190, 16, GLASS); stroke_rrect(16, 50, 448, 190, 16, EDGE);
    char v[96];
    int st = net_state(), y = 60;
    snprintf(v, sizeof v, "%s", st == 2 ? net_ip() : st == 1 ? "Connecting…" : st < 0 ? "Couldn't connect" : "Off");
    setting_row(y, "Wi-Fi", v, st == 2 ? GREEN : st < 0 ? RED : DIM); y += 26;
    snprintf(v, sizeof v, "%s:%d", g_cfg.host, g_cfg.port);
    setting_row(y, "Bridge address", v, DIM); y += 26;
    setting_row(y, "Bridge status", bridge_status, bridge_ok == 1 ? GREEN : bridge_ok == 0 ? RED : DIM); y += 26;
    int pct = scePowerGetBatteryLifePercent();
    snprintf(v, sizeof v, "%d%%%s", pct, scePowerIsBatteryCharging() ? ", charging" : "");
    setting_row(y, "Battery", v, DIM); y += 26;
    snprintf(v, sizeof v, "Network profile %d", g_cfg.profile);
    setting_row(y, "Connection", v, DIM); y += 26;
    setting_row(y, "Home screen", launcher_mode ? "Pocket replaces the XMB" : "Opened from the XMB", launcher_mode ? GREEN : DIM); y += 26;
    snprintf(v, sizeof v, "%s   △", current_wall_name());
    setting_row(y, "Wallpaper", v, DIM);
    for (int i = 0; i < 6; i++) fill_rect(32, 80 + i * 26, 416, 1, rgba(255, 255, 255, 24));

    const char *h[][2] = { { "x", "Reconnect & test" }, { "t", "Wallpaper" }, { "s", "ARK Recovery" }, { "o", "Home" } };
    hint_bar(h, 4);
}
static void update_settings(void) {
    if (P(CIRCLE)) { screen = S_HOME; return; }
    if (P(TRIANGLE)) { open_wall(); return; }
    if (P(SQUARE)) {
        if (launch_recovery(ark_dir) < 0) snprintf(bridge_status, sizeof bridge_status, "Recovery not found in %s", ark_dir);
    }
    if (P(CROSS)) {
        if (net_state() != 2) net_connect_async();
        snprintf(bridge_status, sizeof bridge_status, "Checking…"); bridge_ok = -1;
        job_submit(T_PING, "GET", "/ping", NULL, 0, NULL);
    }
}

/* ---------- results from the bridge ---------- */
static const char *err_text(int status) {
    if (!bridge_setup) return "Bridge not set up yet (see INSTALL.md)";
    if (status == -1) return net_state() == 2 ? "Can't reach the bridge" : "Wi-Fi is off";
    if (status == 401) return "Token mismatch (check config.txt)";
    return NULL;
}

static void handle_result(Result *r) {
    const char *e = err_text(r->status);
    char buf[128];
    if (!e && r->status != 200) { snprintf(buf, sizeof buf, "Bridge error %d", r->status); e = buf; }
    switch (r->tag) {
    case T_TODAY:
        if (e) snprintf(today.err, sizeof today.err, "%s", e); else parse_today(r->body);
        break;
    case T_TODO:
        if (!e) fetch_today();
        break;
    case T_TV:
        remote_ok = !e;
        if (e) snprintf(remote_status, sizeof remote_status, "%s", (r->body && r->body[0] && r->status > 0) ? r->body : e);
        break;
    case T_ASK:
    case T_VOICE:
        chat_waiting = 0;
        if (e) chat_push(2, (r->body && r->body[0] && r->status > 0) ? r->body : e);
        else if (r->tag == T_VOICE) {
            /* first line = what you said, rest = Claude's reply */
            char *nl = strchr(r->body, '\n');
            if (nl) { *nl = 0; chat_push(0, r->body); chat_push(1, nl + 1); }
            else chat_push(1, r->body);
        } else chat_push(1, r->body);
        break;
    case T_SP_NOW: case T_SP_CMD: case T_SP_ART: case T_SP_LIST:
        handle_spotify_result(r, e);
        break;
    case T_PING:
        bridge_ok = !e;
        snprintf(bridge_status, sizeof bridge_status, "%s", e ? e : "Connected");
        break;
    }
    free(r->body);
}

/* ---------- text entry (PSP on-screen keyboard via SDL) ---------- */
static void commit_input(void) {
    SDL_StopTextInput();
    while (input_len && input_buf[input_len - 1] == ' ') input_buf[--input_len] = 0;
    if (input_len) {
        if (input_target == IN_CLAUDE) ask_claude(input_buf);
        else if (input_target == IN_TODO) job_submit(T_TODO, "POST", "/todo/add", input_buf, input_len, NULL);
    }
    input_target = IN_NONE; input_len = 0; input_buf[0] = 0;
}

int main(int argc, char *argv[]) {
    /* Where were we started from? As ARK's launcher we run as .../ARK_01234/VBOOT.PBP,
       otherwise from PSP/GAME/Pocket/EBOOT.PBP. Our files always live in PSP/GAME/Pocket. */
    if (argc > 0 && argv[0]) {
        const char *slash = strrchr(argv[0], '/');
        if (slash && strcasecmp(slash + 1, "VBOOT.PBP") == 0) {
            launcher_mode = 1;
            snprintf(ark_dir, sizeof ark_dir, "%.*s/", (int)(slash - argv[0]), argv[0]);
#ifdef __PSP__
            snprintf(data_dir, sizeof data_dir, "ms0:/PSP/GAME/Pocket/");
#endif
        } else if (slash && strchr(argv[0], ':')) {
            snprintf(data_dir, sizeof data_dir, "%.*s/", (int)(slash - argv[0]), argv[0]);
        }
    }
    scePowerSetClockFrequency(333, 333, 166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    char cfgpath[200]; snprintf(cfgpath, sizeof cfgpath, "%sconfig.txt", data_dir);
    config_load(cfgpath);

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) return 1;
    SDL_Window *win = SDL_CreateWindow("Pocket", 0, 0, SCREEN_W, SCREEN_H, 0);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    if (gfx_init(ren, data_dir) != 0) { SDL_Quit(); return 1; }
    IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);
    music_audio_init();

    load_recent();
    load_choices();
    load_wall();
    char libcache[200]; snprintf(libcache, sizeof libcache, "%slibrary.cache", data_dir);
#ifdef __PSP__
    library_scan_async("ms0:/", "Pocket", libcache, cfgpath);
    music_scan_async("ms0:/MUSIC");
#else
    music_scan_async("ms0/MUSIC");
    library_scan_async("ms0/", "Pocket", libcache, cfgpath);
#endif

    jobs_start();
    /* Games and Music work offline; only use Wi-Fi once the bridge is set up */
    bridge_setup = strcmp(g_cfg.token, "change-me") != 0 && g_cfg.token[0];
    if (net_modules_load() == 0 && bridge_setup) net_connect_async();

    int running = 1, fetched_once = 0;
    while (running) {
        SDL_Event ev;
        int got_text = 0;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = 0;
            else if (ev.type == SDL_TEXTINPUT && input_target != IN_NONE) {
                int n = (int)strlen(ev.text.text);
                if (input_len + n < (int)sizeof input_buf - 1) { memcpy(input_buf + input_len, ev.text.text, n); input_len += n; input_buf[input_len] = 0; }
                got_text = 1;
            }
        }
        /* SDL delivers the keyboard's text in one burst once you press Enter;
           an empty burst means the keyboard was cancelled. */
        if (input_target != IN_NONE && (got_text || !SDL_IsTextInputActive())) commit_input();

        net_watch();
        if (!fetched_once && net_state() == 2) { fetch_today(); fetched_once = 1; }

        Result r;
        while (job_poll(&r)) handle_result(&r);
        music_update();

        input_update();
        build_shelves();
        if (pick_console >= 0) update_picker();
        else if (input_target == IN_NONE && !launch_pending) {
            switch (screen) {
            case S_HOME: update_home(); break;
            case S_TODAY: update_today(); break;
            case S_REMOTE: update_remote(); break;
            case S_CLAUDE: update_claude(); break;
            case S_SETTINGS: update_settings(); break;
            case S_GAMES: update_games(); break;
            case S_MUSIC: update_music(); break;
            case S_WALL: update_wall(); break;
            }
        }

        draw_wallpaper();
        if (screen != S_HOME && screen != S_WALL) fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 70));   /* dim behind apps */
        switch (screen) {
        case S_HOME: draw_home(); break;
        case S_TODAY: draw_today(); break;
        case S_REMOTE: draw_remote(); break;
        case S_CLAUDE: draw_claude(); break;
        case S_SETTINGS: draw_settings(); break;
        case S_GAMES: draw_games(); break;
        case S_MUSIC: draw_music(); break;
        case S_WALL: draw_wall(); break;
        }
        draw_picker();
        draw_launch_overlay();
        /* simple open animation: fade in from black */
        if (anim_t < 1.f) { fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, (Uint8)(160 * (1.f - anim_t)))); anim_t += 0.12f; }
        SDL_RenderPresent(ren);
    }

    gfx_shutdown();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    sceKernelExitGame();
    return 0;
}
