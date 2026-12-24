/*
 * YuDesktop native layer (Windows x64).
 * App-level helpers: DPI awareness, single instance guard, message loop.
 */

#include "yudesktop_native.h"

#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <cstdlib>
#include <string>
#include <vector>

extern "C" {

int yd_desktop_dir(char** out_path) {
    if (!out_path) return 0;
    *out_path = nullptr;
    PWSTR path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path);
    if (FAILED(hr) || !path) return 0;
    std::wstring wide(path);
    CoTaskMemFree(path);
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return 0;
    char* out = static_cast<char*>(std::malloc(static_cast<size_t>(len)));
    if (!out) return 0;
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, out, len, nullptr, nullptr);
    *out_path = out;
    return 1;
}

void yd_free_string(char* s) {
    std::free(s);
}

void yd_init_dpi_awareness(void) {
    /* PerMonitorV2 = -4: makes all screen/metrics coordinates use real
     * physical pixels so grid positions match the desktop. */
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL(WINAPI * SetDpiCtx)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtx>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            if (fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;
        }
    }
    SetProcessDPIAware();
}

int yd_single_instance_acquire(void) {
    /* Keep this mutex handle open for the process lifetime (intentional leak). */
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\YuDesktopSingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        /* Bring the existing settings window to front */
        HWND existing = FindWindowW(L"YuDesktopSettings", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOWNORMAL);
            SetForegroundWindow(existing);
        }
        return 0;
    }
    return 1;
}

int yd_run_message_loop(void) {
    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 1;
}

void yd_quit_message_loop(void) {
    PostQuitMessage(0);
}

namespace {

struct MonitorEntry {
    RECT rc;
    bool primary;
};

BOOL CALLBACK monitor_rect_proc(HMONITOR mon, HDC, LPRECT, LPARAM lparam) {
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        auto* list = reinterpret_cast<std::vector<MonitorEntry>*>(lparam);
        list->push_back({mi.rcMonitor, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
    }
    return TRUE;
}

}  // namespace

int yd_monitor_rects(int* out_xywh, int capacity) {
    if (!out_xywh || capacity <= 0) return 0;
    std::vector<MonitorEntry> list;
    EnumDisplayMonitors(nullptr, nullptr, monitor_rect_proc, reinterpret_cast<LPARAM>(&list));
    int n = 0;
    for (int pass = 0; pass < 2; ++pass) {
        const bool want_primary = pass == 0;
        for (const auto& m : list) {
            if (m.primary != want_primary) continue;
            if (n >= capacity) return n;
            out_xywh[n * 4 + 0] = m.rc.left;
            out_xywh[n * 4 + 1] = m.rc.top;
            out_xywh[n * 4 + 2] = m.rc.right - m.rc.left;
            out_xywh[n * 4 + 3] = m.rc.bottom - m.rc.top;
            ++n;
        }
    }
    return n;
}

namespace {

const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t kRunValue[] = L"YuDesktop";

bool current_exe_path(std::wstring& out) {
    wchar_t buf[4096] = {0};
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) return false;
    out.assign(buf, n);
    return true;
}

}  // namespace

int yd_autostart_is_enabled(void) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
    DWORD type = 0;
    DWORD size = 0;
    LONG r = RegQueryValueExW(key, kRunValue, nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return (r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0) ? 1 : 0;
}

int yd_autostart_set(int enable) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return 0;
    }
    LONG r = ERROR_SUCCESS;
    if (enable) {
        std::wstring exe;
        if (!current_exe_path(exe)) {
            RegCloseKey(key);
            return 0;
        }
        /* --autostart tells the app this launch comes from the Run key, so it
         * starts hidden in the system tray instead of popping the settings. */
        std::wstring cmd = L"\"" + exe + L"\" --autostart";
        r = RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(key, kRunValue);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return r == ERROR_SUCCESS ? 1 : 0;
}

}  // extern "C"
