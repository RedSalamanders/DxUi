// Compositor layers, slice 1 (plan W5.9): see Controls.Tests.CompositionLayers.h.
#include "Controls.Tests.CompositionLayers.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.CompositionLayers.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.PageTransition.h"
#include "GraphicsFixture.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support.Tests.TestWindowActivationGuard.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <DxUi/Embedded.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

// Test controls are owned by their host and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
namespace
{
using DxUi::WindowHostBitmapCapture;

constexpr float kViewWidthDip  = 240.0f;
constexpr float kViewHeightDip = 160.0f;
constexpr D2D1_RECT_F kCardDip{40.0f, 30.0f, 200.0f, 130.0f};
constexpr uint32_t kStripeA = 0x2A6F97u; // 0xRRGGBB
constexpr uint32_t kStripeB = 0xE0C040u;

[[nodiscard]] D2D1_COLOR_F Rgb(uint32_t rgb, float alpha = 1.0f) noexcept
{
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16u) & 0xFFu) / 255.0f, static_cast<float>((rgb >> 8u) & 0xFFu) / 255.0f, static_cast<float>(rgb & 0xFFu) / 255.0f, alpha);
}

// The context the main surface paints with in the current frame (the stripes always paint there), and where each paint of a
// card went in it (true: the main surface; false: another context, a layer's), and whether a paint in the main surface covered
// the card's whole extent (its paint clip unbounded or holding the extent) or only part of it (a region frame's rectangle).
thread_local ID2D1DeviceContext* t_mainContext = nullptr;
struct CardPaint final
{
    const void* first = nullptr;
    bool second       = false; // in the main surface
    bool whole        = false; // in the main surface, over the card's whole extent
};
thread_local std::vector<CardPaint> t_cardPaints;
// Round 2e: the world a card was last painted under in the main surface (the world its layer paint takes).
thread_local D2D1::Matrix3x2F t_cardWorld = D2D1::Matrix3x2F::Identity();

[[nodiscard]] bool PaintedInMain(const void* card) noexcept
{
    return std::any_of(t_cardPaints.begin(), t_cardPaints.end(), [card](const auto& paint) noexcept { return paint.first == card && paint.second; });
}

// Opaque vertical stripes over the whole view: the main surface under the card.
class Stripes final : public DxUi::Control
{
public:
    Stripes() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        t_mainContext                = dc;
        if (! dc)
            return;
        const D2D1_RECT_F bounds = GetBounds();
        bool second              = false;
        for (float x = bounds.left; x < bounds.right; x += 8.0f, second = ! second)
            if (auto* brush = host.GetSolidBrush(Rgb(second ? kStripeB : kStripeA)))
                dc->FillRectangle(D2D1::RectF(x, bounds.top, (std::min)(x + 8.0f, bounds.right), bounds.bottom), brush);
    }
};

// Review M6: when armed, its paint in the host's frame paints `target` on another context (the host's swapped, as a PageHost
// snapshot does) under a translated world, once.
class Snapshotter final : public DxUi::Control
{
public:
    void Arm(const DxUi::Control& control, SIZE size, D2D1_POINT_2F shiftDip) noexcept
    {
        target = &control;
        sizePx = size;
        shift  = shiftDip;
        taken  = false;
        RequestInvalidate();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        if (! target)
            return;
        taken  = DxUi::Detail::DebugPaintOnAnotherTargetForTest(host, *target, sizePx, D2D1::Matrix3x2F::Translation(shift.x, shift.y), shot);
        target = nullptr;
    }
    mutable bool taken = false;
    mutable WindowHostBitmapCapture shot;

private:
    mutable const DxUi::Control* target = nullptr;
    SIZE sizePx{};
    D2D1_POINT_2F shift{};
};

// Review M2: draws only in the overlay pass (as a ComboBox's open list or a ScrollPanel's bars do), an opaque mark in its bounds.
constexpr uint32_t kOverlayMark = 0xD02020u;
class OverlayMark final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void PaintOverlay(DxUi::ControlHost& host) const override
    {
        if (ID2D1DeviceContext* const dc = host.GetDeviceContext())
            if (auto* brush = host.GetSolidBrush(Rgb(kOverlayMark)))
                dc->FillRectangle(GetBounds(), brush);
    }
};

// The promoted child: a soft edge (rings of low alpha outside its bounds), a half-transparent rounded fill, a rounded border,
// and a label. `flips`: the fill has another color in a layer than in the main surface (the oracle's negative control).
class Card final : public DxUi::Panel
{
public:
    explicit Card(bool flips) noexcept : _flips(flips)
    {
        DeclarePaintOverhang();
    }
    void Repaint() const noexcept
    {
        RequestInvalidate();
    }
    [[nodiscard]] DxUi::PaintOverhang GetPaintOverhang(const DxUi::ControlHost&) const noexcept override
    {
        return DxUi::PaintOverhang{8.0f, 8.0f, 8.0f, 8.0f};
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const bool inMain = dc == t_mainContext;
        bool whole        = inMain;
        if (D2D1_RECT_F clip{}; inMain && DxUi::Detail::DebugPaintClipForTest(host, clip))
        {
            // The card's extent (its bounds and its 8 DIP overhang) under the world, against the clip (both DIPs of the target).
            D2D1_MATRIX_3X2_F world{};
            dc->GetTransform(&world);
            const D2D1_RECT_F card = GetBounds();
            const float left = card.left - 8.0f + world._31, top = card.top - 8.0f + world._32;
            const float right = card.right + 8.0f + world._31, bottom = card.bottom + 8.0f + world._32;
            constexpr float kSlack = 0.01f;
            whole                  = clip.left <= left + kSlack && clip.top <= top + kSlack && clip.right >= right - kSlack && clip.bottom >= bottom - kSlack;
        }
        t_cardPaints.push_back(CardPaint{this, inMain, whole});
        if (inMain)
            dc->GetTransform(&t_cardWorld);
        // Review L1: the subtree's own paint demotes its layer (slice 3's in-frame demotion looks the same).
        if (demoteInPaint && ! inMain)
            static_cast<void>(DxUi::Detail::DebugDemoteForTest(host, *this));
        const D2D1_RECT_F bounds = GetBounds();
        for (int ring = 6; ring >= 1; --ring)
        {
            const auto grow = static_cast<float>(ring);
            if (auto* brush = host.GetSolidBrush(Rgb(0x000000u, 0.07f)))
                dc->DrawRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(bounds.left - grow, bounds.top - grow, bounds.right + grow, bounds.bottom + grow), 8.0f + grow, 8.0f + grow),
                    brush,
                    1.0f);
        }
        // Round 2a: by context, not by count (a promotion with nothing changing now paints its layer once, review finding 8).
        const bool flipped = _flips && ! inMain;
        if (auto* brush = host.GetSolidBrush(Rgb(alternate ? 0x30A060u : (flipped ? 0xC03030u : 0x3060C0u), 0.5f)))
            dc->FillRoundedRectangle(D2D1::RoundedRect(bounds, 8.0f, 8.0f), brush);
        if (auto* brush = host.GetSolidBrush(Rgb(0x101010u)))
            dc->DrawRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(bounds.left + 0.5f, bounds.top + 0.5f, bounds.right - 0.5f, bounds.bottom - 0.5f), 8.0f, 8.0f), brush, 1.0f);
        Panel::Paint(host);
    }
    bool demoteInPaint = false;
    bool alternate     = false; // round 2e: the owner's content changes (another fill)

private:
    bool _flips;
};

struct Scene final
{
    DxUi::Panel* root       = nullptr;
    DxUi::PopupLayer* popup = nullptr;
    Card* card              = nullptr;
    DxUi::Label* label      = nullptr;
};

Scene BuildScene(DxUi::ControlHost& host, bool flips = false, D2D1_RECT_F cardDip = kCardDip, D2D1_SIZE_F viewDip = {kViewWidthDip, kViewHeightDip})
{
    auto root = std::make_unique<DxUi::Panel>();
    Scene scene;
    auto* stripes = root->AddChild<Stripes>();
    Require(stripes != nullptr, "the stripes are added");
    stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, viewDip.width, viewDip.height));
    scene.popup = root->AddChild<DxUi::PopupLayer>();
    Require(scene.popup != nullptr, "the popup layer is added");
    scene.popup->SetBounds(D2D1::RectF(0.0f, 0.0f, viewDip.width, viewDip.height));
    scene.card = scene.popup->AddChild<Card>(flips);
    Require(scene.card != nullptr, "the card is added");
    scene.card->SetBounds(cardDip);
    scene.label = scene.card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
    Require(scene.label != nullptr, "the card's label is added");
    scene.label->SetBounds(D2D1::RectF(cardDip.left + 12.0f, cardDip.top + 30.0f, cardDip.right - 12.0f, cardDip.top + 54.0f));
    scene.root = root.get();
    host.SetRoot(std::move(root));
    return scene;
}

// Runs `body` on a fresh thread that blocks activation (the thread's device pool starts empty, so WARP is never inherited).
template <typename Body> void RunOnFixtureThread(const Body& body)
{
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the layer fixture cannot activate or focus desktop windows");
            body();
            Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u, "the layer fixture never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
}

// Paints until nothing is pending, each frame with a credit taken first.
void PumpFrames(AttachedHostWindow& window)
{
    for (int round = 0; round < 32 && (GetUpdateRect(window.Hwnd(), nullptr, FALSE) != FALSE || window.Host().DebugGetFramePacerStateForTest().deferred);
         ++round)
    {
        Require(AwaitFrameCreditForTest(window.Host()), "a credit for the layer frame");
        static_cast<void>(UpdateWindow(window.Hwnd()));
        window.PumpMessages();
    }
}

[[nodiscard]] SIZE ClientPx(UINT dpi, D2D1_SIZE_F viewDip = {kViewWidthDip, kViewHeightDip}) noexcept
{
    const float scale = static_cast<float>(dpi) / 96.0f;
    return SIZE{static_cast<LONG>(std::lround(viewDip.width * scale)), static_cast<LONG>(std::lround(viewDip.height * scale))};
}

// Shows the window off-screen without activation at `dpi` (whatever the monitor says), its client area the view.
void Place(AttachedHostWindow& window, UINT dpi, D2D1_SIZE_F viewDip = {kViewWidthDip, kViewHeightDip})
{
    const SIZE client = ClientPx(dpi, viewDip);
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), client), "the layer window shows off-screen without activation");
    RECT outer{};
    GetWindowRect(window.Hwnd(), &outer);
    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&outer), handled));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), client), "the layer window keeps its size");
    Require(window.Host().GetDpi() == static_cast<float>(dpi), "the layer window paints at the requested DPI");
    PumpFrames(window);
}

[[nodiscard]] WindowHostBitmapCapture Capture(AttachedHostWindow& window, const char* context)
{
    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), context);
    return capture;
}

[[nodiscard]] size_t DifferingPixels(const WindowHostBitmapCapture& a, const WindowHostBitmapCapture& b) noexcept
{
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return SIZE_MAX;
    size_t count = 0u;
    for (size_t pixel = 0u; pixel + 3u < a.bgraPixels.size(); pixel += 4u)
        if (! std::equal(a.bgraPixels.begin() + static_cast<std::ptrdiff_t>(pixel),
                         a.bgraPixels.begin() + static_cast<std::ptrdiff_t>(pixel + 4u),
                         b.bgraPixels.begin() + static_cast<std::ptrdiff_t>(pixel)))
            ++count;
    return count;
}

// The differences of the composed read against the layers-off frame, by the layer's alpha at the pixel (0 outside the layer).
struct OracleCounts final
{
    size_t alphaZero     = 0u;
    size_t alphaOpaque   = 0u;
    size_t alphaPartial  = 0u;
    uint32_t largest     = 0u; // the largest difference in one channel
    size_t partialPixels = 0u; // pixels of the layer with an alpha strictly between 0 and 255
    // The opaque layer pixel that differs most (view pixels; -1 when none differs) and its largest difference in one channel.
    POINT worstOpaque{-1, -1};
    uint32_t largestOpaque = 0u;
};

[[nodiscard]] OracleCounts CompareByLayerAlpha(const WindowHostBitmapCapture& composed,
                                               const WindowHostBitmapCapture& reference,
                                               const DxUi::Detail::CompositionLayerForTest& layer)
{
    Require(composed.widthPx == reference.widthPx && composed.heightPx == reference.heightPx, "the composed read and the reference have one size");
    OracleCounts counts;
    for (UINT y = 0u; y < composed.heightPx; ++y)
        for (UINT x = 0u; x < composed.widthPx; ++x)
        {
            uint32_t alpha    = 0u;
            const LONG layerX = static_cast<LONG>(x) - layer.originPx.x;
            const LONG layerY = static_cast<LONG>(y) - layer.originPx.y;
            if (layerX >= 0 && layerY >= 0 && layerX < static_cast<LONG>(layer.record.widthPx) && layerY < static_cast<LONG>(layer.record.heightPx))
                alpha = layer.record.bgraPixels[((static_cast<size_t>(layerY) * layer.record.widthPx) + static_cast<size_t>(layerX)) * 4u + 3u];
            if (alpha != 0u && alpha != 255u)
                ++counts.partialPixels;
            const size_t index = ((static_cast<size_t>(y) * composed.widthPx) + x) * 4u;
            uint32_t largest   = 0u;
            for (size_t channel = 0u; channel < 4u; ++channel)
                largest = (std::max)(largest,
                                     static_cast<uint32_t>(std::abs(int{composed.bgraPixels[index + channel]} - int{reference.bgraPixels[index + channel]})));
            if (largest == 0u)
                continue;
            counts.largest = (std::max)(counts.largest, largest);
            if (alpha == 0u)
                ++counts.alphaZero;
            else if (alpha == 255u)
            {
                ++counts.alphaOpaque;
                if (largest > counts.largestOpaque)
                {
                    counts.largestOpaque = largest;
                    counts.worstOpaque   = POINT{static_cast<LONG>(x), static_cast<LONG>(y)};
                }
            }
            else
                ++counts.alphaPartial;
        }
    return counts;
}

// `layer`'s record over `main` at the layer's origin, premultiplied source-over rounded to nearest (as the composed reader).
[[nodiscard]] WindowHostBitmapCapture ComposeOver(WindowHostBitmapCapture main, const DxUi::Detail::CompositionLayerForTest& layer)
{
    const WindowHostBitmapCapture& record = layer.record;
    for (UINT y = 0u; y < record.heightPx; ++y)
        for (UINT x = 0u; x < record.widthPx; ++x)
        {
            const LONG viewX = layer.originPx.x + static_cast<LONG>(x);
            const LONG viewY = layer.originPx.y + static_cast<LONG>(y);
            if (viewX < 0 || viewY < 0 || viewX >= static_cast<LONG>(main.widthPx) || viewY >= static_cast<LONG>(main.heightPx))
                continue;
            const uint8_t* source  = record.bgraPixels.data() + ((static_cast<size_t>(y) * record.widthPx) + x) * 4u;
            uint8_t* destination   = main.bgraPixels.data() + ((static_cast<size_t>(viewY) * main.widthPx) + static_cast<size_t>(viewX)) * 4u;
            const uint32_t inverse = 255u - source[3];
            for (size_t channel = 0u; channel < 4u; ++channel)
                destination[channel] = static_cast<uint8_t>((std::min)(255u, source[channel] + ((destination[channel] * inverse) + 127u) / 255u));
        }
    return main;
}

[[nodiscard]] DxUi::Detail::CompositionLayersForTest Layers(const DxUi::ControlHost& host)
{
    return DxUi::Detail::DebugGetCompositionLayersForTest(host);
}

// The pixel just inside the card's top left corner, in the main surface, is not a stripe: the card is painted there.
[[nodiscard]] bool CardInMainSurface(AttachedHostWindow& window)
{
    const WindowHostBitmapCapture capture = Capture(window, "the main surface renders");
    const float scale                     = window.Host().GetDpi() / 96.0f;
    const auto x                          = static_cast<size_t>(std::lround((kCardDip.left + 12.0f) * scale));
    const auto y                          = static_cast<size_t>(std::lround((kCardDip.top + 12.0f) * scale));
    Require(x < capture.widthPx && y < capture.heightPx, "the card's corner is in the view");
    const uint8_t* pixel = capture.bgraPixels.data() + ((y * capture.widthPx) + x) * 4u;
    const uint32_t rgb   = (uint32_t{pixel[2]} << 16u) | (uint32_t{pixel[1]} << 8u) | uint32_t{pixel[0]};
    return rgb != kStripeA && rgb != kStripeB;
}
} // namespace

void TestCompositionLayerPromotesAPopupChildOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
        DxUi::WindowHost& host = window.Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        host.SetTheme(theme);
        const Scene scene = BuildScene(host);
        Place(window, 96u);
        // The picture without the card, and the whole picture, both in the main surface.
        scene.card->SetVisible(false);
        PumpFrames(window);
        const WindowHostBitmapCapture without = Capture(window, "the view without the card renders");
        scene.card->SetVisible(true);
        PumpFrames(window);
        const WindowHostBitmapCapture whole = Capture(window, "the whole view renders");
        Require(DifferingPixels(without, whole) != 0u && DifferingPixels(without, whole) != SIZE_MAX, "the card changes the picture");
        Require(! Layers(host).layersObject, "no layers object before a promotion");

        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "a PopupLayer child of a composition host is promoted");
        Require(! DxUi::Detail::DebugPromoteForTest(host, *scene.popup), "a control that is no PopupLayer child is not promoted");
        // Records on before the layer's presented paints (review L3: a capture-only frame paints no layer).
        DxUi::Detail::DebugSetLayerRecordsForTest(true);
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        PumpFrames(window);
        const WindowHostBitmapCapture main = Capture(window, "the main surface renders with the layer");
        const auto layers                  = Layers(host);
        Require(layers.layersObject && layers.layers.size() == 1u, "exactly one layer after the promotion");
        const auto& layer = layers.layers.front();
        Require(layer.owner == scene.card && layer.sizePx.cx > 0 && layer.sizePx.cy > 0, "the layer is the card's");
        // Review L4: against the surface DirectComposition handed out (its own description), not the size the layer asked for: a
        // four-byte format, and the layer's update rectangle inside the described surface.
        Require(layer.describedFormat == static_cast<uint32_t>(DXGI_FORMAT_B8G8R8A8_UNORM), "the described surface is B8G8R8A8, 4 bytes a pixel");
        Require(layer.surfaceOffsetPx.x >= 0 && layer.surfaceOffsetPx.y >= 0 && layer.surfaceOffsetPx.x + layer.sizePx.cx <= layer.describedPx.cx &&
                    layer.surfaceOffsetPx.y + layer.sizePx.cy <= layer.describedPx.cy,
                std::format("the layer's {}x{} px at ({}, {}) lie in the described {}x{} px surface",
                            layer.sizePx.cx,
                            layer.sizePx.cy,
                            layer.surfaceOffsetPx.x,
                            layer.surfaceOffsetPx.y,
                            layer.describedPx.cx,
                            layer.describedPx.cy)
                    .c_str());
        Require(layer.bytes == static_cast<uint64_t>(layer.sizePx.cx) * static_cast<uint64_t>(layer.sizePx.cy) * 4u,
                "the layer's bytes are its update rectangle at the described format's 4 bytes a pixel");
        // Round 2a (review L6, finding 9): the bytes the host's layers hold now, and their peak, kept by the layers as surfaces come
        // and go (not summed from the layers here).
        Require(
            layers.bytes == layer.bytes && layers.peakBytes == layer.bytes,
            std::format("after the promotion the layers hold the layer's {} B now ({} B) and at their peak ({} B)", layer.bytes, layers.bytes, layers.peakBytes)
                .c_str());
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 1u, "one layer lives");
        std::cerr << std::format("    [W5.9] layer {}x{} px at ({}, {}), {} B, surface offset ({}, {}), {} paints\n",
                                 layer.sizePx.cx,
                                 layer.sizePx.cy,
                                 layer.originPx.x,
                                 layer.originPx.y,
                                 layer.bytes,
                                 layer.surfaceOffsetPx.x,
                                 layer.surfaceOffsetPx.y,
                                 layer.paints);
        Require(DifferingPixels(main, without) == 0u, "the main surface holds the picture without the card");
        Require(layer.record.widthPx == static_cast<UINT>(layer.sizePx.cx) && layer.record.heightPx == static_cast<UINT>(layer.sizePx.cy),
                "the layer's record is read from its surface before its EndDraw");
        size_t inked = 0u;
        for (size_t pixel = 3u; pixel < layer.record.bgraPixels.size(); pixel += 4u)
            inked += layer.record.bgraPixels[pixel] != 0u ? 1u : 0u;
        Require(inked != 0u, "the layer's record holds the card's picture");
        WindowHostBitmapCapture composed;
        Require(DxUi::Detail::DebugCaptureComposedForTest(host, composed), "the composed read renders");
        const OracleCounts counts = CompareByLayerAlpha(composed, whole, Layers(host).layers.front());
        Require(counts.alphaZero == 0u && counts.alphaOpaque == 0u && counts.largest <= 1u, "the layer over the main surface is the whole picture");

        Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card's layer is demoted");
        PumpFrames(window);
        const auto demoted = Layers(host);
        Require(demoted.layers.empty(), "no layer after the demotion");
        // Review L4: the layers object is freed once the removal is committed; Describe keeps its peak.
        Require(! demoted.layersObject && demoted.bytes == 0u && demoted.peakBytes == layer.bytes,
                std::format("after the demotion the layers object is freed ({}), holds 0 B now ({} B) and the layer's {} B at its peak ({} B)",
                            demoted.layersObject ? "kept" : "freed",
                            demoted.bytes,
                            layer.bytes,
                            demoted.peakBytes)
                    .c_str());
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives after the demotion");
        Require(DifferingPixels(Capture(window, "the main surface renders after the demotion"), whole) == 0u, "the demoted card is back in the main surface");
    });
}

