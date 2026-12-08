#pragma once
#include <stdint.h>
#include <stddef.h>
#include "rtc.h"
#include "win/window.h"
#include "win/menu.h"

typedef rtc_time_t sys_time_t;

#define PACK_XY(x, y) (((uint32_t)(x) << 16) | ((y) & 0xFFFF))
#define PACK_WH(w, h) (((uint32_t)(w) << 16) | ((h) & 0xFFFF))

/* AH = 01h - Console I/O */
#define SYS_CONSOLE_OUT     0x0100
#define SYS_CONSOLE_IN      0x0101
#define SYS_CONSOLE_SETCOL  0x0102
#define SYS_CONSOLE_GETCHAR 0x0103
#define SYS_CONSOLE_CLEAR   0x0104
#define SYS_CONSOLE_SETCUR  0x0105
#define SYS_CONSOLE_GETCUR  0x0106
#define SYS_CONSOLE_BLIT   0x0107
#define SYS_CONSOLE_INFO    0x0108

typedef struct {
    uint32_t cols;
    uint32_t rows;
    uint32_t is_virtual;
} sys_console_info_t;

/* AH = 02h - Process Control */
#define SYS_PROC_EXIT       0x0200
#define SYS_PROC_EXEC       0x0201
#define SYS_PROC_GETPID     0x0202
#define SYS_PROC_SLEEP      0x0203
#define SYS_PROC_YIELD      0x0204
#define SYS_PROC_SPAWN      0x0205
#define SYS_PROC_SPAWN_ASYNC 0x0206
#define SYS_PROC_SET_ICON   0x0207
#define SYS_PROC_GETARGS    0x0209
#define SYS_PROC_SUSPEND_OTHER 0x020A
#define SYS_PROC_RESUME_OTHER  0x020B

static inline int sys_proc_set_icon(int tid, const char *icon_path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SET_ICON), "b"(tid), "c"(icon_path));
    return ret;
}

/* AH = 03h - File Operations */
#define SYS_FILE_OPEN       0x0300
#define SYS_FILE_CLOSE      0x0301
#define SYS_FILE_READ       0x0302
#define SYS_FILE_WRITE      0x0303
#define SYS_FILE_SEEK       0x0304
#define SYS_FILE_DELETE     0x0305
#define SYS_FILE_RENAME     0x0306
#define SYS_FILE_STAT       0x0307
#define SYS_STAT_NOT_FOUND  (-2)

/* AH = 04h - Directory Operations */
#define SYS_DIR_CHDIR       0x0400
#define SYS_DIR_GETCWD      0x0401
#define SYS_DIR_MKDIR       0x0402
#define SYS_DIR_RMDIR       0x0403
#define SYS_DIR_LIST        0x0404
#define SYS_DIR_LIST_AT     0x0405
#define SYS_DIR_DRIVES      0x0406

/* AH = 05h - IPC */
#define SYS_IPC_SEND        0x0500
#define SYS_IPC_RECV        0x0501
#define SYS_IPC_RECV_NONBLOCK 0x0502

/* AH = 06h - Memory Management */
#define SYS_MEM_ALLOC       0x0600
#define SYS_MEM_FREE        0x0601

/* AH = 07h - Time/Date */
#define SYS_TIME_GET        0x0700
#define SYS_TIME_UPTIME     0x0701

/* AH = 08h - System Info */
#define SYS_INFO_MEM        0x0800
#define SYS_INFO_TASKS      0x0801
#define SYS_INFO_VERSION    0x0802
#define SYS_INFO_HEAP       0x0803
#define SYS_INFO_SHELL      0x0804
#define SYS_INFO_SET_SHELL  0x0805
#define SYS_INFO_CPU        0x0806  /* Returns vendor, model and MHz */
#define SYS_INFO_REQUEST_TEXTMODE 0x0807
#define SYS_INFO_TAKE_TEXTMODE_REQUEST 0x0808
#define SYS_INFO_TASK_STATS 0x0809

/* AH = 09h - Graphics */
#define SYS_GFX_ENTER       0x0900
#define SYS_GFX_EXIT        0x0901
#define SYS_GFX_CLEAR       0x0902
#define SYS_GFX_SWAP        0x0903
#define SYS_GFX_PUTPIXEL    0x0904
#define SYS_GFX_LINE        0x0905
#define SYS_GFX_RECT        0x0906
#define SYS_GFX_FILLRECT    0x0907
#define SYS_GFX_CIRCLE      0x0908

#define SYS_GFX_LOAD_BMP    0x090A
#define SYS_GFX_FILLRECT_GRADIENT 0x090B
#define SYS_GFX_LOAD_BMP_EX 0x090C
#define SYS_GFX_CACHE_BMP   0x090D
#define SYS_GFX_DRAW_CACHED 0x090E
#define SYS_GFX_FREE_CACHED 0x090F
#define SYS_GFX_DRAW_CACHED_PARTIAL 0x0910 /* Draw a sub-rect of a cached BMP */
#define SYS_GFX_LOAD_BMP_SCALED 0x0911 /* Load BMP and draw scaled-to-region (no transparency) */
#define SYS_GFX_CACHE_BMP_SCALED 0x0912 /* Load BMP, scale to target dimensions, and cache it */
#define SYS_GFX_SET_PALETTE_DATA 0x0913 /* Set the active 16-color VGA palette from 48 bytes of RGB data */
#define SYS_GFX_GET_PALETTE_DATA 0x0914 /* Copy the active 16-color VGA palette to 48 bytes of RGB data */
#define SYS_GFX_GET_DISPLAY_INFO 0x0915 /* Copy active display width and height to user memory */
#define SYS_GFX_VBE_DISCOVER 0x0916
#define SYS_GFX_VBE_GET_MODE 0x0917
#define SYS_GFX_VBE_TRY      0x0918
#define SYS_GFX_VBE_CONFIRM  0x0919
#define SYS_GFX_VBE_REVERT   0x091A
#define SYS_GFX_VBE_STATE    0x091B
#define SYS_GFX_TEXT_MODE    0x091C
#define SYS_GFX_REGION_SIZE  0x091D
#define SYS_GFX_SAVE_REGION  0x091E
#define SYS_GFX_RESTORE_REGION 0x091F
#define SYS_GFX_DITHER_RECT  0x0920
#define SYS_GFX_GIF_INFO     0x0921 /* Pin a GIF and read its frame delays; "" releases it */

#define SYS_GFX_GIF_PIXELS   0x0922 /* Frame 0 of a GIF as one palette index per byte */

#define GIF_MAX_FRAMES 256

typedef struct {
    uint16_t width;
    uint16_t height;
    uint16_t frames;
    uint16_t delay[GIF_MAX_FRAMES]; /* In 1/100 s */
} sys_gif_info_t;

typedef struct {
    uint32_t width;
    uint32_t height;
} sys_display_info_t;

typedef struct {
    void *data;
    int x;
    int y;
    int width;
    int height;
} sys_gfx_region_t;

typedef struct {
    uint32_t width, height, depth;
} sys_vbe_mode_t;

typedef struct {
    uint32_t width, height, depth, pending;
} sys_vbe_state_t;

/* AH = 0Ah - Mouse */
#define SYS_MOUSE_GET_STATE  0x0A00
#define SYS_MOUSE_DRAW_CURSOR 0x0A01
#define SYS_MOUSE_INVALIDATE 0x0A02
#define SYS_MOUSE_SET_CURSOR 0x0A03
#define SYS_MOUSE_SET_CURSOR_FILE 0x0A04
#define SYS_MOUSE_BUSY       0x0A05
#define SYS_MOUSE_CENTER     0x0A06

#define MOUSE_CURSOR_NORMAL 0
#define MOUSE_CURSOR_MOVE   1

/* AH = 0Ch - Power Management */
#define SYS_POWER_SHUTDOWN  0x0C00
#define SYS_POWER_REBOOT    0x0C01

/* AH = 0Dh - Input */
#define SYS_GET_KEY_NONBLOCK 0x0D00
#define SYS_GET_ALT_KEY      0x0D01  /* Peek+consume only Alt+Tab / AltRelease */

/* AH = 0Eh - Sound */
#define SYS_SOUND_DETECTED   0x0E00
#define SYS_SOUND_SET_VOLUME 0x0E02
#define SYS_SOUND_STOP       0x0E03
#define SYS_SOUND_PLAY_WAV   0x0E04
#define SYS_SOUND_GET_VOLUME 0x0E05

