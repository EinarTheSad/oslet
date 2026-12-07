#include "../syscall.h"
#include "../win/wm_config.h"
#include "../lib/wallpaper.h"
#include "../lib/rect.h"
#include "../lib/stdlib.h"
#include "../lib/string.h"
#include "../lib/ini.h"
#include "../lib/palette.h"
#include "../lib/fonts.h"
#include "../lib/app.h"
#include "../lib/display.h"
#include "progman.h"
#include "cpl_screen.h"

OSLET_APP("Desktop", OSLET_KIND_DESKTOP, "C:/OSLET/ICONS/OSLET.ICO", OSLET_APP_FLAG_NONE);
#define TASKBAR_Y (WM_SCREEN_HEIGHT - WM_TASKBAR_HEIGHT)
#define SETTINGS_PATH "C:/OSLET/SYSTEM.INI"
#define DEFAULT_PALETTE_PATH "C:/OSLET/oslet.pal"
#define MAX_TASKBAR_BUTTONS 16
#define KEY_ALT_TAB 0xC0
#define KEY_ALT_RELEASE 0xC1

typedef struct {
    uint8_t color;
    char wallpaper[128];
    uint8_t wallpaper_mode; /* 0=center, 1=stretch, 2=tile */
    uint8_t volume; /* 0..100, imported from [SOUND] VOL */
} desktop_settings_t;

typedef struct {
    int x, y, w, h;
    int pressed;
    char label[32];
    char icon_path[128];
    char action[64]; /* progman module name to launch */
    uint8_t bg_color;  /* Button background color */
} taskbar_button_t;

static taskbar_button_t taskbar_buttons[MAX_TASKBAR_BUTTONS];
static int taskbar_button_count = 0; 

extern const progmod_t startman_module;
extern const progmod_t textmode_module;
extern const progmod_t cpl_theme_module;
extern const progmod_t cpl_screen_module;
extern const progmod_t cpl_boot_module;
extern const progmod_t cpl_palette_module;
extern const progmod_t shutdown_module;
extern const progmod_t volume_module;

desktop_settings_t settings;  /* Global - cpanel needs access */
usr_bmf_font_t font_b;
usr_bmf_font_t font_n;
sys_time_t current = {0};

/* Cached wallpaper for fast redraw (center mode only) */
static gfx_cached_bmp_t cached_wallpaper = {0};
static int wallpaper_x = 0;
static int wallpaper_y = 0;
static int desktop_layout_width;
static int desktop_layout_height;

static int taskbar_add_button(const char *icon_path, const char *action) {
    if (taskbar_button_count >= MAX_TASKBAR_BUTTONS) return -1;
    int idx = taskbar_button_count++;
    taskbar_buttons[idx].w = 21;
    taskbar_buttons[idx].h = 21;
    taskbar_buttons[idx].pressed = 0;
    taskbar_buttons[idx].label[0] = '\0';
    taskbar_buttons[idx].bg_color = 0;  /* 0 = use theme button_color */
    
    if (icon_path) {
        int i = 0;
        while (icon_path[i] && i < 127) {
            taskbar_buttons[idx].icon_path[i] = icon_path[i];
            i++;
        }
        taskbar_buttons[idx].icon_path[i] = '\0';
    } else {
        taskbar_buttons[idx].icon_path[0] = '\0';
    }
    if (action) {
        int i = 0;
        while (action[i] && i < 63) {
            taskbar_buttons[idx].action[i] = action[i];
            i++;
        }
        taskbar_buttons[idx].action[i] = '\0';
    } else {
        taskbar_buttons[idx].action[0] = '\0';
    }

    /* Layout buttons horizontally after the start button */
    if (taskbar_button_count > 1) {
        int x = taskbar_buttons[0].x + taskbar_buttons[0].w + 3;
        for (int i = 1; i < taskbar_button_count; i++) {
            taskbar_buttons[i].x = x;
            taskbar_buttons[i].y = TASKBAR_Y + 3;
            x += taskbar_buttons[i].w + 3;
        }
    }
    return idx;
} 
static int last_clock_hour = -1;
static int last_clock_minute = -1;
static uint32_t last_clock_update_tick = 0;
static int clock_update_initialized = 0;
/* Sound icon state for the little speaker left of the clock */
static int sound_icon_pressed = 0;

