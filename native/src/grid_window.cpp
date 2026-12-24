/*
 * YuDesktop grid overlay window.
 * Per-pixel-alpha layered window that draws translucent grid boxes with
 * their items (shell icons + clipped labels).
 *
 * Each grid is a self-contained desktop container:
 *   - drag the title strip to move, drag edges/corners to resize
 *   - double-click an item to launch it (ShellExecute)
 *   - drop files / shortcuts / folders onto a grid to add them
 *   - right-click for new grid / remove item / open settings / hide grid
 *   - docked to a monitor edge: collapses to a handle when the pointer leaves
 */

#include "yudesktop_native.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>

#include <cctype>
#include <climits>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "align.h"
#include "internal.h"

namespace {

HWND g_grid_hwnd = nullptr;
HINSTANCE g_instance = nullptr;
int g_origin_x = 0;
int g_origin_y = 0;
int g_width = 0;
int g_height = 0;

int g_lang = 0;
YD_GRID_CALLBACK g_event_cb = nullptr;
YD_GRID_DROP_CALLBACK g_drop_cb = nullptr;
YD_GRID_RENAME_CALLBACK g_rename_cb = nullptr;
YD_GRID_MUSIC_DIR_CALLBACK g_music_dir_cb = nullptr;

YD_GRID_THEME g_theme = {90, 140, 220, 34, 110, 165, 240, 185, 245, 249, 255, 245,
                         245, 249, 255, 235, 150, 195, 255, 62};
int g_theme_index = 0;
int g_opacity = 100;

/* Persistent 32bpp DIB canvas used for UpdateLayeredWindow. */
HDC g_mem_dc = nullptr;
HBITMAP g_canvas_bmp = nullptr;
HBITMAP g_canvas_old = nullptr;
BYTE* g_bits = nullptr;

/* Base sizes at 96 DPI; scaled once at window creation (physical pixels). */
int g_title_h = 26;
int g_edge = 6;
int g_min_w = 94;
int g_min_h = 108;
int g_collapsed_w = 128;
int g_font_h = -14;
int g_item_font_h = -12;
int g_pad_x = 8;
int g_pad_y = 5;
double g_radius = 14.0;
int g_handle_w = 10;
int g_handle_h = 10;
int g_dock_snap = 14;
int g_move_slop = 3;
int g_handle_grip = 4;
int g_handle_grip_len = 26;
int g_dock_delay_ms = 450;
int g_title_btn_w = 26;

/* Widget sizes at 96 DPI; scaled once at window creation (physical pixels). */
int g_music_w = 330;
int g_music_h = 160;
int g_hw_w = 272;
int g_hw_h = 196;

/* Hardware info panel (separate widget) metrics (scaled). */
int g_stat_font_h = -22;
int g_stat_text_h = 26;
int g_mini_line_h = 17;
int g_mini_line_gap = 2;
double g_ui_scale = 1.0;
int g_align_snap = 8;
int g_guide_v = INT_MIN; /* vertical guide line, overlay client coords */
int g_guide_h = INT_MIN; /* horizontal guide line, overlay client coords */
std::vector<ydalign::Rect> g_note_rects; /* cached note rects, overlay client coords */

/* In-place rename edit box over a grid title. */
HWND g_rename_edit = nullptr;
int g_editing_index = -1;
constexpr UINT WM_YD_RENAME_DONE = WM_APP + 61;

/* Item tile metrics (scaled). */
int g_icon_px = 40;
int g_item_cell_w = 82;
int g_item_cell_h = 72;
int g_item_gap = 4;
int g_label_h = 17;
int g_corner_pad = 6;
int g_list_row_h = 34;
int g_list_icon_px = 22;

HFONT g_title_font = nullptr;
HFONT g_item_font = nullptr;
HFONT g_symbol_font = nullptr;
HFONT g_stat_font = nullptr;

constexpr UINT_PTR YD_TIMER_DOCK = 1;
constexpr UINT_PTR YD_TIMER_STATUS = 2;
constexpr UINT_PTR YD_TIMER_MUSIC = 3;

/* Live system stats shown on minimized (collapsed) grids. */
struct SystemStats {
    bool valid = false;
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int weekday = 0;
    double cpu_pct = 0.0;
    unsigned long long mem_total_mb = 0;
    unsigned long long mem_used_mb = 0;
    int mem_pct = 0;
    unsigned long long disk_total_gb = 0;
    unsigned long long disk_free_gb = 0;
    int disk_pct = 0;
    unsigned long long uptime_secs = 0;
    std::string cpu_name;
    std::string drive;
};
SystemStats g_stats;
bool g_cpu_sample_valid = false;
unsigned long long g_prev_idle = 0;
unsigned long long g_prev_kernel = 0;
unsigned long long g_prev_user = 0;
std::string g_cpu_name;

struct GridItem {
    std::string name;
    std::string path;
};

struct GridRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    char title[128] = {};
    bool collapsed = false;
    std::vector<GridItem> items;
    /* Runtime-only docking state (never written back to grid.json). */
    int dock = 0;             /* 0 none, 1 left, 2 right, 3 top, 4 bottom */
    double slide = 0.0;       /* 0 expanded .. 1 collapsed to handle strip */
    double slide_target = 0.0;
    DWORD leave_tick = 0;
    /* Item display mode: icon grid or vertical list; list scroll = top row. */
    bool list_view = false;
    int list_scroll = 0;
};

/* Stored in client coordinates of the overlay window (virtual screen origin
 * subtracted); converted back when reporting to Rust. */
std::vector<GridRect> g_grids;

/* Desktop music player widget (separate openable component). */
struct MusicState {
    bool open = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    std::string dir;
    std::vector<std::string> tracks;
    std::vector<std::string> names;
    int index = -1;
    bool mci_open = false;
    bool playing = false;
    bool paused = false;
    int play_mode = 0; /* 0 repeat all, 1 repeat one, 2 shuffle */
    int visual = 0;    /* 0 bars, 1 wave, 2 ripple, 3 off */
    unsigned long long length_ms = 0;
    unsigned long long pos_ms = 0;
    double anim = 0.0;
    int hover = -1; /* 2 play, 3 next, 4 mode, 5 menu, 6 prev, 7 visual */
    /* Edge docking state (same behavior as grids). */
    int dock = 0; /* 0 none, 1 left, 2 right, 3 top, 4 bottom */
    double slide = 0.0;
    double slide_target = 0.0;
    DWORD leave_tick = 0;
};
MusicState g_music;

/* Hardware info widget (only visible when opened separately). */
struct HwState {
    bool open = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    int dock = 0;
    double slide = 0.0;
    double slide_target = 0.0;
    DWORD leave_tick = 0;
};
HwState g_hw;

int g_widget_drag = 0; /* 1 music, 2 hardware */
POINT g_widget_off = {0, 0};
int g_widget_drag_start_l = 0;
int g_widget_drag_start_t = 0;
bool g_widget_drag_moved = false;

/* Widget resize state (shared by music player and hardware info). */
int g_widget_resize = 0; /* 1 music, 2 hardware */
int g_widget_resize_flags = 0;
POINT g_widget_resize_start = {0, 0};
bool g_widget_resize_moved = false;
int g_widget_start_l = 0;
int g_widget_start_t = 0;
int g_widget_start_r = 0;
int g_widget_start_b = 0;
int g_widget_hit_flags = 0;

/* Hover state for item highlight. */
int g_hover_grid = -1;
int g_hover_item = -1;

/* Item drag state: drag an item inside a grid, between grids, or out to the
 * desktop (drop outside every grid). */
int g_item_drag_grid = -1;
int g_item_drag_item = -1;
POINT g_item_drag_start = {0, 0};
POINT g_item_drag_cur = {0, 0};
bool g_item_drag_active = false;
int g_item_drop_grid = -1; /* -1 = desktop / outside, otherwise target grid index */
int g_item_drop_index = 0; /* insertion gap in the target grid */

/* Low-level mouse hook used only to scroll overflowed list grids with the
 * wheel (the overlay is never the foreground window). */
HHOOK g_wheel_hook = nullptr;

/* Active shell context menu objects (forward WM_INITMENUPOPUP / owner-draw
 * messages while a shell menu is tracked) and COM init state. */
IContextMenu2* g_shell_cm2 = nullptr;
IContextMenu3* g_shell_cm3 = nullptr;
bool g_com_inited = false;

/* ---- interaction state ---- */
enum Zone {
    ZONE_NONE = 0,
    ZONE_DRAG,
    ZONE_RESIZE,
    ZONE_INTERIOR,
    ZONE_COLLAPSE,
    ZONE_MENU,
};

int g_drag_idx = -1;
int g_drag_mode = 0;     /* ZONE_DRAG or ZONE_RESIZE */
int g_resize_flags = 0;  /* bit0 left, bit1 right, bit2 top, bit3 bottom */
POINT g_drag_start = {0, 0};
GridRect g_drag_start_rect = {};
bool g_drag_moved = false;

/* ---- string helpers ---- */

std::wstring utf8_to_wide(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w.data(), n);
    return w;
}

std::string wide_to_utf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

/* ---- 32bpp premultiplied canvas helpers ---- */

void blend_px_alpha(BYTE* bits, int w, int h, int x, int y, int cr, int cg, int cb,
                    int a8) {
    if (x < 0 || y < 0 || x >= w || y >= h || a8 <= 0) return;
    if (a8 > 255) a8 = 255;
    BYTE* p = bits + (static_cast<size_t>(y) * w + x) * 4;
    const int inv = 255 - a8;
    const int sr = (cr * a8 + 127) / 255;
    const int sg = (cg * a8 + 127) / 255;
    const int sb = (cb * a8 + 127) / 255;
    p[0] = static_cast<BYTE>(std::min(255, sb + p[0] * inv / 255));
    p[1] = static_cast<BYTE>(std::min(255, sg + p[1] * inv / 255));
    p[2] = static_cast<BYTE>(std::min(255, sr + p[2] * inv / 255));
    p[3] = static_cast<BYTE>(std::min(255, a8 + p[3] * inv / 255));
}

/* Signed distance from point (px, py) to a rounded rectangle. Negative inside. */
double round_rect_sdf(double px, double py, double l, double t, double r, double b,
                      double rad) {
    const double hx = (r - l) * 0.5;
    const double hy = (b - t) * 0.5;
    const double cx = l + hx;
    const double cy = t + hy;
    const double qx = std::fabs(px - cx) - (hx - rad);
    const double qy = std::fabs(py - cy) - (hy - rad);
    const double ax = qx > 0 ? qx : 0;
    const double ay = qy > 0 ? qy : 0;
    const double outside = std::sqrt(ax * ax + ay * ay);
    const double inside = std::min(std::max(qx, qy), 0.0);
    return outside + inside - rad;
}

double clamp_radius(double rad, int l, int t, int r, int b) {
    const double max_r = std::min((r - l) * 0.5, (b - t) * 0.5);
    if (max_r <= 0) return 0;
    return std::clamp(rad, 0.0, max_r);
}

void fill_round_rect(BYTE* bits, int w, int h, int l, int t, int r, int b, double rad,
                     int cr, int cg, int cb, int ca) {
    if (r <= l || b <= t || ca <= 0) return;
    rad = clamp_radius(rad, l, t, r, b);
    const int x0 = std::max(0, l - 1);
    const int x1 = std::min(w, r + 1);
    const int y0 = std::max(0, t - 1);
    const int y1 = std::min(h, b + 1);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double d = round_rect_sdf(x + 0.5, y + 0.5, l, t, r, b, rad);
            const double cov = std::clamp(0.5 - d, 0.0, 1.0);
            if (cov <= 0.0) continue;
            const int a8 = static_cast<int>(ca * cov + 0.5);
            blend_px_alpha(bits, w, h, x, y, cr, cg, cb, a8);
        }
    }
}

void stroke_round_rect(BYTE* bits, int w, int h, int l, int t, int r, int b, double rad,
                       double thickness, int cr, int cg, int cb, int ca) {
    if (r <= l || b <= t || ca <= 0 || thickness <= 0) return;
    rad = clamp_radius(rad, l, t, r, b);
    const int x0 = std::max(0, l - 1);
    const int x1 = std::min(w, r + 1);
    const int y0 = std::max(0, t - 1);
    const int y1 = std::min(h, b + 1);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double d = round_rect_sdf(x + 0.5, y + 0.5, l, t, r, b, rad);
            const double outer = std::clamp(0.5 - d, 0.0, 1.0);
            if (outer <= 0.0) continue;
            const double inner = std::clamp(0.5 - d - thickness, 0.0, 1.0);
            const double cov = std::clamp(outer - inner, 0.0, 1.0);
            if (cov <= 0.0) continue;
            const int a8 = static_cast<int>(ca * cov + 0.5);
            blend_px_alpha(bits, w, h, x, y, cr, cg, cb, a8);
        }
    }
}

/* Anti-aliased vector primitives used for music player icons and visualizers. */
void fill_circle(int cx, int cy, double rad, int cr, int cg, int cb, int ca) {
    if (rad <= 0 || ca <= 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rad - 1)));
    const int x1 = std::min(g_width, static_cast<int>(std::ceil(cx + rad + 1)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - rad - 1)));
    const int y1 = std::min(g_height, static_cast<int>(std::ceil(cy + rad + 1)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double dx = x + 0.5 - cx;
            const double dy = y + 0.5 - cy;
            const double d = std::sqrt(dx * dx + dy * dy);
            const double cov = std::clamp(0.5 + rad - d, 0.0, 1.0);
            if (cov <= 0.0) continue;
            blend_px_alpha(g_bits, g_width, g_height, x, y, cr, cg, cb,
                           static_cast<int>(ca * cov + 0.5));
        }
    }
}

void fill_circle_vgrad(int cx, int cy, double rad, int tr, int tg, int tb, int ta, int br,
                       int bg, int bb, int ba) {
    if (rad <= 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rad - 1)));
    const int x1 = std::min(g_width, static_cast<int>(std::ceil(cx + rad + 1)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - rad - 1)));
    const int y1 = std::min(g_height, static_cast<int>(std::ceil(cy + rad + 1)));
    const double top = cy - rad;
    const double span = std::max(1.0, 2.0 * rad);
    for (int y = y0; y < y1; ++y) {
        const double t = std::clamp((y + 0.5 - top) / span, 0.0, 1.0);
        const int cr = static_cast<int>(std::lround(tr + (br - tr) * t));
        const int cg = static_cast<int>(std::lround(tg + (bg - tg) * t));
        const int cb = static_cast<int>(std::lround(tb + (bb - tb) * t));
        const int ca_base = static_cast<int>(std::lround(ta + (ba - ta) * t));
        for (int x = x0; x < x1; ++x) {
            const double dx = x + 0.5 - cx;
            const double dy = y + 0.5 - cy;
            const double d = std::sqrt(dx * dx + dy * dy);
            const double cov = std::clamp(0.5 + rad - d, 0.0, 1.0);
            if (cov <= 0.0) continue;
            const int a8 = static_cast<int>(ca_base * cov + 0.5);
            if (a8 > 0) blend_px_alpha(g_bits, g_width, g_height, x, y, cr, cg, cb, a8);
        }
    }
}

void stroke_circle(int cx, int cy, double rad, double thickness, int cr, int cg, int cb,
                   int ca) {
    if (rad <= 0 || thickness <= 0 || ca <= 0) return;
    const double half = thickness * 0.5;
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - rad - half - 1)));
    const int x1 = std::min(g_width, static_cast<int>(std::ceil(cx + rad + half + 1)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - rad - half - 1)));
    const int y1 = std::min(g_height, static_cast<int>(std::ceil(cy + rad + half + 1)));
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double dx = x + 0.5 - cx;
            const double dy = y + 0.5 - cy;
            const double d = std::fabs(std::sqrt(dx * dx + dy * dy) - rad);
            const double cov = std::clamp(0.5 + half - d, 0.0, 1.0);
            if (cov <= 0.0) continue;
            blend_px_alpha(g_bits, g_width, g_height, x, y, cr, cg, cb,
                           static_cast<int>(ca * cov + 0.5));
        }
    }
}

double edge_fn(double ax, double ay, double bx, double by, double px, double py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

void fill_triangle(double ax, double ay, double bx, double by, double cx, double cy, int cr,
                   int cg, int cb, int ca) {
    if (ca <= 0) return;
    const double area = edge_fn(ax, ay, bx, by, cx, cy);
    if (std::fabs(area) < 1e-6) return;
    const double sign = area > 0 ? 1.0 : -1.0;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, std::min(bx, cx)))) - 1);
    const int x1 = std::min(g_width, static_cast<int>(std::ceil(std::max(ax, std::max(bx, cx)))) + 1);
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, std::min(by, cy)))) - 1);
    const int y1 = std::min(g_height, static_cast<int>(std::ceil(std::max(ay, std::max(by, cy)))) + 1);
    const int ss = 3;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int hits = 0;
            for (int sy = 0; sy < ss; ++sy) {
                for (int sx = 0; sx < ss; ++sx) {
                    const double px = x + (sx + 0.5) / ss;
                    const double py = y + (sy + 0.5) / ss;
                    const double e0 = sign * edge_fn(ax, ay, bx, by, px, py);
                    const double e1 = sign * edge_fn(bx, by, cx, cy, px, py);
                    const double e2 = sign * edge_fn(cx, cy, ax, ay, px, py);
                    if (e0 >= 0 && e1 >= 0 && e2 >= 0) ++hits;
                }
            }
            if (hits == 0) continue;
            const int a8 = ca * hits / (ss * ss);
            if (a8 > 0) blend_px_alpha(g_bits, g_width, g_height, x, y, cr, cg, cb, a8);
        }
    }
}

void stroke_segment(double ax, double ay, double bx, double by, double thickness, int cr,
                    int cg, int cb, int ca) {
    if (thickness <= 0 || ca <= 0) return;
    const double r = thickness * 0.5;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min(ax, bx) - r - 1)));
    const int x1 = std::min(g_width, static_cast<int>(std::ceil(std::max(ax, bx) + r + 1)));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min(ay, by) - r - 1)));
    const int y1 = std::min(g_height, static_cast<int>(std::ceil(std::max(ay, by) + r + 1)));
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            double t = 0.0;
            if (len2 > 1e-9) {
                t = std::clamp(((x + 0.5 - ax) * dx + (y + 0.5 - ay) * dy) / len2, 0.0, 1.0);
            }
            const double px = ax + dx * t;
            const double py = ay + dy * t;
            const double d = std::sqrt((x + 0.5 - px) * (x + 0.5 - px) +
                                       (y + 0.5 - py) * (y + 0.5 - py));
            const double cov = std::clamp(0.5 + r - d, 0.0, 1.0);
            if (cov <= 0.0) continue;
            blend_px_alpha(g_bits, g_width, g_height, x, y, cr, cg, cb,
                           static_cast<int>(ca * cov + 0.5));
        }
    }
}

void fill_arrow_head(double tip_x, double tip_y, double dir_x, double dir_y, double size,
                     int cr, int cg, int cb, int ca) {
    const double len = std::sqrt(dir_x * dir_x + dir_y * dir_y);
    if (len < 1e-6 || size <= 0) return;
    const double ux = dir_x / len;
    const double uy = dir_y / len;
    const double bx = tip_x - ux * size;
    const double by = tip_y - uy * size;
    const double px = -uy;
    const double py = ux;
    const double hw = size * 0.55;
    fill_triangle(tip_x, tip_y, bx + px * hw, by + py * hw, bx - px * hw, by - py * hw, cr,
                  cg, cb, ca);
}

void draw_arrow_line(double ax, double ay, double bx, double by, double th, double head,
                     int cr, int cg, int cb, int ca) {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-6) return;
    const double ux = dx / len;
    const double uy = dy / len;
    stroke_segment(ax, ay, bx - ux * head * 0.35, by - uy * head * 0.35, th, cr, cg, cb, ca);
    fill_arrow_head(bx, by, ux, uy, head, cr, cg, cb, ca);
}

/* Draw a UTF-8 string with ellipsis via GDI into a temp DIB, then blend the
 * glyph coverage into the premultiplied canvas. */
void draw_text_clipped(BYTE* bits, int w, int h, int x0, int y0, const char* utf8,
                       int cr, int cg, int cb, int ca, int max_w, int text_h,
                       bool center, HFONT font) {
    if (!utf8 || !*utf8 || max_w <= 2 || text_h <= 2 || ca <= 0) return;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (wlen <= 1) return;
    std::wstring text(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text.data(), wlen);
    text.resize(static_cast<size_t>(wlen - 1));

    HDC screen = GetDC(nullptr);
    if (!screen) return;
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = max_w;
    bmi.bmiHeader.biHeight = -text_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* tmp_bits = nullptr;
    HBITMAP tmp_bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &tmp_bits, nullptr, 0);
    if (!tmp_bmp) {
        ReleaseDC(nullptr, screen);
        return;
    }
    HDC tmp_dc = CreateCompatibleDC(screen);
    HBITMAP old_bmp = static_cast<HBITMAP>(SelectObject(tmp_dc, tmp_bmp));
    std::memset(tmp_bits, 0, static_cast<size_t>(max_w) * text_h * 4);

    HFONT use_font = font ? font : g_title_font;
    HFONT old_font = static_cast<HFONT>(SelectObject(tmp_dc, use_font));
    SetBkMode(tmp_dc, TRANSPARENT);
    SetTextColor(tmp_dc, RGB(255, 255, 255));
    RECT rc = {0, 0, max_w, text_h};
    UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX |
                 (center ? DT_CENTER : DT_LEFT);
    DrawTextW(tmp_dc, text.c_str(), static_cast<int>(text.size()), &rc, flags);

    BYTE* src = static_cast<BYTE*>(tmp_bits);
    for (int y = 0; y < text_h; ++y) {
        for (int x = 0; x < max_w; ++x) {
            const int tx = x + x0;
            const int ty = y + y0;
            if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
            BYTE* p = src + (static_cast<size_t>(y) * max_w + x) * 4;
            int cov = p[0] > p[1] ? p[0] : p[1];
            if (p[2] > cov) cov = p[2];
            if (cov == 0) continue;
            const int a8 = cov * ca / 255;
            if (a8 > 0) blend_px_alpha(bits, w, h, tx, ty, cr, cg, cb, a8);
        }
    }

    SelectObject(tmp_dc, old_font);
    SelectObject(tmp_dc, old_bmp);
    DeleteDC(tmp_dc);
    DeleteObject(tmp_bmp);
    ReleaseDC(nullptr, screen);
}

/* ---- icon cache (straight RGBA) ---- */

struct IconEntry {
    std::string path;
    int px = 0;
    std::vector<BYTE> rgba;
};

std::vector<IconEntry> g_icons;

int clamp_byte(double v) {
    if (v <= 0.0) return 0;
    if (v >= 255.0) return 255;
    return static_cast<int>(v + 0.5);
}

