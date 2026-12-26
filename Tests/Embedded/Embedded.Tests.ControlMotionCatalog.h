#pragma once
// W5.4 (performance and motion plan, "Motion in every control"): the control motion catalog. One row per animated state of
// a library control; each row is driven on a WARP view (no window) by FX11's schedule (its four rates and step clock,
// Embedded.Tests.PerformanceFixtureFx11.h; FX11's scene holds none of the catalog's controls, so the rows bring their own,
// as W5.2's gate does) and observed through the shared motion probe (Detail::MotionProbe):
// - the state change makes exactly one MotionValue start on the control, under the row's token;
// - G14: at every frame of 30, 60, 144 and 240 Hz the field is where its token puts it at that instant (a reference value
//   started from the same state at the same instant), so the motion does not depend on the frame rate;
// - its frames allocate nothing once the row is warm (the Embedded suite's C++ allocation sink);
// - once it lands, the control is ticked no more (0 Control::Tick calls over the following frames);
// - under reduced motion the change makes no start and one landing, and asks for no tick.
// The rows and those checks live in Support.Tests.ControlMotionRows.h, which the window-host catalog runs too; this file
// gives them an embedded port and adds the checks that read the embedded view (pictures, transition brushes, first paint).
// Included once, from Embedded.Tests.Embedded.cpp, after the allocation instrument and Check. Later slices add their rows.
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.ControlMotion.h"
#include "Controls/DxUi.PageTransition.h"
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Support.Tests.ControlMotionRows.h"
#include "Support/Motion.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace ControlMotionCatalog
{
using DxUi::Detail::MotionToken;

// The catalog's port on an EmbeddedHost view (no window): its frames count the Embedded suite's C++ allocations.
class EmbeddedCatalogPort final : public CatalogPort
{
public:
    EmbeddedCatalogPort()                                      = default;
    EmbeddedCatalogPort(const EmbeddedCatalogPort&)            = delete;
    EmbeddedCatalogPort& operator=(const EmbeddedCatalogPort&) = delete;
    EmbeddedCatalogPort(EmbeddedCatalogPort&&)                 = delete;
    EmbeddedCatalogPort& operator=(EmbeddedCatalogPort&&)      = delete;
    ~EmbeddedCatalogPort() override                            = default;

    DxUi::EmbeddedHost view;

    [[nodiscard]] DxUi::ControlHost& Controls() noexcept override
    {
        return view.Controls();
    }
    void DispatchPointer(const DxUi::PointerEvent& event) override
    {
        static_cast<void>(view.DispatchPointer(event));
    }
    void DispatchKey(UINT virtualKey, bool down) override
    {
        static_cast<void>(view.DispatchKey(virtualKey, down));
    }
    void Frame(uint64_t clockMs, const char* what) override
    {
        static_cast<void>(view.AdvanceAnimation(clockMs));
        if (FAILED(view.Prepare(kWidth, kHeight)))
            Check(false, what);
    }
    [[nodiscard]] bool CountsAllocations() const noexcept override
    {
        return true;
    }
    void BeginCounting() noexcept override
    {
        _wasCounting     = countAllocations;
        countAllocations = true;
        _before          = allocations;
    }
    [[nodiscard]] size_t EndCounting() noexcept override
    {
        const size_t counted = allocations - _before;
        countAllocations     = _wasCounting;
        return counted;
    }

private:
    bool _wasCounting = false;
    size_t _before    = 0u;
};

// The scene's embedded view.
[[nodiscard]] DxUi::EmbeddedHost& View(Scene& scene) noexcept
{
    return static_cast<EmbeddedCatalogPort&>(*scene.port).view;
}

void Build(Scene& scene, const Row& row, GraphicsFixture& gpu)
{
    scene.port = std::make_unique<EmbeddedCatalogPort>();
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 catalog graphics");
    Hr(View(scene).Attach(std::move(graphics), StoppedTestClock()), "W5.4 catalog attach");
    BuildOnPort(scene, row);
}

// One row at every FX11 rate and under reduced motion on the embedded view (Support.Tests.ControlMotionRows.h); returns
// whether the row held.
inline bool RunRow(const Row& row, GraphicsFixture& gpu)
{
    Scene scene;
    Build(scene, row, gpu);
    return RunRow(row, scene);
}

// ---- Transition brushes (W5.4 review H1) -----------------------------------------------------------------------------------

// Forty Checkboxes and ten Toggles in one view, all changed in the same frame (a "select all").
struct ManyScene final
{
    ManyScene()                            = default;
    ManyScene(const ManyScene&)            = delete;
    ManyScene& operator=(const ManyScene&) = delete;
    ManyScene(ManyScene&&)                 = delete;
    ManyScene& operator=(ManyScene&&)      = delete;
    ~ManyScene()                           = default;

    DxUi::EmbeddedHost view;
    std::array<DxUi::Toggle*, 50> controls{}; // Checkbox derives from Toggle: 40 Checkboxes, then 10 Toggles
    uint64_t clockMs     = PerformanceFixtures::kClockOriginMs;
    size_t keyedBothEnds = 0u;
};

constexpr uint32_t kManyWidth  = 480u;
constexpr uint32_t kManyHeight = 240u;

void FrameMany(ManyScene& scene)
{
    static_cast<void>(scene.view.AdvanceAnimation(scene.clockMs));
    if (FAILED(scene.view.Prepare(kManyWidth, kManyHeight)))
        Check(false, "W5.4 many-controls frame");
}

void SettleMany(ManyScene& scene, uint64_t ms)
{
    for (uint64_t elapsed = 0u; elapsed < ms; elapsed += 16u)
    {
        scene.clockMs += 16u;
        FrameMany(scene);
    }
}

void ApplyMany(ManyScene& scene, bool on)
{
    for (DxUi::Toggle* const control : scene.controls)
        control->SetChecked(on);
}

void BuildMany(ManyScene& scene, GraphicsFixture& gpu)
{
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 many-controls graphics");
    Hr(scene.view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 many-controls attach");
    scene.view.Controls().SetTheme(DxUi::MakeDefaultThemePalette(false));
    auto root = std::make_unique<DxUi::Panel>();
    for (size_t index = 0u; index < scene.controls.size(); ++index)
    {
        DxUi::Toggle* const control = index < 40u ? static_cast<DxUi::Toggle*>(root->AddChild<DxUi::Checkbox>(L"Box")) : root->AddChild<DxUi::Toggle>(L"Tog");
        const float left            = static_cast<float>(index % 5u) * 96.0f;
        const float top             = static_cast<float>(index / 5u) * 24.0f;
        control->SetBounds(D2D1::RectF(left + 2.0f, top + 1.0f, left + 94.0f, top + 23.0f));
        scene.controls[index] = control;
    }
    scene.view.Controls().SetRoot(std::move(root));
    Hr(scene.view.Prepare(kManyWidth, kManyHeight), "W5.4 many-controls prepare");
    static_cast<void>(scene.view.AdvanceAnimation(scene.clockMs));
    SettleMany(scene, 500u);
    // Warm the keyed brushes of both ends with no motion (reduced motion lands every change), so no in-between color of an
    // earlier motion is in the keyed cache when the measured motion runs.
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = true;
    scene.view.Controls().SetTheme(theme);
    ApplyMany(scene, true);
    SettleMany(scene, 100u);
    ApplyMany(scene, false);
    SettleMany(scene, 100u);
    // Every color of both ends is keyed now; the theme change below releases the keyed brushes, and the measured motion's
    // landing keys the checked end's again: the keyed cache may come back to this size, never above it.
    scene.keyedBothEnds = scene.view.Controls().DebugGetBrushCacheSize();
    theme.reducedMotion = false;
    scene.view.Controls().SetTheme(theme);
    SettleMany(scene, 100u);
}

std::vector<uint8_t> CaptureMany(ManyScene& scene, GraphicsFixture& gpu)
{
    scene.view.MarkDirty();
    Hr(scene.view.Prepare(kManyWidth, kManyHeight), "W5.4 many-controls capture prepare");
    gpu.Bind();
    Hr(scene.view.Composite(gpu.context.get(), gpu.Viewport()), "W5.4 many-controls composite");
    std::vector<uint8_t> pixels;
    Hr(gpu.Read(pixels), "W5.4 many-controls read");
    return pixels;
}

// H1: past the frame's first 64 transition brushes an in-between color must not become a keyed brush; the frames of the motion
// after its first allocate nothing, create no brush, add no keyed entry and serve no fallback; the picture at a frozen
// progress equals a fresh render of the same state.
inline bool TestTransitionBrushesUnderManyControls(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  many controls: " << what << '\n';
            held = false;
        }
    };
    auto scene = std::make_unique<ManyScene>();
    BuildMany(*scene, gpu);
    DxUi::ControlHost& host  = scene->view.Controls();
    const size_t keyedBefore = host.DebugGetBrushCacheSize();
    ApplyMany(*scene, true);
    // The frames of the motion. The first one that draws an in-between state (its transition brushes grow to its need) is not
    // counted; every later frame in flight must allocate nothing, create no brush and add no keyed entry. The landing frame
    // keys the colors of the checked end (no more than the warm-up keyed for both ends).
    const uint64_t fallbacksStart = DxUi::Detail::Work().frame.transitionBrushFallbacks;
    const bool wasCounting        = countAllocations;
    bool grown                    = false;
    size_t inFlightFrames         = 0u;
    size_t allocated              = 0u;
    uint64_t created              = 0u;
    size_t keyedInFlight          = 0u;
    size_t landingKeys            = 0u;
    uint64_t landingCreated       = 0u;
    for (size_t step = 0u; step < 60u; ++step)
    {
        scene->clockMs += 16u;
        const uint64_t ticks        = DxUi::Detail::Work().frame.tickCalls;
        const uint64_t createdFrame = host.DebugGetSolidBrushCreateCount();
        const size_t keyedFrame     = host.DebugGetBrushCacheSize();
        countAllocations            = true;
        const size_t before         = allocations;
        FrameMany(*scene);
        const size_t frameAllocations = allocations - before;
        countAllocations              = wasCounting;
        const uint64_t frameCreated   = host.DebugGetSolidBrushCreateCount() - createdFrame;
        const size_t frameKeys        = host.DebugGetBrushCacheSize() - keyedFrame;
        if (DxUi::Detail::Work().frame.tickCalls == ticks)
            continue; // at rest
        if (! grown)
        {
            grown = frameCreated != 0u && frameKeys == 0u;
            continue;
        }
        if (frameKeys != 0u)
        {
            landingKeys += frameKeys;
            landingCreated += frameCreated;
            continue;
        }
        ++inFlightFrames;
        allocated += frameAllocations;
        created += frameCreated;
        keyedInFlight += frameKeys;
    }
    const uint64_t fallbacks = DxUi::Detail::Work().frame.transitionBrushFallbacks - fallbacksStart;
    std::cout << "  many controls: keyed " << keyedBefore << " -> " << host.DebugGetBrushCacheSize() << " (both ends " << scene->keyedBothEnds << "), "
              << inFlightFrames << " frames in flight after the first: " << allocated << " allocations, " << created << " brushes created; landing keys "
              << landingKeys << " with " << landingCreated << " brushes; " << fallbacks << " fallbacks; brush objects at rest "
              << scene->view.GetStatistics().cachedBrushes << '\n';
    require(grown && inFlightFrames >= 5u, "the motion spans frames");
    require(allocated == 0u, "0 heap allocations per frame after the first frame of the motion");
    require(created == 0u, "no brush is created after the first frame of the motion");
    require(landingCreated == landingKeys && host.DebugGetBrushCacheSize() <= scene->keyedBothEnds,
            "the keyed brush cache does not grow with in-between colors");
    require(fallbacks == 0u, "no transition-brush request falls back (frame.transitionBrushFallbacks)");

    // The picture at a frozen progress, against a fresh render of the same state at the same progress.
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    ApplyMany(*scene, false);
    scene->clockMs += 16u;
    FrameMany(*scene);
    scene->clockMs += 48u;
    FrameMany(*scene);
    probe.frozenProgress  = 0.5f;
    const auto warmPixels = CaptureMany(*scene, gpu);
    probe.frozenProgress  = -1.0f;
    auto fresh            = std::make_unique<ManyScene>();
    BuildMany(*fresh, gpu);
    ApplyMany(*fresh, true);
    SettleMany(*fresh, 1'000u);
    ApplyMany(*fresh, false);
    probe.frozenProgress   = 0.5f;
    const auto freshPixels = CaptureMany(*fresh, gpu);
    probe.frozenProgress   = -1.0f;
    DxUi::Detail::InstallMotionProbe(previous);
    require(warmPixels == freshPixels, "every pixel at frozen progress 0.5 equals a fresh render at the same progress");
    return held;
}

// A control whose paint keeps a noted-colors transition scope open on every frame (as a looping control does) and draws a
// constant color, a pair with equal ends, both ends of a pair at progress 0 and 1, and the pair in between.
class NeverClosingScopeControl final : public DxUi::Control
{
public:
    NeverClosingScopeControl()                                           = default;
    NeverClosingScopeControl(const NeverClosingScopeControl&)            = delete;
    NeverClosingScopeControl& operator=(const NeverClosingScopeControl&) = delete;
    NeverClosingScopeControl(NeverClosingScopeControl&&)                 = delete;
    NeverClosingScopeControl& operator=(NeverClosingScopeControl&&)      = delete;
    ~NeverClosingScopeControl() override                                 = default;

    float progress = 0.5f;
    void Paint(DxUi::ControlHost& host) const override
    {
        const DxUi::TransitionBrushScope transition(host, true, DxUi::TransitionBrushScope::NotedColors{});
        constexpr D2D1_COLOR_F constant{0.31f, 0.61f, 0.91f, 1.0f};
        constexpr D2D1_COLOR_F from{0.11f, 0.23f, 0.37f, 1.0f};
        constexpr D2D1_COLOR_F to{0.71f, 0.53f, 0.17f, 1.0f};
        const std::array colors{constant,
                                DxUi::Detail::MixMotionColor(from, from, progress),
                                DxUi::Detail::MixMotionColor(from, to, 0.0f),
                                DxUi::Detail::MixMotionColor(from, to, 1.0f),
                                DxUi::Detail::MixMotionColor(from, to, progress)};
        ID2D1DeviceContext* const context = host.GetDeviceContext();
        float left                        = GetBounds().left;
        for (const D2D1_COLOR_F& color : colors)
        {
            if (ID2D1SolidColorBrush* const brush = host.GetSolidBrush(color); brush && context)
                context->FillRectangle(D2D1::RectF(left, GetBounds().top, left + 10.0f, GetBounds().bottom), brush);
            left += 10.0f;
        }
    }
};

// Only an in-between color takes a transition brush: a color that is not in between comes from the keyed cache, also in a
// scope that never closes.
inline bool TestNotInBetweenColorsStayKeyed(GraphicsFixture& gpu)
{
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 noted-colors graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 noted-colors attach");
    auto root     = std::make_unique<DxUi::Panel>();
    auto* control = root->AddChild<NeverClosingScopeControl>();
    control->SetBounds(D2D1::RectF(0.0f, 0.0f, 60.0f, 20.0f));
    view.Controls().SetRoot(std::move(root));
    const size_t keyedStart = view.Controls().DebugGetBrushCacheSize();
    Hr(view.Prepare(kWidth, kHeight), "W5.4 noted-colors first frame");
    const size_t keyedFirst = view.Controls().DebugGetBrushCacheSize();
    const uint64_t created  = view.Controls().DebugGetSolidBrushCreateCount();
    control->progress       = 0.625f;
    view.MarkDirty();
    Hr(view.Prepare(kWidth, kHeight), "W5.4 noted-colors second frame");
    const bool held =
        keyedFirst - keyedStart == 3u && view.Controls().DebugGetBrushCacheSize() == keyedFirst && view.Controls().DebugGetSolidBrushCreateCount() == created;
    std::cout << "  noted colors: keyed +" << keyedFirst - keyedStart << " on the first frame (expected 3: the constant and both ends), +"
              << view.Controls().DebugGetBrushCacheSize() - keyedFirst << " and " << view.Controls().DebugGetSolidBrushCreateCount() - created
              << " brushes created on the second\n";
    return held;
}

// The Slider's case of the rule above: while its value moves (its thumb and chrome colors at rest), a constant color it draws
// for the first time in flight (the tick marks' border color, added in flight) is keyed, not served by a transition brush.
inline bool TestSliderConstantColorsStayKeyedInFlight(GraphicsFixture& gpu)
{
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 Slider keyed graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 Slider keyed attach");
    view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::Light, false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* slider = root->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(8.0f, 8.0f, 208.0f, 40.0f));
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(20.0);
    view.Controls().SetRoot(std::move(root));
    uint64_t clockMs = PerformanceFixtures::kClockOriginMs;
    const auto frame = [&]
    {
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(kWidth, kHeight), "W5.4 Slider keyed frame");
        clockMs += 16u;
    };
    for (size_t step = 0u; step < 4u; ++step)
        frame();
    static_cast<void>(slider->RequestValue(view.Controls(), 80.0));
    frame();
    frame();
    const size_t keyedBefore = view.Controls().DebugGetBrushCacheSize();
    slider->SetTickMarks({0.0, 50.0, 100.0});
    frame();
    const size_t keyedAfter = view.Controls().DebugGetBrushCacheSize();
    const bool inFlight     = slider->DebugGetDisplayedValue() != 80.0;
    std::cout << "  Slider in flight (" << (inFlight ? "yes" : "no") << "): keyed +" << keyedAfter - keyedBefore
              << " for the tick marks' color first drawn in flight (expected 1)\n";
    return inFlight && keyedAfter == keyedBefore + 1u;
}