/* Parse INI file and load desktop settings */
static void load_settings(void) {
    /* Set defaults */
    settings.color = 7;
    settings.wallpaper[0] = '\0';
    settings.wallpaper_mode = 0; /* center by default */
    settings.volume = 66; /* match default used by volume control */

    char *buffer = ini_read_file(SETTINGS_PATH);
    if (!buffer) return;

    ini_parser_t ini;
    ini_init(&ini, buffer);

    settings.color = (uint8_t)ini_get_color(&ini, "DESKTOP", "COLOR", settings.color);

    const char *val = ini_get(&ini, "DESKTOP", "WALLPAPER");
    if (val && val[0] != '\0') {
        int i = 0;
        while (val[i] && i < 127) {
            settings.wallpaper[i] = val[i];
            i++;
        }
        settings.wallpaper[i] = '\0';
    }

    val = ini_get(&ini, "DESKTOP", "MODE");
    if (val) {
        int mode = atoi(val);
        if (mode == 1) {
            settings.wallpaper_mode = 1;
        } else if (mode == 2) {
            settings.wallpaper_mode = 2;
        } else {
            settings.wallpaper_mode = 0;
        }
    }

    sys_theme_t *theme = sys_win_get_theme();
    theme->bg_color = (uint8_t)ini_get_color(&ini, "THEME", "BG_COLOR", theme->bg_color);
    theme->titlebar_color = (uint8_t)ini_get_color(&ini, "THEME", "TITLEBAR_COLOR", theme->titlebar_color);
    theme->titlebar_inactive = (uint8_t)ini_get_color(&ini, "THEME", "TITLEBAR_INACTIVE", theme->titlebar_inactive);
    theme->frame_dark = (uint8_t)ini_get_color(&ini, "THEME", "FRAME_DARK", theme->frame_dark);
    theme->frame_light = (uint8_t)ini_get_color(&ini, "THEME", "FRAME_LIGHT", theme->frame_light);
    theme->frame_shine = (uint8_t)ini_get_color(&ini, "THEME", "FRAME_SHINE", theme->frame_shine);
    theme->text_color = (uint8_t)ini_get_color(&ini, "THEME", "TEXT_COLOR", theme->text_color);
    theme->control_color = (uint8_t)ini_get_color(&ini, "THEME", "CONTROL_COLOR", theme->control_color);
    theme->desktop_icon_text_color = (uint8_t)ini_get_color(&ini, "THEME", "DESKTOP_ICON_TEXT_COLOR", theme->desktop_icon_text_color);
    theme->highlight_color = (uint8_t)ini_get_color(&ini, "THEME", "HIGHLIGHT_COLOR", theme->highlight_color);
    theme->hover_color = (uint8_t)ini_get_color(&ini, "THEME", "HOVER_COLOR", theme->hover_color);
    theme->button_color = (uint8_t)ini_get_color(&ini, "THEME", "BUTTON_COLOR", theme->button_color);
    theme->taskbar_color = (uint8_t)ini_get_color(&ini, "THEME", "TASKBAR_COLOR", theme->taskbar_color);
    theme->start_button_color = (uint8_t)ini_get_color(&ini, "THEME", "START_BUTTON_COLOR", theme->start_button_color);
    settings.volume = (uint8_t)ini_get_int(&ini, "SOUND", "VOL", settings.volume);
    free(buffer);
}

static void load_palette_settings(void) {
    char palette_path[256] = DEFAULT_PALETTE_PATH;
    char *buffer = ini_read_file(SETTINGS_PATH);
    if (buffer) {
        ini_parser_t ini;
        ini_init(&ini, buffer);
        const char *val = ini_get(&ini, "PALETTE", "FILE");
        if (val && val[0] != '\0') {
            int i = 0;
            while (val[i] && i < 255) {
                palette_path[i] = val[i];
                i++;
            }
            palette_path[i] = '\0';
        }
        free(buffer);
    }

    uint8_t palette[16][3];
    if (palette_parse_pal(palette_path, palette) != 0 &&
        palette_load_default_file(DEFAULT_PALETTE_PATH, palette) != 0) {
        palette_set_default(palette);
    }

    sys_gfx_set_palette_data(palette);
}

