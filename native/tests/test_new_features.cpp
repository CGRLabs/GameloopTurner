// Unit tests for the new Settings, path overrides/discovery, DNS JSON safety,
// ADB proc/net parser, priority plan, and intro state machine.
#include "harness.hpp"

#include "glt/core/netinfo.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/procs.hpp"
#include "glt/core/settings.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/intro.hpp"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace glt;
namespace intro = glt::ui::intro;

namespace {

struct TempTree {
    std::wstring base;
    TempTree() {
        wchar_t tmp[MAX_PATH]{};
        ::GetTempPathW(MAX_PATH, tmp);
        base = str::path_join(tmp, L"glt-test-" + std::to_wstring(::GetCurrentProcessId()) +
                                       L"-" + std::to_wstring(::GetTickCount64() % 100000));
        str::create_dirs(base);
    }
    ~TempTree() { cleanup(); }

    void cleanup() {
        if (base.empty()) return;
        // Non-recursive walker over ONLY the synthetic folders we created.
        auto remove_dir_contents = [&](auto&& self, const std::wstring& dir) -> void {
            WIN32_FIND_DATAW fd{};
            HANDLE h = ::FindFirstFileW(str::path_join(dir, L"*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    std::wstring n = fd.cFileName;
                    if (n == L"." || n == L"..") continue;
                    const std::wstring full = str::path_join(dir, n);
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        self(self, full);
                        ::RemoveDirectoryW(full.c_str());
                    } else {
                        (void)str::set_readonly(full, false);
                        (void)str::remove_file(full);
                    }
                } while (::FindNextFileW(h, &fd));
                ::FindClose(h);
            }
            ::RemoveDirectoryW(dir.c_str());
        };
        remove_dir_contents(remove_dir_contents, base);
    }

    void touch(const std::wstring& rel) {
        const std::wstring full = str::path_join(base, rel);
        str::create_dirs(str::path_parent(full));
        (void)str::write_file(full, "x");
    }
};

// Restores settings + path cache even if an assertion fails.
struct SettingsGuard {
    settings::UserSettings saved = settings::get();
    ~SettingsGuard() {
        (void)settings::save(saved);
        paths::invalidate_cache();
    }
};

} // namespace

GLT_TEST(IntroMath, easing_and_clamp_contracts) {
    CHECK_EQ(intro::clamp01(-2.0f), 0.0f);
    CHECK_EQ(intro::clamp01(3.0f), 1.0f);
    CHECK_EQ(intro::ease_out_cubic(0.0f), 0.0f);
    CHECK_EQ(intro::ease_out_cubic(1.0f), 1.0f);
    CHECK_EQ(intro::smoothstep(0.0f, 1.0f, -1.0f), 0.0f);
    CHECK_EQ(intro::smoothstep(0.0f, 1.0f, 2.0f), 1.0f);

    float prev = -1.0f;
    for (int i = 0; i <= 20; ++i) {
        const float v = intro::ease_in_out_cubic(static_cast<float>(i) / 20.0f);
        CHECK(v >= prev - 1e-6f); // monotonic non-decreasing
        CHECK(v >= 0.0f && v <= 1.0f);
        prev = v;
    }
}

GLT_TEST(IntroState, holds_until_ready_then_fades_out) {
    intro::State st;
    st.begin(100.0f, 2.5f);
    CHECK(st.active);
    CHECK_EQ(st.update(true, 101.0f), 1.0f); // min hold not reached yet

    (void)st.update(true, 102.6f); // elapsed 2.6 >= 2.5 -> starts fade at alpha 1
    CHECK(st.fading);
    const float mid = st.update(true, 102.9f); // mid-fade
    CHECK(mid < 1.0f);
    CHECK(mid > 0.0f);

    st.update(true, 103.3f); // past 0.6s fade
    CHECK(!st.active);
    CHECK_EQ(st.update(true, 103.4f), 0.0f);
}

GLT_TEST(IntroState, not_ready_never_stalls_past_failsafe_and_skip_is_fast) {
    intro::State slow;
    slow.begin(50.0f, 2.0f);
    CHECK_EQ(slow.update(false, 54.0f), 1.0f); // still waiting (not ready)
    slow.update(false, 57.0f);                  // exceeds 6.5s failsafe -> fade
    CHECK(slow.fading);
    slow.update(false, 57.8f);
    CHECK(!slow.active); // UI is never trapped on splash

    intro::State skip;
    skip.begin(10.0f, 2.85f);
    (void)skip.update(true, 10.5f);
    skip.request_skip(10.5f);
    (void)skip.update(true, 10.5f); // starts fade
    CHECK(skip.fading);
    const float a = skip.update(true, 10.7f);
    CHECK(a < 1.0f);
    CHECK(a > 0.0f);
    skip.update(true, 11.2f);
    CHECK(!skip.active);
}

