#include "gfx.h"
#include <SDL2_gfxPrimitives.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

SDL_Renderer *g_ren;
static TTF_Font *fonts[F_COUNT];
static SDL_Texture *wallpaper;

/* ---------- text cache (small LRU) ---------- */
#define CACHE_N 160
typedef struct {
    Uint32 hash;
    int font, wrap;
    Uint32 color;
    char *str;
    SDL_Texture *tex;
    int w, h;
    Uint32 last_used;
} CacheEntry;
static CacheEntry cache[CACHE_N];
static Uint32 frame_tick;

static Uint32 hash_str(const char *s) {
    Uint32 h = 2166136261u;
    while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
    return h;
}

static CacheEntry *cache_get(FontId f, const char *s, Rgba c, int wrap) {
    Uint32 h = hash_str(s);
    Uint32 col = ((Uint32)c.r << 24) | ((Uint32)c.g << 16) | ((Uint32)c.b << 8) | c.a;
    int i, victim = 0;
    frame_tick++;
    for (i = 0; i < CACHE_N; i++) {
        CacheEntry *e = &cache[i];
        if (e->tex && e->hash == h && e->font == (int)f && e->color == col &&
            e->wrap == wrap && strcmp(e->str, s) == 0) {
            e->last_used = frame_tick;
            return e;
        }
        if (!cache[i].tex) { victim = i; break; }
        if (cache[i].last_used < cache[victim].last_used) victim = i;
    }
    CacheEntry *e = &cache[victim];
    if (e->tex) { SDL_DestroyTexture(e->tex); free(e->str); e->tex = NULL; }

    SDL_Color sc = { c.r, c.g, c.b, 255 };
    SDL_Surface *surf = wrap > 0
        ? TTF_RenderUTF8_Blended_Wrapped(fonts[f], s, sc, (Uint32)wrap)
        : TTF_RenderUTF8_Blended(fonts[f], s, sc);
    if (!surf) return NULL;
    e->tex = SDL_CreateTextureFromSurface(g_ren, surf);
    e->w = surf->w; e->h = surf->h;
    SDL_FreeSurface(surf);
    if (!e->tex) return NULL;
    SDL_SetTextureAlphaMod(e->tex, c.a);
    e->hash = h; e->font = f; e->color = col; e->wrap = wrap;
    e->str = strdup(s);
    e->last_used = frame_tick;
    return e;
}

static void blit(CacheEntry *e, int x, int y) {
    SDL_Rect dst = { x, y, e->w, e->h };
    SDL_RenderCopy(g_ren, e->tex, NULL, &dst);
}

void text_draw(FontId f, const char *s, int x, int y, Rgba c) {
    if (!s || !*s) return;
    CacheEntry *e = cache_get(f, s, c, 0);
    if (e) blit(e, x, y);
}
void text_draw_center(FontId f, const char *s, int cx, int y, Rgba c) {
    if (!s || !*s) return;
    CacheEntry *e = cache_get(f, s, c, 0);
    if (e) blit(e, cx - e->w / 2, y);
}
void text_draw_right(FontId f, const char *s, int rx, int y, Rgba c) {
    if (!s || !*s) return;
    CacheEntry *e = cache_get(f, s, c, 0);
    if (e) blit(e, rx - e->w, y);
}
int text_draw_wrapped(FontId f, const char *s, int x, int y, int w, Rgba c, int draw) {
    if (!s || !*s) return 0;
    CacheEntry *e = cache_get(f, s, c, w);
    if (!e) return 0;
    if (draw) blit(e, x, y);
    return e->h;
}
int text_width(FontId f, const char *s) {
    int w = 0, h = 0;
    TTF_SizeUTF8(fonts[f], s, &w, &h);
    return w;
}
int text_height(FontId f) { return TTF_FontHeight(fonts[f]); }

/* Copy s into out, shortened with an ellipsis so it fits maxw pixels. */
const char *text_fit(FontId f, const char *s, int maxw, char *out, int outlen) {
    snprintf(out, outlen, "%s", s);
    if (text_width(f, out) <= maxw) return out;
    int n = (int)strlen(out);
    while (n > 0) {
        n--;
        while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80) n--;   /* stay on a UTF-8 boundary */
        while (n > 0 && out[n - 1] == ' ') n--;
        if (n + 4 > outlen) continue;
        memcpy(out + n, "…", 4);
        if (text_width(f, out) <= maxw) return out;
        out[n] = 0;
    }
    return out;
}

