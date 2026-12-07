#include "../../syscall.h"
#include "../../lib/app.h"
#include "../../lib/gix_app.h"
#include "../../lib/fonts.h"
#include "../../lib/display.h"
#include "../../lib/pathdlg.h"
#include "../../lib/stdio.h"
#include "../../lib/string.h"
#include "../../drivers/keyboard.h"
#include "../../win/menu.h"
#include "../../lib/cgif/cgif.h"

OSLET_APP("PaintLET", OSLET_KIND_GIX, "C:/OSLET/ICONS/PAINT.ICO", OSLET_APP_FLAG_NONE);

#define CANVAS 8
#define PRIMARY 10
#define SECONDARY 9
#define SCROLL_X 42
#define SCROLL_Y 43
#define OPTIONS 41
#define OPTIONS_IMAGE 44
#define VIEW_W 320
#define VIEW_H 240
#define HISTORY_LIMIT 10
#define HANDLE_SIZE 5
#define MAX_ZOOM 8
#define SHAPES 3
#define FONT_PATH "C:/OSLET/FONTS/LSANS.BMF"

static const int brush_sizes[] = { 1, 3, 5, 9 };
static const int line_widths[] = { 1, 2, 3, 5 };

enum {
    RECT_SEL = 6, FREE_SEL = 7, ERASER = 14, FILL, PICK, MAGNIFY,
    PENCIL, BRUSH, SPRAY, TEXT, LINE, CURVE, RECT, POLYGON, ELLIPSE, ROUND_RECT
};

enum {
    NEW = 1, OPEN, SAVE, SAVE_AS, EXIT, UNDO, REDO, CUT, COPY, PASTE,
    SELECT_ALL, DESELECT, ROTATE_LEFT, ROTATE_RIGHT, FLIP_H, FLIP_V,
    SCALE, INVERT, CANVAS_SIZE, ABOUT = 21, FONT
};

#define BUTTON(id_, x_, y_, text_) \
    { .id = id_, .type = CTRL_BUTTON, .x = x_, .y = y_, .w = 24, .h = 24, \
      .fg = -1, .bg = -1, .font_size = 12, .text = text_ }
#define LABEL(id_, x_, y_, w_, h_, bg_) \
    { .id = id_, .type = CTRL_LABEL, .x = x_, .y = y_, .w = w_, .h = h_, \
      .fg = -1, .bg = bg_, .font_size = 12, .border = 1 }

static gui_control_t controls[] = {
    LABEL(3, 4, 4, 56, 284, -1),
    { .id = 5, .type = CTRL_LABEL_3D, .x = 64, .y = 4, .w = 416, .h = 284, .fg = -1, .bg = 7 },
    BUTTON(FREE_SEL, 8, 8, "FS"), BUTTON(RECT_SEL, 32, 8, "RS"),
    { .id = CANVAS, .type = CTRL_PICTUREBOX, .x = 68, .y = 8, .w = VIEW_W + 2, .h = VIEW_H + 2,
      .fg = -1, .bg = 15, .border = 1 },
    LABEL(SECONDARY, 28, 300, 24, 24, 15), LABEL(PRIMARY, 12, 292, 24, 24, 0),
    LABEL(11, 64, 300, 16, 16, 0), LABEL(12, 84, 300, 16, 16, 1),
    LABEL(13, 104, 300, 16, 16, 2),
    BUTTON(ERASER, 8, 32, "ER"), BUTTON(FILL, 32, 32, "FI"),
    BUTTON(PICK, 8, 56, "PI"), BUTTON(MAGNIFY, 32, 56, "MG"),
    BUTTON(PENCIL, 8, 80, "PE"), BUTTON(BRUSH, 32, 80, "BR"),
    BUTTON(SPRAY, 8, 104, "SP"), BUTTON(TEXT, 32, 104, "TX"),
    BUTTON(LINE, 8, 128, "LN"), BUTTON(CURVE, 32, 128, "CU"),
    BUTTON(RECT, 8, 152, "RE"), BUTTON(POLYGON, 32, 152, "PO"),
    BUTTON(ELLIPSE, 8, 176, "EL"), BUTTON(ROUND_RECT, 32, 176, "RR"),
    LABEL(28, 124, 300, 16, 16, 3), LABEL(29, 144, 300, 16, 16, 4),
    LABEL(30, 164, 300, 16, 16, 5), LABEL(31, 184, 300, 16, 16, 6),
    LABEL(32, 204, 300, 16, 16, 7), LABEL(33, 224, 300, 16, 16, 8),
    LABEL(34, 244, 300, 16, 16, 9), LABEL(35, 264, 300, 16, 16, 10),
    LABEL(36, 284, 300, 16, 16, 11), LABEL(37, 304, 300, 16, 16, 12),
    LABEL(38, 324, 300, 16, 16, 13), LABEL(39, 344, 300, 16, 16, 14),
    LABEL(40, 364, 300, 16, 16, 15),
    { .id = OPTIONS, .type = CTRL_LABEL_3D, .x = 8, .y = 204, .w = 48, .h = 80,
      .fg = -1, .bg = -1 },
    { .id = OPTIONS_IMAGE, .type = CTRL_PICTUREBOX, .x = 10, .y = 206, .w = 44, .h = 76,
      .fg = -1, .bg = -1 },
    { .id = SCROLL_X, .type = CTRL_SCROLLBAR, .x = 68, .y = 254, .w = 322, .h = 16,
      .fg = -1, .bg = -1, .scrollbar = { .max_length = 1, .checked = 1 } },
    { .id = SCROLL_Y, .type = CTRL_SCROLLBAR, .x = 394, .y = 8, .w = 16, .h = 242,
      .fg = -1, .bg = -1, .scrollbar = { .max_length = 1 } }
};

static const gix_app_menu_item_t file_menu[] = {
    { "New\tCtrl+N", NEW }, { "Open\tCtrl+O", OPEN },
    { "Save\tCtrl+S", SAVE }, { "Save as...", SAVE_AS },
    GIX_MENU_SEPARATOR, { "Canvas size...", CANVAS_SIZE },
    GIX_MENU_SEPARATOR, { "Exit\tCtrl+Q", EXIT }
};
static const gix_app_menu_item_t edit_menu[] = {
    { "Undo\tCtrl+Z", UNDO }, { "Redo\tCtrl+Y", REDO },
    GIX_MENU_SEPARATOR, { "Cut\tCtrl+X", CUT }, { "Copy\tCtrl+C", COPY },
    { "Paste\tCtrl+V", PASTE }, GIX_MENU_SEPARATOR,
    { "Select all\tCtrl+A", SELECT_ALL }, { "Deselect\tEsc", DESELECT },
    GIX_MENU_SEPARATOR, { "Font...", FONT }
};
static const gix_app_menu_item_t transform_menu[] = {
    { "Rotate left", ROTATE_LEFT }, { "Rotate right", ROTATE_RIGHT },
    { "Flip horizontal", FLIP_H }, { "Flip vertical", FLIP_V },
    { "Scale...", SCALE }, { "Invert colours\tCtrl+I", INVERT }
};
static const gix_app_menu_item_t help_menu[] = { { "About", ABOUT } };
static const gix_app_menu_t menus[] = {
    { "File", file_menu, sizeof(file_menu) / sizeof(file_menu[0]) },
    { "Edit", edit_menu, sizeof(edit_menu) / sizeof(edit_menu[0]) },
    { "Transform", transform_menu, sizeof(transform_menu) / sizeof(transform_menu[0]) },
    { "Help", help_menu, sizeof(help_menu) / sizeof(help_menu[0]) }
};

typedef struct {
    uint8_t *pixels;
    int w, h;
} image_t;

typedef struct {
    int x, y;
} point_t;

typedef struct {
    int active, x0, y0, x1, y1;
    uint8_t *mask;
} selection_t;

typedef struct {
    image_t image;
    uint32_t revision;
    selection_t selection;
} history_t;

typedef struct {
    void *form;
    image_t image, pending, poly_base;
    history_t undo[HISTORY_LIMIT], redo[HISTORY_LIMIT];
    selection_t pending_selection;
    int undo_count, redo_count;
    uint8_t *view;
    int view_w, view_h;
    char path[256];
    int tool, colour, background, zoom, ox, oy, brush_size, brush_shape;
    int line_width, fill, text_size;
    char font_path[256];
    uint32_t random;
    int dragging, button, start_x, start_y, last_x, last_y;
    int selecting, selected, moving_selection, sel_x0, sel_y0, sel_x1, sel_y1;
    int curve_stage, poly_active, poly_count, poly_changed;
    int preview_valid, preview_x, preview_y;
    uint8_t *selection;
    point_t *points;
    uint32_t point_count, point_capacity;
    int changed;
    int resizing, resize_x, resize_y, resize_w, resize_h;
    uint32_t revision, saved_revision, next_revision;
    unsigned char last_buttons;
    int menu_open;
} paint_t;

static void *allocate(size_t bytes) {
    return sys_malloc(bytes);
}

static void release_image(image_t *image) {
    if (image->pixels) sys_free(image->pixels);
    image->pixels = NULL;
    image->w = image->h = 0;
}

static void clear_history(history_t *history, int *count) {
    while (*count > 0) {
        history_t *entry = &history[--*count];
        release_image(&entry->image);
        if (entry->selection.mask) sys_free(entry->selection.mask);
        entry->selection.mask = NULL;
    }
}

static void push_history(history_t *history, int *count, image_t image,
                         uint32_t revision, selection_t selection) {
    if (*count == HISTORY_LIMIT) {
        release_image(&history[0].image);
        if (history[0].selection.mask) sys_free(history[0].selection.mask);
        for (int i = 1; i < *count; i++) history[i - 1] = history[i];
        (*count)--;
    }
    history[*count].image = image;
    history[*count].revision = revision;
    history[*count].selection = selection;
    (*count)++;
}

static int new_image(image_t *image, int w, int h, int colour) {
    if (w <= 0 || h <= 0 || (uint32_t)w > 0x7fffffffu / (uint32_t)h)
        return 0;
    uint32_t size = (uint32_t)w * (uint32_t)h;
    uint8_t *pixels = allocate(size);
    if (!pixels) return 0;
    memset(pixels, colour, size);
    image->pixels = pixels;
    image->w = w;
    image->h = h;
    return 1;
}

static int clone_image(image_t *out, const image_t *image) {
    if (!new_image(out, image->w, image->h, 0)) return 0;
    memcpy(out->pixels, image->pixels, (uint32_t)image->w * image->h);
    return 1;
}

static void error(const char *text) {
    sys_win_msgbox(text, "OK", "PaintLET");
}

static void title(paint_t *s) {
    char text[64];
    const char *name = s->path[0] ? strrchr(s->path, '/') : NULL;
    name = name ? name + 1 : (s->path[0] ? s->path : "Untitled");
    snprintf(text, sizeof(text), "%s%s - PaintLET",
             s->revision != s->saved_revision ? "*" : "", name);
    if (sys_win_set_title(s->form, text) != 0) error("Could not update the title.");
}

static void clamp_view(paint_t *s) {
    int visible_w = (s->view_w - HANDLE_SIZE) / s->zoom;
    int visible_h = (s->view_h - HANDLE_SIZE) / s->zoom;
    if (visible_w < 1) visible_w = 1;
    if (visible_h < 1) visible_h = 1;
    int max_x = s->image.w > visible_w ? s->image.w - visible_w : 0;
    int max_y = s->image.h > visible_h ? s->image.h - visible_h : 0;
    if (s->ox < 0) s->ox = 0;
    if (s->oy < 0) s->oy = 0;
    if (s->ox > max_x) s->ox = max_x;
    if (s->oy > max_y) s->oy = max_y;
}

static int selected_at(const paint_t *s, int x, int y) {
    if (!s->selected || x < s->sel_x0 || x > s->sel_x1 ||
        y < s->sel_y0 || y > s->sel_y1) return 0;
    if (!s->selection) return 1;
    int w = s->sel_x1 - s->sel_x0 + 1;
    return s->selection[(uint32_t)(y - s->sel_y0) * w + x - s->sel_x0] != 0;
}

static int scroll_offset(int value, int max, int steps) {
    return (max / steps) * value + ((max % steps) * value) / steps;
}

static int image_coord(int offset, int pos, int zoom, int limit) {
    int step = pos / zoom;
    return step >= limit - offset ? limit - 1 : offset + step;
}

