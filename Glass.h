#pragma once

// Windows 11's XAML taskbar has its own background brush. Applying window
// opacity to Shell_TrayWnd also fades text and icons. Leave the brush and
// XAML diagnostics entirely to the user's existing TranslucentTB instance.
// All queries below are synchronous: use at startup / in menus, not per frame.
#include <windows.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <string>
#include <string_view>

namespace edge::glass {

inline constexpr wchar_t family[] = L"28017CharlesMilette.TranslucentTB_v826wp6bftszj";

inline bool running() noexcept {
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return false;
    HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    bool found = false;
    for (BOOL ok = Process32FirstW(list, &p); ok; ok = Process32NextW(list, &p)) {
        DWORD sid = 0;
        if (lstrcmpiW(p.szExeFile, L"TranslucentTB.exe") == 0 &&
            ProcessIdToSessionId(p.th32ProcessID, &sid) && sid == session) {
            found = true;
            break;
        }
    }
    CloseHandle(list);
    return found;
}

inline bool installed() noexcept {
    UINT32 count = 0, chars = 0;
    const LONG result = GetPackagesByPackageFamily(family, &count, nullptr, &chars, nullptr);
    return result == ERROR_INSUFFICIENT_BUFFER && count != 0;
}

namespace detail {
inline std::wstring settingsPath() {
    wchar_t dir[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, dir)))
        return {};
    return std::wstring(dir) + L"\\Packages\\" + family + L"\\RoamingState\\settings.json";
}

inline bool launch(const wchar_t* target, const wchar_t* params = nullptr) noexcept {
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpVerb = L"open";
    info.lpFile = target;
    info.lpParameters = params;
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) != FALSE;
}

// TTB settings are JSON with comments. Inspect only the top-level appearance
// objects and their immediate fields. Never rewrite or normalize the file.
using View = std::string_view;
inline void skip(View& s) {
    for (;;) {
        const auto i = s.find_first_not_of(" \t\r\n");
        if (i == View::npos) { s = {}; return; }
        s.remove_prefix(i);
        if (s.starts_with("//")) {
            const auto end = s.find('\n');
            if (end == View::npos) { s = {}; return; }
            s.remove_prefix(end + 1);
        } else if (s.starts_with("/*")) {
            const auto end = s.find("*/", 2);
            if (end == View::npos) { s = {}; return; }
            s.remove_prefix(end + 2);
        } else return;
    }
}

inline View takeValue(View& s) {
    skip(s);
    const auto start = s;
    unsigned depth = 0;
    while (!s.empty()) {
        if (s.front() == '"') {
            s.remove_prefix(1);
            while (!s.empty() && s.front() != '"') {
                if (s.front() == '\\') s.remove_prefix(1);
                if (s.empty()) return {};
                s.remove_prefix(1);
            }
            if (s.empty()) return {};
            s.remove_prefix(1);
        } else if (s.front() == '{' || s.front() == '[') {
            ++depth;
            s.remove_prefix(1);
        } else if (s.front() == '}' || s.front() == ']') {
            if (!depth) return {};
            --depth;
            s.remove_prefix(1);
        } else if (depth) {
            if (s.starts_with("//") || s.starts_with("/*")) skip(s);
            else s.remove_prefix(1);
        } else {
            const auto end = s.find_first_of(",}] \r\n\t/");
            if (end == View::npos || !end) return {};
            s.remove_prefix(end);
        }
        if (depth == 0) return start.substr(0, start.size() - s.size());
    }
    return {};
}

inline View member(View obj, View name) {
    skip(obj);
    if (!obj.starts_with('{')) return {};
    obj.remove_prefix(1);
    while (!obj.empty()) {
        const auto key = takeValue(obj);
        skip(obj);
        if (key.size() < 2 || !key.starts_with('"') || !obj.starts_with(':')) return {};
        obj.remove_prefix(1);
        const auto value = takeValue(obj);
        if (key.substr(1, key.size() - 2) == name) return value;
        skip(obj);
        if (!obj.starts_with(',')) return {};
        obj.remove_prefix(1);
    }
    return {};
}

inline bool clearProfile(View file) {
    if (file.starts_with("\xef\xbb\xbf")) file.remove_prefix(3);
    const auto obj = takeValue(file);
    for (auto name : {"desktop_appearance", "visible_window_appearance",
                      "maximized_window_appearance", "start_opened_appearance",
                      "search_opened_appearance", "task_view_opened_appearance",
                      "battery_saver_appearance"}) {
        const auto profile = member(obj, name);
        if (View(name) != "desktop_appearance" &&
            member(profile, "enabled") != "true") continue;
        if (member(profile, "accent") != "\"clear\"" ||
            member(profile, "show_line") != "false") return false;
        const auto color = member(profile, "color");
        if (!color.empty() && color != "\"#00000000\"") return false;
    }
    return true;
}
} // namespace detail

// Reports saved appearance defaults, not the actual pixels on screen.
inline bool isClear() {
    const auto path = detail::settingsPath();
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr) ||
        attr.nFileSizeHigh || !attr.nFileSizeLow || attr.nFileSizeLow > 1024 * 1024)
        return false;
    std::string contents(attr.nFileSizeLow, '\0');
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD read = 0;
    const BOOL ok = ReadFile(file, contents.data(), attr.nFileSizeLow, &read, nullptr);
    CloseHandle(file);
    return ok && read == attr.nFileSizeLow && detail::clearProfile(contents);
}

inline bool canEdit() {
    const DWORD attrs = GetFileAttributesW(detail::settingsPath().c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

// A true result means the provider was active or Windows accepted activation.
// Launch only the installed Store app by AUMID. Never search PATH for a binary.
inline bool ensure() {
    if (running()) return true;
    if (!installed()) return false;
    const auto target = std::wstring(L"shell:AppsFolder\\") + family + L"!TranslucentTB";
    return detail::launch(target.c_str());
}

inline bool openSettings() {
    if (!canEdit()) return false;
    wchar_t sys[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const auto editor = std::wstring(sys) + L"\\notepad.exe";
    const auto args = L"\"" + detail::settingsPath() + L"\"";
    return detail::launch(editor.c_str(), args.c_str());
}

} // namespace edge::glass
