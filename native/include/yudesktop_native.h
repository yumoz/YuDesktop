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

/* Show / hide the overlay. Returns 1 on success. */
YD_API int yd_grid_window_set_visible(int visible);

/* Set UI language for the grid context menu (0 = zh, 1 = en). */
YD_API int yd_grid_window_set_language(int lang);

/* Grid interaction events (callback receives these codes):
 *   1   rect changed by drag/resize (index, new rect in virtual coords)
 *   2   hide grid `index`
 *   10  remove item (index = grid index, left = item index)
 *   11  open settings requested
 *   12  new grid requested
 */
typedef void (*YD_GRID_CALLBACK)(int event, int index, int left, int top, int right, int bottom);

/* Install the grid interaction callback. Returns 1 on success. */
YD_API int yd_grid_window_set_callback(YD_GRID_CALLBACK callback);

/* Files dropped onto a grid: called once per dropped path. */
typedef void (*YD_GRID_DROP_CALLBACK)(int grid_index, const char* path);
YD_API int yd_grid_window_set_drop_callback(YD_GRID_DROP_CALLBACK callback);

/* Primary monitor rect in physical pixels. */
YD_API int yd_primary_screen_rect(int* out_x, int* out_y, int* out_w, int* out_h);

/* ---- Settings window + system tray ----
 * Main UI: language, theme and grid management. Minimizing or closing the
 * window hides it into the notification area.
 */

/* Settings UI callback action codes:
 *   1   select grid          (index = grid index)
 *   2   new grid
 *   3   rename grid          (index, name = new title)
 *   4   delete grid          (index)
 *   5   toggle grid visible  (index)
 *   6   add item             (index, name = item path)
 *   7   remove item          (index, name = item path)
 *   8   set theme            (index = theme index)
 *   9   set language         (index = 0 zh / 1 en)
 *   10  toggle overlay visibility
 *   11  quit application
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
YD_API void yd_settings_add_grid(const char* label);
YD_API void yd_settings_add_item(const char* label, const char* path);
YD_API void yd_settings_select_grid(int index);
YD_API void yd_settings_set_title_text(const char* title);
YD_API void yd_settings_set_theme(int index);
YD_API void yd_settings_set_language(int lang);
YD_API void yd_settings_end_update(void);
YD_API void yd_settings_set_status(const char* text);

/* ---- Application helpers ---- */

/* Enable Per-Monitor-V2 DPI awareness (must be called before creating windows). */
YD_API void yd_init_dpi_awareness(void);

/* Single-instance guard: returns 1 if this is the first instance; if another
 * instance is running, activates its settings window and returns 0. */
YD_API int yd_single_instance_acquire(void);

/* Run/stop the Win32 message loop. */
YD_API int yd_run_message_loop(void);
YD_API void yd_quit_message_loop(void);

#ifdef __cplusplus
}
#endif

#endif /* YUDESKTOP_NATIVE_H */
