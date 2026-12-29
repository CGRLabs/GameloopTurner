#include "glt/core/paths.hpp"

#include "glt/core/settings.hpp"
#include "glt/core/strings.hpp"

#include <windows.h>
#include <shlobj.h>
#include <winsvc.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <vector>

namespace glt::paths {
namespace {

constexpr std::wstring_view kTencentTail = L"Tencent\\GameLoop";

// %APPDATA% (FOLDERID_RoamingAppData).
std::wstring known_folder(const KNOWNFOLDERID& id) {
    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(id, 0, nullptr, &raw))) {
        return {};
    }
    std::wstring out(raw ? raw : L"");
    ::CoTaskMemFree(raw);
    return out;
}

std::wstring env_w(const wchar_t* name) {
    const DWORD n = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return {};
    std::wstring buf(n, L'\0');
    const DWORD got = ::GetEnvironmentVariableW(name, buf.data(), n);
    buf.resize(got);
    return buf;
}

std::wstring read_reg_string(HKEY root, std::wstring_view sub, std::wstring_view value) {
    HKEY k = nullptr;
    if (::RegOpenKeyExW(root, sub.data(), 0, KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS) {
        if (::RegOpenKeyExW(root, sub.data(), 0, KEY_READ, &k) != ERROR_SUCCESS) return {};
    }
    DWORD type = 0, cb = 0;
    if (::RegQueryValueExW(k, std::wstring(value).c_str(), nullptr, &type, nullptr, &cb) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || cb == 0) {
        ::RegCloseKey(k);
        return {};
    }
    std::wstring val(cb / sizeof(wchar_t) + 1, L'\0');
    LONG rc = ::RegQueryValueExW(k, std::wstring(value).c_str(), nullptr, &type,
                                reinterpret_cast<LPBYTE>(val.data()), &cb);
    ::RegCloseKey(k);
    if (rc != ERROR_SUCCESS) return {};
    val.resize(wcslen(val.c_str()));
    if (type == REG_EXPAND_SZ) {
        wchar_t expanded[1024]{};
        const DWORD n = ::ExpandEnvironmentStringsW(val.c_str(), expanded, 1024);
        if (n > 0 && n < 1024) val = expanded;
    }
    return val;
}

void add_unique(std::vector<std::wstring>& list, const std::wstring& item) {
    if (item.empty()) return;
    for (const auto& existing : list) {
        if (str::iequals(existing, item)) return;
    }
    list.push_back(item);
}

// Directory of the GameLoopService image, walked up to the install root
// (<root>\Application\<ver>\GameLoopService.exe). Works on non-system drives
// and custom folders because it comes from the live service registration.
std::wstring install_root_from_service() {
    SC_HANDLE scm = ::OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return {};
    SC_HANDLE svc = ::OpenServiceW(scm, L"GameLoopService", SERVICE_QUERY_CONFIG);
    if (!svc) {
        ::CloseServiceHandle(scm);
        return {};
    }
    DWORD needed = 0;
    ::QueryServiceConfigW(svc, nullptr, 0, &needed);
    std::wstring found;
    if (needed > 0 && ::GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<unsigned char> buf(needed);
        auto* qsc = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf.data());
        if (::QueryServiceConfigW(svc, qsc, needed, &needed) && qsc->lpBinaryPathName) {
            std::wstring p = qsc->lpBinaryPathName;
            while (!p.empty() && p.front() == L'"') p.erase(p.begin());
            const auto endq = p.find(L'"');
            if (endq != std::wstring::npos) p.resize(endq);
            const auto space = p.find(L' ');
            if (space != std::wstring::npos) p.resize(space);

            std::wstring d1 = str::path_parent(p);          // <ver>
            std::wstring d2 = str::path_parent(d1);          // Application
            std::wstring d3 = str::path_parent(d2);          // <root>
            if (str::iequals(str::path_filename(d2), L"Application") &&
                str::dir_exists(d3)) {
                found = d3;
            } else if (str::iequals(str::path_filename(d1), L"Application") &&
                       str::dir_exists(str::path_parent(d1))) {
                found = str::path_parent(d1);
            }
        }
    }
    ::CloseServiceHandle(svc);
    ::CloseServiceHandle(scm);
    return found;
}

