#include "compositor.h"
#include "window.h"
#include "icon.h"
#include "menu.h"
#include "bitmap.h"
#include "controls.h"
#include "theme.h"
#include "wm_config.h"
#include "wm.h"
#include "../drivers/graphics.h"
#include "../drivers/mouse.h"
#include "../mem/heap.h"

static void compositor_draw_controls(gui_form_t *form) {
    if (!form || form->win.is_minimized || !form->controls) return;
    
    /* Don't draw controls while actively resizing to avoid visual glitches */
    if (form->resizing) return;
    
    int y_offset = 20;
    if (form->menubar_enabled) {
        y_offset += menubar_get_height(&form->menubar);
    }
    for (int j = 0; j < form->ctrl_count; j++) {
        if (form->controls[j].type == CTRL_TEXTBOX) {
            form->controls[j].textbox.is_focused =
                (form->controls[j].id == form->focused_control_id) ? 1 : 0;
        }
        ctrl_draw_with_offset(&form->win, &form->controls[j], y_offset);
    }
}

static void compositor_draw_dropdowns(gui_form_t *form) {
    if (!form || form->win.is_minimized || !form->controls) return;
    int y_offset = 20;
    if (form->menubar_enabled) {
        y_offset += menubar_get_height(&form->menubar);
    }
    for (int j = 0; j < form->ctrl_count; j++) {
        if (form->controls[j].type == CTRL_DROPDOWN && form->controls[j].dropdown.dropdown_open) {
            win_draw_dropdown_list(&form->win, &form->controls[j], y_offset);
        }
    }
}

static gui_control_t *compositor_get_control_by_id(gui_form_t *form, int16_t id) {
    if (!form || !form->controls) return NULL;
    for (int j = 0; j < form->ctrl_count; j++) {
        if (form->controls[j].id == id) return &form->controls[j];
    }
    return NULL;
}

static int rects_intersect(int ax, int ay, int aw, int ah,
                             int bx, int by, int bw, int bh) {
    if (aw <= 0 || ah <= 0 || bw <= 0 || bh <= 0) return 0;
    if (ax + aw <= bx) return 0;
    if (bx + bw <= ax) return 0;
    if (ay + ah <= by) return 0;
    if (by + bh <= ay) return 0;
    return 1;
}

static int msgbox_above(window_manager_t *wm, int index) {
    for (int i = index + 1; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (form && form->win.is_visible && !form->win.is_minimized && form->msgbox)
            return 1;
    }
    return 0;
}

static gui_form_t *top_modal_msgbox(window_manager_t *wm) {
    for (int i = wm->count - 1; i >= 0; i--) {
        gui_form_t *form = wm->windows[i];
        if (form && form->win.is_visible && !form->win.is_minimized && form->msgbox)
            return form;
    }
    return NULL;
}

static void compositor_draw_form(gui_form_t *form, int is_focused) {
    if (form->msgbox) {
        win_msgbox_draw(form->msgbox, &form->win, is_focused);
        return;
    }
    win_draw_focused(&form->win, is_focused);
    if (!form->win.is_minimized && form->menubar_enabled)
        menubar_draw(&form->menubar, form->win.x, form->win.y, form->win.w);
    compositor_draw_controls(form);
}

