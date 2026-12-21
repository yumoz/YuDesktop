/*
 * YuDesktop sticky note windows.
 * Small borderless note windows with a title strip (drag to move, close button)
 * and a multiline edit control. Rust owns the note list and syncs it here.
 */

#include "yudesktop_native.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <string>
#include <vector>

namespace {

const wchar_t kNoteClass[] = L"YuDesktopNote";
const int kTitleH96 = 28;
const int kCloseW96 = 24;
const int kEditId = 1001;
const UINT_PTR kTimerText = 1;

struct NoteWindow {
    std::string id;
    std::string synced_text;
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    bool suppress = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

std::vector<NoteWindow*> g_notes;
YD_NOTE_CALLBACK g_note_cb = nullptr;
int g_note_lang = 0;
float g_scale = 1.0f;
HFONT g_title_font = nullptr;
HFONT g_edit_font = nullptr;
HBRUSH g_bg_brush = nullptr;
HBRUSH g_title_brush = nullptr;
bool g_class_registered = false;

int S(int v) {
    int r = static_cast<int>(v * g_scale + 0.5f);
    return r > 0 ? r : 1;
}

std::wstring to_wide(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (n <= 1) return std::wstring();
    std::wstring w(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w.data(), n);
    return w;
}

std::string to_utf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return std::string();
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, s.data(), n, nullptr, nullptr);
    return s;
}

NoteWindow* find_by_hwnd(HWND hwnd) {
    for (auto* n : g_notes) {
        if (n && n->hwnd == hwnd) return n;
    }
    return nullptr;
}

NoteWindow* find_by_id(const std::string& id) {
    for (auto* n : g_notes) {
        if (n && n->id == id) return n;
    }
    return nullptr;
}

std::wstring edit_text(HWND edit) {
    if (!edit) return std::wstring();
    int len = GetWindowTextLengthW(edit);
    if (len <= 0) return std::wstring();
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    int got = GetWindowTextW(edit, buf.data(), len + 1);
    if (got < 0) got = 0;
    buf.resize(static_cast<size_t>(got));
    return buf;
}

void layout_edit(NoteWindow* n) {
    if (!n || !n->hwnd || !n->edit) return;
    RECT rc = {};
    GetClientRect(n->hwnd, &rc);
    int th = S(kTitleH96);
    int w = (rc.right - rc.left) - 4;
    int h = (rc.bottom - rc.top) - th - 2;
    if (w < 10) w = 10;
    if (h < 10) h = 10;
    MoveWindow(n->edit, 2, th, w, h, TRUE);
}

void set_edit_text(NoteWindow* n, const std::wstring& text) {
    if (!n || !n->edit) return;
    n->suppress = true;
    SetWindowTextW(n->edit, text.c_str());
    n->suppress = false;
}

LRESULT CALLBACK note_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

void register_class() {
    if (g_class_registered) return;
    HDC screen = GetDC(nullptr);
    int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    g_scale = dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
    if (g_scale < 1.0f) g_scale = 1.0f;

    g_bg_brush = CreateSolidBrush(RGB(255, 248, 196));
    g_title_brush = CreateSolidBrush(RGB(250, 229, 138));
    g_title_font = CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    g_edit_font = CreateFontW(-S(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");

    WNDCLASSW wc = {};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = note_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = g_bg_brush;
    wc.lpszClassName = kNoteClass;
    RegisterClassW(&wc);
    g_class_registered = true;
}

HWND create_note_window(NoteWindow* n) {
    register_class();
    int w = n->right - n->left;
    int h = n->bottom - n->top;
    if (w < 100) w = S(260);
    if (h < 80) h = S(200);
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kNoteClass, L"", WS_POPUP | WS_VISIBLE, n->left,
                                n->top, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), n);
    return hwnd;
}