static void sync_scrollbar(paint_t *s, int id, int offset, int max) {
    gui_control_t *bar = sys_win_get_control(s->form, id);
    if (!bar || bar->scrollbar.pressed) return;
    int steps = max > 1000 ? 1000 : max > 0 ? max : 1;
    int low = 0, high = max ? steps : 0;
    while (low < high) {
        int mid = (low + high + 1) / 2;
        if (scroll_offset(mid, max, steps) <= offset) low = mid;
        else high = mid - 1;
    }
    if (bar->scrollbar.max_length != steps || bar->scrollbar.cursor_pos != low) {
        bar->scrollbar.max_length = steps;
        bar->scrollbar.cursor_pos = low;
        sys_win_redraw_control(s->form, id);
    }
}

static void clear_selection(paint_t *s) {
    if (s->selection) sys_free(s->selection);
    if (s->points) sys_free(s->points);
    s->selection = NULL;
    s->points = NULL;
    s->point_count = s->point_capacity = 0;
    s->selected = s->selecting = 0;
}

static int capture_selection(const paint_t *s, selection_t *out) {
    memset(out, 0, sizeof(*out));
    if (!s->selected) return 1;
    out->active = 1;
    out->x0 = s->sel_x0; out->y0 = s->sel_y0;
    out->x1 = s->sel_x1; out->y1 = s->sel_y1;
    if (s->selection) {
        uint32_t count = (uint32_t)(s->sel_x1 - s->sel_x0 + 1) *
                         (uint32_t)(s->sel_y1 - s->sel_y0 + 1);
        out->mask = allocate(count);
        if (!out->mask) return 0;
        memcpy(out->mask, s->selection, count);
    }
    return 1;
}

static void release_selection_snapshot(selection_t *selection) {
    if (selection->mask) sys_free(selection->mask);
    memset(selection, 0, sizeof(*selection));
}

static int layout_view(paint_t *s) {
    gui_form_t *f = s->form;
    int panel_w = f->win.w - 68, panel_h = f->win.h - 84;
    int width = panel_w - 8, height = panel_h - 8;
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (width > disp_width) width = disp_width;
    if (height > disp_height) height = disp_height;
    if (width > 65533) width = 65533;
    if (height > 65533) height = 65533;
    int bar_w = width < 16 ? width : 16;
    int bar_h = height < 16 ? height : 16;
    int show_x = 0, show_y = 0;
    for (int i = 0; i < 2; i++) {
        int w = width - (show_y ? bar_w : 0);
        int h = height - (show_x ? bar_h : 0);
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        if ((int64_t)s->image.w * s->zoom + HANDLE_SIZE > w) show_x = 1;
        if ((int64_t)s->image.h * s->zoom + HANDLE_SIZE > h) show_y = 1;
    }
    int w = width - (show_y ? bar_w : 0), h = height - (show_x ? bar_h : 0);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if ((uint32_t)w > 0x7fffffffu / (uint32_t)h) {
        error("The canvas view is too large.");
        return -1;
    }
    gui_control_t *bx = sys_win_get_control(s->form, SCROLL_X);
    gui_control_t *by = sys_win_get_control(s->form, SCROLL_Y);
    if (!bx || !by) {
        error("Could not find the scrollbars.");
        return -1;
    }
    int changed = w != s->view_w || h != s->view_h ||
                  ((bx->type & 0x80) == 0) != show_x ||
                  ((by->type & 0x80) == 0) != show_y ||
                  bx->x != 68 || bx->y != 10 + height - bar_h ||
                  bx->w != w + 2 || bx->h != bar_h ||
                  by->x != 70 + width - bar_w || by->y != 8 ||
                  by->w != bar_w || by->h != h + 2;
    if (w != s->view_w || h != s->view_h) {
        uint8_t *view = allocate((uint32_t)w * h);
        if (!view) {
            error("Not enough memory to resize the canvas view.");
            return -1;
        }
        sys_free(s->view);
        s->view = view;
        s->view_w = w; s->view_h = h;
        ctrl_set_size(s->form, CANVAS, w + 2, h + 2);
    }
    if (changed) {
        ctrl_set_size(s->form, SCROLL_X, w + 2, bar_h);
        ctrl_set_pos(s->form, SCROLL_X, 68, 10 + height - bar_h);
        ctrl_set_size(s->form, SCROLL_Y, bar_w, h + 2);
        ctrl_set_pos(s->form, SCROLL_Y, 70 + width - bar_w, 8);
        ctrl_set_visible(s->form, SCROLL_X, show_x);
        ctrl_set_visible(s->form, SCROLL_Y, show_y);
    }
    return changed;
}

static int handle_at(const paint_t *s, int w, int h, int x, int y) {
    int64_t right = ((int64_t)w - s->ox) * s->zoom;
    int64_t bottom = ((int64_t)h - s->oy) * s->zoom;
    int mid_x = right <= 0 ? 0 : (right < s->view_w ? (int)right : s->view_w) / 2;
    int mid_y = bottom <= 0 ? 0 : (bottom < s->view_h ? (int)bottom : s->view_h) / 2;
    if (right >= 0 && right + HANDLE_SIZE <= s->view_w &&
        bottom >= 0 && bottom + HANDLE_SIZE <= s->view_h &&
        x >= right && x < right + HANDLE_SIZE &&
        y >= bottom && y < bottom + HANDLE_SIZE) return 3;
    if (right >= 0 && right + HANDLE_SIZE <= s->view_w &&
        x >= right && x < right + HANDLE_SIZE &&
        y >= mid_y - HANDLE_SIZE / 2 && y < mid_y + 3) return 1;
    if (bottom >= 0 && bottom + HANDLE_SIZE <= s->view_h &&
        y >= bottom && y < bottom + HANDLE_SIZE &&
        x >= mid_x - HANDLE_SIZE / 2 && x < mid_x + 3) return 2;
    return 0;
}

static void draw_handle(paint_t *s, int64_t x, int64_t y) {
    for (int dy = 0; dy < HANDLE_SIZE; dy++)
        for (int dx = 0; dx < HANDLE_SIZE; dx++) {
            int64_t px = x + dx, py = y + dy;
            if (px >= 0 && py >= 0 && px < s->view_w && py < s->view_h)
                s->view[(int)py * s->view_w + (int)px] =
                    dx == 0 || dy == 0 || dx == HANDLE_SIZE - 1 || dy == HANDLE_SIZE - 1 ? 0 : 15;
        }
}

static int display(paint_t *s) {
    int layout_changed = layout_view(s);
    if (layout_changed < 0) return 0;
    clamp_view(s);
    int handle_w = s->resizing ? s->resize_w : s->image.w;
    int handle_h = s->resizing ? s->resize_h : s->image.h;
    int64_t right = ((int64_t)handle_w - s->ox) * s->zoom;
    int64_t bottom = ((int64_t)handle_h - s->oy) * s->zoom;
    for (int y = 0; y < s->view_h; y++) {
        int64_t sy = (int64_t)s->oy + y / s->zoom;
        for (int x = 0; x < s->view_w; x++) {
            int64_t sx = (int64_t)s->ox + x / s->zoom;
            s->view[y * s->view_w + x] = sx < s->image.w && sy < s->image.h
                ? s->image.pixels[(uint32_t)sy * s->image.w + sx] : 7;
            if (s->zoom == MAX_ZOOM && sx < s->image.w && sy < s->image.h &&
                (x % s->zoom == 0 || y % s->zoom == 0))
                s->view[y * s->view_w + x] = s->view[y * s->view_w + x] == 7 ? 8 : 7;
            if (sx < s->image.w && sy < s->image.h && selected_at(s, (int)sx, (int)sy) &&
                (!selected_at(s, sx - 1, sy) || !selected_at(s, sx + 1, sy) ||
                 !selected_at(s, sx, sy - 1) || !selected_at(s, sx, sy + 1)))
                s->view[y * s->view_w + x] = ((x + y) / 4) & 1 ? 0 : 15;
            if (s->resizing && ((x == right && y <= bottom) ||
                                (y == bottom && x <= right)))
                s->view[y * s->view_w + x] = 0;
        }
    }
    int mid_x = right <= 0 ? 0 : (right < s->view_w ? (int)right : s->view_w) / 2;
    int mid_y = bottom <= 0 ? 0 : (bottom < s->view_h ? (int)bottom : s->view_h) / 2;
    if (right >= 0 && right + HANDLE_SIZE <= s->view_w)
        draw_handle(s, right, mid_y - HANDLE_SIZE / 2);
    if (bottom >= 0 && bottom + HANDLE_SIZE <= s->view_h)
        draw_handle(s, mid_x - HANDLE_SIZE / 2, bottom);
    if (right >= 0 && right + HANDLE_SIZE <= s->view_w &&
        bottom >= 0 && bottom + HANDLE_SIZE <= s->view_h)
        draw_handle(s, right, bottom);
    sys_picturebox_buffer_t buffer = { s->view, s->view_w, s->view_h };
    int result = sys_ctrl_set_prop(s->form, CANVAS, PROP_BUFFER, (uint32_t)&buffer);
    gui_control_t *canvas = sys_win_get_control(s->form, CANVAS);
    if (result <= 0 || !canvas || !canvas->picturebox.buffer ||
        canvas->picturebox.buffer_w != s->view_w || canvas->picturebox.buffer_h != s->view_h) {
        error("Could not update the canvas.");
        return 0;
    }
    sys_win_redraw_control(s->form, CANVAS);
    int visible_w = (s->view_w - HANDLE_SIZE) / s->zoom;
    int visible_h = (s->view_h - HANDLE_SIZE) / s->zoom;
    if (visible_w < 1) visible_w = 1;
    if (visible_h < 1) visible_h = 1;
    int max_x = s->image.w > visible_w ? s->image.w - visible_w : 0;
    int max_y = s->image.h > visible_h ? s->image.h - visible_h : 0;
    sync_scrollbar(s, SCROLL_X, s->ox, max_x);
    sync_scrollbar(s, SCROLL_Y, s->oy, max_y);
    if (layout_changed) sys_win_draw(s->form);
    return 1;
}

static int begin_edit(paint_t *s) {
    if (!clone_image(&s->pending, &s->image)) {
        if ((!s->undo_count && !s->redo_count) ||
            sys_win_msgbox("Not enough memory. Discard undo and redo history and retry?",
                           "Yes|No", "PaintLET") != 1) {
            error("Not enough memory to edit the image.");
            return 0;
        }
        clear_history(s->undo, &s->undo_count);
        clear_history(s->redo, &s->redo_count);
        if (!clone_image(&s->pending, &s->image)) {
            error("Not enough memory to edit the image.");
            return 0;
        }
    }
    if (!capture_selection(s, &s->pending_selection)) {
        release_image(&s->pending);
        error("Not enough memory to preserve the selection.");
        return 0;
    }
    s->changed = 0;
    return 1;
}

static void finish_edit(paint_t *s) {
    if (s->changed) {
        clear_history(s->redo, &s->redo_count);
        push_history(s->undo, &s->undo_count, s->pending, s->revision, s->pending_selection);
        s->pending.pixels = NULL;
        s->pending.w = s->pending.h = 0;
        memset(&s->pending_selection, 0, sizeof(s->pending_selection));
        s->revision = ++s->next_revision;
        if (!s->revision) {
            s->revision = ++s->next_revision;
            s->saved_revision = 0;
        }
        title(s);
    }
    release_image(&s->pending);
    release_selection_snapshot(&s->pending_selection);
    s->moving_selection = 0;
}

static void put(paint_t *s, int x, int y, int colour) {
    if (x < 0 || y < 0 || x >= s->image.w || y >= s->image.h) return;
    if (s->selected && !selected_at(s, x, y)) return;
    uint8_t *p = &s->image.pixels[(uint32_t)y * s->image.w + x];
    if (*p != colour) {
        *p = (uint8_t)colour;
        s->changed = 1;
    }
}

static int add_point(paint_t *s, int x, int y) {
    if (s->point_count && s->points[s->point_count - 1].x == x &&
        s->points[s->point_count - 1].y == y) return 1;
    if (s->point_count == s->point_capacity) {
        uint32_t capacity = s->point_capacity ? s->point_capacity * 2 : 32;
        if (capacity < s->point_capacity || capacity > 0x7fffffffu / sizeof(point_t)) return 0;
        point_t *points = allocate(capacity * sizeof(point_t));
        if (!points) return 0;
        if (s->points) {
            memcpy(points, s->points, s->point_count * sizeof(point_t));
            sys_free(s->points);
        }
        s->points = points;
        s->point_capacity = capacity;
    }
    s->points[s->point_count++] = (point_t){ x, y };
    return 1;
}

