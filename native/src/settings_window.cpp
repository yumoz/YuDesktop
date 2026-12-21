/*
 * YuDesktop settings window + system tray icon.
 * Plain Win32 controls (no WebView) so the portable exe stays tiny.
 *
 * Colorful left/right layout:
 *   left  : gradient sidebar with app icon, title + version, owner-drawn
 *           colored navigation (Settings / Language / Version info)
 *   right : colorful gradient canvas with a rounded card holding the
 *           selected section's controls (theme, custom opacity slider,
 *           autostart, music folder, language, version & build info)
 *
 * Minimizing or closing the window hides it to the notification area.
 */

#include "yudesktop_native.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace {

const wchar_t kClassName[] = L"YuDesktopSettings";
const wchar_t kSliderClass[] = L"YuDesktopSlider";
const UINT kTrayMsg = WM_APP + 21;
const UINT kTrayId = 1;

const int kClientW = 720;
const int kClientH = 480;
const int kSidebarW = 190;

enum ControlId {
    IDC_NAV_LIST = 101,
    IDC_COMBO_THEME = 102,
    IDC_COMBO_LANG = 103,
    IDC_SLIDER_OPACITY = 104,
    IDC_CHK_AUTOSTART = 105,
    IDC_BTN_BROWSE = 106,
    IDC_MUSIC_PATH = 107,
    IDC_BTN_HIDE = 201,
    IDC_BTN_QUIT = 202,
    IDC_STATUS = 301,
    IDC_LBL_SEC_SETTINGS = 401,
    IDC_LBL_THEME = 402,
    IDC_LBL_OPACITY = 403,
    IDC_LBL_SEC_LANG = 404,
    IDC_LBL_LANG = 405,
    IDC_LBL_SEC_VERSION = 406,
    IDC_LBL_MUSIC = 408,
    IDC_LBL_VER_CAP = 409,
    IDC_LBL_VERSION = 410,
    IDC_LBL_BUILD_CAP = 411,
    IDC_LBL_BUILD_INFO = 412,
};

/* Language index 0 = Simplified Chinese, 1 = English. */
struct UiStrings {
    const wchar_t* title;
    const wchar_t* nav_settings;
    const wchar_t* nav_lang;
    const wchar_t* nav_version;
    const wchar_t* sec_settings;
    const wchar_t* sec_lang;
    const wchar_t* sec_version;
    const wchar_t* lbl_theme;
    const wchar_t* lbl_opacity;
    const wchar_t* lbl_lang;
    const wchar_t* chk_autostart;
    const wchar_t* lbl_music;
    const wchar_t* music_none;
    const wchar_t* btn_browse;
    const wchar_t* lbl_version_cap;
    const wchar_t* lbl_build_cap;
    const wchar_t* btn_hide;
    const wchar_t* btn_quit;
    const wchar_t* tray_tip;
    const wchar_t* tray_open;
    const wchar_t* tray_toggle;
    const wchar_t* tray_quit;
};

const UiStrings kUi[2] = {
    {
        L"YuDesktop 设置",
        L"设置",
        L"语言",
        L"版本信息",
        L"设置",
        L"语言",
        L"版本信息",
        L"主题",
        L"格子透明度",
        L"界面语言",
        L"开机自启动（登录 Windows 后自动运行）",
        L"音乐目录",
        L"未设置（点击右侧选择目录）",
        L"选择目录",
        L"版本号",
        L"编译信息",
        L"隐藏到托盘",
        L"退出程序",
        L"YuDesktop 桌面格子",
        L"打开设置",
        L"显示 / 隐藏格子",
        L"退出",
    },
    {
        L"YuDesktop Settings",
        L"Settings",
        L"Language",
        L"Version info",
        L"Settings",
        L"Language",
        L"Version info",
        L"Theme",
        L"Grid opacity",
        L"UI language",
        L"Run at Windows startup",
        L"Music folder",
        L"Not set (choose a folder on the right)",
        L"Browse",
        L"Version",
        L"Build info",
        L"Hide to tray",
        L"Quit",
        L"YuDesktop Grids",
        L"Open settings",
        L"Show / Hide grids",
        L"Quit",
    },
};

/* Color palette for the personalized sidebar / right canvas. */
const COLORREF kSidebarTop = RGB(20, 40, 78);
const COLORREF kSidebarBottom = RGB(28, 86, 112);
const COLORREF kRightLeft = RGB(221, 237, 255);
const COLORREF kRightRight = RGB(243, 226, 255);
const COLORREF kCardBg = RGB(251, 252, 255);
const COLORREF kAccentColor[4] = {
    RGB(96, 165, 250), RGB(74, 222, 128), RGB(251, 191, 36), RGB(192, 132, 252)};
const COLORREF kTitleColor[4] = {
    RGB(37, 99, 235), RGB(22, 163, 74), RGB(217, 119, 6), RGB(124, 58, 237)};