static void cache_wallpaper(void) {
    if (settings.wallpaper[0] == '\0') return;

    int x = 0, y = 0;
    if (wallpaper_cache(settings.wallpaper, &cached_wallpaper, &x, &y, settings.wallpaper_mode) != 0) {
        cached_wallpaper.data = 0;
        return;
    }
    wallpaper_x = x;
    wallpaper_y = y;
}

static void draw_wallpaper(void) {
    if (settings.wallpaper[0] == '\0') return;
    if (!cached_wallpaper.data) return;

    if (settings.wallpaper_mode == 2) {
        /* tile mode: repeat the cached bitmap to cover entire screen */
        int bw = cached_wallpaper.width;
        int bh = cached_wallpaper.height;
        if (bw > 0 && bh > 0) {
            for (int yy = 0; yy < WM_SCREEN_HEIGHT; yy += bh) {
                for (int xx = 0; xx < WM_SCREEN_WIDTH; xx += bw) {
                    wallpaper_draw(&cached_wallpaper, xx, yy);
                }
            }
        }
    } else {
        /* center or stretch behave as before */
        wallpaper_draw(&cached_wallpaper, wallpaper_x, wallpaper_y);
    }
}

static void prog_register_all(void) {
    progman_register(&startman_module);
    progman_register(&textmode_module);
    progman_register(&cpl_theme_module);
    progman_register(&cpl_palette_module);
    progman_register(&cpl_screen_module);
    progman_register(&cpl_boot_module);
    progman_register(&shutdown_module);
    progman_register(&volume_module);
}

static void start_init(void) {
    /* Initialize start button as index 0 */
    taskbar_button_count = 1;
    taskbar_buttons[0].x = 3;
    taskbar_buttons[0].y = TASKBAR_Y + 3;
    taskbar_buttons[0].w = 57;
    taskbar_buttons[0].h = 21;
    taskbar_buttons[0].pressed = 0;
    taskbar_buttons[0].bg_color = 0;  /* Will use theme start_button_color */
    
    /* Copy label */
    size_t i = 0;
    const char *label = "Start";
    while (i < sizeof(taskbar_buttons[0].label)-1 && label[i]) {
        taskbar_buttons[0].label[i] = label[i];
        i++;
    }
    taskbar_buttons[0].label[i] = '\0';
    
    taskbar_buttons[0].action[0] = '\0';
    
    /* Copy icon path */
    i = 0;
    const char *icon = "C:/OSLET/ICONS/LET.ICO";
    while (i < sizeof(taskbar_buttons[0].icon_path)-1 && icon[i]) {
        taskbar_buttons[0].icon_path[i] = icon[i];
        i++;
    }
    taskbar_buttons[0].icon_path[i] = '\0';
} 

static void clock_draw(void) {
    sys_theme_t *theme = sys_win_get_theme();
    sys_gfx_fillrect(WM_SCREEN_WIDTH-39, TASKBAR_Y + 9, 34, 11, theme->taskbar_color);
    usr_bmf_printf(WM_SCREEN_WIDTH-38, TASKBAR_Y + 10, &font_n, 12, theme->text_color, "%02u:%02u", current.hour, current.minute);
    last_clock_hour = current.hour;
    last_clock_minute = current.minute;
}

static void clock_refresh(void) {
    sys_get_time(&current);
    clock_draw();
}

static int clock_update(void) {
    uint32_t now = sys_uptime();
    if (!clock_update_initialized) {
        clock_update_initialized = 1;
        last_clock_update_tick = now;
    } else if ((uint32_t)(now - last_clock_update_tick) < 100) {
        return 0;
    }

    last_clock_update_tick = now;
    sys_get_time(&current);
    if (current.hour != last_clock_hour || current.minute != last_clock_minute) {
        clock_draw();
        sys_win_mark_dirty_rect(WM_SCREEN_WIDTH-60, TASKBAR_Y + 3, 57, 21);
        return 1;
    }
    return 0;
}

