// ─────────────────────────────────────────────────────────────────────────────
// keymaps.cpp tests — the <Tex> matcher and the SwitchOperation stripper.
//
// These are the two functions where a divergence from Python's regex semantics
// would silently disable the blind fix. Both are tested against the REAL
// smk.conf element layout, which puts comm="…" on the FOLLOWING line behind a
// tab:
//
//   <Tex id="10004" width="1024" … path="225154410"
//       comm="信箱"/>
// ─────────────────────────────────────────────────────────────────────────────
#include "harness.hpp"

#include "glt/core/db.hpp"
#include "glt/core/keymaps.hpp"
#include "glt/core/strings.hpp"

#include <windows.h>

#include <cstring>
#include <string>

using namespace glt::keymaps;

namespace {

// Verbatim element from a live smk.conf, with its real line break and tab.
std::string tex_element(int id, const char* comm) {
    std::string s = "<Tex id=\"" + std::to_string(id) +
                    "\" width=\"1024\" height=\"1024\" max_bufsize=\"20480\" "
                    "c1=\"236855296\" c2=\"202247694\" cut_width=\"40\" "
                    "cut_height=\"46\" path=\"225154410\"\n\tcomm=\"";
    s += comm;
    s += "\"/>\n";
    return s;
}

} // namespace

// ── <Tex> discovery ──────────────────────────────────────────────────────────

GLT_TEST(TexIds, enumerates_all_ids) {
    std::string doc = "<root>" + tex_element(10001, "a") + tex_element(10002, "b") +
                      tex_element(10046, "c") + "</root>";
    const auto ids = tex_ids_in_text(doc);

    CHECK_EQ(ids.size(), std::size_t{3});
    CHECK_EQ(ids[0], 10001);
    CHECK_EQ(ids[1], 10002);
    CHECK_EQ(ids[2], 10046);
}

GLT_TEST(TexIds, deduplicates) {
    std::string doc = tex_element(10001, "a") + tex_element(10001, "a");
    CHECK_EQ(tex_ids_in_text(doc).size(), std::size_t{1});
}

GLT_TEST(TexIds, empty_and_malformed_documents) {
    CHECK_EQ(tex_ids_in_text("").size(), std::size_t{0});
    CHECK_EQ(tex_ids_in_text("<root></root>").size(), std::size_t{0});
    // No digits between the quotes: must not match, must not loop forever.
    CHECK_EQ(tex_ids_in_text("<Tex id=\"\" width=\"1\"/>").size(), std::size_t{0});
}

// ── <Tex> blinding ───────────────────────────────────────────────────────────

GLT_TEST(Blind, removes_a_multiline_element_and_reports_comm) {
    std::string doc = "<root>" + tex_element(10004, "\xE9\x82\xAE\xE7\xAE\xB1") +
                      tex_element(10005, "keep me") + "</root>";

    TexMatch m;
    CHECK(blind_tex_in_text(doc, 10004, &m));

    CHECK_EQ(m.comm, std::string("\xE9\x82\xAE\xE7\xAE\xB1")); // 信箱
    CHECK(doc.find("id=\"10004\"") == std::string::npos);
    CHECK(doc.find("10005") != std::string::npos); // neighbours untouched
    CHECK(doc.rfind("<root>", 0) == 0);
    CHECK(doc.rfind("</root>") == doc.size() - 7);
}

GLT_TEST(Blind, is_idempotent) {
    std::string doc = "<root>" + tex_element(10046, "skill") + "</root>";

    CHECK(blind_tex_in_text(doc, 10046));
    // Second attempt must report "absent" so the UI can say so, not corrupt
    // the document.
    CHECK(!blind_tex_in_text(doc, 10046));
    CHECK(doc.find("id=\"10046\"") == std::string::npos);
}

GLT_TEST(Blind, does_not_match_a_longer_id) {
    // '<Tex id="100046"' must NOT be removed when asked to blind 10004.
    std::string doc = "<root>" + tex_element(100046, "unrelated") + "</root>";

    CHECK(!blind_tex_in_text(doc, 10004));
    CHECK(doc.find("100046") != std::string::npos);
}

