#include "../../syscall.h"
#include "../../lib/stdio.h"
#include "../../lib/string.h"
#include "../../lib/pathdlg.h"
#include "../../lib/app.h"
#include "../../lib/gix_app.h"
#include "../../lib/display.h"
#include "../../drivers/keyboard.h"
#include "../../win/wm_config.h"

OSLET_APP("Image Viewer", OSLET_KIND_GIX, "C:/OSLET/ICONS/VIEWER.ICO", OSLET_APP_FLAG_NONE);

/* Control IDs */
#define ID_PICTURE    1
#define ID_PREV       6
#define ID_NEXT       7
#define ID_FULLSCREEN 8
#define IMGVIEW_FILE_FILTER "*.bmp;*.ico;*.jpg;*.jpeg;*.gif"
#define IMGVIEW_MAX_ENTRIES 256
#define IMGVIEW_PATH_MAX    256

/* Controls for Form1 */
static gui_control_t Form1_controls[] = {
    { .type = CTRL_PICTUREBOX, .x = 8, .y = 5, .w = 467, .h = 350, .fg = 0, .bg = 7, .text = "", .id = ID_PICTURE, .font_type = 0, .font_size = 12, .border = 1, .border_color = 0 },
    { .type = CTRL_BUTTON, .x = 174, .y = 370, .w = 22, .h = 22, .fg = 0, .bg = -1, .text = "", .id = ID_PREV, .font_type = 0, .font_size = 12, .border = 0, .border_color = 0 },
    { .type = CTRL_BUTTON, .x = 244, .y = 370, .w = 22, .h = 22, .fg = 0, .bg = -1, .text = "", .id = ID_NEXT, .font_type = 0, .font_size = 12, .border = 0, .border_color = 0 },
    { .type = CTRL_BUTTON, .x = 224, .y = 360, .w = 40, .h = 40, .fg = 0, .bg = -1, .text = "", .id = ID_FULLSCREEN, .font_type = 0, .font_size = 12, .border = 0, .border_color = 0 }
};

static gui_control_t fullscreen_controls[] = {
    { .type = CTRL_PICTUREBOX, .x = 0, .y = 0, .w = 640, .h = 480, .fg = 0, .bg = 7, .text = "", .id = ID_PICTURE, .font_type = 0, .font_size = 12, .border = 0, .border_color = 0 }
};

typedef struct {
    void *form;
    int fullscreen;
    void *fs_form;
    char image_path[IMGVIEW_PATH_MAX];
    char shown[IMGVIEW_PATH_MAX];
    sys_gif_info_t gif;
    int frame;
    uint32_t next_frame;
    int base_w, base_h;
    int auto_w, auto_h;
    sys_dirent_t entries[IMGVIEW_MAX_ENTRIES];
} imgview_state_t;

static int gather_images(imgview_state_t *state, const char *dir) {
    int count = sys_readdir(dir, state->entries, IMGVIEW_MAX_ENTRIES);
    int out = 0;

    if (count <= 0) return 0;
    if (count > IMGVIEW_MAX_ENTRIES) count = IMGVIEW_MAX_ENTRIES;

    for (int i = 0; i < count; i++) {
        sys_dirent_t *entry = &state->entries[i];
        if (!entry->is_directory &&
            (str_ends_with_icase(entry->name, ".bmp") ||
             str_ends_with_icase(entry->name, ".ico") ||
             str_ends_with_icase(entry->name, ".jpg") ||
             str_ends_with_icase(entry->name, ".jpeg") ||
             str_ends_with_icase(entry->name, ".gif"))) {
            if (out != i) state->entries[out] = *entry;
            out++;
        }
    }

    return out;
}

static int animated(const imgview_state_t *state) {
    return state->gif.frames > 1;
}

static int be16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static int le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static int le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }

