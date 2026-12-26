// Music library: scans a folder tree, reads tags, and indexes by title,
// artist, and album. The scan is cached on the card.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t path, title, artist, album, album_key;   // offsets, see lib_str()
    uint16_t track, disc;
} track_t;

typedef struct {
    uint32_t name;                     // string offset
    uint32_t start, count;             // range in by_artist / by_album
} group_t;

typedef struct {
    char *arena;
    uint32_t arena_len, arena_cap;
    track_t *tracks;
    uint32_t count, cap;
    uint32_t hash;                     // of every path; spots a changed card
    uint32_t *by_title, *by_artist, *by_album;
    group_t *artists, *albums;
    uint32_t artist_count, album_count;
    bool truncated;                    // ran out of memory; some files left out
} library_t;

typedef void (*lib_progress_cb)(uint32_t tracks_read, void *ctx);

// Loads root's library, using the cache when the file list is unchanged.
bool library_load(library_t *lib, const char *root, bool force_rescan,
                  lib_progress_cb cb, void *ctx);
void library_free(library_t *lib);
int library_find_path(const library_t *lib, const char *path);   // -1 if absent
static inline const char *lib_str(const library_t *lib, uint32_t off) { return lib->arena + off; }
