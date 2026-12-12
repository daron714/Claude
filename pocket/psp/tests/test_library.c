/* Desktop test for the library scanner. Build with tests/run_tests.sh.
   Usage: test_library ROOT CACHE CONFIG [second]   ("second" = run after the cache was edited) */
#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include "library.h"

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok:   %s\n", msg); } while (0)

static Game *find(const char *title) {
    for (int i = 0; i < library_count(); i++) if (!strcmp(library_get(i)->title, title)) return library_get(i);
    return NULL;
}
static int ends(const char *s, const char *e) { size_t a = s ? strlen(s) : 0, b = strlen(e); return s && a >= b && !strcmp(s + a - b, e); }
static int icon_len(Game *g) {
    for (int i = 0; i < 300 && !library_icon(g); i++) { if (g->icon_state == -1) return 0; SDL_Delay(10); }
    return g->icon_state == 2 ? g->icon_len : 0;
}

int main(int argc, char **argv) {
    (void)argc;
    SDL_Init(0);
    int second = argc > 4 && !strcmp(argv[4], "second");
    library_scan_async(argv[1], "Pocket", argv[2], argv[3]);
    for (int i = 0; i < 500 && !library_ready(); i++) SDL_Delay(10);
    CHECK(library_ready(), "scan finished");
    for (int i = 0; i < library_count(); i++) {
        Game *g = library_get(i);
        printf("      %-26s %-8s kind=%d id=%-10s %s\n", g->title, CONSOLES[g->console].shortname, g->kind, g->id, g->path);
    }
    Game *g;
    if (second) {
        CHECK(find("Orbital Golf (from cache)") != NULL, "second start reads titles from the cache");
        printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
        return fails != 0;
    }
    CHECK(library_count() == 15, "found 15 items (Pocket itself, notes.txt and the unsorted zip skipped)");
    CHECK((g = find("Skyline Drift")) && g->console == C_PSP && icon_len(g) > 100 && !strcmp(g->id, "TEST00001"), "plain ISO: title, id, icon");
    CHECK((g = find("Tiny Knights")) && g->console == C_PSP && icon_len(g) > 100, "CSO in subfolder: title and icon");
    CHECK((g = find("Neon Harbor")) && g->console == C_PS1, "PS1 EBOOT on the PlayStation shelf");
    CHECK((g = find("NES Emulator")) && g->kind == K_EMU && g->console == C_EMUS, "NES emulator on the Emulators shelf");
    CHECK((g = find("Music Player")) && g->console == C_APPS && icon_len(g) > 100, "other homebrew on the Apps shelf");
    CHECK(!find("Pocket"), "Pocket does not list itself");
    CHECK((g = find("Super Plumber")) && g->console == C_NES && g->kind == K_ROM, "NES ROM, title cleaned of (USA) [!]");
    CHECK((g = find("Castle Hop")) && g->console == C_NES, "ROM inside an emulator's folder");
    CHECK((g = find("Pocket Quest")) && g->console == C_GBA && icon_len(g) > 100, "GBA ROM with box art next to it");
    CHECK((g = find("Hedge Run")) && g->console == C_MD, ".bin placed by its Sega Genesis folder");
    CHECK((g = find("Star Pilot")) && g->console == C_SNES, "SNES ROM in a RetroArch-style folder name");
    CHECK((g = find("fightr")) && g->console == C_ARCADE, ".zip in Arcade folder");
    CHECK(!find("unsorted"), ".zip with no console folder is skipped");
    CHECK(library_has_retroarch(), "RetroArch found");

    const char *core, *argv0; Game *fb;
    CHECK(library_rom_launcher(C_NES, &core, &argv0, &fb) && ends(core, "RetroArch/CORES/fceumm_libretro.PBP") && ends(argv0, "RetroArch/EBOOT.PBP"),
          "NES plays in RetroArch's fceumm core");
    CHECK(library_rom_launcher(C_SNES, &core, &argv0, &fb) && ends(core, "snes9x2005_libretro.PBP"), "SNES prefers snes9x2005 (fast on PSP)");
    CHECK(library_rom_launcher(C_GBA, &core, &argv0, &fb) && ends(core, "gpsp_libretro.PBP"), "GBA uses gpsp core");
    CHECK(!library_rom_launcher(C_MD, &core, &argv0, &fb) && !fb, "Genesis: no core, no emulator -> not playable");
    CHECK(library_rom_launcher(C_ARCADE, &core, &argv0, &fb) && !strcmp(core, "ms0:/PSP/GAME/FBA/EBOOT.PBP"), "emu.arcade override from config.txt");

    char t[96];
    rom_title("Legend of Thing, The (USA) (Rev 1) [!].sfc", t, sizeof t);
    CHECK(!strcmp(t, "Legend of Thing, The"), "rom_title strips tags");
    rom_title("(Prototype).nes", t, sizeof t);
    CHECK(!strcmp(t, "(Prototype)"), "rom_title keeps a name that is only a tag");
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
