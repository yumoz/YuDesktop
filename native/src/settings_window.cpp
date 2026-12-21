/*
 * YuDesktop settings window + system tray icon.
 * Plain Win32 controls (no WebView) so the portable exe stays tiny.
 *
 * Colorful left/right layout:
 *   left  : gradient sidebar with app icon, title + version, owner-drawn
 *           colored navigation (Grid settings / Language / Startup / Version info)
 *   right : the selected section's controls
 *
 * The window only contains language, theme, grid opacity, autostart and the
 * version/changelog panel. Grid management lives in the desktop grid menu.
 * Minimizing or closing the window hides it to the notification area.
 */

#include "yudesktop_native.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <string>

namespace {

const wchar_t kClassName[] = L"YuDesktopSettings";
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
    IDC_CHANGELOG = 106,
    IDC_BTN_HIDE = 201,
    IDC_BTN_QUIT = 202,
    IDC_STATUS = 301,
    IDC_LBL_SEC_GRID = 401,
    IDC_LBL_THEME = 402,
    IDC_LBL_OPACITY = 403,
    IDC_LBL_SEC_LANG = 404,
    IDC_LBL_LANG = 405,
    IDC_LBL_SEC_START = 406,
    IDC_LBL_SEC_VERSION = 407,
};

/* Language index 0 = Simplified Chinese, 1 = English. */
struct UiStrings {
    const wchar_t* title;
    const wchar_t* nav_grid;
    const wchar_t* nav_lang;
    const wchar_t* nav_start;
    const wchar_t* nav_version;
    const wchar_t* sec_grid;
    const wchar_t* sec_lang;
    const wchar_t* sec_start;
    const wchar_t* sec_version;
    const wchar_t* lbl_theme;
    const wchar_t* lbl_opacity;
    const wchar_t* lbl_lang;
    const wchar_t* chk_autostart;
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
        L"格子设置",
        L"语言",
        L"启动",
        L"版本信息",
        L"格子设置",
        L"语言",
        L"启动",
        L"版本信息",
        L"主题",
        L"格子透明度",
        L"界面语言",
        L"开机自启动（登录 Windows 后自动运行）",
        L"隐藏到托盘",
        L"退出程序",
        L"YuDesktop 桌面格子",
        L"打开设置",
        L"显示 / 隐藏格子",
        L"退出",
    },
    {
        L"YuDesktop Settings",
        L"Grid settings",
        L"Language",
        L"Startup",
        L"Version info",
        L"Grid settings",
        L"Language",
        L"Startup",
        L"Version info",
        L"Theme",
        L"Grid opacity",
        L"UI language",
        L"Run at Windows startup",
        L"Hide to tray",
        L"Quit",
        L"YuDesktop Grids",
        L"Open settings",
        L"Show / Hide grids",
        L"Quit",
    },
};

/* Color palette for the personalized sidebar / section accents. */
const COLORREF kSidebarTop = RGB(20, 40, 78);
const COLORREF kSidebarBottom = RGB(28, 86, 112);
const COLORREF kRightBg = RGB(246, 248, 252);
const COLORREF kChatBg = RGB(250, 251, 255);
const COLORREF kAccentColor[4] = {
    RGB(96, 165, 250), RGB(74, 222, 128), RGB(251, 191, 36), RGB(192, 132, 252)};
const COLORREF kTitleColor[4] = {
    RGB(37, 99, 235), RGB(22, 163, 74), RGB(217, 119, 6), RGB(124, 58, 237)};

HWND g_hwnd = nullptr;
HWND g_nav = nullptr;
HWND g_lbl_sec_grid = nullptr;
HWND g_lbl_theme = nullptr;
HWND g_combo_theme = nullptr;
HWND g_lbl_opacity = nullptr;
HWND g_slider_opacity = nullptr;
HWND g_opacity_val = nullptr;
HWND g_lbl_sec_lang = nullptr;
HWND g_lbl_lang = nullptr;
HWND g_combo_lang = nullptr;
HWND g_lbl_sec_start = nullptr;
HWND g_chk_autostart = nullptr;
HWND g_lbl_sec_version = nullptr;
HWND g_changelog = nullptr;
HWND g_status = nullptr;
HWND g_btn_hide = nullptr;
HWND g_btn_quit = nullptr;
HFONT g_font = nullptr;
HFONT g_bold_font = nullptr;
HFONT g_title_font = nullptr;
HFONT g_small_font = nullptr;
HBRUSH g_right_brush = nullptr;
HBRUSH g_chat_brush = nullptr;
HBRUSH g_sidebar_mid_brush = nullptr;
HINSTANCE g_inst = nullptr;
YD_SETTINGS_CALLBACK g_cb = nullptr;
bool g_updating = false;
bool g_tray_added = false;
int g_lang = 0;
int g_section = 0;
float g_scale = 1.0f;
std::wstring g_version;
std::wstring g_changelog_text;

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

