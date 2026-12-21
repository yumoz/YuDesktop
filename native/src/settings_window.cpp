/*
 * YuDesktop settings window + system tray icon.
 * Plain Win32 controls (no WebView) so the portable exe stays tiny.
 *
 * The window is the app's only UI and contains exactly three things:
 *   - language switch
 *   - grid theme picker
 *   - grid management (new / rename / delete / show-hide grid, add / remove
 *     files and shortcuts)
 * Minimizing or closing the window hides it to the notification area.
 */

#include "yudesktop_native.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace {

const wchar_t kClassName[] = L"YuDesktopSettings";
const UINT kTrayMsg = WM_APP + 21;
const UINT kTrayId = 1;

const int kClientW = 760;
const int kClientH = 566;

enum ControlId {
    IDC_COMBO_LANG = 101,
    IDC_COMBO_THEME = 102,
    IDC_GRID_LIST = 103,
    IDC_EDIT_TITLE = 104,
    IDC_ITEM_LIST = 105,
    IDC_BTN_NEW = 201,
    IDC_BTN_RENAME = 202,
    IDC_BTN_DELETE = 203,
    IDC_BTN_TOGGLE = 204,
    IDC_BTN_ADD = 205,
    IDC_BTN_REMOVE = 206,
    IDC_BTN_HIDE = 207,
    IDC_BTN_QUIT = 208,
    IDC_STATUS = 301,
};

/* Logic language index: 0 = Simplified Chinese, 1 = English. */
struct UiStrings {
    const wchar_t* title;
    const wchar_t* lbl_lang;
    const wchar_t* lbl_theme;
    const wchar_t* grid_mgmt;
    const wchar_t* lbl_grids;
    const wchar_t* lbl_items;
    const wchar_t* btn_new;
    const wchar_t* btn_rename;
    const wchar_t* btn_delete;
    const wchar_t* btn_toggle;
    const wchar_t* btn_add;
    const wchar_t* btn_remove;
    const wchar_t* btn_hide;
    const wchar_t* btn_quit;
    const wchar_t* hint;
    const wchar_t* tray_tip;
    const wchar_t* tray_open;
    const wchar_t* tray_toggle;
    const wchar_t* tray_quit;
    const wchar_t* filter;
    const wchar_t* need_grid;
    const wchar_t* empty_title;
    const wchar_t* confirm_delete;
    const wchar_t* delete_caption;
    const wchar_t* need_item;
};

const UiStrings kUi[2] = {
    {
        L"YuDesktop 设置",
        L"语言",
        L"格子主题",
        L"格子管理",
        L"格子列表",
        L"所选格子的项目",
        L"新建格子",
        L"重命名",
        L"删除格子",
        L"显示 / 隐藏",
        L"添加文件 / 快捷方式...",
        L"移除所选项目",
        L"隐藏到托盘",
        L"退出程序",
        L"提示：选中左侧格子后添加文件；也可以直接把文件或快捷方式拖到桌面格子里。桌面格子拖动标题栏移动、拖动边缘缩放。",
        L"YuDesktop 桌面格子",
        L"打开设置",
        L"显示 / 隐藏格子",
        L"退出",
        L"快捷方式与程序 (*.lnk;*.exe;*.url)\0*.lnk;*.exe;*.url\0所有文件 (*.*)\0*.*\0\0",
        L"请先选择一个格子",
        L"标题不能为空",
        L"确定删除格子「%s」吗？格子内的项目引用会被移除，但不会删除磁盘上的文件。",
        L"删除格子",
        L"请先选择要移除的项目",
    },
    {
        L"YuDesktop Settings",
        L"Language",
        L"Grid theme",
        L"Grid management",
        L"Grids",
        L"Items in selected grid",
        L"New grid",
        L"Rename",
        L"Delete grid",
        L"Show / Hide",
        L"Add files / shortcuts...",
        L"Remove selected",
        L"Hide to tray",
        L"Quit",
        L"Tip: select a grid on the left to add files; you can also drag files or shortcuts directly onto a desktop grid. Drag the grid title to move it, drag its edges to resize.",
        L"YuDesktop Grids",
        L"Open settings",
        L"Show / Hide grids",
        L"Quit",
        L"Shortcuts & Programs (*.lnk;*.exe;*.url)\0*.lnk;*.exe;*.url\0All files (*.*)\0*.*\0\0",
        L"Select a grid first",
        L"Title cannot be empty",
        L"Delete grid \"%s\"? Item references will be removed; files on disk are not deleted.",
        L"Delete grid",
        L"Select an item to remove first",
    },
};

