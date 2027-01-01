// SPDX-License-Identifier: GPL-2.0-or-later
#include "livepicture_win.h"

#include <dxgi.h>

#include <algorithm>
#include <cmath>

namespace kfenetre::wm
{

using Microsoft::WRL::ComPtr;

namespace
{
// Two functions of dwmapi.dll without a name or documentation. Found and described by ADeltaX. Windows uses them for its own
// previews. If one of them is missing, windows do not wobble.
using CreateSharedThumbnailVisual = HRESULT(WINAPI *)(HWND destination, HWND source, DWORD flags, DWM_THUMBNAIL_PROPERTIES *properties, void *device, void **visual, HTHUMBNAIL *thumbnail);
using QueryWindowThumbnailSourceSize = HRESULT(WINAPI *)(HWND source, BOOL clientAreaOnly, SIZE *size);
constexpr WORD kCreateSharedThumbnailVisual = 147;
constexpr WORD kQueryWindowThumbnailSourceSize = 162;
constexpr DWORD kEnable3D = 0x4000000;

template<typename Function>
Function dwmFunction(WORD ordinal)
{
    const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return dwm ? reinterpret_cast<Function>(reinterpret_cast<void *>(GetProcAddress(dwm, MAKEINTRESOURCEA(ordinal)))) : nullptr;
}

const auto createVisual = dwmFunction<CreateSharedThumbnailVisual>(kCreateSharedThumbnailVisual);
const auto querySize = dwmFunction<QueryWindowThumbnailSourceSize>(kQueryWindowThumbnailSourceSize);

// The shadow is soft, so a small picture of it is enough
constexpr double kShadowPixel = 4;

ComPtr<IDXGIDevice> graphicsDevice(ComPtr<ID3D11DeviceContext> &context)
{
    ComPtr<ID3D11Device> device;
    for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
            break;
        }
    }
    ComPtr<IDXGIDevice> result;
    if (device) {
        device.As(&result);
    }
    return result;
}
} // namespace

LivePicture::LivePicture()
{
    if (!createVisual || !querySize) {
        return;
    }
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"KFenetreLivePicture";
    RegisterClassW(&windowClass);
    m_overlay = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1,
                                nullptr, nullptr, windowClass.hInstance, nullptr);
    if (!m_overlay) {
        return;
    }
    SetLayeredWindowAttributes(m_overlay, 0, 255, LWA_ALPHA);
    SetPropW(m_overlay, L"NonRudeHWND", reinterpret_cast<HANDLE>(1)); // not a full-screen program, although it is as large
    const ComPtr<IDXGIDevice> graphics = graphicsDevice(m_context);
    if (!graphics || FAILED(DCompositionCreateDevice2(graphics.Get(), IID_PPV_ARGS(&m_device))) || FAILED(m_device->CreateTargetForHwnd(m_overlay, TRUE, &m_target))) {
        return;
    }
    ComPtr<IDCompositionVisual> root;
    if (SUCCEEDED(m_device->CreateVisual(&root)) && SUCCEEDED(m_target->SetRoot(root.Get()))) {
        m_root = root;
    }
}

LivePicture::~LivePicture()
{
    clear();
    if (m_overlay) {
        RemovePropW(m_overlay, L"NonRudeHWND");
        DestroyWindow(m_overlay);
    }
}

void LivePicture::clear()
{
    if (m_root) {
        m_root->RemoveAllVisuals();
    }
    for (const Part &part : m_parts) {
        DwmUnregisterThumbnail(part.thumbnail);
    }
    m_parts.clear();
    m_shadow.Reset();
}

bool LivePicture::show(HWND window)
{
    clear();
    m_window = window;
    if (!isValid() || !build()) {
        clear();
        m_window = nullptr;
        return false;
    }
    place();
    return true;
}

void LivePicture::hide()
{
    clear();
    m_window = nullptr;
    if (m_device) {
        m_device->Commit();
    }
    if (m_overlay) {
        ShowWindow(m_overlay, SW_HIDE);
    }
}