/* Waveform types */
#define WAVE_SQUARE    0
#define WAVE_TRIANGLE  1
#define WAVE_SINE      2
#define WAVE_SAWTOOTH  3

/* AH = 0Fh - Virtual Console */
#define SYS_VC_CREATE   0x0F00
#define SYS_VC_DESTROY  0x0F01
#define SYS_VC_ATTACH   0x0F02
#define SYS_VC_READ     0x0F03
#define SYS_VC_SEND_KEY 0x0F04
#define SYS_VC_DIRTY    0x0F05
#define SYS_VC_RESIZE   0x0F06
#define SYS_VC_READ_VIEW 0x0F07

/* AH = 0Bh - Windows */
#define SYS_WIN_MSGBOX          0x0B00
#define SYS_WIN_CREATE_FORM     0x0B05
#define SYS_WIN_PUMP_EVENTS     0x0B07
#define SYS_WIN_ADD_CONTROL     0x0B08
#define SYS_WIN_DRAW            0x0B09
#define SYS_WIN_DESTROY_FORM    0x0B0A
#define SYS_WIN_SET_ICON        0x0B0B
#define SYS_WIN_REDRAW_ALL      0x0B0C
#define SYS_WIN_GET_CONTROL     0x0B0D
#define SYS_WIN_CTRL_SET_PROP   0x0B0E
#define SYS_WIN_CTRL_GET_PROP   0x0B0F
#define SYS_WIN_INVALIDATE_ICONS 0x0B10
#define SYS_WIN_CHECK_REDRAW     0x0B11
#define SYS_WIN_GET_DIRTY_RECT   0x0B12
#define SYS_WIN_GET_THEME        0x0B13
#define SYS_WIN_CYCLE_PREVIEW    0x0B14
#define SYS_WIN_CYCLE_COMMIT     0x0B15
#define SYS_WIN_RESTORE_FORM     0x0B16
#define SYS_WIN_FORCE_FULL_REDRAW 0x0B17
#define SYS_WIN_IS_FOCUSED 0x0B18
#define SYS_WIN_DRAW_BUFFER 0x0B19
#define SYS_WIN_MARK_DIRTY 0x0B1A
#define SYS_WIN_MARK_DIRTY_RECT 0x0B1B
#define SYS_WIN_MENUBAR_ENABLE 0x0B1C
#define SYS_WIN_MENUBAR_ADD_MENU 0x0B1D
#define SYS_WIN_MENUBAR_ADD_ITEM 0x0B1E
#define SYS_WIN_SET_RESIZABLE 0x0B1F
#define SYS_WIN_DRAW_TASKBAR_BUTTON 0x0B20
#define SYS_WIN_GET_TOPMOST_AT  0x0B21
#define SYS_WIN_MENUBAR_ADD_SEPARATOR 0x0B22
#define SYS_WIN_REDRAW_CONTROL       0x0B23
#define SYS_WIN_SET_TITLE            0x0B24
#define SYS_WIN_TEXTBOX_REPLACE      0x0B25
#define SYS_WIN_TEXTBOX_GET_LENGTH   0x0B26
#define SYS_WIN_TEXTBOX_COPY_RANGE   0x0B27
#define SYS_WIN_FOCUS_CONTROL        0x0B28
#define SYS_WIN_TEXTBOX_SELECT_RANGE 0x0B29
#define SYS_WIN_DISPLAY_CONFIRM      0x0B2A
#define SYS_WIN_SET_SIZE             0x0B2B
#define SYS_WIN_IMAGE_CLIPBOARD_SET  0x0B2C
#define SYS_WIN_IMAGE_CLIPBOARD_INFO 0x0B2D
#define SYS_WIN_IMAGE_CLIPBOARD_GET  0x0B2E
#define SYS_WIN_MSGBOX_PRESERVE      0x0B2F

typedef enum {
    SYS_WIN_EVENT_NONE = 0,
    SYS_WIN_EVENT_CONTROL,
    SYS_WIN_EVENT_MENU,
    SYS_WIN_EVENT_CONTROL_KEY,
    SYS_WIN_EVENT_REDRAW,
    SYS_WIN_EVENT_WINDOW_CHANGED,
    SYS_WIN_EVENT_CLOSE,
    SYS_WIN_EVENT_RESIZE,
    SYS_WIN_EVENT_TEXT_UPDATE,
    SYS_WIN_EVENT_TEXT_ERROR
} sys_win_event_type_t;

#define SYS_WIN_TEXT_ERROR_NO_MEMORY 1

typedef struct {
    sys_win_event_type_t type;
    /* Menu/control ID or key code; lifecycle events use zero. */
    int id;
} sys_win_event_t;

typedef struct {
    const char *text;
    uint32_t length;
} sys_textbox_replace_t;

typedef struct {
    uint32_t offset;
    uint32_t length;
    char *destination;
} sys_textbox_range_t;

/* Control property IDs for sys_ctrl_set/get */
#define PROP_TEXT       0   /* char* - text content */
#define PROP_CHECKED    1   /* int - checkbox/radio state */
#define PROP_X          2   /* int - x position */
#define PROP_Y          3   /* int - y position */
#define PROP_W          4   /* int - width */
#define PROP_H          5   /* int - height */
#define PROP_VISIBLE    6   /* int - visibility (0/1) */
#define PROP_FG         7   /* int - foreground color */
#define PROP_BG         8   /* int - background color */
#define PROP_IMAGE      9   /* char* - image path (picturebox) */
#define PROP_ENABLED   10   /* int - enabled state (unused / repurposed for picturebox image-mode) */
#define PROP_TEXTBOX_EDIT 11 /* int - textbox edit command */
#define PROP_TREE_ITEMS 12  /* sys_tree_items_t* - replace tree item rows */
#define PROP_TREE_SELECTED 13 /* int - selected tree item index */
#define PROP_TREE_SCROLL 14 /* int - vertical tree scroll offset */
#define PROP_TREE_ACTION 15 /* int - last tree action */
#define PROP_TREE_ACTION_INDEX 16 /* int - last tree action item index */
#define PROP_TREE_ICON_CLOSED 17 /* char* - closed folder icon path */
#define PROP_TREE_ICON_OPEN 18 /* char* - open folder icon path */
#define PROP_TREE_HSCROLL 19 /* int - horizontal tree scroll offset */
#define PROP_LIST_ITEMS 20  /* sys_list_items_t* - replace list item rows */
#define PROP_LIST_SELECTED 21 /* int - selected list item index */
#define PROP_LIST_SCROLL 22 /* int - vertical list scroll offset */
#define PROP_LIST_ACTION 23 /* int - last list action */
#define PROP_LIST_ACTION_INDEX 24 /* int - last list action item index */
#define PROP_BUFFER      25 /* sys_picturebox_buffer_t* - copy pixels into picturebox */

#define TEXTBOX_EDIT_COPY       1
#define TEXTBOX_EDIT_CUT        2
#define TEXTBOX_EDIT_PASTE      3
#define TEXTBOX_EDIT_SELECT_ALL 4

#define MSG_QUEUE_SIZE 16
#define MSG_MAX_SIZE   128

/* Form controls */
#define CTRL_BUTTON 1
#define CTRL_LABEL 2
#define CTRL_PICTUREBOX 3
#define CTRL_CHECKBOX 4
#define CTRL_RADIOBUTTON 5
#define CTRL_TEXTBOX 6
#define CTRL_FRAME 7
#define CTRL_ICON 8
#define CTRL_DROPDOWN 9
#define CTRL_CLOCK 10
#define CTRL_SCROLLBAR 11
#define CTRL_TREEVIEW 12
#define CTRL_LISTBOX 13
#define CTRL_LABEL_3D 14

#define TREEVIEW_MAX_ITEMS 256
#define LISTBOX_MAX_ITEMS 128

#define TREE_ITEM_FOLDER       0x01
#define TREE_ITEM_HAS_CHILDREN 0x02
#define TREE_ITEM_EXPANDED     0x04
#define TREE_ITEM_LOADED       0x08

#define TREE_ACTION_NONE   0
#define TREE_ACTION_SELECT 1
#define TREE_ACTION_TOGGLE 2

#define LIST_ITEM_DIRECTORY 0x01

#define LIST_ACTION_NONE   0
#define LIST_ACTION_SELECT 1

#define FONT_NORMAL 0
#define FONT_BOLD 1
#define FONT_ITALIC 2
#define FONT_BOLD_ITALIC 3

