/* Tests for retrotune.c: run with a scratch folder standing in for ms0:/PSP/RETROARCH/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "retrotune.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *slurp(const char *p) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    static char b[65536]; size_t n = fread(b, 1, sizeof b - 1, f); b[n] = 0; fclose(f);
    return b;
}
static void put(const char *p, const char *s) { FILE *f = fopen(p, "wb"); fputs(s, f); fclose(f); }
static int count(const char *s, const char *needle) { int n = 0; for (const char *p = s; (p = strstr(p, needle)); p++) n++; return n; }

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    char ra[300], p[400];
    snprintf(ra, sizeof ra, "%s/", argv[1]);   /* trailing slash, like ms0:/PSP/RETROARCH/ */

    CHECK(!strcmp(retro_core_name("ms0:/PSP/GAME/RetroArch/CORES/gpsp_libretro.PBP"), "gpSP"), "gpsp name");
    CHECK(!strcmp(retro_core_name("snes9x2002_libretro.PBP"), "Snes9x 2002"), "2002 name");
    CHECK(!strcmp(retro_core_name("SNES9X2005_LIBRETRO.PBP"), "Snes9x 2005"), "2005 name, any case");
    CHECK(!strcmp(retro_core_name("snes9x2005_plus_libretro.PBP"), "Snes9x 2005 Plus"), "plus name");
    CHECK(retro_core_name("snes9x_libretro.PBP") == NULL, "plain snes9x isn't tuned");
    CHECK(retro_core_name("fceumm_libretro.PBP") == NULL, "nes isn't tuned");

    /* 1. fresh card: creates CONFIG/gpSP/gpSP.opt */
    int r = retro_tune(ra, "ms0:/PSP/GAME/RetroArch/CORES/gpsp_libretro.PBP");
    snprintf(p, sizeof p, "%sCONFIG/gpSP/gpSP.opt", ra);
    char *s = slurp(p);
    CHECK(r == 4 && s, "fresh gpSP: %d changes, file %s", r, s ? "made" : "missing");
    if (s) {
        CHECK(strstr(s, "gpsp_color_correction = \"disabled\"\n") != NULL, "cc off");
        CHECK(strstr(s, "gpsp_frame_mixing = \"disabled\"\n") != NULL, "mix off");
        CHECK(strstr(s, "gpsp_drc = \"enabled\"\n") != NULL, "dynarec on");
        CHECK(strstr(s, "gpsp_frameskip = \"auto\"\n") != NULL, "frameskip auto");
    }
    CHECK(retro_tune(ra, "gpsp_libretro.PBP") == 0, "second run changes nothing");

    /* 2. RetroArch rewrote the file with the user's colour correction on and other options */
    put(p, "gpsp_bios = \"auto\"\r\ngpsp_color_correction = \"enabled\"\r\ngpsp_frame_mixing = \"enabled\"\r\n"
           "gpsp_drc = \"enabled\"\r\ngpsp_frameskip = \"disabled\"\r\ngpsp_turbo_period = \"4\"\r\n");
    r = retro_tune(ra, "gpsp_libretro.PBP");
    s = slurp(p);
    CHECK(r == 3, "3 changes, got %d", r);
    CHECK(strstr(s, "gpsp_bios = \"auto\"\r\n") && strstr(s, "gpsp_turbo_period = \"4\"\r\n"), "other options kept: %s", s);
    CHECK(strstr(s, "gpsp_color_correction = \"disabled\"") && !strstr(s, "\"enabled\"\r\ngpsp_frame"), "cc fixed: %s", s);
    CHECK(count(s, "gpsp_drc") == 1 && count(s, "gpsp_frameskip ") == 1, "no duplicates");
    CHECK(strncmp(s, "gpsp_bios", 9) == 0, "order kept");

    /* 3. global options only (no per-core file): edits the global file, creates nothing */
    snprintf(p, sizeof p, "%sretroarch-core-options.cfg", ra);
    put(p, "fceumm_region = \"Auto\"\nsnes9x2002_frameskip = \"disabled\"\nsnes9x2002_frameskip = \"disabled\"\n");
    r = retro_tune(ra, "ms0:/PSP/GAME/RetroArch/CORES/snes9x2002_libretro.PBP");
    s = slurp(p);
    CHECK(r == 3, "global: 1 change + 1 duplicate dropped + 1 added, got %d", r);
    CHECK(strstr(s, "fceumm_region = \"Auto\"\n") && count(s, "snes9x2002_frameskip") == 1 && strstr(s, "snes9x2002_frameskip = \"auto\""), "global: %s", s);
    snprintf(p, sizeof p, "%sCONFIG/Snes9x 2002/Snes9x 2002.opt", ra);
    CHECK(slurp(p) == NULL, "no per-core file when a global one exists");

    /* 4. retroarch.cfg: rewind/run-ahead switched off only where present */
    snprintf(p, sizeof p, "%sretroarch.cfg", ra);
    put(p, "video_vsync = \"true\"\nrewind_enable = \"true\"\nrun_ahead_enabled = \"false\"\n");
    r = retro_tune(ra, "snes9x2005_libretro.PBP");
    s = slurp(p);
    CHECK(strstr(s, "rewind_enable = \"false\"") && strstr(s, "video_vsync = \"true\"") && !strstr(s, "preemptive"), "cfg: %s", s);
    CHECK(r >= 1, "cfg change counted");

    /* 5. untuned cores don't create files */
    CHECK(retro_tune(ra, "fceumm_libretro.PBP") == 0, "nes: nothing to do");
    snprintf(p, sizeof p, "%sCONFIG/FCEUmm", ra);
    struct stat st; CHECK(stat(p, &st) != 0, "no folder for untuned cores");

    printf("retrotune: %d checks, %s\n", checks, fails ? "FAILED" : "all passed");
    return fails != 0;
}
