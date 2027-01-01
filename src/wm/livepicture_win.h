// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "wobblymesh.h"

#include <windows.h>

#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <wrl/client.h>

#include <vector>

namespace kfenetre::wm
{

/// A live picture of a window that can be bent: Windows itself draws it in many small parts, and each one gets its own matrix.
/// It is shown on a see-through window of ours that covers all screens and lets the pointer through.
class LivePicture
{
public:
    LivePicture();
    ~LivePicture();
    LivePicture(const LivePicture &) = delete;
    LivePicture &operator=(const LivePicture &) = delete;

    /// Whether this Windows can do it
    bool isValid() const
    {
        return m_root != nullptr;
    }
    /// The picture of a window, right above it. False if Windows does not give one.
    bool show(HWND window);
    void hide();
    /// The place of the window that the picture shows, and whether the picture still has its size
    Rect sourceRect() const;
    bool fits() const;
    void bend(const WobblyMesh &mesh);
    void commit();
    /// Waits until what was committed is on the screen
    void waitForCommit();

private:
    struct Part {
        HTHUMBNAIL thumbnail = nullptr;
        Microsoft::WRL::ComPtr<IDCompositionVisual2> visual;
        Microsoft::WRL::ComPtr<IDCompositionVisual> shadow; ///< only at the edge of the window
        double u0 = 0;
        double v0 = 0;
        double u1 = 0;
        double v1 = 0;
    };

    bool build();
    bool drawShadow(const Rect &visible, double scale);
    void clear();
    void place();

    HWND m_overlay = nullptr;
    HWND m_window = nullptr;
    SIZE m_size{}; ///< of the picture
    bool m_withBorders = false; ///< the picture has the invisible borders of the window too
    POINT m_origin{}; ///< of the overlay
    std::vector<Part> m_parts;
    double m_shadowMargin = 0;
    Microsoft::WRL::ComPtr<IDCompositionSurface> m_shadow;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDCompositionDevice> m_device;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_target;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_root;
};

} // namespace kfenetre::wm
