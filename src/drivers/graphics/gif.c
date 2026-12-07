#include "gpriv.h"
#include "../../syscall.h"

#define GIF_MAX_SIZE   (8u * 1024 * 1024)
#define GIF_MAX_DIM    2048
#define GIF_MAX_AREA   (2048u * 1024u)
#define GIF_PATH       256
#define GIF_BACKGROUND 0x00FFFFFFu

typedef struct {
    uint32_t pos;       /* Image descriptor offset. */
    uint16_t delay;
    uint8_t disposal;
    int16_t trans;
} gif_frame_t;

typedef struct {
    char path[GIF_PATH];
    uint8_t *data;
    uint32_t size;
    int w, h, count;
    int gct_size;
    uint32_t gct_pos;
    gif_frame_t *frames;
    uint32_t *canvas, *saved;
    int cur;
    int pinned;
} gif_t;

static gif_t cache;
static int cache_busy;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int path_same(const char *a, const char *b) {
    for (int i = 0; i < GIF_PATH; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y) return 0;
        if (!x) return 1;
    }
    return 0;
}

static void drop(void) {
    if (cache.data) kfree(cache.data);
    if (cache.frames) kfree(cache.frames);
    if (cache.canvas) kfree(cache.canvas);
    if (cache.saved) kfree(cache.saved);
    memset_s(&cache, 0, sizeof(cache));
}

/* Skips a chain of data sub-blocks; returns the offset after it or 0 on truncation. */
static uint32_t skip_blocks(uint32_t pos) {
    while (pos < cache.size) {
        uint8_t n = cache.data[pos++];
        if (!n) return pos;
        pos += n;
    }
    return 0;
}

static int parse(void) {
    const uint8_t *d = cache.data;
    if (cache.size < 13 || d[0] != 'G' || d[1] != 'I' || d[2] != 'F') return -1;
    cache.w = le16(d + 6);
    cache.h = le16(d + 8);
    if (cache.w <= 0 || cache.h <= 0 || cache.w > GIF_MAX_DIM || cache.h > GIF_MAX_DIM ||
        (uint32_t)cache.w * (uint32_t)cache.h > GIF_MAX_AREA) return -1;

    uint32_t pos = 13;
    if (d[10] & 0x80) {
        cache.gct_size = 2 << (d[10] & 7);
        cache.gct_pos = pos;
        pos += (uint32_t)cache.gct_size * 3;
    }
    cache.frames = kmalloc(GIF_MAX_FRAMES * sizeof(gif_frame_t));
    if (!cache.frames) return -1;
    memset_s(cache.frames, 0, GIF_MAX_FRAMES * sizeof(gif_frame_t));

    uint16_t delay = 0;
    uint8_t disposal = 0;
    int16_t trans = -1;
    while (pos < cache.size && cache.count < GIF_MAX_FRAMES) {
        uint8_t tag = d[pos++];
        if (tag == 0x3B) break;
        if (tag == 0x21) {
            if (pos >= cache.size) break;
            uint8_t label = d[pos];
            if (label == 0xF9 && pos + 6 < cache.size && d[pos + 1] == 4) {
                uint8_t flags = d[pos + 2];
                disposal = (flags >> 2) & 7;
                delay = le16(d + pos + 3);
                trans = (flags & 1) ? d[pos + 5] : -1;
            }
            pos = skip_blocks(pos + 1);
            if (!pos) break;
        } else if (tag == 0x2C) {
            if (pos + 9 > cache.size) break;
            gif_frame_t *f = &cache.frames[cache.count++];
            f->pos = pos - 1;
            f->delay = delay;
            f->disposal = disposal;
            f->trans = trans;
            delay = 0; disposal = 0; trans = -1;
            uint8_t flags = d[pos + 8];
            pos += 9;
            if (flags & 0x80) pos += (uint32_t)(2 << (flags & 7)) * 3;
            pos += 1;
            if (pos >= cache.size) { cache.count--; break; }
            pos = skip_blocks(pos);
            if (!pos) { cache.count--; break; }
        } else {
            break;
        }
    }
    return cache.count > 0 ? 0 : -1;
}

static int load(const char *path) {
    fat32_file_t *f = fat32_open(path, "r");
    if (!f) return -1;
    if (f->size < 14 || f->size > GIF_MAX_SIZE) { fat32_close(f); return -1; }

    drop();
    cache.data = kmalloc(f->size);
    if (!cache.data || fat32_read(f, cache.data, f->size) != (int)f->size) {
        fat32_close(f);
        drop();
        return -1;
    }
    cache.size = f->size;
    fat32_close(f);
    strcpy_s(cache.path, path, sizeof(cache.path));
    cache.cur = -1;
    if (parse() != 0) { drop(); return -1; }
    cache.canvas = kmalloc((size_t)cache.w * cache.h * sizeof(uint32_t));
    if (!cache.canvas) { drop(); return -1; }
    return 0;
}