// ---- Fields composed at paint (W5.4 review M1)------------------------------------------------------------------------------

// Focus on the scene's control, shown as keyboard focus (a key sets the view's keyboard modality), so the ring and tint paint.
void FocusWithKeyboard(Scene& scene)
{
    Focus(scene, true);
    static_cast<void>(View(scene).DispatchKey(VK_SHIFT, true));
    static_cast<void>(View(scene).DispatchKey(VK_SHIFT, false));
}

// The view's picture, one view pixel per target pixel from the target's origin (the probe installed on this thread, if any,
// freezes what it paints). `background`, when given, is the color the target is cleared to (the fixture's own dark color
// otherwise): the pictures written to disk are drawn on the theme's window background, so a Light theme's text can be read.
std::vector<uint8_t> Capture(Scene& scene, GraphicsFixture& gpu, const D2D1_COLOR_F* background = nullptr)
{
    View(scene).MarkDirty();
    Hr(View(scene).Prepare(kWidth, kHeight), "W5.4 catalog capture prepare");
    gpu.Bind();
    if (background)
    {
        const float color[4] = {background->r, background->g, background->b, 1.0f};
        gpu.context->ClearRenderTargetView(gpu.rtv.get(), color);
    }
    Hr(View(scene).Composite(gpu.context.get(), D3D11_VIEWPORT{0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight), 0.0f, 1.0f}),
       "W5.4 catalog composite");
    std::vector<uint8_t> pixels;
    Hr(gpu.Read(pixels), "W5.4 catalog read");
    return pixels;
}

// The pixels of `rect` (inclusive left and top, exclusive right and bottom) equal to the pixel at (x, y) of `reference`.
size_t CountPixelsLike(
    const std::vector<uint8_t>& pixels, const std::vector<uint8_t>& reference, const GraphicsFixture& gpu, uint32_t x, uint32_t y, const D2D_RECT_U& rect)
{
    const size_t at = (size_t(y) * gpu.width + x) * 4u;
    size_t found    = 0u;
    for (uint32_t row = rect.top; row < rect.bottom; ++row)
        for (uint32_t column = rect.left; column < rect.right; ++column)
        {
            const size_t index = (size_t(row) * gpu.width + column) * 4u;
            found += std::equal(pixels.begin() + static_cast<std::ptrdiff_t>(index),
                                pixels.begin() + static_cast<std::ptrdiff_t>(index + 4u),
                                reference.begin() + static_cast<std::ptrdiff_t>(at))
                         ? 1u
                         : 0u;
        }
    return found;
}

