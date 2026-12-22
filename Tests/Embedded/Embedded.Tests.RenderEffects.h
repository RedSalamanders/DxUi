#pragma once
// Render effects (plan item W5.3; Specs/UI/UI_ControlsAndLayout.md, "Render effects") on the embedded host, WARP. Included
// once from Embedded.Tests.Embedded.cpp after the incremental-parity scene, the performance fixtures, the accessibility
// client and the allocation instrument; uses Check and Hr from there. The Embedded suite runs it, and alone with
// --test-render-effects. The gate:
// - TestOpacityEqualsAnOffscreenGroup (clause 1): a Button (fill, border, text) at opacity 0.5, over a transparent view and over
//   a card, equals exactly the offscreen-group reference: the Button drawn at opacity 1 alone, then that bitmap composited at
//   0.5 over the same backdrop by Direct2D on the same WARP device.
// - TestFx5TenAnimatedOpacities (clause 2): FX5's scene (Samples/ComplexUi/ComplexUiScene.h) with ten cards' opacities in
//   flight: 0 layers created (CreateLayer) and 0 allocations per frame, while every frame pushes the ten layers.
// - TestHitTestingAndUiaBoundsUnderRotationAndScale (clause 3): pointer hit testing through the inverse transform, a clip that
//   limits hits, opacity 0 still hit, a non-invertible transform hit nowhere; UI Automation's bounding rectangles and its
//   element-from-point under the same transforms (the box of the transformed bounds).
// - TestRenderEffectsParity: the "render-effects" oracle script (Support.Tests.RenderEffects.h) on the embedded view, regions on.
// - TestUnseenEffectsLand, TestReducedMotionLandsAtOnce, TestNoOpAssignmentMakesNoInvalidation, TestRoundedClipGeometryIsKept,
//   TestEffectsCostNothingWithout: the rest of the item's clauses and its storage.
// - The review's corrections: the focused oracle scripts (TestParity...: a scaled scrolled ScrollPanel, a slide-in from off the
//   view, nested motion in both tick orders, overlay content under a clip, the clock moving between tick and paint) and one
//   test per finding below them. DXUI_RENDER_EFFECTS_TEST=<name> runs one alone.
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.RenderEffects.h"
#include "Support.Tests.RenderEffectsInput.h"
#include "Support/WorkCounters.h"

#include <d2d1_1.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace RenderEffectsTests
{
using DxUi::PropertyMotion;
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;

constexpr UINT kWidth  = 320u;
constexpr UINT kHeight = 200u;

// An embedded WARP view with a bare Panel root (it paints nothing: the surface is cleared transparent).
struct EffectsView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root = nullptr;
    uint64_t clockMs  = 1'000'000u;

    EffectsView(GraphicsFixture& device, bool reducedMotion = false) : gpu(device)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.3 graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.3 attach");
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reducedMotion;
        view.Controls().SetTheme(theme);
        auto panel = std::make_unique<DxUi::Panel>();
        root       = panel.get();
        view.Controls().SetRoot(std::move(panel));
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
    }
    EffectsView(const EffectsView&)            = delete;
    EffectsView& operator=(const EffectsView&) = delete;
    EffectsView(EffectsView&&)                 = delete;
    EffectsView& operator=(EffectsView&&)      = delete;
    ~EffectsView()                             = default;

    [[nodiscard]] DxUi::ControlHost& Host() noexcept
    {
        return view.Controls();
    }
    void Frame()
    {
        Hr(view.Prepare(kWidth, kHeight), "W5.3 prepare");
    }
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        Frame();
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "W5.3 surface read");
        Check(surface.widthPx == kWidth && surface.heightPx == kHeight, "W5.3 the surface has the view's size");
        return std::move(surface.bgraPixels);
    }
};

// ---- Clause 1: the offscreen-group oracle ----------------------------------------------------------------------------------

// Direct2D on the fixture's WARP device: `backdrop` drawn, then `group` composited at `opacity`, both premultiplied BGRA of
// kWidth x kHeight; the result read back.
[[nodiscard]] std::vector<uint8_t> ComposeReference(GraphicsFixture& gpu,
                                                    const std::vector<uint8_t>& backdrop,
                                                    const std::vector<uint8_t>& group,
                                                    float opacity)
{
    wil::com_ptr_nothrow<ID2D1Factory1> factory;
    Hr(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, factory.put_void()), "W5.3 reference factory");
    wil::com_ptr_nothrow<IDXGIDevice> dxgi;
    Hr(gpu.device->QueryInterface(IID_PPV_ARGS(dxgi.put())), "W5.3 reference DXGI device");
    wil::com_ptr_nothrow<ID2D1Device> device;
    Hr(factory->CreateDevice(dxgi.get(), device.put()), "W5.3 reference device");
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    Hr(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()), "W5.3 reference context");
    context->SetDpi(96.0f, 96.0f);
    const D2D1_PIXEL_FORMAT format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const D2D1_SIZE_U size         = D2D1::SizeU(kWidth, kHeight);
    wil::com_ptr_nothrow<ID2D1Bitmap1> target, backdropBitmap, groupBitmap, readback;
    Hr(context->CreateBitmap(size, nullptr, 0u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format), target.put()), "W5.3 reference target");
    Hr(context->CreateBitmap(size, backdrop.data(), kWidth * 4u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, format), backdropBitmap.put()),
       "W5.3 reference backdrop");
    Hr(context->CreateBitmap(size, group.data(), kWidth * 4u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, format), groupBitmap.put()),
       "W5.3 reference group");
    Hr(context->CreateBitmap(
           size, nullptr, 0u, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format), readback.put()),
       "W5.3 reference readback");
    context->SetTarget(target.get());
    context->BeginDraw();
    context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    const D2D1_RECT_F whole = D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight));
    context->DrawBitmap(backdropBitmap.get(), whole, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    context->DrawBitmap(groupBitmap.get(), whole, opacity, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    Hr(context->EndDraw(), "W5.3 reference draw");
    context->SetTarget(nullptr);
    const D2D1_POINT_2U origin = D2D1::Point2U();
    const D2D1_RECT_U all      = D2D1::RectU(0u, 0u, kWidth, kHeight);
    Hr(readback->CopyFromBitmap(&origin, target.get(), &all), "W5.3 reference copy");
    D2D1_MAPPED_RECT mapped{};
    Hr(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "W5.3 reference map");
    std::vector<uint8_t> pixels(static_cast<size_t>(kWidth) * kHeight * 4u);
    for (UINT row = 0u; row < kHeight; ++row)
        std::memcpy(&pixels[static_cast<size_t>(row) * kWidth * 4u], mapped.bits + static_cast<size_t>(row) * mapped.pitch, kWidth * 4u);
    Hr(readback->Unmap(), "W5.3 reference unmap");
    return pixels;
}

struct PixelDifference
{
    size_t pixels      = 0u;
    int largestChannel = 0;
};

[[nodiscard]] PixelDifference Compare(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) noexcept
{
    PixelDifference difference;
    for (size_t offset = 0u; offset + 4u <= a.size() && offset + 4u <= b.size(); offset += 4u)
    {
        int largest = 0;
        for (size_t channel = 0u; channel < 4u; ++channel)
            largest = (std::max)(largest, std::abs(static_cast<int>(a[offset + channel]) - static_cast<int>(b[offset + channel])));
        if (largest != 0)
            ++difference.pixels;
        difference.largestChannel = (std::max)(difference.largestChannel, largest);
    }
    return difference;
}

[[nodiscard]] size_t PaintedPixels(const std::vector<uint8_t>& pixels) noexcept
{
    size_t painted = 0u;
    for (size_t offset = 3u; offset < pixels.size(); offset += 4u)
        painted += pixels[offset] != 0u ? 1u : 0u;
    return painted;
}

// Pixels of `view` with a Button (fill, border, text) at `opacity` over an optional card behind it.
[[nodiscard]] std::vector<uint8_t> PaintButton(GraphicsFixture& gpu, bool card, bool button, float opacity)
{
    EffectsView view(gpu);
    if (card)
    {
        auto* backdrop = view.root->AddChild<DxUi::CardPanel>();
        backdrop->SetBounds(D2D1::RectF(20.0f, 20.0f, 300.0f, 180.0f));
    }
    if (button)
    {
        auto* target = view.root->AddChild<DxUi::Button>(L"Group opacity");
        target->SetBounds(D2D1::RectF(60.0f, 70.0f, 260.0f, 130.0f));
        target->SetOpacity(opacity);
    }
    return view.Pixels();
}

inline void TestOpacityEqualsAnOffscreenGroup(GraphicsFixture& gpu)
{
    const std::vector<uint8_t> group = PaintButton(gpu, false, true, 1.0f); // the group alone, offscreen, at opacity 1
    const std::vector<uint8_t> empty = PaintButton(gpu, false, false, 1.0f);
    const std::vector<uint8_t> card  = PaintButton(gpu, true, false, 1.0f);
    Check(PaintedPixels(group) > 2'000u && PaintedPixels(empty) == 0u, "W5.3 oracle: the group has pixels and the bare view none");
    for (const bool overCard : {false, true})
    {
        const std::vector<uint8_t>& backdrop = overCard ? card : empty;
        const std::vector<uint8_t> faded     = PaintButton(gpu, overCard, true, 0.5f);
        const std::vector<uint8_t> reference = ComposeReference(gpu, backdrop, group, 0.5f);
        const PixelDifference against        = Compare(faded, reference);
        const PixelDifference opaque         = Compare(faded, PaintButton(gpu, overCard, true, 1.0f));
        std::cout << "W5.3 opacity 0.5 " << (overCard ? "over a card" : "over a transparent view") << ": " << against.pixels
                  << " pixels differ from the offscreen-group reference (largest channel " << against.largestChannel << "), " << opaque.pixels
                  << " from opacity 1\n";
        // Over the card the Button's fill is close to the card's own, so mostly its border and text change.
        Check(opaque.pixels > (overCard ? 200u : 2'000u), "W5.3 oracle: opacity 0.5 changes the Button's pixels (the comparison can fail)");
        Check(against.pixels == 0u, "W5.3 gate 1: opacity 0.5 equals the offscreen group composited at 0.5, exactly");
    }
    std::cout << "PASS W5.3 opacity 0.5 equals the offscreen-group reference on WARP\n";
}

// ---- Clause 2: FX5 with ten animated opacities -----------------------------------------------------------------------------

inline void TestFx5TenAnimatedOpacities(GraphicsFixture& gpu)
{
    ComplexUiScene scene;
    Hr(scene.Initialize(gpu.device.get(), StoppedTestClock()), "W5.3 FX5 scene");
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
    theme.reducedMotion      = false;
    scene.view.Controls().SetTheme(theme);
    DxUi::Control* const root = scene.view.Controls().GetRoot();
    Check(root != nullptr && root->GetLogicalChildCount() >= 10u, "W5.3 FX5 has its sixteen cards");
    std::array<DxUi::Control*, 10u> cards{};
    for (size_t index = 0u; index < cards.size(); ++index)
        cards[index] = root->GetLogicalChild(index);
    uint64_t clockMs = 1'000'000u;
    static_cast<void>(scene.view.AdvanceAnimation(clockMs));
    bool low          = false;
    const auto change = [&]
    {
        // Ten opacities retargeted (each card its own value), under the fade curve: they stay in flight between changes.
        low = ! low;
        for (size_t index = 0u; index < cards.size(); ++index)
            cards[index]->SetOpacity(low ? 0.2f + 0.05f * static_cast<float>(index) : 0.95f - 0.02f * static_cast<float>(index), PropertyMotion::CurveFade);
    };
    const auto frame = [&](const char* what)
    {
        clockMs += 16u;
        static_cast<void>(scene.view.AdvanceAnimation(clockMs));
        if (FAILED(scene.view.Prepare(1280u, 720u)))
            Check(false, what);
    };
    // Warm: both directions, landing included, then the measured cadence, before the sink counts.
    for (size_t step = 0u; step < 240u; ++step)
    {
        if (step < 120u ? step % 30u == 0u : step % 6u == 0u)
            change();
        frame("W5.3 FX5 warm frame");
    }
    size_t layersInFlight  = 0u;
    size_t moving          = 0u;
    size_t made            = 0u; // in the frames
    size_t assigned        = 0u; // in the assignments between them
    const bool wasCounting = countAllocations;
    countAllocations       = true;
    const WorkCounterScope scope;
    constexpr size_t kFrames = 120u;
    for (size_t step = 0u; step < kFrames; ++step)
    {
        if (step % 6u == 0u)
        {
            // Retargeted in flight every 6 frames: the ten never settle while measured.
            const size_t before = allocations;
            change();
            assigned += allocations - before;
        }
        const WorkCounterScope one;
        const size_t before = allocations;
        frame("W5.3 FX5 frame");
        made += allocations - before;
        const WorkCounters delta = one.Delta();
        layersInFlight += delta.frame.renderEffectLayers;
        moving += delta.frame.renderEffectLayers == cards.size() ? 1u : 0u;
        Check(delta.resources.layer.created == 0u, "W5.3 gate 2: FX5 with ten animated opacities creates 0 layers per frame");
    }
    countAllocations       = wasCounting;
    const WorkCounters all = scope.Delta();
    std::cout << "W5.3 FX5 ten animated opacities: " << kFrames << " frames, " << layersInFlight << " layers pushed (" << moving << " frames with all ten), "
              << all.resources.layer.created << " layers created, " << made << " allocations in frames, " << assigned << " in the "
              << (kFrames / 6u) * cards.size() << " assignments\n";
    Check(moving == kFrames, "W5.3 FX5: every measured frame painted the ten cards through their opacity layers");
    Check(all.resources.layer.created == 0u, "W5.3 gate 2: 0 CreateLayer over FX5's frames");
    Check(made == 0u, "W5.3 gate 2: 0 allocations per frame with ten animated opacities");
    for (DxUi::Control* card : cards)
        card->SetOpacity(1.0f);
    std::cout << "PASS W5.3 FX5 ten animated opacities: 0 layers created and 0 allocations per frame\n";
}

// ---- Clause 3: hit testing and UI Automation bounds -------------------------------------------------------------------------

[[nodiscard]] std::optional<UiaRect> UiaBoundsAt(IRawElementProviderFragmentRoot* root, D2D1_POINT_2F point, std::wstring& name)
{
    wil::com_ptr_nothrow<IRawElementProviderFragment> hit;
    Hr(root->ElementProviderFromPoint(point.x, point.y, hit.put()), "W5.3 UIA element from point");
    if (! hit)
        return std::nullopt;
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    Hr(hit->QueryInterface(IID_PPV_ARGS(simple.put())), "W5.3 UIA simple provider");
    wil::unique_variant value;
    Hr(simple->GetPropertyValue(UIA_NamePropertyId, value.addressof()), "W5.3 UIA name");
    name = value.vt == VT_BSTR && value.bstrVal ? value.bstrVal : L"";
    UiaRect bounds{};
    Hr(hit->get_BoundingRectangle(&bounds), "W5.3 UIA bounding rectangle");
    return bounds;
}

[[nodiscard]] bool Near(const UiaRect& rect, double left, double top, double width, double height) noexcept
{
    constexpr double kTolerance = 0.01; // the float rotation of 90 degrees
    return std::abs(rect.left - left) <= kTolerance && std::abs(rect.top - top) <= kTolerance && std::abs(rect.width - width) <= kTolerance &&
           std::abs(rect.height - height) <= kTolerance;
}

inline void TestHitTestingAndUiaBoundsUnderRotationAndScale(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    // A Button (100,100)-(200,140), centre (150,120), in a Panel with a sibling that never changes.
    auto* target = view.root->AddChild<DxUi::Button>(L"Target");
    target->SetBounds(D2D1::RectF(100.0f, 100.0f, 200.0f, 140.0f));
    auto* other = view.root->AddChild<DxUi::Button>(L"Other");
    other->SetBounds(D2D1::RectF(10.0f, 10.0f, 60.0f, 40.0f));
    view.Frame();
    AccessibilityBuildCost::Client client(view.view, 0x5305u, kWidth, kHeight);
    static_cast<void>(client.Publish());
    DxUi::ControlHost& host = view.Host();
    const auto hits         = [&](float x, float y) { return host.DebugHitTestControl(D2D1::Point2F(x, y)); };
    const auto uia          = [&](float x, float y, const wchar_t* expected, double left, double top, double width, double height, const char* what)
    {
        view.Frame();
        static_cast<void>(client.Publish());
        std::wstring name;
        const std::optional<UiaRect> bounds = UiaBoundsAt(client.Provider(), D2D1::Point2F(x, y), name);
        Check(bounds.has_value(), what);
        std::wcout << L"W5.3 UIA at (" << x << L"," << y << L"): " << name << L" " << bounds->left << L"," << bounds->top << L" " << bounds->width << L"x"
                   << bounds->height << L"\n";
        Check(name == expected && Near(*bounds, left, top, width, height), what);
    };

    Check(hits(150.0f, 120.0f) == target && hits(110.0f, 105.0f) == target && hits(150.0f, 80.0f) != target, "W5.3: the untransformed hits");
    uia(150.0f, 120.0f, L"Target", 100.0, 100.0, 100.0, 40.0, "W5.3: the untransformed UIA bounds");

    // A quarter turn about the centre: the Button stands (130,70)-(170,170).
    target->SetRenderTransform(D2D1::Matrix3x2F::Rotation(90.0f));
    Check(hits(150.0f, 75.0f) == target && hits(150.0f, 165.0f) == target, "W5.3 gate 3: rotated, the turned ends are hit");
    Check(hits(110.0f, 120.0f) != target && hits(190.0f, 120.0f) != target, "W5.3 gate 3: rotated, the old ends are not");
    uia(150.0f, 75.0f, L"Target", 130.0, 70.0, 40.0, 100.0, "W5.3 gate 3: rotated, UIA reports the transformed bounds");

    // 45 degrees: the box of the turned rectangle; a point inside the box but outside the Button finds what is behind it.
    target->SetRenderTransform(D2D1::Matrix3x2F::Rotation(45.0f));
    const double half = 70.0 * std::sqrt(0.5);
    Check(hits(150.0f, 120.0f) == target && hits(102.0f, 120.0f) != target, "W5.3 gate 3: at 45 degrees, the centre is hit and a box corner is not");
    uia(150.0f, 120.0f, L"Target", 150.0 - half, 120.0 - half, 2.0 * half, 2.0 * half, "W5.3 gate 3: at 45 degrees, UIA reports the box of the turned bounds");

    // Scaled twice about the centre: (50,80)-(250,160).
    target->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f));
    Check(hits(55.0f, 85.0f) == target && hits(245.0f, 155.0f) == target && hits(150.0f, 165.0f) != target, "W5.3 gate 3: scaled, its new area is hit");
    uia(240.0f, 150.0f, L"Target", 50.0, 80.0, 200.0, 80.0, "W5.3 gate 3: scaled, UIA reports the scaled bounds");

    // A clip limits hits (in the Button's own coordinates, before its transform): its left half only, scaled to (50,80)-(150,160).
    target->SetClip(D2D1::RectF(0.0f, 0.0f, 50.0f, 40.0f));
    Check(hits(60.0f, 120.0f) == target && hits(200.0f, 120.0f) != target, "W5.3: a clip limits hits");
    uia(60.0f, 120.0f, L"Target", 50.0, 80.0, 100.0, 80.0, "W5.3: UIA bounds are cut by the clip");
    target->ClearClip();

    // Opacity 0 paints nothing and is still hit (WPF's rule).
    target->SetOpacity(0.0f);
    Check(hits(150.0f, 120.0f) == target, "W5.3: opacity 0 is still hit");
    uia(150.0f, 120.0f, L"Target", 50.0, 80.0, 200.0, 80.0, "W5.3: opacity 0 keeps its UIA bounds");
    target->SetOpacity(1.0f);

    // A non-invertible transform paints and hits nothing.
    target->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.0f, 1.0f));
    Check(hits(150.0f, 120.0f) != target, "W5.3: a non-invertible transform hits nothing");
    view.Frame();
    static_cast<void>(client.Publish());
    std::wstring name;
    const std::optional<UiaRect> found = UiaBoundsAt(client.Provider(), D2D1::Point2F(150.0f, 120.0f), name);
    Check(! found || name != L"Target", "W5.3: a non-invertible transform has no UIA hit");
    target->SetRenderTransform(D2D1::Matrix3x2F::Identity());
    Check(hits(150.0f, 120.0f) == target && hits(35.0f, 25.0f) == other, "W5.3: back to identity, the hits are as before");
    std::cout << "PASS W5.3 hit testing and UIA bounds under rotation, scale and clip\n";
}