GLT_TEST(Blind, removes_both_tex_series) {
    // 10xxx primary + 30xxx twin, which is the pair the engine matches as two
    // bindings for the same switch.
    std::string doc =
        "<root>" + tex_element(10046, "skill") + tex_element(30046, "skill twin") +
        tex_element(14600, "unrelated") + "</root>";

    CHECK(blind_tex_in_text(doc, 10046));
    CHECK(blind_tex_in_text(doc, 30046));
    CHECK(doc.find("10046") == std::string::npos);
    CHECK(doc.find("30046") == std::string::npos);
    CHECK(doc.find("14600") != std::string::npos);
}

GLT_TEST(Blind, keeps_the_element_order_of_the_remainder) {
    std::string doc = "<root>" + tex_element(10001, "a") + tex_element(10004, "b") +
                      tex_element(10005, "c") + "</root>";

    CHECK(blind_tex_in_text(doc, 10004));

    const auto a = doc.find("10001");
    const auto c = doc.find("10005");
    CHECK(a != std::string::npos);
    CHECK(c != std::string::npos);
    CHECK(a < c);
}

GLT_TEST(Blind, handles_a_self_closing_element_with_no_comm) {
    std::string doc = "<root><Tex id=\"10004\" width=\"1\"/></root>";
    TexMatch m;
    CHECK(blind_tex_in_text(doc, 10004, &m));
    CHECK_EQ(m.comm, std::string(""));
    CHECK_EQ(doc, std::string("<root></root>"));
}

GLT_TEST(Blind, does_not_treat_a_greater_than_inside_an_attribute_as_the_end) {
    // comm="a>b" would terminate the tag early if the scanner did not honour
    // quoted attribute values.
    std::string doc = "<root><Tex id=\"10004\" comm=\"a>b\"/></root>";
    TexMatch m;
    CHECK(blind_tex_in_text(doc, 10004, &m));
    CHECK_EQ(m.comm, std::string("a>b"));
}

// ── SwitchOperation stripping ────────────────────────────────────────────────

GLT_TEST(Flatten, strips_the_self_closing_form) {
    const std::string xml =
        "<KeyMapSolution><Key a=\"1\"/><SwitchOperation id=\"9\"/></KeyMapSolution>";
    const std::string out = flatten_in_place(xml);

    CHECK(out.find("SwitchOperation") == std::string::npos);
    CHECK(out.find("<Key a=\"1\"/>") != std::string::npos);
}

GLT_TEST(Flatten, strips_the_paired_form_including_its_body) {
    const std::string xml =
        "<KeyMapSolution><Key a=\"1\"/><SwitchOperation id=\"9\">\n  <Rule x=\"1\"/>\n"
        "</SwitchOperation><Key b=\"2\"/></KeyMapSolution>";
    const std::string out = flatten_in_place(xml);

    CHECK(out.find("SwitchOperation") == std::string::npos);
    CHECK(out.find("Rule") == std::string::npos);
    CHECK(out.find("<Key a=\"1\"/>") != std::string::npos);
    CHECK(out.find("<Key b=\"2\"/>") != std::string::npos);
}

GLT_TEST(Flatten, strips_several) {
    const std::string xml =
        "<r><SwitchOperation/><Key a=\"1\"/>"
        "<SwitchOperation><Rule/></SwitchOperation>"
        "<SwitchOperation x=\"1\"/>"
        "<Key b=\"2\"/></r>";
    const std::string out = flatten_in_place(xml);

    CHECK(out.find("SwitchOperation") == std::string::npos);
    CHECK(out.find("Rule") == std::string::npos);
    CHECK(out.find("<Key a=\"1\"/>") != std::string::npos);
    CHECK(out.find("<Key b=\"2\"/>") != std::string::npos);
}

GLT_TEST(Flatten, preserves_the_wrapper_and_all_other_fields) {
    // flatten_in_place is used for the mode-145 blobs, where re-wrapping would
    // discard fields GameLoop wrote itself.
    const std::string xml =
        "<KeyMapSolution SolutionID=\"x\" SolutionName=\"Multi Player\" "
        "InputType=\"1\"><Key a=\"1\"/></KeyMapSolution>";
    const std::string out = flatten_in_place(xml);

    CHECK_EQ(out, xml);
}

GLT_TEST(Flatten, does_not_touch_a_similarly_named_element) {
    // <SwitchOperations> is a different element and must survive.
    const std::string xml = "<r><SwitchOperations a=\"1\"/><SwitchOperation/></r>";
    const std::string out = flatten_in_place(xml);

    CHECK(out.find("<SwitchOperations a=\"1\"/>") != std::string::npos);
    CHECK(out.find("<SwitchOperation/>") == std::string::npos);
}