void compositor_draw_all(window_manager_t *wm) {
    mouse_restore();

    /* Recompose the windows beneath a modal, then draw the modal last. */
    gui_form_t *modal = top_modal_msgbox(wm);

    /* A pending full redraw belongs to the desktop, which repaints the
       wallpaper/taskbar before asking the compositor to layer windows. */
    if (!wm->needs_full_redraw && wm->dirty_w > 0 && wm->dirty_h > 0) {
        /* Partial redraw: only draw items overlapping the dirty rect */
        int dx = wm->dirty_x;
        int dy = wm->dirty_y;
        int dw = wm->dirty_w;
        int dh = wm->dirty_h;

        /* Determine lowest z-index that must be updated.
           If any window intersects the dirty rect, we must redraw that
           window and every window above it to preserve z-order (so
           higher windows redraw over lower ones). Compute the minimal
           index and draw from there up to the top. */
        int min_index_to_draw = wm->count; /* if unchanged, nothing to draw */
        for (int i = 0; i < wm->count; i++) {
            gui_form_t *form = wm->windows[i];
            if (!form || !form->win.is_visible || form == modal) continue;

            if (form->win.is_minimized) {
                int ix = 0, iy = 0, iw = 0, ih = 0;
                int has_icon = 0;
                if (form->win.minimized_icon_id != -1 && form->controls) {
                    for (int j = 0; j < form->ctrl_count; j++) {
                        gui_control_t *ctrl = &form->controls[j];
                        if (ctrl->type == CTRL_ICON && ctrl->id == form->win.minimized_icon_id) {
                            icon_geometry_t geometry;
                            icon_get_geometry(ctrl, ctrl->x, ctrl->y, &geometry);
                            ix = geometry.x;
                            iy = geometry.y;
                            iw = geometry.w;
                            ih = geometry.h;
                            has_icon = 1;
                            break;
                        }
                    }
                }
                if (has_icon && rects_intersect(dx, dy, dw, dh, ix, iy, iw, ih)) {
                    if (i < min_index_to_draw) min_index_to_draw = i;
                }
            } else {
                if (rects_intersect(dx, dy, dw, dh,
                                    form->win.x - WM_BG_MARGIN,
                                    form->win.y - WM_BG_MARGIN,
                                    form->win.w + (WM_BG_MARGIN * 2),
                                    form->win.h + (WM_BG_MARGIN * 2))) {
                    if (i < min_index_to_draw) min_index_to_draw = i;
                }
            }
        }

        gfx_set_clip_rect(dx, dy, dw, dh);

        if (min_index_to_draw < wm->count) {
            for (int i = min_index_to_draw; i < wm->count; i++) {
                gui_form_t *form = wm->windows[i];
                if (!form || !form->win.is_visible || form == modal) continue;

                if (form->win.is_minimized) {
                    if (form->win.minimized_icon_id != -1 && form->controls) {
                        for (int j = 0; j < form->ctrl_count; j++) {
                            gui_control_t *ctrl = &form->controls[j];
                            if (ctrl->type == CTRL_ICON && ctrl->id == form->win.minimized_icon_id) {
                                icon_geometry_t geometry;
                                icon_get_geometry(ctrl, ctrl->x, ctrl->y, &geometry);
                                int ix = geometry.x;
                                int iy = geometry.y;
                                int iw = geometry.w;
                                int ih = geometry.h;
                                if (rects_intersect(dx, dy, dw, dh, ix, iy, iw, ih)) {
                                    ctrl_draw_icon(ctrl, ctrl->x, ctrl->y, 0);
                                }
                                break;
                            }
                        }
                    }
                } else {
                    if (!rects_intersect(dx, dy, dw, dh,
                                         form->win.x - WM_BG_MARGIN,
                                         form->win.y - WM_BG_MARGIN,
                                         form->win.w + (WM_BG_MARGIN * 2),
                                         form->win.h + (WM_BG_MARGIN * 2))) {
                        continue;
                    }
                    int is_focused = (i == wm->focused_index);
                    compositor_draw_form(form, is_focused);
                }
            }
        }

        /* Draw popup menus on top of all windows (final pass) */
        for (int i = 0; i < wm->count; i++) {
            gui_form_t *form = wm->windows[i];
            if (!form || !form->win.is_visible || form->win.is_minimized) continue;
            if (msgbox_above(wm, i)) continue;
            
            /* Draw window context menu */
            if (form->window_menu.visible) {
                menu_draw(&form->window_menu);
            }
            
            /* Draw menubar popup menus */
            if (form->menubar_enabled && form->menubar.visible) {
                for (int j = 0; j < form->menubar.menu_count; j++) {
                    if (form->menubar.menus[j].menu.visible) {
                        menu_draw(&form->menubar.menus[j].menu);
                    }
                }
            }
        }

        /* Also check dropdowns on all windows (for overlapping cases) */
        for (int i = 0; i < wm->count; i++) {
            gui_form_t *form = wm->windows[i];
            if (!form || !form->win.is_visible || form->win.is_minimized) continue;
            if (msgbox_above(wm, i)) continue;
            if (!form->controls) continue;

            for (int j = 0; j < form->ctrl_count; j++) {
                gui_control_t *ctrl = &form->controls[j];
                if (ctrl->type == CTRL_DROPDOWN && ctrl->dropdown.dropdown_open) {
                    int abs_x = form->win.x + ctrl->x;
                    int abs_y = form->win.y + ctrl->y + 20;
                    int list_h = ctrl->dropdown.item_count * 16;
                    int list_y = abs_y + ctrl->h;
                    
                    if (list_y + list_h > WM_SCREEN_HEIGHT) {
                        list_y = abs_y - list_h;
                        if (list_y < 0) {
                            list_y = 0;
                            list_h = abs_y;
                            if (list_h < 16) list_h = 16;
                        }
                    }
                    
                    if (rects_intersect(dx, dy, dw, dh, abs_x, list_y, ctrl->w, list_h)) {
                        int ctrl_y_offset = 20;
                        if (form->menubar_enabled) {
                            ctrl_y_offset += menubar_get_height(&form->menubar);
                        }
                        win_draw_dropdown_list(&form->win, ctrl, ctrl_y_offset);
                    }
                }
            }
        }

        if (modal)
            compositor_draw_form(modal, wm->focused_index >= 0 &&
                                         wm->windows[wm->focused_index] == modal);
        gfx_reset_clip_rect();

        /* Clear the dirty rect after drawing */
        wm->dirty_x = wm->dirty_y = wm->dirty_w = wm->dirty_h = 0;

        mouse_invalidate_buffer();
        return;
    }

    /* Full redraw path (or when needs_full_redraw was set)
       1) Draw all minimized icons first so they appear underneath windows.
        2) Then draw windows/front-to-back normally. */

    /* Draw all minimized icons (underneath everything) */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (!form || !form->win.is_visible || form == modal) continue;
        if (form->win.is_minimized) {
            if (form->win.minimized_icon_id != -1 && form->controls) {
                for (int j = 0; j < form->ctrl_count; j++) {
                    gui_control_t *ctrl = &form->controls[j];
                    if (ctrl->type == CTRL_ICON && ctrl->id == form->win.minimized_icon_id) {
                        ctrl_draw_icon(ctrl, ctrl->x, ctrl->y, 0);
                        break;
                    }
                }
            }
        }
    }

    /* Now draw windows in z-order on top of icons */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (!form || !form->win.is_visible || form == modal) continue;

        int is_focused = (i == wm->focused_index);
        compositor_draw_form(form, is_focused);
    }

    /* Draw popup menus on top of ALL windows (final pass) */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (!form || !form->win.is_visible || form->win.is_minimized) continue;
        if (msgbox_above(wm, i)) continue;
        
        /* Draw window context menu */
        if (form->window_menu.visible) {
            menu_draw(&form->window_menu);
        }
        
        /* Draw menubar popup menus */
        if (form->menubar_enabled && form->menubar.visible) {
            for (int j = 0; j < form->menubar.menu_count; j++) {
                if (form->menubar.menus[j].menu.visible) {
                    menu_draw(&form->menubar.menus[j].menu);
                }
            }
        }
    }

    /* Draw open dropdown lists on top of ALL windows (last pass) */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (!form || !form->win.is_visible || form->win.is_minimized) continue;
        if (msgbox_above(wm, i)) continue;
        if (!form->controls) continue;

        compositor_draw_dropdowns(form);
    }
    if (modal)
        compositor_draw_form(modal, wm->focused_index >= 0 &&
                                     wm->windows[wm->focused_index] == modal);
    mouse_invalidate_buffer();
}