// ---- The oracle and the rest of the clauses ---------------------------------------------------------------------------------

inline void TestRenderEffectsParity(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    const WorkCounterScope scope;
    IncrementalParity::RunParityScript(
        RenderEffectsScript::Script<EmbeddedParity::EmbeddedParityScene>(), make, "embedded", "DxUi.EmbeddedTests.exe --test-render-effects");
    const WorkCounters work = scope.Delta();
    std::cout << "  embedded render-effects oracle: " << work.frame.paintRegionRects << " region rectangles, " << work.frame.renderEffectLayers << " layers, "
              << work.frame.renderEffectSkips << " skipped subtrees\n";
    Check(work.frame.paintRegionRects > 0u && work.frame.renderEffectLayers > 0u && work.frame.renderEffectSkips > 0u,
          "W5.3: the oracle compares partial frames with layers and skipped subtrees");
    std::cout << "PASS W5.3 render-effects oracle: 0 differences, both scenes\n";
}

// A Slider (a class that states its motion to the unseen schedule) inside a ScrollPanel fades and turns, is scrolled out and
// held: its effects land at their settle time with one tick, and are where the clock puts them when shown again.
inline void TestUnseenEffectsLand(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* scroll = view.root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
    scroll->SetContentHeight(1'000.0f);
    auto* slider = scroll->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(20.0f, 20.0f, 280.0f, 52.0f));
    view.Frame();
    slider->SetOpacity(0.25f, PropertyMotion::CurveFade);
    slider->SetRenderTransform(D2D1::Matrix3x2F::Rotation(10.0f), PropertyMotion::SpringControl);
    view.Advance(16u);
    Check(DxUi::RenderEffectsAccess::Current(*slider).opacity > 0.25f, "W5.3: the effects are in flight");
    const WorkCounterScope scope;
    scroll->SetScrollOffset(600.0f);
    view.Advance(16u);
    uint64_t ticks = 0u;
    for (size_t frame = 0u; frame < 200u; ++frame)
    {
        const WorkCounterScope one;
        view.clockMs += 16u;
        if (AnimationRequested(view.view.GetAnimationRequest()))
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
        view.Frame();
        ticks += one.Delta().frame.tickCalls;
    }
    const WorkCounters work = scope.Delta();
    const auto sample       = DxUi::RenderEffectsAccess::Current(*slider);
    std::cout << "W5.3 unseen effects: " << ticks << " tick(s) while scrolled out, " << work.frame.tickHeldUnseen << " held, opacity " << sample.opacity
              << "\n";
    Check(work.frame.tickHeldUnseen > 0u, "W5.3: the scrolled-out effects are held");
    Check(ticks <= 2u, "W5.3: held effects tick at most at their settle time");
    Check(sample.opacity == 0.25f && slider->GetOpacity() == 0.25f, "W5.3: the held fade landed on its target");
    Check(! AnimationRequested(view.view.GetAnimationRequest()), "W5.3: landed, nothing is requested");
    scroll->SetScrollOffset(0.0f);
    view.Advance(16u);
    Check(DxUi::RenderEffectsAccess::Current(*slider).opacity == 0.25f, "W5.3: shown again at its landed value");
    std::cout << "PASS W5.3 unseen effects are held and land\n";
}

inline void TestReducedMotionLandsAtOnce(GraphicsFixture& gpu)
{
    EffectsView view(gpu, true);
    auto* button = view.root->AddChild<DxUi::Button>(L"Reduced");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    view.Frame();
    button->SetOpacity(0.4f, PropertyMotion::CurveFade);
    button->SetRenderTransform(D2D1::Matrix3x2F::Rotation(30.0f), PropertyMotion::SpringSpatial);
    button->SetClip(D2D1::RectF(0.0f, 0.0f, 60.0f, 40.0f));
    button->SetClip(D2D1::RectF(10.0f, 0.0f, 60.0f, 40.0f), PropertyMotion::SpringControl);
    const auto sample = DxUi::RenderEffectsAccess::Current(*button);
    Check(sample.opacity == 0.4f && sample.clipRect.rect.left == 30.0f, "W5.3: under reduced motion the effects land at once");
    Check(! AnimationRequested(view.view.GetAnimationRequest()), "W5.3: and nothing is requested");
    std::cout << "PASS W5.3 effects land at once under reduced motion\n";
}

