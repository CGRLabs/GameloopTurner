#include "glt/ui/icon.hpp"

#include <windows.h>
#include <d3d11.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace glt::ui::icon {
namespace {

ID3D11Texture2D* g_tex = nullptr;
ID3D11ShaderResourceView* g_srv = nullptr;
int g_w = 0;
int g_h = 0;

} // namespace

bool init(ID3D11Device* device) {
    shutdown();
    if (!device) return false;

    // Resource 1 in glt_resources.rc is mythic.ico (16..128 px). Ask for the
    // largest size the .ico carries so the sidebar/intro stay crisp at 150%.
    HINSTANCE mod = ::GetModuleHandleW(nullptr);
    HICON hicon = nullptr;
    for (int s : {128, 64, 48, 32}) {
        hicon = static_cast<HICON>(::LoadImageW(mod, MAKEINTRESOURCEW(1), IMAGE_ICON, s, s,
                                                LR_DEFAULTCOLOR));
        if (hicon) break;
    }
    if (!hicon) return false;

    ICONINFO ii{};
    if (!::GetIconInfo(hicon, &ii)) {
        ::DestroyIcon(hicon);
        return false;
    }

    BITMAP bm{};
    if (!ii.hbmColor || ::GetObjectW(ii.hbmColor, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 ||
        bm.bmHeight <= 0) {
        if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
        if (ii.hbmMask) ::DeleteObject(ii.hbmMask);
        ::DestroyIcon(hicon);
        return false;
    }

    const int w = bm.bmWidth;
    const int h = bm.bmHeight;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // top-down rows
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);
    HDC dc = ::GetDC(nullptr);
    const int got = ::GetDIBits(dc, ii.hbmColor, 0, static_cast<UINT>(h), px.data(), &bi,
                                DIB_RGB_COLORS);
    ::ReleaseDC(nullptr, dc);
    ::DeleteObject(ii.hbmColor);
    ::DeleteObject(ii.hbmMask);
    ::DestroyIcon(hicon);
    if (got == 0) return false;

    // Some 32-bit icon bitmaps arrive with an all-zero alpha channel. Derive
    // alpha from the colour so the icon does not render fully transparent.
    bool any_alpha = false;
    for (std::size_t i = 3; i < px.size(); i += 4) {
        if (px[i] != 0) {
            any_alpha = true;
            break;
        }
    }
    if (!any_alpha) {
        for (std::size_t i = 0; i < px.size(); i += 4) {
            px[i + 3] = (px[i] != 0 || px[i + 1] != 0 || px[i + 2] != 0) ? 255 : 0;
        }
    }
    for (std::size_t i = 0; i < px.size(); i += 4) std::swap(px[i], px[i + 2]); // BGRA -> RGBA

    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA sd{};
    sd.pSysMem = px.data();
    sd.SysMemPitch = static_cast<UINT>(w * 4);

    if (FAILED(device->CreateTexture2D(&td, &sd, &g_tex)) || !g_tex) {
        shutdown();
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
    vd.Format = td.Format;
    vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    vd.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(g_tex, &vd, &g_srv)) || !g_srv) {
        shutdown();
        return false;
    }
    g_w = w;
    g_h = h;
    return true;
}

ImTextureID texture() {
    return g_srv ? static_cast<ImTextureID>(reinterpret_cast<intptr_t>(g_srv)) : ImTextureID(0);
}

int width() { return g_w; }
int height() { return g_h; }

void shutdown() {
    if (g_srv) {
        g_srv->Release();
        g_srv = nullptr;
    }
    if (g_tex) {
        g_tex->Release();
        g_tex = nullptr;
    }
    g_w = 0;
    g_h = 0;
}

} // namespace glt::ui::icon
