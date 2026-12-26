#pragma once
// Plan item W2.4, popup surfaces (Specs/Core/Core_PerformanceAndResources.md, "Popup surfaces"), on the embedded host. Included
// once from Embedded.Tests.Embedded.cpp after the performance fixtures; uses Check and Hr from there. No window, no focus.
//
// References: the code before W2.4, kept callable (Detail::SetPopupSurfacesUncachedForTest: every object made for each paint),
// and, for a blurred popup, a frame drawn from a freshly made retained surface. A Solid popup draws exactly the old pixels; a
// blurred popup keeps its blur as a bitmap (developer's decision of 25 November 2026) and its shadow from a bitmap, so it may
// differ from the old pixels by at most one level (the counts are printed for the receipt), and its whole and region frames
// are identical. Every other comparison is bit for bit (WARP).
// - TestPopupSurfaceMatchesUncached: a probe paints the popup surface with the menu's material, every overlay material, dark
//   and light, 96/144/192 DPI, over busy content (the ComboBox case) and over a cleared surface (a menu popup window).
// - TestPopupSurfaceReleases: every input a retained object was made from, changed, draws what a fresh surface draws; a new
//   capture remakes the blurred bitmap (the rule a menu popup's move or resize follows: RefreshMenuPopupBackdrop captures again).
// - TestComboBoxPopupSurface: a real ComboBox popup, every material and DPI; its registry row counts and drops the surface.
// - TestOpenComboBoxDpiChangeCapturesNothing: an open blurred ComboBox list survives a DPI change and reads no screen (W5.12).
// - TestPopupBackdropFollowsContent (W5.12): content changed behind an open ComboBox list shows through its blur in the same
//   frame: the frame equals the frame of a view that opened the list over the changed content; nothing is captured.
// - The W5.12 tests at the end (TestSurfaceBackdrop...): the blur of the view's own surface under region frames, across two
//   disjoint panes (each copies its own extent), under High Contrast, under a W5.3 transform, its retained scratch and its bound.
// - TestTransientSurfaceBackdropRetained: PaintTransientSurface keeps its clip and blurred capture.
// - TestFx2PopupSurfaceGate: FX2's steady popup frames under Solid and Acrylic.
// - TestPopupBlurRegionFramesEqualWholeFrames: Mica and Acrylic at 100 % and 150 %, a region frame over a blurred popup equals
//   the whole frame, with the paint-region verifier on (its reference paint draws from what was kept).
// - TestPopupShadowBakedInARegionFrameIsWhole (W5.12): the retained shadow first baked in a region frame, under a region
//   rectangle's clip far from the surface, equals a fresh view's; Direct2D does not apply a clip, nor a layer (an opacity, a
//   content rectangle, a geometric mask, a layer object), pushed on one target to drawing into another.
// - TestPopupShadowNotBakedUnderALibraryLayer (W5.12): a blurred list in a render effect's layer or a fading page draws the
//   Solid surface and bakes no shadow.
// - TestSolidShadowRegionFramesEqualWholeFrames (W4.9): a region frame over a Solid popup's shadow passes equals the whole frame:
//   the region grows to the clip-dependent drawing it meets.
// - TestPerPaintBlurRegionEvidence: what the per-paint blur does under a paint region, recorded (the reason for the rule), and
//   what a Solid popup's shadow passes over content do under one.
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.RetainedCaches.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <dwmapi.h>
#include <format>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace PopupSurfaceTests
{
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;

inline constexpr std::array<DxUi::OverlayMaterial, 4u> kMaterials{
    DxUi::OverlayMaterial::Solid, DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::MicaAlt, DxUi::OverlayMaterial::Acrylic};
inline constexpr std::array<UINT, 3u> kDpis{96u, 144u, 192u};
inline constexpr UINT kWidthDip  = 320u;
inline constexpr UINT kHeightDip = 260u;

[[nodiscard]] inline const char* MaterialName(DxUi::OverlayMaterial material) noexcept
{
    switch (material)
    {
        case DxUi::OverlayMaterial::Mica: return "Mica";
        case DxUi::OverlayMaterial::MicaAlt: return "MicaAlt";
        case DxUi::OverlayMaterial::Acrylic: return "Acrylic";
        case DxUi::OverlayMaterial::Solid:
        default: return "Solid";
    }
}

[[nodiscard]] inline DxUi::ThemePalette MakeTheme(DxUi::OverlayMaterial material, bool dark)
{
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(dark);
    theme.reducedMotion      = true;
    theme.overlayMaterial    = material;
    return theme;
}

// While alive, popup surfaces paint as before W2.4.
class UncachedScope final
{
public:
    explicit UncachedScope(bool uncached) noexcept
    {
        DxUi::Detail::SetPopupSurfacesUncachedForTest(uncached);
    }
    ~UncachedScope()
    {
        DxUi::Detail::SetPopupSurfacesUncachedForTest(false);
    }
    UncachedScope(const UncachedScope&)            = delete;
    UncachedScope& operator=(const UncachedScope&) = delete;
    UncachedScope(UncachedScope&&)                 = delete;
    UncachedScope& operator=(UncachedScope&&)      = delete;
};

// Paints the popup surface as a ComboBox list or a menu popup does, over stripes or over the cleared surface, with a synthetic
// capture behind it. A new capture releases the blur made from the old one first, as both owners do.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
class PopupSurfaceProbe final : public DxUi::Control
{
public:
    DxUi::PopupMaterialStyle material{};
    D2D1_RECT_F rect                     = D2D1::RectF(40.0f, 32.0f, 280.0f, 232.0f);
    DxUi::PopupShadowTarget shadowTarget = DxUi::PopupShadowTarget::OverContent;
    uint32_t captureSeed                 = 1u;
    bool clipWithLayer                   = false;
    // W5.12: blur the view's own surface instead of a capture, and optionally draw a second surface (a second pane).
    bool liveBackdrop = false;
    std::optional<D2D1_RECT_F> secondRect;
    // The material drawn when the blur cannot be made (the ComboBox list passes its theme's Solid material); none: the
    // surface's own with an opaque base.
    std::optional<DxUi::PopupMaterialStyle> solidMaterial;
    mutable DxUi::PopupSurfaceCache cache;
    mutable DxUi::PopupSurfaceCache secondCache;

    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        if (shadowTarget == DxUi::PopupShadowTarget::OverContent)
        {
            for (int stripe = 0; stripe < 20; ++stripe)
            {
                const float s = static_cast<float>(stripe);
                const float t = s / 20.0f;
                if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(0.1f + 0.8f * t, 0.9f - 0.7f * t, static_cast<float>(stripe % 3) * 0.4f, 1.0f)))
                    dc->FillRectangle(D2D1::RectF(16.0f * s, 0.0f, 16.0f * s + 16.0f, static_cast<float>(kHeightDip)), brush);
            }
        }
        ID2D1Bitmap1* const source = ! liveBackdrop && material.backdropOpacity > 0.0f && material.backdropBlurDip > 0.0f ? EnsureCapture(host, *dc) : nullptr;
        if (clipWithLayer)
        {
            dc->PushAxisAlignedClip(D2D1::RectF(88.0f, 56.0f, 200.0f, 160.0f), D2D1_ANTIALIAS_MODE_ALIASED);
            dc->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), 0.6f),
                          nullptr);
        }
        const auto restoreClip                      = wil::scope_exit([&]() noexcept
        {
            if (clipWithLayer)
            {
                dc->PopLayer();
                dc->PopAxisAlignedClip();
            }
        });
        const DxUi::PopupMaterialStyle* const solid = solidMaterial ? &*solidMaterial : nullptr;
        DxUi::PaintPopupMaterialSurface(host, cache, source, rect, DxUi::kPopupRoundSmallCornerRadiusDip, material, shadowTarget, liveBackdrop, solid);
        if (secondRect)
            DxUi::PaintPopupMaterialSurface(
                host, secondCache, source, *secondRect, DxUi::kPopupRoundSmallCornerRadiusDip, material, shadowTarget, liveBackdrop, solid);
    }

private:
    [[nodiscard]] ID2D1Bitmap1* EnsureCapture(DxUi::ControlHost& host, ID2D1DeviceContext& dc) const
    {
        wil::com_ptr<ID2D1Device> device;
        dc.GetDevice(device.put());
        const float dpi = host.GetDpi();
        if (_capture && _captureDevice.get() == device.get() && _capturedSeed == captureSeed && _capturedDpi == dpi)
            return _capture.get();
        _capture.reset();
        const UINT widthPx  = static_cast<UINT>(std::lround(host.DipsToPixels(rect.right - rect.left)));
        const UINT heightPx = static_cast<UINT>(std::lround(host.DipsToPixels(rect.bottom - rect.top)));
        std::vector<uint8_t> pixels(static_cast<size_t>(widthPx) * heightPx * 4u);
        for (UINT y = 0u; y < heightPx; ++y)
            for (UINT x = 0u; x < widthPx; ++x)
            {
                const size_t offset  = (static_cast<size_t>(y) * widthPx + x) * 4u;
                const bool alternate = ((x / (12u + captureSeed)) + (y / 9u)) % 2u != 0u;
                pixels[offset]       = static_cast<uint8_t>(alternate ? 0x20u + captureSeed * 40u : 0xD0u);
                pixels[offset + 1u]  = static_cast<uint8_t>(alternate ? 0xB0u : (x * 3u + captureSeed * 17u));
                pixels[offset + 2u]  = static_cast<uint8_t>(alternate ? 0xF0u : (y * 5u));
                pixels[offset + 3u]  = 0xFFu;
            }
        const D2D1_BITMAP_PROPERTIES1 properties =
            D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
        if (FAILED(dc.CreateBitmap(D2D1::SizeU(widthPx, heightPx), pixels.data(), widthPx * 4u, &properties, _capture.put())))
            return nullptr;
        _captureDevice = std::move(device);
        _capturedSeed  = captureSeed;
        _capturedDpi   = dpi;
        return _capture.get();
    }

    mutable wil::com_ptr<ID2D1Bitmap1> _capture;
    mutable wil::com_ptr<ID2D1Device> _captureDevice;
    mutable uint32_t _capturedSeed = 0u;
    mutable float _capturedDpi     = 0.0f;
};
#pragma warning(pop)

struct ProbeView final
{
    explicit ProbeView(ID3D11Device* device)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "popup surface probe graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "popup surface probe view");
        auto root = std::make_unique<DxUi::Panel>();
        probe     = root->AddChild<PopupSurfaceProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidthDip), static_cast<float>(kHeightDip)));
        view.Controls().SetRoot(std::move(root));
    }
    ~ProbeView()
    {
        view.Detach();
    }
    ProbeView(const ProbeView&)            = delete;
    ProbeView& operator=(const ProbeView&) = delete;
    ProbeView(ProbeView&&)                 = delete;
    ProbeView& operator=(ProbeView&&)      = delete;

    // One whole frame at `dpi`, uncached (the oracle) or retained; its pixels, and its work counters in `work`.
    [[nodiscard]] std::vector<uint8_t> Frame(UINT dpi, bool uncached, WorkCounters* work = nullptr, UINT widthDip = kWidthDip)
    {
        view.Controls().Invalidate();
        WorkCounterScope scope;
        {
            const UncachedScope seam(uncached);
            Hr(view.Prepare(static_cast<UINT>(MulDiv(static_cast<int>(widthDip), static_cast<int>(dpi), 96)),
                            static_cast<UINT>(MulDiv(static_cast<int>(kHeightDip), static_cast<int>(dpi), 96)),
                            static_cast<float>(dpi)),
               "popup surface probe frame");
        }
        if (work)
            *work = scope.Delta();
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "popup surface probe surface");
        return std::move(surface.bgraPixels);
    }

    DxUi::EmbeddedHost view;
    PopupSurfaceProbe* probe = nullptr;
};

inline void RequireSame(const std::vector<uint8_t>& expected, const std::vector<uint8_t>& actual, const std::string& context)
{
    size_t differing = 0u;
    if (expected.size() == actual.size())
        for (size_t index = 0u; index < expected.size(); ++index)
            differing += expected[index] != actual[index] ? 1u : 0u;
    if (expected.size() != actual.size() || differing != 0u)
    {
        std::cerr << "  popup surface pixels differ (" << context << "): " << differing << " bytes\n";
        for (size_t index = 0u, shown = 0u; index + 3u < expected.size() && index + 3u < actual.size() && shown < 8u; index += 4u)
            if (std::memcmp(&expected[index], &actual[index], 4u) != 0)
            {
                ++shown;
                std::cerr << std::format("    pixel {}: expected {} {} {} {}, drawn {} {} {} {}\n",
                                         index / 4u,
                                         expected[index],
                                         expected[index + 1u],
                                         expected[index + 2u],
                                         expected[index + 3u],
                                         actual[index],
                                         actual[index + 1u],
                                         actual[index + 2u],
                                         actual[index + 3u]);
            }
    }
    Check(expected.size() == actual.size() && differing == 0u, "the popup surface draws exactly the reference pixels");
}

struct PixelDifference
{
    size_t pixels = 0u;
    int maximum   = 0;
    UINT left     = UINT_MAX;
    UINT top      = UINT_MAX;
    UINT right    = 0u;
    UINT bottom   = 0u;
};
[[nodiscard]] inline PixelDifference Difference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT widthPx)
{
    PixelDifference difference;
    for (size_t index = 0u; index + 3u < a.size() && index + 3u < b.size(); index += 4u)
    {
        int largest = 0;
        for (size_t channel = 0u; channel < 4u; ++channel)
            largest = (std::max)(largest, std::abs(int(a[index + channel]) - int(b[index + channel])));
        if (largest == 0)
            continue;
        ++difference.pixels;
        difference.maximum = (std::max)(difference.maximum, largest);
        const UINT x       = static_cast<UINT>((index / 4u) % widthPx);
        const UINT y       = static_cast<UINT>((index / 4u) / widthPx);
        difference.left    = (std::min)(difference.left, x);
        difference.top     = (std::min)(difference.top, y);
        difference.right   = (std::max)(difference.right, x + 1u);
        difference.bottom  = (std::max)(difference.bottom, y + 1u);
    }
    return difference;
}
[[nodiscard]] inline std::string Describe(const PixelDifference& difference)
{
    if (difference.pixels == 0u)
        return "0 pixels";
    return std::format("{} pixels, up to {} level(s), in x [{},{}) y [{},{})",
                       difference.pixels,
                       difference.maximum,
                       difference.left,
                       difference.right,
                       difference.top,
                       difference.bottom);
}
// The accepted change of a blurred popup against the pixels before W2.4: at most one level, anywhere.
inline PixelDifference RequireWithinOneLevel(const std::vector<uint8_t>& before, const std::vector<uint8_t>& after, UINT widthPx, const std::string& context)
{
    const PixelDifference difference = Difference(before, after, widthPx);
    if (difference.maximum > 1)
        std::cerr << "  a blurred popup moved more than one level from the pixels before W2.4 (" << context << "): " << Describe(difference) << '\n';
    Check(before.size() == after.size() && difference.maximum <= 1, "a blurred popup differs from the pixels before W2.4 by at most one level");
    return difference;
}

[[nodiscard]] inline bool IsBlurred(const DxUi::PopupMaterialStyle& material) noexcept
{
    return material.backdropOpacity > 0.0f && material.backdropBlurDip > 0.0f;
}

// A steady retained frame: nothing made, no blur; shadow passes only for an unblurred popup over content.
inline void RequireSteady(const WorkCounters& work, uint64_t shadowPasses, const std::string& context)
{
    const auto& r          = work.resources;
    const bool nothingMade = r.effect.created == 0u && r.commandList.created == 0u && r.layer.created == 0u && r.geometry.created == 0u &&
                             r.gradientStops.created == 0u && r.brush.created == 0u && r.bitmap.created == 0u && r.deviceContext.created == 0u;
    if (! nothingMade || work.popups.backdropBlurPasses != 0u || work.frame.shadowPasses != shadowPasses)
        std::cerr << std::format("  steady popup frame ({}): effects {}, command lists {}, layers {}, geometries {}, stops {}, brushes {}, bitmaps {}, "
                                 "blur passes {}, shadow passes {} (expected {})\n",
                                 context,
                                 r.effect.created,
                                 r.commandList.created,
                                 r.layer.created,
                                 r.geometry.created,
                                 r.gradientStops.created,
                                 r.brush.created,
                                 r.bitmap.created,
                                 work.popups.backdropBlurPasses,
                                 work.frame.shadowPasses,
                                 shadowPasses);
    Check(nothingMade && work.popups.backdropBlurPasses == 0u && work.frame.shadowPasses == shadowPasses,
          "a steady popup frame makes nothing and runs no blur (shadow passes only for an unblurred popup over content)");
}
[[nodiscard]] inline uint64_t SteadyShadowPasses(const DxUi::PopupMaterialStyle& material, DxUi::PopupShadowTarget target) noexcept
{
    return ! IsBlurred(material) && target == DxUi::PopupShadowTarget::OverContent ? 2u : 0u;
}

__declspec(noinline) inline void TestPopupSurfaceMatchesUncached(GraphicsFixture& gpu)
{
    size_t compared = 0u;
    for (const DxUi::PopupShadowTarget target : {DxUi::PopupShadowTarget::OverContent, DxUi::PopupShadowTarget::OverClearedSurface})
        for (const DxUi::OverlayMaterial material : kMaterials)
            for (const bool dark : {true, false})
                for (const UINT dpi : kDpis)
                {
                    ProbeView probe(gpu.device.get());
                    const DxUi::ThemePalette theme = MakeTheme(material, dark);
                    probe.view.Controls().SetTheme(theme);
                    probe.probe->material             = DxUi::ResolveMenuPopupMaterialForTest(theme);
                    probe.probe->shadowTarget         = target;
                    const bool blurred                = IsBlurred(probe.probe->material);
                    const UINT widthPx                = static_cast<UINT>(MulDiv(static_cast<int>(kWidthDip), static_cast<int>(dpi), 96));
                    const std::string context         = std::format("{} {} {} at {} DPI",
                                                                    target == DxUi::PopupShadowTarget::OverContent ? "over content" : "over a cleared surface",
                                                                    MaterialName(material),
                                                                    dark ? "dark" : "light",
                                                                    dpi);
                    const std::vector<uint8_t> before = probe.Frame(dpi, true);
                    const std::vector<uint8_t> first  = probe.Frame(dpi, false);
                    WorkCounters work{};
                    const std::vector<uint8_t> steady = probe.Frame(dpi, false, &work);
                    RequireSteady(work, SteadyShadowPasses(probe.probe->material, target), context);
                    if (blurred)
                    {
                        // The first frame draws from the surface it makes, as every later frame does.
                        RequireSame(first, steady, context + ", first against steady retained frame");
                        const PixelDifference change = RequireWithinOneLevel(before, steady, widthPx, context);
                        std::cout << std::format("  pixel change, {}: {}\n", context, Describe(change));
                    }
                    else
                    {
                        RequireSame(before, first, context + ", first retained frame");
                        RequireSame(before, steady, context + ", steady frame");
                    }
                    // The oracle neither used nor changed what is retained.
                    static_cast<void>(probe.Frame(dpi, true));
                    RequireSame(steady, probe.Frame(dpi, false, &work), context + ", after an uncached frame");
                    RequireSteady(work, SteadyShadowPasses(probe.probe->material, target), context + ", after an uncached frame");
                    compared += 3u;
                }
    std::cout << "PASS popup surface: " << compared
              << " comparisons (4 materials, dark and light, 96/144/192 DPI, over content and over a cleared surface): Solid exact, blurred within "
                 "one level\n";
}