HWND g_hwnd = nullptr;
HWND g_nav = nullptr;
HWND g_lbl_sec_settings = nullptr;
HWND g_lbl_theme = nullptr;
HWND g_combo_theme = nullptr;
HWND g_lbl_opacity = nullptr;
HWND g_slider_opacity = nullptr;
HWND g_opacity_val = nullptr;
HWND g_chk_autostart = nullptr;
HWND g_lbl_music = nullptr;
HWND g_music_path = nullptr;
HWND g_btn_browse = nullptr;
HWND g_lbl_sec_lang = nullptr;
HWND g_lbl_lang = nullptr;
HWND g_combo_lang = nullptr;
HWND g_lbl_sec_version = nullptr;
HWND g_lbl_ver_cap = nullptr;
HWND g_lbl_version = nullptr;
HWND g_lbl_build_cap = nullptr;
HWND g_lbl_build_info = nullptr;
HWND g_status = nullptr;
HWND g_btn_hide = nullptr;
HWND g_btn_quit = nullptr;
HFONT g_font = nullptr;
HFONT g_bold_font = nullptr;
HFONT g_title_font = nullptr;
HFONT g_big_font = nullptr;
HFONT g_small_font = nullptr;
HBRUSH g_card_brush = nullptr;
HINSTANCE g_inst = nullptr;
YD_SETTINGS_CALLBACK g_cb = nullptr;
bool g_updating = false;
bool g_tray_added = false;
bool g_slider_drag = false;
int g_lang = 0;
int g_section = 0;
int g_slider_value = 100;
float g_scale = 1.0f;
std::wstring g_version;
std::wstring g_build_info;
std::wstring g_changelog_text;
std::wstring g_music_dir;

const UiStrings& ui() {
    return kUi[g_lang == 1 ? 1 : 0];
}

int S(int v) {
    int r = static_cast<int>(v * g_scale + 0.5f);
    return r > 0 ? r : 1;
}

COLORREF mix_color(COLORREF a, COLORREF b, double t) {
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    auto ch = [t](int x, int y) {
        return static_cast<int>(x + (y - x) * t + 0.5);
    };
    return RGB(ch(GetRValue(a), GetRValue(b)), ch(GetGValue(a), GetGValue(b)),
               ch(GetBValue(a), GetBValue(b)));
}

COLORREF sidebar_bg_at(int y) {
    const int h = S(kClientH);
    const double t = h > 0 ? static_cast<double>(y) / h : 0.0;
    return mix_color(kSidebarTop, kSidebarBottom, t);
}

COLORREF right_bg_at(int x) {
    const int l = S(kSidebarW);
    const int r = S(kClientW);
    const double t = r > l ? static_cast<double>(x - l) / (r - l) : 0.0;
    return mix_color(kRightLeft, kRightRight, t);
}

std::wstring to_wide(const char* utf8) {
    if (!utf8 || !*utf8) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w.data(), n);
    return w;
}

std::string to_utf8(const wchar_t* w) {
    if (!w || !*w) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

void set_status_text(const std::wstring& text) {
    if (g_status) SetWindowTextW(g_status, text.c_str());
}

void fire_callback(int action, int index, const std::string& name) {
    if (g_cb) g_cb(action, index, name.empty() ? nullptr : name.c_str());
}

void set_font(HWND h, HFONT font) {
    if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
}

HWND make_control(int id, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w,
                  int h, HFONT font) {
    HWND child = CreateWindowExW(0, cls, text, style | WS_CHILD | WS_VISIBLE, x, y, w, h, g_hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_inst, nullptr);
    set_font(child, font ? font : g_font);
    return child;
}

HICON app_icon() {
    HINSTANCE inst = g_inst ? g_inst : GetModuleHandleW(nullptr);
    HICON icon = static_cast<HICON>(
        LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED));
    if (!icon) icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    return icon;
}

void show_if(HWND h, bool show) {
    if (h) ShowWindow(h, show ? SW_SHOW : SW_HIDE);
}

void update_opacity_label(int percent) {
    if (!g_opacity_val) return;
    wchar_t buf[32] = {0};
    swprintf_s(buf, L"%d%%", percent);
    SetWindowTextW(g_opacity_val, buf);
}

void update_music_path_text() {
    if (!g_music_path) return;
    const std::wstring text = g_music_dir.empty() ? ui().music_none : g_music_dir;
    SetWindowTextW(g_music_path, text.c_str());
}

/* ---- custom colorful opacity slider ---- */

