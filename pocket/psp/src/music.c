/*
 * Music: scans the memory stick's MUSIC folder, reads ID3 tags and cover
 * art, and plays MP3/OGG through SDL_mixer with an album/shuffle queue.
 */
#include "music.h"
#include <SDL.h>
#include <SDL_mixer.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static Track tracks[MAX_TRACKS];
static Album albums[MAX_ALBUMS];
static volatile int ntracks, nalbums, ready;

int music_ready(void) { return ready; }
int music_track_count(void) { return ntracks; }
int music_album_count(void) { return nalbums; }
Track *music_track(int i) { return (i >= 0 && i < ntracks) ? &tracks[i] : NULL; }
Album *music_album(int i) { return (i >= 0 && i < nalbums) ? &albums[i] : NULL; }

/* ---------- text helpers ---------- */
static void put_utf8(char **o, char *end, unsigned cp) {
    char *p = *o;
    if (cp < 0x80) { if (p + 1 >= end) return; *p++ = (char)cp; }
    else if (cp < 0x800) { if (p + 2 >= end) return; *p++ = (char)(0xC0 | (cp >> 6)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    else { if (p + 3 >= end) return; *p++ = (char)(0xE0 | (cp >> 12)); *p++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    *o = p;
}

/* Decode an ID3 text payload (first byte = encoding) to UTF-8. */
static void id3_text(const unsigned char *d, int len, char *out, int outlen) {
    char *o = out, *end = out + outlen;
    out[0] = 0;
    if (len < 1) return;
    int enc = d[0]; d++; len--;
    if (enc == 0) {                       /* ISO-8859-1 */
        for (int i = 0; i < len && d[i]; i++) put_utf8(&o, end, d[i]);
    } else if (enc == 3) {                /* UTF-8 */
        int i = 0; while (i < len && d[i] && o + 1 < end) *o++ = (char)d[i++];
    } else {                              /* UTF-16 with BOM (1) or big-endian (2) */
        int be = (enc == 2), i = 0;
        if (len >= 2 && d[0] == 0xFE && d[1] == 0xFF) { be = 1; i = 2; }
        else if (len >= 2 && d[0] == 0xFF && d[1] == 0xFE) { be = 0; i = 2; }
        for (; i + 1 < len; i += 2) {
            unsigned cu = be ? (d[i] << 8 | d[i + 1]) : (d[i + 1] << 8 | d[i]);
            if (!cu) break;
            if (cu >= 0xD800 && cu <= 0xDFFF) continue;       /* skip surrogates (emoji etc.) */
            put_utf8(&o, end, cu);
        }
    }
    *o = 0;
    /* trim */
    while (o > out && (o[-1] == ' ' || o[-1] == '\n' || o[-1] == '\r')) *--o = 0;
}

static unsigned syncsafe(const unsigned char *p) { return (p[0] & 0x7F) << 21 | (p[1] & 0x7F) << 14 | (p[2] & 0x7F) << 7 | (p[3] & 0x7F); }
static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* Pull image bytes out of an APIC frame body. */
static unsigned char *apic_image(const unsigned char *d, int len, int *out_len, int *pic_type) {
    if (len < 4) return NULL;
    int enc = d[0], i = 1;
    while (i < len && d[i]) i++;          /* MIME type */
    i++;
    if (i >= len) return NULL;
    *pic_type = d[i++];
    if (enc == 1 || enc == 2) { while (i + 1 < len && (d[i] || d[i + 1])) i += 2; i += 2; }
    else { while (i < len && d[i]) i++; i++; }
    if (i >= len) return NULL;
    *out_len = len - i;
    unsigned char *img = malloc(*out_len);
    if (img) memcpy(img, d + i, *out_len);
    return img;
}

int id3_read(const char *path, Track *t, unsigned char **art, int *art_len) {
    if (art) { *art = NULL; *art_len = 0; }
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    unsigned char h[10];
    int found = 0, best_type = -1;
    if (fread(h, 1, 10, f) == 10 && memcmp(h, "ID3", 3) == 0 && (h[3] == 3 || h[3] == 4)) {
        int v4 = h[3] == 4;
        unsigned tag_end = 10 + syncsafe(h + 6), pos = 10;
        if (h[5] & 0x40) {                 /* extended header */
            unsigned char e[4];
            if (fread(e, 1, 4, f) != 4) goto v1;
            pos += v4 ? syncsafe(e) : be32(e) + 4;
        }
        while (pos + 10 <= tag_end) {
            unsigned char fh[10];
            fseek(f, pos, SEEK_SET);
            if (fread(fh, 1, 10, f) != 10 || fh[0] == 0) break;
            unsigned sz = v4 ? syncsafe(fh + 4) : be32(fh + 4);
            if (sz == 0 || pos + 10 + sz > tag_end) break;
            const char *id = (const char *)fh;
            int want_text = !memcmp(id, "TIT2", 4) || !memcmp(id, "TPE1", 4) || !memcmp(id, "TALB", 4) ||
                            !memcmp(id, "TRCK", 4) || !memcmp(id, "TPE2", 4);
            int want_art = art && !memcmp(id, "APIC", 4) && sz < 1024 * 1024;
            if (want_text || want_art) {
                unsigned char *d = malloc(sz);
                if (d && fread(d, 1, sz, f) == sz) {
                    if (!memcmp(id, "TIT2", 4)) { id3_text(d, sz, t->title, sizeof t->title); found = 1; }
                    else if (!memcmp(id, "TPE1", 4)) id3_text(d, sz, t->artist, sizeof t->artist);
                    else if (!memcmp(id, "TPE2", 4) && !t->artist[0]) id3_text(d, sz, t->artist, sizeof t->artist);
                    else if (!memcmp(id, "TALB", 4)) id3_text(d, sz, t->album, sizeof t->album);
                    else if (!memcmp(id, "TRCK", 4)) { char b[16]; id3_text(d, sz, b, sizeof b); t->trackno = atoi(b); }
                    else if (want_art) {
                        int type = 0, len = 0;
                        unsigned char *img = apic_image(d, sz, &len, &type);
                        /* prefer the front cover (type 3) */
                        if (img && (best_type < 0 || (type == 3 && best_type != 3))) {
                            free(*art); *art = img; *art_len = len; best_type = type;
                        } else free(img);
                    }
                }
                free(d);
            }
            pos += 10 + sz;
        }
    }
v1:
    if (!found) {                          /* ID3v1 at the end of the file */
        unsigned char v1[128];
        if (fseek(f, -128, SEEK_END) == 0 && fread(v1, 1, 128, f) == 128 && !memcmp(v1, "TAG", 3)) {
            char *o; char *e;
            #define V1(dst, off) do { o = dst; e = dst + sizeof dst; for (int i = 0; i < 30 && v1[off + i]; i++) put_utf8(&o, e, v1[off + i]); *o = 0; \
                while (o > dst && o[-1] == ' ') *--o = 0; } while (0)
            V1(t->title, 3);
            if (!t->artist[0]) V1(t->artist, 33);
            if (!t->album[0]) V1(t->album, 63);
            found = t->title[0] != 0;
        }
    }
    fclose(f);
    return found;
}

/* ---------- scanning ---------- */
static int is_audio(const char *n) {
    const char *dot = strrchr(n, '.');
    return dot && (!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".ogg"));
}

static void scan_dir(const char *dir, int depth) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    char path[300];
    while ((e = readdir(d)) && ntracks < MAX_TRACKS) {
        if (e->d_name[0] == '.') continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (!is_audio(e->d_name)) {
            if (depth < 3 && !strchr(e->d_name, '.')) scan_dir(path, depth + 1);
            continue;
        }
        Track *t = &tracks[ntracks];
        memset(t, 0, sizeof *t);
        snprintf(t->path, sizeof t->path, "%s", path);
        id3_read(path, t, NULL, NULL);
        if (!t->title[0]) {
            snprintf(t->title, sizeof t->title, "%s", e->d_name);
            char *dot = strrchr(t->title, '.'); if (dot) *dot = 0;
        }
        if (!t->artist[0]) snprintf(t->artist, sizeof t->artist, "Unknown Artist");
        if (!t->album[0]) {                /* fall back to the folder name */
            const char *slash = strrchr(dir, '/');
            snprintf(t->album, sizeof t->album, "%s", (depth > 0 && slash) ? slash + 1 : "Unknown Album");
        }
        ntracks++;
    }
    closedir(d);
}