static void mask_line(uint8_t *mask, int w, int x0, int y0, int x1, int y1) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {
        mask[(uint32_t)y0 * w + x0] = 1;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

static int finish_lasso(paint_t *s) {
    if (s->point_count < 3) return 0;
    int w = s->sel_x1 - s->sel_x0 + 1, h = s->sel_y1 - s->sel_y0 + 1;
    uint8_t *mask = allocate((uint32_t)w * h);
    if (!mask) { error("Not enough memory for the selection."); return 0; }
    memset(mask, 0, (uint32_t)w * h);
    for (int y = 0; y < h; y++) {
        int py = s->sel_y0 + y;
        uint8_t *row = mask + (uint32_t)y * w;
        for (uint32_t i = 0, j = s->point_count - 1; i < s->point_count; j = i++) {
            point_t a = s->points[j], b = s->points[i];
            if ((a.y > py) != (b.y > py)) {
                int num = (py - a.y) * (b.x - a.x), den = b.y - a.y;
                int q = num / den, rem = num % den;
                if (rem && ((num < 0) == (den < 0))) q++;
                int edge = a.x - s->sel_x0 + q;
                if (edge > 0) {
                    row[0] ^= 1;
                    if (edge < w) row[edge] ^= 1;
                }
            }
        }
        for (int x = 1; x < w; x++) row[x] ^= row[x - 1];
    }
    for (uint32_t i = 0, j = s->point_count - 1; i < s->point_count; j = i++)
        mask_line(mask, w, s->points[j].x - s->sel_x0, s->points[j].y - s->sel_y0,
                  s->points[i].x - s->sel_x0, s->points[i].y - s->sel_y0);
    s->selection = mask;
    sys_free(s->points);
    s->points = NULL;
    s->point_count = s->point_capacity = 0;
    return 1;
}

static int nearest_colour(const uint8_t palette[16][3], int r, int g, int b);

static int brush_has(int shape, int size, int x, int y) {
    int dx = 2 * x - (size - 1), dy = 2 * y - (size - 1);
    if (shape == 1) return dx * dx + dy * dy <= (size - 1) * (size - 1) + 1;
    if (shape == 2) return dx == -dy;
    return 1;
}

static int pen_shape(const paint_t *s) {
    if (s->tool == BRUSH) return s->brush_shape;
    return s->tool == PENCIL || s->tool == ERASER || s->tool == SPRAY ? 0 : 1;
}

static void stamp(paint_t *s, int x0, int y0, int colour, int size, int pen) {
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            if (!brush_has(pen, size, x, y))
                continue;
            int64_t px = (int64_t)x0 + x - size / 2;
            int64_t py = (int64_t)y0 + y - size / 2;
            if (px < 0 || py < 0 || px >= s->image.w || py >= s->image.h)
                continue;
            if (s->tool == ERASER && s->button == 2 &&
                s->image.pixels[(uint32_t)py * s->image.w + px] != s->colour)
                continue;
            put(s, (int)px, (int)py, colour);
        }
}

static void stroke(paint_t *s, int x0, int y0, int x1, int y1, int colour, int size) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    int pen = pen_shape(s);
    for (;;) {
        stamp(s, x0, y0, colour, size, pen);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        int step_x = e2 >= dy, step_y = e2 <= dx;
        if (step_x) { e += dy; x0 += sx; }
        if (step_y) { e += dx; y0 += sy; }
        /* The "/" pen leaves gaps when it moves along "\"; fill the corner. */
        if (pen == 2 && step_x && step_y && sx == sy)
            stamp(s, x0 - sx, y0, colour, size, pen);
    }
}

static int inside_ellipse(int x, int y, int w, int h) {
    int64_t dx = 2 * x - w, dy = 2 * y - h;
    return dx * dx * h * h + dy * dy * w * w <= (int64_t)w * w * h * h;
}

static int inside_round(int x, int y, int w, int h, int r) {
    if (x < 0 || y < 0 || x > w || y > h) return 0;
    int dx = x < r ? r - x : x > w - r ? x - (w - r) : 0;
    int dy = y < r ? r - y : y > h - r ? y - (h - r) : 0;
    return dx * dx + dy * dy <= r * r;
}

static int inside_shape(int tool, int x, int y, int w, int h, int r) {
    if (tool == ROUND_RECT) return inside_round(x, y, w, h, r);
    if (tool == ELLIPSE) return inside_ellipse(x, y, w, h);
    return x >= 0 && y >= 0 && x <= w && y <= h;
}

static void shape(paint_t *s, int x0, int y0, int x1, int y1, int colour) {
    if (s->tool == LINE) {
        stroke(s, x0, y0, x1, y1, colour, s->line_width);
        return;
    }
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    int w = x1 - x0, h = y1 - y0;
    int r = (w < h ? w : h) / 4;
    int flat = !w || !h;
    if (s->fill && !flat) {
        int inner = s->fill == 2 ? colour : (s->button == 1 ? s->background : s->colour);
        for (int y = 0; y <= h; y++)
            for (int x = 0; x <= w; x++)
                if (inside_shape(s->tool, x, y, w, h, r))
                    put(s, x0 + x, y0 + y, inner);
    }
    if (s->fill == 2 && !flat) return;
    if (s->tool == RECT || flat) {
        stroke(s, x0, y0, x1, y0, colour, s->line_width);
        stroke(s, x0, y1, x1, y1, colour, s->line_width);
        stroke(s, x0, y0, x0, y1, colour, s->line_width);
        stroke(s, x1, y0, x1, y1, colour, s->line_width);
        return;
    }
    for (int y = 0; y <= h; y++)
        for (int x = 0; x <= w; x++)
            if (inside_shape(s->tool, x, y, w, h, r) &&
                (!inside_shape(s->tool, x - 1, y, w, h, r) ||
                 !inside_shape(s->tool, x + 1, y, w, h, r) ||
                 !inside_shape(s->tool, x, y - 1, w, h, r) ||
                 !inside_shape(s->tool, x, y + 1, w, h, r)))
                stroke(s, x0 + x, y0 + y, x0 + x, y0 + y, colour, s->line_width);
}

static void spray(paint_t *s, int x, int y, int colour) {
    int radius = s->brush_size;
    for (int i = 0; i < 24; i++) {
        s->random = s->random * 1664525u + 1013904223u;
        int dx = (int)((s->random >> 16) % (uint32_t)(radius * 2 + 1)) - radius;
        s->random = s->random * 1664525u + 1013904223u;
        int dy = (int)((s->random >> 16) % (uint32_t)(radius * 2 + 1)) - radius;
        int64_t px = (int64_t)x + dx, py = (int64_t)y + dy;
        if (dx * dx + dy * dy <= radius * radius &&
            px >= 0 && py >= 0 && px < s->image.w && py < s->image.h)
            put(s, (int)px, (int)py, colour);
    }
}

static void preview_shape(paint_t *s, int x, int y) {
    memcpy(s->image.pixels, s->pending.pixels, (uint32_t)s->image.w * s->image.h);
    s->changed = 0;
    int colour = s->button == 1 ? s->colour : s->background;
    if (s->tool == CURVE) stroke(s, s->start_x, s->start_y, x, y, colour, s->line_width);
    else shape(s, s->start_x, s->start_y, x, y, colour);
}

static void preview_curve(paint_t *s, int cx, int cy) {
    memcpy(s->image.pixels, s->pending.pixels, (uint32_t)s->image.w * s->image.h);
    s->changed = 0;
    int colour = s->button == 1 ? s->colour : s->background;
    int px = s->start_x, py = s->start_y;
    for (int t = 1; t <= 128; t++) {
        int u = 128 - t;
        int x = (int)(((int64_t)u * u * s->start_x + (int64_t)2 * u * t * cx +
                       (int64_t)t * t * s->last_x + 8192) >> 14);
        int y = (int)(((int64_t)u * u * s->start_y + (int64_t)2 * u * t * cy +
                       (int64_t)t * t * s->last_y + 8192) >> 14);
        stroke(s, px, py, x, y, colour, s->line_width);
        px = x; py = y;
    }
}

static void preview_polygon(paint_t *s, int x, int y) {
    memcpy(s->image.pixels, s->poly_base.pixels, (uint32_t)s->image.w * s->image.h);
    s->changed = s->poly_changed;
    stroke(s, s->last_x, s->last_y, x, y,
           s->button == 1 ? s->colour : s->background, s->line_width);
}

static int snapshot_selected(const selection_t *selection, int x, int y) {
    if (!selection->mask) return 1;
    int w = selection->x1 - selection->x0 + 1;
    return selection->mask[(uint32_t)y * w + x] != 0;
}

static void preview_move(paint_t *s, int x, int y) {
    selection_t *original = &s->pending_selection;
    int dx = x - s->start_x, dy = y - s->start_y;
    if (dx < -original->x0) dx = -original->x0;
    if (dy < -original->y0) dy = -original->y0;
    if (dx > s->image.w - 1 - original->x1) dx = s->image.w - 1 - original->x1;
    if (dy > s->image.h - 1 - original->y1) dy = s->image.h - 1 - original->y1;
    int w = original->x1 - original->x0 + 1, h = original->y1 - original->y0 + 1;
    uint32_t count = (uint32_t)s->image.w * s->image.h;
    memcpy(s->image.pixels, s->pending.pixels, count);
    if (dx || dy) {
        for (int sy = 0; sy < h; sy++)
            for (int sx = 0; sx < w; sx++)
                if (snapshot_selected(original, sx, sy))
                    s->image.pixels[(uint32_t)(original->y0 + sy) * s->image.w + original->x0 + sx] = s->background;
        for (int sy = 0; sy < h; sy++)
            for (int sx = 0; sx < w; sx++)
                if (snapshot_selected(original, sx, sy))
                    s->image.pixels[(uint32_t)(original->y0 + sy + dy) * s->image.w + original->x0 + sx + dx] =
                        s->pending.pixels[(uint32_t)(original->y0 + sy) * s->image.w + original->x0 + sx];
    }
    s->sel_x0 = original->x0 + dx; s->sel_x1 = original->x1 + dx;
    s->sel_y0 = original->y0 + dy; s->sel_y1 = original->y1 + dy;
    s->changed = dx != 0 || dy != 0;
}

static void cancel_pending(paint_t *s) {
    if (s->pending.pixels) {
        memcpy(s->image.pixels, s->pending.pixels, (uint32_t)s->image.w * s->image.h);
        release_image(&s->pending);
    }
    release_image(&s->poly_base);
    if (s->moving_selection) {
        clear_selection(s);
        s->selected = s->pending_selection.active;
        s->sel_x0 = s->pending_selection.x0; s->sel_y0 = s->pending_selection.y0;
        s->sel_x1 = s->pending_selection.x1; s->sel_y1 = s->pending_selection.y1;
        s->selection = s->pending_selection.mask;
        s->pending_selection.mask = NULL;
        s->moving_selection = 0;
    }
    release_selection_snapshot(&s->pending_selection);
    s->dragging = s->curve_stage = s->poly_active = 0;
    s->preview_valid = 0;
    s->changed = 0;
    display(s);
}

static void transform_selection(paint_t *s, int action, const int mapping[16]) {
    int w = s->sel_x1 - s->sel_x0 + 1, h = s->sel_y1 - s->sel_y0 + 1;
    int rotated = action == ROTATE_LEFT || action == ROTATE_RIGHT;
    int nw = rotated ? h : w, nh = rotated ? w : h;
    if (nw > s->image.w - s->sel_x0 || nh > s->image.h - s->sel_y0) {
        error("The transformed selection does not fit on the canvas.");
        return;
    }
    if (action == INVERT) {
        if (!begin_edit(s)) return;
        for (int y = s->sel_y0; y <= s->sel_y1; y++)
            for (int x = s->sel_x0; x <= s->sel_x1; x++)
                if (selected_at(s, x, y)) {
                    uint8_t c = s->image.pixels[(uint32_t)y * s->image.w + x];
                    put(s, x, y, mapping[c & 15]);
                }
        finish_edit(s);
        display(s);
        return;
    }
    uint8_t *mask = allocate((uint32_t)nw * nh);
    if (!mask) { error("Not enough memory to transform the selection."); return; }
    memset(mask, 0, (uint32_t)nw * nh);
    if (!begin_edit(s)) { sys_free(mask); return; }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (selected_at(s, s->sel_x0 + x, s->sel_y0 + y))
                s->image.pixels[(uint32_t)(s->sel_y0 + y) * s->image.w + s->sel_x0 + x] = s->background;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (!selected_at(s, s->sel_x0 + x, s->sel_y0 + y)) continue;
            int dx = x, dy = y;
            if (action == ROTATE_LEFT) { dx = y; dy = w - 1 - x; }
            else if (action == ROTATE_RIGHT) { dx = h - 1 - y; dy = x; }
            else if (action == FLIP_H) dx = w - 1 - x;
            else if (action == FLIP_V) dy = h - 1 - y;
            mask[(uint32_t)dy * nw + dx] = 1;
            s->image.pixels[(uint32_t)(s->sel_y0 + dy) * s->image.w + s->sel_x0 + dx] =
                s->pending.pixels[(uint32_t)(s->sel_y0 + y) * s->image.w + s->sel_x0 + x];
        }
    if (s->selection) sys_free(s->selection);
    s->selection = mask;
    s->sel_x1 = s->sel_x0 + nw - 1;
    s->sel_y1 = s->sel_y0 + nh - 1;
    s->changed = 0;
    for (uint32_t i = 0, count = (uint32_t)s->image.w * s->image.h; i < count; i++)
        if (s->image.pixels[i] != s->pending.pixels[i]) { s->changed = 1; break; }
    finish_edit(s);
    display(s);
}