HWND g_hwnd = nullptr;
HWND g_lbl_lang = nullptr;
HWND g_lbl_theme = nullptr;
HWND g_lbl_grids = nullptr;
HWND g_lbl_items = nullptr;
HWND g_lbl_hint = nullptr;
HWND g_combo_lang = nullptr;
HWND g_combo_theme = nullptr;
HWND g_grid_list = nullptr;
HWND g_item_list = nullptr;
HWND g_edit_title = nullptr;
HWND g_btn_new = nullptr;
HWND g_btn_rename = nullptr;
HWND g_btn_delete = nullptr;
HWND g_btn_toggle = nullptr;
HWND g_btn_add = nullptr;
HWND g_btn_remove = nullptr;
HWND g_btn_hide = nullptr;
HWND g_btn_quit = nullptr;
HWND g_status = nullptr;
HFONT g_font = nullptr;
HINSTANCE g_inst = nullptr;
YD_SETTINGS_CALLBACK g_cb = nullptr;
bool g_updating = false;
bool g_tray_added = false;
int g_lang = 0;
float g_scale = 1.0f;
std::vector<std::string> g_item_paths;

const UiStrings& ui() {
    return kUi[g_lang == 1 ? 1 : 0];
}

int S(int v) {
    int r = static_cast<int>(v * g_scale + 0.5f);
    return r > 0 ? r : 1;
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

void add_item(HWND list, const std::wstring& text) {
    if (!list) return;
    SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
}

int selected_index(HWND list) {
    if (!list) return -1;
    return static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
}

void set_status_text(const std::wstring& text) {
    if (g_status) SetWindowTextW(g_status, text.c_str());
}

void fire_callback(int action, int index, const std::string& name) {
    if (g_cb) g_cb(action, index, name.empty() ? nullptr : name.c_str());
}

void set_font(HWND h) {
    if (h && g_font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
}

HWND make_control(int id, const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w,
                  int h) {
    HWND child = CreateWindowExW(0, cls, text, style | WS_CHILD | WS_VISIBLE, x, y, w, h, g_hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_inst, nullptr);
    set_font(child);
    return child;
}

void apply_ui_language() {
    const UiStrings& u = ui();
    if (g_hwnd) SetWindowTextW(g_hwnd, u.title);
    if (g_lbl_lang) SetWindowTextW(g_lbl_lang, u.lbl_lang);
    if (g_lbl_theme) SetWindowTextW(g_lbl_theme, u.lbl_theme);
    if (g_lbl_grids) SetWindowTextW(g_lbl_grids, u.lbl_grids);
    if (g_lbl_items) SetWindowTextW(g_lbl_items, u.lbl_items);
    if (g_lbl_hint) SetWindowTextW(g_lbl_hint, u.hint);
    if (g_btn_new) SetWindowTextW(g_btn_new, u.btn_new);
    if (g_btn_rename) SetWindowTextW(g_btn_rename, u.btn_rename);
    if (g_btn_delete) SetWindowTextW(g_btn_delete, u.btn_delete);
    if (g_btn_toggle) SetWindowTextW(g_btn_toggle, u.btn_toggle);
    if (g_btn_add) SetWindowTextW(g_btn_add, u.btn_add);
    if (g_btn_remove) SetWindowTextW(g_btn_remove, u.btn_remove);
    if (g_btn_hide) SetWindowTextW(g_btn_hide, u.btn_hide);
    if (g_btn_quit) SetWindowTextW(g_btn_quit, u.btn_quit);
    if (g_combo_lang) {
        SendMessageW(g_combo_lang, CB_SETCURSEL, static_cast<WPARAM>(g_lang), 0);
    }
    if (g_tray_added && g_hwnd) {
        NOTIFYICONDATAW nid = {};
        nid.cbSize = sizeof(nid);
        nid.hWnd = g_hwnd;
        nid.uID = kTrayId;
        nid.uFlags = NIF_TIP;
        wcscpy_s(nid.szTip, u.tray_tip);
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

void add_selected_item() {
    int grid = selected_index(g_grid_list);
    if (grid < 0) {
        set_status_text(ui().need_grid);
        return;
    }
    wchar_t buf[32768] = {0};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = ui().filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
    ofn.lpstrTitle = ui().btn_add;
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY |
                OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return;

    size_t len = wcslen(buf);
    if (buf[len + 1] == L'\0') {
        std::string path = to_utf8(buf);
        fire_callback(6, grid, path);
        return;
    }
    std::wstring dir(buf, len);
    const wchar_t* p = buf + len + 1;
    while (*p) {
        std::wstring full = dir + L"\\" + p;
        std::string path = to_utf8(full.c_str());
        fire_callback(6, grid, path);
        p += wcslen(p) + 1;
    }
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
    nid.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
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

void create_controls(HWND hwnd) {
    const UiStrings& u = ui();

    // Language + theme section
    g_lbl_lang = make_control(0, L"STATIC", u.lbl_lang, SS_LEFT, S(16), S(18), S(90), S(20));
    g_combo_lang = make_control(IDC_COMBO_LANG, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                S(110), S(14), S(180), S(140));
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"简体中文"));
    SendMessageW(g_combo_lang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(g_combo_lang, CB_SETCURSEL, 0, 0);

    g_lbl_theme = make_control(0, L"STATIC", u.lbl_theme, SS_LEFT, S(16), S(54), S(90), S(20));
    g_combo_theme = make_control(IDC_COMBO_THEME, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                 S(110), S(50), S(180), S(160));

    // Grid management section
    make_control(0, L"STATIC", u.grid_mgmt, SS_LEFT, S(16), S(90), S(400), S(22));
    g_lbl_grids = make_control(0, L"STATIC", u.lbl_grids, SS_LEFT, S(16), S(118), S(220), S(18));
    g_lbl_items = make_control(0, L"STATIC", u.lbl_items, SS_LEFT, S(252), S(118), S(492), S(18));

    DWORD list_style = WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS;
    g_grid_list = make_control(IDC_GRID_LIST, L"LISTBOX", L"", list_style, S(16), S(140), S(220),
                               S(238));
    g_item_list = make_control(IDC_ITEM_LIST, L"LISTBOX", L"", list_style, S(252), S(140), S(492),
                               S(238));

    g_edit_title = make_control(IDC_EDIT_TITLE, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER, S(16),
                                S(390), S(220), S(24));

    g_btn_new = make_control(IDC_BTN_NEW, L"BUTTON", u.btn_new, BS_PUSHBUTTON, S(16), S(422), S(104),
                             S(28));
    g_btn_rename = make_control(IDC_BTN_RENAME, L"BUTTON", u.btn_rename, BS_PUSHBUTTON, S(126),
                                S(422), S(110), S(28));
    g_btn_delete = make_control(IDC_BTN_DELETE, L"BUTTON", u.btn_delete, BS_PUSHBUTTON, S(16),
                                S(456), S(104), S(28));
    g_btn_toggle = make_control(IDC_BTN_TOGGLE, L"BUTTON", u.btn_toggle, BS_PUSHBUTTON, S(126),
                                S(456), S(110), S(28));

    g_btn_add = make_control(IDC_BTN_ADD, L"BUTTON", u.btn_add, BS_PUSHBUTTON, S(252), S(422),
                             S(230), S(30));
    g_btn_remove = make_control(IDC_BTN_REMOVE, L"BUTTON", u.btn_remove, BS_PUSHBUTTON, S(492),
                                S(422), S(150), S(30));

    g_lbl_hint = make_control(0, L"STATIC", u.hint, SS_LEFT, S(252), S(458), S(492), S(42));

    g_status = make_control(IDC_STATUS, L"STATIC", L"", SS_LEFT, S(16), S(492), S(728), S(22));

    g_btn_hide = make_control(IDC_BTN_HIDE, L"BUTTON", u.btn_hide, BS_PUSHBUTTON, S(516), S(522),
                              S(112), S(30));
    g_btn_quit = make_control(IDC_BTN_QUIT, L"BUTTON", u.btn_quit, BS_PUSHBUTTON, S(636), S(522),
                              S(108), S(30));
    (void)hwnd;
    apply_ui_language();
}

LRESULT CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE:
            g_hwnd = hwnd;
            create_controls(hwnd);
            tray_add(hwnd);
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wparam);
            int code = HIWORD(wparam);
            int grid = selected_index(g_grid_list);
            switch (id) {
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
                case IDC_GRID_LIST:
                    if (code == LBN_SELCHANGE && !g_updating && grid >= 0) {
                        fire_callback(1, grid, "");
                    }
                    break;
                case IDC_BTN_NEW:
                    fire_callback(2, 0, "");
                    break;
                case IDC_BTN_RENAME: {
                    if (grid < 0) {
                        set_status_text(ui().need_grid);
                        break;
                    }
                    wchar_t buf[256] = {0};
                    GetWindowTextW(g_edit_title, buf, 256);
                    std::string title = to_utf8(buf);
                    if (title.empty()) {
                        set_status_text(ui().empty_title);
                        break;
                    }
                    fire_callback(3, grid, title);
                    break;
                }
                case IDC_BTN_DELETE: {
                    if (grid < 0) {
                        set_status_text(ui().need_grid);
                        break;
                    }
                    wchar_t edit[256] = {0};
                    GetWindowTextW(g_edit_title, edit, 256);
                    wchar_t text[1024] = {0};
                    swprintf_s(text, ui().confirm_delete, edit);
                    if (MessageBoxW(hwnd, text, ui().delete_caption,
                                    MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        fire_callback(4, grid, "");
                    }
                    break;
                }
                case IDC_BTN_TOGGLE:
                    if (grid >= 0) {
                        fire_callback(5, grid, "");
                    } else {
                        set_status_text(ui().need_grid);
                    }
                    break;
                case IDC_BTN_ADD:
                    add_selected_item();
                    break;
                case IDC_BTN_REMOVE: {
                    int item = selected_index(g_item_list);
                    if (grid < 0) {
                        set_status_text(ui().need_grid);
                    } else if (item < 0 ||
                               static_cast<size_t>(item) >= g_item_paths.size()) {
                        set_status_text(ui().need_item);
                    } else {
                        fire_callback(7, grid, g_item_paths[static_cast<size_t>(item)]);
                    }
                    break;
                }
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
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(30, 30, 30));
            return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
        }
        case WM_SYSCOMMAND:
            if ((wparam & 0xFFF0) == SC_MINIMIZE) {
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }
            break;
        case WM_CLOSE:
            // 关闭按钮 = 最小化到托盘；真正退出走托盘/退出按钮。
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            tray_remove(hwnd);
            g_hwnd = nullptr;
            g_lbl_lang = g_lbl_theme = g_lbl_grids = g_lbl_items = g_lbl_hint = nullptr;
            g_combo_lang = g_combo_theme = nullptr;
            g_grid_list = g_item_list = g_edit_title = nullptr;
            g_btn_new = g_btn_rename = g_btn_delete = g_btn_toggle = nullptr;
            g_btn_add = g_btn_remove = g_btn_hide = g_btn_quit = nullptr;
            g_status = nullptr;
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

    g_inst = GetModuleHandleW(nullptr);
    {
        HDC dc = GetDC(nullptr);
        int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
        if (dc) ReleaseDC(nullptr, dc);
        g_scale = dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
        if (g_scale < 1.0f) g_scale = 1.0f;
    }
    g_font = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");

    WNDCLASSW wc = {};
    wc.lpfnWndProc = settings_proc;
    wc.hInstance = g_inst;
    wc.lpszClassName = kClassName;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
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
    if (g_font) {
        DeleteObject(g_font);
        g_font = nullptr;
    }
}

int yd_settings_set_callback(YD_SETTINGS_CALLBACK callback) {
    g_cb = callback;
    return 1;
}

void yd_settings_begin_update(void) {
    g_updating = true;
    if (g_combo_theme) SendMessageW(g_combo_theme, CB_RESETCONTENT, 0, 0);
    if (g_grid_list) SendMessageW(g_grid_list, LB_RESETCONTENT, 0, 0);
    if (g_item_list) SendMessageW(g_item_list, LB_RESETCONTENT, 0, 0);
    g_item_paths.clear();
}

void yd_settings_add_theme(const char* label) {
    if (!g_combo_theme) return;
    std::wstring text = to_wide(label);
    SendMessageW(g_combo_theme, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
}

void yd_settings_add_grid(const char* label) {
    add_item(g_grid_list, to_wide(label));
}

void yd_settings_add_item(const char* label, const char* path) {
    g_item_paths.push_back(path ? path : "");
    add_item(g_item_list, to_wide(label));
}

void yd_settings_select_grid(int index) {
    if (!g_grid_list) return;
    SendMessageW(g_grid_list, LB_SETCURSEL,
                 static_cast<WPARAM>(static_cast<INT_PTR>(index < 0 ? -1 : index)), 0);
}

void yd_settings_set_title_text(const char* title) {
    if (g_edit_title) SetWindowTextW(g_edit_title, to_wide(title).c_str());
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

void yd_settings_end_update(void) {
    g_updating = false;
}

void yd_settings_set_status(const char* text) {
    set_status_text(to_wide(text));
}

}  // extern "C"
