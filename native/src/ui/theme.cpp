#include "glt/ui/theme.hpp"

#include "glt/core/log.hpp"

#include <cstdio>
#include <vector>

namespace glt::ui::theme {
namespace {

constexpr ImVec4 c(Rgb v) { return ImVec4(v.r, v.g, v.b, v.a); }

} // namespace

void apply() {
    ImGuiStyle& s = ImGui::GetStyle();

    s.Colors[ImGuiCol_Text]                  = c(kTextPrimary);
    s.Colors[ImGuiCol_TextDisabled]         = c(kTextDim);
    s.Colors[ImGuiCol_WindowBg]             = c(kBgPrimary);
    s.Colors[ImGuiCol_ChildBg]              = ImVec4(0, 0, 0, 0);
    s.Colors[ImGuiCol_PopupBg]              = c(kBgCard);
    s.Colors[ImGuiCol_Border]               = c(kBorder);
    s.Colors[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    s.Colors[ImGuiCol_FrameBg]              = c(kInput);
    s.Colors[ImGuiCol_FrameBgHovered]       = c(kBgHover);
    s.Colors[ImGuiCol_FrameBgActive]        = c(kBgActive);
    s.Colors[ImGuiCol_TitleBg]              = c(kBgPrimary);
    s.Colors[ImGuiCol_TitleBgActive]        = c(kBgCard);
    s.Colors[ImGuiCol_TitleBgCollapsed]     = c(kBgPrimary);
    s.Colors[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    s.Colors[ImGuiCol_ScrollbarGrab]        = ImVec4(0.22f, 0.29f, 0.44f, 0.85f);
    s.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.32f, 0.41f, 0.60f, 0.95f);
    s.Colors[ImGuiCol_ScrollbarGrabActive]  = c(kAccent);
    s.Colors[ImGuiCol_CheckMark]            = c(kAccent);
    s.Colors[ImGuiCol_SliderGrab]           = c(kAccent);
    s.Colors[ImGuiCol_SliderGrabActive]     = c(kAccentHover);
    s.Colors[ImGuiCol_Button]               = c(kBgHover);
    s.Colors[ImGuiCol_ButtonHovered]        = c(kBgActive);
    s.Colors[ImGuiCol_ButtonActive]         = c(kBorder);
    s.Colors[ImGuiCol_Header]               = ImVec4(kAccent.r, kAccent.g, kAccent.b, 0.18f);
    s.Colors[ImGuiCol_HeaderHovered]        = ImVec4(kAccent.r, kAccent.g, kAccent.b, 0.30f);
    s.Colors[ImGuiCol_HeaderActive]         = ImVec4(kAccent.r, kAccent.g, kAccent.b, 0.42f);
    s.Colors[ImGuiCol_Separator]            = c(kBorder);
    s.Colors[ImGuiCol_SeparatorHovered]     = c(kAccent);
    s.Colors[ImGuiCol_ResizeGrip]           = ImVec4(kAccent.r, kAccent.g, kAccent.b, 0.40f);
    s.Colors[ImGuiCol_Tab]                  = c(kBgCard);
    s.Colors[ImGuiCol_TabHovered]           = c(kBgHover);
    s.Colors[ImGuiCol_TabActive]            = c(kBgActive);
    s.Colors[ImGuiCol_TabUnfocused]         = c(kBgCard);
    s.Colors[ImGuiCol_TabUnfocusedActive]   = c(kBgActive);
    s.Colors[ImGuiCol_PlotLines]            = c(kAccent);
    s.Colors[ImGuiCol_PlotLinesHovered]     = c(kAccentHover);
    s.Colors[ImGuiCol_PlotHistogram]        = c(kAccent);
    s.Colors[ImGuiCol_PlotHistogramHovered] = c(kAccentHover);
    s.Colors[ImGuiCol_TableHeaderBg]        = c(kBgHover);
    s.Colors[ImGuiCol_TableBorderStrong]    = c(kBorder);
    s.Colors[ImGuiCol_TableBorderLight]     = ImVec4(0.137f, 0.196f, 0.314f, 0.55f);
    s.Colors[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    s.Colors[ImGuiCol_TableRowBgAlt]        = ImVec4(1, 1, 1, 0.022f);
    s.Colors[ImGuiCol_TextSelectedBg]       = ImVec4(kAccent.r, kAccent.g, kAccent.b, 0.35f);
    s.Colors[ImGuiCol_DragDropTarget]       = c(kAccent);
    s.Colors[ImGuiCol_NavCursor]            = c(kAccent);
    s.Colors[ImGuiCol_NavWindowingHighlight] = c(kAccent);
    s.Colors[ImGuiCol_NavWindowingDimBg]    = ImVec4(0, 0, 0, 0);
    s.Colors[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.015f, 0.025f, 0.055f, 0.72f);

    s.WindowRounding    = 12.0f;
    s.ChildRounding     = kCardRadius;
    s.FrameRounding     = 9.0f;
    s.PopupRounding     = 12.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding      = 10.0f;
    s.TabRounding       = 8.0f;

    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.PopupBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.ScrollbarSize     = 10.0f;
    s.GrabMinSize       = 14.0f;

    // Zero window padding: sidebar and page scroll child sit flush against the
    // client edges (no inset "window inside a window"). Pages add their own
    // padding inside the scroll child via begin_page().
    s.WindowPadding     = ImVec2(0.0f, 0.0f);
    s.FramePadding      = ImVec2(12.0f, 8.0f);
    s.ItemSpacing       = ImVec2(10.0f, kRowGap);
    s.ItemInnerSpacing  = ImVec2(8.0f, 6.0f);
    s.CellPadding       = ImVec2(10.0f, 6.0f);
    s.TouchExtraPadding = ImVec2(2.0f, 2.0f);

    s.WindowTitleAlign  = ImVec2(0.0f, 0.5f);

    s.Alpha                      = 1.0f;
    s.AntiAliasedLines           = true;
    s.AntiAliasedLinesUseTex     = true;
    s.AntiAliasedFill            = true;
    s.CircleTessellationMaxError = 0.16f;
}

void set_accent(std::string_view name) {
    if (name == "indigo" || name == "blue") {
        kAccent      = {0.388f, 0.400f, 0.945f, 1.0f}; // #6366F1 Aurora Indigo
        kAccentHover = {0.506f, 0.549f, 0.973f, 1.0f}; // #818CF8
        kAccent2     = {0.133f, 0.827f, 0.933f, 1.0f}; // #22D3EE cyan glow
        kOnAccent    = {1.0f, 1.0f, 1.0f, 1.0f};
    } else if (name == "emerald") {
        kAccent      = {0.063f, 0.725f, 0.506f, 1.0f}; // #10B981 Mint Emerald
        kAccentHover = {0.204f, 0.827f, 0.600f, 1.0f}; // #34D399
        kAccent2     = {0.176f, 0.831f, 0.749f, 1.0f}; // #2DD4BF teal glow
        kOnAccent    = {0.016f, 0.086f, 0.067f, 1.0f};
    } else if (name == "violet") {
        kAccent      = {0.659f, 0.333f, 0.969f, 1.0f}; // #A855F7 Neon Violet
        kAccentHover = {0.753f, 0.518f, 0.988f, 1.0f}; // #C084FC
        kAccent2     = {0.957f, 0.447f, 0.714f, 1.0f}; // #F472B6 pink glow
        kOnAccent    = {1.0f, 1.0f, 1.0f, 1.0f};
    } else {
        // Default: Icon Ember #EA542A, sampled from mythic.png.
        kAccent      = {0.918f, 0.329f, 0.165f, 1.0f};
        kAccentHover = {1.000f, 0.420f, 0.271f, 1.0f};
        kAccent2     = {1.000f, 0.635f, 0.227f, 1.0f};
        kOnAccent    = {1.0f, 1.0f, 1.0f, 1.0f};
    }
    kAccentDim  = {kAccent.r, kAccent.g, kAccent.b, 0.18f};
    kBorderHero = {kAccent.r, kAccent.g, kAccent.b, 0.85f};
    apply();
}

void begin_page(const char* id) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kPagePadX, kPagePadY));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_None);
}

