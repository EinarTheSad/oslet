#include "internal.h"

int text_split_lines(const char *text, char lines[][256], int max_lines) {
    if (!text || !*text || max_lines <= 0) return 0;

    int line_count = 0;
    const char *line_start = text;

    for (const char *p = text; line_count < max_lines; p++) {
        if (*p != '\n' && *p != '\0') continue;

        int len = p - line_start;
        if (len > 255) len = 255;
        for (int i = 0; i < len; i++)
            lines[line_count][i] = line_start[i];
        lines[line_count][len] = '\0';
        line_count++;

        if (*p == '\0') break;
        line_start = p + 1;
    }

    return line_count;
}

int text_measure_height(const char *text, void *font_ptr, int size) {
    bmf_font_t *font = (bmf_font_t*)font_ptr;

    int seq_idx = -1;
    for (int i = 0; i < font->size_count; i++) {
        if (font->sequences[i].point_size == size) {
            seq_idx = i;
            break;
        }
    }
    int font_height = seq_idx >= 0 ? font->sequences[seq_idx].height : size;

    int line_count = 1;
    const char *p = text;
    while (*p) {
        if (*p == '\n') {
            line_count++;
            p++;
        } else {
            p++;
        }
    }

    return font_height + ((line_count - 1) * (font_height + 2)) + 4;
}