__declspec(noinline) inline void TestPopupSurfaceReleases(GraphicsFixture& gpu)
{
    for (const DxUi::PopupShadowTarget target : {DxUi::PopupShadowTarget::OverContent, DxUi::PopupShadowTarget::OverClearedSurface})
    {
        const char* const where = target == DxUi::PopupShadowTarget::OverContent ? "over content" : "over a cleared surface";
        ProbeView probe(gpu.device.get());
        DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
        probe.view.Controls().SetTheme(theme);
        probe.probe->material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
        probe.probe->shadowTarget = target;
        UINT dpi                  = 144u;
        static_cast<void>(probe.Frame(dpi, false));
        // After a change: the next frame and a steady one draw what a freshly made surface draws (nothing stale is kept), and a
        // Solid popup draws the pixels before W2.4. Returns the counters of the frame after the change.
        const auto check = [&](const char* change) -> WorkCounters
        {
            WorkCounters changed{};
            const std::vector<uint8_t> next = probe.Frame(dpi, false, &changed);
            WorkCounters work{};
            const std::vector<uint8_t> steady = probe.Frame(dpi, false, &work);
            RequireSteady(work, SteadyShadowPasses(probe.probe->material, target), std::format("{}, after {}", where, change));
            RequireSame(next, steady, std::format("{}, steady after {}", where, change));
            probe.probe->cache.Release();
            RequireSame(probe.Frame(dpi, false), steady, std::format("{}, a fresh surface after {}", where, change));
            if (! IsBlurred(probe.probe->material))
                RequireSame(probe.Frame(dpi, true), steady, std::format("{}, the pixels before W2.4 after {}", where, change));
            static_cast<void>(probe.Frame(dpi, false));
            return changed;
        };
        probe.probe->rect = D2D1::RectF(40.0f, 32.0f, 300.0f, 250.0f);
        static_cast<void>(check("a size change"));
        probe.probe->rect = D2D1::RectF(20.0f, 8.0f, 280.0f, 226.0f);
        static_cast<void>(check("a move"));
        // A new capture (a popup opened, or a menu popup moved or resized: RefreshMenuPopupBackdrop captures again) remakes the
        // blurred bitmap from it.
        probe.probe->captureSeed      = 3u;
        const WorkCounters newCapture = check("a new capture");
        Check(newCapture.popups.backdropBlurPasses == 1u && newCapture.resources.bitmap.created == 1u,
              "a new capture remakes the blurred bitmap (one blur pass into a new bitmap)");
        theme = MakeTheme(DxUi::OverlayMaterial::Mica, false);
        probe.view.Controls().SetTheme(theme);
        probe.probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
        static_cast<void>(check("a theme change"));
        theme = MakeTheme(DxUi::OverlayMaterial::Solid, false);
        probe.view.Controls().SetTheme(theme);
        probe.probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
        static_cast<void>(check("a change to Solid"));
        theme = MakeTheme(DxUi::OverlayMaterial::MicaAlt, true);
        probe.view.Controls().SetTheme(theme);
        probe.probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
        static_cast<void>(check("a change back to a blurred material"));
        dpi = 192u;
        static_cast<void>(check("a DPI change"));
        dpi = 96u;
        static_cast<void>(check("a second DPI change"));
        const ID2D1Device* const before = probe.probe->cache.device.get();
        std::shared_ptr<DxUi::GraphicsDevice> replacement;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), replacement), "popup surface replacement graphics");
        Hr(probe.view.ReplaceDevice(replacement), "popup surface device replacement");
        static_cast<void>(check("a device replacement"));
        Check(probe.probe->cache.device.get() != before, "the popup surface keeps nothing of the replaced device");
        probe.probe->cache.Release();
        Check(probe.probe->cache.Entries() == 0u && probe.probe->cache.ResidentBytes() == 0u, "a released popup surface holds nothing");
        static_cast<void>(check("a release"));
    }
    std::cout << "PASS popup surface releases: size, move, new capture, theme, material, DPI, device replacement and release draw what a fresh "
                 "surface draws\n";
}

__declspec(noinline) inline void TestPopupShadowRebakesWhenOnlyTheTargetGrows(GraphicsFixture& gpu)
{
    ProbeView probe(gpu.device.get());
    const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
    probe.view.Controls().SetTheme(theme);
    probe.probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
    constexpr UINT narrow = 278u;
    static_cast<void>(probe.Frame(96u, false, nullptr, narrow));
    const auto mask = probe.probe->cache.passes[0].mask;
    Check(probe.probe->cache.shadowBitmap && probe.probe->cache.shadowBitmap->GetPixelSize().width == narrow, "the smaller target clipped the shadow bitmap");
    const auto grown = probe.Frame(96u, false);
    Check(mask && probe.probe->cache.passes[0].mask.get() == mask.get(), "target-only growth kept the same popup mask");
    Check(probe.probe->cache.shadowBitmap && probe.probe->cache.shadowBitmap->GetPixelSize().width > narrow,
          "the shadow bitmap covers the newly available pixels");

    // At 96 DPI these columns were outside the small target and lie beyond the popup body and border.
    constexpr UINT firstShadowColumn = 281u;
    constexpr UINT firstShadowRow    = 80u;
    constexpr UINT endShadowRow      = 180u;
    const auto exterior              = [](const std::vector<uint8_t>& pixels)
    {
        std::vector<uint8_t> strip;
        strip.reserve(static_cast<size_t>(endShadowRow - firstShadowRow) * (kWidthDip - firstShadowColumn) * 4u);
        for (UINT row = firstShadowRow; row < endShadowRow; ++row)
        {
            const size_t rowStart = static_cast<size_t>(row) * kWidthDip;
            const auto* start     = pixels.data() + (rowStart + firstShadowColumn) * 4u;
            const auto* end       = pixels.data() + (rowStart + kWidthDip) * 4u;
            strip.insert(strip.end(), start, end);
        }
        return strip;
    };
    probe.probe->cache.Release();
    const auto freshExterior = exterior(probe.Frame(96u, false));
    RequireSame(freshExterior, exterior(grown), "newly exposed exterior shadow after target-only growth");

    probe.probe->material.shadowOuterOpacity = 0.0f;
    probe.probe->material.shadowInnerOpacity = 0.0f;
    Check(freshExterior != exterior(probe.Frame(96u, false)), "the newly exposed strip contains visible shadow");
}

__declspec(noinline) inline void TestPopupSurfacesInsideClipAndLayer(GraphicsFixture& gpu)
{
    for (const auto material : {DxUi::OverlayMaterial::Solid, DxUi::OverlayMaterial::Acrylic})
    {
        ProbeView probe(gpu.device.get());
        const auto theme = MakeTheme(material, true);
        probe.view.Controls().SetTheme(theme);
        probe.probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
        const auto whole      = probe.Frame(96u, false);
        probe.probe->cache.Release();
        probe.probe->clipWithLayer = true;
        const auto cold            = probe.Frame(96u, false);
        Check(cold != whole, "the viewport clip and transition opacity affect the popup pixels");
        RequireSame(cold, probe.Frame(96u, false), "clipped and layered popup, first against retained paint");
        probe.probe->clipWithLayer = false;
        RequireSame(whole, probe.Frame(96u, false), "popup prepared in a clip and layer is complete when painted without them");
    }
}

[[nodiscard]] inline size_t ComboRowEntries(DxUi::ControlHost& host, uint64_t* bytes = nullptr)
{
    std::vector<DxUi::RetainedCacheCount> counts;
    DxUi::RetainedCacheAccess::Count(host, counts);
    for (const DxUi::RetainedCacheCount& count : counts)
        if (count.name == "ComboBox._popupSurfaceCache")
        {
            if (bytes)
                *bytes = count.residentBytes;
            return count.entries;
        }
    Check(false, "the registry has the ComboBox popup surface row");
    return 0u;
}

// A view with a label under an editable ComboBox of 20 items.
struct ComboView final
{
    ComboView(ID3D11Device* device, DxUi::OverlayMaterial material, UINT _dpi) : dpi(_dpi)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "ComboBox popup surface graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "ComboBox popup surface view");
        view.Controls().SetTheme(MakeTheme(material, true));
        auto root = std::make_unique<DxUi::Panel>();
        label     = root->AddChild<DxUi::Label>(L"Content under the popup: the list is drawn over it");
        label->SetBounds(D2D1::RectF(16.0f, 60.0f, 336.0f, 200.0f));
        combo = root->AddChild<DxUi::ComboBox>();
        std::vector<DxUi::ComboBox::Item> items;
        for (int index = 0; index < 20; ++index)
            items.push_back({std::format(L"Item {}", index), std::format(L"Item {}", index)});
        combo->SetItems(std::move(items));
        combo->SetBounds(D2D1::RectF(16.0f, 16.0f, 336.0f, 48.0f));
        view.Controls().SetRoot(std::move(root));
    }
    ~ComboView()
    {
        view.Detach();
    }
    ComboView(const ComboView&)            = delete;
    ComboView& operator=(const ComboView&) = delete;
    ComboView(ComboView&&)                 = delete;
    ComboView& operator=(ComboView&&)      = delete;
    [[nodiscard]] UINT WidthPx() const noexcept
    {
        return static_cast<UINT>(MulDiv(400, static_cast<int>(dpi), 96));
    }
    std::vector<uint8_t> Frame(bool uncached, WorkCounters* work = nullptr)
    {
        view.Controls().Invalidate();
        WorkCounterScope scope;
        {
            const UncachedScope seam(uncached);
            Hr(view.Prepare(WidthPx(), static_cast<UINT>(MulDiv(360, static_cast<int>(dpi), 96)), static_cast<float>(dpi)), "ComboBox popup surface frame");
        }
        if (work)
            *work = scope.Delta();
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "ComboBox popup surface read");
        return std::move(surface.bgraPixels);
    }

    UINT dpi = 96u;
    DxUi::EmbeddedHost view;
    DxUi::Label* label    = nullptr;
    DxUi::ComboBox* combo = nullptr;
};

__declspec(noinline) inline void TestComboBoxPopupSurface(GraphicsFixture& gpu)
{
    size_t compared = 0u;
    for (const DxUi::OverlayMaterial material : kMaterials)
        for (const UINT dpi : kDpis)
        {
            ComboView combo(gpu.device.get(), material, dpi);
            static_cast<void>(combo.Frame(false));
            static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
            Check(combo.combo->IsPopupOpen(), "F4 opens the ComboBox popup");
            const std::string context         = std::format("ComboBox {} at {} DPI", MaterialName(material), dpi);
            const std::vector<uint8_t> before = combo.Frame(true);
            const std::vector<uint8_t> first  = combo.Frame(false);
            WorkCounters work{};
            const std::vector<uint8_t> steady = combo.Frame(false, &work);
            // A blurred list blurs the view's own surface while it paints (W5.12) and draws its shadow from its bitmap.
            RequireSteady(work, material == DxUi::OverlayMaterial::Solid ? 2u : 0u, context);
            if (material == DxUi::OverlayMaterial::Solid)
            {
                RequireSame(before, first, context + ", first retained frame");
                RequireSame(before, steady, context + ", steady frame");
            }
            else
            {
                RequireSame(first, steady, context + ", first against steady retained frame");
                std::cout << std::format("  pixel change, {}: {}\n", context, Describe(RequireWithinOneLevel(before, steady, combo.WidthPx(), context)));
            }
            Check(ComboRowEntries(combo.view.Controls()) != 0u, "the registry counts the open popup's retained surface");
            combo.view.Controls().DebugDropRetainedStateForTest();
            Check(ComboRowEntries(combo.view.Controls()) == 0u, "the registry drops the open popup's retained surface");
            RequireSame(steady, combo.Frame(false), context + ", after the registry drop");
            static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_ESCAPE, 0u));
            Check(! combo.combo->IsPopupOpen() && ComboRowEntries(combo.view.Controls()) == 0u, "closing the popup releases its retained surface");
            static_cast<void>(combo.Frame(false));
            compared += 3u;
        }
    std::cout << "PASS ComboBox popup surface: " << compared
              << " comparisons (4 materials, 96/144/192 DPI): Solid exact, blurred within one level; the registry counts and drops it; closing "
                 "releases it\n";
}

// Before W5.12 the open list held a screen capture that a DPI change remade. The list now blurs the view's own surface: the
// DPI change keeps the popup and the context and reads no screen.
__declspec(noinline) inline void TestOpenComboBoxDpiChangeCapturesNothing(GraphicsFixture& gpu)
{
    ComboView combo(gpu.device.get(), DxUi::OverlayMaterial::Acrylic, 96u);
    static_cast<void>(combo.Frame(true));
    static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
    static_cast<void>(combo.Frame(true));
    auto& host           = combo.view.Controls();
    const auto* const dc = host.GetDeviceContext();
    host.Invalidate();
    const UncachedScope uncached(true);
    const WorkCounterScope scope;
    Hr(combo.view.Prepare(combo.WidthPx(), 360u, 144.0f), "change the DPI of an open ComboBox popup");
    const WorkCounters work = scope.Delta();
    Check(combo.combo->IsPopupOpen() && host.GetDeviceContext() == dc, "the popup and the context survive the DPI change");
    Check(work.popups.backdropCaptures == 0u && work.popups.backdropSurfaceBlurs != 0u,
          "W5.12: the DPI change reads no screen; the list blurs the view's surface again");
    std::cout << "PASS open ComboBox DPI change: no capture, " << work.popups.backdropSurfaceBlurs << " surface blur(s)\n";

    // After a change of the view: an open list goes from 144 to 192 DPI (Mica: factor 4 then 8) and then to a smaller view; each
    // frame equals the frame of a fresh view opened at that DPI and size.
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
    {
        const auto prepare = [](ComboView& v, UINT dpi, UINT widthDip, UINT heightDip, WorkCounters* counters = nullptr)
        {
            v.view.Controls().Invalidate();
            const WorkCounterScope counted;
            Hr(v.view.Prepare(static_cast<UINT>(MulDiv(static_cast<int>(widthDip), static_cast<int>(dpi), 96)),
                              static_cast<UINT>(MulDiv(static_cast<int>(heightDip), static_cast<int>(dpi), 96)),
                              static_cast<float>(dpi)),
               "open list at a new DPI or size");
            if (counters)
                *counters = counted.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(v.view.DebugReadSurfaceForTest(surface), "open list read");
            return std::move(surface.bgraPixels);
        };
        const D2D1_RECT_F field = D2D1::RectF(240.0f, 180.0f, 460.0f, 212.0f);
        ComboView open(gpu.device.get(), material, 144u);
        open.combo->SetBounds(field);
        static_cast<void>(prepare(open, 144u, 760u, 640u));
        static_cast<void>(open.combo->OnKeyDown(open.view.Controls(), VK_F4, 0u));
        static_cast<void>(prepare(open, 144u, 760u, 640u));
        static_cast<void>(prepare(open, 144u, 760u, 640u));
        for (const auto& [dpi, widthDip, heightDip] : {std::tuple<UINT, UINT, UINT>{192u, 760u, 640u}, std::tuple<UINT, UINT, UINT>{192u, 560u, 520u}})
        {
            WorkCounters changedWork{};
            const std::vector<uint8_t> changed = prepare(open, dpi, widthDip, heightDip, &changedWork);
            ComboView fresh(gpu.device.get(), material, dpi);
            fresh.combo->SetBounds(field);
            static_cast<void>(prepare(fresh, dpi, widthDip, heightDip));
            static_cast<void>(fresh.combo->OnKeyDown(fresh.view.Controls(), VK_F4, 0u));
            const std::vector<uint8_t> reference = prepare(fresh, dpi, widthDip, heightDip);
            const PixelDifference difference = Difference(reference, changed, static_cast<UINT>(MulDiv(static_cast<int>(widthDip), static_cast<int>(dpi), 96)));
            std::cout << std::format("  open {} list after a change to {} DPI, {} by {} DIP: {} blur(s); against a fresh view: {}\n",
                                     MaterialName(material),
                                     dpi,
                                     widthDip,
                                     heightDip,
                                     changedWork.popups.backdropSurfaceBlurs,
                                     Describe(difference));
            Check(changedWork.popups.backdropSurfaceBlurs == 1u, "M1/M2: the list still blurs the surface after the change");
            Check(difference.pixels == 0u, "M1/M2: the frame after a DPI or size change equals a fresh view at that DPI and size");
        }
        // A W5.3 scale that crosses a factor threshold keeps the view and its retained scratch: the frame after it equals a
        // fresh view.
        ComboView scaled(gpu.device.get(), material, 96u);
        scaled.combo->SetBounds(field);
        static_cast<void>(prepare(scaled, 96u, 560u, 520u));
        static_cast<void>(scaled.combo->OnKeyDown(scaled.view.Controls(), VK_F4, 0u));
        static_cast<void>(prepare(scaled, 96u, 560u, 520u));
        for (const float scale : {1.5f, 2.0f, 3.0f})
        {
            const D2D1_MATRIX_3X2_F transform = D2D1::Matrix3x2F::Scale(scale, scale);
            scaled.combo->SetRenderTransform(transform);
            // The first frame after the change.
            const std::vector<uint8_t> changed = prepare(scaled, 96u, 560u, 520u);
            ComboView fresh(gpu.device.get(), material, 96u);
            fresh.combo->SetBounds(field);
            fresh.combo->SetRenderTransform(transform);
            static_cast<void>(prepare(fresh, 96u, 560u, 520u));
            static_cast<void>(fresh.combo->OnKeyDown(fresh.view.Controls(), VK_F4, 0u));
            const std::vector<uint8_t> reference = prepare(fresh, 96u, 560u, 520u);
            const PixelDifference difference     = Difference(reference, changed, 560u);
            std::cout << std::format("  open {} list scaled by {}: against a fresh view: {}\n", MaterialName(material), scale, Describe(difference));
            Check(difference.pixels == 0u, "M1: after a scale that changes the factor, the frame equals a fresh view");
        }
    }
    std::cout << "PASS open ComboBox DPI and size change: the frame equals a fresh view (Mica and Acrylic, 144 then 192 DPI, then smaller)\n";
}

// W5.12, developer clause: content that changes behind an open in-window list shows through its blur in the frame that shows
// the change, with no picture kept from the open. The frame equals the frame of a second view whose list opened over the
// changed content.
__declspec(noinline) inline void TestPopupBackdropFollowsContent(GraphicsFixture& gpu)
{
    constexpr std::wstring_view kChanged = L"Different content behind the open popup, drawn after it opened";
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
        for (const UINT dpi : {96u, 144u})
        {
            const std::string context = std::format("{} at {} DPI", MaterialName(material), dpi);
            ComboView combo(gpu.device.get(), material, dpi);
            static_cast<void>(combo.Frame(false));
            static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
            const std::vector<uint8_t> atOpen = combo.Frame(false);
            combo.label->SetText(std::wstring(kChanged));
            WorkCounters work{};
            const std::vector<uint8_t> changed = combo.Frame(false, &work);

            ComboView fresh(gpu.device.get(), material, dpi);
            fresh.label->SetText(std::wstring(kChanged));
            static_cast<void>(fresh.Frame(false));
            static_cast<void>(fresh.combo->OnKeyDown(fresh.view.Controls(), VK_F4, 0u));
            const std::vector<uint8_t> reference = fresh.Frame(false);

            Check(Difference(atOpen, changed, combo.WidthPx()).pixels != 0u, "the change behind the list changes the frame");
            const PixelDifference difference = Difference(reference, changed, combo.WidthPx());
            if (difference.pixels != 0u)
                std::cerr << std::format("  content behind an open list, {}: {}\n", context, Describe(difference));
            Check(difference.pixels == 0u, "W5.12: the frame after the change equals a list opened over the changed content");
            Check(work.popups.backdropCaptures == 0u && work.popups.backdropBlurPasses == 0u && work.popups.backdropPyramidBuilds == 1u &&
                      work.popups.backdropSurfaceBlurs == 1u && work.resources.bitmap.created == 0u,
                  "W5.12: the frame reads no screen, builds one pyramid, blurs the list once and makes no bitmap");
        }
    std::cout << "PASS popup backdrop follows content: the change shows through the list in the same frame (Mica and Acrylic, 96 and 144 "
                 "DPI; no capture, one pyramid, no bitmap made)\n";
}

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
class TransientProbe final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        auto* const context = host.GetDeviceContext();
        if (auto* const brush = fillBackground ? host.GetSolidBrush(D2D1::ColorF(0.2f, 0.5f, 0.3f, 1.0f)) : nullptr)
            context->FillRectangle(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f), brush);
        if (clipSurface)
            context->PushAxisAlignedClip(D2D1::RectF(80.0f, 55.0f, 225.0f, 125.0f), D2D1_ANTIALIAS_MODE_ALIASED);
        const auto pop                  = wil::scope_exit([&]() noexcept
        {
            if (clipSurface)
                context->PopAxisAlignedClip();
        });
        const bool previousVerification = DxUi::Detail::g_paintVerificationActive;
        if (verifySurface)
            DxUi::Detail::g_paintVerificationActive = true;
        const auto restoreVerification = wil::scope_exit([previousVerification]() noexcept { DxUi::Detail::g_paintVerificationActive = previousVerification; });
        if (! hidden)
            DxUi::PaintTransientSurface(host, surfaceRect, DxUi::TransientSurfaceOptions{.backdrop = &backdrop});
    }
    // Stops (or resumes) drawing the surface; only the probe's own bounds are invalidated.
    void SetHidden(bool value) noexcept
    {
        hidden = value;
        RequestInvalidate();
    }
    bool hidden = false;
    mutable DxUi::TransientSurfaceBackdrop backdrop;
    bool clipSurface        = false;
    bool verifySurface      = false;
    bool fillBackground     = true; // false: the content under the surface is the controls painted before it (W5.12)
    D2D1_RECT_F surfaceRect = D2D1::RectF(40.0f, 30.0f, 280.0f, 150.0f);
};
#pragma warning(pop)

[[nodiscard]] inline DxUi::WindowHostBitmapCapture MakeCapture(UINT widthPx, UINT heightPx, uint32_t seed)
{
    DxUi::WindowHostBitmapCapture capture;
    capture.widthPx  = widthPx;
    capture.heightPx = heightPx;
    capture.bgraPixels.resize(static_cast<size_t>(widthPx) * heightPx * 4u);
    for (UINT y = 0u; y < heightPx; ++y)
        for (UINT x = 0u; x < widthPx; ++x)
        {
            const size_t offset             = (static_cast<size_t>(y) * widthPx + x) * 4u;
            capture.bgraPixels[offset]      = static_cast<uint8_t>(x * seed);
            capture.bgraPixels[offset + 1u] = static_cast<uint8_t>(y * 3u + seed);
            capture.bgraPixels[offset + 2u] = static_cast<uint8_t>(((x / 10u + y / 7u) % 2u) * 200u);
            capture.bgraPixels[offset + 3u] = 0xFFu;
        }
    return capture;
}

