#include "glt/ui/fonts.hpp"

#include "glt/core/strings.hpp"

#include <windows.h>

namespace glt::ui::fonts {
namespace {

Fonts g_fonts;
int g_current_scale = -1;
std::vector<std::string> g_diagnostics;

struct Candidate {
    const wchar_t* file;
    const char* label;
};

// Probed in order; the first readable file wins. Segoe UI Variable is the
// Windows 11 default and looks noticeably better, but only ships on 11+.
constexpr Candidate kSans[] = {
    {L"C://Windows//Fonts//segoeui.ttf", "Segoe UI"},
    {L"C://Windows//Fonts//segoeuib.ttf", "Segoe UI Bold"},
    {L"C://Windows//Fonts//tahoma.ttf", "Tahoma"},
};
constexpr Candidate kSemibold[] = {
    {L"C://Windows//Fonts//seguisb.ttf", "Segoe UI Semibold"},
    {L"C://Windows//Fonts//segoeuib.ttf", "Segoe UI Bold"},
};
constexpr Candidate kMono[] = {
    {L"C://Windows//Fonts//consola.ttf", "Consolas"},
    {L"C://Windows//Fonts//cour.ttf", "Courier New"},
};
constexpr Candidate kSymbol[] = {
    {L"C://Windows//Fonts//seguisym.ttf", "Segoe UI Symbol"},
    {L"C://Windows//Fonts//seguiemj.ttf", "Segoe UI Emoji"},
};
constexpr Candidate kIcons[] = {
    {L"C://Windows//Fonts//segmdl2.ttf", "Segoe MDL2 Assets"},
    {L"C://Windows//Fonts//seguisym.ttf", "Segoe UI Symbol"},
};

// ── Lean per-role glyph ranges ───────────────────────────────────────────────
// kGlyphRanges in the header stays intact for full-coverage tests, but it
// includes the entire 6400-glyph MDL2 Private Use Area. Rasterising that for
// every face at every size inflated the atlas to hundreds of MB and slowed
// startup. Each role now gets only what it can draw:
//   text faces    Latin/Arabic/Cyrillic/Vietnamese + punctuation/symbols
//   symbol merge  Segoe UI Symbol only (0x2000-0x2BFF)
//   icon merge    MDL2 PUA only (0xE000-0xF8FF), only on icon-bearing fonts
constexpr ImWchar kTextRanges[] = {
    0x0020, 0x024F,  // Basic Latin, Latin-1, Latin Extended-A/B
    0x0400, 0x04FF,  // Cyrillic
    0x0600, 0x06FF,  // Arabic
    0x1E00, 0x1EFF,  // Vietnamese diacritics
    0x2000, 0x206F,  // punctuation
    0x2100, 0x214F,  // letterlike symbols (U+2139 info)
    0x2190, 0x21FF,  // arrows
    0x25A0, 0x25FF,  // geometric shapes
    0x2600, 0x26FF,  // misc symbols
    0x2700, 0x27BF,  // dingbats
    0,
};
// Symbol fallback: only the blocks containing glyphs the UI actually draws
// (arrows, box drawing, geometric shapes, ★ ⚠ ✓ ✗ etc.).
constexpr ImWchar kSymbolRanges[] = {
    0x2100, 0x214F,
    0x2190, 0x21FF,
    0x2500, 0x257F,
    0x25A0, 0x25FF,
    0x2600, 0x26FF,
    0x2700, 0x27BF,
    0,
};
// MDL2 icon merge: exactly the 28 icon codepoints used across the UI (instead
// of the whole 6400-glyph Private Use Area). Keep sorted and paired.
constexpr ImWchar kIconRanges[] = {
    0xE12B, 0xE12B, 0xE711, 0xE711, 0xE713, 0xE713, 0xE714, 0xE714,
    0xE72C, 0xE72C, 0xE73E, 0xE73E, 0xE74D, 0xE74D, 0xE74E, 0xE74E,
    0xE768, 0xE768, 0xE774, 0xE774, 0xE777, 0xE777, 0xE7EF, 0xE7EF,
    0xE7F8, 0xE7F8, 0xE80F, 0xE80F, 0xE823, 0xE823, 0xE838, 0xE838,
    0xE895, 0xE895, 0xE896, 0xE896, 0xE8A5, 0xE8A5, 0xE8A7, 0xE8A7,
    0xE8B7, 0xE8B7, 0xE8B9, 0xE8B9, 0xE8C8, 0xE8C8, 0xE8EC, 0xE8EC,
    0xE945, 0xE945, 0xE946, 0xE946, 0xE9D5, 0xE9D5, 0xE9D9, 0xE9D9,
    0,
};

// Returns the first readable file in a candidate list as a UTF-8 path, or "".
//
// The conversion matters: AddFontFromFileTTF takes a `const char*` path in
// 1.91.x (the wchar_t overload only exists in some forks), so the path is
// converted once here rather than at every call site.
std::string first_existing(const Candidate* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        if (str::file_exists(list[i].file)) return str::to_utf8(std::wstring_view(list[i].file));
    }
    return {};
}

void note_missing(const char* what, const Candidate* list, std::size_t n) {
    std::string msg = std::string("font: no face found for ") + what + " (tried";
    for (std::size_t i = 0; i < n; ++i) {
        if (i) msg += ", ";
        msg += list[i].label;
    }
    msg += ")";
    g_diagnostics.push_back(std::move(msg));
}

// Fills in the three fields this app actually wants, and nothing else.
//
// DO NOT memset THIS STRUCT.
// -------------------------
// ImFontConfig's constructor memset()s itself and then sets the defaults that
// make a font rasterise at all:
//
//     GlyphMaxAdvanceX      = FLT_MAX
//     RasterizerMultiply    = 1.0f
//     RasterizerDensity     = 1.0f
//     FontDataOwnedByAtlas  = true
//
// A bare memset(this, 0, sizeof(*this)) here — which is what this function used
// to do — silently destroys every one of them, and ImGui's own guard
// (imgui_draw.cpp, `IM_ASSERT(RasterizerDensity > 0.0f && "Is ImFontConfig
// struct correctly initialized?")`) compiles out in a release build. The
// consequences, all of them invisible at compile time and at run time:
//
//   RasterizerDensity == 0   -> font_size = size * 0 == 0
//                            -> stbtt_ScaleForPixelHeight(0) -> every glyph
//                               metric is 0, so nothing is ever rasterised.
//   RasterizerMultiply == 0  -> the coverage lookup table multiplies every
//                               glyph's alpha to 0, so what IS rasterised
//                               is invisible.
//   GlyphMaxAdvanceX == 0    -> ImClamp(advance, 0, 0) == 0 in AddGlyph(), so
//                               every glyph advances 0 px and all text stacks
//                               on top of itself at the same x.
//   FontDataOwnedByAtlas == false -> the atlas never frees the TTF buffers.
//
// The net effect is a UI whose window, cards and buttons all draw perfectly and
// whose entire text layer is blank. Default-construct and overwrite only what
// you intend to change.
void base_config(ImFontConfig& cfg) {
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
}

// Adds one face at one size, with no merging (mono faces, no icons).
ImFont* add_plain(ImFontAtlas* atlas, float px, const Candidate* list, std::size_t n,
                  const char* name) {
    const std::string path = first_existing(list, n);
    if (path.empty()) {
        note_missing(name, list, n);
        return nullptr;
    }

    ImFontConfig cfg;
    base_config(cfg);
    ImFont* f = atlas->AddFontFromFileTTF(path.c_str(), px, &cfg, kTextRanges);
    if (!f) {
        g_diagnostics.push_back(std::string("font: rasterise failed for ") + list[0].label);
    }
    return f;
}

// Adds a primary UI face and, when requested, merges the symbol face (0x2000-
// 0x2BFF only) and the MDL2 icon face (PUA only). Title/hero faces skip both;
// only icon-bearing roles (body/small/nav/heading) pay for the icon range.
ImFont* add_ui_font(ImFontAtlas* atlas, float px, const Candidate* list, std::size_t n,
                    const char* name, bool with_symbols, bool with_icons) {
    const std::string path = first_existing(list, n);
    if (path.empty()) {
        note_missing(name, list, n);
        return nullptr;
    }

    ImFontConfig cfg;
    base_config(cfg);
    ImFont* f = atlas->AddFontFromFileTTF(path.c_str(), px, &cfg, kTextRanges);
    if (!f) {
        g_diagnostics.push_back(std::string("font: rasterise failed for ") + list[0].label);
        return nullptr;
    }

    if (with_symbols) {
        const std::string extra = first_existing(kSymbol, 2);
        if (!extra.empty()) {
            ImFontConfig merge;
            base_config(merge);
            merge.MergeMode = true;
            atlas->AddFontFromFileTTF(extra.c_str(), px, &merge, kSymbolRanges);
        }
    }
    if (with_icons) {
        const std::string extra = first_existing(kIcons, 2);
        if (!extra.empty()) {
            ImFontConfig merge;
            base_config(merge);
            merge.MergeMode = true;
            atlas->AddFontFromFileTTF(extra.c_str(), px, &merge, kIconRanges);
        }
    }
    return f;
}

} // namespace

