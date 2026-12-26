#pragma once
#include <stdbool.h>

typedef struct {
    char title[160], artist[160], album[160], album_artist[160];   // UTF-8
    int track, disc;                                               // 0 = unknown
} id3_t;

// Reads ID3v2.2/2.3/2.4, falling back to ID3v1. Missing fields stay empty.
bool id3_read(const char *path, id3_t *out);

// The screen font is plain ASCII. Rewrites UTF-8 in place to match: accents are
// dropped, curly punctuation is straightened, and anything else becomes '?'.
// Returns false if no letter or digit is left.
bool text_to_ascii(char *s);