// Under MotionMode::Reduce an effect is judged by what it moves, whatever token the application named: an opacity fades and
// lands on its target, a transform and a clip are at their target at once and ask for no frame.
inline void TestReduceFormFadesOpacityAndLandsGeometry(GraphicsFixture& gpu)
{
    enum class Effect
    {
        Opacity,
        Transform,
        Clip,
    };
    struct Case
    {
        const char* name;
        Effect effect;
        PropertyMotion motion;
    };
    bool held = true;
    for (const Case& entry : {Case{"opacity under curve.fade", Effect::Opacity, PropertyMotion::CurveFade},
                              Case{"opacity under spring.spatial", Effect::Opacity, PropertyMotion::SpringSpatial},
                              Case{"transform under curve.fade", Effect::Transform, PropertyMotion::CurveFade},
                              Case{"transform under spring.micro", Effect::Transform, PropertyMotion::SpringMicro},
                              Case{"clip under curve.fade", Effect::Clip, PropertyMotion::CurveFade}})
    {
        EffectsView view(gpu, true);
        DxUi::ThemePalette theme = view.Host().GetTheme();
        theme.reducedMotionForm  = DxUi::MotionMode::Reduce;
        view.Host().SetTheme(theme);
        auto* button = view.root->AddChild<DxUi::Button>(L"Reduced");
        button->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
        button->SetClip(D2D1::RectF(0.0f, 0.0f, 120.0f, 40.0f));
        view.Frame();
        view.Advance(16u);
        Check(! AnimationRequested(view.view.GetAnimationRequest()), "W5.14: the view is at rest");
        const auto shown = [&]
        {
            const auto sample = DxUi::RenderEffectsAccess::Current(*button);
            return entry.effect == Effect::Opacity ? sample.opacity : entry.effect == Effect::Transform ? sample.matrix._31 : sample.clipRect.rect.left;
        };
        const float before = shown();
        const float target = entry.effect == Effect::Opacity ? 0.5f : entry.effect == Effect::Transform ? 40.0f : before + 10.0f;
        if (entry.effect == Effect::Opacity)
            button->SetOpacity(0.5f, entry.motion);
        else if (entry.effect == Effect::Transform)
            button->SetRenderTransform(D2D1::Matrix3x2F::Translation(40.0f, 0.0f), entry.motion);
        else
            button->SetClip(D2D1::RectF(10.0f, 0.0f, 120.0f, 40.0f), entry.motion);
        const bool asked = AnimationRequested(view.view.GetAnimationRequest());
        const float at0  = shown();
        view.Advance(16u);
        view.Advance(16u);
        const float in = shown();
        for (size_t frame = 0u; frame < 100u && AnimationRequested(view.view.GetAnimationRequest()); ++frame)
            view.Advance(16u);
        const bool rests = ! AnimationRequested(view.view.GetAnimationRequest());
        std::cout << "W5.14 " << entry.name << " with the reduce form: at the change " << at0 << ", 32 ms later " << in << ", at the end " << shown() << " of "
                  << target << ", frame asked " << asked << "\n";
        if (entry.effect == Effect::Opacity)
            held = held && asked && at0 == before && in < before && in > target;
        else
            held = held && ! asked && at0 == target;
        held = held && rests && shown() == target;
    }
    Check(held, "W5.14: with the reduce form an opacity fades to its target, a transform and a clip land at once");
    std::cout << "PASS W5.14 the reduce form keeps the opacity's fade and lands the geometry\n";
}
inline void TestNoOpAssignmentMakesNoInvalidation(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* button = view.root->AddChild<DxUi::Button>(L"Same");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    view.Frame();
    {
        const WorkCounterScope work;
        button->SetOpacity(1.0f);
        button->SetRenderTransform(D2D1::Matrix3x2F::Identity());
        Check(work.Delta().frame.invalidations == 0u && ! DxUi::RenderEffectsAccess::Has(*button), "W5.3: default values allocate and invalidate nothing");
    }
    button->SetOpacity(0.5f);
    button->SetRenderTransform(D2D1::Matrix3x2F::Rotation(20.0f));
    button->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 100.0f, 40.0f), 6.0f, 6.0f));
    view.Frame();
    {
        const WorkCounterScope work;
        button->SetOpacity(0.5f, PropertyMotion::CurveFade);
        button->SetRenderTransform(D2D1::Matrix3x2F::Rotation(20.0f), PropertyMotion::SpringControl);
        button->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 100.0f, 40.0f), 6.0f, 6.0f));
        const WorkCounters delta = work.Delta();
        std::cout << "W5.3 no-op assignments: " << delta.frame.invalidations << " invalidations, " << delta.frame.hitRevisionMoves << " hit revisions\n";
        Check(delta.frame.invalidations == 0u && delta.frame.hitRevisionMoves == 0u && delta.layout.measureInvalidations == 0u,
              "W5.3: a no-op assignment makes 0 invalidations");
        Check(! AnimationRequested(view.view.GetAnimationRequest()), "W5.3: and asks for nothing");
    }
    Check(button->GetOpacity() == 0.5f && button->GetClip().has_value(), "W5.3: the getters return the targets");
    std::cout << "PASS W5.3 a no-op assignment makes 0 invalidations\n";
}

// A rounded clip's geometry is made once for its target, never per frame, while its control fades and turns.
inline void TestRoundedClipGeometryIsKept(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* card = view.root->AddChild<DxUi::CardPanel>();
    card->SetBounds(D2D1::RectF(20.0f, 20.0f, 220.0f, 160.0f));
    card->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 200.0f, 140.0f), 16.0f, 16.0f));
    view.Frame();
    card->SetOpacity(0.3f, PropertyMotion::CurveFade);
    card->SetRenderTransform(D2D1::Matrix3x2F::Rotation(12.0f), PropertyMotion::SpringControl);
    const WorkCounterScope scope;
    for (size_t frame = 0u; frame < 30u; ++frame)
        view.Advance(16u);
    const WorkCounters work = scope.Delta();
    std::cout << "W5.3 rounded clip over 30 animated frames: " << work.resources.geometry.created << " geometries created, " << work.frame.renderEffectLayers
              << " layers pushed\n";
    // Each frame painted while the motions run (they settle within the 30) pushes the clip's layer.
    Check(work.frame.renderEffectLayers >= 10u, "W5.3: the frames in flight push the rounded clip's layer");
    Check(work.resources.geometry.created == 0u, "W5.3: a rounded clip's geometry is kept, not made per frame");
    std::cout << "PASS W5.3 a rounded clip makes its geometry once\n";
}

// A control without effects stores nothing; sizeof(Control) is unchanged by the side state.
inline void TestEffectsCostNothingWithout(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* button = view.root->AddChild<DxUi::Button>(L"Plain");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    view.Frame();
    std::cout << "W5.3 sizeof(Control) " << sizeof(DxUi::Control) << " bytes\n";
    Check(! DxUi::RenderEffectsAccess::Has(*button) && button->GetOpacity() == 1.0f && ! button->GetClip(), "W5.3: no effects, no storage");
    const WorkCounterScope scope;
    view.Advance(16u);
    Check(scope.Delta().frame.renderEffectLayers == 0u && scope.Delta().frame.renderEffectSkips == 0u, "W5.3: a frame without effects pushes nothing");
    std::cout << "PASS W5.3 effects cost nothing without them\n";
}

// ---- The review's corrections (W5.3 fixups) -----------------------------------------------------------------------------------

// The focused oracle scripts (Support.Tests.RenderEffects.h), each on the embedded view, regions on.
template <typename MakeScript> void RunFocusedParity(GraphicsFixture& gpu, MakeScript makeScript)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    IncrementalParity::RunParityScript(makeScript(), make, "embedded", "DxUi.EmbeddedTests.exe --test-render-effects (DXUI_RENDER_EFFECTS_TEST=<test>)");
}
using EmbeddedScene = EmbeddedParity::EmbeddedParityScene;
inline void TestParityScaledScroll(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::ScaledScrollScript<EmbeddedScene>(); });
}
inline void TestParitySlideIn(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::SlideInScript<EmbeddedScene>(); });
}
inline void TestParityNestedChildFirst(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::NestedChildFirstScript<EmbeddedScene>(); });
}
inline void TestParityNestedParentFirst(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::NestedParentFirstScript<EmbeddedScene>(); });
}
inline void TestParityOverlayUnderClip(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::OverlayUnderClipScript<EmbeddedScene>(); });
}
inline void TestParityClockMoves(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::ClockMovesScript<EmbeddedScene>(); });
}
inline void TestParityEdgeOfViewport(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::EdgeOfViewportScript<EmbeddedScene>(); });
}