void TestCompositionLayersNeverInHwndOrEmbeddedHosts()
{
    if (DxUi::TestSupport::HasInteractiveWindowStation())
    {
        RunOnFixtureThread([]
        {
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
            DxUi::WindowHost& host = window.Host();
            const Scene scene      = BuildScene(host);
            Place(window, 96u);
            const WindowHostBitmapCapture before = Capture(window, "the HWND view renders");
            Require(! DxUi::Detail::DebugPromoteForTest(host, *scene.card), "an HWND-mode host promotes nothing");
            PumpFrames(window);
            Require(! Layers(host).layersObject && Layers(host).layers.empty(), "an HWND-mode host has no layers object");
            Require(DifferingPixels(Capture(window, "the HWND view renders again"), before) == 0u, "the HWND view is unchanged");
            Require(! DxUi::Detail::DebugDemoteForTest(host, *scene.card), "an HWND-mode host demotes nothing");
        });
    }
    RunOnFixtureThread([]
    {
        GraphicsFixture graphics;
        RequireSucceeded(graphics.Create(), "create a WARP device for the embedded host");
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> pool;
        RequireSucceeded(DxUi::GraphicsDevice::Create(graphics.device.get(), pool), "create the embedded graphics pool");
        RequireSucceeded(view.Attach(std::move(pool), StoppedTestClock()), "attach the embedded host");
        const Scene scene = BuildScene(view.Controls());
        RequireSucceeded(view.Prepare(240u, 160u, 96.0f), "prepare the embedded view");
        Require(! DxUi::Detail::DebugPromoteForTest(view.Controls(), *scene.card), "an embedded host promotes nothing");
        RequireSucceeded(view.Prepare(240u, 160u, 96.0f), "prepare the embedded view again");
        Require(! Layers(view.Controls()).layersObject, "an embedded host has no layers object");
    });
    Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives");
}

void TestCompositionLayersReleasedOnEveryReleasePath()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        enum class Path : uint8_t
        {
            Resize,
            DpiChange,
            DeviceLoss,
            UnseenRelease,
            Detach,
        };
        for (const Path path : {Path::Resize, Path::DpiChange, Path::DeviceLoss, Path::UnseenRelease, Path::Detach})
        {
            auto window            = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
            DxUi::WindowHost& host = window->Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            const Scene scene = BuildScene(host);
            Place(*window, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && DxUi::Detail::DebugLiveCompositionLayersForTest() == 1u, "one layer lives before the release");
            Require(! CardInMainSurface(*window), "the promoted card is not in the main surface");
            const char* name = "";
            switch (path)
            {
                case Path::Resize:
                    name = "a resize";
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{ClientPx(96u).cx + 24, ClientPx(96u).cy + 16}),
                            "the window resizes");
                    PumpFrames(*window);
                    break;
                case Path::DpiChange:
                    name = "a DPI change";
                    Place(*window, 144u);
                    break;
                case Path::DeviceLoss:
                    name = "a device loss";
                    host.DebugSimulateDeviceLoss();
                    break;
                case Path::UnseenRelease:
                    name = "the unseen release";
                    ShowWindow(window->Hwnd(), SW_HIDE);
                    window->PumpMessages();
                    Require(! Layers(host).layersObject, "the unseen release lets the layers go");
                    ShowWindow(window->Hwnd(), SW_SHOWNOACTIVATE);
                    window->PumpMessages();
                    PumpFrames(*window);
                    break;
                case Path::Detach:
                    name = "the detach";
                    host.Detach();
                    break;
            }
            // Round 2a: a resize and a DPI change demote the layers through the protocol (the frames pumped above end it); the others
            // release the layers object.
            if (path == Path::Resize || path == Path::DpiChange)
                Require(Layers(host).layers.empty(), std::format("no layer after {} and its frames", name).c_str());
            else
                Require(! Layers(host).layersObject, std::format("no layers object after {}", name).c_str());
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, std::format("no layer lives after {}", name).c_str());
            if (path == Path::Detach)
                continue;
            PumpFrames(*window);
            Require(CardInMainSurface(*window), std::format("after {} the next frame paints the card in the main surface", name).c_str());
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), std::format("a new promotion works after {}", name).c_str());
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().paints != 0u && ! CardInMainSurface(*window),
                    std::format("the new layer holds the card after {}", name).c_str());
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, std::format("no layer lives once the window closes after {}", name).c_str());
        }
    });
}

void TestCompositionLayerComposedReadEqualsLayersOffOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto layersOn = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayersEnabledForTest(true);
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
        });
        // Records on before the layer's presented paints (review L3: a capture-only frame paints no layer).
        DxUi::Detail::DebugSetLayerRecordsForTest(true);
        // The composed read against the frame with layers off, at one DPI; `flips`: the negative control's card.
        const auto compare = [](UINT dpi, bool flips)
        {
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
            DxUi::WindowHost& host = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            const Scene scene = BuildScene(host, flips);
            Place(window, dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            PumpFrames(window);
            WindowHostBitmapCapture composed;
            Require(DxUi::Detail::DebugCaptureComposedForTest(host, composed), "the composed read renders");
            const auto layers = Layers(host);
            Require(layers.layers.size() == 1u && ! layers.layers.front().record.bgraPixels.empty(), "the composed read has the layer's record");
            // Review L4: the main surface alone lacks the card (at every DPI).
            const WindowHostBitmapCapture main = Capture(window, "the main surface renders");
            const bool mainLacks               = ! CardInMainSurface(window);
            DxUi::Detail::DebugSetLayersEnabledForTest(false);
            const WindowHostBitmapCapture reference = Capture(window, "the frame with layers off renders");
            DxUi::Detail::DebugSetLayersEnabledForTest(true);
            const auto& layer         = layers.layers.front();
            const OracleCounts counts = CompareByLayerAlpha(composed, reference, layer);
            // Review L4, a second negative control: the same record composed one pixel to the right must fail the oracle.
            DxUi::Detail::CompositionLayerForTest shiftedLayer = layer;
            ++shiftedLayer.originPx.x;
            const OracleCounts shifted = CompareByLayerAlpha(ComposeOver(main, shiftedLayer), reference, shiftedLayer);
            std::cerr << std::format("    [W5.9] oracle {} DPI{}: the main surface {} the card; the record shifted by one pixel: differing pixels at "
                                     "layer alpha 0: {}, alpha 255: {}, in between: {}; largest difference {} per channel\n",
                                     dpi,
                                     flips ? " (negative control)" : "",
                                     mainLacks ? "lacks" : "holds",
                                     shifted.alphaZero,
                                     shifted.alphaOpaque,
                                     shifted.alphaPartial,
                                     shifted.largest);
            std::cerr << std::format("    [W5.9] oracle {} DPI{}: layer {}x{} px at ({}, {}), surface offset ({}, {}), {} partly covered pixels; "
                                     "differing pixels at layer alpha 0: {}, alpha 255: {}, in between: {}; largest difference {} per channel\n",
                                     dpi,
                                     flips ? " (negative control)" : "",
                                     layer.sizePx.cx,
                                     layer.sizePx.cy,
                                     layer.originPx.x,
                                     layer.originPx.y,
                                     layer.surfaceOffsetPx.x,
                                     layer.surfaceOffsetPx.y,
                                     counts.partialPixels,
                                     counts.alphaZero,
                                     counts.alphaOpaque,
                                     counts.alphaPartial,
                                     counts.largest);
            return std::tuple{counts, mainLacks, shifted};
        };
        // Review L4: 120 and 168 DPI too (surface paddings of 4 and 6 pixels).
        for (const UINT dpi : {96u, 120u, 144u, 168u, 192u})
        {
            const auto [counts, mainLacks, shifted] = compare(dpi, false);
            Require(counts.partialPixels != 0u, "the card has partly covered pixels (text, edges, the soft edge, the fill)");
            // K1 (design section 7): exact where the layer is transparent or opaque, at most 1 per channel elsewhere.
            Require(counts.alphaZero == 0u && counts.alphaOpaque == 0u && counts.largest <= 1u,
                    std::format("the composed read equals the frame with layers off at {} DPI", dpi).c_str());
            Require(mainLacks, std::format("the main surface lacks the card at {} DPI", dpi).c_str());
            Require(shifted.alphaZero + shifted.alphaOpaque + shifted.alphaPartial != 0u && shifted.largest > 1u,
                    std::format("a record composed one pixel off is reported at {} DPI", dpi).c_str());
        }
        const OracleCounts wrong = std::get<0>(compare(96u, true));
        Require(wrong.alphaZero + wrong.alphaOpaque + wrong.alphaPartial != 0u && wrong.largest > 1u, "a layer whose picture is wrong is reported");
    });
}

void TestCompositionLayerPresentedImageEqualsCompositeOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
        DxUi::WindowHost& host = window.Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        host.SetTheme(theme);
        const Scene scene = BuildScene(host);
        Place(window, 96u);
        // Records on before the layer's presented paints: a capture-only frame paints and commits no layer (review L3), so the
        // composed read is the capture of the main surface and the record of the layer's last presented paint.
        DxUi::Detail::DebugSetLayerRecordsForTest(true);
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
        PumpFrames(window);
        WindowHostBitmapCapture composed;
        Require(DxUi::Detail::DebugCaptureComposedForTest(host, composed), "the composed read renders");
        const auto layers = Layers(host);
        Require(layers.layers.size() == 1u, "one layer");
        // The window shows main's last present and the layer as its last presented frame committed it.
        constexpr COLORREF kBackdrop = RGB(0, 0, 0);
        const DxUi::TestSupport::PresentedWindowImage expected =
            DxUi::TestSupport::ComposeOverBackdrop(composed.widthPx, composed.heightPx, composed.bgraPixels, true, kBackdrop);
        const auto asCapture = [](const DxUi::TestSupport::PresentedWindowImage& image)
        {
            WindowHostBitmapCapture capture;
            capture.widthPx    = image.widthPx;
            capture.heightPx   = image.heightPx;
            capture.bgraPixels = image.bgraPixels;
            return capture;
        };
        const WindowHostBitmapCapture expectedCapture = asCapture(expected);
        const auto withinBound                        = [&](const DxUi::TestSupport::PresentedWindowImage& image)
        {
            if (image.widthPx != expected.widthPx || image.heightPx != expected.heightPx)
                return false;
            const OracleCounts counts = CompareByLayerAlpha(asCapture(image), expectedCapture, layers.layers.front());
            return counts.alphaZero == 0u && counts.alphaOpaque == 0u && counts.largest <= 1u;
        };
        DxUi::TestSupport::PresentedWindowImage shown;
        const auto status = DxUi::TestSupport::WaitForPresentedFrame(window.Hwnd(), withinBound, shown, kBackdrop);
        if (status == DxUi::TestSupport::PresentedCaptureStatus::NoInteractiveDesktop)
        {
            SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
            return;
        }
        std::string described = std::format("capture status {}", static_cast<int>(status));
        if (shown.widthPx == expected.widthPx && shown.heightPx == expected.heightPx)
        {
            const OracleCounts counts = CompareByLayerAlpha(asCapture(shown), expectedCapture, layers.layers.front());
            described += std::format("; differing pixels at layer alpha 0: {}, alpha 255: {}, in between: {}; largest difference {} per channel",
                                     counts.alphaZero,
                                     counts.alphaOpaque,
                                     counts.alphaPartial,
                                     counts.largest);
        }
        else
            described += std::format("; captured {}x{} px, expected {}x{} px", shown.widthPx, shown.heightPx, expected.widthPx, expected.heightPx);
        std::cerr << "    [W5.9] presented image against the CPU composite: " << described << '\n';
        Require(status == DxUi::TestSupport::PresentedCaptureStatus::Captured, "the image the system composes with the layer equals the CPU composite");
    });
}

namespace
{
// A composition window on WARP with reduced motion, layer records on (the composed read reads the records of presented frames).
[[nodiscard]] std::unique_ptr<AttachedHostWindow> CompositionWindow()
{
    auto window         = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
    auto theme          = window->Host().GetTheme();
    theme.reducedMotion = true;
    window->Host().SetTheme(theme);
    DxUi::Detail::DebugSetLayerRecordsForTest(true);
    return window;
}

// The composed read against the frame painted with layers off: the number of differing pixels.
[[nodiscard]] size_t ComposedAgainstLayersOff(AttachedHostWindow& window, const char* context)
{
    WindowHostBitmapCapture composed;
    Require(DxUi::Detail::DebugCaptureComposedForTest(window.Host(), composed), context);
    DxUi::Detail::DebugSetLayersEnabledForTest(false);
    const auto layersOn                     = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
    const WindowHostBitmapCapture reference = Capture(window, context);
    return DifferingPixels(composed, reference);
}

// The composed read against the frame painted with layers off within design K1's bound (exact where the one layer is transparent
// or opaque, at most 1 per channel elsewhere; exact without a layer).
[[nodiscard]] bool ComposedWithinK1(AttachedHostWindow& window, const char* context)
{
    WindowHostBitmapCapture composed;
    Require(DxUi::Detail::DebugCaptureComposedForTest(window.Host(), composed), context);
    const auto layers = Layers(window.Host());
    DxUi::Detail::DebugSetLayersEnabledForTest(false);
    const auto layersOn                     = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
    const WindowHostBitmapCapture reference = Capture(window, context);
    if (layers.layers.empty())
        return DifferingPixels(composed, reference) == 0u;
    const OracleCounts counts = CompareByLayerAlpha(composed, reference, layers.layers.front());
    return counts.alphaZero == 0u && counts.alphaOpaque == 0u && counts.largest <= 1u;
}
} // namespace

void TestCompositionLayerFollowsTheTreeOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        enum class Change : uint8_t
        {
            HidePopupLayer,
            RemoveCard,
            ReplaceRoot,
            MoveOutOfView,
        };
        std::string failures;
        for (const Change change : {Change::HidePopupLayer, Change::RemoveCard, Change::ReplaceRoot, Change::MoveOutOfView})
        {
            std::unique_ptr<DxUi::Control> kept; // what the application keeps alive, destroyed after the window
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().paints != 0u, "the card's layer is painted");
            const char* name = "";
            switch (change)
            {
                case Change::HidePopupLayer:
                    name = "the card's PopupLayer is hidden";
                    scene.popup->SetVisible(false);
                    break;
                case Change::RemoveCard:
                    name = "the card is removed from its PopupLayer and kept alive";
                    kept = scene.popup->TakeChild(0u);
                    Require(kept.get() == scene.card, "the card is taken out");
                    break;
                case Change::ReplaceRoot:
                {
                    // The application keeps the old tree's PopupLayer (with the card) and replaces the root.
                    name = "the root is replaced while the old tree is kept alive";
                    kept = scene.root->TakeChild(1u);
                    Require(kept.get() == scene.popup, "the PopupLayer is taken out of the old root");
                    auto root     = std::make_unique<DxUi::Panel>();
                    auto* stripes = root->AddChild<Stripes>();
                    Require(stripes != nullptr, "the new root's stripes are added");
                    stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
                    host.SetRoot(std::move(root));
                    break;
                }
                case Change::MoveOutOfView:
                    name = "the card is moved wholly out of the view";
                    scene.label->SetBounds(D2D1::RectF(-488.0f, 60.0f, -352.0f, 84.0f));
                    scene.card->SetBounds(D2D1::RectF(-500.0f, 30.0f, -340.0f, 130.0f));
                    break;
            }
            PumpFrames(*window);
            const size_t layerCount = Layers(host).layers.size();
            const size_t differing  = ComposedAgainstLayersOff(*window, "the composed read renders");
            std::cerr << std::format("    [W5.9] after {}: {} layer(s), {} pixels differ from the frame with layers off\n", name, layerCount, differing);
            if (layerCount != 0u || differing != 0u)
                failures += std::format("{}{} ({} layer(s), {} differing pixels)", failures.empty() ? "" : "; ", name, layerCount, differing);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer outlives what the tree shows: {}", failures).c_str());
    });
}

namespace
{
// Exactly one frame (the window has something to paint), its card paints logged afresh.
void Step(AttachedHostWindow& window)
{
    t_cardPaints.clear();
    Require(AwaitFrameCreditForTest(window.Host()), "a credit for the layer frame");
    static_cast<void>(UpdateWindow(window.Hwnd()));
}
} // namespace

void TestCompositionLayerMatchesItsOwnerByLifetimeOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        // A promoted card is destroyed and a new card made before the next frame, until the allocator gives the new one the old
        // address (bounded).
        Card* card      = scene.card;
        bool exercised  = false;
        size_t attempts = 0u;
        for (; attempts < 64u && ! exercised; ++attempts)
        {
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card is promoted");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().owner == card, "the card's layer exists");
            const void* const old = card;
            scene.popup->ClearChildren();
            card = scene.popup->AddChild<Card>(false);
            Require(card != nullptr, "a new card is added");
            card->SetBounds(kCardDip);
            exercised = static_cast<const void*>(card) == old;
        }
        if (! exercised)
        {
            std::cerr << std::format("    [W5.9] identity: not exercised (the allocator never gave a new card the old address in {} tries)\n", attempts);
            return;
        }
        std::cerr << std::format("    [W5.9] identity: a new card at the destroyed card's address after {} tries\n", attempts);
        Step(*window);
        Require(PaintedInMain(card), "the new card at the old address is painted in the main surface in the next frame");
        PumpFrames(*window);
        Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the new card is promoted");
        PumpFrames(*window);
        const auto layers = Layers(host);
        Require(layers.layers.size() == 1u && layers.layers.front().owner == card && layers.layers.front().paints != 0u,
                "a promotion of the new card at the old address makes its layer");
    });
}

namespace
{
// Steps frames one at a time while the window has something to paint and checks, at each frame's present (what the layers
// showed as of their last commit before it) and after its commit, that the main surface or a shown layer holds the card. The main
// surface holds it after a frame that painted it there, lacks it after one that painted it only into a layer or left it to one, and
// keeps what it had after one that did not reach it. Returns the failures, empty when none.
[[nodiscard]] std::string StepNeverNeither(AttachedHostWindow& window, const Card& card, bool& mainHolds, const char* phase)
{
    std::string failures;
    const auto diverts = [&window, &card]
    {
        for (const auto& layer : Layers(window.Host()).layers)
            if (layer.owner == &card)
                return layer.diverts;
        return uint64_t{0u};
    };
    for (int frame = 0; frame < 16 && (GetUpdateRect(window.Hwnd(), nullptr, FALSE) != FALSE || window.Host().DebugGetFramePacerStateForTest().deferred);
         ++frame)
    {
        const size_t shownBefore     = Layers(window.Host()).shownVisuals;
        const uint64_t divertsBefore = diverts();
        Step(window);
        const bool inMain = PaintedInMain(&card);
        const bool inLayer =
            std::any_of(t_cardPaints.begin(), t_cardPaints.end(), [&card](const auto& paint) noexcept { return paint.first == &card && ! paint.second; });
        // Round 2a: a main pass may leave the card to a layer it does not paint again (its content current, review finding 8).
        const bool diverted     = diverts() > divertsBefore;
        mainHolds               = inMain || (! inLayer && ! diverted && mainHolds);
        const size_t shownAfter = Layers(window.Host()).shownVisuals;
        std::cerr << std::format("    [W5.9] {} frame {}: main {}, layer painted {}, shown layers {} at the present and {} after the commit\n",
                                 phase,
                                 frame,
                                 mainHolds ? "holds the card" : "lacks the card",
                                 inLayer ? "yes" : "no",
                                 shownBefore,
                                 shownAfter);
        if (! mainHolds && (shownBefore == 0u || shownAfter == 0u))
            failures += std::format("{}{} frame {}: the card is nowhere {}",
                                    failures.empty() ? "" : "; ",
                                    phase,
                                    frame,
                                    shownBefore == 0u ? "at its present (no layer shown, the main surface without it)" : "after its commit");
        // No message pump here: it would paint the next frame unobserved.
    }
    return failures;
}
} // namespace

void TestCompositionLayerPromotionAndDemotionNeverLeaveAHoleOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        bool mainHolds = true;
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
        std::string failures = StepNeverNeither(*window, *scene.card, mainHolds, "promotion");
        Require(Layers(host).layers.size() == 1u && Layers(host).shownVisuals == 1u && ! mainHolds && ! CardInMainSurface(*window),
                "after the promotion the layer is shown and the main surface lacks the card");
        Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card is demoted");
        const std::string demotion = StepNeverNeither(*window, *scene.card, mainHolds, "demotion");
        failures += (failures.empty() || demotion.empty() ? "" : "; ") + demotion;
        Require(Layers(host).layers.empty() && Layers(host).shownVisuals == 0u && mainHolds && CardInMainSurface(*window),
                "after the demotion no layer is shown and the main surface holds the card");
        Require(failures.empty(), std::format("a promotion or a demotion leaves the card nowhere: {}", failures).c_str());
    });
}

void TestCompositionLayerDemotedInItsOwnPaintOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
        PumpFrames(*window);
        Require(Layers(host).layers.size() == 1u, "the card's layer exists");
        // A committed layer: the card's next paint into it demotes it, which only marks it Demoting (the layer object stays until
        // the frame's end); what this guards is that the rest of that paint and the frame's end take it out through the protocol.
        scene.card->demoteInPaint = true;
        scene.card->Repaint();
        PumpFrames(*window);
        scene.card->demoteInPaint = false;
        PumpFrames(*window);
        Require(Layers(host).layers.empty(), "the layer demoted in its own paint is gone");
        Require(CardInMainSurface(*window), "the card demoted in its own paint is back in the main surface");
        Require(ComposedAgainstLayersOff(*window, "the composed read renders") == 0u, "the composed read equals the frame with layers off");

        // Round 2a (finding 9): a layer no commit has shown is removed at once by its demotion (review finding 8), so a demotion in
        // its very first paint destroys the layer while Divert is inside that paint: Divert finds it again after the subtree's
        // paint (review L1) and touches it no more (the address sanitizer sees any access to it afterwards).
        const uint64_t commits    = Layers(host).commits;
        scene.card->demoteInPaint = true;
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted again");
        PumpFrames(*window);
        scene.card->demoteInPaint = false;
        const auto first          = Layers(host);
        Require(first.layers.empty() && DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "the layer demoted in its first paint is gone at once");
        Require(first.shownVisuals == 0u,
                std::format("no commit showed the layer demoted in its first paint ({} commit(s) since)", first.commits - commits).c_str());
        Require(CardInMainSurface(*window), "the card demoted in its first layer paint stays in the main surface");
        Require(ComposedAgainstLayersOff(*window, "the composed read renders after the first-paint demotion") == 0u,
                "the composed read equals the frame with layers off after the first-paint demotion");
    });
}

namespace
{
// The process's local video memory usage on the default adapter, and whether that adapter is hardware.
[[nodiscard]] uint64_t DefaultAdapterLocal(bool& hardware)
{
    hardware = false;
    wil::com_ptr<IDXGIFactory1> factory;
    wil::com_ptr<IDXGIAdapter1> adapter;
    wil::com_ptr<IDXGIAdapter3> adapter3;
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) || FAILED(factory->EnumAdapters1(0u, adapter.put())) ||
        FAILED(adapter->GetDesc1(&description)) || FAILED(adapter->QueryInterface(IID_PPV_ARGS(adapter3.put()))) ||
        FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)))
        return 0u;
    hardware = (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0u;
    return local.CurrentUsage;
}