static void transform(paint_t *s, int action) {
    uint8_t palette[16][3];
    int mapping[16] = {0};
    if (action == INVERT) {
        if (sys_gfx_get_palette_data(palette) != 0) {
            error("Could not read the colour palette.");
            return;
        }
        for (int i = 0; i < 16; i++)
            mapping[i] = nearest_colour(palette, 255 - palette[i][0],
                                        255 - palette[i][1], 255 - palette[i][2]);
    }
    if (s->selected) {
        transform_selection(s, action, mapping);
        return;
    }
    image_t rotated = {0};
    if (action == ROTATE_LEFT || action == ROTATE_RIGHT) {
        if (!new_image(&rotated, s->image.h, s->image.w, s->background)) {
            error("Not enough memory to rotate the image.");
            return;
        }
    }
    if (!begin_edit(s)) {
        release_image(&rotated);
        return;
    }
    int w = s->image.w, h = s->image.h;
    if (rotated.pixels) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int dx = action == ROTATE_LEFT ? y : h - 1 - y;
                int dy = action == ROTATE_LEFT ? w - 1 - x : x;
                rotated.pixels[(uint32_t)dy * h + dx] = s->image.pixels[(uint32_t)y * w + x];
            }
        release_image(&s->image);
        s->image = rotated;
        s->changed = 1;
    } else if (action == INVERT) {
        for (uint32_t i = 0; i < (uint32_t)w * h; i++) {
            int colour = mapping[s->image.pixels[i] & 15];
            if (s->image.pixels[i] != colour) {
                s->image.pixels[i] = (uint8_t)colour;
                s->changed = 1;
            }
        }
    } else {
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int dx = action == FLIP_H ? w - 1 - x : x;
                int dy = action == FLIP_V ? h - 1 - y : y;
                uint32_t a = (uint32_t)y * w + x, b = (uint32_t)dy * w + dx;
                if (a < b && s->image.pixels[a] != s->image.pixels[b]) {
                    uint8_t tmp = s->image.pixels[a];
                    s->image.pixels[a] = s->image.pixels[b];
                    s->image.pixels[b] = tmp;
                    s->changed = 1;
                }
            }
        }
    }
    finish_edit(s);
    clear_selection(s);
    display(s);
}

static int fill(paint_t *s, int x, int y, int colour) {
    uint32_t count = (uint32_t)s->image.w * s->image.h;
    uint32_t start = (uint32_t)y * s->image.w + x;
    int original = s->image.pixels[start];
    if (original == colour || (s->selected && !selected_at(s, x, y))) return 1;
    if (count > 0x7fffffffu / sizeof(uint32_t)) {
        error("The image is too large to fill.");
        return 0;
    }
    uint32_t *queue = allocate(count * sizeof(*queue));
    if (!queue) {
        error("Not enough memory to fill the image.");
        return 0;
    }
    uint32_t head = 0, tail = 0;
    queue[tail++] = start;
    s->image.pixels[start] = (uint8_t)colour;
    while (head < tail) {
        uint32_t pos = queue[head++];
        uint32_t col = pos % (uint32_t)s->image.w;
        uint32_t neighbours[4] = { pos - 1, pos + 1, pos - s->image.w, pos + s->image.w };
        int valid[4] = { col > 0, col + 1 < (uint32_t)s->image.w,
                         pos >= (uint32_t)s->image.w, pos + s->image.w < count };
        for (int i = 0; i < 4; i++) {
            uint32_t n = neighbours[i];
            if (valid[i] && s->image.pixels[n] == original &&
                (!s->selected || selected_at(s, n % (uint32_t)s->image.w,
                                             n / (uint32_t)s->image.w))) {
                s->image.pixels[n] = (uint8_t)colour;
                queue[tail++] = n;
            }
        }
    }
    sys_free(queue);
    s->changed = 1;
    return 1;
}

static int read_exact(int fd, void *data, uint32_t size) {
    return sys_read(fd, data, size) == (int)size;
}

static int write_exact(int fd, const void *data, uint32_t size) {
    return sys_write_file(fd, data, size) == (int)size;
}

/* TODO: custom 16-colour palettes, the osLET 256-colour palette, 24-bit and JPEG. */
typedef struct __attribute__((packed)) {
    uint16_t type;
    uint32_t size;
    uint16_t reserved1, reserved2;
    uint32_t offset;
} bmp_header_t;

typedef struct __attribute__((packed)) {
    uint32_t size;
    int32_t width, height;
    uint16_t planes, bpp;
    uint32_t compression, image_size;
    int32_t xppm, yppm;
    uint32_t colours, important;
} bmp_info_t;

static int seek_file(int fd, uint32_t offset) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_FILE_SEEK), "b"(fd), "c"(offset) : "memory");
    return result;
}

static int nearest_colour(const uint8_t palette[16][3], int r, int g, int b) {
    int best = 0, distance = 0x7fffffff;
    for (int i = 0; i < 16; i++) {
        int dr = r - palette[i][0], dg = g - palette[i][1], db = b - palette[i][2];
        int d = dr * dr + dg * dg + db * db;
        if (d < distance) { best = i; distance = d; }
    }
    return best;
}

static int load_bmp(const char *path, image_t *image) {
    int fd = sys_open(path, "r");
    if (fd < 0) return 0;
    int ok = 0;
    bmp_header_t header;
    bmp_info_t info;
    uint8_t colours[256][4], palette[16][3];
    uint8_t *row = NULL;
    if (!read_exact(fd, &header, sizeof(header)) || !read_exact(fd, &info, sizeof(info)) ||
        header.type != 0x4d42 || info.size < sizeof(info) || info.planes != 1 ||
        info.compression != 0 || (info.bpp != 4 && info.bpp != 8 && info.bpp != 24) ||
        info.width <= 0 || info.height == 0 || info.height == (int32_t)0x80000000u ||
        info.size > 0xffffffffu - sizeof(header) ||
        header.offset < sizeof(header) + info.size) goto done;
    int h = info.height < 0 ? -info.height : info.height;
    if ((uint32_t)info.width > (0x7fffffffu - 31) / info.bpp) goto done;
    uint32_t row_size = (((uint32_t)info.width * info.bpp + 31) / 32) * 4;
    if (sys_gfx_get_palette_data(palette) != 0) goto done;
    uint32_t palette_count = 0;
    if (info.bpp <= 8) {
        uint32_t n = info.colours ? info.colours : (1u << info.bpp);
        uint32_t palette_offset = sizeof(header) + info.size;
        if (n > (1u << info.bpp) || n * 4 > header.offset - palette_offset ||
            seek_file(fd, palette_offset) != 0 || !read_exact(fd, colours, n * 4)) goto done;
        palette_count = n;
        memset(&colours[n], 0, (256 - n) * 4);
    }
    if (seek_file(fd, header.offset) != 0 || !new_image(image, info.width, h, 0)) goto done;
    row = allocate(row_size);
    if (!row) goto done;
    for (int y = 0; y < h; y++) {
        if (!read_exact(fd, row, row_size)) goto done;
        int dy = info.height > 0 ? h - 1 - y : y;
        for (int x = 0; x < info.width; x++) {
            int r, g, b;
            if (info.bpp == 24) {
                b = row[x * 3]; g = row[x * 3 + 1]; r = row[x * 3 + 2];
            } else {
                int idx = info.bpp == 8 ? row[x] : (x & 1 ? row[x / 2] & 15 : row[x / 2] >> 4);
                if ((uint32_t)idx >= palette_count) goto done;
                b = colours[idx][0]; g = colours[idx][1]; r = colours[idx][2];
            }
            image->pixels[(uint32_t)dy * info.width + x] = (uint8_t)nearest_colour(palette, r, g, b);
        }
    }
    ok = 1;
done:
    if (row) sys_free(row);
    if (sys_close(fd) != 0) ok = 0;
    if (!ok) release_image(image);
    return ok;
}

/* Only static GIFs can be edited; animated ones set *animated. */
static int load_gif(const char *path, image_t *image, int *animated) {
    sys_gif_info_t *info = allocate(sizeof(*info));
    int ok = 0;
    if (!info) return 0;
    if (sys_gfx_gif_info(path, info) == 0) {
        if (info->frames > 1) *animated = 1;
        else if (new_image(image, info->width, info->height, 0)) {
            ok = sys_gfx_gif_pixels(path, image->pixels, (uint32_t)info->width * info->height) == 0;
            if (!ok) release_image(image);
        }
        sys_gfx_gif_info("", info);
    }
    sys_free(info);
    return ok;
}

static int save_bmp(const char *path, const image_t *image) {
    uint8_t palette[16][3];
    if (sys_gfx_get_palette_data(palette) != 0) return 0;
    uint32_t row_size = (((uint32_t)image->w + 1) / 2 + 3) & ~3u;
    if (row_size > (0xffffffffu - 118) / (uint32_t)image->h) return 0;
    uint8_t *row = allocate(row_size);
    if (!row) return 0;
    int fd = sys_open(path, "w");
    if (fd < 0) { sys_free(row); return 0; }
    bmp_header_t header = { 0x4d42, 118 + row_size * image->h, 0, 0, 118 };
    bmp_info_t info = { 40, image->w, image->h, 1, 4, 0, row_size * image->h, 0, 0, 16, 16 };
    int ok = write_exact(fd, &header, sizeof(header)) && write_exact(fd, &info, sizeof(info));
    for (int i = 0; ok && i < 16; i++) {
        uint8_t entry[4] = { palette[i][2], palette[i][1], palette[i][0], 0 };
        ok = write_exact(fd, entry, sizeof(entry));
    }
    for (int y = image->h - 1; ok && y >= 0; y--) {
        memset(row, 0, row_size);
        for (int x = 0; x < image->w; x++) {
            uint8_t colour = image->pixels[(uint32_t)y * image->w + x] & 15;
            if (x & 1) row[x / 2] |= colour;
            else row[x / 2] = colour << 4;
        }
        ok = write_exact(fd, row, row_size);
    }
    if (sys_close(fd) != 0) ok = 0;
    sys_free(row);
    return ok;
}

static int write_gif(void *fd, const uint8_t *data, const size_t size) {
    return write_exact((int)(intptr_t)fd, data, size) ? 0 : -1;
}

static int save_gif(const char *path, const image_t *image) {
    uint8_t palette[16][3];
    if (image->w > 0xffff || image->h > 0xffff || sys_gfx_get_palette_data(palette) != 0) return 0;
    uint32_t count = (uint32_t)image->w * image->h;
    uint8_t *indices = image->pixels;
    int high = 0;
    for (uint32_t i = 0; i < count && !high; i++) high = image->pixels[i] > 15;
    if (high) {
        indices = allocate(count);
        if (!indices) return 0;
        for (uint32_t i = 0; i < count; i++) indices[i] = image->pixels[i] & 15;
    }
    int fd = sys_open(path, "w");
    if (fd < 0) { if (high) sys_free(indices); return 0; }
    CGIF_Config config = {0};
    config.pGlobalPalette = &palette[0][0];
    config.numGlobalPaletteEntries = 16;
    config.width = image->w;
    config.height = image->h;
    config.pWriteFn = write_gif;
    config.pContext = (void *)(intptr_t)fd;
    CGIF *gif = cgif_newgif(&config);
    int ok = gif != NULL;
    if (ok) {
        CGIF_FrameConfig frame = {0};
        frame.pImageData = indices;
        ok = cgif_addframe(gif, &frame) == CGIF_OK;
        if (cgif_close(gif) != CGIF_OK) ok = 0;
    }
    if (sys_close(fd) != 0) ok = 0;
    if (high) sys_free(indices);
    return ok;
}