/* Reads the pixel size from the file header; returns 0 on success. */
static int image_size(imgview_state_t *state, const char *path, int *w, int *h) {
    uint8_t *b = (uint8_t *)state->entries;
    int n, fd = sys_open(path, "r");

    if (fd < 0) return -1;
    n = sys_read(fd, b, sizeof(state->entries));
    sys_close(fd);
    if (n < 26) return -1;

    if (b[0] == 'B' && b[1] == 'M') {
        *w = le32(b + 18);
        *h = le32(b + 22);
        if (*h < 0) *h = -*h;
    } else if (b[0] == 'G' && b[1] == 'I') {
        *w = le16(b + 6);
        *h = le16(b + 8);
    } else if (b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 0) {
        *w = b[6] ? b[6] : 256;
        *h = b[7] ? b[7] : 256;
    } else if (b[0] == 0xFF && b[1] == 0xD8) {
        int i = 2;
        *w = *h = 0;
        while (i + 9 < n && b[i] == 0xFF) {
            int m = b[i + 1];
            if (m >= 0xC0 && m <= 0xC2) {
                *h = be16(b + i + 5);
                *w = be16(b + i + 7);
                break;
            }
            i += 2 + be16(b + i + 2);
        }
    } else {
        return -1;
    }
    return *w > 0 && *h > 0 ? 0 : -1;
}

static void update_layout(void *form);

/* Fits the window to the image unless it is bigger than the size the user chose. */
static void fit_window(imgview_state_t *state, const char *path) {
    gui_form_t *f = state->form;
    int iw, ih, w, h;

    if (!f || state->fullscreen || f->win.is_maximized || f->win.is_minimized) return;
    if (image_size(state, path, &iw, &ih) != 0) return;

    w = iw + 16;
    h = ih + 77;
    if (w > state->base_w || h > state->base_h) {
        w = state->base_w;
        h = state->base_h;
    }
    if (w < 116) w = 116;
    if (h < 177) h = 177;
    if (w == f->win.w && h == f->win.h) return;

    state->auto_w = w;
    state->auto_h = h;
    if (sys_win_set_size(f, w, h) == 0) update_layout(f);
}

static void draw_current_image(imgview_state_t *state) {
    void *form = state->fullscreen ? state->fs_form : state->form;

    if (!form || !state->image_path[0]) return;

    if (animated(state))
        snprintf(state->shown, sizeof(state->shown), "%s#%d", state->image_path, state->frame);
    else
        strcpy(state->shown, state->image_path);
    ctrl_set_image(form, ID_PICTURE, state->shown);
    /* Redraw through the compositor when unfocused so windows above stay on top. */
    if (sys_win_is_focused(form)) sys_win_draw(form);
    else sys_win_mark_dirty(form);
    sys_mouse_invalidate();
}

static void set_current_image(imgview_state_t *state, const char *path) {
    if (!path || !path[0] || strlen(path) >= sizeof(state->image_path)) return;

    strcpy(state->image_path, path);
    state->frame = 0;
    state->gif.frames = 0;
    if (str_ends_with_icase(path, ".gif") && strlen(path) < sizeof(state->image_path) - 8 &&
        sys_gfx_gif_info(path, &state->gif) == 0 && animated(state)) {
        uint16_t delay = state->gif.delay[0];
        state->next_frame = sys_uptime() + (delay < 2 ? 10 : delay);
    } else {
        state->gif.frames = 0;
        sys_gfx_gif_info("", &state->gif);
    }
    fit_window(state, path);
    draw_current_image(state);
    void *form = state->fullscreen ? state->fs_form : state->form;
    gui_control_t *picture = sys_win_get_control(form, ID_PICTURE);
    if (picture && picture->picturebox.load_failed)
        sys_win_msgbox("Could not load this image. JPEG images must be baseline format.",
                       "OK", "Image Viewer");
}

static void enter_fullscreen(imgview_state_t *state) {
    gix_app_window_desc_t fs_desc = {
        .title = "Image Viewer (full screen)",
        .icon_path = "C:/OSLET/ICONS/VIEWER.ICO",
        .x = 0,
        .y = -WM_TITLEBAR_HEIGHT - 2,
        .w = WM_SCREEN_WIDTH + 2,
        .h = WM_SCREEN_HEIGHT + WM_TITLEBAR_HEIGHT + 4,
        .resizable = 0,
        .controls = fullscreen_controls,
        .control_count = sizeof(fullscreen_controls) / sizeof(fullscreen_controls[0])
    };

    if (!state->image_path[0]) return;

    /* Drop the windowed copy so only one decoded image is resident. */
    ctrl_set_image(state->form, ID_PICTURE, "");

    state->fs_form = gix_app_create_window(&fs_desc);
    if (!state->fs_form) {
        draw_current_image(state);
        return;
    }

    state->fullscreen = 1;
    draw_current_image(state);
    sys_win_force_full_redraw();
}

