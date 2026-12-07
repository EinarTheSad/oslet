#include "gpriv.h"

typedef struct bmp_colors_s {
    uint8_t *data;
    uint32_t *colors;
    int masked;
    struct bmp_colors_s *next;
} bmp_colors_t;

#define BMP_BUCKETS 64
static bmp_colors_t *bmp_colors[BMP_BUCKETS];

static bmp_colors_t **bucket(const uint8_t *data) {
    return &bmp_colors[((uintptr_t)data >> 4) & (BMP_BUCKETS - 1)];
}

const uint32_t *gfx_bmp_colors(const uint8_t *data) {
    for (bmp_colors_t *entry = *bucket(data); entry; entry = entry->next)
        if (entry->data == data) return entry->colors;
    return NULL;
}

static int set_colors(uint8_t *data, uint32_t *colors, int masked) {
    bmp_colors_t *entry = kmalloc(sizeof(*entry));
    if (!entry) return -1;
    entry->data = data;
    entry->colors = colors;
    entry->masked = masked;
    bmp_colors_t **head = bucket(data);
    entry->next = *head;
    *head = entry;
    return 0;
}

int gfx_bmp_set_colors(uint8_t *data, uint32_t *colors) {
    return set_colors(data, colors, 0);
}

int gfx_bmp_set_masked_colors(uint8_t *data, uint32_t *colors) {
    return set_colors(data, colors, 1);
}

int gfx_bmp_has_mask(const uint8_t *data) {
    for (bmp_colors_t *entry = *bucket(data); entry; entry = entry->next)
        if (entry->data == data) return entry->masked;
    return 0;
}

void gfx_free_bmp(uint8_t *data) {
    bmp_colors_t **link = bucket(data);
    while (*link) {
        bmp_colors_t *entry = *link;
        if (entry->data == data) {
            *link = entry->next;
            kfree(entry->colors);
            kfree(entry);
            break;
        }
        link = &entry->next;
    }
    kfree(data);
}

static uint8_t find_closest_color(uint8_t r, uint8_t g, uint8_t b) {
    int best_idx = 0;
    int best_dist = 0x7FFFFFFF;
    
    for (int i = 0; i < 16; i++) {
        int dr = (int)r - (int)gfx_palette[i][0];
        int dg = (int)g - (int)gfx_palette[i][1];
        int db = (int)b - (int)gfx_palette[i][2];
        int dist = dr*dr + dg*dg + db*db;
        
        if (dist < best_dist) {
            best_dist = dist;
            best_idx = i;
        }
    }
    
    return (uint8_t)best_idx;
}