typedef struct bitmap_s bitmap_t;

typedef struct {
    char text[64];
    uint8_t level;
    uint8_t flags;
    uint16_t app_id;
} sys_tree_item_t;

typedef struct {
    const sys_tree_item_t *items;
    uint16_t count;
} sys_tree_items_t;

typedef struct {
    char text[64];
    uint8_t flags;
    uint8_t reserved;
    uint16_t app_id;
} sys_list_item_t;

typedef struct {
    const sys_list_item_t *items;
    uint16_t count;
} sys_list_items_t;

typedef struct {
    const uint8_t *pixels;
    uint16_t w;
    uint16_t h;
} sys_picturebox_buffer_t;

/* One palette index and one 0/1 mask byte per pixel. GET requires the
   generation returned by INFO and buffers of at least capacity bytes. */
typedef struct {
    uint32_t width, height, capacity, generation;
    uint8_t palette[16][3];
    uint8_t *pixels;
    uint8_t *mask;
} sys_image_clipboard_t;

static inline int sys_image_clipboard_set(const sys_image_clipboard_t *image) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret)
                     : "a"(SYS_WIN_IMAGE_CLIPBOARD_SET), "b"(image) : "memory");
    return ret;
}

static inline int sys_image_clipboard_info(sys_image_clipboard_t *image) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret)
                     : "a"(SYS_WIN_IMAGE_CLIPBOARD_INFO), "b"(image) : "memory");
    return ret;
}

static inline int sys_image_clipboard_get(sys_image_clipboard_t *image) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret)
                     : "a"(SYS_WIN_IMAGE_CLIPBOARD_GET), "b"(image) : "memory");
    return ret;
}

// Control-specific field structures
typedef struct {
    bitmap_t *cached_bitmap_orig;
    uint8_t pressed;
    uint8_t use_fg;                  /* Use control fg instead of theme text */
} control_button_t;

typedef struct {
    /* No specific fields needed */
} control_label_t;

typedef struct {
    bitmap_t *cached_bitmap_orig;    /* Original loaded bitmap */
    bitmap_t *cached_bitmap_scaled;  /* Scaled bitmap cached for current control size */
    uint8_t *buffer;                 /* Kernel-owned 4-bit/indexed pixels */
    uint16_t buffer_w;
    uint16_t buffer_h;
    uint8_t image_mode;              /* 0=center (default), 1=stretch */
    uint8_t load_failed;             /* set when image loading failed to avoid retry storm */
} control_picturebox_t;

typedef struct {
    uint8_t checked;
    uint8_t group_id;
} control_checkbox_t;

typedef struct {
    uint8_t checked;
    uint8_t group_id;
} control_radiobutton_t;

typedef struct {
    uint32_t cursor_pos;
    uint32_t max_length;
    uint16_t scroll_offset;
    uint8_t is_focused;
    int32_t sel_start;
    int32_t sel_end;
    uint8_t is_multiline;
    uint32_t current_line;
    char* multiline_text;
    uint32_t gap_start;
    uint32_t gap_end;
    uint32_t buffer_capacity;
    uint32_t revision;
    int8_t scrollbar_hovered_item;
    uint8_t scrollbar_pressed;
    int16_t scrollbar_drag_offset;
    uint32_t cursor_blink_tick;
    uint8_t cursor_visible;
    uint32_t last_cursor_pos;
    int32_t preferred_cursor_x;
    uint8_t preferred_cursor_x_valid;
} control_textbox_t;

typedef struct {
    uint8_t dropdown_open;
    uint8_t item_count;
    int8_t hovered_item;
    /* Dropdown saved background for area that may extend outside window */
    uint8_t *dropdown_saved_bg;
    uint16_t dropdown_saved_w;
    uint16_t dropdown_saved_h;
    int16_t dropdown_saved_x;
    int16_t dropdown_saved_y;
    uint16_t dropdown_scroll; /* first visible item index when dropdown list is scrolled */
    uint8_t pressed;
    int16_t scroll_offset;    /* drag offset for inline scrollbar */
    uint16_t cursor_pos;      /* selected index */
} control_dropdown_t;

typedef struct {
    /* No specific fields needed */
} control_frame_t;

typedef struct {
    int height;
    uint8_t checked;
    int dragging;                /* 1 if icon is being dragged */
    int drag_offset_x;           /* Mouse offset from icon origin when drag started */
    int drag_offset_y;
    int original_x, original_y;  /* Position before drag (for cancel/snap-back) */
    int click_start_x, click_start_y;  /* Mouse position at click (for drag threshold detection) */
    bitmap_t *cached_bitmap_orig;    /* Original loaded bitmap */
    uint8_t *saved_bg;
    int saved_bg_x, saved_bg_y;
    int saved_bg_w, saved_bg_h;
    uint8_t use_desktop_text_color;
} control_icon_t;

typedef struct {
    /* No specific fields needed */
} control_clock_t;

typedef struct {
    uint16_t cursor_pos;     /* Value */
    uint16_t max_length;     /* Max value */
    int8_t hovered_item;
    uint8_t pressed;
    uint8_t checked;         /* Orientation (0 = vertical, 1 = horizontal) */
    int16_t scroll_offset;
} control_scrollbar_t;

typedef struct {
    sys_tree_item_t *items;
    uint16_t item_count;
    uint16_t max_items;
    int16_t selected_index;
    uint16_t scroll_offset;
    uint16_t hscroll_offset;
    uint16_t content_width;
    uint8_t row_height;
    int8_t scrollbar_hovered_item;
    uint8_t scrollbar_pressed;
    int16_t scrollbar_drag_offset;
    int8_t hscrollbar_hovered_item;
    uint8_t hscrollbar_pressed;
    int16_t hscrollbar_drag_offset;
    uint8_t last_action;
    int16_t action_index;
    bitmap_t *icon_closed;
    bitmap_t *icon_open;
    char icon_closed_path[64];
    char icon_open_path[64];
    uint8_t icon_closed_failed;
    uint8_t icon_open_failed;
} control_treeview_t;

typedef struct {
    sys_list_item_t *items;
    uint16_t item_count;
    uint16_t max_items;
    int16_t selected_index;
    uint16_t scroll_offset;
    uint8_t row_height;
    int8_t scrollbar_hovered_item;
    uint8_t scrollbar_pressed;
    int16_t scrollbar_drag_offset;
    uint8_t last_action;
    int16_t action_index;
} control_listbox_t;

// Main control structure
typedef struct gui_control_s {
    uint16_t id;
    uint8_t type;
    uint8_t font_type;
    uint8_t font_size;
    int16_t x, y;
    uint16_t w, h;
    int fg, bg; /* -1 selects the theme default where supported */
    uint8_t border;
    uint8_t border_color;
    uint8_t _reserved[8];  /* Padding to align union to 8-byte boundary for bitmap_t* */
    union {
        control_button_t button;
        control_label_t label;
        control_picturebox_t picturebox;
        control_checkbox_t checkbox;
        control_radiobutton_t radiobutton;
        control_textbox_t textbox;
        control_frame_t frame;
        control_icon_t icon;
        control_clock_t clock;
        control_dropdown_t dropdown;
        control_scrollbar_t scrollbar;
        control_treeview_t treeview;
        control_listbox_t listbox;
    };
    char text[256];
} gui_control_t;

typedef struct gui_form_s {
    window_t win;
    gui_control_t *controls;
    uint8_t ctrl_count;
    sys_win_event_t clicked_event;
    uint8_t last_mouse_buttons;
    int16_t press_control_id;
    uint8_t dragging;
    int16_t drag_start_x;
    int16_t drag_start_y;
    uint8_t resizing;
    int16_t resize_start_w;
    int16_t resize_start_h;
    int16_t resize_start_mx;
    int16_t resize_start_my;
    char icon_path[64];
    int16_t focused_control_id;
    uint8_t textbox_selecting;
    uint32_t last_icon_click_time;
    int16_t last_icon_click_id;
    menu_t window_menu;
    uint8_t window_menu_initialized;
    uint32_t owner_tid;
    menubar_t menubar;
    uint8_t menubar_enabled;
    uint8_t display_resize_pending;
    msgbox_t *msgbox;
} gui_form_t;

typedef struct {
    uint32_t from_tid;
    uint32_t to_tid;
    uint32_t size;
    char data[MSG_MAX_SIZE];
} message_t;

typedef struct {
    message_t msgs[MSG_QUEUE_SIZE];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
} msg_queue_t;