// M1: a field's target is the final visual quantity (the Checkbox's indicator fill, its mark, its dash), and Paint never
// combines two fields' progress. A toggle of an indeterminate box leaves the fill at rest and moves the dash and the mark;
// clearing "checked and indeterminate" draws no mark on the way.
inline bool TestCheckboxFieldsComposeAtPaint(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  checkbox fields: " << what << '\n';
            held = false;
        }
    };
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const auto halfWay                        = [&](Scene& scene, void (*change)(Scene&))
    {
        probe.Clear();
        change(scene);
        scene.clockMs += 16u;
        Frame(scene, "W5.4 M1 frame in flight");
        probe.frozenProgress = 0.5f;
        auto pixels          = Capture(scene, gpu);
        probe.frozenProgress = -1.0f;
        return pixels;
    };
    const auto space = [](Scene& scene) { static_cast<void>(View(scene).DispatchKey(VK_SPACE, true)); };

    // An indeterminate, unchecked, keyboard-focused box toggled with Space: checked, the fill unchanged.
    {
        Scene scene;
        Build(scene,
              Row{"Checkbox indeterminate toggled",
                  MotionToken::SpringControl,
                  Make<DxUi::Checkbox>,
                  [](Scene& s)
        {
            As<DxUi::Checkbox>(s).SetIndeterminate(true);
            FocusWithKeyboard(s);
        },
                  nullptr},
              gpu);
        const auto half     = halfWay(scene, space);
        const size_t starts = probe.CountFor(*scene.control);
        Settle(scene, 1'000u);
        const auto rest = Capture(scene, gpu);
        // The indicator (16 DIP at the content's leading edge, centred): pixels like its fill at rest, away from the mark.
        constexpr D2D_RECT_U indicator{17u, 20u, 33u, 36u};
        const size_t restFill = CountPixelsLike(rest, rest, gpu, 20u, 23u, indicator);
        const size_t halfFill = CountPixelsLike(half, rest, gpu, 20u, 23u, indicator);
        std::cout << "  checkbox fields: indeterminate toggled, " << starts << " starts, indicator fill pixels " << halfFill << " at frozen 0.5 of " << restFill
                  << " at rest\n";
        require(As<DxUi::Checkbox>(scene).IsChecked() && ! As<DxUi::Checkbox>(scene).IsIndeterminate(), "Space checks the box and clears indeterminate");
        require(starts == 2u, "two starts: the dash and the mark, not the fill");
        require(restFill > 0u && 2u * halfFill >= restFill, "the indicator keeps the selection fill at frozen 0.5 (no dip)");
    }

    // Checked and indeterminate, cleared with Space, against an unchecked indeterminate box whose indeterminate is cleared.
    {
        Scene both;
        Build(both,
              Row{"Checkbox checked and indeterminate cleared",
                  MotionToken::SpringControl,
                  Make<DxUi::Checkbox>,
                  [](Scene& s)
        {
            As<DxUi::Checkbox>(s).SetChecked(true);
            As<DxUi::Checkbox>(s).SetIndeterminate(true);
            FocusWithKeyboard(s);
        },
                  nullptr},
              gpu);
        const auto bothHalf = halfWay(both, space);
        Scene dash;
        Build(dash,
              Row{"Checkbox indeterminate cleared",
                  MotionToken::SpringControl,
                  Make<DxUi::Checkbox>,
                  [](Scene& s)
        {
            As<DxUi::Checkbox>(s).SetIndeterminate(true);
            FocusWithKeyboard(s);
        },
                  nullptr},
              gpu);
        const auto dashHalf = halfWay(dash, [](Scene& s) { As<DxUi::Checkbox>(s).SetIndeterminate(false); });
        require(! As<DxUi::Checkbox>(both).IsChecked() && ! As<DxUi::Checkbox>(both).IsIndeterminate(), "Space clears checked and indeterminate");
        require(bothHalf == dashHalf, "no ghost mark: clearing checked and indeterminate at frozen 0.5 draws what clearing indeterminate draws");
    }
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// ---- A state set before the first paint (W5.4 review L3) --------------------------------------------------------------------

// A state the application sets before the control has painted on its host lands at once (a landing, no start, no tick), so
// values bound before the first frame do not slide; after the first paint the same change moves; on another host it lands
// again until the control has painted there.
inline bool TestStateBeforeFirstPaintLands(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  first paint: " << what << '\n';
            held = false;
        }
    };
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 first-paint graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 first-paint attach");
    // Both hosts must allow motion after painting, even on a desktop with animations disabled.
    const auto theme = MakeCatalogTheme(CatalogTheme::Light, false);
    view.Controls().SetTheme(theme);
    auto root          = std::make_unique<DxUi::Panel>();
    DxUi::Panel* panel = root.get();
    auto* toggle       = root->AddChild<DxUi::Toggle>(L"Bound");
    auto* checkbox     = root->AddChild<DxUi::Checkbox>(L"Bound");
    toggle->SetBounds(D2D1::RectF(10.0f, 4.0f, 170.0f, 28.0f));
    checkbox->SetBounds(D2D1::RectF(10.0f, 32.0f, 170.0f, 56.0f));
    view.Controls().SetRoot(std::move(root));
    uint64_t clockMs = PerformanceFixtures::kClockOriginMs;
    static_cast<void>(view.AdvanceAnimation(clockMs));
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    toggle->SetChecked(true);
    checkbox->SetChecked(true);
    require(probe.CountFor(*toggle) == 0u && probe.CountFor(*toggle, true) == 1u, "a Toggle checked before its first paint lands (no start, one landing)");
    require(probe.CountFor(*checkbox) == 0u && probe.CountFor(*checkbox, true) == 2u, "a Checkbox checked before its first paint lands (fill and mark)");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    Hr(view.Prepare(kWidth, kHeight), "W5.4 first paint");
    for (size_t step = 0u; step < 4u; ++step)
    {
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(kWidth, kHeight), "W5.4 first-paint frame");
    }
    require(DxUi::Detail::Work().frame.tickCalls == ticks, "nothing ticks for a state that landed before the first paint");

    probe.Clear();
    toggle->SetChecked(false);
    require(probe.CountFor(*toggle) == 1u, "after the first paint the same change moves (one start)");

    // On another host the control has not painted yet: a change lands again.
    DxUi::EmbeddedHost other;
    std::shared_ptr<DxUi::GraphicsDevice> otherGraphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), otherGraphics), "W5.4 first-paint other graphics");
    Hr(other.Attach(std::move(otherGraphics), StoppedTestClock()), "W5.4 first-paint other attach");
    other.Controls().SetTheme(theme);
    std::unique_ptr<DxUi::Control> taken = panel->TakeChild(0u);
    require(taken.get() == toggle, "the toggle leaves its host");
    other.Controls().SetRoot(std::move(taken));
    static_cast<void>(other.AdvanceAnimation(clockMs));
    probe.Clear();
    toggle->SetChecked(true);
    require(probe.CountFor(*toggle) == 0u && probe.CountFor(*toggle, true) == 1u, "on a new host, a change before its first paint there lands");
    Hr(other.Prepare(kWidth, kHeight), "W5.4 first paint on the other host");
    probe.Clear();
    toggle->SetChecked(false);
    require(probe.CountFor(*toggle) == 1u, "after its first paint on the new host the change moves");
    std::cout << "  first paint: a state set before it lands, after it moves, on both hosts\n";
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// L3 for the controls that keep their own motion block (Slider, ProgressBar, ThroughputGraph, PageIndicator, TabControl): a
// state set before the control's first paint on its host lands (no start, one landing, nothing ticks), and the same change after
// the first paint moves (one start).
inline bool TestOwnBlockStateBeforeFirstPaintLands(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* control, const char* what)
    {
        if (! condition)
        {
            std::cout << "  first paint (" << control << "): " << what << '\n';
            held = false;
        }
    };
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 own-block first-paint graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 own-block first-paint attach");
    view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::Light, false));
    auto root       = std::make_unique<DxUi::Panel>();
    auto* slider    = root->AddChild<DxUi::Slider>();
    auto* bar       = root->AddChild<DxUi::ProgressBar>();
    auto* graph     = root->AddChild<DxUi::ThroughputGraph>();
    auto* indicator = root->AddChild<DxUi::PageIndicator>();
    auto* tabs      = root->AddChild<DxUi::TabControl>();
    slider->SetBounds(D2D1::RectF(4.0f, 2.0f, 96.0f, 14.0f));
    bar->SetBounds(D2D1::RectF(100.0f, 2.0f, 196.0f, 14.0f));
    graph->SetBounds(D2D1::RectF(4.0f, 16.0f, 96.0f, 36.0f));
    indicator->SetBounds(D2D1::RectF(100.0f, 16.0f, 196.0f, 30.0f));
    tabs->SetBounds(D2D1::RectF(4.0f, 38.0f, 196.0f, 58.0f));
    indicator->SetPageCount(5u);
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
    view.Controls().SetRoot(std::move(root));
    uint64_t clockMs = PerformanceFixtures::kClockOriginMs;
    static_cast<void>(view.AdvanceAnimation(clockMs));
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    static const std::array<DxUi::ThroughputGraphSample, 2u> high{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 80.0}};
    static const std::array<DxUi::ThroughputGraphSample, 2u> low{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 20.0}};
    const auto change = [&](bool on)
    {
        static_cast<void>(slider->RequestValue(view.Controls(), on ? 80.0 : 20.0)); // a UI Automation edit: it moves after the first paint
        bar->SetValue(on ? 80.0 : 20.0);
        graph->SetSamples(on ? high : low);
        indicator->SetSelectedIndex(on ? 3u : 1u);
        tabs->SetSelectedIndex(on ? 1u : 0u);
    };
    const std::array<std::pair<const DxUi::Control*, const char*>, 5u> controls{
        std::pair<const DxUi::Control*, const char*>{slider, "Slider"},
        std::pair<const DxUi::Control*, const char*>{bar, "ProgressBar"},
        std::pair<const DxUi::Control*, const char*>{graph, "ThroughputGraph"},
        std::pair<const DxUi::Control*, const char*>{indicator, "PageIndicator"},
        std::pair<const DxUi::Control*, const char*>{tabs, "TabControl"},
    };

    change(true);
    for (const auto& [control, name] : controls)
        require(probe.CountFor(*control) == 0u && probe.CountFor(*control, true) == 1u, name, "a change before the first paint lands (no start, one landing)");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    Hr(view.Prepare(kWidth, kHeight), "W5.4 own-block first paint");
    for (size_t step = 0u; step < 4u; ++step)
    {
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(kWidth, kHeight), "W5.4 own-block first-paint frame");
    }
    require(DxUi::Detail::Work().frame.tickCalls == ticks, "all", "nothing ticks for states that landed before the first paint");

    probe.Clear();
    change(false);
    for (const auto& [control, name] : controls)
        require(probe.CountFor(*control) == 1u, name, "after the first paint the same change moves (one start)");
    std::cout << "  first paint: Slider, ProgressBar, ThroughputGraph, PageIndicator and TabControl land a state set before it\n";
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// ---- Focus in High Contrast (W5.4 review M6) --------------------------------------------------------------------------------

// In High Contrast the focus ring and tint do not fade: drawn opaque on the frame focus shows, removed on the frame it leaves,
// also when High Contrast arrives while a fade is in flight.
inline bool TestHighContrastFocusDoesNotFade(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  high-contrast focus: " << what << '\n';
            held = false;
        }
    };
    const auto nextFrame = [](Scene& scene)
    {
        scene.clockMs += 16u;
        Frame(scene, "W5.4 M6 frame");
    };
    Scene scene;
    Build(scene,
          Row{"Button focus in High Contrast", MotionToken::SpringMicro, Make<DxUi::Button>, KeyboardModality, nullptr, 0u, CatalogTheme::HighContrast},
          gpu);
    const auto unfocused = Capture(scene, gpu);
    Focus(scene, true);
    nextFrame(scene);
    const auto shownAtOnce = Capture(scene, gpu);
    Settle(scene, 1'000u);
    const auto shown = Capture(scene, gpu);
    Focus(scene, false);
    nextFrame(scene);
    const auto goneAtOnce = Capture(scene, gpu);
    require(shown != unfocused, "focus shows its chrome in High Contrast");
    require(shownAtOnce == shown, "the ring and tint are opaque on the frame focus shows");
    require(goneAtOnce == unfocused, "the ring and tint are gone on the frame focus leaves");

    // High Contrast arriving while a fade is in flight: the next frame draws focus at its target.
    Scene light;
    Build(light, Row{"Button focus, then High Contrast", MotionToken::SpringMicro, Make<DxUi::Button>, KeyboardModality, nullptr}, gpu);
    Focus(light, true);
    nextFrame(light);
    light.theme = CatalogTheme::HighContrast;
    SetReducedMotion(light, false);
    nextFrame(light);
    require(Capture(light, gpu) == shown, "High Contrast arriving mid-fade draws focus opaque at once");
    std::cout << "  high-contrast focus: shown and removed at once\n";
    return held;
}

// ---- One colour space per motion (W5.4 review L4) ---------------------------------------------------------------------------

// A colour pair whose drawn ends move with another field's progress keeps one space through its motion. The second field is
// half way; the first moves from 0 toward 1, and the pair's "after" end is the blend of a dark grey (near black: premultiplied
// sRGB) and a saturated blue (far from black: OKLab) by the first progress, so the drawn pair crosses the perceptual threshold
// while it moves. Each frame must be the mix in the space of the pair's ends at rest (the first field at its target).
inline bool TestColorSpaceKeptThroughAMotion()
{
    using namespace DxUi::Detail;
    constexpr D2D1_COLOR_F black{0.5f, 0.5f, 0.5f, 1.0f}; // the "before" end: a mid grey
    constexpr D2D1_COLOR_F grey{0.52f, 0.5f, 0.5f, 1.0f}; // near it
    constexpr D2D1_COLOR_F blue{0.0f, 0.0f, 1.0f, 1.0f};
    const auto resolve = [&](bool firstEnd, bool secondEnd) { return secondEnd ? (firstEnd ? blue : grey) : black; };
    // The pair as the family's Paint mixes it: ends resolved with the other field's progress, spaces from its ends at rest.
    const auto mix = [](const D2D1_COLOR_F& from, const D2D1_COLOR_F& to, float t, const D2D1_COLOR_F& restFrom, const D2D1_COLOR_F& restTo)
    { return MixMotionColor(from, to, t, restFrom, restTo); };
    const MotionColorSpace restSpace = ChooseMotionColorSpace(ToMotionRgba(black), ToMotionRgba(blue));
    size_t flips                     = 0u;
    size_t wrong                     = 0u;
    MotionColorSpace previous        = ChooseMotionColorSpace(ToMotionRgba(black), ToMotionRgba(grey));
    for (size_t step = 1u; step < 40u; ++step)
    {
        const float first               = static_cast<float>(step) / 40.0f;
        const D2D1_COLOR_F drawn        = ResolveMixed(resolve, resolve, mix, first, 1.0f, 0.5f);
        const D2D1_COLOR_F after        = MixMotionColor(grey, blue, first);
        const MotionColorSpace perFrame = ChooseMotionColorSpace(ToMotionRgba(black), ToMotionRgba(after));
        flips += perFrame != previous ? 1u : 0u;
        previous                    = perFrame;
        const D2D1_COLOR_F expected = ToBrushColor(InterpolateMotionColor(ToMotionRgba(black), ToMotionRgba(after), 0.5f, restSpace));
        wrong += std::fabs(drawn.r - expected.r) > 1e-6f || std::fabs(drawn.g - expected.g) > 1e-6f || std::fabs(drawn.b - expected.b) > 1e-6f ? 1u : 0u;
    }
    std::cout << "  colour space: the drawn pair crosses the threshold " << flips << " time(s); " << wrong << " of 39 frames off the space at rest"
              << " (midpoint differences: near " << MotionColorMidpointDifference(ToMotionRgba(black), ToMotionRgba(grey)) << ", far "
              << MotionColorMidpointDifference(ToMotionRgba(black), ToMotionRgba(blue)) << ")\n";
    return flips >= 1u && wrong == 0u;
}

// ---- The probe for every field kind (W5.4 review M5) -------------------------------------------------------------------------

// A control with an animated color, an animated vector and a raw MotionValue (the plan allows one), moved as a control moves
// its fields.
class ProbeFieldsControl final : public DxUi::Control
{
public:
    ProbeFieldsControl()                                     = default;
    ProbeFieldsControl(const ProbeFieldsControl&)            = delete;
    ProbeFieldsControl& operator=(const ProbeFieldsControl&) = delete;
    ProbeFieldsControl(ProbeFieldsControl&&)                 = delete;
    ProbeFieldsControl& operator=(ProbeFieldsControl&&)      = delete;
    ~ProbeFieldsControl() override                           = default;

    void Paint(DxUi::ControlHost&) const override
    {
    }

