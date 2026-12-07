#include "../../syscall.h"
#include "../../lib/app.h"
#include "../../lib/gix_app.h"
#include "../../lib/display.h"

OSLET_APP("Clock", OSLET_KIND_GIX, "C:/OSLET/ICONS/CLOCK.ICO", OSLET_APP_FLAG_NONE);

#define WIN_W 120
#define WIN_H 140
#define ID_CLOCK 1

static gui_control_t clock_controls[] = {
    { .type = CTRL_CLOCK, .id = ID_CLOCK, .x = 5, .y = 5, .w = 110, .h = 110, .bg = -1 }
};

static uint32_t last_clock_tick = 0;
static int clock_tick_initialized = 0;

static void update_clock_size(void *form, void *userdata) {
    (void)userdata;
    gui_form_t *f = form;
    int clock_w = f->win.w - 10;
    int clock_h = f->win.h - 30;
    
    if (clock_w < 60) clock_w = 60;
    if (clock_h < 60) clock_h = 60;
    
    sys_ctrl_set_prop(form, ID_CLOCK, PROP_W, clock_w);
    sys_ctrl_set_prop(form, ID_CLOCK, PROP_H, clock_h);
}

static void clock_tick(void *form, void *userdata) {
    (void)userdata;
    gui_form_t *f = form;
    if (f->win.is_minimized) return;

    uint32_t now = sys_uptime();
    if (!clock_tick_initialized) {
        clock_tick_initialized = 1;
        last_clock_tick = now;
    } else if ((uint32_t)(now - last_clock_tick) < 100) {
        return;
    }

    last_clock_tick = now;
    sys_win_redraw_control(f, ID_CLOCK);
}

__attribute__((section(".entry"), used))
void _start(void) {
    static gix_app_desc_t app = {
        .title = "Clock",
        .icon_path = "C:/OSLET/ICONS/CLOCK.ICO",
        .x = 520,
        .y = 0,
        .w = WIN_W,
        .h = WIN_H,
        .resizable = 1,
        .controls = clock_controls,
        .control_count = 1,
        .on_init = update_clock_size,
        .on_resize = update_clock_size,
        .on_tick = clock_tick
    };

    if (oslet_display_init() != 0) {
        sys_win_msgbox("Unable to query display dimensions.", "OK", "Clock");
        sys_exit();
        return;
    }
    app.x = disp_width - WIN_W;
    gix_app_run(&app);
}
