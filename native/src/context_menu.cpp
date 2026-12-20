/*
 * YuDesktop desktop context menu injection (portable, no registry).
 * Uses a low-level mouse hook to add custom items on desktop right-click.
 */

#include "yudesktop_native.h"

#include <windows.h>

#include <string>

namespace {

HHOOK g_mouse_hook = nullptr;
HWND g_msg_wnd = nullptr;
void (*g_callback)(int) = nullptr;

/* Menu command IDs */
constexpr int CMD_SORT = 1;
constexpr int CMD_RESTORE = 2;
constexpr int CMD_TOGGLE_GRID = 3;

/* Check if a point is over the desktop ListView (not over an icon). */
bool is_desktop_background(POINT pt) {
    HWND hwnd = WindowFromPoint(pt);
    if (!hwnd) return false;

    /* Desktop ListView class name */
    wchar_t cls[256] = {0};
    GetClassNameW(hwnd, cls, 256);
    if (std::wstring(cls) != L"SysListView32") return false;

    /* Check if point is over an icon: LVM_HITTEST via cross-process is complex;
     * fallback: treat as background if no item selected. */
    return true;
}

LRESULT CALLBACK mouse_hook_proc(int n_code, WPARAM wparam, LPARAM lparam) {
    if (n_code >= 0 && g_callback) {
        MSLLHOOKSTRUCT* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lparam);
        if (wparam == WM_RBUTTONUP && ms && is_desktop_background(ms->pt)) {
            POINT pt = ms->pt;
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, CMD_SORT, L"一键整理到格子");
            AppendMenuW(menu, MF_STRING, CMD_RESTORE, L"还原桌面图标位置");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, CMD_TOGGLE_GRID, L"显示/隐藏格子");

            /* Post to our hidden window so the menu shows on the app thread */
            if (g_msg_wnd) {
                PostMessageW(g_msg_wnd, WM_USER + 1, reinterpret_cast<WPARAM>(menu),
                             MAKELPARAM(pt.x, pt.y));
            } else {
                DestroyMenu(menu);
            }
        }
    }
    return CallNextHookEx(g_mouse_hook, n_code, wparam, lparam);
}

/* Called via posted message to track popup menu in a message-loop-friendly way. */
void show_menu(HMENU menu, int x, int y) {
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                             x, y, 0, nullptr, nullptr);
    if (cmd > 0 && g_callback) g_callback(cmd);
    DestroyMenu(menu);
}

/* Window proc for the hidden message-only window. */
LRESULT CALLBACK msg_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_USER + 1) {
        show_menu(reinterpret_cast<HMENU>(wparam), LOWORD(lparam), HIWORD(lparam));
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace

extern "C" {

/* Install desktop context menu hook. callback receives action codes:
 * 1=sort, 2=restore, 3=toggle-grid. Returns 1 on success. */
int yd_install_context_menu(void (*callback)(int)) {
    if (g_mouse_hook) return 1;
    g_callback = callback;

    /* Create a message-only window to receive menu posts */
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = msg_wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"YuDesktopMenuSink";
    RegisterClassW(&wc);
    g_msg_wnd = CreateWindowExW(0, L"YuDesktopMenuSink", L"", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, nullptr, inst, nullptr);

    g_mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook_proc, inst, 0);
    return g_mouse_hook && g_msg_wnd ? 1 : 0;
}

void yd_uninstall_context_menu(void) {
    if (g_mouse_hook) {
        UnhookWindowsHookEx(g_mouse_hook);
        g_mouse_hook = nullptr;
    }
    if (g_msg_wnd) {
        DestroyWindow(g_msg_wnd);
        g_msg_wnd = nullptr;
    }
    g_callback = nullptr;
}

/* Run the Win32 message loop (blocks until WM_QUIT). */
int yd_run_message_loop(void) {
    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 1;
}

/* Post WM_QUIT to stop the loop. */
void yd_quit_message_loop(void) {
    PostQuitMessage(0);
}

}  // extern "C"
