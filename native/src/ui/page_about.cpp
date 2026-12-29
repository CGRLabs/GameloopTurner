// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/page_about.cpp — Settings page (Icon Ember edition).
// Flat hierarchy: section headings + single-level cards, no card-in-card nesting.
// ─────────────────────────────────────────────────────────────────────────────
#include "glt/ui/pages.hpp"

#include "glt/core/bundle.hpp"
#include "glt/core/i18n.hpp"
#include "glt/core/paths.hpp"
#include "glt/core/report.hpp"
#include "glt/core/settings.hpp"
#include "glt/core/strings.hpp"
#include "glt/ui/fonts.hpp"
#include "glt/ui/guide.hpp"
#include "glt/ui/theme.hpp"
#include "glt/ui/widgets.hpp"

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj_core.h>

#include <cstdio>
#include <optional>
#include <string>

namespace glt::ui {
namespace {

using glt::i18n::tr;

ImVec4 col(theme::Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

std::optional<std::wstring> pick_folder_dialog(const std::wstring& start_dir) {
    const HRESULT hr_init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<std::wstring> result;

    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                     IID_PPV_ARGS(&pfd))) && pfd) {
        pfd->SetTitle(L"Choose GameLoop install folder (the folder containing Application)");
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        if (!start_dir.empty() && str::dir_exists(start_dir)) {
            IShellItem* si = nullptr;
            if (SUCCEEDED(::SHCreateItemFromParsingName(start_dir.c_str(), nullptr,
                                                        IID_PPV_ARGS(&si))) && si) {
                pfd->SetFolder(si);
                si->Release();
            }
        }
        if (pfd->Show(nullptr) == S_OK) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(pfd->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = std::wstring(path);
                    ::CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        pfd->Release();
    }
    if (SUCCEEDED(hr_init)) ::CoUninitialize();
    return result;
}

std::optional<std::wstring> pick_file_dialog(const wchar_t* title, const wchar_t* filter_label,
                                             const wchar_t* pattern, const std::wstring& start_file) {
    const HRESULT hr_init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::optional<std::wstring> result;

    IFileOpenDialog* pfd = nullptr;
    if (SUCCEEDED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                     IID_PPV_ARGS(&pfd))) && pfd) {
        pfd->SetTitle(title);
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST);
        COMDLG_FILTERSPEC filters[] = {{filter_label, pattern}, {L"All Files (*.*)", L"*.*"}};
        pfd->SetFileTypes(2, filters);
        if (!start_file.empty()) {
            const std::wstring dir = str::path_parent(start_file);
            if (!dir.empty() && str::dir_exists(dir)) {
                IShellItem* si = nullptr;
                if (SUCCEEDED(::SHCreateItemFromParsingName(dir.c_str(), nullptr,
                                                            IID_PPV_ARGS(&si))) && si) {
                    pfd->SetFolder(si);
                    si->Release();
                }
            }
        }
        if (pfd->Show(nullptr) == S_OK) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(pfd->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = std::wstring(path);
                    ::CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        pfd->Release();
    }
    if (SUCCEEDED(hr_init)) ::CoUninitialize();
    return result;
}

void section_header(const char* title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = fonts::current().body->FontSize;
    dl->AddRectFilled(ImVec2(p.x, p.y + 3.0f), ImVec2(p.x + 3.0f, p.y + h + 1.0f),
                      theme::u32(col(theme::kAccent)), 2.0f);
    ImGui::Dummy(ImVec2(10.0f, 0.0f));
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushFont(fonts::current().body);
    ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void status_line(const char* text, bool ok) {
    widgets::badge(text, ok ? theme::kOk : theme::kWarn, ok ? theme::kOkBg : theme::kWarnBg, true);
}

void accent_swatch(const char* id, const char* label, const char* key, theme::Rgb preview,
                   const std::string& current, App& app) {
    const bool active = current == key;
    ImFont* f = fonts::current().small_text;
    const std::string text = std::string("   ") + label;
    const float tw = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, text.c_str()).x;
    const ImVec2 sz(tw + 34.0f, 34.0f);

    ImGui::PushID(id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##swatch", sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImGui::PopID();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 bg = active ? theme::u32(col(theme::kAccentDim))
                            : theme::u32(col(hovered ? theme::kBgHover : theme::kInput));
    const ImU32 bd = active ? theme::u32(col(theme::kAccent))
                            : theme::u32(col(hovered ? theme::kAccent : theme::kBorder));
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), bg, sz.y * 0.5f);
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), bd, sz.y * 0.5f, 0, active ? 1.6f : 1.0f);
    // Color dot
    const ImVec2 dot_c(p.x + 17.0f, p.y + sz.y * 0.5f);
    dl->AddCircleFilled(dot_c, 6.0f, theme::u32(col(preview)), 20);
    if (active) dl->AddCircle(dot_c, 8.5f, IM_COL32(255, 255, 255, 200), 20, 1.4f);
    dl->AddText(f, f->FontSize, ImVec2(p.x + 29.0f, p.y + (sz.y - f->FontSize) * 0.5f - 1.0f),
                active ? theme::u32(col(theme::kAccent)) : theme::u32(col(theme::kTextMuted)), label);

    if (clicked) {
        auto cfg = settings::get();
        cfg.accent = key;
        app.save_app_settings(cfg, false);
    }
}

} // namespace