void compositor_draw_single(window_manager_t *wm, gui_form_t *form) {
    if (!form || !form->win.is_visible) return;

    gui_form_t *modal = top_modal_msgbox(wm);
    if (modal && modal != form) return;

    mouse_restore();

    int is_focused = 0;
    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form) {
            is_focused = (i == wm->focused_index);
            break;
        }
    }

    /* If the single form is minimized, draw its icon only (icons are
       treated underneath normal windows). Otherwise draw the full form. */
    if (form->win.is_minimized) {
        if (form->win.minimized_icon_id != -1 && form->controls) {
            for (int j = 0; j < form->ctrl_count; j++) {
                gui_control_t *ctrl = &form->controls[j];
                if (ctrl->type == CTRL_ICON && ctrl->id == form->win.minimized_icon_id) {
                    ctrl_draw_icon(ctrl, ctrl->x, ctrl->y, 0);
                    break;
                }
            }
        }
        mouse_invalidate_buffer();
        return;
    }

    compositor_draw_form(form, is_focused);

    int form_index = -1;
    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form) form_index = i;
    }
    if (form_index >= 0 && msgbox_above(wm, form_index)) {
        for (int i = form_index + 1; i < wm->count; i++) {
            gui_form_t *above = wm->windows[i];
            if (!above || !above->win.is_visible || above->win.is_minimized) continue;
            compositor_draw_form(above, i == wm->focused_index);
        }
    }

    /* Draw open dropdown lists on top */
    if (form_index < 0 || !msgbox_above(wm, form_index))
        compositor_draw_dropdowns(form);

    /* Draw ALL popup menus on top of everything (not just this window's menu) */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *f = wm->windows[i];
        if (!f || !f->win.is_visible || f->win.is_minimized) continue;
        if (msgbox_above(wm, i)) continue;
        
        /* Draw window context menu */
        if (f->window_menu.visible) {
            menu_draw(&f->window_menu);
        }
        
        /* Draw menubar popup menus */
        if (f->menubar_enabled && f->menubar.visible) {
            for (int j = 0; j < f->menubar.menu_count; j++) {
                if (f->menubar.menus[j].menu.visible) {
                    menu_draw(&f->menubar.menus[j].menu);
                }
            }
        }
    }

    mouse_invalidate_buffer();
}