__declspec(noinline) inline void TestTransientSurfaceBackdropRetained(GraphicsFixture& gpu)
{
    size_t compared = 0u;
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
        for (const UINT dpi : kDpis)
        {
            DxUi::EmbeddedHost view;
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "transient surface graphics");
            Hr(view.Attach(std::move(graphics), StoppedTestClock()), "transient surface view");
            view.Controls().SetTheme(MakeTheme(material, true));
            auto root                   = std::make_unique<DxUi::Panel>();
            TransientProbe* const probe = root->AddChild<TransientProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
            view.Controls().SetRoot(std::move(root));
            const UINT widthPx = static_cast<UINT>(MulDiv(320, static_cast<int>(dpi), 96));
            float frameDpi     = static_cast<float>(dpi);
            const auto frame   = [&](bool uncached, WorkCounters* work = nullptr)
            {
                view.Controls().Invalidate();
                WorkCounterScope scope;
                {
                    const UncachedScope seam(uncached);
                    Hr(view.Prepare(
                           static_cast<UINT>(std::lround(320.0f * frameDpi / 96.0f)), static_cast<UINT>(std::lround(200.0f * frameDpi / 96.0f)), frameDpi),
                       "transient surface frame");
                }
                if (work)
                    *work = scope.Delta();
                DxUi::WindowHostBitmapCapture surface;
                Hr(view.DebugReadSurfaceForTest(surface), "transient surface read");
                return std::move(surface.bgraPixels);
            };
            static_cast<void>(frame(false)); // the host's DPI first: the capture's bitmap takes it
            for (const uint32_t seed : {5u, 11u})
            {
                probe->backdrop.SetCapture(
                    MakeCapture(static_cast<UINT>(MulDiv(240, static_cast<int>(dpi), 96)), static_cast<UINT>(MulDiv(120, static_cast<int>(dpi), 96)), seed));
                const std::string context         = std::format("transient {} at {} DPI, capture {}", MaterialName(material), dpi, seed);
                const std::vector<uint8_t> before = frame(true);
                const std::vector<uint8_t> first  = frame(false);
                WorkCounters work{};
                const std::vector<uint8_t> steady = frame(false, &work);
                RequireSame(first, steady, context + ", first against steady retained frame");
                std::cout << std::format("  pixel change, {}: {}\n", context, Describe(RequireWithinOneLevel(before, steady, widthPx, context)));
                Check(work.resources.effect.created == 0u && work.resources.geometry.created == 0u && work.resources.layer.created == 0u &&
                          work.resources.bitmap.created == 0u && work.popups.backdropBlurPasses == 0u,
                      "a steady transient-surface frame makes nothing and runs no blur");
                Check(probe->backdrop.cachedBlurredBitmap != nullptr && probe->backdrop.cachedClipGeometry != nullptr,
                      "the transient surface keeps its blurred capture and clip");
                const auto retainedBlur = probe->backdrop.cachedBlurredBitmap;
                probe->verifySurface    = true;
                WorkCounters verification{};
                RequireSame(steady, frame(false, &verification), context + ", verifier uses the retained image");
                Check(verification.popups.backdropBlurPasses == 0u && probe->backdrop.cachedBlurredBitmap.get() == retainedBlur.get(),
                      "the reference paint keeps the same blur without a live effect");
                probe->verifySurface = false;
                probe->backdrop.ReleaseRetainedBlur();
                RequireSame(steady, frame(false), context + ", after ReleaseRetainedBlur");
                compared += 2u;
            }
            frameDpi            = dpi == 96u ? 144.75f : 96.75f;
            const auto rendered = frame(false);
            Check(probe->backdrop.cachedBitmap != nullptr, "a DPI change keeps a usable transient capture");
            float bitmapDpiX{}, bitmapDpiY{};
            probe->backdrop.cachedBitmap->GetDpi(&bitmapDpiX, &bitmapDpiY);
            Check(bitmapDpiX == frameDpi && bitmapDpiY == bitmapDpiX, "a transient capture on the same device carries the fractional replacement DPI");
            probe->backdrop.ReleaseRetainedBlur();
            probe->clipSurface = true;
            static_cast<void>(frame(false));
            probe->clipSurface = false;
            RequireSame(rendered, frame(false), "a transient captured under a clip remains usable across the whole surface");
            probe->backdrop.ReleaseRetainedBlur();
            Check(! probe->backdrop.cachedBlurredBitmap && ! probe->backdrop.cachedClipGeometry,
                  "ReleaseRetainedBlur drops the transient surface's retained blur");
            view.Detach();
        }
    std::cout << "PASS transient surface backdrop: " << compared << " comparisons, blurred within one level of the pixels before W2.4\n";
}

// FX2's steady popup frames (hover and fit-hover steps) under `material`.
inline void CheckFx2SteadyFrames(GraphicsFixture& gpu, DxUi::OverlayMaterial material)
{
    using namespace PerformanceFixtures;
    const Definition& definition = Fx2::kDefinition;
    const Variant& variant       = Fx2::kVariants[0];
    gpu.width                    = variant.width;
    gpu.height                   = variant.height;
    Hr(gpu.Resize(variant.width, variant.height), "FX2 popup surface gate size");
    EmbeddedInstance instance;
    instance.Instantiate(definition);
    Hr(instance.Create(gpu.device.get(), variant), "FX2 popup surface gate build");
    instance.View().Controls().SetTheme(MakeTheme(material, true));
    uint64_t steadyFrames = 0u, shadowPasses = 0u, maximumShadowPasses = 0u, blurPasses = 0u, effects = 0u;
    uint64_t captures = 0u, pyramids = 0u, maximumPyramids = 0u; // every step of every phase (W5.12)
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
        {
            WorkCounterScope scope;
            instance.Step(phase, step);
            Hr(instance.Frame(gpu), "FX2 popup surface gate frame");
            const WorkCounters work = scope.Delta();
            captures += work.popups.backdropCaptures;
            pyramids += work.popups.backdropPyramidBuilds;
            maximumPyramids = (std::max)(maximumPyramids, work.popups.backdropPyramidBuilds);
            if (phase != Fx2::kHover && phase != Fx2::kFitHover)
                continue;
            const auto& r = work.resources;
            Check(r.commandList.created == 0u && r.layer.created == 0u && r.geometry.created == 0u && r.gradientStops.created == 0u,
                  "an FX2 steady popup frame makes no command list, layer, geometry or stop collection");
            ++steadyFrames;
            effects += r.effect.created;
            blurPasses += work.popups.backdropBlurPasses;
            shadowPasses += work.frame.shadowPasses;
            maximumShadowPasses = (std::max)(maximumShadowPasses, work.frame.shadowPasses);
        }
    Check(steadyFrames == Fx2::kHoverMoves + Fx2::kFitHoverMoves, "every FX2 hover step is a steady popup frame");
    Check(effects == 0u && blurPasses == 0u, "an FX2 steady popup frame makes no effect and runs no blur");
    Check(maximumShadowPasses <= 2u, "an FX2 steady popup frame runs at most the list's two shadow passes");
    Check(captures == 0u, "W5.12 gate: FX2 reads no screen (0 GDI captures)");
    Check(maximumPyramids <= 1u, "W5.12 gate: an FX2 frame builds at most one pyramid");
    std::cout << std::format(
        "  FX2 {}: {} GDI captures, {} pyramid builds (max {} per frame) over every step\n", MaterialName(material), captures, pyramids, maximumPyramids);
    std::cout << std::format("  FX2 {}: {} steady popup frames: 0 command-list/layer/geometry/stop creations, {} effects made, {} blur passes, {} shadow "
                             "passes (max {} per frame)\n",
                             MaterialName(material),
                             steadyFrames,
                             effects,
                             blurPasses,
                             shadowPasses,
                             maximumShadowPasses);
}

__declspec(noinline) inline void TestFx2PopupSurfaceGate(GraphicsFixture& gpu)
{
    CheckFx2SteadyFrames(gpu, DxUi::OverlayMaterial::Solid);
    CheckFx2SteadyFrames(gpu, DxUi::OverlayMaterial::Acrylic);
    std::cout << "PASS FX2 popup surface gate\n";
}

// A declared control inside the popup, invalidated alone: the next frame paints the region of its extent (W4.10).
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
class RegionMarker final : public DxUi::Control
{
public:
    RegionMarker() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
};
// A declared control that fills its bounds with one of two colors; Toggle switches it and invalidates only itself.
class ColorMarker final : public DxUi::Control
{
public:
    ColorMarker() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        if (auto* const brush = host.GetSolidBrush(_on ? D2D1::ColorF(0.95f, 0.75f, 0.1f, 1.0f) : D2D1::ColorF(0.1f, 0.35f, 0.9f, 1.0f)))
            host.GetDeviceContext()->FillRectangle(GetBounds(), brush);
    }
    void Toggle(DxUi::ControlHost& host)
    {
        _on = ! _on;
        Invalidate(host);
    }

private:
    bool _on = false;
};
class DeclaredPopupSurfaceProbe final : public DxUi::Control
{
public:
    DeclaredPopupSurfaceProbe() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ++paints;
        inner.Paint(host);
    }
    PopupSurfaceProbe inner;
    mutable size_t paints = 0u;
};
// A transient surface whose control declares its extent (its bounds): culled in region frames like a declared control.
class DeclaredTransientProbe final : public DxUi::Control
{
public:
    DeclaredTransientProbe() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        inner.Paint(host);
    }
    // Stops (or resumes) drawing the surface; only the control's own bounds are invalidated.
    void SetHidden(DxUi::ControlHost& host, bool value)
    {
        inner.hidden = value;
        Invalidate(host);
    }
    TransientProbe inner;
};
#pragma warning(pop)

// Draws the popup surface at (40,32)-(280,232) over striped content and compares a repaint of the marker's region with
// the whole frame before it.
[[nodiscard]] inline PixelDifference RegionAgainstWhole(GraphicsFixture& gpu,
                                                        DxUi::OverlayMaterial material,
                                                        UINT dpi,
                                                        bool perPaint,
                                                        D2D1_RECT_F markerDip                                 = D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f),
                                                        D2D1_SIZE_U viewDip                                   = D2D1::SizeU(kWidthDip, kHeightDip),
                                                        WorkCounters* work                                    = nullptr,
                                                        void (*configure)(PopupSurfaceProbe&, DxUi::Control&) = nullptr)
{
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "region frame graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "region frame view");
    const DxUi::ThemePalette theme = MakeTheme(material, true);
    view.Controls().SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* probe = root->AddChild<DeclaredPopupSurfaceProbe>();
    probe->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(viewDip.width), static_cast<float>(viewDip.height)));
    probe->inner.material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
    probe->inner.shadowTarget = DxUi::PopupShadowTarget::OverContent;
    auto* marker              = root->AddChild<RegionMarker>();
    marker->SetBounds(markerDip);
    if (configure)
        configure(probe->inner, *probe);
    view.Controls().SetRoot(std::move(root));
    const UINT widthPx  = static_cast<UINT>(MulDiv(static_cast<int>(viewDip.width), static_cast<int>(dpi), 96));
    const UINT heightPx = static_cast<UINT>(MulDiv(static_cast<int>(viewDip.height), static_cast<int>(dpi), 96));
    const UncachedScope seam(perPaint);
    const auto frame = [&]()
    {
        Hr(view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "region frame");
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "region frame read");
        return std::move(surface.bgraPixels);
    };
    view.Controls().Invalidate();
    static_cast<void>(frame());
    view.Controls().Invalidate();
    const std::vector<uint8_t> whole = frame();
    marker->Repaint(view.Controls());
    const WorkCounterScope regionWork;
    const std::vector<uint8_t> region = frame();
    if (work)
        *work = regionWork.Delta();
    view.Detach();
    return Difference(whole, region, widthPx);
}

// W5.12 (rest): the retained shadow of a blurred surface (OverClearedSurface) first baked in a region frame, under the clip of a
// region rectangle far from the surface, then a whole frame: the shadow equals that of a fresh view, which baked it in a whole
// frame. The bitmap is emptied as any change of the shadow's inputs empties it, with no frame of its own.
__declspec(noinline) inline void TestPopupShadowBakedInARegionFrameIsWhole(GraphicsFixture& gpu)
{
    constexpr D2D1_SIZE_U kViewDip = {640u, 520u};
    constexpr UINT kDpi            = 96u;
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
    struct View final
    {
        DxUi::EmbeddedHost view;
        DeclaredPopupSurfaceProbe* probe = nullptr;
        ColorMarker* marker              = nullptr;
    };
#pragma warning(pop)
    const auto make = [&](View& v)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "region bake graphics");
        Hr(v.view.Attach(std::move(graphics), StoppedTestClock()), "region bake view");
        const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
        v.view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        v.probe   = root->AddChild<DeclaredPopupSurfaceProbe>();
        v.probe->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewDip.width), static_cast<float>(kViewDip.height)));
        v.probe->inner.material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
        v.probe->inner.shadowTarget = DxUi::PopupShadowTarget::OverContent;
        v.probe->inner.liveBackdrop = true; // the ComboBox list: its shadow is the retained bitmap
        v.marker                    = root->AddChild<ColorMarker>();
        v.marker->SetBounds(D2D1::RectF(520.0f, 390.0f, 560.0f, 430.0f)); // far from the surface and its shadow
        v.view.Controls().SetRoot(std::move(root));
    };
    const UINT widthPx  = static_cast<UINT>(MulDiv(static_cast<int>(kViewDip.width), static_cast<int>(kDpi), 96));
    const UINT heightPx = static_cast<UINT>(MulDiv(static_cast<int>(kViewDip.height), static_cast<int>(kDpi), 96));
    const auto frame    = [&](View& v, WorkCounters* counters)
    {
        const WorkCounterScope scope;
        Hr(v.view.Prepare(widthPx, heightPx, static_cast<float>(kDpi)), "region bake frame");
        if (counters)
            *counters = scope.Delta();
        DxUi::WindowHostBitmapCapture surface;
        Hr(v.view.DebugReadSurfaceForTest(surface), "region bake read");
        return std::move(surface.bgraPixels);
    };
    View incremental;
    make(incremental);
    incremental.view.Controls().Invalidate();
    static_cast<void>(frame(incremental, nullptr));
    Check(incremental.probe->inner.cache.shadowBitmap != nullptr, "the blurred surface keeps its shadow as a bitmap");
    incremental.probe->inner.cache.shadowBitmap.reset();
    incremental.marker->Toggle(incremental.view.Controls());
    WorkCounters regionWork{};
    static_cast<void>(frame(incremental, &regionWork));
    const bool partial = regionWork.frame.paintRegionRects != 0u && regionWork.frame.paintRegionFull == 0u;
    Check(partial, "the marker's change paints a region frame");
    Check(incremental.probe->inner.cache.shadowBitmap != nullptr, "the region frame baked the shadow");
    incremental.view.Controls().Invalidate();
    const std::vector<uint8_t> whole = frame(incremental, nullptr);

    View fresh;
    make(fresh);
    fresh.marker->Toggle(fresh.view.Controls());
    fresh.view.Controls().Invalidate();
    const std::vector<uint8_t> reference = frame(fresh, nullptr);
    const PixelDifference difference     = Difference(reference, whole, widthPx);
    std::cout << std::format("  shadow baked in a region frame, then a whole frame, against a fresh view: {}\n", Describe(difference));
    Check(difference.pixels == 0u, "W5.12: a shadow first baked in a region frame equals the shadow a fresh view bakes");
    incremental.view.Detach();
    fresh.view.Detach();

    // Why: the region rectangle's clip, pushed on the surface, does not reach the bake's own target. Direct2D on the fixture's
    // device: a clip of 8 x 8 pixels pushed on one target, then the target switched to a bitmap that is filled whole.
    constexpr UINT kSide = 64u;
    wil::com_ptr_nothrow<ID2D1Factory1> factory;
    Hr(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, factory.put_void()), "clip probe factory");
    wil::com_ptr_nothrow<IDXGIDevice> dxgi;
    Hr(gpu.device->QueryInterface(IID_PPV_ARGS(dxgi.put())), "clip probe DXGI device");
    wil::com_ptr_nothrow<ID2D1Device> device;
    Hr(factory->CreateDevice(dxgi.get(), device.put()), "clip probe device");
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    Hr(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()), "clip probe context");
    context->SetDpi(96.0f, 96.0f);
    const D2D1_PIXEL_FORMAT format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    wil::com_ptr_nothrow<ID2D1Bitmap1> surface, bake, readback;
    Hr(context->CreateBitmap(D2D1::SizeU(kSide, kSide), nullptr, 0u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format), surface.put()),
       "clip probe surface");
    Hr(context->CreateBitmap(D2D1::SizeU(kSide, kSide), nullptr, 0u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format), bake.put()),
       "clip probe bake");
    Hr(context->CreateBitmap(D2D1::SizeU(kSide, kSide),
                             nullptr,
                             0u,
                             D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format),
                             readback.put()),
       "clip probe readback");
    wil::com_ptr_nothrow<ID2D1SolidColorBrush> brush;
    Hr(context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f), brush.put()), "clip probe brush");
    context->SetTarget(surface.get());
    context->BeginDraw();
    context->PushAxisAlignedClip(D2D1::RectF(0.0f, 0.0f, 8.0f, 8.0f), D2D1_ANTIALIAS_MODE_ALIASED);
    context->SetTarget(bake.get());
    context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    context->FillRectangle(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kSide), static_cast<float>(kSide)), brush.get());
    context->SetTarget(surface.get());
    context->PopAxisAlignedClip();
    Hr(context->EndDraw(), "clip probe draw");
    context->SetTarget(nullptr);
    const D2D1_POINT_2U origin = D2D1::Point2U();
    const D2D1_RECT_U all      = D2D1::RectU(0u, 0u, kSide, kSide);
    Hr(readback->CopyFromBitmap(&origin, bake.get(), &all), "clip probe copy");
    D2D1_MAPPED_RECT mapped{};
    Hr(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "clip probe map");
    size_t filled = 0u;
    for (UINT row = 0u; row < kSide; ++row)
        for (UINT column = 0u; column < kSide; ++column)
            filled += mapped.bits[static_cast<size_t>(row) * mapped.pitch + static_cast<size_t>(column) * 4u + 3u] == 0xFFu ? 1u : 0u;
    Hr(readback->Unmap(), "clip probe unmap");
    std::cout << std::format("  a fill of another target under a pushed 8 x 8 clip: {} of {} pixels\n", filled, kSide * kSide);
    Check(filled == static_cast<size_t>(kSide) * kSide, "W5.12: a clip pushed on one target does not clip drawing into another target");

    // The same probe under a LAYER pushed on the first target, in the forms the library pushes (SurfaceBackdropAccess::PushLayer
    // and CountedPaintLayer): an opacity below 1 with no bounds (a render effect's opacity), an opacity below 1 under a content
    // rectangle (a page that fades, PageTransition PaintLive and PaintElementAt), a geometric mask (a render effect's rounded
    // clip, the blurred backdrop's rounded layer), both, and a layer object with a mask (the ID2D1RenderTarget form). The first
    // target is filled blue inside the layer, then the target is switched, the second target cleared and filled red, the
    // target switched back and the layer popped. Each form runs on a device context of its own.
    wil::com_ptr_nothrow<ID2D1RoundedRectangleGeometry> layerMask;
    Hr(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 8.0f, 8.0f), 2.0f, 2.0f), layerMask.put()), "layer probe mask");
    const D2D1_RECT_F eight = D2D1::RectF(0.0f, 0.0f, 8.0f, 8.0f);
    const D2D1_RECT_F side  = D2D1::RectF(0.0f, 0.0f, static_cast<float>(kSide), static_cast<float>(kSide));
    struct LayerForm
    {
        const char* name;
        D2D1_RECT_F contentBounds;
        bool masked;
        float opacity;
        bool layerObject;
    };
    const LayerForm forms[] = {
        {"opacity 0.5, no bounds", D2D1::InfiniteRect(), false, 0.5f, false},
        {"opacity 0.5, content rectangle 8 x 8", eight, false, 0.5f, false},
        {"rounded 8 x 8 mask, opacity 1", eight, true, 1.0f, false},
        {"rounded 8 x 8 mask, opacity 0.5", eight, true, 0.5f, false},
        {"layer object, rounded 8 x 8 mask", eight, true, 1.0f, true},
    };
    // Counts, in `source`: pixels of the whole red fill, pixels drawn at all, pixels holding any red; and the alpha at (2,2).
    struct Counted
    {
        size_t full;
        size_t drawn;
        size_t red;
        uint8_t alphaAt2;
    };
    const auto read = [&](ID2D1Bitmap1* source)
    {
        Counted result{};
        Hr(readback->CopyFromBitmap(&origin, source, &all), "layer probe copy");
        D2D1_MAPPED_RECT pixels{};
        Hr(readback->Map(D2D1_MAP_OPTIONS_READ, &pixels), "layer probe map");
        for (UINT row = 0u; row < kSide; ++row)
            for (UINT column = 0u; column < kSide; ++column)
            {
                const uint8_t* const p = pixels.bits + static_cast<size_t>(row) * pixels.pitch + static_cast<size_t>(column) * 4u;
                result.full += p[3] == 0xFFu && p[2] == 0xFFu && p[0] == 0u ? 1u : 0u;
                result.drawn += p[3] != 0u ? 1u : 0u;
                result.red += p[2] != 0u ? 1u : 0u;
            }
        result.alphaAt2 = pixels.bits[2u * static_cast<size_t>(pixels.pitch) + 2u * 4u + 3u];
        Hr(readback->Unmap(), "layer probe unmap");
        return result;
    };
    for (const LayerForm& form : forms)
    {
        wil::com_ptr_nothrow<ID2D1DeviceContext> dc;
        Hr(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()), "layer probe context");
        dc->SetDpi(96.0f, 96.0f);
        wil::com_ptr_nothrow<ID2D1SolidColorBrush> red, blue;
        Hr(dc->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f), red.put()), "layer probe red");
        Hr(dc->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 1.0f, 1.0f), blue.put()), "layer probe blue");
        wil::com_ptr_nothrow<ID2D1Layer> layer;
        if (form.layerObject)
            Hr(dc->CreateLayer(nullptr, layer.put()), "layer probe layer");
        ID2D1Geometry* const geometry = form.masked ? layerMask.get() : nullptr;
        // The other target starts transparent, so a fill that never reached it is not read from the form before.
        dc->SetTarget(bake.get());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        Hr(dc->EndDraw(), "layer probe reset");
        dc->SetTarget(surface.get());
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        if (form.layerObject)
            static_cast<ID2D1RenderTarget*>(dc.get())->PushLayer(D2D1::LayerParameters(form.contentBounds, geometry), layer.get());
        else
            dc->PushLayer(D2D1::LayerParameters1(form.contentBounds,
                                                 geometry,
                                                 D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                 D2D1::Matrix3x2F::Identity(),
                                                 form.opacity,
                                                 nullptr,
                                                 D2D1_LAYER_OPTIONS1_NONE),
                          nullptr);
        dc->FillRectangle(side, blue.get());
        dc->SetTarget(bake.get());
        dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        dc->FillRectangle(side, red.get());
        dc->SetTarget(surface.get());
        dc->PopLayer();
        const HRESULT endDraw = dc->EndDraw();
        dc->SetTarget(nullptr);
        const Counted baked = read(bake.get());
        const Counted first = read(surface.get());
        std::cout << std::format("  layer probe, {}: EndDraw 0x{:08X}; other target: {} of {} pixels hold the whole fill; first target: {} pixels "
                                 "drawn, {} with red, alpha at (2,2) {}\n",
                                 form.name,
                                 static_cast<unsigned long>(endDraw),
                                 baked.full,
                                 kSide * kSide,
                                 first.drawn,
                                 first.red,
                                 first.alphaAt2);
        // Measured on WARP and the fixture's device: EndDraw S_OK, the other target filled whole, nothing red on the first
        // target, the layer's own content on it within the layer's bounds and at its opacity.
        const size_t layerArea = form.contentBounds.right > static_cast<float>(kSide) ? size_t{kSide} * kSide : size_t{64u};
        Check(SUCCEEDED(endDraw), "W5.12: switching the target under a pushed layer and back ends the draw without an error");
        Check(baked.full == static_cast<size_t>(kSide) * kSide, "W5.12: a layer pushed on one target does not mask or fade drawing into another target");
        Check(first.red == 0u, "W5.12: drawing into another target under a layer reaches nothing of the first target");
        Check(first.drawn == layerArea && static_cast<unsigned>(first.alphaAt2) == (form.opacity < 1.0f ? 128u : 255u),
              "W5.12: the layer's own content reaches the first target as it would without the switch");
    }
    std::cout << "PASS shadow baked in a region frame is whole\n";
}