typedef struct {
    char name[256];
    uint32_t size;
    uint32_t first_cluster;
    uint16_t mtime;  /* FAT time format */
    uint16_t mdate;  /* FAT date format */
    uint8_t is_directory;
    uint8_t attr;
} sys_dirent_t;

typedef struct {
    sys_dirent_t *entries;
    uint32_t max;
    uint32_t offset;
} sys_readdir_request_t;

typedef struct {
    uint32_t total_kb;
    uint32_t free_kb;
    uint32_t used_kb;
} sys_meminfo_t;

typedef struct {
    uint32_t total_kb;
    uint32_t used_bytes;
    uint32_t free_bytes;
    uint32_t used_blocks;
    uint32_t free_blocks;
    uint32_t total_allocated;
    uint32_t total_freed;
} sys_heapinfo_t;

typedef struct {
    uint32_t tid;
    char name[32];
    uint8_t state;
    uint8_t priority;
} sys_taskinfo_t;

typedef struct {
    uint32_t tid;
    char name[32];
    uint8_t state;
    uint8_t priority;
    uint32_t cpu_ticks;      /* Timer ticks charged to this task. */
    uint32_t sample_ticks;   /* System tick at the snapshot. */
    uint32_t tracked_bytes;   /* Mapped image, task stack and requested allocations. */
} sys_taskstats_t;

/* CPU information: vendor string (12 chars + NUL), model string, and measured MHz */
typedef struct {
    char vendor[13];
    char model[64];
    uint32_t mhz; /* MHz */
} sys_cpuinfo_t;

typedef struct {
    int x0, y0, x1, y1;
} gfx_line_params_t;

typedef struct {
    int x, y, w, h;
} gfx_rect_params_t;

typedef struct {
    void *data;
    int width;
    int height;
} gfx_cached_bmp_t;

typedef struct {
    uint8_t bg_color;
    uint8_t titlebar_color;
    uint8_t titlebar_inactive;
    uint8_t frame_dark;
    uint8_t frame_light;
    uint8_t text_color;
    uint8_t icon_text_color;
    uint8_t desktop_icon_text_color;
    uint8_t button_color;
    uint8_t taskbar_color;
    uint8_t start_button_color;
    uint8_t desktop_color;
    uint8_t control_color;
    uint8_t frame_shine;
    uint8_t highlight_color;
    uint8_t hover_color;
} sys_theme_t;

/* For window icon captions, negative values select system text. */
#define CTRL_ICON_SYSTEM_TEXT (-2)

void syscall_init(void);
uint32_t syscall_handler(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx);
void fd_cleanup_task(uint32_t tid);
void wm_cleanup_task(uint32_t tid);

/* Inline syscall wrappers */
static inline void sys_write(const char *str) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_OUT), "b"(str) : "memory");
}

static inline int sys_getchar(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_CONSOLE_GETCHAR));
    return (unsigned char)ret; /* Force unsigned to prevent sign extension */
}

static inline int sys_readline(char *buf, uint32_t size) {
    int ret;
    /* The kernel fills buf during the interrupt; prevent the compiler from
       reusing values cached before the syscall. */
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_CONSOLE_IN), "b"(buf), "c"(size) : "memory");
    return ret;
}

static inline void sys_clear(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_CLEAR));
}

static inline void sys_setcolor(uint8_t bg, uint8_t fg) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_SETCOL), "b"(bg), "c"(fg));
}

static inline void sys_setcur(int x, int y) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_SETCUR), "b"(x), "c"(y) : "memory");
}

static inline void sys_getcur(int *x, int *y) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_GETCUR), "b"(x), "c"(y) : "memory");
}

static inline void sys_console_blit(const uint8_t *chars, const uint8_t *attrs) {
    __asm__ volatile("int $0x80" :: "a"(SYS_CONSOLE_BLIT), "b"(chars), "c"(attrs) : "memory");
}

/* Returns 0 on success, -1 on invalid output or an inactive console. */
static inline int sys_console_info(sys_console_info_t *out) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_CONSOLE_INFO), "b"(out) : "memory");
    return ret;
}

static inline void sys_exit(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_PROC_EXIT));
}

static inline int sys_exec(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_EXEC), "b"(path));
    return ret;
}

static inline int sys_spawn(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SPAWN), "b"(path), "c"(""));
    return ret;
}

static inline int sys_spawn_args(const char *path, const char *args) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SPAWN), "b"(path), "c"(args));
    return ret;
}

static inline int sys_spawn_async(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SPAWN_ASYNC), "b"(path), "c"(""));
    return ret;
}

static inline int sys_spawn_async_args(const char *path, const char *args) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SPAWN_ASYNC), "b"(path), "c"(args));
    return ret;
}

static inline char* sys_getargs(char *buf, int len) {
    char* ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_GETARGS), "b"(buf), "c"(len));
    return ret;
}

#define SYS_PROC_KILL      0x0208
static inline int sys_kill(int tid) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_KILL), "b"(tid));
    return ret;
}

static inline int sys_suspend_other_tasks(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_SUSPEND_OTHER));
    return ret;
}

static inline int sys_resume_other_tasks(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_PROC_RESUME_OTHER));
    return ret;
}

static inline void* sys_malloc(size_t size) {
    void* ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_MEM_ALLOC), "b"(size));
    return ret == (void*)-1 ? NULL : ret;
}

static inline void sys_free(void* ptr) {
    __asm__ volatile("int $0x80" :: "a"(SYS_MEM_FREE), "b"(ptr));
}

static inline uint32_t sys_getpid(void) {
    uint32_t pid;
    __asm__ volatile("int $0x80" : "=a"(pid) : "a"(SYS_PROC_GETPID));
    return pid;
}

static inline void sys_sleep(uint32_t ms) {
    __asm__ volatile("int $0x80" :: "a"(SYS_PROC_SLEEP), "b"(ms));
}

static inline void sys_yield(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_PROC_YIELD));
}

/* Mode "x" creates a writable file only if no matching entry exists. */
static inline int sys_open(const char *path, const char *mode) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_OPEN), "b"(path), "c"(mode));
    return ret;
}

/* Returns 0 on success or -1 on failure; the descriptor is released either way. */
static inline int sys_close(int fd) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_CLOSE), "b"(fd));
    return ret;
}

static inline int sys_read(int fd, void *buf, uint32_t size) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_READ), "b"(fd), "c"(buf), "d"(size) : "memory");
    return ret;
}

static inline int sys_write_file(int fd, const void *buf, uint32_t size) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_WRITE), "b"(fd), "c"(buf), "d"(size) : "memory");
    return ret;
}

static inline int sys_unlink(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_DELETE), "b"(path));
    return ret;
}

static inline int sys_rename(const char *oldpath, const char *newpath) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_RENAME), "b"(oldpath), "c"(newpath));
    return ret;
}

/* Returns 0 on success, SYS_STAT_NOT_FOUND for a missing component, or -1
 * for other errors. Root and resolved "."/".." entries have synthetic metadata. */
static inline int sys_stat(const char *path, sys_dirent_t *out) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_FILE_STAT), "b"(path), "c"(out) : "memory");
    return ret;
}

static inline int sys_chdir(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_CHDIR), "b"(path));
    return ret;
}

static inline char* sys_getcwd(char *buf, uint32_t size) {
    char *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_GETCWD), "b"(buf), "c"(size) : "memory");
    return ret;
}

static inline int sys_mkdir(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_MKDIR), "b"(path));
    return ret;
}

static inline int sys_rmdir(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_RMDIR), "b"(path));
    return ret;
}

static inline int sys_readdir(const char *path, sys_dirent_t *entries, int max) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_LIST), "b"(path), "c"(entries), "d"(max) : "memory");
    return ret;
}

/* Offset counts visible entries. Advance it by the return value; 0 means end.
 * max must be 1..256 and offset + max must fit in uint32_t.
 * Directory changes between calls can shift entries. Returns -1 on error. */
static inline int sys_readdir_at(const char *path, sys_dirent_t *entries, int max, uint32_t offset) {
    sys_readdir_request_t request = { entries, (uint32_t)max, offset };
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_LIST_AT), "b"(path), "c"(&request) : "memory");
    return ret;
}

/* Bit 0-25: drives A-Z that exist (removable drives even when empty) */
static inline uint32_t sys_drives(void) {
    uint32_t ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_DIR_DRIVES));
    return ret;
}

