/*
 * YuDesktop desktop icon position control (Windows x64).
 * Cross-process SysListView32 access via LVM messages.
 * Never hides icons, never moves files -- only display positions.
 */

#include "yudesktop_native.h"

#include <windows.h>
#include <commctrl.h>

#include <cstring>
#include <string>

namespace {

HWND g_listview = nullptr;

/* Find the SysListView32 that hosts desktop icons.
 * Win10: Progman > SHELLDLL_DefView > SysListView32
 * Win11: may be under a WorkerW sibling of Progman. */
HWND find_listview() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;

    HWND defview = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND listview = defview ? FindWindowExW(defview, nullptr, L"SysListView32", nullptr) : nullptr;
    if (listview) return listview;

    /* Walk WorkerW windows */
    HWND worker = nullptr;
    while ((worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr)) != nullptr) {
        defview = FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
        if (defview) {
            listview = FindWindowExW(defview, nullptr, L"SysListView32", nullptr);
            if (listview) return listview;
        }
    }
    return nullptr;
}

HWND ensure_listview() {
    if (g_listview && IsWindow(g_listview)) return g_listview;
    g_listview = find_listview();
    return g_listview;
}

/* RAII for cross-process memory. */
struct RemoteMem {
    HANDLE process;
    LPVOID addr;
    SIZE_T size;
    RemoteMem(HANDLE p, SIZE_T s) : process(p), addr(nullptr), size(s) {
        if (process) addr = VirtualAllocEx(process, nullptr, s, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    }
    ~RemoteMem() {
        if (addr && process) VirtualFreeEx(process, addr, 0, MEM_RELEASE);
    }
    bool ok() const { return addr != nullptr; }
};

/* Open the process owning the desktop ListView. */
HANDLE open_desktop_process(DWORD* out_pid) {
    HWND lv = ensure_listview();
    if (!lv) return nullptr;
    DWORD pid = 0;
    GetWindowThreadProcessId(lv, &pid);
    if (out_pid) *out_pid = pid;
    if (!pid) return nullptr;
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION, FALSE, pid);
    return h;
}

/* Read an icon's name via LVM_GETITEMTEXT (cross-process). */
bool get_item_text(HANDLE proc, HWND lv, int index, char* out, size_t out_size) {
    if (!out || out_size == 0) return false;

    LVITEMW item = {};
    item.mask = LVIF_TEXT;
    item.iItem = index;
    item.iSubItem = 0;
    item.cchTextMax = 260;

    RemoteMem text_mem(proc, sizeof(wchar_t) * 260);
    RemoteMem item_mem(proc, sizeof(LVITEMW));
    if (!text_mem.ok() || !item_mem.ok()) return false;

    item.pszText = static_cast<LPWSTR>(text_mem.addr);
    WriteProcessMemory(proc, item_mem.addr, &item, sizeof(LVITEMW), nullptr);

    LRESULT ok = SendMessageW(lv, LVM_GETITEMTEXTW, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(item_mem.addr));
    if (!ok) return false;

    wchar_t wide[260] = {0};
    if (!ReadProcessMemory(proc, text_mem.addr, wide, sizeof(wide), nullptr)) return false;

    int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, static_cast<int>(out_size), nullptr, nullptr);
    return len > 0;
}

/* Read an icon's position via LVM_GETITEMPOSITION (cross-process). */
bool get_item_point(HANDLE proc, HWND lv, int index, int* x, int* y) {
    RemoteMem point_mem(proc, sizeof(POINT));
    if (!point_mem.ok()) return false;

    LRESULT ok = SendMessageW(lv, LVM_GETITEMPOSITION, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(point_mem.addr));
    if (!ok) return false;

    POINT pt = {0, 0};
    if (!ReadProcessMemory(proc, point_mem.addr, &pt, sizeof(POINT), nullptr)) return false;
    *x = pt.x;
    *y = pt.y;
    return true;
}

}  // namespace