void draw_slider(HDC dc, const RECT& rc, int pos) {
    RECT bg = rc;
    FillRect(dc, &bg, g_card_brush);

    const int radius = S(8);
    const int cy = (rc.top + rc.bottom) / 2;
    const int track_h = S(8);
    const int left = rc.left + radius;
    const int right = rc.right - radius;
    if (right - left < 8) return;
    const int top = cy - track_h / 2;
    const int bottom = top + track_h;

    /* Track */
    HBRUSH track_br = CreateSolidBrush(RGB(224, 232, 244));
    HPEN null_pen = static_cast<HPEN>(GetStockObject(NULL_PEN));
    HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, track_br));
    HPEN old_p = static_cast<HPEN>(SelectObject(dc, null_pen));
    RoundRect(dc, left, top, right + 1, bottom + 1, track_h, track_h);
    SelectObject(dc, old_p);
    SelectObject(dc, old_b);
    DeleteObject(track_br);

    /* Colored gradient fill clipped to a rounded region */
    const int usable = right - left;
    const int fill_w = usable * std::clamp(pos, 0, 100) / 100;
    if (fill_w > 1) {
        HRGN rgn = CreateRoundRectRgn(left, top, left + fill_w + 1, bottom + 1, track_h, track_h);
        if (rgn) {
            SelectClipRgn(dc, rgn);
            const int step = std::max(2, S(4));
            for (int x = left; x < left + fill_w; x += step) {
                const double t = usable > 0 ? static_cast<double>(x - left) / usable : 0.0;
                COLORREF c = mix_color(RGB(96, 165, 250), RGB(192, 132, 252),
                                       std::min(1.0, t / 0.65));
                if (t > 0.65) {
                    c = mix_color(RGB(192, 132, 252), RGB(244, 114, 182), (t - 0.65) / 0.35);
                }
                RECT band = {x, top, std::min(x + step, left + fill_w), bottom};
                HBRUSH b = CreateSolidBrush(c);
                FillRect(dc, &band, b);
                DeleteObject(b);
            }
            SelectClipRgn(dc, nullptr);
            DeleteObject(rgn);
        }
    }

    /* Thumb */
    const int cx = left + usable * std::clamp(pos, 0, 100) / 100;
    const int r = S(8);
    HBRUSH old_tb = static_cast<HBRUSH>(SelectObject(dc, GetStockObject(NULL_BRUSH)));
    HPEN old_tp = static_cast<HPEN>(SelectObject(dc, GetStockObject(NULL_PEN)));
    HBRUSH shadow = CreateSolidBrush(RGB(203, 213, 225));
    SelectObject(dc, shadow);
    Ellipse(dc, cx - r + 1, cy - r + 2, cx + r + 1, cy + r + 2);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, S(2)), RGB(124, 92, 246));
    SelectObject(dc, pen);
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    SelectObject(dc, white);
    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
    HBRUSH dot = CreateSolidBrush(RGB(139, 92, 246));
    SelectObject(dc, dot);
    SelectObject(dc, GetStockObject(NULL_PEN));
    const int ir = S(3);
    Ellipse(dc, cx - ir, cy - ir, cx + ir, cy + ir);
    SelectObject(dc, old_tp);
    SelectObject(dc, old_tb);
    DeleteObject(dot);
    DeleteObject(white);
    DeleteObject(pen);
    DeleteObject(shadow);
}

void slider_set_from_x(HWND hwnd, int x) {
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const int r = S(8);
    const int usable = std::max(1, static_cast<int>(rc.right - rc.left) - 2 * r);
    int pos = static_cast<int>(std::lround((x - r) * 100.0 / usable));
    pos = std::clamp(pos, 0, 100);
    if (pos == g_slider_value) return;
    g_slider_value = pos;
    InvalidateRect(hwnd, nullptr, FALSE);
    update_opacity_label(pos);
    if (!g_updating) fire_callback(12, pos, "");
}

LRESULT CALLBACK opacity_slider_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            draw_slider(dc, rc, g_slider_value);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            SetCapture(hwnd);
            g_slider_drag = true;
            slider_set_from_x(hwnd, GET_X_LPARAM(lparam));
            return 0;
        case WM_MOUSEMOVE:
            if (g_slider_drag) slider_set_from_x(hwnd, GET_X_LPARAM(lparam));
            return 0;
        case WM_LBUTTONUP:
            if (g_slider_drag) {
                slider_set_from_x(hwnd, GET_X_LPARAM(lparam));
                g_slider_drag = false;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            g_slider_drag = false;
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

void show_section() {
    const bool settings = g_section == 0;
    const bool lang = g_section == 1;
    const bool version = g_section == 2;
    show_if(g_lbl_sec_settings, settings);
    show_if(g_lbl_theme, settings);
    show_if(g_combo_theme, settings);
    show_if(g_lbl_opacity, settings);
    show_if(g_slider_opacity, settings);
    show_if(g_opacity_val, settings);
    show_if(g_chk_autostart, settings);
    show_if(g_lbl_music, settings);
    show_if(g_music_path, settings);
    show_if(g_btn_browse, settings);
    show_if(g_lbl_sec_lang, lang);
    show_if(g_lbl_lang, lang);
    show_if(g_combo_lang, lang);
    show_if(g_lbl_sec_version, version);
    show_if(g_lbl_ver_cap, version);
    show_if(g_lbl_version, version);
    show_if(g_lbl_build_cap, version);
    show_if(g_lbl_build_info, version);
}

void refresh_nav_items() {
    if (!g_nav) return;
    const UiStrings& u = ui();
    SendMessageW(g_nav, LB_RESETCONTENT, 0, 0);
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_settings));
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_lang));
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_version));
    SendMessageW(g_nav, LB_SETITEMHEIGHT, 0, static_cast<LPARAM>(S(48)));
    SendMessageW(g_nav, LB_SETCURSEL, static_cast<WPARAM>(g_section), 0);
}

void apply_ui_language() {
    const UiStrings& u = ui();
    if (g_hwnd) SetWindowTextW(g_hwnd, u.title);
    if (g_lbl_sec_settings) SetWindowTextW(g_lbl_sec_settings, u.sec_settings);
    if (g_lbl_theme) SetWindowTextW(g_lbl_theme, u.lbl_theme);
    if (g_lbl_opacity) SetWindowTextW(g_lbl_opacity, u.lbl_opacity);
    if (g_chk_autostart) SetWindowTextW(g_chk_autostart, u.chk_autostart);
    if (g_lbl_music) SetWindowTextW(g_lbl_music, u.lbl_music);
    if (g_btn_browse) SetWindowTextW(g_btn_browse, u.btn_browse);
    if (g_lbl_sec_lang) SetWindowTextW(g_lbl_sec_lang, u.sec_lang);
    if (g_lbl_lang) SetWindowTextW(g_lbl_lang, u.lbl_lang);
    if (g_lbl_sec_version) SetWindowTextW(g_lbl_sec_version, u.sec_version);
    if (g_lbl_ver_cap) SetWindowTextW(g_lbl_ver_cap, u.lbl_version_cap);
    if (g_lbl_build_cap) SetWindowTextW(g_lbl_build_cap, u.lbl_build_cap);
    if (g_btn_hide) SetWindowTextW(g_btn_hide, u.btn_hide);
    if (g_btn_quit) SetWindowTextW(g_btn_quit, u.btn_quit);
    if (g_combo_lang) {
        SendMessageW(g_combo_lang, CB_SETCURSEL, static_cast<WPARAM>(g_lang), 0);
    }
    update_music_path_text();
    refresh_nav_items();
    if (g_tray_added && g_hwnd) {
        NOTIFYICONDATAW nid = {};
        nid.cbSize = sizeof(nid);
        nid.hWnd = g_hwnd;
        nid.uID = kTrayId;
        nid.uFlags = NIF_TIP;
        wcscpy_s(nid.szTip, u.tray_tip);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, TRUE);
}