// Review H2: a ScrollPanel scaled 1.5 and scrolled by 40 shows its content exactly as the same panel unscrolled with that
// content 40 higher: the offset applies in the panel's own coordinates, under its scale.
[[nodiscard]] std::vector<uint8_t> PaintScaledScroll(GraphicsFixture& gpu, float offset)
{
    EffectsView view(gpu);
    auto* scroll = view.root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(60.0f, 40.0f, 260.0f, 160.0f));
    scroll->SetInternalScrollbarEnabled(false);
    scroll->AddChild<DxUi::Button>(L"Content")->SetBounds(D2D1::RectF(80.0f, 90.0f - 40.0f + offset, 240.0f, 120.0f - 40.0f + offset));
    scroll->SetContentHeight(600.0f);
    scroll->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.5f, 1.5f));
    scroll->SetScrollOffset(offset);
    return view.Pixels();
}
inline void TestScaledScrollPanelScrollsInItsOwnSpace(GraphicsFixture& gpu)
{
    const std::vector<uint8_t> scrolled   = PaintScaledScroll(gpu, 40.0f);
    const std::vector<uint8_t> unscrolled = PaintScaledScroll(gpu, 0.0f);
    const PixelDifference difference      = Compare(scrolled, unscrolled);
    std::cout << "W5.3 H2 scaled ScrollPanel scrolled by 40: " << difference.pixels << " pixels differ from the same content unscrolled 40 higher ("
              << PaintedPixels(unscrolled) << " painted)\n";
    Check(PaintedPixels(unscrolled) > 2'000u, "W5.3 H2: the content is painted");
    Check(difference.pixels == 0u, "W5.3 H2: a scaled ScrollPanel's offset applies in its own coordinates");
    std::cout << "PASS W5.3 a scaled ScrollPanel scrolls in its own coordinates\n";
}

// Review M3: a stated control (Button) sliding in from off the view, and one whose clip opens from empty, tick every frame of
// their motion (nothing is held); one at rest off the view whose opacity moves is still held (0 frames for what nobody sees).
inline void TestStatedMotionShowsFromOffView(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* slide  = view.root->AddChild<DxUi::Button>(L"Slide");
    auto* reveal = view.root->AddChild<DxUi::Button>(L"Reveal");
    slide->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    reveal->SetBounds(D2D1::RectF(20.0f, 100.0f, 140.0f, 140.0f));
    slide->SetRenderTransform(D2D1::Matrix3x2F::Translation(-600.0f, 0.0f));
    reveal->SetClip(D2D1::RectF(0.0f, 0.0f, 0.0f, 40.0f));
    view.Frame();
    const auto run = [&](size_t frames)
    {
        const WorkCounterScope scope;
        for (size_t frame = 0u; frame < frames; ++frame)
        {
            view.clockMs += 16u;
            if (AnimationRequested(view.view.GetAnimationRequest()))
                static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            view.Frame();
        }
        return scope.Delta();
    };
    // The requests are judged when they are made (the assignments): the held count includes them.
    const WorkCounterScope starting;
    slide->SetRenderTransform(D2D1::Matrix3x2F::Identity(), PropertyMotion::SpringSpatial);
    reveal->SetClip(D2D1::RectF(0.0f, 0.0f, 120.0f, 40.0f), PropertyMotion::SpringControl);
    const WorkCounters moving  = run(6u);
    const WorkCounters started = starting.Delta();
    std::cout << "W5.3 M3 slide-in and clip reveal: " << moving.frame.tickCalls << " ticks in 6 frames, " << started.frame.tickHeldUnseen << " held\n";
    Check(started.frame.tickHeldUnseen == 0u && moving.frame.tickCalls >= 12u, "W5.3 M3: moving geometry that ends in view is not held");
    static_cast<void>(run(80u));
    Check(! AnimationRequested(view.view.GetAnimationRequest()), "W5.3 M3: landed, nothing is requested");
    // At rest off the view, an opacity motion is held: what nobody sees costs no frame.
    slide->SetRenderTransform(D2D1::Matrix3x2F::Translation(-600.0f, 0.0f));
    view.Frame();
    // The request is found unseen when it is made (the assignment), so the count includes it.
    const WorkCounterScope request;
    slide->SetOpacity(0.4f, PropertyMotion::CurveFade);
    const WorkCounters held     = run(40u);
    const WorkCounters assigned = request.Delta();
    std::cout << "W5.3 M3 at rest off the view, fading: " << held.frame.tickCalls << " ticks in 40 frames, " << assigned.frame.tickHeldUnseen << " held\n";
    Check(assigned.frame.tickHeldUnseen > 0u && held.frame.tickCalls <= 2u, "W5.3 M3: a control at rest off the view is still held");
    std::cout << "PASS W5.3 stated motion from off the view animates; at rest off the view it is held\n";
}

// Review question (a): the application's clock read during a preparation (outside an advance) moves. A probe control samples a
// moving effect twice in one paint, with a clock that moves on every read: both samples are the same instant.
class SamplingProbe final : public DxUi::Control
{
public:
    SamplingProbe()                                = default;
    SamplingProbe(const SamplingProbe&)            = delete;
    SamplingProbe& operator=(const SamplingProbe&) = delete;
    SamplingProbe(SamplingProbe&&)                 = delete;
    SamplingProbe& operator=(SamplingProbe&&)      = delete;
    ~SamplingProbe() override                      = default;
    const DxUi::Control* target                    = nullptr;
    mutable std::vector<float> samples;
    void Repaint() const noexcept
    {
        RequestInvalidate();
    }
    void Paint(DxUi::ControlHost&) const override
    {
        if (! target)
            return;
        samples.push_back(DxUi::RenderEffectsAccess::Current(*target).matrix._31);
        samples.push_back(DxUi::RenderEffectsAccess::Current(*target).matrix._31);
    }
};
struct ReadMovingClock
{
    uint64_t nowMs   = 0u;
    uint64_t perRead = 0u;
    static uint64_t Now(void* context) noexcept
    {
        auto* const clock = static_cast<ReadMovingClock*>(context);
        clock->nowMs += clock->perRead;
        return clock->nowMs;
    }
};
inline void TestOnePaintSamplesOneInstant(GraphicsFixture& gpu)
{
    ReadMovingClock clock{.nowMs = 1'000'000u, .perRead = 0u};
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.3 (a) graphics");
    DxUi::EmbeddedHost view;
    Hr(view.Attach(std::move(graphics), DxUi::EmbeddedCallbacks{.context = &clock, .requestPreparation = nullptr, .nowTickMs = &ReadMovingClock::Now}),
       "W5.3 (a) attach");
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = false;
    view.Controls().SetTheme(theme);
    auto root    = std::make_unique<DxUi::Panel>();
    auto* moving = root->AddChild<DxUi::Button>(L"Moving");
    auto* probe  = root->AddChild<SamplingProbe>();
    moving->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    probe->SetBounds(D2D1::RectF(200.0f, 20.0f, 300.0f, 60.0f));
    probe->target = moving;
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(kWidth, kHeight), "W5.3 (a) first frame");
    static_cast<void>(view.AdvanceAnimation(clock.nowMs));
    moving->SetRenderTransform(D2D1::Matrix3x2F::Translation(160.0f, 0.0f), PropertyMotion::SpringSpatial);
    // A motion's first tick stamps its start: two ticks, so the effect is under way.
    for (int frame = 0; frame < 2; ++frame)
    {
        clock.nowMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clock.nowMs));
        Hr(view.Prepare(kWidth, kHeight), "W5.3 (a) moving frame");
    }
    const float ticked = DxUi::RenderEffectsAccess::SampleAt(*moving, DxUi::Detail::AnimationClockUs(view.Controls().GetAnimationTickMs())).matrix._31;
    // From here every read of the application's clock moves it 7 ms: a preparation that read it would sample later and later.
    clock.perRead = 7u;
    probe->samples.clear();
    probe->Repaint();
    Hr(view.Prepare(kWidth, kHeight), "W5.3 (a) frame painted with a moving clock");
    clock.perRead = 0u;
    Check(probe->samples.size() >= 2u, "W5.3 (a): the probe painted");
    std::cout << "W5.3 (a) one paint, clock moving 7 ms per read: samples " << probe->samples[0] << " and " << probe->samples[1] << ", tick sampled " << ticked
              << "\n";
    Check(ticked > 0.0f && ticked < 160.0f, "W5.3 (a): the effect is under way at the tick");
    Check(probe->samples[0] == probe->samples[1], "W5.3 (a): two reads of a moving effect within one paint are the same instant");
    Check(probe->samples[0] == ticked, "W5.3 (a): the paint draws the effect at the instant its tick built the region for");
    view.Detach();
    std::cout << "PASS W5.3 one paint samples the effects at one instant, the tick's\n";
}

// Review question (b): a control at opacity 0.5 with a rounded clip (layers pushed) whose Paint switches the device context's
// target (PaintTransientSurface's retained blur: SetTarget inside the paint). The preparation's EndDraw succeeds.
class TargetSwitchingProbe final : public DxUi::Control
{
public:
    TargetSwitchingProbe()                                       = default;
    TargetSwitchingProbe(const TargetSwitchingProbe&)            = delete;
    TargetSwitchingProbe& operator=(const TargetSwitchingProbe&) = delete;
    TargetSwitchingProbe(TargetSwitchingProbe&&)                 = delete;
    TargetSwitchingProbe& operator=(TargetSwitchingProbe&&)      = delete;
    ~TargetSwitchingProbe() override                             = default;
    mutable DxUi::TransientSurfaceBackdrop backdrop;
    void Paint(DxUi::ControlHost& host) const override
    {
        DxUi::TransientSurfaceOptions options;
        options.backdrop = &backdrop;
        DxUi::PaintTransientSurface(host, GetBounds(), options);
    }
};
inline void TestTargetSwitchInsideAnEffectLayer(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    DxUi::ThemePalette theme = view.Host().GetTheme();
    theme.overlayMaterial    = DxUi::OverlayMaterial::Acrylic;
    view.Host().SetTheme(theme);
    auto* probe = view.root->AddChild<TargetSwitchingProbe>();
    probe->SetBounds(D2D1::RectF(40.0f, 30.0f, 280.0f, 170.0f));
    DxUi::WindowHostBitmapCapture capture;
    capture.widthPx  = 240u;
    capture.heightPx = 140u;
    capture.bgraPixels.resize(static_cast<size_t>(capture.widthPx) * capture.heightPx * 4u);
    for (size_t index = 0u; index < capture.bgraPixels.size(); ++index)
        capture.bgraPixels[index] = static_cast<uint8_t>(index % 4u == 3u ? 255u : (index * 37u) % 251u);
    probe->backdrop.SetCapture(std::move(capture));
    probe->SetOpacity(0.5f);
    probe->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 240.0f, 140.0f), 12.0f, 12.0f));
    const WorkCounterScope scope;
    const HRESULT prepared  = view.view.Prepare(kWidth, kHeight);
    const WorkCounters work = scope.Delta();
    std::cout << "W5.3 (b) target switch inside an effect layer: Prepare 0x" << std::hex << static_cast<uint32_t>(prepared) << std::dec << ", "
              << work.popups.backdropBlurPasses << " blur pass(es), " << work.frame.renderEffectLayers << " effect layer(s)\n";
    Check(work.popups.backdropBlurPasses > 0u && work.frame.renderEffectLayers > 0u, "W5.3 (b): the blur pass ran inside the effect layer");
    Check(prepared == S_OK, "W5.3 (b): SetTarget inside a pushed effect layer leaves EndDraw successful");
    Check(PaintedPixels(view.Pixels()) > 2'000u, "W5.3 (b): the faded surface is drawn");
    std::cout << "PASS W5.3 SetTarget inside an effect layer is valid Direct2D state\n";
}

// Review LOW: a Label whose text escapes its box, faded to 0 and back, cycle after cycle: its paint at opacity 0 is skipped
// without clearing its escape, so the fade-in does not escape anew and repaint the whole view each cycle.
inline void TestFadeCyclesKeepTheirInkEscape(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* label = view.root->AddChild<DxUi::Label>(L"A caption far wider than its narrow box, escaping it");
    label->SetMultiline(true);
    label->SetBounds(D2D1::RectF(40.0f, 40.0f, 100.0f, 64.0f));
    auto* other = view.root->AddChild<DxUi::Button>(L"Other");
    other->SetBounds(D2D1::RectF(160.0f, 120.0f, 280.0f, 160.0f));
    view.Frame();
    view.Frame();
    const WorkCounterScope scope;
    for (size_t cycle = 0u; cycle < 3u; ++cycle)
    {
        label->SetOpacity(0.0f);
        view.Frame();
        other->SetText(cycle % 2u == 0u ? L"Other 2" : L"Other");
        view.Frame();
        label->SetOpacity(1.0f);
        view.Frame();
    }
    const WorkCounters work = scope.Delta();
    std::cout << "W5.3 fade cycles of an escaping label: " << work.frame.inkEscapes << " new escapes, " << work.frame.paintRegionFull << " whole frames\n";
    Check(work.frame.inkEscapes == 0u, "W5.3: a skipped paint keeps the control's ink escape; a fade-in does not escape anew");
    std::cout << "PASS W5.3 fade cycles keep the ink escape\n";
}

// Review LOW: an inverted clip (left past right) under a scale: the subtree paints and is hit nowhere, and UI Automation
// publishes no bounds for it either.
inline void TestInvertedClipPublishesNothing(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* target = view.root->AddChild<DxUi::Button>(L"Target");
    target->SetBounds(D2D1::RectF(100.0f, 100.0f, 200.0f, 140.0f));
    view.Frame();
    AccessibilityBuildCost::Client client(view.view, 0x5306u, kWidth, kHeight);
    static_cast<void>(client.Publish());
    target->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f));
    target->SetClip(D2D1::RectF(80.0f, 0.0f, 20.0f, 40.0f));
    view.Frame();
    static_cast<void>(client.Publish());
    std::wstring name;
    const std::optional<UiaRect> found = UiaBoundsAt(client.Provider(), D2D1::Point2F(150.0f, 120.0f), name);
    std::wcout << L"W5.3 inverted clip under a scale: UIA at the centre finds '" << (found ? name : std::wstring(L"nothing")) << L"'\n";
    Check(view.Host().DebugHitTestControl(D2D1::Point2F(150.0f, 120.0f)) != target, "W5.3: an inverted clip hits nothing");
    Check(! found || name != L"Target", "W5.3: an inverted clip under a non-translation transform publishes no UIA bounds");
    std::cout << "PASS W5.3 an inverted clip publishes nothing\n";
}

// Review LOW: a rounded clip animating to zero width narrows in flight (the content shows, less of it each frame), instead of
// vanishing at the first frame.
inline void TestRoundedClipCollapsesSmoothly(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* card = view.root->AddChild<DxUi::CardPanel>();
    card->SetBounds(D2D1::RectF(20.0f, 20.0f, 220.0f, 160.0f));
    card->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 200.0f, 140.0f), 16.0f, 16.0f));
    const size_t open = PaintedPixels(view.Pixels());
    card->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 0.0f, 140.0f), 16.0f, 16.0f), PropertyMotion::SpringControl);
    // A motion's first tick stamps its start: a few frames until the clip is well under way.
    for (size_t frame = 0u; frame < 12u && DxUi::RenderEffectsAccess::Current(*card).clipRect.rect.right - 20.0f > 150.0f; ++frame)
        view.Advance(16u);
    const size_t inFlight = PaintedPixels(view.Pixels());
    const auto sample     = DxUi::RenderEffectsAccess::Current(*card);
    std::cout << "W5.3 rounded clip collapsing to zero width: " << open << " pixels open, " << inFlight << " in flight (clip width "
              << sample.clipRect.rect.right - sample.clipRect.rect.left << ")\n";
    Check(sample.clipRect.rect.right - sample.clipRect.rect.left > 20.0f, "W5.3: the clip is in flight");
    Check(inFlight > 1'000u && inFlight < open, "W5.3: a rounded clip collapsing to zero width narrows in flight, not at once");
    for (size_t frame = 0u; frame < 80u; ++frame)
        view.Advance(16u);
    Check(PaintedPixels(view.Pixels()) == 0u, "W5.3: landed at zero width, nothing shows");
    std::cout << "PASS W5.3 a rounded clip collapses smoothly\n";
}

