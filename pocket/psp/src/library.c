/*
 * Game library. Finds, on the memory stick:
 *   - PSP games: ISO/CSO/ZSO/DAX/JSO in ISO/ (and its subfolders)
 *   - PSN, PS1, emulator and other homebrew EBOOTs in PSP/GAME/
 *   - ROMs for other consoles in ROMS/ and inside emulator folders
 * and sorts everything onto per-console shelves. Titles read out of ISOs and
 * EBOOTs are cached, so a big collection only costs a full read the first time.
 * Icons and box art are loaded later, on demand, by a background thread.
 */
#include "library.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <zlib.h>
#ifdef __PSP__
#include <pspiofilemgr.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

const ConsoleInfo CONSOLES[C_COUNT] = {
    [C_PSP]    = { "PSP",                "PSP",     32,  64, 150, "Sony - PlayStation Portable" },
    [C_PS1]    = { "PlayStation",        "PS1",    104, 106, 122, "Sony - PlayStation" },
    [C_NES]    = { "NES",                "NES",    196,  46,  46, "Nintendo - Nintendo Entertainment System" },
    [C_SNES]   = { "Super Nintendo",     "SNES",   110,  86, 178, "Nintendo - Super Nintendo Entertainment System" },
    [C_N64]    = { "Nintendo 64",        "N64",     22, 136,  74, "Nintendo - Nintendo 64" },
    [C_GB]     = { "Game Boy",           "GB",     118, 140,  58, "Nintendo - Game Boy" },
    [C_GBC]    = { "Game Boy Color",     "GBC",    150,  62, 170, "Nintendo - Game Boy Color" },
    [C_GBA]    = { "Game Boy Advance",   "GBA",     72,  62, 176, "Nintendo - Game Boy Advance" },
    [C_MD]     = { "Genesis",            "Genesis", 66,  70,  84, "Sega - Mega Drive - Genesis" },
    [C_SMS]    = { "Master System",      "SMS",     30,  94, 184, "Sega - Master System - Mark III" },
    [C_GG]     = { "Game Gear",          "GG",      88,  88, 100, "Sega - Game Gear" },
    [C_PCE]    = { "TurboGrafx-16",      "PCE",    222, 112,  40, "NEC - PC Engine - TurboGrafx 16" },
    [C_NGP]    = { "Neo Geo Pocket",     "NGP",     52, 124, 204, "SNK - Neo Geo Pocket Color" },
    [C_WS]     = { "WonderSwan",         "WS",     196, 146,  36, "Bandai - WonderSwan Color" },
    [C_A2600]  = { "Atari 2600",         "2600",   150,  92,  42, "Atari - 2600" },
    [C_A7800]  = { "Atari 7800",         "7800",   168,  62,  62, "Atari - 7800" },
    [C_LYNX]   = { "Atari Lynx",         "Lynx",   226, 148,  40, "Atari - Lynx" },
    [C_ARCADE] = { "Arcade",             "Arcade", 200,  50, 120, "FBNeo - Arcade Games" },
    [C_EMUS]   = { "Emulators",          "Emus",    66, 140, 130, NULL },
    [C_APPS]   = { "Apps",               "Apps",    58, 118,  88, NULL },
};

static Game *games;
static int cap;
static volatile int ngames, ready;
static char s_root[64], s_skip[64], s_cache[200], s_config[200];

int library_ready(void) { return ready; }
int library_progress(void) { return ngames; }
int library_count(void) { return ready ? ngames : 0; }
Game *library_get(int i) { return (ready && i >= 0 && i < ngames) ? &games[i] : NULL; }
Game *library_find_src(const char *src) {
    for (int i = 0; i < library_count(); i++) if (!strcasecmp(games[i].src, src)) return &games[i];
    return NULL;
}

static unsigned rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }
static unsigned rd16(const unsigned char *p) { return p[0] | (p[1] << 8); }

/* ---------- directory listing (with 8.3 names and sizes on the PSP) ---------- */
typedef struct { char name[256]; char sname[16]; int is_dir; long size; } Ent;

static int list_dir(const char *dir, Ent **out) {
    int n = 0, c = 0;
    Ent *v = NULL;
#ifdef __PSP__
    SceUID d = sceIoDopen(dir);
    if (d < 0) { *out = NULL; return 0; }
    SceIoDirent e; SceIoFatDirentPrivate priv;
    for (;;) {
        memset(&e, 0, sizeof e); memset(&priv, 0, sizeof priv);
        priv.size = sizeof priv; e.d_private = &priv;
        if (sceIoDread(d, &e) <= 0) break;
        if (e.d_name[0] == '.') continue;
        if (n == c) { c = c ? c * 2 : 64; Ent *nv = realloc(v, c * sizeof *v); if (!nv) break; v = nv; }
        snprintf(v[n].name, sizeof v[n].name, "%s", e.d_name);
        snprintf(v[n].sname, sizeof v[n].sname, "%s", priv.s_name);
        v[n].is_dir = FIO_S_ISDIR(e.d_stat.st_mode);
        v[n].size = (long)e.d_stat.st_size;
        n++;
    }
    sceIoDclose(d);
#else
    DIR *d = opendir(dir);
    if (!d) { *out = NULL; return 0; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (n == c) { c = c ? c * 2 : 64; Ent *nv = realloc(v, c * sizeof *v); if (!nv) break; v = nv; }
        snprintf(v[n].name, sizeof v[n].name, "%s", e->d_name);
        v[n].sname[0] = 0;
        char p[512]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        v[n].is_dir = stat(p, &st) == 0 && S_ISDIR(st.st_mode);
        v[n].size = v[n].is_dir ? 0 : (long)st.st_size;
        n++;
    }
    closedir(d);
#endif
    *out = v;
    return n;
}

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