static uint16_t read_le16(const uint8_t *data) {
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t read_le32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static uint8_t *decode_ico_dib(const uint8_t *data, size_t size,
                               int expected_width, int expected_height,
                               int *out_width, int *out_height) {
    if (!data || size < 40) return NULL;

    uint32_t header_size = read_le32(data);
    int32_t dib_width = (int32_t)read_le32(data + 4);
    int32_t dib_height = (int32_t)read_le32(data + 8);
    uint16_t planes = read_le16(data + 12);
    uint16_t bpp = read_le16(data + 14);
    uint32_t compression = read_le32(data + 16);
    uint32_t colors_used = read_le32(data + 32);

    if (header_size < 40 || header_size > size ||
        dib_width != expected_width || dib_height == 0 ||
        dib_height > 512 || dib_height < -512 ||
        (dib_height < 0 ? -dib_height : dib_height) != expected_height * 2 ||
        planes != 1 || compression != 0 ||
        (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 &&
         bpp != 24 && bpp != 32))
        return NULL;

    int width = expected_width;
    int height = expected_height;
    int bottom_up = dib_height > 0;
    uint32_t palette_entries = 0;
    size_t pixel_offset = header_size;
    if (bpp <= 8) {
        uint32_t max_entries = 1u << bpp;
        palette_entries = colors_used ? colors_used : max_entries;
        if (palette_entries > max_entries ||
            palette_entries > (size - pixel_offset) / 4)
            return NULL;
        pixel_offset += (size_t)palette_entries * 4;
    }

    size_t xor_row_size = (((size_t)width * bpp + 31) / 32) * 4;
    size_t xor_size = xor_row_size * (size_t)height;
    size_t mask_row_size = (((size_t)width + 31) / 32) * 4;
    size_t mask_size = mask_row_size * (size_t)height;
    if (pixel_offset > size || xor_size > size - pixel_offset)
        return NULL;

    size_t mask_offset = pixel_offset + xor_size;
    size_t remaining = size - mask_offset;
    if (remaining && remaining < mask_size) return NULL;
    int has_mask = remaining >= mask_size;

    uint8_t *bitmap = NULL;
    uint32_t *colors = NULL;
    int out_row_bytes = (width + 1) / 2;
    size_t pixel_count = (size_t)width * height;
    bitmap = kmalloc((size_t)out_row_bytes * height);
    colors = kmalloc(pixel_count * sizeof(*colors));
    if (!bitmap || !colors) goto fail;
    memset_s(bitmap, 0, (size_t)out_row_bytes * height);

    int has_alpha = 0;
    if (bpp == 32) {
        for (int y = 0; y < height && !has_alpha; y++) {
            int src_y = bottom_up ? height - 1 - y : y;
            const uint8_t *row = data + pixel_offset + (size_t)src_y * xor_row_size;
            for (int x = 0; x < width; x++) {
                if (row[x * 4 + 3]) {
                    has_alpha = 1;
                    break;
                }
            }
        }
    }

    int masked = 0;
    for (int y = 0; y < height; y++) {
        int src_y = bottom_up ? height - 1 - y : y;
        const uint8_t *row = data + pixel_offset + (size_t)src_y * xor_row_size;
        const uint8_t *mask_row = has_mask
            ? data + mask_offset + (size_t)src_y * mask_row_size : NULL;
        for (int x = 0; x < width; x++) {
            uint8_t r, g, b, alpha = 255;
            if (bpp <= 8) {
                uint32_t index;
                if (bpp == 8) index = row[x];
                else if (bpp == 4) index = (x & 1) ? row[x / 2] & 15 : row[x / 2] >> 4;
                else index = (row[x / 8] >> (7 - (x & 7))) & 1;
                if (index >= palette_entries) goto fail;
                const uint8_t *entry = data + header_size + (size_t)index * 4;
                b = entry[0];
                g = entry[1];
                r = entry[2];
            } else if (bpp == 16) {
                uint16_t pixel = read_le16(row + (size_t)x * 2);
                r = (uint8_t)((((pixel >> 10) & 31) * 255 + 15) / 31);
                g = (uint8_t)((((pixel >> 5) & 31) * 255 + 15) / 31);
                b = (uint8_t)(((pixel & 31) * 255 + 15) / 31);
            } else if (bpp == 24) {
                b = row[x * 3];
                g = row[x * 3 + 1];
                r = row[x * 3 + 2];
            } else {
                b = row[x * 4];
                g = row[x * 4 + 1];
                r = row[x * 4 + 2];
                alpha = row[x * 4 + 3];
            }

            int transparent = (has_mask &&
                (mask_row[x / 8] & (0x80 >> (x & 7)))) ||
                (has_alpha && alpha < 128);
            if (transparent) masked = 1;
            colors[(size_t)y * width + x] =
                (transparent ? GFX_BMP_TRANSPARENT : 0) |
                ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
        }
    }

    if (gfx_dither_colors(bitmap, colors, width, height, masked) != 0)
        goto fail;
    if ((masked ? gfx_bmp_set_masked_colors(bitmap, colors)
                : gfx_bmp_set_colors(bitmap, colors)) != 0)
        goto fail;

    *out_width = width;
    *out_height = height;
    return bitmap;

fail:
    if (colors) kfree(colors);
    if (bitmap) gfx_free_bmp(bitmap);
    return NULL;
}

static uint8_t *gfx_load_ico_file(fat32_file_t *file,
                                  int *out_width, int *out_height) {
    enum { ICO_MAX_ENTRIES = 1024, ICO_MAX_RESOURCE_SIZE = 4 * 1024 * 1024 };
    uint8_t header[6];
    uint8_t *entries = NULL;
    uint8_t *resource = NULL;
    uint32_t resource_offset = 0, resource_size = 0;
    int selected_width = 0, selected_height = 0, selected_bpp = -1;
    uint32_t selected_area = 0;
    uint16_t count;
    size_t directory_size;

    if (file->size < sizeof(header) || fat32_seek(file, 0) != 0 ||
        fat32_read(file, header, sizeof(header)) != sizeof(header) ||
        read_le16(header) != 0 || read_le16(header + 2) != 1)
        return NULL;

    count = read_le16(header + 4);
    if (!count || count > ICO_MAX_ENTRIES) return NULL;
    directory_size = (size_t)count * 16;
    if (directory_size > file->size - sizeof(header)) return NULL;
    entries = kmalloc(directory_size);
    if (!entries) return NULL;
    if (fat32_read(file, entries, directory_size) != (int)directory_size)
        goto fail;

    for (uint16_t i = 0; i < count; i++) {
        const uint8_t *entry = entries + (size_t)i * 16;
        int width = entry[0] ? entry[0] : 256;
        int height = entry[1] ? entry[1] : 256;
        int bpp = read_le16(entry + 6);
        uint32_t bytes = read_le32(entry + 8);
        uint32_t offset = read_le32(entry + 12);
        uint8_t dib_size_bytes[4];

        if (width > 256 || height > 256 || bytes < 40 ||
            bytes > ICO_MAX_RESOURCE_SIZE || offset < sizeof(header) + directory_size ||
            offset > file->size || bytes > file->size - offset ||
            fat32_seek(file, offset) != 0 ||
            fat32_read(file, dib_size_bytes, sizeof(dib_size_bytes)) != sizeof(dib_size_bytes))
            continue;
        uint32_t dib_size = read_le32(dib_size_bytes);
        if (dib_size < 40 || dib_size > bytes) continue;

        uint32_t area = (uint32_t)width * (uint32_t)height;
        if (area > selected_area || (area == selected_area && bpp > selected_bpp)) {
            selected_area = area;
            selected_width = width;
            selected_height = height;
            selected_bpp = bpp;
            resource_offset = offset;
            resource_size = bytes;
        }
    }
    kfree(entries);
    entries = NULL;

    if (!resource_size) return NULL;
    resource = kmalloc(resource_size);
    if (!resource || fat32_seek(file, resource_offset) != 0 ||
        fat32_read(file, resource, resource_size) != (int)resource_size)
        goto fail;

    uint8_t *bitmap = decode_ico_dib(resource, resource_size,
                                     selected_width, selected_height,
                                     out_width, out_height);
    kfree(resource);
    return bitmap;

fail:
    if (resource) kfree(resource);
    if (entries) kfree(entries);
    return NULL;
}

uint8_t* gfx_load_bmp_to_buffer(const char *path, int *out_width, int *out_height) {
    char gif_path[256];
    int gif_frame;
    if (gfx_gif_split(path, gif_path, &gif_frame))
        return gfx_load_gif(gif_path, gif_frame, out_width, out_height);

    fat32_file_t *f = fat32_open(path, "r");
    if (!f) return NULL;

    uint16_t magic;
    bmp_header_t header;
    bmp_info_t info;

    if (fat32_read(f, &magic, sizeof(magic)) != sizeof(magic)) {
        fat32_close(f);
        return NULL;
    }

    if (magic == 0) {
        uint8_t *image = gfx_load_ico_file(f, out_width, out_height);
        fat32_close(f);
        return image;
    }

    if (magic == 0x4947) {
        fat32_close(f);
        return gfx_load_gif(path, 0, out_width, out_height);
    }

    if (magic == 0xD8FF) {
        if (fat32_seek(f, 0) != 0) {
            fat32_close(f);
            return NULL;
        }
        uint8_t *image = gfx_load_jpeg_file(f, out_width, out_height);
        fat32_close(f);
        return image;
    }

    if (magic != 0x4D42 || fat32_seek(f, 0) != 0 ||
        fat32_read(f, &header, sizeof(header)) != sizeof(header)) {
        fat32_close(f);
        return NULL;
    }

    if (fat32_read(f, &info, sizeof(info)) != sizeof(info)) {
        fat32_close(f);
        return NULL;
    }

    if (info.size < sizeof(info) || header.offset < sizeof(header) ||
        info.size > header.offset - sizeof(header) ||
        info.planes != 1 || info.compression != 0) {
        fat32_close(f);
        return NULL;
    }

    if (info.bpp != 4 && info.bpp != 8 && info.bpp != 24) {
        fat32_close(f);
        return NULL;
    }

    const int MAX_DIM = 4096;
    if (info.width <= 0 || info.width > MAX_DIM ||
        info.height == 0 || info.height > MAX_DIM || info.height < -MAX_DIM) {
        fat32_close(f);
        return NULL;
    }

    int width = info.width;
    int height = info.height > 0 ? info.height : -info.height;
    int bottom_up = info.height > 0;

    int out_row_bytes = (width + 1) / 2;
    if ((size_t)height > (size_t)-1 / (size_t)out_row_bytes ||
        (size_t)height > (size_t)-1 / (size_t)width / sizeof(uint32_t)) {
        fat32_close(f);
        return NULL;
    }
    size_t buffer_size = (size_t)out_row_bytes * (size_t)height;
    uint8_t *bitmap = kmalloc(buffer_size);
    if (!bitmap) {
        fat32_close(f);
        return NULL;
    }
    memset_s(bitmap, 0, buffer_size);

    uint8_t (*palette)[4] = NULL;
    int palette_entries = 0;

    if (info.bpp <= 8) {
        unsigned max_entries = 1u << info.bpp;
        if (info.colors_used > max_entries) {
            kfree(bitmap);
            fat32_close(f);
            return NULL;
        }
        palette_entries = info.colors_used ? (int)info.colors_used : (int)max_entries;
        uint32_t palette_offset = sizeof(header) + info.size;
        if ((uint32_t)palette_entries * 4u > header.offset - palette_offset ||
            fat32_seek(f, palette_offset) != 0) {
            kfree(bitmap);
            fat32_close(f);
            return NULL;
        }
        palette = kmalloc((size_t)palette_entries * sizeof(*palette));
        if (!palette) {
            kfree(bitmap);
            fat32_close(f);
            return NULL;
        }
        
        int palette_size = palette_entries * 4;
        if (fat32_read(f, palette, (size_t)palette_size) != palette_size) {
            kfree(palette);
            kfree(bitmap);
            fat32_close(f);
            return NULL;
        }
        for (int i = 0; i < palette_entries; i++) {
            uint8_t blue = palette[i][0];
            palette[i][0] = palette[i][2];
            palette[i][2] = blue;
        }
    }

    if (fat32_seek(f, header.offset) != 0) {
        if (palette) kfree(palette);
        kfree(bitmap);
        fat32_close(f);
        return NULL;
    }

    /* BMP rows are DWORD-aligned on disk. */
    int src_row_size;
    if (info.bpp == 24) {
        src_row_size = ((width * 3) + 3) & ~3;
    } else if (info.bpp == 8) {
        src_row_size = (width + 3) & ~3;
    } else {
        src_row_size = (((width + 1) / 2) + 3) & ~3;
    }

    int rows_per_read = 16384 / src_row_size;
    if (rows_per_read < 1) rows_per_read = 1;
    if (rows_per_read > height) rows_per_read = height;
    uint8_t *row_buf = kmalloc((size_t)rows_per_read * src_row_size);
    if (!row_buf) {
        if (palette) kfree(palette);
        kfree(bitmap);
        fat32_close(f);
        return NULL;
    }

    int16_t *err_r_curr = NULL, *err_g_curr = NULL, *err_b_curr = NULL;
    int16_t *err_r_next = NULL, *err_g_next = NULL, *err_b_next = NULL;
    uint32_t *colors = NULL;
    
    if (info.bpp >= 8) {
        size_t err_buf_size = (size_t)width * sizeof(int16_t);
        err_r_curr = kmalloc(err_buf_size);
        err_g_curr = kmalloc(err_buf_size);
        err_b_curr = kmalloc(err_buf_size);
        err_r_next = kmalloc(err_buf_size);
        err_g_next = kmalloc(err_buf_size);
        err_b_next = kmalloc(err_buf_size);
        
        if (!err_r_curr || !err_g_curr || !err_b_curr || !err_r_next || !err_g_next || !err_b_next) {
            if (err_r_curr) kfree(err_r_curr);
            if (err_g_curr) kfree(err_g_curr);
            if (err_b_curr) kfree(err_b_curr);
            if (err_r_next) kfree(err_r_next);
            if (err_g_next) kfree(err_g_next);
            if (err_b_next) kfree(err_b_next);
            kfree(row_buf);
            if (palette) kfree(palette);
            kfree(bitmap);
            fat32_close(f);
            return NULL;
        }
        
        for (int x = 0; x < width; x++) {
            err_r_curr[x] = err_g_curr[x] = err_b_curr[x] = 0;
            err_r_next[x] = err_g_next[x] = err_b_next[x] = 0;
        }
        colors = kmalloc((size_t)width * height * sizeof(*colors));
        if (!colors) goto invalid_bitmap;
    }

    int row_in_batch = rows_per_read;
    for (int y = 0; y < height; y++) {
        if (row_in_batch == rows_per_read) {
            int rows = height - y;
            if (rows > rows_per_read) rows = rows_per_read;
            int bytes = rows * src_row_size;
            if (fat32_read(f, row_buf, (size_t)bytes) != bytes)
                goto invalid_bitmap;
            row_in_batch = 0;
        }
        const uint8_t *row = row_buf + (size_t)row_in_batch++ * src_row_size;

        int dest_y = bottom_up ? (height - 1 - y) : y;
        int dest_offset = dest_y * out_row_bytes;

        if (info.bpp == 24) {
            for (int x = 0; x < width; x++) {
                int16_t r = (int16_t)row[x * 3 + 2] + err_r_curr[x];
                int16_t g = (int16_t)row[x * 3 + 1] + err_g_curr[x];
                int16_t b = (int16_t)row[x * 3 + 0] + err_b_curr[x];
                
                if (r < 0) r = 0; else if (r > 255) r = 255;
                if (g < 0) g = 0; else if (g > 255) g = 255;
                if (b < 0) b = 0; else if (b > 255) b = 255;
                
                uint8_t color = find_closest_color((uint8_t)r, (uint8_t)g, (uint8_t)b);
                colors[(size_t)dest_y * width + x] = ((uint32_t)color << 24) |
                    ((uint32_t)row[x * 3 + 2] << 16) |
                    ((uint32_t)row[x * 3 + 1] << 8) | row[x * 3];
                
                int16_t err_r = r - (int16_t)gfx_palette[color][0];
                int16_t err_g = g - (int16_t)gfx_palette[color][1];
                int16_t err_b = b - (int16_t)gfx_palette[color][2];
                
                if (x + 1 < width) {
                    err_r_curr[x + 1] += (err_r * 7) / 16;
                    err_g_curr[x + 1] += (err_g * 7) / 16;
                    err_b_curr[x + 1] += (err_b * 7) / 16;
                }
                if (x > 0) {
                    err_r_next[x - 1] += (err_r * 3) / 16;
                    err_g_next[x - 1] += (err_g * 3) / 16;
                    err_b_next[x - 1] += (err_b * 3) / 16;
                }
                err_r_next[x] += (err_r * 5) / 16;
                err_g_next[x] += (err_g * 5) / 16;
                err_b_next[x] += (err_b * 5) / 16;
                if (x + 1 < width) {
                    err_r_next[x + 1] += err_r / 16;
                    err_g_next[x + 1] += err_g / 16;
                    err_b_next[x + 1] += err_b / 16;
                }
                
                int byte_idx = x / 2;
                if (x & 1) {
                    bitmap[dest_offset + byte_idx] = (bitmap[dest_offset + byte_idx] & 0xF0) | color;
                } else {
                    bitmap[dest_offset + byte_idx] = (color << 4) | (bitmap[dest_offset + byte_idx] & 0x0F);
                }
            }
            
            int16_t *tmp_r = err_r_curr; err_r_curr = err_r_next; err_r_next = tmp_r;
            int16_t *tmp_g = err_g_curr; err_g_curr = err_g_next; err_g_next = tmp_g;
            int16_t *tmp_b = err_b_curr; err_b_curr = err_b_next; err_b_next = tmp_b;
            for (int x = 0; x < width; x++) {
                err_r_next[x] = err_g_next[x] = err_b_next[x] = 0;
            }
        } else if (info.bpp == 8) {
            for (int x = 0; x < width; x++) {
                uint8_t idx = row[x];
                if (idx >= palette_entries) goto invalid_bitmap;
                
                int16_t r = (int16_t)palette[idx][0] + err_r_curr[x];
                int16_t g = (int16_t)palette[idx][1] + err_g_curr[x];
                int16_t b = (int16_t)palette[idx][2] + err_b_curr[x];
                
                if (r < 0) r = 0; else if (r > 255) r = 255;
                if (g < 0) g = 0; else if (g > 255) g = 255;
                if (b < 0) b = 0; else if (b > 255) b = 255;
                
                uint8_t color = find_closest_color((uint8_t)r, (uint8_t)g, (uint8_t)b);
                colors[(size_t)dest_y * width + x] = ((uint32_t)color << 24) |
                    ((uint32_t)palette[idx][0] << 16) |
                    ((uint32_t)palette[idx][1] << 8) | palette[idx][2];
                
                int16_t err_r = r - (int16_t)gfx_palette[color][0];
                int16_t err_g = g - (int16_t)gfx_palette[color][1];
                int16_t err_b = b - (int16_t)gfx_palette[color][2];
                
                if (x + 1 < width) {
                    err_r_curr[x + 1] += (err_r * 7) / 16;
                    err_g_curr[x + 1] += (err_g * 7) / 16;
                    err_b_curr[x + 1] += (err_b * 7) / 16;
                }
                if (x > 0) {
                    err_r_next[x - 1] += (err_r * 3) / 16;
                    err_g_next[x - 1] += (err_g * 3) / 16;
                    err_b_next[x - 1] += (err_b * 3) / 16;
                }
                err_r_next[x] += (err_r * 5) / 16;
                err_g_next[x] += (err_g * 5) / 16;
                err_b_next[x] += (err_b * 5) / 16;
                if (x + 1 < width) {
                    err_r_next[x + 1] += err_r / 16;
                    err_g_next[x + 1] += err_g / 16;
                    err_b_next[x + 1] += err_b / 16;
                }
                
                int byte_idx = x / 2;
                if (x & 1) {
                    bitmap[dest_offset + byte_idx] = (bitmap[dest_offset + byte_idx] & 0xF0) | color;
                } else {
                    bitmap[dest_offset + byte_idx] = (color << 4) | (bitmap[dest_offset + byte_idx] & 0x0F);
                }
            }
            
            int16_t *tmp_r = err_r_curr; err_r_curr = err_r_next; err_r_next = tmp_r;
            int16_t *tmp_g = err_g_curr; err_g_curr = err_g_next; err_g_next = tmp_g;
            int16_t *tmp_b = err_b_curr; err_b_curr = err_b_next; err_b_next = tmp_b;
            for (int x = 0; x < width; x++) {
                err_r_next[x] = err_g_next[x] = err_b_next[x] = 0;
            }
        } else {
            for (int x = 0; x < out_row_bytes; x++) {
                uint8_t byte_val = row[x];
                /* 4bpp osLET assets already use VGA indexes. Preserve them so
                   index 5 remains the transparent icon color after palette edits. */
                bitmap[dest_offset + x] = byte_val;
            }
        }
    }
    
    if (colors && gfx_bmp_set_colors(bitmap, colors) != 0) goto invalid_bitmap;

    if (err_r_curr) kfree(err_r_curr);
    if (err_g_curr) kfree(err_g_curr);
    if (err_b_curr) kfree(err_b_curr);
    if (err_r_next) kfree(err_r_next);
    if (err_g_next) kfree(err_g_next);
    if (err_b_next) kfree(err_b_next);

    if (palette) kfree(palette);
    kfree(row_buf);
    fat32_close(f);

    *out_width = width;
    *out_height = height;
    return bitmap;

invalid_bitmap:
    if (colors) kfree(colors);
    if (err_r_curr) kfree(err_r_curr);
    if (err_g_curr) kfree(err_g_curr);
    if (err_b_curr) kfree(err_b_curr);
    if (err_r_next) kfree(err_r_next);
    if (err_g_next) kfree(err_g_next);
    if (err_b_next) kfree(err_b_next);
    if (palette) kfree(palette);
    kfree(row_buf);
    gfx_free_bmp(bitmap);
    fat32_close(f);
    return NULL;
}

static int draw_cached_rows(const uint8_t *data, const uint32_t *colors,
                            int width, int dest_x, int dest_y,
                            int src_x, int src_y, int src_w, int src_h,
                            int transparent, int masked) {
    if (width <= 0 || src_w <= 0 || src_h <= 0 ||
        (transparent && (!colors || masked)) ||
        (masked && gfx_colorbuffer) ||
        (gfx_colorbuffer && !colors))
        return 0;

    int left = gfx_clip_enabled ? gfx_clip_x0 : 0;
    int top = gfx_clip_enabled ? gfx_clip_y0 : 0;
    int right = gfx_clip_enabled ? gfx_clip_x1 : GFX_WIDTH;
    int bottom = gfx_clip_enabled ? gfx_clip_y1 : GFX_HEIGHT;
    int64_t x0 = dest_x, y0 = dest_y;
    int64_t x1 = x0 + src_w, y1 = y0 + src_h;
    if (x0 < left) x0 = left;
    if (y0 < top) y0 = top;
    if (x1 > right) x1 = right;
    if (y1 > bottom) y1 = bottom;
    if (x0 >= x1 || y0 >= y1) return 1;

    int draw_x = (int)x0;
    int draw_y = (int)y0;
    int draw_w = (int)(x1 - x0);
    int draw_h = (int)(y1 - y0);
    src_x += (int)(x0 - dest_x);
    src_y += (int)(y0 - dest_y);

    int row_bytes = (width + 1) / 2;
    for (int y = 0; y < draw_h; y++) {
        int screen_y = draw_y + y;
        const uint8_t *row = data + (size_t)(src_y + y) * row_bytes;
        uint8_t *dst = backbuffer + (size_t)screen_y * (GFX_WIDTH / 2);
        int sx = src_x, dx = draw_x, remaining = draw_w;
        if (dx & 1) {
            uint8_t pixel = (sx & 1) ? row[sx / 2] & 15 : row[sx / 2] >> 4;
            dst[dx / 2] = (dst[dx / 2] & 0xF0) | pixel;
            sx++;
            dx++;
            remaining--;
        }
        int pairs = remaining / 2;
        if (!(sx & 1)) {
            memcpy_s(dst + dx / 2, row + sx / 2, (size_t)pairs);
        } else {
            for (int i = 0; i < pairs; i++)
                dst[dx / 2 + i] = (uint8_t)((row[sx / 2 + i] << 4) |
                                            (row[sx / 2 + i + 1] >> 4));
        }
        sx += pairs * 2;
        dx += pairs * 2;
        if (remaining & 1) {
            uint8_t pixel = (sx & 1) ? row[sx / 2] & 15 : row[sx / 2] >> 4;
            dst[dx / 2] = (dst[dx / 2] & 0x0F) | (pixel << 4);
        }
        if (gfx_colorbuffer) {
            memcpy_s(gfx_colorbuffer + (size_t)screen_y * GFX_WIDTH + draw_x,
                     colors + (size_t)(src_y + y) * width + src_x,
                     (size_t)draw_w * sizeof(*colors));
        }
    }
    return 1;
}

void gfx_draw_cached_bmp_ex(uint8_t *cached_data, int width, int height, int dest_x, int dest_y, int transparent) {
    if (!backbuffer || !cached_data) return;
    const uint32_t *colors = gfx_bmp_colors(cached_data);
    int masked = colors && gfx_bmp_has_mask(cached_data);

    int dirty_x0 = dest_x < 0 ? 0 : dest_x;
    int dirty_y0 = dest_y < 0 ? 0 : dest_y;
    int dirty_x1 = dest_x + width - 1;
    int dirty_y1 = dest_y + height - 1;

    if (dirty_x1 >= GFX_WIDTH) dirty_x1 = GFX_WIDTH - 1;
    if (dirty_y1 >= GFX_HEIGHT) dirty_y1 = GFX_HEIGHT - 1;

    int src_row_bytes = (width + 1) / 2;

    if (!draw_cached_rows(cached_data, colors, width, dest_x, dest_y,
                          0, 0, width, height, transparent, masked)) {
        /* Slow path: pixel-by-pixel for transparency or unaligned */
        for (int y = 0; y < height; y++) {
            int screen_y = dest_y + y;
            if (screen_y < 0 || screen_y >= GFX_HEIGHT) continue;

            int src_offset = y * src_row_bytes;

            for (int x = 0; x < width; x++) {
                int byte_idx = x / 2;
                uint8_t pixel = (x & 1) ? (cached_data[src_offset + byte_idx] & 0x0F) : (cached_data[src_offset + byte_idx] >> 4);

                int screen_x = dest_x + x;

                /* Skip transparent pixels (color index 5) only if transparency enabled */
                if (screen_x >= 0 && screen_x < GFX_WIDTH &&
                    (!transparent || (colors && !masked) || pixel != 5)) {
                    if (colors && gfx_colorbuffer)
                        putcolor_raw(screen_x, screen_y, colors[(size_t)y * width + x] & ~GFX_BMP_TRANSPARENT);
                    else
                        putpixel_raw(screen_x, screen_y, pixel);
                }
            }
        }
    }

    /* Mark only the actually drawn region as dirty */
    if (dirty_x1 >= dirty_x0 && dirty_y1 >= dirty_y0) {
        mark_dirty(dirty_x0, dirty_y0, dirty_x1 - dirty_x0 + 1, dirty_y1 - dirty_y0 + 1);
    }
}

void gfx_draw_cached_bmp(uint8_t *cached_data, int width, int height, int dest_x, int dest_y) {
    gfx_draw_cached_bmp_ex(cached_data, width, height, dest_x, dest_y, 1);
}

/* Draw only a sub-rectangle of a cached bitmap. */
void gfx_draw_cached_bmp_region(uint8_t *cached_data, int width, int height, int dest_x, int dest_y,
                                int src_x, int src_y, int src_w, int src_h, int transparent) {
    if (!backbuffer || !cached_data) return;
    const uint32_t *colors = gfx_bmp_colors(cached_data);
    int masked = colors && gfx_bmp_has_mask(cached_data);

    /* Clip source rectangle to bitmap bounds */
    if (src_x < 0) { src_w += src_x; src_x = 0; }
    if (src_y < 0) { src_h += src_y; src_y = 0; }
    if (src_x >= width || src_y >= height) return;
    if (src_x + src_w > width) src_w = width - src_x;
    if (src_y + src_h > height) src_h = height - src_y;
    if (src_w <= 0 || src_h <= 0) return;

    int src_row_bytes = (width + 1) / 2;

    if (!draw_cached_rows(cached_data, colors, width, dest_x, dest_y,
                          src_x, src_y, src_w, src_h, transparent, masked)) {
        for (int y = 0; y < src_h; y++) {
            int screen_y = dest_y + y;
            if (screen_y < 0 || screen_y >= GFX_HEIGHT) continue;

            int src_offset = (src_y + y) * src_row_bytes;

            for (int x = 0; x < src_w; x++) {
                int sx = src_x + x;
                int byte_idx = sx / 2;
                uint8_t pixel = (sx & 1) ? (cached_data[src_offset + byte_idx] & 0x0F) : (cached_data[src_offset + byte_idx] >> 4);

                int screen_x = dest_x + x;

                if (screen_x >= 0 && screen_x < GFX_WIDTH &&
                    (!transparent || (colors && !masked) || pixel != 5)) {
                    if (colors && gfx_colorbuffer)
                        putcolor_raw(screen_x, screen_y,
                                     colors[(size_t)(src_y + y) * width + sx] & ~GFX_BMP_TRANSPARENT);
                    else
                        putpixel_raw(screen_x, screen_y, pixel);
                }
            }
        }
    }

    /* Mark the actually drawn region as dirty (clip to screen) */
    int x0 = dest_x;
    int y0 = dest_y;
    int x1 = dest_x + src_w - 1;
    int y1 = dest_y + src_h - 1;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= GFX_WIDTH) x1 = GFX_WIDTH - 1;
    if (y1 >= GFX_HEIGHT) y1 = GFX_HEIGHT - 1;

    if (x1 >= x0 && y1 >= y0) {
        mark_dirty(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    }
}

int gfx_load_bmp_4bit_ex(const char *path, int dest_x, int dest_y, int transparent) {
    int width, height;
    uint8_t *bitmap = gfx_load_bmp_to_buffer(path, &width, &height);
    if (!bitmap) return -1;

    gfx_draw_cached_bmp_ex(bitmap, width, height, dest_x, dest_y, transparent);
    gfx_free_bmp(bitmap);

    return 0;
}

int gfx_load_bmp_4bit(const char *path, int dest_x, int dest_y) {
    return gfx_load_bmp_4bit_ex(path, dest_x, dest_y, 1);
}