static int save(paint_t *s, int save_as) {
    char path[256];
    int choose_path = save_as || !s->path[0];
    if (!save_as && s->path[0]) {
        strncpy(path, s->path, sizeof(path) - 1);
        path[sizeof(path) - 1] = '\0';
    } else {
        if (!gui_show_path_dialog_filtered("Save As", s->path[0] ? s->path : "C:/UNTITLED.BMP",
                                           "*.bmp;*.ico;*.gif", path, sizeof(path))) return 0;
    }
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    if (!strrchr(name, '.')) {
        if (strlen(path) + 4 >= sizeof(path)) {
            error("The file name is too long.");
            return 0;
        }
        strcat(path, ".BMP");
    } else if (!str_ends_with_icase(path, ".bmp") && !str_ends_with_icase(path, ".ico") &&
               !str_ends_with_icase(path, ".gif")) {
        error("Use a .BMP, .ICO or .GIF file name.");
        return 0;
    }
    if (choose_path) {
        int fd = sys_open(path, "r");
        if (fd >= 0) {
            if (sys_close(fd) != 0) { error("Could not check the destination file."); return 0; }
            if (sys_win_msgbox("Replace the existing file?", "Yes|No", "Save As") != 1) return 0;
        }
    }
    if (!(str_ends_with_icase(path, ".gif") ? save_gif(path, &s->image)
                                            : save_bmp(path, &s->image))) {
        error("Could not save the complete image. The destination may be incomplete.");
        return 0;
    }
    strncpy(s->path, path, sizeof(s->path) - 1);
    s->path[sizeof(s->path) - 1] = '\0';
    s->saved_revision = s->revision;
    title(s);
    return 1;
}

static int confirm_discard(paint_t *s) {
    if (s->revision == s->saved_revision) return 1;
    int choice = sys_win_msgbox("Save changes before continuing?", "Yes|No|Cancel", "PaintLET");
    if (choice == 1) return save(s, 0);
    return choice == 2;
}

static void replace_image(paint_t *s, image_t image) {
    release_image(&s->image);
    clear_history(s->undo, &s->undo_count);
    clear_history(s->redo, &s->redo_count);
    s->image = image;
    clear_selection(s);
    s->revision = s->saved_revision = s->next_revision = 0;
    s->ox = s->oy = 0;
    s->zoom = 1;
    title(s);
    display(s);
}

static void history(paint_t *s, int redo) {
    history_t *from = redo ? s->redo : s->undo;
    history_t *to = redo ? s->undo : s->redo;
    int *from_count = redo ? &s->redo_count : &s->undo_count;
    int *to_count = redo ? &s->undo_count : &s->redo_count;
    if (!*from_count) return;
    selection_t selection;
    if (!capture_selection(s, &selection)) {
        error("Not enough memory to restore the edit.");
        return;
    }
    push_history(to, to_count, s->image, s->revision, selection);
    history_t entry = from[--*from_count];
    s->image = entry.image;
    clear_selection(s);
    s->selected = entry.selection.active;
    s->sel_x0 = entry.selection.x0; s->sel_y0 = entry.selection.y0;
    s->sel_x1 = entry.selection.x1; s->sel_y1 = entry.selection.y1;
    s->selection = entry.selection.mask;
    s->revision = entry.revision;
    title(s);
    display(s);
}

static int copy_selection(paint_t *s) {
    if (!s->selected) {
        error("Select part of the image first.");
        return 0;
    }
    int w = s->sel_x1 - s->sel_x0 + 1;
    int h = s->sel_y1 - s->sel_y0 + 1;
    uint32_t count = (uint32_t)w * h;
    uint8_t *pixels = allocate(count), *mask = allocate(count);
    if (!pixels || !mask) {
        if (pixels) sys_free(pixels);
        if (mask) sys_free(mask);
        error("Not enough memory to copy the selection.");
        return 0;
    }
    for (int y = 0; y < h; y++)
        memcpy(pixels + (uint32_t)y * w,
               s->image.pixels + (uint32_t)(s->sel_y0 + y) * s->image.w + s->sel_x0, w);
    if (s->selection) memcpy(mask, s->selection, count);
    else memset(mask, 1, count);
    sys_image_clipboard_t clip = { .width = w, .height = h, .capacity = count,
                                    .pixels = pixels, .mask = mask };
    int ok = sys_gfx_get_palette_data(clip.palette) == 0 &&
             sys_image_clipboard_set(&clip) == 0;
    sys_free(pixels);
    sys_free(mask);
    if (!ok) error("Could not copy the selection to the clipboard.");
    return ok;
}

static void paste_selection(paint_t *s) {
    sys_image_clipboard_t clip = {0};
    uint8_t palette[16][3];
    uint8_t *selection = NULL;
    if (sys_image_clipboard_info(&clip) != 0) {
        error("The image clipboard is empty.");
        return;
    }
    uint32_t count = clip.capacity;
    clip.pixels = allocate(count);
    clip.mask = allocate(count);
    if (!clip.pixels || !clip.mask) {
        error("Not enough memory to paste the image.");
        goto done;
    }
    if (sys_image_clipboard_get(&clip) != 0 || sys_gfx_get_palette_data(palette) != 0) {
        error("Could not read the image clipboard.");
        goto done;
    }
    if ((clip.width > (uint32_t)(s->image.w - s->ox) ||
         clip.height > (uint32_t)(s->image.h - s->oy)) &&
        sys_win_msgbox("The image extends beyond the canvas. Paste the visible part?",
                       "Yes|No", "Paste") != 1) goto done;
    uint32_t w = clip.width;
    uint32_t h = clip.height;
    if (w > (uint32_t)(s->image.w - s->ox)) w = s->image.w - s->ox;
    if (h > (uint32_t)(s->image.h - s->oy)) h = s->image.h - s->oy;
    if (w != clip.width || h != clip.height) {
        selection = allocate(w * h);
        if (!selection) { error("Not enough memory to select the pasted image."); goto done; }
        for (uint32_t y = 0; y < h; y++)
            memcpy(selection + y * w, clip.mask + y * clip.width, w);
    }
    if (!begin_edit(s)) goto done;
    clear_selection(s);
    int map[16];
    for (int i = 0; i < 16; i++)
        map[i] = nearest_colour(palette, clip.palette[i][0], clip.palette[i][1], clip.palette[i][2]);
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint32_t index = y * clip.width + x;
            if (clip.mask[index])
                put(s, s->ox + x, s->oy + y, map[clip.pixels[index]]);
        }
    if (!selection) { selection = clip.mask; clip.mask = NULL; }
    s->selected = 1;
    s->selection = selection;
    selection = NULL;
    s->sel_x0 = s->ox; s->sel_y0 = s->oy;
    s->sel_x1 = s->ox + w - 1; s->sel_y1 = s->oy + h - 1;
    finish_edit(s);
    display(s);
done:
    if (selection) sys_free(selection);
    if (clip.pixels) sys_free(clip.pixels);
    if (clip.mask) sys_free(clip.mask);
}

static int parse_dimension(const char *text, int *out) {
    uint32_t value = 0;
    if (!text || !*text) return 0;
    while (*text) {
        if (*text < '0' || *text > '9' || value > (0x7fffffffu - (*text - '0')) / 10)
            return 0;
        value = value * 10 + (*text++ - '0');
    }
    if (!value) return 0;
    *out = (int)value;
    return 1;
}

static int dimension_dialog(paint_t *s, const char *caption, int *width, int *height) {
    gui_form_t *parent = s->form;
    gui_control_t fields[] = {
        { .id = 1, .type = CTRL_LABEL, .x = 10, .y = 12, .w = 70, .h = 20, .fg = -1, .bg = -1, .text = "Width:" },
        { .id = 2, .type = CTRL_LABEL, .x = 10, .y = 40, .w = 70, .h = 20, .fg = -1, .bg = -1, .text = "Height:" },
        { .id = 3, .type = CTRL_TEXTBOX, .x = 70, .y = 10, .w = 120, .h = 22, .fg = -1, .bg = -1, .border = 1, .textbox = { .max_length = 10 } },
        { .id = 4, .type = CTRL_TEXTBOX, .x = 70, .y = 38, .w = 120, .h = 22, .fg = -1, .bg = -1, .border = 1, .textbox = { .max_length = 10 } },
        { .id = 5, .type = CTRL_BUTTON, .x = 30, .y = 72, .w = 65, .h = 22, .fg = -1, .bg = -1, .text = "OK" },
        { .id = 6, .type = CTRL_BUTTON, .x = 105, .y = 72, .w = 65, .h = 22, .fg = -1, .bg = -1, .text = "Cancel" }
    };
    gix_app_window_desc_t desc = {
        .title = caption, .x = parent->win.x + 30, .y = parent->win.y + 30,
        .w = 200, .h = 127, .controls = fields,
        .control_count = sizeof(fields) / sizeof(fields[0])
    };
    void *dlg = gix_app_create_window(&desc);
    if (!dlg) { error("Could not open the size dialogue."); return 0; }
    char text[16];
    snprintf(text, sizeof(text), "%d", *width);
    ctrl_set_text(dlg, 3, text);
    snprintf(text, sizeof(text), "%d", *height);
    ctrl_set_text(dlg, 4, text);
    sys_win_draw(dlg);
    sys_win_redraw_all();
    int ok = 0;
    for (;;) {
        sys_win_event_t event;
        if (sys_win_pump_events(dlg, &event) != 0) {
            error("Could not read the size dialogue.");
            break;
        }
        if (event.type == SYS_WIN_EVENT_CLOSE ||
            (event.type == SYS_WIN_EVENT_CONTROL && event.id == 6)) break;
        if (event.type == SYS_WIN_EVENT_CONTROL && event.id == 5) {
            int w, h;
            if (!parse_dimension(ctrl_get_text(dlg, 3), &w) ||
                !parse_dimension(ctrl_get_text(dlg, 4), &h) ||
                (uint32_t)w > 0x7fffffffu / (uint32_t)h) {
                sys_win_msgbox("Enter valid positive dimensions.", "OK", caption);
            } else {
                *width = w;
                *height = h;
                ok = 1;
                break;
            }
        }
        if (event.type == SYS_WIN_EVENT_REDRAW || event.type == SYS_WIN_EVENT_WINDOW_CHANGED) {
            sys_win_draw(dlg);
            sys_win_redraw_all();
        }
        sys_sleep(10);
    }
    gix_app_destroy_window(dlg);
    sys_win_force_full_redraw();
    return ok;
}

static void scale_selection(paint_t *s) {
    int old_w = s->sel_x1 - s->sel_x0 + 1, old_h = s->sel_y1 - s->sel_y0 + 1;
    int w = old_w, h = old_h;
    if (!dimension_dialog(s, "Scale", &w, &h)) return;
    if (w == old_w && h == old_h) return;
    if (w > s->image.w - s->sel_x0 || h > s->image.h - s->sel_y0) {
        error("The scaled selection does not fit on the canvas.");
        return;
    }
    uint8_t *mask = allocate((uint32_t)w * h);
    if (!mask) { error("Not enough memory to scale the selection."); return; }
    if (!begin_edit(s)) { sys_free(mask); return; }
    for (int y = s->sel_y0; y <= s->sel_y1; y++)
        for (int x = s->sel_x0; x <= s->sel_x1; x++)
            if (selected_at(s, x, y))
                s->image.pixels[(uint32_t)y * s->image.w + x] = s->background;
    uint32_t sy = 0, ey = 0;
    uint32_t ystep = (uint32_t)old_h / h, yr = (uint32_t)old_h % h;
    uint32_t xstep = (uint32_t)old_w / w, xr = (uint32_t)old_w % w;
    for (int y = 0; y < h; y++) {
        uint32_t sx = 0, ex = 0;
        for (int x = 0; x < w; x++) {
            int source_x = s->sel_x0 + sx, source_y = s->sel_y0 + sy;
            int selected = selected_at(s, source_x, source_y);
            mask[(uint32_t)y * w + x] = (uint8_t)selected;
            if (selected)
                s->image.pixels[(uint32_t)(s->sel_y0 + y) * s->image.w + s->sel_x0 + x] =
                    s->pending.pixels[(uint32_t)source_y * s->image.w + source_x];
            sx += xstep; ex += xr;
            if (ex >= (uint32_t)w) { sx++; ex -= w; }
        }
        sy += ystep; ey += yr;
        if (ey >= (uint32_t)h) { sy++; ey -= h; }
    }
    if (s->selection) sys_free(s->selection);
    s->selection = mask;
    s->sel_x1 = s->sel_x0 + w - 1;
    s->sel_y1 = s->sel_y0 + h - 1;
    s->changed = 0;
    for (uint32_t i = 0, count = (uint32_t)s->image.w * s->image.h; i < count; i++)
        if (s->image.pixels[i] != s->pending.pixels[i]) { s->changed = 1; break; }
    finish_edit(s);
    display(s);
}