LRESULT CALLBACK note_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    NoteWindow* n = reinterpret_cast<NoteWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CREATE: {
            n = reinterpret_cast<NoteWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (!n) return -1;
            n->hwnd = hwnd;
            n->edit = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditId)),
                GetModuleHandleW(nullptr), nullptr);
            if (n->edit) {
                SendMessageW(n->edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_edit_font), TRUE);
            }
            set_edit_text(n, to_wide(n->synced_text));
            layout_edit(n);
            return 0;
        }
        case WM_SIZE:
            layout_edit(n);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int th = S(kTitleH96);
            int cw = S(kCloseW96);
            FillRect(dc, &rc, g_bg_brush);
            RECT title_rc = {0, 0, rc.right, th};
            FillRect(dc, &title_rc, g_title_brush);
            // Thin border
            RECT top = {0, 0, rc.right, 1};
            RECT bottom = {0, rc.bottom - 1, rc.right, rc.bottom};
            RECT left = {0, 0, 1, rc.bottom};
            RECT right = {rc.right - 1, 0, rc.right, rc.bottom};
            HBRUSH border = CreateSolidBrush(RGB(226, 196, 110));
            FillRect(dc, &top, border);
            FillRect(dc, &bottom, border);
            FillRect(dc, &left, border);
            FillRect(dc, &right, border);
            DeleteObject(border);

            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(96, 74, 20));
            HFONT old = static_cast<HFONT>(SelectObject(dc, g_title_font));
            const wchar_t* title = g_note_lang == 1 ? L"Note" : L"便签";
            RECT text_rc = {S(8), 0, rc.right - cw, th};
            DrawTextW(dc, title, -1, &text_rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

            RECT close_rc = {rc.right - cw, 0, rc.right, th};
            DrawTextW(dc, L"\x00D7", -1, &close_rc,
                      DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
            SelectObject(dc, old);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCHITTEST: {
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            ScreenToClient(hwnd, &pt);
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int th = S(kTitleH96);
            if (pt.y >= 0 && pt.y < th) {
                if (pt.x >= rc.right - S(kCloseW96)) return HTCLIENT;
                return HTCAPTION;
            }
            return HTCLIENT;
        }
        case WM_LBUTTONUP: {
            POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            int th = S(kTitleH96);
            if (pt.y >= 0 && pt.y < th && pt.x >= rc.right - S(kCloseW96)) {
                if (n && g_note_cb) g_note_cb(n->id.c_str(), 3, 0, 0, 0, 0, nullptr);
            }
            return 0;
        }
        case WM_EXITSIZEMOVE: {
            RECT wr = {};
            if (GetWindowRect(hwnd, &wr) && n) {
                n->left = wr.left;
                n->top = wr.top;
                n->right = wr.right;
                n->bottom = wr.bottom;
                if (g_note_cb) {
                    g_note_cb(n->id.c_str(), 1, wr.left, wr.top, wr.right, wr.bottom, nullptr);
                }
            }
            return 0;
        }
        case WM_COMMAND: {
            if (LOWORD(wparam) == kEditId && HIWORD(wparam) == EN_CHANGE) {
                if (n && !n->suppress) {
                    SetTimer(hwnd, kTimerText, 500, nullptr);
                }
            }
            return 0;
        }
        case WM_TIMER: {
            if (wparam == kTimerText) {
                KillTimer(hwnd, kTimerText);
                if (n && n->edit && !n->suppress) {
                    std::string text = to_utf8(edit_text(n->edit));
                    if (text != n->synced_text) {
                        n->synced_text = text;
                        if (g_note_cb) {
                            g_note_cb(n->id.c_str(), 2, 0, 0, 0, 0, text.c_str());
                        }
                    }
                }
                return 0;
            }
            break;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, RGB(50, 44, 20));
            SetBkColor(dc, RGB(255, 248, 196));
            return reinterpret_cast<LRESULT>(g_bg_brush);
        }
        case WM_CLOSE:
            if (n && g_note_cb) g_note_cb(n->id.c_str(), 3, 0, 0, 0, 0, nullptr);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, kTimerText);
            if (n) {
                n->hwnd = nullptr;
                n->edit = nullptr;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace

extern "C" {

int yd_notes_set_callback(YD_NOTE_CALLBACK callback) {
    g_note_cb = callback;
    return 1;
}

int yd_notes_sync(const YD_NOTE* notes, int count) {
    register_class();

    // Destroy windows that are no longer present.
    for (size_t i = 0; i < g_notes.size();) {
        NoteWindow* n = g_notes[i];
        bool keep = false;
        if (n && notes) {
            for (int j = 0; j < count; ++j) {
                if (notes[j].id && n->id == notes[j].id) {
                    keep = true;
                    break;
                }
            }
        }
        if (!keep) {
            if (n->hwnd) DestroyWindow(n->hwnd);
            delete n;
            g_notes.erase(g_notes.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
    }

    // Create or update windows.
    for (int j = 0; j < count; ++j) {
        const YD_NOTE& src = notes[j];
        if (!src.id || !*src.id) continue;
        NoteWindow* n = find_by_id(src.id);
        if (!n) {
            n = new NoteWindow();
            n->id = src.id;
            n->left = src.left;
            n->top = src.top;
            n->right = src.right;
            n->bottom = src.bottom;
            n->synced_text = src.text ? src.text : "";
            create_note_window(n);
            if (!n->hwnd) {
                delete n;
                continue;
            }
            g_notes.push_back(n);
            continue;
        }
        const bool rect_changed =
            n->left != src.left || n->top != src.top || n->right != src.right ||
            n->bottom != src.bottom;
        if (rect_changed) {
            n->left = src.left;
            n->top = src.top;
            n->right = src.right;
            n->bottom = src.bottom;
            if (n->hwnd) {
                SetWindowPos(n->hwnd, nullptr, n->left, n->top, n->right - n->left,
                             n->bottom - n->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        const std::string text = src.text ? src.text : "";
        if (text != n->synced_text) {
            n->synced_text = text;
            set_edit_text(n, to_wide(text));
        }
    }
    return 1;
}

void yd_notes_destroy_all(void) {
    for (NoteWindow* n : g_notes) {
        if (n) {
            if (n->hwnd) DestroyWindow(n->hwnd);
            delete n;
        }
    }
    g_notes.clear();
}

int yd_notes_set_language(int lang) {
    g_note_lang = lang == 1 ? 1 : 0;
    for (NoteWindow* n : g_notes) {
        if (n && n->hwnd) InvalidateRect(n->hwnd, nullptr, TRUE);
    }
    return 1;
}

}  // extern "C"
