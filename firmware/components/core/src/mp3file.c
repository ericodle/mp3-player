#include "mp3file.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
// The SD driver can only DMA into internal RAM, and the decoder state is hot.
#define FAST_ALLOC(n) heap_caps_calloc(1, (n), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)
#else
#define FAST_ALLOC(n) calloc(1, (n))
#endif

#define SECTOR    512
#define CHUNK     4096
#define KEEP      4096               // refill below this; > 1 max-size frame
#define BUF_SIZE  (KEEP + CHUNK + 4)
#define DEC_DELAY 529                // inherent MP3 decoder delay, in samples

struct mp3file {
    uint8_t buf[BUF_SIZE];           // first member: stays word aligned for DMA
    mp3dec_t dec;
    int fd;
    int head, len;                   // valid bytes are buf[head .. head+len)
    uint32_t file_off;               // file offset of the next read()
    uint32_t start, end;             // audio data range in the file
    uint32_t toc_start;              // the seek table counts from the tag frame
    int rate, spf;
    uint32_t kbps;
    uint32_t duration_ms;
    uint64_t total;                  // exact playable samples, 0 if unknown
    uint64_t pos;                    // samples handed out so far
    uint32_t skip;                   // samples still to drop (encoder delay)
    bool exact;                      // pos is sample-accurate (no seek yet)
    bool has_toc;
    uint8_t toc[100];
};

typedef struct { int rate, spf, kbps, bytes, side; } hdr_t;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static bool parse_header(const uint8_t *h, hdr_t *o)
{
    static const uint16_t br1[] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320};
    static const uint16_t br2[] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160};
    static const uint16_t sr[] = {44100, 48000, 32000};
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    int ver = (h[1] >> 3) & 3, layer = (h[1] >> 1) & 3;
    int bi = h[2] >> 4, si = (h[2] >> 2) & 3;
    if (ver == 1 || layer != 1 || bi == 0 || bi == 15 || si == 3) return false;
    bool v1 = ver == 3, mono = (h[3] >> 6) == 3;
    o->rate = sr[si] >> (v1 ? 0 : ver == 2 ? 1 : 2);
    o->spf = v1 ? 1152 : 576;
    o->kbps = v1 ? br1[bi] : br2[bi];
    o->bytes = o->spf / 8 * o->kbps * 1000 / o->rate + ((h[2] >> 1) & 1);
    o->side = v1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
    return true;
}

static void set_offset(mp3file_t *m, uint32_t off)
{
    lseek(m->fd, off, SEEK_SET);
    m->file_off = off;
    m->head = m->len = 0;
}

// Tops the buffer up, keeping reads sector- and word-aligned so the SD driver
// can transfer straight into the buffer.
static void refill(mp3file_t *m)
{
    while (m->len < KEEP && m->file_off < m->end) {
        int pad = (4 - (m->len & 3)) & 3;
        if (m->file_off % SECTOR) pad = 0;
        memmove(m->buf + pad, m->buf + m->head, m->len);
        m->head = pad;
        uint32_t want = CHUNK - m->file_off % SECTOR;
        if (want > m->end - m->file_off) want = m->end - m->file_off;
        int n = read(m->fd, m->buf + pad + m->len, want);
        if (n <= 0) { m->end = m->file_off; return; }
        m->len += n;
        m->file_off += n;
    }
}

static void consume(mp3file_t *m, int n)
{
    if (n > m->len) n = m->len;
    m->head += n;
    m->len -= n;
}

// Reads a Xing/Info/VBRI header if this frame carries one.
static bool parse_vbr_tag(mp3file_t *m, const uint8_t *f, int len, const hdr_t *h)
{
    uint32_t frames = 0, delay = 0, padding = 0;
    bool lame = false;
    const uint8_t *p = f + 4 + h->side, *lim = f + len;
    if (p + 8 <= lim && (!memcmp(p, "Xing", 4) || !memcmp(p, "Info", 4))) {
        uint32_t flags = be32(p + 4);
        p += 8;
        if (flags & 1) { if (p + 4 > lim) return true; frames = be32(p); p += 4; }
        if (flags & 2) p += 4;
        if (flags & 4) {
            if (p + 100 > lim) return true;
            memcpy(m->toc, p, 100);
            m->has_toc = true;
            p += 100;
        }
        if (flags & 8) p += 4;
        if (p + 24 <= lim && (!memcmp(p, "LAME", 4) || !memcmp(p, "Lav", 3))) {
            delay = p[21] << 4 | p[22] >> 4;
            padding = (p[22] & 15) << 8 | p[23];
            lame = true;
        }
    } else if (f + 4 + 32 + 18 <= lim && !memcmp(f + 36, "VBRI", 4)) {
        frames = be32(f + 36 + 14);
    } else {
        return false;
    }
    if (frames) {
        uint64_t n = (uint64_t)frames * h->spf;
        if (lame && n > delay + padding) {
            n -= delay + padding;
            m->total = n;
            m->skip = delay + DEC_DELAY;
        }
        m->duration_ms = n * 1000 / h->rate;
    }
    return true;
}