Rebuild rebuild(int dpi_scale) {
    if (dpi_scale < kMinScale) dpi_scale = kMinScale;
    if (dpi_scale > kMaxScale) dpi_scale = kMaxScale;
    dpi_scale = ((dpi_scale + kScaleStep / 2) / kScaleStep) * kScaleStep;

    if (dpi_scale == g_current_scale) return Rebuild::Unchanged;
    g_current_scale = dpi_scale;

    g_diagnostics.clear();
    g_fonts = Fonts{};

    const float s = static_cast<float>(dpi_scale) / 100.0f;

    // ImGuiIO::Fonts is a POINTER in 1.91.x, not a reference — &io.Fonts
    // would be ImFontAtlas**, which is exactly one level too many.
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    atlas->Clear();

    // Larger by default than the legacy 14/12 px body sizes: the redesigned UI
    // relies on comfortable reading, and the scale dropdown still reaches down
    // to the small sizes for users who want it tighter.
    g_fonts.body       = add_ui_font(atlas, 16.0f * s, kSans, IM_ARRAYSIZE(kSans),
                                      "Segoe UI 16", true, true);
    g_fonts.small_text = add_ui_font(atlas, 14.0f * s, kSans, IM_ARRAYSIZE(kSans),
                                      "Segoe UI 14", true, true);
    g_fonts.nav        = add_ui_font(atlas, 17.0f * s, kSans, IM_ARRAYSIZE(kSans),
                                      "Segoe UI 17", true, true);
    // Heading renders icons as well as text (setting tiles, buttons, nav_active),
    // so it merges symbol + MDL2 like the body faces.
    g_fonts.heading    = add_ui_font(atlas, 17.0f * s, kSemibold, IM_ARRAYSIZE(kSemibold),
                                      "Segoe UI Semibold 17", true, true);
    g_fonts.title      = add_ui_font(atlas, 26.0f * s, kSemibold, IM_ARRAYSIZE(kSemibold),
                                      "Segoe UI Semibold 26", true, false);
    g_fonts.app_title  = add_ui_font(atlas, 28.0f * s, kSemibold, IM_ARRAYSIZE(kSemibold),
                                      "Segoe UI Semibold 28", false, false);
    g_fonts.hero       = add_ui_font(atlas, 38.0f * s, kSemibold, IM_ARRAYSIZE(kSemibold),
                                      "Segoe UI Semibold 38", false, false);
    g_fonts.mono       = add_plain(atlas, 15.0f * s, kMono, IM_ARRAYSIZE(kMono), "Consolas 15");
    g_fonts.mono_small = add_plain(atlas, 14.0f * s, kMono, IM_ARRAYSIZE(kMono), "Consolas 14");

    // The active nav item reuses the semibold face — there is no separate bold
    // 15 px entry, and synthesising one would just be the same bytes.
    g_fonts.nav_active = g_fonts.heading;

    if (g_fonts.valid()) return Rebuild::Ok;

    // Total failure (stripped Windows, redirected Fonts folder). Hand back the
    // default face so the app still runs and says so, rather than crashing or
    // rendering invisible text.
    g_diagnostics.push_back(
        "font: falling back to the ImGui default face - text will look wrong");
    atlas->Clear();

    ImFontConfig cfg;
    base_config(cfg);
    cfg.SizePixels = 15.0f * s;

    g_fonts.body = atlas->AddFontDefault(&cfg);
    g_fonts.small_text = g_fonts.body;
    g_fonts.nav = g_fonts.body;
    g_fonts.heading = g_fonts.body;
    g_fonts.nav_active = g_fonts.body;
    g_fonts.title = g_fonts.body;
    g_fonts.app_title = g_fonts.body;
    g_fonts.hero = g_fonts.body;
    g_fonts.mono = g_fonts.body;
    g_fonts.mono_small = g_fonts.body;
    return Rebuild::Fallback;
}

const Fonts& current() { return g_fonts; }

ImFont* body() {
    return g_fonts.body ? g_fonts.body : ImGui::GetFont();
}

const std::vector<std::string>& diagnostics() { return g_diagnostics; }

} // namespace glt::ui::fonts