[[nodiscard]] std::string MedianAndWorst(std::vector<double> samples)
{
    if (samples.empty())
        return "no samples";
    std::sort(samples.begin(), samples.end());
    return std::format("median {:.1f} us, worst {:.1f} us", samples[samples.size() / 2u], samples.back());
}
} // namespace

void TestCompositionLayerCostsAreMeasured()
{
    // Review L5: measurement only, outside the regular suite run (as DXUI_W36_HARDWARE_GATE): set DXUI_W59_LAYER_MEASUREMENTS=1.
    std::array<wchar_t, 8> measure{};
    if (GetEnvironmentVariableW(L"DXUI_W59_LAYER_MEASUREMENTS", measure.data(), static_cast<DWORD>(measure.size())) == 0u || measure[0] != L'1')
    {
        std::cout << "    [EVIDENCE ONLY] W5.9 layer costs not measured: set DXUI_W59_LAYER_MEASUREMENTS=1 to measure\n";
        return;
    }
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    constexpr D2D1_SIZE_F kView{640.0f, 400.0f};
    constexpr size_t kSamples = 50u;
    for (const bool warp : {true, false})
    {
        RunOnFixtureThread([&]
        {
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
            for (const bool fullWindow : {false, true})
                for (const UINT dpi : {96u, 192u})
                {
                    const D2D1_RECT_F card = fullWindow ? D2D1::RectF(0.0f, 0.0f, kView.width, kView.height) : D2D1::RectF(120.0f, 50.0f, 520.0f, 350.0f);
                    auto window            = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::CompositionSwapChain, warp);
                    window->AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
                    DxUi::WindowHost& host = window->Host();
                    auto theme             = host.GetTheme();
                    theme.reducedMotion    = true;
                    host.SetTheme(theme);
                    const Scene scene = BuildScene(host, false, card, kView);
                    Place(*window, dpi, kView);
                    bool hardware               = false;
                    const uint64_t memoryBefore = warp ? 0u : DefaultAdapterLocal(hardware);
                    Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
                    PumpFrames(*window);
                    const uint64_t memoryAfter = warp ? 0u : DefaultAdapterLocal(hardware);
                    std::vector<double> draws;
                    std::vector<double> waits;
                    for (size_t sample = 0u; sample < kSamples; ++sample)
                    {
                        scene.card->Repaint();
                        PumpFrames(*window);
                        const auto layers = Layers(host);
                        Require(layers.layers.size() == 1u && layers.layers.front().paints >= sample + 2u, "every invalidation of the card paints its layer");
                        draws.push_back(layers.layers.front().drawMicroseconds);
                        waits.push_back(DxUi::Detail::DebugWaitForLayerCommitForTest(host));
                    }
                    // Design 3.4's promotion, whole (the frame that paints the layer while the main surface holds the subtree, its
                    // commit and its confirmation, any frame that waits for it, and the frame that takes the subtree out of the main
                    // surface), in every variant (round 2a: a, the wait; c, N composed frames, N = 1 and 2; b, no confirmation).
                    using DxUi::Detail::PromotionConfirmForTest;
                    std::string promotionLine;
                    for (const PromotionConfirmForTest confirm : {PromotionConfirmForTest::Wait,
                                                                  PromotionConfirmForTest::ComposedFrames1,
                                                                  PromotionConfirmForTest::ComposedFrames2,
                                                                  PromotionConfirmForTest::NextFrame})
                    {
                        DxUi::Detail::DebugSetPromotionConfirmForTest(confirm);
                        std::vector<double> promotions;
                        std::vector<double> promotionWaits;
                        std::vector<double> promotionFrames;
                        for (size_t sample = 0u; sample < kSamples; ++sample)
                        {
                            Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card is demoted");
                            PumpFrames(*window);
                            Require(Layers(host).layers.empty(), "the demotion completes");
                            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted again");
                            PumpFrames(*window);
                            const auto promoted = Layers(host);
                            Require(promoted.layers.size() == 1u && promoted.layers.front().promoted && promoted.layers.front().promotionMicroseconds > 0.0,
                                    "the promotion completes");
                            promotions.push_back(promoted.layers.front().promotionMicroseconds);
                            promotionWaits.push_back(promoted.layers.front().promotionWaitMicroseconds);
                            promotionFrames.push_back(static_cast<double>(promoted.layers.front().promotionFrames));
                        }
                        std::sort(promotionFrames.begin(), promotionFrames.end());
                        const char* variant = confirm == PromotionConfirmForTest::Wait              ? "a, WaitForCommitCompletion"
                                              : confirm == PromotionConfirmForTest::ComposedFrames1 ? "c, 1 composed frame"
                                              : confirm == PromotionConfirmForTest::ComposedFrames2 ? "c, 2 composed frames"
                                                                                                    : "b, no confirmation";
                        promotionLine += std::format("; promotion variant ({}) {}, of it waiting {}, presented frames from the commit to the take-out "
                                                     "median {} worst {} fewest {}",
                                                     variant,
                                                     MedianAndWorst(promotions),
                                                     MedianAndWorst(promotionWaits),
                                                     promotionFrames[promotionFrames.size() / 2u],
                                                     promotionFrames.back(),
                                                     promotionFrames.front());
                    }
                    DxUi::Detail::DebugSetPromotionConfirmForTest(PromotionConfirmForTest::NextFrame); // the default (round 2f)
                    const auto layers = Layers(host);
                    std::string line = std::format("    [W5.9] cost {} {} layer {}x{} px ({} B) at {} DPI: BeginDraw to EndDraw {}; WaitForCommitCompletion {}",
                                                   warp ? "WARP" : "default adapter",
                                                   fullWindow ? "full-window" : "400x300 DIP",
                                                   layers.layers.front().sizePx.cx,
                                                   layers.layers.front().sizePx.cy,
                                                   layers.bytes,
                                                   dpi,
                                                   MedianAndWorst(draws),
                                                   MedianAndWorst(waits)) +
                                       promotionLine;
                    if (! warp && hardware)
                        line += std::format("; local video memory {} B before, {} B after the promotion ({:+} B)",
                                            memoryBefore,
                                            memoryAfter,
                                            static_cast<int64_t>(memoryAfter) - static_cast<int64_t>(memoryBefore));
                    else if (! warp)
                        line += "; the default adapter is not hardware: no video memory reading";
                    line += '\n';
                    std::cerr << line;
                }
        });
    }
}

void TestCompositionLayerFailureLeavesNoUndrawnSurfaceOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        using DxUi::Detail::LayerPaintFailureForTest;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::None, S_OK);
        });
        // A control's Paint that throws is not among them: under the library's failure policy (Specs/Core/Core_FailureHandling.md)
        // an exception raised inside the frame's failure scope ends the process at the throw, even when a frame above would catch
        // it, so no frame goes on to commit what that paint left.
        enum class Failure : uint8_t
        {
            TargetBitmap,
            EndDraw,
            DeviceLoss,
        };
        std::string failures;
        for (const Failure failure : {Failure::TargetBitmap, Failure::EndDraw, Failure::DeviceLoss})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card's layer is promoted");
            const char* name = "";
            switch (failure)
            {
                case Failure::TargetBitmap:
                    name = "the bitmap over the surface cannot be made";
                    DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::TargetBitmap, E_OUTOFMEMORY);
                    break;
                case Failure::EndDraw:
                    name = "Direct2D's EndDraw fails";
                    DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::EndDraw, E_FAIL);
                    break;
                case Failure::DeviceLoss:
                    name = "Direct2D's EndDraw reports a device loss";
                    DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::EndDraw, D2DERR_RECREATE_TARGET);
                    break;
            }
            std::string found;
            const auto note               = [&found](const char* what) { found += std::format("{}{}", found.empty() ? "" : ", ", what); };
            const uint64_t releaseCommits = DxUi::Detail::DebugLayerReleaseCommitsForTest();
            const DxUi::Detail::WorkCounterScope work;
            scene.card->Repaint();
            Step(*window);
            const auto after = Layers(host);
            if (after.undrawnCommits != 0u)
                note("a surface not wholly drawn was committed");
            // Round 2a: the failing frame demotes the layer through the protocol (its visual goes once the main surface holds the card).
            if (! after.layers.empty() && ! after.layers.front().demoting)
                note("the failing frame did not demote the layer");
            if (failure != Failure::DeviceLoss && host.GetDeviceContext() != t_mainContext)
                note("the host's paint context is not the main one after the frame");
            if (failure == Failure::DeviceLoss)
            {
                if (after.layersObject)
                    note("the device loss did not reach the host's loss handling (the layers object remains)");
                if (DxUi::Detail::DebugLayerReleaseCommitsForTest() != releaseCommits)
                    note("the layers' release committed on a device reported lost");
            }
            PumpFrames(*window);
            if (failure == Failure::DeviceLoss && work.Delta().frame.wholeFramesBufferReset == 0u)
                note("no whole frame of a recovered swap chain followed the device loss");
            if (host.GetDeviceContext() != t_mainContext)
                note("the host's paint context is not the main one after the next frame");
            if (! CardInMainSurface(*window))
                note("the card is not in the main surface by the next frame");
            const size_t differing = ComposedAgainstLayersOff(*window, "the composed read renders");
            if (differing != 0u)
                note("the composed read differs from the frame with layers off");
            std::cerr << std::format("    [W5.9] failure: {}: {} undrawn commit(s), {} layer(s) after the frame, {} differing pixels afterwards{}{}\n",
                                     name,
                                     after.undrawnCommits,
                                     after.layers.size(),
                                     differing,
                                     found.empty() ? "" : "; ",
                                     found);
            if (! found.empty())
                failures += std::format("{}{} ({})", failures.empty() ? "" : "; ", name, found);
            DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::None, S_OK);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a failed layer paint leaves something wrong: {}", failures).c_str());
    });
}

void TestCompositionLayerOnlyTheHostsOwnFrameDivertsOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        auto* snapshotter      = scene.root->AddChild<Snapshotter>();
        Require(snapshotter != nullptr, "the snapshotter is added");
        snapshotter->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
        Place(*window, 96u);
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
        PumpFrames(*window);
        Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card's layer is promoted");
        std::string found;
        const auto note = [&found](const std::string& what) { found += std::format("{}{}", found.empty() ? "" : "; ", what); };

        // Review M6: inside the host's frame, the PopupLayer painted on another context (a snapshot) under a shifted world.
        constexpr D2D1_POINT_2F kShift{13.0f, 7.0f};
        const SIZE viewPx               = ClientPx(96u);
        const uint64_t paintsBeforeShot = Layers(host).layers.front().paints;
        const POINT originBeforeShot    = Layers(host).layers.front().originPx;
        snapshotter->Arm(*scene.popup, viewPx, kShift);
        PumpFrames(*window);
        Require(snapshotter->taken, "the snapshot is painted");
        const auto x                        = static_cast<size_t>(std::lround(kCardDip.left + 12.0f + kShift.x));
        const auto y                        = static_cast<size_t>(std::lround(kCardDip.top + 12.0f + kShift.y));
        const WindowHostBitmapCapture& shot = snapshotter->shot;
        if (x >= shot.widthPx || y >= shot.heightPx || shot.bgraPixels[((y * shot.widthPx) + x) * 4u + 3u] == 0u)
            note("the snapshot lacks the card (it was diverted into the layer)");
        const auto afterShot = Layers(host);
        if (afterShot.layers.size() != 1u || afterShot.layers.front().originPx.x != originBeforeShot.x ||
            afterShot.layers.front().originPx.y != originBeforeShot.y)
            note("the snapshot moved the layer");
        const bool withinAfterShot = ComposedWithinK1(*window, "the composed read renders after the snapshot");
        if (! withinAfterShot)
            note("the composed read differs from the frame with layers off after the snapshot (beyond K1)");
        std::cerr << std::format("    [W5.9] snapshot: layer paints {} before, {} after; origin ({}, {}) before, ({}, {}) after; composed read {}\n",
                                 paintsBeforeShot,
                                 afterShot.layers.empty() ? 0u : afterShot.layers.front().paints,
                                 originBeforeShot.x,
                                 originBeforeShot.y,
                                 afterShot.layers.empty() ? 0 : afterShot.layers.front().originPx.x,
                                 afterShot.layers.empty() ? 0 : afterShot.layers.front().originPx.y,
                                 withinAfterShot ? "within K1" : "beyond K1");

        // Review L3: a capture-only frame neither paints nor commits a layer (nothing it does reaches the screen).
        PumpFrames(*window);
        const auto beforeCapture = Layers(host);
        scene.card->Repaint();
        static_cast<void>(Capture(*window, "the capture renders"));
        const auto afterCapture = Layers(host);
        if (afterCapture.layers.size() != 1u || afterCapture.layers.front().paints != beforeCapture.layers.front().paints)
            note("a capture-only frame painted the layer");
        if (afterCapture.commits != beforeCapture.commits)
            note("a capture-only frame committed the layers");
        PumpFrames(*window);
        if (Layers(host).layers.size() != 1u || Layers(host).layers.front().paints == beforeCapture.layers.front().paints)
            note("the presented frame after the capture did not paint the invalidated layer");
        if (! ComposedWithinK1(*window, "the composed read renders after the capture"))
            note("the composed read differs from the frame with layers off after the capture (beyond K1)");
        Require(found.empty(), std::format("a paint that is not the host's own presented frame touched a layer: {}", found).c_str());
    });
}

void TestCompositionLayerHoldsItsSubtreesOverlayOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        constexpr D2D1_RECT_F kMarkDip{kCardDip.left + 100.0f, kCardDip.top + 60.0f, kCardDip.left + 140.0f, kCardDip.top + 90.0f};
        std::string failures;
        for (const UINT dpi : {96u, 120u, 144u, 168u, 192u})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            auto* mark             = scene.card->AddChild<OverlayMark>();
            Require(mark != nullptr, "the overlay mark is added");
            mark->SetBounds(kMarkDip);
            Place(*window, dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card's layer is promoted");
            // The main surface alone, at the mark's center: a stripe (the card's overlay is not under its layer).
            const WindowHostBitmapCapture main = Capture(*window, "the main surface renders");
            const float scale                  = static_cast<float>(dpi) / 96.0f;
            const auto x                       = static_cast<size_t>(std::lround(((kMarkDip.left + kMarkDip.right) / 2.0f) * scale));
            const auto y                       = static_cast<size_t>(std::lround(((kMarkDip.top + kMarkDip.bottom) / 2.0f) * scale));
            const uint8_t* pixel               = main.bgraPixels.data() + ((y * main.widthPx) + x) * 4u;
            const uint32_t rgb                 = (uint32_t{pixel[2]} << 16u) | (uint32_t{pixel[1]} << 8u) | uint32_t{pixel[0]};
            const bool mainHasMark             = rgb != kStripeA && rgb != kStripeB;
            const bool within                  = ComposedWithinK1(*window, "the composed read renders");
            std::cerr << std::format("    [W5.9] overlay at {} DPI: the main surface {} the card's overlay; composed read {}\n",
                                     dpi,
                                     mainHasMark ? "holds" : "lacks",
                                     within ? "within K1 of the frame with layers off" : "beyond K1");
            if (mainHasMark || ! within)
                failures += std::format("{}{} DPI ({}{})",
                                        failures.empty() ? "" : "; ",
                                        dpi,
                                        mainHasMark ? "the main surface holds the card's overlay" : "",
                                        within ? "" : (mainHasMark ? ", the composed read is beyond K1" : "the composed read is beyond K1"));
        }
        Require(failures.empty(), std::format("the promoted card's overlay pass is not in its layer: {}", failures).c_str());
    });
}

namespace
{
// The screen as the tests model it (round 2a): the main surface holds the card's WHOLE extent only after a paint that covered it
// whole (a part repainted keeps what the surface had: whole stays whole, a lack stays a lack) and lacks it after a main pass
// that left it to a layer; the compositor shows the layer visuals of the last commit seen, the layers' or a release's (a
// release that commits nothing leaves the screen as it was). A frame shows the card only if the main surface holds it whole
// or a shown layer holds it.
struct ScreenModel final
{
    bool mainWhole          = true;
    size_t shown            = 0u;
    uint64_t commits        = 0u;
    uint64_t releaseCommits = 0u;
    uint64_t diverts        = 0u;
    bool layersObject       = false;
    std::string failures;
};

[[nodiscard]] ScreenModel StartModel(const DxUi::ControlHost& host)
{
    ScreenModel model;
    const auto layers    = Layers(host);
    model.commits        = layers.commits;
    model.shown          = layers.shownVisuals;
    model.layersObject   = layers.layersObject;
    model.releaseCommits = DxUi::Detail::DebugLayerReleaseCommitsForTest();
    t_cardPaints.clear();
    return model;
}

// What happened since the last observation (the card's paints, a main pass leaving it to its layer, the commits): the model moves
// on, and a moment with the card nowhere is noted in `model.failures` under `what`.
void Observe(const DxUi::ControlHost& host, const Card& card, ScreenModel& model, const std::string& what)
{
    const size_t shownBefore = model.shown;
    bool wholeInMain         = false;
    bool partInMain          = false;
    bool inLayer             = false;
    for (const CardPaint& paint : t_cardPaints)
        if (paint.first == &card)
        {
            wholeInMain = wholeInMain || paint.whole;
            partInMain  = partInMain || (paint.second && ! paint.whole);
            inLayer     = inLayer || ! paint.second;
        }
    t_cardPaints.clear();
    const auto layers = Layers(host);
    uint64_t diverts  = 0u;
    for (const auto& layer : layers.layers)
        if (layer.owner == &card)
            diverts = layer.diverts;
    const bool diverted = diverts != model.diverts && diverts != 0u;
    model.diverts       = diverts;
    // A release commits at once, before any present of the frame it happens in (a resize, a DPI change, a frame's device
    // check): it is judged against the main surface as it was before.
    const uint64_t releaseCommits = DxUi::Detail::DebugLayerReleaseCommitsForTest();
    if (releaseCommits != model.releaseCommits)
    {
        if (! model.mainWhole)
            model.failures +=
                std::format("{}{}: a release committed the layer's removal before the main surface held the card", model.failures.empty() ? "" : "; ", what);
        model.shown = 0u;
    }
    model.releaseCommits = releaseCommits;
    model.mainWhole      = wholeInMain || (model.mainWhole && ! diverted);
    // Review L4: a layers object freed idle keeps its commits (Describe), its last commit having left no layer visual shown.
    if ((layers.layersObject || layers.commits != 0u) && (! model.layersObject || layers.commits != model.commits))
        model.shown = layers.commits != 0u ? layers.shownVisuals : model.shown;
    model.commits      = layers.commits;
    model.layersObject = layers.layersObject;
    std::cerr << std::format("    [W5.9] {}: main {} the card{}{}, layer painted {}, shown layers {} at the present and {} after the commit\n",
                             what,
                             model.mainWhole ? "holds" : "lacks",
                             partInMain ? " (a part repainted)" : "",
                             diverted ? " (left to the layer)" : "",
                             inLayer ? "yes" : "no",
                             shownBefore,
                             model.shown);
    if (! model.mainWhole && (shownBefore == 0u || model.shown == 0u))
        model.failures += std::format("{}{}: the card is nowhere {}",
                                      model.failures.empty() ? "" : "; ",
                                      what,
                                      shownBefore == 0u ? "at its present (no layer shown, the main surface without its whole extent)" : "after its commit");
}

// Steps frames one at a time while the window has something to paint, observing each.
void StepObserved(AttachedHostWindow& window, const Card& card, ScreenModel& model, const char* phase)
{
    for (int frame = 0; frame < 16 && (GetUpdateRect(window.Hwnd(), nullptr, FALSE) != FALSE || window.Host().DebugGetFramePacerStateForTest().deferred);
         ++frame)
    {
        Require(AwaitFrameCreditForTest(window.Host()), "a credit for the layer frame");
        static_cast<void>(UpdateWindow(window.Hwnd()));
        Observe(window.Host(), card, model, std::format("{} frame {}", phase, frame));
    }
}

// A promoted card, its promotion stepped and observed (the model starts with the card whole in the main surface).
[[nodiscard]] ScreenModel PromoteObserved(AttachedHostWindow& window, const Card& card)
{
    ScreenModel model = StartModel(window.Host());
    Require(DxUi::Detail::DebugPromoteForTest(window.Host(), card), "the card is promoted");
    StepObserved(window, card, model, "promotion");
    const auto layers = Layers(window.Host());
    Require(layers.layers.size() == 1u && layers.layers.front().promoted && ! model.mainWhole && model.shown == 1u,
            "after the promotion the layer is shown and the main surface lacks the card");
    return model;
}
} // namespace

void TestCompositionLayerRemovalWaitsForAWholeMainFrameOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        using DxUi::Detail::LayerPaintFailureForTest;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::None, S_OK);
        });
        std::string failures;
        // (B) The promoted card is moved by the application out of its PopupLayer into a PageHost under the root, at the same
        // place (the public model gives an existing control no other parent than a PageHost's page or the host's root).
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            auto* pages            = scene.root->AddChild<DxUi::PageHost>();
            Require(pages != nullptr, "the page host is added");
            pages->SetBounds(kCardDip);
            Place(*window, 96u);
            ScreenModel model                   = PromoteObserved(*window, *scene.card);
            std::unique_ptr<DxUi::Control> card = scene.popup->TakeChild(0u);
            Require(card.get() == scene.card, "the card is taken out of its PopupLayer");
            pages->SetPage(std::move(card));
            // A plain re-parent: the page host was empty and runs no transition, so the layer leaves because its
            // owner is no longer a PopupLayer's child, not through the page transition's refusal.
            Require(! pages->HasActiveTransition(), "the move into the page host runs no page transition");
            Observe(host, *scene.card, model, "the move into the page host");
            StepObserved(*window, *scene.card, model, "after the move");
            if (! Layers(host).layers.empty() || ! model.mainWhole)
                model.failures +=
                    std::format("{}after the move: the layer did not end with the card whole in the main surface", model.failures.empty() ? "" : "; ");
            if (Layers(host).lastRefusal != DxUi::Detail::LayerRefusalForTest::None)
                model.failures += std::format("{}after the move: a refusal ran ({}), not the plain re-parent path",
                                              model.failures.empty() ? "" : "; ",
                                              static_cast<int>(Layers(host).lastRefusal));
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        // (A) The label inside the promoted card changes: the next frame is a region frame over the label only, and its layer
        // paint fails (the bitmap over the surface, then Direct2D's EndDraw).
        for (const LayerPaintFailureForTest failure : {LayerPaintFailureForTest::TargetBitmap, LayerPaintFailureForTest::EndDraw})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            ScreenModel model = PromoteObserved(*window, *scene.card);
            DxUi::Detail::DebugFailNextLayerPaintForTest(failure, E_FAIL);
            scene.label->SetText(L"Layer text 4567 gq");
            const char* name = failure == LayerPaintFailureForTest::TargetBitmap ? "a region frame's layer paint without its bitmap"
                                                                                 : "a region frame's layer paint whose EndDraw fails";
            StepObserved(*window, *scene.card, model, name);
            const auto after = Layers(host);
            if (! after.layers.empty() || ! model.mainWhole)
                model.failures += std::format("{}{}: the layer did not end with the card whole in the main surface", model.failures.empty() ? "" : "; ", name);
            if (after.undrawnCommits != 0u)
                model.failures += std::format("{}{}: a surface not wholly drawn was committed", model.failures.empty() ? "" : "; ", name);
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            DxUi::Detail::DebugFailNextLayerPaintForTest(LayerPaintFailureForTest::None, S_OK);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer's removal leaves the card nowhere: {}", failures).c_str());
    });
}

