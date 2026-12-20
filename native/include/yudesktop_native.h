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

/* Free a string allocated by this library. */
YD_API void yd_free_string(char* s);

#ifdef __cplusplus
}
#endif

#endif /* YUDESKTOP_NATIVE_H */