GLT_TEST(IntroState, progress_never_runs_ahead_of_readiness) {
    intro::State st;
    st.begin(0.0f, 2.5f);
    for (float t = 0.05f; t < 2.4f; t += 0.05f) {
        (void)st.update(false, t);
        CHECK(st.progress <= 0.89f);
    }
    (void)st.update(true, 2.6f);
    for (int i = 1; i <= 30; ++i) {
        (void)st.update(true, 2.6f + i * 0.016f);
    }
    CHECK(st.progress > 0.95f);
}

GLT_TEST(SettingsValidation, accent_whitelist_and_defaults) {
    CHECK(settings::is_valid_accent("ember"));
    CHECK(settings::is_valid_accent("indigo"));
    CHECK(settings::is_valid_accent("amber")); // legacy alias accepted
    CHECK(settings::is_valid_accent("blue"));  // legacy alias accepted
    CHECK(settings::is_valid_accent("emerald"));
    CHECK(settings::is_valid_accent("violet"));
    CHECK(!settings::is_valid_accent("neon-pink"));
    CHECK(!settings::is_valid_accent(""));

    const settings::UserSettings def;
    CHECK_EQ(def.accent, std::string("ember")); // sampled from mythic.png (#EA542A)
    CHECK(!def.dry_run);
    CHECK(def.confirm_close);
    CHECK(def.show_intro);
    CHECK(def.drift_watch);
    CHECK_EQ(def.drift_interval_s, 30);
    CHECK(def.auto_update_check); // checks and installs verified updates on launch
    CHECK(!def.baseline_done);
    CHECK(!def.guide_done);
}

GLT_TEST(PathDiscovery, normalizes_picked_subfolders_and_exe_paths) {
    TempTree t;
    const std::wstring root = str::path_join(t.base, L"CustomFolder\\MyGameLoop");
    t.touch(L"CustomFolder\\MyGameLoop\\Application\\7.0.224.0\\GameLoop.exe");
    t.touch(L"CustomFolder\\MyGameLoop\\Application\\GameLoopLauncher.exe");

    CHECK(paths::looks_like_install_root(root));
    CHECK(!paths::looks_like_install_root(t.base)); // parent folder is not a GL root

    const std::wstring ver_dir = str::path_join(root, L"Application\\7.0.224.0");
    CHECK_EQ(paths::normalize_install_root(ver_dir), root);
    CHECK_EQ(paths::normalize_install_root(str::path_join(root, L"Application")), root);
    CHECK_EQ(paths::normalize_install_root(ver_dir + L"\\GameLoop.exe"), root);
    CHECK_EQ(paths::normalize_install_root(root + L"\\"), root);

    // Non-existent root still normalises cleanly (preflight reports details).
    const std::wstring ghost = str::path_join(t.base, L"Missing\\GameLoop");
    CHECK_EQ(paths::normalize_install_root(ghost), ghost);
}

GLT_TEST(PathDiscovery, explicit_override_wins_and_never_falls_back_to_other_drives) {
    SettingsGuard guard;
    TempTree t;
    const std::wstring root = str::path_join(t.base, L"StandaloneGL");
    t.touch(L"StandaloneGL\\Application\\1.2.3.4\\GameLoop.exe");

    settings::UserSettings cfg;
    cfg.install_root = root;
    CHECK(settings::save(cfg));
    paths::invalidate_cache();

    CHECK_EQ(paths::install_root(), root);
    const auto all = paths::discover_install_roots();
    CHECK(!all.empty());
    CHECK_EQ(all.front(), root); // override is always preferred

    // AppData DB + smk.conf overrides resolve together and derive user_data_dir.
    t.touch(L"UserData\\db\\Configs.db");
    t.touch(L"UserData\\config\\com.activision.callofduty.shooter\\smk.conf");
    cfg.configs_db = str::path_join(t.base, L"UserData\\db\\Configs.db");
    CHECK(settings::save(cfg));
    paths::invalidate_cache();

    CHECK_EQ(paths::appdata_db(), cfg.configs_db);
    CHECK_EQ(paths::user_data_dir(), str::path_join(t.base, L"UserData"));
    const std::wstring smk = paths::smk_conf();
    CHECK(str::file_exists(smk));
    CHECK_EQ(smk, str::path_join(t.base, L"UserData\\config\\com.activision.callofduty.shooter\\smk.conf"));

    // If override points at a missing folder, install_root reports THAT path
    // (never silently returns a different drive's GameLoop).
    const std::wstring missing = str::path_join(t.base, L"DoesNotExist");
    cfg.install_root = missing;
    CHECK(settings::save(cfg));
    paths::invalidate_cache();
    CHECK_EQ(paths::install_root(), missing);
}