void TestCompositionLayerReleasePathsKeepTheCardShownOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        enum class Path : uint8_t
        {
            Resize,
            DpiChange,
            SharedGeneration,
        };
        std::string failures;
        for (const Path path : {Path::Resize, Path::DpiChange, Path::SharedGeneration})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            // The shared generation changes when another window of the thread loses the shared device.
            std::unique_ptr<AttachedHostWindow> other;
            if (path == Path::SharedGeneration)
            {
                other = CompositionWindow();
                BuildScene(other->Host());
                Place(*other, 96u);
            }
            ScreenModel model = PromoteObserved(*window, *scene.card);
            const char* name  = "";
            switch (path)
            {
                case Path::Resize:
                    name = "a resize";
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{ClientPx(96u).cx + 24, ClientPx(96u).cy + 16}),
                            "the window resizes");
                    break;
                case Path::DpiChange:
                {
                    name = "a DPI change";
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), ClientPx(144u)), "the window takes the new DPI's size");
                    RECT outer{};
                    GetWindowRect(window->Hwnd(), &outer);
                    bool handled = false;
                    static_cast<void>(host.HandleMessage(window->Hwnd(), WM_DPICHANGED, MAKEWPARAM(144u, 144u), reinterpret_cast<LPARAM>(&outer), handled));
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), ClientPx(144u)), "the window keeps its size");
                    break;
                }
                case Path::SharedGeneration:
                    name = "a change of the shared generation";
                    other->Host().DebugSimulateDeviceLoss();
                    scene.card->Repaint();
                    break;
            }
            Observe(host, *scene.card, model, name);
            StepObserved(*window, *scene.card, model, std::format("after {}", name).c_str());
            if (! Layers(host).layers.empty() || ! model.mainWhole)
                model.failures +=
                    std::format("{}after {}: the layer did not end with the card whole in the main surface", model.failures.empty() ? "" : "; ", name);
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
            other.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the windows close");
        }
        Require(failures.empty(), std::format("a release path leaves the card nowhere: {}", failures).c_str());
    });
}

void TestCompositionLayerPromotionWaitsOnlyForAComposingCompositorOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        // Round 2f: the product rule no longer waits; this test proves the Wait rule, selected for it.
        DxUi::Detail::DebugSetPromotionConfirmForTest(DxUi::Detail::PromotionConfirmForTest::Wait);
        const auto restore = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerCommitWaitForTest(S_OK);
            DxUi::Detail::DebugSetCompositorIdleForTest(false);
            DxUi::Detail::DebugSetPromotionConfirmForTest(DxUi::Detail::PromotionConfirmForTest::NextFrame);
        });
        enum class Case : uint8_t
        {
            WaitFails,
            CompositorIdle,
        };
        std::string failures;
        for (const Case which : {Case::WaitFails, Case::CompositorIdle})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            const char* name  = which == Case::WaitFails ? "the wait for the commit fails" : "the compositor is not composing";
            ScreenModel model = StartModel(host);
            if (which == Case::WaitFails)
                DxUi::Detail::DebugFailNextLayerCommitWaitForTest(DCOMPOSITION_ERROR_SURFACE_BEING_RENDERED);
            else
                DxUi::Detail::DebugSetCompositorIdleForTest(true);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            // The frame that paints and commits the layer, then two more frames (asked or not): the layer must not have advanced,
            // the main surface keeping the card whole.
            std::string found;
            for (int frame = 0; frame < 3; ++frame)
            {
                if (frame != 0 && GetUpdateRect(window->Hwnd(), nullptr, FALSE) == FALSE && ! host.DebugGetFramePacerStateForTest().deferred)
                    break;
                Require(AwaitFrameCreditForTest(host), "a credit for the layer frame");
                static_cast<void>(UpdateWindow(window->Hwnd()));
                Observe(host, *scene.card, model, std::format("{} frame {}", name, frame));
                const auto layers = Layers(host);
                if (which == Case::WaitFails && frame > 0)
                    break; // the wait failed once: the next frames may complete the promotion
                if (! layers.layers.empty() && layers.layers.front().promoted)
                    found += std::format("{}promoted after frame {}", found.empty() ? "" : ", ", frame);
                if (! model.mainWhole)
                    found += std::format("{}the main surface lacks the card after frame {}", found.empty() ? "" : ", ", frame);
            }
            // Once the compositor composes (or the wait succeeds), the promotion completes through the protocol.
            DxUi::Detail::DebugSetCompositorIdleForTest(false);
            if (which == Case::CompositorIdle)
                scene.card->Repaint();
            StepObserved(*window, *scene.card, model, std::format("after {}", name).c_str());
            const auto layers = Layers(host);
            if (layers.layers.size() != 1u || ! layers.layers.front().promoted || model.mainWhole || model.shown != 1u)
                found += std::format("{}the promotion did not complete afterwards", found.empty() ? "" : ", ");
            if (! found.empty())
                failures += std::format("{}{} ({})", failures.empty() ? "" : "; ", name, found);
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a promotion advanced without a confirmed commit: {}", failures).c_str());
    });
}

void TestCompositionLayerPromotionDuringDemotionReturnsOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        // The promotion comes before any frame of the demotion, or after its first frame (the main surface holds the card again).
        for (const int demotionFrames : {0, 1})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            ScreenModel model      = PromoteObserved(*window, *scene.card);
            const uint64_t paints  = Layers(host).layers.front().paints;
            const uint64_t commits = Layers(host).commits;
            Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card is demoted");
            for (int frame = 0; frame < demotionFrames; ++frame)
            {
                Require(AwaitFrameCreditForTest(host), "a credit for the layer frame");
                static_cast<void>(UpdateWindow(window->Hwnd()));
                Observe(host, *scene.card, model, std::format("demotion frame {}", frame));
            }
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted during its demotion");
            const std::string phase = std::format("promotion after {} demotion frame(s)", demotionFrames);
            StepObserved(*window, *scene.card, model, phase.c_str());
            const auto layers = Layers(host);
            std::string found;
            if (layers.layers.size() != 1u || ! layers.layers.front().promoted || model.mainWhole || model.shown != 1u)
                found += "the layer did not return to promoted with the card out of the main surface";
            else if (layers.layers.front().paints == paints || layers.commits == commits)
                found += "the returning layer was not painted again and committed";
            if (! found.empty())
                failures += std::format("{}{} ({})", failures.empty() ? "" : "; ", phase, found);
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a promotion during a demotion is lost: {}", failures).c_str());
    });
}

void TestCompositionLayerWastesNoWorkOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        {
            // (a) Nothing inside the card changes: its promotion paints the layer once (the frame that takes the card out of the
            // main surface does not paint it again).
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            const ScreenModel model = PromoteObserved(*window, *scene.card);
            const uint64_t paints   = Layers(host).layers.front().paints;
            std::cerr << std::format("    [W5.9] the promotion painted the layer {} time(s)\n", paints);
            if (paints != 1u)
                failures += std::format("the promotion painted the layer {} times, nothing inside having changed", paints);
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
        }
        {
            // (b) A layer demoted before any commit showed it (its subtree's own first paint into it demotes it) goes at once: no
            // commit ever shows its visual, and the card stays whole in the main surface.
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            ScreenModel model         = StartModel(host);
            scene.card->demoteInPaint = true;
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card is promoted");
            size_t mostShown = 0u;
            for (int frame = 0; frame < 8 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                Require(AwaitFrameCreditForTest(host), "a credit for the layer frame");
                static_cast<void>(UpdateWindow(window->Hwnd()));
                Observe(host, *scene.card, model, std::format("a layer demoted before its first commit, frame {}", frame));
                mostShown = (std::max)(mostShown, Layers(host).shownVisuals);
            }
            scene.card->demoteInPaint = false;
            if (mostShown != 0u)
                failures +=
                    std::format("{}a layer demoted before any commit showed it was committed shown ({} visual(s))", failures.empty() ? "" : "; ", mostShown);
            if (! Layers(host).layers.empty() || DxUi::Detail::DebugLiveCompositionLayersForTest() != 0u || ! model.mainWhole)
                failures +=
                    std::format("{}the layer demoted before its first commit did not go with the card whole in the main surface", failures.empty() ? "" : "; ");
            failures += (failures.empty() || model.failures.empty() ? "" : "; ") + model.failures;
            window.reset();
        }
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the windows close");
        Require(failures.empty(), std::format("a layer wastes work: {}", failures).c_str());
    });
}

namespace
{
// Round 2b: what the screen shows now (the composed read) against what the main surface alone would show (the frame painted
// with layers off), the card shown once: outside every layer pixel nothing differs (no hole, no copy elsewhere), and where a
// layer is opaque its pixel is the reference's (the same place and the same pixels). Where a layer is partly transparent
// over a main surface that still holds the card (the protocol's overlap frames, Promoting and Demoting) nothing is judged.
// Empty when it holds; what differs otherwise.
[[nodiscard]] std::string CardShownOnce(AttachedHostWindow& window, const std::string& what)
{
    WindowHostBitmapCapture composed;
    Require(DxUi::Detail::DebugCaptureComposedForTest(window.Host(), composed), "the composed read renders");
    const auto layers = Layers(window.Host());
    DxUi::Detail::DebugSetLayersEnabledForTest(false);
    const auto layersOn                     = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
    const WindowHostBitmapCapture reference = Capture(window, "the frame with layers off renders");
    if (layers.layers.empty() || layers.layers.front().record.widthPx == 0u)
    {
        const size_t differing = DifferingPixels(composed, reference);
        return differing == 0u ? std::string{} : std::format("{}: {} pixels differ from the main surface alone (no layer)", what, differing);
    }
    const OracleCounts counts = CompareByLayerAlpha(composed, reference, layers.layers.front());
    if (counts.alphaZero == 0u && counts.alphaOpaque == 0u)
        return {};
    return std::format("{}: {} pixels outside the layer and {} opaque layer pixels differ from the main surface alone, the opaque ones by up to {} levels, any "
                       "by up to {} (layer {})",
                       what,
                       counts.alphaZero,
                       counts.alphaOpaque,
                       counts.largestOpaque,
                       counts.largest,
                       layers.layers.front().promoted ? "promoted" : (layers.layers.front().demoting ? "demoting" : "promoting"));
}

// Round 2b, finding 1: the card's PopupLayer on page A of a PageHost over the whole view.
struct PageScene final
{
    DxUi::PageHost* pages   = nullptr;
    DxUi::PopupLayer* popup = nullptr;
    Card* card              = nullptr;
};

PageScene BuildPageScene(DxUi::ControlHost& host)
{
    auto root     = std::make_unique<DxUi::Panel>();
    auto* stripes = root->AddChild<Stripes>();
    Require(stripes != nullptr, "the stripes are added");
    stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
    PageScene scene;
    scene.pages = root->AddChild<DxUi::PageHost>();
    Require(scene.pages != nullptr, "the page host is added");
    scene.pages->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
    auto page   = std::make_unique<DxUi::Panel>();
    scene.popup = page->AddChild<DxUi::PopupLayer>();
    Require(scene.popup != nullptr, "the popup layer is added to page A");
    scene.popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
    scene.card = scene.popup->AddChild<Card>(false);
    Require(scene.card != nullptr, "the card is added");
    scene.card->SetBounds(kCardDip);
    auto* label = scene.card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
    Require(label != nullptr, "the card's label is added");
    label->SetBounds(D2D1::RectF(kCardDip.left + 12.0f, kCardDip.top + 30.0f, kCardDip.right - 12.0f, kCardDip.top + 54.0f));
    scene.pages->SetPage(std::move(page));
    host.SetRoot(std::move(root));
    return scene;
}

// Steps frames while the window has something to paint, judging each with CardShownOnce; notes whether the layer was seen
// demoting (it left through the protocol) and counts the frames it was still there.
void StepShownOnce(AttachedHostWindow& window, const char* phase, std::string& failures, bool& sawDemoting, int& framesWithLayer)
{
    for (int frame = 0; frame < 16 && (GetUpdateRect(window.Hwnd(), nullptr, FALSE) != FALSE || window.Host().DebugGetFramePacerStateForTest().deferred);
         ++frame)
    {
        Step(window);
        const auto layers = Layers(window.Host());
        if (! layers.layers.empty())
        {
            ++framesWithLayer;
            sawDemoting = sawDemoting || layers.layers.front().demoting;
        }
        const std::string found = CardShownOnce(window, std::format("{} frame {}", phase, frame));
        std::cerr << std::format("    [W5.9] {} frame {}: {} layer(s){}{}\n",
                                 phase,
                                 frame,
                                 layers.layers.size(),
                                 layers.layers.empty() ? "" : (layers.layers.front().demoting ? " (demoting)" : ""),
                                 found.empty() ? ", the card shown once" : "");
        if (! found.empty())
            failures += (failures.empty() ? "" : "; ") + found;
    }
}
} // namespace

void TestCompositionLayerFailedCommitConfirmsNothingOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto restore = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerCommitForTest(S_OK);
        });
        std::string failures;
        const auto note = [&failures](const std::string& what) { failures += std::format("{}{}", failures.empty() ? "" : "; ", what); };
        // (1) An ordinary failure: the promotion's commit fails. A commit that failed shows nothing new: the screen keeps what the last
        // commit that succeeded showed, so the model's layers shown are put back after the frame whose commit failed.
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            ScreenModel model = StartModel(host);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
            DxUi::Detail::DebugFailNextLayerCommitForTest(E_FAIL);
            uint64_t failed = 0u;
            for (int frame = 0; frame < 16 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                const size_t shownBefore = model.shown;
                const uint64_t before    = Layers(host).failedCommits;
                Require(AwaitFrameCreditForTest(host), "a credit for the layer frame");
                static_cast<void>(UpdateWindow(window->Hwnd()));
                Observe(host, *scene.card, model, std::format("the failed commit's promotion frame {}", frame));
                const auto after = Layers(host);
                if (after.layersObject && after.failedCommits != before)
                {
                    ++failed;
                    model.shown = shownBefore;
                }
                const std::string found = CardShownOnce(*window, std::format("the failed commit's promotion frame {}", frame));
                t_cardPaints.clear(); // the reads' own paints are not the next frame's
                if (! found.empty())
                    note(found);
                if (! after.layers.empty() && after.layers.front().promoted && model.shown == 0u)
                    note(std::format("frame {}: the layer is promoted while no commit has shown it", frame));
            }
            if (failed != 1u)
                note(std::format("the forced commit failure was met {} times (1 expected)", failed));
            if (! model.failures.empty())
                note(model.failures);
            if (! CardInMainSurface(*window))
                note("after the failed commit the card is not in the main surface");
            // A later promotion works (its commit succeeds); tried only when the failed one left no layer behind.
            if (! Layers(host).layers.empty())
                note("a layer remains after the failed commit, so the later promotion is not tried");
            else if (const ScreenModel again = PromoteObserved(*window, *scene.card); ! again.failures.empty())
                note(std::format("the later promotion: {}", again.failures));
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        // (2) A device loss reported by the promotion's commit: the host's loss handling runs once, nothing is committed after it on
        // the lost device, and the card is in the main surface once the host has recovered.
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
            DxUi::Detail::DebugFailNextLayerCommitForTest(DXGI_ERROR_DEVICE_REMOVED);
            const uint64_t releaseCommits = DxUi::Detail::DebugLayerReleaseCommitsForTest();
            const DxUi::Detail::WorkCounterScope work;
            uint64_t commitsAtLoss = 0u;
            bool lossSeen          = false;
            for (int frame = 0; frame < 32 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                Step(*window);
                const auto layers = Layers(host);
                std::cerr << std::format("    [W5.9] the commit's device loss, frame {}: layers object {}, {} failed commit(s), {} commit(s), {} whole "
                                         "frame(s) of a recovered chain so far\n",
                                         frame,
                                         layers.layersObject,
                                         layers.failedCommits,
                                         layers.commits,
                                         work.Delta().frame.wholeFramesBufferReset);
                if (! lossSeen && layers.layersObject && layers.failedCommits != 0u)
                {
                    lossSeen      = true;
                    commitsAtLoss = layers.commits;
                }
                else if (lossSeen && layers.layersObject && layers.commits != commitsAtLoss)
                    note(std::format("frame {}: the layers committed after the commit reported a device loss", frame));
            }
            // The host recovers at its next paint (its retry timer is not waited for here).
            static_cast<void>(InvalidateRect(window->Hwnd(), nullptr, FALSE));
            PumpFrames(*window);
            if (! lossSeen)
                note("the forced device loss of the commit was not met");
            if (Layers(host).layersObject)
                note("the commit's device loss did not reach the host's loss handling (the layers object remains)");
            if (DxUi::Detail::DebugLayerReleaseCommitsForTest() != releaseCommits)
                note("the layers' release committed on a device reported lost");
            const uint64_t resets = work.Delta().frame.wholeFramesBufferReset;
            if (resets != 1u)
                note(std::format("{} whole frames of a recovered swap chain followed the commit's device loss (1 expected: one loss handling)", resets));
            if (! CardInMainSurface(*window))
                note("after the device loss the card is not in the main surface");
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a failed commit of the layers: {}", failures).c_str());
    });
}

namespace
{
// Round 2g, point 2: the pixels outside `clipDip` (DIPs of the view) where the composed read differs from the frame painted with
// layers off; and whether that frame shows the card outside the clip at `probeDip` (its pixel is not a stripe).
struct OutsideClip final
{
    size_t differing   = 0u; // beyond K1 (more than 1 level in a channel)
    uint32_t largest   = 0u; // the largest difference in one channel outside the clip
    bool mainShowsCard = false;
};

[[nodiscard]] OutsideClip CompareOutsideClip(AttachedHostWindow& window, const D2D1_RECT_F& clipDip, D2D1_POINT_2F probeDip)
{
    WindowHostBitmapCapture composed;
    Require(DxUi::Detail::DebugCaptureComposedForTest(window.Host(), composed), "the composed read renders");
    DxUi::Detail::DebugSetLayersEnabledForTest(false);
    const auto layersOn                     = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
    const WindowHostBitmapCapture reference = Capture(window, "the frame with layers off renders");
    Require(composed.widthPx == reference.widthPx && composed.heightPx == reference.heightPx, "the two reads have one size");
    const float scale = window.Host().GetDpi() / 96.0f;
    const auto inside = [&](UINT x, UINT y) noexcept
    {
        const float cx = (static_cast<float>(x) + 0.5f) / scale;
        const float cy = (static_cast<float>(y) + 0.5f) / scale;
        return cx >= clipDip.left && cx < clipDip.right && cy >= clipDip.top && cy < clipDip.bottom;
    };
    OutsideClip result;
    for (UINT y = 0u; y < composed.heightPx; ++y)
        for (UINT x = 0u; x < composed.widthPx; ++x)
        {
            if (inside(x, y))
                continue;
            const size_t index = ((static_cast<size_t>(y) * composed.widthPx) + x) * 4u;
            uint32_t largest   = 0u;
            for (size_t channel = 0u; channel < 4u; ++channel)
                largest = (std::max)(largest,
                                     static_cast<uint32_t>(std::abs(int{composed.bgraPixels[index + channel]} - int{reference.bgraPixels[index + channel]})));
            result.largest = (std::max)(result.largest, largest);
            // Design K1: a translucent layer pixel composed on the CPU may round 1 level away from the same paint in the main surface.
            if (largest > 1u)
                ++result.differing;
        }
    const auto px = static_cast<size_t>(std::lround(probeDip.x * scale));
    const auto py = static_cast<size_t>(std::lround(probeDip.y * scale));
    if (px < reference.widthPx && py < reference.heightPx)
    {
        const uint8_t* pixel = reference.bgraPixels.data() + ((py * reference.widthPx) + px) * 4u;
        const uint32_t rgb   = (uint32_t{pixel[2]} << 16u) | (uint32_t{pixel[1]} << 8u) | uint32_t{pixel[0]};
        result.mainShowsCard = rgb != kStripeA && rgb != kStripeB;
    }
    return result;
}
} // namespace