std::vector<std::wstring> compute_install_roots() {
    std::vector<std::wstring> roots;

    // 1. User override always comes first when it points to a directory.
    const auto cfg = settings::get();
    if (!cfg.install_root.empty()) {
        const std::wstring norm = normalize_install_root(cfg.install_root);
        if (!norm.empty()) add_unique(roots, norm);
    }

    // 2. Registered GameLoopService binary (authoritative, any drive/layout).
    const std::wstring svc_root = install_root_from_service();
    if (looks_like_install_root(svc_root)) add_unique(roots, svc_root);

    // 3. Registry install paths (HKLM 64/32-bit views + HKCU).
    for (const auto* sub : {L"SOFTWARE\\Tencent\\GameLoop",
                            L"SOFTWARE\\WOW6432Node\\Tencent\\GameLoop"}) {
        for (const auto* val : {L"InstallPath", L"InstallDir", L"Path"}) {
            const std::wstring p = read_reg_string(HKEY_LOCAL_MACHINE, sub, val);
            if (looks_like_install_root(p)) add_unique(roots, p);
        }
    }
    for (const auto* val : {L"InstallPath", L"InstallDir", L"Path"}) {
        const std::wstring p = read_reg_string(HKEY_CURRENT_USER,
                                              L"Software\\Tencent\\GameLoop\\GameLoop", val);
        if (looks_like_install_root(p)) add_unique(roots, p);
    }

    // 4. Uninstall registry DisplayIcon / InstallLocation (in case GameLoop was
    //    moved and service entry is stale). Only adds when valid.
    for (const auto* unsub : {L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                              L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"}) {
        HKEY uk = nullptr;
        if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, unsub, 0, KEY_READ | KEY_WOW64_64KEY, &uk) != ERROR_SUCCESS) {
            continue;
        }
        wchar_t name[256];
        DWORD index = 0;
        while (::RegEnumKeyW(uk, index++, name, 256) == ERROR_SUCCESS) {
            std::wstring_view nm(name);
            if (!str::icontains(str::to_utf8(nm), "gameloop")) continue;
            const std::wstring full = std::wstring(unsub) + L"\\" + name;
            for (const auto* val : {L"InstallLocation", L"DisplayIcon"}) {
                std::wstring v = read_reg_string(HKEY_LOCAL_MACHINE, full, val);
                if (v.empty()) continue;
                if (v.find(L".exe") != std::wstring::npos) v = str::path_parent(v);
                if (looks_like_install_root(v)) add_unique(roots, v);
            }
        }
        ::RegCloseKey(uk);
    }

    // 5. ProgramFiles environment variables + common fixed-drive layouts.
    for (const auto* var : {L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432"}) {
        const std::wstring base = env_w(var);
        if (base.empty()) continue;
        const std::wstring a = str::path_join(base, kTencentTail);
        const std::wstring b = str::path_join(base, L"GameLoop");
        if (looks_like_install_root(a)) add_unique(roots, a);
        if (looks_like_install_root(b)) add_unique(roots, b);
    }

    const DWORD mask = ::GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1u << i)) == 0) continue;
        std::wstring drive(1, static_cast<wchar_t>(L'A' + i));
        drive += L":\\";
        if (::GetDriveTypeW(drive.c_str()) != DRIVE_FIXED) continue;

        const wchar_t* tails[] = {
            L"Program Files\\Tencent\\GameLoop",
            L"Tencent\\GameLoop",
            L"Program Files\\GameLoop",
            L"Program Files (x86)\\GameLoop",
            L"Program Files (x86)\\Tencent\\GameLoop",
            L"GameLoop",
            L"Games\\GameLoop",
        };
        for (const auto* tail : tails) {
            const std::wstring c = str::path_join(drive, tail);
            if (looks_like_install_root(c)) add_unique(roots, c);
        }
    }

    return roots;
}