static int cmp_track(const void *a, const void *b) {
    const Track *x = a, *y = b;
    int c = strcasecmp(x->album, y->album); if (c) return c;
    c = strcasecmp(x->artist, y->artist); if (c) return c;
    if (x->trackno != y->trackno) return x->trackno - y->trackno;
    return strcasecmp(x->title, y->title);
}

static char s_dir[128];
static int scan_thread(void *u) {
    (void)u;
    scan_dir(s_dir, 0);
    qsort(tracks, ntracks, sizeof(Track), cmp_track);
    /* group into albums (same album title + artist) */
    for (int i = 0; i < ntracks && nalbums < MAX_ALBUMS; i++) {
        Album *a = nalbums ? &albums[nalbums - 1] : NULL;
        if (!a || strcasecmp(a->title, tracks[i].album) || strcasecmp(a->artist, tracks[i].artist)) {
            a = &albums[nalbums++];
            memset(a, 0, sizeof *a);
            snprintf(a->title, sizeof a->title, "%s", tracks[i].album);
            snprintf(a->artist, sizeof a->artist, "%s", tracks[i].artist);
            a->first = i;
        }
        a->count++;
        tracks[i].album_idx = nalbums - 1;
    }
    ready = 1;
    return 0;
}

void music_scan_async(const char *dir) {
    snprintf(s_dir, sizeof s_dir, "%s", dir);
    SDL_Thread *t = SDL_CreateThread(scan_thread, "music", NULL);
    if (t) SDL_DetachThread(t); else scan_thread(NULL);
}

static unsigned char *read_whole(const char *path, int *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = NULL;
    if (n > 0 && n < 1024 * 1024 && (b = malloc(n)) && fread(b, 1, n, f) == (size_t)n) *len = (int)n;
    else { free(b); b = NULL; }
    fclose(f);
    return b;
}