void show_tray_menu(HWND hwnd) {
    const UiStrings& u = ui();
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, u.tray_open);
    AppendMenuW(menu, MF_STRING, 2, u.tray_toggle);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3, u.tray_quit);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
        case 1:
            ShowWindow(hwnd, SW_SHOWNORMAL);
            SetForegroundWindow(hwnd);
            break;
        case 2:
            fire_callback(10, 0, "");
            break;
        case 3:
            fire_callback(11, 0, "");
            break;
        default:
            break;
    }
}

void tray_add(HWND hwnd) {
    if (g_tray_added) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = app_icon();
    wcscpy_s(nid.szTip, ui().tray_tip);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) g_tray_added = true;
}

void tray_remove(HWND hwnd) {
    if (!g_tray_added) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_tray_added = false;
}

void draw_nav_item(const DRAWITEMSTRUCT* dis) {
    if (!dis) return;
    const int idx = static_cast<int>(dis->itemID);
    if (idx < 0) return;
    HDC dc = dis->hDC;
    const RECT rc = dis->rcItem;
    const COLORREF bg = sidebar_bg_at((rc.top + rc.bottom) / 2);
    HBRUSH bg_brush = CreateSolidBrush(bg);
    FillRect(dc, &rc, bg_brush);
    DeleteObject(bg_brush);

    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    const COLORREF accent = kAccentColor[idx % 4];

    if (selected) {
        RECT hl = {rc.left + S(6), rc.top + S(4), rc.right - S(6), rc.bottom - S(4)};
        HBRUSH hbr = CreateSolidBrush(mix_color(bg, accent, 0.30));
        HPEN pen = CreatePen(PS_SOLID, 1, mix_color(bg, accent, 0.55));
        HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, hbr));
        HPEN old_p = static_cast<HPEN>(SelectObject(dc, pen));
        RoundRect(dc, hl.left, hl.top, hl.right, hl.bottom, S(12), S(12));
        SelectObject(dc, old_p);
        SelectObject(dc, old_b);
        DeleteObject(pen);
        DeleteObject(hbr);

        RECT bar = {hl.left + S(3), hl.top + S(11), hl.left + S(6), hl.bottom - S(11)};
        HBRUSH abr = CreateSolidBrush(accent);
        FillRect(dc, &bar, abr);
        DeleteObject(abr);
    }

    const int cy = (rc.top + rc.bottom) / 2;
    const int dot = S(8);
    const int dx = rc.left + S(20);
    HBRUSH dbr = CreateSolidBrush(selected ? accent : mix_color(bg, accent, 0.55));
    HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, dbr));
    HPEN old_p = static_cast<HPEN>(SelectObject(dc, GetStockObject(NULL_PEN)));
    Ellipse(dc, dx, cy - dot / 2, dx + dot, cy + dot / 2);
    SelectObject(dc, old_p);
    SelectObject(dc, old_b);
    DeleteObject(dbr);

    wchar_t text[128] = {0};
    if (g_nav) {
        SendMessageW(g_nav, LB_GETTEXT, static_cast<WPARAM>(idx),
                     reinterpret_cast<LPARAM>(text));
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, selected ? RGB(255, 255, 255) : RGB(190, 208, 230));
    HFONT old_f = static_cast<HFONT>(SelectObject(dc, selected ? g_bold_font : g_font));
    RECT trc = {rc.left + S(38), rc.top, rc.right - S(8), rc.bottom};
    DrawTextW(dc, text, -1, &trc,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old_f);
}

void fill_gradient(HDC dc, const RECT& rc, COLORREF c1, COLORREF c2, bool horizontal) {
    TRIVERTEX v[2] = {
        {rc.left, rc.top, static_cast<COLOR16>(GetRValue(c1) << 8),
         static_cast<COLOR16>(GetGValue(c1) << 8), static_cast<COLOR16>(GetBValue(c1) << 8),
         0xFF00},
        {rc.right, rc.bottom, static_cast<COLOR16>(GetRValue(c2) << 8),
         static_cast<COLOR16>(GetGValue(c2) << 8), static_cast<COLOR16>(GetBValue(c2) << 8),
         0xFF00},
    };
    GRADIENT_RECT g = {0, 1};
    GradientFill(dc, v, 2, &g, 1, horizontal ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
}

void fill_round(HDC dc, const RECT& rc, int radius, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, br));
    HPEN old_p = static_cast<HPEN>(SelectObject(dc, GetStockObject(NULL_PEN)));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(dc, old_p);
    SelectObject(dc, old_b);
    DeleteObject(br);
}