// Review LOW: the root at opacity 0 paints nothing below it.
inline void TestRootAtOpacityZeroPaintsNothing(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    view.root->AddChild<DxUi::Button>(L"Below a transparent root")->SetBounds(D2D1::RectF(20.0f, 20.0f, 200.0f, 60.0f));
    view.Frame();
    view.root->SetOpacity(0.0f);
    const WorkCounterScope scope;
    const std::vector<uint8_t> pixels = view.Pixels();
    const WorkCounters work           = scope.Delta();
    std::cout << "W5.3 root at opacity 0: " << work.frame.paintExecutions << " paints below it, " << work.frame.renderEffectSkips << " skipped\n";
    Check(work.frame.renderEffectSkips > 0u && work.frame.paintExecutions == 0u && PaintedPixels(pixels) == 0u,
          "W5.3: the root at opacity 0 is not painted, nor anything below it");
    std::cout << "PASS W5.3 the root at opacity 0 paints nothing\n";
}

// Review LOW: SetClip with a braced rectangle compiles, to the rectangle overload.
template <typename C> constexpr bool kBracedClipCompiles      = requires(C& control) { control.SetClip({1.0f, 2.0f, 3.0f, 4.0f}); };
template <typename C, typename V> constexpr bool kClipAccepts = requires(C& control, const V& value) { control.SetClip(value); };
static_assert(kBracedClipCompiles<DxUi::Control>, "W5.3: SetClip({l, t, r, b}) is not ambiguous");
static_assert(kClipAccepts<DxUi::Control, D2D1_RECT_F> && kClipAccepts<DxUi::Control, D2D1_ROUNDED_RECT>, "W5.3: a clip is a rectangle or a rounded one");
static_assert(! kClipAccepts<DxUi::Control, D2D1_MATRIX_3X2_F> && ! kClipAccepts<DxUi::Control, float>, "W5.3: and nothing else");
inline void TestBracedClipPicksTheRectangle(GraphicsFixture& gpu)
{
    std::cout << "W5.3 SetClip({l, t, r, b}) compiles: " << (kBracedClipCompiles<DxUi::Control> ? "yes" : "no (ambiguous)") << "\n";
    Check(kBracedClipCompiles<DxUi::Control>, "W5.3: a braced rectangle passed to SetClip compiles");
    EffectsView view(gpu);
    auto* button = view.root->AddChild<DxUi::Button>(L"Braced");
    button->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 60.0f));
    DxUi::Control& control = *button;
    control.SetClip({1.0f, 2.0f, 30.0f, 40.0f});
    std::optional<D2D1_ROUNDED_RECT> clip = button->GetClip();
    Check(clip && clip->rect.left == 1.0f && clip->rect.top == 2.0f && clip->rect.right == 30.0f && clip->rect.bottom == 40.0f && clip->radiusX == 0.0f &&
              clip->radiusY == 0.0f,
          "W5.3: the braced call is the rectangle overload: a rectangle with no radii");
    control.SetClip(D2D1::RoundedRect(D2D1::RectF(2.0f, 3.0f, 50.0f, 30.0f), 4.0f, 5.0f));
    clip = button->GetClip();
    Check(clip && clip->rect.left == 2.0f && clip->rect.right == 50.0f && clip->radiusX == 4.0f && clip->radiusY == 5.0f,
          "W5.3: a rounded rectangle is still the rounded overload, and GetClip returns it");
    std::cout << "PASS W5.3 a braced rectangle picks SetClip's rectangle overload\n";
}

// W5.3 part B (H1): the shared pointer scenes through EmbeddedHost::DispatchPointer.
struct EmbeddedInputPort
{
    explicit EmbeddedInputPort(EffectsView& effectsView) noexcept : view(effectsView)
    {
    }
    EmbeddedInputPort(const EmbeddedInputPort&)            = delete;
    EmbeddedInputPort& operator=(const EmbeddedInputPort&) = delete;
    EmbeddedInputPort(EmbeddedInputPort&&)                 = delete;
    EmbeddedInputPort& operator=(EmbeddedInputPort&&)      = delete;
    ~EmbeddedInputPort()                                   = default;
    EffectsView& view;
    bool pressed = false;
    [[nodiscard]] DxUi::Panel& Root() noexcept
    {
        return *view.root;
    }
    void Settle()
    {
        view.Frame();
    }
    void Pointer(DxUi::PointerAction action, float x, float y)
    {
        pressed = action == DxUi::PointerAction::Down || (pressed && action != DxUi::PointerAction::Up);
        DxUi::PointerEvent event{};
        event.action     = action;
        event.xPixels    = x;
        event.yPixels    = y;
        event.modifiers  = pressed ? MK_LBUTTON : 0u;
        event.wheelDelta = action == DxUi::PointerAction::Wheel ? -120.0f : 0.0f;
        static_cast<void>(view.view.DispatchPointer(event));
    }
    [[nodiscard]] DxUi::ControlHost& Host() noexcept
    {
        return view.Host();
    }
    // A secondary press and release: the embedded host's secondary button is a pen contact's barrel button.
    void RightClick(float x, float y)
    {
        Pointer(DxUi::PointerAction::Move, x, y);
        DxUi::PointerEvent pen{};
        pen.pointer.device   = DxUi::PointerDevice::Pen;
        pen.pointer.id       = 9u;
        pen.pointer.pressure = 0.5f;
        pen.pointer.barrel   = true;
        pen.xPixels          = x;
        pen.yPixels          = y;
        pen.action           = DxUi::PointerAction::Down;
        static_cast<void>(view.view.DispatchPointer(pen));
        pen.action           = DxUi::PointerAction::Up;
        pen.pointer.pressure = 0.0f;
        static_cast<void>(view.view.DispatchPointer(pen));
    }
    // Part D: one touch contact down and up at the same point.
    void Tap(float x, float y)
    {
        DxUi::PointerEvent touch{};
        touch.pointer.device = DxUi::PointerDevice::Touch;
        touch.pointer.id     = 6u;
        touch.xPixels        = x;
        touch.yPixels        = y;
        touch.action         = DxUi::PointerAction::Down;
        static_cast<void>(view.view.DispatchPointer(touch));
        touch.action = DxUi::PointerAction::Up;
        static_cast<void>(view.view.DispatchPointer(touch));
    }
    // Part D: the second click of a double click, right after a click at the same point. The embedded host makes a double
    // click of a second press at the same place within the system's double-click time (its only way): it follows at once.
    void DoubleClick(float x, float y)
    {
        Pointer(DxUi::PointerAction::Down, x, y);
        Pointer(DxUi::PointerAction::Up, x, y);
    }
    // Part E: one animation tick 16 ms after the last (and its frame); the hover updates it ran for a moved effect.
    [[nodiscard]] size_t Advance()
    {
        const WorkCounterScope scope;
        view.Advance(16u);
        return static_cast<size_t>(scope.Delta().frame.effectHoverUpdates);
    }
};

inline void TestPointerPositionsUnderEffects(GraphicsFixture& gpu)
{
    using namespace RenderEffectsInputTest;
    EffectsView view(gpu);
    EmbeddedInputPort port(view);
    bool all       = true;
    const auto run = [&](const char* name, Outcome outcome)
    {
        std::cout << "W5.3 H1 embedded " << (outcome.passed ? "ok   " : "FAIL ") << name << ": " << outcome.detail << "\n";
        all = all && outcome.passed;
    };
    run("translated Button clicks", TranslatedButtonClicks(port));
    run("scaled Button's outer ring clicks", ScaledButtonRingClicks(port));
    run("Slider under a scaled parent follows the pointer", SliderUnderScaledParentFollows(port));
    run("probe receives its own coordinates", ProbeReceivesItsOwnCoordinates(port));
    run("M2 hit outside the parent", HitOutsideTheParent(port));
    run("C1 context menu opens where clicked", ContextMenuOpensWhereClicked(port));
    run("C2 keyboard menu opens at the shown rectangle", KeyboardMenuOpensAtTheShownRectangle(port));
    run("D1 translated Button in a scrolled panel clicks where drawn", ScrolledTranslatedButtonClicks(port));
    run("D2 scaled Slider in a scrolled panel follows the pointer", ScrolledScaledSliderFollows(port));
    run("D3 translated TextField in a scrolled panel: caret and word", ScrolledTranslatedTextFieldEdits(port));
    run("D4 rotated probe in a scrolled panel", ScrolledRotatedProbeGetsItsOwnPoint(port));
    run("D5 transformed inner ScrollPanel takes the wheel", ScrolledInnerPanelTakesTheWheel(port));
    run("D6 probe under a transformed panel in a scrolled panel", ScrolledProbeUnderATransformedPanel(port));
    run("D7 touch tap on a translated Button in a scrolled panel", ScrolledTranslatedButtonTaps(port));
    run("D8 hover in a scrolled panel", ScrolledProbeHovered(port));
    run("D9 singular transform: the release is a capture loss", ScrolledSingularProbeLosesTheCapture(port));
    run("D10 translated ComboBox popup clicks", TranslatedComboBoxPopupClicks(port));
    run("E1 hover follows a moving effect", HoverFollowsAMovingEffect(port));
    // C1: a tooltip shows at the pointer in host coordinates: a Button scaled 2 and translated by (180, 0) places it as an
    // untransformed Button shown at the same place does, under the same resting pointer. D8: so does that Button in a
    // ScrollPanel scrolled by 50, laid out 50 DIP lower.
    const auto tooltipAt = [&](bool transformed, bool scrolled = false)
    {
        DxUi::Panel* parent = view.root;
        if (scrolled)
            parent = &ScrolledPanel(port);
        auto* tip = parent->AddChild<DxUi::Button>(L"Tip");
        tip->SetTooltipText(L"Tip text");
        tip->SetBounds(transformed ? D2D1::RectF(20.0f, scrolled ? 70.0f : 20.0f, 100.0f, scrolled ? 100.0f : 50.0f)
                                   : D2D1::RectF(160.0f, 5.0f, 320.0f, 65.0f));
        if (transformed)
            tip->SetRenderTransform(D2D1::Matrix3x2F::Scale(2.0f, 2.0f) * D2D1::Matrix3x2F::Translation(180.0f, 0.0f));
        view.Frame();
        port.Pointer(DxUi::PointerAction::Move, 250.0f, 40.0f);
        // The first tick after the request starts the view's clock; the next one passes the show delay.
        view.Advance(16u);
        view.Advance(10'000u);
        const D2D1_RECT_F bounds = view.Host().DebugGetTooltipBoundsDip();
        port.Pointer(DxUi::PointerAction::Leave, -10.0f, -10.0f);
        static_cast<void>(view.Host().ClearTooltip());
        view.root->ClearChildren();
        view.Frame();
        return bounds;
    };
    const D2D1_RECT_F tipReference   = tooltipAt(false);
    const D2D1_RECT_F tipTransformed = tooltipAt(true);
    const bool tooltipPlaced         = tipReference.right > tipReference.left && RenderEffectsInputTest::Near(tipReference.left, tipTransformed.left) &&
                                       RenderEffectsInputTest::Near(tipReference.top, tipTransformed.top) &&
                                       RenderEffectsInputTest::Near(tipReference.right, tipTransformed.right);
    std::cout << "W5.3 C1 embedded tooltip: reference (" << tipReference.left << ", " << tipReference.top << "), transformed (" << tipTransformed.left << ", "
              << tipTransformed.top << ")\n";
    all                              = all && tooltipPlaced;
    const D2D1_RECT_F tipScrolled    = tooltipAt(true, true);
    const bool scrolledTooltipPlaced = RenderEffectsInputTest::Near(tipReference.left, tipScrolled.left) &&
                                       RenderEffectsInputTest::Near(tipReference.top, tipScrolled.top) &&
                                       RenderEffectsInputTest::Near(tipReference.right, tipScrolled.right);
    std::cout << "W5.3 D8 embedded tooltip in a scrolled panel: reference (" << tipReference.left << ", " << tipReference.top << "), scrolled ("
              << tipScrolled.left << ", " << tipScrolled.top << ")\n";
    all = all && scrolledTooltipPlaced;
    // One touch contact: a probe translated by (100, 0) pressed and released by contact 5 at (160, 40) reads (60, 40).
    auto* probe = view.root->AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 60.0f));
    probe->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    view.Frame();
    DxUi::PointerEvent touch{};
    touch.pointer.device = DxUi::PointerDevice::Touch;
    touch.pointer.id     = 5u;
    touch.xPixels        = 160.0f;
    touch.yPixels        = 40.0f;
    touch.action         = DxUi::PointerAction::Down;
    static_cast<void>(view.view.DispatchPointer(touch));
    const D2D1_POINT_2F pressed = probe->last;
    touch.action                = DxUi::PointerAction::Up;
    touch.xPixels               = 230.0f; // outside it, its capture: own (130, 40)
    static_cast<void>(view.view.DispatchPointer(touch));
    std::cout << "W5.3 H1 embedded touch: press (" << pressed.x << ", " << pressed.y << "), release (" << probe->last.x << ", " << probe->last.y << ")\n";
    const bool touched = probe->downs == 1u && RenderEffectsInputTest::Near(pressed.x, 60.0f) && RenderEffectsInputTest::Near(pressed.y, 40.0f) &&
                         probe->ups == 1u && RenderEffectsInputTest::Near(probe->last.x, 130.0f);
    view.root->ClearChildren();
    Check(all, "W5.3 H1 embedded: every pointer scene delivers the control's own coordinates");
    Check(touched, "W5.3 H1 embedded: a touch contact's press and captured release are in the probe's own coordinates");
    std::cout << "PASS W5.3 pointer positions under effects (embedded)\n";
}

