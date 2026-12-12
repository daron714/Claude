#ifndef POCKET_GFX_H
#define POCKET_GFX_H

#include <SDL.h>
#include <SDL_ttf.h>

#define SCREEN_W 480
#define SCREEN_H 272

typedef enum { F_SMALL, F_BODY, F_BODY_B, F_TITLE, F_HEAD, F_CLOCK, F_COUNT } FontId;

typedef struct { Uint8 r, g, b, a; } Rgba;

extern SDL_Renderer *g_ren;

int  gfx_init(SDL_Renderer *ren, const char *dir);
void gfx_shutdown(void);

/* Text. Textures are cached by (font, color, wrap, string). */
void text_draw(FontId f, const char *s, int x, int y, Rgba c);
void text_draw_center(FontId f, const char *s, int cx, int y, Rgba c);
void text_draw_right(FontId f, const char *s, int rx, int y, Rgba c);
/* Wrapped text; returns height drawn. If draw==0 only measures. */
int  text_draw_wrapped(FontId f, const char *s, int x, int y, int w, Rgba c, int draw);
int  text_width(FontId f, const char *s);
int  text_height(FontId f);
const char *text_fit(FontId f, const char *s, int maxw, char *out, int outlen);

/* Shapes */
void fill_rrect(int x, int y, int w, int h, int r, Rgba c);
void stroke_rrect(int x, int y, int w, int h, int r, Rgba c);
void fill_circle(int cx, int cy, int r, Rgba c);
void stroke_circle(int cx, int cy, int r, Rgba c);
void thick_line(int x1, int y1, int x2, int y2, int w, Rgba c);
void fill_rect(int x, int y, int w, int h, Rgba c);
void draw_wallpaper(void);

/* Wallpaper colours: gradient top and bottom, plus the colour each glow adds. */
typedef struct { Uint8 top[3], bot[3], g1[3], g2[3]; } Wall;
void gfx_set_wallpaper(const Wall *w);
SDL_Texture *gfx_wall_preview(const Wall *w, int w_px, int h_px);   /* caller destroys */

static inline Rgba rgba(Uint8 r, Uint8 g, Uint8 b, Uint8 a) { Rgba c = { r, g, b, a }; return c; }

#endif
