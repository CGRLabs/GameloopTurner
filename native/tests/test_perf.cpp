// ─────────────────────────────────────────────────────────────────────────────
// perf.cpp tests — the read-modify-write ops on androws.<pkg>.local_user_config.
//
// The contract that matters: writing one flag must NOT drop the other dozen
// keys GameLoop keeps in that document (resolution arrays, toolbar state, the
// duplicated fps fields). A replace-the-whole-blob bug would quietly reset the
// user's display settings.
// ─────────────────────────────────────────────────────────────────────────────
#include "harness.hpp"

#include "glt/core/perf.hpp"

#include <nlohmann/json.hpp>

#include <string>

using namespace glt::perf;
using json = nlohmann::json;

namespace {

// A realistic document, as verified against a live Configs.db.
// NOTE: one raw-string literal. Splitting it with an embedded )R"(" terminates
// the first literal early and silently truncates the JSON.
constexpr const char* kRealConfig =
    R"({"app_close_action":{"close_action":0,"is_popup_inquire":true},"aspect_ratio":100,)"
    R"("clarity":2,"frame_rate":120,"hide_full_screen_topbar":true,)"
    R"("is_toolbar_open":false,"landscape_render_wnd_size":[916,515],)"
    R"("monitor_size":[1280,976],"user_select_clarity":true})";

json parse_or_empty(const std::string& s) {
    try {
        return json::parse(s);
    } catch (...) {
        return json::object();
    }
}

} // namespace

// ── Ops ──────────────────────────────────────────────────────────────────────

GLT_TEST(PerfOps, set_clarity_preserves_every_other_key) {
    const auto op = set_clarity_op("com.example", kRealConfig, 2);

    CHECK_EQ(op.sql,
             std::string("UPDATE configs SET value=? WHERE key=?"));
    CHECK_EQ(op.params.size(), std::size_t{2});
    CHECK_EQ(op.params[1].as_text(), std::string("androws.com.example.local_user_config"));

    const auto after = parse_or_empty(op.params[0].as_text());
    CHECK_EQ(after.at("clarity").get<int>(), 2);
    CHECK_EQ(after.at("frame_rate").get<int>(), 120);
    CHECK_EQ(after.at("aspect_ratio").get<int>(), 100);
    CHECK_EQ(after.at("user_select_clarity").get<bool>(), true);
    CHECK(after.contains("monitor_size"));
    CHECK(after.contains("landscape_render_wnd_size"));
    CHECK_EQ(after.at("monitor_size").size(), std::size_t{2});
}

GLT_TEST(PerfOps, set_clarity_records_the_previous_value) {
    const auto op = set_clarity_op("com.example", kRealConfig, 3);
    // The description is what the Logs page shows, so it must name the value
    // that was there before.
    CHECK(op.describe.find("2") != std::string::npos);
    CHECK(op.describe.find("-> 3") != std::string::npos);
}

GLT_TEST(PerfOps, set_flag_preserves_other_keys) {
    const auto op = set_flag_op("com.example", kRealConfig, kLowLatency, true);

    const auto after = parse_or_empty(op.params[0].as_text());
    CHECK_EQ(after.at("low_latency_mode").get<bool>(), true);
    CHECK_EQ(after.at("clarity").get<int>(), 2);
    CHECK_EQ(after.at("frame_rate").get<int>(), 120);
}

GLT_TEST(PerfOps, frame_gen_is_set_to_false) {
    // "Fake 240" is worse than real 120: input lag and artefacts. The fix forces
    // the value OFF, and it must be a real JSON false, not a string "false".
    const auto op = set_flag_op("com.example", kRealConfig, kFrameGen, kFrameGenValue);
    const auto after = parse_or_empty(op.params[0].as_text());

    CHECK_EQ(after.at("default_frame_gen_on").get<bool>(), false);
    CHECK(after.at("default_frame_gen_on").is_boolean());
}

GLT_TEST(PerfOps, creates_the_document_when_it_is_absent) {
    // The key may not exist at all on a fresh install. The op must still be
    // well-formed rather than producing "null".
    const auto op = set_flag_op("com.example", "", kLowLatency, true);
    const auto after = parse_or_empty(op.params[0].as_text());

    CHECK(after.contains("low_latency_mode"));
    CHECK_EQ(op.describe.find("unset") != std::string::npos, true);
}

GLT_TEST(PerfOps, survives_a_corrupt_document) {
    // A truncated JSON blob must not abort an Apply. It degrades to a fresh
    // object, and the operator can see what was lost in the written file.
    const auto op = set_flag_op("com.example", "{not json", kLowLatency, true);
    const auto after = parse_or_empty(op.params[0].as_text());
    CHECK_EQ(after.at("low_latency_mode").get<bool>(), true);
}

GLT_TEST(PerfOps, writes_compact_json_not_indented) {
    // Python used json.dumps(separators=(',',':')). An indented blob bloats
    // the row and is harder to diff against a known-good copy.
    const auto op = set_flag_op("com.example", kRealConfig, kLowLatency, true);
    const std::string blob = op.params[0].as_text();

    CHECK(blob.find('\n') == std::string::npos);
    CHECK(blob.find(", ") == std::string::npos); // no space after a comma
}

// ── Explanations ─────────────────────────────────────────────────────────────

GLT_TEST(PerfExplains, every_flag_we_write_is_documented) {
    // An undocumented flag means nobody knows why the value was chosen.
    CHECK(!explain(kLowLatency).empty());
    CHECK(!explain(kFrameGen).empty());
    CHECK(!explain(kClarity).empty());
}

GLT_TEST(PerfExplains, unknown_key_returns_empty) {
    CHECK_EQ(explain("no_such_flag"), std::string(""));
}