static void taskbar_draw(void) {
    sys_theme_t *theme = sys_win_get_theme();
    sys_gfx_fillrect(0, TASKBAR_Y, WM_SCREEN_WIDTH, WM_TASKBAR_HEIGHT, theme->taskbar_color);
    sys_gfx_line(0, TASKBAR_Y, WM_SCREEN_WIDTH, TASKBAR_Y, theme->frame_shine);

    sys_gfx_rect(WM_SCREEN_WIDTH-60, TASKBAR_Y + 3, 57, 21, theme->frame_dark);
    sys_gfx_line(WM_SCREEN_WIDTH-59, TASKBAR_Y + 23, WM_SCREEN_WIDTH-4, TASKBAR_Y + 23, theme->frame_shine);
    sys_gfx_line(WM_SCREEN_WIDTH-4, TASKBAR_Y + 4, WM_SCREEN_WIDTH-4, TASKBAR_Y + 23, theme->frame_shine);

    for (int i = 0; i < taskbar_button_count; i++) {
        taskbar_button_t *b = &taskbar_buttons[i];
        const char *label = b->label[0] ? b->label : NULL;
        const char *icon = b->icon_path[0] ? b->icon_path : NULL;
        
        /* Determine button color: Start button uses start_button_color, others use button_color */
        uint8_t btn_color = (i == 0) ? theme->start_button_color : 
                            (b->bg_color != 0) ? b->bg_color : theme->button_color;
        
        /* Use unified syscall for button rendering */
        sys_win_draw_taskbar_button(b->x, b->y, b->w, b->h, icon, label, b->pressed, btn_color);
    }

    /* Volume control applet icon */
    int sx = WM_SCREEN_WIDTH - 61;
    int sy = TASKBAR_Y + 3;
    int sw = 21;
    int sh = 21;
    int ix = sx + (sw - 16) / 2 + 1;
    int iy = sy + (sh - 16) / 2 + 1;
    sys_gfx_load_bmp("C:/OSLET/ICONS/snd.ico", ix, iy);
} 

static int taskbar_click(int mx, int my, unsigned char mb, int *state_changed) {
    static unsigned char last_mb = 0;
    int clicked_idx = -1;
    int change = 0;

    for (int i = 0; i < taskbar_button_count; i++) {
        taskbar_button_t *b = &taskbar_buttons[i];
        int old_pressed = b->pressed;

        if (mx >= b->x && mx < b->x + b->w &&
            my >= b->y && my < b->y + b->h) {

            if (mb & 1) {
                b->pressed = 1;
            } else if ((last_mb & 1) && !(mb & 1)) {
                b->pressed = 0;
                clicked_idx = i;
            }
        } else {
            if (!(mb & 1)) {
                b->pressed = 0;
            }
        }

        if (old_pressed != b->pressed) change = 1;
    }

    /* Sound icon (right side, left of clock) - separate from taskbar_buttons[] */
    {
        int sx = WM_SCREEN_WIDTH - 61;
        int sy = TASKBAR_Y + 3;
        int sw = 21;
        int sh = 21;
        int old = sound_icon_pressed;
        int sound_clicked = 0;

        if (mx >= sx && mx < sx + sw && my >= sy && my < sy + sh) {
            if (mb & 1) {
                sound_icon_pressed = 1;
            } else if ((last_mb & 1) && !(mb & 1)) {
                sound_icon_pressed = 0;
                sound_clicked = 1;
            }
        } else {
            if (!(mb & 1)) sound_icon_pressed = 0;
        }

        if (old != sound_icon_pressed) change = 1;

        if (sound_clicked) {
            /* Launch or restore the Volume module (same behavior as other taskbar items) */
            if (!progman_is_running("Volume")) {
                progman_launch("Volume");
            } else {
                int found = 0;
                int count = progman_get_running_count();
                for (int i = 0; i < count; i++) {
                    prog_instance_t *other = progman_get_instance(i);
                    if (!other || !other->module) continue;
                    if (strcmp(other->module->name, "Volume") != 0) continue;

                    if (other->window_count > 0 && other->windows[0]) {
                        sys_win_restore_form(other->windows[0]);
                        found = 1;
                        break;
                    }
                }

                if (!found) progman_launch("Volume");
            }
        }
    }

    if (change) *state_changed = 1;
    last_mb = mb;
    return clicked_idx;
} 