void show_section() {
    const bool grid = g_section == 0;
    const bool lang = g_section == 1;
    const bool startup = g_section == 2;
    const bool version = g_section == 3;
    show_if(g_lbl_sec_grid, grid);
    show_if(g_lbl_theme, grid);
    show_if(g_combo_theme, grid);
    show_if(g_lbl_opacity, grid);
    show_if(g_slider_opacity, grid);
    show_if(g_opacity_val, grid);
    show_if(g_lbl_sec_lang, lang);
    show_if(g_lbl_lang, lang);
    show_if(g_combo_lang, lang);
    show_if(g_lbl_sec_start, startup);
    show_if(g_chk_autostart, startup);
    show_if(g_lbl_sec_version, version);
    show_if(g_changelog, version);
}

void update_opacity_label(int percent) {
    if (!g_opacity_val) return;
    wchar_t buf[32] = {0};
    swprintf_s(buf, L"%d%%", percent);
    SetWindowTextW(g_opacity_val, buf);
}

void refresh_nav_items() {
    if (!g_nav) return;
    const UiStrings& u = ui();
    SendMessageW(g_nav, LB_RESETCONTENT, 0, 0);
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_grid));
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_lang));
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_start));
    SendMessageW(g_nav, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(u.nav_version));
    SendMessageW(g_nav, LB_SETITEMHEIGHT, 0, static_cast<LPARAM>(S(48)));
    SendMessageW(g_nav, LB_SETCURSEL, static_cast<WPARAM>(g_section), 0);
}