    DxUi::Detail::AnimatedColor color{D2D1_COLOR_F{0.2f, 0.4f, 0.6f, 1.0f}, MotionToken::SpringControl};
    DxUi::Detail::AnimatedVector<2> vector{{0.0f, 10.0f}, MotionToken::SpringControl};
    DxUi::Detail::MotionValue value{0.0f, MotionToken::SpringControl};
};

// M5: a probe freezes and records an animated color, an animated vector and a raw MotionValue as it does an animated scalar,
// and MoveAnimated moves each.
inline bool TestProbeCoversEveryFieldKind(GraphicsFixture& gpu)
{
    using namespace DxUi::Detail;
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  probe field kinds: " << what << '\n';
            held = false;
        }
    };
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 M5 graphics");
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.4 M5 attach");
    view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::Light, false));
    auto root     = std::make_unique<DxUi::Panel>();
    auto* control = root->AddChild<ProbeFieldsControl>();
    control->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 20.0f));
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(kWidth, kHeight), "W5.4 M5 first paint");
    DxUi::ControlHost& host = view.Controls();
    const uint64_t nowUs    = AnimationClockUs(host.GetAnimationTickMs());

    MotionProbe probe;
    MotionProbe* const previous = InstallMotionProbe(&probe);
    constexpr D2D1_COLOR_F colorFrom{0.2f, 0.4f, 0.6f, 1.0f};
    constexpr D2D1_COLOR_F colorTo{0.9f, 0.1f, 0.3f, 1.0f};
    require(MoveAnimated(*control, control->color, colorTo, MotionToken::SpringControl, false), "MoveAnimated moves an animated color");
    require(MoveAnimated(*control, control->vector, AnimatedVector<2>::Values{1.0f, 20.0f}, MotionToken::SpringControl, false),
            "MoveAnimated moves an animated vector");
    require(MoveAnimated(*control, control->value, 1.0f, MotionToken::SpringControl, false), "MoveAnimated moves a raw MotionValue");
    require(probe.CountFor(*control) == 3u, "three starts recorded");
    const bool kinds = probe.count == 3u && probe.starts[0].kind == MotionFieldKind::Color && probe.starts[1].kind == MotionFieldKind::Vector &&
                       probe.starts[2].kind == MotionFieldKind::Value && probe.starts[2].field == &control->value;
    require(kinds, "the records name each field's kind (color, vector, value)");

    probe.frozenProgress                   = 0.5f;
    const D2D1_COLOR_F color               = control->color.Value(host);
    const AnimatedVector<2>::Values vector = control->vector.Value(host);
    const float value                      = SampleMotionForPaint(control->value, nowUs).value;
    probe.frozenProgress                   = -1.0f;

    // A landing MoveAnimated (a hidden or disabled control) records a landing of the field's kind.
    probe.Clear();
    require(MoveAnimated(*control, control->value, 0.0f, MotionToken::SpringControl, true) && control->value.IsAtRest(),
            "a landing MoveAnimated lands a raw MotionValue");
    require(MoveAnimated(*control, control->color, colorFrom, MotionToken::SpringControl, true) && control->color.IsAtRest(),
            "a landing MoveAnimated lands an animated color");
    require(probe.CountFor(*control, true) == 2u && probe.starts[0].kind == MotionFieldKind::Value && probe.starts[1].kind == MotionFieldKind::Color,
            "two landings recorded with their kinds");
    const D2D1_COLOR_F expected = ToBrushColor(InterpolateMotionColor(ToMotionRgba(colorFrom), ToMotionRgba(colorTo), 0.5f, control->color.Motion().Space()));
    require(std::fabs(color.r - expected.r) <= 1e-5f && std::fabs(color.g - expected.g) <= 1e-5f && std::fabs(color.b - expected.b) <= 1e-5f,
            "an animated color reads half way at frozen 0.5");
    require(std::fabs(vector[0] - 0.5f) <= 1e-5f && std::fabs(vector[1] - 15.0f) <= 1e-5f, "an animated vector reads half way at frozen 0.5");
    require(std::fabs(value - 0.5f) <= 1e-5f, "a raw MotionValue reads half way at frozen 0.5");
    std::cout << "  probe field kinds: frozen color " << color.r << "," << color.g << "," << color.b << " (half way " << expected.r << "," << expected.g << ","
              << expected.b << "), vector " << vector[0] << "," << vector[1] << ", value " << value << '\n';
    InstallMotionProbe(previous);
    return held;
}

// ---- Pictures frozen through a change (W5.4 review L2, M3) ------------------------------------------------------------------

// The change both ways of one row, drawn frozen: for each direction, the picture before the change, the three frozen pictures
// (0, 0.5 and 1 on the frame after it) and the settled picture. `picture` sees each frozen picture the moment it is composited
// (the target still holds it, so it may be saved); `change` sees the direction's five pictures. FrozenPicturesFollow checks
// them; CaptureControlMotion writes them to disk.
template <class Picture, class Change>
inline void RenderFrozenChanges(const Row& row, GraphicsFixture& gpu, Picture&& picture, Change&& change, const D2D1_COLOR_F* background = nullptr)
{
    Scene scene;
    Build(scene, row, gpu);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    for (const bool on : {true, false})
    {
        const auto before = Capture(scene, gpu, background);
        row.apply(scene, on);
        scene.clockMs += 16u;
        Frame(scene, "W5.4 frozen pictures frame");
        const auto frozenAt = [&](float progress, unsigned percent)
        {
            probe.frozenProgress = progress;
            auto pixels          = Capture(scene, gpu, background);
            probe.frozenProgress = -1.0f;
            picture(on, percent, pixels);
            return pixels;
        };
        const auto start = frozenAt(0.0f, 0u);
        const auto half  = frozenAt(0.5f, 50u);
        const auto end   = frozenAt(1.0f, 100u);
        Settle(scene, 1'000u);
        const auto after = Capture(scene, gpu, background);
        change(on, before, start, half, end, after);
    }
    DxUi::Detail::InstallMotionProbe(previous);
}

// A row's change both ways, its pictures frozen at 0, 0.5 and 1 (MotionProbe::frozenProgress) on the frame after it: 0 shows
// the state before the change, 1 the state after it (the picture once it has settled), and 0.5 differs from both, so every
// quantity the change moves is drawn from its field's progress, none from the state alone. Returns whether the row held.
inline bool FrozenPicturesFollow(const Row& row, GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, bool on, const char* what)
    {
        if (! condition)
        {
            std::cout << "  frozen pictures \"" << row.name << "\" (" << (on ? "on" : "off") << "): " << what << '\n';
            held = false;
        }
    };
    RenderFrozenChanges(row,
                        gpu,
                        [](bool, unsigned, const std::vector<uint8_t>&) {},
                        [&](bool on,
                            const std::vector<uint8_t>& before,
                            const std::vector<uint8_t>& start,
                            const std::vector<uint8_t>& half,
                            const std::vector<uint8_t>& end,
                            const std::vector<uint8_t>& after)
    {
        // The pixels where two pictures differ outside the row's frozenEndArea; a difference is printed with its bounds, so
        // a gap is found without a debugger.
        const auto differ = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
        {
            size_t count = 0u, inside = 0u;
            uint32_t left = gpu.width, top = gpu.height, right = 0u, bottom = 0u;
            for (uint32_t y = 0u; y < gpu.height && a.size() == b.size(); ++y)
                for (uint32_t x = 0u; x < gpu.width; ++x)
                {
                    const size_t at = (size_t(y) * gpu.width + x) * 4u;
                    if (std::equal(a.begin() + static_cast<std::ptrdiff_t>(at),
                                   a.begin() + static_cast<std::ptrdiff_t>(at + 4u),
                                   b.begin() + static_cast<std::ptrdiff_t>(at)))
                        continue;
                    if (x >= row.frozenEndArea.left && x < row.frozenEndArea.right && y >= row.frozenEndArea.top && y < row.frozenEndArea.bottom)
                    {
                        ++inside;
                        continue;
                    }
                    ++count;
                    left   = (std::min)(left, x);
                    top    = (std::min)(top, y);
                    right  = (std::max)(right, x + 1u);
                    bottom = (std::max)(bottom, y + 1u);
                }
            if (count > 0u)
                std::cout << "    frozen pictures \"" << row.name << "\" (" << (on ? "on" : "off") << "): " << count << " pixels differ inside [" << left << ','
                          << top << ")-(" << right << ',' << bottom << ")" << (inside > 0u ? " outside its frozen end area" : "") << '\n';
            if (inside > 0u)
                std::cout << "    frozen pictures \"" << row.name << "\" (" << (on ? "on" : "off") << "): " << inside
                          << " pixels differ inside its frozen end area\n";
            return count;
        };
        require(before != after, on, "the change shows");
        // In High Contrast a travel's colors are at their end from its first frame.
        if (row.theme != CatalogTheme::HighContrast || ! row.travelCarriesColors)
            require(differ(start, before) <= row.frozenEndSlack, on, "frozen 0 shows the state before the change");
        require(differ(end, after) <= row.frozenEndSlack, on, "frozen 1 shows the state after it");
        require(half != start && half != end, on, "frozen 0.5 differs from both ends");
    });
    return held;
}

// ---- The frozen pictures on disk (W5.4 gate: captures at frozen progress 0, 0.5 and 1 per row in three themes) ---------------

// SHA-256 of a picture's pixels, lower-case hex.
inline std::string PixelsSha256(const std::vector<uint8_t>& pixels)
{
    std::array<UCHAR, 32u> hash{};
    if (! BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,
                                    nullptr,
                                    0u,
                                    const_cast<PUCHAR>(pixels.data()),
                                    static_cast<ULONG>(pixels.size()),
                                    hash.data(),
                                    static_cast<ULONG>(hash.size()))))
        return {};
    constexpr char kDigits[] = "0123456789abcdef";
    std::string hex;
    for (const UCHAR value : hash)
    {
        hex.push_back(kDigits[value >> 4u]);
        hex.push_back(kDigits[value & 0x0Fu]);
    }
    return hex;
}

// A row's name as a file name: lower case, letters and digits kept, every run of other characters one '-'.
inline std::string FileSafeName(std::string_view name)
{
    std::string safe;
    for (const char c : name)
    {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            safe.push_back(c);
        else if (c >= 'A' && c <= 'Z')
            safe.push_back(static_cast<char>(c - 'A' + 'a'));
        else if (! safe.empty() && safe.back() != '-')
            safe.push_back('-');
    }
    while (! safe.empty() && safe.back() == '-')
        safe.pop_back();
    return safe;
}

// --capture-control-motion=<directory>: every catalog row in Light, Dark and High Contrast, both directions, its pictures
// frozen at 0, 0.5 and 1 written to <directory>/<theme>/<row>-<on|off>-<000|050|100>.png, and <directory>/tiles.tsv with one
// line per picture (relative path, width, height, SHA-256 of the pixels, moves). `moves` is yes when the three pictures of the
// change are not all equal (a row that lands by rule does not move). Returns whether every picture was written.
inline bool CaptureControlMotion(GraphicsFixture& gpu, const std::filesystem::path& directory)
{
    struct Tile
    {
        std::string path;
        std::string sha;
    };
    bool written = true;
    std::set<std::string> paths;
    std::string tiles = "path\twidth\theight\tsha256\tmoves\n";
    size_t pictures   = 0u;
    size_t rows       = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::Dark, CatalogTheme::HighContrast})
    {
        for (const Row& row : kRows)
        {
            Row themed = row;
            if (! RowInTheme(row, theme, themed) || themed.loops) // a loop has no picture after its change
                continue;
            // A row set to a theme of its own runs in it, once: its folder is that theme's.
            const char* const folder = themed.theme == CatalogTheme::Light ? "light" : themed.theme == CatalogTheme::Dark ? "dark" : "high-contrast";
            ++rows;
            const D2D1_COLOR_F background = MakeCatalogTheme(themed.theme, false).windowBackground;
            std::vector<Tile> group;
            RenderFrozenChanges(themed,
                                gpu,
                                [&](bool on, unsigned percent, const std::vector<uint8_t>& pixels)
            {
                char suffix[40];
                std::snprintf(suffix, sizeof suffix, "-%s-%03u.png", on ? "on" : "off", percent);
                const std::string relative = std::string(folder) + '/' + FileSafeName(themed.name) + suffix;
                if (! paths.insert(relative).second)
                {
                    std::cout << "capture: two pictures want the file " << relative << '\n';
                    written = false;
                }
                const HRESULT saved = gpu.Save(directory / relative);
                if (FAILED(saved))
                {
                    std::cout << "capture: cannot write " << relative << " (0x" << std::hex << static_cast<unsigned long>(saved) << std::dec << ")\n";
                    written = false;
                }
                group.push_back({relative, PixelsSha256(pixels)});
            },
                                [&](bool, const auto&, const auto&, const auto&, const auto&, const auto&)
            {
                // The change's three frozen pictures are the group's last three tiles.
                const size_t first = group.size() - 3u;
                const bool moves =
                    group[first].sha != group[first + 1u].sha || group[first + 1u].sha != group[first + 2u].sha || group[first].sha != group[first + 2u].sha;
                for (size_t index = first; index < group.size(); ++index)
                {
                    tiles += group[index].path + '\t' + std::to_string(gpu.width) + '\t' + std::to_string(gpu.height) + '\t' + group[index].sha + '\t' +
                             (moves ? "yes" : "no") + '\n';
                    ++pictures;
                }
            },
                                &background);
        }
    }
    std::filesystem::create_directories(directory);
    std::ofstream out(directory / "tiles.tsv", std::ios::binary);
    out << tiles;
    if (! out)
        written = false;
    std::cout << "control motion capture: " << rows << " row runs, " << pictures << " pictures in " << directory.string() << (written ? "" : " (failed)")
              << '\n';
    return written;
}