static inline int sys_send_msg(uint32_t to_tid, const void *data, uint32_t size) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_IPC_SEND), "b"(to_tid), "c"(data), "d"(size));
    return ret;
}

static inline int sys_recv_msg(message_t *msg) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_IPC_RECV), "b"(msg));
    return ret;
}

static inline int sys_recv_msg_nonblock(message_t *msg) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_IPC_RECV_NONBLOCK), "b"(msg));
    return ret;
}

static inline int sys_get_meminfo(sys_meminfo_t *info) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_MEM), "b"(info) : "memory");
    return ret;
}

static inline int sys_get_cpuinfo(sys_cpuinfo_t *info) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_CPU), "b"(info) : "memory");
    return ret;
}

static inline int sys_get_heapinfo(sys_heapinfo_t *info) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_HEAP), "b"(info) : "memory");
    return ret;
}

static inline int sys_get_tasks(sys_taskinfo_t *tasks, int max) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_TASKS), "b"(tasks), "c"(max) : "memory");
    return ret;
}

static inline int sys_get_task_stats(sys_taskstats_t *tasks, int max) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_TASK_STATS), "b"(tasks), "c"(max) : "memory");
    return ret;
}

static inline void sys_request_textmode(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_INFO_REQUEST_TEXTMODE) : "memory");
}

static inline int sys_take_textmode_request(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_TAKE_TEXTMODE_REQUEST) : "memory");
    return ret;
}

static inline int sys_version(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_VERSION));
    return ret;
}

static inline int sys_info_shell(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_SHELL));
    return ret;
}

static inline int sys_shell_set(const char *version) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_INFO_SET_SHELL), "b"(version));
    return ret;
}

static inline uint32_t sys_uptime(void) {
    uint32_t ticks;
    __asm__ volatile("int $0x80" : "=a"(ticks) : "a"(SYS_TIME_UPTIME));
    return ticks;
}

static inline void sys_shutdown(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_POWER_SHUTDOWN));
}

static inline void sys_reboot(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_POWER_REBOOT));
}

static inline int sys_gfx_enter(void) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(SYS_GFX_ENTER) : "memory");
    return result;
}

static inline int sys_gfx_text_mode(const uint8_t palette[16][3]) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_GFX_TEXT_MODE), "b"(palette) : "memory");
    return result;
}

static inline void sys_gfx_exit(void) {
    register int dummy_eax __asm__("eax") = SYS_GFX_EXIT;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline void sys_gfx_clear(uint8_t color) {
    register int dummy_eax __asm__("eax") = SYS_GFX_CLEAR;
    register uint8_t dummy_ebx __asm__("ebx") = color;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline void sys_gfx_swap(void) {
    register int dummy_eax __asm__("eax") = SYS_GFX_SWAP;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline void sys_gfx_putpixel(int x, int y, uint8_t color) {
    register int dummy_eax __asm__("eax") = SYS_GFX_PUTPIXEL;
    register int dummy_ebx __asm__("ebx") = x;
    register int dummy_ecx __asm__("ecx") = y;
    register uint8_t dummy_edx __asm__("edx") = color;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_gfx_line(int x0, int y0, int x1, int y1, uint8_t color) {
    register int dummy_eax __asm__("eax") = SYS_GFX_LINE;
    register uint32_t dummy_ebx __asm__("ebx") = PACK_XY(x0, y0);
    register uint32_t dummy_ecx __asm__("ecx") = PACK_XY(x1, y1);
    register uint8_t dummy_edx __asm__("edx") = color;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_gfx_rect(int x, int y, int w, int h, uint8_t color) {
    register int dummy_eax __asm__("eax") = SYS_GFX_RECT;
    register uint32_t dummy_ebx __asm__("ebx") = PACK_XY(x, y);
    register uint32_t dummy_ecx __asm__("ecx") = PACK_WH(w, h);
    register uint8_t dummy_edx __asm__("edx") = color;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_gfx_fillrect(int x, int y, int w, int h, uint8_t color) {
    register int dummy_eax __asm__("eax") = SYS_GFX_FILLRECT;
    register uint32_t dummy_ebx __asm__("ebx") = PACK_XY(x, y);
    register uint32_t dummy_ecx __asm__("ecx") = PACK_WH(w, h);
    register uint8_t dummy_edx __asm__("edx") = color;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_gfx_circle(int cx, int cy, int r, uint8_t color) {
    uint32_t packed = ((uint32_t)r << 8) | color;
    register int dummy_eax __asm__("eax") = SYS_GFX_CIRCLE;
    register int dummy_ebx __asm__("ebx") = cx;
    register int dummy_ecx __asm__("ecx") = cy;
    register uint32_t dummy_edx __asm__("edx") = packed;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_gfx_fillrect_gradient(int x, int y, int w, int h,
                                             uint8_t c_start, uint8_t c_end,
                                             int orientation) {
    uint32_t colors = ((uint32_t)c_start << 16) | ((uint32_t)c_end << 8) | orientation;
    register int dummy_eax __asm__("eax") = SYS_GFX_FILLRECT_GRADIENT;
    register uint32_t dummy_ebx __asm__("ebx") = PACK_XY(x, y);
    register uint32_t dummy_ecx __asm__("ecx") = PACK_WH(w, h);
    register uint32_t dummy_edx __asm__("edx") = colors;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline int sys_get_time(sys_time_t *time) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_TIME_GET), "b"(time) : "memory");
    return ret;
}

static inline int sys_gfx_load_bmp(const char *path, int x, int y) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_LOAD_BMP), "b"(path), "c"(x), "d"(y));
    return ret;
}

static inline int sys_gfx_load_bmp_ex(const char *path, int x, int y, int transparent) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_LOAD_BMP_EX), "b"(path), "c"(PACK_XY(x, y)), "d"(transparent));
    return ret;
}

static inline int sys_gfx_cache_bmp(const char *path, gfx_cached_bmp_t *out) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_CACHE_BMP), "b"(path), "c"(out) : "memory");
    return ret;
}

static inline void sys_gfx_draw_cached(gfx_cached_bmp_t *bmp, int x, int y, int transparent) {
    __asm__ volatile("int $0x80" :: "a"(SYS_GFX_DRAW_CACHED), "b"(bmp), "c"(PACK_XY(x, y)), "d"(transparent));
}

/* Draw a sub-rectangle of a cached bitmap
   Parameters packed into a small struct on the stack and pointer passed in EBX. Returns 0 on success, -1 on error. */
static inline int sys_gfx_draw_cached_partial(gfx_cached_bmp_t *bmp, int dest_x, int dest_y,
                                              int src_x, int src_y, int src_w, int src_h,
                                              int transparent) {
    int ret;
    struct {
        gfx_cached_bmp_t *bmp;
        int dest_x;
        int dest_y;
        int src_x;
        int src_y;
        int src_w;
        int src_h;
        int transparent;
    } params;

    params.bmp = bmp;
    params.dest_x = dest_x;
    params.dest_y = dest_y;
    params.src_x = src_x;
    params.src_y = src_y;
    params.src_w = src_w;
    params.src_h = src_h;
    params.transparent = transparent;

    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_DRAW_CACHED_PARTIAL), "b"(&params) : "memory");
    return ret;
}

/* Load BMP and draw scaled to region (no transparency). Returns 0 on success, -1 on error. */
static inline int sys_gfx_load_bmp_scaled(const char *path, int dest_x, int dest_y, int dest_w, int dest_h) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_LOAD_BMP_SCALED), "b"(path), "c"(PACK_XY(dest_x, dest_y)), "d"(PACK_WH(dest_w, dest_h)));
    return ret;
}

/* Load BMP, scale to target dimensions, and cache it. Returns 0 on success, -1 on error. */
static inline int sys_gfx_cache_bmp_scaled(const char *path, int target_w, int target_h, gfx_cached_bmp_t *out) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_CACHE_BMP_SCALED), "b"(path), "c"(PACK_WH(target_w, target_h)), "d"(out) : "memory");
    return ret;
}

static inline int sys_gfx_set_palette_data(const uint8_t palette[16][3]) {
    int ret;
    register const uint8_t *dummy_ebx __asm__("ebx") = (const uint8_t *)palette;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_SET_PALETTE_DATA), "b"(dummy_ebx) : "memory");
    return ret;
}

static inline int sys_gfx_get_palette_data(uint8_t palette[16][3]) {
    int ret;
    register uint8_t *dummy_ebx __asm__("ebx") = (uint8_t *)palette;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_GET_PALETTE_DATA), "b"(dummy_ebx) : "memory");
    return ret;
}

