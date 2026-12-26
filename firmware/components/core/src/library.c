#include "library.h"
#include "id3.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define PATH_CAP   512
#define MAX_DEPTH  8
#define MAGIC      0x3242494Cu          // "LIB2"; bump when tag handling changes
#define CACHE_DIR  "/.mp3player"
#define CACHE_FILE CACHE_DIR "/library.bin"

static uint32_t arena_add(library_t *l, const char *s)
{
    size_t n = strlen(s) + 1;
    if (l->arena_len + n > l->arena_cap) {
        uint32_t cap = l->arena_cap + 32 * 1024;
        char *a = realloc(l->arena, cap);
        if (!a) return 0;
        l->arena = a;
        l->arena_cap = cap;
    }
    uint32_t off = l->arena_len;
    memcpy(l->arena + off, s, n);
    l->arena_len += n;
    return off;
}

// Neighboring files usually share artist and album; store those once.
static uint32_t arena_share(library_t *l, uint32_t prev, const char *s)
{
    if (prev && !strcmp(l->arena + prev, s)) return prev;
    return arena_add(l, s);
}

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
    return h;
}

// Collects paths only. Tags are read afterward, and only if needed.
static void walk(library_t *l, char *path, size_t len, int depth)
{
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && !l->truncated) {
        size_t n = strlen(e->d_name);
        if (e->d_name[0] == '.' || len + n + 2 > PATH_CAP) continue;
        path[len] = '/';
        memcpy(path + len + 1, e->d_name, n + 1);
        if (e->d_type == DT_DIR) {
            if (depth < MAX_DEPTH) walk(l, path, len + 1 + n, depth + 1);
        } else if (n > 4 && !strcasecmp(e->d_name + n - 4, ".mp3")) {
            if (l->count == l->cap) {
                track_t *t = realloc(l->tracks, (l->cap + 256) * sizeof *t);
                if (!t) { l->truncated = true; break; }
                l->tracks = t;
                l->cap += 256;
            }
            uint32_t off = arena_add(l, path);
            if (!off) { l->truncated = true; break; }
            l->tracks[l->count++] = (track_t){.path = off};
            l->hash += hash_str(path);        // order-independent
        }
    }
    path[len] = 0;
    closedir(d);
}

static bool read_tags(library_t *l, track_t *t, const track_t *prev)
{
    id3_t *id = malloc(sizeof *id);
    char *path = malloc(PATH_CAP);
    bool ok = false;
    if (!id || !path) goto out;
    strcpy(path, l->arena + t->path);
    id3_read(path, id);

    char *name = strrchr(path, '/');
    *name++ = 0;                              // path is now the folder
    if (!text_to_ascii(id->title)) {
        snprintf(id->title, sizeof id->title, "%.*s", (int)(strlen(name) - 4), name);
        if (!text_to_ascii(id->title)) strcpy(id->title, "Untitled");
    }
    if (!text_to_ascii(id->artist)) strcpy(id->artist, "Unknown Artist");
    if (!text_to_ascii(id->album)) strcpy(id->album, "Unknown Album");
    // Albums sharing a name stay separate: tell them apart by album artist,
    // or by folder when that tag is missing.
    const char *key = id->album_artist[0] ? id->album_artist : path;

    t->track = id->track > 0 ? id->track : 0;
    t->disc = id->disc > 0 ? id->disc : 0;
    t->title = arena_add(l, id->title);
    t->artist = arena_share(l, prev ? prev->artist : 0, id->artist);
    t->album = arena_share(l, prev ? prev->album : 0, id->album);
    t->album_key = arena_share(l, prev ? prev->album_key : 0, key);
    ok = t->title && t->artist && t->album && t->album_key;
out:
    free(id);
    free(path);
    return ok;
}

// qsort has no context argument, and only one library is ever loading.
static const library_t *S;
#define CMP(field) do { int r = strcasecmp(S->arena + a->field, S->arena + b->field); if (r) return r; } while (0)

static int cmp_album_part(const track_t *a, const track_t *b)
{
    CMP(album);
    CMP(album_key);
    if (a->disc != b->disc) return a->disc - b->disc;
    if (a->track != b->track) return a->track - b->track;
    CMP(path);
    return 0;
}
static int cmp_title(const void *x, const void *y)
{
    const track_t *a = &S->tracks[*(const uint32_t *)x], *b = &S->tracks[*(const uint32_t *)y];
    CMP(title);
    CMP(path);
    return 0;
}
static int cmp_artist(const void *x, const void *y)
{
    const track_t *a = &S->tracks[*(const uint32_t *)x], *b = &S->tracks[*(const uint32_t *)y];
    CMP(artist);
    return cmp_album_part(a, b);
}
static int cmp_album(const void *x, const void *y)
{
    return cmp_album_part(&S->tracks[*(const uint32_t *)x], &S->tracks[*(const uint32_t *)y]);
}