bool extract_icon_rgba(HICON hicon, int target, std::vector<BYTE>& out) {
    out.clear();
    if (!hicon || target <= 0) return false;
    ICONINFO ii = {};
    if (!GetIconInfo(hicon, &ii)) return false;

    int sw = 0, sh = 0;
    std::vector<BYTE> color;
    std::vector<BYTE> mask;
    bool has_alpha = false;

    HDC dc = GetDC(nullptr);
    if (ii.hbmColor) {
        BITMAP bm = {};
        if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
            sw = bm.bmWidth;
            sh = bm.bmHeight;
            BITMAPINFO bmi = {};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = sw;
            bmi.bmiHeader.biHeight = -sh;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            color.resize(static_cast<size_t>(sw) * sh * 4);
            if (GetDIBits(dc, ii.hbmColor, 0, static_cast<UINT>(sh), color.data(), &bmi,
                          DIB_RGB_COLORS) == 0) {
                color.clear();
            }
            for (size_t i = 3; i < color.size(); i += 4) {
                if (color[i] != 0) {
                    has_alpha = true;
                    break;
                }
            }
        }
    }
    if (ii.hbmMask && sw > 0 && sh > 0) {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = sw;
        bmi.bmiHeader.biHeight = -sh;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        mask.resize(static_cast<size_t>(sw) * sh * 4);
        if (GetDIBits(dc, ii.hbmMask, 0, static_cast<UINT>(sh), mask.data(), &bmi,
                      DIB_RGB_COLORS) == 0) {
            mask.clear();
        }
    }
    if (dc) ReleaseDC(nullptr, dc);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);

    if (sw <= 0 || sh <= 0 || color.empty()) return false;

    /* Build straight RGBA source from the BGRA color bitmap (+ mask fallback). */
    std::vector<BYTE> src(static_cast<size_t>(sw) * sh * 4, 0);
    for (int y = 0; y < sh; ++y) {
        for (int x = 0; x < sw; ++x) {
            const size_t si = (static_cast<size_t>(y) * sw + x) * 4;
            const BYTE b = color[si];
            const BYTE g = color[si + 1];
            const BYTE r = color[si + 2];
            BYTE a = color[si + 3];
            if (!has_alpha) {
                bool transparent = false;
                if (si < mask.size()) transparent = mask[si] != 0;
                a = transparent ? 0 : 255;
            }
            BYTE* d = &src[si];
            d[0] = r;
            d[1] = g;
            d[2] = b;
            d[3] = a;
        }
    }

    /* Bilinear scale (premultiplied sampling) to the requested tile size. */
    out.assign(static_cast<size_t>(target) * target * 4, 0);
    for (int ty = 0; ty < target; ++ty) {
        const double sy = (ty + 0.5) * sh / target - 0.5;
        int y0 = static_cast<int>(std::floor(sy));
        double fy = sy - y0;
        if (y0 < 0) {
            y0 = 0;
            fy = 0.0;
        }
        int y1 = y0 + 1;
        if (y1 >= sh) {
            y1 = sh - 1;
            fy = 0.0;
        }
        for (int tx = 0; tx < target; ++tx) {
            const double sx = (tx + 0.5) * sw / target - 0.5;
            int x0 = static_cast<int>(std::floor(sx));
            double fx = sx - x0;
            if (x0 < 0) {
                x0 = 0;
                fx = 0.0;
            }
            int x1 = x0 + 1;
            if (x1 >= sw) {
                x1 = sw - 1;
                fx = 0.0;
            }
            const double w00 = (1.0 - fx) * (1.0 - fy);
            const double w10 = fx * (1.0 - fy);
            const double w01 = (1.0 - fx) * fy;
            const double w11 = fx * fy;
            double ra = 0, ga = 0, ba = 0, aa = 0;
            auto sample = [&](int x, int y, double wgt) {
                const BYTE* p = &src[(static_cast<size_t>(y) * sw + x) * 4];
                const double a = p[3] / 255.0;
                ra += p[0] * a * wgt;
                ga += p[1] * a * wgt;
                ba += p[2] * a * wgt;
                aa += a * wgt;
            };
            sample(x0, y0, w00);
            sample(x1, y0, w10);
            sample(x0, y1, w01);
            sample(x1, y1, w11);
            BYTE* d = &out[(static_cast<size_t>(ty) * target + tx) * 4];
            if (aa > 0.0001) {
                d[0] = static_cast<BYTE>(clamp_byte(ra / aa));
                d[1] = static_cast<BYTE>(clamp_byte(ga / aa));
                d[2] = static_cast<BYTE>(clamp_byte(ba / aa));
                d[3] = static_cast<BYTE>(clamp_byte(aa * 255.0));
            }
        }
    }
    return true;
}

const IconEntry* get_icon(const std::string& path, int px) {
    if (px <= 0) px = g_icon_px;
    for (const auto& e : g_icons) {
        if (e.px == px && e.path == path) return &e;
    }
    IconEntry e;
    e.path = path;
    e.px = px;
    std::wstring wpath = utf8_to_wide(path);
    if (!wpath.empty()) {
        SHFILEINFOW sfi = {};
        if (SHGetFileInfoW(wpath.c_str(), 0, &sfi, sizeof(sfi),
                           SHGFI_ICON | SHGFI_LARGEICON)) {
            if (sfi.hIcon) {
                extract_icon_rgba(sfi.hIcon, px, e.rgba);
                DestroyIcon(sfi.hIcon);
            }
        }
    }
    if (e.rgba.empty()) {
        SHFILEINFOW sfi = {};
        if (SHGetFileInfoW(L"file", FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi),
                           SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES)) {
            if (sfi.hIcon) {
                extract_icon_rgba(sfi.hIcon, px, e.rgba);
                DestroyIcon(sfi.hIcon);
            }
        }
    }
    g_icons.push_back(std::move(e));
    return &g_icons.back();
}

void draw_icon_rgba(BYTE* bits, int w, int h, int dx, int dy, const std::vector<BYTE>& rgba,
                    int px) {
    for (int y = 0; y < px; ++y) {
        const int ty = dy + y;
        if (ty < 0 || ty >= h) continue;
        for (int x = 0; x < px; ++x) {
            const int tx = dx + x;
            if (tx < 0 || tx >= w) continue;
            const BYTE* s = &rgba[(static_cast<size_t>(y) * px + x) * 4];
            const int a = s[3];
            if (a == 0) continue;
            blend_px_alpha(bits, w, h, tx, ty, s[0], s[1], s[2], a);
        }
    }
}

/* ---- monitor helpers (all returned rects are in overlay client coords) ---- */

struct MonRect {
    int l;
    int t;
    int r;
    int b;
};

MonRect monitor_for_bounds(int l, int t, int r, int b) {
    RECT rc = {l + g_origin_x, t + g_origin_y, r + g_origin_x, b + g_origin_y};
    HMONITOR mon = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        return {mi.rcMonitor.left - g_origin_x, mi.rcMonitor.top - g_origin_y,
                mi.rcMonitor.right - g_origin_x, mi.rcMonitor.bottom - g_origin_y};
    }
    return {0, 0, g_width, g_height};
}

MonRect monitor_for_rect(const GridRect& g) {
    return monitor_for_bounds(g.left, g.top, g.right, g.bottom);
}

BOOL CALLBACK enum_monitor_proc(HMONITOR mon, HDC, LPRECT, LPARAM lparam) {
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        auto* out = reinterpret_cast<std::vector<MonRect>*>(lparam);
        out->push_back({mi.rcMonitor.left - g_origin_x, mi.rcMonitor.top - g_origin_y,
                        mi.rcMonitor.right - g_origin_x, mi.rcMonitor.bottom - g_origin_y});
    }
    return TRUE;
}

void collect_monitors(std::vector<MonRect>& out) {
    out.clear();
    EnumDisplayMonitors(nullptr, nullptr, enum_monitor_proc, reinterpret_cast<LPARAM>(&out));
}

/* Max grid size: no more than half of any monitor the rect touches. */
void resize_limits(const GridRect& r, int* max_w, int* max_h) {
    std::vector<MonRect> mons;
    collect_monitors(mons);
    int mw = INT_MAX;
    int mh = INT_MAX;
    for (const auto& m : mons) {
        const bool hit = r.left < m.r && r.right > m.l && r.top < m.b && r.bottom > m.t;
        if (!hit) continue;
        mw = std::min(mw, std::max(1, (m.r - m.l) / 2));
        mh = std::min(mh, std::max(1, (m.b - m.t) / 2));
    }
    if (mw == INT_MAX || mh == INT_MAX) {
        const MonRect m = monitor_for_rect(r);
        mw = std::max(1, (m.r - m.l) / 2);
        mh = std::max(1, (m.b - m.t) / 2);
    }
    *max_w = std::max(g_min_w, mw);
    *max_h = std::max(g_min_h, mh);
}

void collect_align_lines(const std::vector<ydalign::Rect>& targets, std::vector<int>& xs,
                         std::vector<int>& ys) {
    xs.clear();
    ys.clear();
    for (const auto& t : targets) {
        xs.push_back(t.left);
        xs.push_back((t.left + t.right) / 2);
        xs.push_back(t.right);
        ys.push_back(t.top);
        ys.push_back((t.top + t.bottom) / 2);
        ys.push_back(t.bottom);
    }
}

int snap_to_lines(int v, const std::vector<int>& lines, int threshold, int* guide) {
    int best = threshold + 1;
    int best_line = INT_MIN;
    for (int line : lines) {
        const int d = line - v;
        const int ad = d < 0 ? -d : d;
        if (ad <= threshold && ad < best) {
            best = ad;
            best_line = line;
        }
    }
    *guide = best_line;
    return best_line == INT_MIN ? v : best_line;
}

/* Visible rect: a docked grid shrinks toward its docked edge as slide -> 1. */
void display_rect(const GridRect& g, int* out_l, int* out_t, int* out_r, int* out_b) {
    int l = g.left;
    int t = g.top;
    int r = g.right;
    int b = g.bottom;
    /* Never shrink below the minimum usable size. */
    if (r - l < g_min_w) r = l + g_min_w;
    if (b - t < g_min_h) b = t + g_min_h;
    if (g.collapsed) {
        /* Collapsed grid: a narrow slim bar with title and buttons only. */
        const int w = std::min(r - l, g_collapsed_w);
        *out_l = l;
        *out_t = t;
        *out_r = l + w;
        *out_b = t + g_title_h;
        return;
    }
    if (g.dock != 0 && g.slide > 0.0) {
        const int w = r - l;
        const int h = b - t;
        const double s = std::clamp(g.slide, 0.0, 1.0);
        switch (g.dock) {
            case 1: {
                const int nw = std::min(
                    w, std::max(g_handle_w,
                                static_cast<int>(std::lround(w - s * (w - g_handle_w)))));
                r = l + nw;
                break;
            }
            case 2: {
                const int nw = std::min(
                    w, std::max(g_handle_w,
                                static_cast<int>(std::lround(w - s * (w - g_handle_w)))));
                l = r - nw;
                break;
            }
            case 3: {
                const int nh = std::min(
                    h, std::max(g_handle_h,
                                static_cast<int>(std::lround(h - s * (h - g_handle_h)))));
                b = t + nh;
                break;
            }
            case 4: {
                const int nh = std::min(
                    h, std::max(g_handle_h,
                                static_cast<int>(std::lround(h - s * (h - g_handle_h)))));
                t = b - nh;
                break;
            }
            default:
                break;
        }
    }
    *out_l = l;
    *out_t = t;
    *out_r = r;
    *out_b = b;
}

bool is_docked_at_edge(const GridRect& g, int dock) {
    if (dock == 0) return false;
    const MonRect m = monitor_for_rect(g);
    switch (dock) {
        case 1:
            return std::abs(g.left - m.l) <= 2;
        case 2:
            return std::abs(g.right - m.r) <= 2;
        case 3:
            return std::abs(g.top - m.t) <= 2;
        case 4:
            return std::abs(g.bottom - m.b) <= 2;
        default:
            return false;
    }
}

int detect_edge_dock(const GridRect& g) {
    const MonRect m = monitor_for_rect(g);
    if (std::abs(g.left - m.l) <= 2) return 1;
    if (std::abs(g.right - m.r) <= 2) return 2;
    if (std::abs(g.top - m.t) <= 2) return 3;
    if (std::abs(g.bottom - m.b) <= 2) return 4;
    return 0;
}

/* Snap a rect to the nearest monitor edge (left/right/top/bottom). */
int apply_edge_dock_snap(int* l, int* t, int* r, int* b) {
    RECT rc = {*l + g_origin_x, *t + g_origin_y, *r + g_origin_x, *b + g_origin_y};
    HMONITOR mon = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    MonRect m = {0, 0, g_width, g_height};
    if (mon && GetMonitorInfoW(mon, &mi)) {
        m = {mi.rcMonitor.left - g_origin_x, mi.rcMonitor.top - g_origin_y,
             mi.rcMonitor.right - g_origin_x, mi.rcMonitor.bottom - g_origin_y};
    }
    const int w = *r - *l;
    const int h = *b - *t;
    const int dist[4] = {*l - m.l, m.r - *r, *t - m.t, m.b - *b};
    int best = g_dock_snap + 1;
    int dock = 0;
    for (int i = 0; i < 4; ++i) {
        const int d = std::max(0, dist[i]);
        if (d <= g_dock_snap && d < best) {
            best = d;
            dock = i + 1;
        }
    }
    switch (dock) {
        case 1:
            *l = m.l;
            *r = *l + w;
            break;
        case 2:
            *r = m.r;
            *l = *r - w;
            break;
        case 3:
            *t = m.t;
            *b = *t + h;
            break;
        case 4:
            *b = m.b;
            *t = *b - h;
            break;
        default:
            break;
    }
    return dock;
}

int apply_dock_snap(GridRect& g) {
    return apply_edge_dock_snap(&g.left, &g.top, &g.right, &g.bottom);
}

/* ---- item layout ---- */

struct ItemLayout {
    int content_l = 0;
    int content_t = 0;
    int content_r = 0;
    int content_b = 0;
    int cols = 1;
};

ItemLayout item_layout(int l, int t, int r, int b, int item_count) {
    ItemLayout lay;
    const int inner_w = (r - l) - 2 * g_corner_pad;
    lay.cols = inner_w / g_item_cell_w;
    if (lay.cols < 1) lay.cols = 1;
    (void)item_count;
    const int used = lay.cols * g_item_cell_w;
    lay.content_l = l + ((r - l) - used) / 2;
    lay.content_r = lay.content_l + used;
    lay.content_t = t + g_title_h + g_item_gap;
    lay.content_b = b - g_corner_pad;
    return lay;
}

bool item_cell_rect(int l, int t, int r, int b, int item_count, int idx, int* ox, int* oy) {
    ItemLayout lay = item_layout(l, t, r, b, item_count);
    const int col = idx % lay.cols;
    const int row = idx / lay.cols;
    const int cx = lay.content_l + col * g_item_cell_w;
    const int cy = lay.content_t + row * g_item_cell_h;
    if (cy + g_item_cell_h > lay.content_b + 2) return false;
    if (cx + g_item_cell_w > lay.content_r + 2) return false;
    *ox = cx;
    *oy = cy;
    return true;
}

/* ---- list view layout ---- */

struct ListLayout {
    int l = 0;
    int r = 0;
    int rows_top = 0;
    int rows_bottom = 0;
    int row_h = 1;
    int visible_rows = 1;
    int max_scroll = 0;
};

ListLayout list_layout(int l, int t, int r, int b, int count) {
    ListLayout lay;
    lay.l = l + g_corner_pad;
    lay.r = r - g_corner_pad;
    lay.rows_top = t + g_title_h + g_item_gap;
    lay.rows_bottom = b - g_corner_pad;
    lay.row_h = std::max(1, g_list_row_h);
    const int avail = lay.rows_bottom - lay.rows_top;
    lay.visible_rows = std::max(1, avail / lay.row_h);
    lay.max_scroll = std::max(0, count - lay.visible_rows);
    return lay;
}

int item_at(int grid_index, int x, int y) {
    if (grid_index < 0 || grid_index >= static_cast<int>(g_grids.size())) return -1;
    const GridRect& g = g_grids[static_cast<size_t>(grid_index)];
    if (g.slide > 0.05 || g.collapsed) return -1;
    int l, t, r, b;
    display_rect(g, &l, &t, &r, &b);
    if (y < t + g_title_h) return -1;
    const int count = static_cast<int>(g.items.size());
    if (g.list_view) {
        if (count <= 0) return -1;
        ListLayout lay = list_layout(l, t, r, b, count);
        if (x < lay.l || x >= lay.r || y < lay.rows_top || y >= lay.rows_bottom) return -1;
        const int scroll = std::clamp(g.list_scroll, 0, lay.max_scroll);
        const int rel = (y - lay.rows_top) / lay.row_h;
        const int idx = scroll + rel;
        if (rel < 0 || rel >= lay.visible_rows || idx < 0 || idx >= count) return -1;
        return idx;
    }
    for (int i = 0; i < count; ++i) {
        int cx = 0, cy = 0;
        if (!item_cell_rect(l, t, r, b, count, i, &cx, &cy)) break;
        if (x >= cx && x < cx + g_item_cell_w && y >= cy && y < cy + g_item_cell_h) return i;
    }
    return -1;
}

/* Insertion gap (0..count) for a drop at client point (x, y) inside a grid. */
int item_drop_index(int grid_index, int x, int y) {
    if (grid_index < 0 || grid_index >= static_cast<int>(g_grids.size())) return 0;
    const GridRect& g = g_grids[static_cast<size_t>(grid_index)];
    int l, t, r, b;
    display_rect(g, &l, &t, &r, &b);
    const int count = static_cast<int>(g.items.size());
    if (g.list_view) {
        ListLayout lay = list_layout(l, t, r, b, count);
        const int scroll = std::clamp(g.list_scroll, 0, lay.max_scroll);
        const int rel_y = y - lay.rows_top;
        if (rel_y <= 0) return scroll;
        int row = rel_y / lay.row_h;
        const int frac = rel_y % lay.row_h;
        if (row >= lay.visible_rows) return std::clamp(scroll + lay.visible_rows, 0, count);
        int idx = scroll + row;
        if (frac > lay.row_h / 2) idx += 1;
        return std::clamp(idx, 0, count);
    }
    if (count <= 0) return 0;
    ItemLayout lay = item_layout(l, t, r, b, count);
    if (lay.cols < 1) return 0;
    const int rel_x = x - lay.content_l;
    const int rel_y = y - lay.content_t;
    if (rel_y < 0 || rel_x < 0) return 0;
    const int col = std::clamp(rel_x / g_item_cell_w, 0, lay.cols - 1);
    const int row = std::max(0, rel_y / g_item_cell_h);
    int idx = row * lay.cols + col;
    const int cell_off = rel_x - col * g_item_cell_w;
    if (cell_off > g_item_cell_w / 2 && idx < count) idx += 1;
    return std::clamp(idx, 0, count);
}

int grid_index_at(int x, int y) {
    for (int i = static_cast<int>(g_grids.size()) - 1; i >= 0; --i) {
        const GridRect& g = g_grids[static_cast<size_t>(i)];
        int l, t, r, b;
        display_rect(g, &l, &t, &r, &b);
        if (x >= l && x < r && y >= t && y < b) return i;
    }
    return -1;
}

void launch_path(const std::string& utf8) {
    std::wstring w = utf8_to_wide(utf8);
    if (w.empty()) return;
    HINSTANCE r = ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(r) <= 32) MessageBeep(MB_ICONWARNING);
}

/* ---- system stats (for minimized status panel) ---- */

unsigned long long filetime_u64(const FILETIME& ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart;
}

std::string read_cpu_name() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ,
                      &key) != ERROR_SUCCESS) {
        return std::string();
    }
    wchar_t buf[256] = {0};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    std::string out;
    if (RegQueryValueExW(key, L"ProcessorNameString", nullptr, &type, reinterpret_cast<LPBYTE>(buf),
                         &size) == ERROR_SUCCESS &&
        type == REG_SZ) {
        out = wide_to_utf8(buf);
        while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
        size_t start = 0;
        while (start < out.size() && (out[start] == ' ' || out[start] == '\t')) ++start;
        if (start > 0) out.erase(0, start);
    }
    RegCloseKey(key);
    return out;
}

void update_system_stats() {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    g_stats.year = st.wYear;
    g_stats.month = st.wMonth;
    g_stats.day = st.wDay;
    g_stats.hour = st.wHour;
    g_stats.minute = st.wMinute;
    g_stats.second = st.wSecond;
    g_stats.weekday = st.wDayOfWeek;

    FILETIME idle = {}, kernel = {}, user = {};
    if (GetSystemTimes(&idle, &kernel, &user)) {
        const unsigned long long i = filetime_u64(idle);
        const unsigned long long k = filetime_u64(kernel);
        const unsigned long long u = filetime_u64(user);
        if (g_cpu_sample_valid) {
            const unsigned long long di = i - g_prev_idle;
            const unsigned long long dk = k - g_prev_kernel;
            const unsigned long long du = u - g_prev_user;
            const unsigned long long total = dk + du;
            const unsigned long long busy = total > di ? total - di : 0;
            double pct = total > 0 ? (100.0 * static_cast<double>(busy) / static_cast<double>(total))
                                   : 0.0;
            g_stats.cpu_pct = std::clamp(pct, 0.0, 100.0);
        }
        g_prev_idle = i;
        g_prev_kernel = k;
        g_prev_user = u;
        g_cpu_sample_valid = true;
    }

    MEMORYSTATUSEX ms = {};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        g_stats.mem_total_mb = ms.ullTotalPhys / (1024ULL * 1024ULL);
        const unsigned long long avail_mb = ms.ullAvailPhys / (1024ULL * 1024ULL);
        g_stats.mem_used_mb = g_stats.mem_total_mb > avail_mb ? g_stats.mem_total_mb - avail_mb : 0;
        g_stats.mem_pct = static_cast<int>(ms.dwMemoryLoad);
    }

    wchar_t sysdir[MAX_PATH] = {0};
    if (GetSystemDirectoryW(sysdir, MAX_PATH) >= 3) {
        std::wstring root;
        root.push_back(sysdir[0]);
        root.push_back(L':');
        root.push_back(L'\\');
        ULARGE_INTEGER avail = {}, total = {}, free_bytes = {};
        if (GetDiskFreeSpaceExW(root.c_str(), &avail, &total, &free_bytes)) {
            g_stats.disk_total_gb = total.QuadPart / (1024ULL * 1024ULL * 1024ULL);
            g_stats.disk_free_gb = free_bytes.QuadPart / (1024ULL * 1024ULL * 1024ULL);
            g_stats.disk_pct =
                total.QuadPart > 0
                    ? static_cast<int>((total.QuadPart - free_bytes.QuadPart) * 100 /
                                       total.QuadPart)
                    : 0;
        }
        g_stats.drive = wide_to_utf8(root);
    }

    g_stats.uptime_secs = GetTickCount64() / 1000ULL;
    if (g_stats.cpu_name.empty()) g_stats.cpu_name = g_cpu_name;
    g_stats.valid = true;
}

void ensure_status_timer() {
    if (!g_grid_hwnd) return;
    if (g_hw.open) {
        update_system_stats();
        SetTimer(g_grid_hwnd, YD_TIMER_STATUS, 1000, nullptr);
    } else {
        KillTimer(g_grid_hwnd, YD_TIMER_STATUS);
    }
}

void stat_bar_color(int pct, int* cr, int* cg, int* cb) {
    if (pct >= 85) {
        *cr = 255;
        *cg = 96;
        *cb = 96;
    } else if (pct >= 60) {
        *cr = 255;
        *cg = 196;
        *cb = 90;
    } else {
        *cr = 110;
        *cg = 214;
        *cb = 150;
    }
}

