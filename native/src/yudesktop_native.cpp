/*
 * YuDesktop native layer (Windows x64).
 * Handles: desktop path, directory enumeration, .lnk target resolution, file move + Explorer refresh.
 */

#include "yudesktop_native.h"

#include <windows.h>
#include <shlobj.h>
#include <objidl.h>
#include <knownfolders.h>

#include <filesystem>
#include <string>
#include <cstdlib>
#include <cstring>

namespace fs = std::filesystem;

namespace {

/* UTF-8 <-> UTF-16 conversion */
std::wstring utf8_to_wide(const char* s) {
    if (!s) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), len);
    out.resize(static_cast<size_t>(len - 1));
    return out;
}

char* wide_to_utf8_alloc(const std::wstring& s) {
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return nullptr;
    char* out = static_cast<char*>(std::malloc(static_cast<size_t>(len)));
    if (!out) return nullptr;
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, out, len, nullptr, nullptr);
    return out;
}

char* utf8_alloc(const std::string& s) {
    char* out = static_cast<char*>(std::malloc(s.size() + 1));
    if (!out) return nullptr;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

}  // namespace

extern "C" {

int yd_desktop_dir(char** out_target) {
    if (!out_target) return 0;
    *out_target = nullptr;
    PWSTR path = nullptr;
    HRESULT hr = SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &path);
    if (FAILED(hr) || !path) return 0;
    std::wstring wide(path);
    CoTaskMemFree(path);
    *out_target = wide_to_utf8_alloc(wide);
    return *out_target ? 1 : 0;
}

int yd_enum_items(const char* directory, YD_ITEM_CALLBACK callback, void* user_data) {
    if (!directory || !callback) return -1;
    std::error_code ec;
    fs::path dir(utf8_to_wide(directory));
    if (!fs::is_directory(dir, ec)) return -1;

    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        std::string name = entry.path().filename().string();
        if (name == "desktop.ini" || name == "thumbs.db") continue;

#ifdef _WIN32
        std::wstring wide = entry.path().wstring();
        std::string utf8;
        int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            utf8.resize(static_cast<size_t>(len - 1));
            WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, utf8.data(), len, nullptr, nullptr);
        }
#else
        std::string utf8 = entry.path().string();
#endif
        int is_shortcut = entry.path().extension() == ".lnk" ? 1 : 0;
        callback(utf8.c_str(), is_shortcut, user_data);
        ++count;
    }
    return count;
}

int yd_resolve_shortcut(const char* shortcut_path, char** out_target) {
    if (!shortcut_path || !out_target) return 0;
    *out_target = nullptr;

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool need_uninit = SUCCEEDED(hr);

    IShellLinkW* link = nullptr;
    hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                          IID_IShellLinkW, reinterpret_cast<void**>(&link));
    if (SUCCEEDED(hr)) {
        IPersistFile* persist = nullptr;
        hr = link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
        if (SUCCEEDED(hr)) {
            std::wstring wide = utf8_to_wide(shortcut_path);
            hr = persist->Load(wide.c_str(), STGM_READ);
            if (SUCCEEDED(hr)) {
                wchar_t buffer[MAX_PATH] = {0};
                WIN32_FIND_DATAW find_data = {};
                hr = link->GetPath(buffer, MAX_PATH, &find_data, SLGP_UNCPRIORITY);
                if (SUCCEEDED(hr) && buffer[0]) {
                    *out_target = wide_to_utf8_alloc(buffer);
                }
            }
            persist->Release();
        }
        link->Release();
    }
    if (need_uninit) CoUninitialize();
    return *out_target ? 1 : 0;
}

int yd_move_item(const char* from, const char* to) {
    if (!from || !to) return ERROR_INVALID_PARAMETER;
    std::error_code ec;
    fs::path src(utf8_to_wide(from));
    fs::path dst(utf8_to_wide(to));

    if (!fs::exists(src, ec)) return ERROR_FILE_NOT_FOUND;

    fs::create_directories(dst.parent_path(), ec);
    if (ec) return ec.value();

    /* Append _1, _2 ... when destination already exists */
    if (fs::exists(dst, ec)) {
        fs::path stem = dst.stem();
        fs::path ext = dst.extension();
        for (int i = 1; i < 1000; ++i) {
            fs::path candidate = dst.parent_path() / (stem.wstring() + L"_" + std::to_wstring(i) + ext.wstring());
            if (!fs::exists(candidate, ec)) {
                dst = candidate;
                break;
            }
        }
    }

    fs::rename(src, dst, ec);
    if (ec) return ec.value();

    /* Notify Explorer to refresh desktop */
    std::wstring parent = dst.parent_path().wstring();
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, parent.c_str(), nullptr);
    return 0;
}

void yd_free_string(char* s) {
    std::free(s);
}

}  // extern "C"
