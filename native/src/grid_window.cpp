/*
 * YuDesktop grid overlay window.
 * Transparent topmost window that draws grid rectangles only; mouse passes through.
 * Real desktop icons are NOT hidden -- they stay fully interactive.
 */

#include "yudesktop_native.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

HWND g_grid_hwnd = nullptr;
HINSTANCE g_instance = nullptr;

struct GridRect {
    int left;
    int top;
    int right;
    int bottom;
    char title[128];
};

std::vector<GridRect> g_grids;

/* Window procedure: paint grid rectangles, no mouse interaction. */
LRESULT CALLBACK grid_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);

            for (const auto& g : g_grids) {
                RECT rc = {g.left, g.top, g.right, g.bottom};

                /* Semi-transparent fill (hatch brush over transparent window) */
                HBRUSH brush = CreateHatchBrush(HS_DIAGCROSS, RGB(120, 160, 220));
                HBRUSH old_brush = static_cast<HBRUSH>(SelectObject(hdc, brush));
                SetBkMode(hdc, TRANSPARENT);
                FillRect(hdc, &rc, brush);
                SelectObject(hdc, old_brush);
                DeleteObject(brush);

                /* Border */
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(80, 130, 200));
                HPEN old_pen = static_cast<HPEN>(SelectObject(hdc, pen));
                Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
                SelectObject(hdc, old_pen);
                DeleteObject(pen);

                /* Title */
                SetTextColor(hdc, RGB(40, 80, 140));
                TextOutA(hdc, rc.left + 8, rc.top + 6, g.title, static_cast<int>(std::strlen(g.title)));
            }

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            g_grid_hwnd = nullptr;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

}  // namespace

extern "C" {

/* Create the transparent grid overlay window. Returns 1 on success. */
int yd_grid_window_create(void) {
    if (g_grid_hwnd) return 1;

    g_instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = grid_wnd_proc;
    wc.hInstance = g_instance;
    wc.lpszClassName = L"YuDesktopGridOverlay";
    RegisterClassW(&wc);

    /* Cover the full virtual screen (multi-monitor aware) */
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    g_grid_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"YuDesktopGridOverlay",
        L"YuDesktop Grid",
        WS_POPUP,
        x, y, w, h,
        nullptr, nullptr, g_instance, nullptr);

    if (!g_grid_hwnd) return 0;

    /* Fully transparent base; painted areas remain visible */
    SetLayeredWindowAttributes(g_grid_hwnd, 0, 255, LWA_ALPHA);
    ShowWindow(g_grid_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(g_grid_hwnd);
    return 1;
}

/* Destroy the overlay window. */
void yd_grid_window_destroy(void) {
    if (g_grid_hwnd) {
        DestroyWindow(g_grid_hwnd);
        g_grid_hwnd = nullptr;
    }
}

/* Replace all grid rectangles. Each rect: left,top,right,bottom,title(UTF-8). */
int yd_grid_window_set_rects(const YD_GRID_RECT* rects, int count) {
    g_grids.clear();
    if (!rects || count <= 0) {
        if (g_grid_hwnd) InvalidateRect(g_grid_hwnd, nullptr, TRUE);
        return 1;
    }
    for (int i = 0; i < count; ++i) {
        GridRect g = {};
        g.left = rects[i].left;
        g.top = rects[i].top;
        g.right = rects[i].right;
        g.bottom = rects[i].bottom;
        std::strncpy(g.title, rects[i].title, sizeof(g.title) - 1);
        g_grids.push_back(g);
    }
    if (g_grid_hwnd) InvalidateRect(g_grid_hwnd, nullptr, TRUE);
    return 1;
}

/* Show/hide the overlay without recreating it. */
int yd_grid_window_set_visible(int visible) {
    if (!g_grid_hwnd) return 0;
    ShowWindow(g_grid_hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    return 1;
}

int yd_virtual_screen_size(int* out_w, int* out_h) {
    if (!out_w || !out_h) return 0;
    *out_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    *out_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return 1;
}

}  // extern "C"
