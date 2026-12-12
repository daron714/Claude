/* Desktop test for the library scanner. Build with tests/run_tests.sh. */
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

int main(int argc, char **argv) {
    (void)argc;
    SDL_Init(0);
    library_scan_async(argv[1], "Pocket");
    for (int i = 0; i < 500 && !library_ready(); i++) SDL_Delay(10);
    CHECK(library_ready(), "scan finished");
    for (int i = 0; i < library_count(); i++) {
        Game *g = library_get(i);
        printf("      %-16s kind=%d icon=%5d id=%-10s %s\n", g->title, g->kind, g->icon_len, g->id, g->path);
    }
    CHECK(library_count() == 7, "found 7 items (Pocket itself skipped)");
    Game *g;
    CHECK((g = find("Skyline Drift")) && g->kind == K_PSP && g->icon_len > 100 && !strcmp(g->id, "TEST00001"), "plain ISO: title, id, icon");
    CHECK((g = find("Tiny Knights")) && g->kind == K_PSP && g->icon_len > 100, "CSO in subfolder: title and icon");
    CHECK((g = find("Neon Harbor")) && g->kind == K_PS1, "PS1 EBOOT classified as PlayStation");
    CHECK((g = find("NES Emulator")) && g->kind == K_EMU, "NES emulator classified as Emulator");
    CHECK((g = find("gpSP Kai (GBA)")) && g->kind == K_EMU, "GBA emulator classified as Emulator");
    CHECK((g = find("Music Player")) && g->kind == K_APP && g->icon_len > 100, "other homebrew classified as App");
    CHECK(!find("Pocket"), "Pocket does not list itself");
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
