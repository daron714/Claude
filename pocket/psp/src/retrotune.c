/*
 * RetroArch settings Pocket keeps right for the PSP. Option keys and values
 * come from each core's libretro_core_options.h; the file locations from
 * RetroArch's platform_psp.c (user data in ms0:/PSP/RETROARCH, per-core
 * options in CONFIG/<library_name>/<library_name>.opt) and runloop.c
 * (falls back to retroarch-core-options.cfg when no per-core file exists).
 */
#include "retrotune.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <sys/stat.h>

typedef struct { const char *key, *value; } Opt;
typedef struct {
    const char *prefix;    /* core file name starts with this, then '_' or '.' */
    const char *name;      /* RetroArch library_name */
    Opt opts[6];
} CoreTune;

static const CoreTune TUNES[] = {
    /* GBA: plain colours. Colour correction and interframe blending change
       how every colour looks; the dynarec is what makes gpSP full speed. */
    { "gpsp", "gpSP", {
        { "gpsp_color_correction", "disabled" },
        { "gpsp_frame_mixing", "disabled" },
        { "gpsp_drc", "enabled" },
        { "gpsp_frameskip", "auto" },
    } },
    /* SNES: skip a frame only when the PSP falls behind, so sound and speed
       stay right instead of the whole game running slow. */
    { "snes9x2005_plus", "Snes9x 2005 Plus", {
        { "snes9x_2005_frameskip", "auto" },
        { "snes9x_2005_low_pass_filter", "disabled" },
    } },
    { "snes9x2005", "Snes9x 2005", {
        { "snes9x_2005_frameskip", "auto" },
        { "snes9x_2005_low_pass_filter", "disabled" },
    } },
    { "snes9x2002", "Snes9x 2002", {
        { "snes9x2002_frameskip", "auto" },
        { "snes9x2002_low_pass_filter", "disabled" },
    } },
};
#define NTUNES ((int)(sizeof TUNES / sizeof *TUNES))

/* Settings in retroarch.cfg that roughly double the work per frame. The PSP
   can't afford them, so they're switched off if someone turned them on. */
static const Opt CFG_OFF[] = {
    { "rewind_enable", "false" },
    { "run_ahead_enabled", "false" },
    { "preemptive_frames_enable", "false" },
};

static const CoreTune *find_tune(const char *core) {
    const char *base = strrchr(core, '/');
    base = base ? base + 1 : core;
    for (int i = 0; i < NTUNES; i++) {
        size_t n = strlen(TUNES[i].prefix);
        if (!strncasecmp(base, TUNES[i].prefix, n) && (base[n] == '_' || base[n] == '.')) return &TUNES[i];
    }
    return NULL;
}

const char *retro_core_name(const char *core) {
    const CoreTune *t = find_tune(core);
    return t ? t->name : NULL;
}

static int file_exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

/* Sets each key to its value in a RetroArch "key = "value"" file. With
   only_if_present, keys that aren't in the file are left out (and the file
   isn't created). Returns changes made, or -1 on a write error. */
static int edit_file(const char *path, const Opt *opts, int nopts, int only_if_present) {
    char *buf = NULL; long len = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
        if (len < 0 || len > 512 * 1024) { fclose(f); return 0; }   /* not something we should rewrite */
        buf = malloc(len + 1);
        if (!buf) { fclose(f); return -1; }
        len = (long)fread(buf, 1, len, f);
        buf[len] = 0;
        fclose(f);
    } else if (only_if_present) return 0;

    /* rebuild the file line by line */
    size_t cap = len + 64 + nopts * 96, out_len = 0;
    char *out = malloc(cap);
    if (!out) { free(buf); return -1; }
    int changes = 0, seen[16] = { 0 };
    char *p = buf;
    while (p && *p) {
        char *eol = strchr(p, '\n');
        size_t ll = eol ? (size_t)(eol - p) : strlen(p);
        /* the key: text before '=', trimmed */
        int hit = -1;
        const char *k = p; while (k < p + ll && (*k == ' ' || *k == '\t')) k++;
        const char *eq = memchr(k, '=', ll - (k - p));
        if (eq) {
            const char *ke = eq; while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
            for (int i = 0; i < nopts; i++)
                if ((size_t)(ke - k) == strlen(opts[i].key) && !strncmp(k, opts[i].key, ke - k)) { hit = i; break; }
        }
        if (hit >= 0 && !seen[hit]) {
            seen[hit] = 1;
            /* current value, without quotes */
            const char *v = eq + 1; while (*v == ' ' || *v == '\t' || *v == '"') v++;
            const char *ve = p + ll; while (ve > v && (ve[-1] == '\r' || ve[-1] == ' ' || ve[-1] == '"')) ve--;
            int same = (size_t)(ve - v) == strlen(opts[hit].value) && !strncmp(v, opts[hit].value, ve - v);
            if (!same) changes++;
            out_len += snprintf(out + out_len, cap - out_len, "%s = \"%s\"\n", opts[hit].key, opts[hit].value);
        } else if (hit < 0) {
            memcpy(out + out_len, p, ll); out_len += ll;
            out[out_len++] = '\n';
        } else changes++;            /* a duplicate of a key we manage: drop it */
        p = eol ? eol + 1 : NULL;
    }
    if (!only_if_present)
        for (int i = 0; i < nopts; i++)
            if (!seen[i]) { out_len += snprintf(out + out_len, cap - out_len, "%s = \"%s\"\n", opts[i].key, opts[i].value); changes++; }
    free(buf);
    if (!changes) { free(out); return 0; }

    f = fopen(path, "wb");
    if (!f) { free(out); return -1; }
    int ok = fwrite(out, 1, out_len, f) == out_len;
    ok &= fclose(f) == 0;
    free(out);
    return ok ? changes : -1;
}

int retro_tune(const char *ra_user, const char *core) {
    if (!ra_user || !core) return 0;
    char base[220]; snprintf(base, sizeof base, "%s%s", ra_user, ra_user[0] && ra_user[strlen(ra_user) - 1] != '/' ? "/" : "");
    char path[400];
    int total = 0, r;

    /* retroarch.cfg: only switch off the expensive extras if they're on */
    snprintf(path, sizeof path, "%sretroarch.cfg", base);
    r = edit_file(path, CFG_OFF, (int)(sizeof CFG_OFF / sizeof *CFG_OFF), 1);
    if (r < 0) return -1;
    total += r;

    const CoreTune *t = find_tune(core);
    if (!t) return total;
    int n = 0; while (n < 6 && t->opts[n].key) n++;

    char per[400], glob[400];
    snprintf(per, sizeof per, "%sCONFIG/%s/%s.opt", base, t->name, t->name);
    snprintf(glob, sizeof glob, "%sretroarch-core-options.cfg", base);
    int have_per = file_exists(per), have_glob = file_exists(glob);
    if (have_per) { if ((r = edit_file(per, t->opts, n, 0)) < 0) return -1; total += r; }
    if (have_glob) { if ((r = edit_file(glob, t->opts, n, 0)) < 0) return -1; total += r; }
    if (!have_per && !have_glob) {
        /* first run of this core: give it a per-core file to start from */
        snprintf(path, sizeof path, "%sCONFIG", base); mkdir(path, 0777);
        snprintf(path, sizeof path, "%sCONFIG/%s", base, t->name); mkdir(path, 0777);
        if ((r = edit_file(per, t->opts, n, 0)) < 0) return -1;
        total += r;
    }
    return total;
}
