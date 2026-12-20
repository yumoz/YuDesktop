#ifndef YUDESKTOP_NATIVE_H
#define YUDESKTOP_NATIVE_H

/*
 * YuDesktop native layer: pure C ABI for Rust FFI.
 * Windows x64 only. Caller must free returned strings via yd_free_string.
 */

#ifdef _WIN32
#define YD_API __declspec(dllexport)
#else
#define YD_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Desktop item callback: path is UTF-8, is_shortcut marks .lnk files. */
typedef void (*YD_ITEM_CALLBACK)(const char* path, int is_shortcut, void* user_data);

/* Enumerate direct children of a directory; returns count, -1 on failure. */
YD_API int yd_enum_items(const char* directory, YD_ITEM_CALLBACK callback, void* user_data);

/* Resolve .lnk shortcut target; returns 1 on success, 0 on failure. */
YD_API int yd_resolve_shortcut(const char* shortcut_path, char** out_target);

/* Move file/directory; returns 0 on success, Win32 error code otherwise. */
YD_API int yd_move_item(const char* from, const char* to);

/* Get desktop directory path (UTF-8); returns 1 on success. */
YD_API int yd_desktop_dir(char** out_path);

/* ---- Desktop icon position control (S2) ----
 * Operates on the real SysListView32 desktop via cross-process LVM messages.
 * Never hides icons and never moves files; only changes icon display positions.
 */

/* Locate the desktop SysListView32 window. Returns 1 on success. */
YD_API int yd_find_desktop_listview(void);

/* Desktop icon item: name (UTF-8), x/y position in desktop client coords. */
typedef struct {
    char name[260];
    int x;
    int y;
} YD_DESKTOP_ITEM;

/* Enumerate desktop icons with positions.
 * out_items: caller-allocated array; capacity = number of entries.
 * Returns number of items written, or -1 on failure.
 */
YD_API int yd_enum_desktop_items(YD_DESKTOP_ITEM* out_items, int capacity);

/* Get one icon's position by name (UTF-8). Returns 1 on success. */
YD_API int yd_get_item_pos(const char* name, int* out_x, int* out_y);

/* Set one icon's position by name (UTF-8). Returns 1 on success. */
YD_API int yd_set_item_pos(const char* name, int x, int y);

/* Snap an icon into a grid cell inside a rectangle.
 * rect: left, top, right, bottom; cell_w/cell_h: grid cell size.
 * Returns 1 on success.
 */
YD_API int yd_snap_to_grid(const char* name, int left, int top, int right, int bottom,
                           int cell_w, int cell_h);

/* ---- Grid overlay window (S3) ----
 * Transparent topmost window that draws grid rectangles only.
 * Mouse passes through; real desktop icons remain interactive.
 */

typedef struct {
    int left;
    int top;
    int right;
    int bottom;
    char title[128];
} YD_GRID_RECT;

/* Create / destroy the grid overlay. Returns 1 on success. */
YD_API int yd_grid_window_create(void);
YD_API void yd_grid_window_destroy(void);

/* Replace grid rectangles (count entries). Returns 1 on success. */
YD_API int yd_grid_window_set_rects(const YD_GRID_RECT* rects, int count);

/* Show / hide the overlay. Returns 1 on success. */
YD_API int yd_grid_window_set_visible(int visible);

/* Virtual screen size (multi-monitor). Returns 1 on success. */
YD_API int yd_virtual_screen_size(int* out_w, int* out_h);

/* ---- Desktop context menu (S4, portable, no registry) ----
 * Callback action codes: 1=sort, 2=restore, 3=toggle-grid.
 */
typedef void (*YD_MENU_CALLBACK)(int);

/* Install/uninstall the desktop right-click menu hook. Returns 1 on success. */
YD_API int yd_install_context_menu(YD_MENU_CALLBACK callback);
YD_API void yd_uninstall_context_menu(void);

/* Run/stop the Win32 message loop (required for the context menu hook). */
YD_API int yd_run_message_loop(void);
YD_API void yd_quit_message_loop(void);

/* ---- Desktop pet window (S5, GDI layered window) ---- */
YD_API int yd_pet_window_create(void);
YD_API void yd_pet_window_destroy(void);
YD_API int yd_pet_set_status(const char* text);
YD_API int yd_pet_show_bubble(int visible);
YD_API int yd_pet_set_click_callback(void (*callback)(void));
YD_API int yd_pet_window_set_visible(int visible);

/* Free a string allocated by this library. */
YD_API void yd_free_string(char* s);

#ifdef __cplusplus
}
#endif

#endif /* YUDESKTOP_NATIVE_H */