// ---- A retarget in flight (W5.4 review M3) ----------------------------------------------------------------------------------

// One row per token: the change, three frames, then its return while the field is still moving. The return makes exactly one
// more start, under the token, on the same field, from the value the field had (continuous: no jump), and lands on the
// value before the change.
constexpr std::array kRetargetRows{
    Row{"Button hover tint reversed in flight", MotionToken::SpringMicro, Make<DxUi::Button>, None, Hover},
    Row{"Button disclosure chevron reversed in flight",
        MotionToken::SpringControl,
        Make<DxUi::Button>,
        [](Scene& scene) { As<DxUi::Button>(scene).SetDisclosureExpanded(false); },
        [](Scene& scene, bool on) { As<DxUi::Button>(scene).SetDisclosureExpanded(on); }},
    Row{"PageIndicator selected dot reversed in flight",
        MotionToken::SpringSpatial,
        [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const indicator = parent.AddChild<DxUi::PageIndicator>();
    indicator->SetPageCount(5u);
    return indicator;
},
        None,
        [](Scene& scene, bool on) { As<DxUi::PageIndicator>(scene).SetSelectedIndex(on ? 3u : 0u); }},
    // A held key: its first press and its repeat in flight (both key downs) each move the value one large step on.
    Row{"Slider key repeat in flight",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
        [](Scene& scene)
{
    Focus(scene, true);
    KeyboardModality(scene);
},
        [](Scene& scene, bool) { static_cast<void>(scene.port->DispatchKey(VK_PRIOR, true)); }},
    Row{"ProgressBar value reversed in flight",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ProgressBar>(); },
        None,
        [](Scene& scene, bool on) { As<DxUi::ProgressBar>(scene).SetValue(on ? 80.0 : 20.0); }},
    Row{"ThroughputGraph newest value reversed in flight",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ThroughputGraph>(); },
        [](Scene& scene)
{
    static const std::array<DxUi::ThroughputGraphSample, 2u> low{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 20.0}};
    As<DxUi::ThroughputGraph>(scene).SetSamples(low);
},
        [](Scene& scene, bool on)
{
    static const std::array<DxUi::ThroughputGraphSample, 2u> high{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 80.0}};
    static const std::array<DxUi::ThroughputGraphSample, 2u> low{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 20.0}};
    As<DxUi::ThroughputGraph>(scene).SetSamples(on ? high : low);
}},
};

inline bool RunRetargetRow(const Row& row, GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  retarget \"" << row.name << "\": " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    Build(scene, row, gpu);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    row.apply(scene, true);
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*scene.control);
    require(started && started->scalar && probe.CountFor(*scene.control) == 1u, "the change makes one start on an animated scalar");
    if (! started || ! started->scalar)
    {
        DxUi::Detail::InstallMotionProbe(previous);
        return false;
    }
    const DxUi::Detail::AnimatedFloat* const field = started->scalar;
    const float from                               = field->Sample(started->nowUs).value;
    for (size_t step = 0u; step < 3u; ++step)
    {
        scene.clockMs += 16u;
        Frame(scene, "W5.4 retarget frame");
    }
    const uint64_t nowUs = DxUi::Detail::AnimationClockUs(View(scene).Controls().GetAnimationTickMs());
    require(! field->IsAtRest(), "the field still moves three frames in");
    const float before = field->Sample(nowUs).value;
    row.apply(scene, false);
    require(probe.CountFor(*scene.control) == 2u, "the return makes exactly one more start");
    const auto& second = probe.starts[1u];
    require(probe.count >= 2u && second.scalar == field && second.token == row.token, "on the same field, under the row's token");
    const float after = field->Sample(nowUs).value;
    require(std::fabs(after - before) <= 1e-5f, "the value is continuous across the retarget");
    require(std::fabs(before - from) > 1e-3f, "the field had moved from where it started");
    Settle(scene, 1'000u);
    require(probe.starts[0u].scalar == nullptr, "the field lands and the control releases its block");
    std::cout << "  " << row.name << ": " << from << " -> " << before << " at the return (after it " << after << ")\n";
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// L2: the Selector variant's press and focus, and the Hyperlink variant's underline, move with their fields.
inline bool TestButtonVariantsFollowTheirFields(GraphicsFixture& gpu)
{
    bool held = true;
    for (const Row& row : kVariantRows)
        held = FrozenPicturesFollow(row, gpu) && held;
    std::cout << "  button variants: " << kVariantRows.size() << " rows' pictures frozen at 0, 0.5 and 1" << (held ? "" : " (failed)") << '\n';
    return held;
}

// W5.13 round 3b-2, point 4: every catalog control at rest under the paint at device scale. Each row's control (one per
// distinct factory: rows that share a factory share the control), at the catalog's bounds in a Panel under a static
// translation of 4 DIP (whole device pixels at 125, 150 and 175%), in the Light catalog theme, settled, is drawn with the
// paint at device scale on and off: 0 differing pixels. A control that differs reads the context's DPI or builds device-size
// resources from it. Only the state at rest after the control is made (the rows' prepared states and changes are not driven).
inline bool TestEveryRowAtRestUnderTheDeviceScalePaint(GraphicsFixture& gpu)
{
    std::vector<DxUi::Control* (*)(DxUi::Panel&)> makes;
    std::vector<const char*> names;
    for (const Row& row : kRows)
        if (std::find(makes.begin(), makes.end(), row.make) == makes.end())
        {
            makes.push_back(row.make);
            names.push_back(row.name);
        }
    size_t differing = 0u;
    for (size_t index = 0u; index < makes.size(); ++index)
        for (const UINT dpi : {120u, 144u, 168u})
        {
            const auto capture = [&](bool deviceScale)
            {
                DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(deviceScale);
                const auto restore = wil::scope_exit([] { DxUi::Detail::SetTranslatedSubtreeAtDeviceScaleForTest(true); });
                EmbeddedParity::EmbeddedParityScene scene(gpu.device.get());
                scene.SetDpi(dpi);
                scene.Host().SetTheme(MakeCatalogTheme(CatalogTheme::Light, false));
                auto root   = std::make_unique<DxUi::Panel>();
                auto* moved = root->AddChild<DxUi::Panel>();
                moved->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 200.0f));
                makes[index](*moved)->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
                moved->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 4.0f));
                scene.slots[0] = root.get();
                scene.slots[1] = moved;
                scene.SetRoot(std::move(root));
                for (int frame = 0; frame < 70; ++frame)
                {
                    scene.Advance(16u);
                    static_cast<void>(scene.Capture(false));
                }
                return scene.Capture(false);
            };
            const IncrementalParity::ParityFrame now    = capture(true);
            const IncrementalParity::ParityFrame before = capture(false);
            size_t pixels                               = 0u;
            int largest                                 = 0;
            RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
            for (size_t at = 0u; at < now.bgra.size() && now.bgra.size() == before.bgra.size(); at += 4u)
            {
                int difference = 0;
                for (size_t channel = 0u; channel < 4u; ++channel)
                    difference = (std::max)(difference, std::abs(static_cast<int>(now.bgra[at + channel]) - static_cast<int>(before.bgra[at + channel])));
                if (difference == 0)
                    continue;
                ++pixels;
                largest      = (std::max)(largest, difference);
                const auto x = static_cast<LONG>((at / 4u) % now.widthPx);
                const auto y = static_cast<LONG>((at / 4u) / now.widthPx);
                box.left     = (std::min)(box.left, x);
                box.top      = (std::min)(box.top, y);
                box.right    = (std::max)(box.right, x + 1);
                box.bottom   = (std::max)(box.bottom, y + 1);
            }
            if (now.bgra.size() != before.bgra.size())
                pixels = SIZE_MAX;
            if (pixels != 0u)
            {
                ++differing;
                std::cout << "  W5.13 catalog at rest \"" << names[index] << "\" at " << dpi << " dpi: " << pixels
                          << " pixels differ with the paint at device scale on and off, largest channel difference " << largest << ", box (" << box.left << ", "
                          << box.top << ")-(" << box.right << ", " << box.bottom << ") px\n";
            }
        }
    std::cout << "W5.13 catalog at rest: " << makes.size() << " controls at 125, 150 and 175%, " << differing
              << " (control, scale) pairs differ with the paint at device scale on and off\n";
    return differing == 0u;
}

inline void TestControlMotionCatalog(GraphicsFixture& gpu)
{
    Check(TestEveryRowAtRestUnderTheDeviceScalePaint(gpu),
          "W5.13: every catalog control at rest under a static 4 DIP translation draws the same pixels with the paint at device scale on and off");
    const bool variants = TestButtonVariantsFollowTheirFields(gpu);
    Check(variants,
          "W5.4 L2, L-A6, L-A7: the Selector and Hyperlink variants draw their press, focus and underline from their fields, a caption "
          "button its hover wash, a toggled button its border");
    const bool fieldKinds = TestProbeCoversEveryFieldKind(gpu);
    Check(fieldKinds, "W5.4 M5: the probe freezes and records every field kind, and MoveAnimated moves each");
    Check(TestColorSpaceKeptThroughAMotion(), "W5.4 L4: a colour pair keeps one space through its motion");
    const bool highContrastFocus = TestHighContrastFocusDoesNotFade(gpu);
    Check(highContrastFocus, "W5.4 M6: in High Contrast the focus ring and tint do not fade");
    const bool firstPaint = TestStateBeforeFirstPaintLands(gpu);
    Check(firstPaint, "W5.4 L3: a state set before a control's first paint on its host lands at once");
    const bool ownBlockFirstPaint = TestOwnBlockStateBeforeFirstPaintLands(gpu);
    Check(ownBlockFirstPaint, "W5.4 L3: the controls with their own motion block land a state set before their first paint");
    const bool checkboxFields = TestCheckboxFieldsComposeAtPaint(gpu);
    Check(checkboxFields, "W5.4 M1: a Checkbox's fields compose at paint without max or a product");
    const bool notedColors = TestNotInBetweenColorsStayKeyed(gpu);
    const bool manyHeld    = TestTransitionBrushesUnderManyControls(gpu);
    Check(notedColors, "W5.4 H1: a color that is not in between comes from the keyed cache, also in a scope that never closes");
    Check(TestSliderConstantColorsStayKeyedInFlight(gpu), "W5.4 H1: a Slider's constant color first drawn in flight is keyed");
    Check(manyHeld, "W5.4 H1: fifty family controls moving in one frame allocate nothing after the first frame and grow no keyed brush");
    size_t retargetFailed = 0u;
    for (const Row& row : kRetargetRows)
        retargetFailed += RunRetargetRow(row, gpu) ? 0u : 1u;
    Check(retargetFailed == 0u, "W5.4 M3: a change reversed in flight makes one more start from a continuous value, for each token");

    // Every row in Light, Dark and High Contrast (W5.4 review M3). In High Contrast focus lands at once by rule (M6). A row
    // written for one theme runs in that theme only.
    size_t failed = 0u;
    size_t frozen = 0u;
    size_t runs   = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::Dark, CatalogTheme::HighContrast})
    {
        g_reduceTally = {};
        for (const Row& row : kRows)
        {
            Row themed = row;
            if (! RowInTheme(row, theme, themed))
                continue;
            const char* const themeName = themed.theme == CatalogTheme::Light ? "Light" : themed.theme == CatalogTheme::Dark ? "Dark" : "High Contrast";
            std::cout << " [" << themeName << "]\n";
            ++runs;
            failed += RunRow(themed, gpu) ? 0u : 1u;
            // The paint reads each field: its pictures frozen at 0, 0.5 and 1 differ (a row that lands by rule does not move). A
            // loop never lands (it has no picture after the change to compare with): its phase is checked against the clock.
            if (themed.starts > 0u && ! themed.loops)
                frozen += FrozenPicturesFollow(themed, gpu) ? 0u : 1u;
        }
        std::cout << "W5.14 catalog under Reduce, theme " << static_cast<int>(theme) << ": " << g_reduceTally.fades << " rows fade, " << g_reduceTally.lands
                  << " land, " << g_reduceTally.rests << " loops rest, " << g_reduceTally.landByRule << " land by rule\n";
    }
    std::cout << "W5.4 control motion catalog: " << kRows.size() << " rows in three themes (" << runs << " runs), " << failed
              << " failed, frozen pictures failed in " << frozen << '\n';
    Check(failed == 0u,
          "W5.4: every catalog row makes one start, follows its token at every rate, allocates nothing, rests "
          "untouched, lands at once under reduced motion and, under its Reduce form, keeps its fades alone");
    Check(frozen == 0u, "W5.4 M3: every moving row's pictures frozen at 0, 0.5 and 1 follow its fields");
    std::cout << "PASS the control motion catalog\n";
}