/* ---------- shapes ---------- */
void fill_rrect(int x, int y, int w, int h, int r, Rgba c) {
    roundedBoxRGBA(g_ren, x, y, x + w - 1, y + h - 1, r, c.r, c.g, c.b, c.a);
}
void stroke_rrect(int x, int y, int w, int h, int r, Rgba c) {
    roundedRectangleRGBA(g_ren, x, y, x + w - 1, y + h - 1, r, c.r, c.g, c.b, c.a);
}
void fill_circle(int cx, int cy, int r, Rgba c) {
    filledCircleRGBA(g_ren, cx, cy, r, c.r, c.g, c.b, c.a);
}
void stroke_circle(int cx, int cy, int r, Rgba c) {
    aacircleRGBA(g_ren, cx, cy, r, c.r, c.g, c.b, c.a);
}
void thick_line(int x1, int y1, int x2, int y2, int w, Rgba c) {
    thickLineRGBA(g_ren, x1, y1, x2, y2, w, c.r, c.g, c.b, c.a);
}
void fill_rect(int x, int y, int w, int h, Rgba c) {
    SDL_Rect r = { x, y, w, h };
    SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_ren, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(g_ren, &r);
}

/* Pre-rendered wallpaper: deep blue to violet gradient with two soft glows. */
static SDL_Texture *make_wallpaper(void) {
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ABGR8888);
    if (!s) return NULL;
    Uint32 *px = (Uint32 *)s->pixels;
    for (int y = 0; y < SCREEN_H; y++) {
        for (int x = 0; x < SCREEN_W; x++) {
            float t = (float)y / SCREEN_H;
            float r = 14 + 30 * t, g = 18 + 8 * t, b = 48 + 40 * t;
            /* glow 1: top-right, teal */
            float dx = x - 400.f, dy = y - 30.f;
            float d1 = 1.f - (dx * dx + dy * dy) / (220.f * 220.f);
            if (d1 > 0) { r += 10 * d1; g += 70 * d1; b += 90 * d1; }
            /* glow 2: bottom-left, magenta */
            dx = x - 60.f; dy = y - 250.f;
            float d2 = 1.f - (dx * dx + dy * dy) / (240.f * 240.f);
            if (d2 > 0) { r += 110 * d2; g += 20 * d2; b += 80 * d2; }
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            px[y * (s->pitch / 4) + x] = SDL_MapRGBA(s->format, (Uint8)r, (Uint8)g, (Uint8)b, 255);
        }
    }
    SDL_Texture *t = SDL_CreateTextureFromSurface(g_ren, s);
    SDL_FreeSurface(s);
    return t;
}

void draw_wallpaper(void) {
    if (wallpaper) SDL_RenderCopy(g_ren, wallpaper, NULL, NULL);
    else { SDL_SetRenderDrawColor(g_ren, 20, 20, 40, 255); SDL_RenderClear(g_ren); }
}

int gfx_init(SDL_Renderer *ren, const char *dir) {
    g_ren = ren;
    if (TTF_Init() != 0) return -1;
    char reg[200], semi[200];
    snprintf(reg, sizeof reg, "%sassets/Inter-Regular.otf", dir);
    snprintf(semi, sizeof semi, "%sassets/Inter-SemiBold.otf", dir);
    fonts[F_SMALL]  = TTF_OpenFont(reg, 10);
    fonts[F_BODY]   = TTF_OpenFont(reg, 13);
    fonts[F_BODY_B] = TTF_OpenFont(semi, 13);
    fonts[F_TITLE]  = TTF_OpenFont(semi, 17);
    fonts[F_HEAD]   = TTF_OpenFont(semi, 24);
    fonts[F_CLOCK]  = TTF_OpenFont(semi, 54);
    for (int i = 0; i < F_COUNT; i++) if (!fonts[i]) return -2;
    wallpaper = make_wallpaper();
    return 0;
}

void gfx_shutdown(void) {
    for (int i = 0; i < CACHE_N; i++) if (cache[i].tex) { SDL_DestroyTexture(cache[i].tex); free(cache[i].str); }
    for (int i = 0; i < F_COUNT; i++) if (fonts[i]) TTF_CloseFont(fonts[i]);
    if (wallpaper) SDL_DestroyTexture(wallpaper);
    TTF_Quit();
}
