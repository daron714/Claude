#ifndef POCKET_MUSIC_H
#define POCKET_MUSIC_H

typedef struct {
    char path[256];
    char title[96], artist[64], album[80];
    int  trackno;
    int  album_idx;
} Track;

typedef struct {
    char title[80], artist[64];
    int  first, count;          /* index range into the (sorted) track list */
    int  art_state;             /* 0 = not tried, 1 = have bytes, -1 = none */
    unsigned char *art; int art_len;
    void *tex;                  /* SDL_Texture*, UI thread only */
} Album;

#define MAX_TRACKS 3000
#define MAX_ALBUMS 400

/* Library */
void   music_scan_async(const char *dir);
int    music_ready(void);
int    music_track_count(void);
int    music_album_count(void);
Track *music_track(int i);
Album *music_album(int i);
int    music_album_art(Album *a);  /* loads art bytes on first call; 1 if available */

/* Tag reading, exposed for tests. art/art_len may be NULL. */
int    id3_read(const char *path, Track *t, unsigned char **art, int *art_len);

/* Playback */
int    music_audio_init(void);
void   music_play(const int *queue, int n, int start);   /* plays queue[start] */
void   music_toggle(void);
void   music_next(void);
void   music_prev(void);
void   music_update(void);          /* call once per frame */
int    music_playing(void);         /* 1 playing, 0 paused/stopped */
int    music_current(void);         /* track index, -1 if none */
double music_pos(void);
double music_len(void);
void   music_set_shuffle(int on);
int    music_shuffle(void);
void   music_cycle_repeat(void);    /* off -> all -> one */
int    music_repeat(void);          /* 0 off, 1 all, 2 one */

#endif