/* ---------- telling consoles apart ---------- */
static const struct { const char *ext; int console; } EXTS[] = {
    { "nes", C_NES }, { "fds", C_NES }, { "unf", C_NES },
    { "sfc", C_SNES }, { "smc", C_SNES }, { "fig", C_SNES }, { "swc", C_SNES },
    { "n64", C_N64 }, { "z64", C_N64 }, { "v64", C_N64 },
    { "gb", C_GB }, { "gbc", C_GBC }, { "gba", C_GBA },
    { "md", C_MD }, { "gen", C_MD }, { "smd", C_MD },
    { "sms", C_SMS }, { "gg", C_GG }, { "pce", C_PCE },
    { "ngp", C_NGP }, { "ngc", C_NGP }, { "ws", C_WS }, { "wsc", C_WS },
    { "a26", C_A2600 }, { "a78", C_A7800 }, { "lnx", C_LYNX },
};
/* Extensions that could be anything: only counted when the folder says which console. */
static const char *AMBIGUOUS[] = { "zip", "7z", "bin", "rom" };

/* Folder and emulator names, written lowercase with spaces and punctuation removed. */
static const struct { const char *alias; int console; } ALIASES[] = {
    { "nes", C_NES }, { "famicom", C_NES }, { "nintendoentertainmentsystem", C_NES }, { "nesterj", C_NES },
    { "fceu", C_NES }, { "fceumm", C_NES }, { "nestopia", C_NES },
    { "snes", C_SNES }, { "sfc", C_SNES }, { "supernintendo", C_SNES }, { "superfamicom", C_SNES },
    { "supernintendoentertainmentsystem", C_SNES }, { "snes9x", C_SNES }, { "snes9xtyl", C_SNES }, { "snes9xtylmecm", C_SNES },
    { "n64", C_N64 }, { "nintendo64", C_N64 }, { "daedalus", C_N64 }, { "daedalusx64", C_N64 },
    { "gb", C_GB }, { "gameboy", C_GB },
    { "gbc", C_GBC }, { "gameboycolor", C_GBC }, { "gameboycolour", C_GBC }, { "masterboy", C_GBC },
    { "gba", C_GBA }, { "gameboyadvance", C_GBA }, { "gpsp", C_GBA }, { "gpspkai", C_GBA }, { "tempgba", C_GBA },
    { "md", C_MD }, { "genesis", C_MD }, { "megadrive", C_MD }, { "segagenesis", C_MD }, { "picodrive", C_MD }, { "dgen", C_MD },
    { "sms", C_SMS }, { "mastersystem", C_SMS }, { "segamastersystem", C_SMS },
    { "gg", C_GG }, { "gamegear", C_GG }, { "segagamegear", C_GG },
    { "pce", C_PCE }, { "pcengine", C_PCE }, { "turbografx", C_PCE }, { "turbografx16", C_PCE }, { "tg16", C_PCE }, { "temper", C_PCE },
    { "ngp", C_NGP }, { "ngpc", C_NGP }, { "neogeopocket", C_NGP }, { "neogeopocketcolor", C_NGP }, { "ngpsp", C_NGP }, { "race", C_NGP },
    { "ws", C_WS }, { "wsc", C_WS }, { "wonderswan", C_WS }, { "wonderswancolor", C_WS },
    { "atari2600", C_A2600 }, { "a2600", C_A2600 }, { "2600", C_A2600 }, { "stella", C_A2600 },
    { "atari7800", C_A7800 }, { "a7800", C_A7800 }, { "7800", C_A7800 }, { "prosystem", C_A7800 },
    { "lynx", C_LYNX }, { "atarilynx", C_LYNX }, { "handy", C_LYNX },
    { "arcade", C_ARCADE }, { "mame", C_ARCADE }, { "fba", C_ARCADE }, { "fbneo", C_ARCADE }, { "finalburn", C_ARCADE },
    { "finalburnalpha", C_ARCADE }, { "neogeo", C_ARCADE }, { "cps1", C_ARCADE }, { "cps2", C_ARCADE },
};