static void resize_image_to(paint_t *s, int w, int h, int scale) {
    if (w == s->image.w && h == s->image.h) return;
    image_t result = {0};
    if (!new_image(&result, w, h, s->background)) {
        error("Not enough memory for this image size.");
        return;
    }
    if (scale) {
        uint32_t sy = 0, ey = 0;
        uint32_t ystep = (uint32_t)s->image.h / h, yr = (uint32_t)s->image.h % h;
        uint32_t xstep = (uint32_t)s->image.w / w, xr = (uint32_t)s->image.w % w;
        for (int y = 0; y < h; y++) {
            uint32_t sx = 0, ex = 0;
            for (int x = 0; x < w; x++) {
                result.pixels[(uint32_t)y * w + x] = s->image.pixels[sy * s->image.w + sx];
                sx += xstep; ex += xr;
                if (ex >= (uint32_t)w) { sx++; ex -= w; }
            }
            sy += ystep; ey += yr;
            if (ey >= (uint32_t)h) { sy++; ey -= h; }
        }
    } else {
        int copy_w = w < s->image.w ? w : s->image.w;
        int copy_h = h < s->image.h ? h : s->image.h;
        for (int y = 0; y < copy_h; y++)
            memcpy(result.pixels + (uint32_t)y * w,
                   s->image.pixels + (uint32_t)y * s->image.w, copy_w);
    }
    if (!begin_edit(s)) { release_image(&result); return; }
    clear_selection(s);
    release_image(&s->image);
    s->image = result;
    s->changed = 1;
    finish_edit(s);
    display(s);
}

static void resize_image(paint_t *s, int scale) {
    if (scale && s->selected) {
        scale_selection(s);
        return;
    }
    if (s->selected) {
        error("Deselect the image before changing its size.");
        return;
    }
    int w = s->image.w, h = s->image.h;
    if (!dimension_dialog(s, scale ? "Scale" : "Canvas size", &w, &h)) return;
    resize_image_to(s, w, h, scale);
}

static int text_dialog(paint_t *s, const usr_bmf_font_t *font, char out[256], int *size) {
    gui_form_t *parent = s->form;
    gui_control_t fields[] = {
        { .id = 1, .type = CTRL_TEXTBOX, .x = 10, .y = 12, .w = 215, .h = 22,
          .fg = -1, .bg = -1, .border = 1, .textbox = { .max_length = 255 } },
        { .id = 2, .type = CTRL_BUTTON, .x = 47, .y = 76, .w = 65, .h = 22,
          .fg = -1, .bg = -1, .text = "OK" },
        { .id = 3, .type = CTRL_BUTTON, .x = 122, .y = 76, .w = 65, .h = 22,
          .fg = -1, .bg = -1, .text = "Cancel" },
        { .id = 4, .type = CTRL_LABEL, .x = 10, .y = 45, .w = 40, .h = 20,
          .fg = -1, .bg = -1, .text = "Size:" },
        { .id = 5, .type = CTRL_DROPDOWN, .x = 52, .y = 44, .w = 173, .h = 22,
          .fg = -1, .bg = -1, .font_size = 12 }
    };
    gix_app_window_desc_t desc = {
        .title = "Text", .x = parent->win.x + 30, .y = parent->win.y + 30,
        .w = 235, .h = 131, .controls = fields,
        .control_count = sizeof(fields) / sizeof(fields[0])
    };
    void *dlg = gix_app_create_window(&desc);
    if (!dlg) { error("Could not open the text dialogue."); return 0; }
    char sizes[128] = "";
    int chosen = 0, count = font->size_count < USR_BMF_MAX_SIZES ? font->size_count : USR_BMF_MAX_SIZES;
    for (int i = 0; i < count; i++) {
        char item[16];
        snprintf(item, sizeof(item), i ? "|%d pt" : "%d pt", font->sequences[i].point_size);
        strcat(sizes, item);
        if (font->sequences[i].point_size == s->text_size) chosen = i;
    }
    ctrl_set_text(dlg, 5, sizes);
    gui_control_t *drop = sys_win_get_control(dlg, 5);
    if (drop) {
        drop->dropdown.item_count = count;
        drop->dropdown.cursor_pos = chosen;
    }
    sys_win_focus_control(dlg, 1);
    sys_win_draw(dlg);
    sys_win_redraw_all();
    int ok = 0;
    for (;;) {
        sys_win_event_t event;
        if (sys_win_pump_events(dlg, &event) != 0) {
            error("Could not read the text dialogue.");
            break;
        }
        if (event.type == SYS_WIN_EVENT_CLOSE ||
            (event.type == SYS_WIN_EVENT_CONTROL && event.id == 3)) break;
        if (event.type == SYS_WIN_EVENT_CONTROL && (event.id == 1 || event.id == 2)) {
            const char *text = ctrl_get_text(dlg, 1);
            if (text) {
                strncpy(out, text, 255);
                out[255] = '\0';
                int index = drop ? drop->dropdown.cursor_pos : chosen;
                if (index < 0 || index >= count) index = chosen;
                *size = index;
                ok = 1;
            } else error("Could not read the text.");
            break;
        }
        if (event.type == SYS_WIN_EVENT_REDRAW || event.type == SYS_WIN_EVENT_WINDOW_CHANGED) {
            sys_win_draw(dlg);
            sys_win_redraw_all();
        }
        sys_sleep(10);
    }
    gix_app_destroy_window(dlg);
    sys_win_force_full_redraw();
    return ok;
}

static void draw_text(paint_t *s, int x, int y, int colour) {
    char text[256];
    usr_bmf_font_t font = {0};
    if (usr_bmf_import(&font, s->font_path) != 0 || !font.size_count) {
        error("Could not load the text font.");
        usr_bmf_free(&font);
        return;
    }
    int index;
    if (!text_dialog(s, &font, text, &index) || !text[0]) { usr_bmf_free(&font); return; }
    if (!begin_edit(s)) { usr_bmf_free(&font); return; }
    uint8_t point_size = font.sequences[index].point_size;
    int height = font.sequences[index].height;
    s->text_size = point_size;
    int px = x;
    for (int i = 0; text[i] && px < s->image.w; i++) {
        const usr_bmf_glyph_t *glyph = usr_bmf_get_glyph(&font, point_size, (uint8_t)text[i]);
        if (!glyph) continue;
        for (int gy = 0; gy < height && gy < s->image.h - y; gy++)
            for (int gx = 0; gx < glyph->width && gx < s->image.w - px; gx++)
                if (glyph->bitmap[gy * glyph->pitch + gx / 8] & (0x80 >> (gx & 7)))
                    put(s, px + gx, y + gy, colour);
        if (glyph->width > s->image.w - px) break;
        px += glyph->width;
    }
    usr_bmf_free(&font);
    finish_edit(s);
    display(s);
}

static void choose_font(paint_t *s) {
    char path[256];
    if (!gui_show_path_dialog_filtered("Font", "C:/OSLET/FONTS/", "*.BMF", path, sizeof(path)))
        return;
    usr_bmf_font_t font = {0};
    if (usr_bmf_import(&font, path) != 0 || !font.size_count) {
        usr_bmf_free(&font);
        error("Could not load this font.");
        return;
    }
    usr_bmf_free(&font);
    s->text_size = 0;
    strncpy(s->font_path, path, sizeof(s->font_path) - 1);
    s->font_path[sizeof(s->font_path) - 1] = '\0';
}

static int menu_action(paint_t *s, int id) {
    if (id == FONT) { choose_font(s); return 0; }
    if (id == EXIT) return confirm_discard(s) ? 1 : 0;
    if (id == SAVE || id == SAVE_AS) { save(s, id == SAVE_AS); return 0; }
    if (id == SCALE || id == CANVAS_SIZE) { resize_image(s, id == SCALE); return 0; }
    if (id == UNDO || id == REDO) { history(s, id == REDO); return 0; }
    if (id == ROTATE_LEFT || id == ROTATE_RIGHT || id == FLIP_H ||
        id == FLIP_V || id == INVERT) {
        transform(s, id);
        return 0;
    }
    if (id == SELECT_ALL) {
        clear_selection(s);
        s->selected = 1;
        s->sel_x0 = s->sel_y0 = 0;
        s->sel_x1 = s->image.w - 1; s->sel_y1 = s->image.h - 1;
        display(s);
        return 0;
    }
    if (id == DESELECT) { clear_selection(s); display(s); return 0; }
    if (id == PASTE) { paste_selection(s); return 0; }
    if (id == COPY || id == CUT) {
        if (copy_selection(s) && id == CUT && begin_edit(s)) {
            for (int y = s->sel_y0; y <= s->sel_y1; y++)
                for (int x = s->sel_x0; x <= s->sel_x1; x++)
                    if (selected_at(s, x, y)) put(s, x, y, s->background);
            finish_edit(s);
            clear_selection(s);
            display(s);
        }
        return 0;
    }
    if (id == ABOUT) {
        sys_win_msgbox("PaintLET 1.0\n"
                       "EinarTheSad, 2026\n\n"
                       "This program is licensed under the GNU GPL3",
                       "ICON=PAINT;OK", "About");
        return 0;
    }
    if (id == NEW || id == OPEN) {
        if (!confirm_discard(s)) return 0;
        image_t image = {0};
        char path[256] = "";
        if (id == NEW) {
            if (!new_image(&image, 320, 240, 15)) { error("Not enough memory for a new image."); return 0; }
        } else {
            int animated = 0;
            if (!gui_show_path_dialog_filtered("Open", "C:/*.bmp;*.ico;*.gif", "*.bmp;*.ico;*.gif", path, sizeof(path))) return 0;
            if (!(str_ends_with_icase(path, ".gif") ? load_gif(path, &image, &animated)
                                                    : load_bmp(path, &image))) {
                error(animated ? "Animated GIFs cannot be edited." : "Could not open this BMP, ICO or GIF image.");
                return 0;
            }
        }
        strncpy(s->path, path, sizeof(s->path) - 1);
        s->path[sizeof(s->path) - 1] = '\0';
        replace_image(s, image);
        return 0;
    }
    error("This feature is not implemented yet.");
    return 0;
}

static int size_tool(const paint_t *s) {
    return s->tool == BRUSH || s->tool == ERASER || s->tool == SPRAY;
}

static int line_tool(const paint_t *s) {
    return s->tool == LINE || s->tool == CURVE || s->tool == POLYGON;
}

static int shape_tool(const paint_t *s) {
    return s->tool == RECT || s->tool == ELLIPSE || s->tool == ROUND_RECT;
}

static int has_options(const paint_t *s) {
    return size_tool(s) || line_tool(s) || shape_tool(s);
}

static void draw_cell(uint8_t *pixels, int left, int width, int top, int colour) {
    for (int y = top; y < top + 18; y++)
        for (int x = left; x < left + width; x++)
            if (x == left || x == left + width - 1 || y == top || y == top + 17)
                pixels[y * 44 + x] = colour;
}

static void draw_width(uint8_t *pixels, int left, int width, int top, int thickness, int colour) {
    for (int y = 0; y < thickness; y++)
        for (int x = 4; x < width - 4; x++)
            pixels[(top + 9 - thickness / 2 + y) * 44 + left + x] = colour;
}

static void draw_fill_sample(const paint_t *s, uint8_t *pixels, int left, int top,
                             int mode, int foreground, int inner) {
    for (int y = 0; y < 10; y++)
        for (int x = 0; x < 14; x++) {
            if (!inside_shape(s->tool, x, y, 13, 9, 2)) continue;
            int edge = !inside_shape(s->tool, x - 1, y, 13, 9, 2) ||
                       !inside_shape(s->tool, x + 1, y, 13, 9, 2) ||
                       !inside_shape(s->tool, x, y - 1, 13, 9, 2) ||
                       !inside_shape(s->tool, x, y + 1, 13, 9, 2);
            if (mode == 2 || edge) pixels[(top + 4 + y) * 44 + left + 4 + x] = foreground;
            else if (mode == 1) pixels[(top + 4 + y) * 44 + left + 4 + x] = inner;
        }
}