/* Rounded progress bar with translucent track, colored fill and top gloss. */
void draw_stat_bar(int x, int y, int w, int h, int pct) {
    if (w < 8 || h < 2) return;
    const double rad = h * 0.5;
    fill_round_rect(g_bits, g_width, g_height, x, y, x + w, y + h, rad, 255, 255, 255, 42);
    const int clamped = std::clamp(pct, 0, 100);
    int fill_w = static_cast<int>(std::lround(w * clamped / 100.0));
    if (clamped > 0 && fill_w < h) fill_w = h;
    if (fill_w > w) fill_w = w;
    if (fill_w <= 0) return;
    int cr, cg, cb;
    stat_bar_color(clamped, &cr, &cg, &cb);
    fill_round_rect(g_bits, g_width, g_height, x, y, x + fill_w, y + h, rad, cr, cg, cb, 238);
    const int gloss_h = std::max(1, h / 3);
    if (h >= 4) {
        fill_round_rect(g_bits, g_width, g_height, x + 1, y, x + fill_w - 1, y + gloss_h,
                        gloss_h * 0.5, 255, 255, 255, 70);
    }
}

void draw_status_panel(int l, int t, int r, int b) {
    (void)b;
    if (!g_stats.valid) return;
    const int pad = g_pad_x + 2;
    const int x = l + pad;
    const int w = (r - l) - 2 * pad;
    if (w < 30) return;
    int y = t + g_title_h + g_item_gap;
    const bool en = g_lang == 1;
    char buf[256] = {0};
    const int bar_h = std::max(3, g_mini_line_gap * 2);

    snprintf(buf, sizeof(buf), "%02d:%02d:%02d", g_stats.hour, g_stats.minute, g_stats.second);
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, g_theme.title_r, g_theme.title_g,
                      g_theme.title_b, g_theme.title_a, w, g_stat_text_h, false, g_stat_font);
    y += g_stat_text_h;

    static const char* kWeekZh[7] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    static const char* kWeekEn[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const int wd = g_stats.weekday % 7;
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %s", g_stats.year, g_stats.month, g_stats.day,
             en ? kWeekEn[wd] : kWeekZh[wd]);
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, g_theme.text_r, g_theme.text_g,
                      g_theme.text_b, g_theme.text_a, w, g_mini_line_h, false, g_item_font);
    y += g_mini_line_h + g_mini_line_gap;

    const int cpu = static_cast<int>(g_stats.cpu_pct + 0.5);
    int cr, cg, cb;
    stat_bar_color(cpu, &cr, &cg, &cb);
    snprintf(buf, sizeof(buf), "CPU  %d%%", cpu);
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, cr, cg, cb, g_theme.text_a, w,
                      g_mini_line_h, false, g_item_font);
    y += g_mini_line_h;
    draw_stat_bar(x, y, w, bar_h, cpu);
    y += bar_h + g_mini_line_gap;

    stat_bar_color(g_stats.mem_pct, &cr, &cg, &cb);
    if (en) {
        snprintf(buf, sizeof(buf), "Memory  %llu / %llu MB  (%d%%)", g_stats.mem_used_mb,
                 g_stats.mem_total_mb, g_stats.mem_pct);
    } else {
        snprintf(buf, sizeof(buf), "内存  %llu / %llu MB  (%d%%)", g_stats.mem_used_mb,
                 g_stats.mem_total_mb, g_stats.mem_pct);
    }
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, cr, cg, cb, g_theme.text_a, w,
                      g_mini_line_h, false, g_item_font);
    y += g_mini_line_h;
    draw_stat_bar(x, y, w, bar_h, g_stats.mem_pct);
    y += bar_h + g_mini_line_gap;

    stat_bar_color(g_stats.disk_pct, &cr, &cg, &cb);
    if (en) {
        snprintf(buf, sizeof(buf), "Disk %s  free %llu / %llu GB  (%d%%)", g_stats.drive.c_str(),
                 g_stats.disk_free_gb, g_stats.disk_total_gb, g_stats.disk_pct);
    } else {
        snprintf(buf, sizeof(buf), "磁盘 %s  可用 %llu / %llu GB  (%d%%)", g_stats.drive.c_str(),
                 g_stats.disk_free_gb, g_stats.disk_total_gb, g_stats.disk_pct);
    }
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, cr, cg, cb, g_theme.text_a, w,
                      g_mini_line_h, false, g_item_font);
    y += g_mini_line_h;
    draw_stat_bar(x, y, w, bar_h, g_stats.disk_pct);
    y += bar_h + g_mini_line_gap;

    const unsigned long long up = g_stats.uptime_secs;
    const unsigned long long days = up / 86400ULL;
    const int hh = static_cast<int>((up % 86400ULL) / 3600ULL);
    const int mm = static_cast<int>((up % 3600ULL) / 60ULL);
    const int ss = static_cast<int>(up % 60ULL);
    if (days > 0) {
        if (en) {
            snprintf(buf, sizeof(buf), "Uptime  %llud %02d:%02d:%02d", days, hh, mm, ss);
        } else {
            snprintf(buf, sizeof(buf), "运行时间  %llu天 %02d:%02d:%02d", days, hh, mm, ss);
        }
    } else if (en) {
        snprintf(buf, sizeof(buf), "Uptime  %02d:%02d:%02d", hh, mm, ss);
    } else {
        snprintf(buf, sizeof(buf), "运行时间  %02d:%02d:%02d", hh, mm, ss);
    }
    draw_text_clipped(g_bits, g_width, g_height, x, y, buf, g_theme.text_r, g_theme.text_g,
                      g_theme.text_b, g_theme.text_a, w, g_mini_line_h, false, g_item_font);
    y += g_mini_line_h;

    if (!g_stats.cpu_name.empty()) {
        y += g_mini_line_gap;
        draw_text_clipped(g_bits, g_width, g_height, x, y, g_stats.cpu_name.c_str(),
                          g_theme.text_r, g_theme.text_g, g_theme.text_b, g_theme.text_a, w,
                          g_mini_line_h, false, g_item_font);
    }
}

/* ---- desktop widgets: music player + hardware info ---- */

void render();
void ensure_dock_timer();

int wsc(int v) { return static_cast<int>(v * g_ui_scale + 0.5); }

/* Visible rect of a widget: a docked one shrinks toward its docked edge as slide -> 1. */
void widget_display_rect(int l0, int t0, int r0, int b0, int dock, double slide, int* out_l,
                         int* out_t, int* out_r, int* out_b) {
    int l = l0;
    int t = t0;
    int r = r0;
    int b = b0;
    if (dock != 0 && slide > 0.0) {
        const int w = r - l;
        const int h = b - t;
        const double s = std::clamp(slide, 0.0, 1.0);
        switch (dock) {
            case 1: {
                const int nw = std::min(
                    w, std::max(g_handle_w,
                                static_cast<int>(std::lround(w - s * (w - g_handle_w)))));
                r = l + nw;
                break;
            }
            case 2: {
                const int nw = std::min(
                    w, std::max(g_handle_w,
                                static_cast<int>(std::lround(w - s * (w - g_handle_w)))));
                l = r - nw;
                break;
            }
            case 3: {
                const int nh = std::min(
                    h, std::max(g_handle_h,
                                static_cast<int>(std::lround(h - s * (h - g_handle_h)))));
                b = t + nh;
                break;
            }
            case 4: {
                const int nh = std::min(
                    h, std::max(g_handle_h,
                                static_cast<int>(std::lround(h - s * (h - g_handle_h)))));
                t = b - nh;
                break;
            }
            default:
                break;
        }
    }
    *out_l = l;
    *out_t = t;
    *out_r = r;
    *out_b = b;
}

/* Alignment targets for widget drag/resize: grids, notes, other widget, monitor. */
void collect_widget_align_targets(int skip, std::vector<ydalign::Rect>& targets) {
    targets.clear();
    targets.reserve(g_grids.size() + g_note_rects.size() + 2);
    for (const auto& g : g_grids) {
        int tl, tt, tr, tb;
        display_rect(g, &tl, &tt, &tr, &tb);
        targets.push_back({tl, tt, tr, tb});
    }
    for (const auto& nr : g_note_rects) targets.push_back(nr);
    if (skip != 1 && g_music.open) {
        int l, t, r, b;
        widget_display_rect(g_music.left, g_music.top, g_music.right, g_music.bottom, g_music.dock,
                            g_music.slide, &l, &t, &r, &b);
        targets.push_back({l, t, r, b});
    }
    if (skip != 2 && g_hw.open) {
        int l, t, r, b;
        widget_display_rect(g_hw.left, g_hw.top, g_hw.right, g_hw.bottom, g_hw.dock, g_hw.slide, &l,
                            &t, &r, &b);
        targets.push_back({l, t, r, b});
    }
}

struct MusicLayout {
    RECT menu;
    RECT prev;
    RECT play;
    RECT next;
    RECT mode;
    RECT visual_btn;
    RECT visual;
    RECT progress;
    RECT time_cur;
    RECT time_total;
    int track_y;
    int track_h;
};

MusicLayout music_layout(int l, int t, int r, int b) {
    (void)b;
    MusicLayout m = {};
    const int margin = wsc(10);
    m.menu = {r - g_title_btn_w, t, r, t + g_title_h};
    m.track_y = t + g_title_h + wsc(2);
    m.track_h = wsc(18);

    /* Visualizer sits above the progress bar and playback controls. */
    const int vis_top = m.track_y + m.track_h + wsc(2);
    const int vis_h = wsc(42);
    m.visual = {l + margin, vis_top, r - margin, vis_top + vis_h};

    /* Progress bar row: elapsed time on the left end, total duration on the right. */
    const int prog_row_y = m.visual.bottom + wsc(6);
    const int row_h = wsc(14);
    const int bar_h = wsc(4);
    const int bar_y = prog_row_y + (row_h - bar_h) / 2;
    const int tw = wsc(38);
    m.time_cur = {l + margin, prog_row_y, l + margin + tw, prog_row_y + row_h};
    m.time_total = {r - margin - tw, prog_row_y, r - margin, prog_row_y + row_h};
    m.progress = {m.time_cur.right + wsc(4), bar_y, m.time_total.left - wsc(4), bar_y + bar_h};

    /* Playback control row: prev / play / next centered, mode & visualizer on sides. */
    const int by = prog_row_y + row_h + wsc(6);
    const int bh = wsc(34);
    const int cx = (l + r) / 2;
    const int pw = wsc(56);
    const int sw = wsc(38);
    const int gap = wsc(6);
    m.play = {cx - pw / 2, by, cx - pw / 2 + pw, by + bh};
    m.prev = {m.play.left - gap - sw, by, m.play.left - gap, by + bh};
    m.next = {m.play.right + gap, by, m.play.right + gap + sw, by + bh};
    const int bw = wsc(34);
    m.mode = {l + margin, by, l + margin + bw, by + bh};
    m.visual_btn = {r - margin - bw, by, r - margin, by + bh};
    return m;
}

std::string fmt_mmss(unsigned long long ms) {
    const unsigned long long total_s = ms / 1000ULL;
    char buf[32] = {0};
    snprintf(buf, sizeof(buf), "%02llu:%02llu", total_s / 60ULL, total_s % 60ULL);
    return std::string(buf);
}

bool mci_ok(const std::wstring& cmd) {
    return mciSendStringW(cmd.c_str(), nullptr, 0, nullptr) == 0;
}

std::wstring mci_query(const std::wstring& cmd) {
    wchar_t buf[256] = {0};
    if (mciSendStringW(cmd.c_str(), buf, 255, nullptr) != 0) return std::wstring();
    return std::wstring(buf);
}

void music_close_track() {
    if (g_music.mci_open) {
        mci_ok(L"stop ydmusic");
        mci_ok(L"close ydmusic");
    }
    g_music.mci_open = false;
    g_music.playing = false;
    g_music.paused = false;
    g_music.length_ms = 0;
    g_music.pos_ms = 0;
}

void music_scan() {
    g_music.tracks.clear();
    g_music.names.clear();
    if (g_music.dir.empty()) {
        g_music.index = -1;
        return;
    }
    std::wstring base = utf8_to_wide(g_music.dir);
    while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) base.pop_back();
    const std::wstring pattern = base + L"\\*";
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring name = fd.cFileName;
            const size_t dot = name.rfind(L'.');
            std::wstring ext = dot == std::wstring::npos ? L"" : name.substr(dot);
            for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
            if (ext == L".mp3" || ext == L".wav" || ext == L".wma") {
                g_music.tracks.push_back(wide_to_utf8(base + L"\\" + name));
                g_music.names.push_back(wide_to_utf8(name));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::vector<size_t> order(g_music.names.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) {
        const std::string& x = g_music.names[a];
        const std::string& y = g_music.names[b];
        const size_t n = std::min(x.size(), y.size());
        for (size_t i = 0; i < n; ++i) {
            const unsigned char cx =
                static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(x[i])));
            const unsigned char cy =
                static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(y[i])));
            if (cx != cy) return cx < cy;
        }
        return x.size() < y.size();
    });
    std::vector<std::string> nt;
    std::vector<std::string> nn;
    nt.reserve(order.size());
    nn.reserve(order.size());
    for (size_t i : order) {
        nt.push_back(g_music.tracks[i]);
        nn.push_back(g_music.names[i]);
    }
    g_music.tracks.swap(nt);
    g_music.names.swap(nn);
    if (g_music.index >= static_cast<int>(g_music.tracks.size())) {
        g_music.index = g_music.tracks.empty() ? -1 : 0;
    }
}

bool music_open_file(int idx) {
    const int n = static_cast<int>(g_music.tracks.size());
    if (idx < 0 || idx >= n) return false;
    music_close_track();
    const std::wstring wpath = utf8_to_wide(g_music.tracks[static_cast<size_t>(idx)]);
    bool ok = mci_ok(L"open \"" + wpath + L"\" alias ydmusic");
    if (!ok) ok = mci_ok(L"open \"" + wpath + L"\" type mpegvideo alias ydmusic");
    if (!ok) ok = mci_ok(L"open \"" + wpath + L"\" type waveaudio alias ydmusic");
    if (!ok) {
        g_music.index = idx;
        return false;
    }
    g_music.mci_open = true;
    g_music.index = idx;
    const std::wstring len = mci_query(L"status ydmusic length");
    g_music.length_ms = len.empty() ? 0ULL : _wcstoui64(len.c_str(), nullptr, 10);
    g_music.pos_ms = 0;
    return true;
}

bool music_play_from(int start) {
    const int n = static_cast<int>(g_music.tracks.size());
    if (n <= 0) return false;
    for (int k = 0; k < n; ++k) {
        const int i = ((start + k) % n + n) % n;
        if (music_open_file(i)) {
            mci_ok(L"play ydmusic");
            g_music.playing = true;
            g_music.paused = false;
            return true;
        }
    }
    g_music.playing = false;
    g_music.paused = false;
    return false;
}

void music_play_pause() {
    if (g_music.tracks.empty()) {
        music_scan();
        if (g_music.tracks.empty()) return;
    }
    if (!g_music.mci_open) {
        music_play_from(g_music.index >= 0 ? g_music.index : 0);
        return;
    }
    if (g_music.playing && !g_music.paused) {
        mci_ok(L"pause ydmusic");
        g_music.paused = true;
        const std::wstring pos = mci_query(L"status ydmusic position");
        if (!pos.empty()) g_music.pos_ms = _wcstoui64(pos.c_str(), nullptr, 10);
    } else if (g_music.paused) {
        mci_ok(L"resume ydmusic");
        g_music.paused = false;
        g_music.playing = true;
    } else {
        mci_ok(L"play ydmusic");
        g_music.playing = true;
        g_music.paused = false;
    }
}

int music_random_index() {
    const int n = static_cast<int>(g_music.tracks.size());
    if (n <= 1) return g_music.index >= 0 ? g_music.index : 0;
    static unsigned int seed = 0;
    if (seed == 0) seed = static_cast<unsigned int>(GetTickCount64() & 0xFFFFFFFFu);
    seed = seed * 1664525u + 1013904223u;
    int idx = static_cast<int>((seed >> 8) % static_cast<unsigned int>(n));
    if (idx == g_music.index) idx = (idx + 1) % n;
    return idx;
}

void music_next() {
    if (g_music.tracks.empty()) music_scan();
    const int n = static_cast<int>(g_music.tracks.size());
    if (n <= 0) return;
    int start = 0;
    if (g_music.play_mode == 2) {
        start = music_random_index();
    } else {
        start = g_music.index >= 0 ? (g_music.index + 1) % n : 0;
    }
    music_play_from(start);
}

void music_prev() {
    if (g_music.tracks.empty()) music_scan();
    const int n = static_cast<int>(g_music.tracks.size());
    if (n <= 0) return;
    if (g_music.mci_open && g_music.pos_ms > 3000) {
        mci_ok(L"seek ydmusic to start");
        mci_ok(L"play ydmusic");
        g_music.pos_ms = 0;
        g_music.playing = true;
        g_music.paused = false;
        return;
    }
    int start = 0;
    if (g_music.play_mode == 2) {
        start = music_random_index();
    } else {
        start = g_music.index >= 0 ? (g_music.index - 1 + n) % n : 0;
    }
    music_play_from(start);
}

void music_tick() {
    if (!g_music.open) return;
    g_music.anim += 0.22;
    if (g_music.mci_open && g_music.playing && !g_music.paused) {
        const std::wstring mode = mci_query(L"status ydmusic mode");
        if (_wcsicmp(mode.c_str(), L"stopped") == 0) {
            if (g_music.play_mode == 1) {
                mci_ok(L"seek ydmusic to start");
                mci_ok(L"play ydmusic");
                g_music.pos_ms = 0;
            } else {
                music_next();
            }
        } else {
            const std::wstring pos = mci_query(L"status ydmusic position");
            if (!pos.empty()) g_music.pos_ms = _wcstoui64(pos.c_str(), nullptr, 10);
        }
    }
    render();
}

void ensure_music_timer() {
    if (!g_grid_hwnd) return;
    if (g_music.open) {
        SetTimer(g_grid_hwnd, YD_TIMER_MUSIC, 100, nullptr);
    } else {
        KillTimer(g_grid_hwnd, YD_TIMER_MUSIC);
    }
}

void layout_music_widget() {
    g_music.left = std::max(wsc(16), g_width - g_music_w - wsc(36));
    g_music.top = std::max(wsc(16), g_height - g_music_h - wsc(96));
    g_music.right = g_music.left + g_music_w;
    g_music.bottom = g_music.top + g_music_h;
}

void layout_hw_widget() {
    g_hw.left = std::max(wsc(16), g_width - g_hw_w - wsc(36));
    g_hw.top = std::max(wsc(16), (g_height - g_hw_h) / 3);
    g_hw.right = g_hw.left + g_hw_w;
    g_hw.bottom = g_hw.top + g_hw_h;
}

void open_music_widget() {
    if (!g_music.open) {
        g_music.open = true;
        g_music.dock = 0;
        g_music.slide = 0.0;
        g_music.slide_target = 0.0;
        g_music.leave_tick = 0;
        layout_music_widget();
        music_scan();
        ensure_music_timer();
        ensure_dock_timer();
    }
    render();
}

void close_music_widget() {
    if (g_music.mci_open) music_close_track();
    g_music.open = false;
    g_music.hover = -1;
    g_music.dock = 0;
    g_music.slide = 0.0;
    g_music.slide_target = 0.0;
    g_music.leave_tick = 0;
    if (g_widget_drag == 1) g_widget_drag = 0;
    ensure_music_timer();
    ensure_dock_timer();
    render();
}

void toggle_music_widget() {
    if (g_music.open) {
        close_music_widget();
    } else {
        open_music_widget();
    }
}

void browse_music_dir_from_widget() {
    BROWSEINFOW bi = {};
    bi.hwndOwner = g_grid_hwnd;
    bi.lpszTitle = L"YuDesktop";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH] = {0};
    if (SHGetPathFromIDListW(pidl, path) && path[0] && g_music_dir_cb) {
        const std::string utf8 = wide_to_utf8(path);
        g_music_dir_cb(utf8.c_str());
    }
    ILFree(pidl);
}

const wchar_t* kMusicVisualZh[4] = {L"柱状图", L"声波", L"涟漪", L"关闭"};
const wchar_t* kMusicVisualEn[4] = {L"Bars", L"Wave", L"Ripple", L"Off"};
const wchar_t* kMusicModeZh[3] = {L"列表循环", L"单曲循环", L"随机播放"};
const wchar_t* kMusicModeEn[3] = {L"Repeat all", L"Repeat one", L"Shuffle"};

void show_music_visual_menu(POINT pt) {
    const bool en = g_lang == 1;
    HMENU menu = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(menu, MF_STRING | (g_music.visual == i ? MF_CHECKED : 0),
                    static_cast<UINT>(10 + i), en ? kMusicVisualEn[i] : kMusicVisualZh[i]);
    }
    SetForegroundWindow(g_grid_hwnd);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
                             g_grid_hwnd, nullptr);
    PostMessageW(g_grid_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (cmd >= 10 && cmd <= 13) g_music.visual = cmd - 10;
}

void show_music_menu() {
    const bool en = g_lang == 1;
    HMENU menu = CreatePopupMenu();
    std::wstring dir_w = utf8_to_wide(g_music.dir);
    if (dir_w.empty()) dir_w = en ? L"(no music source)" : L"（未设置音乐来源）";
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, dir_w.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1, en ? L"Choose music folder..." : L"设置音乐来源...");
    AppendMenuW(menu, MF_STRING, 2, en ? L"Open settings" : L"打开设置");

    HMENU mode_menu = CreatePopupMenu();
    for (int i = 0; i < 3; ++i) {
        AppendMenuW(mode_menu, MF_STRING | (g_music.play_mode == i ? MF_CHECKED : 0),
                    static_cast<UINT>(20 + i), en ? kMusicModeEn[i] : kMusicModeZh[i]);
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(mode_menu),
                en ? L"Play mode" : L"播放模式");

    HMENU vis_menu = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(vis_menu, MF_STRING | (g_music.visual == i ? MF_CHECKED : 0),
                    static_cast<UINT>(10 + i), en ? kMusicVisualEn[i] : kMusicVisualZh[i]);
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(vis_menu),
                en ? L"Visual effect" : L"可视化效果");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3, en ? L"Close player" : L"关闭播放器");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_grid_hwnd);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
                             g_grid_hwnd, nullptr);
    PostMessageW(g_grid_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (cmd == 1) {
        browse_music_dir_from_widget();
    } else if (cmd == 2) {
        if (g_event_cb) g_event_cb(11, 0, 0, 0, 0, 0);
    } else if (cmd == 3) {
        close_music_widget();
    } else if (cmd >= 10 && cmd <= 13) {
        g_music.visual = cmd - 10;
        render();
    } else if (cmd >= 20 && cmd <= 22) {
        g_music.play_mode = cmd - 20;
        render();
    }
}

void open_hw_widget() {
    if (!g_hw.open) {
        g_hw.open = true;
        g_hw.dock = 0;
        g_hw.slide = 0.0;
        g_hw.slide_target = 0.0;
        g_hw.leave_tick = 0;
        layout_hw_widget();
        update_system_stats();
        ensure_dock_timer();
    }
    ensure_status_timer();
    render();
}

void close_hw_widget() {
    g_hw.open = false;
    g_hw.dock = 0;
    g_hw.slide = 0.0;
    g_hw.slide_target = 0.0;
    g_hw.leave_tick = 0;
    if (g_widget_drag == 2) g_widget_drag = 0;
    ensure_status_timer();
    ensure_dock_timer();
    render();
}

