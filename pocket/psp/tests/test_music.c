/* Desktop test for the music library scanner and tag reader. */
#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include "music.h"

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } else printf("ok:   %s\n", msg); } while (0)

int main(int argc, char **argv) {
    (void)argc;
    SDL_Init(0);
    char dir[512]; snprintf(dir, sizeof dir, "%s/MUSIC", argv[1]);
    music_scan_async(dir);
    for (int i = 0; i < 500 && !music_ready(); i++) SDL_Delay(10);
    CHECK(music_ready(), "scan finished");
    for (int i = 0; i < music_album_count(); i++) {
        Album *a = music_album(i);
        printf("      album %-14s by %-16s %d tracks, art=%d\n", a->title, a->artist, a->count, music_album_art(a));
        for (int k = 0; k < a->count; k++) { Track *t = music_track(a->first + k); printf("        %d. %s\n", t->trackno, t->title); }
    }
    CHECK(music_track_count() == 7, "found 7 tracks");
    CHECK(music_album_count() == 4, "grouped into 4 albums");
    Album *h = NULL, *n = NULL, *o = NULL, *u = NULL;
    for (int i = 0; i < music_album_count(); i++) {
        Album *a = music_album(i);
        if (!strcmp(a->title, "Harbor Lights")) h = a;
        if (!strcmp(a->title, "Night Drive")) n = a;
        if (!strcmp(a->title, "Classics")) o = a;
        if (!strcmp(a->title, "Unknown Album")) u = a;
    }
    CHECK(h && h->count == 3 && !strcmp(music_track(h->first)->title, "Morning Light") && !strcmp(music_track(h->first + 2)->title, "Paper Planes"), "ID3v2.3 tags + track order");
    CHECK(h && music_album_art(h) && h->art_len > 1000, "embedded cover art (APIC)");
    CHECK(n && !strcmp(music_track(n->first)->title, "Café Nocturne"), "UTF-16 tags decoded to UTF-8, sorted by track number");
    CHECK(n && music_album_art(n), "cover.jpg next to the files");
    CHECK(o && !strcmp(music_track(o->first)->title, "Old Song") && !strcmp(o->artist, "Retro Band"), "ID3v1 fallback");
    CHECK(u && !strcmp(music_track(u->first)->title, "Loose Track"), "untagged file uses its filename");
    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
