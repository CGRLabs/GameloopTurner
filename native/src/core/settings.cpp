#include "glt/core/settings.hpp"

#include "glt/core/strings.hpp"

#include <windows.h>
#include <shlobj.h>

#include <mutex>
#include <nlohmann/json.hpp>

namespace glt::settings {
namespace {

using json = nlohmann::json;

std::mutex g_mutex;
UserSettings g_current;

std::wstring roaming_appdata() {
    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw))) {
        return {};
    }
    std::wstring out(raw ? raw : L"");
    ::CoTaskMemFree(raw);
    return out;
}

std::wstring clean_path_str(std::wstring_view v) {
    std::wstring s(v);
    // Trim whitespace around typed paths, and strip surrounding quotes that
    // "Copy as path" in Windows Explorer puts on paths containing spaces.
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'"')) {
        s.erase(s.begin());
    }
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'"')) {
        s.pop_back();
    }
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

UserSettings from_json(const json& j) {
    UserSettings s;
    if (!j.is_object()) return s;

    auto wide_field = [&](const char* key, std::wstring& dst) {
        const auto it = j.find(key);
        if (it != j.end() && it->is_string()) dst = clean_path_str(str::to_wide(it->get<std::string>()));
    };
    auto bool_field = [&](const char* key, bool& dst) {
        const auto it = j.find(key);
        if (it != j.end() && it->is_boolean()) dst = it->get<bool>();
    };

    wide_field("install_root", s.install_root);
    wide_field("configs_db", s.configs_db);
    wide_field("smk_conf", s.smk_conf);

    const auto a = j.find("accent");
    if (a != j.end() && a->is_string()) {
        std::string v = a->get<std::string>();
        if (v == "blue") v = "indigo";  // legacy alias
        if (v == "amber") v = "ember";  // legacy alias
        if (is_valid_accent(v)) s.accent = v;
    }
    bool_field("show_intro", s.show_intro);
    bool_field("dry_run", s.dry_run);
    bool_field("confirm_close", s.confirm_close);
    bool_field("drift_watch", s.drift_watch);
    bool_field("auto_update_check", s.auto_update_check);
    bool_field("baseline_done", s.baseline_done);
    bool_field("guide_done", s.guide_done);

    const auto iv = j.find("drift_interval_s");
    if (iv != j.end() && iv->is_number_integer()) {
        int v = iv->get<int>();
        if (v < 10) v = 10;
        if (v > 300) v = 300;
        s.drift_interval_s = v;
    }
    return s;
}

} // namespace

std::wstring config_dir() {
    const std::wstring base = roaming_appdata();
    return base.empty() ? std::wstring{} : str::path_join(base, L"GameLoopTuner");
}

std::wstring file_path() {
    const std::wstring dir = config_dir();
    return dir.empty() ? std::wstring{} : str::path_join(dir, L"settings.json");
}

UserSettings get() {
    std::scoped_lock lock(g_mutex);
    return g_current;
}

void load() {
    UserSettings loaded;
    const std::wstring fp = file_path();
    std::string text;
    if (!fp.empty() && str::read_file(fp, text) && !text.empty()) {
        try {
            loaded = from_json(json::parse(text));
        } catch (...) {
            // Corrupt or hand-edited JSON: fall back to defaults and keep going.
            loaded = UserSettings{};
        }
    }
    std::scoped_lock lock(g_mutex);
    g_current = std::move(loaded);
}

bool save(const UserSettings& raw) {
    UserSettings s = raw;
    s.install_root = clean_path_str(s.install_root);
    s.configs_db = clean_path_str(s.configs_db);
    s.smk_conf = clean_path_str(s.smk_conf);
    if (s.accent == "blue") s.accent = "indigo";
    if (s.accent == "amber") s.accent = "ember";
    if (!is_valid_accent(s.accent)) s.accent = "ember";
    if (s.drift_interval_s < 10) s.drift_interval_s = 10;
    if (s.drift_interval_s > 300) s.drift_interval_s = 300;

    const std::wstring fp = file_path();
    if (fp.empty() || !str::create_dirs(config_dir())) return false;

    json j;
    j["install_root"] = str::to_utf8(s.install_root);
    j["configs_db"] = str::to_utf8(s.configs_db);
    j["smk_conf"] = str::to_utf8(s.smk_conf);
    j["accent"] = s.accent;
    j["show_intro"] = s.show_intro;
    j["dry_run"] = s.dry_run;
    j["confirm_close"] = s.confirm_close;
    j["drift_watch"] = s.drift_watch;
    j["drift_interval_s"] = s.drift_interval_s;
    j["auto_update_check"] = s.auto_update_check;
    j["baseline_done"] = s.baseline_done;
    j["guide_done"] = s.guide_done;

    const std::wstring tmp = fp + L".tmp";
    if (!str::write_file(tmp, j.dump(2))) return false;
    if (!::MoveFileExW(tmp.c_str(), fp.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        str::remove_file(tmp);
        return false;
    }

    std::scoped_lock lock(g_mutex);
    g_current = std::move(s);
    return true;
}

UserSettings reset_defaults() {
    const UserSettings s;
    (void)save(s);
    return s;
}

bool is_valid_accent(std::string_view accent) {
    return accent == "ember" || accent == "indigo" || accent == "blue" ||
           accent == "amber" || accent == "emerald" || accent == "violet";
}

} // namespace glt::settings
