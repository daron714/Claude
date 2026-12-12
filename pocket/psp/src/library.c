/*
 * Game library: finds PSP ISOs/CSOs, PSN and PS1 EBOOTs, emulators and other
 * homebrew on the memory stick, and pulls each one's title and icon.
 */
#include "library.h"
#include <SDL.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <zlib.h>
#ifdef __PSP__
#include <pspiofilemgr.h>
#endif

static Game games[MAX_GAMES];
static volatile int ngames, ready;

int library_ready(void) { return ready; }
int library_count(void) { return ngames; }
Game *library_get(int i) { return (i >= 0 && i < ngames) ? &games[i] : NULL; }

Tab kind_tab(Kind k) {
    switch (k) {
    case K_PSP: case K_PSN: return TAB_PSP;
    case K_PS1: return TAB_PS1;
    case K_EMU: return TAB_EMU;
    default: return TAB_APPS;
    }
}

static unsigned rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }
static unsigned rd16(const unsigned char *p) { return p[0] | (p[1] << 8); }

/* ---------- PARAM.SFO ---------- */
int sfo_get(const unsigned char *sfo, int len, const char *key, char *out, int outlen) {
    if (len < 20 || memcmp(sfo, "\0PSF", 4) != 0) return 0;
    unsigned keys = rd32(sfo + 8), data = rd32(sfo + 12), n = rd32(sfo + 16);
    for (unsigned i = 0; i < n && 20 + i * 16 + 16 <= (unsigned)len; i++) {
        const unsigned char *e = sfo + 20 + i * 16;
        unsigned ko = keys + rd16(e), dlen = rd32(e + 4), doff = data + rd32(e + 12);
        if (ko >= (unsigned)len || doff + dlen > (unsigned)len) continue;
        if (strcmp((const char *)sfo + ko, key) == 0) {
            int c = (int)dlen < outlen - 1 ? (int)dlen : outlen - 1;
            memcpy(out, sfo + doff, c);
            out[c] = 0;
            return 1;
        }
    }
    return 0;
}

/* ---------- disc images: plain ISO and CSO (v1) ---------- */
typedef struct {
    FILE *f;
    int cso;
    unsigned block_size, align, nblocks;
    unsigned *index;
    unsigned char *blk, *cbuf;
    int cached;                 /* block currently in blk, -1 = none */
} Image;

static int img_open(Image *im, const char *path) {
    memset(im, 0, sizeof *im);
    im->cached = -1;
    im->f = fopen(path, "rb");
    if (!im->f) return -1;
    unsigned char h[24];
    if (fread(h, 1, 24, im->f) != 24) return -1;
    if (memcmp(h, "CISO", 4) == 0) {
        im->cso = 1;
        unsigned long long total = rd32(h + 8) | ((unsigned long long)rd32(h + 12) << 32);
        im->block_size = rd32(h + 16);
        im->align = h[21];
        if (im->block_size == 0 || im->block_size > 0x20000) return -1;
        im->nblocks = (unsigned)((total + im->block_size - 1) / im->block_size);
        im->index = malloc((im->nblocks + 1) * 4);
        im->blk = malloc(im->block_size);
        im->cbuf = malloc(im->block_size * 2 + 64);
        if (!im->index || !im->blk || !im->cbuf) return -1;
        fseek(im->f, 24, SEEK_SET);
        unsigned char *raw = (unsigned char *)im->index;
        if (fread(raw, 4, im->nblocks + 1, im->f) != im->nblocks + 1) return -1;
        for (unsigned i = 0; i <= im->nblocks; i++) im->index[i] = rd32(raw + i * 4);
    } else if (memcmp(h, "ZISO", 4) == 0 || memcmp(h, "DAX", 3) == 0 || memcmp(h, "JISO", 4) == 0) {
        return -1;              /* other compressed formats: no icon, but still launchable */
    }
    return 0;
}

static void img_close(Image *im) {
    if (im->f) fclose(im->f);
    free(im->index); free(im->blk); free(im->cbuf);
}

static int cso_block(Image *im, unsigned b) {
    if ((int)b == im->cached) return 0;
    if (b >= im->nblocks) return -1;
    unsigned raw0 = im->index[b], raw1 = im->index[b + 1];
    int plain = raw0 & 0x80000000u;
    unsigned long off = (unsigned long)(raw0 & 0x7FFFFFFFu) << im->align;
    unsigned long end = (unsigned long)(raw1 & 0x7FFFFFFFu) << im->align;
    unsigned long clen = end - off;
    if (clen > im->block_size * 2 + 64) clen = im->block_size * 2 + 64;
    fseek(im->f, (long)off, SEEK_SET);
    if (plain) {
        if (fread(im->blk, 1, im->block_size, im->f) != im->block_size) return -1;
    } else {
        size_t got = fread(im->cbuf, 1, clen, im->f);
        z_stream z; memset(&z, 0, sizeof z);
        if (inflateInit2(&z, -15) != Z_OK) return -1;
        z.next_in = im->cbuf; z.avail_in = (uInt)got;
        z.next_out = im->blk; z.avail_out = im->block_size;
        int r = inflate(&z, Z_FINISH);
        inflateEnd(&z);
        if (r != Z_STREAM_END && z.avail_out != 0) return -1;
    }
    im->cached = (int)b;
    return 0;
}