static inline int sys_gfx_get_display_info(sys_display_info_t *info) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_GET_DISPLAY_INFO), "b"(info) : "memory");
    return ret;
}

static inline size_t sys_gfx_region_size(int width, int height) {
    size_t result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_GFX_REGION_SIZE), "b"(width), "c"(height));
    return result;
}

static inline int sys_gfx_save_region(sys_gfx_region_t *region) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_GFX_SAVE_REGION), "b"(region) : "memory");
    return result;
}

static inline int sys_gfx_restore_region(const sys_gfx_region_t *region) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_GFX_RESTORE_REGION), "b"(region) : "memory");
    return result;
}

static inline int sys_gfx_dither_rect(const sys_gfx_region_t *region,
                                      int c1, int c2) {
    int result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "a"(SYS_GFX_DITHER_RECT), "b"(region),
                       "c"((uint32_t)(uint8_t)c1 |
                            ((uint32_t)(uint8_t)c2 << 8)));
    return result;
}

/* Frame N of a pinned GIF is loaded as an image path of the form "FILE.GIF#N". */
static inline int sys_gfx_gif_info(const char *path, sys_gif_info_t *info) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_GIF_INFO), "b"(path), "c"(info) : "memory");
    return ret;
}

static inline int sys_gfx_gif_pixels(const char *path, uint8_t *pixels, uint32_t size) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_GIF_PIXELS), "b"(path), "c"(pixels), "d"(size) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_discover(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_DISCOVER) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_get_mode(unsigned index, sys_vbe_mode_t *mode) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_GET_MODE),
                     "b"(index), "c"(mode) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_try(unsigned index) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_TRY),
                     "b"(index) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_confirm(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_CONFIRM) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_revert(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_REVERT) : "memory");
    return ret;
}

static inline int sys_gfx_vbe_state(sys_vbe_state_t *state) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GFX_VBE_STATE),
                     "b"(state) : "memory");
    return ret;
}

static inline void sys_gfx_free_cached(gfx_cached_bmp_t *bmp) {
    __asm__ volatile("int $0x80" :: "a"(SYS_GFX_FREE_CACHED), "b"(bmp));
}

static inline void sys_get_mouse_state(int *x, int *y, unsigned char *buttons) {
    register int dummy_eax __asm__("eax") = SYS_MOUSE_GET_STATE;
    register int *dummy_ebx __asm__("ebx") = x;
    register int *dummy_ecx __asm__("ecx") = y;
    register unsigned char *dummy_edx __asm__("edx") = buttons;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
    /* GCC's inline assembly constraints weren't properly telling the compiler that syscalls modify their input registers */
}

static inline void sys_mouse_draw_cursor(int x, int y, int full_redraw) {
    register int dummy_eax __asm__("eax") = SYS_MOUSE_DRAW_CURSOR;
    register int dummy_ebx __asm__("ebx") = x;
    register int dummy_ecx __asm__("ecx") = y;
    register int dummy_edx __asm__("edx") = full_redraw;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
}

static inline void sys_mouse_invalidate(void) {
    register int dummy_eax __asm__("eax") = SYS_MOUSE_INVALIDATE;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline void sys_mouse_center(void) {
    register int dummy_eax __asm__("eax") = SYS_MOUSE_CENTER;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline void sys_mouse_set_cursor(int mode) {
    register int dummy_eax __asm__("eax") = SYS_MOUSE_SET_CURSOR;
    register int dummy_ebx __asm__("ebx") = mode;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline int sys_mouse_set_cursor_file(const char *path) {
    int ret;
    register const char *dummy_ebx __asm__("ebx") = path;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_MOUSE_SET_CURSOR_FILE), "b"(dummy_ebx) : "memory");
    return ret;
}

static inline void sys_mouse_busy_begin(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_MOUSE_BUSY), "b"(1) : "memory");
}

static inline void sys_mouse_busy_end(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_MOUSE_BUSY), "b"(0) : "memory");
}
static inline int sys_win_msgbox(const char *msg, const char *btn, const char *title) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_MSGBOX), "b"(msg), "c"(btn), "d"(title));
    return ret;
}

static inline int sys_win_msgbox_preserve(const char *msg, const char *btn, const char *title) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_MSGBOX_PRESERVE),
                     "b"(msg), "c"(btn), "d"(title) : "memory");
    return ret;
}

static inline int sys_win_display_confirm(const char *msg, const char *btn, const char *title) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_DISPLAY_CONFIRM),
                     "b"(msg), "c"(btn), "d"(title) : "memory");
    return ret;
}

static inline void sys_busywait(uint32_t ms) {
    uint32_t start = sys_uptime();
    uint32_t end = start + (ms / 10);
    while (sys_uptime() < end) {
        __asm__ volatile("pause");
    }
}

static inline void* sys_win_create_form(const char *title, int x, int y, int w, int h) {
    void *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_CREATE_FORM), "b"(title), "c"(PACK_XY(x, y)), "d"(PACK_WH(w, h)));
    return ret;
}

static inline int sys_win_set_size(void *form, int w, int h) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_SET_SIZE),
                     "b"(form), "c"(w), "d"(h) : "memory");
    return ret;
}

static inline void sys_win_add_control(void *form, gui_control_t *ctrl) {
    register int dummy_eax __asm__("eax") = SYS_WIN_ADD_CONTROL;
    register void *dummy_ebx __asm__("ebx") = form;
    register gui_control_t *dummy_ecx __asm__("ecx") = ctrl;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx));
}

static inline int sys_win_pump_events(void *form, sys_win_event_t *event) {
    extern int oslet_display_init(void);
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_PUMP_EVENTS), "b"(form), "c"(event) : "memory");
    if (ret == 0 && event && event->type == SYS_WIN_EVENT_RESIZE &&
        oslet_display_init() != 0) {
        sys_win_msgbox("Unable to query display dimensions.", "OK", "Display");
        return -1;
    }
    return ret;
}

static inline int sys_win_cycle_preview(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_CYCLE_PREVIEW));
    return ret;
}

static inline int sys_win_cycle_commit(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_CYCLE_COMMIT));
    return ret;
}

static inline int sys_win_restore_form(void *form) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_RESTORE_FORM), "b"(form));
    return ret;
}

static inline void sys_win_force_full_redraw(void) {
    register int dummy_eax __asm__("eax") = SYS_WIN_FORCE_FULL_REDRAW;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline int sys_win_is_focused(void *form) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_IS_FOCUSED), "b"(form));
    return ret;
}

/* Draw a raw pixel buffer into a form. Buffer format: one byte per pixel (color index 0-15).
   Parameters: form, buffer pointer, buffer width/height, src_x,src_y,src_w,src_h, dest_x,dest_y (relative to client area), transparent (0=no,1=skip color 5)
   Returns 0 on success or -1 on error. */
static inline int sys_win_draw_buffer(void *form, const uint8_t *buffer, int buf_w, int buf_h,
                                      int src_x, int src_y, int src_w, int src_h,
                                      int dest_x, int dest_y, int transparent) {
    int ret;
    struct {
        void *form;
        const uint8_t *buffer;
        int buf_w;
        int buf_h;
        int src_x;
        int src_y;
        int src_w;
        int src_h;
        int dest_x;
        int dest_y;
        int transparent;
    } params;

    params.form = form;
    params.buffer = buffer;
    params.buf_w = buf_w;
    params.buf_h = buf_h;
    params.src_x = src_x;
    params.src_y = src_y;
    params.src_w = src_w;
    params.src_h = src_h;
    params.dest_x = dest_x;
    params.dest_y = dest_y;
    params.transparent = transparent;

    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_DRAW_BUFFER), "b"(&params) : "memory");
    return ret;
}

static inline void sys_win_draw(void *form) {
    register int dummy_eax __asm__("eax") = SYS_WIN_DRAW;
    register void *dummy_ebx __asm__("ebx") = form;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline void sys_win_destroy_form(void *form) {
    register int dummy_eax __asm__("eax") = SYS_WIN_DESTROY_FORM;
    register void *dummy_ebx __asm__("ebx") = form;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline void sys_win_set_icon(void *form, const char *icon_path) {
    register int dummy_eax __asm__("eax") = SYS_WIN_SET_ICON;
    register void *dummy_ebx __asm__("ebx") = form;
    register const char *dummy_ecx __asm__("ecx") = icon_path;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx) :: "memory");
}

