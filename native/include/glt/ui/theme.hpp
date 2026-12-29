// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/theme.hpp — "Aurora" dark palette + metrics (v3 visual refresh).
//
// Deep navy surfaces, crisp cool borders, vivid accent with a secondary glow
// tone used for gradients/highlights. Every colour the UI draws comes from
// here, so the look is defined in one place. The accent preset can be switched
// live from Settings (indigo / amber / emerald / violet).
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <imgui.h>

#include <cstdint>
#include <string_view>

#include "glt/core/log.hpp"

namespace glt::ui::theme {

struct Rgb {
    float r, g, b, a;
};

[[nodiscard]] constexpr ImVec4 vec(Rgb c) { return ImVec4(c.r, c.g, c.b, c.a); }

[[nodiscard]] inline ImU32 u32(Rgb c) { return ImGui::ColorConvertFloat4ToU32(vec(c)); }
[[nodiscard]] inline ImU32 u32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

// ── Surfaces ─────────────────────────────────────────────────────────────────
inline constexpr Rgb kBgPrimary   {0.043f, 0.067f, 0.125f, 1.0f}; // #0B1120 canvas
inline constexpr Rgb kBgSidebar   {0.031f, 0.051f, 0.102f, 1.0f}; // #080D1A sidebar
inline constexpr Rgb kBgCard      {0.067f, 0.102f, 0.180f, 1.0f}; // #111A2E cards
inline constexpr Rgb kBgHover     {0.094f, 0.141f, 0.239f, 1.0f}; // #18243D hover
inline constexpr Rgb kBgActive    {0.133f, 0.192f, 0.329f, 1.0f}; // #223154 active
inline constexpr Rgb kBorder      {0.137f, 0.196f, 0.314f, 1.0f}; // #233250 hairline
inline constexpr Rgb kInput       {0.051f, 0.082f, 0.149f, 1.0f}; // #0D1526 inputs

// Accent-linked (mutable; changed live by set_accent on the UI thread).
// Default accent is sampled directly from mythic.png (the app icon): #EA542A.
inline Rgb kAccent      {0.918f, 0.329f, 0.165f, 1.0f}; // #EA542A Icon Ember
inline Rgb kAccentHover {1.000f, 0.420f, 0.271f, 1.0f}; // #FF6B45
inline Rgb kAccentDim   {0.918f, 0.329f, 0.165f, 0.18f};
inline Rgb kAccent2     {1.000f, 0.635f, 0.227f, 1.0f}; // #FFA23A warm glow
inline Rgb kOnAccent    {1.0f, 1.0f, 1.0f, 1.0f};
inline Rgb kBorderHero  {0.918f, 0.329f, 0.165f, 0.85f};

// Status.
inline constexpr Rgb kOk       {0.204f, 0.827f, 0.600f, 1.0f}; // #34D399
inline constexpr Rgb kWarn     {0.984f, 0.749f, 0.141f, 1.0f}; // #FBBF24
inline constexpr Rgb kError    {0.973f, 0.443f, 0.443f, 1.0f}; // #F87171
inline constexpr Rgb kNeutral  {0.392f, 0.455f, 0.545f, 1.0f}; // #64748B
inline constexpr Rgb kInfo     {0.220f, 0.741f, 0.973f, 1.0f}; // #38BDF8

inline constexpr Rgb kOkBg     {0.204f, 0.827f, 0.600f, 0.14f};
inline constexpr Rgb kWarnBg   {0.984f, 0.749f, 0.141f, 0.14f};
inline constexpr Rgb kErrorBg  {0.973f, 0.443f, 0.443f, 0.14f};
inline constexpr Rgb kInfoBg   {0.220f, 0.741f, 0.973f, 0.14f};

// Text.
inline constexpr Rgb kTextPrimary {0.933f, 0.949f, 1.0f, 1.0f}; // #EEF2FF
inline constexpr Rgb kTextMuted   {0.580f, 0.639f, 0.769f, 1.0f}; // #94A3C4
inline constexpr Rgb kTextDim     {0.392f, 0.455f, 0.545f, 1.0f}; // #64748B
inline constexpr Rgb kTextOnDark  {0.035f, 0.051f, 0.098f, 1.0f};

// ── Layout metrics (px, pre-DPI-scale) ───────────────────────────────────────
inline constexpr float kSidebarW   = 252.0f;
inline constexpr float kPagePadX   = 22.0f;
inline constexpr float kPagePadY   = 16.0f;
inline constexpr float kCardPad    = 16.0f;
inline constexpr float kCardRadius = 10.0f;
inline constexpr float kRowGap     = 8.0f;

// Applies the palette and metrics to the current style.
void apply();

// Switches accent preset ("ember" [icon default], "indigo", "emerald",
// "violet"; legacy "amber" -> ember, "blue" -> indigo) and re-applies style.
void set_accent(std::string_view name);

// Full-bleed page scroll container: no outer margin (sidebar + canvas run
// edge-to-edge, scrollbar at the window edge), consistent inner padding.
void begin_page(const char* id);
void end_page();

[[nodiscard]] ImVec4 level_color(log::Level level);

void push_transparent();
void pop_transparent();

// Card surface: unique auto-ID per card (no ID collisions when several cards
// share a page), rounded, bordered, optional status dot + hero border.
void begin_card(const char* title, const ImVec4* dot_color = nullptr,
                bool hero_border = false);
void end_card();

} // namespace glt::ui::theme