static void fill(int x, int y, int w, int h, const uint32_t *from) {
    int x1 = x + w < cache.w ? x + w : cache.w;
    int y1 = y + h < cache.h ? y + h : cache.h;
    for (int j = y; j < y1; j++) {
        size_t row = (size_t)j * cache.w;
        if (from) {
            if (x1 > x) memcpy_s(cache.canvas + row + x, from + row + x, (size_t)(x1 - x) * sizeof(uint32_t));
        } else {
            for (int i = x; i < x1; i++) cache.canvas[row + i] = GIF_BACKGROUND;
        }
    }
}

typedef struct {
    uint16_t prefix[4096];
    uint8_t suffix[4096];
    uint8_t stack[4097];
} lzw_t;

static int interlaced_row(int row, int h) {
    int pass_rows[4] = { (h + 7) / 8, (h + 3) / 8, (h + 1) / 4, h / 2 };
    int start[4] = { 0, 4, 2, 1 }, step[4] = { 8, 8, 4, 2 };
    for (int p = 0; p < 4; p++) {
        if (row < pass_rows[p]) return start[p] + row * step[p];
        row -= pass_rows[p];
    }
    return h;
}

static int draw_frame(int n) {
    const gif_frame_t *fr = &cache.frames[n];
    const uint8_t *d = cache.data;
    uint32_t pos = fr->pos + 1;
    int left = le16(d + pos), top = le16(d + pos + 2);
    int fw = le16(d + pos + 4), fh = le16(d + pos + 6);
    uint8_t flags = d[pos + 8];
    pos += 9;

    const uint8_t *pal = d + cache.gct_pos;
    int pal_size = cache.gct_size;
    if (flags & 0x80) {
        pal_size = 2 << (flags & 7);
        pal = d + pos;
        pos += (uint32_t)pal_size * 3;
    }
    if (!pal_size) return -1;
    /* Bit 31 marks indices that must leave the canvas untouched. */
    uint32_t colour[256];
    for (int i = 0; i < 256; i++) {
        const uint8_t *c = pal + i * 3;
        colour[i] = i >= pal_size || i == fr->trans ? 0x80000000u :
                    ((uint32_t)c[0] << 16) | ((uint32_t)c[1] << 8) | c[2];
    }
    int min_code = d[pos++];
    if (min_code < 1 || min_code > 11) return -1;

    lzw_t *lzw = kmalloc(sizeof(*lzw));
    if (!lzw) return -1;

    int clear = 1 << min_code, end = clear + 1, next = clear + 2;
    int size = min_code + 1, prev = -1;
    uint32_t bits = 0, nbits = 0, block_end = 0;
    int x = 0, row = 0, done = 0;
    int interlace = (flags & 0x40) != 0;
    uint32_t *line = NULL;
    int span = fw < cache.w - left ? fw : cache.w - left;
    for (int i = 0; i < clear; i++) { lzw->prefix[i] = 0xFFFF; lzw->suffix[i] = (uint8_t)i; }

    while (!done && row < fh) {
        while (nbits < (uint32_t)size) {
            if (pos >= block_end) {
                if (pos >= cache.size) { done = 1; break; }
                uint8_t n = d[pos++];
                if (!n || pos + n > cache.size) { done = 1; break; }
                block_end = pos + n;
            }
            bits |= (uint32_t)d[pos++] << nbits;
            nbits += 8;
        }
        if (done) break;
        int code = (int)(bits & ((1u << size) - 1));
        bits >>= size;
        nbits -= size;

        if (code == clear) { size = min_code + 1; next = clear + 2; prev = -1; continue; }
        if (code == end) break;
        if (prev < 0 && code >= clear) break;

        int sp = 0, cur = code;
        if (code >= next) {
            if (code > next || prev < 0) break;
            int root = prev;
            while (root >= clear) root = lzw->prefix[root];
            lzw->stack[sp++] = lzw->suffix[root];
            cur = prev;
        }
        while (cur >= clear) {
            lzw->stack[sp++] = lzw->suffix[cur];
            cur = lzw->prefix[cur];
        }
        uint8_t first = lzw->suffix[cur];
        lzw->stack[sp++] = first;
        for (int i = sp - 1; i >= 0 && row < fh; i--) {
            if (!x) {
                int y = top + (interlace ? interlaced_row(row, fh) : row);
                line = y < cache.h && span > 0 ? cache.canvas + (size_t)y * cache.w + left : NULL;
            }
            uint32_t c = colour[lzw->stack[i]];
            if (line && x < span && !(c >> 31)) line[x] = c;
            if (++x >= fw) { x = 0; row++; }
        }
        if (prev >= 0 && next < 4096) {
            lzw->prefix[next] = (uint16_t)prev;
            lzw->suffix[next] = first;
            next++;
            if (next == (1 << size) && size < 12) size++;
        }
        prev = code;
    }
    kfree(lzw);
    return 0;
}