void end_page() {
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

ImVec4 level_color(log::Level level) {
    switch (level) {
        case log::Level::Success:  return c(kOk);
        case log::Level::Error:    return c(kError);
        case log::Level::Warning:  return c(kWarn);
        case log::Level::Drift:    return c(kWarn);
        case log::Level::Progress: return c(kTextMuted);
        case log::Level::Info:
        default:                   return c(kInfo);
    }
}

void push_transparent() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
}

void pop_transparent() {
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

namespace {
// Tracks whether each open card is a hero card so end_card() can draw the
// matching border after inner widgets have rendered with the normal hairline.
std::vector<bool> g_card_hero_stack;
} // namespace

void begin_card(const char* title, const ImVec4* dot_color, bool hero_border) {
    static int s_last_frame = -1;
    static int s_counter = 0;
    const int frame = ImGui::GetFrameCount();
    if (frame != s_last_frame) {
        s_last_frame = frame;
        s_counter = 0;
    }
    char card_id[40];
    std::snprintf(card_id, sizeof(card_id), "##glt_card_%d", s_counter++);

    const ImVec4 border = hero_border ? c(kBorderHero) : c(kBorder);
    const ImVec4 bg = c(kBgCard);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, kCardRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, hero_border ? 1.6f : 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kCardPad, kCardPad));

    ImGui::BeginChild(card_id, ImVec2(0, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    // The card surface + border were captured by BeginChild; restore the normal
    // style so inputs/combos INSIDE the card keep the navy hairline border.
    ImGui::PopStyleColor(2);
    g_card_hero_stack.push_back(hero_border);

    if (title && *title) {
        if (dot_color) {
            ImGui::TextColored(*dot_color, "\xE2\x97\x8F");
            ImGui::SameLine();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, c(kTextPrimary));
        ImGui::TextUnformatted(title);
        ImGui::PopStyleColor();
    }
}

void end_card() {
    bool hero = false;
    if (!g_card_hero_stack.empty()) {
        hero = g_card_hero_stack.back();
        g_card_hero_stack.pop_back();
    }
    // EndChild draws the card border with the current ImGuiCol_Border.
    ImGui::PushStyleColor(ImGuiCol_Border, hero ? c(kBorderHero) : c(kBorder));
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

} // namespace glt::ui::theme
