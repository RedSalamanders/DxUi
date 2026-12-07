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
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.RenderEffects.h"
#include "Support/WorkCounters.h"

#include <d2d1_1.h>

#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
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

inline void RunAll(GraphicsFixture& gpu)
{
    TestEffectsCostNothingWithout(gpu);
    TestOpacityEqualsAnOffscreenGroup(gpu);
    TestHitTestingAndUiaBoundsUnderRotationAndScale(gpu);
    TestNoOpAssignmentMakesNoInvalidation(gpu);
    TestReducedMotionLandsAtOnce(gpu);
    TestRoundedClipGeometryIsKept(gpu);
    TestUnseenEffectsLand(gpu);
    TestFx5TenAnimatedOpacities(gpu);
    TestRenderEffectsParity(gpu);
}
} // namespace RenderEffectsTests