// W5.3 part C (2): the anchors the application and the popup code read use the control's rectangle as shown. A TextField
// translated by (100, 60): its caret, viewport and range bounds move by that, and a hit test at a shown point finds the index
// found there before. A ComboBox at the bottom of the view, translated up to its top, opens its popup below itself.
inline void TestAnchorsFollowTheEffects(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* field = view.root->AddChild<DxUi::TextField>();
    field->SetBounds(D2D1::RectF(20.0f, 20.0f, 140.0f, 50.0f));
    field->SetText(L"abcdef");
    view.Frame();
    view.Host().SetFocusControl(field);
    view.Frame();
    DxUi::EmbeddedTextInputSnapshot before;
    Hr(view.view.ReadTextInput(before), "W5.3 C2 read the text input");
    D2D1_RECT_F rangeBefore{};
    bool clipped = false;
    Hr(view.view.GetTextInputRangeBounds(before.revision, 1u, 4u, rangeBefore, clipped), "W5.3 C2 range bounds");
    const D2D1_POINT_2F inside = D2D1::Point2F((rangeBefore.left + rangeBefore.right) * 0.5f, (rangeBefore.top + rangeBefore.bottom) * 0.5f);
    size_t indexBefore         = 0u;
    Hr(view.view.HitTestTextInput(before.revision, inside, indexBefore), "W5.3 C2 hit test");
    field->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 60.0f), PropertyMotion::Immediate);
    view.Frame();
    DxUi::EmbeddedTextInputSnapshot after;
    Hr(view.view.ReadTextInput(after), "W5.3 C2 read the moved text input");
    D2D1_RECT_F rangeAfter{};
    Hr(view.view.GetTextInputRangeBounds(after.revision, 1u, 4u, rangeAfter, clipped), "W5.3 C2 moved range bounds");
    size_t indexAfter = 0u;
    Hr(view.view.HitTestTextInput(after.revision, D2D1::Point2F(inside.x + 100.0f, inside.y + 60.0f), indexAfter), "W5.3 C2 moved hit test");
    const auto moved = [](const std::optional<D2D1_RECT_F>& a, const std::optional<D2D1_RECT_F>& b)
    {
        return a && b && RenderEffectsInputTest::Near(a->left + 100.0f, b->left) && RenderEffectsInputTest::Near(a->top + 60.0f, b->top) &&
               RenderEffectsInputTest::Near(a->right + 100.0f, b->right) && RenderEffectsInputTest::Near(a->bottom + 60.0f, b->bottom);
    };
    const bool caret    = moved(before.caretBoundsDip, after.caretBoundsDip);
    const bool viewport = moved(before.viewportBoundsDip, after.viewportBoundsDip);
    const bool range    = moved(rangeBefore, rangeAfter);
    std::cout << "W5.3 C2 text input anchors: caret " << (caret ? "moved" : "NOT moved") << ", viewport " << (viewport ? "moved" : "NOT moved") << ", range "
              << (range ? "moved" : "NOT moved") << ", hit index " << indexBefore << " -> " << indexAfter << "\n";
    view.Host().SetFocusControl(nullptr);
    view.root->ClearChildren();
    view.Frame();

    auto* combo = view.root->AddChild<DxUi::ComboBox>();
    combo->SetBounds(D2D1::RectF(20.0f, 160.0f, 140.0f, 190.0f));
    combo->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}, {L"c", L"Gamma"}});
    combo->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, -150.0f), PropertyMotion::Immediate); // shown 10 - 40
    view.Frame();
    EmbeddedInputPort port(view);
    RenderEffectsInputTest::Click(port, 80.0f, 25.0f);
    view.Frame();
    const D2D1_RECT_F popup = combo->DebugGetPopupBounds();
    const bool below        = combo->IsPopupOpen() && popup.top >= 190.0f;
    std::cout << "W5.3 C2 ComboBox popup: open " << combo->IsPopupOpen() << ", own top " << popup.top << " (below its bottom 190: " << below << ")\n";
    view.root->ClearChildren();
    Check(caret && viewport && range, "W5.3 C2: the caret, viewport and range bounds are where the moved field is shown");
    Check(indexAfter == indexBefore, "W5.3 C2: a text hit test at a shown point finds the index shown there");
    Check(below, "W5.3 C2: a ComboBox shown at the top of the view opens its popup below itself");
    std::cout << "PASS W5.3 anchors follow the effects\n";
}

// W5.3: TryMapPointIn is the exact inverse of MapPointOut (what the text service's point query uses): under a translation, a
// scale, and inside a scrolled ScrollPanel (the drawn offset is part of the mapping); a scale of 0 cannot be inverted, no point.
inline void TestTryMapPointInInvertsMapPointOut(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* scroll = view.root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
    scroll->SetContentHeight(1'000.0f);
    auto* inScroll = scroll->AddChild<DxUi::Button>(L"Scrolled");
    inScroll->SetBounds(D2D1::RectF(20.0f, 200.0f, 140.0f, 230.0f));
    auto* plain = view.root->AddChild<DxUi::Button>(L"Plain");
    plain->SetBounds(D2D1::RectF(20.0f, 140.0f, 140.0f, 170.0f));
    view.Frame();

    const D2D1_POINT_2F own = D2D1::Point2F(37.0f, 11.0f);
    const auto roundTrips   = [&](const DxUi::Control& control, const char* what, const D2D1_POINT_2F expectedShown)
    {
        const D2D1_POINT_2F shown               = DxUi::RenderEffectsAccess::MapPointOut(control, own);
        const std::optional<D2D1_POINT_2F> back = DxUi::RenderEffectsAccess::TryMapPointIn(control, shown);
        const bool ok                           = back && RenderEffectsInputTest::Near(back->x, own.x) && RenderEffectsInputTest::Near(back->y, own.y);
        const bool where = RenderEffectsInputTest::Near(shown.x, expectedShown.x) && RenderEffectsInputTest::Near(shown.y, expectedShown.y);
        std::cout << "W5.3 TryMapPointIn " << what << ": shown (" << shown.x << ", " << shown.y << "), back "
                  << (back ? std::to_string(back->x) + ", " + std::to_string(back->y) : std::string("none")) << "\n";
        Check(where, what);
        Check(ok, what);
    };

    roundTrips(*plain, "no effects", D2D1::Point2F(37.0f, 11.0f));
    plain->SetRenderTransform(D2D1::Matrix3x2F::Translation(40.0f, 30.0f), PropertyMotion::Immediate);
    view.Frame();
    roundTrips(*plain, "a translation", D2D1::Point2F(77.0f, 41.0f));
    plain->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.5f, 0.5f), PropertyMotion::Immediate);
    view.Frame();
    {
        const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*plain);
        const D2D1_POINT_2F shown                      = DxUi::RenderEffectsAccess::MapPointOut(*plain, own);
        const std::optional<D2D1_POINT_2F> back        = DxUi::RenderEffectsAccess::TryMapPointIn(*plain, shown);
        Check(sample.transformed && back && RenderEffectsInputTest::Near(back->x, own.x) && RenderEffectsInputTest::Near(back->y, own.y),
              "W5.3: a scale is inverted exactly");
        Check(! RenderEffectsInputTest::Near(shown.x, own.x), "W5.3: the scale moved the point");
    }
    plain->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.0f, 0.0f), PropertyMotion::Immediate);
    view.Frame();
    Check(! DxUi::RenderEffectsAccess::TryMapPointIn(*plain, D2D1::Point2F(5.0f, 5.0f)), "W5.3: a scale of 0 shows no point");

    scroll->SetScrollOffset(60.0f);
    view.Frame();
    roundTrips(*inScroll, "a scrolled panel", D2D1::Point2F(37.0f, 11.0f - 60.0f));
    inScroll->SetRenderTransform(D2D1::Matrix3x2F::Translation(10.0f, 5.0f), PropertyMotion::Immediate);
    view.Frame();
    roundTrips(*inScroll, "a scrolled panel and a translation", D2D1::Point2F(47.0f, 16.0f - 60.0f));
    view.root->ClearChildren();
    std::cout << "PASS W5.3 TryMapPointIn inverts MapPointOut\n";
}

// W5.3 part F (1): what the process-wide AnyAlive switch and an unbounded panel extent cost, measured, not judged (run it in
// Release, with --measure-render-effects-cost). The tree: 25 columns of 40 rows under the root, each row a chain of six nested
// Panels around a Button (1,000 Buttons at depth 8, 7,026 controls), laid out in view coordinates. Each figure is the minimum
// over kRuns runs of a run's mean.
// - Pointer dispatch: kMoves mouse moves alternating between the first row of the first column and the second row (the
//   Buttons hit testing reaches last, past every other column and row), with no effect in the process and with one opacity
//   on a Button outside the tree (AnyAlive: every Panel that misses the point asks for its cached subtree extent, and every
//   position walks its target's ancestors).
// - Extent: PaintExtentAccess::LocalExtent of the root after a moving effect's frame made one row stale (ExtentChanged of
//   its innermost Panel), and after a change of the tree's topology made every cached extent stale, with every extent
//   bounded and with an undeclared control (an unbounded extent) as the root's first child.
namespace CostMeasure
{
class Undeclared final : public DxUi::Control
{
public:
    Undeclared()                             = default;
    Undeclared(const Undeclared&)            = delete;
    Undeclared& operator=(const Undeclared&) = delete;
    Undeclared(Undeclared&&)                 = delete;
    Undeclared& operator=(Undeclared&&)      = delete;
    ~Undeclared() override                   = default;
    void Paint(DxUi::ControlHost&) const override
    {
    }
};

constexpr size_t kColumns = 25u;
constexpr size_t kRows    = 40u;
constexpr size_t kChain   = 6u;
constexpr int kRuns       = 7;
constexpr int kMoves      = 2'000;
constexpr int kExtents    = 2'000;

struct Tree
{
    DxUi::Panel* innermostFirst = nullptr; // the chain's innermost Panel of the first row of the first column
    D2D1_POINT_2F first{};
    D2D1_POINT_2F second{};
};

inline Tree Build(DxUi::Panel& root)
{
    Tree tree;
    for (size_t column = 0u; column < kColumns; ++column)
    {
        auto* columnPanel = root.AddChild<DxUi::Panel>();
        const float left  = static_cast<float>(column) * 12.0f;
        const float right = left + 12.0f;
        columnPanel->SetBounds(D2D1::RectF(left, 0.0f, right, static_cast<float>(kRows) * 5.0f));
        for (size_t row = 0u; row < kRows; ++row)
        {
            const D2D1_RECT_F bounds = D2D1::RectF(left, static_cast<float>(row) * 5.0f, right, static_cast<float>(row + 1u) * 5.0f);
            DxUi::Panel* parent      = columnPanel;
            for (size_t depth = 0u; depth < kChain; ++depth)
            {
                auto* panel = parent->AddChild<DxUi::Panel>();
                panel->SetBounds(bounds);
                parent = panel;
            }
            parent->AddChild<DxUi::Button>(L"")->SetBounds(bounds); // no text: no ink escapes a 5 DIP row

            if (column == 0u && row == 0u)
                tree.innermostFirst = parent;
        }
    }
    tree.first  = D2D1::Point2F(6.0f, 2.5f);
    tree.second = D2D1::Point2F(6.0f, 7.5f);
    return tree;
}

[[nodiscard]] inline double MicrosecondsPer(LONGLONG ticks, int count) noexcept
{
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(ticks) * 1'000'000.0 / static_cast<double>(frequency.QuadPart) / static_cast<double>(count);
}

template <typename Action> [[nodiscard]] double MinimumMean(int count, const Action& action)
{
    double best = 1.0e300;
    for (int run = 0; run < kRuns; ++run)
    {
        LARGE_INTEGER begin{}, end{};
        QueryPerformanceCounter(&begin);
        for (int index = 0; index < count; ++index)
            action(index);
        QueryPerformanceCounter(&end);
        best = (std::min)(best, MicrosecondsPer(end.QuadPart - begin.QuadPart, count));
    }
    return best;
}
} // namespace CostMeasure