// W5.4: the ProgressBar's indeterminate sweep (curve.loop) never lands, so it has its own check. At each FX11 rate the sweep
// started from a determinate bar makes one start under curve.loop; at every frame its phase is the clock's alone (the time
// since its start over the loop's 2 s, whole loops dropped), so it is the same at 30, 60, 144 and 240 Hz; its frames allocate
// nothing. Made determinate, hidden, disabled or put under reduced motion, it stops: after the frame that sees the change the
// view asks for no frame and the bar is ticked no more.
inline void TestProgressBarSweepLoop(GraphicsFixture& gpu)
{
    namespace Fx11             = PerformanceFixtures::Fx11;
    constexpr uint64_t kLoopUs = 2'000'000u;
    constexpr Row kSweep       = {"ProgressBar indeterminate sweep", MotionToken::CurveLoop, [](DxUi::Panel& parent) -> DxUi::Control* {
        return parent.AddChild<DxUi::ProgressBar>();
    }, None, [](Scene& scene, bool on) { As<DxUi::ProgressBar>(scene).SetIndeterminate(on); }};
    Scene scene;
    Build(scene, kSweep, gpu);
    DxUi::ProgressBar& bar = As<DxUi::ProgressBar>(scene);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    const auto require                        = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  sweep: " << what << '\n';
            held = false;
        }
    };

    // Warm: one sweep and its stop (the block, the paint path).
    bar.SetIndeterminate(true);
    Settle(scene, 500u);
    bar.SetIndeterminate(false);
    Settle(scene, 100u);

    size_t allocated = 0u;
    for (const unsigned rate : Fx11::kRates)
    {
        probe.Clear();
        bar.SetIndeterminate(true);
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*scene.control);
        require(probe.CountFor(*scene.control) == 1u, "the sweep makes exactly one start");
        require(started && started->token == MotionToken::CurveLoop && started->scalar, "of an animated scalar under curve.loop");
        if (! started || ! started->scalar)
            break;
        const uint64_t startUs = started->nowUs;
        const uint64_t startMs = scene.clockMs;
        float worst            = 0.0f;
        size_t frames          = 0u;
        const bool wasCounting = countAllocations;
        // Frames of the rate over 2.5 s, past one whole loop (its wrap included).
        for (size_t step = 1u; Fx11::FrameTimeMs(rate, step) <= 2'500u; ++step)
        {
            scene.clockMs       = startMs + Fx11::FrameTimeMs(rate, step);
            countAllocations    = true;
            const size_t before = allocations;
            Frame(scene, "W5.4 sweep frame");
            allocated += allocations - before;
            countAllocations     = wasCounting;
            const uint64_t nowUs = DxUi::Detail::AnimationClockUs(View(scene).Controls().GetAnimationTickMs());
            const float expected = static_cast<float>((nowUs - startUs) % kLoopUs) / static_cast<float>(kLoopUs);
            const float value    = started->scalar ? started->scalar->Sample(nowUs).value : -1.0f;
            const float phase    = value - std::floor(value);
            worst                = (std::max)(worst, (std::min)(std::fabs(phase - expected), 1.0f - std::fabs(phase - expected)));
            ++frames;
        }
        require(started->scalar && ! started->scalar->IsAtRest(), "the sweep keeps running (it never lands)");
        require(frames >= 2u, "the sweep spans frames");
        require(worst <= 1e-4f, "every frame's phase is the clock's alone, whatever the rate");
        std::cout << "  ProgressBar indeterminate sweep @" << rate << " Hz: " << frames << " frames, |phase - clock| <= " << worst << '\n';
        bar.SetIndeterminate(false);
        Settle(scene, 100u);
    }
    require(allocated == 0u, "0 allocations over the sweep's frames");

    // Each stop: after the frame that sees it, nothing is requested and nothing ticks the bar.
    const auto stops = [&](const char* what, void (*stop)(Scene&), void (*resume)(Scene&))
    {
        bar.SetIndeterminate(true);
        Settle(scene, 100u);
        require(View(scene).GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None, "a running sweep asks for frames");
        stop(scene);
        scene.clockMs += 16u;
        Frame(scene, "W5.4 sweep stop frame");
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.4 sweep stopped frame");
        }
        const bool quiet =
            DxUi::Detail::Work().frame.tickCalls == ticks && View(scene).GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None;
        if (! quiet)
            std::cout << "  sweep stop \"" << what << "\" still ticks or asks for frames\n";
        held = held && quiet;
        resume(scene);
        bar.SetIndeterminate(false);
        Settle(scene, 100u);
    };
    stops("determinate", [](Scene& s) { As<DxUi::ProgressBar>(s).SetIndeterminate(false); }, [](Scene&) {});
    stops("hidden", [](Scene& s) { s.control->SetVisible(false); }, [](Scene& s) { s.control->SetVisible(true); });
    stops("disabled", [](Scene& s) { s.control->SetEnabled(false); }, [](Scene& s) { s.control->SetEnabled(true); });
    stops("reduced motion", [](Scene& s) { SetReducedMotion(s, true); }, [](Scene& s) { SetReducedMotion(s, false); });

    DxUi::Detail::InstallMotionProbe(previous);
    Check(held,
          "W5.4: the indeterminate sweep makes one curve.loop start, its phase is the clock's at every rate, it allocates nothing, "
          "and it stops when determinate, hidden, disabled or under reduced motion");
    std::cout << "PASS the indeterminate sweep loop\n";
}

// The view's last prepared picture, composited without repainting it (Capture repaints the whole view first).
std::vector<uint8_t> ReadPrepared(Scene& scene, GraphicsFixture& gpu)
{
    gpu.Bind();
    Hr(View(scene).Composite(gpu.context.get(), D3D11_VIEWPORT{0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight), 0.0f, 1.0f}),
       "W5.4 tooltip fade composite");
    std::vector<uint8_t> pixels;
    Hr(gpu.Read(pixels), "W5.4 tooltip fade read");
    return pixels;
}