void toggle_hw_widget() {
    if (g_hw.open) {
        close_hw_widget();
    } else {
        open_hw_widget();
    }
}

void draw_widget_frame(int l, int t, int r, int b) {
    const double rad = std::clamp(g_radius, 0.0, std::min((r - l) * 0.5, (b - t) * 0.5));
    const int bg_a = std::clamp(g_theme.fill_a + 90, 180, 236);
    fill_round_rect(g_bits, g_width, g_height, l, t, r, b, rad, g_theme.fill_r, g_theme.fill_g,
                    g_theme.fill_b, bg_a);
    stroke_round_rect(g_bits, g_width, g_height, l, t, r, b, rad, 1.6, g_theme.border_r,
                      g_theme.border_g, g_theme.border_b, std::max(g_theme.border_a, 195));
}

void draw_widget_grip(int l, int t, int r, int b, int dock) {
    const bool vertical = (dock == 1 || dock == 2);
    const int cx = (l + r) / 2;
    const int cy = (t + b) / 2;
    if (vertical) {
        const int hw = std::max(1, g_handle_grip / 2);
        const int hh = g_handle_grip_len / 2;
        fill_round_rect(g_bits, g_width, g_height, cx - hw, cy - hh, cx + hw, cy + hh, hw, 255,
                        255, 255, 210);
    } else {
        const int hw = g_handle_grip_len / 2;
        const int hh = std::max(1, g_handle_grip / 2);
        fill_round_rect(g_bits, g_width, g_height, cx - hw, cy - hh, cx + hw, cy + hh, hh, 255,
                        255, 255, 210);
    }
}

int measure_text_px(const char* utf8, HFONT font);

/* Circular glass / glow button background for the music player. */
void draw_music_circle_bg(int cx, int cy, int radius, int kind, bool hovered) {
    const double r = radius;
    if (r <= 0) return;
    if (kind == 1) {
        /* Primary play/pause: blue-indigo gradient with soft halo and glossy top. */
        stroke_circle(cx, cy, r + 2.4, hovered ? 2.8 : 1.8, 120, 190, 255, hovered ? 130 : 60);
        fill_circle_vgrad(cx, cy, r, 136, 198, 255, 250, 74, 112, 242, 244);
        if (hovered) fill_circle_vgrad(cx, cy, r, 170, 216, 255, 58, 120, 160, 255, 9);
        stroke_circle(cx, cy, r - 0.6, 1.2, 255, 255, 255, hovered ? 130 : 72);
        fill_circle(cx, cy - static_cast<int>(r * 0.42), r * 0.34, 255, 255, 255, 42);
    } else if (kind == 2) {
        /* Active mode (single loop): emerald gradient. */
        stroke_circle(cx, cy, r + 2.0, hovered ? 2.4 : 1.6, 110, 240, 168, hovered ? 120 : 56);
        fill_circle_vgrad(cx, cy, r, 128, 238, 166, 248, 44, 178, 118, 240);
        stroke_circle(cx, cy, r - 0.6, 1.1, 255, 255, 255, hovered ? 125 : 70);
    } else {
        /* Secondary: frosted glass disc with rim highlight. */
        fill_circle_vgrad(cx, cy, r, 255, 255, 255, hovered ? 76 : 36, 198, 216, 250,
                          hovered ? 34 : 12);
        stroke_circle(cx, cy, r - 0.5, 1.2, 255, 255, 255, hovered ? 150 : 64);
        if (hovered) stroke_circle(cx, cy, r + 2.0, 1.6, 150, 200, 255, 70);
    }
}

const char* music_tooltip_text(int hover) {
    const bool en = g_lang == 1;
    switch (hover) {
        case 2:
            if (g_music.playing && !g_music.paused) return en ? "Pause" : "暂停";
            return en ? "Play" : "播放";
        case 6:
            return en ? "Previous track" : "上一曲";
        case 3:
            return en ? "Next track" : "下一曲";
        case 4:
            if (g_music.play_mode == 1) {
                return en ? "Repeat one (click to switch)" : "单曲循环（点击切换）";
            }
            if (g_music.play_mode == 2) {
                return en ? "Shuffle (click to switch)" : "随机播放（点击切换）";
            }
            return en ? "Repeat all (click to switch)" : "列表循环（点击切换）";
        case 7:
            if (g_music.visual == 1) {
                return en ? "Visualizer: Wave (click to switch)" : "可视化：声波（点击切换）";
            }
            if (g_music.visual == 2) {
                return en ? "Visualizer: Ripple (click to switch)" : "可视化：涟漪（点击切换）";
            }
            if (g_music.visual == 3) {
                return en ? "Visualizer: Off (click to switch)" : "可视化：关闭（点击切换）";
            }
            return en ? "Visualizer: Bars (click to switch)" : "可视化：柱状图（点击切换）";
        case 5:
            return en ? "Player menu" : "播放器菜单";
        default:
            return nullptr;
    }
}

void draw_music_tooltip(const RECT& widget, const MusicLayout& m, int hover) {
    const char* text = music_tooltip_text(hover);
    if (!text || !*text) return;
    RECT anchor = {0, 0, 0, 0};
    switch (hover) {
        case 2:
            anchor = m.play;
            break;
        case 3:
            anchor = m.next;
            break;
        case 4:
            anchor = m.mode;
            break;
        case 5:
            anchor = m.menu;
            break;
        case 6:
            anchor = m.prev;
            break;
        case 7:
            anchor = m.visual_btn;
            break;
        default:
            return;
    }
    const int th = wsc(22);
    const int pad = wsc(9);
    const int text_w = measure_text_px(text, g_item_font);
    const int max_w =
        std::max(wsc(40), static_cast<int>(widget.right - widget.left) - wsc(8));
    const int tw = std::min(max_w, text_w + pad * 2);
    const int acx = (anchor.left + anchor.right) / 2;
    const int min_x = static_cast<int>(widget.left) + wsc(4);
    const int max_x =
        std::max(min_x, static_cast<int>(widget.right) - wsc(4) - tw);
    const int x = std::clamp(acx - tw / 2, min_x, max_x);
    int y = widget.top - th - wsc(7);
    if (y < 2) y = widget.bottom + wsc(7);
    const double rad = th * 0.5;
    fill_round_rect(g_bits, g_width, g_height, x, y, x + tw, y + th, rad, 20, 24, 38, 242);
    stroke_round_rect(g_bits, g_width, g_height, x, y, x + tw, y + th, rad, 1.0, 160, 200, 255,
                      88);
    draw_text_clipped(g_bits, g_width, g_height, x + pad, y + 1, text, 240, 246, 255, 248,
                      tw - pad * 2, th - 2, true, g_item_font);
}

void draw_icon_prev(int cx, int cy, int sz, int cr, int cg, int cb, int ca) {
    const double h = sz * 0.42;
    const double w = sz * 0.36;
    const double bar_w = std::max(2.0, sz * 0.15);
    const double left = cx - sz * 0.46;
    fill_round_rect(g_bits, g_width, g_height, static_cast<int>(std::lround(left)),
                    static_cast<int>(std::lround(cy - h)),
                    static_cast<int>(std::lround(left + bar_w)),
                    static_cast<int>(std::lround(cy + h)), bar_w * 0.45, cr, cg, cb, ca);
    const double tx = left + bar_w + sz * 0.05;
    fill_triangle(tx + w, cy - h, tx + w, cy + h, tx, cy, cr, cg, cb, ca);
}

void draw_icon_next(int cx, int cy, int sz, int cr, int cg, int cb, int ca) {
    const double h = sz * 0.42;
    const double w = sz * 0.36;
    const double bar_w = std::max(2.0, sz * 0.15);
    const double right = cx + sz * 0.46;
    fill_round_rect(g_bits, g_width, g_height, static_cast<int>(std::lround(right - bar_w)),
                    static_cast<int>(std::lround(cy - h)),
                    static_cast<int>(std::lround(right)),
                    static_cast<int>(std::lround(cy + h)), bar_w * 0.45, cr, cg, cb, ca);
    const double tx = right - bar_w - sz * 0.05;
    fill_triangle(tx - w, cy - h, tx - w, cy + h, tx, cy, cr, cg, cb, ca);
}

void draw_icon_play(int cx, int cy, int sz, int cr, int cg, int cb, int ca) {
    const double h = sz * 0.46;
    const double w = sz * 0.42;
    const double x = cx - w * 0.38;
    fill_triangle(x, cy - h, x, cy + h, x + w, cy, cr, cg, cb, ca);
}

void draw_icon_pause(int cx, int cy, int sz, int cr, int cg, int cb, int ca) {
    const double h = sz * 0.46;
    const double bw = sz * 0.24;
    const double gap = sz * 0.16;
    fill_round_rect(g_bits, g_width, g_height, static_cast<int>(std::lround(cx - gap - bw)),
                    static_cast<int>(std::lround(cy - h)),
                    static_cast<int>(std::lround(cx - gap)),
                    static_cast<int>(std::lround(cy + h)), bw * 0.35, cr, cg, cb, ca);
    fill_round_rect(g_bits, g_width, g_height, static_cast<int>(std::lround(cx + gap)),
                    static_cast<int>(std::lround(cy - h)),
                    static_cast<int>(std::lround(cx + gap + bw)),
                    static_cast<int>(std::lround(cy + h)), bw * 0.35, cr, cg, cb, ca);
}

void draw_icon_mode(int cx, int cy, int sz, int mode, int cr, int cg, int cb, int ca) {
    const double th = std::max(2.0, sz * 0.10);
    const double hw = sz * 0.46;
    const double head = sz * 0.24;
    if (mode == 2) {
        /* Shuffle: two crossing arrows pointing to the right. */
        const double hh = sz * 0.30;
        draw_arrow_line(cx - hw, cy - hh, cx + hw, cy + hh, th, head, cr, cg, cb, ca);
        draw_arrow_line(cx - hw, cy + hh, cx + hw, cy - hh, th, head, cr, cg, cb, ca);
        return;
    }
    /* Repeat all / repeat one: rounded loop with two arrow heads on the edges. */
    const double hh = sz * 0.32;
    const double rad = hh * 0.58;
    stroke_round_rect(g_bits, g_width, g_height, static_cast<int>(std::lround(cx - hw)),
                      static_cast<int>(std::lround(cy - hh)),
                      static_cast<int>(std::lround(cx + hw)),
                      static_cast<int>(std::lround(cy + hh)), rad, th, cr, cg, cb, ca);
    const double edge_r = cx + hw - rad;
    const double edge_l = cx - hw + rad;
    fill_arrow_head(edge_r + head * 0.25, cy - hh, 1.0, 0.0, head, cr, cg, cb, ca);
    fill_arrow_head(edge_l - head * 0.25, cy + hh, -1.0, 0.0, head, cr, cg, cb, ca);
    if (mode == 1) {
        /* Vector digit "1" inside the loop. */
        const double bh = hh * 0.95;
        const double bar_w = std::max(1.8, sz * 0.11);
        fill_round_rect(g_bits, g_width, g_height,
                        static_cast<int>(std::lround(cx - bar_w * 0.5)),
                        static_cast<int>(std::lround(cy - bh * 0.5)),
                        static_cast<int>(std::lround(cx + bar_w * 0.5)),
                        static_cast<int>(std::lround(cy + bh * 0.5)), bar_w * 0.35, cr, cg, cb,
                        ca);
        fill_triangle(cx - bar_w * 0.5, cy - bh * 0.5, cx - bar_w * 0.5, cy - bh * 0.08,
                      cx - bar_w * 2.4, cy - bh * 0.0, cr, cg, cb, ca);
    }
}

void draw_icon_visual(int cx, int cy, int sz, int effect, int cr, int cg, int cb, int ca) {
    const double th = std::max(2.0, sz * 0.13);
    if (effect == 1) {
        /* Wave: sine polyline. */
        const double hw = sz * 0.48;
        const double amp = sz * 0.22;
        double px = cx - hw;
        double py = cy;
        for (int i = 1; i <= 8; ++i) {
            const double u = static_cast<double>(i) / 8.0;
            const double x = cx - hw + 2.0 * hw * u;
            const double y = cy + amp * std::sin(u * 6.2831853);
            stroke_segment(px, py, x, y, th, cr, cg, cb, ca);
            px = x;
            py = y;
        }
    } else if (effect == 2) {
        /* Ripple: concentric rings. */
        stroke_circle(cx, cy, sz * 0.46, th, cr, cg, cb, ca);
        stroke_circle(cx, cy, sz * 0.24, th, cr, cg, cb, ca);
        fill_circle(cx, cy, std::max(2.0, sz * 0.10), cr, cg, cb, ca);
    } else {
        /* Bars (used for both bars effect and the dimmed "off" state). */
        const double bw = sz * 0.18;
        const double gap = sz * 0.13;
        const double total = bw * 3 + gap * 2;
        const double x0 = cx - total * 0.5;
        const double base_y = cy + sz * 0.46;
        static const double kH[3] = {0.55, 1.0, 0.72};
        for (int i = 0; i < 3; ++i) {
            const double h = sz * 0.92 * kH[i];
            const int bx = static_cast<int>(std::lround(x0 + i * (bw + gap)));
            fill_round_rect(g_bits, g_width, g_height, bx, static_cast<int>(std::lround(base_y - h)),
                            static_cast<int>(std::lround(bx + bw)),
                            static_cast<int>(std::lround(base_y)), bw * 0.5, cr, cg, cb, ca);
        }
    }
}

void draw_music_wave_layer(const RECT& rc, double freq, double phase, double amp_frac,
                           bool playing, int cr, int cg, int cb, int base_a) {
    const int vw = rc.right - rc.left;
    const int vh = rc.bottom - rc.top;
    if (vw <= 0 || vh <= 0) return;
    const double mid = rc.top + vh * 0.52;
    const double amp = vh * (playing ? amp_frac : amp_frac * 0.28);
    for (int x = rc.left; x < rc.right; ++x) {
        const double u = static_cast<double>(x - rc.left) / static_cast<double>(vw);
        const double angle = u * 6.2831853 * freq + phase;
        const double y =
            mid + amp * std::sin(angle) + amp * 0.35 * std::sin(angle * 1.7 + 1.1);
        const int top_y = std::clamp(static_cast<int>(std::lround(y)), static_cast<int>(rc.top),
                                     static_cast<int>(rc.bottom) - 1);
        const int col_h = rc.bottom - top_y;
        for (int py = top_y; py < rc.bottom; ++py) {
            const double depth =
                static_cast<double>(py - top_y) / static_cast<double>(std::max(1, col_h));
            int a = static_cast<int>(base_a * (1.0 - 0.82 * depth));
            if (py - top_y < 2) a = std::min(255, a + 95);
            if (a > 0) blend_px_alpha(g_bits, g_width, g_height, x, py, cr, cg, cb, a);
        }
    }
}

void draw_music_visualizer(const RECT& rc, bool playing) {
    const int effect = g_music.visual;
    if (effect == 3) return;
    const int l = rc.left;
    const int r = rc.right;
    const int t = rc.top;
    const int b = rc.bottom;
    const int vw = r - l;
    const int vh = b - t;
    if (vw < 8 || vh < 6) return;

    if (effect == 0) {
        /* Equalizer bars. */
        static const int kCols[5][3] = {{104, 200, 255},
                                        {140, 170, 255},
                                        {192, 132, 252},
                                        {244, 114, 182},
                                        {255, 176, 96}};
        const int gap = std::max(2, wsc(3));
        const int bw = std::max(3, wsc(5));
        int count = (vw + gap) / (bw + gap);
        count = std::clamp(count, 5, 48);
        const int total = count * bw + (count - 1) * gap;
        const int start = l + (vw - total) / 2;
        for (int i = 0; i < count; ++i) {
            const double norm = count > 1 ? static_cast<double>(i) / (count - 1) : 0.0;
            double factor = 0.1;
            if (playing) {
                const double w1 = 0.5 + 0.5 * std::sin(g_music.anim * (0.55 + 0.25 * std::sin(i * 0.7)) +
                                                      i * 0.55);
                const double w2 = 0.5 + 0.5 * std::sin(g_music.anim * 1.45 + i * 1.13 + 1.2);
                const double env = 0.5 + 0.5 * std::sin(norm * 3.14159);
                factor = (0.16 + 0.84 * std::clamp(w1 * 0.62 + w2 * 0.38, 0.0, 1.0)) *
                         (0.65 + 0.35 * env);
            } else {
                factor = 0.1 + 0.08 * (0.5 + 0.5 * std::sin(i * 0.9 + 1.0));
            }
            const int bh = std::clamp(static_cast<int>(std::lround(vh * factor)), wsc(3), vh);
            const int ci = std::clamp(i * 4 / std::max(1, count - 1), 0, 4);
            const int x = start + i * (bw + gap);
            fill_round_rect(g_bits, g_width, g_height, x, b - bh, x + bw, b, bw * 0.5,
                            kCols[ci][0], kCols[ci][1], kCols[ci][2], playing ? 235 : 100);
        }
    } else if (effect == 1) {
        /* Layered smooth waves. */
        draw_music_wave_layer(rc, 1.7, -g_music.anim * 0.24 + 1.9, 0.30, playing, 92, 150, 250,
                              playing ? 100 : 55);
        draw_music_wave_layer(rc, 2.3, g_music.anim * 0.36, 0.40, playing, 236, 128, 226,
                              playing ? 135 : 62);
    } else if (effect == 2) {
        /* Expanding ripples from the center. */
        const double cx = l + vw * 0.5;
        const double cy = t + vh * 0.5;
        const double maxr = std::min(vw * 0.5, vh * 0.92);
        if (playing) {
            for (int k = 0; k < 3; ++k) {
                const double phase = std::fmod(g_music.anim * 0.11 + k / 3.0, 1.0);
                const double rad = maxr * (0.16 + 0.84 * phase);
                const int alpha = static_cast<int>(215 * (1.0 - phase));
                stroke_circle(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)),
                              rad, std::max(1.6, static_cast<double>(wsc(2))), 116, 198, 255,
                              alpha);
            }
        } else {
            stroke_circle(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)),
                          maxr * 0.42, std::max(1.4, static_cast<double>(wsc(2))), 150, 185, 235,
                          85);
            stroke_circle(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)),
                          maxr * 0.78, std::max(1.4, static_cast<double>(wsc(2))), 150, 185, 235,
                          50);
        }
        fill_circle(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)),
                    std::max(2.0, vh * 0.085), 150, 218, 255, playing ? 230 : 105);
    }
}

int measure_text_px(const char* utf8, HFONT font);

void draw_music_widget() {
    if (!g_music.open) return;
    int l, t, r, b;
    widget_display_rect(g_music.left, g_music.top, g_music.right, g_music.bottom, g_music.dock,
                        g_music.slide, &l, &t, &r, &b);
    draw_widget_frame(l, t, r, b);
    if (g_music.dock != 0 && g_music.slide > 0.55) {
        draw_widget_grip(l, t, r, b, g_music.dock);
        return;
    }
    const bool en = g_lang == 1;
    const MusicLayout m = music_layout(l, t, r, b);

    const int title_x = l + g_pad_x + 2;
    const int title_w = (m.menu.left - title_x) - 4;
    draw_text_clipped(g_bits, g_width, g_height, title_x, t + g_pad_y,
                      en ? "Music player" : "音乐播放器", g_theme.title_r, g_theme.title_g,
                      g_theme.title_b, g_theme.title_a, title_w, g_title_h - 2 * g_pad_y, false,
                      g_title_font);
    draw_music_circle_bg((m.menu.left + m.menu.right) / 2, (m.menu.top + m.menu.bottom) / 2,
                         wsc(11), 0, g_music.hover == 5);
    draw_text_clipped(g_bits, g_width, g_height, m.menu.left, m.menu.top + 1, "\xE2\x9A\x99",
                      g_theme.title_r, g_theme.title_g, g_theme.title_b,
                      g_music.hover == 5 ? 255 : std::max(g_theme.title_a, 205), g_title_btn_w,
                      g_title_h - 4, true, g_symbol_font);

    std::string line;
    if (g_music.dir.empty()) {
        line = en ? "Set music folder in Settings" : "请在设置中配置音乐目录";
    } else if (g_music.tracks.empty()) {
        line = en ? "No playable music in folder" : "目录中没有可播放的音乐";
    } else {
        const int idx = g_music.index >= 0 ? g_music.index : 0;
        char num[32] = {0};
        snprintf(num, sizeof(num), "%d/%d  ", idx + 1,
                 static_cast<int>(g_music.tracks.size()));
        line = std::string(num) + g_music.names[static_cast<size_t>(idx)];
    }
    draw_text_clipped(g_bits, g_width, g_height, l + wsc(12), m.track_y, line.c_str(),
                      g_theme.text_r, g_theme.text_g, g_theme.text_b, g_theme.text_a,
                      (r - l) - wsc(24), m.track_h, false, g_item_font);

    const bool playing_now = g_music.playing && !g_music.paused;
    draw_music_visualizer(m.visual, playing_now);

    /* Progress bar with elapsed and total time at its two ends. */
    fill_round_rect(g_bits, g_width, g_height, m.progress.left, m.progress.top,
                    m.progress.right, m.progress.bottom, 2.0, 255, 255, 255, 60);
    double frac = 0.0;
    if (g_music.length_ms > 0) {
        frac = static_cast<double>(g_music.pos_ms) / static_cast<double>(g_music.length_ms);
    }
    frac = std::clamp(frac, 0.0, 1.0);
    const int fill_w =
        static_cast<int>(std::lround((m.progress.right - m.progress.left) * frac));
    if (fill_w > 1) {
        fill_round_rect(g_bits, g_width, g_height, m.progress.left, m.progress.top,
                        m.progress.left + fill_w, m.progress.bottom, 2.0, 110, 190, 255, 240);
    }
    const std::string cur_text = fmt_mmss(g_music.pos_ms);
    draw_text_clipped(g_bits, g_width, g_height, m.time_cur.left, m.time_cur.top, cur_text.c_str(),
                      g_theme.text_r, g_theme.text_g, g_theme.text_b, g_theme.text_a,
                      m.time_cur.right - m.time_cur.left, m.time_cur.bottom - m.time_cur.top,
                      false, g_item_font);
    const std::string dur_text = fmt_mmss(g_music.length_ms);
    const int dur_w = measure_text_px(dur_text.c_str(), g_item_font);
    const int dur_maxw = m.time_total.right - m.time_total.left;
    const int dur_x = m.time_total.right - std::min(dur_w, dur_maxw);
    draw_text_clipped(g_bits, g_width, g_height, dur_x, m.time_total.top, dur_text.c_str(),
                      g_theme.text_r, g_theme.text_g, g_theme.text_b, g_theme.text_a,
                      m.time_total.right - dur_x, m.time_total.bottom - m.time_total.top, false,
                      g_item_font);

    /* Playback controls: circular glass/glow icon buttons with hover tooltips. */
    const int isz =
        std::max(wsc(12), static_cast<int>((m.play.bottom - m.play.top) * 50 / 100));
    int ir = 255, ig = 255, ib = 255, ia = 245;
    auto secondary_colors = [&]() {
        ir = std::max(g_theme.text_r, 210);
        ig = std::max(g_theme.text_g, 220);
        ib = std::max(g_theme.text_b, 235);
        ia = 232;
    };
    const int prev_cx = (m.prev.left + m.prev.right) / 2;
    const int prev_cy = (m.prev.top + m.prev.bottom) / 2;
    const int play_cx = (m.play.left + m.play.right) / 2;
    const int play_cy = (m.play.top + m.play.bottom) / 2;
    const int next_cx = (m.next.left + m.next.right) / 2;
    const int next_cy = (m.next.top + m.next.bottom) / 2;
    const int mode_cx = (m.mode.left + m.mode.right) / 2;
    const int mode_cy = (m.mode.top + m.mode.bottom) / 2;
    const int vis_cx = (m.visual_btn.left + m.visual_btn.right) / 2;
    const int vis_cy = (m.visual_btn.top + m.visual_btn.bottom) / 2;
    const int btn_r = wsc(15);
    const int play_r =
        std::max(btn_r, static_cast<int>((m.play.bottom - m.play.top) / 2));

    draw_music_circle_bg(prev_cx, prev_cy, btn_r, 0, g_music.hover == 6);
    secondary_colors();
    draw_icon_prev(prev_cx, prev_cy, isz, ir, ig, ib, ia);

    draw_music_circle_bg(play_cx, play_cy, play_r, 1, g_music.hover == 2);
    if (playing_now) {
        draw_icon_pause(play_cx, play_cy, isz + wsc(1), 255, 255, 255, 250);
    } else {
        draw_icon_play(play_cx, play_cy, isz + wsc(1), 255, 255, 255, 250);
    }

    draw_music_circle_bg(next_cx, next_cy, btn_r, 0, g_music.hover == 3);
    secondary_colors();
    draw_icon_next(next_cx, next_cy, isz, ir, ig, ib, ia);

    const int mode_kind = g_music.play_mode == 1 ? 2 : 0;
    draw_music_circle_bg(mode_cx, mode_cy, btn_r, mode_kind, g_music.hover == 4);
    if (mode_kind == 2) {
        ir = ig = ib = 255;
        ia = 250;
    } else {
        secondary_colors();
    }
    draw_icon_mode(mode_cx, mode_cy, isz, g_music.play_mode, ir, ig, ib, ia);

    draw_music_circle_bg(vis_cx, vis_cy, btn_r, 0, g_music.hover == 7);
    secondary_colors();
    if (g_music.visual == 3) ia = ia * 55 / 100;
    draw_icon_visual(vis_cx, vis_cy, isz, g_music.visual, ir, ig, ib, ia);

    draw_music_tooltip({l, t, r, b}, m, g_music.hover);
}

