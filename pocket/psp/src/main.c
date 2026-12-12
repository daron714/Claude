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
#include "gfx.h"
#include "net.h"
#include "library.h"
#include "launch.h"
#include <SDL_image.h>

/* Module info and main-thread attributes come from SDL2main. */
PSP_HEAP_SIZE_KB(-1024);

enum { T_TODAY = 1, T_TODO, T_TV, T_ASK, T_VOICE, T_PING, T_RESET };
enum { S_HOME, S_TODAY, S_REMOTE, S_CLAUDE, S_SETTINGS, S_GAMES };
/* app ids (icon index) and the dock order */
enum { A_TODAY, A_REMOTE, A_CLAUDE, A_SETTINGS, A_GAMES };
static const int DOCK[] = { A_GAMES, A_TODAY, A_REMOTE, A_CLAUDE, A_SETTINGS };
static const int APP_SCREEN[] = { S_TODAY, S_REMOTE, S_CLAUDE, S_SETTINGS, S_GAMES };
#define NDOCK 5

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
static int screen = S_HOME, home_focus = 0;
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
static const char *MONTH[] = { "January", "February", "March", "April", "May", "June", "July",
                               "August", "September", "October", "November", "December" };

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
        fill_rrect(x, y, s, s, r, WHITE);
        fill_rrect(x, y, s, 17, r, RED);
        fill_rect(x, y + 11, s, 6, RED);
        char wd[4]; snprintf(wd, sizeof wd, "%.3s", WEEKDAY[sceRtcGetDayOfWeek(t.year, t.month, t.day)]);
        text_draw_center(F_SMALL, wd, cx, y + 2, WHITE);
        char d[8]; snprintf(d, sizeof d, "%d", t.day);
        text_draw_center(F_HEAD, d, cx, y + 18, INK);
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

static const char *APP_NAMES[] = { "Today", "Remote", "Claude", "Settings", "Games" };

/* ---------- game library glue ---------- */
static char recent_path[256];
static Game *recent_game(void) {
    if (!recent_path[0] || !library_ready()) return NULL;
    for (int i = 0; i < library_count(); i++) if (!strcmp(library_get(i)->path, recent_path)) return library_get(i);
    return NULL;
}
static SDL_Texture *game_tex(Game *g) {
    if (!g->tex && g->icon && g->icon_len > 0) {
        SDL_RWops *rw = SDL_RWFromConstMem(g->icon, g->icon_len);
        g->tex = IMG_LoadTexture_RW(g_ren, rw, 1);
        if (!g->tex) { free(g->icon); g->icon = NULL; g->icon_len = 0; }  /* bad PNG: stop retrying */
    }
    return (SDL_Texture *)g->tex;
}
static const char *KIND_LABEL[] = { "PSP", "PSP", "PlayStation", "Emulator", "App" };
/* Icon (or a styled placeholder) in a box, keeping the PSP 144x80 shape. */
static void draw_game_art(Game *g, int x, int y, int w, int h) {
    SDL_Texture *t = game_tex(g);
    if (t) { SDL_Rect d = { x, y, w, h }; SDL_RenderCopy(g_ren, t, NULL, &d); return; }
    static const Rgba tint[] = { {64,72,160,255}, {64,72,160,255}, {120,120,130,255}, {170,80,60,255}, {50,110,100,255} };
    fill_rrect(x, y, w, h, 8, tint[g->kind]);
    char line[64]; text_fit(F_BODY_B, g->title, w - 16, line, sizeof line);
    text_draw(F_BODY_B, line, x + 8, y + h / 2 - 12, WHITE);
    text_draw(F_SMALL, KIND_LABEL[g->kind], x + 8, y + h / 2 + 4, DIM);
}
static void save_recent(const Game *g) {
    char p[200]; snprintf(p, sizeof p, "%srecent.txt", data_dir);
    FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%s\n", g->path); fclose(f); }
}
static void load_recent(void) {
    char p[200]; snprintf(p, sizeof p, "%srecent.txt", data_dir);
    FILE *f = fopen(p, "r"); if (!f) return;
    if (fgets(recent_path, sizeof recent_path, f)) { char *nl = strpbrk(recent_path, "\r\n"); if (nl) *nl = 0; }
    fclose(f);
}
static char launch_msg[160]; static Game *launch_pending; static int launch_frames;
static void start_game(Game *g) {
    snprintf(launch_msg, sizeof launch_msg, "Starting %s…", g->title);
    launch_pending = g; launch_frames = 0;
}