static void desktop_redraw(void) {
    sys_win_force_full_redraw();
    (void)sys_win_check_redraw();
    sys_gfx_fillrect(0, 0, WM_SCREEN_WIDTH, TASKBAR_Y, settings.color);
    draw_wallpaper();
    taskbar_draw();
    clock_refresh();
    sys_win_invalidate_icons();
    sys_win_redraw_all();
}

int desktop_refresh_display(void) {
    if (oslet_display_init() != 0) return -1;
    if (desktop_layout_width == WM_SCREEN_WIDTH &&
        desktop_layout_height == WM_SCREEN_HEIGHT) return 0;
    desktop_layout_width = WM_SCREEN_WIDTH;
    desktop_layout_height = WM_SCREEN_HEIGHT;
    if (cached_wallpaper.data) {
        sys_gfx_free_cached(&cached_wallpaper);
        cached_wallpaper.data = 0;
    }
    cache_wallpaper();
    for (int i = 0; i < taskbar_button_count; ++i)
        taskbar_buttons[i].y = TASKBAR_Y + 3;
    sys_win_force_full_redraw();
    return 1;
}

void desktop_present_display(void) {
    int mx, my;
    unsigned char buttons;
    desktop_redraw();
    sys_get_mouse_state(&mx, &my, &buttons);
    sys_mouse_draw_cursor(mx, my, 1);
    sys_gfx_swap();
}

/* Called by cpanel */
void desktop_apply_settings(uint8_t color, const char *wallpaper, uint8_t wallpaper_mode) {
    int wallpaper_changed = strcmp(settings.wallpaper, wallpaper) != 0;
    int mode_changed = (settings.wallpaper_mode != wallpaper_mode);

    settings.color = color;
    settings.wallpaper_mode = wallpaper_mode;
    strncpy(settings.wallpaper, wallpaper, sizeof(settings.wallpaper) - 1);

    /* Recache if wallpaper path or mode changed */
    if (wallpaper_changed || mode_changed) {
        if (cached_wallpaper.data) {
            sys_gfx_free_cached(&cached_wallpaper);
            cached_wallpaper.data = 0;
        }
        cache_wallpaper();
        /* Force full redraw to prevent stale window backgrounds */
        sys_win_force_full_redraw();
    }

    desktop_redraw();
}

static void desktop_redraw_rect(int x, int y, int w, int h) {
    /* Keep original rect to detect taskbar overlap */
    int orig_y = y, orig_h = h;
    int taskbar_dirty = 0;

    /* If the dirty rect intersects the taskbar area, mark taskbar as dirty */
    if (orig_y < WM_SCREEN_HEIGHT && (orig_y + orig_h) > TASKBAR_Y) {
        taskbar_dirty = 1;
    }

    /* Clip to desktop area (above taskbar) */
    if (y + h > TASKBAR_Y) h = TASKBAR_Y - y;
    if (y < 0) { h += y; y = 0; }
    if (x < 0) { w += x; x = 0; }

    /* Redraw desktop portion (if any) */
    if (w > 0 && h > 0) {
        sys_gfx_fillrect(x, y, w, h, settings.color);

        /* Redraw wallpaper portion */
        if (settings.wallpaper[0] != '\0' && cached_wallpaper.data) {
            if (settings.wallpaper_mode == 1) {
                wallpaper_draw_partial(&cached_wallpaper, x, y, x, y, w, h);
            } else if (settings.wallpaper_mode == 2) {
                /* Tile mode: repeat template only within dirty rectangle */
                int bw = cached_wallpaper.width;
                int bh = cached_wallpaper.height;
                if (bw > 0 && bh > 0) {
                    int start_x = x - (x % bw);
                    if (start_x > x) start_x -= bw;
                    int start_y = y - (y % bh);
                    if (start_y > y) start_y -= bh;
                    for (int ty = start_y; ty < y + h; ty += bh) {
                        for (int tx = start_x; tx < x + w; tx += bw) {
                            int sx = 0;
                            int sy = 0;
                            int dw = bw;
                            int dh = bh;
                            int dx = tx;
                            int dy = ty;
                            if (dx < x) { sx = x - dx; dw -= sx; dx = x; }
                            if (dy < y) { sy = y - dy; dh -= sy; dy = y; }
                            if (dx + dw > x + w) dw = x + w - dx;
                            if (dy + dh > y + h) dh = y + h - dy;
                            if (dw > 0 && dh > 0) {
                                wallpaper_draw_partial(&cached_wallpaper, dx, dy, sx, sy, dw, dh);
                            }
                        }
                    }
                }
            } else {
                /* Center mode: draw partial wallpaper if it intersects the dirty rect */
                int ix, iy, iw, ih;
                if (rect_intersect(x, y, w, h,
                                   wallpaper_x, wallpaper_y, cached_wallpaper.width, cached_wallpaper.height,
                                   &ix, &iy, &iw, &ih)) {
                    int src_x = ix - wallpaper_x;
                    int src_y = iy - wallpaper_y;
                    wallpaper_draw_partial(&cached_wallpaper, ix, iy, src_x, src_y, iw, ih);
                }
            }
        }
    }

    /* If the original dirty rect touched the taskbar, redraw it now so the
       desktop/taskbar (including the clock) is painted before windows are
       composited on top. */
    if (taskbar_dirty) {
        taskbar_draw();
        clock_draw();
    }

    sys_win_invalidate_icons();

    /* Redraw windows overlapping the desktop dirty rect */
    if (w > 0 && h > 0) {
        sys_win_mark_dirty_rect(x, y, w, h);
    }

    /* Also ensure windows overlapping the taskbar area are redrawn */
    if (taskbar_dirty) {
        sys_win_mark_dirty_rect(0, TASKBAR_Y, WM_SCREEN_WIDTH, WM_TASKBAR_HEIGHT);
    }
}