struct PathCache {
    std::mutex mutex;
    std::vector<std::wstring> roots;
    std::chrono::steady_clock::time_point roots_at{};
    bool roots_valid = false;
};

PathCache& cache() {
    static PathCache c;
    return c;
}

} // namespace

bool looks_like_install_root(std::wstring_view root) {
    if (root.empty()) return false;
    std::wstring r(root);
    if (!str::dir_exists(r)) return false;
    if (str::dir_exists(str::path_join(r, L"Application"))) return true;
    for (const auto* exe : {L"GameLoop.exe", L"GameLoopLauncher.exe", L"AppMarket.exe"}) {
        if (str::file_exists(str::path_join(r, exe))) return true;
        if (str::file_exists(str::path_join(str::path_join(r, L"Application"), exe))) return true;
    }
    return false;
}

std::wstring normalize_install_root(std::wstring_view picked) {
    std::wstring p(picked);
    // Trim surrounding whitespace / quotes from Explorer "Copy as path".
    while (!p.empty() && (p.front() == L' ' || p.front() == L'"')) p.erase(p.begin());
    while (!p.empty() && (p.back() == L' ' || p.back() == L'"' ||
                          p.back() == L'\\' || p.back() == L'/')) {
        p.pop_back();
    }
    if (p.empty()) return {};

    // If the user picked a file (e.g. GameLoop.exe or GameLoopLauncher.exe).
    if (str::file_exists(p)) {
        p = str::path_parent(p);
    }
    while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();

    // Case A: picked <root>\Application\<ver>
    if (str::dir_exists(str::path_join(p, L".."))) {
        const std::wstring fn = str::path_filename(p);
        const std::wstring parent_name = str::path_filename(str::path_parent(p));
        if (str::iequals(parent_name, L"Application") && fn.find(L'.') != std::wstring::npos) {
            return str::path_parent(str::path_parent(p));
        }
    }

    // Case B: picked <root>\Application
    if (str::iequals(str::path_filename(p), L"Application") &&
        str::dir_exists(str::path_parent(p))) {
        return str::path_parent(p);
    }

    // Case C: already <root>
    return p;
}

void invalidate_cache() {
    std::scoped_lock lock(cache().mutex);
    cache().roots_valid = false;
    cache().roots.clear();
}

std::vector<std::wstring> discover_install_roots() {
    auto& c = cache();
    std::scoped_lock lock(c.mutex);
    const auto now = std::chrono::steady_clock::now();
    if (c.roots_valid &&
        std::chrono::duration_cast<std::chrono::seconds>(now - c.roots_at).count() < 20) {
        return c.roots;
    }
    c.roots = compute_install_roots();
    c.roots_at = now;
    c.roots_valid = true;
    return c.roots;
}

std::wstring install_root() {
    const auto roots = discover_install_roots();
    if (!roots.empty()) return roots.front();

    // An explicit override must NEVER silently fall back to a different drive's
    // GameLoop install. Return the configured path so preflight / UI can show
    // precisely what is wrong with it.
    const std::wstring ov = settings::get().install_root;
    if (!ov.empty()) return normalize_install_root(ov);

    return install_root_from_registry();
}

std::wstring appdata_db() {
    const auto cfg = settings::get();
    if (!cfg.configs_db.empty()) {
        const std::wstring custom = cfg.configs_db;
        if (str::file_exists(custom)) return custom;
        // Accept a folder containing Configs.db too.
        const std::wstring in_dir = str::path_join(custom, L"Configs.db");
        if (str::file_exists(in_dir)) return in_dir;
        return {}; // Explicitly configured path missing: report not found.
    }

    const std::wstring roaming = known_folder(FOLDERID_RoamingAppData);
    if (!roaming.empty()) {
        const auto p = str::path_join(roaming, L"Tencent\\GameLoop\\db\\Configs.db");
        if (str::file_exists(p)) return p;
        const auto alt = str::path_join(roaming, L"GameLoop\\db\\Configs.db");
        if (str::file_exists(alt)) return alt;
    }

    const std::wstring local = known_folder(FOLDERID_LocalAppData);
    if (!local.empty()) {
        const auto p = str::path_join(local, L"Tencent\\GameLoop\\db\\Configs.db");
        if (str::file_exists(p)) return p;
    }
    return {};
}