/* Loads cover bytes when needed. The UI frees them once a texture exists,
   so this may be called again later to reload. */
int music_album_art(Album *a) {
    if (a->art_state == -1) return 0;
    if (a->art) return 1;
    a->art_state = -1;
    Track tmp; memset(&tmp, 0, sizeof tmp);
    id3_read(tracks[a->first].path, &tmp, &a->art, &a->art_len);
    if (!a->art) {                          /* cover image next to the files */
        char dir[256]; snprintf(dir, sizeof dir, "%s", tracks[a->first].path);
        char *slash = strrchr(dir, '/'); if (slash) *slash = 0;
        static const char *names[] = { "cover.jpg", "folder.jpg", "Folder.jpg", "Cover.jpg", "AlbumArtSmall.jpg", "cover.png" };
        for (int i = 0; i < 6 && !a->art; i++) {
            char p[300]; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
            a->art = read_whole(p, &a->art_len);
        }
    }
    if (a->art) a->art_state = 1;
    return a->art_state == 1;
}

/* ---------- playback ---------- */
static Mix_Music *cur_mus;
static int queue[MAX_TRACKS], order[MAX_TRACKS], qn, qpos = -1;
static int shuffle_on, repeat_mode, paused;
static volatile int finished_flag;
static int audio_ok;

static void on_finished(void) { finished_flag = 1; }

int music_audio_init(void) {
    Mix_Init(MIX_INIT_MP3 | MIX_INIT_OGG);
    if (Mix_OpenAudio(44100, AUDIO_S16SYS, 2, 2048) != 0) return -1;
    Mix_HookMusicFinished(on_finished);
    audio_ok = 1;
    return 0;
}

static void build_order(int keep_first) {
    for (int i = 0; i < qn; i++) order[i] = i;
    if (!shuffle_on) return;
    int start = keep_first ? 1 : 0;
    if (keep_first && qpos >= 0) { int t = order[0]; order[0] = order[qpos]; order[qpos] = t; }
    for (int i = qn - 1; i > start; i--) {
        int j = start + rand() % (i - start + 1);
        int t = order[i]; order[i] = order[j]; order[j] = t;
    }
}

static void start_at(int pos) {
    if (!audio_ok || pos < 0 || pos >= qn) return;
    if (cur_mus) { Mix_HookMusicFinished(NULL); Mix_HaltMusic(); Mix_FreeMusic(cur_mus); cur_mus = NULL; Mix_HookMusicFinished(on_finished); }
    finished_flag = 0;
    qpos = pos;
    cur_mus = Mix_LoadMUS(tracks[queue[order[qpos]]].path);
    if (!cur_mus || Mix_PlayMusic(cur_mus, 0) != 0) { finished_flag = 1; return; }   /* skip unplayable files */
    paused = 0;
}

void music_play(const int *q, int n, int start) {
    if (n <= 0) return;
    if (n > MAX_TRACKS) n = MAX_TRACKS;
    memcpy(queue, q, n * sizeof(int));
    qn = n; qpos = start;
    build_order(1);
    start_at(shuffle_on ? 0 : start);
}

void music_toggle(void) {
    if (!cur_mus) { if (qn) start_at(qpos < 0 ? 0 : qpos); return; }
    if (paused) { Mix_ResumeMusic(); paused = 0; } else { Mix_PauseMusic(); paused = 1; }
}

void music_next(void) {
    if (!qn) return;
    if (qpos + 1 < qn) start_at(qpos + 1);
    else if (repeat_mode == 1) { build_order(0); start_at(0); }
    else { if (cur_mus) { Mix_HaltMusic(); } paused = 1; }
}

void music_prev(void) {
    if (!qn) return;
    if (music_pos() > 3.0 || qpos == 0) start_at(qpos);
    else start_at(qpos - 1);
}

void music_update(void) {
    if (!finished_flag) return;
    finished_flag = 0;
    if (repeat_mode == 2 && qpos >= 0) start_at(qpos);
    else if (qpos + 1 < qn || repeat_mode == 1) music_next();
    else paused = 1;                        /* end of queue */
}

int music_playing(void) { return cur_mus && !paused && Mix_PlayingMusic(); }
int music_current(void) { return (qpos >= 0 && qpos < qn) ? queue[order[qpos]] : -1; }
double music_pos(void) { return cur_mus ? Mix_GetMusicPosition(cur_mus) : 0; }
double music_len(void) { return cur_mus ? Mix_MusicDuration(cur_mus) : 0; }
void music_set_shuffle(int on) {
    if (on == shuffle_on) return;
    int cur = qpos >= 0 && qn ? order[qpos] : -1;
    shuffle_on = on;
    if (cur >= 0) {
        if (on) { qpos = cur; build_order(1); qpos = 0; }
        else { for (int i = 0; i < qn; i++) order[i] = i; qpos = cur; }
    }
}
int music_shuffle(void) { return shuffle_on; }
void music_cycle_repeat(void) { repeat_mode = (repeat_mode + 1) % 3; }
int music_repeat(void) { return repeat_mode; }
