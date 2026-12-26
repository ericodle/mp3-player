#include "id3.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t put_utf8(char *o, size_t pos, size_t cap, uint32_t c)
{
    uint8_t b[4];
    int n;
    if (c < 0x80) { b[0] = c; n = 1; }
    else if (c < 0x800) { b[0] = 0xC0 | c >> 6; b[1] = 0x80 | (c & 63); n = 2; }
    else if (c < 0x10000) {
        b[0] = 0xE0 | c >> 12; b[1] = 0x80 | (c >> 6 & 63); b[2] = 0x80 | (c & 63); n = 3;
    } else {
        b[0] = 0xF0 | c >> 18; b[1] = 0x80 | (c >> 12 & 63);
        b[2] = 0x80 | (c >> 6 & 63); b[3] = 0x80 | (c & 63); n = 4;
    }
    if (pos + n >= cap) return 0;            // full: never split a character
    memcpy(o + pos, b, n);
    return pos + n;
}

static bool valid_utf8(const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n && s[i];) {
        int k = s[i] < 0x80 ? 0 : (s[i] >> 5) == 6 ? 1 : (s[i] >> 4) == 14 ? 2 : (s[i] >> 3) == 30 ? 3 : -1;
        if (k < 0) return false;
        for (i++; k > 0; k--, i++) if (i >= n || (s[i] & 0xC0) != 0x80) return false;
    }
    return true;
}

// enc: 0 Latin-1, 1 UTF-16 with BOM, 2 UTF-16BE, 3 UTF-8
static void to_utf8(int enc, const uint8_t *s, size_t n, char *o, size_t cap)
{
    size_t pos = 0;
    // Plenty of taggers write UTF-8 but label it Latin-1.
    if (enc == 0 && valid_utf8(s, n)) enc = 3;
    if (enc == 1 || enc == 2) {
        bool le = false;
        if (n >= 2 && ((s[0] == 0xFF && s[1] == 0xFE) || (s[0] == 0xFE && s[1] == 0xFF))) {
            le = s[0] == 0xFF;
            s += 2; n -= 2;
        }
        for (size_t i = 0; i + 1 < n; i += 2) {
            uint32_t c = le ? s[i] | s[i + 1] << 8 : s[i] << 8 | s[i + 1];
            if (!c) break;
            if (c >= 0xD800 && c < 0xDC00 && i + 3 < n) {
                uint32_t d = le ? s[i + 2] | s[i + 3] << 8 : s[i + 2] << 8 | s[i + 3];
                c = 0x10000 + ((c - 0xD800) << 10) + ((d - 0xDC00) & 0x3FF);
                i += 2;
            }
            size_t p = put_utf8(o, pos, cap, c);
            if (!p) break;
            pos = p;
        }
    } else {
        for (size_t i = 0; i < n && s[i];) {
            uint32_t c = s[i++];
            if (enc == 3 && c >= 0xC0) {
                int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
                c &= 0x3F >> k;
                while (k-- && i < n) c = c << 6 | (s[i++] & 63);
            }
            size_t p = put_utf8(o, pos, cap, c);
            if (!p) break;
            pos = p;
        }
    }
    while (pos && (o[pos - 1] == ' ' || o[pos - 1] == '\n' || o[pos - 1] == '\r')) pos--;
    o[pos] = 0;
}

static size_t deunsync(uint8_t *b, size_t n)
{
    size_t w = 0;
    for (size_t r = 0; r < n; r++) {
        b[w++] = b[r];
        if (b[r] == 0xFF && r + 1 < n && b[r + 1] == 0) r++;
    }
    return w;
}