// ── VM allocation guidance ──────────────────────────────────────────────────

GLT_TEST(VmRecommend, the_measured_machine_gets_4_cores_and_6gb) {
    // 4C/8T i3-12100, 15.7 GB host: CODM peaked at 3.56 of 4 vCPU and used
    // 2.7 GB of guest RAM, so 4 / 6 is the evidence-backed pick.
    const auto r = recommend_vm(4, 8, 15);
    CHECK_EQ(r.cores, 4);
    CHECK_EQ(r.mem_gb, 6);
    CHECK_EQ(r.max_cores, 4);   // never more vCPU than physical cores
    CHECK_EQ(r.max_mem_gb, 8);  // hard cap - the guest never used more than ~3
    CHECK(!r.reason.empty());
}

GLT_TEST(VmRecommend, a_bigger_host_still_does_not_get_more_than_4_cores) {
    // The guest idles >50% in menus; more vCPU is never used and only
    // oversubscribes the host.
    const auto r = recommend_vm(8, 16, 32);
    CHECK_EQ(r.cores, 4);
    CHECK_EQ(r.max_cores, 8);
    CHECK_EQ(r.mem_gb, 6);
}

GLT_TEST(VmRecommend, a_small_host_stays_conservative) {
    // 8 GB host: leave ≥ 6 GB to Windows, so the VM gets 3 GB.
    const auto r = recommend_vm(2, 4, 8);
    CHECK_EQ(r.cores, 2);   // fewer physical cores than the 4-core sweet spot
    CHECK_EQ(r.max_cores, 2);
    CHECK_EQ(r.mem_gb, 3);
    CHECK_EQ(r.max_mem_gb, 3);
}

GLT_TEST(VmRecommend, falls_back_when_the_physical_count_is_unknown) {
    // A failed GetLogicalProcessorInformationEx must not make the cap 1.
    const auto r = recommend_vm(0, 8, 16);
    CHECK_EQ(r.max_cores, 4);
    CHECK_EQ(r.cores, 4);
}

GLT_TEST(VmRecommend, a_12gb_host_can_use_the_6gb_recommendation) {
    const auto r = recommend_vm(4, 8, 12);
    CHECK_EQ(r.mem_gb, 6);
    CHECK_EQ(r.max_mem_gb, 6);
}

// ── Commit headroom guard ───────────────────────────────────────────────────

GLT_TEST(Headroom, an_unchanged_allocation_always_passes) {
    // The contract that lets an untouched slider be re-applied: pricing only
    // the delta means a no-op request can never be refused, however tight the
    // machine is. This is also why a closed GameLoop (no guest charge) never
    // trips the guard when the value is unchanged.
    CHECK_EQ(mem_headroom_error(6, 6, 22, 23), std::string(""));
    CHECK_EQ(mem_headroom_error(4, 6, 22, 23), std::string(""));
}

GLT_TEST(Headroom, unknown_measurements_never_block) {
    // A failed GetPerformanceInfo leaves both fields at 0. Degrading to
    // "allow" keeps the feature working; degrading to "refuse" would break it
    // for no reason on a machine we simply could not measure.
    CHECK_EQ(mem_headroom_error(8, 6, 0, 0), std::string(""));
    CHECK_EQ(mem_headroom_error(8, 6, 22, 0), std::string(""));
    CHECK_EQ(mem_headroom_error(8, 6, 0, 23), std::string(""));
}

GLT_TEST(Headroom, the_measured_machine_cannot_take_more_ram) {
    // 2026-12-10 capture: 22 GB charged against a 23 GB limit, guest at 6 GB.
    // 6 -> 8 GB adds 2 GB of charge: 24 > 23 - 1, so it must be refused with
    // a reason, because the extra guest RAM would be paid for by paging.
    CHECK(!mem_headroom_error(8, 6, 22, 23).empty());
    // ...but the guest never used more than 2.7 GB, so 6 GB stays writable.
    CHECK_EQ(mem_headroom_error(6, 6, 22, 23), std::string(""));
}

GLT_TEST(Headroom, a_quiet_machine_can_take_more_ram) {
    // Same request, machine with room: 12 + 2 = 14 <= 23 - 1. Giving the guest
    // MORE RAM is allowed exactly when the host can actually spare it, which
    // is the whole point of measuring instead of hard-coding a ceiling.
    CHECK_EQ(mem_headroom_error(8, 6, 12, 23), std::string(""));
}

GLT_TEST(Headroom, the_reserve_is_held_back_for_windows) {
    // 13 + 6 = 19 <= 23 - 1 = 22: fine.
    CHECK_EQ(mem_headroom_error(12, 6, 13, 23), std::string(""));
    // 17 + 6 = 23 > 22: refused, even though it is still inside the limit -
    // Windows gets nothing left to work with.
    CHECK(!mem_headroom_error(12, 6, 17, 23).empty());
}

// ── Constants ────────────────────────────────────────────────────────────────

GLT_TEST(PerfConstants, tier_and_flag_values_match_the_spec) {
    CHECK_EQ(static_cast<int>(Clarity::Low), 1);
    CHECK_EQ(static_cast<int>(Clarity::Sweet), 2);
    CHECK_EQ(static_cast<int>(Clarity::High), 3);

    CHECK_EQ(kLowLatencyValue, true);
    CHECK_EQ(kFrameGenValue, false);

    // The key names are GameLoop's own. Renaming one silently writes a field
    // the engine never reads.
    CHECK_EQ(std::string(kLowLatency), std::string("low_latency_mode"));
    CHECK_EQ(std::string(kFrameGen), std::string("default_frame_gen_on"));
    CHECK_EQ(std::string(kClarity), std::string("clarity"));
}