// W5.12 review: can the retained shadow be baked while a layer the library pushed is open? No path does. The bake
// (EnsurePopupShadowBitmap) runs only for a surface drawn over a cleared target, that is with a blurred backdrop. The paints
// that reach PaintPopupMaterialSurface, checked by reading:
// - ComboBox::PaintOverlay (both hosts): blurs the view's own surface. Every layer the library pushes is counted
//   (SurfaceBackdropAccess::PushLayer, CountedPaintLayer): a render effect's (RenderEffectsAccess::PushSample, in the paint
//   and in the overlay pass), a fading page's (PageTransition PaintLive, the overlay pass included; PaintElementAt), the
//   live layer of the LiveLayerAlways seam (PaintLive), the blurred backdrop's own rounded layer (pushed after the shadow is
//   prepared). Under any of them SurfaceBackdropAccess::Prepare refuses the blur, the list is the Solid material over
//   content, and its shadow is the two passes drawn each paint: nothing is baked. No overlay scrim pushes a layer.
// - The menu popup (MenuContentControl::Paint): the root of its own popup window's host, under no control's render effects
//   or page; it bakes outside every layer.
// Shown here: the ComboBox list's surface inside a panel at opacity 0.9 (a render effect's layer) and inside the incoming
// page of a page transition frozen half-way (the page's fade layer). A layer pushed by application code is not seen by the
// library; the layer probe of TestPopupShadowBakedInARegionFrameIsWhole shows such a layer does not reach the bake either.
__declspec(noinline) inline void TestPopupShadowNotBakedUnderALibraryLayer(GraphicsFixture& gpu)
{
    constexpr UINT kWidth            = 420u;
    constexpr UINT kHeight           = 300u;
    const DxUi::ThemePalette acrylic = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
    const auto configure             = [&](DeclaredPopupSurfaceProbe& probe)
    {
        probe.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));
        probe.inner.material     = DxUi::ResolveMenuPopupMaterialForTest(acrylic);
        probe.inner.shadowTarget = DxUi::PopupShadowTarget::OverContent;
        probe.inner.liveBackdrop = true; // the ComboBox list
    };
    // A panel at `opacity` holding the surface: whether the frame baked the shadow.
    const auto inPanel = [&](float opacity, WorkCounters& work)
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "layer bake graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "layer bake view");
        view.Controls().SetTheme(acrylic);
        auto root   = std::make_unique<DxUi::Panel>();
        auto* group = root->AddChild<DxUi::Panel>();
        group->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
        group->SetOpacity(opacity);
        DeclaredPopupSurfaceProbe* const probe = group->AddChild<DeclaredPopupSurfaceProbe>();
        configure(*probe);
        view.Controls().SetRoot(std::move(root));
        const WorkCounterScope scope;
        Hr(view.Prepare(kWidth, kHeight, 96.0f), "layer bake frame");
        work             = scope.Delta();
        const bool baked = probe->inner.cache.shadowBitmap != nullptr;
        view.Detach();
        return baked;
    };
    WorkCounters opaqueWork{}, layerWork{};
    const bool opaqueBaked = inPanel(1.0f, opaqueWork);
    const bool layerBaked  = inPanel(0.9f, layerWork);
    std::cout << std::format("  blurred list surface in a panel at opacity 1: {} layer(s), {} blur(s), shadow baked {}; at opacity 0.9: {} layer(s), "
                             "{} blur(s), shadow baked {}\n",
                             opaqueWork.frame.renderEffectLayers,
                             opaqueWork.popups.backdropSurfaceBlurs,
                             opaqueBaked,
                             layerWork.frame.renderEffectLayers,
                             layerWork.popups.backdropSurfaceBlurs,
                             layerBaked);
#if DXUI_ENABLE_DIAGNOSTICS
    {
        DxUi::ThemePalette theme = acrylic;
        theme.reducedMotion      = false; // a page change animates
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "page bake graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "page bake view");
        view.Controls().SetTheme(theme);
        const auto makePage = [&](DeclaredPopupSurfaceProbe*& probe)
        {
            auto page = std::make_unique<DxUi::Panel>();
            probe     = page->AddChild<DeclaredPopupSurfaceProbe>();
            configure(*probe);
            return page;
        };
        auto root                           = std::make_unique<DxUi::Panel>();
        DxUi::PageHost* const pages         = root->AddChild<DxUi::PageHost>();
        DeclaredPopupSurfaceProbe* outgoing = nullptr;
        DeclaredPopupSurfaceProbe* incoming = nullptr;
        pages->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
        pages->SetPage(makePage(outgoing));
        view.Controls().SetRoot(std::move(root));
        const auto frame = [&]()
        {
            view.Controls().Invalidate();
            Hr(view.Prepare(kWidth, kHeight, 96.0f), "page bake frame");
        };
        frame();
        const bool restBaked = outgoing->inner.cache.shadowBitmap != nullptr;
        pages->SetPage(makePage(incoming));
        Check(pages->HasActiveTransition(), "the page change starts a transition");
        pages->DebugFreezeTransitionProgress(0.5f);
        frame(); // the transition's first painted frame takes the outgoing page's snapshot
        frame();
        const size_t incomingPaints = incoming->paints;
        const bool fadingBaked      = incoming->inner.cache.shadowBitmap != nullptr;
        std::cout << std::format("  blurred list surface in a page at rest: shadow baked {}; in the incoming page frozen half-way: {} paint(s), shadow "
                                 "baked {}\n",
                                 restBaked,
                                 incomingPaints,
                                 fadingBaked);
        Check(restBaked, "the blurred list in a page at rest bakes its shadow");
        Check(incomingPaints != 0u, "the incoming page is painted during the transition");
        Check(! fadingBaked, "W5.12: the blurred list in a fading page does not bake its shadow");
        view.Detach();
    }
#endif
    Check(opaqueWork.frame.renderEffectLayers == 0u && opaqueBaked, "the blurred list outside every layer bakes its shadow");
    Check(layerWork.frame.renderEffectLayers != 0u && layerWork.popups.backdropSurfaceBlurs == 0u,
          "the blurred list in a panel at opacity 0.9 paints in a layer and blurs nothing");
    Check(! layerBaked, "W5.12: the blurred list inside a render effect's layer does not bake its shadow");
    std::cout << "PASS popup shadow under a library layer\n";
}

__declspec(noinline) inline void TestPopupBlurRegionFramesEqualWholeFrames(GraphicsFixture& gpu)
{
    // The paint-region verifier stays as the program set it (on in the Debug test programs): its reference paint draws from
    // the kept surface and must agree too.
    const FrameVerifier::Totals before = FrameVerifier::Read();
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
        for (const UINT dpi : {96u, 144u})
        {
            // W4.9: the region grows to the popup's shadow passes (clip-dependent drawings); a view twice as large keeps it a region.
            WorkCounters work{};
            const PixelDifference difference =
                RegionAgainstWhole(gpu, material, dpi, false, D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f), D2D1::SizeU(640u, 520u), &work);
            if (difference.pixels != 0u)
                std::cerr << std::format("  region frame against whole frame, {} at {} DPI: {}\n", MaterialName(material), dpi, Describe(difference));
            Check(work.frame.paintRegionRects != 0u, "the frame over the blurred popup paints a region");
            Check(difference.pixels == 0u, "a region frame over a blurred popup equals the whole frame");
        }
    const FrameVerifier::Totals after = FrameVerifier::Read();
    std::cout << std::format("PASS blurred popup region frames equal whole frames (Mica and Acrylic, 96 and 144 DPI); verifier {} frames, {} mismatches\n",
                             after.verified - before.verified,
                             after.mismatches - before.mismatches);
}

// A region meeting the Solid popup's shadow grows to its extent. A region far from the shadow stays partial even when the
// popup runs its per-paint shadow passes.
__declspec(noinline) inline void TestSolidShadowRegionFramesEqualWholeFrames(GraphicsFixture& gpu)
{
    const FrameVerifier::Totals before = FrameVerifier::Read();
    for (const D2D1_RECT_F marker :
         {D2D1::RectF(260.0f, 210.0f, 300.0f, 250.0f), D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f), D2D1::RectF(520.0f, 390.0f, 560.0f, 430.0f)})
        for (const UINT dpi : {96u, 144u})
        {
            // A view twice the popup's test view keeps the grown region below half the view, so the frame stays a region frame.
            WorkCounters work{};
            const PixelDifference difference = RegionAgainstWhole(gpu, DxUi::OverlayMaterial::Solid, dpi, false, marker, D2D1::SizeU(640u, 520u), &work);
            if (difference.pixels != 0u)
                std::cerr << std::format(
                    "  Solid shadow region ({},{})-({},{}) at {} DPI: {}\n", marker.left, marker.top, marker.right, marker.bottom, dpi, Describe(difference));
            Check(work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u,
                  "W4.9: a region near or far from a Solid popup's shadow stays partial");
            Check(work.frame.shadowPasses == 2u, "W4.9: the partial frame runs both Solid popup shadow passes");
            Check(difference.pixels == 0u, "W4.9: a region frame with a Solid popup equals the whole frame");
        }
    const FrameVerifier::Totals after = FrameVerifier::Read();
    std::cout << std::format(
        "PASS Solid shadow region frames equal whole frames (96 and 144 DPI, two corners and a disjoint region); verifier {} frames, {} mismatches\n",
        after.verified - before.verified,
        after.mismatches - before.mismatches);
}

// Evidence, not a gate: the per-paint blur (the code before W2.4) under a paint region. Its pixels depend on the paint clip,
// which is why the blur is kept as a bitmap. The verifier is set aside here (it fails such frames).
__declspec(noinline) inline void TestPerPaintBlurRegionEvidence(GraphicsFixture& gpu)
{
    const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    struct Case
    {
        DxUi::OverlayMaterial material;
        UINT dpi;
    };
    for (const Case config : {Case{DxUi::OverlayMaterial::Mica, 96u}, Case{DxUi::OverlayMaterial::Acrylic, 144u}})
        std::cout << std::format("  evidence: the per-paint blur, {} dark at {} DPI, a region frame against the whole frame: {}\n",
                                 MaterialName(config.material),
                                 config.dpi,
                                 Describe(RegionAgainstWhole(gpu, config.material, config.dpi, true)));
    // A Solid popup over content (the ComboBox case) has no blur; its two shadow passes run every paint, as they did before
    // W2.4 (per paint) and from the retained objects (what ships). Regions on the top-right corner and on the bottom-right
    // corner, where the shadow spreads below and right of the popup.
    for (const D2D1_RECT_F marker : {D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f), D2D1::RectF(260.0f, 210.0f, 300.0f, 250.0f)})
        for (const UINT dpi : {96u, 144u})
            for (const bool perPaint : {true, false})
                std::cout << std::format(
                    "  evidence: the Solid shadow passes over content ({}), dark at {} DPI, region ({},{})-({},{}) DIP against the whole frame: {}\n",
                    perPaint ? "per paint" : "retained",
                    dpi,
                    marker.left,
                    marker.top,
                    marker.right,
                    marker.bottom,
                    Describe(RegionAgainstWhole(gpu, DxUi::OverlayMaterial::Solid, dpi, perPaint, marker)));
    DxUi::Detail::SetPaintRegionVerificationForTest(verifying);
    std::cout << "PASS per-paint blur region evidence recorded\n";
}

// --- W5.12: overlay backdrops over the view's own surface ---

// The pixels of `a` and `b` that differ inside the rectangle `area` (device pixels).
[[nodiscard]] inline size_t DifferenceInside(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT widthPx, const RECT& area)
{
    size_t differing = 0u;
    for (LONG y = area.top; y < area.bottom; ++y)
        for (LONG x = area.left; x < area.right; ++x)
        {
            const size_t offset = (static_cast<size_t>(y) * widthPx + static_cast<size_t>(x)) * 4u;
            if (offset + 3u < a.size() && offset + 3u < b.size() && std::memcmp(&a[offset], &b[offset], 4u) != 0)
                ++differing;
        }
    return differing;
}

inline void LiveBackdrop(PopupSurfaceProbe& probe, DxUi::Control&)
{
    probe.liveBackdrop = true;
}

// Developer clause: a frame that repaints only a region under (or beside) a blurred surface equals the whole frame. The
// paint-region verifier stays on: its reference paint of every region frame must agree too.
__declspec(noinline) inline void TestSurfaceBackdropRegionFramesEqualWholeFrames(GraphicsFixture& gpu)
{
    const FrameVerifier::Totals before = FrameVerifier::Read();
    size_t regions = 0u, grown = 0u;
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
        for (const UINT dpi : {96u, 144u})
            for (const D2D1_RECT_F marker : {D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f),    // over the surface's corner
                                             D2D1::RectF(100.0f, 100.0f, 140.0f, 140.0f),  // inside the surface
                                             D2D1::RectF(520.0f, 390.0f, 560.0f, 430.0f)}) // far from it
            {
                WorkCounters work{};
                const PixelDifference difference = RegionAgainstWhole(gpu, material, dpi, false, marker, D2D1::SizeU(640u, 520u), &work, &LiveBackdrop);
                const std::string context =
                    std::format("{} at {} DPI, region ({},{})-({},{})", MaterialName(material), dpi, marker.left, marker.top, marker.right, marker.bottom);
                std::cout << std::format("  surface backdrop region frame, {}: {} region rect(s), full {}, {} pyramid build(s), {} blur(s), {}\n",
                                         context,
                                         work.frame.paintRegionRects,
                                         work.frame.paintRegionFull,
                                         work.popups.backdropPyramidBuilds,
                                         work.popups.backdropSurfaceBlurs,
                                         Describe(difference));
                Check(work.popups.backdropCaptures == 0u, "W5.12: a region frame reads no screen");
                Check(work.popups.backdropPyramidBuilds <= 1u, "W5.12: a region frame builds at most one pyramid");
                Check(difference.pixels == 0u, "W5.12: a region frame under a blurred surface equals the whole frame");
                if (work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u)
                    ++regions;
                if (work.popups.backdropSurfaceBlurs != 0u)
                    ++grown;
            }
    // Review F: content that changes BEHIND a pane, in a region frame, with a second pane elsewhere. A color marker painted
    // before the panes toggles under the first pane; its region grows to that pane's read extent (and stays a region), so the
    // region frame blurs the first pane alone, where the whole frame blurs both: the frame must be partial and blurred, show the
    // change, and equal the whole frame of the same state.
    size_t partialAndBlurred = 0u;
    for (const DxUi::OverlayMaterial material : {DxUi::OverlayMaterial::Mica, DxUi::OverlayMaterial::Acrylic})
        for (const UINT dpi : {96u, 144u})
        {
            constexpr D2D1_SIZE_U kViewDip = {1200u, 800u};
            DxUi::EmbeddedHost view;
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "behind-pane region graphics");
            Hr(view.Attach(std::move(graphics), StoppedTestClock()), "behind-pane region view");
            const DxUi::ThemePalette theme = MakeTheme(material, true);
            view.Controls().SetTheme(theme);
            auto root    = std::make_unique<DxUi::Panel>();
            auto* marker = root->AddChild<ColorMarker>(); // painted before the panes: it lies behind the first one
            marker->SetBounds(D2D1::RectF(380.0f, 100.0f, 460.0f, 170.0f));
            auto* probe = root->AddChild<DeclaredPopupSurfaceProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewDip.width), static_cast<float>(kViewDip.height)));
            probe->inner.material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
            probe->inner.shadowTarget = DxUi::PopupShadowTarget::OverContent; // stripes at x < 320 DIP, clear of the marker
            probe->inner.liveBackdrop = true;
            probe->inner.rect         = D2D1::RectF(340.0f, 60.0f, 560.0f, 260.0f);
            probe->inner.secondRect   = D2D1::RectF(900.0f, 560.0f, 1120.0f, 760.0f);
            view.Controls().SetRoot(std::move(root));
            const UINT widthPx  = static_cast<UINT>(MulDiv(static_cast<int>(kViewDip.width), static_cast<int>(dpi), 96));
            const UINT heightPx = static_cast<UINT>(MulDiv(static_cast<int>(kViewDip.height), static_cast<int>(dpi), 96));
            const auto frame    = [&](WorkCounters* counters)
            {
                const WorkCounterScope scope;
                Hr(view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "behind-pane region frame");
                if (counters)
                    *counters = scope.Delta();
                DxUi::WindowHostBitmapCapture surface;
                Hr(view.DebugReadSurfaceForTest(surface), "behind-pane region read");
                return std::move(surface.bgraPixels);
            };
            view.Controls().Invalidate();
            static_cast<void>(frame(nullptr));
            view.Controls().Invalidate();
            const std::vector<uint8_t> untoggled = frame(nullptr); // a whole frame of both panes
            marker->Toggle(view.Controls());
            WorkCounters work{};
            const std::vector<uint8_t> region = frame(&work);
            view.Controls().Invalidate();
            const std::vector<uint8_t> whole = frame(nullptr);
            const PixelDifference difference = Difference(whole, region, widthPx);
            const RECT firstPanePx           = RECT{MulDiv(340, static_cast<int>(dpi), 96),
                                                    MulDiv(60, static_cast<int>(dpi), 96),
                                                    MulDiv(560, static_cast<int>(dpi), 96),
                                                    MulDiv(260, static_cast<int>(dpi), 96)};
            const size_t shown               = DifferenceInside(untoggled, region, widthPx, firstPanePx);
            const bool partial               = work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u;
            std::cout << std::format("  surface backdrop, change behind a pane in a region frame, {} at {} DPI: partial {}, {} blur(s), {} build(s) of {} "
                                     "pixels, {} pixel(s) changed under the pane; against the whole frame: {}\n",
                                     MaterialName(material),
                                     dpi,
                                     partial,
                                     work.popups.backdropSurfaceBlurs,
                                     work.popups.backdropPyramidBuilds,
                                     work.popups.backdropPyramidPixels,
                                     shown,
                                     Describe(difference));
            Check(partial && work.popups.backdropSurfaceBlurs != 0u, "W5.12: a change behind a pane repaints a region that blurs the pane");
            Check(shown != 0u, "W5.12: the region frame shows the change behind the pane through its blur");
            Check(difference.pixels == 0u, "W5.12: a region frame with a change behind a blurred pane equals the whole frame");
            if (partial && work.popups.backdropSurfaceBlurs != 0u)
                ++partialAndBlurred;
            view.Detach();
        }
    const FrameVerifier::Totals after = FrameVerifier::Read();
    Check(after.mismatches == before.mismatches, "W5.12: the paint-region verifier finds no mismatch over a blurred surface");
    Check(regions != 0u && grown != 0u && partialAndBlurred != 0u,
          "W5.12: the cases include region frames, frames that blur the surface, and frames that are both");
    std::cout << std::format("PASS surface backdrop region frames equal whole frames (12 cases: {} partial region frames, {} with a blur; 4 changes "
                             "behind a pane with a second pane elsewhere: {} partial and blurred); verifier {} frames, {} mismatches\n",
                             regions,
                             grown,
                             partialAndBlurred,
                             after.verified - before.verified,
                             after.mismatches - before.mismatches);
}