void paint_sidebar(HDC dc, const RECT& client) {
    const int sw = S(kSidebarW);
    const int sh = client.bottom;

    /* Vertical gradient sidebar */
    for (int y = 0; y < sh; ++y) {
        const COLORREF c = sidebar_bg_at(y);
        RECT line = {0, y, sw, y + 1};
        SetBkColor(dc, c);
        ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &line, nullptr, 0, nullptr);
    }
    /* Accent vertical line at the sidebar edge */
    RECT edge = {sw - 1, 0, sw, sh};
    HBRUSH ebr = CreateSolidBrush(RGB(64, 155, 220));
    FillRect(dc, &edge, ebr);
    DeleteObject(ebr);

    /* App icon + title + version in the sidebar header */
    HICON icon = app_icon();
    if (icon) {
        DrawIconEx(dc, S(16), S(18), icon, S(42), S(42), 0, nullptr, DI_NORMAL);
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT old_f = static_cast<HFONT>(SelectObject(dc, g_title_font));
    RECT trc = {S(66), S(16), sw - S(6), S(46)};
    DrawTextW(dc, L"YuDesktop", -1, &trc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(dc, g_small_font);
    SetTextColor(dc, RGB(170, 205, 238));
    RECT vrc = {S(66), S(44), sw - S(6), S(66)};
    DrawTextW(dc, g_version.c_str(), -1, &vrc,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    SetTextColor(dc, RGB(140, 170, 200));
    RECT crc = {S(16), sh - S(28), sw - S(8), sh - S(8)};
    DrawTextW(dc, L"\x00A9 yumoz", -1, &crc,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(dc, old_f);
}

RECT card_rect(const RECT& client) {
    RECT card = {S(kSidebarW) + S(14), S(12), client.right - S(14), S(392)};
    return card;
}

void paint_right(HDC dc, const RECT& client) {
    const int sw = S(kSidebarW);
    RECT right = {sw, 0, client.right, client.bottom};
    fill_gradient(dc, right, kRightLeft, kRightRight, true);

    /* Soft decorative blobs in the lower right gradient area */
    HBRUSH blob1 = CreateSolidBrush(RGB(185, 222, 255));
    HPEN old_p = static_cast<HPEN>(SelectObject(dc, GetStockObject(NULL_PEN)));
    HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, blob1));
    Ellipse(dc, client.right - S(104), S(398), client.right + S(16), S(512));
    SelectObject(dc, old_b);
    HBRUSH blob2 = CreateSolidBrush(RGB(232, 205, 255));
    SelectObject(dc, blob2);
    Ellipse(dc, sw + S(10), S(410), sw + S(150), S(530));
    SelectObject(dc, old_p);
    SelectObject(dc, old_b);
    DeleteObject(blob1);
    DeleteObject(blob2);

    const RECT card = card_rect(client);
    RECT shadow = {card.left + S(2), card.top + S(3), card.right + S(3), card.bottom + S(4)};
    fill_round(dc, shadow, S(18), RGB(211, 221, 241));
    fill_round(dc, card, S(18), kCardBg);

    /* Colorful top accent strip on the card */
    RECT strip = {card.left + S(24), card.top + S(12), card.right - S(24), card.top + S(16)};
    fill_gradient(dc, strip, RGB(96, 165, 250), RGB(192, 132, 252), true);
}

void paint_background(HDC dc, const RECT& client) {
    paint_right(dc, client);
    paint_sidebar(dc, client);
}

void draw_button(const DRAWITEMSTRUCT* dis) {
    if (!dis) return;
    HDC dc = dis->hDC;
    const RECT rc = dis->rcItem;
    const int id = static_cast<int>(dis->CtlID);
    const bool in_card = (id == IDC_BTN_BROWSE);
    if (in_card) {
        FillRect(dc, &rc, g_card_brush);
    } else {
        for (int x = rc.left; x < rc.right; x += S(4)) {
            RECT s = {x, rc.top, std::min(x + S(4), static_cast<int>(rc.right)), rc.bottom};
            HBRUSH b = CreateSolidBrush(right_bg_at(x));
            FillRect(dc, &s, b);
            DeleteObject(b);
        }
    }
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    COLORREF base = RGB(96, 165, 250);
    if (id == IDC_BTN_QUIT) {
        base = pressed ? RGB(220, 80, 80) : RGB(248, 113, 113);
    } else if (id == IDC_BTN_BROWSE) {
        base = pressed ? RGB(13, 148, 136) : RGB(45, 212, 191);
    } else {
        base = pressed ? RGB(59, 130, 246) : RGB(96, 165, 250);
    }

    RECT pill = {rc.left + S(1), rc.top + S(2), rc.right - S(1), rc.bottom - S(2)};
    HBRUSH br = CreateSolidBrush(base);
    HBRUSH old_b = static_cast<HBRUSH>(SelectObject(dc, br));
    HPEN old_p = static_cast<HPEN>(SelectObject(dc, GetStockObject(NULL_PEN)));
    RoundRect(dc, pill.left, pill.top, pill.right, pill.bottom, S(12), S(12));
    SelectObject(dc, old_p);
    SelectObject(dc, old_b);
    DeleteObject(br);

    wchar_t text[128] = {0};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HFONT old_f = static_cast<HFONT>(SelectObject(dc, g_bold_font));
    RECT trc = rc;
    DrawTextW(dc, text, -1, &trc,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old_f);
}

void create_controls(HWND hwnd) {
    const UiStrings& u = ui();
    const int x0 = 216;
    const int right_w = 470;

    // Left owner-drawn navigation list (3 items * 48px)
    g_nav = make_control(IDC_NAV_LIST, L"LISTBOX", L"",
                         LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                             LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                         S(10), S(92), S(170), S(48 * 3), g_font);

    // Section 1: settings (theme + opacity slider + autostart + music folder)
    g_lbl_sec_settings = make_control(IDC_LBL_SEC_SETTINGS, L"STATIC", u.sec_settings, SS_LEFT,
                                      S(x0), S(26), S(360), S(32), g_title_font);
    g_lbl_theme = make_control(IDC_LBL_THEME, L"STATIC", u.lbl_theme, SS_LEFT, S(x0), S(86),
                               S(100), S(22), g_font);
    g_combo_theme = make_control(IDC_COMBO_THEME, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                 S(x0 + 110), S(80), S(240), S(160), g_font);
    g_lbl_opacity = make_control(IDC_LBL_OPACITY, L"STATIC", u.lbl_opacity, SS_LEFT, S(x0),
                                 S(134), S(100), S(22), g_font);
    g_slider_opacity = CreateWindowExW(0, kSliderClass, L"", WS_CHILD | WS_VISIBLE, S(x0 + 110),
                                       S(126), S(240), S(30), hwnd,
                                       reinterpret_cast<HMENU>(static_cast<INT_PTR>(
                                           IDC_SLIDER_OPACITY)),
                                       g_inst, nullptr);
    g_opacity_val = make_control(0, L"STATIC", L"100%", SS_RIGHT, S(x0 + 364), S(132), S(70),
                                 S(22), g_bold_font);
    g_chk_autostart =
        make_control(IDC_CHK_AUTOSTART, L"BUTTON", u.chk_autostart, BS_AUTOCHECKBOX | WS_TABSTOP,
                     S(x0), S(176), S(430), S(24), g_font);
    g_lbl_music = make_control(IDC_LBL_MUSIC, L"STATIC", u.lbl_music, SS_LEFT, S(x0), S(220),
                               S(200), S(22), g_font);
    g_music_path = make_control(IDC_MUSIC_PATH, L"STATIC", u.music_none,
                                SS_LEFT | SS_PATHELLIPSIS | SS_NOPREFIX, S(x0), S(248),
                                S(right_w - 106), S(24), g_small_font);
    g_btn_browse = make_control(IDC_BTN_BROWSE, L"BUTTON", u.btn_browse, BS_OWNERDRAW,
                                S(x0 + right_w - 96), S(240), S(96), S(32), g_font);

    // Section 2: language
    g_lbl_sec_lang = make_control(IDC_LBL_SEC_LANG, L"STATIC", u.sec_lang, SS_LEFT, S(x0), S(26),
                                  S(360), S(32), g_title_font);
    g_lbl_lang = make_control(IDC_LBL_LANG, L"STATIC", u.lbl_lang, SS_LEFT, S(x0), S(86), S(100),
                              S(22), g_font);
    g_combo_lang = make_control(IDC_COMBO_LANG, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                S(x0 + 110), S(80), S(240), S(140), g_font);
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"简体中文"));
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(g_combo_lang, CB_SETCURSEL, 0, 0);

    // Section 3: version + build info (plain labels, no scrolling text block)
    g_lbl_sec_version = make_control(IDC_LBL_SEC_VERSION, L"STATIC", u.sec_version, SS_LEFT,
                                     S(x0), S(26), S(360), S(32), g_title_font);
    g_lbl_ver_cap = make_control(IDC_LBL_VER_CAP, L"STATIC", u.lbl_version_cap, SS_LEFT, S(x0),
                                 S(96), S(200), S(20), g_small_font);
    g_lbl_version = make_control(IDC_LBL_VERSION, L"STATIC", L"", SS_LEFT, S(x0), S(118),
                                 S(right_w), S(40), g_big_font);
    g_lbl_build_cap = make_control(IDC_LBL_BUILD_CAP, L"STATIC", u.lbl_build_cap, SS_LEFT, S(x0),
                                   S(180), S(200), S(20), g_small_font);
    g_lbl_build_info = make_control(IDC_LBL_BUILD_INFO, L"STATIC", L"", SS_LEFT, S(x0), S(202),
                                    S(right_w), S(64), g_font);

    // Status + bottom actions
    g_status = make_control(IDC_STATUS, L"STATIC", L"", SS_LEFT, S(x0), S(340), S(right_w), S(40),
                            g_font);
    g_btn_hide = make_control(IDC_BTN_HIDE, L"BUTTON", u.btn_hide, BS_OWNERDRAW, S(456), S(428),
                              S(116), S(34), g_font);
    g_btn_quit = make_control(IDC_BTN_QUIT, L"BUTTON", u.btn_quit, BS_OWNERDRAW, S(586), S(428),
                              S(116), S(34), g_font);
    (void)hwnd;
    show_section();
    apply_ui_language();
    update_opacity_label(g_slider_value);
}