static int desktop_deselect_minimized_icons(void) {
    prog_instance_t *inst;
    int min_x = WM_SCREEN_WIDTH;
    int min_y = WM_SCREEN_HEIGHT;
    int max_x = 0;
    int max_y = 0;
    int changed = 0;

    PROGMAN_FOREACH_RUNNING(inst) {
        for (int j = 0; j < inst->window_count; j++) {
            gui_form_t *form = (gui_form_t*)inst->windows[j];
            if (!form || !form->win.is_minimized) continue;
            if (form->win.minimized_icon_id == -1 || !form->controls) continue;

            gui_control_t *ctrl = sys_win_get_control(form, form->win.minimized_icon_id);
            if (!ctrl || !ctrl->icon.checked) continue;

            ctrl->icon.checked = 0;

            int x = ctrl->x - 15;
            int y = ctrl->y - 15;
            int w = WM_ICON_SLOT_WIDTH + 30;
            int h = WM_ICON_SLOT_HEIGHT + 30;
            if (x < min_x) min_x = x;
            if (y < min_y) min_y = y;
            if (x + w > max_x) max_x = x + w;
            if (y + h > max_y) max_y = y + h;
            changed = 1;
        }
    }

    if (!changed) return 0;

    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x > WM_SCREEN_WIDTH) max_x = WM_SCREEN_WIDTH;
    if (max_y > WM_SCREEN_HEIGHT) max_y = WM_SCREEN_HEIGHT;
    desktop_redraw_rect(min_x, min_y, max_x - min_x, max_y - min_y);
    return 1;
}