GLT_TEST(NetInfo, ipv4_validation_rejects_bad_addresses) {
    using glt::core::netinfo::detail::valid_ipv4;
    CHECK(valid_ipv4("1.1.1.1"));
    CHECK(valid_ipv4("114.114.114.114"));
    CHECK(valid_ipv4("255.255.255.255"));
    CHECK(!valid_ipv4(""));
    CHECK(!valid_ipv4("256.1.1.1"));
    CHECK(!valid_ipv4("1.2.3"));
    CHECK(!valid_ipv4("1.2.3.4.5"));
    CHECK(!valid_ipv4("1.2.3.4; echo"));
    CHECK(!valid_ipv4("abc.def.ghi.jkl"));
}

GLT_TEST(NetInfo, build_dns_json_preserves_other_keys_and_validates) {
    using glt::core::netinfo::detail::build_dns_json;
    const std::string original = "{\"99207\":true,\"dns\":[\"114.114.114.114\",\"119.29.29.29\"],\"mode\":3}\n";
    const std::string updated = build_dns_json(original, "1.1.1.1", "8.8.8.8");
    CHECK(updated.find("\"dns\":[\"1.1.1.1\",\"8.8.8.8\"]") != std::string::npos);
    CHECK(updated.find("\"99207\":true") != std::string::npos);
    CHECK(updated.find("\"mode\":3") != std::string::npos);
    CHECK(updated.find('\n') == std::string::npos); // compact, newline stripped

    bool threw_ip = false;
    try {
        (void)build_dns_json(original, "999.0.0.1", "8.8.8.8");
    } catch (const std::exception&) {
        threw_ip = true;
    }
    CHECK(threw_ip);

    bool threw_json = false;
    try {
        (void)build_dns_json("{not valid json", "1.1.1.1", "8.8.8.8");
    } catch (const std::exception&) {
        threw_json = true;
    }
    CHECK(threw_json);
}

GLT_TEST(NetInfo, procnet_parser_decodes_hex_and_filters_loopback_listeners) {
    using glt::core::netinfo::detail::parse_procnet;
    // 0514822B little-endian -> 43.130.20.5 ; port 15B3 -> 5555
    const std::string sample =
        "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
        "   0: 0100007F:13AD 00000000:0000 0A 00000000:00000000 00:00000000 00000000     0        0 123 1\n"
        "   1: 010013AC:04D2 0514822B:15B3 01 00000000:00000000 00:00000000 00000000 10123       0 456 1\n";
    const auto rows = parse_procnet(sample, "TCP");
    CHECK_EQ(rows.size(), std::size_t(1));
    CHECK_EQ(rows[0].remote_ip, std::string("43.130.20.5"));
    CHECK_EQ(rows[0].remote_port, 5555);
    CHECK_EQ(rows[0].state, std::string("ESTABLISHED"));
    CHECK_EQ(rows[0].role, std::string("Game server"));
}

GLT_TEST(ProcPlan, includes_new_glabox_vm_backend_and_recognises_images) {
    CHECK(procs::is_gameloop_image(L"GLABoxHeadless.exe"));
    CHECK(procs::is_gameloop_image(L"glaboxsvc.exe"));
    CHECK(!procs::is_gameloop_image(L"GameLoopTuner.exe"));

    const auto plan = procs::default_priority_plan();
    bool headless_high = false;
    for (const auto& [img, prio] : plan) {
        if (str::iequals(img, L"glaboxheadless.exe")) {
            headless_high = (prio == std::wstring(procs::kPrioHigh));
        }
    }
    CHECK(headless_high);
}