std::wstring user_data_dir() {
    const std::wstring db = appdata_db();
    if (!db.empty()) return str::path_parent(str::path_parent(db));
    const std::wstring roaming = known_folder(FOLDERID_RoamingAppData);
    return roaming.empty() ? std::wstring{} : str::path_join(roaming, L"Tencent\\GameLoop");
}

std::wstring db_dir() {
    const std::wstring db = appdata_db();
    return db.empty() ? std::wstring{} : str::path_parent(db);
}

std::wstring temp_dir() {
    wchar_t buf[MAX_PATH]{};
    const DWORD n = ::GetTempPathW(MAX_PATH, buf);
    if (n == 0 || n > MAX_PATH) return {};
    return std::wstring(buf);
}

std::wstring smk_conf() {
    const auto cfg = settings::get();
    if (!cfg.smk_conf.empty()) {
        return str::file_exists(cfg.smk_conf) ? cfg.smk_conf : std::wstring{};
    }

    std::wstring rel = L"config\\";
    rel += str::to_wide(kPkg);
    rel += L"\\smk.conf";

    // Preferred: next to the active user-data tree (derived from Configs.db so
    // custom user-data locations work automatically).
    const std::wstring udir = user_data_dir();
    if (!udir.empty()) {
        const auto p = str::path_join(udir, rel);
        if (str::file_exists(p)) return p;
    }

    const std::wstring roaming = known_folder(FOLDERID_RoamingAppData);
    if (!roaming.empty()) {
        const auto p = str::path_join(str::path_join(roaming, L"Tencent\\GameLoop"), rel);
        if (str::file_exists(p)) return p;
    }
    return {};
}

std::wstring game_data_dir() {
    // Registry value written by GameLoop installer (authoritative for custom paths).
    for (const auto* sub : {L"SOFTWARE\\Tencent\\GameLoop",
                            L"SOFTWARE\\WOW6432Node\\Tencent\\GameLoop"}) {
        const std::wstring gd = read_reg_string(HKEY_LOCAL_MACHINE, sub, L"GameLoopData");
        if (!gd.empty() && str::dir_exists(gd)) return gd;
    }

    const std::wstring root = install_root();
    if (!root.empty()) {
        const std::wstring sib = str::path_join(str::path_parent(root), L"GameLoopData");
        if (str::dir_exists(sib)) return sib;
        const std::wstring inner = str::path_join(root, L"GameLoopData");
        if (str::dir_exists(inner)) return inner;

        // Same-volume Program Files fallback (never probes unrelated drives).
        const std::wstring drive = str::path_root(root);
        if (!drive.empty()) {
            for (const auto* pf : {L"Program Files\\GameLoopData",
                                   L"Program Files\\Tencent\\GameLoopData",
                                   L"GameLoopData"}) {
                const std::wstring cand = str::path_join(drive + L"\\", str::path_join(pf, L""));
                if (str::dir_exists(cand)) return cand;
            }
        }
    }
    return {};
}

std::wstring androws_conf() {
    const std::wstring gd = game_data_dir();
    if (gd.empty()) return {};
    const std::wstring p = str::path_join(gd, L"app\\config\\com.tencent.androws.conf");
    return str::file_exists(p) ? p : std::wstring{};
}

std::wstring install_root_from_registry() {
    for (const auto* sub : {L"SOFTWARE\\Tencent\\GameLoop",
                            L"SOFTWARE\\WOW6432Node\\Tencent\\GameLoop"}) {
        for (const auto* name : {L"InstallDir", L"InstallPath", L"Path"}) {
            const std::wstring val = read_reg_string(HKEY_LOCAL_MACHINE, sub, name);
            if (!val.empty() && str::dir_exists(val)) return val;
        }
    }
    return {};
}