static inline int sys_win_set_title(void *form, const char *title) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_SET_TITLE), "b"(form), "c"(title) : "memory");
    return ret;
}

static inline int sys_win_textbox_replace(void *form, int16_t id,
                                          const char *text, uint32_t length) {
    sys_textbox_replace_t request = { text, length };
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_TEXTBOX_REPLACE),
                     "b"(form), "c"(id), "d"(&request) : "memory");
    return ret;
}

static inline int sys_win_textbox_get_length(void *form, int16_t id, uint32_t *length) {
    int ret;
    if (!length) return -1;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_TEXTBOX_GET_LENGTH),
                     "b"(form), "c"(id) : "memory");
    if (ret < 0) return ret;
    *length = (uint32_t)ret;
    return 0;
}

static inline int sys_win_textbox_copy_range(void *form, int16_t id,
                                             uint32_t offset, char *destination,
                                             uint32_t length) {
    sys_textbox_range_t request = { offset, length, destination };
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_TEXTBOX_COPY_RANGE),
                     "b"(form), "c"(id), "d"(&request) : "memory");
    return ret;
}

static inline int sys_win_focus_control(void *form, int16_t id) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_FOCUS_CONTROL),
                     "b"(form), "c"(id) : "memory");
    return ret;
}

static inline int sys_win_textbox_select_range(void *form, int16_t id,
                                               uint32_t offset, uint32_t length) {
    sys_textbox_range_t request = { offset, length, NULL };
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_TEXTBOX_SELECT_RANGE),
                     "b"(form), "c"(id), "d"(&request) : "memory");
    return ret;
}

static inline void sys_win_set_resizable(void *form, int resizable) {
    register int dummy_eax __asm__("eax") = SYS_WIN_SET_RESIZABLE;
    register void *dummy_ebx __asm__("ebx") = form;
    register int dummy_ecx __asm__("ecx") = resizable;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx) :: "memory");
}

static inline void sys_win_redraw_all(void) {
    register int dummy_eax __asm__("eax") = SYS_WIN_REDRAW_ALL;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline void sys_win_mark_dirty(void *form) {
    register int dummy_eax __asm__("eax") = SYS_WIN_MARK_DIRTY;
    register void *dummy_ebx __asm__("ebx") = form;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

/* Mark an arbitrary screen rectangle dirty and trigger compositor redraw for
   windows that intersect it. Parameters: x, y, w, h. */
static inline void sys_win_mark_dirty_rect(int x, int y, int w, int h) {
    register int dummy_eax __asm__("eax") = SYS_WIN_MARK_DIRTY_RECT;
    struct { int x; int y; int w; int h; } params;
    params.x = x; params.y = y; params.w = w; params.h = h;
    register void *dummy_ebx __asm__("ebx") = &params;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

/* Draw a taskbar button using kernel's unified button rendering */
static inline void sys_win_draw_taskbar_button(int x, int y, int w, int h, const char *icon_path, const char *label, int pressed, uint8_t bg_color) {
    register int dummy_eax __asm__("eax") = SYS_WIN_DRAW_TASKBAR_BUTTON;
    struct { int x; int y; int w; int h; const char *icon; const char *label; int pressed; uint8_t color; } params;
    params.x = x; params.y = y; params.w = w; params.h = h;
    params.icon = icon_path; params.label = label; params.pressed = pressed; params.color = bg_color;
    register void *dummy_ebx __asm__("ebx") = &params;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline int sys_get_key_nonblock(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GET_KEY_NONBLOCK));
    return ret;
}

static inline int sys_get_alt_key(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_GET_ALT_KEY));
    return ret;
}

static inline gui_control_t* sys_win_get_control(void *form, int16_t id) {
    gui_control_t *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_GET_CONTROL), "b"(form), "c"(id));
    return ret;
}

static inline int sys_ctrl_set_prop(void *form, int16_t ctrl_id, int prop_id, uint32_t value) {
    uint32_t packed = ((uint32_t)ctrl_id << 16) | (prop_id & 0xFFFF);
    int ret;
    register int dummy_eax __asm__("eax") = SYS_WIN_CTRL_SET_PROP;
    register void *dummy_ebx __asm__("ebx") = form;
    register uint32_t dummy_ecx __asm__("ecx") = packed;
    register uint32_t dummy_edx __asm__("edx") = value;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx), "+r"(dummy_ecx), "+r"(dummy_edx) :: "memory");
    ret = dummy_eax;
    return ret;
}

static inline uint32_t sys_ctrl_get_prop(void *form, int16_t ctrl_id, int prop_id) {
    uint32_t packed = ((uint32_t)ctrl_id << 16) | (prop_id & 0xFFFF);
    uint32_t ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_CTRL_GET_PROP), "b"(form), "c"(packed));
    return ret;
}

/*
 * High-level control property API
 * Usage examples:
 *   ctrl_set_text(form, 3, "Hello");           // Label.Text = "Hello"
 *   ctrl_set_text(form, 5, textbox->text);     // Label.Text = TextBox.Text
 *   ctrl_set_image(form, 2, "/path/to.bmp");   // PictureBox.Image = path
 *   ctrl_set_checked(form, 4, 1);              // CheckBox.Checked = true
 *   int checked = ctrl_get_checked(form, 4);   // if (CheckBox.Checked)
 */


static inline void ctrl_set_text(void *form, int16_t id, const char *text) {
    sys_ctrl_set_prop(form, id, PROP_TEXT, (uint32_t)text);
}
static inline const char* ctrl_get_text(void *form, int16_t id) {
    return (const char*)sys_ctrl_get_prop(form, id, PROP_TEXT);
}

static inline void ctrl_set_checked(void *form, int16_t id, int checked) {
    sys_ctrl_set_prop(form, id, PROP_CHECKED, checked);
}
static inline int ctrl_get_checked(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_CHECKED);
}

static inline void ctrl_set_image(void *form, int16_t id, const char *path) {
    sys_ctrl_set_prop(form, id, PROP_IMAGE, (uint32_t)path);
}

static inline void ctrl_set_buffer(void *form, int16_t id, const uint8_t *pixels, int w, int h) {
    sys_picturebox_buffer_t buf;
    buf.pixels = pixels;
    buf.w = (uint16_t)w;
    buf.h = (uint16_t)h;
    sys_ctrl_set_prop(form, id, PROP_BUFFER, (uint32_t)&buf);
}

static inline void ctrl_tree_set_items(void *form, int16_t id, const sys_tree_item_t *items, uint16_t count) {
    sys_tree_items_t batch;
    batch.items = items;
    batch.count = count;
    sys_ctrl_set_prop(form, id, PROP_TREE_ITEMS, (uint32_t)&batch);
}

static inline void ctrl_tree_set_icons(void *form, int16_t id, const char *closed_path, const char *open_path) {
    if (closed_path) sys_ctrl_set_prop(form, id, PROP_TREE_ICON_CLOSED, (uint32_t)closed_path);
    if (open_path) sys_ctrl_set_prop(form, id, PROP_TREE_ICON_OPEN, (uint32_t)open_path);
}

static inline void ctrl_tree_set_selected(void *form, int16_t id, int index) {
    sys_ctrl_set_prop(form, id, PROP_TREE_SELECTED, (uint32_t)index);
}

static inline int ctrl_tree_get_selected(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_TREE_SELECTED);
}

static inline int ctrl_tree_get_action(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_TREE_ACTION);
}

static inline int ctrl_tree_get_action_index(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_TREE_ACTION_INDEX);
}

static inline void ctrl_tree_clear_action(void *form, int16_t id) {
    sys_ctrl_set_prop(form, id, PROP_TREE_ACTION, TREE_ACTION_NONE);
}

static inline void ctrl_tree_set_hscroll(void *form, int16_t id, int scroll) {
    sys_ctrl_set_prop(form, id, PROP_TREE_HSCROLL, (uint32_t)scroll);
}

static inline void ctrl_list_set_items(void *form, int16_t id, const sys_list_item_t *items, uint16_t count) {
    sys_list_items_t batch;
    batch.items = items;
    batch.count = count;
    sys_ctrl_set_prop(form, id, PROP_LIST_ITEMS, (uint32_t)&batch);
}

static inline void ctrl_list_set_selected(void *form, int16_t id, int index) {
    sys_ctrl_set_prop(form, id, PROP_LIST_SELECTED, (uint32_t)index);
}

static inline int ctrl_list_get_selected(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_LIST_SELECTED);
}