inline void MeasureRenderEffectsCost(GraphicsFixture& gpu)
{
    using namespace CostMeasure;
    Check(! DxUi::RenderEffectsAccess::AnyAlive(), "W5.3 F1: no control of the process has effects before the measurement");
    EffectsView view(gpu);
    const Tree tree = Build(*view.root);
    view.Frame();
    const auto move = [&](int index)
    {
        const D2D1_POINT_2F at = index % 2 == 0 ? tree.first : tree.second;
        DxUi::PointerEvent event{};
        event.action  = DxUi::PointerAction::Move;
        event.xPixels = at.x;
        event.yPixels = at.y;
        static_cast<void>(view.view.DispatchPointer(event));
    };
    const double dispatchWithout = MinimumMean(kMoves, move);
    // One opacity on a Button outside the tree, off its hit path: the process now has effects.
    std::unique_ptr<DxUi::Button> outside = std::make_unique<DxUi::Button>(L"outside");
    outside->SetOpacity(0.5f, PropertyMotion::Immediate);
    Check(DxUi::RenderEffectsAccess::AnyAlive(), "W5.3 F1: one effect makes AnyAlive true");
    view.Frame();
    const double dispatchWith = MinimumMean(kMoves, move);

    // The extents, on a view of their own each: every extent bounded, then an undeclared control as the root's first child.
    struct Extents
    {
        double row      = 0.0;
        double topology = 0.0;
        double change   = 0.0; // the add and the take alone
        bool bounded    = false;
    };
    const auto measureExtents = [&gpu](bool unboundedFirst)
    {
        EffectsView extentView(gpu);
        if (unboundedFirst)
            extentView.root->AddChild<Undeclared>()->SetBounds(D2D1::RectF(0.0f, 0.0f, 10.0f, 10.0f));
        const Tree extentTree   = Build(*extentView.root);
        DxUi::ControlHost& host = extentView.Host();
        DxUi::Panel& root       = *extentView.root;
        extentView.Frame();
        D2D1_RECT_F extent{};
        Extents result;
        result.bounded = DxUi::PaintExtentAccess::LocalExtent(host, root, extent);
        // A moving effect's frame: one row's chain stale up to the root.
        result.row = MinimumMean(kExtents,
                                 [&](int)
        {
            DxUi::PaintExtentAccess::ExtentChanged(*extentTree.innermostFirst);
            static_cast<void>(DxUi::PaintExtentAccess::LocalExtent(host, root, extent));
        });
        // A child added and taken back moves the topology revision: every cached extent is stale. The add and the take are in
        // the step (the bounded figure is the reference).
        const auto change = [&]
        {
            static_cast<void>(root.AddChild<DxUi::Panel>());
            static_cast<void>(root.TakeChild(root.DebugChildCount() - 1u));
            static_cast<void>(root.CompactChildren());
        };
        result.topology = MinimumMean(kExtents / 20,
                                      [&](int)
        {
            change();
            static_cast<void>(DxUi::PaintExtentAccess::LocalExtent(host, root, extent));
        });
        result.change   = MinimumMean(kExtents / 20, [&](int) { change(); });
        return result;
    };
    const Extents bounded   = measureExtents(false);
    const Extents unbounded = measureExtents(true);
    outside.reset();
    Check(bounded.bounded && ! unbounded.bounded, "W5.3 F1: the undeclared first child makes the root's extent unbounded");
    std::cout << std::format("W5.3 F1 cost on {} Buttons at depth 8 ({} controls), minimum of {} runs' means:\n",
                             kColumns * kRows,
                             1u + kColumns * (1u + kRows * (kChain + 1u)),
                             kRuns)
              << std::format("  pointer move dispatch: {:.3f} us without effects, {:.3f} us with one effect elsewhere (difference {:.3f} us)\n",
                             dispatchWithout,
                             dispatchWith,
                             dispatchWith - dispatchWithout)
              << std::format("  root extent after one row's frame: {:.3f} us bounded, {:.3f} us unbounded\n", bounded.row, unbounded.row)
              << std::format("  root extent after a topology change (add and take a child included): {:.3f} us bounded, {:.3f} us unbounded\n",
                             bounded.topology,
                             unbounded.topology)
              << std::format("  the add and take alone: {:.3f} us bounded, {:.3f} us unbounded (the extent walk: {:.3f} us, {:.3f} us)\n",
                             bounded.change,
                             unbounded.change,
                             bounded.topology - bounded.change,
                             unbounded.topology - unbounded.change);
}

// ---- W5.13: a ScrollPanel's content on whole device pixels ---------------------------------------------------------------------
// A ScrollPanel draws its content under its offset rounded to whole device pixels (ScrollFeelAccess::DrawnScrollOffset), and
// everything that places or finds that content reads the same drawn offset.

// A region frame against a whole frame while a ScrollPanel scrolls between device pixels at 100, 125, 150 and 175%.
inline void TestParityScrollDevicePixels(GraphicsFixture& gpu)
{
    RunFocusedParity(gpu, [] { return RenderEffectsScript::ScrollDevicePixelsScript<EmbeddedScene>(); });
}

namespace ScrollDevicePixels
{
using IncrementalParity::ParityFrame;
// The device pixels of `dip` at `scale`, grown by one pixel on every side (an antialiased edge).
[[nodiscard]] inline RECT ToDevice(const D2D1_RECT_F& dip, float scale) noexcept
{
    return RECT{static_cast<LONG>(std::floor(dip.left * scale)) - 1,
                static_cast<LONG>(std::floor(dip.top * scale)) - 1,
                static_cast<LONG>(std::ceil(dip.right * scale)) + 1,
                static_cast<LONG>(std::ceil(dip.bottom * scale)) + 1};
}
[[nodiscard]] inline D2D1_RECT_F MovedUp(D2D1_RECT_F rect, float dip) noexcept
{
    rect.top -= dip;
    rect.bottom -= dip;
    return rect;
}
// The pixels of `region` (device pixels of `now`) that differ from `reference`'s pixel `shiftRows` rows lower.
[[nodiscard]] inline size_t Differing(const ParityFrame& now, const ParityFrame& reference, const RECT& region, int shiftRows = 0)
{
    Check(now.widthPx == reference.widthPx && now.heightPx == reference.heightPx, "W5.13: the frames compared have one size");
    size_t count = 0u;
    for (LONG y = (std::max)(0L, region.top); y < (std::min)(static_cast<LONG>(now.heightPx), region.bottom); ++y)
    {
        const LONG from = y + shiftRows;
        if (from < 0 || from >= static_cast<LONG>(now.heightPx))
            continue;
        for (LONG x = (std::max)(0L, region.left); x < (std::min)(static_cast<LONG>(now.widthPx), region.right); ++x)
        {
            const size_t at = (static_cast<size_t>(y) * now.widthPx + static_cast<size_t>(x)) * 4u;
            const size_t rf = (static_cast<size_t>(from) * now.widthPx + static_cast<size_t>(x)) * 4u;
            count += std::memcmp(&now.bgra[at], &reference.bgra[rf], 4u) != 0 ? 1u : 0u;
        }
    }
    return count;
}
// FNV-1a of a frame's pixels: printed so that a run before and a run after a change can be compared.
[[nodiscard]] inline uint64_t Hash(const ParityFrame& frame) noexcept
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const uint8_t byte : frame.bgra)
        hash = (hash ^ byte) * 0x100000001B3ull;
    return hash;
}
[[nodiscard]] inline std::unique_ptr<EmbeddedScene> MakeScene(GraphicsFixture& gpu, UINT dpi)
{
    auto scene = std::make_unique<EmbeddedScene>(gpu.device.get());
    scene->SetDpi(dpi);
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = true; // a popup opens and a scroll lands at once
    scene->Host().SetTheme(theme);
    return scene;
}
} // namespace ScrollDevicePixels

// The content, an open ComboBox's popup (the ComboBox's overlay pass) and a PopupLayer's Button below the viewport (the overlay
// pass of the ScrollPanel) at an offset of 10.6 and of 11.4 device pixels draw exactly what they draw at 11, at 100, 125, 150
// and 175%. At 100% the frame at 11 device pixels is printed as a hash (a whole-pixel offset draws what it drew before).
inline void TestScrolledContentDrawnAtTheRoundedOffset(GraphicsFixture& gpu)
{
    using namespace ScrollDevicePixels;
    std::vector<std::string> failures;
    for (const UINT dpi : {96u, 120u, 144u, 168u})
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        auto scene        = MakeScene(gpu, dpi);
        auto root         = std::make_unique<DxUi::Panel>();
        auto* scroll      = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetInternalScrollbarEnabled(false);
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 300.0f));
        auto* button = scroll->AddChild<DxUi::Button>(L"Scrolled content gyp");
        button->SetBounds(D2D1::RectF(20.0f, 40.0f, 200.0f, 72.0f));
        auto* combo = scroll->AddChild<DxUi::ComboBox>();
        combo->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}, {L"c", L"Gamma"}});
        combo->SetSelectedIndex(0u);
        combo->SetBounds(D2D1::RectF(220.0f, 40.0f, 400.0f, 72.0f));
        auto* layer = scroll->AddChild<DxUi::PopupLayer>();
        layer->SetBounds(D2D1::RectF(20.0f, 290.0f, 200.0f, 330.0f));
        auto* overlay = layer->AddChild<DxUi::Button>(L"Overlay content gyp");
        overlay->SetBounds(D2D1::RectF(20.0f, 290.0f, 200.0f, 330.0f));
        scroll->SetContentHeight(900.0f);
        scene->SetRoot(std::move(root));
        static_cast<void>(scene->Capture(false));
        for (const IncrementalParity::ParityPointer kind :
             {IncrementalParity::ParityPointer::Move, IncrementalParity::ParityPointer::Down, IncrementalParity::ParityPointer::Up})
            scene->Pointer(kind, D2D1::Point2F(310.0f, 56.0f)); // a click opens the popup
        scene->Advance(16u);
        Check(combo->IsPopupOpen(), "W5.13: the scrolled ComboBox's popup is open");
        const auto at = [&](float devicePixels)
        {
            scroll->SetScrollOffset(devicePixels / scale);
            scene->Advance(16u);
            return scene->Capture(false);
        };
        const ParityFrame whole = at(11.0f);
        Check(combo->IsPopupOpen(), "W5.13: the popup stays open while its ComboBox scrolls");
        const float drawnDip = 11.0f / scale;
        const RECT content   = ToDevice(MovedUp(D2D1::RectF(20.0f, 40.0f, 400.0f, 72.0f), drawnDip), scale);
        const RECT popup     = ToDevice(MovedUp(combo->DebugGetPopupBounds(), drawnDip), scale);
        const RECT below     = ToDevice(MovedUp(overlay->GetBounds(), drawnDip), scale);
        if (dpi == 96u)
            std::cout << std::format("W5.13 a ScrollPanel at a whole-pixel offset (11 px, 100%): frame hash 0x{:016X}\n", Hash(whole));
        for (const float fraction : {10.6f, 11.4f})
        {
            const ParityFrame now = at(fraction);
            const size_t a = Differing(now, whole, content), b = Differing(now, whole, popup), c = Differing(now, whole, below);
            std::cout << std::format(
                "W5.13 {} dpi offset {:.1f} px against 11 px: content {} px, ComboBox popup {} px, PopupLayer overlay {} px differ\n", dpi, fraction, a, b, c);
            if (a != 0u)
                failures.push_back(std::format("{} dpi offset {:.1f} px: the content differs from the content at 11 px ({} px)", dpi, fraction, a));
            if (b != 0u)
                failures.push_back(std::format("{} dpi offset {:.1f} px: the ComboBox popup differs from the popup at 11 px ({} px)", dpi, fraction, b));
            if (c != 0u)
                failures.push_back(std::format("{} dpi offset {:.1f} px: the overlay content differs from the overlay at 11 px ({} px)", dpi, fraction, c));
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.13 " << failure << '\n';
    Check(failures.empty(), "W5.13: a ScrollPanel between device pixels draws its content, its popups and its overlay content at the rounded offset");
    std::cout << "PASS W5.13 a ScrollPanel between device pixels draws its content, its popups and its overlay content at the rounded offset\n";
}

