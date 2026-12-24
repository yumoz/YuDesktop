#ifndef YUDESKTOP_NATIVE_H
#define YUDESKTOP_NATIVE_H

/*
 * YuDesktop native layer: pure C ABI for Rust FFI.
 * Windows x64 only.
 */

#ifdef _WIN32
#define YD_API __declspec(dllexport)
#else
#define YD_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Grid overlay window ----
 * Transparent topmost layered window drawing translucent grid boxes with
 * their items (icons + labels). Each grid is a self-contained desktop
 * container: double-click an item launches it, files can be dropped onto it.
 */

typedef struct {
    int left;
    int top;
    int right;
    int bottom;
    int collapsed;
    int view; /* 0 = icon grid, 1 = list */
    char title[128];
} YD_GRID_RECT;

/* One item reference passed in a flat array to yd_grid_window_set_items.
 * grid_index refers to the index in the rect list passed to set_rects. */
typedef struct {
    int grid_index;
    const char* name;
    const char* path;
} YD_GRID_ITEM_REF;

typedef struct {
    int fill_r, fill_g, fill_b, fill_a;
    int border_r, border_g, border_b, border_a;
    int title_r, title_g, title_b, title_a;
    int text_r, text_g, text_b, text_a;
    int hover_r, hover_g, hover_b, hover_a;
} YD_GRID_THEME;

/* Create / destroy the grid overlay. Returns 1 on success. */
YD_API int yd_grid_window_create(void);
YD_API void yd_grid_window_destroy(void);

/* Replace grid rectangles (count entries). Returns 1 on success. */
YD_API int yd_grid_window_set_rects(const YD_GRID_RECT* rects, int count);

/* Replace all items of all grids in one call. Returns 1 on success. */
YD_API int yd_grid_window_set_items(const YD_GRID_ITEM_REF* items, int count);

/* Apply the drawing theme. Returns 1 on success. */
YD_API int yd_grid_window_set_theme(const YD_GRID_THEME* theme);

/* Remember current theme index / opacity percent (for menu check marks). */
YD_API int yd_grid_window_set_appearance(int theme_index, int opacity);

/* Show / hide the overlay. Returns 1 on success. */
YD_API int yd_grid_window_set_visible(int visible);

/* Set UI language for the grid context menu (0 = zh, 1 = en). */
YD_API int yd_grid_window_set_language(int lang);

/* Set the music folder used by the desktop music player widget (UTF-8). */
YD_API int yd_grid_window_set_music_dir(const char* path);

/* Grid interaction events (callback receives these codes):
 *   1   rect changed by drag/resize (index, new rect in virtual coords)
 *   2   hide grid `index`
 *   3   toggle grid `index` collapsed
 *   10  remove item (index = grid index, left = item index)
 *   11  open settings requested
 *   12  new grid requested
 *   13  new note requested
 *   14  sort items (index = grid index, left = sort mode 0 name / 1 kind / 2 time)
 *   15  set theme from grid menu (index = theme index)
 *   16  set opacity from grid menu (index = 0..100 percent)
 *   17  delete grid `index`
 *   18  display configuration changed (monitor added/removed/resized)
 *   19  item dragged: index = source grid, left = source item index,
 *       top = target grid (or -1 = desktop / move out), right = insertion index
 *   20  set grid view: index = grid, left = 0 icon grid / 1 list
 *   21  resync items after a shell context-menu action (index = grid):
 *       Rust prunes missing files and picks up files added in the grid folder
 */
typedef void (*YD_GRID_CALLBACK)(int event, int index, int left, int top, int right, int bottom);

/* Install the grid interaction callback. Returns 1 on success. */
YD_API int yd_grid_window_set_callback(YD_GRID_CALLBACK callback);

/* Files dropped onto a grid: called once per dropped path. */
typedef void (*YD_GRID_DROP_CALLBACK)(int grid_index, const char* path);
YD_API int yd_grid_window_set_drop_callback(YD_GRID_DROP_CALLBACK callback);

/* Rename requested from the grid menu: called with the new title (UTF-8). */
typedef void (*YD_GRID_RENAME_CALLBACK)(int grid_index, const char* title);
YD_API int yd_grid_window_set_rename_callback(YD_GRID_RENAME_CALLBACK callback);