void browse_music_folder() {
    BROWSEINFOW bi = {};
    bi.hwndOwner = g_hwnd;
    bi.lpszTitle = L"YuDesktop";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH] = {0};
    if (SHGetPathFromIDListW(pidl, path) && path[0]) {
        fire_callback(14, 0, to_utf8(path));
    }
    ILFree(pidl);
}

LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            create_controls(hwnd);
            tray_add(hwnd);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client = {};
            GetClientRect(hwnd, &client);
            paint_background(dc, client);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            RECT client = {};
            GetClientRect(hwnd, &client);
            paint_background(dc, client);
            return 1;
        }
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lparam);
            if (dis && dis->CtlID == IDC_NAV_LIST) {
                draw_nav_item(dis);
                return TRUE;
            }
            if (dis && (dis->CtlID == IDC_BTN_HIDE || dis->CtlID == IDC_BTN_QUIT ||
                        dis->CtlID == IDC_BTN_BROWSE)) {
                draw_button(dis);
                return TRUE;
            }
            break;
        }
        case WM_MEASUREITEM: {
            MEASUREITEMSTRUCT* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
            if (mis && mis->CtlID == IDC_NAV_LIST) {
                mis->itemHeight = static_cast<UINT>(S(48));
                mis->itemWidth = static_cast<UINT>(S(164));
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wparam);
            int code = HIWORD(wparam);
            switch (id) {
                case IDC_NAV_LIST:
                    if (code == LBN_SELCHANGE && !g_updating) {
                        int sel = static_cast<int>(SendMessageW(g_nav, LB_GETCURSEL, 0, 0));
                        if (sel >= 0 && sel != g_section) {
                            g_section = sel;
                            show_section();
                            InvalidateRect(hwnd, nullptr, TRUE);
                        }
                    }
                    break;
                case IDC_COMBO_LANG:
                    if (code == CBN_SELCHANGE && !g_updating) {
                        int sel = static_cast<int>(
                            SendMessageW(g_combo_lang, CB_GETCURSEL, 0, 0));
                        if (sel >= 0 && sel != g_lang) fire_callback(9, sel, "");
                    }
                    break;
                case IDC_COMBO_THEME:
                    if (code == CBN_SELCHANGE && !g_updating) {
                        int sel = static_cast<int>(
                            SendMessageW(g_combo_theme, CB_GETCURSEL, 0, 0));
                        if (sel >= 0) fire_callback(8, sel, "");
                    }
                    break;
                case IDC_CHK_AUTOSTART:
                    if (code == BN_CLICKED && !g_updating) {
                        int checked =
                            SendMessageW(g_chk_autostart, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0;
                        fire_callback(13, checked, "");
                    }
                    break;
                case IDC_BTN_BROWSE:
                    if (code == BN_CLICKED && !g_updating) browse_music_folder();
                    break;
                case IDC_BTN_HIDE:
                    ShowWindow(hwnd, SW_HIDE);
                    break;
                case IDC_BTN_QUIT:
                    fire_callback(11, 0, "");
                    break;
                default:
                    break;
            }
            return 0;
        }
        case kTrayMsg:
            if (LOWORD(lparam) == WM_LBUTTONUP) {
                ShowWindow(hwnd, SW_SHOWNORMAL);
                SetForegroundWindow(hwnd);
            } else if (LOWORD(lparam) == WM_RBUTTONUP) {
                show_tray_menu(hwnd);
            }
            return 0;
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            HWND ctrl = reinterpret_cast<HWND>(lparam);
            const int id = ctrl ? GetDlgCtrlID(ctrl) : 0;
            SetBkMode(dc, TRANSPARENT);
            COLORREF col = RGB(55, 65, 81);
            switch (id) {
                case IDC_LBL_SEC_SETTINGS:
                    col = kTitleColor[0];
                    break;
                case IDC_LBL_SEC_LANG:
                    col = kTitleColor[1];
                    break;
                case IDC_LBL_SEC_VERSION:
                    col = kTitleColor[3];
                    break;
                case IDC_LBL_VER_CAP:
                    col = RGB(124, 58, 237);
                    break;
                case IDC_LBL_VERSION:
                    col = kTitleColor[3];
                    break;
                case IDC_LBL_BUILD_CAP:
                    col = RGB(8, 145, 178);
                    break;
                case IDC_LBL_BUILD_INFO:
                    col = RGB(51, 65, 85);
                    break;
                case IDC_STATUS:
                    col = RGB(71, 97, 138);
                    break;
                case IDC_MUSIC_PATH:
                    col = g_music_dir.empty() ? RGB(148, 163, 184) : RGB(37, 99, 235);
                    break;
                default:
                    break;
            }
            SetTextColor(dc, col);
            SetBkColor(dc, kCardBg);
            return reinterpret_cast<LRESULT>(g_card_brush);
        }
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetBkColor(dc, kCardBg);
            return reinterpret_cast<LRESULT>(g_card_brush);
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetBkColor(dc, kCardBg);
            SetTextColor(dc, RGB(30, 41, 59));
            return reinterpret_cast<LRESULT>(g_card_brush);
        }
        case WM_SYSCOMMAND:
            if ((wparam & 0xFFF0) == SC_MINIMIZE) {
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }
            break;
        case WM_CLOSE:
            // Close button hides to tray; quiting goes through the tray/Quit button.
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            tray_remove(hwnd);
            g_hwnd = nullptr;
            g_nav = nullptr;
            g_lbl_sec_settings = g_lbl_theme = g_combo_theme = nullptr;
            g_lbl_opacity = g_slider_opacity = g_opacity_val = nullptr;
            g_chk_autostart = nullptr;
            g_lbl_music = g_music_path = g_btn_browse = nullptr;
            g_lbl_sec_lang = g_lbl_lang = g_combo_lang = nullptr;
            g_lbl_sec_version = nullptr;
            g_lbl_ver_cap = g_lbl_version = nullptr;
            g_lbl_build_cap = g_lbl_build_info = nullptr;
            g_status = nullptr;
            g_btn_hide = g_btn_quit = nullptr;
            g_slider_drag = false;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace

extern "C" {

int yd_settings_create(void) {
    if (g_hwnd) return 1;

    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    g_inst = GetModuleHandleW(nullptr);
    {
        HDC dc = GetDC(nullptr);
        int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
        if (dc) ReleaseDC(nullptr, dc);
        g_scale = dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
        if (g_scale < 1.0f) g_scale = 1.0f;
    }
    g_card_brush = CreateSolidBrush(kCardBg);
    auto make_font = [](int px, int weight, const wchar_t* face) {
        return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, face);
    };
    g_font = make_font(S(15), FW_NORMAL, L"Microsoft YaHei");
    g_bold_font = make_font(S(15), FW_SEMIBOLD, L"Microsoft YaHei");
    g_title_font = make_font(S(19), FW_SEMIBOLD, L"Microsoft YaHei");
    g_big_font = make_font(S(26), FW_SEMIBOLD, L"Microsoft YaHei");
    g_small_font = make_font(S(12), FW_NORMAL, L"Microsoft YaHei");

    WNDCLASSW swc = {};
    swc.style = CS_HREDRAW | CS_VREDRAW;
    swc.lpfnWndProc = opacity_slider_proc;
    swc.hInstance = g_inst;
    swc.lpszClassName = kSliderClass;
    swc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32649));
    RegisterClassW(&swc);

    WNDCLASSW wc = {};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = settings_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = nullptr;
    wc.hIcon = app_icon();
    RegisterClassW(&wc);

    DWORD style =
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT rc = {0, 0, S(kClientW), S(kClientH)};
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    POINT origin = {0, 0};
    HMONITOR mon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    int left = 0, top = 0, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        left = mi.rcWork.left;
        top = mi.rcWork.top;
        sw = mi.rcWork.right - mi.rcWork.left;
        sh = mi.rcWork.bottom - mi.rcWork.top;
    }
    int x = left + (sw - w) / 2;
    int y = top + (sh - h) / 2;

    g_hwnd = CreateWindowExW(0, kClassName, ui().title, style, x, y, w, h, nullptr, nullptr, g_inst,
                             nullptr);
    if (!g_hwnd) return 0;
    HICON icon = app_icon();
    if (icon) {
        SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    }
    return 1;
}