mp3file_t *mp3file_open(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    mp3file_t *m = FAST_ALLOC(sizeof *m);
    if (!m) { close(fd); return NULL; }
    m->fd = fd;
    m->exact = true;
    mp3dec_init(&m->dec);

    off_t size = lseek(fd, 0, SEEK_END);
    uint8_t t[10];
    m->end = size > 0 ? size : 0;
    if (size > 128 && lseek(fd, -128, SEEK_END) >= 0 && read(fd, t, 3) == 3 && !memcmp(t, "TAG", 3))
        m->end -= 128;
    lseek(fd, 0, SEEK_SET);
    // Some files carry more than one ID3v2 tag.
    while (m->start + 10 < m->end && read(fd, t, 10) == 10 && !memcmp(t, "ID3", 3)) {
        uint32_t sz = (t[6] & 127) << 21 | (t[7] & 127) << 14 | (t[8] & 127) << 7 | (t[9] & 127);
        m->start += 10 + sz + ((t[5] & 0x10) ? 10 : 0);
        lseek(fd, m->start, SEEK_SET);
    }

    // Find the first frame: a header whose next header also looks right.
    set_offset(m, m->start);
    hdr_t h, h2;
    for (uint32_t scanned = 0; scanned < 256 * 1024; scanned++) {
        refill(m);
        if (m->len < 4) break;
        const uint8_t *f = m->buf + m->head;
        if (parse_header(f, &h) &&
            (h.bytes == m->len ||              // the only frame in the file
             (h.bytes + 4 <= m->len && parse_header(f + h.bytes, &h2) &&
              h2.rate == h.rate && h2.spf == h.spf))) {
            m->start = m->toc_start = m->file_off - m->len;
            m->rate = h.rate;
            m->spf = h.spf;
            m->kbps = h.kbps;
            if (parse_vbr_tag(m, f, h.bytes < m->len ? h.bytes : m->len, &h)) {
                consume(m, h.bytes);         // metadata frame, not audio
                m->start += h.bytes;
            }
            if (!m->duration_ms)
                m->duration_ms = (uint64_t)(m->end - m->start) * 8 / h.kbps;
            return m;
        }
        consume(m, 1);
    }
    mp3file_close(m);
    return NULL;
}

void mp3file_close(mp3file_t *m)
{
    if (!m) return;
    close(m->fd);
    free(m);
}

int mp3file_read(mp3file_t *m, int16_t *pcm)
{
    for (;;) {
        if (m->exact && m->total && m->pos >= m->total) return 0;
        refill(m);
        if (m->len <= 0) return 0;
        mp3dec_frame_info_t info;
        int n = mp3dec_decode_frame(&m->dec, m->buf + m->head, m->len, pcm, &info);
        if (info.frame_bytes == 0) {         // nothing decodable in the buffer
            consume(m, m->file_off < m->end ? m->len - 3 : m->len);
            continue;
        }
        consume(m, info.frame_bytes);
        if (n <= 0) continue;
        if (info.channels == 1)
            for (int i = n - 1; i >= 0; i--) pcm[2 * i] = pcm[2 * i + 1] = pcm[i];
        m->rate = info.hz;
        if (m->skip) {
            int s = m->skip < (uint32_t)n ? (int)m->skip : n;
            m->skip -= s;
            n -= s;
            if (!n) continue;
            memmove(pcm, pcm + 2 * s, n * 2 * sizeof *pcm);
        }
        if (m->exact && m->total && m->pos + n > m->total) n = m->total - m->pos;
        m->pos += n;
        return n;
    }
}

bool mp3file_seek_ms(mp3file_t *m, uint32_t ms)
{
    if (!m->duration_ms) return false;
    if (ms > m->duration_ms) ms = m->duration_ms;
    double frac = (double)ms / m->duration_ms;
    if (m->has_toc) {
        double x = frac * 100;
        int i = x >= 99 ? 99 : (int)x;
        double a = m->toc[i], b = i < 99 ? m->toc[i + 1] : 256;
        frac = (a + (b - a) * (x - i)) / 256;
    }
    uint32_t base = m->has_toc ? m->toc_start : m->start;
    uint32_t off = base + (uint32_t)(frac * (m->end - base));
    set_offset(m, off < m->start ? m->start : off);
    mp3dec_init(&m->dec);
    m->pos = (uint64_t)ms * m->rate / 1000;
    m->skip = 0;
    m->exact = false;
    return true;
}

uint32_t mp3file_pos_ms(const mp3file_t *m) { return m->pos * 1000 / m->rate; }
uint32_t mp3file_duration_ms(const mp3file_t *m) { return m->duration_ms; }
int mp3file_rate(const mp3file_t *m) { return m->rate; }