static void pump_all_program_events(int mx, int my, unsigned char mb) {
    prog_instance_t *inst;
    static unsigned char last_desktop_mouse_buttons = 0;
    
    /* Determine which window is topmost at the mouse position */
    gui_form_t *topmost = sys_wm_get_topmost_at(mx, my);
    int button_pressed = (mb & 1) && !(last_desktop_mouse_buttons & 1);
    last_desktop_mouse_buttons = mb;

    if (topmost == NULL && button_pressed) {
        desktop_deselect_minimized_icons();
    }
    
    PROGMAN_FOREACH_RUNNING(inst) {
        for (int j = 0; j < inst->window_count; j++) {
            void *form = inst->windows[j];
            if (!form) continue;

            /* Only process events for the topmost window, or windows that are currently dragging/resizing
               (they need to receive mouse move events even if another window is on top) */
            gui_form_t *gform = (gui_form_t*)form;
            int icon_dragging = 0;
            if (gform->win.is_minimized) {
                if (gform->win.minimized_icon_id != -1 && gform->controls) {
                    gui_control_t *ctrl = sys_win_get_control(gform, gform->win.minimized_icon_id);
                    if (ctrl && ctrl->icon.dragging) icon_dragging = 1;
                }
            }
            int should_process = (topmost == form) || sys_win_is_focused(form) || gform->dragging ||
                                 gform->resizing || icon_dragging ||
                                 gform->display_resize_pending;
            
            if (!should_process) continue;

            sys_win_event_t event;
            if (sys_win_pump_events(form, &event) != 0) continue;
            if (event.type != SYS_WIN_EVENT_NONE) {
                if (event.type == SYS_WIN_EVENT_CLOSE) {
                    progman_close(inst->instance_id);
                    desktop_redraw();
                    break;
                }

                int result = progman_route_event(form, &event);

                if (result == PROG_EVENT_CLOSE) {
                    progman_close(inst->instance_id);
                    desktop_redraw();
                    break;
                }

                if (event.type == SYS_WIN_EVENT_WINDOW_CHANGED ||
                    event.type == SYS_WIN_EVENT_RESIZE) {
                    /* Major window state change - full redraw */
                    desktop_redraw();
                }
            }
        }
    }
}

static void launch_or_restore_module(const char *name) {
    if (!name || !name[0]) return;

    if (!progman_is_running(name)) {
        progman_launch(name);
        desktop_redraw();
        return;
    }

    int count = progman_get_running_count();
    for (int i = 0; i < count; i++) {
        prog_instance_t *other = progman_get_instance(i);
        if (!other || !other->module) continue;
        if (strcmp(other->module->name, name) != 0) continue;

        if (other->window_count > 0 && other->windows[0]) {
            sys_win_restore_form(other->windows[0]);
            desktop_redraw();
            return;
        }
    }
}

static void desktop_handle_messages(void) {
    message_t msg;

    while (sys_recv_msg_nonblock(&msg) == 0) {
        char command[MSG_MAX_SIZE + 1];
        int len = msg.size < MSG_MAX_SIZE ? (int)msg.size : MSG_MAX_SIZE;

        for (int i = 0; i < len; i++)
            command[i] = msg.data[i];
        command[len] = '\0';

        if (strcmp(command, "OSLET:LAUNCH:Palette") == 0)
            launch_or_restore_module("Palette");
    }
}