/* Music folder chosen from the music widget settings menu (UTF-8 path). */
typedef void (*YD_GRID_MUSIC_DIR_CALLBACK)(const char* path);
YD_API int yd_grid_window_set_music_dir_callback(YD_GRID_MUSIC_DIR_CALLBACK callback);

/* Primary monitor rect in physical pixels. */
YD_API int yd_primary_screen_rect(int* out_x, int* out_y, int* out_w, int* out_h);

/* Active monitors as x,y,w,h quads in virtual-screen physical pixels, primary first.
 * Writes up to capacity quads and returns the number written. */
YD_API int yd_monitor_rects(int* out_xywh, int capacity);

/* Get the user's desktop directory (UTF-8, caller frees via yd_free_string). */
YD_API int yd_desktop_dir(char** out_path);

/* ---- Sticky notes ----
 * Small borderless note windows with a multiline edit control. Rust owns the
 * note list; yd_notes_sync reconciles native windows with it.
 */

typedef struct {
    char id[64];
    int left;
    int top;
    int right;
    int bottom;
    const char* text;
} YD_NOTE;

/* Note callback actions: 1 = rect changed, 2 = text changed, 3 = delete requested. */
typedef void (*YD_NOTE_CALLBACK)(const char* id, int action, int left, int top, int right,
                                 int bottom, const char* text);
YD_API int yd_notes_set_callback(YD_NOTE_CALLBACK callback);
YD_API int yd_notes_sync(const YD_NOTE* notes, int count);
YD_API void yd_notes_destroy_all(void);
YD_API int yd_notes_set_language(int lang);

/* ---- Settings window + system tray ----
 * Main UI: language, theme and grid management. Minimizing or closing the
 * window hides it into the notification area.
 */

/* Settings UI callback action codes:
 *   8   set theme            (index = theme index)
 *   9   set language         (index = 0 zh / 1 en)
 *   10  toggle overlay visibility
 *   11  quit application
 *   12  set grid opacity      (index = 0..100 percent)
 *   13  set autostart         (index = 0 off / 1 on)
 *   14  set music folder      (name = UTF-8 folder path)
 */
typedef void (*YD_SETTINGS_CALLBACK)(int action, int index, const char* name);

YD_API int yd_settings_create(void);
YD_API void yd_settings_show(void);
YD_API void yd_settings_hide(void);
YD_API void yd_settings_destroy(void);
YD_API int yd_settings_is_visible(void);
YD_API int yd_settings_set_callback(YD_SETTINGS_CALLBACK callback);

/* Data fill API (called by Rust; events are suppressed while updating). */
YD_API void yd_settings_begin_update(void);
YD_API void yd_settings_add_theme(const char* label);
YD_API void yd_settings_set_theme(int index);
YD_API void yd_settings_set_language(int lang);
YD_API void yd_settings_set_opacity(int percent);
YD_API void yd_settings_set_autostart(int enabled);
YD_API void yd_settings_set_version(const char* text);
YD_API void yd_settings_set_build_info(const char* text);
YD_API void yd_settings_set_changelog(const char* text);
YD_API void yd_settings_set_music_dir(const char* path);
YD_API void yd_settings_end_update(void);
YD_API void yd_settings_set_status(const char* text);

/* Auto-start with Windows (HKCU Run key). Returns 1/0. */
YD_API int yd_autostart_is_enabled(void);
YD_API int yd_autostart_set(int enable);

/* ---- Application helpers ---- */

/* Enable Per-Monitor-V2 DPI awareness (must be called before creating windows). */
YD_API void yd_init_dpi_awareness(void);

/* Single-instance guard: returns 1 if this is the first instance; if another
 * instance is running, activates its settings window and returns 0. */
YD_API int yd_single_instance_acquire(void);

/* Run/stop the Win32 message loop. */
YD_API int yd_run_message_loop(void);
YD_API void yd_quit_message_loop(void);

/* Free a string allocated by this library. */
YD_API void yd_free_string(char* s);

#ifdef __cplusplus
}
#endif

#endif /* YUDESKTOP_NATIVE_H */