static uint32_t syncsafe(const uint8_t *p)
{
    return (p[0] & 127) << 21 | (p[1] & 127) << 14 | (p[2] & 127) << 7 | (p[3] & 127);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static bool read_v2(FILE *f, id3_t *t)
{
    static const struct { char v2[4], v3[5]; int field; } map[] = {
        {"TT2", "TIT2", 0}, {"TP1", "TPE1", 1}, {"TAL", "TALB", 2},
        {"TP2", "TPE2", 3}, {"TRK", "TRCK", 4}, {"TPA", "TPOS", 5},
    };
    uint8_t h[10], body[700];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3) || h[3] < 2 || h[3] > 4) return false;
    int ver = h[3];
    bool unsync = h[5] & 0x80;
    long pos = 10, end = 10 + (long)syncsafe(h + 6);
    if (ver > 2 && (h[5] & 0x40)) {          // extended header
        if (fread(h, 1, 4, f) != 4) return false;
        pos += ver == 4 ? syncsafe(h) : be32(h) + 4;
    }
    int hl = ver == 2 ? 6 : 10;
    while (pos + hl < end) {
        if (fseek(f, pos, SEEK_SET) || fread(h, 1, hl, f) != (size_t)hl || !h[0]) break;
        uint32_t sz = ver == 2 ? h[3] << 16 | h[4] << 8 | h[5] : ver == 3 ? be32(h + 4) : syncsafe(h + 4);
        if (sz > (uint32_t)(end - pos - hl)) break;
        pos += hl + sz;
        int field = -1;
        for (size_t i = 0; i < sizeof map / sizeof *map; i++)
            if (ver == 2 ? !memcmp(h, map[i].v2, 3) : !memcmp(h, map[i].v3, 4)) field = map[i].field;
        if (field < 0 || sz < 2) continue;
        if (ver == 3 && (h[9] & 0xC0)) continue;      // compressed or encrypted
        if (ver == 4 && (h[9] & 0x0C)) continue;
        size_t n = sz < sizeof body ? sz : sizeof body;
        if (fread(body, 1, n, f) != n) break;
        if (unsync || (ver == 4 && (h[9] & 2))) n = deunsync(body, n);
        uint8_t *s = body;
        if (ver == 4 && (h[9] & 1) && n > 4) { s += 4; n -= 4; }   // data length
        char num[16];
        char *dst[] = {t->title, t->artist, t->album, t->album_artist};
        if (field < 4) {
            to_utf8(s[0], s + 1, n - 1, dst[field], sizeof t->title);
        } else {
            to_utf8(s[0], s + 1, n - 1, num, sizeof num);
            *(field == 4 ? &t->track : &t->disc) = atoi(num);
        }
    }
    return true;
}

static void read_v1(FILE *f, id3_t *t)
{
    uint8_t b[128];
    if (fseek(f, -128, SEEK_END) || fread(b, 1, 128, f) != 128 || memcmp(b, "TAG", 3)) return;
    if (!t->title[0]) to_utf8(0, b + 3, 30, t->title, sizeof t->title);
    if (!t->artist[0]) to_utf8(0, b + 33, 30, t->artist, sizeof t->artist);
    if (!t->album[0]) to_utf8(0, b + 63, 30, t->album, sizeof t->album);
    if (!t->track && !b[125]) t->track = b[126];
}

bool id3_read(const char *path, id3_t *t)
{
    memset(t, 0, sizeof *t);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    read_v2(f, t);
    if (!t->title[0] || !t->artist[0]) read_v1(f, t);
    fclose(f);
    return true;
}

bool text_to_ascii(char *s)
{
    // U+00C0 to U+017F, one plain letter each ('*' = spelled out below).
    static const char fold[] =
        "AAAAAA*CEEEEIIIIDNOOOOOxOUUUUY**aaaaaa*ceeeeiiiidnooooo/ouuuuy*y"
        "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIi**JjKkkLlLlLlLlLl"
        "NnNnNnnNnOoOoOo**RrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    _Static_assert(sizeof fold == 0x180 - 0xC0 + 1, "one entry per code point");
    char *o = s;
    bool any = false;
    // No replacement is longer than the UTF-8 it stands for.
    for (const uint8_t *p = (const uint8_t *)s; *p;) {
        uint32_t c = *p++;
        if (c >= 0xC0) {
            int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> k;
            while (k-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 63);
        }
        const char *r = "?";
        char one[2] = {0};
        if (c < 0x80) one[0] = c < 0x20 || c == 0x7F ? ' ' : c;
        else if (c >= 0xC0 && c < 0x180 && fold[c - 0xC0] != '*') one[0] = fold[c - 0xC0];
        else if (c == 0xC6) r = "AE";
        else if (c == 0xE6) r = "ae";
        else if (c == 0xDE) r = "Th";
        else if (c == 0xFE) r = "th";
        else if (c == 0xDF) r = "ss";
        else if (c == 0x132) r = "IJ";
        else if (c == 0x133) r = "ij";
        else if (c == 0x152) r = "OE";
        else if (c == 0x153) r = "oe";
        else if (c == 0xA0) r = " ";
        else if (c == 0x2018 || c == 0x2019) r = "'";
        else if (c == 0x201C || c == 0x201D) r = "\"";
        else if (c >= 0x2010 && c <= 0x2015) r = "-";
        else if (c == 0x2026) r = "...";
        if (one[0]) r = one;
        if (r[0] == '?' && c != '?' && o > s && o[-1] == '?') continue;     // one per run
        for (; *r; r++) {
            any |= (*r >= '0' && *r <= '9') || ((*r | 32) >= 'a' && (*r | 32) <= 'z');
            *o++ = *r;
        }
    }
    *o = 0;
    return any;
}