void yd_settings_show(void) {
    if (!g_hwnd) {
        if (!yd_settings_create()) return;
    }
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_hwnd);
}

void yd_settings_hide(void) {
    if (g_hwnd) ShowWindow(g_hwnd, SW_HIDE);
}

int yd_settings_is_visible(void) {
    return g_hwnd && IsWindowVisible(g_hwnd) ? 1 : 0;
}

void yd_settings_destroy(void) {
    if (g_hwnd) DestroyWindow(g_hwnd);
    g_hwnd = nullptr;
    auto del_font = [](HFONT& f) {
        if (f) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del_font(g_font);
    del_font(g_bold_font);
    del_font(g_title_font);
    del_font(g_big_font);
    del_font(g_small_font);
    auto del_brush = [](HBRUSH& b) {
        if (b) {
            DeleteObject(b);
            b = nullptr;
        }
    };
    del_brush(g_card_brush);
}

int yd_settings_set_callback(YD_SETTINGS_CALLBACK callback) {
    g_cb = callback;
    return 1;
}

void yd_settings_begin_update(void) {
    g_updating = true;
    if (g_combo_theme) SendMessageW(g_combo_theme, CB_RESETCONTENT, 0, 0);
}

void yd_settings_add_theme(const char* label) {
    if (!g_combo_theme) return;
    std::wstring text = to_wide(label);
    SendMessageW(g_combo_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
}

void yd_settings_set_theme(int index) {
    if (!g_combo_theme) return;
    SendMessageW(g_combo_theme, CB_SETCURSEL,
                 static_cast<WPARAM>(static_cast<INT_PTR>(index < 0 ? -1 : index)), 0);
}

void yd_settings_set_language(int lang) {
    g_lang = lang == 1 ? 1 : 0;
    apply_ui_language();
}

void yd_settings_set_opacity(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    g_slider_value = percent;
    if (g_slider_opacity) InvalidateRect(g_slider_opacity, nullptr, FALSE);
    update_opacity_label(percent);
}

void yd_settings_set_autostart(int enabled) {
    if (g_chk_autostart) {
        SendMessageW(g_chk_autostart, BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    }
}

void yd_settings_set_version(const char* text) {
    g_version = to_wide(text);
    if (g_lbl_version) SetWindowTextW(g_lbl_version, g_version.c_str());
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void yd_settings_set_build_info(const char* text) {
    g_build_info = to_wide(text);
    if (g_lbl_build_info) SetWindowTextW(g_lbl_build_info, g_build_info.c_str());
}

void yd_settings_set_changelog(const char* text) {
    g_changelog_text = to_wide(text);
}

void yd_settings_set_music_dir(const char* path) {
    g_music_dir = to_wide(path);
    update_music_path_text();
    if (g_music_path) InvalidateRect(g_music_path, nullptr, TRUE);
}

void yd_settings_end_update(void) {
    g_updating = false;
}

void yd_settings_set_status(const char* text) {
    set_status_text(to_wide(text));
}

}  // extern "C"