/* ---------- HOME ---------- */
static void draw_home(void) {
    draw_status_bar(0);
    ScePspDateTime t; now_time(&t);
    char clk[16]; fmt_clock(clk, sizeof clk, &t);
    text_draw(F_CLOCK, clk, 22, 22, WHITE);
    char date[64];
    snprintf(date, sizeof date, "%s, %s %d", WEEKDAY[sceRtcGetDayOfWeek(t.year, t.month, t.day)], MONTH[t.month - 1], t.day);
    text_draw(F_TITLE, date, 25, 92, DIM);

    /* widgets */
    fill_rrect(276, 26, 188, 72, 16, GLASS); stroke_rrect(276, 26, 188, 72, 16, EDGE);
    if (today.loaded && today.temp[0]) {
        text_draw(F_HEAD, today.temp, 290, 36, WHITE);
        text_draw(F_BODY, today.cond, 290, 66, DIM);
        text_draw_right(F_SMALL, today.hilo, 452, 42, FAINT);
    } else text_draw(F_BODY, today.err[0] ? "Bridge offline" : "Loading weather…", 290, 52, DIM);

    fill_rrect(276, 106, 188, 72, 16, GLASS); stroke_rrect(276, 106, 188, 72, 16, EDGE);
    text_draw(F_SMALL, "UP NEXT", 290, 115, FAINT);
    if (today.nev > 0) {
        text_draw(F_BODY_B, today.ev[0].title, 290, 132, WHITE);
        text_draw(F_BODY, today.ev[0].time, 290, 152, BLUE);
    } else text_draw(F_BODY, today.loaded ? "Nothing else today" : "—", 290, 136, DIM);

    Game *rg = recent_game();
    if (rg) {
        fill_rrect(22, 118, 246, 62, 16, GLASS); stroke_rrect(22, 118, 246, 62, 16, EDGE);
        draw_game_art(rg, 30, 124, 90, 50);
        text_draw(F_SMALL, "JUMP BACK IN", 130, 126, FAINT);
        char line[64]; text_fit(F_BODY_B, rg->title, 130, line, sizeof line);
        text_draw(F_BODY_B, line, 130, 140, WHITE);
        draw_hint(130, 158, 't', "Play");
    } else {
        int open = 0; for (int i = 0; i < today.ntd; i++) if (!today.td[i].done) open++;
        char rem[48]; snprintf(rem, sizeof rem, open == 1 ? "1 reminder" : "%d reminders", open);
        if (today.loaded) text_draw(F_BODY, rem, 25, 120, FAINT);
    }

    /* dock */
    fill_rrect(40, 192, 400, 74, 22, GLASS); stroke_rrect(40, 192, 400, 74, 22, EDGE);
    for (int i = 0; i < NDOCK; i++) {
        int s = 44, cx = 80 + i * 80, y = 201;
        if (i == home_focus) {
            y -= 3;
            fill_rrect(cx - s / 2 - 4, y - 4, s + 8, s + 8, 15, rgba(255, 255, 255, 60));
        }
        draw_icon(DOCK[i], cx - s / 2, y, s);
        text_draw_center(F_SMALL, APP_NAMES[DOCK[i]], cx, 249, i == home_focus ? WHITE : DIM);
    }
}