void TestCompositionLayerUnderAnAncestorClipOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        enum class Case : uint8_t
        {
            ViewportCuts,   // (a) a ScrollPanel's viewport cuts the card at its promotion
            ViewportHolds,  // (b) the viewport holds the whole card (a baseline)
            ScrollsIntoCut, // (c) the promoted card scrolls until the viewport cuts it
            EffectClipCuts, // (d) an ancestor's rectangular render-effect clip cuts the card
        };
        std::string failures;
        for (const Case entry : {Case::ViewportCuts, Case::ViewportHolds, Case::ScrollsIntoCut, Case::EffectClipCuts})
        {
            const char* name       = entry == Case::ViewportCuts     ? "(a) a viewport that cuts the card"
                                     : entry == Case::ViewportHolds  ? "(b) a viewport that holds the card"
                                     : entry == Case::ScrollsIntoCut ? "(c) a promoted card scrolled into the viewport's cut"
                                                                     : "(d) a render-effect clip that cuts the card";
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* stripes          = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            DxUi::ScrollPanel* scroll = nullptr;
            DxUi::Panel* holder       = nullptr;
            D2D1_RECT_F clipDip{};
            if (entry == Case::EffectClipCuts)
            {
                holder = root->AddChild<DxUi::Panel>();
                Require(holder != nullptr, "the clipping ancestor is added");
                holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
                holder->SetClip(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, 100.0f));
                clipDip = D2D1::RectF(0.0f, 0.0f, kViewWidthDip, 100.0f);
            }
            else
            {
                scroll = root->AddChild<DxUi::ScrollPanel>();
                Require(scroll != nullptr, "the scroll panel is added");
                scroll->SetBounds(entry == Case::ViewportCuts ? D2D1::RectF(10.0f, 10.0f, 230.0f, 100.0f) : D2D1::RectF(10.0f, 10.0f, 230.0f, 150.0f));
                scroll->SetContentHeight(600.0f);
                holder = scroll;
            }
            auto* popup = holder->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, 600.0f));
            Card* card = popup->AddChild<Card>(false);
            Require(card != nullptr, "the card is added");
            card->SetBounds(kCardDip);
            auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
            Require(label != nullptr, "the card's label is added");
            label->SetBounds(D2D1::RectF(kCardDip.left + 12.0f, kCardDip.top + 30.0f, kCardDip.right - 12.0f, kCardDip.top + 54.0f));
            host.SetRoot(std::move(root));
            Place(*window, 96u);
            if (scroll)
                clipDip = scroll->GetViewportRect();
            std::string found;
            const auto judge = [&](const std::string& what)
            {
                const std::string once = CardShownOnce(*window, what);
                if (! once.empty())
                    found += std::format("{}{}", found.empty() ? "" : "; ", once);
                const float shift         = scroll ? scroll->GetScrollOffset() : 0.0f;
                const float probeY        = entry == Case::ScrollsIntoCut ? kCardDip.top + 4.0f - shift : kCardDip.bottom - 12.0f;
                const OutsideClip outside = CompareOutsideClip(*window, clipDip, D2D1::Point2F(120.0f, probeY));
                const auto layers         = Layers(host);
                std::cerr << std::format(
                    "    [W5.9] {}: {} layer(s){}, {} pixels outside the clip differ from the main surface alone beyond K1 (largest {} "
                    "levels), the main surface alone {} the card outside the clip, last refusal {}\n",
                    what,
                    layers.layers.size(),
                    layers.layers.empty() ? "" : (layers.layers.front().demoting ? " (demoting)" : (layers.layers.front().promoted ? " (promoted)" : "")),
                    outside.differing,
                    outside.largest,
                    outside.mainShowsCard ? "shows" : "does not show",
                    static_cast<int>(layers.lastRefusal));
                if (outside.differing != 0u)
                    found += std::format(
                        "{}{}: {} pixels outside the ancestors' clip differ from the main surface alone", found.empty() ? "" : "; ", what, outside.differing);
            };
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
            for (int frame = 0; frame < 16 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                Step(*window);
                judge(std::format("{}, promotion frame {}", name, frame));
            }
            if (entry == Case::ScrollsIntoCut)
            {
                for (float offset = 4.0f; offset <= 32.0f; offset += 4.0f)
                {
                    scroll->SetScrollOffset(offset);
                    for (int frame = 0;
                         frame < 16 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                         ++frame)
                    {
                        Step(*window);
                        judge(std::format("{}, offset {} frame {}", name, offset, frame));
                    }
                }
            }
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer under an ancestor's clip: {}", failures).c_str());
    });
}

void TestCompositionLayerLeavesAPageInTransitionOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        DxUi::Detail::SetPageTransitionModeForTest(DxUi::Detail::PageTransitionMode::Full);
        const auto restore = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::SetPageTransitionModeForTest(std::nullopt);
            DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt);
        });
        std::string failures;
        // (A) the outgoing page drawn from its snapshot (which holds the card); (B) painted live (no snapshot fits), under the
        // PageHost's fade and clip.
        for (const bool live : {false, true})
        {
            DxUi::Detail::SetPageSnapshotBudgetForTest(live ? std::optional<uint64_t>{1u} : std::nullopt);
            const char* name       = live ? "(B) the outgoing page painted live" : "(A) the outgoing page drawn from its snapshot";
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const PageScene scene  = BuildPageScene(host);
            Place(*window, 96u);
            ScreenModel model = PromoteObserved(*window, *scene.card);
            static_cast<void>(model);
            // The transition asked halfway (slid and faded) from its first frame: every frame from SetPage on, the composed
            // picture against the same scene with layers off. The progress stays at the transition's start (where the outgoing
            // page is at rest, as the layer shows it) until no layer is left under the pages.
            scene.pages->SetPage(std::make_unique<DxUi::Panel>());
            Require(scene.pages->HasActiveTransition(), "page B's transition is in flight");
            scene.pages->DebugFreezeTransitionProgress(0.5f);
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            int framesTwice     = 0;
            for (int frame = 0; frame < 24 && (! Layers(host).layers.empty() || GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE ||
                                               host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                Step(*window);
                const auto layers = Layers(host);
                if (! layers.layers.empty())
                {
                    ++framesWithLayer;
                    sawDemoting = sawDemoting || layers.layers.front().demoting;
                }
                const std::string twice = CardShownOnce(*window, std::format("{} frame {}", name, frame));
                std::cerr << std::format("    [W5.9] {} frame {}: {} layer(s){}{}\n",
                                         name,
                                         frame,
                                         layers.layers.size(),
                                         layers.layers.empty() ? "" : (layers.layers.front().demoting ? " (demoting)" : ""),
                                         twice.empty() ? ", the card shown once" : std::format(", the card shown twice: {}", twice));
                if (! twice.empty())
                    ++framesTwice;
            }
            if (framesTwice != 0)
                found += std::format("{}{} frame(s) show the card both in its layer and in the page", found.empty() ? "" : "; ", framesTwice);
            if (! Layers(host).layers.empty())
                found += std::format("{}the layer still holds the card during the transition", found.empty() ? "" : "; ");
            else if (! sawDemoting)
                found += std::format("{}the layer went without a demotion through the protocol", found.empty() ? "" : "; ");
            if (Layers(host).lastRefusal != DxUi::Detail::LayerRefusalForTest::PageTransition)
                found += std::format("{}Describe does not name the page transition", found.empty() ? "" : "; ");
            // Once the layer is gone the transition is drawn where it was asked (halfway), not held at its start.
            const WindowHostBitmapCapture halfway = Capture(*window, "the transition halfway renders");
            scene.pages->DebugFreezeTransitionProgress(0.0f);
            const WindowHostBitmapCapture start = Capture(*window, "the transition at its start renders");
            if (DifferingPixels(halfway, start) == 0u)
                found += std::format("{}the transition is still held at its start once the layer is gone", found.empty() ? "" : "; ");
            std::cerr << std::format("    [W5.9] {}: the layer was there in {} frame(s) of the transition (its start held so long), {} frame(s) "
                                     "showed the card twice\n",
                                     name,
                                     framesWithLayer,
                                     framesTwice);
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer holds a card whose page is in a transition: {}", failures).c_str());
    });
}

void TestCompositionLayerRefusesTheOwnersRenderEffectsOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        enum class Effect : uint8_t
        {
            Scale,
            Rotation,
            Opacity,
            Clip,
            Offset,
        };
        const std::pair<Effect, const char*> effects[] = {{Effect::Scale, "its own scale"},
                                                          {Effect::Rotation, "its own rotation"},
                                                          {Effect::Opacity, "its own opacity"},
                                                          {Effect::Clip, "its own clip"},
                                                          {Effect::Offset, "its own render offset"}};
        const auto apply                               = [](Card& card, Effect effect)
        {
            switch (effect)
            {
                case Effect::Scale: card.SetRenderTransform(D2D1::Matrix3x2F::Scale(1.05f, 1.05f)); break;
                case Effect::Rotation: card.SetRenderTransform(D2D1::Matrix3x2F::Rotation(4.0f)); break;
                case Effect::Opacity: card.SetOpacity(0.6f); break;
                case Effect::Clip: card.SetClip(D2D1::RectF(10.0f, 10.0f, 120.0f, 60.0f)); break;
                case Effect::Offset: card.SetRenderTransform(D2D1::Matrix3x2F::Translation(6.0f, 4.0f)); break;
            }
        };
        std::string failures;
        for (const auto& [effect, name] : effects)
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            const Scene scene      = BuildScene(host);
            Place(*window, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card is promoted before its effect");
            // (a) a promoted card that takes an effect of its own leaves, every frame judged against the scene with layers off.
            apply(*scene.card, effect);
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            // The frames the layer leaves in: the composed read with the visual repainted under the effect (the mirror) and the same
            // frame with the visual keeping the picture it showed before the effect (its record then over this frame's main surface),
            // each against the main surface alone.
            const DxUi::Detail::CompositionLayerForTest before = Layers(host).layers.front();
            for (int frame = 0; frame < 16 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred);
                 ++frame)
            {
                Step(*window);
                const auto layers = Layers(host);
                if (layers.layers.empty())
                    continue;
                ++framesWithLayer;
                sawDemoting = sawDemoting || layers.layers.front().demoting;
                WindowHostBitmapCapture composed;
                Require(DxUi::Detail::DebugCaptureComposedForTest(host, composed), "the composed read renders");
                const WindowHostBitmapCapture main = Capture(*window, "the main surface renders");
                DxUi::Detail::DebugSetLayersEnabledForTest(false);
                const WindowHostBitmapCapture reference = Capture(*window, "the frame with layers off renders");
                DxUi::Detail::DebugSetLayersEnabledForTest(true);
                const auto& mirror          = layers.layers.front();
                const OracleCounts mirrored = CompareByLayerAlpha(composed, reference, mirror);
                const OracleCounts kept     = CompareByLayerAlpha(ComposeOver(main, before), reference, before);
                if (mirrored.worstOpaque.x >= 0)
                {
                    // The pixel: the layer's record (premultiplied BGRA), the main surface and the main surface alone (layers off).
                    const auto bgra = [](const WindowHostBitmapCapture& image, LONG x, LONG y)
                    {
                        const uint8_t* pixel = image.bgraPixels.data() + ((static_cast<size_t>(y) * image.widthPx) + static_cast<size_t>(x)) * 4u;
                        return std::format("{:02X}{:02X}{:02X}/{:02X}", pixel[2], pixel[1], pixel[0], pixel[3]);
                    };
                    std::cerr << std::format("    [W5.9] {} frame {}: at ({}, {}) the layer's record {} over the main surface {}, the main surface alone {}\n",
                                             name,
                                             frame,
                                             mirrored.worstOpaque.x,
                                             mirrored.worstOpaque.y,
                                             bgra(mirror.record, mirrored.worstOpaque.x - mirror.originPx.x, mirrored.worstOpaque.y - mirror.originPx.y),
                                             bgra(main, mirrored.worstOpaque.x, mirrored.worstOpaque.y),
                                             bgra(reference, mirrored.worstOpaque.x, mirrored.worstOpaque.y));
                }
                // The mirror is kept (round 2e): its error is the smaller in every effect. On 21 December 2026 it was 1 opaque pixel 7
                // levels off, the scale's (the left border where the bottom corner's arc begins: covered whole on the layer, not quite
                // on the main surface), and none for the four others, against 448 to 522 opaque pixels with the picture kept. That pixel
                // is beyond K1. The larger differences printed (45 to 51 levels) are at partly transparent pixels, not judged in a frame
                // where the main surface holds the card too (CardShownOnce).
                constexpr uint32_t kLargestOpaque = 8u;
                if (mirrored.alphaZero != 0u || mirrored.alphaOpaque > 1u || mirrored.largestOpaque > kLargestOpaque ||
                    mirrored.alphaOpaque >= kept.alphaOpaque)
                    found += std::format("{}frame {} while the layer leaves: the mirror differs at {} pixels outside it and {} opaque ones by up to {} "
                                         "levels (the kept picture at {} opaque ones)",
                                         found.empty() ? "" : "; ",
                                         frame,
                                         mirrored.alphaZero,
                                         mirrored.alphaOpaque,
                                         mirrored.largestOpaque,
                                         kept.alphaOpaque);
                std::cerr << std::format("    [W5.9] {} frame {}: mirror {} outside / {} opaque, largest {} (opaque {} at ({}, {}), layer at ({}, {}) {}x{}); "
                                         "kept picture {} outside / {} opaque, largest {}\n",
                                         name,
                                         frame,
                                         mirrored.alphaZero,
                                         mirrored.alphaOpaque,
                                         mirrored.largest,
                                         mirrored.largestOpaque,
                                         mirrored.worstOpaque.x,
                                         mirrored.worstOpaque.y,
                                         layers.layers.front().originPx.x,
                                         layers.layers.front().originPx.y,
                                         layers.layers.front().sizePx.cx,
                                         layers.layers.front().sizePx.cy,
                                         kept.alphaZero,
                                         kept.alphaOpaque,
                                         kept.largest);
            }
            if (! Layers(host).layers.empty())
                found += std::format("{}a layer still holds the card with {}", found.empty() ? "" : "; ", name);
            else if (! sawDemoting)
                found += std::format("{}the layer went without a demotion through the protocol", found.empty() ? "" : "; ");
            if (Layers(host).lastRefusal != DxUi::Detail::LayerRefusalForTest::OwnerEffects)
                found += std::format("{}Describe does not name the owner's own render effects", found.empty() ? "" : "; ");
            // (b) the card with its effect is not promoted.
            static_cast<void>(DxUi::Detail::DebugPromoteForTest(host, *scene.card));
            PumpFrames(*window);
            if (! Layers(host).layers.empty())
                found += std::format("{}a card with {} is promoted", found.empty() ? "" : "; ", name);
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}at rest the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
            std::cerr << std::format("    [W5.9] {}: the layer was there in {} frame(s)\n", name, framesWithLayer);
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer holds a card with render effects of its own: {}", failures).c_str());
    });
}

void TestCompositionLayerMirrorsUnderTheDeviceScaleStateOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        for (const UINT dpi : {120u, 144u})
        {
            // A promoted card whose ancestor then takes a pure translation (W5.13's device-scale state at these scales): every
            // frame until the layer is gone is judged against the scene with layers off.
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* stripes          = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* holder = root->AddChild<DxUi::Panel>();
            Require(holder != nullptr, "the ancestor is added");
            holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* popup = holder->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            Card* card = popup->AddChild<Card>(false);
            Require(card != nullptr, "the card is added");
            card->SetBounds(kCardDip);
            auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
            Require(label != nullptr, "the card's label is added");
            label->SetBounds(D2D1::RectF(kCardDip.left + 12.0f, kCardDip.top + 30.0f, kCardDip.right - 12.0f, kCardDip.top + 54.0f));
            host.SetRoot(std::move(root));
            Place(*window, dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card is promoted before the translation");
            holder->SetRenderTransform(D2D1::Matrix3x2F::Translation(4.0f, 4.0f));
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            StepShownOnce(*window, std::format("the translation at {} DPI", dpi).c_str(), found, sawDemoting, framesWithLayer);
            if (! Layers(host).layers.empty())
                found += std::format("{}a layer still holds the card under the device-scale state", found.empty() ? "" : "; ");
            std::cerr << std::format("    [W5.9] {} DPI: the layer was there in {} frame(s)\n", dpi, framesWithLayer);
            if (! found.empty())
                failures += std::format("{}{} DPI: {}", failures.empty() ? "" : "; ", dpi, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer leaving under the device-scale state: {}", failures).c_str());
    });
}

namespace
{
// Round 2b, finding 3: an opaque swatch whose color changes (its own bounds repainted: a region frame).
class Swatch final : public DxUi::Control
{
public:
    Swatch() noexcept
    {
        DeclarePaintOverhang();
    }
    void SetColor(uint32_t rgb) noexcept
    {
        _rgb = rgb;
        RequestInvalidate();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        if (ID2D1DeviceContext* const dc = host.GetDeviceContext())
            if (auto* brush = host.GetSolidBrush(Rgb(_rgb)))
                dc->FillRectangle(GetBounds(), brush);
    }

private:
    uint32_t _rgb = 0x20A040u;
};
} // namespace

void TestCompositionLayerUnderTheDeviceScaleStateOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        for (const UINT dpi : {120u, 144u, 168u})
        {
            // The card's PopupLayer under an ancestor with a pure translation of 4 DIPs (W5.13's device-scale state at these
            // scales); a swatch in the card's left part, inside [left DIP, left pixel) of the card's extent.
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* stripes          = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* holder = root->AddChild<DxUi::Panel>();
            Require(holder != nullptr, "the translated ancestor is added");
            holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            holder->SetRenderTransform(D2D1::Matrix3x2F::Translation(4.0f, 4.0f));
            auto* popup = holder->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            Card* card = popup->AddChild<Card>(false);
            Require(card != nullptr, "the card is added");
            card->SetBounds(kCardDip);
            auto* swatch = card->AddChild<Swatch>();
            Require(swatch != nullptr, "the swatch is added");
            swatch->SetBounds(D2D1::RectF(kCardDip.left + 2.0f, kCardDip.top + 60.0f, kCardDip.left + 12.0f, kCardDip.top + 70.0f));
            host.SetRoot(std::move(root));
            Place(*window, dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            StepShownOnce(*window, std::format("the promotion at {} DPI", dpi).c_str(), found, sawDemoting, framesWithLayer);
            // (b) the layer's pixels are the main surface's.
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}at rest the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
            // (a) a region frame inside the card's left part repaints whatever holds the card.
            swatch->SetColor(0xC02080u);
            StepShownOnce(*window, std::format("the swatch's change at {} DPI", dpi).c_str(), found, sawDemoting, framesWithLayer);
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}after the swatch's change the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
            const auto layers = Layers(host);
            if (! layers.layers.empty() && layers.layers.front().promoted)
                found += std::format("{}a layer holds the card painted under the device-scale state", found.empty() ? "" : "; ");
            else if (layers.lastRefusal != DxUi::Detail::LayerRefusalForTest::DeviceScale)
                found += std::format("{}Describe does not name the device-scale state", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{} DPI: {}", failures.empty() ? "" : "; ", dpi, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer under the device-scale state: {}", failures).c_str());
    });
}
namespace
{
// Round 2c, point 1: a card whose surface is popup material reading the view's own surface behind it (W5.12), as an in-window
// popup paints it; `backdrop` false paints the Solid material (no pane).
class BackdropCard final : public DxUi::Panel
{
public:
    BackdropCard(const DxUi::PopupMaterialStyle& material, const DxUi::PopupMaterialStyle& solid) noexcept : _material(material), _solid(solid)
    {
        DeclarePaintOverhang();
    }
    [[nodiscard]] DxUi::PaintOverhang GetPaintOverhang(const DxUi::ControlHost&) const noexcept override
    {
        return DxUi::PaintOverhang{48.0f, 48.0f, 48.0f, 48.0f}; // the surface's shadow
    }
    void SetBackdrop(bool backdrop) noexcept
    {
        _backdrop = backdrop;
        RequestInvalidate();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        DxUi::PaintPopupMaterialSurface(host,
                                        _cache,
                                        nullptr,
                                        GetBounds(),
                                        DxUi::kPopupRoundSmallCornerRadiusDip,
                                        _backdrop ? _material : _solid,
                                        DxUi::PopupShadowTarget::OverContent,
                                        _backdrop,
                                        &_solid);
        Panel::Paint(host);
    }

private:
    DxUi::PopupMaterialStyle _material;
    DxUi::PopupMaterialStyle _solid;
    mutable DxUi::PopupSurfaceCache _cache;
    bool _backdrop = true;
};
} // namespace

void TestCompositionLayerRefusesABackdropPaneOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff                   = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        DxUi::ThemePalette acrylic              = DxUi::MakeDefaultThemePalette(false);
        acrylic.reducedMotion                   = true;
        acrylic.overlayMaterial                 = DxUi::OverlayMaterial::Acrylic;
        DxUi::ThemePalette solid                = acrylic;
        solid.overlayMaterial                   = DxUi::OverlayMaterial::Solid;
        const DxUi::PopupMaterialStyle material = DxUi::ResolveMenuPopupMaterialForTest(acrylic);
        const DxUi::PopupMaterialStyle opaque   = DxUi::ResolveMenuPopupMaterialForTest(solid);
        Require(material.backdropBlurDip > 0.0f && material.backdropOpacity > 0.0f, "the Acrylic popup material blurs what is behind it");
        std::string failures;
        // (A) the pane is there when the promotion is asked; (B) the card is promoted with the Solid material and its pane appears
        // once it is promoted.
        for (const bool later : {false, true})
        {
            const char* name       = later ? "(B) a pane appearing in a promoted card" : "(A) a card with a pane promoted";
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            host.SetTheme(acrylic);
            auto root     = std::make_unique<DxUi::Panel>();
            auto* stripes = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* popup = root->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* card = popup->AddChild<BackdropCard>(material, opaque);
            Require(card != nullptr, "the card is added");
            card->SetBounds(kCardDip);
            card->SetBackdrop(! later);
            auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
            Require(label != nullptr, "the card's label is added");
            label->SetBounds(D2D1::RectF(kCardDip.left + 12.0f, kCardDip.top + 30.0f, kCardDip.right - 12.0f, kCardDip.top + 54.0f));
            host.SetRoot(std::move(root));
            Place(*window, 96u);
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            const bool asked    = DxUi::Detail::DebugPromoteForTest(host, *card);
            std::cerr << std::format("    [W5.9] {}: the promotion asked returned {}\n", name, asked);
            if (! later)
                StepShownOnce(*window, name, found, sawDemoting, framesWithLayer);
            else
            {
                // Round 2d: a popup material surface is refused even without its pane (its translucent stack is not held within
                // K1 on a layer), so the card is never held; the pane then appears in the main surface, the card shown once.
                StepShownOnce(*window, name, found, sawDemoting, framesWithLayer);
                if (! Layers(host).layers.empty() || Layers(host).lastRefusal != DxUi::Detail::LayerRefusalForTest::PopupMaterial)
                    found += std::format("{}the card without a pane is not refused with the popup material named", found.empty() ? "" : "; ");
                card->SetBackdrop(true);
                StepShownOnce(*window, name, found, sawDemoting, framesWithLayer);
            }
            const auto layers = Layers(host);
            if (! layers.layers.empty())
                found += std::format("{}a layer still holds the card with its pane", found.empty() ? "" : "; ");
            const DxUi::Detail::LayerRefusalForTest named =
                later ? DxUi::Detail::LayerRefusalForTest::PopupMaterial : DxUi::Detail::LayerRefusalForTest::BackdropPane;
            if (layers.lastRefusal != named)
                found += std::format("{}Describe does not name the {}", found.empty() ? "" : "; ", later ? "popup material" : "backdrop pane");
            if (layers.undrawnCommits != 0u)
                found += std::format("{}a surface not wholly drawn was committed", found.empty() ? "" : "; ");
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}at rest the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer holds a backdrop pane: {}", failures).c_str());
    });
}