void LivePicture::place()
{
    // Between the window and the one above it. All values are physical pixels, like everywhere in this program.
    const HWND above = GetWindow(m_window, GW_HWNDPREV);
    m_origin = {GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
    SetWindowPos(m_overlay, above ? above : HWND_TOP, m_origin.x, m_origin.y, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN),
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | (above == m_overlay ? SWP_NOZORDER : 0u));
}

/// The shadow of a window in front, as Windows 11 draws it: a wide one below and a narrow one around it
bool LivePicture::drawShadow(const Rect &visible, double scale)
{
    struct Layer {
        double strength;
        double blur;
        double down;
    };
    const Layer layers[] = {{0.28, 23 * scale, 24 * scale}, {0.22, 7.5 * scale, 2 * scale}};
    m_shadowMargin = std::ceil(80 * scale / kShadowPixel) * kShadowPixel;
    const int width = int(std::ceil((m_size.cx + 2 * m_shadowMargin) / kShadowPixel));
    const int height = int(std::ceil((m_size.cy + 2 * m_shadowMargin) / kShadowPixel));

    const auto edge = [](double distance, double blur) { // close to a Gaussian blur
        return 1 / (1 + std::exp(-1.7 * distance / blur));
    };
    std::vector<double> across[2];
    for (int l = 0; l < 2; ++l) {
        for (int x = 0; x < width; ++x) {
            const double at = (x + 0.5) * kShadowPixel - m_shadowMargin;
            across[l].push_back(edge(at - visible.left, layers[l].blur) * edge(visible.right - at, layers[l].blur));
        }
    }
    std::vector<UINT32> pixels(std::size_t(width) * std::size_t(height));
    for (int y = 0; y < height; ++y) {
        const double at = (y + 0.5) * kShadowPixel - m_shadowMargin;
        double down[2];
        for (int l = 0; l < 2; ++l) {
            down[l] = layers[l].strength * edge(at - layers[l].down - visible.top, layers[l].blur) * edge(visible.bottom + layers[l].down - at, layers[l].blur);
        }
        for (int x = 0; x < width; ++x) {
            const double light = (1 - down[0] * across[0][std::size_t(x)]) * (1 - down[1] * across[1][std::size_t(x)]);
            pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)] = UINT32((1 - light) * 255 + 0.5) << 24;
        }
    }

    ComPtr<ID3D11Texture2D> texture;
    POINT offset{};
    if (FAILED(m_device->CreateSurface(UINT(width), UINT(height), DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &m_shadow))
        || FAILED(m_shadow->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset))) {
        m_shadow.Reset();
        return false;
    }
    const D3D11_BOX box{UINT(offset.x), UINT(offset.y), 0, UINT(offset.x + width), UINT(offset.y + height), 1};
    m_context->UpdateSubresource(texture.Get(), 0, &box, pixels.data(), UINT(width) * 4, 0);
    return SUCCEEDED(m_shadow->EndDraw());
}