static void exit_fullscreen(imgview_state_t *state) {
    void *fs_form = state->fs_form;

    state->fullscreen = 0;
    state->fs_form = NULL;
    if (fs_form) gix_app_destroy_window(fs_form);

    sys_win_restore_form(state->form);
    gui_control_t *picture = sys_win_get_control(state->form, ID_PICTURE);
    if (picture && !picture->picturebox.load_failed &&
        strcmp(picture->text, state->shown) == 0) {
        sys_win_draw(state->form);
        sys_mouse_invalidate();
    } else {
        draw_current_image(state);
    }
    sys_win_force_full_redraw();
    sys_gfx_swap();
}

static void toggle_fullscreen(imgview_state_t *state) {
    if (state->fullscreen) {
        exit_fullscreen(state);
    } else {
        enter_fullscreen(state);
    }
}

static void update_layout(void *form) {
    gui_form_t *f = form;
    int win_w = f->win.w;
    int win_h = f->win.h;
    
    /* Picturebox fills most of the window */
    int pic_w = win_w - 16;
    int pic_h = win_h - 77;
    if (pic_w < 100) pic_w = 100;
    if (pic_h < 100) pic_h = 100;
    
    sys_ctrl_set_prop(form, ID_PICTURE, PROP_W, pic_w);
    sys_ctrl_set_prop(form, ID_PICTURE, PROP_H, pic_h);
    
    /* Position buttons at bottom, centered */
    int btn_y = win_h - 58;
    int center_x = win_w / 2;
    
    sys_ctrl_set_prop(form, ID_PREV, PROP_X, center_x - 47);
    sys_ctrl_set_prop(form, ID_PREV, PROP_Y, btn_y);
    
    sys_ctrl_set_prop(form, ID_NEXT, PROP_X, center_x + 25);
    sys_ctrl_set_prop(form, ID_NEXT, PROP_Y, btn_y);
    
    sys_ctrl_set_prop(form, ID_FULLSCREEN, PROP_X, center_x - 20);
    sys_ctrl_set_prop(form, ID_FULLSCREEN, PROP_Y, btn_y - 9);
}

static void navigate_dir(imgview_state_t *state, int delta) {
    const char *slash;
    char dir[IMGVIEW_PATH_MAX];
    char new_path[IMGVIEW_PATH_MAX];
    int dir_len;
    int total;
    int idx = -1;

    slash = strrchr(state->image_path, '/');
    if (!slash || slash == state->image_path) return;

    dir_len = slash - state->image_path;
    if (dir_len == 2 && state->image_path[1] == ':') dir_len++;
    if (dir_len <= 0 || dir_len >= (int)sizeof(dir)) return;
    for (int i = 0; i < dir_len; i++) dir[i] = state->image_path[i];
    dir[dir_len] = '\0';

    total = gather_images(state, dir);
    if (total == 0) return;

    for (int i = 0; i < total; i++) {
        if (strcasecmp(state->entries[i].name, slash + 1) == 0) {
            idx = i;
            break;
        }
    }

    if (idx == -1) {
        idx = delta > 0 ? 0 : total - 1;
    } else {
        idx = delta > 0 ? (idx + 1) % total : (idx - 1 + total) % total;
    }

    int length = snprintf(new_path, sizeof(new_path), "%s%s%s",
                          dir, dir[dir_len - 1] == '/' ? "" : "/",
                          state->entries[idx].name);
    if (length > 0 && length < (int)sizeof(new_path))
        set_current_image(state, new_path);
}

static void imgview_init(void *form, void *userdata) {
    imgview_state_t *state = userdata;
    state->form = form;
    state->fullscreen = 0;
    state->fs_form = NULL;
    state->base_w = state->auto_w = ((gui_form_t *)form)->win.w;
    state->base_h = state->auto_h = ((gui_form_t *)form)->win.h;

    ctrl_set_image(form, ID_FULLSCREEN, "C:/OSLET/ICONS/VIEWER.ICO");
    ctrl_set_image(form, ID_PREV, "C:/OSLET/ICONS/ARL.ICO");
    ctrl_set_image(form, ID_NEXT, "C:/OSLET/ICONS/ARR.ICO");

    update_layout(form);

    /* Load image from launch arguments if provided */
    char args[256];
    if (sys_getargs(args, sizeof(args)) && args[0]) {
        set_current_image(state, args);
    }
}