static void draw_options(paint_t *s) {
    uint8_t pixels[44 * 76];
    sys_theme_t *theme = sys_win_get_theme();
    int background = theme ? theme->control_color : 15;
    int foreground = theme ? theme->text_color : 0;
    int highlight = theme ? theme->highlight_color : 1;
    memset(pixels, background, sizeof(pixels));
    if (size_tool(s)) {
        int columns = s->tool == BRUSH ? SHAPES : 1;
        for (int row = 0; row < 4; row++) {
            for (int col = 0; col < columns; col++) {
                int left = columns > 1 ? col * 15 : 0;
                int width = columns > 1 ? (col == columns - 1 ? 14 : 15) : 44;
                int top = row * 19;
                int chosen = s->brush_size == brush_sizes[row] &&
                             (columns == 1 || s->brush_shape == col);
                if (chosen) {
                    for (int y = top; y < top + 18; y++)
                        for (int x = left; x < left + width; x++)
                            if (x == left || x == left + width - 1 ||
                                y == top || y == top + 17)
                                pixels[y * 44 + x] = highlight;
                }
                int size = brush_sizes[row];
                int cx = left + width / 2, cy = top + 9;
                if (s->tool == SPRAY) {
                    int radius = size < 8 ? size : 8;
                    for (int y = -radius; y <= radius; y++)
                        for (int x = -radius; x <= radius; x++)
                            if (x * x + y * y <= radius * radius &&
                                ((x == 0 && y == 0) ||
                                 ((x + 8) * 31 + (y + 8) * 17) % 5 < 2))
                                pixels[(cy + y) * 44 + cx + x] = foreground;
                    continue;
                }
                for (int y = 0; y < size; y++)
                    for (int x = 0; x < size; x++) {
                        if (s->tool == BRUSH && !brush_has(col, size, x, y))
                            continue;
                        pixels[(cy + y - size / 2) * 44 + cx + x - size / 2] = foreground;
                    }
            }
        }
    } else if (line_tool(s) || shape_tool(s)) {
        int widths_left = shape_tool(s) ? 22 : 0;
        int widths_w = shape_tool(s) ? 22 : 44;
        for (int row = 0; row < 4; row++) {
            int top = row * 19;
            if (s->line_width == line_widths[row])
                draw_cell(pixels, widths_left, widths_w, top, highlight);
            draw_width(pixels, widths_left, widths_w, top, line_widths[row], foreground);
        }
        for (int row = 0; shape_tool(s) && row < 3; row++) {
            if (s->fill == row) draw_cell(pixels, 0, 22, row * 19, highlight);
            draw_fill_sample(s, pixels, 0, row * 19, row, foreground, 8);
        }
    }
    sys_picturebox_buffer_t buffer = { pixels, 44, 76 };
    int result = sys_ctrl_set_prop(s->form, OPTIONS_IMAGE, PROP_BUFFER, (uint32_t)&buffer);
    gui_control_t *options = sys_win_get_control(s->form, OPTIONS_IMAGE);
    if (result <= 0 || !options || !options->picturebox.buffer ||
        options->picturebox.buffer_w != 44 || options->picturebox.buffer_h != 76) {
        error("Could not update the tool options.");
        return;
    }
    sys_win_redraw_control(s->form, OPTIONS_IMAGE);
}

static void change_size(paint_t *s, int direction) {
    int *value = size_tool(s) ? &s->brush_size : &s->line_width;
    const int *list = size_tool(s) ? brush_sizes : line_widths;
    for (int i = 0; i < 4; i++) {
        if (*value == list[i]) {
            int next = i + direction;
            if (next >= 0 && next < 4) {
                *value = list[next];
                draw_options(s);
            }
            return;
        }
    }
}

static const struct { int id; const char *icon; } tool_icons[] = {
    { FREE_SEL, "sel" }, { RECT_SEL, "rsel" }, { ERASER, "era" }, { FILL, "pbu" },
    { PICK, "drop" }, { MAGNIFY, "mag" }, { PENCIL, "pen" }, { BRUSH, "bru" },
    { SPRAY, "air" }, { TEXT, "txt" }, { LINE, "lin" }, { CURVE, "cur" },
    { RECT, "rec" }, { POLYGON, "poly" }, { ELLIPSE, "eli" }, { ROUND_RECT, "rrc" }
};

static void load_tool_icons(void *form) {
    for (unsigned i = 0; i < sizeof(tool_icons) / sizeof(tool_icons[0]); i++) {
        char path[48];
        snprintf(path, sizeof(path), "C:/OSLET/ICONS/PAINT/%s.ico", tool_icons[i].icon);
        ctrl_set_image(form, tool_icons[i].id, path);
        gui_control_t *button = sys_win_get_control(form, tool_icons[i].id);
        if (button && button->button.cached_bitmap_orig)
            ctrl_set_text(form, tool_icons[i].id, "");
    }
}

static void on_init(void *form, void *userdata) {
    paint_t *s = userdata;
    s->form = form;
    load_tool_icons(form);
    s->tool = PENCIL;
    s->colour = 0;
    s->background = 15;
    s->zoom = 1;
    s->view_w = VIEW_W;
    s->view_h = VIEW_H;
    s->brush_size = 5;
    s->line_width = 1;
    strcpy(s->font_path, FONT_PATH);
    s->random = 1;
    sys_theme_t *theme = sys_win_get_theme();
    if (theme) ctrl_set_bg(form, s->tool, theme->hover_color);
    draw_options(s);
    s->view = allocate(VIEW_W * VIEW_H);
    if (!s->view || !new_image(&s->image, 320, 240, 15)) {
        error("Not enough memory for the canvas.");
        gix_app_request_exit();
        return;
    }
    title(s);
    if (!display(s)) gix_app_request_exit();
}

static void on_resize(void *form, void *userdata) {
    paint_t *s = userdata;
    gui_form_t *f = form;
    if (!s->image.pixels) return;
    if (s->dragging || s->curve_stage || s->poly_active) cancel_pending(s);
    s->resizing = 0;
    if (s->selecting) clear_selection(s);
    int panel_h = f->win.h - 84;
    int panel_w = f->win.w - 68;
    if (panel_h < 1) panel_h = 1;
    if (panel_w < 1) panel_w = 1;
    ctrl_set_size(form, 3, 56, panel_h);
    ctrl_set_size(form, 5, panel_w, panel_h);
    int palette_y = f->win.h - 68;
    if (palette_y < 0) palette_y = 0;
    sys_ctrl_set_prop(form, PRIMARY, PROP_Y, palette_y >= 8 ? palette_y - 8 : 0);
    sys_ctrl_set_prop(form, SECONDARY, PROP_Y, palette_y);
    for (int id = 11; id <= 13; id++) sys_ctrl_set_prop(form, id, PROP_Y, palette_y);
    for (int id = 28; id <= 40; id++) sys_ctrl_set_prop(form, id, PROP_Y, palette_y);
    display(s);
}

static int palette_id(int id) {
    if (id >= 11 && id <= 13) return id - 11;
    if (id >= 28 && id <= 40) return id - 25;
    return -1;
}

static int on_event(void *form, const sys_win_event_t *event, void *userdata) {
    paint_t *s = userdata;
    if (s->resizing && (event->type == SYS_WIN_EVENT_CLOSE || event->type == SYS_WIN_EVENT_MENU)) {
        s->resizing = 0;
        display(s);
    }
    if ((s->curve_stage || s->poly_active) &&
        (event->type == SYS_WIN_EVENT_CLOSE || event->type == SYS_WIN_EVENT_MENU ||
         (event->type == SYS_WIN_EVENT_CONTROL && event->id != CANVAS)))
        cancel_pending(s);
    if (s->dragging && (event->type == SYS_WIN_EVENT_CLOSE || event->type == SYS_WIN_EVENT_MENU)) {
        s->dragging = 0;
        finish_edit(s);
    }
    if (s->selecting && (event->type == SYS_WIN_EVENT_CLOSE || event->type == SYS_WIN_EVENT_MENU)) {
        clear_selection(s);
        display(s);
    }
    if (event->type == SYS_WIN_EVENT_CLOSE)
        return confirm_discard(s) ? 0 : GIX_APP_EVENT_CANCEL_CLOSE;
    if (event->type == SYS_WIN_EVENT_MENU) return menu_action(s, event->id);
    if (event->type != SYS_WIN_EVENT_CONTROL) return 0;
    if (event->id == SCROLL_X || event->id == SCROLL_Y) {
        gui_control_t *bar = sys_win_get_control(form, event->id);
        if (!bar || !bar->scrollbar.max_length) {
            error("Could not read the scrollbar.");
            return 0;
        }
        int visible = event->id == SCROLL_X ? (s->view_w - HANDLE_SIZE) / s->zoom :
                                              (s->view_h - HANDLE_SIZE) / s->zoom;
        if (visible < 1) visible = 1;
        int dimension = event->id == SCROLL_X ? s->image.w : s->image.h;
        int max = dimension > visible ? dimension - visible : 0;
        int offset = scroll_offset(bar->scrollbar.cursor_pos, max, bar->scrollbar.max_length);
        if (event->id == SCROLL_X) s->ox = offset;
        else s->oy = offset;
        display(s);
        return 0;
    }
    int colour = palette_id(event->id);
    if (colour >= 0) {
        s->colour = colour;
        ctrl_set_bg(form, PRIMARY, colour);
        sys_win_redraw_control(form, PRIMARY);
    } else if (event->id == RECT_SEL || event->id == FREE_SEL ||
               (event->id >= ERASER && event->id <= ROUND_RECT)) {
        int previous = s->tool;
        s->tool = event->id;
        sys_theme_t *theme = sys_win_get_theme();
        ctrl_set_bg(form, previous, -1);
        if (theme) ctrl_set_bg(form, s->tool, theme->hover_color);
        sys_win_redraw_control(form, previous);
        if (previous != s->tool) sys_win_redraw_control(form, s->tool);
        draw_options(s);
    }
    return 0;
}

