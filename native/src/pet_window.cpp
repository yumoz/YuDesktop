/*
 * YuDesktop desktop pet window (GDI, layered window, no WebView2).
 * Draws a simple round pet with floating animation; click shows a status bubble.
 */

#include "yudesktop_native.h"

#include <windows.h>

#include <cstring>
#include <string>

namespace {

HWND g_pet_hwnd = nullptr;
HINSTANCE g_pet_instance = nullptr;
std::string g_status_text;
bool g_bubble_visible = false;
void (*g_click_callback)(void) = nullptr;
UINT_PTR g_timer_id = 1;
int g_anim_offset = 0;

/* Draw pet + optional status bubble on a layered window. */
void draw_pet() {
    if (!g_pet_hwnd) return;

    const int W = 180;
    const int H = 200;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, W, H);
    HBITMAP old = static_cast<HBITMAP>(SelectObject(mem, bmp));

    /* Transparent background */
    RECT rc = {0, 0, W, H};
    HBRUSH clear = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(mem, &rc, clear);
    DeleteObject(clear);

    /* Pet body: amber circle with face */
    int cy = 60 + g_anim_offset;
    HBRUSH body = CreateSolidBrush(RGB(240, 160, 60));
    HPEN body_pen = CreatePen(PS_SOLID, 2, RGB(180, 110, 30));
    HBRUSH old_brush = static_cast<HBRUSH>(SelectObject(mem, body));
    HPEN old_pen = static_cast<HPEN>(SelectObject(mem, body_pen));
    Ellipse(mem, 42, cy - 38, 138, cy + 38);
    SelectObject(mem, old_brush);
    SelectObject(mem, old_pen);
    DeleteObject(body);
    DeleteObject(body_pen);

    /* Eyes */
    HBRUSH eye = CreateSolidBrush(RGB(50, 30, 15));
    old_brush = static_cast<HBRUSH>(SelectObject(mem, eye));
    Ellipse(mem, 68, cy - 12, 78, cy + 2);
    Ellipse(mem, 102, cy - 12, 112, cy + 2);
    SelectObject(mem, old_brush);
    DeleteObject(eye);

    /* Mouth (arc) */
    HPEN mouth = CreatePen(PS_SOLID, 2, RGB(50, 30, 15));
    old_pen = static_cast<HPEN>(SelectObject(mem, mouth));
    Arc(mem, 78, cy - 2, 102, cy + 18, 80, cy + 4, 100, cy + 4);
    SelectObject(mem, old_pen);
    DeleteObject(mouth);

    /* Status bubble */
    if (g_bubble_visible && !g_status_text.empty()) {
        RECT box = {6, 108, 174, 190};
        HBRUSH bg = CreateSolidBrush(RGB(255, 255, 245));
        HPEN border = CreatePen(PS_SOLID, 1, RGB(160, 130, 80));
        HBRUSH oldb = static_cast<HBRUSH>(SelectObject(mem, bg));
        HPEN oldp = static_cast<HPEN>(SelectObject(mem, border));
        Rectangle(mem, box.left, box.top, box.right, box.bottom);
        SelectObject(mem, oldb);
        SelectObject(mem, oldp);
        DeleteObject(bg);
        DeleteObject(border);

        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(60, 50, 40));
        /* Split status by '\n' into lines */
        int y = box.top + 6;
        size_t start = 0;
        while (start < g_status_text.size() && y < box.bottom - 14) {
            size_t pos = g_status_text.find('\n', start);
            std::string line = g_status_text.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
            TextOutA(mem, box.left + 6, y, line.c_str(), static_cast<int>(line.size()));
            y += 15;
            if (pos == std::string::npos) break;
            start = pos + 1;
        }
    }

    /* Apply as layered window */
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    POINT src = {0, 0};
    SIZE size = {W, H};
    UpdateLayeredWindow(g_pet_hwnd, screen, nullptr, &size, mem, &src, 0, &blend, ULW_ALPHA);

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

LRESULT CALLBACK pet_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_TIMER:
            g_anim_offset = (g_anim_offset + 1) % 12;
            draw_pet();
            return 0;
        case WM_LBUTTONDOWN:
            if (g_click_callback) g_click_callback();
            g_bubble_visible = !g_bubble_visible;
            draw_pet();
            return 0;
        case WM_RBUTTONUP:
            g_bubble_visible = false;
            draw_pet();
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, g_timer_id);
            g_pet_hwnd = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

}  // namespace

extern "C" {

int yd_pet_window_create(void) {
    if (g_pet_hwnd) return 1;

    g_pet_instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = pet_wnd_proc;
    wc.hInstance = g_pet_instance;
    wc.lpszClassName = L"YuDesktopPet";
    RegisterClassW(&wc);

    g_pet_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"YuDesktopPet", L"YuDesktop Pet", WS_POPUP,
        100, 100, 180, 200,
        nullptr, nullptr, g_pet_instance, nullptr);
    if (!g_pet_hwnd) return 0;

    SetTimer(g_pet_hwnd, g_timer_id, 80, nullptr);
    draw_pet();
    ShowWindow(g_pet_hwnd, SW_SHOWNOACTIVATE);
    return 1;
}

void yd_pet_window_destroy(void) {
    if (g_pet_hwnd) {
        DestroyWindow(g_pet_hwnd);
        g_pet_hwnd = nullptr;
    }
}

int yd_pet_set_status(const char* text) {
    g_status_text = text ? text : "";
    if (g_pet_hwnd) draw_pet();
    return 1;
}

int yd_pet_show_bubble(int visible) {
    g_bubble_visible = visible != 0;
    if (g_pet_hwnd) draw_pet();
    return 1;
}

int yd_pet_set_click_callback(void (*callback)(void)) {
    g_click_callback = callback;
    return 1;
}

int yd_pet_window_set_visible(int visible) {
    if (!g_pet_hwnd) return 0;
    ShowWindow(g_pet_hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    return 1;
}

}  // extern "C"