// W5.9, the row "TabControl dropped tab's picture": spring.spatial, a movement, drawn only. A tab is dragged 20 DIP within its
// slot, held, and dropped there. The rows' own checks do not fit it: its change begins with a drag and leaves the strip as it was
// before the drag, and it lands as soon as it is drawn at its slot, before its spring's own end. The same clauses, in Light, Dark
// and High Contrast: the drop makes one start under spring.spatial; at every frame of FX11's four rates the field is where the
// token puts it, and the picture (PageTransitionAccess::TabLiftedPictureRect) at the slot plus the field, to a device pixel; once
// landed there is no picture, no block and no tick; frozen at 0 the frame is the held drag's, at 0.5 the picture is half way and
// drawn there, at 1 it is at the slot; under both forms of reduced motion the drop makes no start, leaves no picture and asks no
// tick, so the strip is at rest in its first frame and there is nothing to freeze.
inline void TestDroppedTabPictureTravel(GraphicsFixture& gpu)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    size_t failed  = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::Dark, CatalogTheme::HighContrast})
    {
        const char* const themeName = theme == CatalogTheme::Light ? "Light" : theme == CatalogTheme::Dark ? "Dark" : "High Contrast";
        Row row{"TabControl dropped tab's picture",
                MotionToken::SpringSpatial,
                [](DxUi::Panel& parent) -> DxUi::Control*
        {
            auto* const tabs = parent.AddChild<DxUi::TabControl>();
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
            return tabs;
        },
                None,
                [](Scene&, bool) {}};
        row.theme          = theme;
        const auto require = [&](bool condition, const char* what)
        {
            if (! condition)
            {
                std::cout << "  row \"" << row.name << "\" [" << themeName << "]: " << what << '\n';
                ++failed;
            }
        };
        Scene scene;
        Build(scene, row, gpu);
        auto& tabs              = As<DxUi::TabControl>(scene);
        DxUi::ControlHost& host = scene.port->Controls();
        const D2D1_RECT_F slot  = tabs.DebugGetTabRect(0u);
        const auto at           = [&slot](float moved) { return D2D1::Point2F((slot.left + slot.right) * 0.5f + moved, (slot.top + slot.bottom) * 0.5f); };
        const auto picture      = [&tabs] { return DxUi::PageTransitionAccess::TabLiftedPictureRect(tabs).left; };
        const auto held         = [&tabs] { return DxUi::PageTransitionAccess::TabLiftedPictureBytes(tabs) != 0u; };
        const auto drag         = [&]
        {
            static_cast<void>(tabs.OnMouseDown(host, at(0.0f), false, 0u));
            static_cast<void>(tabs.OnMouseMove(host, at(8.0f), 0u));
            static_cast<void>(tabs.OnMouseMove(host, at(20.0f), 0u));
            Settle(scene, 1'000u);
            require(held() && std::fabs(picture() - slot.left - 20.0f) <= 1.0f, "the drag holds a picture 20 DIP from the slot");
        };
        const auto drop = [&] { static_cast<void>(tabs.OnMouseUp(host, at(20.0f), false, 0u)); };
        // Ten frames; the ticks the control had in them.
        const auto restTicks = [&scene]
        {
            const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
            for (size_t step = 0u; step < 10u; ++step)
            {
                scene.clockMs += 16u;
                Frame(scene, "W5.9 dropped tab picture rest frame");
            }
            return DxUi::Detail::Work().frame.tickCalls - ticks;
        };

        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
        for (const unsigned rate : Fx11::kRates)
        {
            drag();
            probe.Clear();
            drop();
            const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(tabs);
            require(probe.CountFor(tabs) == 1u && started && started->token == row.token && started->scalar, "the drop makes one start under spring.spatial");
            if (! started || ! started->scalar)
                break;
            DxUi::Detail::MotionValue reference(started->scalar->Sample(started->nowUs).value, row.token);
            reference.Retarget(0.0f, started->nowUs, DxUi::MotionPolicy{false});
            const uint64_t startMs = scene.clockMs;
            float worst            = 0.0f;
            float apart            = 0.0f;
            size_t frames          = 0u;
            for (size_t step = 1u; started->scalar && step < 4u * Fx11::WindowSteps(rate); ++step)
            {
                scene.clockMs = startMs + Fx11::FrameTimeMs(rate, step);
                Frame(scene, "W5.9 dropped tab picture frame");
                ++frames;
                if (! started->scalar)
                    break; // landed
                const uint64_t nowUs = DxUi::Detail::AnimationClockUs(host.GetAnimationTickMs());
                const float value    = started->scalar->Sample(nowUs).value;
                worst                = (std::max)(worst, std::fabs(value - reference.SampleAt(nowUs).value));
                apart                = (std::max)(apart, std::fabs(picture() - slot.left - value));
            }
            const float left = reference.SampleAt(DxUi::Detail::AnimationClockUs(host.GetAnimationTickMs())).value;
            require(! held() && ! DxUi::PageTransitionAccess::TabMotionHeld(tabs), "landed, it holds no picture and no block");
            require(frames >= 2u && std::fabs(left) < 0.5f, "it spans frames and lands within half a device pixel of the slot");
            require(worst <= 1e-5f, "G14: every frame is where the token puts it, whatever the rate");
            require(apart <= 0.51f, "the picture is at the slot plus the field, to a device pixel");
            require(restTicks() == 0u, "0 ticks once it has landed");
            std::cout << "  " << row.name << " [" << themeName << "] @" << rate << " Hz: " << frames << " frames, |field - token| <= " << worst
                      << ", |picture - field| <= " << apart << " DIP, " << left << " DIP left at the landing\n";
        }

        drag();
        const float from                  = picture();
        const std::vector<uint8_t> before = Capture(scene, gpu);
        drop();
        scene.clockMs += 16u;
        Frame(scene, "W5.9 dropped tab picture frozen frame");
        std::array<float, 3u> places{};
        std::array<std::vector<uint8_t>, 3u> pictures;
        for (size_t index = 0u; index < places.size(); ++index)
        {
            probe.frozenProgress = 0.5f * static_cast<float>(index);
            places[index]        = picture();
            pictures[index]      = Capture(scene, gpu);
            probe.frozenProgress = -1.0f;
        }
        require(held(), "it is in flight while it is frozen");
        Settle(scene, 1'000u);
        const std::vector<uint8_t> after = Capture(scene, gpu);
        std::cout << "  " << row.name << " [" << themeName << "] frozen: from " << from << " at " << places[0] << ", " << places[1] << ", " << places[2]
                  << "; the slot " << slot.left << '\n';
        require(places[0] == from && pictures[0] == before, "frozen 0 is the held drag's frame");
        require(std::fabs(places[1] - (from + slot.left) * 0.5f) <= 0.51f, "frozen 0.5 is half way");
        require(pictures[1] != pictures[0] && pictures[1] != pictures[2] && pictures[1] != after, "and is drawn there");
        require(std::fabs(places[2] - slot.left) <= 0.51f, "frozen 1 is at the slot");

        for (const DxUi::MotionMode form : {DxUi::MotionMode::Reduce, DxUi::MotionMode::Remove})
        {
            SetReducedMotion(scene, true, form);
            Settle(scene, 1'000u);
            drag();
            probe.Clear();
            drop();
            require(probe.CountFor(tabs) == 0u && ! held(), "reduced motion: no start, and no picture is left to move or fade");
            require(restTicks() == 0u, "reduced motion: 0 ticks");
            require(Capture(scene, gpu) == after, "reduced motion: the strip is at rest");
        }
    }
    Check(failed == 0u,
          "W5.9: a dropped tab's picture travels to its slot under spring.spatial at every rate, in three themes, and lands at once under reduced motion");
    std::cout << "PASS the dropped tab's picture\n";
}

// W5.4, the tooltip's fade (curve.fade) on the embedded host. The host's own tooltip layer is not a control of the tree, so a
// catalog row cannot drive it: a row's checks address its control (Scene::control, made in the scene's panel) and the
// animated scalar in that control's motion block. The same clauses, for the show and the hide: one start under curve.fade; at
// every frame of FX11's 30, 60, 144 and 240 Hz the opacity is where the token puts it on the view's clock; the frames allocate
// nothing once warm; 0 fade ticks and no request once it has landed; a later frame repaints the tooltip's rectangle alone as a
// region (the view's pixels outside it unchanged); under reduced motion no start, one landing, no tick; a view hidden mid-fade
// lands it.
inline void TestTooltipFadeOnTheEmbeddedHost(GraphicsFixture& gpu)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    using DxUi::Detail::WorkCounterScope;
    constexpr Row kScene = {"Tooltip fade", MotionToken::CurveFade, [](DxUi::Panel& parent) -> DxUi::Control* {
        return parent.AddChild<DxUi::Button>(L"Under the tooltip");
    }, None, [](Scene&, bool) {}};
    Scene scene;
    Build(scene, kScene, gpu);
    scene.control->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
    Settle(scene, 100u);
    DxUi::ControlHost& host = scene.port->Controls();
    const D2D1_POINT_2F origin{20.0f, 4.0f};
    const std::wstring text = L"Fading help";
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    const auto require                        = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  tooltip fade: " << what << '\n';
            held = false;
        }
    };
    const auto fadeStarts = [&probe](bool landed) noexcept
    {
        size_t found = 0u;
        for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
            found += probe.starts[index].token == MotionToken::CurveFade && probe.starts[index].landed == landed ? 1u : 0u;
        return found;
    };
    const auto requestsNothing = [&]() { return View(scene).GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None; };

    // Warm: a show and a hide, each left to land (the block, the paint's layer and brushes).
    Check(host.SetTooltip(text, origin), "W5.4 tooltip fade: warm show");
    const D2D1_RECT_F boundsDip = host.DebugGetTooltipBoundsDip();
    Settle(scene, 300u);
    Check(host.ClearTooltip(), "W5.4 tooltip fade: warm hide");
    Settle(scene, 300u);
    // The tooltip's device pixels (96 DPI view): what a frame of the fade repaints.
    const D2D_RECT_U rectPx{static_cast<UINT32>(std::floor(boundsDip.left)),
                            static_cast<UINT32>(std::floor(boundsDip.top)),
                            static_cast<UINT32>(std::ceil(boundsDip.right)),
                            static_cast<UINT32>(std::ceil(boundsDip.bottom))};
    const uint64_t rectPixels = uint64_t(rectPx.right - rectPx.left) * (rectPx.bottom - rectPx.top);
    require(rectPixels > 0u && rectPixels < uint64_t(kWidth) * kHeight, "the tooltip covers part of the view");

    size_t allocated = 0u;
    for (const unsigned rate : Fx11::kRates)
        for (const bool show : {true, false})
        {
            probe.Clear();
            Check(show ? host.SetTooltip(text, origin) : host.ClearTooltip(), "W5.4 tooltip fade: the change");
            require(host.HasTooltip() == show, "the state changes at once");
            require(fadeStarts(false) == 1u && fadeStarts(true) == 0u, "the change makes exactly one start under curve.fade");
            const DxUi::Detail::MotionProbe::Start* start = nullptr;
            for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
                if (probe.starts[index].token == MotionToken::CurveFade && ! probe.starts[index].landed)
                    start = &probe.starts[index];
            require(start && start->kind == DxUi::Detail::MotionFieldKind::Value && start->field, "of the layer's opacity");
            if (! start || ! start->field)
                break;
            const auto* const field = static_cast<const DxUi::Detail::MotionValue*>(start->field);
            DxUi::Detail::MotionValue reference(field->SampleAt(start->nowUs).value, MotionToken::CurveFade);
            reference.Retarget(field->Target(), start->nowUs, DxUi::MotionPolicy{false});
            require(field->Target() == (show ? 1.0f : 0.0f), "toward the picture shown or gone");
            const auto moving = [&]() noexcept { return start->field != nullptr; }; // the probe forgets the block it released

            const uint64_t startMs = scene.clockMs;
            float worst            = 0.0f;
            size_t frames          = 0u;
            std::vector<uint8_t> before;
            for (size_t step = 1u; moving() && step < 4u * Fx11::WindowSteps(rate); ++step)
            {
                scene.clockMs = startMs + Fx11::FrameTimeMs(rate, step);
                // A later frame of the 60 Hz fades: its paint region, and the view's pixels outside it.
                const bool measured = rate == 60u && step == 3u;
                if (measured)
                    before = ReadPrepared(scene, gpu);
                const WorkCounterScope work;
                const bool wasCounting = countAllocations;
                countAllocations       = true;
                const size_t counted   = allocations;
                Frame(scene, "W5.4 tooltip fade frame");
                allocated += allocations - counted;
                countAllocations = wasCounting;
                if (measured && moving())
                {
                    const auto delta = work.Delta();
                    std::cout << "  tooltip fade " << (show ? "in" : "out") << " @60 Hz, frame 3: " << delta.frame.paintRegionRects << " region rectangles, "
                              << delta.frame.pixelsPainted << " pixels painted of " << uint64_t(kWidth) * kHeight << " (the tooltip's " << rectPixels
                              << "), whole frames " << delta.frame.paintRegionFull << '\n';
                    require(delta.frame.tooltipFadeTicks == 1u, "one fade tick per frame");
                    require(delta.frame.paintRegionFull == 0u && delta.frame.paintRegionRects >= 1u, "a frame of the fade repaints a region, not the view");
                    require(delta.frame.pixelsPainted == rectPixels, "the region is the tooltip's rectangle");
                    const std::vector<uint8_t> after = ReadPrepared(scene, gpu);
                    size_t outsideChanged = 0u, insideChanged = 0u;
                    for (uint32_t y = 0u; y < kHeight; ++y)
                        for (uint32_t x = 0u; x < kWidth; ++x)
                        {
                            const size_t at    = (size_t(y) * gpu.width + x) * 4u;
                            const bool changed = ! std::equal(before.begin() + static_cast<std::ptrdiff_t>(at),
                                                              before.begin() + static_cast<std::ptrdiff_t>(at + 4u),
                                                              after.begin() + static_cast<std::ptrdiff_t>(at));
                            const bool inside  = x >= rectPx.left && x < rectPx.right && y >= rectPx.top && y < rectPx.bottom;
                            (inside ? insideChanged : outsideChanged) += changed ? 1u : 0u;
                        }
                    std::cout << "  tooltip fade " << (show ? "in" : "out") << " @60 Hz, frame 3: " << insideChanged << " pixels changed inside, "
                              << outsideChanged << " outside\n";
                    require(outsideChanged == 0u, "the view's pixels outside the tooltip are unchanged");
                    require(insideChanged > 0u, "the tooltip's own pixels move with its opacity");
                }
                const uint64_t nowUs = DxUi::Detail::AnimationClockUs(host.GetAnimationTickMs());
                const float value    = moving() ? field->SampleAt(nowUs).value : reference.Target();
                worst                = (std::max)(worst, std::fabs(value - reference.SampleAt(nowUs).value));
                ++frames;
            }
            require(! moving(), "the fade lands and releases its block");
            require(frames >= 2u, "the fade spans frames");
            require(worst <= 1e-5f, "G14: every frame's opacity is where curve.fade puts it, whatever the rate");
            const uint64_t fadeTicks = DxUi::Detail::Work().frame.tooltipFadeTicks;
            const uint64_t ticks     = DxUi::Detail::Work().frame.tickCalls;
            for (size_t step = 0u; step < 10u; ++step)
            {
                scene.clockMs += 16u;
                Frame(scene, "W5.4 tooltip fade rest frame");
            }
            require(DxUi::Detail::Work().frame.tooltipFadeTicks == fadeTicks && DxUi::Detail::Work().frame.tickCalls == ticks && requestsNothing(),
                    "0 ticks and no request once the fade has landed");
            std::cout << "  tooltip fade " << (show ? "in" : "out") << " @" << rate << " Hz: " << frames << " frames, |opacity - token| <= " << worst << '\n';
        }
    require(allocated == 0u, "0 allocations over the fades' frames");

    // Reduced motion: the picture shows and goes at once, with no start and no tick.
    SetReducedMotion(scene, true);
    Settle(scene, 100u);
    for (const bool show : {true, false})
    {
        probe.Clear();
        const uint64_t fadeTicks = DxUi::Detail::Work().frame.tooltipFadeTicks;
        Check(show ? host.SetTooltip(text, origin) : host.ClearTooltip(), "W5.4 tooltip fade: reduced-motion change");
        require(fadeStarts(false) == 0u && fadeStarts(true) == 1u, "reduced motion: no start, one landing");
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.4 tooltip fade reduced frame");
        }
        require(DxUi::Detail::Work().frame.tooltipFadeTicks == fadeTicks && requestsNothing(), "reduced motion: 0 ticks");
    }
    SetReducedMotion(scene, false);
    Settle(scene, 100u);

    // A view hidden while the picture fades lands it: nothing is ticked for it, and nothing is asked for once it is shown.
    for (const bool show : {true, false})
    {
        Check(show ? host.SetTooltip(text, origin) : host.ClearTooltip(), "W5.4 tooltip fade: change before the hide");
        require(host.DebugGetFrameScheduleWakeForTest().kind == 1u, "the fade asks for every frame");
        View(scene).SetVisible(false);
        View(scene).SetVisible(true);
        require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "the hidden view landed the fade");
        const uint64_t fadeTicks = DxUi::Detail::Work().frame.tooltipFadeTicks;
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.4 tooltip fade shown-again frame");
        }
        require(DxUi::Detail::Work().frame.tooltipFadeTicks == fadeTicks, "no fade tick after the view hid");
    }

    DxUi::Detail::InstallMotionProbe(previous);
    Check(held,
          "W5.4: the tooltip's fade makes one curve.fade start per show and hide, follows its token at every rate, allocates nothing, "
          "repaints its rectangle alone, rests untouched, lands at once under reduced motion and when the view is hidden");
    std::cout << "PASS the tooltip fade on the embedded host\n";
}