extern "C" {

int yd_find_desktop_listview(void) {
    return ensure_listview() ? 1 : 0;
}

int yd_enum_desktop_items(YD_DESKTOP_ITEM* out_items, int capacity) {
    HWND lv = ensure_listview();
    if (!lv || !out_items || capacity <= 0) return -1;

    DWORD pid = 0;
    HANDLE proc = open_desktop_process(&pid);
    if (!proc) return -1;

    int count = static_cast<int>(SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0));
    int written = 0;
    for (int i = 0; i < count && written < capacity; ++i) {
        YD_DESKTOP_ITEM item = {};
        if (!get_item_text(proc, lv, i, item.name, sizeof(item.name))) continue;
        if (!get_item_point(proc, lv, i, &item.x, &item.y)) continue;
        out_items[written++] = item;
    }

    CloseHandle(proc);
    return written;
}

int yd_get_item_pos(const char* name, int* out_x, int* out_y) {
    HWND lv = ensure_listview();
    if (!lv || !name || !out_x || !out_y) return 0;

    DWORD pid = 0;
    HANDLE proc = open_desktop_process(&pid);
    if (!proc) return 0;

    int count = static_cast<int>(SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0));
    int found = 0;
    for (int i = 0; i < count; ++i) {
        char buf[260] = {0};
        if (!get_item_text(proc, lv, i, buf, sizeof(buf))) continue;
        if (std::strcmp(buf, name) == 0) {
            found = get_item_point(proc, lv, i, out_x, out_y) ? 1 : 0;
            break;
        }
    }

    CloseHandle(proc);
    return found;
}

int yd_set_item_pos(const char* name, int x, int y) {
    HWND lv = ensure_listview();
    if (!lv || !name) return 0;

    DWORD pid = 0;
    HANDLE proc = open_desktop_process(&pid);
    if (!proc) return 0;

    int count = static_cast<int>(SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0));
    int found = 0;
    for (int i = 0; i < count; ++i) {
        char buf[260] = {0};
        if (!get_item_text(proc, lv, i, buf, sizeof(buf))) continue;
        if (std::strcmp(buf, name) == 0) {
            /* LVM_SETITEMPOSITION: lParam = MAKELPARAM(x, y), no cross-process memory needed */
            SendMessageW(lv, LVM_SETITEMPOSITION, static_cast<WPARAM>(i), MAKELPARAM(x, y));
            found = 1;
            break;
        }
    }

    CloseHandle(proc);
    return found;
}

int yd_snap_to_grid(const char* name, int left, int top, int right, int bottom,
                    int cell_w, int cell_h) {
    if (!name || cell_w <= 0 || cell_h <= 0 || right <= left || bottom <= top) return 0;

    HWND lv = ensure_listview();
    if (!lv) return 0;

    DWORD pid = 0;
    HANDLE proc = open_desktop_process(&pid);
    if (!proc) return 0;

    int count = static_cast<int>(SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0));
    int found = 0;
    int cols = (right - left) / cell_w;
    if (cols < 1) cols = 1;

    for (int i = 0; i < count && !found; ++i) {
        char buf[260] = {0};
        if (!get_item_text(proc, lv, i, buf, sizeof(buf))) continue;
        if (std::strcmp(buf, name) != 0) continue;

        /* Find first free cell inside rect */
        for (int slot = 0; slot < cols * ((bottom - top) / cell_h + 1); ++slot) {
            int col = slot % cols;
            int row = slot / cols;
            int cell_x = left + col * cell_w;
            int cell_y = top + row * cell_h;
            if (cell_x + cell_w > right || cell_y + cell_h > bottom) continue;

            /* Check if cell occupied */
            bool occupied = false;
            for (int j = 0; j < count; ++j) {
                if (j == i) continue;
                int ox = 0, oy = 0;
                if (!get_item_point(proc, lv, j, &ox, &oy)) continue;
                if (ox >= cell_x && ox < cell_x + cell_w && oy >= cell_y && oy < cell_y + cell_h) {
                    occupied = true;
                    break;
                }
            }
            if (!occupied) {
                SendMessageW(lv, LVM_SETITEMPOSITION, static_cast<WPARAM>(i), MAKELPARAM(cell_x, cell_y));
                found = 1;
                break;
            }
        }
        break;
    }

    CloseHandle(proc);
    return found;
}

}  // extern "C"