// Review N1 (the conductor's decision, replacing the plan's "at most one pyramid build per frame across disjoint panes"): a pane
// copies its own read extent and nothing more, so the work of a frame is bounded by the panes' own areas. Two disjoint panes:
// the pixels copied from the target in a frame are those the two panes copy alone in fresh views (at most the sum of their read
// extents), and each pane's pixels equal those of the same pane alone in a fresh view. A steady frame makes no bitmap, effect
// or context.
__declspec(noinline) inline void TestSurfaceBackdropPanesCopyOnlyTheirOwnExtents(GraphicsFixture& gpu)
{
    constexpr D2D1_RECT_F kFirst = {40.0f, 32.0f, 280.0f, 232.0f}, kSecond = {480.0f, 400.0f, 700.0f, 600.0f};
    for (const UINT dpi : {96u, 144u})
    {
        const UINT widthPx  = static_cast<UINT>(MulDiv(900, static_cast<int>(dpi), 96));
        const UINT heightPx = static_cast<UINT>(MulDiv(700, static_cast<int>(dpi), 96));
        // A view of `first` (and `second`, when given); its third whole frame, the pixels it copied and the work it did.
        const auto paint = [&](D2D1_RECT_F first, std::optional<D2D1_RECT_F> second, WorkCounters& work)
        {
            DxUi::EmbeddedHost view;
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "own extents graphics");
            Hr(view.Attach(std::move(graphics), StoppedTestClock()), "own extents view");
            const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
            view.Controls().SetTheme(theme);
            auto root   = std::make_unique<DxUi::Panel>();
            auto* probe = root->AddChild<PopupSurfaceProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 900.0f, 700.0f));
            probe->material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
            probe->liveBackdrop = true;
            probe->rect         = first;
            probe->secondRect   = second; // Acrylic reads about 136 DIP around a pane: the two read extents stay disjoint
            view.Controls().SetRoot(std::move(root));
            for (int index = 0; index < 2; ++index)
            {
                view.Controls().Invalidate();
                Hr(view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "own extents warm frame");
            }
            view.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "own extents frame");
            work = scope.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(view.DebugReadSurfaceForTest(surface), "own extents read");
            view.Detach();
            return std::move(surface.bgraPixels);
        };
        WorkCounters both{}, firstAlone{}, secondAlone{};
        const std::vector<uint8_t> pixels       = paint(kFirst, kSecond, both);
        const std::vector<uint8_t> firstPixels  = paint(kFirst, std::nullopt, firstAlone);
        const std::vector<uint8_t> secondPixels = paint(kSecond, std::nullopt, secondAlone);
        const auto devicePx                     = [dpi](const D2D1_RECT_F& rect)
        {
            return RECT{MulDiv(static_cast<int>(rect.left), static_cast<int>(dpi), 96),
                        MulDiv(static_cast<int>(rect.top), static_cast<int>(dpi), 96),
                        MulDiv(static_cast<int>(rect.right), static_cast<int>(dpi), 96),
                        MulDiv(static_cast<int>(rect.bottom), static_cast<int>(dpi), 96)};
        };
        const size_t firstDiffers  = DifferenceInside(firstPixels, pixels, widthPx, devicePx(kFirst));
        const size_t secondDiffers = DifferenceInside(secondPixels, pixels, widthPx, devicePx(kSecond));
        const uint64_t ownSum      = firstAlone.popups.backdropPyramidPixels + secondAlone.popups.backdropPyramidPixels;
        std::cout << std::format("  two disjoint panes at {} DPI: {} build(s) of {} pixels (alone: {} and {}, sum {}), {} blur(s), {} bitmaps made; "
                                 "against each pane alone: {} and {} pixel(s) differ\n",
                                 dpi,
                                 both.popups.backdropPyramidBuilds,
                                 both.popups.backdropPyramidPixels,
                                 firstAlone.popups.backdropPyramidPixels,
                                 secondAlone.popups.backdropPyramidPixels,
                                 ownSum,
                                 both.popups.backdropSurfaceBlurs,
                                 both.resources.bitmap.created,
                                 firstDiffers,
                                 secondDiffers);
        Check(both.popups.backdropSurfaceBlurs == 2u && both.popups.backdropPyramidBuilds == 2u && both.popups.backdropCaptures == 0u,
              "N1: each pane copies and blurs its own extent; nothing is captured");
        Check(firstAlone.popups.backdropPyramidBuilds == 1u && secondAlone.popups.backdropPyramidBuilds == 1u, "a pane alone builds once");
        Check(both.popups.backdropPyramidPixels <= ownSum, "N1: a frame copies at most the sum of its panes' own read extents");
        Check(firstDiffers == 0u && secondDiffers == 0u, "N1: each pane equals the same pane alone in a fresh view");
        Check(both.resources.bitmap.created == 0u && both.resources.effect.created == 0u && both.resources.deviceContext.created == 0u,
              "W5.12: a steady frame reuses the retained scratch, effects and context");
    }
    std::cout << "PASS surface backdrop: panes copy only their own extents, and each equals itself alone\n";
}

// High Contrast: the solid themed fill, no blur, no pyramid.
__declspec(noinline) inline void TestSurfaceBackdropHighContrast(GraphicsFixture& gpu)
{
    std::array<std::vector<uint8_t>, 2u> frames;
    for (size_t index = 0u; index < frames.size(); ++index)
    {
        const DxUi::OverlayMaterial material = index == 0u ? DxUi::OverlayMaterial::Acrylic : DxUi::OverlayMaterial::Solid;
        ComboView combo(gpu.device.get(), material, 96u);
        DxUi::ThemePalette theme = combo.view.Controls().GetTheme();
        theme.highContrast       = true;
        combo.view.Controls().SetTheme(theme);
        static_cast<void>(combo.Frame(false));
        static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
        WorkCounters work{};
        frames[index] = combo.Frame(false, &work);
        Check(work.popups.backdropPyramidBuilds == 0u && work.popups.backdropSurfaceBlurs == 0u && work.popups.backdropCaptures == 0u &&
                  work.popups.backdropBlurPasses == 0u,
              "W5.12: under High Contrast the list draws no blur");
    }
    Check(Difference(frames[0], frames[1], 400u).pixels == 0u, "W5.12: under High Contrast an Acrylic list draws the Solid list's pixels");
    std::cout << "PASS surface backdrop under High Contrast: no pyramid, no blur, the Solid pixels\n";
}

// W5.3: the list follows its ComboBox's render transform (scaled and moved, then rotated); its blur reads the surface where the
// list is. Under a rotation the read extent is the rotated surface's bounding box, the blur is isotropic, and the rotated
// surface's geometry clips it: a changed frame equals a fresh view opened over the changed content (review F).
__declspec(noinline) inline void TestSurfaceBackdropUnderTransform(GraphicsFixture& gpu)
{
    constexpr std::wstring_view kChanged = L"Changed content behind a transformed list";
    struct Case
    {
        const char* name;
        D2D1_MATRIX_3X2_F transform;
    };
    for (const Case& config : {Case{"scaled and moved", D2D1::Matrix3x2F::Scale(1.25f, 1.25f) * D2D1::Matrix3x2F::Translation(-6.0f, 10.0f)},
                               Case{"rotated 8 degrees", D2D1::Matrix3x2F::Rotation(8.0f, D2D1::Point2F(120.0f, 40.0f))}})
    {
        const auto open = [&](ComboView& combo, bool changed)
        {
            combo.combo->SetRenderTransform(config.transform);
            if (changed)
                combo.label->SetText(std::wstring(kChanged));
            static_cast<void>(combo.Frame(false));
            static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
            return combo.Frame(false);
        };
        ComboView combo(gpu.device.get(), DxUi::OverlayMaterial::Acrylic, 144u);
        const std::vector<uint8_t> opened = open(combo, false);
        combo.label->SetText(std::wstring(kChanged));
        WorkCounters work{};
        const std::vector<uint8_t> changed = combo.Frame(false, &work);
        ComboView fresh(gpu.device.get(), DxUi::OverlayMaterial::Acrylic, 144u);
        const std::vector<uint8_t> reference = open(fresh, true);
        const PixelDifference difference     = Difference(reference, changed, combo.WidthPx());
        std::cout << std::format("  {} list: {} blur(s), {} pixel(s) changed by the text; against a fresh view: {}\n",
                                 config.name,
                                 work.popups.backdropSurfaceBlurs,
                                 Difference(opened, changed, combo.WidthPx()).pixels,
                                 Describe(difference));
        Check(work.popups.backdropPyramidBuilds == 1u && work.popups.backdropSurfaceBlurs == 1u, "W5.12: a transformed list blurs the surface once");
        Check(difference.pixels == 0u, "W5.12: a transformed list shows the changed content behind it in the same frame");
    }
    std::cout << "PASS surface backdrop under a W5.3 transform (scaled and moved; rotated): the change behind the list shows in the same frame\n";
}

[[nodiscard]] inline size_t SurfaceBackdropRow(DxUi::ControlHost& host, uint64_t* bytes = nullptr)
{
    std::vector<DxUi::RetainedCacheCount> counts;
    DxUi::RetainedCacheAccess::Count(host, counts);
    for (const DxUi::RetainedCacheCount& count : counts)
        if (count.name == "ControlHost._surfaceBackdropCache")
        {
            if (bytes)
                *bytes = count.residentBytes;
            return count.entries;
        }
    Check(false, "the registry has the surface backdrop row");
    return 0u;
}

// The retained scratch: counted while a list is open, within its bound, dropped by the registry, released at the end of the
// frame that closes the list (review N6).
__declspec(noinline) inline void TestSurfaceBackdropScratchBound(GraphicsFixture& gpu)
{
    constexpr uint64_t kBound = DxUi::SurfaceBackdropCache::kMaxResidentBytes;
    for (const UINT dpi : kDpis)
    {
        ComboView combo(gpu.device.get(), DxUi::OverlayMaterial::Acrylic, dpi);
        static_cast<void>(combo.Frame(false));
        Check(SurfaceBackdropRow(combo.view.Controls()) == 0u, "no scratch before a blurred surface paints");
        static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
        const std::vector<uint8_t> open = combo.Frame(false);
        uint64_t bytes                  = 0u;
        const size_t entries            = SurfaceBackdropRow(combo.view.Controls(), &bytes);
        std::cout << std::format("  surface backdrop scratch at {} DPI: {} entries, {} bytes (bound {})\n", dpi, entries, bytes, kBound);
        Check(entries != 0u && bytes != 0u && bytes <= kBound, "W5.12: the open list's scratch is counted and within its bound");
        combo.view.Controls().DebugDropRetainedStateForTest();
        Check(SurfaceBackdropRow(combo.view.Controls()) == 0u, "the registry drops the scratch");
        RequireSame(open, combo.Frame(false), std::format("surface backdrop at {} DPI, after the registry drop", dpi));
        static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_ESCAPE, 0u));
        static_cast<void>(combo.Frame(false));
        Check(SurfaceBackdropRow(combo.view.Controls()) == 0u, "N6: the scratch is released at the end of the frame that closes the list");
    }
    // Review M3: large views. One pane in a view at 96 DPI, moved frame after frame: a small pane in a 1920 by 1080 view copies
    // what it reads, not the whole view; in a 4K view a landscape pane, then a portrait one, then landscape again (the scratch
    // never takes the square of both), then a pane whose read extent alone exceeds the bound (no blur, nothing over the bound).
    struct Step
    {
        const char* name;
        D2D1_RECT_F rect;
        bool blurs;
    };
    struct Large
    {
        D2D1_SIZE_U viewPx;
        std::vector<Step> steps;
    };
    const std::array<Large, 2u> larges{Large{D2D1::SizeU(1920u, 1080u), {Step{"a small pane", D2D1::RectF(100.0f, 100.0f, 300.0f, 250.0f), true}}},
                                       Large{D2D1::SizeU(3840u, 2160u),
                                             {Step{"landscape", D2D1::RectF(100.0f, 100.0f, 3700.0f, 700.0f), true},
                                              Step{"portrait", D2D1::RectF(1500.0f, 100.0f, 2100.0f, 2060.0f), true},
                                              Step{"landscape again", D2D1::RectF(100.0f, 1300.0f, 3700.0f, 1900.0f), true},
                                              Step{"over the bound", D2D1::RectF(40.0f, 40.0f, 3800.0f, 2120.0f), false}}}};
    for (const Large& large : larges)
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "large scratch graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "large scratch view");
        const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
        view.Controls().SetTheme(theme);
        auto root   = std::make_unique<DxUi::Panel>();
        auto* probe = root->AddChild<PopupSurfaceProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(large.viewPx.width), static_cast<float>(large.viewPx.height)));
        probe->material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
        probe->liveBackdrop = true;
        view.Controls().SetRoot(std::move(root));
        for (const Step& step : large.steps)
        {
            probe->rect = step.rect;
            view.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(view.Prepare(large.viewPx.width, large.viewPx.height, 96.0f), "large scratch frame");
            const WorkCounters work = scope.Delta();
            uint64_t bytes          = 0u;
            static_cast<void>(SurfaceBackdropRow(view.Controls(), &bytes));
            std::cout << std::format("  surface backdrop scratch, {}x{} view, {}: {} blur(s), {} copied pixels, {} bytes (bound {})\n",
                                     large.viewPx.width,
                                     large.viewPx.height,
                                     step.name,
                                     work.popups.backdropSurfaceBlurs,
                                     work.popups.backdropPyramidPixels,
                                     bytes,
                                     kBound);
            Check(bytes <= kBound, "M3: the scratch stays within its stated bound in a large view, whatever the panes' shapes");
            Check((work.popups.backdropSurfaceBlurs == 1u) == step.blurs, "M3: a pane blurs when its extent is within the bound, not when it exceeds it");
            if (large.viewPx.width == 1920u)
                Check(work.popups.backdropPyramidPixels * 4u < uint64_t(large.viewPx.width) * large.viewPx.height &&
                          bytes < DxUi::SurfaceBackdropCache::kMaxCopyBytes / 4u,
                      "M3: the first blurred frame copies what the pane reads, not the whole view");
        }
        view.Detach();
    }
    std::cout << "PASS surface backdrop scratch: counted, bounded (also in large views and after a change of shape), dropped by the "
                 "registry, released after the list closes\n";
}

// A PaintTransientSurface backdrop without a capture blurs the view's surface, and follows the content under it. The label
// lies entirely under the surface (review F: a label reaching past it changed pixels outside the surface, which a broken blur
// changes too): its new text changes pixels only inside the surface, and the frame equals a fresh view showing that text.
__declspec(noinline) inline void TestTransientSurfaceBlursViewSurface(GraphicsFixture& gpu)
{
    constexpr D2D1_RECT_F kSurfaceDip  = {40.0f, 30.0f, 280.0f, 150.0f}; // TransientProbe's surface
    constexpr std::wstring_view kFirst = L"Content under it", kSecond = L"Other text, changed";
    struct View
    {
        View()                       = default;
        ~View()                      = default;
        View(const View&)            = delete;
        View& operator=(const View&) = delete;
        View(View&&)                 = delete;
        View& operator=(View&&)      = delete;
        DxUi::EmbeddedHost host;
        DxUi::Label* label    = nullptr;
        TransientProbe* probe = nullptr;
        WorkCounters work{};
        void Open(GraphicsFixture& fixture, std::wstring_view text)
        {
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(fixture.device.get(), graphics), "transient live graphics");
            Hr(host.Attach(std::move(graphics), StoppedTestClock()), "transient live view");
            host.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
            auto root = std::make_unique<DxUi::Panel>();
            label     = root->AddChild<DxUi::Label>(std::wstring(text));
            probe     = root->AddChild<TransientProbe>();
            label->SetBounds(D2D1::RectF(60.0f, 75.0f, 260.0f, 115.0f)); // entirely inside the surface (40,30)-(280,150)
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
            probe->fillBackground = false;
            host.Controls().SetRoot(std::move(root));
        }
        [[nodiscard]] std::vector<uint8_t> Frame()
        {
            host.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(host.Prepare(320u, 200u, 96.0f), "transient live frame");
            work = scope.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(host.DebugReadSurfaceForTest(surface), "transient live read");
            return std::move(surface.bgraPixels);
        }
    };
    View view;
    view.Open(gpu, kFirst);
    static_cast<void>(view.Frame());
    const std::vector<uint8_t> first = view.Frame();
    Check(view.work.popups.backdropSurfaceBlurs == 1u && view.work.popups.backdropCaptures == 0u && ! view.probe->backdrop.HasCapture(),
          "W5.12: a transient surface without a capture blurs the view's surface");
    view.label->SetText(std::wstring(kSecond));
    const std::vector<uint8_t> second = view.Frame();
    const size_t changed              = Difference(first, second, 320u).pixels;
    const size_t inside               = DifferenceInside(first, second, 320u, RECT{40, 30, 280, 150});
    View fresh;
    fresh.Open(gpu, kSecond);
    static_cast<void>(fresh.Frame());
    const PixelDifference againstFresh = Difference(fresh.Frame(), second, 320u);
    std::cout << std::format("  transient surface over changed text: {} pixel(s) changed, {} inside the surface ({},{})-({},{}); against a fresh "
                             "view: {}\n",
                             changed,
                             inside,
                             kSurfaceDip.left,
                             kSurfaceDip.top,
                             kSurfaceDip.right,
                             kSurfaceDip.bottom,
                             Describe(againstFresh));
    Check(changed != 0u && inside == changed && view.work.popups.backdropPyramidBuilds == 1u,
          "W5.12: text changed under the surface changes pixels inside the surface only");
    Check(againstFresh.pixels == 0u, "W5.12: the transient surface's blur follows the content under it in the same frame");
    view.host.Detach();
    fresh.host.Detach();
    std::cout << "PASS transient surface without a capture blurs the view's surface and follows its content\n";
}