void draw_hw_widget() {
    if (!g_hw.open) return;
    int l, t, r, b;
    widget_display_rect(g_hw.left, g_hw.top, g_hw.right, g_hw.bottom, g_hw.dock, g_hw.slide, &l,
                        &t, &r, &b);
    draw_widget_frame(l, t, r, b);
    if (g_hw.dock != 0 && g_hw.slide > 0.55) {
        draw_widget_grip(l, t, r, b, g_hw.dock);
        return;
    }
    const bool en = g_lang == 1;
    const int title_x = l + g_pad_x + 2;
    const int title_w = (r - g_title_btn_w - title_x) - 4;
    draw_text_clipped(g_bits, g_width, g_height, title_x, t + g_pad_y,
                      en ? "Hardware info" : "硬件信息", g_theme.title_r, g_theme.title_g,
                      g_theme.title_b, g_theme.title_a, title_w, g_title_h - 2 * g_pad_y, false,
                      g_title_font);
    draw_text_clipped(g_bits, g_width, g_height, r - g_title_btn_w, t + 2, "\xC3\x97",
                      g_theme.title_r, g_theme.title_g, g_theme.title_b, g_theme.title_a,
                      g_title_btn_w, g_title_h - 4, true, g_symbol_font);
    draw_status_panel(l, t, r, b);
}

enum WidgetHit {
    WH_NONE = 0,
    WH_MUSIC_BODY,
    WH_MUSIC_TITLE,
    WH_MUSIC_MENU,
    WH_MUSIC_PREV,
    WH_MUSIC_PLAY,
    WH_MUSIC_NEXT,
    WH_MUSIC_LOOP,
    WH_MUSIC_VISUAL,
    WH_MUSIC_RESIZE,
    WH_HW_BODY,
    WH_HW_TITLE,
    WH_HW_CLOSE,
    WH_HW_RESIZE,
};

bool pt_in_rect(const RECT& rc, int x, int y) {
    return x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom;
}

WidgetHit widget_hit(int x, int y) {
    g_widget_hit_flags = 0;
    if (g_music.open) {
        int l, t, r, b;
        widget_display_rect(g_music.left, g_music.top, g_music.right, g_music.bottom, g_music.dock,
                            g_music.slide, &l, &t, &r, &b);
        if (x >= l && x < r && y >= t && y < b) {
            if (g_music.dock != 0 && g_music.slide > 0.55) return WH_MUSIC_BODY;
            const MusicLayout m = music_layout(l, t, r, b);
            if (pt_in_rect(m.menu, x, y)) return WH_MUSIC_MENU;
            if (pt_in_rect(m.prev, x, y)) return WH_MUSIC_PREV;
            if (pt_in_rect(m.play, x, y)) return WH_MUSIC_PLAY;
            if (pt_in_rect(m.next, x, y)) return WH_MUSIC_NEXT;
            if (pt_in_rect(m.mode, x, y)) return WH_MUSIC_LOOP;
            if (pt_in_rect(m.visual_btn, x, y)) return WH_MUSIC_VISUAL;
            int flags = 0;
            if (x - l <= g_edge) flags |= 1;
            if (r - x <= g_edge) flags |= 2;
            if (y - t <= g_edge) flags |= 4;
            if (b - y <= g_edge) flags |= 8;
            if (flags != 0) {
                g_widget_hit_flags = flags;
                return WH_MUSIC_RESIZE;
            }
            if (y < t + g_title_h) return WH_MUSIC_TITLE;
            return WH_MUSIC_BODY;
        }
    }
    if (g_hw.open) {
        int l, t, r, b;
        widget_display_rect(g_hw.left, g_hw.top, g_hw.right, g_hw.bottom, g_hw.dock, g_hw.slide,
                            &l, &t, &r, &b);
        if (x >= l && x < r && y >= t && y < b) {
            if (g_hw.dock != 0 && g_hw.slide > 0.55) return WH_HW_BODY;
            if (x >= r - g_title_btn_w && y < t + g_title_h) return WH_HW_CLOSE;
            int flags = 0;
            if (x - l <= g_edge) flags |= 1;
            if (r - x <= g_edge) flags |= 2;
            if (y - t <= g_edge) flags |= 4;
            if (b - y <= g_edge) flags |= 8;
            if (flags != 0) {
                g_widget_hit_flags = flags;
                return WH_HW_RESIZE;
            }
            if (y < t + g_title_h) return WH_HW_TITLE;
            return WH_HW_BODY;
        }
    }
    return WH_NONE;
}


int measure_text_px(const char* utf8, HFONT font) {
    if (!utf8 || !*utf8) return 0;
    std::wstring w = utf8_to_wide(utf8);
    if (w.empty()) return 0;
    HDC dc = GetDC(nullptr);
    if (!dc) return 0;
    HFONT old = static_cast<HFONT>(SelectObject(dc, font ? font : g_title_font));
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(dc, w.c_str(), static_cast<int>(w.size()), &sz);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return sz.cx;
}

/* Bright insertion bar showing where a dragged item will land. */
void draw_drop_marker(int gi, int l, int t, int r, int b) {
    if (gi < 0 || gi >= static_cast<int>(g_grids.size())) return;
    const GridRect& g = g_grids[static_cast<size_t>(gi)];
    const int count = static_cast<int>(g.items.size());
    const int idx = std::clamp(g_item_drop_index, 0, count);
    const int bw = std::max(2, static_cast<int>(3 * g_ui_scale + 0.5));

    if (g.list_view) {
        ListLayout lay = list_layout(l, t, r, b, count);
        const int scroll = std::clamp(g.list_scroll, 0, lay.max_scroll);
        const int rel = std::clamp(idx - scroll, 0, lay.visible_rows);
        const int y = lay.rows_top + rel * lay.row_h;
        fill_round_rect(g_bits, g_width, g_height, lay.l + 4, y - bw / 2, lay.r - 4,
                        y + (bw + 1) / 2, bw * 0.5, 96, 210, 255, 235);
        return;
    }

    ItemLayout lay = item_layout(l, t, r, b, count);
    const int cols = std::max(1, lay.cols);
    int col = idx % cols;
    int row = idx / cols;
    int x = lay.content_l + col * g_item_cell_w;
    int y = lay.content_t + row * g_item_cell_h;
    if (y + g_item_cell_h > lay.content_b + 2) {
        /* Gap sits after the last visible row: place after the last item. */
        int lx = 0, ly = 0;
        if (count > 0 && item_cell_rect(l, t, r, b, count, count - 1, &lx, &ly)) {
            x = lx + g_item_cell_w;
            y = ly;
        } else {
            y = lay.content_t;
        }
    }
    fill_round_rect(g_bits, g_width, g_height, x - bw / 2, y + 2, x + (bw + 1) / 2,
                    y + g_item_cell_h - 2, bw * 0.5, 96, 210, 255, 235);
}

/* Floating card that follows the cursor while an item is being dragged. */
void draw_item_drag_ghost() {
    if (!g_item_drag_active) return;
    if (g_item_drag_grid < 0 || g_item_drag_grid >= static_cast<int>(g_grids.size())) return;
    const GridRect& g = g_grids[static_cast<size_t>(g_item_drag_grid)];
    if (g_item_drag_item < 0 || g_item_drag_item >= static_cast<int>(g.items.size())) return;
    const GridItem& it = g.items[static_cast<size_t>(g_item_drag_item)];

    const int cw = wsc(190);
    const int ch = wsc(36);
    int gx = g_item_drag_cur.x + wsc(14);
    int gy = g_item_drag_cur.y + wsc(14);
    if (gx + cw > g_width) gx = g_item_drag_cur.x - cw - wsc(8);
    if (gx < 0) gx = 0;
    if (gy + ch > g_height) gy = g_item_drag_cur.y - ch - wsc(20);
    if (gy < 0) gy = 0;

    const double rad = g_radius * 0.7;
    fill_round_rect(g_bits, g_width, g_height, gx + wsc(2), gy + wsc(3), gx + cw + wsc(2),
                    gy + ch + wsc(3), rad, 0, 0, 0, 45);
    fill_round_rect(g_bits, g_width, g_height, gx, gy, gx + cw, gy + ch, rad, g_theme.fill_r,
                    g_theme.fill_g, g_theme.fill_b, 235);
    stroke_round_rect(g_bits, g_width, g_height, gx, gy, gx + cw, gy + ch, rad, 2.0,
                      g_theme.border_r, g_theme.border_g, g_theme.border_b, 245);
    const IconEntry* icon = get_icon(it.path, g_list_icon_px);
    if (icon && !icon->rgba.empty()) {
        draw_icon_rgba(g_bits, g_width, g_height, gx + wsc(8), gy + (ch - g_list_icon_px) / 2,
                       icon->rgba, g_list_icon_px);
    }
    const int tx = gx + wsc(8) + g_list_icon_px + wsc(8);
    const int tw = gx + cw - tx - wsc(8);
    draw_text_clipped(g_bits, g_width, g_height, tx, gy + wsc(4), it.name.c_str(),
                      g_theme.text_r, g_theme.text_g, g_theme.text_b, g_theme.text_a, tw,
                      ch - wsc(8), false, g_item_font);

    /* Small hint pill below the card describing the drop action. */
    const char* hint = nullptr;
    if (g_item_drop_grid < 0) {
        hint = g_lang == 1 ? "Move back to desktop" : "移回桌面";
    } else if (g_item_drop_grid == g_item_drag_grid) {
        hint = g_lang == 1 ? "Reorder in grid" : "调整顺序";
    } else if (g_item_drop_grid < static_cast<int>(g_grids.size())) {
        hint = g_lang == 1 ? "Move to this grid" : "移到目标格子";
    }
    if (hint) {
        const int pw = measure_text_px(hint, g_item_font) + wsc(20);
        const int ph = wsc(26);
        int px = g_item_drag_cur.x + wsc(14);
        int py = gy + ch + wsc(6);
        if (px + pw > g_width) px = g_width - pw - 2;
        if (px < 0) px = 0;
        if (py + ph > g_height) py = gy - ph - wsc(4);
        fill_round_rect(g_bits, g_width, g_height, px, py, px + pw, py + ph, ph * 0.5, 28, 38, 56,
                        225);
        draw_text_clipped(g_bits, g_width, g_height, px + wsc(10), py + 2, hint, 245, 250, 255,
                          240, pw - wsc(20), ph - 4, true, g_item_font);
    }
}