void TestCompositionLayerRefusesAnAncestorScaleOrRotationOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        struct Case final
        {
            const char* name;
            D2D1_MATRIX_3X2_F transform;
        };
        const Case cases[] = {{"a scale of 1.25", D2D1::Matrix3x2F::Scale(1.25f, 1.25f)},
                              {"a rotation of 10 degrees", D2D1::Matrix3x2F::Rotation(10.0f, D2D1::Point2F(120.0f, 80.0f))}};
        for (const UINT dpi : {96u, 144u})
            for (const Case& entry : cases)
            {
                auto window            = CompositionWindow();
                DxUi::WindowHost& host = window->Host();
                auto root              = std::make_unique<DxUi::Panel>();
                auto* stripes          = root->AddChild<Stripes>();
                Require(stripes != nullptr, "the stripes are added");
                stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
                auto* holder = root->AddChild<DxUi::Panel>();
                Require(holder != nullptr, "the transformed ancestor is added");
                holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
                holder->SetRenderTransform(entry.transform);
                auto* popup = holder->AddChild<DxUi::PopupLayer>();
                Require(popup != nullptr, "the popup layer is added");
                popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
                Card* card = popup->AddChild<Card>(false);
                Require(card != nullptr, "the card is added");
                card->SetBounds(D2D1::RectF(30.0f, 20.0f, 150.0f, 100.0f));
                auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
                Require(label != nullptr, "the card's label is added");
                label->SetBounds(D2D1::RectF(42.0f, 40.0f, 138.0f, 64.0f));
                host.SetRoot(std::move(root));
                Place(*window, dpi);
                Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
                std::string found;
                bool sawDemoting        = false;
                int framesWithLayer     = 0;
                const std::string phase = std::format("{} at {} DPI", entry.name, dpi);
                StepShownOnce(*window, phase.c_str(), found, sawDemoting, framesWithLayer);
                if (! ComposedWithinK1(*window, "the composed read renders"))
                    found += std::format("{}at rest the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
                const auto layers = Layers(host);
                std::cerr << std::format(
                    "    [W5.9] {}: {} layer(s) at rest, last refusal {}\n", phase, layers.layers.size(), static_cast<int>(layers.lastRefusal));
                // A rotation is refused (its antialiased edges are not reproduced within K1); since round 2d a scale too (an animated
                // scale is not held within K1, TestCompositionLayerUnderAnAnimatedAncestorScaleOnWarp).
                if (! layers.layers.empty() || layers.lastRefusal != DxUi::Detail::LayerRefusalForTest::AncestorTransform)
                    found += std::format("{}the card is not refused with the ancestor's transform named", found.empty() ? "" : "; ");
                if (! found.empty())
                    failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", phase, found);
                window.reset();
                Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
            }
        Require(failures.empty(), std::format("a layer under an ancestor's scale or rotation: {}", failures).c_str());
    });
}

namespace
{
[[nodiscard]] std::string LayerShowsTheSubtreeNow(AttachedHostWindow& window, const DxUi::Control& owner, const std::string& what);
} // namespace

void TestCompositionLayerUnderAnAnimatedAncestorScaleOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        std::string failures;
        for (const UINT dpi : {96u, 144u})
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            auto root              = std::make_unique<DxUi::Panel>();
            auto* stripes          = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* holder = root->AddChild<DxUi::Panel>();
            Require(holder != nullptr, "the scaled ancestor is added");
            holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* popup = holder->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            Card* card = popup->AddChild<Card>(false);
            Require(card != nullptr, "the card is added");
            card->SetBounds(D2D1::RectF(30.0f, 20.0f, 150.0f, 100.0f));
            auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
            Require(label != nullptr, "the card's label is added");
            label->SetBounds(D2D1::RectF(42.0f, 40.0f, 138.0f, 64.0f));
            host.SetRoot(std::move(root));
            Place(*window, dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card is promoted before the scale moves");
            std::string found;
            std::string overlap;
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += "at rest at 1.0 the composed read is beyond K1 of the main surface alone";
            // 1.0 to 1.25 over ten frames, at rest, and back over ten frames: one change of the scale per frame.
            const auto animate = [&](float from, float to, const char* phase)
            {
                for (int step = 1; step <= 10; ++step)
                {
                    const float scale = from + ((to - from) * static_cast<float>(step) / 10.0f);
                    holder->SetRenderTransform(D2D1::Matrix3x2F::Scale(scale, scale));
                    Step(*window);
                    const std::string shown = CardShownOnce(*window, std::format("{} at {} DPI, scale {:.3f}", phase, dpi, scale));
                    const auto layers       = Layers(host);
                    std::cerr << std::format("    [W5.9] {} at {} DPI, scale {:.3f}: {}, held {} B, peak {} B{}\n",
                                             phase,
                                             dpi,
                                             scale,
                                             layers.layers.empty() ? std::string("no layer")
                                                                   : std::format("layer {}x{} ({})",
                                                                                 layers.layers.front().sizePx.cx,
                                                                                 layers.layers.front().sizePx.cy,
                                                                                 layers.layers.front().promoted   ? "promoted"
                                                                                 : layers.layers.front().demoting ? "demoting"
                                                                                                                  : "promoting"),
                                             layers.bytes,
                                             layers.peakBytes,
                                             shown.empty() ? ", the card shown once" : "");
                    // The layer refused by the scale leaves through the protocol. Round 2e: while it is demoting it is painted with the
                    // main surface (the scaled card), so its first scale frame is judged too, and its record is the card as it paints now.
                    const bool demoting = ! layers.layers.empty() && layers.layers.front().demoting;
                    if (! shown.empty())
                        found += std::format("{}{}", found.empty() ? "" : "; ", shown);
                    if (const std::string stale = LayerShowsTheSubtreeNow(*window, *card, std::format("{} at {} DPI, scale {:.3f}", phase, dpi, scale));
                        ! stale.empty())
                        found += std::format("{}{}", found.empty() ? "" : "; ", stale);
                    if (demoting)
                        overlap += std::format("{}scale {:.3f} demoting, judged", overlap.empty() ? "" : "; ", scale);
                }
                bool sawDemoting    = false;
                int framesWithLayer = 0;
                StepShownOnce(*window, phase, found, sawDemoting, framesWithLayer);
                if (! ComposedWithinK1(*window, "the composed read renders"))
                    found += std::format("{}at rest after {} the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ", phase);
            };
            animate(1.0f, 1.25f, "up");
            animate(1.25f, 1.0f, "down");
            const auto layers = Layers(host);
            std::cerr << std::format("    [W5.9] the animated scale at {} DPI: {} layer(s) at rest, last refusal {}, peak {} B; demoting frames: {}\n",
                                     dpi,
                                     layers.layers.size(),
                                     static_cast<int>(layers.lastRefusal),
                                     layers.peakBytes,
                                     overlap.empty() ? "none" : overlap);
            // Round 2d: an ancestor's scale that is not 1 is refused (measured: single opaque pixels up to 21 levels off while it moved).
            if (! layers.layers.empty() || layers.lastRefusal != DxUi::Detail::LayerRefusalForTest::AncestorTransform)
                found += std::format("{}the card under a moving scale is not refused with the ancestor's transform named", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{} DPI: {}", failures.empty() ? "" : "; ", dpi, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a layer under an ancestor's animated scale: {}", failures).c_str());
    });
}

void TestCompositionLayerRefusesAPopupMaterialCardOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        DxUi::ThemePalette pal = DxUi::MakeDefaultThemePalette(false);
        pal.reducedMotion      = true;
        pal.overlayMaterial    = DxUi::OverlayMaterial::Solid;
        // The Solid popup material (no backdrop pane), its shadow drawn over content, as the menus and in-window popups paint it.
        const DxUi::PopupMaterialStyle solid = DxUi::ResolveMenuPopupMaterialForTest(pal);
        Require(solid.backdropOpacity == 0.0f || solid.backdropBlurDip == 0.0f, "the Solid popup material reads no backdrop");
        struct Case final
        {
            const char* name;
            D2D1_SIZE_F view;
            D2D1_RECT_F card;
            UINT dpi;
        };
        const Case cases[] = {
            {"a 480x320 view, the card near its right and bottom edges", {480.0f, 320.0f}, {300.0f, 200.0f, 440.0f, 290.0f}, 96u},
            {"a 240x160 view", {kViewWidthDip, kViewHeightDip}, kCardDip, 96u},
            {"a 480x320 view, the card away from its edges", {480.0f, 320.0f}, {100.0f, 80.0f, 240.0f, 170.0f}, 96u},
            {"a 480x320 view at 144 DPI, the card near its edges", {480.0f, 320.0f}, {300.0f, 200.0f, 440.0f, 290.0f}, 144u},
        };
        std::string failures;
        for (const Case& entry : cases)
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            host.SetTheme(pal);
            auto root     = std::make_unique<DxUi::Panel>();
            auto* stripes = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, entry.view.width, entry.view.height));
            auto* popup = root->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, entry.view.width, entry.view.height));
            auto* card = popup->AddChild<BackdropCard>(solid, solid);
            Require(card != nullptr, "the card is added");
            card->SetBounds(entry.card);
            card->SetBackdrop(false);
            auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
            Require(label != nullptr, "the card's label is added");
            label->SetBounds(D2D1::RectF(entry.card.left + 12.0f, entry.card.top + 30.0f, entry.card.right - 12.0f, entry.card.top + 54.0f));
            host.SetRoot(std::move(root));
            Place(*window, entry.dpi, entry.view);
            const bool asked = DxUi::Detail::DebugPromoteForTest(host, *card);
            std::cerr << std::format("    [W5.9] {}: the promotion asked returned {}\n", entry.name, asked);
            std::string found;
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            StepShownOnce(*window, entry.name, found, sawDemoting, framesWithLayer);
            const auto layers = Layers(host);
            if (! layers.layers.empty())
                found += std::format("{}a layer still holds the popup material card", found.empty() ? "" : "; ");
            if (asked && layers.lastRefusal != DxUi::Detail::LayerRefusalForTest::PopupMaterial)
                found += std::format(
                    "{}Describe does not name the popup material (last refusal {})", found.empty() ? "" : "; ", static_cast<int>(layers.lastRefusal));
            if (layers.undrawnCommits != 0u)
                found += std::format("{}a surface not wholly drawn was committed", found.empty() ? "" : "; ");
            if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}at rest the composed read differs from the main surface alone", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", entry.name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a popup material card asked into a layer: {}", failures).c_str());
    });
}

void TestPopupMaterialShadowFollowsATranslatedWorldOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the window is per-monitor DPI aware");
        DxUi::ThemePalette pal         = DxUi::MakeDefaultThemePalette(false);
        pal.reducedMotion              = true;
        pal.overlayMaterial            = DxUi::OverlayMaterial::Solid;
        DxUi::PopupMaterialStyle solid = DxUi::ResolveMenuPopupMaterialForTest(pal);
        constexpr D2D1_SIZE_F kView{480.0f, 320.0f};
        constexpr D2D1_RECT_F kAt{100.0f, 80.0f, 240.0f, 170.0f};
        constexpr D2D1_POINT_2F kShift{120.0f, 90.0f};
        std::string failures;
        for (const UINT dpi : {96u, 144u})
            for (const bool retained : {false, true})
            {
                // The same card painted at kAt + kShift, (a) directly, (b) at kAt under an ancestor translated by kShift: the same pixels.
                WindowHostBitmapCapture shots[2];
                for (const bool translated : {false, true})
                {
                    auto window            = CompositionWindow();
                    DxUi::WindowHost& host = window->Host();
                    host.SetTheme(pal);
                    auto root     = std::make_unique<DxUi::Panel>();
                    auto* stripes = root->AddChild<Stripes>();
                    Require(stripes != nullptr, "the stripes are added");
                    stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kView.width, kView.height));
                    auto* holder = root->AddChild<DxUi::Panel>();
                    Require(holder != nullptr, "the ancestor is added");
                    holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kView.width, kView.height));
                    if (translated)
                        holder->SetRenderTransform(D2D1::Matrix3x2F::Translation(kShift.x, kShift.y));
                    auto* card = holder->AddChild<BackdropCard>(solid, solid);
                    Require(card != nullptr, "the card is added");
                    card->SetBounds(translated ? kAt : D2D1::RectF(kAt.left + kShift.x, kAt.top + kShift.y, kAt.right + kShift.x, kAt.bottom + kShift.y));
                    card->SetBackdrop(false);
                    host.SetRoot(std::move(root));
                    Place(*window, dpi, kView);
                    if (retained)
                    {
                        // A second frame draws the shadow from the passes the first one kept.
                        card->SetBackdrop(false);
                        PumpFrames(*window);
                    }
                    shots[translated ? 1 : 0] = Capture(*window, "the frame renders");
                    window.reset();
                }
                const size_t differing = DifferingPixels(shots[0], shots[1]);
                int largest            = 0;
                size_t beyondOne       = 0u;
                for (size_t index = 0u; index < shots[0].bgraPixels.size() && index < shots[1].bgraPixels.size(); ++index)
                {
                    const int delta = std::abs(int{shots[0].bgraPixels[index]} - int{shots[1].bgraPixels[index]});
                    largest         = (std::max)(largest, delta);
                    beyondOne += delta > 1 ? 1u : 0u;
                }
                std::cerr << std::format("    [W5.9] the popup shadow at {} DPI ({}): {} pixels differ, {} channels beyond 1 level, largest {}\n",
                                         dpi,
                                         retained ? "retained" : "first paint",
                                         differing,
                                         beyondOne,
                                         largest);
                // The blur rendered at another place of the target rounds a few channels differently (measured: at most 2 levels);
                // a shadow off by the world (before round 2d) differs by tens of levels over thousands of pixels.
                if (largest > 2)
                    failures += std::format("{}{} DPI, {}: {} pixels differ, largest {} levels",
                                            failures.empty() ? "" : "; ",
                                            dpi,
                                            retained ? "retained" : "first paint",
                                            differing,
                                            largest);
            }
        Require(failures.empty(), std::format("a popup material surface under a translated ancestor differs from it painted in place: {}", failures).c_str());
    });
}

void TestCompositionLayerAnotherWindowsCommitPublishesNoPendingTreeOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer windows are per-monitor DPI aware");
        const auto seamsOff = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerPaintForTest(DxUi::Detail::LayerPaintFailureForTest::None, S_OK);
            DxUi::Detail::SetNextPresentResultForTest(S_OK);
        });
        std::string failures;
        // (ii) A's card grows (a new surface) and that paint fails; (i) A's card moves (a new offset) in a frame that does not present.
        for (const bool notPresented : {false, true})
        {
            const char* name = notPresented ? "(i) a frame that did not present" : "(ii) a paint that failed";
            auto a           = CompositionWindow();
            auto b           = CompositionWindow();
            const Scene sa   = BuildScene(a->Host());
            const Scene sb   = BuildScene(b->Host());
            Place(*a, 96u);
            Place(*b, 96u);
            Require(DxUi::Detail::DebugPromoteForTest(a->Host(), *sa.card), "A's promotion is asked");
            Require(DxUi::Detail::DebugPromoteForTest(b->Host(), *sb.card), "B's promotion is asked");
            PumpFrames(*a);
            PumpFrames(*b);
            Require(Layers(a->Host()).layers.size() == 1u && Layers(a->Host()).layers.front().promoted, "A's card is promoted");
            Require(Layers(b->Host()).layers.size() == 1u && Layers(b->Host()).layers.front().promoted, "B's card is promoted");
            Require(Layers(a->Host()).treeChangesOnDevice == 0u, "A's committed layer leaves nothing pending on the device");
            std::string found;
            if (notPresented)
            {
                sa.card->SetBounds(D2D1::RectF(kCardDip.left + 12.0f, kCardDip.top + 7.0f, kCardDip.right + 12.0f, kCardDip.bottom + 7.0f));
                DxUi::Detail::SetNextPresentResultForTest(DXGI_STATUS_OCCLUDED);
            }
            else
            {
                sa.card->SetBounds(D2D1::RectF(kCardDip.left, kCardDip.top, kCardDip.right + 10.0f, kCardDip.bottom + 6.0f));
                DxUi::Detail::DebugFailNextLayerPaintForTest(DxUi::Detail::LayerPaintFailureForTest::EndDraw, E_FAIL);
            }
            Step(*a);
            const auto changed = Layers(a->Host());
            // (ii) A failed paint demotes the layer, whose visual shows its last committed (smaller) card above the main surface's grown
            // card until it goes (the protocol's demotion, round 2d's report): the composed read is judged in (i) only, logged in (ii).
            std::string shownFindings;
            if (const std::string shown = CardShownOnce(*a, "A before B's commit"); ! shown.empty())
                shownFindings += shown;
            // B commits a change of its own layer on the shared device.
            const uint64_t commitsBefore = Layers(b->Host()).commits;
            sb.card->Repaint();
            Step(*b);
            Require(Layers(b->Host()).commits > commitsBefore, "B commits its layer's change");
            const auto atB = Layers(a->Host());
            std::cerr << std::format("    [W5.9] {}: A's tree changes on the device after its frame {}, when B commits {} (layer {}, {} commits)\n",
                                     name,
                                     changed.treeChangesOnDevice,
                                     atB.treeChangesOnDevice,
                                     atB.layers.empty() ? "gone"
                                                        : (atB.layers.front().demoting ? "demoting" : (atB.layers.front().promoted ? "promoted" : "promoting")),
                                     atB.commits);
            if (atB.treeChangesOnDevice != 0u)
                found += std::format(
                    "{}B's commit publishes {} change(s) of A's visual tree that A has not committed", found.empty() ? "" : "; ", atB.treeChangesOnDevice);
            if (const std::string shown = CardShownOnce(*a, "A after B's commit"); ! shown.empty())
                shownFindings += std::format("{}{}", shownFindings.empty() ? "" : "; ", shown);
            // A's own frames then show its change.
            bool sawDemoting    = false;
            int framesWithLayer = 0;
            StepShownOnce(*a, name, shownFindings, sawDemoting, framesWithLayer);
            std::cerr << std::format("    [W5.9] {}: the composed read of A: {}\n", name, shownFindings.empty() ? "the card shown once" : shownFindings);
            if (notPresented && ! shownFindings.empty())
                found += std::format("{}{}", found.empty() ? "" : "; ", shownFindings);
            if (Layers(a->Host()).undrawnCommits != 0u)
                found += std::format("{}A committed a surface not wholly drawn", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", name, found);
            a.reset();
            b.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the windows close");
        }
        Require(failures.empty(), std::format("another window's commit on the shared device: {}", failures).c_str());
    });
}

void TestCompositionLayerPaintLeavesNoNotesInTheMainSurfaceOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        // A wide view with the card in its lower right part, so that the card's places in its layer's surface (the view's places
        // moved by the surface offset less the layer's origin) lie far from where the view shows it.
        constexpr D2D1_SIZE_F kWide{480.0f, 320.0f};
        constexpr D2D1_RECT_F kFarCard{300.0f, 200.0f, 440.0f, 290.0f};
        constexpr D2D1_RECT_F kFarLabel{312.0f, 230.0f, 428.0f, 254.0f};
        constexpr float kReach = 8.0f; // the card's declared overhang
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        auto root              = std::make_unique<DxUi::Panel>();
        auto* stripes          = root->AddChild<Stripes>();
        Require(stripes != nullptr, "the stripes are added");
        stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kWide.width, kWide.height));
        auto* swatch = root->AddChild<Swatch>();
        Require(swatch != nullptr, "the swatch is added");
        auto* popup = root->AddChild<DxUi::PopupLayer>();
        Require(popup != nullptr, "the popup layer is added");
        popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kWide.width, kWide.height));
        // A card whose label's string is retained (W9.5). (A Solid popup-material card was tried first: at a surface offset of
        // (231,1) its layer's record lacked the surface where the main surface shows it; reported, not this point.)
        Card* card = popup->AddChild<Card>(false);
        Require(card != nullptr, "the card is added");
        card->SetBounds(kFarCard);
        auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
        Require(label != nullptr, "the card's label is added");
        label->SetBounds(kFarLabel);
        host.SetRoot(std::move(root));
        Place(*window, 96u, kWide);
        Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
        PumpFrames(*window);
        // A whole frame once promoted: what the main surface keeps of the card's drawings (clip-dependent extents, the string's
        // places) is renewed from this frame's paints alone, the layer's.
        host.Invalidate();
        PumpFrames(*window);
        const auto layers = Layers(host);
        Require(layers.layers.size() == 1u && layers.layers.front().promoted, "the card is promoted");
        const auto& layer = layers.layers.front();
        const LONG dx     = layer.surfaceOffsetPx.x - layer.originPx.x;
        const LONG dy     = layer.surfaceOffsetPx.y - layer.originPx.y;
        // The swatch encloses where the label's string lies in the layer's surface, and meets where the card lies there.
        const D2D1_RECT_F place = D2D1::RectF(kFarLabel.left + static_cast<float>(dx) - 4.0f,
                                              kFarLabel.top + static_cast<float>(dy) - 4.0f,
                                              kFarLabel.right + static_cast<float>(dx) + 4.0f,
                                              kFarLabel.bottom + static_cast<float>(dy) + 4.0f);
        const bool apart        = place.left >= 0.0f && place.top >= 0.0f && (place.right <= kFarCard.left - kReach || place.bottom <= kFarCard.top - kReach);
        std::cerr << std::format("    [W5.9] the layer at ({},{}), its surface offset ({},{}): the swatch at ({},{})-({},{}){}\n",
                                 layer.originPx.x,
                                 layer.originPx.y,
                                 layer.surfaceOffsetPx.x,
                                 layer.surfaceOffsetPx.y,
                                 place.left,
                                 place.top,
                                 place.right,
                                 place.bottom,
                                 apart ? "" : " (it meets the card: not exercised)");
        if (! apart)
            return;
        const uint64_t paintsBefore = layer.paints;
        const DxUi::Detail::WorkCounterScope work;
        swatch->SetBounds(place);
        PumpFrames(*window);
        const auto delta    = work.Delta();
        const auto swatchPx = static_cast<uint64_t>((place.right - place.left) * (place.bottom - place.top));
        const auto after    = Layers(host);
        std::cerr << std::format("    [W5.9] the swatch's region frame: {} pixels painted (the swatch {}), {} retained string(s) released, "
                                 "{} layer paint(s)\n",
                                 delta.frame.pixelsPainted,
                                 swatchPx,
                                 delta.text.textLayoutCacheRegionReleases,
                                 after.layers.empty() ? 0u : after.layers.front().paints - paintsBefore);
        std::string found;
        if (delta.frame.pixelsPainted > swatchPx + 4u * static_cast<uint64_t>(place.right - place.left + place.bottom - place.top))
            found += std::format("the swatch's region frame painted {} pixels for a swatch of {}", delta.frame.pixelsPainted, swatchPx);
        if (delta.text.textLayoutCacheRegionReleases != 0u)
            found += std::format("{}the swatch's region frame released {} retained string(s) the layer still shows",
                                 found.empty() ? "" : "; ",
                                 delta.text.textLayoutCacheRegionReleases);
        const std::string shown = CardShownOnce(*window, "after the swatch's frame");
        if (! shown.empty())
            found += (found.empty() ? "" : "; ") + shown;
        window.reset();
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        Require(found.empty(), std::format("a layer paint's notes reach the main surface: {}", found).c_str());
    });
}