// Review H1: a pane reads what was painted before it, after an earlier pane's copy (each pane copies its own extent). A transient
// surface paints first in the tree (its pane copies the surface), a label is painted after it, and the open ComboBox list over
// that label (the overlay pass) must show the label blurred: its pixels equal those of the same view without the transient
// surface, and a region frame (the label's text changed) equals the whole frame of the same state.
__declspec(noinline) inline void TestSurfaceBackdropContentPaintedAfterACopy(GraphicsFixture& gpu)
{
    constexpr UINT kViewWidthDip = 900u, kViewHeightDip = 700u;
    for (const UINT dpi : {96u, 144u})
    {
        struct View
        {
            View()                       = default;
            ~View()                      = default;
            View(const View&)            = delete;
            View& operator=(const View&) = delete;
            View(View&&)                 = delete;
            View& operator=(View&&)      = delete;
            DxUi::EmbeddedHost view;
            DxUi::Label* label    = nullptr;
            DxUi::ComboBox* combo = nullptr;
        };
        const auto make = [&](View& v, bool withSurface)
        {
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "painted-after graphics");
            Hr(v.view.Attach(std::move(graphics), StoppedTestClock()), "painted-after view");
            v.view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
            auto root = std::make_unique<DxUi::Panel>();
            if (withSurface)
            {
                TransientProbe* const probe = root->AddChild<TransientProbe>(); // its surface lies at (40,30)-(280,150)
                probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
                probe->fillBackground = false;
            }
            v.label = root->AddChild<DxUi::Label>(L"Painted after the transient surface, under the list");
            v.label->SetBounds(D2D1::RectF(520.0f, 340.0f, 860.0f, 480.0f));
            v.combo = root->AddChild<DxUi::ComboBox>();
            std::vector<DxUi::ComboBox::Item> items;
            for (int index = 0; index < 6; ++index)
                items.push_back({std::format(L"Item {}", index), std::format(L"Item {}", index)});
            v.combo->SetItems(std::move(items));
            v.combo->SetBounds(D2D1::RectF(520.0f, 300.0f, 840.0f, 332.0f));
            v.view.Controls().SetRoot(std::move(root));
        };
        const UINT widthPx  = static_cast<UINT>(MulDiv(static_cast<int>(kViewWidthDip), static_cast<int>(dpi), 96));
        const UINT heightPx = static_cast<UINT>(MulDiv(static_cast<int>(kViewHeightDip), static_cast<int>(dpi), 96));
        const auto frame    = [&](View& v, bool whole, WorkCounters* work = nullptr)
        {
            if (whole)
                v.view.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(v.view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "painted-after frame");
            if (work)
                *work = scope.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(v.view.DebugReadSurfaceForTest(surface), "painted-after read");
            return std::move(surface.bgraPixels);
        };
        View with, without;
        make(with, true);
        make(without, false);
        for (View* v : {&with, &without})
        {
            static_cast<void>(frame(*v, true));
            static_cast<void>(v->combo->OnKeyDown(v->view.Controls(), VK_F4, 0u));
            Check(v->combo->IsPopupOpen(), "F4 opens the list");
        }
        // Right of and below the transient surface, its shadow and its blur's drawing: the label and the list.
        const RECT listArea{
            MulDiv(450, static_cast<int>(dpi), 96), MulDiv(290, static_cast<int>(dpi), 96), static_cast<LONG>(widthPx), static_cast<LONG>(heightPx)};
        // A second whole frame (before review N1 the transient surface's copy then enclosed the list's read extent).
        static_cast<void>(frame(with, true));
        static_cast<void>(frame(without, true));
        WorkCounters work{};
        const std::vector<uint8_t> withWhole    = frame(with, true, &work);
        const std::vector<uint8_t> withoutWhole = frame(without, true);
        const size_t underList                  = DifferenceInside(withWhole, withoutWhole, widthPx, listArea);
        std::cout << std::format("  content painted after a copy, {} DPI: {} pixel(s) of the list's area differ from the view without the transient "
                                 "surface; {} pyramid build(s), {} blur(s)\n",
                                 dpi,
                                 underList,
                                 work.popups.backdropPyramidBuilds,
                                 work.popups.backdropSurfaceBlurs);
        Check(work.popups.backdropSurfaceBlurs == 2u, "both panes blur the surface");
        Check(underList == 0u, "H1: the list shows the label painted after the transient surface's copy");
        with.view.Detach();
        without.view.Detach();

        // A region frame (an open list makes every frame whole, so declared probes stand in for it): pane A, then a marker
        // painted after A's copy, then pane B over the marker. The marker's change repaints a region that grows to B's read
        // extent and not A's: B builds its own copy there. The region frame must equal the whole frame of the same state.
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "painted-after region graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "painted-after region view");
        const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
        view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        auto* a   = root->AddChild<DeclaredPopupSurfaceProbe>();
        a->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));
        a->inner.material     = DxUi::ResolveMenuPopupMaterialForTest(theme);
        a->inner.liveBackdrop = true;
        auto* marker          = root->AddChild<ColorMarker>();
        marker->SetBounds(D2D1::RectF(640.0f, 480.0f, 760.0f, 560.0f));
        auto* b = root->AddChild<DeclaredPopupSurfaceProbe>();
        b->SetBounds(D2D1::RectF(560.0f, 400.0f, 900.0f, 700.0f));
        b->inner.material     = a->inner.material;
        b->inner.liveBackdrop = true;
        b->inner.shadowTarget = DxUi::PopupShadowTarget::OverClearedSurface; // no stripes of its own: the marker is under it
        b->inner.rect         = D2D1::RectF(600.0f, 450.0f, 840.0f, 620.0f); // its read extent stays clear of A's
        view.Controls().SetRoot(std::move(root));
        const auto probeFrame = [&](bool whole, WorkCounters* counters = nullptr)
        {
            if (whole)
                view.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(view.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "painted-after region frame");
            if (counters)
                *counters = scope.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(view.DebugReadSurfaceForTest(surface), "painted-after region read");
            return std::move(surface.bgraPixels);
        };
        static_cast<void>(probeFrame(true));
        static_cast<void>(probeFrame(true));
        marker->Toggle(view.Controls());
        WorkCounters regionWork{};
        const std::vector<uint8_t> region = probeFrame(false, &regionWork);
        WorkCounters wholeWork{};
        const std::vector<uint8_t> whole = probeFrame(true, &wholeWork);
        const PixelDifference difference = Difference(whole, region, widthPx);
        std::cout << std::format("  region frame ({} rect(s), full {}, {} build(s)) against whole frame ({} build(s)): {}\n",
                                 regionWork.frame.paintRegionRects,
                                 regionWork.frame.paintRegionFull,
                                 regionWork.popups.backdropPyramidBuilds,
                                 wholeWork.popups.backdropPyramidBuilds,
                                 Describe(difference));
        Check(regionWork.frame.paintRegionRects != 0u && regionWork.frame.paintRegionFull == 0u && regionWork.popups.backdropSurfaceBlurs != 0u,
              "the marker's change paints a region frame with a blurred pane");
        Check(difference.pixels == 0u, "H1: the region frame equals the whole frame of the same state");
        view.Detach();
    }
    std::cout << "PASS surface backdrop: content painted after a copy reaches a later pane; region frame equals whole frame\n";
}

// Review N1: what a control draws while its paint is still open (a CardPanel's fill, drawn before its children) is drawn
// between two panes too. Transient surface A in one subtree, transient surface B inside a CardPanel whose fill lies under B,
// disjoint read extents, equal factors: two whole frames, then a region frame (a marker inside the card toggles) that encloses
// only B's extent. Every frame equals a fresh view's whole frame of the same state.
__declspec(noinline) inline void TestSurfaceBackdropPaneUnderAnOpenAncestorsFill(GraphicsFixture& gpu)
{
    constexpr UINT kViewWidthDip = 900u, kViewHeightDip = 700u;
    for (const UINT dpi : {96u, 144u})
    {
        struct View
        {
            View()                       = default;
            ~View()                      = default;
            View(const View&)            = delete;
            View& operator=(const View&) = delete;
            View(View&&)                 = delete;
            View& operator=(View&&)      = delete;
            DxUi::EmbeddedHost host;
            ColorMarker* marker = nullptr;
        };
        const UINT widthPx  = static_cast<UINT>(MulDiv(static_cast<int>(kViewWidthDip), static_cast<int>(dpi), 96));
        const UINT heightPx = static_cast<UINT>(MulDiv(static_cast<int>(kViewHeightDip), static_cast<int>(dpi), 96));
        const auto make     = [&](View& v, bool toggled)
        {
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "open-ancestor graphics");
            Hr(v.host.Attach(std::move(graphics), StoppedTestClock()), "open-ancestor view");
            v.host.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
            auto root = std::make_unique<DxUi::Panel>();
            root->AddChild<DxUi::Label>(L"Content under the first surface")->SetBounds(D2D1::RectF(50.0f, 70.0f, 300.0f, 140.0f));
            // Declared, so the end of A's paint notes A's own extent only (an undeclared control notes the whole view).
            auto* const a = root->AddChild<DeclaredTransientProbe>(); // its surface lies at (40,30)-(280,150)
            a->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
            a->inner.fillBackground = false;
            auto* card              = root->AddChild<DxUi::CardPanel>();
            card->SetBounds(D2D1::RectF(440.0f, 330.0f, 900.0f, 700.0f)); // its fill lies under B and its read extent
            auto* const b = card->AddChild<DeclaredTransientProbe>();
            b->SetBounds(D2D1::RectF(440.0f, 330.0f, 900.0f, 700.0f));
            b->inner.fillBackground = false;
            b->inner.surfaceRect    = D2D1::RectF(600.0f, 460.0f, 820.0f, 620.0f); // its read extent stays clear of A's
            v.marker                = card->AddChild<ColorMarker>();               // inside B's read extent, outside A's
            v.marker->SetBounds(D2D1::RectF(470.0f, 640.0f, 530.0f, 690.0f));
            v.host.Controls().SetRoot(std::move(root));
            if (toggled)
                v.marker->Toggle(v.host.Controls());
        };
        const auto frame = [&](View& v, bool whole, WorkCounters* work = nullptr)
        {
            if (whole)
                v.host.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(v.host.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "open-ancestor frame");
            if (work)
                *work = scope.Delta();
            DxUi::WindowHostBitmapCapture surface;
            Hr(v.host.DebugReadSurfaceForTest(surface), "open-ancestor read");
            return std::move(surface.bgraPixels);
        };
        const auto fresh = [&](bool toggled)
        {
            View v;
            make(v, toggled);
            std::vector<uint8_t> pixels = frame(v, true);
            v.host.Detach();
            return pixels;
        };
        const std::vector<uint8_t> freshUntoggled = fresh(false), freshToggled = fresh(true);
        View view;
        make(view, false);
        for (int index = 0; index < 2; ++index)
        {
            WorkCounters work{};
            const PixelDifference difference = Difference(freshUntoggled, frame(view, true, &work), widthPx);
            std::cout << std::format("  pane under an open ancestor's fill, {} DPI, whole frame {}: {} blur(s), {} build(s); against a fresh view: {}\n",
                                     dpi,
                                     index + 1,
                                     work.popups.backdropSurfaceBlurs,
                                     work.popups.backdropPyramidBuilds,
                                     Describe(difference));
            Check(work.popups.backdropSurfaceBlurs == 2u, "both panes blur the surface");
            Check(difference.pixels == 0u, "N1: a pane under an open ancestor's fill equals a fresh whole frame");
        }
        view.marker->Toggle(view.host.Controls());
        WorkCounters regionWork{};
        const PixelDifference difference = Difference(freshToggled, frame(view, false, &regionWork), widthPx);
        std::cout << std::format("  pane under an open ancestor's fill, {} DPI, region frame ({} rect(s), full {}, {} blur(s)); against a fresh view: {}\n",
                                 dpi,
                                 regionWork.frame.paintRegionRects,
                                 regionWork.frame.paintRegionFull,
                                 regionWork.popups.backdropSurfaceBlurs,
                                 Describe(difference));
        Check(regionWork.frame.paintRegionRects != 0u && regionWork.frame.paintRegionFull == 0u && regionWork.popups.backdropSurfaceBlurs == 1u,
              "the marker's change paints a region frame that blurs B alone");
        Check(difference.pixels == 0u, "N1: the region frame equals a fresh whole frame");
        view.host.Detach();
    }
    std::cout << "PASS surface backdrop: a pane under an open ancestor's fill equals a fresh view in whole and region frames\n";
}

// Review N3: a region frame that does not reach an open blurred surface (a caret blinking elsewhere) keeps the surface's
// requested material: it remakes none of its gradients, brushes or shadow. An open Acrylic surface, region frames that
// alternate between a marker far from it and a marker under it, several times: after the first cycle no popup resource is
// made, and every frame equals a whole frame of the same state.
__declspec(noinline) inline void TestSurfaceBackdropRegionFrameElsewhereRemakesNothing(GraphicsFixture& gpu)
{
    for (const UINT dpi : {96u, 144u})
    {
        struct View
        {
            View()                       = default;
            ~View()                      = default;
            View(const View&)            = delete;
            View& operator=(const View&) = delete;
            View(View&&)                 = delete;
            View& operator=(View&&)      = delete;
            DxUi::EmbeddedHost host;
            ColorMarker* under               = nullptr;
            ColorMarker* elsewhere           = nullptr;
            DeclaredPopupSurfaceProbe* probe = nullptr;
        };
        const UINT widthPx  = static_cast<UINT>(MulDiv(900, static_cast<int>(dpi), 96));
        const UINT heightPx = static_cast<UINT>(MulDiv(700, static_cast<int>(dpi), 96));
        const auto make     = [&](View& v)
        {
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "elsewhere graphics");
            Hr(v.host.Attach(std::move(graphics), StoppedTestClock()), "elsewhere view");
            const DxUi::ThemePalette theme = MakeTheme(DxUi::OverlayMaterial::Acrylic, true);
            v.host.Controls().SetTheme(theme);
            auto root = std::make_unique<DxUi::Panel>();
            v.under   = root->AddChild<ColorMarker>(); // painted before the surface, under it
            v.under->SetBounds(D2D1::RectF(380.0f, 100.0f, 460.0f, 170.0f));
            v.elsewhere = root->AddChild<ColorMarker>(); // far from the surface's read extent (a caret blinking elsewhere)
            v.elsewhere->SetBounds(D2D1::RectF(780.0f, 600.0f, 860.0f, 660.0f));
            auto* probe = root->AddChild<DeclaredPopupSurfaceProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 900.0f, 700.0f));
            probe->inner.material      = DxUi::ResolveMenuPopupMaterialForTest(theme);
            probe->inner.solidMaterial = DxUi::ResolveMenuPopupMaterialForTest(MakeTheme(DxUi::OverlayMaterial::Solid, true));
            probe->inner.shadowTarget  = DxUi::PopupShadowTarget::OverContent; // as the ComboBox list (stripes at x < 320 DIP)
            probe->inner.liveBackdrop  = true;
            probe->inner.rect          = D2D1::RectF(340.0f, 60.0f, 560.0f, 260.0f);
            v.probe                    = probe;
            v.host.Controls().SetRoot(std::move(root));
        };
        const auto frame = [&](View& v, bool whole, WorkCounters* work, uint64_t* creations)
        {
            if (whole)
                v.host.Controls().Invalidate();
            const uint64_t createdBefore = DxUi::PopupResourceCreations();
            const WorkCounterScope scope;
            Hr(v.host.Prepare(widthPx, heightPx, static_cast<float>(dpi)), "elsewhere frame");
            if (work)
                *work = scope.Delta();
            if (creations)
                *creations += DxUi::PopupResourceCreations() - createdBefore;
            DxUi::WindowHostBitmapCapture surface;
            Hr(v.host.DebugReadSurfaceForTest(surface), "elsewhere read");
            return std::move(surface.bgraPixels);
        };
        View view, reference;
        make(view);
        make(reference);
        static_cast<void>(frame(view, true, nullptr, nullptr));
        static_cast<void>(frame(view, true, nullptr, nullptr));
        uint64_t afterFirstCycle = 0u;
        size_t partialElsewhere = 0u, partialUnder = 0u, blurredUnder = 0u, differing = 0u;
        for (int cycle = 0; cycle < 4; ++cycle)
            for (ColorMarker* View::* marker : {&View::elsewhere, &View::under})
            {
                (view.*marker)->Toggle(view.host.Controls());
                (reference.*marker)->Toggle(reference.host.Controls());
                WorkCounters work{};
                uint64_t created                 = 0u;
                const size_t paintsBefore        = view.probe->paints;
                const std::vector<uint8_t> shown = frame(view, false, &work, &created);
                if (cycle != 0)
                    afterFirstCycle += created;
                const bool partial = work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u;
                std::cout << std::format("    {} DPI cycle {} {}: partial {}, surface painted {} time(s), {} popup resource(s) made\n",
                                         dpi,
                                         cycle,
                                         marker == &View::elsewhere ? "elsewhere" : "under",
                                         partial,
                                         view.probe->paints - paintsBefore,
                                         created);
                if (marker == &View::elsewhere)
                    partialElsewhere += partial ? 1u : 0u;
                else
                {
                    partialUnder += partial ? 1u : 0u;
                    blurredUnder += work.popups.backdropSurfaceBlurs != 0u ? 1u : 0u;
                }
                const PixelDifference difference = Difference(frame(reference, true, nullptr, nullptr), shown, widthPx);
                if (difference.pixels != 0u)
                {
                    ++differing;
                    std::cerr << std::format("  region frame {} cycle {}, {} DPI, against a whole frame: {}\n",
                                             marker == &View::elsewhere ? "elsewhere" : "under the surface",
                                             cycle,
                                             dpi,
                                             Describe(difference));
                }
            }
        std::cout << std::format("  open Acrylic surface, region frames elsewhere and under it at {} DPI: {} and {} partial of 4 each, {} blurred; "
                                 "{} popup resource(s) made after the first cycle; {} frame(s) differ from a whole frame\n",
                                 dpi,
                                 partialElsewhere,
                                 partialUnder,
                                 blurredUnder,
                                 afterFirstCycle,
                                 differing);
        Check(partialElsewhere == 4u && partialUnder == 4u && blurredUnder == 4u,
              "the markers' changes paint region frames, and those under the surface blur it");
        Check(afterFirstCycle == 0u, "N3: a region frame that does not reach the surface remakes none of its resources");
        Check(differing == 0u, "N3: every region frame equals a whole frame of the same state");
        view.host.Detach();
        reference.host.Detach();
    }
    std::cout << "PASS surface backdrop: region frames elsewhere keep the open surface's material and remake nothing\n";
}

// Review H3: when the blur cannot be made, the overlay is the SOLID surface for that paint, never a translucent fill over
// sharp content. An open ComboBox list whose read extent is over the bound (a 2400 by 2160 pixel view) and one whose copy
// fails (a test seam), and a transient surface whose copy fails, draw exactly the pixels of the Solid material.
__declspec(noinline) inline void TestSurfaceBackdropUnavailableIsSolid(GraphicsFixture& gpu)
{
    struct CopyFailure
    {
        explicit CopyFailure(bool on) noexcept
        {
            DxUi::Detail::SetSurfaceBackdropCopyFailureForTest(on);
        }
        ~CopyFailure()
        {
            DxUi::Detail::SetSurfaceBackdropCopyFailureForTest(false);
        }
        CopyFailure(const CopyFailure&)            = delete;
        CopyFailure& operator=(const CopyFailure&) = delete;
        CopyFailure(CopyFailure&&)                 = delete;
        CopyFailure& operator=(CopyFailure&&)      = delete;
    };
    const auto openList = [&](DxUi::OverlayMaterial material, UINT dpi, bool failCopy, WorkCounters* work)
    {
        ComboView combo(gpu.device.get(), material, dpi);
        static_cast<void>(combo.Frame(false));
        static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
        const CopyFailure failure(failCopy);
        return combo.Frame(false, work);
    };
    for (const auto& [dpi, failCopy, name] : {std::tuple<UINT, bool, const char*>{576u, false, "an extent over the bound (576 DPI)"},
                                              std::tuple<UINT, bool, const char*>{96u, true, "a failed copy (96 DPI)"}})
    {
        WorkCounters work{};
        const std::vector<uint8_t> acrylic = openList(DxUi::OverlayMaterial::Acrylic, dpi, failCopy, &work);
        const std::vector<uint8_t> solid   = openList(DxUi::OverlayMaterial::Solid, dpi, false, nullptr);
        const PixelDifference difference   = Difference(solid, acrylic, static_cast<UINT>(MulDiv(400, static_cast<int>(dpi), 96)));
        std::cout << std::format(
            "  ComboBox list, Acrylic, {}: {} blur(s); against the Solid list: {}\n", name, work.popups.backdropSurfaceBlurs, Describe(difference));
        Check(work.popups.backdropSurfaceBlurs == 0u, "H3: the list draws no blur when it cannot be made");
        Check(difference.pixels == 0u, "H3: a list whose blur cannot be made draws the Solid list's pixels");
    }
    const auto transient = [&](DxUi::OverlayMaterial material, bool failCopy)
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "transient solid graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "transient solid view");
        view.Controls().SetTheme(MakeTheme(material, true));
        auto root = std::make_unique<DxUi::Panel>();
        root->AddChild<DxUi::Label>(L"Content under the transient surface")->SetBounds(D2D1::RectF(50.0f, 70.0f, 300.0f, 140.0f));
        TransientProbe* const probe = root->AddChild<TransientProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        probe->fillBackground = false;
        view.Controls().SetRoot(std::move(root));
        const CopyFailure failure(failCopy);
        Hr(view.Prepare(320u, 200u, 96.0f), "transient solid frame");
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "transient solid read");
        view.Detach();
        return std::move(surface.bgraPixels);
    };
    const PixelDifference transientDifference =
        Difference(transient(DxUi::OverlayMaterial::Solid, false), transient(DxUi::OverlayMaterial::Acrylic, true), 320u);
    std::cout << std::format("  transient surface, Acrylic, a failed copy, against Solid: {}\n", Describe(transientDifference));
    Check(transientDifference.pixels == 0u, "H3: a transient surface whose blur cannot be made draws the Solid surface's pixels");
    std::cout << "PASS surface backdrop unavailable: the overlay is the Solid surface (over the bound, failed copy; list and transient surface)\n";
}