static int render(int n) {
    if (n == cache.cur) return 0;
    if (n < cache.cur || cache.cur < 0) {
        fill(0, 0, cache.w, cache.h, NULL);
        cache.cur = -1;
    }
    for (int k = cache.cur + 1; k <= n; k++) {
        if (k > 0) {
            const gif_frame_t *p = &cache.frames[k - 1];
            const uint8_t *q = cache.data + p->pos + 1;
            if (p->disposal == 2)
                fill(le16(q), le16(q + 2), le16(q + 4), le16(q + 6), NULL);
            else if (p->disposal == 3 && cache.saved)
                fill(le16(q), le16(q + 2), le16(q + 4), le16(q + 6), cache.saved);
        }
        if (cache.frames[k].disposal == 3) {
            if (!cache.saved)
                cache.saved = kmalloc((size_t)cache.w * cache.h * sizeof(uint32_t));
            if (cache.saved)
                memcpy_s(cache.saved, cache.canvas, (size_t)cache.w * cache.h * sizeof(uint32_t));
        }
        if (draw_frame(k) != 0) return -1;
        cache.cur = k;
    }
    return 0;
}

static int claim(void) {
    GFX_LOCK();
    int ok = !cache_busy;
    if (ok) cache_busy = 1;
    GFX_UNLOCK();
    return ok;
}

static void release(void) {
    GFX_LOCK();
    cache_busy = 0;
    GFX_UNLOCK();
}

static int open_cache(const char *path) {
    if (cache.data && path_same(cache.path, path)) return 0;
    return load(path);
}

int gfx_gif_split(const char *path, char *base, int *frame) {
    size_t len = 0;
    while (path[len]) len++;
    if (len >= GIF_PATH) return 0;
    size_t hash = len;
    while (hash > 0 && path[hash - 1] >= '0' && path[hash - 1] <= '9') hash--;
    int tagged = hash < len && hash > 4 && path[hash - 1] == '#';
    size_t end = tagged ? hash - 1 : len;
    if (end < 4 || path[end - 4] != '.' || (path[end - 3] | 0x20) != 'g' ||
        (path[end - 2] | 0x20) != 'i' || (path[end - 1] | 0x20) != 'f') return 0;
    int n = 0;
    if (tagged)
        for (size_t i = hash; i < len && n < 100000; i++) n = n * 10 + (path[i] - '0');
    memcpy_s(base, path, end);
    base[end] = '\0';
    *frame = n;
    return 1;
}

uint8_t *gfx_load_gif(const char *path, int frame, int *out_width, int *out_height) {
    uint8_t *bitmap = NULL;
    uint32_t *colours = NULL;
    int w, h;

    if (!claim()) return NULL;
    int keep = cache.data && cache.pinned && path_same(cache.path, path);
    if (open_cache(path) != 0) goto fail;
    if (frame >= cache.count) frame = cache.count - 1;
    if (render(frame) != 0) cache.cur = -1;
    if (cache.cur != frame) goto fail;

    w = cache.w;
    h = cache.h;
    bitmap = kmalloc((size_t)((w + 1) / 2) * h);
    colours = kmalloc((size_t)w * h * sizeof(*colours));
    if (!bitmap || !colours) goto fail;
    memcpy_s(colours, cache.canvas, (size_t)w * h * sizeof(*colours));
    if (gfx_dither_colors(bitmap, colours, w, h, 0) != 0 ||
        gfx_bmp_set_colors(bitmap, colours) != 0) goto fail;
    if (!keep) drop();
    release();
    *out_width = w;
    *out_height = h;
    return bitmap;

fail:
    if (bitmap) kfree(bitmap);
    if (colours) kfree(colours);
    if (!keep) drop();
    release();
    return NULL;
}

/* Frame 0 as one palette index per byte; cap must be at least width * height. */
int gfx_gif_pixels(const char *path, uint8_t *dst, uint32_t cap) {
    int w, h;
    uint8_t *packed = gfx_load_gif(path, 0, &w, &h);

    if (!packed) return -1;
    if ((uint32_t)w * h > cap) {
        gfx_free_bmp(packed);
        return -1;
    }
    for (int y = 0; y < h; y++) {
        const uint8_t *row = packed + (size_t)y * ((w + 1) / 2);
        for (int x = 0; x < w; x++)
            *dst++ = x & 1 ? row[x / 2] & 15 : row[x / 2] >> 4;
    }
    gfx_free_bmp(packed);
    return 0;
}

/* An empty path releases the pinned GIF. */
int gfx_gif_info(const char *path, sys_gif_info_t *info) {
    if (!claim()) return -1;
    if (!path[0]) {
        drop();
        release();
        return 0;
    }
    if (cache.data && !path_same(cache.path, path)) drop();
    if (open_cache(path) != 0) { release(); return -1; }
    cache.pinned = 1;
    info->width = (uint16_t)cache.w;
    info->height = (uint16_t)cache.h;
    info->frames = (uint16_t)cache.count;
    for (int i = 0; i < cache.count; i++) info->delay[i] = cache.frames[i].delay;
    release();
    return 0;
}