namespace
{
// Round 2c, point 5: a panel that lays its one child out itself (intrinsic layout), the child's height its own field.
class GrowingStack final : public DxUi::Panel
{
public:
    GrowingStack() noexcept
    {
        EnableIntrinsicLayout();
    }
    void Grow(float height) noexcept
    {
        _height = height;
        InvalidateMeasure();
    }
    DxUi::Control* child = nullptr;

protected:
    HRESULT PrepareIntrinsicLayout(const DxUi::MeasureContext&) noexcept override
    {
        const D2D1_RECT_F bounds = GetBounds();
        if (child)
            child->SetBounds(D2D1::RectF(bounds.left, bounds.top, bounds.right, bounds.top + _height));
        return S_OK;
    }

private:
    float _height = 10.0f;
};
} // namespace

void TestCompositionLayerQuietFrameShowsALayoutChangeOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        // Round 2f: a promotion held unconfirmed needs the Wait rule (the default rule confirms at once), selected for this test.
        DxUi::Detail::DebugSetPromotionConfirmForTest(DxUi::Detail::PromotionConfirmForTest::Wait);
        const auto restore     = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugSetCompositorIdleForTest(false);
            DxUi::Detail::DebugSetPromotionConfirmForTest(DxUi::Detail::PromotionConfirmForTest::NextFrame);
        });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        auto* stack            = scene.card->AddChild<GrowingStack>();
        Require(stack != nullptr, "the laid-out panel is added");
        stack->SetBounds(D2D1::RectF(kCardDip.left + 16.0f, kCardDip.top + 60.0f, kCardDip.left + 60.0f, kCardDip.top + 96.0f));
        auto* swatch = stack->AddChild<Swatch>();
        Require(swatch != nullptr, "the swatch is added");
        stack->child = swatch;
        stack->Grow(30.0f);
        Place(*window, 96u);
        // The compositor taken as idle: the promotion's commit is never confirmed, so the layer stays Promoting and asks frames.
        DxUi::Detail::DebugSetCompositorIdleForTest(true);
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
        for (int frame = 0; frame < 4 && (Layers(host).layers.empty() || Layers(host).layers.front().paints == 0u); ++frame)
            Step(*window);
        const auto waiting = Layers(host);
        Require(waiting.layers.size() == 1u && ! waiting.layers.front().promoted && waiting.layers.front().paints != 0u,
                "the layer is painted and waits for its confirmation");
        // A change of the swatch's size through layout alone: the next frames must show it in the layer.
        stack->Grow(6.0f);
        std::string found;
        bool sawDemoting    = false;
        int framesWithLayer = 0;
        StepShownOnce(*window, "the layout change while the promotion waits", found, sawDemoting, framesWithLayer);
        window.reset();
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        Require(found.empty(), std::format("a quiet frame hides a layout change: {}", found).c_str());
    });
}

void TestCompositionLayerPromotionLeavesAtTheNextFrameWithoutWaitingOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        // Round 2f: the default rule. The promotion's frame paints and commits the layer, and the next presented frame takes the
        // card out of the main surface; the UI thread never waits for the compositor (no WaitForCommitCompletion, 0 microseconds).
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
        std::string found;
        bool sawDemoting    = false;
        int framesWithLayer = 0;
        StepShownOnce(*window, "the promotion under the default rule", found, sawDemoting, framesWithLayer);
        // The composed picture was judged at every frame (the card shown once, never missing), the promotion's frame and the frame
        // that took the card out of the main surface among them.
        if (framesWithLayer < 2)
            found += std::format(
                "{}only {} frame(s) with the layer were judged, not the promotion's and the take-out's", found.empty() ? "" : "; ", framesWithLayer);
        const auto layers = Layers(host);
        Require(layers.layers.size() == 1u && layers.layers.front().promoted && layers.layers.front().promotionMicroseconds > 0.0,
                "the promotion completes and is measured");
        const auto& layer = layers.layers.front();
        std::cerr << std::format("    [W5.9] the default rule: the UI thread waited {:.1f} us for the commit; the card left after {} presented frame(s)\n",
                                 layer.promotionWaitMicroseconds,
                                 layer.promotionFrames);
        if (layer.promotionWaitMicroseconds != 0.0)
            found += std::format("{}the UI thread waited {:.1f} us for the commit", found.empty() ? "" : "; ", layer.promotionWaitMicroseconds);
        if (layer.promotionFrames != 1u)
            found += std::format("{}the card left the main surface after {} presented frames, not 1", found.empty() ? "" : "; ", layer.promotionFrames);
        window.reset();
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        Require(found.empty(), std::format("a promotion under the default rule waits or is late: {}", found).c_str());
    });
}

void TestCompositionLayerFreesTheIdleLayersObjectOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff  = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
        PumpFrames(*window);
        const auto promoted = Layers(host);
        Require(promoted.layersObject && promoted.layers.size() == 1u && promoted.layers.front().promoted, "the card is promoted");
        // The demotion runs until its visual's removal is committed: from there no layer, removal or commit is left waiting, and
        // the layers object goes (every Divert and DivertOverlay is back to the host's one null test).
        Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card's layer is demoted");
        PumpFrames(*window);
        std::string found;
        const auto idle = Layers(host);
        Require(idle.layers.empty() && DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer after the demotion");
        std::cerr << std::format("    [W5.9] after the demotion: layers object {}, {} commit(s), peak {} B, last refusal {}\n",
                                 idle.layersObject ? "kept" : "freed",
                                 idle.commits,
                                 idle.peakBytes,
                                 static_cast<int>(idle.lastRefusal));
        if (idle.layersObject)
            found += "the layers object outlives its last layer after its removal is committed";
        // What tests read after the fact stays readable (Describe keeps the freed object's figures for this host).
        if (idle.commits <= promoted.commits || idle.peakBytes != promoted.peakBytes)
            found += std::format("{}Describe lost the figures of the freed layers object ({} commits, peak {} B; {} and {} B before)",
                                 found.empty() ? "" : "; ",
                                 idle.commits,
                                 idle.peakBytes,
                                 promoted.commits,
                                 promoted.peakBytes);
        // A frame of the host without layers commits nothing of them and makes no layers object.
        scene.label->SetText(L"Layer text 4567 gq");
        PumpFrames(*window);
        if (Layers(host).layersObject || Layers(host).commits != idle.commits)
            found += std::format("{}a frame without layers made a layers object or committed", found.empty() ? "" : "; ");
        // A new promotion makes the object again and shows the card from its layer.
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's second promotion is asked");
        PumpFrames(*window);
        const auto again = Layers(host);
        if (! again.layersObject || again.layers.size() != 1u || ! again.layers.front().promoted || again.commits <= idle.commits)
            found += std::format("{}the second promotion did not complete", found.empty() ? "" : "; ");
        if (! ComposedWithinK1(*window, "the composed read renders after the second promotion"))
            found += std::format("{}after the second promotion the composed read is beyond K1 of the main surface alone", found.empty() ? "" : "; ");
        window.reset();
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        Require(found.empty(), std::format("the idle layers object: {}", found).c_str());
    });
}

void TestCompositionLayerCountsEverySurfaceAliveOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto disarm      = wil::scope_exit([]() noexcept
        {
            DxUi::Detail::DebugSetLayerRecordsForTest(false);
            DxUi::Detail::DebugFailNextLayerCommitForTest(S_OK);
        });
        auto window            = CompositionWindow();
        DxUi::WindowHost& host = window->Host();
        const Scene scene      = BuildScene(host);
        Place(*window, 96u);
        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
        PumpFrames(*window);
        const auto promoted = Layers(host);
        Require(promoted.layers.size() == 1u && promoted.layers.front().promoted, "the card is promoted");
        const uint64_t first = promoted.layers.front().bytes;
        std::string found;
        // (a) The card grows: its repaint makes a new surface, and the surface shown until then stays the visual's content (alive)
        // until the commit that shows the new one.
        scene.card->SetBounds(D2D1::RectF(kCardDip.left, kCardDip.top, kCardDip.right + 24.0f, kCardDip.bottom + 16.0f));
        PumpFrames(*window);
        const auto grown = Layers(host);
        Require(grown.layers.size() == 1u && grown.layers.front().bytes != first, "the grown card's layer has a new surface");
        const uint64_t second = grown.layers.front().bytes;
        std::cerr << std::format(
            "    [W5.9] the repaint at a new size: surfaces of {} B then {} B; held {} B, peak {} B\n", first, second, grown.bytes, grown.peakBytes);
        if (grown.bytes != second)
            found += std::format("after the repaint the layers hold {} B, not the shown surface's {} B", grown.bytes, second);
        if (grown.peakBytes < first + second)
            found += std::format(
                "{}the peak {} B misses the two surfaces alive at the repaint ({} B + {} B)", found.empty() ? "" : "; ", grown.peakBytes, first, second);
        // (b) The demotion: the visual's removal waits for a commit, its surface alive until then (here the commit fails once).
        Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card's layer is demoted");
        Step(*window); // the main surface paints the card whole again
        Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().demoting, "the layer is demoting after the demotion's first frame");
        DxUi::Detail::DebugFailNextLayerCommitForTest(E_FAIL);
        Step(*window); // the visual's removal, its commit failing
        const auto removing = Layers(host);
        Require(removing.layers.empty(), "the layer is removed in the demotion's second frame");
        std::cerr << std::format("    [W5.9] the removal not yet committed: held {} B ({} failed commit(s))\n", removing.bytes, removing.failedCommits);
        if (removing.bytes != second)
            found += std::format("{}while the removal waits for a commit the layers hold {} B, not the removed visual's {} B",
                                 found.empty() ? "" : "; ",
                                 removing.bytes,
                                 second);
        DxUi::Detail::DebugFailNextLayerCommitForTest(S_OK);
        PumpFrames(*window); // the retried commit
        if (Layers(host).bytes != 0u)
            found += std::format("{}after the removal's commit the layers hold {} B", found.empty() ? "" : "; ", Layers(host).bytes);
        window.reset();
        Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        Require(found.empty(), std::format("the layers' bytes miss surfaces alive: {}", found).c_str());
    });
}

namespace
{
// Round 2e: what the first layer's visual shows (its record) against `owner`'s subtree painted now on another target as the layer
// paint draws it (under the world the main surface last painted a card with, the update at its place in the surface): within 1
// level per channel. Empty when no layer holds a record or it holds; what differs otherwise.
[[nodiscard]] std::string LayerShowsTheSubtreeNow(AttachedHostWindow& window, const DxUi::Control& owner, const std::string& what)
{
    const auto layers = Layers(window.Host());
    if (layers.layers.empty() || layers.layers.front().record.widthPx == 0u)
        return {};
    const auto& layer     = layers.layers.front();
    const float scale     = window.Host().GetDpi() / 96.0f;
    const POINT offset    = layer.surfaceOffsetPx;
    const SIZE size       = {offset.x + static_cast<LONG>(layer.record.widthPx), offset.y + static_cast<LONG>(layer.record.heightPx)};
    const auto world      = t_cardWorld * D2D1::Matrix3x2F::Translation(static_cast<float>(offset.x - layer.originPx.x) / scale,
                                                                        static_cast<float>(offset.y - layer.originPx.y) / scale);
    const auto paintsLeft = t_cardPaints; // the paint on another target is logged too
    WindowHostBitmapCapture fresh;
    Require(DxUi::Detail::DebugPaintOnAnotherTargetForTest(window.Host(), owner, size, world, fresh), "the subtree paints on another target");
    t_cardPaints     = paintsLeft;
    size_t differing = 0u;
    uint32_t largest = 0u;
    for (UINT y = 0u; y < layer.record.heightPx; ++y)
        for (UINT x = 0u; x < layer.record.widthPx; ++x)
        {
            const uint8_t* shown = layer.record.bgraPixels.data() + ((static_cast<size_t>(y) * layer.record.widthPx) + x) * 4u;
            const uint8_t* now =
                fresh.bgraPixels.data() + ((static_cast<size_t>(y + static_cast<UINT>(offset.y)) * fresh.widthPx) + x + static_cast<UINT>(offset.x)) * 4u;
            uint32_t pixel = 0u;
            for (size_t channel = 0u; channel < 4u; ++channel)
                pixel = (std::max)(pixel, static_cast<uint32_t>(std::abs(int{shown[channel]} - int{now[channel]})));
            largest = (std::max)(largest, pixel);
            if (pixel > 1u)
                ++differing;
        }
    if (differing == 0u)
        return {};
    return std::format("{}: the layer shows {} pixels more than 1 level from the subtree painted now, largest {} levels (layer {})",
                       what,
                       differing,
                       largest,
                       layer.promoted ? "promoted" : (layer.demoting ? "demoting" : "promoting"));
}

// The composed read against the main surface alone, by the first layer's alpha (every pixel at alpha 0 without a layer).
[[nodiscard]] OracleCounts ComposedCounts(AttachedHostWindow& window)
{
    WindowHostBitmapCapture composed;
    Require(DxUi::Detail::DebugCaptureComposedForTest(window.Host(), composed), "the composed read renders");
    const auto layers = Layers(window.Host());
    DxUi::Detail::DebugSetLayersEnabledForTest(false);
    const auto layersOn                     = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
    const WindowHostBitmapCapture reference = Capture(window, "the frame with layers off renders");
    return CompareByLayerAlpha(composed, reference, layers.layers.empty() ? DxUi::Detail::CompositionLayerForTest{} : layers.layers.front());
}

// Round 2e: a patch of popup material inside a card, painted once shown: the Solid material (a popup material surface) or one
// that blurs what is behind it (a backdrop pane as well).
class MaterialPatch final : public DxUi::Control
{
public:
    MaterialPatch(const DxUi::PopupMaterialStyle& material, const DxUi::PopupMaterialStyle& solid) noexcept : _material(material), _solid(solid)
    {
        DeclarePaintOverhang();
    }
    [[nodiscard]] DxUi::PaintOverhang GetPaintOverhang(const DxUi::ControlHost&) const noexcept override
    {
        return DxUi::PaintOverhang{48.0f, 48.0f, 48.0f, 48.0f}; // the surface's shadow
    }
    void Show(bool backdrop) noexcept
    {
        _shown    = true;
        _backdrop = backdrop;
        RequestInvalidate();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        if (_shown)
            DxUi::PaintPopupMaterialSurface(host,
                                            _cache,
                                            nullptr,
                                            GetBounds(),
                                            DxUi::kPopupRoundSmallCornerRadiusDip,
                                            _backdrop ? _material : _solid,
                                            DxUi::PopupShadowTarget::OverContent,
                                            _backdrop,
                                            &_solid);
    }

private:
    DxUi::PopupMaterialStyle _material;
    DxUi::PopupMaterialStyle _solid;
    mutable DxUi::PopupSurfaceCache _cache;
    bool _shown    = false;
    bool _backdrop = false;
};
} // namespace

void TestCompositionLayerDemotionShowsNoStalePictureOnWarp()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    RunOnFixtureThread([]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
        const auto recordsOff                   = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayerRecordsForTest(false); });
        DxUi::ThemePalette acrylic              = DxUi::MakeDefaultThemePalette(false);
        acrylic.reducedMotion                   = true;
        acrylic.overlayMaterial                 = DxUi::OverlayMaterial::Acrylic;
        DxUi::ThemePalette solid                = acrylic;
        solid.overlayMaterial                   = DxUi::OverlayMaterial::Solid;
        const DxUi::PopupMaterialStyle material = DxUi::ResolveMenuPopupMaterialForTest(acrylic);
        const DxUi::PopupMaterialStyle opaque   = DxUi::ResolveMenuPopupMaterialForTest(solid);
        enum class Cause : uint8_t
        {
            Scale,
            ContentAndDemote,
            PopupMaterial,
            BackdropPane,
        };
        struct Case final
        {
            const char* name;
            Cause cause;
            UINT dpi;
        };
        const Case cases[] = {{"an ancestor's scale starts at 96 DPI", Cause::Scale, 96u},
                              {"an ancestor's scale starts at 144 DPI", Cause::Scale, 144u},
                              {"the content changes in the frame a demotion is asked", Cause::ContentAndDemote, 96u},
                              {"a popup material appears", Cause::PopupMaterial, 96u},
                              {"a backdrop pane appears", Cause::BackdropPane, 96u}};
        std::string failures;
        for (const Case& entry : cases)
        {
            auto window            = CompositionWindow();
            DxUi::WindowHost& host = window->Host();
            host.SetTheme(acrylic);
            auto root     = std::make_unique<DxUi::Panel>();
            auto* stripes = root->AddChild<Stripes>();
            Require(stripes != nullptr, "the stripes are added");
            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* holder = root->AddChild<DxUi::Panel>();
            Require(holder != nullptr, "the ancestor is added");
            holder->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            auto* popup = holder->AddChild<DxUi::PopupLayer>();
            Require(popup != nullptr, "the popup layer is added");
            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kViewWidthDip, kViewHeightDip));
            Card* card = popup->AddChild<Card>(false);
            Require(card != nullptr, "the card is added");
            card->SetBounds(kCardDip);
            auto* patch = card->AddChild<MaterialPatch>(material, opaque);
            Require(patch != nullptr, "the material patch is added");
            patch->SetBounds(D2D1::RectF(80.0f, 60.0f, 160.0f, 100.0f));
            host.SetRoot(std::move(root));
            Place(*window, entry.dpi);
            Require(DxUi::Detail::DebugPromoteForTest(host, *card), "the card's promotion is asked");
            PumpFrames(*window);
            Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card is promoted before the change");
            std::string found = LayerShowsTheSubtreeNow(*window, *card, "at rest before the change");
            // A material the layer cannot hold (its Solid fill there) is never published: the visual keeps the picture it showed
            // before the change until it goes, and the main surface shows the material.
            const bool materialCase                   = entry.cause == Cause::PopupMaterial || entry.cause == Cause::BackdropPane;
            const WindowHostBitmapCapture shownBefore = Layers(host).layers.front().record;
            int framesPublishingTheRefusedPaint       = 0;
            switch (entry.cause)
            {
                case Cause::Scale: holder->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.025f, 1.025f)); break;
                case Cause::ContentAndDemote:
                    card->alternate = true;
                    card->Repaint();
                    Require(DxUi::Detail::DebugDemoteForTest(host, *card), "the card's demotion is asked");
                    break;
                case Cause::PopupMaterial: patch->Show(false); break;
                case Cause::BackdropPane: patch->Show(true); break;
            }
            // Every composed frame from the change until the visual is gone: the layer shows the subtree as it is now (twice with
            // the same content), and nothing outside the layer differs from the main surface alone.
            size_t largestOpaque = 0u;
            uint32_t largest     = 0u;
            int frames           = 0;
            for (; frames < 16 && (! Layers(host).layers.empty() || GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE); ++frames)
            {
                Step(*window);
                const std::string what  = std::format("{} frame {}", entry.name, frames);
                const auto layers       = Layers(host);
                const std::string stale = materialCase ? std::string{} : LayerShowsTheSubtreeNow(*window, *card, what);
                if (materialCase && ! layers.layers.empty() && DifferingPixels(layers.layers.front().record, shownBefore) != 0u)
                    ++framesPublishingTheRefusedPaint;
                const OracleCounts diff = ComposedCounts(*window);
                largestOpaque           = (std::max)(largestOpaque, diff.alphaOpaque);
                largest                 = (std::max)(largest, diff.largest);
                std::cerr << std::format("    [W5.9] {}: {}; against the main surface alone {} opaque layer pixels, {} outside, {} partial, "
                                         "largest {} levels{}\n",
                                         what,
                                         layers.layers.empty() ? std::string("no layer")
                                                               : std::format("layer {} ({} paints)",
                                                                             layers.layers.front().promoted   ? "promoted"
                                                                             : layers.layers.front().demoting ? "demoting"
                                                                                                              : "promoting",
                                                                             layers.layers.front().paints),
                                         diff.alphaOpaque,
                                         diff.alphaZero,
                                         diff.alphaPartial,
                                         diff.largest,
                                         stale.empty() ? "" : ", STALE");
                if (! stale.empty())
                    found += std::format("{}{}", found.empty() ? "" : "; ", stale);
                if (diff.alphaZero != 0u)
                    found +=
                        std::format("{}{}: {} pixels outside the layer differ from the main surface alone", found.empty() ? "" : "; ", what, diff.alphaZero);
            }
            std::cerr << std::format("    [W5.9] {}: {} frames to the visual's removal, at most {} opaque layer pixels and {} levels off the main "
                                     "surface alone\n",
                                     entry.name,
                                     frames,
                                     largestOpaque,
                                     largest);
            if (framesPublishingTheRefusedPaint != 0)
                found += std::format("{}{} frame(s) publish the refused material paint on the layer (its Solid fill above the material)",
                                     found.empty() ? "" : "; ",
                                     framesPublishingTheRefusedPaint);
            if (! Layers(host).layers.empty())
                found += std::format("{}the layer never left", found.empty() ? "" : "; ");
            else if (! ComposedWithinK1(*window, "the composed read renders"))
                found += std::format("{}at rest the composed read differs from the main surface alone", found.empty() ? "" : "; ");
            if (! found.empty())
                failures += std::format("{}{}: {}", failures.empty() ? "" : "; ", entry.name, found);
            window.reset();
            Require(DxUi::Detail::DebugLiveCompositionLayersForTest() == 0u, "no layer lives once the window closes");
        }
        Require(failures.empty(), std::format("a demotion shows a stale picture: {}", failures).c_str());
    });
}