static inline int ctrl_list_get_action(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_LIST_ACTION);
}

static inline int ctrl_list_get_action_index(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_LIST_ACTION_INDEX);
}

static inline void ctrl_list_clear_action(void *form, int16_t id) {
    sys_ctrl_set_prop(form, id, PROP_LIST_ACTION, LIST_ACTION_NONE);
}

static inline void ctrl_set_pos(void *form, int16_t id, int x, int y) {
    sys_ctrl_set_prop(form, id, PROP_X, x);
    sys_ctrl_set_prop(form, id, PROP_Y, y);
}

static inline void ctrl_set_size(void *form, int16_t id, int w, int h) {
    sys_ctrl_set_prop(form, id, PROP_W, w);
    sys_ctrl_set_prop(form, id, PROP_H, h);
}

static inline void ctrl_set_fg(void *form, int16_t id, int color) {
    sys_ctrl_set_prop(form, id, PROP_FG, color);
}
static inline void ctrl_set_bg(void *form, int16_t id, int color) {
    sys_ctrl_set_prop(form, id, PROP_BG, color);
}

static inline void ctrl_set_visible(void *form, int16_t id, int visible) {
    sys_ctrl_set_prop(form, id, PROP_VISIBLE, visible);
}

static inline void ctrl_set_enabled(void *form, int16_t id, int enabled) {
    /* Repurposed: used by PictureBox to store image-mode (0=center,1=stretch).
       Also serves as a general 'enabled' flag placeholder (currently unused elsewhere). */
    sys_ctrl_set_prop(form, id, PROP_ENABLED, enabled);
}
static inline int ctrl_get_enabled(void *form, int16_t id) {
    return (int)sys_ctrl_get_prop(form, id, PROP_ENABLED);
}

static inline void ctrl_textbox_edit(void *form, int16_t id, int command) {
    sys_ctrl_set_prop(form, id, PROP_TEXTBOX_EDIT, command);
}

static inline void sys_win_invalidate_icons(void) {
    register int dummy_eax __asm__("eax") = SYS_WIN_INVALIDATE_ICONS;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax) :: "memory");
}

static inline int sys_win_check_redraw(void) {
    register int result __asm__("eax") = SYS_WIN_CHECK_REDRAW;
    __asm__ volatile("int $0x80" : "+r"(result) :: "memory");
    return result;
}

static inline void sys_win_get_dirty_rect(int *out) {
    register int eax __asm__("eax") = SYS_WIN_GET_DIRTY_RECT;
    register int ebx __asm__("ebx") = (int)out;
    __asm__ volatile("int $0x80" : "+r"(eax) : "r"(ebx) : "memory");
}

/* Redraw a single control by ID without affecting the window frame,
   titlebar, or other controls. This avoids the full-window redraw cascade
   that causes flicker in unrelated windows (e.g. Terminal, menus). */
static inline void sys_win_redraw_control(void *form, int16_t ctrl_id) {
    register int eax __asm__("eax") = SYS_WIN_REDRAW_CONTROL;
    register void *ebx __asm__("ebx") = form;
    register int16_t ecx __asm__("ecx") = ctrl_id;
    __asm__ volatile("int $0x80" : "+r"(eax), "+r"(ebx), "+r"(ecx) : : "memory");
}

static inline sys_theme_t* sys_win_get_theme(void) {
    sys_theme_t *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_GET_THEME));
    return ret;
}

static inline void* sys_wm_get_topmost_at(int x, int y) {
    void *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_GET_TOPMOST_AT), "b"(x), "c"(y));
    return ret;
}

static inline int sys_sound_detected(void) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_SOUND_DETECTED));
    return ret;
}

static inline void sys_sound_set_volume(uint8_t left, uint8_t right) {
    __asm__ volatile("int $0x80" :: "a"(SYS_SOUND_SET_VOLUME), "b"(left), "c"(right));
}

static inline void sys_sound_stop(void) {
    __asm__ volatile("int $0x80" :: "a"(SYS_SOUND_STOP));
}

static inline int sys_sound_play_wav(const char *path) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_SOUND_PLAY_WAV), "b"(path));
    return ret;
}

static inline uint32_t sys_sound_get_volume(void) {
    uint32_t ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_SOUND_GET_VOLUME));
    return ret;
}

/* Event loop helper for standard applications */
typedef int (*sys_event_handler_t)(void *form, const sys_win_event_t *event, void *userdata);

static inline void sys_win_run_event_loop(void *form, sys_event_handler_t handler, void *userdata) {
    int running = 1;
    while (running) {
        sys_win_event_t event;
        if (sys_win_pump_events(form, &event) != 0) {
            running = 0;
            continue;
        }
        
        if (event.type == SYS_WIN_EVENT_CLOSE) {
            if (form)
                sys_win_destroy_form(form);
            sys_win_redraw_all();
            running = 0;
            continue;
        }
        
        if (event.type == SYS_WIN_EVENT_REDRAW) {
            sys_win_mark_dirty(form);
        }

        if (event.type == SYS_WIN_EVENT_WINDOW_CHANGED || event.type == SYS_WIN_EVENT_RESIZE) {
            sys_win_draw(form);
            sys_win_force_full_redraw();
            sys_win_invalidate_icons();
        }
        
        if (!form) {
            sys_sleep(10);
            continue;
        }

        /* Call the handler for all events.
           This lets applications receive periodic callbacks and respond to user interactions
           without spinning their own event loop. */
        if (handler && handler(form, &event, userdata) != 0) {
            running = 0;
        }
        
        sys_sleep(10);
    }
}

static inline void sys_win_menubar_enable(void *form) {
    register int dummy_eax __asm__("eax") = SYS_WIN_MENUBAR_ENABLE;
    register void *dummy_ebx __asm__("ebx") = form;
    __asm__ volatile("int $0x80" : "+r"(dummy_eax), "+r"(dummy_ebx) :: "memory");
}

static inline int sys_win_menubar_add_menu(void *form, const char *title) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_MENUBAR_ADD_MENU), "b"(form), "c"(title));
    return ret;
}

static inline int sys_win_menubar_add_item(void *form, int menu_index, const char *text, int action_id) {
    int ret;
    uint32_t packed = ((uint32_t)menu_index << 16) | (action_id & 0xFFFF);
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_MENUBAR_ADD_ITEM), "b"(form), "c"(text), "d"(packed));
    return ret;
}

static inline int sys_win_menubar_add_separator(void *form, int menu_index) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_WIN_MENUBAR_ADD_SEPARATOR), "b"(form), "c"(menu_index));
    return ret;
}

/* ---- Virtual Console structs and wrappers ---- */

typedef struct {
    uint8_t chars[80 * 25];
    uint8_t attrs[80 * 25];
    int cursor_x;
    int cursor_y;
} sys_vc_screen_t;

#define SYS_VC_MAX_COLS 240
#define SYS_VC_MAX_ROWS 135

/* offset counts history rows back from the live screen. The arrays must hold
   capacity cells; returned rows are packed with cols cells per row. */
typedef struct {
    uint8_t *chars;
    uint8_t *attrs;
    int capacity;
    int offset;
    int cols, rows;
    int cursor_x, cursor_y;
    int history_lines;
    uint32_t history_sequence;
} sys_vc_view_t;

static inline void *sys_vc_create(void) {
    void *ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_CREATE));
    return ret;
}

static inline void sys_vc_destroy(void *vc) {
    __asm__ volatile("int $0x80" :: "a"(SYS_VC_DESTROY), "b"(vc));
}

static inline int sys_vc_attach(void *vc, int tid) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_ATTACH), "b"(vc), "c"(tid));
    return ret;
}

static inline int sys_vc_read(void *vc, sys_vc_screen_t *out) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_READ), "b"(vc), "c"(out) : "memory");
    return ret;
}

static inline void sys_vc_send_key(void *vc, int key) {
    __asm__ volatile("int $0x80" :: "a"(SYS_VC_SEND_KEY), "b"(vc), "c"(key));
}

static inline int sys_vc_dirty(void *vc) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_DIRTY), "b"(vc));
    return ret;
}

static inline int sys_vc_resize(void *vc, int cols, int rows) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_RESIZE), "b"(vc), "c"(cols), "d"(rows) : "memory");
    return ret;
}

static inline int sys_vc_read_view(void *vc, sys_vc_view_t *view) {
    int ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(SYS_VC_READ_VIEW), "b"(vc), "c"(view) : "memory");
    return ret;
}