static int img_read(Image *im, unsigned long long off, unsigned char *out, unsigned len) {
    if (!im->cso) {
        fseek(im->f, (long)off, SEEK_SET);
        return fread(out, 1, len, im->f) == len ? 0 : -1;
    }
    while (len) {
        unsigned b = (unsigned)(off / im->block_size), o = (unsigned)(off % im->block_size);
        if (cso_block(im, b) != 0) return -1;
        unsigned n = im->block_size - o; if (n > len) n = len;
        memcpy(out, im->blk + o, n);
        out += n; off += n; len -= n;
    }
    return 0;
}

/* Find a name in an ISO9660 directory extent. Returns 0 and fills lba/size. */
static int iso_find(Image *im, unsigned dir_lba, unsigned dir_size, const char *name, unsigned *lba, unsigned *size) {
    unsigned char sec[2048];
    size_t nl = strlen(name);
    for (unsigned done = 0; done < dir_size; done += 2048) {
        if (img_read(im, (unsigned long long)(dir_lba + done / 2048) * 2048, sec, 2048) != 0) return -1;
        for (unsigned p = 0; p < 2048;) {
            unsigned rl = sec[p];
            if (rl == 0) break;
            if (p + rl > 2048) break;
            unsigned fl = sec[p + 32];
            const char *fn = (const char *)sec + p + 33;
            if ((fl == nl || (fl > nl && fn[nl] == ';')) && strncasecmp(fn, name, nl) == 0) {
                *lba = rd32(sec + p + 2); *size = rd32(sec + p + 10);
                return 0;
            }
            p += rl;
        }
    }
    return -1;
}

unsigned char *image_read_file(const char *image, const char *inner, int *len) {
    Image im;
    unsigned char *out = NULL;
    *len = 0;
    if (img_open(&im, image) != 0) { img_close(&im); return NULL; }
    unsigned char pvd[2048];
    if (img_read(&im, 16 * 2048, pvd, 2048) != 0 || memcmp(pvd + 1, "CD001", 5) != 0) goto done;
    unsigned lba = rd32(pvd + 156 + 2), size = rd32(pvd + 156 + 10);
    char part[64];
    const char *p = inner;
    while (*p) {
        const char *slash = strchr(p, '/');
        int n = slash ? (int)(slash - p) : (int)strlen(p);
        if (n >= (int)sizeof part) goto done;
        memcpy(part, p, n); part[n] = 0;
        if (iso_find(&im, lba, size, part, &lba, &size) != 0) goto done;
        p += n + (slash ? 1 : 0);
    }
    if (size == 0 || size > 512 * 1024) goto done;
    out = malloc(size);
    if (out && img_read(&im, (unsigned long long)lba * 2048, out, size) == 0) *len = (int)size;
    else { free(out); out = NULL; }
done:
    img_close(&im);
    return out;
}

/* ---------- PBP (EBOOT) ---------- */
static unsigned char *pbp_section(FILE *f, const unsigned *offs, int idx, long fsize, int *len) {
    unsigned a = offs[idx], b = idx < 7 ? offs[idx + 1] : (unsigned)fsize;
    *len = 0;
    if (b <= a || b - a > 512 * 1024) return NULL;
    unsigned char *buf = malloc(b - a);
    fseek(f, (long)a, SEEK_SET);
    if (!buf || fread(buf, 1, b - a, f) != b - a) { free(buf); return NULL; }
    *len = (int)(b - a);
    return buf;
}

/* ---------- classification ---------- */
static const char *EMU_HINTS[] = {
    "nes", "fceu", "nester", "snes", "snes9x", "gba", "gpsp", "tempgba", "gameboy", "gbc", "masterboy",
    "genesis", "megadrive", "picodrive", "dgen", "sega", "mame", "neo", "ngpsp", "pce", "temper",
    "n64", "daedalus", "atari", "stella", "dosbox", "scummvm", "retro", "emu", "msx", "wonder", "lynx", "psp1",
};
static int looks_like_emulator(const char *a, const char *b) {
    char s[300];
    snprintf(s, sizeof s, "%s %s", a, b);
    for (char *c = s; *c; c++) *c = (char)tolower((unsigned char)*c);
    for (size_t i = 0; i < sizeof EMU_HINTS / sizeof *EMU_HINTS; i++) if (strstr(s, EMU_HINTS[i])) return 1;
    return 0;
}

static Game *add(void) {
    if (ngames >= MAX_GAMES) return NULL;
    Game *g = &games[ngames];
    memset(g, 0, sizeof *g);
    return g;
}

static int has_ext(const char *n, const char *ext) {
    size_t a = strlen(n), b = strlen(ext);
    return a > b && n[a - b - 1] == '.' && strcasecmp(n + a - b, ext) == 0;
}