// A tooltip that changes while its view presents nothing (hidden, or of no size) lands at the change, as on a window host
// that presents no frame: nothing is asked for or ticked for it, and the first frame that shows the view again draws the
// end state. The same in every motion mode and in High Contrast.
inline void TestTooltipFadeLandsOnAViewNotShown(GraphicsFixture& gpu)
{
    constexpr Row kScene = {"Tooltip change on a view not shown", MotionToken::CurveFade, [](DxUi::Panel& parent) -> DxUi::Control* {
        return parent.AddChild<DxUi::Button>(L"Under the tooltip");
    }, None, [](Scene&, bool) {}};
    Scene scene;
    Build(scene, kScene, gpu);
    scene.control->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
    DxUi::ControlHost& host = scene.port->Controls();
    const D2D1_POINT_2F origin{20.0f, 4.0f};
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;

    struct Mode
    {
        const char* name;
        CatalogTheme theme;
        bool reduced;
        DxUi::MotionMode form;
        bool noSize;
    };
    constexpr std::array kModes{Mode{"hidden", CatalogTheme::Light, false, DxUi::MotionMode::Remove, false},
                                Mode{"of no size", CatalogTheme::Light, false, DxUi::MotionMode::Remove, true},
                                Mode{"hidden, Reduce", CatalogTheme::Light, true, DxUi::MotionMode::Reduce, false},
                                Mode{"hidden, Remove", CatalogTheme::Light, true, DxUi::MotionMode::Remove, false},
                                Mode{"hidden, High Contrast", CatalogTheme::HighContrast, false, DxUi::MotionMode::Remove, false}};
    struct Change
    {
        const char* name;
        const wchar_t* text; // empty: the tooltip hides
    };
    constexpr std::array kChanges{Change{"show", L"Help"}, Change{"new text", L"Other help"}, Change{"hide", L""}};
    for (const Mode& mode : kModes)
    {
        scene.theme = mode.theme;
        SetReducedMotion(scene, mode.reduced, mode.form);
        Settle(scene, 300u);
        for (const Change& change : kChanges)
        {
            const auto require = [&](bool condition, const char* what)
            {
                if (! condition)
                {
                    std::cout << "  tooltip " << change.name << " on a view " << mode.name << ": " << what << '\n';
                    held = false;
                }
            };
            if (mode.noSize)
                Hr(View(scene).Prepare(0u, 0u), "W5.4 tooltip: the view loses its size");
            else
                View(scene).SetVisible(false);
            probe.Clear();
            const uint64_t fadeTicks = DxUi::Detail::Work().frame.tooltipFadeTicks;
            const uint64_t ticks     = DxUi::Detail::Work().frame.tickCalls;
            Check(*change.text ? host.SetTooltip(change.text, origin) : host.ClearTooltip(), "W5.4 tooltip: the change while not shown");
            require(host.HasTooltip() == (*change.text != L'\0'), "the state changes at once");
            size_t started = 0u;
            size_t landed  = 0u;
            for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
                if (probe.starts[index].token == MotionToken::CurveFade)
                    ++(probe.starts[index].landed ? landed : started);
            require(started == 0u, "no fade starts");
            // New text while the tooltip shows moves nothing, on any view (it replaces the old text at the opacity shown), so
            // it records no landing; the show and the hide record one each.
            const bool newText = std::string_view(change.name) == "new text";
            require(landed == (newText ? 0u : 1u), "the show and the hide land once, new text has nothing to land");
            require(View(scene).GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None, "nothing is asked for while not shown");
            require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "nothing is held for the show");
            require(DxUi::Detail::Work().frame.tickCalls == ticks, "nothing is ticked while not shown");

            if (! mode.noSize)
                View(scene).SetVisible(true);
            scene.clockMs += 16u;
            Frame(scene, "W5.4 tooltip: first frame shown again");
            const std::vector<uint8_t> first = ReadPrepared(scene, gpu);
            require(View(scene).GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None, "nothing is asked for once shown again");
            Settle(scene, 300u);
            require(first == ReadPrepared(scene, gpu), "the first frame shown again draws the end state");
            require(DxUi::Detail::Work().frame.tooltipFadeTicks == fadeTicks, "no fade tick follows");
        }
    }
    DxUi::Detail::InstallMotionProbe(previous);
    Check(held, "W5.4: a tooltip that changes on a view not shown lands at the change");
    std::cout << "PASS a tooltip change on a view not shown lands at once\n";
}

// A tooltip whose fade is moving when its view loses its size (a preparation of no size) lands at that call, as when the view
// is hidden: the block is released there (a hide's leaving picture with it), nothing is asked for or ticked while the view
// has no size, and the first frame at a real size draws the end state. A tooltip still waiting to show is kept: a view of no
// size is paused, where a hidden one drops it (Embedded.Tests.AnimationRequest.h proves both for a show with no fade).
inline void TestTooltipFadeLandsWhenAViewLosesItsSize(GraphicsFixture& gpu)
{
    constexpr Row kScene = {"Tooltip fade on a view that loses its size", MotionToken::CurveFade, [](DxUi::Panel& parent) -> DxUi::Control* {
        return parent.AddChild<DxUi::Button>(L"Under the tooltip");
    }, None, [](Scene&, bool) {}};
    Scene scene;
    Build(scene, kScene, gpu);
    scene.control->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kWidth), static_cast<float>(kHeight)));
    Settle(scene, 300u);
    DxUi::ControlHost& host = scene.port->Controls();
    host.DebugSetTooltipHoverTimeForTest(400u);
    const D2D1_POINT_2F origin{20.0f, 4.0f};
    using Request = DxUi::EmbeddedAnimationRequest::Kind;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    // The fade starts the probe recorded: those whose block still holds a value, and those whose block was released (landed).
    const auto fades = [&probe](bool released) noexcept
    {
        size_t found = 0u;
        for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
            found += probe.starts[index].token == MotionToken::CurveFade && ! probe.starts[index].landed && (probe.starts[index].field == nullptr) == released
                         ? 1u
                         : 0u;
        return found;
    };
    const auto loseSize = [&]() { Hr(View(scene).Prepare(0u, 0u), "W5.4 tooltip: the view loses its size"); };

    // What a view of no size keeps with no tooltip at all: the leaving picture's layout is measured against it.
    loseSize();
    const uint64_t layoutsWithoutTooltip = View(scene).GetStatistics().retainedTextLayouts;
    Settle(scene, 100u);

    enum class Case : uint8_t
    {
        Show,
        Hide,
        HideWithAShowWaiting
    };
    for (const Case change : {Case::Show, Case::Hide, Case::HideWithAShowWaiting})
    {
        const bool waiting     = change == Case::HideWithAShowWaiting;
        const char* const name = change == Case::Show ? "show" : waiting ? "hide with a show waiting" : "hide";
        const auto require     = [&](bool condition, const char* what)
        {
            if (! condition)
            {
                std::cout << "  tooltip " << name << " moving when the view loses its size: " << what << '\n';
                held = false;
            }
        };
        if (waiting)
        {
            Check(host.SetTooltip(L"Help", origin), "W5.4 tooltip: shown before the hide");
            Settle(scene, 300u);
        }
        probe.Clear();
        Check(change == Case::Show ? host.SetTooltip(L"Help", origin) : host.ClearTooltip(), "W5.4 tooltip: the change at a real size");
        if (waiting)
            Check(host.SetTooltipDelayed(L"Next help", origin), "W5.4 tooltip: the next one waits to show");
        Settle(scene, 48u);
        // The fade is moving: its block is alive, its opacity is between its ends, and the schedule asks for every frame.
        const auto* const field = probe.count != 0u ? static_cast<const DxUi::Detail::MotionValue*>(probe.starts[0].field) : nullptr;
        const float opacity     = field ? field->SampleAt(DxUi::Detail::AnimationClockUs(host.GetAnimationTickMs())).value : -1.0f;
        require(fades(false) == 1u && opacity > 0.0f && opacity < 1.0f && host.DebugGetFrameScheduleWakeForTest().kind == 1u, "the fade is moving before it");
        require(View(scene).GetAnimationRequest().kind == Request::Continuous, "the application was asked for every frame");

        const uint64_t fadeTicks = DxUi::Detail::Work().frame.tooltipFadeTicks;
        const uint64_t ticks     = DxUi::Detail::Work().frame.tickCalls;
        const uint64_t dropped   = DxUi::Detail::Work().frame.tooltipShowsDropped;
        loseSize();
        require(fades(false) == 0u && fades(true) == 1u && probe.count == 1u, "the fade lands at the call, once, and no other starts");
        require(host.HasTooltip() == (change == Case::Show), "the state is the one the change made");
        if (change != Case::Show)
            require(View(scene).GetStatistics().retainedTextLayouts == layoutsWithoutTooltip, "the leaving picture is released at the call");
        // Kinds: 0 none, 1 every frame, 2 a deadline (the waiting show's, held while the view has no size).
        const uint8_t restKind = waiting ? 2u : 0u;
        require(host.DebugGetFrameScheduleWakeForTest().kind == restKind, "the schedule holds nothing for the fade");
        for (size_t step = 0u; step < 3u; ++step)
        {
            scene.clockMs += 16u;
            require(View(scene).GetAnimationRequest().kind == Request::None && View(scene).AdvanceAnimation(scene.clockMs).kind == Request::None,
                    "nothing is asked for while the view has no size");
            loseSize();
        }
        require(probe.count == 1u && fades(true) == 1u, "a later preparation of no size lands nothing");
        require(DxUi::Detail::Work().frame.tickCalls == ticks, "nothing is ticked while the view has no size");
        require(DxUi::Detail::Work().frame.tooltipShowsDropped == dropped && (host.DebugGetPendingTooltipText() == L"Next help") == waiting,
                "a tooltip waiting to show is kept");

        scene.clockMs += 16u;
        Frame(scene, "W5.4 tooltip: first frame at a real size");
        const std::vector<uint8_t> first = ReadPrepared(scene, gpu);
        require(View(scene).GetAnimationRequest().kind == (waiting ? Request::Deadline : Request::None), "no frame is asked for at a real size");
        Settle(scene, 200u); // less than the waiting show's delay
        require(first == ReadPrepared(scene, gpu), "the first frame at a real size draws the end state");
        require(DxUi::Detail::Work().frame.tooltipFadeTicks == fadeTicks, "no fade tick follows");
        if (waiting)
        {
            Settle(scene, 700u);
            require(host.GetTooltipText() == L"Next help", "the waiting tooltip shows once its delay has passed at a real size");
            static_cast<void>(host.ClearTooltip());
            Settle(scene, 300u);
        }
    }

    // The application last heard "every frame", and does not read the request while the view has no size: a later deadline,
    // sooner than the nothing that is left, still wakes it.
    Check(host.SetTooltip(L"Help", origin), "W5.4 tooltip: a show before the size is lost unread");
    Settle(scene, 48u);
    loseSize();
    Frame(scene, "W5.4 tooltip: a frame at a real size, its request unread");
    const bool clean = ! View(scene).NeedsPreparation();
    Check(host.BeginTooltipHideDelay(1'000u), "W5.4 tooltip: a hide deadline from rest");
    if (! clean || ! View(scene).NeedsPreparation())
    {
        std::cout << "  tooltip fade landed by a lost size: a later deadline does not wake the application (clean before it " << clean << ")\n";
        held = false;
    }

    host.DebugSetTooltipHoverTimeForTest(std::nullopt);
    DxUi::Detail::InstallMotionProbe(previous);
    Check(held, "W5.4: a tooltip's fade that moves when an embedded view loses its size lands at that call");
    std::cout << "PASS a tooltip fade lands when the view loses its size\n";
}
} // namespace ControlMotionCatalog