// A ScrollPanel inside a scrolled ScrollPanel, and inside a Panel translated by 3 device pixels: the inner content is rigid,
// moved by the sum of the drawn offsets (each on whole device pixels) at 100, 125, 150 and 175%, when either panel scrolls.
inline void TestNestedScrollPanelsMoveRigidly(GraphicsFixture& gpu)
{
    using namespace ScrollDevicePixels;
    std::vector<std::string> failures;
    for (const UINT dpi : {96u, 120u, 144u, 168u})
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        auto scene        = MakeScene(gpu, dpi);
        auto root         = std::make_unique<DxUi::Panel>();
        auto* holder      = root->AddChild<DxUi::Panel>();
        holder->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 460.0f));
        auto* outer = holder->AddChild<DxUi::ScrollPanel>();
        outer->SetInternalScrollbarEnabled(false);
        outer->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 460.0f));
        auto* inner = outer->AddChild<DxUi::ScrollPanel>();
        inner->SetInternalScrollbarEnabled(false);
        inner->SetBounds(D2D1::RectF(20.0f, 100.0f, 420.0f, 400.0f));
        inner->AddChild<DxUi::Button>(L"Inner content gyp")->SetBounds(D2D1::RectF(40.0f, 150.0f, 240.0f, 182.0f));
        inner->AddChild<DxUi::Label>(L"Inner label: Hamburgefonstiv")->SetBounds(D2D1::RectF(40.0f, 200.0f, 400.0f, 224.0f));
        inner->SetContentHeight(900.0f);
        outer->SetContentHeight(1200.0f);
        scene->SetRoot(std::move(root));
        const auto frame = [&](float outerPx, float innerPx, float holderPx)
        {
            outer->SetScrollOffset(outerPx / scale);
            inner->SetScrollOffset(innerPx / scale);
            holder->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, holderPx / scale), DxUi::PropertyMotion::Immediate);
            scene->Advance(16u);
            return scene->Capture(false);
        };
        const ParityFrame reference = frame(0.0f, 0.0f, 0.0f);
        struct Case
        {
            float outerPx, innerPx, holderPx;
            int moved; // device rows the content moves up
        };
        for (const Case& c : {Case{10.6f, 0.0f, 0.0f, 11}, Case{0.0f, 7.3f, 0.0f, 7}, Case{10.6f, 7.3f, 0.0f, 18}, Case{10.6f, 7.3f, 3.0f, 15}})
        {
            const ParityFrame now = frame(c.outerPx, c.innerPx, c.holderPx);
            const RECT region     = ToDevice(MovedUp(D2D1::RectF(40.0f, 150.0f, 400.0f, 224.0f), static_cast<float>(c.moved) / scale), scale);
            const size_t differ   = Differing(now, reference, region, c.moved);
            std::cout << std::format("W5.13 {} dpi outer {:.1f} px, inner {:.1f} px, ancestor moved down {:.0f} px: {} pixels of the inner content differ "
                                     "from the unscrolled content moved by {} rows\n",
                                     dpi,
                                     c.outerPx,
                                     c.innerPx,
                                     c.holderPx,
                                     differ,
                                     c.moved);
            if (differ != 0u)
                failures.push_back(
                    std::format("{} dpi outer {:.1f} px, inner {:.1f} px, ancestor {:.0f} px: {} pixels", dpi, c.outerPx, c.innerPx, c.holderPx, differ));
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.13 nested " << failure << '\n';
    Check(failures.empty(), "W5.13: nested ScrollPanels move their inner content rigidly by whole device pixels");
    std::cout << "PASS W5.13 nested ScrollPanels move their inner content rigidly by whole device pixels\n";
}

// At 100%, a Button scrolled by 10.6 DIP is drawn from row 89 (the drawn offset is 11) to row 118: a pointer on row 89 (as a
// window reports it, whole pixels) clicks it and one on row 119 does not; UI Automation reports the drawn rectangle.
inline void TestScrolledHitAndUiaOnTheDrawnPixels(GraphicsFixture& gpu)
{
    EffectsView view(gpu);
    auto* scroll = view.root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    scroll->SetInternalScrollbarEnabled(false);
    scroll->SetContentHeight(1'000.0f);
    auto* target = scroll->AddChild<DxUi::Button>(L"Drawn target");
    target->SetBounds(D2D1::RectF(20.0f, 100.0f, 140.0f, 130.0f));
    size_t clicks = 0u;
    target->SetOnClick([&clicks] { ++clicks; });
    scroll->SetScrollOffset(10.6f);
    view.Frame();
    const auto click = [&](float y)
    {
        const size_t before = clicks;
        for (const DxUi::PointerAction action : {DxUi::PointerAction::Move, DxUi::PointerAction::Down, DxUi::PointerAction::Up})
        {
            DxUi::PointerEvent event{};
            event.xPixels = 60.0f;
            event.yPixels = y;
            event.action  = action;
            static_cast<void>(view.view.DispatchPointer(event));
        }
        view.Frame();
        return clicks != before;
    };
    const bool firstRow = click(89.0f);
    const bool rowBelow = click(119.0f);
    std::cout << "W5.13 a Button scrolled by 10.6 DIP: a pointer on row 89 " << (firstRow ? "clicks" : "misses") << " it, on row 119 "
              << (rowBelow ? "clicks" : "misses") << " it\n";
    Check(firstRow, "W5.13: a pointer on a scrolled Button's first drawn row clicks it");
    Check(! rowBelow, "W5.13: a pointer on the row below a scrolled Button's last drawn row does not click it");
    AccessibilityBuildCost::Client client(view.view, 0x5313u, kWidth, kHeight);
    static_cast<void>(client.Publish());
    std::wstring name;
    const std::optional<UiaRect> bounds = UiaBoundsAt(client.Provider(), D2D1::Point2F(60.0f, 110.0f), name);
    Check(bounds.has_value(), "W5.13: UI Automation finds the scrolled Button");
    std::wcout << L"W5.13 UIA bounds of the Button scrolled by 10.6 DIP: " << name << L" " << bounds->left << L"," << bounds->top << L" " << bounds->width
               << L"x" << bounds->height << L"\n";
    Check(name == L"Drawn target" && Near(*bounds, 20.0, 89.0, 120.0, 30.0), "W5.13: UI Automation reports a scrolled Button's drawn rectangle");
    std::cout << "PASS W5.13 hit testing and UI Automation find scrolled content where it is drawn\n";
}

inline void RunAll(GraphicsFixture& gpu)
{
    struct Entry
    {
        const char* name;
        void (*test)(GraphicsFixture&);
    };
    static constexpr Entry kTests[] = {
        {"TestEffectsCostNothingWithout", &TestEffectsCostNothingWithout},
        {"TestOpacityEqualsAnOffscreenGroup", &TestOpacityEqualsAnOffscreenGroup},
        {"TestHitTestingAndUiaBoundsUnderRotationAndScale", &TestHitTestingAndUiaBoundsUnderRotationAndScale},
        {"TestNoOpAssignmentMakesNoInvalidation", &TestNoOpAssignmentMakesNoInvalidation},
        {"TestReducedMotionLandsAtOnce", &TestReducedMotionLandsAtOnce},
        {"TestReduceFormFadesOpacityAndLandsGeometry", &TestReduceFormFadesOpacityAndLandsGeometry},
        {"TestRoundedClipGeometryIsKept", &TestRoundedClipGeometryIsKept},
        {"TestUnseenEffectsLand", &TestUnseenEffectsLand},
        {"TestFx5TenAnimatedOpacities", &TestFx5TenAnimatedOpacities},
        {"TestRenderEffectsParity", &TestRenderEffectsParity},
        {"TestParityScaledScroll", &TestParityScaledScroll},
        {"TestParitySlideIn", &TestParitySlideIn},
        {"TestParityNestedChildFirst", &TestParityNestedChildFirst},
        {"TestParityNestedParentFirst", &TestParityNestedParentFirst},
        {"TestParityOverlayUnderClip", &TestParityOverlayUnderClip},
        {"TestParityClockMoves", &TestParityClockMoves},
        {"TestParityEdgeOfViewport", &TestParityEdgeOfViewport},
        {"TestScaledScrollPanelScrollsInItsOwnSpace", &TestScaledScrollPanelScrollsInItsOwnSpace},
        {"TestStatedMotionShowsFromOffView", &TestStatedMotionShowsFromOffView},
        {"TestOnePaintSamplesOneInstant", &TestOnePaintSamplesOneInstant},
        {"TestTargetSwitchInsideAnEffectLayer", &TestTargetSwitchInsideAnEffectLayer},
        {"TestFadeCyclesKeepTheirInkEscape", &TestFadeCyclesKeepTheirInkEscape},
        {"TestInvertedClipPublishesNothing", &TestInvertedClipPublishesNothing},
        {"TestRoundedClipCollapsesSmoothly", &TestRoundedClipCollapsesSmoothly},
        {"TestRootAtOpacityZeroPaintsNothing", &TestRootAtOpacityZeroPaintsNothing},
        {"TestBracedClipPicksTheRectangle", &TestBracedClipPicksTheRectangle},
        {"TestPointerPositionsUnderEffects", &TestPointerPositionsUnderEffects},
        {"TestAnchorsFollowTheEffects", &TestAnchorsFollowTheEffects},
        {"TestTryMapPointInInvertsMapPointOut", &TestTryMapPointInInvertsMapPointOut},
        {"TestParityScrollDevicePixels", &TestParityScrollDevicePixels},
        {"TestScrolledContentDrawnAtTheRoundedOffset", &TestScrolledContentDrawnAtTheRoundedOffset},
        {"TestNestedScrollPanelsMoveRigidly", &TestNestedScrollPanelsMoveRigidly},
        {"TestScrolledHitAndUiaOnTheDrawnPixels", &TestScrolledHitAndUiaOnTheDrawnPixels},
    };
    // DXUI_RENDER_EFFECTS_TEST=<name> runs that test alone (with --test-render-effects), to replay one.
    char* only        = nullptr;
    size_t onlyLength = 0u;
    std::string selected;
    if (_dupenv_s(&only, &onlyLength, "DXUI_RENDER_EFFECTS_TEST") == 0 && only)
    {
        selected = only;
        std::free(only);
    }
    size_t ran = 0u;
    for (const Entry& entry : kTests)
        if (selected.empty() || selected == entry.name)
        {
            entry.test(gpu);
            ++ran;
        }
    Check(ran != 0u, "W5.3: DXUI_RENDER_EFFECTS_TEST names a render-effects test");
}
} // namespace RenderEffectsTests