GLT_TEST(Flatten, already_flat_input_is_unchanged) {
    const std::string xml = "<KeyMapSolution><Key a=\"1\"/><Key b=\"2\"/></KeyMapSolution>";
    CHECK_EQ(flatten_in_place(xml), xml);
}

GLT_TEST(Flatten, handles_empty_and_unterminated) {
    CHECK_EQ(flatten_in_place(""), std::string(""));

    // An unterminated paired element must not eat the rest of the document.
    const std::string xml = "<r><SwitchOperation><Rule/>";
    const std::string out = flatten_in_place(xml);
    CHECK(out.find("Rule") != std::string::npos);
}

// ── flatten_blob ─────────────────────────────────────────────────────────────

GLT_TEST(FlattenBlob, wraps_and_strips) {
    const std::string official =
        "<x><SwitchOperation id=\"1\"/><Key a=\"1\"/></x>";
    const std::string out = flatten_blob(official, "1063553", "DMZ");

    CHECK(out.find("SwitchOperation") == std::string::npos);
    CHECK(out.rfind("<KeyMapSolution", 0) == 0);
    CHECK(out.size() >= 17);
    CHECK(out.compare(out.size() - std::strlen("</KeyMapSolution>"),
                      std::strlen("</KeyMapSolution>"),
                      "</KeyMapSolution>") == 0);

    // SolutionID carries the JSON blob, XML-escaped.
    CHECK(out.find("&quot;id&quot;:&quot;1063553&quot;") != std::string::npos);
    CHECK(out.find("SolutionName=\"DMZ\"") != std::string::npos);
    CHECK(out.find("InputType=\"1\"") != std::string::npos);
    CHECK(out.find("SilentUpdate=\"0\"") != std::string::npos);
}

GLT_TEST(FlattenBlob, escapes_a_hostile_solution_name) {
    const std::string out = flatten_blob("<x/>", "1", R"(a"b<c)");
    CHECK(out.find("a\"b<c>") == std::string::npos);
    CHECK(out.find("&quot;") != std::string::npos);
}

// ── Key naming ───────────────────────────────────────────────────────────────

GLT_TEST(Keys, match_the_verified_schema) {
    // Verified against a live Configs.db. A typo in any of these turns a fix
    // into a silent no-op that reads to the user as "nothing happened".
    constexpr const char* pkg = "com.activision.callofduty.shooter";

    CHECK_EQ(mode_key(pkg, "145"),
             std::string("keymap_mode.unlogin.com.activision.callofduty.shooter.145"));
    CHECK_EQ(blob_key(pkg, "146", "146"),
             std::string("keymap_data.unlogin.com.activision.callofduty.shooter.146.146"));
    CHECK_EQ(official_blob_key(pkg, "531686", "1063553"),
             std::string(
                 "offcial_keymap_data2.com.activision.callofduty.shooter.531686.1063553"));
    CHECK_EQ(official_config_key(pkg),
             std::string("offcial_config2.com.activision.callofduty.shooter"));
    CHECK_EQ(lastmodeid_key(pkg),
             std::string("lastmodeid.unlogin.com.activision.callofduty.shooter"));
    CHECK_EQ(recentlyused_key(pkg),
             std::string("recentlyused_mode.com.activision.callofduty.shooter"));
    CHECK_EQ(smk_key(pkg),
             std::string("androws.com.activision.callofduty.shooter.smk"));
    CHECK_EQ(local_user_config_key(pkg),
             std::string("androws.com.activision.callofduty.shooter.local_user_config"));
}

GLT_TEST(Keys, preserve_the_offcial_misspelling) {
    // GameLoop's own typo. Correcting it to "official" would address a row
    // that does not exist and, for the guarded rows, silently bypass the
    // trigger that is supposed to keep us out.
    constexpr const char* pkg = "p";
    const std::string k = official_blob_key(pkg, "146", "146");
    CHECK(k.rfind("offcial_", 0) == 0);
    CHECK(k.find("official_") == std::string::npos);
}

// ── tex_to_switch ────────────────────────────────────────────────────────────

GLT_TEST(TexToSwitch, subtracts_ten_thousand) {
    CHECK_EQ(tex_to_switch(10004), 4);
    CHECK_EQ(tex_to_switch(10046), 46);
    CHECK_EQ(tex_to_switch(30046), 20046);
}