// Reviews L1, N6 and N7: the scratch is released at the end of a frame in which no pane asked for it and whose passes reached
// the read extent of every pane that last did (the pane was repainted over without asking, so it is gone); it is kept through
// region frames elsewhere. A declared transient surface is culled by two region frames far from it: it keeps its scratch, and
// the next frame that repaints it makes no bitmap, effect or context. It then stops drawing (a region frame over it): the
// scratch is gone at the end of that frame, with no other frame.
__declspec(noinline) inline void TestSurfaceBackdropReleasedAfterRegionFrames(GraphicsFixture& gpu)
{
    // A view large enough that the surface's read extent is a small part of it.
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "release graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "release view");
    view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
    auto root   = std::make_unique<DxUi::Panel>();
    auto* under = root->AddChild<ColorMarker>(); // under the surface
    under->SetBounds(D2D1::RectF(60.0f, 60.0f, 120.0f, 100.0f));
    auto* const probe = root->AddChild<DeclaredTransientProbe>(); // its surface lies at (40,30)-(280,150)
    probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    probe->inner.fillBackground = false;
    auto* elsewhere             = root->AddChild<ColorMarker>(); // far from the read extent
    elsewhere->SetBounds(D2D1::RectF(900.0f, 800.0f, 960.0f, 860.0f));
    view.Controls().SetRoot(std::move(root));
    const auto frame = [&](const char* context, WorkCounters* work = nullptr)
    {
        const WorkCounterScope scope;
        Hr(view.Prepare(1200u, 900u, 96.0f), context);
        const WorkCounters delta = scope.Delta();
        if (work)
            *work = delta;
        return delta.frame.paintRegionRects != 0u && delta.frame.paintRegionFull == 0u;
    };
    static_cast<void>(frame("first frame"));
    view.Controls().Invalidate();
    static_cast<void>(frame("second frame"));
    elsewhere->Toggle(view.Controls());
    bool culledPartial = frame("a region frame elsewhere");
    elsewhere->Toggle(view.Controls());
    culledPartial              = frame("another region frame elsewhere") && culledPartial;
    const size_t culledEntries = SurfaceBackdropRow(view.Controls());
    WorkCounters repaint{};
    under->Toggle(view.Controls());
    const bool repaintPartial = frame("the region frame that repaints the surface", &repaint);
    const uint64_t remade     = repaint.resources.bitmap.created + repaint.resources.effect.created + repaint.resources.deviceContext.created;
    probe->SetHidden(view.Controls(), true);
    const bool closePartial    = frame("the frame that stops drawing the surface");
    const size_t closedEntries = SurfaceBackdropRow(view.Controls());
    std::cout << std::format("  surface backdrop: region frames elsewhere partial {}, {} entries kept; the repaint (partial {}) made {} bitmap(s), "
                             "effect(s) or context(s), {} blur(s); the close (partial {}) left {} entries\n",
                             culledPartial,
                             culledEntries,
                             repaintPartial,
                             remade,
                             repaint.popups.backdropSurfaceBlurs,
                             closePartial,
                             closedEntries);
    Check(culledPartial && repaintPartial, "the markers' changes paint region frames");
    Check(culledEntries != 0u, "N7: a surface culled by region frames elsewhere keeps its scratch");
    Check(repaint.popups.backdropSurfaceBlurs != 0u, "the region frame over the surface blurs it");
    Check(remade == 0u, "N7: the frame that repaints a culled surface makes no bitmap, effect or context");
    Check(closedEntries == 0u, "N6: the scratch is released at the end of the frame that stops drawing the last surface");
    view.Detach();
    std::cout << "PASS surface backdrop kept through region frames elsewhere, released at the end of the frame that closes it\n";
}

// Reviews N4 and N5: the frame verifier's reference paint uses a cache of its own, made for that paint and released at its
// end: it neither reads nor writes the frame's. A small transient surface A and a large one B, each culled by region frames
// far from both; then a region frame under A alone. With the verifier on, the resident bytes after that frame are those with
// the verifier off (the reference paint, which draws B too, grows nothing), and no frame of the sequence is a mismatch (the
// reference paint draws the panes the frame shows, whatever the frame's cache holds).
__declspec(noinline) inline void TestSurfaceBackdropVerifierKeepsNothing(GraphicsFixture& gpu)
{
    const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
    const auto restore   = wil::scope_exit([verifying]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(verifying); });
    std::array<uint64_t, 2u> bytes{};
    uint64_t mismatches = 0u, verified = 0u;
    for (const bool verifier : {false, true})
    {
        DxUi::Detail::SetPaintRegionVerificationForTest(verifier);
        const FrameVerifier::Totals before = FrameVerifier::Read();
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "verifier cache graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "verifier cache view");
        view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
        auto root   = std::make_unique<DxUi::Panel>();
        auto* under = root->AddChild<ColorMarker>(); // under A's surface
        under->SetBounds(D2D1::RectF(60.0f, 60.0f, 120.0f, 100.0f));
        auto* const a = root->AddChild<DeclaredTransientProbe>(); // its surface lies at (40,30)-(280,150)
        a->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        a->inner.fillBackground = false;
        auto* const b           = root->AddChild<DeclaredTransientProbe>();
        b->SetBounds(D2D1::RectF(500.0f, 300.0f, 1100.0f, 800.0f));
        b->inner.fillBackground = false;
        b->inner.surfaceRect    = D2D1::RectF(560.0f, 360.0f, 1040.0f, 740.0f);
        auto* elsewhere         = root->AddChild<ColorMarker>(); // far from both read extents
        elsewhere->SetBounds(D2D1::RectF(20.0f, 820.0f, 80.0f, 880.0f));
        view.Controls().SetRoot(std::move(root));
        const auto frame = [&](bool whole)
        {
            if (whole)
                view.Controls().Invalidate();
            const WorkCounterScope scope;
            Hr(view.Prepare(1200u, 900u, 96.0f), "verifier cache frame");
            const WorkCounters work = scope.Delta();
            return work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u;
        };
        static_cast<void>(frame(true));
        static_cast<void>(frame(true));
        elsewhere->Toggle(view.Controls());
        bool partial = frame(false);
        elsewhere->Toggle(view.Controls());
        partial = frame(false) && partial;
        under->Toggle(view.Controls());
        partial = frame(false) && partial;
        static_cast<void>(SurfaceBackdropRow(view.Controls(), &bytes[verifier ? 1u : 0u]));
        const FrameVerifier::Totals after = FrameVerifier::Read();
        std::cout << std::format("  verifier {}: region frames partial {}, {} resident bytes after the frame under A; {} frame(s) verified, {} mismatch(es)\n",
                                 verifier ? "on" : "off",
                                 partial,
                                 bytes[verifier ? 1u : 0u],
                                 after.verified - before.verified,
                                 after.mismatches - before.mismatches);
        Check(partial, "the markers' changes paint region frames");
        if (verifier)
        {
            mismatches = after.mismatches - before.mismatches;
            verified   = after.verified - before.verified;
        }
        view.Detach();
    }
    Check(verified != 0u, "the verifier checked the frames");
    Check(bytes[0] == bytes[1], "N4: the resident bytes after a region frame are the same with the verifier on and off");
    Check(mismatches == 0u, "N5: a pane culled by region frames elsewhere gives the verifier no mismatch");
    std::cout << "PASS surface backdrop: the verifier's reference paint keeps nothing and agrees with culled panes\n";
}

// Review M4 (developer's decision): a pane painted while a layer of a control's render effects is open (an opacity below 1, a
// rounded clip; W5.3) cannot read that layer's content in the target, so it is the Solid surface: a transient surface inside a
// panel at opacity 0.9 over a label draws exactly what the Solid material draws there.
__declspec(noinline) inline void TestSurfaceBackdropInsideALayerIsSolid(GraphicsFixture& gpu)
{
    const auto paint = [&](DxUi::OverlayMaterial material, WorkCounters* work)
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "layer graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "layer view");
        view.Controls().SetTheme(MakeTheme(material, true));
        auto root   = std::make_unique<DxUi::Panel>();
        auto* group = root->AddChild<DxUi::Panel>();
        group->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        group->SetOpacity(0.9f);
        group->AddChild<DxUi::Label>(L"Content under the transient surface")->SetBounds(D2D1::RectF(50.0f, 70.0f, 300.0f, 140.0f));
        TransientProbe* const probe = group->AddChild<TransientProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        probe->fillBackground = false;
        view.Controls().SetRoot(std::move(root));
        const WorkCounterScope scope;
        Hr(view.Prepare(320u, 200u, 96.0f), "layer frame");
        if (work)
            *work = scope.Delta();
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "layer read");
        view.Detach();
        return std::move(surface.bgraPixels);
    };
    WorkCounters work{};
    const std::vector<uint8_t> acrylic = paint(DxUi::OverlayMaterial::Acrylic, &work);
    const PixelDifference difference   = Difference(paint(DxUi::OverlayMaterial::Solid, nullptr), acrylic, 320u);
    std::cout << std::format("  transient surface inside a panel at opacity 0.9, Acrylic: {} layer(s), {} blur(s); against Solid: {}\n",
                             work.frame.renderEffectLayers,
                             work.popups.backdropSurfaceBlurs,
                             Describe(difference));
    Check(work.frame.renderEffectLayers != 0u, "the panel at opacity 0.9 paints in a layer");
    Check(work.popups.backdropSurfaceBlurs == 0u && work.popups.backdropPyramidBuilds == 0u, "M4: a pane inside an open layer reads no copy");
    Check(difference.pixels == 0u, "M4: a pane inside an open layer is the Solid surface");
    std::cout << "PASS surface backdrop inside a layer: the Solid surface\n";
}

// Review N2: a pane is blurred only on the host's own surface and outside every layer the library pushes. During a page
// transition (W5.6) the outgoing page is painted into a snapshot (another target) and the incoming page live under the
// PageHost's opacity layer: a transient surface in either page is the Solid surface, so a frame frozen half-way equals the same
// frame with the Solid material; the first frame after the transition blurs the surface again and equals a fresh view of the
// incoming page at rest.
__declspec(noinline) inline void TestSurfaceBackdropInsidePageTransitionIsSolid(GraphicsFixture& gpu)
{
#if DXUI_ENABLE_DIAGNOSTICS
    constexpr UINT kWidth = 420u, kHeight = 260u;
    const auto makePage = [](std::wstring_view text)
    {
        auto page = std::make_unique<DxUi::Panel>();
        page->AddChild<DxUi::Label>(std::wstring(text))->SetBounds(D2D1::RectF(50.0f, 70.0f, 300.0f, 140.0f));
        auto* const probe = page->AddChild<TransientProbe>(); // its surface lies at (40,30)-(280,150)
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        probe->fillBackground = false;
        return page;
    };
    struct View
    {
        View()                       = default;
        ~View()                      = default;
        View(const View&)            = delete;
        View& operator=(const View&) = delete;
        View(View&&)                 = delete;
        View& operator=(View&&)      = delete;
        DxUi::EmbeddedHost host;
        DxUi::PageHost* pages = nullptr;
    };
    const auto open = [&](View& v, DxUi::OverlayMaterial material, std::wstring_view firstPage = L"The outgoing page, under its surface")
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "page transition graphics");
        Hr(v.host.Attach(std::move(graphics), StoppedTestClock()), "page transition view");
        DxUi::ThemePalette theme = MakeTheme(material, true);
        theme.reducedMotion      = false; // a page change animates
        v.host.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        v.pages   = root->AddChild<DxUi::PageHost>();
        v.pages->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
        v.pages->SetPage(makePage(firstPage));
        v.host.Controls().SetRoot(std::move(root));
    };
    const auto frame = [](View& v, WorkCounters* work = nullptr)
    {
        v.host.Controls().Invalidate();
        const WorkCounterScope scope;
        Hr(v.host.Prepare(kWidth, kHeight, 96.0f), "page transition frame");
        if (work)
            *work = scope.Delta();
        DxUi::WindowHostBitmapCapture surface;
        Hr(v.host.DebugReadSurfaceForTest(surface), "page transition read");
        return std::move(surface.bgraPixels);
    };
    // The frame frozen half-way through the transition, for each material.
    const auto frozen = [&](View& v, DxUi::OverlayMaterial material, WorkCounters* work)
    {
        open(v, material);
        static_cast<void>(frame(v));
        v.pages->SetPage(makePage(L"The incoming page, under its surface"));
        Check(v.pages->HasActiveTransition(), "the page change starts a transition");
        v.pages->DebugFreezeTransitionProgress(0.5f);
        static_cast<void>(frame(v)); // the transition's first painted frame takes the outgoing page's snapshot
        return frame(v, work);
    };
    View acrylic, solid;
    WorkCounters work{};
    const std::vector<uint8_t> acrylicFrozen = frozen(acrylic, DxUi::OverlayMaterial::Acrylic, &work);
    const std::vector<uint8_t> solidFrozen   = frozen(solid, DxUi::OverlayMaterial::Solid, nullptr);
    const bool fromSnapshot                  = acrylic.pages->DebugGetTransitionState(0u).outgoingFromSnapshot;
    const PixelDifference duringDifference   = Difference(solidFrozen, acrylicFrozen, kWidth);
    std::cout << std::format("  transient surfaces in both pages of a frozen transition (outgoing from a snapshot {}), Acrylic: {} blur(s); against "
                             "Solid: {}\n",
                             fromSnapshot,
                             work.popups.backdropSurfaceBlurs,
                             Describe(duringDifference));
    Check(fromSnapshot, "the outgoing page is drawn from its snapshot");
    Check(work.popups.backdropSurfaceBlurs == 0u, "N2: no pane blurs inside a page transition's layer or snapshot");
    Check(duringDifference.pixels == 0u, "N2: a transient surface inside a page transition is the Solid surface");

    // The transition ends: the next frame blurs the surface on the view's own surface again.
    // (The test clock is stopped: reduced motion ends the transition at the next tick.)
    acrylic.pages->DebugUnfreezeTransitionProgress();
    acrylic.host.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
    static_cast<void>(acrylic.pages->Tick(acrylic.host.Controls(), 0u));
    Check(! acrylic.pages->HasActiveTransition(), "the transition ends");
    WorkCounters afterWork{};
    const std::vector<uint8_t> after = frame(acrylic, &afterWork);
    View rest;
    open(rest, DxUi::OverlayMaterial::Acrylic, L"The incoming page, under its surface");
    rest.host.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
    const std::vector<uint8_t> reference  = frame(rest);
    const PixelDifference afterDifference = Difference(reference, after, kWidth);
    std::cout << std::format("  first frame after the transition: {} blur(s); against the incoming page at rest: {}\n",
                             afterWork.popups.backdropSurfaceBlurs,
                             Describe(afterDifference));
    Check(afterWork.popups.backdropSurfaceBlurs == 1u, "N2: after the transition the surface blurs the view again");
    Check(afterDifference.pixels == 0u, "N2: the first frame after the transition equals the incoming page at rest");
    acrylic.host.Detach();
    solid.host.Detach();
    rest.host.Detach();
    std::cout << "PASS surface backdrop inside a page transition: the Solid surface; blurred again after it\n";
#else
    static_cast<void>(gpu);
    std::cout << "SKIP surface backdrop inside a page transition: needs the diagnostics build\n";
#endif
}

// Developer's decision of 7 December 2026: CaptureTransientSurfaceBackdrop is kept for source compatibility and captures
// nothing. Calling it makes no GDI capture, and a transient surface painted with its result equals one painted with a
// backdrop that never had a capture (it blurs the view's own surface).
__declspec(noinline) inline void TestCaptureTransientSurfaceBackdropCapturesNothing(GraphicsFixture& gpu)
{
    DxUi::TransientSurfaceBackdrop captured;
    const WorkCounterScope scope;
    const bool returned     = DxUi::CaptureTransientSurfaceBackdrop(RECT{0, 0, 240, 120}, captured, L"W5.12 test");
    const WorkCounters work = scope.Delta();
    std::cout << std::format(
        "  CaptureTransientSurfaceBackdrop: returned {}, {} GDI capture(s), has a capture {}\n", returned, work.popups.backdropCaptures, captured.HasCapture());
    Check(work.popups.backdropCaptures == 0u && ! captured.HasCapture(), "W5.12: CaptureTransientSurfaceBackdrop makes no GDI capture");
    const auto paint = [&](DxUi::TransientSurfaceBackdrop* source)
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "capture-nothing graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "capture-nothing view");
        view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
        auto root = std::make_unique<DxUi::Panel>();
        root->AddChild<DxUi::Label>(L"Content under the transient surface")->SetBounds(D2D1::RectF(50.0f, 70.0f, 300.0f, 140.0f));
        TransientProbe* const probe = root->AddChild<TransientProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        probe->fillBackground = false;
        if (source)
            probe->backdrop = std::move(*source);
        view.Controls().SetRoot(std::move(root));
        Hr(view.Prepare(320u, 200u, 96.0f), "capture-nothing frame");
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "capture-nothing read");
        view.Detach();
        return std::move(surface.bgraPixels);
    };
    const PixelDifference difference = Difference(paint(nullptr), paint(&captured), 320u);
    Check(difference.pixels == 0u, "W5.12: a surface painted with CaptureTransientSurfaceBackdrop's result equals one without a capture");
    std::cout << "PASS CaptureTransientSurfaceBackdrop captures nothing; its result paints as a backdrop without a capture\n";
}