static void squash(const char *in, char *out, int outlen) {
    int n = 0;
    for (; *in && n < outlen - 1; in++) if (isalnum((unsigned char)*in)) out[n++] = (char)tolower((unsigned char)*in);
    out[n] = 0;
}

/* Guess a console from a name like "Game Boy Advance", "Nintendo - SNES" or "gpSP Kai (GBA)". */
static int guess_console(const char *text) {
    char whole[256]; squash(text, whole, sizeof whole);
    size_t na = sizeof ALIASES / sizeof *ALIASES;
    for (size_t i = 0; i < na; i++) if (!strcmp(whole, ALIASES[i].alias)) return ALIASES[i].console;
    /* single words, e.g. "(GBA)" */
    char tok[64]; int t = 0;
    for (const char *p = text;; p++) {
        if (isalnum((unsigned char)*p) && t < (int)sizeof tok - 1) { tok[t++] = (char)tolower((unsigned char)*p); continue; }
        if (t) {
            tok[t] = 0;
            for (size_t i = 0; i < na; i++) if (!strcmp(tok, ALIASES[i].alias)) return ALIASES[i].console;
            t = 0;
        }
        if (!*p) break;
    }
    /* longer names inside longer folder names, e.g. "Nintendo - Game Boy Advance" */
    int best = -1; size_t bestlen = 0;
    for (size_t i = 0; i < na; i++) {
        size_t l = strlen(ALIASES[i].alias);
        if (l >= 7 && l > bestlen && strstr(whole, ALIASES[i].alias)) { best = ALIASES[i].console; bestlen = l; }
    }
    return best;
}

static const char *ext_of(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && dot != name ? dot + 1 : "";
}

static int folder_console(const char *path) {
    /* check folder names from the deepest one up */
    char buf[512]; snprintf(buf, sizeof buf, "%s", path);
    char *slash = strrchr(buf, '/');
    while (slash) {
        *slash = 0;
        char *prev = strrchr(buf, '/');
        const char *comp = prev ? prev + 1 : buf;
        if (*comp && !strchr(comp, ':')) {
            int c = guess_console(comp);
            if (c >= 0) return c;
        }
        slash = prev;
    }
    return -1;
}

int rom_console(const char *path) {
    const char *slash = strrchr(path, '/');
    const char *ext = ext_of(slash ? slash + 1 : path);
    for (size_t i = 0; i < sizeof EXTS / sizeof *EXTS; i++) if (!strcasecmp(ext, EXTS[i].ext)) return EXTS[i].console;
    for (size_t i = 0; i < sizeof AMBIGUOUS / sizeof *AMBIGUOUS; i++)
        if (!strcasecmp(ext, AMBIGUOUS[i])) return folder_console(path);
    return -1;
}

/* "Super Mario Bros. 3 (USA) (Rev 1) [!].nes" -> "Super Mario Bros. 3" */
void rom_title(const char *filename, char *out, int outlen) {
    snprintf(out, outlen, "%s", filename);
    char *dot = strrchr(out, '.'); if (dot && dot != out) *dot = 0;
    for (char *c = out; *c; c++) if (*c == '_') *c = ' ';
    char keep[256]; snprintf(keep, sizeof keep, "%s", out);
    for (;;) {
        int n = (int)strlen(out);
        while (n && out[n - 1] == ' ') out[--n] = 0;
        if (n && (out[n - 1] == ')' || out[n - 1] == ']')) {
            char open = out[n - 1] == ')' ? '(' : '[';
            char *o = strrchr(out, open);
            if (o && o != out) { *o = 0; continue; }
        }
        break;
    }
    if (!out[0]) snprintf(out, outlen, "%s", keep);
}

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

/* ---------- adding entries ---------- */
static Game *add(void) {
    if (ngames >= MAX_GAMES) return NULL;
    if (ngames == cap) {
        int nc = cap ? cap * 2 : 256; if (nc > MAX_GAMES) nc = MAX_GAMES;
        Game *ng = realloc(games, nc * sizeof *ng);
        if (!ng) return NULL;
        games = ng; cap = nc;
    }
    Game *g = &games[ngames];
    memset(g, 0, sizeof *g);
    return g;
}
static int console_of_kind(int k) {
    switch (k) {
    case K_PSP: case K_PSN: return C_PSP;
    case K_PS1: return C_PS1;
    case K_EMU: return C_EMUS;
    default: return C_APPS;
    }
}

static int has_ext(const char *n, const char *ext) { return !strcasecmp(ext_of(n), ext); }

/* ---------- the title cache ---------- */
typedef struct { char *src; long size; int kind; char *id, *path, *title; } CacheEnt;
static CacheEnt *cache; static int ncache;

static int cmp_cache(const void *a, const void *b) { return strcmp(((const CacheEnt *)a)->src, ((const CacheEnt *)b)->src); }