namespace
{
// Round 2e, point 2 (measurement): whether what the compositor holds for the window now shows the card at its corner pixel (not a
// stripe): 1 shown, 0 nowhere, -1 no read. PrintWindow with PW_RENDERFULLCONTENT renders the window's visual tree as the
// compositor holds it; `flush` waits for one compositor frame first (DwmFlush), otherwise it reads at once, so that a present the
// compositor took before a commit it has not taken yet can be seen. A pending update region is kept (the capture's WM_PAINT is
// absorbed, then the region is invalidated again).
[[nodiscard]] int ScreenShowsCard(HWND hwnd, bool flush)
{
    using DxUi::TestSupport::PresentedWindowCaptureDetail::ScopedPaintAbsorber;
    RECT client{};
    if (GetClientRect(hwnd, &client) == FALSE || client.right <= 0 || client.bottom <= 0)
        return -1;
    const wil::unique_hrgn pending(CreateRectRgn(0, 0, 0, 0));
    const bool hadUpdate = pending && GetUpdateRgn(hwnd, pending.get(), FALSE) > NULLREGION;
    if (flush)
        static_cast<void>(DwmFlush());
    BITMAPINFO info{};
    info.bmiHeader.biSize        = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth       = client.right;
    info.bmiHeader.biHeight      = -client.bottom;
    info.bmiHeader.biPlanes      = 1;
    info.bmiHeader.biBitCount    = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits                   = nullptr;
    const wil::unique_hdc memoryDc(CreateCompatibleDC(nullptr));
    const wil::unique_hbitmap bitmap(memoryDc ? CreateDIBSection(memoryDc.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0u) : nullptr);
    if (! bitmap || ! bits)
        return -1;
    const auto selected = wil::SelectObject(memoryDc.get(), bitmap.get());
    BOOL printed        = FALSE;
    {
        const ScopedPaintAbsorber absorber(hwnd, CLR_INVALID);
        printed = absorber.Installed() ? PrintWindow(hwnd, memoryDc.get(), PW_CLIENTONLY | PW_RENDERFULLCONTENT) : FALSE;
    }
    if (hadUpdate)
        static_cast<void>(InvalidateRgn(hwnd, pending.get(), FALSE));
    if (printed == FALSE || GdiFlush() == FALSE)
        return -1;
    const auto x         = static_cast<size_t>(std::lround(kCardDip.left + 12.0f));
    const auto y         = static_cast<size_t>(std::lround(kCardDip.top + 12.0f));
    const uint8_t* pixel = static_cast<const uint8_t*>(bits) + ((y * static_cast<size_t>(client.right)) + x) * 4u;
    const uint32_t rgb   = (uint32_t{pixel[2]} << 16u) | (uint32_t{pixel[1]} << 8u) | uint32_t{pixel[0]};
    return rgb != kStripeA && rgb != kStripeB ? 1 : 0;
}

[[nodiscard]] std::string Percentiles(std::vector<double> samples)
{
    if (samples.empty())
        return "no samples";
    std::sort(samples.begin(), samples.end());
    return std::format("median {:.1f}, p95 {:.1f}, largest {:.1f}", samples[samples.size() / 2u], samples[(samples.size() * 95u) / 100u], samples.back());
}
} // namespace

void TestCompositionLayerPromotionConfirmationIsMeasured()
{
    // Measurement only, outside the regular suite run: set DXUI_W59_LAYER_MEASUREMENTS=1 (DXUI_W59_CONFIRM_SAMPLES: promotions per
    // rule and adapter, 1000 by default).
    std::array<wchar_t, 16> value{};
    if (GetEnvironmentVariableW(L"DXUI_W59_LAYER_MEASUREMENTS", value.data(), static_cast<DWORD>(value.size())) == 0u || value[0] != L'1')
    {
        std::cout << "    [EVIDENCE ONLY] W5.9 promotion confirmation not measured: set DXUI_W59_LAYER_MEASUREMENTS=1 to measure\n";
        return;
    }
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    size_t samples = 1000u;
    value          = {};
    if (GetEnvironmentVariableW(L"DXUI_W59_CONFIRM_SAMPLES", value.data(), static_cast<DWORD>(value.size())) != 0u)
        samples = static_cast<size_t>((std::max)(1L, std::wcstol(value.data(), nullptr, 10)));
    using DxUi::Detail::PromotionConfirmForTest;
    for (const bool warp : {true, false})
    {
        RunOnFixtureThread([&]
        {
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
            const auto restore     = wil::scope_exit([]() noexcept
            {
                DxUi::Detail::DebugSetPromotionConfirmForTest(PromotionConfirmForTest::NextFrame); // the default (round 2f)
                DxUi::Detail::DebugSetDemotionInPresentFrameForTest(false);
            });
            auto window            = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::CompositionSwapChain, warp);
            DxUi::WindowHost& host = window->Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = true;
            host.SetTheme(theme);
            const Scene scene = BuildScene(host);
            Place(*window, 96u);
            bool hardware = false;
            static_cast<void>(DefaultAdapterLocal(hardware));
            const char* adapter = warp ? "WARP" : (hardware ? "hardware" : "default adapter (not hardware)");
            // One read at once and one after a compositor frame, after every frame: the frames whose screen shows the card nowhere.
            const auto stepAndRead = [&](size_t& nowhere, size_t& reads)
            {
                Step(*window);
                for (const bool flush : {false, true})
                {
                    const int shows = ScreenShowsCard(window->Hwnd(), flush);
                    if (shows >= 0)
                        ++reads;
                    if (shows == 0)
                        ++nowhere;
                }
            };
            const auto demote = [&](size_t& nowhere, size_t& reads)
            {
                Require(DxUi::Detail::DebugDemoteForTest(host, *scene.card), "the card's demotion is asked");
                for (int frame = 0; frame < 32 && ! Layers(host).layers.empty(); ++frame)
                    stepAndRead(nowhere, reads);
                Require(Layers(host).layers.empty(), "the demotion completes");
            };
            for (const PromotionConfirmForTest confirm : {PromotionConfirmForTest::Wait,
                                                          PromotionConfirmForTest::NextFrame,
                                                          PromotionConfirmForTest::ComposedFrames1,
                                                          PromotionConfirmForTest::ComposedFrames2})
            {
                DxUi::Detail::DebugSetPromotionConfirmForTest(confirm);
                size_t nowhere = 0u;
                size_t reads   = 0u;
                size_t never   = 0u;
                size_t ignored = 0u;
                std::vector<double> waits;
                std::vector<double> uiTimes;
                std::vector<double> frames;
                for (size_t sample = 0u; sample < samples; ++sample)
                {
                    if (! Layers(host).layers.empty())
                        demote(ignored, ignored);
                    Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
                    int frame = 0;
                    for (; frame < 32; ++frame)
                    {
                        stepAndRead(nowhere, reads);
                        const auto layers = Layers(host);
                        if (layers.layers.size() == 1u && layers.layers.front().promoted && layers.layers.front().promotionMicroseconds > 0.0)
                        {
                            waits.push_back(layers.layers.front().promotionWaitMicroseconds);
                            uiTimes.push_back(layers.layers.front().promotionMicroseconds);
                            frames.push_back(static_cast<double>(layers.layers.front().promotionFrames));
                            break;
                        }
                        if (GetUpdateRect(window->Hwnd(), nullptr, FALSE) == FALSE && ! host.DebugGetFramePacerStateForTest().deferred)
                            scene.card->Repaint(); // a promotion left unconfirmed asks no more frames: keep the frames coming
                    }
                    if (frame == 32)
                        ++never;
                }
                const char* rule          = confirm == PromotionConfirmForTest::Wait              ? "Wait"
                                            : confirm == PromotionConfirmForTest::NextFrame       ? "NextFrame"
                                            : confirm == PromotionConfirmForTest::ComposedFrames1 ? "ComposedFrames1"
                                                                                                  : "ComposedFrames2";
                const std::string blocked = Percentiles(waits);
                const std::string uiTime  = Percentiles(uiTimes);
                const std::string taken   = Percentiles(frames);
                std::cerr << std::format("    [W5.9] confirm {} {}: {} promotions, {} reads, {} showed the card nowhere, {} never completed; UI thread "
                                         "blocked us {}; promotion UI time us {}; presented frames to the take-out {}\n",
                                         adapter,
                                         rule,
                                         samples,
                                         reads,
                                         nowhere,
                                         never,
                                         blocked,
                                         uiTime,
                                         taken);
            }
            // The demotion with its visual taken out in the commit that follows the present putting the subtree back (no later frame).
            DxUi::Detail::DebugSetPromotionConfirmForTest(PromotionConfirmForTest::NextFrame); // the default (round 2f)
            for (const bool inPresentFrame : {false, true})
            {
                DxUi::Detail::DebugSetDemotionInPresentFrameForTest(inPresentFrame);
                size_t nowhere = 0u;
                size_t reads   = 0u;
                size_t ignored = 0u;
                for (size_t sample = 0u; sample < samples; ++sample)
                {
                    if (Layers(host).layers.empty())
                    {
                        Require(DxUi::Detail::DebugPromoteForTest(host, *scene.card), "the card's promotion is asked");
                        PumpFrames(*window);
                        Require(Layers(host).layers.size() == 1u && Layers(host).layers.front().promoted, "the card is promoted");
                    }
                    static_cast<void>(ignored);
                    demote(nowhere, reads);
                }
                std::cerr << std::format("    [W5.9] demotion {} {}: {} demotions, {} reads, {} showed the card nowhere\n",
                                         adapter,
                                         inPresentFrame ? "visual out in the present's frame" : "visual out a presented frame later (today)",
                                         samples,
                                         reads,
                                         nowhere);
            }
            window.reset();
        });
    }
}

namespace
{
// Round 2f, point 2: where a view pixel lies against a popup material surface (`surfacePx`, view pixels): in `fieldPx` (a ComboBox's
// own box, no popup material), outside the surface (its shadow), within 8 DIPs of two of its edges (a rounded corner), within 2
// pixels of one edge (the rim), or inside (the body).
constexpr std::array<const char*, 5> kMaterialZones = {"shadow", "corners", "rim", "body", "field"};

[[nodiscard]] size_t MaterialZone(UINT x, UINT y, const D2D1_RECT_F& surfacePx, const D2D1_RECT_F& fieldPx, float scale) noexcept
{
    const float cx = static_cast<float>(x) + 0.5f;
    const float cy = static_cast<float>(y) + 0.5f;
    if (cx >= fieldPx.left && cx < fieldPx.right && cy >= fieldPx.top && cy < fieldPx.bottom)
        return 4u;
    if (cx < surfacePx.left || cx >= surfacePx.right || cy < surfacePx.top || cy >= surfacePx.bottom)
        return 0u;
    const float dx = (std::min)(cx - surfacePx.left, surfacePx.right - cx);
    const float dy = (std::min)(cy - surfacePx.top, surfacePx.bottom - cy);
    if (dx < 8.0f * scale && dy < 8.0f * scale)
        return 1u;
    return dx < 2.0f || dy < 2.0f ? 2u : 3u;
}

// The composed read against the main surface painted alone, by the layer's alpha: the partly covered pixels and how many of them
// differ by exactly 1, exactly 2, or 3 levels or more (the largest channel), the opaque and transparent ones that differ at all,
// each kind of difference by zone, and the bounding box of the differences of 2 levels or more (pixels from the surface's corner).
struct MaterialDifferences final
{
    size_t partial     = 0u;
    size_t by1         = 0u;
    size_t by2         = 0u;
    size_t by3         = 0u;
    size_t opaque      = 0u;
    size_t transparent = 0u;
    uint32_t largest   = 0u;
    std::array<size_t, 5> zones1{};
    std::array<size_t, 5> zones2{}; // 2 levels or more
    bool any2 = false;
    RECT box2{};
};

[[nodiscard]] MaterialDifferences CompareMaterial(const WindowHostBitmapCapture& composed,
                                                  const WindowHostBitmapCapture& reference,
                                                  const DxUi::Detail::CompositionLayerForTest& layer,
                                                  const D2D1_RECT_F& surfacePx,
                                                  const D2D1_RECT_F& fieldPx,
                                                  float scale)
{
    Require(composed.widthPx == reference.widthPx && composed.heightPx == reference.heightPx, "the composed read and the reference have one size");
    MaterialDifferences counts;
    for (UINT y = 0u; y < composed.heightPx; ++y)
        for (UINT x = 0u; x < composed.widthPx; ++x)
        {
            uint32_t alpha    = 0u;
            const LONG layerX = static_cast<LONG>(x) - layer.originPx.x;
            const LONG layerY = static_cast<LONG>(y) - layer.originPx.y;
            if (layerX >= 0 && layerY >= 0 && layerX < static_cast<LONG>(layer.record.widthPx) && layerY < static_cast<LONG>(layer.record.heightPx))
                alpha = layer.record.bgraPixels[((static_cast<size_t>(layerY) * layer.record.widthPx) + static_cast<size_t>(layerX)) * 4u + 3u];
            const bool partial = alpha != 0u && alpha != 255u;
            if (partial)
                ++counts.partial;
            const size_t index = ((static_cast<size_t>(y) * composed.widthPx) + x) * 4u;
            uint32_t largest   = 0u;
            for (size_t channel = 0u; channel < 4u; ++channel)
                largest = (std::max)(largest,
                                     static_cast<uint32_t>(std::abs(int{composed.bgraPixels[index + channel]} - int{reference.bgraPixels[index + channel]})));
            if (largest == 0u)
                continue;
            counts.largest = (std::max)(counts.largest, largest);
            if (! partial)
            {
                ++(alpha == 0u ? counts.transparent : counts.opaque);
                continue;
            }
            const size_t zone = MaterialZone(x, y, surfacePx, fieldPx, scale);
            if (largest == 1u)
            {
                ++counts.by1;
                ++counts.zones1[zone];
                continue;
            }
            ++(largest == 2u ? counts.by2 : counts.by3);
            ++counts.zones2[zone];
            const LONG relX = static_cast<LONG>(x) - static_cast<LONG>(std::floor(surfacePx.left));
            const LONG relY = static_cast<LONG>(y) - static_cast<LONG>(std::floor(surfacePx.top));
            if (! counts.any2)
                counts.box2 = RECT{relX, relY, relX + 1, relY + 1};
            counts.any2        = true;
            counts.box2.left   = (std::min)(counts.box2.left, relX);
            counts.box2.top    = (std::min)(counts.box2.top, relY);
            counts.box2.right  = (std::max)(counts.box2.right, relX + 1);
            counts.box2.bottom = (std::max)(counts.box2.bottom, relY + 1);
        }
    return counts;
}

[[nodiscard]] std::string ZoneCounts(const std::array<size_t, 5>& zones)
{
    std::string text;
    for (size_t zone = 0u; zone < zones.size(); ++zone)
        if (zones[zone] != 0u)
            text += std::format("{}{} {}", text.empty() ? "" : ", ", kMaterialZones[zone], zones[zone]);
    return text.empty() ? "none" : text;
}
} // namespace

void TestCompositionLayerPopupMaterialOnALayerIsMeasured()
{
    // Measurement only, outside the regular suite run: set DXUI_W59_LAYER_MEASUREMENTS=1. Nothing about the numbers is judged.
    std::array<wchar_t, 16> value{};
    if (GetEnvironmentVariableW(L"DXUI_W59_LAYER_MEASUREMENTS", value.data(), static_cast<DWORD>(value.size())) == 0u || value[0] != L'1')
    {
        std::cout << "    [EVIDENCE ONLY] W5.9 popup material on a layer not measured: set DXUI_W59_LAYER_MEASUREMENTS=1 to measure\n";
        return;
    }
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("a composition window needs an interactive desktop compositor");
        return;
    }
    constexpr D2D1_SIZE_F kView = {480.0f, 320.0f};
    for (const bool warp : {true, false})
    {
        RunOnFixtureThread([&]
        {
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            Require(awareness.Applied(), "the layer window is per-monitor DPI aware");
            const auto restore = wil::scope_exit([]() noexcept
            {
                DxUi::Detail::DebugSetLayerRecordsForTest(false);
                DxUi::Detail::DebugSetPopupMaterialOnLayerForTest(false);
            });
            DxUi::Detail::DebugSetPopupMaterialOnLayerForTest(true);
            bool hardware = false;
            static_cast<void>(DefaultAdapterLocal(hardware));
            const char* adapter = warp ? "WARP" : (hardware ? "hardware" : "default adapter (not hardware)");
            for (const bool combo : {false, true})
                for (const UINT dpi : {96u, 120u, 144u, 168u})
                    for (const bool dark : {false, true})
                        for (const float shift : {0.0f, 0.5f})
                        {
                            auto window            = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::CompositionSwapChain, warp);
                            DxUi::WindowHost& host = window->Host();
                            DxUi::Detail::DebugSetLayerRecordsForTest(true);
                            DxUi::ThemePalette pal = DxUi::MakeDefaultThemePalette(dark);
                            pal.reducedMotion      = true;
                            pal.overlayMaterial    = DxUi::OverlayMaterial::Solid;
                            host.SetTheme(pal);
                            auto root     = std::make_unique<DxUi::Panel>();
                            auto* stripes = root->AddChild<Stripes>();
                            Require(stripes != nullptr, "the stripes are added");
                            stripes->SetBounds(D2D1::RectF(0.0f, 0.0f, kView.width, kView.height));
                            auto* popup = root->AddChild<DxUi::PopupLayer>();
                            Require(popup != nullptr, "the popup layer is added");
                            popup->SetBounds(D2D1::RectF(0.0f, 0.0f, kView.width, kView.height));
                            DxUi::Control* owner   = nullptr;
                            DxUi::ComboBox* list   = nullptr;
                            D2D1_RECT_F surfaceDip = D2D1::RectF(100.0f + shift, 80.0f + shift, 240.0f + shift, 170.0f + shift);
                            D2D1_RECT_F fieldDip   = D2D1::RectF();
                            if (combo)
                            {
                                list = popup->AddChild<DxUi::ComboBox>();
                                Require(list != nullptr, "the combo box is added");
                                fieldDip = D2D1::RectF(100.0f + shift, 40.0f + shift, 260.0f + shift, 72.0f + shift);
                                list->SetBounds(fieldDip);
                                list->SetItems({{L"a", L"Alpha 0123"}, {L"b", L"Bravo gq"}, {L"c", L"Charlie"}, {L"d", L"Delta"}, {L"e", L"Echo"}});
                                owner = list;
                            }
                            else
                            {
                                // The menu popup's material (Solid), its shadow over content, as an in-window popup paints it.
                                const DxUi::PopupMaterialStyle solid = DxUi::ResolveMenuPopupMaterialForTest(pal);
                                auto* card                           = popup->AddChild<BackdropCard>(solid, solid);
                                Require(card != nullptr, "the card is added");
                                card->SetBounds(surfaceDip);
                                card->SetBackdrop(false);
                                auto* label = card->AddChild<DxUi::Label>(L"Layer text 0123 gq");
                                Require(label != nullptr, "the card's label is added");
                                label->SetBounds(
                                    D2D1::RectF(surfaceDip.left + 12.0f, surfaceDip.top + 30.0f, surfaceDip.right - 12.0f, surfaceDip.top + 54.0f));
                                owner = card;
                            }
                            host.SetRoot(std::move(root));
                            Place(*window, dpi, kView);
                            if (list != nullptr)
                            {
                                static_cast<void>(list->OnKeyDown(host, VK_F4, 0));
                                Require(list->DebugIsPopupOpen(), "the combo box's list opens");
                                PumpFrames(*window);
                                surfaceDip = list->DebugGetPopupBounds();
                            }
                            const float scale      = static_cast<float>(dpi) / 96.0f;
                            const std::string name = std::format(
                                "{} {} {} DPI {} at +{:.1f} DIP", combo ? "ComboBox list" : "menu material card", adapter, dpi, dark ? "dark" : "light", shift);
                            Require(DxUi::Detail::DebugPromoteForTest(host, *owner), "the promotion is asked");
                            PumpFrames(*window);
                            const auto layers = Layers(host);
                            if (layers.layers.size() != 1u || ! layers.layers.front().promoted || layers.layers.front().record.widthPx == 0u)
                            {
                                std::cerr << std::format("    [W5.9] popup material {}: NOT HELD by a layer (layers {}, last refusal {})\n",
                                                         name,
                                                         layers.layers.size(),
                                                         static_cast<int>(layers.lastRefusal));
                                window.reset();
                                continue;
                            }
                            WindowHostBitmapCapture composed;
                            Require(DxUi::Detail::DebugCaptureComposedForTest(host, composed), "the composed read renders");
                            const auto held = Layers(host);
                            DxUi::Detail::DebugSetLayersEnabledForTest(false);
                            WindowHostBitmapCapture reference;
                            {
                                const auto layersOn = wil::scope_exit([]() noexcept { DxUi::Detail::DebugSetLayersEnabledForTest(true); });
                                reference           = Capture(*window, "the main surface alone renders");
                            }
                            const D2D1_RECT_F surfacePx =
                                D2D1::RectF(surfaceDip.left * scale, surfaceDip.top * scale, surfaceDip.right * scale, surfaceDip.bottom * scale);
                            const D2D1_RECT_F fieldPx =
                                D2D1::RectF(fieldDip.left * scale, fieldDip.top * scale, fieldDip.right * scale, fieldDip.bottom * scale);
                            const MaterialDifferences diff = CompareMaterial(composed, reference, held.layers.front(), surfacePx, fieldPx, scale);
                            std::cerr << std::format(
                                "    [W5.9] popup material {}: partial {}; differ by 1: {}, by 2: {}, by 3+: {}; largest {}; "
                                "opaque differ {}, transparent differ {}; by 1 in {}; by 2+ in {}; box of 2+ {} (surface {:.0f}x{:.0f} px)\n",
                                name,
                                diff.partial,
                                diff.by1,
                                diff.by2,
                                diff.by3,
                                diff.largest,
                                diff.opaque,
                                diff.transparent,
                                ZoneCounts(diff.zones1),
                                ZoneCounts(diff.zones2),
                                diff.any2 ? std::format("[{},{} to {},{}]", diff.box2.left, diff.box2.top, diff.box2.right, diff.box2.bottom) : "none",
                                surfacePx.right - surfacePx.left,
                                surfacePx.bottom - surfacePx.top);
                            window.reset();
                        }
        });
    }
}

#pragma warning(pop)