/* Short 8.3 path for an ISO, which is what ARK's ISO driver is given. */
static void short_path(const char *dir, const char *long_name, char *out, int outlen) {
    snprintf(out, outlen, "%s/%s", dir, long_name);
#ifdef __PSP__
    SceUID d = sceIoDopen(dir);
    if (d < 0) return;
    SceIoFatDirentPrivate priv;
    SceIoDirent e;
    for (;;) {
        memset(&e, 0, sizeof e); memset(&priv, 0, sizeof priv);
        priv.size = sizeof priv;
        e.d_private = &priv;
        if (sceIoDread(d, &e) <= 0) break;
        if (strcasecmp(e.d_name, long_name) == 0 && priv.s_name[0]) {
            snprintf(out, outlen, "%s/%s", dir, priv.s_name);
            break;
        }
    }
    sceIoDclose(d);
#endif
}

static void scan_iso_dir(const char *dir, int depth) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[300];
    while ((e = readdir(d)) && ngames < MAX_GAMES) {
        if (e->d_name[0] == '.') continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        int is_img = has_ext(e->d_name, "iso") || has_ext(e->d_name, "cso") || has_ext(e->d_name, "zso") ||
                     has_ext(e->d_name, "dax") || has_ext(e->d_name, "jso");
        if (!is_img) {
            if (depth < 1 && !strchr(e->d_name, '.')) scan_iso_dir(path, depth + 1);   /* one level of folders */
            continue;
        }
        Game *g = add(); if (!g) break;
        g->kind = K_PSP;
        short_path(dir, e->d_name, g->path, sizeof g->path);
        int sl = 0;
        unsigned char *sfo = image_read_file(path, "PSP_GAME/PARAM.SFO", &sl);
        if (!sfo || !sfo_get(sfo, sl, "TITLE", g->title, sizeof g->title)) {
            snprintf(g->title, sizeof g->title, "%s", e->d_name);
            char *dot = strrchr(g->title, '.'); if (dot) *dot = 0;
        }
        if (sfo) sfo_get(sfo, sl, "DISC_ID", g->id, sizeof g->id);
        free(sfo);
        g->icon = image_read_file(path, "PSP_GAME/ICON0.PNG", &g->icon_len);
        ngames++;
    }
    closedir(d);
}

static void scan_game_dir(const char *dir, const char *skip) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[300];
    while ((e = readdir(d)) && ngames < MAX_GAMES) {
        if (e->d_name[0] == '.' || (skip && strcasecmp(e->d_name, skip) == 0)) continue;
        snprintf(path, sizeof path, "%s/%s/EBOOT.PBP", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        unsigned char h[40];
        if (fread(h, 1, 40, f) != 40 || memcmp(h, "\0PBP", 4) != 0) { fclose(f); continue; }
        unsigned offs[8];
        for (int i = 0; i < 8; i++) offs[i] = rd32(h + 8 + i * 4);
        fseek(f, 0, SEEK_END); long fsize = ftell(f);
        Game *g = add(); if (!g) { fclose(f); break; }
        snprintf(g->path, sizeof g->path, "%s", path);
        int sl = 0; char cat[8] = "";
        unsigned char *sfo = pbp_section(f, offs, 0, fsize, &sl);
        if (!sfo || !sfo_get(sfo, sl, "TITLE", g->title, sizeof g->title)) snprintf(g->title, sizeof g->title, "%s", e->d_name);
        if (sfo) { sfo_get(sfo, sl, "CATEGORY", cat, sizeof cat); sfo_get(sfo, sl, "DISC_ID", g->id, sizeof g->id); }
        free(sfo);
        g->icon = pbp_section(f, offs, 1, fsize, &g->icon_len);
        fclose(f);
        if (!strcmp(cat, "ME")) g->kind = K_PS1;
        else if (!strcmp(cat, "EG")) g->kind = K_PSN;
        else g->kind = looks_like_emulator(g->title, e->d_name) ? K_EMU : K_APP;
        ngames++;
    }
    closedir(d);
}

static int cmp_title(const void *a, const void *b) {
    return strcasecmp(((const Game *)a)->title, ((const Game *)b)->title);
}

static char s_root[64], s_skip[64];

static int scan_thread(void *unused) {
    (void)unused;
    char dir[128];
    snprintf(dir, sizeof dir, "%sISO", s_root);       scan_iso_dir(dir, 0);
    snprintf(dir, sizeof dir, "%sPSP/GAME", s_root);  scan_game_dir(dir, s_skip);
    qsort(games, ngames, sizeof(Game), cmp_title);
    ready = 1;
    return 0;
}

void library_scan_async(const char *root, const char *skip_dir) {
    snprintf(s_root, sizeof s_root, "%s", root);
    snprintf(s_skip, sizeof s_skip, "%s", skip_dir ? skip_dir : "");
    SDL_Thread *t = SDL_CreateThread(scan_thread, "library", NULL);
    if (t) SDL_DetachThread(t); else scan_thread(NULL);
}