static void cache_load(void) {
    if (!s_cache[0]) return;
    FILE *f = fopen(s_cache, "r");
    if (!f) return;
    char line[800]; int c = 0;
    if (!fgets(line, sizeof line, f) || strncmp(line, "pocket-library 1", 16) != 0) { fclose(f); return; }
    while (fgets(line, sizeof line, f)) {
        char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
        char *fld[6]; int nf = 0; char *p = line;
        while (nf < 6) { fld[nf++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
        if (nf != 6) continue;
        if (ncache == c) { c = c ? c * 2 : 128; CacheEnt *nv = realloc(cache, c * sizeof *nv); if (!nv) break; cache = nv; }
        CacheEnt *e = &cache[ncache++];
        e->src = strdup(fld[0]); e->size = atol(fld[1]); e->kind = atoi(fld[2]);
        e->id = strdup(fld[3]); e->path = strdup(fld[4]); e->title = strdup(fld[5]);
    }
    fclose(f);
    if (ncache > 1) qsort(cache, ncache, sizeof *cache, cmp_cache);
}
static const CacheEnt *cache_find(const char *src, long size) {
    if (!ncache) return NULL;
    CacheEnt key = { (char *)src, 0, 0, 0, 0, 0 };
    const CacheEnt *e = bsearch(&key, cache, ncache, sizeof *cache, cmp_cache);
    return e && e->size == size ? e : NULL;
}
static void cache_free(void) {
    for (int i = 0; i < ncache; i++) { free(cache[i].src); free(cache[i].id); free(cache[i].path); free(cache[i].title); }
    free(cache); cache = NULL; ncache = 0;
}
static long *sizes;      /* file size per entry, for writing the cache */
static void note_size(int i, long size) {
    static int scap;
    if (i >= scap) { int nc = scap ? scap * 2 : 256; while (nc <= i) nc *= 2; long *nv = realloc(sizes, nc * sizeof *nv); if (!nv) return; sizes = nv; scap = nc; }
    sizes[i] = size;
}
static void cache_save(void) {
    if (!s_cache[0]) return;
    FILE *f = fopen(s_cache, "w");
    if (!f) return;
    fprintf(f, "pocket-library 1\n");
    for (int i = 0; i < ngames; i++) {
        Game *g = &games[i];
        if (g->kind == K_ROM) continue;           /* ROM titles come from file names: nothing to save */
        fprintf(f, "%s\t%ld\t%d\t%s\t%s\t%s\n", g->src, sizes ? sizes[i] : 0, g->kind, g->id, g->path, g->title);
    }
    fclose(f);
}

/* ---------- PSP games (ISO/ folder) ---------- */
static void scan_iso_dir(const char *dir, int depth) {
    Ent *v; int n = list_dir(dir, &v);
    char path[400];
    for (int i = 0; i < n && ngames < MAX_GAMES; i++) {
        Ent *e = &v[i];
        snprintf(path, sizeof path, "%s/%s", dir, e->name);
        if (e->is_dir) { if (depth < 1) scan_iso_dir(path, depth + 1); continue; }
        if (!(has_ext(e->name, "iso") || has_ext(e->name, "cso") || has_ext(e->name, "zso") ||
              has_ext(e->name, "dax") || has_ext(e->name, "jso"))) continue;
        Game *g = add(); if (!g) break;
        g->kind = K_PSP; g->console = C_PSP;
        snprintf(g->src, sizeof g->src, "%s", path);
        const CacheEnt *c = cache_find(path, e->size);
        if (c) {
            snprintf(g->title, sizeof g->title, "%s", c->title);
            snprintf(g->id, sizeof g->id, "%s", c->id);
            snprintf(g->path, sizeof g->path, "%s", c->path);
        } else {
            /* ARK's ISO driver is given the short 8.3 name */
            snprintf(g->path, sizeof g->path, "%s/%s", dir, e->sname[0] ? e->sname : e->name);
            int sl = 0;
            unsigned char *sfo = image_read_file(path, "PSP_GAME/PARAM.SFO", &sl);
            if (!sfo || !sfo_get(sfo, sl, "TITLE", g->title, sizeof g->title)) {
                snprintf(g->title, sizeof g->title, "%s", e->name);
                char *dot = strrchr(g->title, '.'); if (dot) *dot = 0;
            }
            if (sfo) sfo_get(sfo, sl, "DISC_ID", g->id, sizeof g->id);
            free(sfo);
        }
        note_size(ngames, e->size);
        ngames++;
    }
    free(v);
}

/* ---------- RetroArch ---------- */
static char ra_dir[200];                 /* "ms0:/PSP/GAME/RetroArch/" */
static char ra_eboot[220];
static char (*cores)[64]; static int ncores;
static char override_core[C_COUNT][200];

static const char *CORE_PREFS[C_COUNT][5] = {
    [C_NES]    = { "fceumm", "nestopia", "quicknes" },
    /* snes9x2002 is the only SNES core that holds full speed in most games on a
       333 MHz PSP; 2005 is more accurate but slower. "Play with" switches. */
    [C_SNES]   = { "snes9x2002", "snes9x2005", "snes9x2005_plus", "snes9x2010", "snes9x" },
    [C_GB]     = { "gambatte", "gearboy", "tgbdual", "mgba" },
    [C_GBC]    = { "gambatte", "gearboy", "tgbdual", "mgba" },
    [C_GBA]    = { "gpsp", "mgba", "vba" },
    [C_MD]     = { "picodrive", "genesis_plus_gx" },
    [C_SMS]    = { "picodrive", "genesis_plus_gx", "smsplus", "gearsystem" },
    [C_GG]     = { "picodrive", "genesis_plus_gx", "gearsystem" },
    [C_PCE]    = { "mednafen_pce_fast", "pce_fast", "mednafen_pce", "pce" },
    [C_NGP]    = { "mednafen_ngp", "race" },
    [C_WS]     = { "mednafen_wswan", "wswan" },
    [C_A2600]  = { "stella" },
    [C_A7800]  = { "prosystem" },
    [C_LYNX]   = { "handy", "mednafen_lynx" },
    [C_ARCADE] = { "fbalpha2012", "fbneo", "fbalpha", "mame2003", "mame2000" },
};

static void find_retroarch(const char *appdir) {
    char d[260]; snprintf(d, sizeof d, "%s/CORES", appdir);
    Ent *v; int n = list_dir(d, &v);
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (v[i].is_dir || !has_ext(v[i].name, "pbp")) continue;
        char (*nc)[64] = realloc(cores, (ncores + 1) * sizeof *cores);
        if (!nc) break;
        cores = nc;
        snprintf(cores[ncores++], 64, "%s", v[i].name);
        found = 1;
    }
    free(v);
    if (found && !ra_dir[0]) {
        snprintf(ra_dir, sizeof ra_dir, "%s/", appdir);
        snprintf(ra_eboot, sizeof ra_eboot, "%sEBOOT.PBP", ra_dir);
    }
}

int library_has_retroarch(void) { return ra_dir[0] != 0; }

static char core_path[C_COUNT][300];
static void pick_cores(void) {
    for (int c = 0; c < C_COUNT; c++) {
        core_path[c][0] = 0;
        for (int p = 0; p < 5 && CORE_PREFS[c][p] && !core_path[c][0]; p++) {
            size_t pl = strlen(CORE_PREFS[c][p]);
            for (int i = 0; i < ncores; i++) {
                char low[64]; int k = 0;
                for (; cores[i][k] && k < 63; k++) low[k] = (char)tolower((unsigned char)cores[i][k]);
                low[k] = 0;
                /* "snes9x" must not grab "snes9x2005_libretro": require the name to end at '_' or '.' */
                if (!strncmp(low, CORE_PREFS[c][p], pl) && (low[pl] == '_' || low[pl] == '.')) {
                    snprintf(core_path[c], sizeof core_path[c], "%sCORES/%s", ra_dir, cores[i]);
                    break;
                }
            }
        }
    }
}

static void load_overrides(void) {
    if (!s_config[0]) return;
    FILE *f = fopen(s_config, "r");
    if (!f) return;
    char line[300];
    while (fgets(line, sizeof line, f)) {
        char *nl = strpbrk(line, "\r\n"); if (nl) *nl = 0;
        if (strncasecmp(line, "emu.", 4) != 0) continue;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        char *key = line + 4, *val = eq + 1;
        while (*val == ' ') val++;
        int c = guess_console(key);
        if (c < 0) for (int i = 0; i < C_COUNT; i++) if (!strcasecmp(key, CONSOLES[i].shortname)) c = i;
        if (c >= 0 && *val) snprintf(override_core[c], sizeof override_core[c], "%s", val);
    }
    fclose(f);
}

/* For each console: an installed emulator app to fall back on. */
static int fallback_emu[C_COUNT];
static void pick_fallbacks(void) {
    for (int c = 0; c < C_COUNT; c++) fallback_emu[c] = -1;
    for (int i = 0; i < ngames; i++) {
        if (games[i].kind != K_EMU) continue;
        int c = guess_console(games[i].title);
        if (c < 0) c = folder_console(games[i].src);
        if (c >= 0 && fallback_emu[c] < 0) fallback_emu[c] = i;
    }
    /* emulators that cover a family of systems */
    static const int fam[][2] = { { C_GB, C_GBC }, { C_GBC, C_GB }, { C_SMS, C_MD }, { C_GG, C_MD }, { C_GG, C_SMS } };
    for (size_t k = 0; k < sizeof fam / sizeof *fam; k++)
        if (fallback_emu[fam[k][0]] < 0) fallback_emu[fam[k][0]] = fallback_emu[fam[k][1]];
}

/* ---------- "Play with": the player's own pick per console ---------- */
static char choice[C_COUNT][300];

static int core_matches(const char *file, const char *pref) {
    size_t pl = strlen(pref);
    return !strncasecmp(file, pref, pl) && (file[pl] == '_' || file[pl] == '.');
}
/* Is games[i] an emulator app for this console? */
static int emu_for(int i, int c) {
    int ec = guess_console(games[i].title);
    if (ec < 0) ec = folder_console(games[i].src);
    if (ec == c) return 1;
    return (c == C_GBC && ec == C_GB) || (c == C_GB && ec == C_GBC) || ((c == C_SMS || c == C_GG) && ec == C_MD) || (c == C_GG && ec == C_SMS);
}

static const struct { const char *core, *note; } CORE_NOTES[] = {
    { "snes9x2002", "Fastest. Plays most games" },
    { "snes9x2005_plus", "Better sound, slower" },
    { "snes9x2005", "More accurate, slower" },
    { "snes9x2010", "Too slow on PSP" },
    { "snes9x", "Too slow on PSP" },
    { "gpsp", "Fastest. Best for GBA" },
    { "mgba", "Accurate but slow on PSP" },
    { "vba", "Slow on PSP" },
    { "gambatte", "Accurate, full speed" },
    { "fceumm", "Full speed" },
    { "picodrive", "Full speed" },
};

int library_launch_options(int console, LaunchOpt *out, int max) {
    int n = 0;
    if (console < 0 || console >= C_COUNT || !library_ready()) return 0;
    for (int p = 0; p < 5 && CORE_PREFS[console][p]; p++)
        for (int i = 0; i < ncores && n < max; i++) {
            if (!core_matches(cores[i], CORE_PREFS[console][p])) continue;
            /* "snes9x2005" also matches "snes9x2005_plus" only via its own entry */
            int dup = 0;
            for (int k = 0; k < n; k++) if (strstr(out[k].key, cores[i])) dup = 1;
            if (dup) continue;
            LaunchOpt *o = &out[n++];
            snprintf(o->key, sizeof o->key, "%sCORES/%s", ra_dir, cores[i]);
            snprintf(o->label, sizeof o->label, "%s", cores[i]);
            char *u = strstr(o->label, "_libretro"); if (!u) u = strrchr(o->label, '.'); if (u) *u = 0;
            o->note[0] = 0;
            for (size_t k = 0; k < sizeof CORE_NOTES / sizeof *CORE_NOTES; k++)
                if (core_matches(cores[i], CORE_NOTES[k].core)) { snprintf(o->note, sizeof o->note, "%s", CORE_NOTES[k].note); break; }
            if (!o->note[0]) snprintf(o->note, sizeof o->note, "RetroArch");
        }
    for (int i = 0; i < ngames && n < max; i++) {
        if (games[i].kind != K_EMU || !emu_for(i, console)) continue;
        if (ra_eboot[0] && !strcasecmp(games[i].src, ra_eboot)) continue;   /* RetroArch: its cores are listed above */
        LaunchOpt *o = &out[n++];
        snprintf(o->key, sizeof o->key, "%s", games[i].src);
        snprintf(o->label, sizeof o->label, "%s", games[i].title);
        snprintf(o->note, sizeof o->note, "Opens its own menu");
    }
    return n;
}

void library_set_choice(int console, const char *key) {
    if (console < 0 || console >= C_COUNT) return;
    snprintf(choice[console], sizeof choice[console], "%s", key ? key : "");
}
const char *library_choice(int console) { return console >= 0 && console < C_COUNT ? choice[console] : ""; }

int library_rom_launcher(int console, const char **core, const char **argv0, Game **fallback) {
    *core = *argv0 = NULL; *fallback = NULL;
    if (console < 0 || console >= C_COUNT) return 0;
    if (choice[console][0]) {
        const char *base = strrchr(choice[console], '/'); base = base ? base + 1 : choice[console];
        for (int i = 0; i < ncores; i++)
            if (!strcasecmp(cores[i], base) && !strncasecmp(choice[console], ra_dir, strlen(ra_dir))) {
                *core = choice[console]; *argv0 = ra_eboot; return 1;
            }
        for (int i = 0; i < ngames; i++)
            if (games[i].kind == K_EMU && !strcasecmp(games[i].src, choice[console])) { *fallback = &games[i]; return 0; }
        /* the pick isn't installed any more: fall through to the usual choice */
    }
    if (override_core[console][0]) { *core = *argv0 = override_core[console]; return 1; }
    if (core_path[console][0]) { *core = core_path[console]; *argv0 = ra_eboot; return 1; }
    if (fallback_emu[console] >= 0) *fallback = &games[fallback_emu[console]];
    return 0;
}

/* ---------- homebrew (PSP/GAME) ---------- */
static void scan_rom_dir(const char *dir, int depth);

static void scan_game_dir(const char *dir, const char *skip) {
    Ent *v; int n = list_dir(dir, &v);
    char path[400], app[400];
    for (int i = 0; i < n && ngames < MAX_GAMES; i++) {
        Ent *e = &v[i];
        if (!e->is_dir || (skip && strcasecmp(e->name, skip) == 0)) continue;
        snprintf(app, sizeof app, "%s/%s", dir, e->name);
        snprintf(path, sizeof path, "%s/EBOOT.PBP", app);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        unsigned char h[40];
        if (fread(h, 1, 40, f) != 40 || memcmp(h, "\0PBP", 4) != 0) { fclose(f); continue; }
        fseek(f, 0, SEEK_END); long fsize = ftell(f);
        Game *g = add(); if (!g) { fclose(f); break; }
        snprintf(g->path, sizeof g->path, "%s", path);
        snprintf(g->src, sizeof g->src, "%s", path);
        const CacheEnt *c = cache_find(path, fsize);
        if (c) {
            snprintf(g->title, sizeof g->title, "%s", c->title);
            snprintf(g->id, sizeof g->id, "%s", c->id);
            g->kind = (unsigned char)c->kind;
        } else {
            unsigned offs[8];
            for (int k = 0; k < 8; k++) offs[k] = rd32(h + 8 + k * 4);
            int sl = 0; char cat[8] = "";
            unsigned char *sfo = pbp_section(f, offs, 0, fsize, &sl);
            if (!sfo || !sfo_get(sfo, sl, "TITLE", g->title, sizeof g->title)) snprintf(g->title, sizeof g->title, "%s", e->name);
            if (sfo) { sfo_get(sfo, sl, "CATEGORY", cat, sizeof cat); sfo_get(sfo, sl, "DISC_ID", g->id, sizeof g->id); }
            free(sfo);
            if (!strcmp(cat, "ME")) g->kind = K_PS1;
            else if (!strcmp(cat, "EG")) g->kind = K_PSN;
            else g->kind = looks_like_emulator(g->title, e->name) ? K_EMU : K_APP;
        }
        fclose(f);
        g->console = (unsigned char)console_of_kind(g->kind);
        int kind = g->kind;
        note_size(ngames, fsize);
        ngames++;
        if (kind == K_EMU || kind == K_APP) find_retroarch(app);
        if (kind == K_EMU) scan_rom_dir(app, 1);       /* ROMs kept inside an emulator's folder */
    }
    free(v);
}

/* ---------- ROMs ---------- */
static void scan_rom_dir(const char *dir, int depth) {
    Ent *v; int n = list_dir(dir, &v);
    char path[400];
    for (int i = 0; i < n && ngames < MAX_GAMES; i++) {
        Ent *e = &v[i];
        snprintf(path, sizeof path, "%s/%s", dir, e->name);
        if (e->is_dir) {
            if (depth < 4 && strcasecmp(e->name, "CORES") && strcasecmp(e->name, "SAVES") && strcasecmp(e->name, "STATES"))
                scan_rom_dir(path, depth + 1);
            continue;
        }
        int c = rom_console(path);
        if (c < 0) continue;
        Game *g = add(); if (!g) break;
        g->kind = K_ROM; g->console = (unsigned char)c;
        snprintf(g->path, sizeof g->path, "%s", path);
        snprintf(g->src, sizeof g->src, "%s", path);
        rom_title(e->name, g->title, sizeof g->title);
        note_size(ngames, e->size);
        ngames++;
    }
    free(v);
}

static int cmp_title(const void *a, const void *b) {
    const Game *x = a, *y = b;
    int r = strcasecmp(x->title, y->title);
    return r ? r : strcasecmp(x->src, y->src);
}

/* ---------- icons and box art, loaded in the background ---------- */
static SDL_mutex *icon_mx;
static SDL_sem *icon_sem;
#define ICONQ 48
static Game *iconq[ICONQ]; static int niconq;

static unsigned char *read_whole(const char *path, int *len, long limit) {
    *len = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = NULL;
    if (n > 0 && n <= limit && (b = malloc(n)) && fread(b, 1, n, f) == (size_t)n) *len = (int)n;
    else { free(b); b = NULL; }
    fclose(f);
    return b;
}

static unsigned char *load_boxart(const Game *g, int *len) {
    char base[200], path[600];
    const char *slash = strrchr(g->src, '/');
    snprintf(base, sizeof base, "%s", slash ? slash + 1 : g->src);
    char *dot = strrchr(base, '.'); if (dot) *dot = 0;
    int dl = slash ? (int)(slash - g->src) : 0;
    static const char *EXT[] = { "png", "jpg" };
    for (int k = 0; k < 2; k++) {                       /* "Game.png" next to "Game.gba" */
        snprintf(path, sizeof path, "%.*s/%s.%s", dl, g->src, base, EXT[k]);
        unsigned char *b = read_whole(path, len, 768 * 1024); if (b) return b;
    }
    const char *sys = CONSOLES[g->console].ra_system;
    if (!sys) return NULL;
    char safe[200]; snprintf(safe, sizeof safe, "%s", base);
    for (char *c = safe; *c; c++) if (strchr("&*/:`<>?\\|", *c)) *c = '_';   /* RetroArch's thumbnail naming */
    const char *roots[2] = { NULL, ra_dir[0] ? ra_dir : NULL };
    char user[120]; snprintf(user, sizeof user, "%sPSP/RETROARCH/", s_root); roots[0] = user;
    for (int r = 0; r < 2; r++) {
        if (!roots[r]) continue;
        snprintf(path, sizeof path, "%sTHUMBNAILS/%s/Named_Boxarts/%s.png", roots[r], sys, safe);
        unsigned char *b = read_whole(path, len, 768 * 1024); if (b) return b;
    }
    return NULL;
}

static unsigned char *load_icon(const Game *g, int *len) {
    *len = 0;
    if (g->kind == K_ROM) return load_boxart(g, len);
    if (g->kind == K_PSP && !has_ext(g->src, "iso") && !has_ext(g->src, "cso")) return NULL;
    if (g->kind == K_PSP) return image_read_file(g->src, "PSP_GAME/ICON0.PNG", len);
    FILE *f = fopen(g->src, "rb");
    if (!f) return NULL;
    unsigned char h[40]; unsigned char *b = NULL;
    if (fread(h, 1, 40, f) == 40 && !memcmp(h, "\0PBP", 4)) {
        unsigned offs[8];
        for (int k = 0; k < 8; k++) offs[k] = rd32(h + 8 + k * 4);
        fseek(f, 0, SEEK_END); long fsize = ftell(f);
        b = pbp_section(f, offs, 1, fsize, len);
    }
    fclose(f);
    return b;
}

static int icon_thread(void *unused) {
    (void)unused;
    for (;;) {
        SDL_SemWait(icon_sem);
        SDL_LockMutex(icon_mx);
        Game *g = niconq ? iconq[--niconq] : NULL;      /* newest request first: what's on screen now */
        SDL_UnlockMutex(icon_mx);
        if (!g) continue;
        int len = 0;
        unsigned char *b = load_icon(g, &len);
        SDL_LockMutex(icon_mx);
        g->icon = b; g->icon_len = len;
        g->icon_state = b ? 2 : -1;
        SDL_UnlockMutex(icon_mx);
    }
    return 0;
}

int library_icon(Game *g) {
    if (g->icon_state == 2) return 1;
    if (g->icon_state != 0 || !icon_mx) return 0;
    SDL_LockMutex(icon_mx);
    if (niconq == ICONQ) {                     /* full: forget the oldest request */
        iconq[0]->icon_state = 0;
        memmove(iconq, iconq + 1, (ICONQ - 1) * sizeof *iconq);
        niconq--;
    }
    iconq[niconq++] = g;
    g->icon_state = 1;
    SDL_UnlockMutex(icon_mx);
    SDL_SemPost(icon_sem);
    return 0;
}

void library_icon_done(Game *g) {
    if (!icon_mx) return;
    SDL_LockMutex(icon_mx);
    if (g->icon_state == 2) { free(g->icon); g->icon = NULL; g->icon_len = 0; g->icon_state = g->tex ? 3 : -1; }
    SDL_UnlockMutex(icon_mx);
}

void library_icon_forget(Game *g) {
    if (!icon_mx) return;
    SDL_LockMutex(icon_mx);
    if (g->icon_state == 2) { free(g->icon); g->icon = NULL; g->icon_len = 0; }
    if (g->icon_state == 2 || g->icon_state == 3) g->icon_state = 0;
    SDL_UnlockMutex(icon_mx);
}

/* ---------- the scan ---------- */
static int scan_thread(void *unused) {
    (void)unused;
    char dir[128];
    cache_load();
    load_overrides();
    snprintf(dir, sizeof dir, "%sISO", s_root);       scan_iso_dir(dir, 0);
    snprintf(dir, sizeof dir, "%sPSP/GAME", s_root);  scan_game_dir(dir, s_skip);
    snprintf(dir, sizeof dir, "%sROMS", s_root);      scan_rom_dir(dir, 0);
    cache_save();
    cache_free();
    free(sizes); sizes = NULL;
    if (ngames > 1) qsort(games, ngames, sizeof(Game), cmp_title);
    pick_cores();
    pick_fallbacks();
    icon_mx = SDL_CreateMutex();
    icon_sem = SDL_CreateSemaphore(0);
    SDL_Thread *t = SDL_CreateThread(icon_thread, "icons", NULL);
    if (t) SDL_DetachThread(t);
    ready = 1;
    return 0;
}

void library_scan_async(const char *root, const char *skip_dir, const char *cache_path, const char *config_path) {
    snprintf(s_root, sizeof s_root, "%s", root);
    snprintf(s_skip, sizeof s_skip, "%s", skip_dir ? skip_dir : "");
    snprintf(s_cache, sizeof s_cache, "%s", cache_path ? cache_path : "");
    snprintf(s_config, sizeof s_config, "%s", config_path ? config_path : "");
    SDL_Thread *t = SDL_CreateThread(scan_thread, "library", NULL);
    if (t) SDL_DetachThread(t); else scan_thread(NULL);
}