__attribute__((section(".entry"), used))
void _start(void) {
    char args[16] = "";
    int from_text = sys_getargs(args, sizeof(args)) && strcmp(args, "/text") == 0;

    if (sys_gfx_enter() != 0) {
        sys_write("Could not restore the desktop display.\n");
        if (sys_spawn_async_args("C:/SHELL.ELF", "/d") <= 0)
            sys_write("Could not restart the shell.\n");
        sys_exit();
        return;
    }
    if (!from_text) {
        load_palette_settings();
        screen_restore_display();
        sys_mouse_center();
    }
    int display_info_status = oslet_display_init();
    desktop_layout_width = WM_SCREEN_WIDTH;
    desktop_layout_height = WM_SCREEN_HEIGHT;
    int mx = WM_SCREEN_WIDTH / 2;
    int my = WM_SCREEN_HEIGHT / 2;
    unsigned char mb;
    if (display_info_status != 0)
        sys_win_msgbox("Unable to query display dimensions; using 640x480 defaults.",
                       "OK", "Display");
    load_settings();
    cache_wallpaper();

    sys_gfx_fillrect(0, 0, WM_SCREEN_WIDTH, WM_SCREEN_HEIGHT, settings.color);
    draw_wallpaper();

    usr_bmf_import(&font_b, "C:/OSLET/FONTS/LSANS_B.BMF");
    usr_bmf_import(&font_n, "C:/OSLET/FONTS/LSANS.BMF");

    progman_init();
    prog_register_all();

    start_init();
    taskbar_add_button("C:/OSLET/ICONS/OFF.ICO", "Shutdown");
    sys_gfx_swap();

    if (sys_sound_detected()) {
        /* apply configured volume (0..100 -> 0..31) */
        uint8_t vol = settings.volume;
        uint8_t hw_vol;
        if (vol == 0) {
            hw_vol = 0;
        } else {
            hw_vol = (vol * 31 + 50) / 100;
            if (hw_vol == 0) hw_vol = 1;
        }
        sys_sound_set_volume(hw_vol, hw_vol);
        sys_sound_play_wav("C:/OSLET/SOUNDS/boot.wav");
    }

    taskbar_draw();
    clock_refresh();

    int exit_requested = 0;
    desktop_present_display();
    int taskbar_needs_redraw = 0;
    int gk = 0;

    while (!exit_requested) {
        int display_changed = desktop_refresh_display();
        if (display_changed < 0) {
            sys_win_msgbox("Unable to query display dimensions.", "OK", "Display");
            break;
        }
        if (display_changed) desktop_redraw();
        desktop_handle_messages();

        if (sys_take_textmode_request()) {
            progman_launch("Text Mode");
            continue;
        }

        clock_update();
        sys_get_mouse_state(&mx, &my, &mb);

        gk = sys_get_alt_key();
        if (gk == KEY_ALT_TAB) {
            sys_win_cycle_preview();
            desktop_redraw();
        }
        if (gk == KEY_ALT_RELEASE) {
            sys_win_cycle_commit();
            desktop_redraw();
        }

        /* Handle taskbar buttons */
        int button_state_changed = 0;
        int clicked_idx = taskbar_click(mx, my, mb, &button_state_changed);
        if (clicked_idx >= 0) {
            taskbar_button_t *btn = &taskbar_buttons[clicked_idx];
            if (clicked_idx == 0) {
                if (!progman_is_running("Start Manager")) {
                    progman_launch("Start Manager");
                } else {
                    /* Try to restore/focus an existing Start Manager window (prefer main instance if present) */
                    int found = 0;
                    int count = progman_get_running_count();
                    for (int i = 0; i < count; i++) {
                        prog_instance_t *other = progman_get_instance(i);
                        if (!other || !other->module) continue;
                        if (strcmp(other->module->name, "Start Manager") != 0) continue;

                        /* Prefer an instance that has an existing window */
                        if (other->window_count > 0 && other->windows[0]) {
                            sys_win_restore_form(other->windows[0]);
                            found = 1;
                            break;
                        }
                    }

                    if (!found) {
                        /* No suitable instance window found; start a new one */
                        progman_launch("Start Manager");
                    }
                }
            } else if (btn->action[0]) {
                /* Launch or restore the module named in btn->action */
                if (!progman_is_running(btn->action)) {
                    progman_launch(btn->action);
                } else {
                    int found = 0;
                    int count = progman_get_running_count();
                    for (int i = 0; i < count; i++) {
                        prog_instance_t *other = progman_get_instance(i);
                        if (!other || !other->module) continue;
                        if (strcmp(other->module->name, btn->action) != 0) continue;

                        if (other->window_count > 0 && other->windows[0]) {
                            sys_win_restore_form(other->windows[0]);
                            found = 1;
                            break;
                        }
                    }
                    if (!found) {
                        progman_launch(btn->action);
                    }
                }
            }
            taskbar_needs_redraw = 1;
        }

        if (button_state_changed) {
            taskbar_needs_redraw = 1;
        }

        if (taskbar_needs_redraw) {
            taskbar_draw();
            clock_draw();
            sys_win_mark_dirty_rect(0, TASKBAR_Y, WM_SCREEN_WIDTH, WM_TASKBAR_HEIGHT);
            taskbar_needs_redraw = 0;
        }

        progman_update_all();
        pump_all_program_events(mx, my, mb);

        /* Check if redraw is needed */
        int redraw_type = sys_win_check_redraw();
        if (redraw_type == 1) {
            /* Full redraw (window destroyed) */
            desktop_redraw();
        } else if (redraw_type == 2) {
            /* Partial redraw (window moved) */
            int dirty[4];
            sys_win_get_dirty_rect(dirty);
            desktop_redraw_rect(dirty[0], dirty[1], dirty[2], dirty[3]);
        }

        sys_get_mouse_state(&mx, &my, &mb);
        sys_mouse_draw_cursor(mx, my, 0);
        sys_gfx_swap();
        sys_sleep(10);
    }

    sys_gfx_exit();
    sys_exit();
}