static void on_tick(void *form, void *userdata) {
    paint_t *s = userdata;
    int mx, my;
    unsigned char buttons;
    if (!s->image.pixels) return;
    sys_get_mouse_state(&mx, &my, &buttons);
    int pressed = (buttons & 3) & ~(s->last_buttons & 3);
    int released = !(buttons & s->button) && (s->last_buttons & s->button);
    s->last_buttons = buttons;
    if (!sys_win_is_focused(form)) {
        if (s->resizing) { s->resizing = 0; display(s); }
        if (s->curve_stage || s->poly_active) cancel_pending(s);
        else if (s->dragging) { s->dragging = 0; finish_edit(s); }
        if (s->selecting) { clear_selection(s); display(s); }
        return;
    }
    gui_form_t *f = form;
    int menu_was_open = s->menu_open;
    s->menu_open = f->menubar.active_menu >= 0;
    if (menu_was_open || s->menu_open) return;
    int x = mx - (f->win.x + 69);
    int y = my - (f->win.y + 20 + (f->menubar_enabled ? MENUBAR_HEIGHT : 0) + 9);
    int view_x = x, view_y = y;
    if (pressed && !s->resizing && sys_win_is_focused(form) &&
        sys_wm_get_topmost_at(mx, my) == form) {
        int px = mx - f->win.x;
        int py = my - (f->win.y + 20 + (f->menubar_enabled ? MENUBAR_HEIGHT : 0));
        if ((pressed & 1) && has_options(s) && px >= 10 && px < 54 &&
            py >= 206 && py < 282) {
            int row = (py - 206) / 19;
            int col = (px - 10) / 22;
            if (size_tool(s)) {
                s->brush_size = brush_sizes[row];
                if (s->tool == BRUSH) s->brush_shape = (px - 10) / 15 < SHAPES ? (px - 10) / 15 : SHAPES - 1;
            } else if (line_tool(s) || col == 1) {
                s->line_width = line_widths[row];
            } else if (row < 3) {
                s->fill = row;
            }
            draw_options(s);
        }
        if (pressed & 2) {
            gui_control_t *palette = sys_win_get_control(form, 11);
            if (palette && py >= palette->y && py < palette->y + 16 &&
                px >= 64 && px < 380 && (px - 64) % 20 < 16) {
                int colour = (px - 64) / 20;
                if (colour < 16) {
                    s->background = colour;
                    ctrl_set_bg(form, SECONDARY, colour);
                    sys_win_redraw_control(form, SECONDARY);
                }
            }
        }
        if (x >= 0 && x < s->view_w && y >= 0 && y < s->view_h) {
            int handle = (pressed & 1) && !s->dragging && !s->selecting &&
                         !s->curve_stage && !s->poly_active
                ? handle_at(s, s->image.w, s->image.h, x, y) : 0;
            int64_t image_x = (int64_t)s->ox + x / s->zoom;
            int64_t image_y = (int64_t)s->oy + y / s->zoom;
            if (handle) {
                s->resizing = handle;
                s->button = 1;
                s->resize_x = mx; s->resize_y = my;
                s->resize_w = s->image.w; s->resize_h = s->image.h;
            } else if (image_x < s->image.w && image_y < s->image.h) {
                x = (int)image_x; y = (int)image_y;
                int button = (pressed & 1) ? 1 : 2;
                int colour = button == 1 ? s->colour : s->background;
                if (s->curve_stage) {
                    preview_curve(s, x, y);
                    s->curve_stage = 0;
                    finish_edit(s);
                    display(s);
                } else if (s->poly_active) {
                    if (button == 2) {
                        if (s->poly_count < 3) cancel_pending(s);
                        else {
                            preview_polygon(s, s->start_x, s->start_y);
                            release_image(&s->poly_base);
                            s->poly_active = 0;
                            finish_edit(s);
                            display(s);
                        }
                    } else {
                        preview_polygon(s, x, y);
                        memcpy(s->poly_base.pixels, s->image.pixels, (uint32_t)s->image.w * s->image.h);
                        s->poly_changed = s->changed;
                        s->last_x = x; s->last_y = y;
                        s->poly_count++;
                        s->preview_valid = 0;
                        display(s);
                    }
                } else if (s->tool == POLYGON) {
                    s->button = button;
                    if (begin_edit(s)) {
                        if (!clone_image(&s->poly_base, &s->image)) {
                            release_image(&s->pending);
                            release_selection_snapshot(&s->pending_selection);
                            error("Not enough memory to draw a polygon.");
                        } else {
                            s->poly_active = 1; s->poly_count = 1; s->poly_changed = 0;
                            s->preview_valid = 0;
                            s->start_x = s->last_x = x; s->start_y = s->last_y = y;
                        }
                    }
                } else if ((s->tool == RECT_SEL || s->tool == FREE_SEL) &&
                           button == 1 && selected_at(s, x, y)) {
                    if (begin_edit(s)) {
                        s->button = button;
                        s->moving_selection = s->dragging = 1;
                        s->start_x = s->last_x = x;
                        s->start_y = s->last_y = y;
                    }
                } else if (s->tool == RECT_SEL || s->tool == FREE_SEL) {
                    s->button = button;
                    clear_selection(s);
                    s->selecting = s->selected = 1;
                    s->start_x = s->sel_x0 = s->sel_x1 = x;
                    s->start_y = s->sel_y0 = s->sel_y1 = y;
                    if (s->tool == FREE_SEL && !add_point(s, x, y)) {
                        clear_selection(s);
                        error("Not enough memory for the selection.");
                    }
                    display(s);
                } else if (s->tool == PICK) {
                    colour = s->image.pixels[(uint32_t)y * s->image.w + x];
                    if (button == 1) { s->colour = colour; ctrl_set_bg(form, PRIMARY, colour); sys_win_redraw_control(form, PRIMARY); }
                    else { s->background = colour; ctrl_set_bg(form, SECONDARY, colour); sys_win_redraw_control(form, SECONDARY); }
                } else if (s->tool == MAGNIFY) {
                    s->zoom = s->zoom == 1 ? 2 : s->zoom == 2 ? 4 : s->zoom == 4 ? 8 : 1;
                    s->ox = x - s->view_w / (2 * s->zoom);
                    s->oy = y - s->view_h / (2 * s->zoom);
                    display(s);
                } else if (s->tool == TEXT) {
                    draw_text(s, x, y, colour);
                } else if (s->tool == PENCIL || s->tool == BRUSH || s->tool == ERASER || s->tool == SPRAY ||
                           s->tool == FILL || s->tool == LINE || s->tool == CURVE || s->tool == RECT ||
                           s->tool == ELLIPSE || s->tool == ROUND_RECT) {
                    s->button = button;
                    if (begin_edit(s)) {
                        if (s->tool == FILL) {
                            fill(s, x, y, colour);
                            finish_edit(s);
                            display(s);
                        } else {
                            s->dragging = 1;
                            s->start_x = x; s->start_y = y;
                            s->last_x = x; s->last_y = y;
                            if (s->tool == LINE || s->tool == CURVE || s->tool == RECT || s->tool == ELLIPSE || s->tool == ROUND_RECT)
                                preview_shape(s, x, y);
                            else if (s->tool == SPRAY)
                                spray(s, x, y, colour);
                            else
                                stroke(s, x, y, x, y, s->tool == ERASER ? s->background : colour,
                                       s->tool == PENCIL ? 1 : s->brush_size);
                            display(s);
                        }
                    }
                } else {
                    error("This tool is not implemented yet.");
                }
            }
        }
    }
    if (s->resizing) {
        int64_t w = s->image.w, h = s->image.h;
        if (s->resizing & 1) w += (mx - s->resize_x) / s->zoom;
        if (s->resizing & 2) h += (my - s->resize_y) / s->zoom;
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        if (w > 0x7fffffff) w = 0x7fffffff;
        if (h > 0x7fffffff) h = 0x7fffffff;
        if (s->resize_w != w || s->resize_h != h) {
            s->resize_w = (int)w; s->resize_h = (int)h;
            display(s);
        }
        if (released) {
            s->resizing = 0;
            resize_image_to(s, (int)w, (int)h, 0);
            display(s);
        }
    }
    x = view_x;
    y = view_y;
    if (s->selecting) {
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= s->view_w) x = s->view_w - 1;
        if (y >= s->view_h) y = s->view_h - 1;
        x = image_coord(s->ox, x, s->zoom, s->image.w);
        y = image_coord(s->oy, y, s->zoom, s->image.h);
        if (s->tool == FREE_SEL && !add_point(s, x, y)) {
            clear_selection(s);
            error("Not enough memory for the selection.");
            display(s);
            return;
        }
        int x0 = x < (s->tool == FREE_SEL ? s->sel_x0 : s->start_x) ? x :
                 (s->tool == FREE_SEL ? s->sel_x0 : s->start_x);
        int x1 = x > (s->tool == FREE_SEL ? s->sel_x1 : s->start_x) ? x :
                 (s->tool == FREE_SEL ? s->sel_x1 : s->start_x);
        int y0 = y < (s->tool == FREE_SEL ? s->sel_y0 : s->start_y) ? y :
                 (s->tool == FREE_SEL ? s->sel_y0 : s->start_y);
        int y1 = y > (s->tool == FREE_SEL ? s->sel_y1 : s->start_y) ? y :
                 (s->tool == FREE_SEL ? s->sel_y1 : s->start_y);
        if (x0 != s->sel_x0 || x1 != s->sel_x1 || y0 != s->sel_y0 || y1 != s->sel_y1) {
            s->sel_x0 = x0; s->sel_x1 = x1;
            s->sel_y0 = y0; s->sel_y1 = y1;
            display(s);
        }
        if (released) {
            s->selecting = 0;
            if (s->tool == FREE_SEL && !finish_lasso(s)) clear_selection(s);
            display(s);
        }
    }
    x = view_x;
    y = view_y;
    if (s->dragging) {
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= s->view_w) x = s->view_w - 1;
        if (y >= s->view_h) y = s->view_h - 1;
        x = image_coord(s->ox, x, s->zoom, s->image.w);
        y = image_coord(s->oy, y, s->zoom, s->image.h);
        if (x != s->last_x || y != s->last_y) {
            int colour = s->tool == ERASER ? s->background : s->button == 1 ? s->colour : s->background;
            if (s->moving_selection)
                preview_move(s, x, y);
            else if (s->tool == LINE || s->tool == CURVE || s->tool == RECT || s->tool == ELLIPSE || s->tool == ROUND_RECT)
                preview_shape(s, x, y);
            else if (s->tool == SPRAY)
                spray(s, x, y, colour);
            else
                stroke(s, s->last_x, s->last_y, x, y, colour, s->tool == PENCIL ? 1 : s->brush_size);
            s->last_x = x; s->last_y = y;
            display(s);
        } else if (s->tool == SPRAY && !released) {
            spray(s, x, y, s->button == 1 ? s->colour : s->background);
            display(s);
        }
        if (released) {
            s->dragging = 0;
            s->moving_selection = 0;
            if (s->tool == CURVE) { s->curve_stage = 1; s->preview_valid = 0; }
            else finish_edit(s);
        }
    }
    if ((s->curve_stage || s->poly_active) && !pressed &&
        sys_win_is_focused(form) && sys_wm_get_topmost_at(mx, my) == form &&
        view_x >= 0 && view_x < s->view_w && view_y >= 0 && view_y < s->view_h) {
        int64_t px = (int64_t)s->ox + view_x / s->zoom;
        int64_t py = (int64_t)s->oy + view_y / s->zoom;
        if (px < s->image.w && py < s->image.h &&
            (!s->preview_valid || px != s->preview_x || py != s->preview_y)) {
            if (s->curve_stage) preview_curve(s, (int)px, (int)py);
            else preview_polygon(s, (int)px, (int)py);
            s->preview_valid = 1;
            s->preview_x = (int)px; s->preview_y = (int)py;
            display(s);
        }
    }
    if (sys_win_is_focused(form)) {
        int key = sys_get_key_nonblock();
        int action = 0;
        if (key == 14) action = NEW;
        else if (key == 15) action = OPEN;
        else if (key == 19) action = SAVE;
        else if (key == 17) action = EXIT;
        else if (key == 26) action = UNDO;
        else if (key == 25) action = REDO;
        else if (key == 9) action = INVERT;
        else if (key == 24) action = CUT;
        else if (key == 3) action = COPY;
        else if (key == 22) action = PASTE;
        else if (key == 1) action = SELECT_ALL;
        else if (key == KEY_ESC) action = DESELECT;
        if (s->resizing && action) {
            s->resizing = 0;
            display(s);
            if (key == KEY_ESC) action = 0;
        }
        if (!s->resizing && (size_tool(s) || line_tool(s) || shape_tool(s)) &&
            (key == '+' || key == '-'))
            change_size(s, key == '+' ? 1 : -1);
        if ((s->curve_stage || s->poly_active || (s->dragging && key == KEY_ESC)) && action)
            cancel_pending(s);
        if (s->dragging && action) { s->dragging = 0; finish_edit(s); }
        if (s->selecting && action) { clear_selection(s); display(s); }
        if (action && menu_action(s, action)) gix_app_request_exit();
        if (!s->resizing && !s->dragging && !s->selecting && !s->curve_stage && !s->poly_active) {
            if (key == KEY_LEFT) { s->ox -= 16; display(s); }
            if (key == KEY_RIGHT) { s->ox = s->ox > 0x7fffffff - 16 ? 0x7fffffff : s->ox + 16; display(s); }
            if (key == KEY_UP) { s->oy -= 16; display(s); }
            if (key == KEY_DOWN) { s->oy = s->oy > 0x7fffffff - 16 ? 0x7fffffff : s->oy + 16; display(s); }
        }
    }
}

static void on_cleanup(void *form, void *userdata) {
    paint_t *s = userdata;
    (void)form;
    release_image(&s->image);
    clear_history(s->undo, &s->undo_count);
    clear_history(s->redo, &s->redo_count);
    release_image(&s->pending);
    release_selection_snapshot(&s->pending_selection);
    release_image(&s->poly_base);
    clear_selection(s);
    if (s->view) sys_free(s->view);
}

__attribute__((section(".entry"), used))
void _start(void) {
    static paint_t state;
    static const gix_app_desc_t app = {
        .title = "PaintLET", .icon_path = "C:/OSLET/ICONS/PAINT.ICO",
        .x = 76, .y = 50, .w = 484, .h = 368, .resizable = 1,
        .controls = controls, .control_count = sizeof(controls) / sizeof(controls[0]),
        .menus = menus, .menu_count = sizeof(menus) / sizeof(menus[0]),
        .on_init = on_init, .on_resize = on_resize, .on_event = on_event, .on_tick = on_tick,
        .on_cleanup = on_cleanup, .userdata = &state
    };
    gix_app_run(&app);
}