void render() {
    if (!g_grid_hwnd || !g_mem_dc || !g_bits || g_width <= 0 || g_height <= 0) return;

    std::memset(g_bits, 0, static_cast<size_t>(g_width) * g_height * 4);

    for (size_t gi = 0; gi < g_grids.size(); ++gi) {
        const GridRect& g = g_grids[gi];
        int l, t, r, b;
        display_rect(g, &l, &t, &r, &b);
        if (r - l < 2 || b - t < 2) continue;

        const bool collapsed = g.slide > 0.55;
        const double rad = std::clamp(g_radius, 0.0,
                                      std::min((r - l) * 0.5, (b - t) * 0.5));

        /* Translucent rounded fill from current theme */
        fill_round_rect(g_bits, g_width, g_height, l, t, r, b, rad, g_theme.fill_r,
                        g_theme.fill_g, g_theme.fill_b, g_theme.fill_a);

        /* Rounded border (thicker while an item is dragged over this grid) */
        const bool item_drop_target =
            g_item_drag_active && g_item_drop_grid == static_cast<int>(gi);
        const double border_w = item_drop_target ? 3.0 : 2.0;
        const int border_a =
            (item_drop_target || static_cast<int>(gi) == g_drag_idx)
                ? std::min(255, g_theme.border_a + 40 * g_opacity / 100)
                : g_theme.border_a;
        stroke_round_rect(g_bits, g_width, g_height, l, t, r, b, rad, border_w, g_theme.border_r,
                          g_theme.border_g, g_theme.border_b, border_a);

        if (!collapsed) {
            /* Thin divider under the title strip hints the drag area. */
            const int div_y = t + g_title_h;
            const int div_l = l + static_cast<int>(rad);
            const int div_r = r - static_cast<int>(rad);
            if (div_r > div_l) {
                const int div_a = g_theme.border_a / 3;
                for (int y = div_y; y < div_y + 1; ++y) {
                    for (int x = div_l; x < div_r; ++x) {
                        if (div_a > 0) {
                            blend_px_alpha(g_bits, g_width, g_height, x, y, g_theme.border_r,
                                           g_theme.border_g, g_theme.border_b, div_a);
                        }
                    }
                }
            }

            /* Title + top-left collapse button + top-right settings menu button */
            const int btn_w = g_title_btn_w;
            const int title_x = l + btn_w + 2;
            const int title_w = (r - l) - 2 * btn_w - 4;
            const int title_text_h = g_title_h - 2 * g_pad_y;
            if (title_w > 8) {
                draw_text_clipped(g_bits, g_width, g_height, title_x, t + g_pad_y, g.title,
                                  g_theme.title_r, g_theme.title_g, g_theme.title_b,
                                  g_theme.title_a, title_w, title_text_h, false, g_title_font);
            }
            draw_text_clipped(g_bits, g_width, g_height, l, t + 2,
                              g.collapsed ? "\xE2\x96\xB8" : "\xE2\x96\xBE", g_theme.title_r,
                              g_theme.title_g, g_theme.title_b, g_theme.title_a, btn_w,
                              g_title_h - 4, true, g_symbol_font);
            draw_text_clipped(g_bits, g_width, g_height, r - btn_w, t + 2, "\xE2\x9A\x99",
                              g_theme.title_r, g_theme.title_g, g_theme.title_b,
                              g_theme.title_a, btn_w, g_title_h - 4, true, g_symbol_font);

            if (g.list_view) {
                /* List view: one row per item (small icon + name). */
                const int count = static_cast<int>(g.items.size());
                ListLayout lay = list_layout(l, t, r, b, count);
                const int scroll = std::clamp(g.list_scroll, 0, lay.max_scroll);
                for (int rel = 0; rel < lay.visible_rows; ++rel) {
                    const int ii = scroll + rel;
                    if (ii >= count) break;
                    const int ry = lay.rows_top + rel * lay.row_h;
                    const bool hovered =
                        (g_hover_grid == static_cast<int>(gi) && g_hover_item == ii) ||
                        (g_item_drag_active && g_item_drag_grid == static_cast<int>(gi) &&
                         g_item_drag_item == ii);
                    if (hovered) {
                        fill_round_rect(g_bits, g_width, g_height, lay.l + 2, ry + 2,
                                        lay.r - 2, ry + lay.row_h - 2, 8.0 * g_ui_scale,
                                        g_theme.hover_r, g_theme.hover_g, g_theme.hover_b,
                                        g_theme.hover_a);
                    }
                    const GridItem& item = g.items[static_cast<size_t>(ii)];
                    const IconEntry* icon = get_icon(item.path, g_list_icon_px);
                    if (icon && !icon->rgba.empty()) {
                        draw_icon_rgba(g_bits, g_width, g_height, lay.l + g_item_gap + 2,
                                       ry + (lay.row_h - g_list_icon_px) / 2, icon->rgba,
                                       g_list_icon_px);
                    }
                    const int tx = lay.l + g_item_gap + 2 + g_list_icon_px + g_item_gap + 2;
                    const int tw = lay.r - tx - g_item_gap - 4;
                    draw_text_clipped(g_bits, g_width, g_height, tx, ry + 2, item.name.c_str(),
                                      g_theme.text_r, g_theme.text_g, g_theme.text_b,
                                      g_theme.text_a, tw, lay.row_h - 4, false, g_item_font);
                }
                /* Thin scrollbar when the rows overflow the grid height. */
                if (lay.max_scroll > 0) {
                    const int sb_w = std::max(2, static_cast<int>(3 * g_ui_scale + 0.5));
                    const int sb_x = r - g_corner_pad - sb_w - 1;
                    const int track_t = lay.rows_top + 2;
                    const int track_b = lay.rows_bottom - 2;
                    const int track_h = track_b - track_t;
                    if (track_h > 10) {
                        fill_round_rect(g_bits, g_width, g_height, sb_x, track_t, sb_x + sb_w,
                                        track_b, sb_w * 0.5, g_theme.border_r, g_theme.border_g,
                                        g_theme.border_b, 60);
                        const int thumb_h =
                            std::max(static_cast<int>(16 * g_ui_scale), track_h * lay.visible_rows /
                                                                           std::max(1, count));
                        const int thumb_y = track_t + (track_h - thumb_h) * scroll /
                                                          std::max(1, lay.max_scroll);
                        fill_round_rect(g_bits, g_width, g_height, sb_x, thumb_y, sb_x + sb_w,
                                        thumb_y + thumb_h, sb_w * 0.5, g_theme.border_r,
                                        g_theme.border_g, g_theme.border_b, 200);
                    }
                }
            } else {
                const int count = static_cast<int>(g.items.size());
                for (int ii = 0; ii < count; ++ii) {
                    int cx = 0, cy = 0;
                    if (!item_cell_rect(l, t, r, b, count, ii, &cx, &cy)) break;
                    const bool hovered =
                        g_hover_grid == static_cast<int>(gi) && g_hover_item == ii;
                    if (hovered) {
                        fill_round_rect(g_bits, g_width, g_height, cx + 2, cy + 1,
                                        cx + g_item_cell_w - 2, cy + g_item_cell_h - 1, 8.0,
                                        g_theme.hover_r, g_theme.hover_g, g_theme.hover_b,
                                        g_theme.hover_a);
                    }
                    const IconEntry* icon =
                        get_icon(g.items[static_cast<size_t>(ii)].path, g_icon_px);
                    const int ix = cx + (g_item_cell_w - g_icon_px) / 2;
                    const int iy = cy + g_item_gap;
                    if (icon && !icon->rgba.empty()) {
                        draw_icon_rgba(g_bits, g_width, g_height, ix, iy, icon->rgba, g_icon_px);
                    }
                    const int ly = iy + g_icon_px + 2;
                    draw_text_clipped(g_bits, g_width, g_height, cx + 3, ly,
                                      g.items[static_cast<size_t>(ii)].name.c_str(),
                                      g_theme.text_r, g_theme.text_g, g_theme.text_b,
                                      g_theme.text_a, g_item_cell_w - 6, g_label_h, true,
                                      g_item_font);
                }
            }
        } else {
            /* Collapsed handle grip: short bright bar centered on the strip. */
            const bool vertical = (g.dock == 1 || g.dock == 2);
            const int cx = (l + r) / 2;
            const int cy = (t + b) / 2;
            if (vertical) {
                const int hw = std::max(1, g_handle_grip / 2);
                const int hh = g_handle_grip_len / 2;
                fill_round_rect(g_bits, g_width, g_height, cx - hw, cy - hh, cx + hw, cy + hh,
                                hw, 255, 255, 255, 190);
            } else {
                const int hw = g_handle_grip_len / 2;
                const int hh = std::max(1, g_handle_grip / 2);
                fill_round_rect(g_bits, g_width, g_height, cx - hw, cy - hh, cx + hw, cy + hh,
                                hh, 255, 255, 255, 190);
            }
        }
    }

    if (g_item_drag_active && g_item_drop_grid >= 0 &&
        g_item_drop_grid < static_cast<int>(g_grids.size())) {
        int dl, dt, dr, db;
        display_rect(g_grids[static_cast<size_t>(g_item_drop_grid)], &dl, &dt, &dr, &db);
        draw_drop_marker(g_item_drop_grid, dl, dt, dr, db);
    }

    /* Floating desktop widgets run on top of the grids. */
    draw_hw_widget();
    draw_music_widget();

    /* Dragged item card sits above widgets. */
    draw_item_drag_ghost();

    /* Alignment guide lines while dragging a grid or note. */
    if (g_guide_v != INT_MIN && g_guide_v >= 0 && g_guide_v < g_width) {
        for (int y = 0; y < g_height; ++y) {
            blend_px_alpha(g_bits, g_width, g_height, g_guide_v, y, 96, 210, 255, 235);
            if (g_guide_v > 0) {
                blend_px_alpha(g_bits, g_width, g_height, g_guide_v - 1, y, 96, 210, 255, 90);
            }
        }
    }
    if (g_guide_h != INT_MIN && g_guide_h >= 0 && g_guide_h < g_height) {
        for (int x = 0; x < g_width; ++x) {
            blend_px_alpha(g_bits, g_width, g_height, x, g_guide_h, 96, 210, 255, 235);
            if (g_guide_h > 0) {
                blend_px_alpha(g_bits, g_width, g_height, x, g_guide_h - 1, 96, 210, 255, 90);
            }
        }
    }

    HDC screen = GetDC(nullptr);
    if (!screen) return;
    POINT src = {0, 0};
    SIZE size = {g_width, g_height};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(g_grid_hwnd, screen, nullptr, &size, g_mem_dc, &src, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
}

/* Classify which interactive part of a grid is under client point (x, y). */
int classify(int x, int y, int* out_index, int* out_resize_flags) {
    if (out_index) *out_index = -1;
    if (out_resize_flags) *out_resize_flags = 0;
    for (int i = static_cast<int>(g_grids.size()) - 1; i >= 0; --i) {
        const auto& g = g_grids[static_cast<size_t>(i)];
        int l, t, r, b;
        display_rect(g, &l, &t, &r, &b);
        if (x < l || x >= r || y < t || y >= b) continue;

        if (g.slide > 0.05) {
            if (out_index) *out_index = i;
            return ZONE_DRAG;
        }

        /* Top-left collapse button and top-right settings menu button. */
        if (y - t < g_title_h) {
            if (x - l < g_title_btn_w) {
                if (out_index) *out_index = i;
                return ZONE_COLLAPSE;
            }
            if (r - x < g_title_btn_w) {
                if (out_index) *out_index = i;
                return ZONE_MENU;
            }
        }

        if (g.collapsed) {
            if (out_index) *out_index = i;
            return ZONE_DRAG;
        }

        int flags = 0;
        if (x - l <= g_edge) flags |= 1;
        if (r - x <= g_edge) flags |= 2;
        if (y - t <= g_edge) flags |= 4;
        if (b - y <= g_edge) flags |= 8;
        if (flags != 0) {
            if (out_index) *out_index = i;
            if (out_resize_flags) *out_resize_flags = flags;
            return ZONE_RESIZE;
        }
        if (y - t < g_title_h) {
            if (out_index) *out_index = i;
            return ZONE_DRAG;
        }
        if (out_index) *out_index = i;
        return ZONE_INTERIOR;
    }
    return ZONE_NONE;
}

bool point_to_client(POINT screen_pt, int* cx, int* cy) {
    *cx = screen_pt.x - g_origin_x;
    *cy = screen_pt.y - g_origin_y;
    return true;
}

/* ---- in-place grid rename (edit box placed over the title bar) ---- */

std::wstring window_edit_text(HWND edit) {
    if (!edit) return std::wstring();
    int len = GetWindowTextLengthW(edit);
    if (len <= 0) return std::wstring();
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    int got = GetWindowTextW(edit, buf.data(), len + 1);
    if (got < 0) got = 0;
    buf.resize(static_cast<size_t>(got));
    return buf;
}

LRESULT CALLBACK rename_edit_subclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                      UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN) {
        if (wparam == VK_RETURN) {
            PostMessageW(g_grid_hwnd, WM_YD_RENAME_DONE, 1, 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            PostMessageW(g_grid_hwnd, WM_YD_RENAME_DONE, 0, 0);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        PostMessageW(g_grid_hwnd, WM_YD_RENAME_DONE, 1, 0);
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void finish_inline_rename(bool accept) {
    if (!g_rename_edit) return;
    HWND edit = g_rename_edit;
    const int idx = g_editing_index;
    std::string new_title;
    if (accept) new_title = wide_to_utf8(window_edit_text(edit));
    g_rename_edit = nullptr;
    g_editing_index = -1;
    RemoveWindowSubclass(edit, rename_edit_subclass, 1);
    DestroyWindow(edit);
    if (accept && idx >= 0 && idx < static_cast<int>(g_grids.size()) && g_rename_cb) {
        if (!new_title.empty() && new_title != g_grids[static_cast<size_t>(idx)].title) {
            g_rename_cb(idx, new_title.c_str());
            return;
        }
    }
    if (g_grid_hwnd) render();
}

void begin_inline_rename(int index) {
    if (g_rename_edit) return;
    if (index < 0 || index >= static_cast<int>(g_grids.size())) return;
    const GridRect& g = g_grids[static_cast<size_t>(index)];
    if (g.slide > 0.05) return;
    int l, t, r, b;
    display_rect(g, &l, &t, &r, &b);
    const int x = l + g_title_btn_w + 2;
    const int w = (r - l) - 2 * g_title_btn_w - 4;
    if (w < 50) return;
    const int y = t + 2;
    int h = g_title_h - 4;
    if (h < 14) h = 14;
    std::wstring title = utf8_to_wide(g.title);
    HWND edit = CreateWindowExW(
        WS_EX_TOOLWINDOW, L"EDIT", title.c_str(),
        WS_POPUP | WS_VISIBLE | ES_AUTOHSCROLL | WS_BORDER, x + g_origin_x, y + g_origin_y, w, h,
        nullptr, nullptr, g_instance, nullptr);
    if (!edit) return;
    SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_title_font), TRUE);
    SendMessageW(edit, EM_SETSEL, 0, -1);
    SetWindowSubclass(edit, rename_edit_subclass, 1, 0);
    g_rename_edit = edit;
    g_editing_index = index;
    SetForegroundWindow(edit);
    SetFocus(edit);
}

void show_grid_menu(int index, int item, POINT cursor) {
    const bool en = g_lang == 1;
    static const wchar_t* kThemeZh[6] = {L"海蓝", L"暗夜", L"薄荷", L"樱花", L"琥珀", L"毛玻璃"};
    static const wchar_t* kThemeEn[6] = {L"Ocean",  L"Midnight", L"Mint",
                                         L"Sakura", L"Amber",    L"Glass"};
    static const int kOpacitySteps[11] = {100, 90, 80, 70, 60, 50, 40, 30, 20, 10, 0};

    HMENU menu = CreatePopupMenu();

    /* Appearance: direct theme color + opacity selection */
    HMENU color_menu = CreatePopupMenu();
    for (int i = 0; i < 6; ++i) {
        UINT flags = MF_STRING | (i == g_theme_index ? MF_CHECKED : 0);
        AppendMenuW(color_menu, flags, static_cast<UINT>(100 + i),
                    en ? kThemeEn[i] : kThemeZh[i]);
    }
    HMENU alpha_menu = CreatePopupMenu();
    for (int i = 0; i < 11; ++i) {
        wchar_t label[16] = {0};
        swprintf_s(label, L"%d%%", kOpacitySteps[i]);
        UINT flags = MF_STRING | (kOpacitySteps[i] == g_opacity ? MF_CHECKED : 0);
        AppendMenuW(alpha_menu, flags, static_cast<UINT>(200 + i), label);
    }
    HMENU appearance = CreatePopupMenu();
    AppendMenuW(appearance, MF_POPUP, reinterpret_cast<UINT_PTR>(color_menu),
                en ? L"Theme color" : L"主题颜色");
    AppendMenuW(appearance, MF_POPUP, reinterpret_cast<UINT_PTR>(alpha_menu),
                en ? L"Opacity" : L"透明度");

    HMENU sort_menu = CreatePopupMenu();
    AppendMenuW(sort_menu, MF_STRING, 31, en ? L"By name" : L"按名称");
    AppendMenuW(sort_menu, MF_STRING, 32, en ? L"By type" : L"按类型");
    AppendMenuW(sort_menu, MF_STRING, 33, en ? L"By modified time" : L"按修改时间");

    const bool list_view =
        index >= 0 && index < static_cast<int>(g_grids.size()) && g_grids[index].list_view;
    HMENU view_menu = CreatePopupMenu();
    AppendMenuW(view_menu, MF_STRING | (!list_view ? MF_CHECKED : 0), 41,
                en ? L"Icon grid" : L"图标网格");
    AppendMenuW(view_menu, MF_STRING | (list_view ? MF_CHECKED : 0), 42, en ? L"List" : L"列表");

    AppendMenuW(menu, MF_STRING, 1, en ? L"New grid" : L"新建格子");
    AppendMenuW(menu, MF_STRING, 5, en ? L"New note" : L"新建便签");
    AppendMenuW(menu, MF_STRING | (g_music.open ? MF_CHECKED : 0), 8,
                en ? L"Music player" : L"音乐播放器");
    AppendMenuW(menu, MF_STRING | (g_hw.open ? MF_CHECKED : 0), 9,
                en ? L"Hardware info" : L"硬件信息");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(appearance),
                en ? L"Appearance" : L"外观");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sort_menu),
                en ? L"Align & sort" : L"对齐排序");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(view_menu),
                en ? L"Display mode" : L"显示方式");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (item >= 0) AppendMenuW(menu, MF_STRING, 2, en ? L"Remove from grid" : L"从格子移除");
    AppendMenuW(menu, MF_STRING, 3, en ? L"Open settings" : L"打开设置");
    AppendMenuW(menu, MF_STRING, 7, en ? L"Rename" : L"重命名");
    AppendMenuW(menu, MF_STRING, 6, en ? L"Collapse / minimize" : L"折叠 / 最小化");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 4, en ? L"Delete this grid" : L"删除此格子");

    SetForegroundWindow(g_grid_hwnd);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x,
                             cursor.y, 0, g_grid_hwnd, nullptr);
    PostMessageW(g_grid_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (cmd == 8) {
        toggle_music_widget();
        return;
    }
    if (cmd == 9) {
        toggle_hw_widget();
        return;
    }
    if (cmd <= 0 || !g_event_cb) return;
    if (cmd >= 100 && cmd < 106) {
        g_event_cb(15, cmd - 100, 0, 0, 0, 0);
        return;
    }
    if (cmd >= 200 && cmd < 211) {
        g_event_cb(16, kOpacitySteps[cmd - 200], 0, 0, 0, 0);
        return;
    }
    switch (cmd) {
        case 1:
            g_event_cb(12, 0, 0, 0, 0, 0);
            break;
        case 2:
            if (item >= 0) g_event_cb(10, index, item, 0, 0, 0);
            break;
        case 3:
            g_event_cb(11, 0, 0, 0, 0, 0);
            break;
        case 4: {
            const wchar_t* text = en ? L"Delete this grid?\nFiles inside will be moved back to the desktop."
                                     : L"确定删除此格子吗？\n格子内的文件会移回桌面。";
            if (MessageBoxW(nullptr, text, L"YuDesktop", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                g_event_cb(17, index, 0, 0, 0, 0);
            }
            break;
        }
        case 5:
            g_event_cb(13, 0, 0, 0, 0, 0);
            break;
        case 6:
            g_event_cb(3, index, 0, 0, 0, 0);
            break;
        case 7:
            begin_inline_rename(index);
            break;
        case 31:
            g_event_cb(14, index, 0, 0, 0, 0);
            break;
        case 32:
            g_event_cb(14, index, 1, 0, 0, 0);
            break;
        case 33:
            g_event_cb(14, index, 2, 0, 0, 0);
            break;
        case 41:
            g_event_cb(20, index, 0, 0, 0, 0);
            break;
        case 42:
            g_event_cb(20, index, 1, 0, 0, 0);
            break;
        default:
            break;
    }
}

/* Show the native Windows shell context menu for an item inside a grid so
 * all operations (open, open with, cut/copy, create shortcut, delete,
 * properties, ...) match Explorer and the desktop. A grid-specific
 * "move back to desktop" entry is appended at the bottom. */
bool show_item_shell_menu(int grid_index, int item_index, POINT cursor) {
    if (grid_index < 0 || grid_index >= static_cast<int>(g_grids.size())) return false;
    const GridRect& g = g_grids[static_cast<size_t>(grid_index)];
    if (item_index < 0 || item_index >= static_cast<int>(g.items.size())) return false;
    std::wstring path = utf8_to_wide(g.items[static_cast<size_t>(item_index)].path);
    if (path.empty()) return false;

    PIDLIST_ABSOLUTE pidl = nullptr;
    HRESULT hr = SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr);
    if (FAILED(hr) || !pidl) return false;
    IShellFolder* folder = nullptr;
    PCUITEMID_CHILD child = nullptr;
    hr = SHBindToParent(pidl, IID_IShellFolder, reinterpret_cast<void**>(&folder), &child);
    if (FAILED(hr) || !folder) {
        CoTaskMemFree(pidl);
        return false;
    }
    IContextMenu* cm = nullptr;
    hr = folder->GetUIObjectOf(g_grid_hwnd, 1, &child, IID_IContextMenu, nullptr,
                               reinterpret_cast<void**>(&cm));
    if (FAILED(hr) || !cm) {
        folder->Release();
        CoTaskMemFree(pidl);
        return false;
    }
    IContextMenu2* cm2 = nullptr;
    IContextMenu3* cm3 = nullptr;
    cm->QueryInterface(IID_IContextMenu3, reinterpret_cast<void**>(&cm3));
    if (!cm3) cm->QueryInterface(IID_IContextMenu2, reinterpret_cast<void**>(&cm2));

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        if (cm3) cm3->Release();
        if (cm2) cm2->Release();
        cm->Release();
        folder->Release();
        CoTaskMemFree(pidl);
        return false;
    }
    const UINT kFirstId = 1;
    const UINT kLastId = 0x7FFE;
    const UINT_PTR kMoveBack = 0xE000;
    cm->QueryContextMenu(menu, 0, kFirstId, kLastId, CMF_NORMAL | CMF_EXPLORE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMoveBack, g_lang == 1 ? L"Move back to desktop" : L"移回桌面");

    g_shell_cm2 = cm2;
    g_shell_cm3 = cm3;
    SetForegroundWindow(g_grid_hwnd);
    const UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, cursor.x, cursor.y,
                                      g_grid_hwnd, nullptr);
    PostMessageW(g_grid_hwnd, WM_NULL, 0, 0);
    g_shell_cm2 = nullptr;
    g_shell_cm3 = nullptr;
    DestroyMenu(menu);

    if (cmd == kMoveBack) {
        if (g_event_cb) g_event_cb(10, grid_index, item_index, 0, 0, 0);
    } else if (cmd >= kFirstId && cmd <= kLastId) {
        CMINVOKECOMMANDINFOEX info = {};
        info.cbSize = sizeof(info);
        info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
        info.hwnd = g_grid_hwnd;
        info.lpVerb = MAKEINTRESOURCEA(cmd - kFirstId);
        info.lpVerbW = MAKEINTRESOURCEW(cmd - kFirstId);
        info.nShow = SW_SHOWNORMAL;
        info.ptInvoke = cursor;
        cm->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
        /* Shell verbs (delete / rename / cut ...) may have changed the grid
         * storage folder; ask Rust to resync this grid's item list. */
        if (g_event_cb) g_event_cb(21, grid_index, 0, 0, 0, 0);
    }

    if (cm3) cm3->Release();
    if (cm2) cm2->Release();
    cm->Release();
    folder->Release();
    CoTaskMemFree(pidl);
    return true;
}

void ensure_dock_timer() {
    if (!g_grid_hwnd) return;
    bool any = (g_music.open && g_music.dock != 0) || (g_hw.open && g_hw.dock != 0);
    for (const auto& g : g_grids) {
        if (g.dock != 0) {
            any = true;
            break;
        }
    }
    if (any) {
        SetTimer(g_grid_hwnd, YD_TIMER_DOCK, 25, nullptr);
    } else {
        KillTimer(g_grid_hwnd, YD_TIMER_DOCK);
    }
}

/* Drive dock slide animation and hover expand/collapse. */
void dock_tick() {
    if (!g_grid_hwnd || !IsWindowVisible(g_grid_hwnd)) return;
    POINT cursor;
    if (!GetCursorPos(&cursor)) return;
    const int cx = cursor.x - g_origin_x;
    const int cy = cursor.y - g_origin_y;
    const DWORD now = GetTickCount();
    bool any_dock = false;
    bool changed = false;

    for (size_t i = 0; i < g_grids.size(); ++i) {
        GridRect& g = g_grids[i];
        if (g.dock == 0) continue;
        any_dock = true;
        if (static_cast<int>(i) == g_drag_idx || static_cast<int>(i) == g_item_drag_grid) {
            g.leave_tick = 0;
            g.slide_target = 0.0;
            continue;
        }
        if (g.collapsed) {
            g.leave_tick = 0;
            g.slide_target = 0.0;
        } else {
            int l, t, r, b;
            display_rect(g, &l, &t, &r, &b);
            /* While hidden, accept the pointer in a slightly wider edge band
             * so moving the mouse to the screen edge expands the grid easily. */
            if (g.slide > 0.5) {
                const int band = std::max(g_handle_w, g_handle_h) + g_edge * 2;
                if (g.dock == 1) {
                    r = std::max(r, l + band);
                } else if (g.dock == 2) {
                    l = std::min(l, r - band);
                } else if (g.dock == 3) {
                    b = std::max(b, t + band);
                } else if (g.dock == 4) {
                    t = std::min(t, b - band);
                }
            }
            const bool over = (cx >= l && cx < r && cy >= t && cy < b);
            if (over) {
                g.leave_tick = 0;
                g.slide_target = 0.0;
            } else if (g.slide_target == 0.0) {
                if (g.leave_tick == 0) {
                    g.leave_tick = now;
                } else if (now - g.leave_tick >= static_cast<DWORD>(g_dock_delay_ms)) {
                    g.slide_target = 1.0;
                }
            }
        }
        if (g.slide != g.slide_target) {
            const double step = 0.16;
            if (g.slide < g.slide_target) {
                g.slide = std::min(g.slide_target, g.slide + step);
            } else {
                g.slide = std::max(g.slide_target, g.slide - step);
            }
            changed = true;
        }
    }
    auto tick_widget = [&](bool is_open, bool dragging, int dock, int l0, int t0, int r0, int b0,
                           double* slide, double* slide_target, DWORD* leave_tick) {
        if (!is_open || dock == 0) return;
        any_dock = true;
        if (dragging) {
            *leave_tick = 0;
            *slide_target = 0.0;
            return;
        }
        int l, t, r, b;
        widget_display_rect(l0, t0, r0, b0, dock, *slide, &l, &t, &r, &b);
        if (*slide > 0.5) {
            const int band = std::max(g_handle_w, g_handle_h) + g_edge * 2;
            if (dock == 1) {
                r = std::max(r, l + band);
            } else if (dock == 2) {
                l = std::min(l, r - band);
            } else if (dock == 3) {
                b = std::max(b, t + band);
            } else if (dock == 4) {
                t = std::min(t, b - band);
            }
        }
        const bool over = (cx >= l && cx < r && cy >= t && cy < b);
        if (over) {
            *leave_tick = 0;
            *slide_target = 0.0;
        } else if (*slide_target == 0.0) {
            if (*leave_tick == 0) {
                *leave_tick = now;
            } else if (now - *leave_tick >= static_cast<DWORD>(g_dock_delay_ms)) {
                *slide_target = 1.0;
            }
        }
        if (*slide != *slide_target) {
            const double step = 0.16;
            if (*slide < *slide_target) {
                *slide = std::min(*slide_target, *slide + step);
            } else {
                *slide = std::max(*slide_target, *slide - step);
            }
            changed = true;
        }
    };
    tick_widget(g_music.open, g_widget_drag == 1, g_music.dock, g_music.left, g_music.top,
                g_music.right, g_music.bottom, &g_music.slide, &g_music.slide_target,
                &g_music.leave_tick);
    tick_widget(g_hw.open, g_widget_drag == 2, g_hw.dock, g_hw.left, g_hw.top, g_hw.right,
                g_hw.bottom, &g_hw.slide, &g_hw.slide_target, &g_hw.leave_tick);
    if (changed) render();
    if (!any_dock) KillTimer(g_grid_hwnd, YD_TIMER_DOCK);
}

void destroy_canvas() {
    if (g_mem_dc) {
        if (g_canvas_old) SelectObject(g_mem_dc, g_canvas_old);
        DeleteDC(g_mem_dc);
        g_mem_dc = nullptr;
    }
    if (g_canvas_bmp) {
        DeleteObject(g_canvas_bmp);
        g_canvas_bmp = nullptr;
    }
    g_canvas_old = nullptr;
    g_bits = nullptr;
}

bool create_canvas(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    g_canvas_bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    g_bits = static_cast<BYTE*>(bits);
    g_mem_dc = CreateCompatibleDC(screen);
    if (g_canvas_bmp && g_mem_dc) {
        g_canvas_old = static_cast<HBITMAP>(SelectObject(g_mem_dc, g_canvas_bmp));
    }
    ReleaseDC(nullptr, screen);
    return g_canvas_bmp != nullptr && g_mem_dc != nullptr && g_bits != nullptr;
}

/* React to monitor add/remove/resize: rebuild the overlay for the new virtual
 * screen and let Rust relocate grids/notes that were on a removed monitor. */