void apply_ui_language() {
    const UiStrings& u = ui();
    if (g_hwnd) SetWindowTextW(g_hwnd, u.title);
    if (g_lbl_sec_grid) SetWindowTextW(g_lbl_sec_grid, u.sec_grid);
    if (g_lbl_theme) SetWindowTextW(g_lbl_theme, u.lbl_theme);
    if (g_lbl_opacity) SetWindowTextW(g_lbl_opacity, u.lbl_opacity);
    if (g_lbl_sec_lang) SetWindowTextW(g_lbl_sec_lang, u.sec_lang);
    if (g_lbl_lang) SetWindowTextW(g_lbl_lang, u.lbl_lang);
    if (g_lbl_sec_start) SetWindowTextW(g_lbl_sec_start, u.sec_start);
    if (g_chk_autostart) SetWindowTextW(g_chk_autostart, u.chk_autostart);
    if (g_lbl_sec_version) SetWindowTextW(g_lbl_sec_version, u.sec_version);
    if (g_btn_hide) SetWindowTextW(g_btn_hide, u.btn_hide);
    if (g_btn_quit) SetWindowTextW(g_btn_quit, u.btn_quit);
    if (g_combo_lang) {
        SendMessageW(g_combo_lang, CB_SETCURSEL, static_cast<WPARAM>(g_lang), 0);
    }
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
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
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

void paint_sidebar(HWND hwnd) {
    PAINTSTRUCT ps = {};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client = {};
    GetClientRect(hwnd, &client);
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
    const std::wstring vertxt = g_version.empty() ? L"" : g_version;
    DrawTextW(dc, vertxt.c_str(), -1, &vrc,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    SetTextColor(dc, RGB(140, 170, 200));
    RECT crc = {S(16), S(kClientH) - S(28), sw - S(8), S(kClientH) - S(8)};
    DrawTextW(dc, L"\x00A9 yumoz", -1, &crc,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(dc, old_f);
    EndPaint(hwnd, &ps);
}

void create_controls(HWND hwnd) {
    const UiStrings& u = ui();
    const int x0 = 210;
    const int right_w = 490;

    // Left owner-drawn navigation list (4 items * 48px)
    g_nav = make_control(IDC_NAV_LIST, L"LISTBOX", L"",
                         LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                             LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                         S(10), S(92), S(170), S(48 * 4), g_font);

    // Right section 1: grid settings (theme + opacity)
    g_lbl_sec_grid = make_control(IDC_LBL_SEC_GRID, L"STATIC", u.sec_grid, SS_LEFT, S(x0), S(20),
                                  S(360), S(28), g_title_font);
    g_lbl_theme = make_control(IDC_LBL_THEME, L"STATIC", u.lbl_theme, SS_LEFT, S(x0), S(78),
                               S(100), S(20), g_font);
    g_combo_theme = make_control(IDC_COMBO_THEME, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                 S(x0 + 106), S(74), S(250), S(160), g_font);
    g_lbl_opacity = make_control(IDC_LBL_OPACITY, L"STATIC", u.lbl_opacity, SS_LEFT, S(x0),
                                 S(128), S(100), S(20), g_font);
    g_slider_opacity =
        make_control(IDC_SLIDER_OPACITY, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_AUTOTICKS,
                     S(x0 + 106), S(120), S(260), S(32), g_font);
    if (g_slider_opacity) {
        SendMessageW(g_slider_opacity, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessageW(g_slider_opacity, TBM_SETTICFREQ, 10, 0);
        SendMessageW(g_slider_opacity, TBM_SETPOS, TRUE, 100);
    }
    g_opacity_val = make_control(0, L"STATIC", L"100%", SS_RIGHT, S(x0 + 374), S(128), S(60),
                                 S(20), g_bold_font);

    // Right section 2: language
    g_lbl_sec_lang = make_control(IDC_LBL_SEC_LANG, L"STATIC", u.sec_lang, SS_LEFT, S(x0), S(20),
                                  S(360), S(28), g_title_font);
    g_lbl_lang = make_control(IDC_LBL_LANG, L"STATIC", u.lbl_lang, SS_LEFT, S(x0), S(78), S(100),
                              S(20), g_font);
    g_combo_lang = make_control(IDC_COMBO_LANG, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                S(x0 + 106), S(74), S(250), S(140), g_font);
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"简体中文"));
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(g_combo_lang, CB_SETCURSEL, 0, 0);

    // Right section 3: startup
    g_lbl_sec_start = make_control(IDC_LBL_SEC_START, L"STATIC", u.sec_start, SS_LEFT, S(x0),
                                   S(20), S(360), S(28), g_title_font);
    g_chk_autostart =
        make_control(IDC_CHK_AUTOSTART, L"BUTTON", u.chk_autostart, BS_AUTOCHECKBOX | WS_TABSTOP,
                     S(x0), S(76), S(420), S(24), g_font);

    // Right section 4: version info + changelog
    g_lbl_sec_version = make_control(IDC_LBL_SEC_VERSION, L"STATIC", u.sec_version, SS_LEFT,
                                     S(x0), S(20), S(360), S(28), g_title_font);
    g_changelog = make_control(IDC_CHANGELOG, L"EDIT", L"",
                               ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL |
                                   WS_BORDER | ES_NOHIDESEL,
                               S(x0), S(62), S(right_w), S(304), g_font);
    SendMessageW(g_changelog, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(S(8), S(8)));

    // Status + bottom actions
    g_status = make_control(IDC_STATUS, L"STATIC", L"", SS_LEFT, S(x0), S(378), S(right_w), S(42),
                            g_font);
    g_btn_hide = make_control(IDC_BTN_HIDE, L"BUTTON", u.btn_hide, BS_PUSHBUTTON, S(476), S(432),
                              S(112), S(32), g_font);
    g_btn_quit = make_control(IDC_BTN_QUIT, L"BUTTON", u.btn_quit, BS_PUSHBUTTON, S(598), S(432),
                              S(112), S(32), g_font);
    (void)hwnd;
    show_section();
    apply_ui_language();
    update_opacity_label(100);
}

LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            create_controls(hwnd);
            tray_add(hwnd);
            return 0;
        case WM_PAINT:
            paint_sidebar(hwnd);
            return 0;
        case WM_ERASEBKGND: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            RECT right = {S(kSidebarW), 0, rc.right, rc.bottom};
            FillRect(dc, &right, g_right_brush);
            return 1;
        }
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lparam);
            if (dis && dis->CtlID == IDC_NAV_LIST) {
                draw_nav_item(dis);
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
        case WM_HSCROLL: {
            if (reinterpret_cast<HWND>(lparam) == g_slider_opacity) {
                int pos = static_cast<int>(SendMessageW(g_slider_opacity, TBM_GETPOS, 0, 0));
                if (pos < 0) pos = 0;
                if (pos > 100) pos = 100;
                update_opacity_label(pos);
                if (!g_updating) fire_callback(12, pos, "");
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
            if (id == IDC_CHANGELOG) {
                SetTextColor(dc, RGB(45, 55, 72));
                SetBkColor(dc, kChatBg);
                return reinterpret_cast<LRESULT>(g_chat_brush);
            }
            COLORREF col = RGB(55, 65, 81);
            switch (id) {
                case IDC_LBL_SEC_GRID:
                    col = kTitleColor[0];
                    break;
                case IDC_LBL_SEC_LANG:
                    col = kTitleColor[1];
                    break;
                case IDC_LBL_SEC_START:
                    col = kTitleColor[2];
                    break;
                case IDC_LBL_SEC_VERSION:
                    col = kTitleColor[3];
                    break;
                default:
                    break;
            }
            SetTextColor(dc, col);
            SetBkColor(dc, kRightBg);
            return reinterpret_cast<LRESULT>(g_right_brush);
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetBkColor(dc, sidebar_bg_at(S(92) + S(48) * 2));
            return reinterpret_cast<LRESULT>(g_sidebar_mid_brush);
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
            g_lbl_sec_grid = g_lbl_theme = g_combo_theme = nullptr;
            g_lbl_opacity = g_slider_opacity = g_opacity_val = nullptr;
            g_lbl_sec_lang = g_lbl_lang = g_combo_lang = nullptr;
            g_lbl_sec_start = g_chk_autostart = nullptr;
            g_lbl_sec_version = g_changelog = nullptr;
            g_status = nullptr;
            g_btn_hide = g_btn_quit = nullptr;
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
    g_right_brush = CreateSolidBrush(kRightBg);
    g_chat_brush = CreateSolidBrush(kChatBg);
    g_sidebar_mid_brush = CreateSolidBrush(sidebar_bg_at(S(kClientH) / 2));
    auto make_font = [](int px, int weight, const wchar_t* face) {
        return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, face);
    };
    g_font = make_font(S(15), FW_NORMAL, L"Microsoft YaHei");
    g_bold_font = make_font(S(15), FW_SEMIBOLD, L"Microsoft YaHei");
    g_title_font = make_font(S(19), FW_SEMIBOLD, L"Microsoft YaHei");
    g_small_font = make_font(S(12), FW_NORMAL, L"Microsoft YaHei");

    WNDCLASSW wc = {};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = settings_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = g_right_brush;
    wc.hIcon = app_icon();
    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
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
    del_font(g_small_font);
    auto del_brush = [](HBRUSH& b) {
        if (b) {
            DeleteObject(b);
            b = nullptr;
        }
    };
    del_brush(g_right_brush);
    del_brush(g_chat_brush);
    del_brush(g_sidebar_mid_brush);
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
    if (g_slider_opacity) SendMessageW(g_slider_opacity, TBM_SETPOS, TRUE, percent);
    update_opacity_label(percent);
}

void yd_settings_set_autostart(int enabled) {
    if (g_chk_autostart) {
        SendMessageW(g_chk_autostart, BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    }
}

void yd_settings_set_version(const char* text) {
    g_version = to_wide(text);
    if (g_hwnd) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void yd_settings_set_changelog(const char* text) {
    std::wstring w = to_wide(text);
    g_changelog_text = w;
    if (g_changelog) {
        SetWindowTextW(g_changelog, w.c_str());
        SendMessageW(g_changelog, EM_SETSEL, 0, 0);
        SendMessageW(g_changelog, EM_SCROLLCARET, 0, 0);
    }
}

void yd_settings_end_update(void) {
    g_updating = false;
}

void yd_settings_set_status(const char* text) {
    set_status_text(to_wide(text));
}

}  // extern "C"