static group_t *make_groups(library_t *l, const uint32_t *idx, bool album, uint32_t *out_n)
{
    uint32_t n = 0;
    group_t *g = NULL;
    for (int pass = 0; pass < 2; pass++) {
        n = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            const track_t *a = &l->tracks[idx[i]], *b = i ? &l->tracks[idx[i - 1]] : NULL;
            bool same = b && (album ? !strcasecmp(l->arena + a->album, l->arena + b->album) &&
                                      !strcasecmp(l->arena + a->album_key, l->arena + b->album_key)
                                    : !strcasecmp(l->arena + a->artist, l->arena + b->artist));
            if (same) { if (g) g[n - 1].count++; continue; }
            if (g) g[n] = (group_t){album ? a->album : a->artist, i, 1};
            n++;
        }
        if (!pass && !(g = calloc(n ? n : 1, sizeof *g))) return NULL;
    }
    *out_n = n;
    return g;
}

static bool build_index(library_t *l)
{
    uint32_t **idx[] = {&l->by_title, &l->by_artist, &l->by_album};
    int (*cmp[])(const void *, const void *) = {cmp_title, cmp_artist, cmp_album};
    S = l;
    for (int k = 0; k < 3; k++) {
        uint32_t *a = malloc((l->count + 1) * sizeof *a);
        if (!a) return false;
        for (uint32_t i = 0; i < l->count; i++) a[i] = i;
        qsort(a, l->count, sizeof *a, cmp[k]);
        *idx[k] = a;
    }
    l->artists = make_groups(l, l->by_artist, false, &l->artist_count);
    l->albums = make_groups(l, l->by_album, true, &l->album_count);
    return l->artists && l->albums;
}

typedef struct { uint32_t magic, hash, count, arena_len; } cache_hdr_t;

static bool cache_read(library_t *l, const char *root)
{
    char p[PATH_CAP];
    snprintf(p, sizeof p, "%s" CACHE_FILE, root);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    cache_hdr_t h;
    bool ok = fread(&h, sizeof h, 1, f) == 1 && h.magic == MAGIC && h.hash == l->hash &&
              h.count == l->count && h.arena_len && h.arena_len < 16u << 20;
    if (ok) {
        char *a = malloc(h.arena_len);
        track_t *t = malloc(h.count * sizeof *t + 1);
        ok = a && t && fread(t, sizeof *t, h.count, f) == h.count &&
             fread(a, 1, h.arena_len, f) == h.arena_len && a[h.arena_len - 1] == 0;
        for (uint32_t i = 0; ok && i < h.count; i++)      // never trust the card
            ok = t[i].path < h.arena_len && t[i].title < h.arena_len && t[i].artist < h.arena_len &&
                 t[i].album < h.arena_len && t[i].album_key < h.arena_len;
        if (ok) {
            free(l->arena);
            free(l->tracks);
            l->arena = a;
            l->arena_len = l->arena_cap = h.arena_len;
            l->tracks = t;
            l->cap = h.count;
        } else {
            free(a);
            free(t);
        }
    }
    fclose(f);
    return ok;
}

static void cache_write(const library_t *l, const char *root)
{
    char p[PATH_CAP];
    snprintf(p, sizeof p, "%s" CACHE_DIR, root);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s" CACHE_FILE, root);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    cache_hdr_t h = {MAGIC, l->hash, l->count, l->arena_len};
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 &&
              fwrite(l->tracks, sizeof *l->tracks, l->count, f) == l->count &&
              fwrite(l->arena, 1, l->arena_len, f) == l->arena_len;
    if (fclose(f)) ok = false;
    if (!ok) remove(p);
}

bool library_load(library_t *l, const char *root, bool force, lib_progress_cb cb, void *ctx)
{
    memset(l, 0, sizeof *l);
    arena_add(l, "");                          // offset 0 means "none"
    char *path = malloc(PATH_CAP);
    if (!path || !l->arena) { free(path); return false; }
    snprintf(path, PATH_CAP, "%s", root);
    walk(l, path, strlen(path), 0);
    free(path);

    if (force || !cache_read(l, root)) {
        uint32_t found = l->count;
        for (uint32_t i = 0; i < found; i++) {
            if (!read_tags(l, &l->tracks[i], i ? &l->tracks[i - 1] : NULL)) {
                l->count = i;
                l->truncated = true;
                break;
            }
            if (cb && i % 8 == 0) cb(i, ctx);
        }
        if (!l->truncated) cache_write(l, root);
    }
    return build_index(l);
}

void library_free(library_t *l)
{
    free(l->arena); free(l->tracks);
    free(l->by_title); free(l->by_artist); free(l->by_album);
    free(l->artists); free(l->albums);
    memset(l, 0, sizeof *l);
}

int library_find_path(const library_t *l, const char *path)
{
    for (uint32_t i = 0; i < l->count; i++)
        if (!strcmp(l->arena + l->tracks[i].path, path)) return i;
    return -1;
}