std::wstring app_version_dir(std::wstring_view root) {
    std::wstring r(root);
    if (r.empty()) r = install_root();
    if (r.empty()) return {};

    const std::wstring app_dir = str::path_join(r, L"Application");

    std::wstring best;
    for (const auto& name : str::list_dir(app_dir)) {
        const auto dot_count = static_cast<std::size_t>(std::count(name.begin(), name.end(), L'.'));
        if (dot_count < 2) continue;
        if (!str::dir_exists(str::path_join(app_dir, name))) continue;

        if (best.empty() || str::version_less(best, name)) best = name;
    }
    return best.empty() ? std::wstring{} : str::path_join(app_dir, best);
}

std::wstring exe_in_build(std::wstring_view name, std::wstring_view root) {
    const std::wstring dir = app_version_dir(root);
    if (dir.empty()) return {};

    const auto p = str::path_join(dir, name);
    return str::file_exists(p) ? p : std::wstring{};
}

std::wstring launcher_exe(std::wstring_view root) {
    std::wstring r(root);
    if (r.empty()) r = install_root();
    if (r.empty()) return {};

    const auto p1 = str::path_join(r, L"Application\\GameLoopLauncher.exe");
    if (str::file_exists(p1)) return p1;

    const auto p2 = exe_in_build(L"GameLoop.exe", r);
    if (str::file_exists(p2)) return p2;

    const auto p3 = exe_in_build(L"GameLoopLauncher.exe", r);
    if (str::file_exists(p3)) return p3;

    const auto p4 = exe_in_build(L"AppMarket.exe", r);
    if (str::file_exists(p4)) return p4;

    // Older / custom layouts placing executables directly in the install root.
    for (const auto* name : {L"GameLoop.exe", L"GameLoopLauncher.exe", L"AppMarket.exe"}) {
        const auto p = str::path_join(r, name);
        if (str::file_exists(p)) return p;
    }

    return {};
}

std::wstring launcher_args(std::wstring_view root) {
    std::wstring r(root);
    if (r.empty()) r = install_root();
    if (r.empty()) return {};

    const std::wstring exe = launcher_exe(r);
    const std::wstring stub = str::path_join(r, L"Application\\GameLoopLauncher.exe");
    if (exe != stub) return {};
    if (exe_in_build(L"GameLoop.exe", r).empty()) return {};
    return L"--from \"4\" --launch-proc-name \"GameLoop.exe\"";
}

std::wstring adb_exe(std::wstring_view root) { return exe_in_build(L"adb.exe", root); }

std::wstring ano_tmp_dir() {
    const std::wstring dir = app_version_dir();
    if (dir.empty()) return {};
    const auto p = str::path_join(dir, L"ano_tmp");
    return str::dir_exists(p) ? p : std::wstring{};
}

std::wstring ano_tmp_quarantine_dir() {
    const std::wstring dir = app_version_dir();
    if (dir.empty()) return {};
    return str::path_join(dir, L"ano_tmp_quarantine");
}

HostInfo host_info() {
    struct RtlOsVersionInfoExW {
        ULONG dwOSVersionInfoSize;
        ULONG dwMajorVersion;
        ULONG dwMinorVersion;
        ULONG dwBuildNumber;
        ULONG dwPlatformId;
        WCHAR szCSDVersion[128];
    };
    using RtlGetVersionFn = LONG(WINAPI*)(RtlOsVersionInfoExW*);

    HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
    HostInfo out;
    if (ntdll) {
        const auto fn = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void*>(::GetProcAddress(ntdll, "RtlGetVersion")));
        if (fn) {
            RtlOsVersionInfoExW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (fn(&info) == 0) {
                wchar_t buf[64]{};
                swprintf_s(buf, L"%lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion,
                           info.dwBuildNumber);
                out.release = buf;
                out.version = buf;
                if (info.szCSDVersion[0]) {
                    out.version += L" ";
                    out.version += info.szCSDVersion;
                }
            }
        }
    }

    out.machine = env_w(L"PROCESSOR_ARCHITECTURE");
    if (out.machine.empty()) out.machine = L"unknown";
    return out;
}

} // namespace glt::paths