// ── jump_tex_ids against fixture DBs ─────────────────────────────────────────
// Newer builds suffix the jump-table key (version + policy + hash). Reading
// only the exact classic key returns nothing there, the caller falls back to
// the stale 10004/10046 ids, and live triggers for the other mode stay in
// smk.conf. These pin the widened lookup.

namespace {

std::wstring jump_scratch_dir() {
    wchar_t dir[MAX_PATH];
    const DWORD n = ::GetTempPathW(MAX_PATH, dir);
    return n > 0 && n < MAX_PATH ? std::wstring(dir, n) : std::wstring(L".");
}

void make_jump_db(const std::wstring& p) {
    glt::str::remove_file(p);
    glt::db::Connection con(p, 5000);
    (void)con.execute("CREATE TABLE key_map_configs_cache_official "
                      "(key TEXT PRIMARY KEY, value0 TEXT, value1 TEXT)");
    (void)con.execute("CREATE TABLE configs (key TEXT PRIMARY KEY, value TEXT)");
}

void put_jump_row(glt::db::Connection& con, const std::string& key, const std::string& xml) {
    (void)con.execute("INSERT OR REPLACE INTO key_map_configs_cache_official (key, value0, value1) "
                      "VALUES (?, ?, ?)",
                      {glt::db::Value(key), glt::db::Value(""), glt::db::Value(xml)});
}

// Mode 13 active (the newer generation): TextureIds 46 and 12 jump to mode
// 2220; 56 lands inside the active mode; 4 (lobby mailbox) carries no ModeID
// and is an in-mode switch on this generation, never a jump trigger.
constexpr const char* kJumpXml13 =
    "<Item>"
    "<Switch Name=\"Email\" TextureId=\"4\"></Switch>"
    "<Switch Name=\"SkillCircle\" TextureId=\"46\" ModeID=\"2220\"></Switch>"
    "<Switch Name=\"Parachute1\" TextureId=\"12\" ModeID=\"2220\"></Switch>"
    "<Switch Name=\"Diamond1\" TextureId=\"56\" ModeID=\"13\"></Switch>"
    "</Item>";

} // namespace

GLT_TEST(JumpTexIds, suffixed_key_is_found_on_newer_builds) {
    const std::wstring p = glt::str::path_join(
        jump_scratch_dir(), L"glt_jump_suffixed.db");
    make_jump_db(p);
    {
        glt::db::Connection con(p, 5000);
        put_jump_row(con,
                     "offcial_config2.com.example.shooter.2.7.0.19.12.policy1."
                     "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                     kJumpXml13);
        const auto ids = jump_tex_ids(con, "com.example.shooter", "13");
        CHECK_EQ(ids.size(), std::size_t{4});
        if (ids.size() == 4) {
            CHECK_EQ(ids[0], 10012);
            CHECK_EQ(ids[1], 10046);
            CHECK_EQ(ids[2], 30012);
            CHECK_EQ(ids[3], 30046);
        }
    }
    (void)glt::str::remove_file(p);
}

GLT_TEST(JumpTexIds, exact_key_still_works_and_rows_union) {
    const std::wstring p = glt::str::path_join(jump_scratch_dir(), L"glt_jump_exact.db");
    make_jump_db(p);
    {
        glt::db::Connection con(p, 5000);
        put_jump_row(con, "offcial_config2.com.example.shooter", kJumpXml13);
        put_jump_row(con, "offcial_config2.com.example.shooter.9.policy1.deadbeef",
                     "<Item><Switch Name=\"X\" TextureId=\"46\" ModeID=\"2221\">"
                     "</Switch></Item>");
        const auto ids = jump_tex_ids(con, "com.example.shooter", "13");
        // Union of both rows, deduplicated: still exactly the four above.
        CHECK_EQ(ids.size(), std::size_t{4});
        const auto tags = jump_tags(con, "com.example.shooter");
        // Every ModeID-bearing tag across both rows (incl. the active-mode
        // one at TextureId 56): 3 + 1.
        CHECK_EQ(tags.size(), std::size_t{4});
    }
    (void)glt::str::remove_file(p);
}

GLT_TEST(JumpTexIds, empty_when_no_jump_row) {
    const std::wstring p = glt::str::path_join(jump_scratch_dir(), L"glt_jump_empty.db");
    make_jump_db(p);
    {
        glt::db::Connection con(p, 5000);
        CHECK(jump_tex_ids(con, "com.example.shooter", "145").empty());
    }
    (void)glt::str::remove_file(p);
}