void compositor_draw_menubar_update(window_manager_t *wm, gui_form_t *form,
                                    int old_hovered, int old_active) {
    if (!form || !form->win.is_visible || form->win.is_minimized ||
        !form->menubar_enabled || !form->menubar.visible) return;

    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form && msgbox_above(wm, i)) {
            compositor_draw_single(wm, form);
            return;
        }
    }

    mouse_restore();
    for (int i = 0; i < form->menubar.menu_count; i++) {
        int was_highlighted = i == old_hovered || i == old_active;
        int is_highlighted = i == form->menubar.hovered_menu ||
                             i == form->menubar.active_menu;
        if (was_highlighted != is_highlighted) {
            menubar_draw_item(&form->menubar, i, form->win.x, form->win.y);
        }
    }
    mouse_invalidate_buffer();
}

/* 1 if a higher window may hide part of the rect, so the per-pixel path is needed. */
static int rect_maybe_covered(window_manager_t *wm, gui_form_t *form,
                              int x, int y, int w, int h) {
    int index = -1;
    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form) { index = i; break; }
    }
    if (index < 0) return 1;
    if (x < form->win.x || y < form->win.y ||
        x + w > form->win.x + form->win.w || y + h > form->win.y + form->win.h)
        return 1;
    for (int j = 0; j < form->ctrl_count; j++) {
        if (form->controls[j].type == CTRL_DROPDOWN && form->controls[j].dropdown.dropdown_open)
            return 1;
    }
    for (int i = index + 1; i < wm->count; i++) {
        gui_form_t *above = wm->windows[i];
        if (!above || !above->win.is_visible) continue;
        if (above->win.is_minimized) {
            if (above->win.minimized_icon_id == -1 || !above->controls) continue;
            for (int j = 0; j < above->ctrl_count; j++) {
                gui_control_t *ctrl = &above->controls[j];
                if ((ctrl->type & 0x7F) == CTRL_ICON && ctrl->id == above->win.minimized_icon_id) {
                    icon_geometry_t geometry;
                    icon_get_geometry(ctrl, ctrl->x, ctrl->y, &geometry);
                    if (rects_intersect(x, y, w, h, geometry.x, geometry.y, geometry.w, geometry.h))
                        return 1;
                    break;
                }
            }
            continue;
        }
        if (above->controls) {
            for (int j = 0; j < above->ctrl_count; j++) {
                if (above->controls[j].type == CTRL_DROPDOWN &&
                    above->controls[j].dropdown.dropdown_open)
                    return 1;
            }
        }
        if (rects_intersect(x, y, w, h, above->win.x, above->win.y, above->win.w, above->win.h))
            return 1;
    }
    return 0;
}