bool LivePicture::build()
{
    RECT outer{};
    SIZE size{};
    if (!GetWindowRect(m_window, &outer) || FAILED(querySize(m_window, FALSE, &size)) || size.cx < 32 || size.cy < 32) {
        return false;
    }
    m_size = size;
    m_withBorders = size.cx == outer.right - outer.left && size.cy == outer.bottom - outer.top;

    // Without a shadow it would still be a picture of the window
    const Rect place = sourceRect();
    Rect visible{0, 0, double(size.cx), double(size.cy)};
    RECT frame{};
    if (m_withBorders && SUCCEEDED(DwmGetWindowAttribute(m_window, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame)))) {
        visible = {frame.left - place.left, frame.top - place.top, frame.right - place.left, frame.bottom - place.top};
    }
    const bool shadow = drawShadow(visible, GetDpiForWindow(m_window) / 96.0);

    const int columns = std::clamp(int(size.cx / 110), 4, 12);
    const int rows = std::clamp(int(size.cy / 110), 4, 12);
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < columns; ++i) {
            const LONG left = size.cx * i / columns;
            const LONG top = size.cy * j / rows;
            const LONG right = size.cx * (i + 1) / columns;
            const LONG bottom = size.cy * (j + 1) / rows;
            // The next parts are drawn over the two extra pixels, so nothing shines through between them
            const RECT source{left, top, std::min(right + 2, size.cx), std::min(bottom + 2, size.cy)};
            DWM_THUMBNAIL_PROPERTIES properties{};
            properties.dwFlags = DWM_TNP_SOURCECLIENTAREAONLY | DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_OPACITY | kEnable3D;
            properties.opacity = 255;
            properties.fVisible = TRUE;
            properties.fSourceClientAreaOnly = FALSE;
            properties.rcSource = source;
            properties.rcDestination = {0, 0, source.right - source.left, source.bottom - source.top};
            Part part;
            if (FAILED(createVisual(m_overlay, m_window, 2, &properties, m_device.Get(), reinterpret_cast<void **>(part.visual.ReleaseAndGetAddressOf()), &part.thumbnail))) {
                return false;
            }
            part.u0 = double(left) / size.cx;
            part.v0 = double(top) / size.cy;
            part.u1 = double(right) / size.cx;
            part.v1 = double(bottom) / size.cy;
            part.visual->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
            part.visual->SetBorderMode(DCOMPOSITION_BORDER_MODE_SOFT);
            if (shadow && (i == 0 || j == 0 || i == columns - 1 || j == rows - 1) && SUCCEEDED(m_device->CreateVisual(&part.shadow))) {
                const auto inShadow = [this](double pixel) {
                    return float((pixel + m_shadowMargin) / kShadowPixel);
                };
                const D2D_RECT_F clip{i == 0 ? 0 : inShadow(left), j == 0 ? 0 : inShadow(top), i == columns - 1 ? inShadow(size.cx + m_shadowMargin) : inShadow(right),
                                      j == rows - 1 ? inShadow(size.cy + m_shadowMargin) : inShadow(bottom)};
                part.shadow->SetContent(m_shadow.Get());
                part.shadow->SetClip(clip);
                part.shadow->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
                part.shadow->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD); // they do not overlap, and a soft edge would be a line
                m_root->AddVisual(part.shadow.Get(), TRUE, nullptr); // below everything
            }
            m_parts.push_back(part);
            if (FAILED(m_root->AddVisual(part.visual.Get(), FALSE, nullptr))) { // above the ones before
                return false;
            }
        }
    }
    return true;
}

Rect LivePicture::sourceRect() const
{
    RECT r{};
    if (m_withBorders || FAILED(DwmGetWindowAttribute(m_window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        GetWindowRect(m_window, &r);
    }
    return {double(r.left), double(r.top), double(r.right), double(r.bottom)};
}

bool LivePicture::fits() const
{
    SIZE size{};
    return SUCCEEDED(querySize(m_window, FALSE, &size)) && size.cx == m_size.cx && size.cy == m_size.cy;
}

void LivePicture::bend(const WobblyMesh &mesh)
{
    for (const Part &part : m_parts) {
        const WobblyMesh::Affine m = mesh.part(part.u0, part.v0, part.u1, part.v1, m_size.cx, m_size.cy);
        // The part starts at its own corner
        const double x = part.u0 * m_size.cx;
        const double y = part.v0 * m_size.cy;
        const D2D_MATRIX_3X2_F matrix{{{float(m.a), float(m.b), float(m.c), float(m.d), float(m.dx + m.a * x + m.c * y - m_origin.x), float(m.dy + m.b * x + m.d * y - m_origin.y)}}};
        part.visual->SetTransform(matrix);
        if (part.shadow) {
            const double k = kShadowPixel;
            const double margin = m_shadowMargin;
            const D2D_MATRIX_3X2_F larger{{{float(k * m.a), float(k * m.b), float(k * m.c), float(k * m.d), float(m.dx - (m.a + m.c) * margin - m_origin.x), float(m.dy - (m.b + m.d) * margin - m_origin.y)}}};
            part.shadow->SetTransform(larger);
        }
    }
    if (GetWindow(m_window, GW_HWNDPREV) != m_overlay) {
        place();
    }
}

void LivePicture::commit()
{
    m_device->Commit();
}

void LivePicture::waitForCommit()
{
    m_device->WaitForCommitCompletion();
    DwmFlush();
}

} // namespace kfenetre::wm