void handle_display_change() {
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0 || h <= 0) return;
    g_origin_x = x;
    g_origin_y = y;
    g_width = w;
    g_height = h;
    g_drag_idx = -1;
    g_item_drag_grid = -1;
    g_item_drag_item = -1;
    g_item_drag_active = false;
    g_item_drop_grid = -1;
    g_widget_drag = 0;
    g_widget_resize = 0;
    g_widget_drag_moved = false;
    g_widget_resize_moved = false;
    g_guide_v = INT_MIN;
    g_guide_h = INT_MIN;
    destroy_canvas();
    create_canvas(w, h);
    if (g_grid_hwnd) {
        SetWindowPos(g_grid_hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (g_music.open) {
        g_music.dock = 0;
        g_music.slide = 0.0;
        g_music.slide_target = 0.0;
        g_music.leave_tick = 0;
        layout_music_widget();
    }
    if (g_hw.open) {
        g_hw.dock = 0;
        g_hw.slide = 0.0;
        g_hw.slide_target = 0.0;
        g_hw.leave_tick = 0;
        layout_hw_widget();
    }
    if (g_event_cb) {
        g_event_cb(18, 0, 0, 0, 0, 0);
    } else if (g_grid_hwnd) {
        render();
    }
}

/* Wheel over an overflowed list grid scrolls it. Installed as a low-level
 * hook because the overlay is never the foreground window and therefore does
 * not receive WM_MOUSEWHEEL. Returns true when the wheel was consumed. */
bool handle_list_wheel(const MSLLHOOKSTRUCT* ms, int delta) {
    if (!ms || delta == 0) return false;
    const int cx = ms->pt.x - g_origin_x;
    const int cy = ms->pt.y - g_origin_y;
    const int gi = grid_index_at(cx, cy);
    if (gi < 0 || gi >= static_cast<int>(g_grids.size())) return false;
    GridRect& g = g_grids[static_cast<size_t>(gi)];
    if (!g.list_view || g.collapsed || g.slide > 0.05) return false;
    int l, t, r, b;
    display_rect(g, &l, &t, &r, &b);
    ListLayout lay = list_layout(l, t, r, b, static_cast<int>(g.items.size()));
    if (lay.max_scroll <= 0) return false;
    const int rows = std::max(1, std::abs(delta) / WHEEL_DELTA);
    const int dir = delta > 0 ? -1 : 1;
    const int next = std::clamp(g.list_scroll + dir * rows, 0, lay.max_scroll);
    if (next != g.list_scroll) {
        g.list_scroll = next;
        render();
    }
    return true;
}

LRESULT CALLBACK wheel_hook_proc(int code, WPARAM wparam, LPARAM lparam) {
    if (code == HC_ACTION && wparam == WM_MOUSEWHEEL && g_grid_hwnd &&
        IsWindowVisible(g_grid_hwnd)) {
        const MSLLHOOKSTRUCT* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
        if (ms) {
            const int delta = static_cast<short>(HIWORD(ms->mouseData));
            if (handle_list_wheel(ms, delta)) return 1;
        }
    }
    return CallNextHookEx(g_wheel_hook, code, wparam, lparam);
}

LRESULT CALLBACK grid_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_YD_RENAME_DONE) {
        finish_inline_rename(wparam != 0);
        return 0;
    }
    switch (msg) {
        case WM_INITMENUPOPUP:
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
            /* Let shell extensions (IContextMenu2/3) customize their menu. */
            if (g_shell_cm3) {
                LRESULT res = 0;
                if (SUCCEEDED(g_shell_cm3->HandleMenuMsg2(msg, wparam, lparam, &res))) {
                    return res;
                }
            } else if (g_shell_cm2) {
                if (SUCCEEDED(g_shell_cm2->HandleMenuMsg(msg, wparam, lparam))) return TRUE;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_TIMER:
            if (wparam == YD_TIMER_DOCK) {
                dock_tick();
                return 0;
            }
            if (wparam == YD_TIMER_STATUS) {
                update_system_stats();
                render();
                return 0;
            }
            if (wparam == YD_TIMER_MUSIC) {
                music_tick();
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            int cx = 0, cy = 0;
            point_to_client(pt, &cx, &cy);
            if (widget_hit(cx, cy) != WH_NONE) return HTCLIENT;
            int idx = -1, flags = 0;
            int zone = classify(cx, cy, &idx, &flags);
            return zone == ZONE_NONE ? HTTRANSPARENT : HTCLIENT;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lparam) == HTCLIENT) {
                if (g_item_drag_active) {
                    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32646))); /* IDC_SIZEALL */
                    return TRUE;
                }
                if (g_widget_resize != 0) {
                    const bool left = (g_widget_resize_flags & 1) != 0;
                    const bool right = (g_widget_resize_flags & 2) != 0;
                    const bool top = (g_widget_resize_flags & 4) != 0;
                    const bool bottom = (g_widget_resize_flags & 8) != 0;
                    LPCWSTR cur = MAKEINTRESOURCEW(32646);
                    if ((left || right) && (top || bottom)) {
                        cur = MAKEINTRESOURCEW((left && top) || (right && bottom) ? 32642 : 32643);
                    } else if (left || right) {
                        cur = MAKEINTRESOURCEW(32644);
                    } else if (top || bottom) {
                        cur = MAKEINTRESOURCEW(32645);
                    }
                    SetCursor(LoadCursorW(nullptr, cur));
                    return TRUE;
                }
                if (g_widget_drag != 0) {
                    SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32646)));
                    return TRUE;
                }
                if (g_drag_idx >= 0) {
                    LPCWSTR drag_cursor = MAKEINTRESOURCEW(32646); /* IDC_SIZEALL */
                    if (g_drag_mode == ZONE_RESIZE) {
                        const bool left = (g_resize_flags & 1) != 0;
                        const bool right = (g_resize_flags & 2) != 0;
                        const bool top = (g_resize_flags & 4) != 0;
                        const bool bottom = (g_resize_flags & 8) != 0;
                        if ((left || right) && (top || bottom)) {
                            drag_cursor = MAKEINTRESOURCEW((left && top) || (right && bottom)
                                                               ? 32642
                                                               : 32643);
                        } else if (left || right) {
                            drag_cursor = MAKEINTRESOURCEW(32644);
                        } else {
                            drag_cursor = MAKEINTRESOURCEW(32645);
                        }
                    }
                    SetCursor(LoadCursorW(nullptr, drag_cursor));
                    return TRUE;
                }
                POINT pt;
                GetCursorPos(&pt);
                int cx = 0, cy = 0;
                point_to_client(pt, &cx, &cy);
                const WidgetHit wh = widget_hit(cx, cy);
                if (wh != WH_NONE) {
                    LPCWSTR cur = MAKEINTRESOURCEW(32512); /* IDC_ARROW */
                    const bool hidden_strip =
                        (wh == WH_MUSIC_BODY && g_music.slide > 0.05) ||
                        (wh == WH_HW_BODY && g_hw.slide > 0.05);
                    if (wh == WH_MUSIC_RESIZE || wh == WH_HW_RESIZE) {
                        const int f = g_widget_hit_flags;
                        const bool left = (f & 1) != 0;
                        const bool right = (f & 2) != 0;
                        const bool top = (f & 4) != 0;
                        const bool bottom = (f & 8) != 0;
                        if ((left || right) && (top || bottom)) {
                            cur = MAKEINTRESOURCEW((left && top) || (right && bottom) ? 32642
                                                                                        : 32643);
                        } else if (left || right) {
                            cur = MAKEINTRESOURCEW(32644);
                        } else if (top || bottom) {
                            cur = MAKEINTRESOURCEW(32645);
                        }
                    } else if (wh == WH_MUSIC_TITLE || wh == WH_HW_TITLE) {
                        cur = MAKEINTRESOURCEW(32646); /* IDC_SIZEALL */
                    } else if (hidden_strip || (wh != WH_MUSIC_BODY && wh != WH_HW_BODY)) {
                        cur = MAKEINTRESOURCEW(32649); /* IDC_HAND */
                    }
                    SetCursor(LoadCursorW(nullptr, cur));
                    return TRUE;
                }
                int idx = -1, flags = 0;
                int zone = classify(cx, cy, &idx, &flags);
                LPCWSTR cursor_id = MAKEINTRESOURCEW(32512); /* IDC_ARROW */
                if (zone == ZONE_RESIZE) {
                    const bool left = (flags & 1) != 0;
                    const bool right = (flags & 2) != 0;
                    const bool top = (flags & 4) != 0;
                    const bool bottom = (flags & 8) != 0;
                    if ((left || right) && (top || bottom)) {
                        cursor_id = MAKEINTRESOURCEW((left && top) || (right && bottom) ? 32642
                                                                                       : 32643);
                    } else if (left || right) {
                        cursor_id = MAKEINTRESOURCEW(32644);
                    } else if (top || bottom) {
                        cursor_id = MAKEINTRESOURCEW(32645);
                    }
                } else if (zone == ZONE_DRAG) {
                    cursor_id = MAKEINTRESOURCEW(32646); /* IDC_SIZEALL */
                } else if (zone == ZONE_COLLAPSE || zone == ZONE_MENU) {
                    cursor_id = MAKEINTRESOURCEW(32649); /* IDC_HAND */
                } else if (zone == ZONE_INTERIOR && item_at(idx, cx, cy) >= 0) {
                    cursor_id = MAKEINTRESOURCEW(32649); /* IDC_HAND */
                }
                SetCursor(LoadCursorW(nullptr, cursor_id));
                return TRUE;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            if (g_rename_edit) finish_inline_rename(true);
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            const WidgetHit wh = widget_hit(pt.x, pt.y);
            if (wh != WH_NONE) {
                const bool music_hit =
                    wh == WH_MUSIC_BODY || wh == WH_MUSIC_TITLE || wh == WH_MUSIC_MENU ||
                    wh == WH_MUSIC_PREV || wh == WH_MUSIC_PLAY || wh == WH_MUSIC_NEXT ||
                    wh == WH_MUSIC_LOOP || wh == WH_MUSIC_VISUAL || wh == WH_MUSIC_RESIZE;
                if (music_hit && g_music.slide > 0.05) {
                    /* Clicking a docked/hidden widget expands it first. */
                    g_music.slide = 0.0;
                    g_music.slide_target = 0.0;
                    g_music.leave_tick = 0;
                    ensure_dock_timer();
                    render();
                    return 0;
                }
                const bool hw_hit = wh == WH_HW_BODY || wh == WH_HW_TITLE || wh == WH_HW_CLOSE ||
                                    wh == WH_HW_RESIZE;
                if (hw_hit && g_hw.slide > 0.05) {
                    g_hw.slide = 0.0;
                    g_hw.slide_target = 0.0;
                    g_hw.leave_tick = 0;
                    ensure_dock_timer();
                    render();
                    return 0;
                }
                switch (wh) {
                    case WH_MUSIC_MENU:
                        show_music_menu();
                        break;
                    case WH_MUSIC_PREV:
                        music_prev();
                        render();
                        break;
                    case WH_MUSIC_PLAY:
                        music_play_pause();
                        render();
                        break;
                    case WH_MUSIC_NEXT:
                        music_next();
                        render();
                        break;
                    case WH_MUSIC_LOOP:
                        g_music.play_mode = (g_music.play_mode + 1) % 3;
                        render();
                        break;
                    case WH_MUSIC_VISUAL: {
                        POINT cur;
                        GetCursorPos(&cur);
                        show_music_visual_menu(cur);
                        render();
                        break;
                    }
                    case WH_MUSIC_RESIZE:
                    case WH_HW_RESIZE: {
                        const bool is_music = (wh == WH_MUSIC_RESIZE);
                        g_widget_resize = is_music ? 1 : 2;
                        g_widget_resize_flags = g_widget_hit_flags;
                        g_widget_resize_start = pt;
                        g_widget_resize_moved = false;
                        if (is_music) {
                            g_widget_start_l = g_music.left;
                            g_widget_start_t = g_music.top;
                            g_widget_start_r = g_music.right;
                            g_widget_start_b = g_music.bottom;
                        } else {
                            g_widget_start_l = g_hw.left;
                            g_widget_start_t = g_hw.top;
                            g_widget_start_r = g_hw.right;
                            g_widget_start_b = g_hw.bottom;
                        }
                        SetCapture(hwnd);
                        break;
                    }
                    case WH_MUSIC_TITLE:
                        g_widget_drag = 1;
                        g_widget_drag_moved = false;
                        g_widget_drag_start_l = g_music.left;
                        g_widget_drag_start_t = g_music.top;
                        g_widget_start_l = g_music.left;
                        g_widget_start_t = g_music.top;
                        g_widget_start_r = g_music.right;
                        g_widget_start_b = g_music.bottom;
                        g_widget_off.x = pt.x - g_music.left;
                        g_widget_off.y = pt.y - g_music.top;
                        SetCapture(hwnd);
                        break;
                    case WH_HW_CLOSE:
                        close_hw_widget();
                        break;
                    case WH_HW_TITLE:
                        g_widget_drag = 2;
                        g_widget_drag_moved = false;
                        g_widget_drag_start_l = g_hw.left;
                        g_widget_drag_start_t = g_hw.top;
                        g_widget_start_l = g_hw.left;
                        g_widget_start_t = g_hw.top;
                        g_widget_start_r = g_hw.right;
                        g_widget_start_b = g_hw.bottom;
                        g_widget_off.x = pt.x - g_hw.left;
                        g_widget_off.y = pt.y - g_hw.top;
                        SetCapture(hwnd);
                        break;
                    default:
                        break;
                }
                return 0;
            }
            int idx = -1, flags = 0;
            int zone = classify(pt.x, pt.y, &idx, &flags);
            if (zone == ZONE_COLLAPSE) {
                if (g_event_cb && idx >= 0) g_event_cb(3, idx, 0, 0, 0, 0);
                return 0;
            }
            if (zone == ZONE_MENU) {
                if (idx >= 0) {
                    int item = item_at(idx, pt.x, pt.y);
                    POINT cur;
                    GetCursorPos(&cur);
                    show_grid_menu(idx, item, cur);
                }
                return 0;
            }
            if (zone == ZONE_DRAG || zone == ZONE_RESIZE) {
                g_drag_idx = idx;
                g_drag_mode = zone;
                g_resize_flags = flags;
                g_drag_start = pt;
                g_drag_moved = false;
                /* Grabbing a collapsed docked grid expands it immediately. */
                if (g_grids[static_cast<size_t>(idx)].slide != 0.0) {
                    g_grids[static_cast<size_t>(idx)].slide = 0.0;
                    g_grids[static_cast<size_t>(idx)].slide_target = 0.0;
                    g_grids[static_cast<size_t>(idx)].leave_tick = 0;
                    render();
                }
                g_drag_start_rect = g_grids[static_cast<size_t>(idx)];
                SetCapture(hwnd);
            } else if (zone == ZONE_INTERIOR && idx >= 0) {
                /* Drag an item: reorder inside the grid, move to another grid,
                 * or drop outside every grid to move it back to the desktop. */
                const int item = item_at(idx, pt.x, pt.y);
                if (item >= 0) {
                    g_item_drag_grid = idx;
                    g_item_drag_item = item;
                    g_item_drag_start = pt;
                    g_item_drag_cur = pt;
                    g_item_drag_active = false;
                    g_item_drop_grid = idx;
                    g_item_drop_index = item;
                    SetCapture(hwnd);
                }
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (g_item_drag_grid >= 0) {
                if (GetCapture() == hwnd) ReleaseCapture();
                g_item_drag_grid = -1;
                g_item_drag_item = -1;
                g_item_drag_active = false;
                g_item_drop_grid = -1;
            }
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (widget_hit(pt.x, pt.y) != WH_NONE) return 0;
            int idx = -1, flags = 0;
            int zone = classify(pt.x, pt.y, &idx, &flags);
            if (zone == ZONE_INTERIOR) {
                int ii = item_at(idx, pt.x, pt.y);
                if (ii >= 0 && idx >= 0 && idx < static_cast<int>(g_grids.size())) {
                    const GridRect& g = g_grids[static_cast<size_t>(idx)];
                    if (ii < static_cast<int>(g.items.size())) {
                        launch_path(g.items[static_cast<size_t>(ii)].path);
                    }
                }
            } else if (zone == ZONE_DRAG && idx >= 0 &&
                       idx < static_cast<int>(g_grids.size())) {
                int l, t, r, b;
                display_rect(g_grids[static_cast<size_t>(idx)], &l, &t, &r, &b);
                if (pt.y >= t && pt.y < t + g_title_h && pt.x >= l + g_title_btn_w &&
                    pt.x < r - g_title_btn_w) {
                    begin_inline_rename(idx);
                }
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (g_item_drag_grid >= 0) {
                POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                g_item_drag_cur = pt;
                if (!g_item_drag_active) {
                    const int dx = pt.x - g_item_drag_start.x;
                    const int dy = pt.y - g_item_drag_start.y;
                    if (std::abs(dx) < g_move_slop && std::abs(dy) < g_move_slop) return 0;
                    g_item_drag_active = true;
                }
                int target = -1;
                for (int ti = static_cast<int>(g_grids.size()) - 1; ti >= 0; --ti) {
                    const GridRect& tg = g_grids[static_cast<size_t>(ti)];
                    if (tg.collapsed || tg.slide > 0.05) continue;
                    int tl, tt, tr, tb;
                    display_rect(tg, &tl, &tt, &tr, &tb);
                    if (pt.x >= tl && pt.x < tr && pt.y >= tt && pt.y < tb) {
                        target = ti;
                        break;
                    }
                }
                g_item_drop_grid = target;
                if (target >= 0) g_item_drop_index = item_drop_index(target, pt.x, pt.y);
                render();
                return 0;
            }
            if (g_widget_resize != 0) {
                POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                const int dx = static_cast<int>(pt.x - g_widget_resize_start.x);
                const int dy = static_cast<int>(pt.y - g_widget_resize_start.y);
                if (!g_widget_resize_moved) {
                    if (std::abs(dx) < g_move_slop && std::abs(dy) < g_move_slop) return 0;
                    g_widget_resize_moved = true;
                }
                const bool is_music = g_widget_resize == 1;
                const int min_w = is_music ? wsc(250) : wsc(210);
                const int min_h = is_music ? wsc(158) : wsc(190);
                const int sl = g_widget_start_l;
                const int st = g_widget_start_t;
                const int sr = g_widget_start_r;
                const int sb = g_widget_start_b;

                std::vector<ydalign::Rect> targets;
                collect_widget_align_targets(g_widget_resize, targets);
                const MonRect mon = monitor_for_bounds(sl, st, sr, sb);
                targets.push_back({mon.l, mon.t, mon.r, mon.b});
                std::vector<int> xs, ys;
                collect_align_lines(targets, xs, ys);

                int guide_x = INT_MIN;
                int guide_y = INT_MIN;
                int nl = sl, nr = sr, nt = st, nb = sb;
                if (g_widget_resize_flags & 1) {
                    nl = snap_to_lines(sl + dx, xs, g_align_snap, &guide_x);
                }
                if (g_widget_resize_flags & 2) {
                    nr = snap_to_lines(sr + dx, xs, g_align_snap, &guide_x);
                }
                if (g_widget_resize_flags & 4) {
                    nt = snap_to_lines(st + dy, ys, g_align_snap, &guide_y);
                }
                if (g_widget_resize_flags & 8) {
                    nb = snap_to_lines(sb + dy, ys, g_align_snap, &guide_y);
                }

                GridRect probe = {};
                probe.left = std::min(nl, sr - min_w);
                probe.right = std::max(probe.left + min_w, nr);
                probe.top = std::min(nt, sb - min_h);
                probe.bottom = std::max(probe.top + min_h, nb);
                int max_w = g_width;
                int max_h = g_height;
                resize_limits(probe, &max_w, &max_h);
                max_w = std::max(max_w, min_w);
                max_h = std::max(max_h, min_h);

                if (g_widget_resize_flags & 1) {
                    int lo = std::max(0, nr - max_w);
                    int hi = nr - min_w;
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nl, lo, hi);
                    if (v != nl) guide_x = INT_MIN;
                    nl = v;
                }
                if (g_widget_resize_flags & 2) {
                    int lo = nl + min_w;
                    int hi = std::min(g_width, nl + max_w);
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nr, lo, hi);
                    if (v != nr) guide_x = INT_MIN;
                    nr = v;
                }
                if (g_widget_resize_flags & 4) {
                    int lo = std::max(0, nb - max_h);
                    int hi = nb - min_h;
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nt, lo, hi);
                    if (v != nt) guide_y = INT_MIN;
                    nt = v;
                }
                if (g_widget_resize_flags & 8) {
                    int lo = nt + min_h;
                    int hi = std::min(g_height, nt + max_h);
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nb, lo, hi);
                    if (v != nb) guide_y = INT_MIN;
                    nb = v;
                }
                if (is_music) {
                    g_music.left = nl;
                    g_music.top = nt;
                    g_music.right = nr;
                    g_music.bottom = nb;
                } else {
                    g_hw.left = nl;
                    g_hw.top = nt;
                    g_hw.right = nr;
                    g_hw.bottom = nb;
                }
                g_guide_v = guide_x;
                g_guide_h = guide_y;
                render();
                return 0;
            }
            if (g_widget_drag != 0) {
                POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                const bool is_music = g_widget_drag == 1;
                const int w = g_widget_start_r - g_widget_start_l;
                const int h = g_widget_start_b - g_widget_start_t;
                int nl = std::clamp(static_cast<int>(pt.x - g_widget_off.x), 0,
                                    std::max(0, g_width - w));
                int nt = std::clamp(static_cast<int>(pt.y - g_widget_off.y), 0,
                                    std::max(0, g_height - h));

                std::vector<ydalign::Rect> targets;
                collect_widget_align_targets(g_widget_drag, targets);
                const MonRect mon = monitor_for_bounds(g_widget_start_l, g_widget_start_t,
                                                       g_widget_start_r, g_widget_start_b);
                targets.push_back({mon.l, mon.t, mon.r, mon.b});
                ydalign::Rect moving = {nl, nt, nl + w, nt + h};
                ydalign::Result ar = ydalign::compute(
                    moving, targets.data(), static_cast<int>(targets.size()), g_align_snap);
                if (ar.dx != 0 || ar.dy != 0) {
                    nl = std::clamp(nl + ar.dx, 0, std::max(0, g_width - w));
                    nt = std::clamp(nt + ar.dy, 0, std::max(0, g_height - h));
                }
                g_guide_v = ar.guide_v;
                g_guide_h = ar.guide_h;
                if (is_music) {
                    g_music.left = nl;
                    g_music.top = nt;
                    g_music.right = nl + w;
                    g_music.bottom = nt + h;
                    if (g_music.left != g_widget_drag_start_l ||
                        g_music.top != g_widget_drag_start_t) {
                        g_widget_drag_moved = true;
                    }
                } else {
                    g_hw.left = nl;
                    g_hw.top = nt;
                    g_hw.right = nl + w;
                    g_hw.bottom = nt + h;
                    if (g_hw.left != g_widget_drag_start_l ||
                        g_hw.top != g_widget_drag_start_t) {
                        g_widget_drag_moved = true;
                    }
                }
                render();
                return 0;
            }
            if (g_drag_idx < 0) {
                POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                const WidgetHit wh = widget_hit(pt.x, pt.y);
                int hv = -1;
                if (wh == WH_MUSIC_PLAY) {
                    hv = 2;
                } else if (wh == WH_MUSIC_NEXT) {
                    hv = 3;
                } else if (wh == WH_MUSIC_LOOP) {
                    hv = 4;
                } else if (wh == WH_MUSIC_MENU) {
                    hv = 5;
                } else if (wh == WH_MUSIC_PREV) {
                    hv = 6;
                } else if (wh == WH_MUSIC_VISUAL) {
                    hv = 7;
                }
                if (hv != g_music.hover) {
                    g_music.hover = hv;
                    render();
                }
                int gi = wh != WH_NONE ? -1 : grid_index_at(pt.x, pt.y);
                int ii = wh != WH_NONE ? -1 : item_at(gi, pt.x, pt.y);
                if (gi != g_hover_grid || ii != g_hover_item) {
                    g_hover_grid = gi;
                    g_hover_item = ii;
                    render();
                }
                TRACKMOUSEEVENT tme = {};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                return 0;
            }
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            const int dx = pt.x - g_drag_start.x;
            const int dy = pt.y - g_drag_start.y;
            if (!g_drag_moved) {
                if (std::abs(dx) < g_move_slop && std::abs(dy) < g_move_slop) return 0;
                g_drag_moved = true;
            }
            GridRect& g = g_grids[static_cast<size_t>(g_drag_idx)];
            if (g_drag_mode == ZONE_DRAG) {
                const int w = g_drag_start_rect.right - g_drag_start_rect.left;
                const int h = g_drag_start_rect.bottom - g_drag_start_rect.top;
                const int max_x = std::max(0, g_width - w);
                const int max_y = std::max(0, g_height - h);
                int nl = std::clamp(g_drag_start_rect.left + dx, 0, max_x);
                int nt = std::clamp(g_drag_start_rect.top + dy, 0, max_y);

                /* Alignment snap against other grids, notes and monitor bounds. */
                std::vector<ydalign::Rect> targets;
                targets.reserve(g_grids.size() + g_note_rects.size() + 1);
                for (int ti = 0; ti < static_cast<int>(g_grids.size()); ++ti) {
                    if (ti == g_drag_idx) continue;
                    int tl, tt, tr, tb;
                    display_rect(g_grids[static_cast<size_t>(ti)], &tl, &tt, &tr, &tb);
                    targets.push_back({tl, tt, tr, tb});
                }
                for (const auto& nr : g_note_rects) targets.push_back(nr);
                const MonRect mon = monitor_for_rect(g);
                targets.push_back({mon.l, mon.t, mon.r, mon.b});
                ydalign::Rect moving = {nl, nt, nl + w, nt + h};
                ydalign::Result ar = ydalign::compute(
                    moving, targets.data(), static_cast<int>(targets.size()), g_align_snap);
                if (ar.dx != 0 || ar.dy != 0) {
                    nl = std::clamp(nl + ar.dx, 0, max_x);
                    nt = std::clamp(nt + ar.dy, 0, max_y);
                }
                g_guide_v = ar.guide_v;
                g_guide_h = ar.guide_h;
                g.left = nl;
                g.top = nt;
                g.right = nl + w;
                g.bottom = nt + h;
            } else {
                g_guide_v = INT_MIN;
                g_guide_h = INT_MIN;
                g.left = g_drag_start_rect.left;
                g.top = g_drag_start_rect.top;
                g.right = g_drag_start_rect.right;
                g.bottom = g_drag_start_rect.bottom;

                /* Resize snapping targets: other grids, notes and monitor bounds. */
                std::vector<ydalign::Rect> targets;
                targets.reserve(g_grids.size() + g_note_rects.size() + 1);
                for (int ti = 0; ti < static_cast<int>(g_grids.size()); ++ti) {
                    if (ti == g_drag_idx) continue;
                    int tl, tt, tr, tb;
                    display_rect(g_grids[static_cast<size_t>(ti)], &tl, &tt, &tr, &tb);
                    targets.push_back({tl, tt, tr, tb});
                }
                for (const auto& nr : g_note_rects) targets.push_back(nr);
                const MonRect mon = monitor_for_rect(g_drag_start_rect);
                targets.push_back({mon.l, mon.t, mon.r, mon.b});
                std::vector<int> xs, ys;
                collect_align_lines(targets, xs, ys);

                int guide_x = INT_MIN;
                int guide_y = INT_MIN;
                int nl = g_drag_start_rect.left;
                int nr = g_drag_start_rect.right;
                int nt = g_drag_start_rect.top;
                int nb = g_drag_start_rect.bottom;
                if (g_resize_flags & 1) {
                    nl = snap_to_lines(g_drag_start_rect.left + dx, xs, g_align_snap, &guide_x);
                }
                if (g_resize_flags & 2) {
                    nr = snap_to_lines(g_drag_start_rect.right + dx, xs, g_align_snap, &guide_x);
                }
                if (g_resize_flags & 4) {
                    nt = snap_to_lines(g_drag_start_rect.top + dy, ys, g_align_snap, &guide_y);
                }
                if (g_resize_flags & 8) {
                    nb = snap_to_lines(g_drag_start_rect.bottom + dy, ys, g_align_snap, &guide_y);
                }

                /* Size limits: at least one icon cell, at most half a monitor. */
                GridRect probe;
                probe.left = std::min(nl, g_drag_start_rect.right - g_min_w);
                probe.right = std::max(probe.left + g_min_w, nr);
                probe.top = std::min(nt, g_drag_start_rect.bottom - g_min_h);
                probe.bottom = std::max(probe.top + g_min_h, nb);
                int max_w = g_width;
                int max_h = g_height;
                resize_limits(probe, &max_w, &max_h);

                if (g_resize_flags & 1) {
                    int lo = std::max(0, nr - max_w);
                    int hi = nr - g_min_w;
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nl, lo, hi);
                    if (v != nl) guide_x = INT_MIN;
                    nl = v;
                }
                if (g_resize_flags & 2) {
                    int lo = nl + g_min_w;
                    int hi = std::min(g_width, nl + max_w);
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nr, lo, hi);
                    if (v != nr) guide_x = INT_MIN;
                    nr = v;
                }
                if (g_resize_flags & 4) {
                    int lo = std::max(0, nb - max_h);
                    int hi = nb - g_min_h;
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nt, lo, hi);
                    if (v != nt) guide_y = INT_MIN;
                    nt = v;
                }
                if (g_resize_flags & 8) {
                    int lo = nt + g_min_h;
                    int hi = std::min(g_height, nt + max_h);
                    if (hi < lo) hi = lo;
                    const int v = std::clamp(nb, lo, hi);
                    if (v != nb) guide_y = INT_MIN;
                    nb = v;
                }
                g.left = nl;
                g.top = nt;
                g.right = nr;
                g.bottom = nb;
                g_guide_v = guide_x;
                g_guide_h = guide_y;
            }
            render();
            return 0;
        }
        case WM_MOUSELEAVE: {
            bool changed = false;
            if (g_hover_grid != -1 || g_hover_item != -1) {
                g_hover_grid = -1;
                g_hover_item = -1;
                changed = true;
            }
            if (g_music.hover != -1) {
                g_music.hover = -1;
                changed = true;
            }
            if (changed) render();
            return 0;
        }
        case WM_LBUTTONUP: {
            if (g_item_drag_grid >= 0) {
                if (GetCapture() == hwnd) ReleaseCapture();
                const int src_grid = g_item_drag_grid;
                const int src_item = g_item_drag_item;
                const bool active = g_item_drag_active;
                const int dst_grid = g_item_drop_grid;
                const int dst_index = g_item_drop_index;
                g_item_drag_grid = -1;
                g_item_drag_item = -1;
                g_item_drag_active = false;
                g_item_drop_grid = -1;
                g_item_drop_index = 0;
                render();
                if (!active || !g_event_cb) return 0;
                if (src_grid < 0 || src_grid >= static_cast<int>(g_grids.size())) return 0;
                if (src_item < 0 || src_item >= static_cast<int>(g_grids[src_grid].items.size()))
                    return 0;
                if (dst_grid < 0) {
                    /* Dropped outside every grid: move the file back to desktop. */
                    g_event_cb(10, src_grid, src_item, 0, 0, 0);
                } else {
                    /* Same slot = no change. */
                    if (dst_grid == src_grid &&
                        (dst_index == src_item || dst_index == src_item + 1)) {
                        return 0;
                    }
                    g_event_cb(19, src_grid, src_item, dst_grid, dst_index, 0);
                }
                return 0;
            }
            if (g_widget_resize != 0) {
                const int which = g_widget_resize;
                g_widget_resize = 0;
                ReleaseCapture();
                g_guide_v = INT_MIN;
                g_guide_h = INT_MIN;
                if (g_widget_resize_moved) {
                    if (which == 1 && g_music.open) {
                        const int dock = apply_edge_dock_snap(&g_music.left, &g_music.top,
                                                              &g_music.right, &g_music.bottom);
                        g_music.dock = dock;
                        g_music.leave_tick = 0;
                        g_music.slide = 0.0;
                        g_music.slide_target = dock != 0 ? 1.0 : 0.0;
                    } else if (which == 2 && g_hw.open) {
                        const int dock = apply_edge_dock_snap(&g_hw.left, &g_hw.top, &g_hw.right,
                                                              &g_hw.bottom);
                        g_hw.dock = dock;
                        g_hw.leave_tick = 0;
                        g_hw.slide = 0.0;
                        g_hw.slide_target = dock != 0 ? 1.0 : 0.0;
                    }
                    ensure_dock_timer();
                }
                g_widget_resize_moved = false;
                render();
                return 0;
            }
            if (g_widget_drag != 0) {
                const int which = g_widget_drag;
                g_widget_drag = 0;
                ReleaseCapture();
                g_guide_v = INT_MIN;
                g_guide_h = INT_MIN;
                if (g_widget_drag_moved) {
                    if (which == 1 && g_music.open) {
                        const int dock = apply_edge_dock_snap(&g_music.left, &g_music.top,
                                                              &g_music.right, &g_music.bottom);
                        g_music.dock = dock;
                        g_music.leave_tick = 0;
                        g_music.slide = 0.0;
                        g_music.slide_target = dock != 0 ? 1.0 : 0.0;
                    } else if (which == 2 && g_hw.open) {
                        const int dock = apply_edge_dock_snap(&g_hw.left, &g_hw.top, &g_hw.right,
                                                              &g_hw.bottom);
                        g_hw.dock = dock;
                        g_hw.leave_tick = 0;
                        g_hw.slide = 0.0;
                        g_hw.slide_target = dock != 0 ? 1.0 : 0.0;
                    }
                    ensure_dock_timer();
                }
                g_widget_drag_moved = false;
                render();
                return 0;
            }
            if (g_drag_idx < 0) break;
            ReleaseCapture();
            g_guide_v = INT_MIN;
            g_guide_h = INT_MIN;
            const int idx = g_drag_idx;
            g_drag_idx = -1;
            if (idx < 0 || idx >= static_cast<int>(g_grids.size())) return 0;
            if (!g_drag_moved) {
                render();
                return 0;
            }
            GridRect& g = g_grids[static_cast<size_t>(idx)];
            const int dock = apply_dock_snap(g);
            g.dock = dock;
            g.leave_tick = 0;
            if (dock != 0) {
                g.slide = 0.0;
                g.slide_target = 1.0;
            } else {
                g.slide = 0.0;
                g.slide_target = 0.0;
            }
            const int base_left = g.left;
            const int base_top = g.top;
            const int base_right = g.right;
            const int base_bottom = g.bottom;
            ensure_dock_timer();
            render();
            if (g_event_cb) {
                g_event_cb(1, idx, base_left + g_origin_x, base_top + g_origin_y,
                           base_right + g_origin_x, base_bottom + g_origin_y);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            if (g_rename_edit) finish_inline_rename(true);
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            if (widget_hit(pt.x, pt.y) != WH_NONE) return 0;
            int idx = -1, flags = 0;
            int zone = classify(pt.x, pt.y, &idx, &flags);
            if (zone != ZONE_NONE && idx >= 0) {
                int item = item_at(idx, pt.x, pt.y);
                POINT cursor;
                GetCursorPos(&cursor);
                if (item >= 0 && show_item_shell_menu(idx, item, cursor)) return 0;
                show_grid_menu(idx, item, cursor);
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wparam);
            POINT pt = {0, 0};
            DragQueryPoint(drop, &pt);
            if (widget_hit(pt.x, pt.y) != WH_NONE) {
                DragFinish(drop);
                return 0;
            }
            int idx = grid_index_at(pt.x, pt.y);
            if (idx >= 0 && idx < static_cast<int>(g_grids.size()) &&
                g_grids[static_cast<size_t>(idx)].slide <= 0.05 &&
                !g_grids[static_cast<size_t>(idx)].collapsed && g_drop_cb) {
                const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < n; ++i) {
                    wchar_t path[2048] = {0};
                    const UINT len = DragQueryFileW(drop, i, path,
                                                    static_cast<UINT>(sizeof(path) / sizeof(path[0])));
                    if (len == 0) continue;
                    std::string utf8 = wide_to_utf8(path);
                    if (!utf8.empty()) g_drop_cb(idx, utf8.c_str());
                }
            }
            DragFinish(drop);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, YD_TIMER_DOCK);
            KillTimer(hwnd, YD_TIMER_STATUS);
            KillTimer(hwnd, YD_TIMER_MUSIC);
            if (g_music.mci_open) music_close_track();
            if (g_grid_hwnd == hwnd) g_grid_hwnd = nullptr;
            return 0;
        case WM_DISPLAYCHANGE:
            handle_display_change();
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace

void yd_grid_snap_set_note_rects(const int* flat_screen_rects, int count) {
    g_note_rects.clear();
    if (!flat_screen_rects || count <= 0) return;
    g_note_rects.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        ydalign::Rect r;
        r.left = flat_screen_rects[i * 4 + 0] - g_origin_x;
        r.top = flat_screen_rects[i * 4 + 1] - g_origin_y;
        r.right = flat_screen_rects[i * 4 + 2] - g_origin_x;
        r.bottom = flat_screen_rects[i * 4 + 3] - g_origin_y;
        g_note_rects.push_back(r);
    }
}

int yd_grid_snap_get_grid_rects(int* flat_screen_rects, int capacity) {
    if (!flat_screen_rects || capacity <= 0) return 0;
    int n = 0;
    for (const auto& g : g_grids) {
        if (n >= capacity) break;
        int l, t, r, b;
        display_rect(g, &l, &t, &r, &b);
        flat_screen_rects[n * 4 + 0] = l + g_origin_x;
        flat_screen_rects[n * 4 + 1] = t + g_origin_y;
        flat_screen_rects[n * 4 + 2] = r + g_origin_x;
        flat_screen_rects[n * 4 + 3] = b + g_origin_y;
        ++n;
    }
    return n;
}

void yd_grid_snap_show_guides(int guide_v_screen, int guide_h_screen) {
    const int gv = (guide_v_screen == INT_MIN) ? INT_MIN : guide_v_screen - g_origin_x;
    const int gh = (guide_h_screen == INT_MIN) ? INT_MIN : guide_h_screen - g_origin_y;
    if (gv == g_guide_v && gh == g_guide_h) return;
    g_guide_v = gv;
    g_guide_h = gh;
    if (g_grid_hwnd) render();
}

extern "C" {

int yd_grid_window_create(void) {
    if (g_grid_hwnd) return 1;

    /* Shell context menus need COM (STA) on this UI thread. */
    HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(com_hr)) g_com_inited = true;

    g_instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc = {};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = grid_wnd_proc;
    wc.hInstance = g_instance;
    wc.lpszClassName = L"YuDesktopGridOverlay";
    RegisterClassW(&wc);

    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    g_origin_x = x;
    g_origin_y = y;
    g_width = w;
    g_height = h;

    /* Persistent canvas for UpdateLayeredWindow */
    HDC screen = GetDC(nullptr);
    if (screen) {
        int dpi = GetDeviceCaps(screen, LOGPIXELSX);
        double s = dpi > 0 ? dpi / 96.0 : 1.0;
        auto sc = [s](int v) { return static_cast<int>(v * s + 0.5); };
        g_ui_scale = s;
        g_title_h = sc(26);
        g_edge = sc(6);
        g_font_h = -sc(14);
        g_item_font_h = -sc(12);
        g_pad_x = sc(8);
        g_pad_y = sc(5);
        g_radius = s * 14.0;
        g_handle_w = sc(10);
        g_handle_h = sc(10);
        g_dock_snap = sc(14);
        g_move_slop = sc(3);
        g_handle_grip = sc(4);
        g_handle_grip_len = sc(26);
        g_icon_px = sc(40);
        g_item_cell_w = sc(82);
        g_item_cell_h = sc(72);
        g_item_gap = sc(4);
        g_label_h = sc(17);
        g_corner_pad = sc(6);
        g_list_row_h = sc(34);
        g_list_icon_px = sc(22);
        g_title_btn_w = sc(26);
        g_collapsed_w = sc(128);
        g_music_w = sc(330);
        g_music_h = sc(160);
        g_hw_w = sc(272);
        g_hw_h = sc(196);
        g_stat_font_h = -sc(22);
        g_stat_text_h = sc(26);
        g_mini_line_h = sc(17);
        g_mini_line_gap = sc(2);
        g_align_snap = sc(8);
        /* Min size shows one full icon cell; max is half a monitor. */
        g_min_w = g_item_cell_w + 2 * g_corner_pad;
        g_min_h = g_title_h + g_item_gap + g_item_cell_h + g_corner_pad;
    }
    if (screen) ReleaseDC(nullptr, screen);
    g_title_font = CreateFontW(g_font_h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    g_item_font = CreateFontW(g_item_font_h, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    g_symbol_font = CreateFontW(g_font_h - 1, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI Symbol");
    g_stat_font = CreateFontW(g_stat_font_h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    g_cpu_name = read_cpu_name();

    if (!create_canvas(w, h)) return 0;

    /* No WS_EX_TRANSPARENT: WM_NCHITTEST makes grid areas interactive
     * (items clickable, files droppable) and passes the rest through. */
    DWORD ex_style = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

    g_grid_hwnd = CreateWindowExW(ex_style, L"YuDesktopGridOverlay", L"YuDesktop Grid", WS_POPUP, x,
                                  y, w, h, nullptr, nullptr, g_instance, nullptr);
    if (!g_grid_hwnd) return 0;
    DragAcceptFiles(g_grid_hwnd, TRUE);
    g_wheel_hook = SetWindowsHookExW(WH_MOUSE_LL, wheel_hook_proc, g_instance, 0);

    /* Stay at the desktop layer: owned by Progman, pushed to bottom of the
     * top-level z-order so normal app windows cover the overlay. */
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (progman) {
        SetWindowLongPtrW(g_grid_hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(progman));
    }
    ShowWindow(g_grid_hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(g_grid_hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    render();
    return 1;
}

void yd_grid_window_destroy(void) {
    if (g_rename_edit) {
        RemoveWindowSubclass(g_rename_edit, rename_edit_subclass, 1);
        DestroyWindow(g_rename_edit);
        g_rename_edit = nullptr;
        g_editing_index = -1;
    }
    if (g_wheel_hook) {
        UnhookWindowsHookEx(g_wheel_hook);
        g_wheel_hook = nullptr;
    }
    g_item_drag_grid = -1;
    g_item_drag_item = -1;
    g_item_drag_active = false;
    g_item_drop_grid = -1;
    if (g_grid_hwnd) {
        DestroyWindow(g_grid_hwnd);
        g_grid_hwnd = nullptr;
    }
    destroy_canvas();
    if (g_title_font) {
        DeleteObject(g_title_font);
        g_title_font = nullptr;
    }
    if (g_item_font) {
        DeleteObject(g_item_font);
        g_item_font = nullptr;
    }
    if (g_symbol_font) {
        DeleteObject(g_symbol_font);
        g_symbol_font = nullptr;
    }
    if (g_stat_font) {
        DeleteObject(g_stat_font);
        g_stat_font = nullptr;
    }
    g_icons.clear();
    g_grids.clear();
    if (g_music.mci_open) music_close_track();
    g_music.open = false;
    g_hw.open = false;
    g_widget_drag = 0;
    g_shell_cm2 = nullptr;
    g_shell_cm3 = nullptr;
    if (g_com_inited) {
        CoUninitialize();
        g_com_inited = false;
    }
}

int yd_grid_window_set_rects(const YD_GRID_RECT* rects, int count) {
    std::vector<GridRect> old = std::move(g_grids);
    g_grids.clear();
    g_hover_grid = -1;
    g_hover_item = -1;
    g_guide_v = INT_MIN;
    g_guide_h = INT_MIN;
    if (rects && count > 0) {
        for (int i = 0; i < count; ++i) {
            GridRect g = {};
            /* Convert virtual-screen rect to overlay client coords */
            g.left = rects[i].left - g_origin_x;
            g.top = rects[i].top - g_origin_y;
            g.right = rects[i].right - g_origin_x;
            g.bottom = rects[i].bottom - g_origin_y;
            g.collapsed = rects[i].collapsed != 0;
            g.list_view = rects[i].view == 1;
            std::strncpy(g.title, rects[i].title, sizeof(g.title) - 1);

            /* Carry over docking state for the same grid title as long as the
             * grid is still anchored to that monitor edge. */
            const GridRect* prev = nullptr;
            for (const auto& o : old) {
                if (std::strcmp(o.title, g.title) == 0) {
                    prev = &o;
                    break;
                }
            }
            bool restored = false;
            if (prev && prev->dock != 0 && is_docked_at_edge(g, prev->dock)) {
                g.dock = prev->dock;
                g.slide = prev->slide;
                g.slide_target = prev->slide_target;
                g.leave_tick = prev->leave_tick;
                restored = true;
            }
            if (prev && prev->list_view == g.list_view) {
                g.list_scroll = prev->list_scroll;
            }
            if (g.collapsed) {
                g.slide = 0.0;
                g.slide_target = 0.0;
                if (!restored) g.dock = 0;
            } else if (!restored) {
                /* A rect that already sits flush against a monitor edge (e.g.
                 * restored after restart) is treated as docked + collapsed. */
                const int dock = detect_edge_dock(g);
                if (dock != 0) {
                    g.dock = dock;
                    g.slide = 1.0;
                    g.slide_target = 1.0;
                }
            }
            g_grids.push_back(std::move(g));
        }
    }
    ensure_dock_timer();
    ensure_status_timer();
    if (g_grid_hwnd) render();
    return 1;
}

int yd_grid_window_set_items(const YD_GRID_ITEM_REF* items, int count) {
    for (auto& g : g_grids) g.items.clear();
    if (items && count > 0) {
        for (int i = 0; i < count; ++i) {
            const int gi = items[i].grid_index;
            if (gi < 0 || gi >= static_cast<int>(g_grids.size())) continue;
            GridItem it;
            it.name = items[i].name ? items[i].name : "";
            it.path = items[i].path ? items[i].path : "";
            if (it.path.empty()) continue;
            g_grids[static_cast<size_t>(gi)].items.push_back(std::move(it));
        }
    }
    for (auto& g : g_grids) {
        if (!g.list_view) continue;
        int l, t, r, b;
        display_rect(g, &l, &t, &r, &b);
        ListLayout lay = list_layout(l, t, r, b, static_cast<int>(g.items.size()));
        g.list_scroll = std::clamp(g.list_scroll, 0, lay.max_scroll);
    }
    g_hover_grid = -1;
    g_hover_item = -1;
    if (g_grid_hwnd) render();
    return 1;
}

int yd_grid_window_set_theme(const YD_GRID_THEME* theme) {
    if (!theme) return 0;
    g_theme = *theme;
    if (g_grid_hwnd) render();
    return 1;
}

int yd_grid_window_set_appearance(int theme_index, int opacity) {
    g_theme_index = std::clamp(theme_index, 0, 5);
    g_opacity = std::clamp(opacity, 0, 100);
    return 1;
}

int yd_grid_window_set_visible(int visible) {
    if (!g_grid_hwnd) return 0;
    ShowWindow(g_grid_hwnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (visible) {
        SetWindowPos(g_grid_hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        render();
        ensure_dock_timer();
        ensure_status_timer();
        ensure_music_timer();
    } else {
        KillTimer(g_grid_hwnd, YD_TIMER_DOCK);
        KillTimer(g_grid_hwnd, YD_TIMER_STATUS);
        KillTimer(g_grid_hwnd, YD_TIMER_MUSIC);
    }
    return 1;
}

int yd_grid_window_set_music_dir(const char* path) {
    if (g_music.mci_open) music_close_track();
    g_music.dir = path ? path : "";
    g_music.index = -1;
    music_scan();
    if (g_grid_hwnd) render();
    return 1;
}

int yd_grid_window_set_language(int lang) {
    const int next = lang == 1 ? 1 : 0;
    if (next != g_lang) {
        g_lang = next;
        if (g_grid_hwnd) render();
    }
    return 1;
}

int yd_grid_window_set_callback(YD_GRID_CALLBACK callback) {
    g_event_cb = callback;
    return 1;
}

int yd_grid_window_set_drop_callback(YD_GRID_DROP_CALLBACK callback) {
    g_drop_cb = callback;
    return 1;
}

int yd_grid_window_set_rename_callback(YD_GRID_RENAME_CALLBACK callback) {
    g_rename_cb = callback;
    return 1;
}

int yd_grid_window_set_music_dir_callback(YD_GRID_MUSIC_DIR_CALLBACK callback) {
    g_music_dir_cb = callback;
    return 1;
}

namespace {
BOOL CALLBACK primary_monitor_proc(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi) && (mi.dwFlags & MONITORINFOF_PRIMARY)) {
        *reinterpret_cast<RECT*>(lp) = mi.rcMonitor;
        return FALSE;
    }
    return TRUE;
}
}  // namespace

int yd_primary_screen_rect(int* out_x, int* out_y, int* out_w, int* out_h) {
    if (!out_x || !out_y || !out_w || !out_h) return 0;
    RECT rc = {0, 0, 0, 0};
    EnumDisplayMonitors(nullptr, nullptr, primary_monitor_proc, reinterpret_cast<LPARAM>(&rc));
    if (rc.right > rc.left && rc.bottom > rc.top) {
        *out_x = rc.left;
        *out_y = rc.top;
        *out_w = rc.right - rc.left;
        *out_h = rc.bottom - rc.top;
        return 1;
    }
    *out_x = 0;
    *out_y = 0;
    *out_w = GetSystemMetrics(SM_CXSCREEN);
    *out_h = GetSystemMetrics(SM_CYSCREEN);
    return 1;
}

}  // extern "C"