void compositor_draw_control_by_id(window_manager_t *wm, gui_form_t *form, int16_t ctrl_id) {
    if (!form || !form->win.is_visible || form->win.is_minimized) return;
    if (!form->controls) return;

    gui_form_t *modal = top_modal_msgbox(wm);
    if (modal && modal != form) return;

    int covered_by_msgbox = 0;
    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form) {
            covered_by_msgbox = msgbox_above(wm, i);
            break;
        }
    }

    /* Restore mouse cursor before drawing to avoid artifacts */
    mouse_restore();

    /* Find and redraw the specific control */
    gui_control_t *ctrl = compositor_get_control_by_id(form, ctrl_id);
    if (ctrl) {
        if (ctrl->type == CTRL_TEXTBOX)
            ctrl->textbox.is_focused = (ctrl->id == form->focused_control_id) ? 1 : 0;

        int ctrl_y_offset = 20;
        if (form->menubar_enabled) {
            ctrl_y_offset += menubar_get_height(&form->menubar);
        }

        /* Compute control screen rect */
        int ctrl_abs_x = form->win.x + ctrl->x;
        int ctrl_abs_y = form->win.y + ctrl->y + ctrl_y_offset;
        int ctrl_w = ctrl->w;
        int ctrl_h = ctrl->h;

        /* Clip to screen bounds */
        int clip_x = ctrl_abs_x < 0 ? 0 : ctrl_abs_x;
        int clip_y = ctrl_abs_y < 0 ? 0 : ctrl_abs_y;
        int clip_x2 = (ctrl_abs_x + ctrl_w) < WM_SCREEN_WIDTH ? (ctrl_abs_x + ctrl_w) : WM_SCREEN_WIDTH;
        int clip_y2 = (ctrl_abs_y + ctrl_h) < WM_SCREEN_HEIGHT ? (ctrl_abs_y + ctrl_h) : WM_SCREEN_HEIGHT;
        if (clip_x2 <= clip_x || clip_y2 <= clip_y) return;

        /* Save the screen region before drawing the control */
        int save_w = clip_x2 - clip_x;
        int save_h = clip_y2 - clip_y;
        void *saved_bg = NULL;
        if (rect_maybe_covered(wm, form, clip_x, clip_y, save_w, save_h)) {
            saved_bg = kmalloc(gfx_region_size(save_w, save_h));
            if (saved_bg) {
                gfx_save_region(saved_bg, save_w, save_h, clip_x, clip_y);
            }
        }

        /* Draw the control normally (may paint over windows on top) */
        ctrl_draw_with_offset(&form->win, ctrl, ctrl_y_offset);
        /* If it's a dropdown with an open list, redraw that too */
        if (!covered_by_msgbox && ctrl->type == CTRL_DROPDOWN && ctrl->dropdown.dropdown_open) {
            win_draw_dropdown_list(&form->win, ctrl, ctrl_y_offset);
        }

        /* Restore pixels where the control's form is NOT the topmost window.
           This "undoes" the control's painting over windows above it,
           pinpointing exactly which pixels need to be restored. */
        if (saved_bg) {
            for (int py = 0; py < save_h; py++) {
                for (int px = 0; px < save_w; px++) {
                    int screen_x = clip_x + px;
                    int screen_y = clip_y + py;

                    /* Check if this form is the topmost at this pixel */
                    gui_form_t *top = wm_get_window_at(wm, screen_x, screen_y);
                    if (top == form) continue;  /* Control should be visible here */

                    /* Restore the original pixel from saved background */
                    gfx_put_color(screen_x, screen_y, gfx_region_color(saved_bg, save_w, px, py));
                }
            }
            kfree(saved_bg);
        }
    }

    /* Draw ALL popup menus on top of everything */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *f = wm->windows[i];
        if (!f || !f->win.is_visible || f->win.is_minimized) continue;
        if (msgbox_above(wm, i)) continue;
        
        /* Draw window context menu */
        if (f->window_menu.visible) {
            menu_draw(&f->window_menu);
        }
        
        /* Draw menubar popup menus */
        if (f->menubar_enabled && f->menubar.visible) {
            for (int j = 0; j < f->menubar.menu_count; j++) {
                if (f->menubar.menus[j].menu.visible) {
                    menu_draw(&f->menubar.menus[j].menu);
                }
            }
        }
    }

    mouse_invalidate_buffer();
}

