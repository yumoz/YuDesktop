/*
 * YuDesktop native layer (Windows x64).
 * App-level helpers: DPI awareness, single instance guard, message loop.
 */

#include "yudesktop_native.h"

#include <windows.h>

extern "C" {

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

}  // extern "C"