static void update_home(void) {
    if (P(LEFT))  home_focus = (home_focus + NDOCK - 1) % NDOCK;
    if (P(RIGHT)) home_focus = (home_focus + 1) % NDOCK;
    if (P(TRIANGLE) && recent_game()) { start_game(recent_game()); return; }
    if (P(CROSS)) {
        screen = APP_SCREEN[DOCK[home_focus]]; anim_t = 0;
        if (screen == S_TODAY) fetch_today();
        if (screen == S_SETTINGS) job_submit(T_PING, "GET", "/ping", NULL, 0, NULL);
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
static const char *TAB_NAMES[TAB_COUNT] = { "PSP", "PlayStation", "Emulators", "Apps" };
static const char *TAB_EMPTY[TAB_COUNT] = {
    "No PSP games yet. Put .iso or .cso files in the ISO folder.",
    "No PlayStation games yet. PS1 EBOOTs go in PSP/GAME.",
    "No emulators found in PSP/GAME.",
    "No other apps found in PSP/GAME.",
};
static int g_tab, g_sel[TAB_COUNT];
static float g_scroll;           /* smooth scroll, in pixels */
static int tab_list[MAX_GAMES], tab_n;

static void build_tab(void) {
    tab_n = 0;
    for (int i = 0; i < library_count(); i++) if (kind_tab(library_get(i)->kind) == (Tab)g_tab) tab_list[tab_n++] = i;
    if (g_sel[g_tab] >= tab_n) g_sel[g_tab] = tab_n ? tab_n - 1 : 0;
}

#define G_COLS 3
#define G_TW 140
#define G_TH 78
#define G_ROWH 100
#define G_TOP 58

static void draw_games(void) {
    header("Games", NULL);
    /* category pills */
    int x = 118;
    for (int t = 0; t < TAB_COUNT; t++) {
        int w = text_width(F_SMALL, TAB_NAMES[t]) + 20;
        if (t == g_tab) fill_rrect(x, 24, w, 20, 10, WHITE);
        else fill_rrect(x, 24, w, 20, 10, GLASS);
        text_draw_center(F_SMALL, TAB_NAMES[t], x + w / 2, 28, t == g_tab ? INK : DIM);
        x += w + 6;
    }

    if (!library_ready()) {
        text_draw_center(F_TITLE, "Finding your games…", 240, 120, WHITE);
        text_draw_center(F_BODY, "This takes a few seconds with a big collection.", 240, 146, DIM);
        return;
    }
    build_tab();
    if (!tab_n) {
        text_draw_center(F_BODY, TAB_EMPTY[g_tab], 240, 130, DIM);
    } else {
        int sel = g_sel[g_tab], row = sel / G_COLS;
        float target = row > 0 ? (row - 0.5f) * G_ROWH : 0;
        float maxs = ((tab_n - 1) / G_COLS - 1) * (float)G_ROWH; if (maxs < 0) maxs = 0;
        if (target > maxs) target = maxs;
        g_scroll += (target - g_scroll) * 0.25f;

        SDL_Rect clip = { 0, G_TOP - 6, SCREEN_W, SCREEN_H - 24 - (G_TOP - 6) };
        SDL_RenderSetClipRect(g_ren, &clip);
        for (int k = 0; k < tab_n; k++) {
            Game *g = library_get(tab_list[k]);
            int r = k / G_COLS, c = k % G_COLS;
            int gx = 18 + c * (G_TW + 12), gy = G_TOP + r * G_ROWH - (int)g_scroll;
            if (gy + G_ROWH < G_TOP - 10 || gy > SCREEN_H) {
                /* off screen: free the texture to save memory */
                if (g->tex) { SDL_DestroyTexture((SDL_Texture *)g->tex); g->tex = NULL; }
                continue;
            }
            if (k == sel) {
                fill_rrect(gx - 5, gy - 5, G_TW + 10, G_TH + 10, 12, rgba(255, 255, 255, 230));
            }
            draw_game_art(g, gx, gy, G_TW, G_TH);
            char line[64]; text_fit(F_SMALL, g->title, G_TW, line, sizeof line);
            text_draw_center(F_SMALL, line, gx + G_TW / 2, gy + G_TH + 6, k == sel ? WHITE : DIM);
        }
        SDL_RenderSetClipRect(g_ren, NULL);
    }
    const char *h[][2] = { { "x", "Play" }, { "-", "L / R  Category" }, { "o", "Home" } };
    hint_bar(h, 3);
}

static void update_games(void) {
    if (P(CIRCLE)) { screen = S_HOME; return; }
    if (P(LTRIGGER)) { g_tab = (g_tab + TAB_COUNT - 1) % TAB_COUNT; g_scroll = 0; }
    if (P(RTRIGGER)) { g_tab = (g_tab + 1) % TAB_COUNT; g_scroll = 0; }
    if (!library_ready()) return;
    build_tab();
    int *sel = &g_sel[g_tab];
    if (P(LEFT) && *sel > 0) (*sel)--;
    if (P(RIGHT) && *sel < tab_n - 1) (*sel)++;
    if (P(UP) && *sel >= G_COLS) *sel -= G_COLS;
    if (P(DOWN) && *sel + G_COLS < tab_n) *sel += G_COLS;
    else if (P(DOWN) && *sel / G_COLS < (tab_n - 1) / G_COLS) *sel = tab_n - 1;
    if (P(CROSS) && tab_n) start_game(library_get(tab_list[*sel]));
}

/* ---------- SETTINGS ---------- */
static void setting_row(int y, const char *k, const char *v, Rgba vc) {
    text_draw(F_BODY, k, 32, y, WHITE);
    text_draw_right(F_BODY, v, 448, y, vc);
}

static void draw_settings(void) {
    header("Settings", NULL);
    fill_rrect(16, 56, 448, 176, 16, GLASS); stroke_rrect(16, 56, 448, 176, 16, EDGE);
    char v[96];
    int st = net_state();
    snprintf(v, sizeof v, "%s", st == 2 ? net_ip() : st == 1 ? "Connecting…" : st < 0 ? "Couldn't connect" : "Off");
    setting_row(68, "Wi-Fi", v, st == 2 ? GREEN : st < 0 ? RED : DIM);
    snprintf(v, sizeof v, "%s:%d", g_cfg.host, g_cfg.port);
    setting_row(96, "Bridge address", v, DIM);
    setting_row(124, "Bridge status", bridge_status, bridge_ok == 1 ? GREEN : bridge_ok == 0 ? RED : DIM);
    int pct = scePowerGetBatteryLifePercent();
    snprintf(v, sizeof v, "%d%%%s", pct, scePowerIsBatteryCharging() ? ", charging" : "");
    setting_row(152, "Battery", v, DIM);
    snprintf(v, sizeof v, "Network profile %d", g_cfg.profile);
    setting_row(180, "Connection", v, DIM);
    setting_row(208, "Home screen", launcher_mode ? "Pocket replaces the XMB" : "Opened from the XMB", launcher_mode ? GREEN : DIM);
    for (int i = 0; i < 5; i++) fill_rect(32, 89 + i * 28, 416, 1, rgba(255, 255, 255, 24));

    const char *h[][2] = { { "x", "Reconnect & test" }, { "s", "ARK Recovery" }, { "o", "Home" } };
    hint_bar(h, 3);
}

static void update_settings(void) {
    if (P(CIRCLE)) { screen = S_HOME; return; }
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

    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    SDL_Window *win = SDL_CreateWindow("Pocket", 0, 0, SCREEN_W, SCREEN_H, 0);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    if (gfx_init(ren, data_dir) != 0) { SDL_Quit(); return 1; }
    IMG_Init(IMG_INIT_PNG);

    load_recent();
#ifdef __PSP__
    library_scan_async("ms0:/", "Pocket");
#else
    library_scan_async("ms0/", "Pocket");
#endif

    jobs_start();
    if (net_modules_load() == 0) net_connect_async();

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

        if (!fetched_once && net_state() == 2) { fetch_today(); fetched_once = 1; }

        Result r;
        while (job_poll(&r)) handle_result(&r);

        input_update();
        if (input_target == IN_NONE) {
            switch (screen) {
            case S_HOME: update_home(); break;
            case S_TODAY: update_today(); break;
            case S_REMOTE: update_remote(); break;
            case S_CLAUDE: update_claude(); break;
            case S_SETTINGS: update_settings(); break;
            case S_GAMES: update_games(); break;
            }
        }

        draw_wallpaper();
        if (screen != S_HOME) fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 70));   /* dim behind apps */
        switch (screen) {
        case S_HOME: draw_home(); break;
        case S_TODAY: draw_today(); break;
        case S_REMOTE: draw_remote(); break;
        case S_CLAUDE: draw_claude(); break;
        case S_SETTINGS: draw_settings(); break;
        case S_GAMES: draw_games(); break;
        }
        if (launch_pending) {
            fill_rect(0, 0, SCREEN_W, SCREEN_H, rgba(0, 0, 0, 200));
            text_draw_center(F_TITLE, launch_msg, 240, 124, WHITE);
            /* draw the message for a couple of frames, then hand over to ARK */
            if (++launch_frames == 3) {
                save_recent(launch_pending);
                if (launch_game(launch_pending) < 0) snprintf(launch_msg, sizeof launch_msg, "Couldn't start that game. Press ○.");
            }
            if (launch_frames > 3 && P(CIRCLE)) launch_pending = NULL;
        }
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