void compositor_draw_dropdown_list_only(window_manager_t *wm, gui_form_t *form, int16_t ctrl_id) {
    if (!form || !form->win.is_visible || form->win.is_minimized) return;
    if (!form->controls) return;

    gui_form_t *modal = top_modal_msgbox(wm);
    if (modal && modal != form) return;

    for (int i = 0; i < wm->count; i++) {
        if (wm->windows[i] == form && msgbox_above(wm, i)) return;
    }

    /* Restore mouse cursor before drawing to avoid artifacts */
    mouse_restore();

    /* Find and redraw only the dropdown list */
    gui_control_t *ctrl = compositor_get_control_by_id(form, ctrl_id);
    if (ctrl && ctrl->type == CTRL_DROPDOWN && ctrl->dropdown.dropdown_open) {
        int ctrl_y_offset = 20;
        if (form->menubar_enabled) {
            ctrl_y_offset += menubar_get_height(&form->menubar);
        }
        win_draw_dropdown_list(&form->win, ctrl, ctrl_y_offset);
    }

    /* Draw ALL popup menus on top of everything */
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *f = wm->windows[i];
        if (!f || !f->win.is_visible || f->win.is_minimized) continue;
        if (msgbox_above(wm, i)) continue;
        
        /* Draw window context menu */
        if (f->window_menu.visible) {
            menu_draw(&f->window_menu);
        }
        
        /* Draw menubar popup menus */
        if (f->menubar_enabled && f->menubar.visible) {
            for (int j = 0; j < f->menubar.menu_count; j++) {
                if (f->menubar.menus[j].menu.visible) {
                    menu_draw(&f->menubar.menus[j].menu);
                }
            }
        }
    }

    mouse_invalidate_buffer();
}

void compositor_invalidate_icon_backgrounds(window_manager_t *wm) {
    for (int i = 0; i < wm->count; i++) {
        gui_form_t *form = wm->windows[i];
        if (!form || !form->controls) continue;

        for (int j = 0; j < form->ctrl_count; j++) {
            gui_control_t *ctrl = &form->controls[j];
            if ((ctrl->type & 0x7F) == CTRL_ICON && ctrl->icon.saved_bg) {
                kfree(ctrl->icon.saved_bg);
                ctrl->icon.saved_bg = NULL;
            }
        }
    }
}

void compositor_set_dirty_rect(window_manager_t *wm, int x, int y, int w, int h) {
    if (wm->dirty_w <= 0 || wm->dirty_h <= 0) {
        /* No existing dirty rect — just set it */
        wm->dirty_x = x;
        wm->dirty_y = y;
        wm->dirty_w = w;
        wm->dirty_h = h;
    } else {
        /* Union with existing dirty rect */
        int x2 = x + w;
        int y2 = y + h;
        int ox2 = wm->dirty_x + wm->dirty_w;
        int oy2 = wm->dirty_y + wm->dirty_h;
        int nx = x < wm->dirty_x ? x : wm->dirty_x;
        int ny = y < wm->dirty_y ? y : wm->dirty_y;
        wm->dirty_x = nx;
        wm->dirty_y = ny;
        wm->dirty_w = (x2 > ox2 ? x2 : ox2) - nx;
        wm->dirty_h = (y2 > oy2 ? y2 : oy2) - ny;
    }
}