void draw_settings(App& app) {
    theme::begin_page("##settings_scroll");

    // ── Header + reset action ──────────────────────────────────────────────
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        ImGui::BeginGroup();
        ImGui::PushFont(fonts::current().title);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
        ImGui::TextUnformatted(tr("Settings"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        widgets::body_text(tr("GameLoop locations, app behaviour, look and updates — saved automatically."),
                           std::max(200.0f, avail - 280.0f), col(theme::kTextMuted));
        ImGui::EndGroup();
        if (avail > 620.0f) {
            ImGui::SameLine(avail - 264.0f);
            if (widgets::ghost_button(tr("Reset to defaults"), "\uE777", 264.0f, !app.busy(), 34.0f)) {
                app.ask(tr("Reset all tuner settings to defaults?\n\nManual path overrides, theme, dry-run and "
                           "monitoring preferences will be cleared and re-detected."),
                        [&app](bool yes) {
                            if (yes) app.reset_app_settings();
                        });
            }
        }
    }

    ImGui::Dummy(ImVec2(0, 12));

    // ═══════════════════════════════════════════════════════════════════════
    // 1. GameLoop Locations
    // ═══════════════════════════════════════════════════════════════════════
    section_header(tr("GameLoop Locations"));
    ImGui::Dummy(ImVec2(0, 6));

    static bool path_buf_init = false;
    static char install_buf[1024]{};
    static char db_buf[1024]{};
    static char smk_buf[1024]{};

    auto sync_bufs = [] {
        const auto cfg = settings::get();
        std::snprintf(install_buf, sizeof(install_buf), "%s", str::to_utf8(cfg.install_root).c_str());
        std::snprintf(db_buf, sizeof(db_buf), "%s", str::to_utf8(cfg.configs_db).c_str());
        std::snprintf(smk_buf, sizeof(smk_buf), "%s", str::to_utf8(cfg.smk_conf).c_str());
    };
    if (!path_buf_init) {
        sync_bufs();
        path_buf_init = true;
    }

    const auto cfg_now = settings::get();
    const std::wstring eff_root = paths::install_root();
    const std::wstring eff_db = paths::appdata_db();
    const std::wstring eff_smk = paths::smk_conf();
    const bool any_custom = !cfg_now.install_root.empty() || !cfg_now.configs_db.empty() ||
                            !cfg_now.smk_conf.empty();

    theme::begin_card(tr("Where GameLoop lives"), nullptr, true);
    widgets::help_marker(
        "Use Auto when GameLoop is in a standard place. If it lives on another drive or a custom "
        "folder, set it here — a manual path is never silently replaced by another install.");

    // ── Install folder ──
    {
        const bool custom = !cfg_now.install_root.empty();
        const bool root_ok = !eff_root.empty() && paths::looks_like_install_root(eff_root);
        ImGui::Dummy(ImVec2(0, 4));
        {
            const ImVec4 root_col = root_ok ? col(theme::kOk) : col(theme::kWarn);
            widgets::kv_row(tr("Install folder"), eff_root.empty() ? tr("Not found") : str::to_utf8(eff_root),
                            &root_col);
        }
        ImGui::SameLine(0, 8.0f);
        widgets::badge(custom ? tr("CUSTOM") : tr("AUTO"), custom ? theme::kAccent : theme::kTextMuted,
                       custom ? theme::kAccentDim : theme::kBorder);

        const float avail = ImGui::GetContentRegionAvail().x;
        const float browse_w = 104.0f, auto_w = 66.0f;
        ImGui::SetNextItemWidth(std::max(140.0f, avail - browse_w - auto_w - 12.0f));
        ImGui::InputTextWithHint("##install_path_input", tr("Optional: override install folder (e.g. D:\\Games\\GameLoop)"),
                                 install_buf, sizeof(install_buf));
        ImGui::SameLine(0, 6.0f);
        if (widgets::secondary_button(tr("Browse"), "\uE8B7", browse_w, true, 34.0f)) {
            if (auto picked = pick_folder_dialog(eff_root)) {
                auto cfg = settings::get();
                cfg.install_root = paths::normalize_install_root(*picked);
                if (settings::save(cfg)) {
                    sync_bufs();
                    app.save_app_settings(cfg, true);
                    app.toast(tr("Install location updated"), log::Level::Success);
                }
            }
        }
        ImGui::SameLine(0, 6.0f);
        if (widgets::ghost_button(tr("Auto"), {}, auto_w, custom, 34.0f)) {
            auto cfg = settings::get();
            cfg.install_root.clear();
            if (settings::save(cfg)) {
                sync_bufs();
                app.save_app_settings(cfg, true);
            }
        }

        // Detected installs on this PC (multi-install machines)
        const auto& found = app.discovered_installs();
        if (!found.empty()) {
            char combo_label[128];
            std::snprintf(combo_label, sizeof(combo_label), "%s (%d)",
                          tr("Switch to another detected install…"), static_cast<int>(found.size()));
            ImGui::SetNextItemWidth(avail);
            if (ImGui::BeginCombo("##found_installs", combo_label)) {
                for (const auto& r : found) {
                    const bool sel = str::iequals(r, eff_root);
                    if (ImGui::Selectable(str::to_utf8(r).c_str(), sel)) {
                        auto cfg = settings::get();
                        cfg.install_root = r;
                        if (settings::save(cfg)) {
                            sync_bufs();
                            app.save_app_settings(cfg, true);
                        }
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }
        ImGui::Dummy(ImVec2(0, 4));
        status_line(root_ok ? tr("Valid GameLoop installation") : tr("Folder missing or no Application folder inside"),
                    root_ok);
    }

    ImGui::Dummy(ImVec2(0, 8));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 8));

    // ── Configs.db ──
    {
        const bool custom = !cfg_now.configs_db.empty();
        const bool db_ok = !eff_db.empty();
        widgets::kv_row(tr("Configs.db"), eff_db.empty() ? tr("Not found") : str::to_utf8(eff_db));
        ImGui::SameLine(0, 8.0f);
        widgets::badge(custom ? tr("CUSTOM") : tr("AUTO"), custom ? theme::kAccent : theme::kTextMuted,
                       custom ? theme::kAccentDim : theme::kBorder);

        const float avail = ImGui::GetContentRegionAvail().x;
        const float browse_w = 104.0f, auto_w = 66.0f;
        ImGui::SetNextItemWidth(std::max(140.0f, avail - browse_w - auto_w - 12.0f));
        ImGui::InputTextWithHint("##db_path_input", tr("Optional: override Configs.db (or its folder)"),
                                 db_buf, sizeof(db_buf));
        ImGui::SameLine(0, 6.0f);
        if (widgets::secondary_button(tr("Browse"), "\uE8B7", browse_w, true, 34.0f)) {
            if (auto picked = pick_file_dialog(L"Choose Configs.db", L"GameLoop database",
                                               L"Configs.db", eff_db)) {
                auto cfg = settings::get();
                cfg.configs_db = *picked;
                if (settings::save(cfg)) {
                    sync_bufs();
                    app.save_app_settings(cfg, true);
                    app.toast(tr("Database location updated"), log::Level::Success);
                }
            }
        }
        ImGui::SameLine(0, 6.0f);
        if (widgets::ghost_button(tr("Auto"), {}, auto_w, custom, 34.0f)) {
            auto cfg = settings::get();
            cfg.configs_db.clear();
            if (settings::save(cfg)) {
                sync_bufs();
                app.save_app_settings(cfg, true);
            }
        }
        ImGui::Dummy(ImVec2(0, 4));
        status_line(db_ok ? tr("Database found") : tr("Database not found"), db_ok);
    }

    ImGui::Dummy(ImVec2(0, 8));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 8));

    // ── smk.conf ──
    {
        const bool custom = !cfg_now.smk_conf.empty();
        const bool smk_ok = !eff_smk.empty();
        const bool lock_ok = smk_ok && str::is_readonly(eff_smk);
        widgets::kv_row(tr("smk.conf"), eff_smk.empty() ? tr("Not found") : str::to_utf8(eff_smk));
        ImGui::SameLine(0, 8.0f);
        widgets::badge(custom ? tr("CUSTOM") : tr("AUTO"), custom ? theme::kAccent : theme::kTextMuted,
                       custom ? theme::kAccentDim : theme::kBorder);

        const float avail = ImGui::GetContentRegionAvail().x;
        const float browse_w = 104.0f, auto_w = 66.0f;
        ImGui::SetNextItemWidth(std::max(140.0f, avail - browse_w - auto_w - 12.0f));
        ImGui::InputTextWithHint("##smk_path_input", tr("Optional: override smk.conf path"),
                                 smk_buf, sizeof(smk_buf));
        ImGui::SameLine(0, 6.0f);
        if (widgets::secondary_button(tr("Browse"), "\uE8B7", browse_w, true, 34.0f)) {
            if (auto picked = pick_file_dialog(L"Choose smk.conf", L"Keymap template config",
                                               L"smk.conf", eff_smk)) {
                auto cfg = settings::get();
                cfg.smk_conf = *picked;
                if (settings::save(cfg)) {
                    sync_bufs();
                    app.save_app_settings(cfg, true);
                    app.toast(tr("smk.conf location updated"), log::Level::Success);
                }
            }
        }
        ImGui::SameLine(0, 6.0f);
        if (widgets::ghost_button(tr("Auto"), {}, auto_w, custom, 34.0f)) {
            auto cfg = settings::get();
            cfg.smk_conf.clear();
            if (settings::save(cfg)) {
                sync_bufs();
                app.save_app_settings(cfg, true);
            }
        }
        ImGui::Dummy(ImVec2(0, 4));
        if (!smk_ok) status_line(tr("smk.conf not found"), false);
        else if (lock_ok) status_line(tr("Locked read-only (protected)"), true);
        else status_line(tr("Writable — run the keymap fix to lock it"), false);
    }

    ImGui::Dummy(ImVec2(0, 8));
    if (widgets::primary_button(tr("Apply typed paths & Re-scan"), "\uE72C", 280.0f, !app.busy(), 36.0f)) {
        auto cfg = settings::get();
        cfg.install_root = str::to_wide(install_buf);
        if (!cfg.install_root.empty()) cfg.install_root = paths::normalize_install_root(cfg.install_root);
        cfg.configs_db = str::to_wide(db_buf);
        cfg.smk_conf = str::to_wide(smk_buf);
        sync_bufs();
        app.save_app_settings(cfg, true);
        paths::invalidate_cache();
    }
    if (any_custom) {
        ImGui::SameLine(0, 10.0f);
        if (widgets::ghost_button(tr("Clear all overrides"), {}, 190.0f, !app.busy(), 36.0f)) {
            auto cfg = settings::get();
            cfg.install_root.clear();
            cfg.configs_db.clear();
            cfg.smk_conf.clear();
            if (settings::save(cfg)) {
                sync_bufs();
                app.save_app_settings(cfg, true);
            }
        }
    }
    theme::end_card();
    guide::set_anchor("locations", ImGui::GetItemRectMin(), ImGui::GetItemRectMax());

    ImGui::Dummy(ImVec2(0, 12));

    // ═══════════════════════════════════════════════════════════════════════
    // 2. Safety & Automation (standalone cards, no outer wrapper)
    // ═══════════════════════════════════════════════════════════════════════
    section_header(tr("Safety & Automation"));
    ImGui::Dummy(ImVec2(0, 6));

    {
        auto cfg = settings::get();
        bool dry = cfg.dry_run;
        if (widgets::setting_row("set_dry_run", "\uE8EC", tr("Dry-run preview mode"),
                                 tr("Simulate Apply All without writing files/registry or closing GameLoop. "
                                    "Step-by-step results stream to Activity & Logs."),
                                 &dry, cfg.dry_run ? tr("PREVIEW ON") : std::string())) {
            app.set_dry_run(dry);
            app.log(dry ? "Dry-run preview ENABLED: Apply All will not modify or close anything."
                        : "Dry-run preview disabled: Apply All writes for real again.",
                    dry ? log::Level::Warning : log::Level::Info);
            app.toast(dry ? "Dry-run preview ON — nothing will be changed"
                          : "Dry-run preview OFF — Apply writes changes",
                      dry ? log::Level::Warning : log::Level::Info);
        }
        ImGui::Dummy(ImVec2(0, 6));

        cfg = settings::get();
        bool confirm_close = cfg.confirm_close;
        if (widgets::setting_row("set_confirm_close", "\uE7EF", tr("Ask before closing GameLoop"),
                                 tr("Confirm before Apply All closes running GameLoop processes for "
                                    "database or template writes."),
                                 &confirm_close)) {
            cfg.confirm_close = confirm_close;
            app.save_app_settings(cfg, false);
        }
        ImGui::Dummy(ImVec2(0, 6));

        cfg = settings::get();
        bool drift_on = cfg.drift_watch;
        if (widgets::setting_row("set_drift_watch", "\uE73E", tr("Background drift monitoring"),
                                 tr("Checks whether GameLoop reverted your keymap, lock or VM setting "
                                    "and offers a one-click re-apply."),
                                 &drift_on)) {
            cfg.drift_watch = drift_on;
            app.save_app_settings(cfg, false);
        }

        if (drift_on) {
            ImGui::Dummy(ImVec2(0, 6));
            static int interval_s = 30;
            static bool interval_dirty = false;
            cfg = settings::get();
            if (!interval_dirty && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                interval_s = cfg.drift_interval_s;
            }
            theme::begin_card(nullptr);
            ImGui::PushFont(fonts::current().body);
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
            ImGui::TextUnformatted(tr("Drift check interval"));
            ImGui::PopStyleColor();
            ImGui::PopFont();
            widgets::body_text(tr("How often live settings are re-read in the background."),
                               ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
            ImGui::Dummy(ImVec2(0, 6));
            const float content_w = ImGui::GetContentRegionAvail().x;
            if (widgets::slider_int("##drift_s", &interval_s, 10, 300,
                                    std::max(140.0f, content_w - 90.0f))) {
                interval_dirty = true;
            }
            ImGui::SameLine(0, 12.0f);
            char ib[32];
            std::snprintf(ib, sizeof(ib), "%d s", interval_s);
            widgets::badge(ib, theme::kAccent, theme::kAccentDim);
            if (interval_dirty && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                interval_dirty = false;
                auto c2 = settings::get();
                if (c2.drift_interval_s != interval_s) {
                    c2.drift_interval_s = interval_s;
                    app.save_app_settings(c2, false);
                }
            }
            theme::end_card();
        }
        ImGui::Dummy(ImVec2(0, 6));

        cfg = settings::get();
        bool auto_upd = cfg.auto_update_check;
        if (widgets::setting_row("set_auto_upd", "\uE895",
                                 tr("Check for updates at launch and install automatically"),
                                 tr("When on, the tuner checks GitHub on launch and installs any "
                                    "newer release after verifying its SHA-256 digest. Turn it off "
                                    "to never contact GitHub."),
                                 &auto_upd)) {
            cfg.auto_update_check = auto_upd;
            app.save_app_settings(cfg, false);
        }
    }

    ImGui::Dummy(ImVec2(0, 12));

    // ═══════════════════════════════════════════════════════════════════════
    // 3. Appearance & Language
    // ═══════════════════════════════════════════════════════════════════════
    section_header(tr("Appearance & Language"));
    ImGui::Dummy(ImVec2(0, 6));

    theme::begin_card(nullptr);
    {
        ImGui::PushFont(fonts::current().body);
        ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
        ImGui::TextUnformatted(tr("Accent colour"));
        ImGui::PopStyleColor();
        ImGui::PopFont();
        widgets::body_text(tr("Ember is sampled from the app icon. Changes apply everywhere instantly."),
                           ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
        ImGui::Dummy(ImVec2(0, 8));
        const std::string cur = settings::get().accent;
        auto swatch_row = [&](const char* id, const char* lbl, const char* key, theme::Rgb preview) {
            accent_swatch(id, lbl, key, preview, cur, app);
            const float w = ImGui::CalcTextSize(lbl).x + 56.0f;
            if (w + 12.0f < ImGui::GetContentRegionAvail().x) ImGui::SameLine(0, 8.0f);
        };
        swatch_row("acc_ember", tr("Ember"), "ember", {0.918f, 0.329f, 0.165f, 1.0f});
        swatch_row("acc_indigo", tr("Indigo"), "indigo", {0.388f, 0.400f, 0.945f, 1.0f});
        swatch_row("acc_emerald", tr("Emerald"), "emerald", {0.063f, 0.725f, 0.506f, 1.0f});
        swatch_row("acc_violet", tr("Violet"), "violet", {0.659f, 0.333f, 0.969f, 1.0f});
        ImGui::NewLine();

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        // Intro row
        {
            auto cfg = settings::get();
            bool intro_on = cfg.show_intro;
            ImFont* f = fonts::current().body;
            const float full_w = ImGui::GetContentRegionAvail().x;
            ImGui::PushFont(f);
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
            ImGui::TextUnformatted(tr("Show startup intro animation"));
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::SameLine(std::max(0.0f, full_w - 46.0f));
            if (widgets::toggle_switch("##show_intro_sw", &intro_on)) {
                cfg.show_intro = intro_on;
                app.save_app_settings(cfg, false);
            }
            widgets::body_text(tr("Plays the code-rendered diamond intro when the app launches."),
                               ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
            ImGui::Dummy(ImVec2(0, 4));
            if (widgets::secondary_button(tr("Play Intro Now"), "\uE768", 180.0f, true, 34.0f)) {
                app.request_intro_replay();
            }
            ImGui::SameLine(0, 10.0f);
            if (widgets::ghost_button(tr("Show guide again"), "\uE946", 180.0f, true, 34.0f)) {
                guide::begin();
            }
        }

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        // Language chips
        {
            ImGui::PushFont(fonts::current().body);
            ImGui::PushStyleColor(ImGuiCol_Text, col(theme::kTextPrimary));
            ImGui::TextUnformatted(tr("Interface Language"));
            ImGui::PopStyleColor();
            ImGui::PopFont();
            widgets::help_marker(tr("Pick the interface language. 'Automatic (Windows)' follows the "
                                    "Windows display language. The choice is saved for next launch."));
            ImGui::Dummy(ImVec2(0, 4));
            const bool auto_lang = app.language_is_automatic();
            const std::string active_code(app.language());
            const float spacing = 8.0f;
            auto draw_lang_chip = [&](const char* label, bool active, const std::string& code) {
                if (widgets::chip_button(label, active)) app.choose_language(code);
                const float chip_w = ImGui::CalcTextSize(label).x + 28.0f;
                if (chip_w + spacing + 10.0f < ImGui::GetContentRegionAvail().x) ImGui::SameLine(0.0f, spacing);
            };
            draw_lang_chip(tr("Automatic (Windows)"), auto_lang, "auto");
            for (const auto& l : i18n::languages()) {
                draw_lang_chip(l.native_name, !auto_lang && active_code == l.code, l.code);
            }
        }
    }
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 12));

    // ═══════════════════════════════════════════════════════════════════════
    // 4. Updates, Maintenance & About
    // ═══════════════════════════════════════════════════════════════════════
    section_header(tr("Updates, Maintenance & About"));
    ImGui::Dummy(ImVec2(0, 6));

    theme::begin_card(nullptr);
    {
        const auto& up = app.update();
        widgets::kv_row(tr("Tuner version"), std::string(report::kVersion));
        widgets::kv_row(tr("Update status"),
                        up.busy ? tr("Checking / downloading…")
                                : (up.available ? (tr("Update available: ") + up.tag)
                                                : (!up.error.empty() ? tr("Last check failed")
                                                                     : (up.checked ? tr("Up to date")
                                                                                   : tr("Not checked")))));
        if (!up.error.empty() && !up.busy) {
            widgets::body_text(up.error, ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
        }
        ImGui::Dummy(ImVec2(0, 6));

        if (up.available) {
            const char* lbl = up.downloaded_ok ? tr("Install downloaded update") : tr("Download & Install");
            if (widgets::primary_button(lbl, "\uE896", 230.0f, !app.busy() && !up.busy, 36.0f)) app.install_update();
        } else {
            if (widgets::secondary_button(tr("Check for updates now"), "\uE895", 230.0f, !app.busy() && !up.busy, 36.0f)) {
                app.check_update(true);
            }
        }
        if (!up.page_url.empty()) {
            ImGui::SameLine(0, 8.0f);
            if (widgets::ghost_button(tr("Release page"), "\uE8A7", 150.0f, true, 36.0f)) {
                ::ShellExecuteW(nullptr, L"open", str::to_wide(up.page_url).c_str(), nullptr, nullptr, SW_SHOW);
            }
        }

        ImGui::Dummy(ImVec2(0, 8));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 8));

        widgets::kv_row(tr(".gltbak bundles"), tr("Register so double-clicking a backup bundle opens it here."));
        ImGui::Dummy(ImVec2(0, 4));
        if (widgets::secondary_button(tr("Register .gltbak file type"), "\uE8A5", 250.0f, !app.busy(), 34.0f)) {
            app.ask(tr("Register .gltbak in Windows Explorer?\n\nThis writes HKCU\\Software\\Classes "
                       "entries for your user account."),
                    [&app](bool yes) {
                        if (!yes) return;
                        if (glt::bundle::register_file_association()) {
                            app.log("Registered .gltbak file association.", log::Level::Success);
                            app.toast(".gltbak association registered", log::Level::Success);
                        } else {
                            app.log("Failed to register .gltbak file association.", log::Level::Error);
                        }
                    });
        }

        ImGui::Dummy(ImVec2(0, 8));
        static int about_tab = 0;
        const char* about_tabs[] = {tr("About & Links"), tr("Glossary")};
        (void)widgets::segmented_tabs("about_details_tabs", about_tabs, 2, &about_tab);
        ImGui::Dummy(ImVec2(0, 8));
        if (about_tab == 0) {
            const auto hi = paths::host_info();
            widgets::kv_row(tr("OS"), str::to_utf8(hi.machine) + "  " + str::to_utf8(hi.version));
            widgets::kv_row(tr("Author"), "Codmsurge / CGRLabs");
            widgets::kv_row(tr("Contact"), "Discord: getskulled666");
            widgets::kv_row(tr("Log file"), str::to_utf8(glt::log::file_path()));
            ImGui::Dummy(ImVec2(0, 8));
            if (widgets::secondary_button(tr("Open Website"), "\uE774", 150.0f, true, 34.0f)) {
                ::ShellExecuteW(nullptr, L"open", L"https://codmsurge.uk", nullptr, nullptr, SW_SHOW);
            }
            ImGui::SameLine(0, 8.0f);
            if (widgets::secondary_button(tr("View on GitHub"), "\uE8A7", 160.0f, true, 34.0f)) {
                ::ShellExecuteW(nullptr, L"open", L"https://github.com/CGRLabs/GameloopTurner", nullptr, nullptr, SW_SHOW);
            }
            ImGui::SameLine(0, 8.0f);
            if (widgets::primary_button(tr("Export diagnostic report"), "\uE74E", 250.0f, !app.busy(), 34.0f)) {
                app.export_report();
            }
            ImGui::Dummy(ImVec2(0, 6));
            widgets::body_text(
                tr("Every write is backed up and verified. Official keymap rows are never touched "
                   "(trigger-guarded by GameLoop); only user keymap blobs are tuned."),
                ImGui::GetContentRegionAvail().x, col(theme::kTextDim));
        } else {
            widgets::body_text(
                tr("Auto-switch: GameLoop swaps your key layout when it recognises a scene.\n"
                   "Flat: a layout with 0 switch rules — immune to scene switching.\n"
                   "Blind: remove the image templates the engine matches scenes with.\n"
                   "Read-only lock: smk.conf cannot be overwritten by the runtime restore.\n"
                   "Drift: a tuned setting changed back to GameLoop's default later.\n"
                   "Dry-run: simulate an operation and log every step without writing."),
                ImGui::GetContentRegionAvail().x, col(theme::kTextMuted));
        }
    }
    theme::end_card();

    ImGui::Dummy(ImVec2(0, 12));
    theme::end_page();
}

} // namespace glt::ui
