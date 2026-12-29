// ─────────────────────────────────────────────────────────────────────────────
// glt/ui/icon.hpp — the real application icon (embedded resource IDI_ICON1)
// as a DX11 texture, for drawing the actual artwork in the UI (sidebar brand,
// intro) instead of a recoloured redraw.
// ─────────────────────────────────────────────────────────────────────────────
#pragma once

#include <imgui.h>

struct ID3D11Device;

namespace glt::ui::icon {

// Decodes the module's icon resource into an immutable DX11 texture.
// Returns false when the resource is missing or the device rejects it; the UI
// then falls back to the code-drawn emblem.
bool init(ID3D11Device* device);

// 0 when no texture is available.
[[nodiscard]] ImTextureID texture();
[[nodiscard]] int width();
[[nodiscard]] int height();

// Releases the texture + view. Call while the device is still alive.
void shutdown();

} // namespace glt::ui::icon