static void imgview_resize(void *form, void *userdata) {
    imgview_state_t *state = userdata;
    gui_form_t *f = form;

    if (f->win.w != state->auto_w || f->win.h != state->auto_h) {
        state->base_w = state->auto_w = f->win.w;
        state->base_h = state->auto_h = f->win.h;
    }
    update_layout(form);
}

static int imgview_event(void *form, const sys_win_event_t *event, void *userdata) {
    imgview_state_t *state = userdata;

    if (event->type == SYS_WIN_EVENT_CLOSE && form == state->fs_form) {
        exit_fullscreen(state);
        return 0;
    }

    if (form != state->form || event->type != SYS_WIN_EVENT_CONTROL) return 0;

    if (event->id == ID_PICTURE) {
        char new_path[IMGVIEW_PATH_MAX];
        char initial[IMGVIEW_PATH_MAX] = "C:/" IMGVIEW_FILE_FILTER;
        if (state->image_path[0]) {
            strncpy(initial, state->image_path, sizeof(initial) - 1);
            initial[sizeof(initial) - 1] = '\0';
            char *slash = strrchr(initial, '/');
            if (slash && slash >= initial + 2) {
                *(slash + 1) = '\0';
                if (strlen(initial) + strlen(IMGVIEW_FILE_FILTER) < sizeof(initial))
                    strcat(initial, IMGVIEW_FILE_FILTER);
            } else {
                strcpy(initial, "C:/" IMGVIEW_FILE_FILTER);
            }
        }
        if (gui_show_path_dialog_filtered("Open", initial, IMGVIEW_FILE_FILTER,
                                          new_path, sizeof(new_path)))
            set_current_image(state, new_path);
    } else if (event->id == ID_NEXT || event->id == ID_PREV) {
        navigate_dir(state, event->id == ID_NEXT ? 1 : -1);
    } else if (event->id == ID_FULLSCREEN) {
        toggle_fullscreen(state);
    }

    return 0;
}

static void imgview_tick(void *form, void *userdata) {
    imgview_state_t *state = userdata;
    int k = 0;
    (void)form;

    if (state->fullscreen && state->fs_form) {
        if (sys_win_is_focused(state->fs_form)) {
            k = sys_get_key_nonblock();
        }
    } else if (state->form && sys_win_is_focused(state->form)) {
        k = sys_get_key_nonblock();
    }

    if (animated(state) && (int32_t)(sys_uptime() - state->next_frame) >= 0) {
        state->frame = (state->frame + 1) % state->gif.frames;
        uint16_t delay = state->gif.delay[state->frame];
        state->next_frame = sys_uptime() + (delay < 2 ? 10 : delay);
        draw_current_image(state);
    }

    if (k == KEY_LEFT) {
        navigate_dir(state, -1);
    } else if (k == KEY_RIGHT) {
        navigate_dir(state, 1);
    } else if (k == '\n' || k == '\r') {
        toggle_fullscreen(state);
    } else if (k == KEY_ESC) {
        if (state->fullscreen) exit_fullscreen(state);
    }
}

static void imgview_cleanup(void *form, void *userdata) {
    imgview_state_t *state = userdata;
    (void)form;

    sys_gfx_gif_info("", &state->gif);
    if (state->fs_form) {
        gix_app_destroy_window(state->fs_form);
        state->fs_form = NULL;
    }
}

__attribute__((section(".entry"), used))
void _start(void) {
    static imgview_state_t state;
    static gix_app_desc_t app = {
        .title = "Image Viewer",
        .icon_path = "C:/OSLET/ICONS/VIEWER.ICO",
        .x = 240,
        .y = 87,
        .w = 400,
        .h = 366,
        .resizable = 1,
        .controls = Form1_controls,
        .control_count = sizeof(Form1_controls) / sizeof(Form1_controls[0]),
        .on_init = imgview_init,
        .on_resize = imgview_resize,
        .on_event = imgview_event,
        .on_tick = imgview_tick,
        .on_cleanup = imgview_cleanup,
        .userdata = &state
    };

    if (oslet_display_init() != 0) {
        sys_win_msgbox("Unable to query display dimensions.", "OK", "Image Viewer");
        sys_exit();
        return;
    }
    app.x = (WM_SCREEN_WIDTH - app.w) / 2;
    app.y = (WM_SCREEN_HEIGHT - app.h) / 2;
    fullscreen_controls[0].w = WM_SCREEN_WIDTH;
    fullscreen_controls[0].h = WM_SCREEN_HEIGHT;
    gix_app_run(&app);
}