// What a menu popup window is given (W5.12), read back from DWM on a hidden, never shown window: no focus, nothing on screen.
__declspec(noinline) inline void TestPopupWindowSystemBackdrop()
{
    wil::unique_hwnd window(
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 120, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
    Check(window != nullptr, "a hidden popup window for the system backdrop test");
    const bool applied                   = DxUi::ApplyPopupWindowSystemBackdrop(window.get(), false);
    DWM_SYSTEMBACKDROP_TYPE backdropType = DWMSBT_AUTO;
    DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_DEFAULT;
    const HRESULT typeRead               = DwmGetWindowAttribute(window.get(), DWMWA_SYSTEMBACKDROP_TYPE, &backdropType, sizeof(backdropType));
    const HRESULT cornersRead            = DwmGetWindowAttribute(window.get(), DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    std::cout << std::format("  popup window system backdrop: applied {}, type read 0x{:08X} = {}, corners read 0x{:08X} = {}\n",
                             applied,
                             static_cast<uint32_t>(typeRead),
                             static_cast<int>(backdropType),
                             static_cast<uint32_t>(cornersRead),
                             static_cast<int>(corners));
    Check(applied && SUCCEEDED(typeRead) && backdropType == DWMSBT_TRANSIENTWINDOW,
          "W5.12: a menu popup window takes DWM's transient backdrop (DWMSBT_TRANSIENTWINDOW)");
    Check(SUCCEEDED(cornersRead) && corners == DWMWCP_ROUNDSMALL, "W5.12: DWM rounds the popup window's corners (DWMWCP_ROUNDSMALL)");
    // Review M6: DWM's light or dark mode follows the theme (its backdrop tint and border do), read back on hidden windows.
    for (const bool dark : {true, false})
    {
        wil::unique_hwnd themed(CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 120, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
        Check(themed != nullptr, "a hidden popup window for the dark mode test");
        const bool themedApplied = DxUi::ApplyPopupWindowSystemBackdrop(themed.get(), dark);
        BOOL darkMode            = dark ? FALSE : TRUE;
        const HRESULT darkRead   = DwmGetWindowAttribute(themed.get(), DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
        std::cout << std::format("  popup window, {} theme: applied {}, dark mode read 0x{:08X} = {}\n",
                                 dark ? "dark" : "light",
                                 themedApplied,
                                 static_cast<uint32_t>(darkRead),
                                 darkMode);
        Check(themedApplied && SUCCEEDED(darkRead) && (darkMode != FALSE) == dark, "M6: DWM's dark mode on the popup window is the theme's");
    }
    // Review M6: a refused step (forced; any of the four: dark mode, backdrop, corners, the frame's extension) reports false,
    // and the menu's material is then the Solid one, never its translucent fill over the raw desktop. The visual result is not
    // checked here (it needs a shown window).
    {
        using Step          = DxUi::Detail::PopupWindowBackdropStep;
        bool refusedApplied = false;
        for (const auto& [step, name] : {std::pair{Step::DarkMode, "dark mode"},
                                         std::pair{Step::Backdrop, "backdrop type"},
                                         std::pair{Step::Corners, "corners"},
                                         std::pair{Step::Frame, "frame extension"}})
        {
            wil::unique_hwnd refused(CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 120, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
            DxUi::Detail::SetPopupWindowSystemBackdropFailureForTest(step);
            const auto clear       = wil::scope_exit([]() noexcept { DxUi::Detail::SetPopupWindowSystemBackdropFailureForTest(Step::None); });
            const bool stepApplied = DxUi::ApplyPopupWindowSystemBackdrop(refused.get(), true);
            std::cout << std::format("  popup window, refused {}: applied {}\n", name, stepApplied);
            Check(! stepApplied, "M6: any refused step of the popup window's system backdrop reports false (the popup is Solid)");
            refusedApplied = refusedApplied || stepApplied;
        }
        for (const bool dark : {true, false})
            for (const DxUi::OverlayMaterial material : kMaterials)
            {
                const DxUi::PopupMaterialStyle withoutBackdrop = DxUi::ResolveMenuPopupWindowMaterialForTest(MakeTheme(material, dark), refusedApplied, false);
                const DxUi::PopupMaterialStyle solid = DxUi::ResolveMenuPopupWindowMaterialForTest(MakeTheme(DxUi::OverlayMaterial::Solid, dark), true, false);
                const bool same = withoutBackdrop.baseFill.r == solid.baseFill.r && withoutBackdrop.baseFill.g == solid.baseFill.g &&
                                  withoutBackdrop.baseFill.b == solid.baseFill.b && withoutBackdrop.baseFill.a == solid.baseFill.a &&
                                  withoutBackdrop.glazeTop.a == solid.glazeTop.a && withoutBackdrop.outerBorder.a == solid.outerBorder.a &&
                                  withoutBackdrop.backdropOpacity == solid.backdropOpacity && withoutBackdrop.backdropBlurDip == solid.backdropBlurDip;
                std::cout << std::format("  menu material without DWM's backdrop, {} {}: base fill alpha {:.2f} (Solid {:.2f})\n",
                                         MaterialName(material),
                                         dark ? "dark" : "light",
                                         withoutBackdrop.baseFill.a,
                                         solid.baseFill.a);
                Check(same, "M6: without DWM's backdrop the menu popup's material is the Solid one");
            }
    }
    std::cout << "PASS popup window system backdrop (hidden window, read back from DWM; dark mode; Solid when refused)\n";
}

// W5.12 receipt, not a gate: the GPU time of a frame with an open ComboBox list under Acrylic (the pyramid, the pane's blur
// and its draw) against the same frame under Solid, by D3D11 timestamps around Prepare (the method of Embedded.Tests.
// FrameTiming.h). Run alone: DxUi.EmbeddedTests.exe --measure-surface-backdrop Hardware|Warp. Whole frames, 400 by 360 DIP.
inline int MeasureSurfaceBackdrop(bool hardware)
{
    GraphicsFixture gpu;
    Hr(gpu.Create(! hardware), "surface backdrop measurement device");
    {
        wil::com_ptr_nothrow<IDXGIDevice> dxgi;
        wil::com_ptr_nothrow<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC description{};
        if (SUCCEEDED(gpu.device->QueryInterface(IID_PPV_ARGS(dxgi.put()))) && SUCCEEDED(dxgi->GetAdapter(adapter.put())) &&
            SUCCEEDED(adapter->GetDesc(&description)))
            std::wcout << L"adapter: " << description.Description << L"\n";
    }
    constexpr size_t kWarmup = 20u, kFrames = 200u;
    const auto percentile = [](std::vector<double> values, double p)
    {
        std::sort(values.begin(), values.end());
        return values[static_cast<size_t>(p * static_cast<double>(values.size() - 1u))];
    };
    for (const UINT dpi : kDpis)
    {
        std::array<double, 2u> medians{};
        for (size_t index = 0u; index < 2u; ++index)
        {
            const DxUi::OverlayMaterial material = index == 0u ? DxUi::OverlayMaterial::Solid : DxUi::OverlayMaterial::Acrylic;
            ComboView combo(gpu.device.get(), material, dpi);
            static_cast<void>(combo.Frame(false));
            static_cast<void>(combo.combo->OnKeyDown(combo.view.Controls(), VK_F4, 0u));
            const UINT heightPx = static_cast<UINT>(MulDiv(360, static_cast<int>(dpi), 96));
            wil::com_ptr_nothrow<ID3D11Query> disjoint, begin, end;
            D3D11_QUERY_DESC query{D3D11_QUERY_TIMESTAMP_DISJOINT, 0u};
            Hr(gpu.device->CreateQuery(&query, disjoint.put()), "disjoint query");
            query.Query = D3D11_QUERY_TIMESTAMP;
            Hr(gpu.device->CreateQuery(&query, begin.put()), "begin timestamp");
            Hr(gpu.device->CreateQuery(&query, end.put()), "end timestamp");
            std::vector<double> gpuUs, cpuUs;
            uint64_t pixels = 0u, builds = 0u;
            for (size_t frame = 0u; frame < kWarmup + kFrames; ++frame)
            {
                combo.view.Controls().Invalidate();
                const WorkCounterScope scope;
                gpu.context->Begin(disjoint.get());
                gpu.context->End(begin.get());
                const auto start = std::chrono::steady_clock::now();
                Hr(combo.view.Prepare(combo.WidthPx(), heightPx, static_cast<float>(dpi)), "surface backdrop measured frame");
                const double cpu = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
                gpu.context->End(end.get());
                gpu.context->End(disjoint.get());
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
                while (gpu.context->GetData(disjoint.get(), &data, sizeof(data), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                UINT64 t0 = 0u, t1 = 0u;
                while (gpu.context->GetData(begin.get(), &t0, sizeof(t0), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                while (gpu.context->GetData(end.get(), &t1, sizeof(t1), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                const WorkCounters work = scope.Delta();
                if (frame < kWarmup || data.Disjoint || data.Frequency == 0u)
                    continue;
                gpuUs.push_back(static_cast<double>(t1 - t0) * 1.0e6 / static_cast<double>(data.Frequency));
                cpuUs.push_back(cpu);
                pixels += work.popups.backdropPyramidPixels;
                builds += work.popups.backdropPyramidBuilds;
            }
            Check(! gpuUs.empty(), "surface backdrop measurement has GPU samples");
            medians[index]         = percentile(gpuUs, 0.5);
            const double gpuP90    = percentile(gpuUs, 0.9);
            const double cpuMedian = percentile(cpuUs, 0.5);
            const std::string line =
                std::format("{} DPI {}: {} frames, GPU median {:.1f} us p90 {:.1f} us, CPU (Prepare) median {:.1f} us; {:.2f} pyramid builds "
                            "and {} copied pixels per frame\n",
                            dpi,
                            MaterialName(material),
                            gpuUs.size(),
                            medians[index],
                            gpuP90,
                            cpuMedian,
                            static_cast<double>(builds) / static_cast<double>(gpuUs.size()),
                            pixels / gpuUs.size());
            std::cout << line;
        }
        const std::string difference =
            std::format("{} DPI: Acrylic minus Solid GPU median {:.1f} us (pyramid, blur and draw of one list)\n", dpi, medians[1] - medians[0]);
        std::cout << difference;
    }
    return 0;
}

// Review N8: one Acrylic pane (blur 40 DIP at 96 DPI, so a factor of 8 and a reach of 136 pixels) of 200 by 120 DIP in a view
// whose sides leave 1 pixel past the factor's grid, so a read extent clamped at the right or bottom edge pads 7 columns or rows.
struct PaddingCase
{
    const char* name;
    UINT widthPx;
    UINT heightPx;
    D2D1_RECT_F pane;
    uint64_t copies; // padding copy commands per build: one per column, one per row, then the corner block: one into the
                     // padding run's scratch and one per corner row (49 commands, one per corner pixel, before review N8)
};
inline constexpr std::array<PaddingCase, 4u> kPaddingCases{{
    {"(a) no edge", 801u, 601u, {300.0f, 240.0f, 500.0f, 360.0f}, 0u},
    {"(b) right edge", 801u, 601u, {601.0f, 240.0f, 801.0f, 360.0f}, 7u},
    {"(c) right and bottom edges", 801u, 601u, {601.0f, 481.0f, 801.0f, 601.0f}, 22u},
    {"(c0) right and bottom edges on the grid", 800u, 600u, {600.0f, 480.0f, 800.0f, 600.0f}, 0u},
}};

struct PaddingView
{
    PaddingView(ID3D11Device* device, const PaddingCase& scene) : widthPx(scene.widthPx), heightPx(scene.heightPx)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "padding graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "padding view");
        view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, true));
        auto root          = std::make_unique<DxUi::Panel>();
        DxUi::Label* label = root->AddChild<DxUi::Label>(L"Content under the pane, up to the view's corner");
        label->SetBounds(D2D1::RectF(0.0f, 0.0f, float(widthPx), float(heightPx)));
        TransientProbe* const probe = root->AddChild<TransientProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, float(widthPx), float(heightPx)));
        probe->surfaceRect = scene.pane;
        view.Controls().SetRoot(std::move(root));
    }
    PaddingView(const PaddingView&)            = delete;
    PaddingView& operator=(const PaddingView&) = delete;
    ~PaddingView()
    {
        view.Detach();
    }
    DxUi::EmbeddedHost view;
    UINT widthPx;
    UINT heightPx;
};

// Review N8, pinned: the copy commands a build's padding issues per case (see MeasureSurfaceBackdropPadding for their cost). A
// later change cannot raise the count unseen.
__declspec(noinline) inline void TestSurfaceBackdropEdgePaddingCopies(GraphicsFixture& gpu)
{
    for (const PaddingCase& scene : kPaddingCases)
    {
        PaddingView padding(gpu.device.get(), scene);
        const WorkCounterScope scope;
        Hr(padding.view.Prepare(scene.widthPx, scene.heightPx, 96.0f), "padding frame");
        const WorkCounters work = scope.Delta();
        std::cout << std::format("  surface backdrop {}: {} build(s), {} blur(s), {} padding copies\n",
                                 scene.name,
                                 work.popups.backdropPyramidBuilds,
                                 work.popups.backdropSurfaceBlurs,
                                 work.popups.backdropPaddingCopies);
        Check(work.popups.backdropPyramidBuilds == 1u && work.popups.backdropSurfaceBlurs == 1u, "the pane is blurred from one build");
        Check(work.popups.backdropPaddingCopies == scene.copies,
              "N8: the padding of a build copies whole columns and rows, and the corner block row by row from one padding run");
    }
    std::cout << "PASS surface backdrop edge padding: 0, 7 and 22 copy commands per build (no edge, right, right and bottom)\n";
}

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
// Distinct pixels at the view's right and bottom edges: 16 columns and 16 rows of their own colors and a corner pixel of its own,
// so a padding that repeated any other pixel than the edge's would change the blur beside the corner.
class EdgeSwatch final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        auto* const context  = host.GetDeviceContext();
        const D2D1_RECT_F at = GetBounds(); // placed at the view's origin
        const float width = at.right - at.left, height = at.bottom - at.top;
        for (int index = 0; index < 16; ++index)
        {
            const float step = float(index) / 15.0f;
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(step, 0.2f, 1.0f - step, 1.0f)))
                context->FillRectangle(D2D1::RectF(width - 16.0f + float(index), 0.0f, width - 15.0f + float(index), height), brush);
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(0.9f, step, 0.4f * step, 1.0f)))
                context->FillRectangle(D2D1::RectF(0.0f, height - 16.0f + float(index), width, height - 15.0f + float(index)), brush);
        }
        if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(0.1f, 0.95f, 0.6f, 1.0f)))
            context->FillRectangle(D2D1::RectF(width - 1.0f, height - 1.0f, width, height), brush);
    }
};
#pragma warning(pop)

// Review N8: the corner block copied row by row from the padding run equals, pixel for pixel, the corner copied pixel by pixel
// (as before N8, through a test seam): the frames of case (c), and of (b) and (a), are identical either way.
__declspec(noinline) inline void TestSurfaceBackdropEdgePaddingRunEqualsPixelCopies(GraphicsFixture& gpu)
{
    const auto frame = [&](const PaddingCase& scene, bool refuseRun, uint64_t& copies)
    {
        DxUi::Detail::SetSurfaceBackdropPaddingRunRefusedForTest(refuseRun);
        const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetSurfaceBackdropPaddingRunRefusedForTest(false); });
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "padding pixels graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "padding pixels view");
        view.Controls().SetTheme(MakeTheme(DxUi::OverlayMaterial::Acrylic, false));
        auto root                   = std::make_unique<DxUi::Panel>();
        EdgeSwatch* const swatch    = root->AddChild<EdgeSwatch>();
        TransientProbe* const probe = root->AddChild<TransientProbe>();
        swatch->SetBounds(D2D1::RectF(0.0f, 0.0f, float(scene.widthPx), float(scene.heightPx)));
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, float(scene.widthPx), float(scene.heightPx)));
        probe->surfaceRect = scene.pane;
        view.Controls().SetRoot(std::move(root));
        const WorkCounterScope scope;
        Hr(view.Prepare(scene.widthPx, scene.heightPx, 96.0f), "padding pixels frame");
        copies = scope.Delta().popups.backdropPaddingCopies;
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "padding pixels read");
        view.Detach();
        return std::move(surface.bgraPixels);
    };
    for (const PaddingCase& scene : kPaddingCases)
    {
        uint64_t runCopies = 0u, pixelCopies = 0u;
        const std::vector<uint8_t> withRun = frame(scene, false, runCopies), pixelByPixel = frame(scene, true, pixelCopies);
        size_t differing = withRun.size() == pixelByPixel.size() ? 0u : SIZE_MAX;
        for (size_t index = 0u; differing != SIZE_MAX && index + 3u < withRun.size(); index += 4u)
            differing += std::memcmp(&withRun[index], &pixelByPixel[index], 4u) != 0 ? 1u : 0u;
        std::cout << std::format(
            "  surface backdrop {}: {} padding copies with the run, {} pixel by pixel, {} pixel(s) differ\n", scene.name, runCopies, pixelCopies, differing);
        Check(! withRun.empty() && differing == 0u, "N8: the padding run pads exactly the pixels the per-pixel copies did");
        Check(runCopies == scene.copies && pixelCopies == (scene.copies == 22u ? 63u : scene.copies), "both paths issue their own copy commands");
    }
    std::cout << "PASS surface backdrop edge padding: the padding run draws the frames of the per-pixel copies exactly\n";
}

// Review N8 receipt, not a gate: the time of one frame with one blurred pane per case of kPaddingCases, Release, run alone:
// DxUi.EmbeddedTests.exe --measure-surface-backdrop-padding Hardware|Warp. Each frame repaints whole and builds one pyramid. The
// GPU work counts: each frame is timed on the CPU from before Prepare until the GPU has passed a timestamp issued after it (the
// frame's D2D work, its pyramid copies included, is submitted at the frame's EndDraw and retired before that timestamp), and by
// the GPU's own timestamps around it. Each round times kFrames frames per case, cases interleaved round by round; the result per
// case is the smallest mean over the rounds.
inline int MeasureSurfaceBackdropPadding(bool hardware)
{
    GraphicsFixture gpu;
    Hr(gpu.Create(! hardware), "padding measurement device");
    {
        wil::com_ptr_nothrow<IDXGIDevice> dxgi;
        wil::com_ptr_nothrow<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC description{};
        if (SUCCEEDED(gpu.device->QueryInterface(IID_PPV_ARGS(dxgi.put()))) && SUCCEEDED(dxgi->GetAdapter(adapter.put())) &&
            SUCCEEDED(adapter->GetDesc(&description)))
            std::wcout << L"adapter: " << description.Description << L"\n";
    }
    constexpr size_t kWarmup = 20u, kFrames = 200u, kRounds = 7u;
    wil::com_ptr_nothrow<ID3D11Query> disjoint, begin, end;
    D3D11_QUERY_DESC query{D3D11_QUERY_TIMESTAMP_DISJOINT, 0u};
    Hr(gpu.device->CreateQuery(&query, disjoint.put()), "disjoint query");
    query.Query = D3D11_QUERY_TIMESTAMP;
    Hr(gpu.device->CreateQuery(&query, begin.put()), "begin timestamp");
    Hr(gpu.device->CreateQuery(&query, end.put()), "end timestamp");
    std::vector<std::unique_ptr<PaddingView>> views;
    for (const PaddingCase& scene : kPaddingCases)
        views.push_back(std::make_unique<PaddingView>(gpu.device.get(), scene));
    std::array<double, kPaddingCases.size()> bestWall{}, bestGpu{}, bestCpu{};
    bestWall.fill(1.0e300);
    bestGpu.fill(1.0e300);
    bestCpu.fill(1.0e300);
    std::array<uint64_t, kPaddingCases.size()> copies{}, builds{}, pixels{};
    for (size_t round = 0u; round < kRounds; ++round)
        for (size_t index = 0u; index < kPaddingCases.size(); ++index)
        {
            PaddingView& padding = *views[index];
            double wallSum = 0.0, gpuSum = 0.0, cpuSum = 0.0;
            size_t samples = 0u;
            copies[index] = builds[index] = pixels[index] = 0u;
            for (size_t frame = 0u; frame < kWarmup + kFrames; ++frame)
            {
                padding.view.Controls().Invalidate();
                const WorkCounterScope scope;
                gpu.context->Begin(disjoint.get());
                gpu.context->End(begin.get());
                const auto start = std::chrono::steady_clock::now();
                Hr(padding.view.Prepare(padding.widthPx, padding.heightPx, 96.0f), "padding measured frame");
                const auto prepared = std::chrono::steady_clock::now();
                gpu.context->End(end.get());
                gpu.context->End(disjoint.get());
                UINT64 t0 = 0u, t1 = 0u;
                while (gpu.context->GetData(end.get(), &t1, sizeof(t1), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                const auto retired = std::chrono::steady_clock::now();
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
                while (gpu.context->GetData(disjoint.get(), &data, sizeof(data), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                while (gpu.context->GetData(begin.get(), &t0, sizeof(t0), 0u) == S_FALSE)
                    static_cast<void>(SwitchToThread());
                const WorkCounters work = scope.Delta();
                if (frame < kWarmup || data.Disjoint || data.Frequency == 0u)
                    continue;
                wallSum += std::chrono::duration<double, std::micro>(retired - start).count();
                cpuSum += std::chrono::duration<double, std::micro>(prepared - start).count();
                gpuSum += static_cast<double>(t1 - t0) * 1.0e6 / static_cast<double>(data.Frequency);
                ++samples;
                copies[index] += work.popups.backdropPaddingCopies;
                builds[index] += work.popups.backdropPyramidBuilds;
                pixels[index] += work.popups.backdropPyramidPixels;
            }
            Check(samples != 0u && builds[index] == samples, "each measured frame builds one pyramid");
            bestWall[index] = (std::min)(bestWall[index], wallSum / static_cast<double>(samples));
            bestGpu[index]  = (std::min)(bestGpu[index], gpuSum / static_cast<double>(samples));
            bestCpu[index]  = (std::min)(bestCpu[index], cpuSum / static_cast<double>(samples));
            if (round + 1u == kRounds)
                std::cout << std::format("{}: {} frames x {} rounds, {:.2f} padding copies and {} copied pixels per build; smallest mean per "
                                         "frame: until retired {:.1f} us, GPU {:.1f} us, CPU (Prepare) {:.1f} us\n",
                                         kPaddingCases[index].name,
                                         samples,
                                         kRounds,
                                         static_cast<double>(copies[index]) / static_cast<double>(builds[index]),
                                         pixels[index] / builds[index],
                                         bestWall[index],
                                         bestGpu[index],
                                         bestCpu[index]);
        }
    std::cout << std::format("(c) minus (a): until retired {:+.1f} us, GPU {:+.1f} us, CPU {:+.1f} us\n",
                             bestWall[2] - bestWall[0],
                             bestGpu[2] - bestGpu[0],
                             bestCpu[2] - bestCpu[0]);
    std::cout << std::format("(c) minus (c0), the padding alone: until retired {:+.1f} us, GPU {:+.1f} us, CPU {:+.1f} us\n",
                             bestWall[2] - bestWall[3],
                             bestGpu[2] - bestGpu[3],
                             bestCpu[2] - bestCpu[3]);
    views.clear();
    return 0;
}

inline void Run(GraphicsFixture& gpu)
{
    std::cout << std::unitbuf; // a fail-fast loses buffered output
    const FrameVerifier::Scope verifier;
    TestPopupSurfaceMatchesUncached(gpu);
    TestPopupSurfaceReleases(gpu);
    TestPopupShadowRebakesWhenOnlyTheTargetGrows(gpu);
    TestPopupSurfacesInsideClipAndLayer(gpu);
    TestPopupShadowBakedInARegionFrameIsWhole(gpu);
    TestPopupShadowNotBakedUnderALibraryLayer(gpu);
    TestComboBoxPopupSurface(gpu);
    TestOpenComboBoxDpiChangeCapturesNothing(gpu);
    TestPopupBackdropFollowsContent(gpu);
    TestTransientSurfaceBackdropRetained(gpu);
    TestFx2PopupSurfaceGate(gpu);
    TestPopupBlurRegionFramesEqualWholeFrames(gpu);
    TestSolidShadowRegionFramesEqualWholeFrames(gpu);
    TestPerPaintBlurRegionEvidence(gpu);
    TestSurfaceBackdropRegionFramesEqualWholeFrames(gpu);
    TestSurfaceBackdropPanesCopyOnlyTheirOwnExtents(gpu);
    TestSurfaceBackdropHighContrast(gpu);
    TestSurfaceBackdropUnderTransform(gpu);
    TestSurfaceBackdropScratchBound(gpu);
    TestTransientSurfaceBlursViewSurface(gpu);
    TestSurfaceBackdropContentPaintedAfterACopy(gpu);
    TestSurfaceBackdropPaneUnderAnOpenAncestorsFill(gpu);
    TestSurfaceBackdropRegionFrameElsewhereRemakesNothing(gpu);
    TestSurfaceBackdropUnavailableIsSolid(gpu);
    TestSurfaceBackdropInsideALayerIsSolid(gpu);
    TestSurfaceBackdropInsidePageTransitionIsSolid(gpu);
    TestSurfaceBackdropVerifierKeepsNothing(gpu);
    TestSurfaceBackdropEdgePaddingCopies(gpu);
    TestSurfaceBackdropEdgePaddingRunEqualsPixelCopies(gpu);
    TestSurfaceBackdropReleasedAfterRegionFrames(gpu);
    TestCaptureTransientSurfaceBackdropCapturesNothing(gpu);
    TestPopupWindowSystemBackdrop();
}
} // namespace PopupSurfaceTests
