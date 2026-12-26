#pragma once
// W5.4 (performance and motion plan, "Motion in every control"), the rows PageIndicator and TabControl: each moves one
// animated scalar, the selection position in item units (2.0 is item 2, 2.4 four tenths of the way from item 2 to item 3),
// under spring.spatial. The control motion catalog proves the row's start, rates, allocations and landing; these tests prove
// the rest of the rows' rules on a WARP view (no window), through the shared motion probe:
// - the selected item changes at once, from the setter and from the keyboard (UI Automation and focus do not wait);
// - a retarget in flight continues from the value and the velocity it shows, on the same field;
// - a structural change while moving (items added or removed) and a disabled control land the position at once and release
//   the control's motion block.
// Included once, from Embedded.Tests.Embedded.cpp, after the control motion catalog.
#include "Controls/DxUi.PageTransition.h"
#include "Embedded.Tests.ControlMotionCatalog.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

namespace SelectionMotionTests
{
using ControlMotionCatalog::Scene;
using DxUi::Detail::MotionToken;

template <typename Make> void Build(Scene& scene, GraphicsFixture& gpu, Make&& make, DxUi::EmbeddedCallbacks callbacks = {})
{
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 selection graphics");
    scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock(callbacks)), "W5.4 selection attach");
    ControlMotionCatalog::SetReducedMotion(scene, false);
    auto root     = std::make_unique<DxUi::Panel>();
    scene.control = make(*root);
    ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
    Hr(ControlMotionCatalog::View(scene).Prepare(ControlMotionCatalog::kWidth, ControlMotionCatalog::kHeight), "W5.4 selection prepare");
    static_cast<void>(ControlMotionCatalog::View(scene).AdvanceAnimation(scene.clockMs));
    ControlMotionCatalog::Settle(scene, 1'000u);
}

[[nodiscard]] inline uint64_t NowUs(Scene& scene) noexcept
{
    return DxUi::Detail::AnimationClockUs(ControlMotionCatalog::View(scene).Controls().GetAnimationTickMs());
}

// Two frames at 60 Hz: the position is in flight.
inline void TwoFrames(Scene& scene)
{
    for (size_t frame = 0u; frame < 2u; ++frame)
    {
        scene.clockMs += 16u;
        ControlMotionCatalog::Frame(scene, "W5.4 selection frame");
    }
}

// The last start recorded for `control`, if any; with a token, the last under that token (the selection position's, not the
// focus ring's a keyboard selection of an unfocused control also starts).
[[nodiscard]] inline const DxUi::Detail::MotionProbe::Start* LastStart(const DxUi::Detail::MotionProbe& probe,
                                                                       const DxUi::Control& control,
                                                                       std::optional<MotionToken> token = std::nullopt) noexcept
{
    const DxUi::Detail::MotionProbe::Start* last = nullptr;
    for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
        if (probe.starts[index].control == &control && ! probe.starts[index].landed && (! token || probe.starts[index].token == token.value()))
            last = &probe.starts[index];
    return last;
}

inline bool TestPageIndicatorSelectionPosition(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  PageIndicator selection position: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    Build(scene,
          gpu,
          [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const indicator = parent.AddChild<DxUi::PageIndicator>();
        indicator->SetPageCount(5u);
        indicator->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
        return indicator;
    });
    auto& indicator = static_cast<DxUi::PageIndicator&>(*scene.control);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    // The setter: the selected page at once, one start of the position from page 0 toward page 3.
    indicator.SetSelectedIndex(3u);
    require(indicator.GetSelectedIndex() == 3u, "the setter selects the page at once");
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(indicator);
    require(probe.CountFor(indicator) == 1u && started && started->token == MotionToken::SpringSpatial && started->scalar,
            "the setter makes one spring.spatial start of an animated scalar");
    if (started && started->scalar)
    {
        require(started->scalar->Sample(started->nowUs).value == 0.0f && started->scalar->Target() == 3.0f,
                "the position moves from 0.0 (page 0) toward 3.0 (page 3)");
        TwoFrames(scene);
        const DxUi::Detail::AnimatedFloat* const field = started->scalar;
        const uint64_t nowUs                           = NowUs(scene);
        const DxUi::Detail::MotionSample before        = field ? field->Sample(nowUs) : DxUi::Detail::MotionSample{};
        require(field && before.value > 0.0f && before.value < 3.0f, "two frames later the position is between pages 0 and 3");

        // The keyboard retargets it in flight: the page changes at once, the same field continues from its value and velocity.
        require(indicator.OnKeyDown(ControlMotionCatalog::View(scene).Controls(), VK_LEFT, 0u) && indicator.GetSelectedIndex() == 2u,
                "the keyboard selects page 2 at once");
        const DxUi::Detail::MotionProbe::Start* const retargeted = LastStart(probe, indicator);
        require(probe.CountFor(indicator) == 2u && retargeted && retargeted->scalar == field && field && field->Target() == 2.0f,
                "the keyboard retargets the same field toward 2.0");
        if (field && started->scalar)
        {
            const DxUi::Detail::MotionSample after = field->Sample(nowUs);
            require(std::fabs(after.value - before.value) <= 1e-5f, "the retarget continues from the value the position shows");
            require(std::fabs(after.velocity - before.velocity) <= 1e-3f * (std::max)(1.0f, std::fabs(before.velocity)),
                    "the retarget continues with the velocity the position has");
        }

        // A structural change while moving lands the position at once on the selected page and releases the block.
        indicator.SetPageCount(4u);
        require(started->scalar && started->scalar->IsAtRest(), "a page count change while moving lands the position at once");
        TwoFrames(scene);
        require(started->scalar == nullptr, "the next tick releases the motion block (review A, M-A1: a block is freed only in Tick)");
    }

    // Disabled while moving: lands at once.
    TwoFrames(scene);
    probe.Clear();
    indicator.SetSelectedIndex(0u);
    const DxUi::Detail::MotionProbe::Start* const moving = probe.FirstFor(indicator);
    require(moving && moving->scalar, "a new selection starts the position again");
    TwoFrames(scene);
    indicator.SetEnabled(false);
    require(! moving || (moving->scalar && moving->scalar->IsAtRest()), "disabling the control while moving lands the position at once");
    TwoFrames(scene);
    require(! moving || moving->scalar == nullptr, "the disabled control's next tick releases the motion block");
    probe.Clear();
    indicator.SetSelectedIndex(2u);
    require(probe.CountFor(indicator) == 0u && probe.CountFor(indicator, true) == 1u, "a disabled control's selection lands at once");
    indicator.SetEnabled(true);

    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// ---- TabControl -----------------------------------------------------------------------------------------------------------

// A wider view than the catalog's: three tabs of different widths and a page with a control well below the header.
constexpr uint32_t kTabsWidth  = 400u;
constexpr uint32_t kTabsHeight = 120u;

inline void TabsFrames(Scene& scene, size_t count)
{
    for (size_t frame = 0u; frame < count; ++frame)
    {
        scene.clockMs += 16u;
        static_cast<void>(ControlMotionCatalog::View(scene).AdvanceAnimation(scene.clockMs));
        if (FAILED(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight)))
            Check(false, "W5.4 tab selection frame");
    }
}

// Counts the paints of one control (the paint observer test hook).
struct PaintCount final
{
    const DxUi::Control* target = nullptr;
    size_t paints               = 0u;
    static void Observe(const DxUi::Control& control, void* context) noexcept
    {
        auto* const count = static_cast<PaintCount*>(context);
        count->paints += &control == count->target ? 1u : 0u;
    }
};

inline bool TestTabControlSelectionPosition(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl selection position: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 tab selection graphics");
    scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock()), "W5.4 tab selection attach");
    ControlMotionCatalog::SetReducedMotion(scene, false);
    auto root          = std::make_unique<DxUi::Panel>();
    auto* const tabs   = root->AddChild<DxUi::TabControl>();
    scene.control      = tabs;
    auto* const first  = tabs->AddTab<DxUi::Panel>(L"One");
    auto* const second = tabs->AddTab<DxUi::Panel>(L"A much longer title");
    auto* const third  = tabs->AddTab<DxUi::Panel>(L"Six");
    auto* const deep   = third->AddChild<DxUi::Button>(L"Deep in the page");
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kTabsWidth), static_cast<float>(kTabsHeight)));
    deep->SetBounds(D2D1::RectF(20.0f, 80.0f, 160.0f, 110.0f));
    ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
    Hr(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight), "W5.4 tab selection prepare");
    static_cast<void>(ControlMotionCatalog::View(scene).AdvanceAnimation(scene.clockMs));
    TabsFrames(scene, 60u);
    const D2D1_RECT_F tab0 = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F tab1 = tabs->DebugGetTabRect(1u);
    require(tab0.right - tab0.left != tab1.right - tab1.left, "the scene's first two tabs differ in width");

    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    // The setter: the tab and its page at once; one start of the position from tab 0 toward tab 2, then the page area's
    // curve.page cross-fade (W5.4, third slice: TestTabControlPageChangeCrossFades).
    tabs->SetSelectedIndex(2u);
    require(tabs->GetSelectedIndex() == std::optional<size_t>{2u} && tabs->GetSelectedPage() == third && third->IsVisible() && ! first->IsVisible(),
            "the setter selects the tab and switches the page at once");
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*tabs);
    require(probe.CountFor(*tabs) == 2u && started && started->token == MotionToken::SpringSpatial && started->scalar,
            "the setter makes one spring.spatial start of an animated scalar, then the page area's");
    if (started && started->scalar)
    {
        require(started->scalar->Sample(started->nowUs).value == 0.0f && started->scalar->Target() == 2.0f,
                "the position moves from 0.0 (tab 0) toward 2.0 (tab 2)");

        // The indicator's rectangle is the interpolation of the two neighbouring tabs' rectangles (position and width): at a
        // frozen progress of 0.25 the position is 0.5, half way from tab 0 to tab 1.
        probe.frozenProgress     = 0.25f;
        const D2D1_RECT_F middle = tabs->DebugGetSelectionIndicatorRect();
        probe.frozenProgress     = -1.0f;
        require(std::fabs(middle.left - (tab0.left + tab1.left) * 0.5f) <= 1e-3f && std::fabs(middle.right - (tab0.right + tab1.right) * 0.5f) <= 1e-3f &&
                    middle.top == tab0.top && middle.bottom == tab0.bottom,
                "at position 0.5 the indicator is half way between tab 0 and tab 1, in position and in width");

        // The frames in flight repaint the strip the indicator crosses, not the page: a control well below the header is
        // painted by the change's own frame and by the page area's fade (curve.page, 250 ms), then no more while the indicator
        // moves on.
        TabsFrames(scene, 17u);
        PaintCount count{deep, 0u};
        const uint64_t fullBefore = DxUi::Detail::Work().frame.paintRegionFull;
        DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &count);
        TabsFrames(scene, 3u);
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        require(started->scalar && ! started->scalar->IsAtRest(), "the indicator is still moving after twenty frames");
        require(count.paints == 0u && DxUi::Detail::Work().frame.paintRegionFull == fullBefore,
                "the frames in flight repaint the header strip only, not the page under it");

        // The keyboard retargets it in flight: the tab changes at once, the same field continues from its value and velocity.
        const DxUi::Detail::AnimatedFloat* const field = started->scalar;
        const uint64_t nowUs                           = NowUs(scene);
        const DxUi::Detail::MotionSample before        = field ? field->Sample(nowUs) : DxUi::Detail::MotionSample{};
        require(tabs->OnKeyDown(ControlMotionCatalog::View(scene).Controls(), VK_LEFT, 0u) && tabs->GetSelectedIndex() == std::optional<size_t>{1u} &&
                    tabs->GetSelectedPage() == second,
                "the keyboard selects tab 1 and its page at once");
        const DxUi::Detail::MotionProbe::Start* const retargeted = LastStart(probe, *tabs, MotionToken::SpringSpatial);
        require(retargeted && retargeted != started && retargeted->scalar == field && field && field->Target() == 1.0f,
                "the keyboard retargets the same field toward 1.0");
        if (field && started->scalar)
        {
            const DxUi::Detail::MotionSample after = field->Sample(nowUs);
            require(std::fabs(after.value - before.value) <= 1e-5f, "the retarget continues from the value the position shows");
            require(std::fabs(after.velocity - before.velocity) <= 1e-3f * (std::max)(1.0f, std::fabs(before.velocity)),
                    "the retarget continues with the velocity the position has");
        }

        // A structural change while moving (a title that changes a tab's width) lands the position and releases the block.
        tabs->SetTabTitle(0u, L"Renamed");
        require(started->scalar && started->scalar->IsAtRest(), "a title change while moving lands the position at once");
        TabsFrames(scene, 1u);
        require(started->scalar == nullptr, "the next tick releases the motion block (review A, M-A1)");
    }

    // Each of these lands a moving position at once: removing a tab, the control resized, no selection, disabled.
    const auto landsAtOnce = [&](size_t toward, auto&& change, const char* what)
    {
        TabsFrames(scene, 60u);
        probe.Clear();
        tabs->SetSelectedIndex(toward);
        const DxUi::Detail::MotionProbe::Start* const moving = probe.FirstFor(*tabs);
        if (! moving || ! moving->scalar)
        {
            require(false, "a new selection starts the position again");
            return;
        }
        TabsFrames(scene, 2u);
        change();
        require(moving->scalar && moving->scalar->IsAtRest(), what);
        TabsFrames(scene, 1u);
        require(moving->scalar == nullptr, "the next tick releases the motion block (review A, M-A1)");
    };
    landsAtOnce(0u, [&] { tabs->RemoveTab(2u); }, "removing a tab while moving lands the position at once");
    landsAtOnce(1u, [&] {
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kTabsWidth) - 40.0f, static_cast<float>(kTabsHeight)));
    }, "resizing the control while moving lands the position at once");
    landsAtOnce(0u, [&] { tabs->SetSelectedIndex(std::nullopt); }, "a selection that becomes none lands the position at once");
    require(! tabs->GetSelectedIndex().has_value(), "the selection is none");
    probe.Clear();
    tabs->SetSelectedIndex(0u);
    require(probe.CountFor(*tabs) == 0u && probe.CountFor(*tabs, true) == 1u, "a selection from none lands at once (nothing to move from)");
    landsAtOnce(1u, [&] { tabs->SetEnabled(false); }, "disabling the control while moving lands the position at once");
    probe.Clear();
    tabs->SetSelectedIndex(0u);
    require(probe.CountFor(*tabs) == 0u && probe.CountFor(*tabs, true) == 2u, "a disabled control's selection lands at once (the chrome and the page area)");
    tabs->SetEnabled(true);

    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// The spring.spatial starts (not landed) recorded for `control`: the selection position's, apart from the focus ring's.
[[nodiscard]] inline size_t SpatialStarts(const DxUi::Detail::MotionProbe& probe, const DxUi::Control& control) noexcept
{
    size_t count = 0u;
    for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
        count += probe.starts[index].control == &control && ! probe.starts[index].landed && probe.starts[index].token == MotionToken::SpringSpatial ? 1u : 0u;
    return count;
}

// W5.4 review B, M-1: a press on a tab of an unfocused, settled TabControl selects it and takes the focus; the chrome moves
// from the tab it showed on, in one spring.spatial start, and does not snap because the focus change made the block first.
inline bool TestTabControlUnfocusedPressMoves(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl unfocused press: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 tab press graphics");
    scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock()), "W5.4 tab press attach");
    ControlMotionCatalog::SetReducedMotion(scene, false);
    auto root        = std::make_unique<DxUi::Panel>();
    auto* const tabs = root->AddChild<DxUi::TabControl>();
    scene.control    = tabs;
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"A much longer title"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Six"));
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kTabsWidth), static_cast<float>(kTabsHeight)));
    ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
    Hr(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight), "W5.4 tab press prepare");
    static_cast<void>(ControlMotionCatalog::View(scene).AdvanceAnimation(scene.clockMs));
    TabsFrames(scene, 60u);
    require(! tabs->HasFocus() && tabs->GetSelectedIndex() == std::optional<size_t>{0u}, "the tab control is unfocused, on tab 0");

    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const D2D1_RECT_F tab2                    = tabs->DebugGetTabRect(2u);
    const D2D1_POINT_2F at                    = D2D1::Point2F((tab2.left + tab2.right) * 0.5f, (tab2.top + tab2.bottom) * 0.5f);
    static_cast<void>(tabs->OnMouseDown(ControlMotionCatalog::View(scene).Controls(), at, false, 0u));
    require(tabs->GetSelectedIndex() == std::optional<size_t>{2u} && tabs->HasFocus(), "the press selects tab 2 and focuses the control");
    require(SpatialStarts(probe, *tabs) == 1u, "the press makes exactly one spring.spatial start");
    const DxUi::Detail::MotionProbe::Start* const spatial = LastStart(probe, *tabs, MotionToken::SpringSpatial);
    require(spatial && spatial->scalar && spatial->scalar->Sample(spatial->nowUs).value == 0.0f && spatial->scalar->Target() == 2.0f,
            "the position moves from 0.0 (tab 0) toward 2.0 (tab 2)");
    static_cast<void>(tabs->OnMouseUp(ControlMotionCatalog::View(scene).Controls(), at, false, 0u));

    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// ---- Slider (W5.4 review corrections) -------------------------------------------------------------------------------------

[[nodiscard]] inline DxUi::Slider& BuildSlider(Scene& scene, GraphicsFixture& gpu)
{
    Build(scene,
          gpu,
          [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const slider = parent.AddChild<DxUi::Slider>();
        slider->SetMinimum(0.0);
        slider->SetMaximum(100.0);
        slider->SetBounds(D2D1::RectF(10.0f, 10.0f, 190.0f, 46.0f));
        return slider;
    });
    return static_cast<DxUi::Slider&>(*scene.control);
}

// Review B, M-2: a press on the track away from the thumb jumps it under spring.control; from the first pointer move with the
// button held the thumb follows the pointer exactly, for the rest of the drag (60 frames at 60 Hz, 2 DIP per frame).
inline bool TestSliderDragFollowsAfterTrackPress(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  Slider drag after a track press: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    DxUi::Slider& slider = BuildSlider(scene, gpu);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const D2D1_RECT_F track                   = slider.DebugGetTrackRect();
    const float y                             = (track.top + track.bottom) * 0.5f;
    float x                                   = track.left + (track.right - track.left) * 0.3f;
    scene.port->DispatchPointer({DxUi::PointerAction::Down, x, y});
    const DxUi::Detail::MotionProbe::Start* const jump = LastStart(probe, slider, MotionToken::SpringControl);
    require(jump && jump->scalar && slider.DebugGetDisplayedValue() != slider.GetValue(), "the press on the track jumps the thumb under spring.control");
    size_t lagging = 0u;
    for (size_t frame = 0u; frame < 60u; ++frame)
    {
        x += 2.0f;
        scene.port->DispatchPointer({DxUi::PointerAction::Move, x, y});
        lagging += slider.DebugGetDisplayedValue() == slider.GetValue() ? 0u : 1u;
        scene.clockMs += 16u;
        ControlMotionCatalog::Frame(scene, "W5.4 slider drag frame");
        lagging += slider.DebugGetDisplayedValue() == slider.GetValue() ? 0u : 1u;
    }
    if (lagging != 0u)
        std::cout << "  Slider drag after a track press: " << lagging << " of 120 samples lag the value\n";
    require(lagging == 0u, "from the first move on, the shown value equals the value after every move and every frame");
    scene.port->DispatchPointer({DxUi::PointerAction::Up, x, y});
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// A key press whose change handler echoes the value back (two-way binding: SetValue(GetValue())) keeps the keyboard motion:
// SetValue with the value the slider has changes nothing. A different value still lands at once, by contract.
inline bool TestSliderEchoedValueKeepsMotion(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  Slider echoed value: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    DxUi::Slider& slider = BuildSlider(scene, gpu);
    slider.SetOnValueChanged([&slider](double) { slider.SetValue(slider.GetValue()); });
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    require(slider.OnKeyDown(ControlMotionCatalog::View(scene).Controls(), VK_END, 0u) && slider.GetValue() == 100.0, "the key moves the value to 100");
    const DxUi::Detail::MotionProbe::Start* const started = LastStart(probe, slider, MotionToken::SpringControl);
    require(probe.CountFor(slider) == 1u && probe.CountFor(slider, true) == 0u, "one start, no landing");
    require(started && started->scalar && ! started->scalar->IsAtRest(), "the position still moves after the handler echoed the value");
    slider.SetOnValueChanged(nullptr);
    TwoFrames(scene);
    slider.SetValue(40.0);
    require(! started || started->scalar == nullptr || started->scalar->IsAtRest(), "a different value from SetValue lands at once");
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// Review B, L-4: a touch press from rest and its release never show the hover look: the inner thumb goes between its rest
// and pressed sizes directly, never wider than the wider of the two.
inline bool TestSliderTouchSkipsHover(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  Slider touch press: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    DxUi::Slider& slider   = BuildSlider(scene, gpu);
    const D2D1_RECT_F rest = slider.DebugGetInnerThumbRect();
    const D2D1_RECT_F at   = slider.DebugGetThumbRect();
    const D2D1_POINT_2F on = D2D1::Point2F((at.left + at.right) * 0.5f, (at.top + at.bottom) * 0.5f);
    float widest           = 0.0f;
    float pressed          = 0.0f;
    for (const DxUi::PointerAction action : {DxUi::PointerAction::Down, DxUi::PointerAction::Up})
    {
        DxUi::PointerEvent event{action, on.x, on.y};
        event.pointer.device = DxUi::PointerDevice::Touch;
        event.pointer.id     = 7u;
        static_cast<void>(ControlMotionCatalog::View(scene).DispatchPointer(event));
        for (size_t frame = 0u; frame < 40u; ++frame)
        {
            const D2D1_RECT_F inner = slider.DebugGetInnerThumbRect();
            widest                  = (std::max)(widest, inner.right - inner.left);
            scene.clockMs += 16u;
            ControlMotionCatalog::Frame(scene, "W5.4 slider touch frame");
        }
        if (action == DxUi::PointerAction::Down)
        {
            const D2D1_RECT_F inner = slider.DebugGetInnerThumbRect();
            pressed                 = inner.right - inner.left;
        }
    }
    const D2D1_RECT_F after = slider.DebugGetInnerThumbRect();
    require(after.right - after.left == rest.right - rest.left, "after the release the inner thumb is back at its rest size");
    if (widest > (std::max)(rest.right - rest.left, pressed) + 1e-3f)
        std::cout << "  Slider touch press: widest " << widest << " DIP, rest " << rest.right - rest.left << ", pressed " << pressed << '\n';
    require(widest <= (std::max)(rest.right - rest.left, pressed) + 1e-3f, "the inner thumb never passes through the hover size");
    // A mouse then moving over the slider the touch left hovered shows the hover look.
    scene.port->DispatchPointer({DxUi::PointerAction::Move, on.x + 1.0f, on.y});
    ControlMotionCatalog::Settle(scene, 640u);
    const D2D1_RECT_F hovered = slider.DebugGetInnerThumbRect();
    require(hovered.right - hovered.left > rest.right - rest.left, "a mouse moving over it afterwards shows the hover look");
    return held;
}

// W5.4 fixes 2, L1: a mouse moving over a slider while its thumb still returns from a touch press retargets to the hover look
// from the look shown: the inner thumb never steps by more than half the travel in one frame (the direct touch form held at
// a hover target showed a half-pressed thumb, then jumped when the block was freed), and it rests at the hover size.
inline bool TestSliderMouseAfterTouchKeepsTheShownLook(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  Slider mouse after touch: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    DxUi::Slider& slider   = BuildSlider(scene, gpu);
    const D2D1_RECT_F at   = slider.DebugGetThumbRect();
    const D2D1_POINT_2F on = D2D1::Point2F((at.left + at.right) * 0.5f, (at.top + at.bottom) * 0.5f);
    const auto width       = [&slider]() -> float
    {
        const D2D1_RECT_F inner = slider.DebugGetInnerThumbRect();
        return inner.right - inner.left;
    };
    for (const DxUi::PointerAction action : {DxUi::PointerAction::Down, DxUi::PointerAction::Up})
    {
        DxUi::PointerEvent event{action, on.x, on.y};
        event.pointer.device = DxUi::PointerDevice::Touch;
        event.pointer.id     = 7u;
        static_cast<void>(ControlMotionCatalog::View(scene).DispatchPointer(event));
        // After the press, until it rests; after the release, until the returning thumb is below its pressed size (its level
        // between rest and pressed, where the direct form differs from the plain one).
        for (size_t frame = 0u; frame < 40u && (action == DxUi::PointerAction::Down || width() >= 15.5f); ++frame)
        {
            scene.clockMs += 16u;
            ControlMotionCatalog::Frame(scene, "W5.4 slider touch frame");
        }
    }
    require(width() < 15.5f && width() > 14.0f, "the thumb still returns from the touch press");
    // The thumb still returns; a mouse moves over the slider.
    scene.port->DispatchPointer({DxUi::PointerAction::Move, on.x + 1.0f, on.y});
    std::vector<float> widths{width()};
    for (size_t frame = 0u; frame < 60u; ++frame)
    {
        scene.clockMs += 16u;
        ControlMotionCatalog::Frame(scene, "W5.4 slider mouse frame");
        widths.push_back(width());
    }
    // The hover size: the same slider left and hovered again by the mouse, settled.
    scene.port->DispatchPointer({DxUi::PointerAction::Leave, on.x + 1.0f, on.y});
    ControlMotionCatalog::Settle(scene, 640u);
    scene.port->DispatchPointer({DxUi::PointerAction::Move, on.x + 1.0f, on.y});
    ControlMotionCatalog::Settle(scene, 640u);
    const float hover  = width();
    const float travel = std::fabs(hover - widths.front());
    float largest      = 0.0f;
    for (size_t index = 1u; index < widths.size(); ++index)
        largest = (std::max)(largest, std::fabs(widths[index] - widths[index - 1u]));
    std::cout << "  Slider mouse after touch: inner thumb " << widths.front() << " -> " << widths.back() << " DIP (hover " << hover << "), largest step "
              << largest << " of a travel of " << travel << '\n';
    require(travel > 1.0f, "the thumb has a visible way to go to the hover size");
    require(largest <= 0.5f * travel + 1e-3f, "no frame steps by more than half the travel (no jump)");
    require(std::fabs(widths.back() - hover) <= 1e-3f, "it rests at the hover size");
    return held;
}

// ---- The motion block's lifetime (W5.4 review A, M-A1) ---------------------------------------------------------------------

// An application whose invalidation callback disables a control at the first invalidation after it is armed: application code
// that runs inside the routing of a motion start. It notes whether the control's motion had started when it ran.
struct DisableOnInvalidation final
{
    DxUi::Control* control                 = nullptr;
    const DxUi::Detail::MotionProbe* probe = nullptr;
    bool armed                             = false;
    size_t fired                           = 0u;
    bool startedBefore                     = false;
    static void Request(void* context) noexcept
    {
        auto* const self = static_cast<DisableOnInvalidation*>(context);
        if (! self->armed || ! self->control)
            return;
        self->armed         = false;
        self->startedBefore = self->probe && self->probe->CountFor(*self->control) > 0u;
        ++self->fired;
        self->control->SetEnabled(false);
    }
};

// A hovered Button that the application focuses: the focus ring's motion start routes its repaint, the embedded host's
// invalidation callback disables the button there, and the start must not touch the button's motion block afterwards (ASan
// Debug reports a use after free otherwise). The disabled button keeps its landed block until its next tick, which frees it.
inline bool TestMotionBlockOutlivesApplicationCodeInRouting(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  motion block lifetime: " << what << '\n';
            held = false;
        }
    };
    DisableOnInvalidation hook;
    Scene scene;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 block lifetime graphics");
    scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    DxUi::EmbeddedCallbacks callbacks;
    callbacks.context            = &hook;
    callbacks.requestPreparation = &DisableOnInvalidation::Request;
    Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock(callbacks)), "W5.4 block lifetime attach");
    ControlMotionCatalog::SetReducedMotion(scene, false);
    auto root          = std::make_unique<DxUi::Panel>();
    auto* const button = root->AddChild<DxUi::Button>(L"Busy");
    button->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
    scene.control = button;
    scene.centre  = D2D1::Point2F(90.0f, 28.0f);
    ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
    ControlMotionCatalog::Frame(scene, "W5.4 block lifetime first frame");
    ControlMotionCatalog::Hover(scene, true);
    ControlMotionCatalog::KeyboardModality(scene);
    ControlMotionCatalog::Settle(scene, 1'000u);
    require(button->IsHovered(), "the button is hovered");

    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    hook.control                              = button;
    hook.probe                                = &probe;
    hook.armed                                = true;
    ControlMotionCatalog::Focus(scene, true);
    require(hook.fired == 1u && ! button->IsEnabled(), "the application disabled the button at the first invalidation");
    require(hook.startedBefore, "the first invalidation is the focus ring start's own routing");
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*button);
    require(started && started->scalar && started->scalar->IsAtRest(), "the disabled button's fields landed; its block stays until its next tick");
    ControlMotionCatalog::Settle(scene, 32u);
    require(! started || started->scalar == nullptr, "the next tick frees the disabled button's block");
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}
// An application whose invalidation callback replaces the view's root at the first invalidation after it is armed and after
// the control's motion started or landed (the probe records either before the wake and the routing): the control in the old
// root is destroyed inside that motion change's wake or routing.
struct DestroyRootOnInvalidation final
{
    DxUi::EmbeddedHost* view               = nullptr;
    const DxUi::Control* control           = nullptr;
    const DxUi::Detail::MotionProbe* probe = nullptr;
    bool armed                             = false;
    size_t fired                           = 0u;
    static void Request(void* context) noexcept
    {
        auto* const self = static_cast<DestroyRootOnInvalidation*>(context);
        if (! self->armed || ! self->view || (self->probe && self->probe->CountFor(*self->control) == 0u && self->probe->CountFor(*self->control, true) == 0u))
            return;
        self->armed = false;
        ++self->fired;
        self->view->Controls().SetRoot(std::make_unique<DxUi::Panel>());
    }
};

// W5.4 fixes 2, M1: a control destroyed by the application's code inside the wake or the routing of its own motion start reads
// none of its members afterwards (ASan Debug reports a use after free otherwise): a Slider, a TabControl and a PageIndicator
// focused, an indeterminate ProgressBar disabled. (A hover comes from pointer input, inside which an embedded host defers
// the application's callback until the input returns, so a focus change is the Slider's case: the same MoveMotion.)
inline bool TestControlDestroyedInMotionRoutingReadsNothing(GraphicsFixture& gpu)
{
    bool held      = true;
    const auto run = [&](const char* name, auto&& make, auto&& prepare, auto&& change)
    {
        DestroyRootOnInvalidation hook;
        Scene scene;
        DxUi::EmbeddedCallbacks callbacks;
        callbacks.context            = &hook;
        callbacks.requestPreparation = &DestroyRootOnInvalidation::Request;
        Build(scene, gpu, make, callbacks);
        hook.view                = &ControlMotionCatalog::View(scene);
        const D2D1_RECT_F bounds = scene.control->GetBounds();
        scene.centre             = D2D1::Point2F((bounds.left + bounds.right) * 0.5f, (bounds.top + bounds.bottom) * 0.5f);
        prepare(scene);
        const std::weak_ptr<int> lifetime = DxUi::AssignAccess::Lifetime(*scene.control);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        hook.control                              = scene.control;
        hook.probe                                = &probe;
        hook.armed                                = true;
        change(scene);
        DxUi::Detail::InstallMotionProbe(previous);
        const bool destroyed = hook.fired == 1u && lifetime.expired();
        std::cout << "  " << name << ": destroyed by the application inside its motion start " << destroyed << '\n';
        if (! destroyed)
            held = false;
    };
    run("Slider focused",
        [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const slider = parent.AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(10.0f, 10.0f, 190.0f, 46.0f));
        return slider;
    },
        [](Scene& scene)
    {
        ControlMotionCatalog::KeyboardModality(scene);
        ControlMotionCatalog::Settle(scene, 1'000u);
    },
        [](Scene& scene) { ControlMotionCatalog::Focus(scene, true); });
    run("TabControl focused",
        [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const tabs = parent.AddChild<DxUi::TabControl>();
        tabs->SetBounds(D2D1::RectF(10.0f, 10.0f, 190.0f, 70.0f));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
        return tabs;
    },
        [](Scene& scene)
    {
        ControlMotionCatalog::KeyboardModality(scene);
        ControlMotionCatalog::Settle(scene, 1'000u);
    },
        [](Scene& scene) { ControlMotionCatalog::Focus(scene, true); });
    run("PageIndicator focused",
        [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const dots = parent.AddChild<DxUi::PageIndicator>();
        dots->SetBounds(D2D1::RectF(10.0f, 10.0f, 190.0f, 40.0f));
        dots->SetPageCount(4u);
        return dots;
    },
        [](Scene& scene)
    {
        ControlMotionCatalog::KeyboardModality(scene);
        ControlMotionCatalog::Settle(scene, 1'000u);
    },
        [](Scene& scene) { ControlMotionCatalog::Focus(scene, true); });
    run("ProgressBar disabled",
        [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const bar = parent.AddChild<DxUi::ProgressBar>();
        bar->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
        return bar;
    },
        [](Scene& scene)
    {
        static_cast<DxUi::ProgressBar&>(*scene.control).SetIndeterminate(true);
        TwoFrames(scene);
    },
        [](Scene& scene) { scene.control->SetEnabled(false); });
    return held;
}

// Every catalog row (W5.4 review A, M-A1): the control disabled in mid-motion lands the moving field at once and keeps its
// block until its next tick, which frees it; the block is freed nowhere else.
inline bool TestDisabledMidMotionFreesAtNextTick(GraphicsFixture& gpu)
{
    size_t failed = 0u;
    size_t runs   = 0u;
    for (const ControlMotionCatalog::Row& row : ControlMotionCatalog::kRows)
    {
        if (row.starts == 0u)
            continue;
        Scene scene;
        ControlMotionCatalog::Build(scene, row, gpu);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        row.apply(scene, true);
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*scene.control);
        bool held                                             = started && started->scalar;
        if (held)
        {
            scene.clockMs += 16u;
            ControlMotionCatalog::Frame(scene, "W5.4 disabled mid-motion frame");
            scene.control->SetEnabled(false);
            held = started->scalar && started->scalar->IsAtRest();
            scene.clockMs += 16u;
            ControlMotionCatalog::Frame(scene, "W5.4 disabled mid-motion tick");
            held = held && started->scalar == nullptr;
        }
        DxUi::Detail::InstallMotionProbe(previous);
        ++runs;
        if (! held)
        {
            ++failed;
            std::cout << "  row \"" << row.name << "\": disabled in mid-motion, the field lands at once and the next tick frees the block\n";
        }
    }
    std::cout << "  disabled mid-motion: " << runs << " rows, " << failed << " failed\n";
    return failed == 0u;
}

// An indeterminate ProgressBar whose panel is hidden is not ticked and asks for no frame (nothing moves unseen); once the
// panel shows again, the sweep moves again.
inline bool TestHiddenPanelProgressSweepIsNotTicked(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  ProgressBar in a hidden panel: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    DxUi::Panel* panel = nullptr;
    Build(scene,
          gpu,
          [&panel](DxUi::Panel& parent) -> DxUi::Control*
    {
        panel = parent.AddChild<DxUi::Panel>();
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 60.0f));
        auto* const bar = panel->AddChild<DxUi::ProgressBar>();
        bar->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
        return bar;
    });
    auto& bar                       = static_cast<DxUi::ProgressBar&>(*scene.control);
    DxUi::EmbeddedHost& view        = ControlMotionCatalog::View(scene);
    const DxUi::ThemePalette& theme = view.Controls().GetTheme();
    bar.SetIndeterminate(true);
    TwoFrames(scene);
    require(view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None, "the shown sweep asks for frames");
    panel->SetVisible(false);
    TwoFrames(scene);
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t frame = 0u; frame < 10u; ++frame)
    {
        scene.clockMs += 16u;
        ControlMotionCatalog::Frame(scene, "W5.4 hidden panel sweep frame");
    }
    const uint64_t hiddenTicks = DxUi::Detail::Work().frame.tickCalls - ticks;
    const bool asks            = view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None;
    std::cout << "  ProgressBar sweep in a hidden panel: " << hiddenTicks << " ticks over 10 frames, asks for frames " << asks << '\n';
    require(hiddenTicks == 0u && ! asks, "hidden, the sweep is not ticked and asks for no frame");
    panel->SetVisible(true);
    TwoFrames(scene);
    const D2D1_RECT_F before = bar.DebugGetIndeterminateSegmentRect(theme);
    TwoFrames(scene);
    const D2D1_RECT_F after = bar.DebugGetIndeterminateSegmentRect(theme);
    require(view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None, "shown again, the sweep asks for frames");
    require(before.left != after.left || before.right != after.right, "shown again, the sweep moves");
    return held;
}

// W5.4 fixes 2, L3: a control whose tagged motion request is held unseen (an indeterminate ProgressBar's loop, the bar
// outside the view: tickable, but unseen) and that also asks for one tick (MotionScheduleAccess::RequestOnce) keeps its
// tags: the request stays held, so the bar is still not ticked (a stripped request was ticked as plain work, seen or not).
inline bool TestRequestOnceKeepsMotionTags(GraphicsFixture& gpu)
{
    Scene scene;
    Build(scene,
          gpu,
          [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const bar = parent.AddChild<DxUi::ProgressBar>();
        bar->SetBounds(D2D1::RectF(1'000.0f, 10.0f, 1'160.0f, 46.0f));
        return bar;
    });
    auto& bar                = static_cast<DxUi::ProgressBar&>(*scene.control);
    DxUi::EmbeddedHost& view = ControlMotionCatalog::View(scene);
    bar.SetIndeterminate(true);
    TwoFrames(scene);
    const auto ticksOver = [&scene](const char* what)
    {
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t frame = 0u; frame < 10u; ++frame)
        {
            scene.clockMs += 16u;
            ControlMotionCatalog::Frame(scene, what);
        }
        return DxUi::Detail::Work().frame.tickCalls - ticks;
    };
    const uint64_t held = ticksOver("W5.4 RequestOnce unseen frame");
    DxUi::MotionScheduleAccess::RequestOnce(view.Controls(), bar);
    const uint64_t asked = ticksOver("W5.4 RequestOnce asked frame");
    std::cout << "  RequestOnce on a held loop outside the view: " << held << " ticks over 10 frames before, " << asked << " after\n";
    if (held != 0u)
        std::cout << "  RequestOnce on a held loop: the loop outside the view is not held\n";
    if (asked != 0u)
        std::cout << "  RequestOnce on a held loop: the request lost its motion tags and was ticked unseen\n";
    return held == 0u && asked == 0u;
}

// W5.9 tab drag, slice 1: a reorder drag repaints the header band only, and only when its slot changes: a move within a slot
// repaints nothing, a slot change never repaints the page. A DPI change ends the drag with the order unchanged.
inline bool TestTabControlDragRepaintsTheHeaderBandOnly(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl drag: " << what << '\n';
            held = false;
        }
    };
    Scene scene;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.9 tab drag graphics");
    scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock()), "W5.9 tab drag attach");
    auto root         = std::make_unique<DxUi::Panel>();
    auto* const tabs  = root->AddChild<DxUi::TabControl>();
    scene.control     = tabs;
    auto* const first = tabs->AddTab<DxUi::Panel>(L"One");
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"A much longer title"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Six"));
    auto* const deep = first->AddChild<DxUi::Button>(L"Deep in the page");
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kTabsWidth), static_cast<float>(kTabsHeight)));
    deep->SetBounds(D2D1::RectF(20.0f, 80.0f, 160.0f, 110.0f));
    ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
    Hr(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight), "W5.9 tab drag prepare");
    TabsFrames(scene, 60u);
    DxUi::ControlHost& host = ControlMotionCatalog::View(scene).Controls();
    const D2D1_RECT_F tab0  = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F tab1  = tabs->DebugGetTabRect(1u);
    const float y           = (tab0.top + tab0.bottom) * 0.5f;
    const float mid0        = (tab0.left + tab0.right) * 0.5f;
    const float mid1        = (tab1.left + tab1.right) * 0.5f;
    require(tabs->OnMouseDown(host, D2D1::Point2F(mid0, y), false, 0u) && tabs->OnMouseMove(host, D2D1::Point2F(mid0 + 8.0f, y), 0u),
            "the drag starts on the selected tab");
    // The press focuses the control: its focus ring fades in (W5.4) before the frames are counted.
    TabsFrames(scene, 60u);

    // A move within the slot moves the dragged tab's picture, which repaints the strip and not the page; one that leaves the
    // picture where it is repaints nothing.
    require(DxUi::PageTransitionAccess::TabLiftedPictureBytes(*tabs) != 0u, "the drag holds the tab's picture");
    const uint64_t slotFullBefore = DxUi::Detail::Work().frame.paintRegionFull;
    PaintCount slotPagePaints{deep, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &slotPagePaints);
    require(tabs->OnMouseMove(host, D2D1::Point2F(mid0 + 10.0f, y), 0u), "a move within the slot is handled");
    TabsFrames(scene, 1u);
    require(slotPagePaints.paints == 0u && DxUi::Detail::Work().frame.paintRegionFull == slotFullBefore,
            "a drag move within the slot repaints the header band only, never the page");
    PaintCount tabPaints{tabs, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &tabPaints);
    require(tabs->OnMouseMove(host, D2D1::Point2F(mid0 + 10.0f, y + 1.0f), 0u), "a move across the strip is handled");
    TabsFrames(scene, 1u);
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    if (tabPaints.paints != 0u)
        std::cout << "  TabControl drag move within the slot: " << tabPaints.paints << " paints\n";
    require(tabPaints.paints == 0u, "a drag move that moves neither the slot nor the picture repaints nothing");

    PaintCount pagePaints{deep, 0u};
    const uint64_t fullBefore = DxUi::Detail::Work().frame.paintRegionFull;
    DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &pagePaints);
    require(tabs->OnMouseMove(host, D2D1::Point2F(mid1 + 2.0f, y), 0u), "a move past the neighbour's midpoint is handled");
    tabPaints.paints = 0u;
    TabsFrames(scene, 1u);
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    if (pagePaints.paints != 0u || DxUi::Detail::Work().frame.paintRegionFull != fullBefore)
        std::cout << "  TabControl drag slot change: page paints " << pagePaints.paints << ", whole-region frames "
                  << DxUi::Detail::Work().frame.paintRegionFull - fullBefore << '\n';
    require(pagePaints.paints == 0u && DxUi::Detail::Work().frame.paintRegionFull == fullBefore,
            "a slot change repaints the header band only, never the page under it");
    require(tabs->DebugGetTabRect(0u).left > tabs->DebugGetTabRect(1u).left && tabs->GetTabTitle(0u) == L"One",
            "the strip shows the new slot, the model is unchanged");

    // A DPI change ends the drag: the strip shows the original order, and the release drops nothing.
    Hr(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight, 144.0f), "W5.9 tab drag DPI change");
    require(tabs->DebugGetTabRect(0u).left < tabs->DebugGetTabRect(1u).left, "a DPI change shows the original order again");
    static_cast<void>(tabs->OnMouseUp(host, D2D1::Point2F(mid1 + 2.0f, y), false, 0u));
    require(tabs->GetTabTitle(0u) == L"One" && tabs->GetTabTitle(1u) == L"A much longer title", "the release after a DPI change drops nothing");
    return held;
}

// A motion begun from rest wakes the application for a frame and marks no region of its own: the first frame repaints what the
// change itself declared (the mover), not the whole view, and a control far from the mover is not painted. The motion's later
// frames and its landing are unchanged: the value lands and the view asks for nothing again. A wake whose tick declares
// nothing (one tick asked of a settled control) ticks and paints nothing.
inline bool TestMotionFromRestRepaintsTheMoverOnly(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  motion from rest: " << what << '\n';
            held = false;
        }
    };
    // A view of kTabsWidth by kTabsHeight with `make`'s controls, settled and presented, asking for nothing.
    const auto build = [&](Scene& scene, auto&& make)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "motion from rest graphics");
        scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
        Hr(ControlMotionCatalog::View(scene).Attach(std::move(graphics), StoppedTestClock()), "motion from rest attach");
        ControlMotionCatalog::SetReducedMotion(scene, false);
        auto root = std::make_unique<DxUi::Panel>();
        make(*root);
        ControlMotionCatalog::View(scene).Controls().SetRoot(std::move(root));
        Hr(ControlMotionCatalog::View(scene).Prepare(kTabsWidth, kTabsHeight), "motion from rest prepare");
        static_cast<void>(ControlMotionCatalog::View(scene).AdvanceAnimation(scene.clockMs));
        TabsFrames(scene, 60u);
    };
    const auto idle = [](Scene& scene) noexcept
    { return ControlMotionCatalog::View(scene).GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None; };
    // From rest, `change` starts a motion; the first frame after it, then the frames until it lands.
    const auto fromRest = [&](const char* name, Scene& scene, const DxUi::Control& distant, auto&& change, auto&& landed)
    {
        require(idle(scene), "the settled view asks for nothing before the change");
        change();
        require(! idle(scene), "the change asks the application for frames");
        PaintCount farPaints{&distant, 0u};
        const uint64_t fullBefore   = DxUi::Detail::Work().frame.paintRegionFull;
        const uint64_t pixelsBefore = DxUi::Detail::Work().frame.pixelsPainted;
        DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &farPaints);
        TabsFrames(scene, 1u);
        const uint64_t firstFull   = DxUi::Detail::Work().frame.paintRegionFull - fullBefore;
        const uint64_t firstPixels = DxUi::Detail::Work().frame.pixelsPainted - pixelsBefore;
        const size_t firstFar      = farPaints.paints;
        farPaints.paints           = 0u;
        TabsFrames(scene, 60u);
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        std::cout << "  " << name << " from rest: first frame whole-region frames " << firstFull << ", pixels " << firstPixels << " of "
                  << kTabsWidth * kTabsHeight << ", far control paints " << firstFar << "; later frames whole-region frames "
                  << DxUi::Detail::Work().frame.paintRegionFull - fullBefore - firstFull << ", far control paints " << farPaints.paints << '\n';
        require(firstFull == 0u && firstPixels < uint64_t{kTabsWidth} * kTabsHeight, "the first frame is not a whole-region frame");
        require(firstFar == 0u, "the first frame does not paint a control far from the mover");
        require(DxUi::Detail::Work().frame.paintRegionFull == fullBefore + firstFull && farPaints.paints == 0u, "the later frames repaint the mover only");
        require(landed(), "the motion lands on its value");
        require(idle(scene), "the landed motion asks for nothing again");
    };

    // A TabControl's selection slide (SetSelectedIndex), the header band and its page beside a control outside the tab control.
    {
        Scene scene;
        DxUi::TabControl* tabs = nullptr;
        DxUi::Button* distant  = nullptr;
        build(scene,
              [&](DxUi::Panel& root)
        {
            tabs = root.AddChild<DxUi::TabControl>();
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"A much longer title"));
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Six"));
            // Under half the view: a region over half of it is repainted whole by rule (PaintExtentAccess), whatever asked.
            tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kTabsWidth), 56.0f));
            distant = root.AddChild<DxUi::Button>(L"Far");
            distant->SetBounds(D2D1::RectF(220.0f, 80.0f, 380.0f, 110.0f));
        });
        scene.control = tabs;
        fromRest("TabControl selection slide",
                 scene,
                 *distant,
                 [&] { tabs->SetSelectedIndex(2u); },
                 [&]
        {
            const D2D1_RECT_F indicator = tabs->DebugGetSelectionIndicatorRect();
            const D2D1_RECT_F tab2      = tabs->DebugGetTabRect(2u);
            return std::fabs(indicator.left - tab2.left) <= 1e-3f && std::fabs(indicator.right - tab2.right) <= 1e-3f;
        });
    }
    // A Button's hover fade in and out, beside a far button.
    {
        Scene scene;
        DxUi::Button* mover   = nullptr;
        DxUi::Button* distant = nullptr;
        build(scene,
              [&](DxUi::Panel& root)
        {
            mover = root.AddChild<DxUi::Button>(L"Near");
            mover->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
            distant = root.AddChild<DxUi::Button>(L"Far");
            distant->SetBounds(D2D1::RectF(220.0f, 80.0f, 380.0f, 110.0f));
        });
        scene.control = mover;
        scene.centre  = D2D1::Point2F(90.0f, 28.0f);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        const auto landedNear                     = [&]
        {
            const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*mover);
            return started && (started->scalar == nullptr || started->scalar->IsAtRest());
        };
        // Not a focus ring fade: a focus change itself repaints the whole view (ControlHost::SetFocusControl), with or without
        // motion, on both hosts.
        fromRest("Button hover fade", scene, *distant, [&] { ControlMotionCatalog::Hover(scene, true); }, landedNear);
        require(mover->IsHovered(), "the button is hovered");
        probe.Clear();
        fromRest("Button hover fade out", scene, *distant, [&] { ControlMotionCatalog::Hover(scene, false); }, landedNear);
        require(! mover->IsHovered(), "the button is no longer hovered");
        DxUi::Detail::InstallMotionProbe(previous);

        // A wake whose tick declares nothing: one tick asked of the settled far button runs, and nothing is painted.
        require(idle(scene), "the settled view asks for nothing before the single tick");
        DxUi::MotionScheduleAccess::RequestOnce(ControlMotionCatalog::View(scene).Controls(), *distant);
        require(! idle(scene), "one tick asked of a settled control asks the application for a frame");
        const uint64_t ticksBefore  = DxUi::Detail::Work().frame.tickCalls;
        const uint64_t fullBefore   = DxUi::Detail::Work().frame.paintRegionFull;
        const uint64_t pixelsBefore = DxUi::Detail::Work().frame.pixelsPainted;
        TabsFrames(scene, 1u);
        const uint64_t pixels = DxUi::Detail::Work().frame.pixelsPainted - pixelsBefore;
        std::cout << "  single tick from rest: ticks " << DxUi::Detail::Work().frame.tickCalls - ticksBefore << ", whole-region frames "
                  << DxUi::Detail::Work().frame.paintRegionFull - fullBefore << ", pixels " << pixels << '\n';
        require(DxUi::Detail::Work().frame.tickCalls > ticksBefore, "the frame after the wake runs the tick");
        require(DxUi::Detail::Work().frame.paintRegionFull == fullBefore && pixels == 0u, "a tick that declares nothing paints nothing");
        require(idle(scene), "after the single tick the view asks for nothing again");
    }
    return held;
}

// W5.4, the TabControl's page change: a curve.page cross-fade of the page area, from a picture of the page that leaves (the
// PageHost's snapshot mechanism) to the page that arrives, painted live.
[[nodiscard]] inline size_t StartsUnder(const DxUi::Detail::MotionProbe& probe, const DxUi::Control& control, MotionToken token, bool landed = false) noexcept
{
    size_t count = 0u;
    for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
        count += probe.starts[index].control == &control && probe.starts[index].landed == landed && probe.starts[index].token == token ? 1u : 0u;
    return count;
}

// A Grid model of 4 columns and many rows that counts the cells the Grid asks for.
class CountingGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 1'000u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 4u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = std::wstring(1u, static_cast<wchar_t>(L'a' + columnIndex));
        column.title    = column.id;
        column.widthDip = 200.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        ++cells;
        outCell.kind = DxUi::GridCellKind::Text;
        outCell.text = L"Cell";
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 1'000u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
    mutable size_t cells = 0u;
};

struct PageFadeScene final
{
    PageFadeScene()                                = default;
    PageFadeScene(const PageFadeScene&)            = delete;
    PageFadeScene& operator=(const PageFadeScene&) = delete;
    PageFadeScene(PageFadeScene&&)                 = delete;
    PageFadeScene& operator=(PageFadeScene&&)      = delete;
    ~PageFadeScene()                               = default;

    Scene scene;
    DxUi::TabControl* tabs = nullptr;
    std::array<DxUi::Panel*, 3u> pages{};
    std::array<DxUi::Button*, 3u> buttons{};
    // The view is larger than the control, so a frame of the page area alone stays a region (above half the view a frame
    // repaints all of it).
    uint32_t width      = 2u * kTabsWidth;
    uint32_t height     = 4u * kTabsHeight;
    float dpi           = 96.0f;
    float controlWidth  = static_cast<float>(kTabsWidth);
    float controlHeight = static_cast<float>(kTabsHeight);
};

inline void PageFadeFrames(PageFadeScene& fade, size_t count)
{
    for (size_t frame = 0u; frame < count; ++frame)
    {
        fade.scene.clockMs += 16u;
        static_cast<void>(ControlMotionCatalog::View(fade.scene).AdvanceAnimation(fade.scene.clockMs));
        if (FAILED(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi)))
            Check(false, "W5.4 tab page change frame");
    }
}

inline void BuildPageFade(PageFadeScene& fade, GraphicsFixture& gpu)
{
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 tab page change graphics");
    fade.scene.port = std::make_unique<ControlMotionCatalog::EmbeddedCatalogPort>();
    Hr(ControlMotionCatalog::View(fade.scene).Attach(std::move(graphics), StoppedTestClock()), "W5.4 tab page change attach");
    ControlMotionCatalog::SetReducedMotion(fade.scene, false);
    auto root          = std::make_unique<DxUi::Panel>();
    fade.tabs          = root->AddChild<DxUi::TabControl>();
    fade.scene.control = fade.tabs;
    for (size_t index = 0u; index < fade.buttons.size(); ++index)
    {
        auto* const page    = fade.tabs->AddTab<DxUi::Panel>(std::wstring(L"Tab ") + std::to_wstring(index));
        fade.pages[index]   = page;
        fade.buttons[index] = page->AddChild<DxUi::Button>(std::wstring(L"Page ") + std::to_wstring(index));
        fade.buttons[index]->SetBounds(D2D1::RectF(20.0f, 50.0f, 160.0f, 80.0f));
    }
    fade.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, fade.controlWidth, fade.controlHeight));
    ControlMotionCatalog::View(fade.scene).Controls().SetRoot(std::move(root));
    Hr(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi), "W5.4 tab page change prepare");
    static_cast<void>(ControlMotionCatalog::View(fade.scene).AdvanceAnimation(fade.scene.clockMs));
    PageFadeFrames(fade, 60u);
}

// The frames a page change asks for at 60 Hz until the view is idle, the pixels they repaint, the incoming page's paints and
// the snapshot bytes it makes.
struct PageChangeCost final
{
    size_t frames               = 0u;
    uint64_t pixels             = 0u;
    uint64_t largestPixels      = 0u;
    size_t wholeViewFrames      = 0u;
    size_t incomingPaints       = 0u;
    size_t outgoingPaints       = 0u;
    uint64_t snapshotBytes      = 0u;
    size_t fadeFrames           = 0u; // frames whose region reaches the page area below the header strip's reach
    uint64_t smallestFadePixels = 0u;
    bool regionInsideControl    = true;
};

inline PageChangeCost MeasurePageChange(PageFadeScene& fade, size_t to, size_t from)
{
    PageChangeCost cost;
    DxUi::ControlHost& host    = ControlMotionCatalog::View(fade.scene).Controls();
    const uint64_t bytesBefore = DxUi::Detail::Work().memory.pageSnapshotBytes;
    struct TwoPaintCounts final
    {
        PaintCount incoming;
        PaintCount outgoing;
        static void Observe(const DxUi::Control& control, void* context) noexcept
        {
            auto* const counts = static_cast<TwoPaintCounts*>(context);
            PaintCount::Observe(control, &counts->incoming);
            PaintCount::Observe(control, &counts->outgoing);
        }
    };
    TwoPaintCounts counts{PaintCount{fade.buttons[to], 0u}, PaintCount{fade.buttons[from], 0u}};
    fade.tabs->SetSelectedIndex(to);
    cost.snapshotBytes = DxUi::Detail::Work().memory.pageSnapshotBytes - bytesBefore;
    // The change's own frame (the control's repaint, as before), then every frame the view asks for.
    Hr(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi), "W5.4 tab page change frame");
    const float scale = fade.dpi / 96.0f;
    const D2D1_RECT_F area{0.0f, 32.0f, fade.controlWidth, fade.controlHeight};
    for (size_t step = 0u; step < 120u; ++step)
    {
        fade.scene.clockMs += 16u;
        const bool more = ControlMotionCatalog::View(fade.scene).AdvanceAnimation(fade.scene.clockMs).kind != DxUi::EmbeddedAnimationRequest::Kind::None;
        const DxUi::PaintExtentAccess::PendingRegion region = DxUi::PaintExtentAccess::PendingRegionForTest(host);
        if (region.pixels == 0u && ! region.full && ! more)
            break;
        ++cost.frames;
        cost.pixels += region.pixels;
        cost.largestPixels = (std::max)(cost.largestPixels, region.pixels);
        cost.wholeViewFrames += region.full ? 1u : 0u;
        if (region.full || region.box.left < 0 || region.box.top < 0 || region.box.right > static_cast<LONG>(std::ceil(area.right * scale)) ||
            region.box.bottom > static_cast<LONG>(std::ceil(area.bottom * scale)))
            cost.regionInsideControl = false;
        // The chrome's strip reaches 16 DIP below the strip at most (its attach fill and focus reach); a frame below it repaints the page area.
        if (region.box.bottom > static_cast<LONG>(std::ceil((area.top + 16.0f) * scale)))
        {
            cost.smallestFadePixels = cost.fadeFrames == 0u ? region.pixels : (std::min)(cost.smallestFadePixels, region.pixels);
            ++cost.fadeFrames;
        }
        DxUi::Detail::SetPaintObserverForTest(&TwoPaintCounts::Observe, &counts);
        Hr(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi), "W5.4 tab page change frame");
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    }
    cost.incomingPaints = counts.incoming.paints;
    cost.outgoingPaints = counts.outgoing.paints;
    return cost;
}

inline void PrintPageChangeCost(const char* what, const PageChangeCost& cost)
{
    std::cout << "  TabControl page change cost (" << what << "): " << cost.frames << " frames after the change's own, " << cost.pixels << " px repainted ("
              << cost.largestPixels << " px at most per frame, " << cost.wholeViewFrames << " whole-view frames, " << cost.fadeFrames
              << " reaching the page area, " << cost.smallestFadePixels << " px at least there), incoming page painted " << cost.incomingPaints
              << " times, outgoing " << cost.outgoingPaints << ", snapshot bytes " << cost.snapshotBytes << '\n';
}

inline bool TestTabControlPageChangeCrossFades(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl page change: " << what << '\n';
            held = false;
        }
    };
    PageFadeScene fade;
    BuildPageFade(fade, gpu);
    DxUi::TabControl& tabs  = *fade.tabs;
    DxUi::ControlHost& host = ControlMotionCatalog::View(fade.scene).Controls();
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    // The state changes at once: the selection, the pages' hidden state, hit testing; one curve.page start after the chrome's.
    tabs.SetSelectedIndex(1u);
    const DxUi::Control* const hit = host.DebugHitTestControl(D2D1::Point2F(90.0f, 65.0f));
    require(tabs.GetSelectedIndex() == std::optional<size_t>{1u} && tabs.GetSelectedPage() == fade.pages[1] && fade.pages[1]->IsVisible() &&
                ! fade.pages[0]->IsVisible(),
            "the selection and the pages' hidden state change at once");
    require(hit == fade.buttons[1], "hit testing reaches the page that arrives at once");
    require(StartsUnder(probe, tabs, MotionToken::CurvePage) == 1u && StartsUnder(probe, tabs, MotionToken::SpringSpatial) == 1u,
            "one curve.page start (the page area) beside the chrome's spring.spatial start");
    const DxUi::Detail::MotionProbe::Start* const chrome = probe.FirstFor(tabs);
    require(chrome && chrome->token == MotionToken::SpringSpatial, "the chrome's start comes first");
    const DxUi::Detail::MotionProbe::Start* const page = LastStart(probe, tabs, MotionToken::CurvePage);
    require(page && page->scalar && page->scalar->Sample(page->nowUs).value == 0.0f && page->scalar->Target() == 1.0f, "the fade runs from 0 to 1");
    PageFadeFrames(fade, 60u);
    require(probe.FirstFor(tabs) && probe.FirstFor(tabs)->scalar == nullptr, "the motion block (and the picture in it) is released once the fade has landed");

    // The cost: frames, pixels, paints of the incoming page, the picture's bytes.
    const PageChangeCost cost = MeasurePageChange(fade, 2u, 1u);
    PrintPageChangeCost("400x120 at 100%", cost);
    require(cost.snapshotBytes == 400u * 88u * 4u, "the picture covers the content rectangle at device scale");
    // A fade frame repaints the content rectangle it declares (400 x 88 px); the chrome's strip, moving at the same time,
    // declares its own band, which touches it, so the two merge into the control's bounds (400 x 120 px): never the view.
    require(cost.regionInsideControl && cost.wholeViewFrames == 0u && cost.fadeFrames >= 10u && cost.fadeFrames <= 20u &&
                cost.smallestFadePixels >= 400u * 88u && cost.largestPixels <= 400u * 120u,
            "a frame of the fade repaints the content rectangle and nothing else, declared");
    require(cost.outgoingPaints == 0u, "the page that leaves is never painted live during the fade");
    require(cost.incomingPaints >= 10u && cost.incomingPaints <= cost.frames + 1u, "the page that arrives is painted once per frame of the fade");

    // Reduced motion: as before, at once, one landing and no start, no picture and no tick.
    ControlMotionCatalog::SetReducedMotion(fade.scene, true);
    PageFadeFrames(fade, 10u);
    probe.Clear();
    const uint64_t bytesBefore = DxUi::Detail::Work().memory.pageSnapshotBytes;
    tabs.SetSelectedIndex(0u);
    require(StartsUnder(probe, tabs, MotionToken::CurvePage) == 0u && StartsUnder(probe, tabs, MotionToken::CurvePage, true) == 1u,
            "reduced motion: no start and one landing");
    require(DxUi::Detail::Work().memory.pageSnapshotBytes == bytesBefore, "reduced motion: no picture is made");
    const PageChangeCost reduced = MeasurePageChange(fade, 1u, 0u);
    PrintPageChangeCost("reduced motion", reduced);
    require(reduced.frames == 0u && reduced.snapshotBytes == 0u, "reduced motion: no frame after the change's own");
    ControlMotionCatalog::SetReducedMotion(fade.scene, false);
    PageFadeFrames(fade, 10u);

    // Over the budget the page changes at once (a hidden page is never painted live).
    DxUi::Detail::SetPageSnapshotBudgetForTest(1'000u);
    probe.Clear();
    tabs.SetSelectedIndex(0u);
    require(StartsUnder(probe, tabs, MotionToken::CurvePage) == 0u && StartsUnder(probe, tabs, MotionToken::CurvePage, true) == 1u,
            "a picture over the budget lands the change at once");
    DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt);
    PageFadeFrames(fade, 60u);

    // A second change under a fade (held Ctrl+Tab): its picture is what the fade shows, one picture held, one start each.
    probe.Clear();
    tabs.SetSelectedIndex(1u);
    PageFadeFrames(fade, 3u);
    const uint64_t secondBefore = DxUi::Detail::Work().memory.pageSnapshotBytes;
    tabs.SetSelectedIndex(2u);
    require(DxUi::Detail::Work().memory.pageSnapshotBytes - secondBefore == 400u * 88u * 4u, "a change under a fade makes one picture of what the fade shows");
    require(StartsUnder(probe, tabs, MotionToken::CurvePage) == 2u, "each change starts the fade once");
    const PageChangeCost second = MeasurePageChange(fade, 0u, 2u);
    PrintPageChangeCost("a third change under the second's fade", second);
    require(second.outgoingPaints == 0u && second.regionInsideControl && second.wholeViewFrames == 0u && second.largestPixels <= 400u * 120u,
            "the fade after a change under a fade repaints the content rectangle alone");
    PageFadeFrames(fade, 60u);

    // Under a fade each of these lands it and releases its picture: a structural change at once, a DPI or theme change at the
    // frame that sees it (the paint compares the picture's DPI, device and theme with the frame's). The block then goes at the
    // next tick once the chrome rests too, and nothing ticks afterwards.
    const auto landsUnderFadeThen = [&](size_t to, bool atOnce, auto&& change, auto&& after, const char* what)
    {
        PageFadeFrames(fade, 60u);
        probe.Clear();
        tabs.SetSelectedIndex(to);
        const DxUi::Detail::MotionProbe::Start* const fading = LastStart(probe, tabs, MotionToken::CurvePage);
        if (! fading || ! fading->scalar)
        {
            require(false, "a page change starts the fade");
            return;
        }
        PageFadeFrames(fade, 2u);
        change();
        if (! atOnce)
            PageFadeFrames(fade, 2u);
        require(! fading->scalar || fading->scalar->IsAtRest(), what);
        if (StartsUnder(probe, tabs, MotionToken::CurvePage, true) != 1u)
            std::cout << "  (" << what << ": " << StartsUnder(probe, tabs, MotionToken::CurvePage, true) << " landings)\n";
        require(StartsUnder(probe, tabs, MotionToken::CurvePage, true) == 1u, "one landing of the page area is recorded");
        // A hidden control is not ticked: its block (the picture already released) goes once it is shown again.
        after();
        for (size_t frame = 0u; fading->scalar && frame < 60u; ++frame)
            PageFadeFrames(fade, 1u);
        if (fading->scalar)
            std::cout << "  (" << what << ": the block is held)\n";
        require(fading->scalar == nullptr, "the motion block (and the picture in it) is released");
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        PageFadeFrames(fade, 10u);
        require(DxUi::Detail::Work().frame.tickCalls == ticks, "no frame is asked for after it");
    };
    const auto landsUnderFade = [&](size_t to, bool atOnce, auto&& change, const char* what) { landsUnderFadeThen(to, atOnce, change, [] {}, what); };
    landsUnderFade(1u, true, [&] { tabs.SetTabTitle(0u, L"Renamed"); }, "a tab retitled under a fade lands it (a structural change, as a reorder)");
    landsUnderFade(0u, true, [&] { tabs.SetTabVisible(2u, false); }, "a tab hidden under a fade lands it");
    tabs.SetTabVisible(2u, true);
    landsUnderFade(1u, true, [&] { tabs.RemoveTab(2u); }, "a tab removed under a fade lands it");
    static_cast<void>(tabs.AddTab<DxUi::Panel>(L"Again"));
    landsUnderFade(0u, true, [&] { tabs.SetEnabled(false); }, "a disabled tab control lands its fade");
    tabs.SetEnabled(true);
    landsUnderFadeThen(1u, true, [&] { tabs.SetVisible(false); }, [&] { tabs.SetVisible(true); }, "a hidden tab control lands its fade");
    // W10.1, a guard: a hidden embedded VIEW lands it too, and holds no picture.
    landsUnderFadeThen(0u,
                       true,
                       [&]
    {
        require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) > 0u, "W10.1: the fade holds its picture before the view is hidden");
        ControlMotionCatalog::View(fade.scene).SetVisible(false);
        require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 0u, "W10.1: a hidden embedded view holds 0 bytes of the page change's picture");
    },
                       [&] { ControlMotionCatalog::View(fade.scene).SetVisible(true); },
                       "a hidden embedded view lands the fade");
    tabs.SetSelectedIndex(1u); // the cases below change from page 1, as before this one
    landsUnderFade(
        0u, true, [&] { tabs.SetBounds(D2D1::RectF(0.0f, 0.0f, fade.controlWidth - 40.0f, fade.controlHeight)); }, "a size change under a fade lands it");
    landsUnderFade(1u, false, [&] { fade.dpi = 144.0f; }, "a DPI change under a fade lands it");
    fade.dpi = 96.0f;
    landsUnderFade(0u, false, [&] {
        host.SetTheme(ControlMotionCatalog::MakeCatalogTheme(ControlMotionCatalog::CatalogTheme::Dark, false));
    }, "a theme change under a fade lands it");
    // Detached under a fade: it lands (the host change), then the control is destroyed with its block; the probe is not read
    // after that (it forgets a block only when the control releases it), and the view asks for nothing.
    PageFadeFrames(fade, 60u);
    probe.Clear();
    tabs.SetSelectedIndex(1u);
    const DxUi::Detail::MotionProbe::Start* const detached = LastStart(probe, tabs, MotionToken::CurvePage);
    PageFadeFrames(fade, 2u);
    std::unique_ptr<DxUi::Control> taken = host.GetRoot() ? static_cast<DxUi::Panel*>(host.GetRoot())->TakeChild(0u) : nullptr;
    require(taken.get() == &tabs && detached && (! detached->scalar || detached->scalar->IsAtRest()), "a tab control detached under a fade lands it");
    probe.Clear();
    taken.reset();
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    PageFadeFrames(fade, 10u);
    require(DxUi::Detail::Work().frame.tickCalls == ticks, "no frame is asked for after a tab control detached and destroyed under a fade");
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// The two forms of reduced motion over a page change (W5.14), selected by the theme.
inline bool TestTabControlPageChangeUnderTheReducedForms(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl page change, reduced forms: " << what << '\n';
            held = false;
        }
    };
    PageFadeScene fade;
    BuildPageFade(fade, gpu);
    DxUi::TabControl& tabs  = *fade.tabs;
    DxUi::ControlHost& host = ControlMotionCatalog::View(fade.scene).Controls();
    const auto setTheme     = [&](bool reduced, DxUi::MotionMode form)
    {
        DxUi::ThemePalette theme = host.GetTheme();
        theme.reducedMotion      = reduced;
        theme.reducedMotionForm  = form;
        host.SetTheme(theme);
    };
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);

    // Reduce: one curve.fade start of the page area; the chrome, a movement, lands.
    setTheme(true, DxUi::MotionMode::Reduce);
    PageFadeFrames(fade, 10u);
    probe.Clear();
    tabs.SetSelectedIndex(1u);
    require(StartsUnder(probe, tabs, MotionToken::CurveFade) == 1u && StartsUnder(probe, tabs, MotionToken::CurvePage) == 0u &&
                StartsUnder(probe, tabs, MotionToken::SpringSpatial) == 0u,
            "Reduce: one curve.fade start, no curve.page and no spring.spatial start");
    require(StartsUnder(probe, tabs, MotionToken::SpringSpatial, true) == 1u, "Reduce: the selected tab's chrome lands at once");
    const DxUi::Detail::MotionProbe::Start* const started = LastStart(probe, tabs, MotionToken::CurveFade);
    DxUi::Detail::MotionValue reference(0.0f, MotionToken::CurveFade);
    reference.Retarget(1.0f, started ? started->nowUs : 0u, DxUi::MotionPolicy{false});
    // The first tick of a view that was idle sets the baseline of its timeline and passes no time.
    const uint64_t startMs = fade.scene.clockMs;
    static_cast<void>(ControlMotionCatalog::View(fade.scene).AdvanceAnimation(startMs));
    float worst       = 0.0f;
    uint64_t landedMs = 0u;
    size_t moving     = 0u;
    for (size_t step = 0u; step < 60u && landedMs == 0u && started && started->scalar; ++step)
    {
        PageFadeFrames(fade, 1u);
        if (DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 0u)
            landedMs = fade.scene.clockMs - startMs;
        else if (started->scalar)
        {
            const uint64_t nowUs = DxUi::Detail::AnimationClockUs(host.GetAnimationTickMs());
            worst                = (std::max)(worst, std::fabs(started->scalar->Sample(nowUs).value - reference.SampleAt(nowUs).value));
            ++moving;
        }
    }
    std::cout << "  TabControl page change under Reduce: landed at " << landedMs << " ms, " << moving << " moving frames, |progress - curve.fade| <= " << worst
              << '\n';
    require(landedMs >= 140u && landedMs <= 156u && moving >= 2u && worst <= 1e-5f, "Reduce: the fade follows curve.fade and lands at 140 ms plus one tick");
    PageFadeFrames(fade, 10u);

    const PageChangeCost cost = MeasurePageChange(fade, 2u, 1u);
    PrintPageChangeCost("Reduce", cost);
    require(cost.snapshotBytes == 400u * 88u * 4u && cost.outgoingPaints == 0u, "Reduce: one picture of the page that leaves, which is not painted live");
    require(cost.incomingPaints >= 8u && cost.incomingPaints <= cost.frames + 1u, "Reduce: the page that arrives is painted live in the frames of the fade");
    require(cost.frames >= 8u && cost.frames <= 10u && cost.regionInsideControl && cost.wholeViewFrames == 0u && cost.largestPixels <= 400u * 88u,
            "Reduce: at most ceil(140 / 16) + 1 frames, each of the content rectangle alone");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    PageFadeFrames(fade, 10u);
    require(DxUi::Detail::Work().frame.tickCalls == ticks, "Reduce: 0 ticks after the landing");

    // The reasons that are not reduced motion land the change as before.
    probe.Clear();
    tabs.SetEnabled(false);
    tabs.SetSelectedIndex(0u);
    require(StartsUnder(probe, tabs, MotionToken::CurveFade) == 0u && DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 0u,
            "Reduce: a disabled tab control changes its page at once");
    tabs.SetEnabled(true);
    PageFadeFrames(fade, 10u);

    // A change under a fade pictures what the fade shows and starts curve.fade again.
    probe.Clear();
    tabs.SetSelectedIndex(1u);
    PageFadeFrames(fade, 3u);
    const uint64_t secondBefore = DxUi::Detail::Work().memory.pageSnapshotBytes;
    tabs.SetSelectedIndex(2u);
    require(DxUi::Detail::Work().memory.pageSnapshotBytes - secondBefore == 400u * 88u * 4u && StartsUnder(probe, tabs, MotionToken::CurveFade) == 2u,
            "Reduce: a change under a fade makes one picture and one curve.fade start");
    PageFadeFrames(fade, 3u);

    // The theme turns to Remove under a cross-fade: it lands at the next tick, its picture released.
    require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) != 0u, "Reduce: the second fade is in flight");
    setTheme(true, DxUi::MotionMode::Remove);
    PageFadeFrames(fade, 1u);
    require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 0u, "a turn to Remove lands the fade at the next tick");
    PageFadeFrames(fade, 10u);

    // Remove: at once, one landing, no picture, no frame.
    probe.Clear();
    const PageChangeCost removed = MeasurePageChange(fade, 1u, 2u);
    PrintPageChangeCost("Remove", removed);
    require(StartsUnder(probe, tabs, MotionToken::CurveFade) == 0u && StartsUnder(probe, tabs, MotionToken::CurvePage) == 0u &&
                StartsUnder(probe, tabs, MotionToken::CurvePage, true) == 1u && removed.frames == 0u && removed.snapshotBytes == 0u,
            "Remove: one landing, no start, no picture and no frame");

    // A full-motion fade (curve.page) when the theme turns to Reduce lands at the next tick, as a PageHost's slide.
    setTheme(false, DxUi::MotionMode::Remove);
    PageFadeFrames(fade, 10u);
    tabs.SetSelectedIndex(0u);
    PageFadeFrames(fade, 2u);
    require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) != 0u, "a full-motion fade is in flight");
    setTheme(true, DxUi::MotionMode::Reduce);
    PageFadeFrames(fade, 1u);
    require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 0u, "a turn to Reduce lands the full-motion fade at the next tick");

    // High Contrast follows the form too: the fade mixes two pictures.
    host.SetTheme(ControlMotionCatalog::MakeCatalogTheme(ControlMotionCatalog::CatalogTheme::HighContrast, true));
    setTheme(true, DxUi::MotionMode::Reduce);
    PageFadeFrames(fade, 10u);
    probe.Clear();
    tabs.SetSelectedIndex(1u);
    require(StartsUnder(probe, tabs, MotionToken::CurveFade) == 1u, "Reduce in High Contrast: the page change fades");
    PageFadeFrames(fade, 1u);
    require(DxUi::PageTransitionAccess::TabPagePictureBytes(tabs) == 400u * 88u * 4u, "Reduce in High Contrast: the picture is held after a frame");
    PageFadeFrames(fade, 20u);
    require(MeasurePageChange(fade, 2u, 1u).incomingPaints >= 8u, "Reduce in High Contrast: the page that arrives is painted live");
    PageFadeFrames(fade, 20u);
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// The page fade between a turn to Reduce and the next tick, over the budget, not seen, and beside the strip's movements.
inline bool TestTabControlPageChangeAroundReduce(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl page change around Reduce: " << what << '\n';
            held = false;
        }
    };
    const auto setTheme = [](DxUi::ControlHost& host, bool reduced)
    {
        DxUi::ThemePalette theme = host.GetTheme();
        theme.reducedMotion      = reduced;
        theme.reducedMotionForm  = DxUi::MotionMode::Reduce;
        host.SetTheme(theme);
    };
    const auto bytes  = [](const PageFadeScene& fade) { return DxUi::PageTransitionAccess::TabPagePictureBytes(*fade.tabs); };
    const auto pixels = [](PageFadeScene& fade)
    {
        Hr(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi), "W5.14 tab page change frame");
        DxUi::WindowHostBitmapCapture surface;
        Hr(ControlMotionCatalog::View(fade.scene).DebugReadSurfaceForTest(surface), "W5.14 tab page change surface read");
        return std::move(surface.bgraPixels);
    };
    // Milliseconds until the picture is released (0 when it is not within a second).
    const auto landing = [&](PageFadeScene& fade) -> uint64_t
    {
        for (uint64_t elapsed = 10u; elapsed <= 1000u; elapsed += 10u)
        {
            fade.scene.clockMs += 10u;
            static_cast<void>(ControlMotionCatalog::View(fade.scene).AdvanceAnimation(fade.scene.clockMs));
            Hr(ControlMotionCatalog::View(fade.scene).Prepare(fade.width, fade.height, fade.dpi), "W5.14 tab page change frame");
            if (bytes(fade) == 0u)
                return elapsed;
        }
        return 0u;
    };
    const auto asks = [](PageFadeScene& fade)
    { return ControlMotionCatalog::View(fade.scene).GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None; };
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
    constexpr uint64_t kPicture               = 400u * 88u * 4u;
    {
        // A curve.page fade in flight, the theme turns to Reduce, the selection changes before any tick.
        PageFadeScene fade;
        BuildPageFade(fade, gpu);
        DxUi::ControlHost& host = ControlMotionCatalog::View(fade.scene).Controls();
        fade.tabs->SetSelectedIndex(1u);
        PageFadeFrames(fade, 3u);
        require(bytes(fade) == kPicture, "a full-motion fade is in flight");
        const std::vector<uint8_t> before = pixels(fade);
        setTheme(host, true);
        probe.Clear();
        const uint64_t made = DxUi::Detail::Work().memory.pageSnapshotBytes;
        fade.tabs->SetSelectedIndex(2u);
        require(DxUi::Detail::Work().memory.pageSnapshotBytes - made == kPicture && bytes(fade) == kPicture,
                "after the turn: one picture is made and one is held");
        require(StartsUnder(probe, *fade.tabs, MotionToken::CurveFade) == 1u && StartsUnder(probe, *fade.tabs, MotionToken::CurvePage) == 0u,
                "after the turn: one curve.fade start");
        const std::vector<uint8_t> after = pixels(fade);
        int largest                      = 0;
        size_t unlikeRest                = 0u;
        PageFadeFrames(fade, 30u);
        const std::vector<uint8_t> rest = pixels(fade);
        // Below the 16 DIP the strip's chrome reaches into the page area: the chrome, a movement, lands with the change.
        for (size_t row = 48u; row < 120u; ++row)
            for (size_t offset = row * fade.width * 4u; offset < (row * fade.width + 400u) * 4u; ++offset)
            {
                largest = (std::max)(largest, std::abs(static_cast<int>(before[offset]) - static_cast<int>(after[offset])));
                unlikeRest += before[offset] != rest[offset] ? 1u : 0u;
            }
        std::cout << "  TabControl after a turn to Reduce: the page area changes by at most " << largest << " levels\n";
        require(largest <= 2 && unlikeRest != 0u, "after the turn: the first frame shows what the first fade showed");
        require(bytes(fade) == 0u && ! asks(fade), "after the turn: nothing is held or asked once it has landed");
        // The same again, for the time it takes.
        setTheme(host, false);
        PageFadeFrames(fade, 10u);
        fade.tabs->SetSelectedIndex(0u);
        PageFadeFrames(fade, 3u);
        setTheme(host, true);
        fade.tabs->SetSelectedIndex(1u);
        const uint64_t landed = landing(fade);
        require(landed == 140u, "after the turn: the cross-fade lands 140 ms after the change");
    }
    {
        // Over the snapshot budget the page changes at once.
        PageFadeScene fade;
        BuildPageFade(fade, gpu);
        setTheme(ControlMotionCatalog::View(fade.scene).Controls(), true);
        PageFadeFrames(fade, 10u);
        DxUi::Detail::SetPageSnapshotBudgetForTest(1000u);
        const auto budget = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
        probe.Clear();
        const uint64_t made = DxUi::Detail::Work().memory.pageSnapshotBytes;
        fade.tabs->SetSelectedIndex(1u);
        require(bytes(fade) == 0u && DxUi::Detail::Work().memory.pageSnapshotBytes == made, "over the budget: no picture is made or held");
        require(StartsUnder(probe, *fade.tabs, MotionToken::CurveFade) == 0u && StartsUnder(probe, *fade.tabs, MotionToken::CurveFade, true) == 1u &&
                    fade.pages[1]->IsVisible(),
                "over the budget: the page lands at once");
        require(! asks(fade), "over the budget: no tick is asked");
    }
    // Not shown (itself, an ancestor or its view hidden, its view of no size) under both forms, or not painted yet: at once, with no
    // picture and no tick.
    enum class How : uint8_t
    {
        Hidden,
        AncestorHidden,
        ViewHidden,
        ViewEmpty,
        NotPainted,
    };
    struct Case
    {
        How how;
        bool reduced;
    };
    for (const auto [how, reduced] : {Case{How::Hidden, true},
                                      Case{How::Hidden, false},
                                      Case{How::AncestorHidden, true},
                                      Case{How::AncestorHidden, false},
                                      Case{How::ViewHidden, true},
                                      Case{How::ViewHidden, false},
                                      Case{How::ViewEmpty, true},
                                      Case{How::ViewEmpty, false},
                                      Case{How::NotPainted, true}})
    {
        PageFadeScene fade;
        BuildPageFade(fade, gpu);
        auto& view = ControlMotionCatalog::View(fade.scene);
        setTheme(view.Controls(), reduced);
        PageFadeFrames(fade, 10u);
        // Under a panel that can be hidden (a host paints its root whatever its visibility).
        auto root         = std::make_unique<DxUi::Panel>();
        auto* const panel = root->AddChild<DxUi::Panel>();
        auto* const tabs  = panel->AddChild<DxUi::TabControl>();
        for (int index = 0; index < 2; ++index)
            tabs->AddTab<DxUi::Panel>(L"Tab")->AddChild<DxUi::Button>(L"Page")->SetBounds(D2D1::RectF(20.0f, 50.0f, 160.0f, 80.0f));
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, fade.controlWidth, fade.controlHeight));
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, fade.controlWidth, fade.controlHeight));
        view.Controls().SetRoot(std::move(root));
        if (how != How::NotPainted)
            PageFadeFrames(fade, 10u);
        if (how == How::Hidden)
            tabs->SetVisible(false);
        else if (how == How::AncestorHidden)
            panel->SetVisible(false);
        else if (how == How::ViewHidden)
            view.SetVisible(false);
        else if (how == How::ViewEmpty)
            Hr(view.Prepare(0u, 0u, 96.0f), "TabControl: a view of no size");
        const MotionToken token = reduced ? MotionToken::CurveFade : MotionToken::CurvePage;
        probe.Clear();
        const uint64_t made = DxUi::Detail::Work().memory.pageSnapshotBytes;
        tabs->SetSelectedIndex(1u);
        std::cout << "  TabControl not shown (" << static_cast<int>(how) << (reduced ? ", Reduce): " : ", full): ")
                  << DxUi::PageTransitionAccess::TabPagePictureBytes(*tabs) << " bytes, asks " << asks(fade) << '\n';
        require(DxUi::PageTransitionAccess::TabPagePictureBytes(*tabs) == 0u && DxUi::Detail::Work().memory.pageSnapshotBytes == made &&
                    StartsUnder(probe, *tabs, token) == 0u && StartsUnder(probe, *tabs, token, true) == 1u && tabs->GetSelectedIndex() == 1u,
                "not shown or not painted yet: the page lands at once, with no picture");
        if (how == How::NotPainted) // a new root asks for its own discovery tick
            continue;
        require(! asks(fade), "not shown: no tick is asked");
        // A view not shown reports no tick whatever was asked for: one asked for at the change is reported once it is shown.
        if (how == How::Hidden)
            tabs->SetVisible(true);
        else if (how == How::AncestorHidden)
            panel->SetVisible(true);
        else if (how == How::ViewHidden)
            view.SetVisible(true);
        else
            Hr(view.Prepare(fade.width, fade.height, fade.dpi), "TabControl: the view has its size again");
        std::cout << "    shown again: asks " << asks(fade) << '\n';
        // Under full motion the selected tab's chrome moves on its own and asks for its ticks; under Reduce it lands with the change.
        require(! reduced || ! asks(fade), "not shown: shown again, no tick was asked");
    }
    {
        // The strip's movements land at once and its focus ring, a color in place, fades while the page fades.
        PageFadeScene fade;
        BuildPageFade(fade, gpu);
        DxUi::ControlHost& host = ControlMotionCatalog::View(fade.scene).Controls();
        setTheme(host, true);
        PageFadeFrames(fade, 10u);
        const D2D1_RECT_F pressed = fade.tabs->DebugGetTabRect(0u);
        const D2D1_RECT_F passed  = fade.tabs->DebugGetTabRect(1u);
        const float y             = (pressed.top + pressed.bottom) * 0.5f;
        const float x             = (pressed.left + pressed.right) * 0.5f;
        fade.tabs->SetSelectedIndex(2u);
        fade.tabs->SetSelectedIndex(0u);
        static_cast<void>(landing(fade));
        fade.tabs->SetSelectedIndex(1u);
        PageFadeFrames(fade, 2u);
        require(bytes(fade) == kPicture, "strip: a cross-fade is in flight");
        probe.Clear();
        host.SetFocusControl(fade.tabs, false);
        require(StartsUnder(probe, *fade.tabs, MotionToken::SpringMicro) == 1u && StartsUnder(probe, *fade.tabs, MotionToken::SpringMicro, true) == 0u,
                "strip: the focus ring fades");
        require(bytes(fade) == kPicture, "strip: the page fade goes on after the focus change");
        fade.tabs->SetSelectedIndex(0u); // a new fade, so the drag below starts under it
        const uint64_t startMs = fade.scene.clockMs;
        static_cast<void>(fade.tabs->OnMouseDown(host, D2D1::Point2F(x, y), false, 0u));
        static_cast<void>(fade.tabs->OnMouseMove(host, D2D1::Point2F(x + 8.0f, y), 0u));
        static_cast<void>(fade.tabs->OnMouseMove(host, D2D1::Point2F((passed.left + passed.right) * 0.5f + 2.0f, y), 0u));
        require(fade.tabs->DebugGetTabRect(1u).left != passed.left, "strip: the drag has passed a tab");
        require(fade.tabs->DebugGetDrawnTabRect(1u).left == fade.tabs->DebugGetTabRect(1u).left && ! fade.tabs->DebugHoldsReorderGlide(),
                "strip: the passed tab is at its new place at once");
        require(bytes(fade) == kPicture, "strip: the page fade goes on during the drag");
        static_cast<void>(landing(fade));
        require(fade.scene.clockMs - startMs == 140u, "strip: the page fade lands at its 140 ms");
        fade.tabs->OnCaptureLost(host);
    }
    return held;
}

// The page change's pictures: frozen at 0 it is the page that left as it was drawn, at 1 the page that arrived at rest; the
// last frame of the fade against the first frame at rest (the layer's grayscale text: on this host the text is grayscale at
// rest too, so only the opacity differs).
inline bool TestTabControlPageChangePictures(GraphicsFixture& gpu)
{
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  TabControl page change pictures: " << what << '\n';
            held = false;
        }
    };
    PageFadeScene fade;
    fade.width         = ControlMotionCatalog::kWidth;
    fade.height        = ControlMotionCatalog::kHeight;
    fade.controlWidth  = static_cast<float>(ControlMotionCatalog::kWidth);
    fade.controlHeight = static_cast<float>(ControlMotionCatalog::kHeight);
    BuildPageFade(fade, gpu);
    for (DxUi::Button* const button : fade.buttons)
        button->SetBounds(D2D1::RectF(10.0f, 34.0f, 120.0f, 58.0f));
    PageFadeFrames(fade, 60u);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    // The page area only (rows 33 and below): the tab strip shows the chrome, which moves on its own spring and which the
    // probe's frozen progress freezes too.
    const auto differing = [&gpu](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int& largest)
    {
        size_t count = 0u;
        largest      = 0;
        for (size_t index = 0u; index + 3u < a.size() && index + 3u < b.size(); index += 4u)
        {
            if ((index / 4u) / gpu.width < 33u || (index / 4u) % gpu.width >= ControlMotionCatalog::kWidth ||
                (index / 4u) / gpu.width >= ControlMotionCatalog::kHeight)
                continue;
            int pixel = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
                pixel = (std::max)(pixel, std::abs(static_cast<int>(a[index + channel]) - static_cast<int>(b[index + channel])));
            count += pixel > 0 ? 1u : 0u;
            largest = (std::max)(largest, pixel);
        }
        return count;
    };
    const std::vector<uint8_t> before = ControlMotionCatalog::Capture(fade.scene, gpu);
    fade.tabs->SetSelectedIndex(1u);
    probe.frozenProgress              = 0.0f;
    const std::vector<uint8_t> atZero = ControlMotionCatalog::Capture(fade.scene, gpu);
    probe.frozenProgress              = 0.5f;
    const std::vector<uint8_t> atHalf = ControlMotionCatalog::Capture(fade.scene, gpu);
    probe.frozenProgress              = 1.0f;
    const std::vector<uint8_t> atOne  = ControlMotionCatalog::Capture(fade.scene, gpu);
    probe.frozenProgress              = -1.0f;
    // The last frame of the fade at 60 Hz (curve.page lands at 250 ms) and the first frame at rest.
    std::vector<uint8_t> lastFade;
    for (size_t step = 0u; step < 30u; ++step)
    {
        const DxUi::Detail::MotionProbe::Start* const page = LastStart(probe, *fade.tabs, MotionToken::CurvePage);
        if (! page || ! page->scalar || page->scalar->IsAtRest())
            break;
        lastFade = ControlMotionCatalog::Capture(fade.scene, gpu);
        PageFadeFrames(fade, 1u);
    }
    const std::vector<uint8_t> rest = ControlMotionCatalog::Capture(fade.scene, gpu);
    int largest                     = 0;
    const size_t zeroDiffers        = differing(before, atZero, largest);
    const int zeroLargest           = largest;
    std::cout << "  TabControl page change pictures: frozen 0 against before: " << zeroDiffers << " px differ (largest " << zeroLargest << " levels)";
    const size_t oneDiffers = differing(atOne, rest, largest);
    std::cout << "; frozen 1 against rest: " << oneDiffers << " px (largest " << largest << ")";
    const size_t halfDiffers = differing(atHalf, rest, largest);
    std::cout << "; frozen 0.5 against rest: " << halfDiffers << " px";
    const size_t landing = lastFade.empty() ? 0u : differing(lastFade, rest, largest);
    std::cout << "; last fade frame against the first at rest: " << landing << " px (largest " << (lastFade.empty() ? 0 : largest) << " levels)\n";
    require(zeroLargest <= 1, "frozen at 0 the page area is the page that left, within 1 level (the snapshot rule)");
    require(oneDiffers == 0u, "frozen at 1 the page area is the page that arrived, at rest");
    require(halfDiffers > 0u && differing(atHalf, before, largest) > 0u, "frozen at 0.5 the picture is between the two");
    require(! lastFade.empty(), "the fade spans frames");
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// The figure that decides whether the incoming page must come from a picture too: the cells a Grid of 4 columns in a 1280x720
// control asks its model over one fade, against the one paint of a change at once; and the picture's bytes at 100% and 175%.
inline bool TestTabControlPageChangeGridCost(GraphicsFixture& gpu)
{
    bool held = true;
    for (const float dpi : {96.0f, 168.0f})
    {
        PageFadeScene fade;
        fade.width         = static_cast<uint32_t>(std::lround(1280.0f * dpi / 96.0f));
        fade.height        = static_cast<uint32_t>(std::lround(720.0f * dpi / 96.0f));
        fade.dpi           = dpi;
        fade.controlWidth  = 1280.0f;
        fade.controlHeight = 720.0f;
        BuildPageFade(fade, gpu);
        auto model       = std::make_unique<CountingGridModel>();
        auto* const page = fade.pages[1];
        auto* const grid = page->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 32.0f, 1280.0f, 720.0f));
        grid->SetModel(model.get());
        fade.tabs->SetSelectedIndex(1u);
        PageFadeFrames(fade, 60u);
        fade.tabs->SetSelectedIndex(0u);
        PageFadeFrames(fade, 60u);
        for (const bool reduced : {true, false})
        {
            ControlMotionCatalog::SetReducedMotion(fade.scene, reduced);
            PageFadeFrames(fade, 10u);
            model->cells              = 0u;
            const PageChangeCost cost = MeasurePageChange(fade, 1u, 0u);
            std::cout << "  TabControl page change to a Grid page of 4 columns, 1280x720 at " << dpi * 100.0f / 96.0f << "%"
                      << (reduced ? " (reduced motion, at once)" : " (cross-fade)") << ": cells asked " << model->cells << ", frames " << cost.frames
                      << ", snapshot bytes " << cost.snapshotBytes << '\n';
            fade.tabs->SetSelectedIndex(0u);
            PageFadeFrames(fade, 60u);
        }
        grid->SetModel(nullptr);
    }
    return held;
}

inline void RunAll(GraphicsFixture& gpu)
{
    std::cout << "W5.4 selection motion: sizeof(PageIndicator) " << sizeof(DxUi::PageIndicator) << ", sizeof(TabControl) " << sizeof(DxUi::TabControl) << '\n';
    const bool pageIndicator = TestPageIndicatorSelectionPosition(gpu);
    const bool tabControl    = TestTabControlSelectionPosition(gpu);
    const bool tabPress      = TestTabControlUnfocusedPressMoves(gpu);
    Check(tabPress, "W5.4 TabControl: a press on a tab of an unfocused tab control moves the chrome from the tab it showed on (review B, M-1)");
    Check(TestDisabledMidMotionFreesAtNextTick(gpu), "W5.4: every catalog row disabled in mid-motion lands at once and frees its block at its next tick");
    Check(TestMotionBlockOutlivesApplicationCodeInRouting(gpu),
          "W5.4: application code inside a motion start's routing that disables the control frees no block in use; the next tick frees it (review A, M-A1)");
    Check(TestControlDestroyedInMotionRoutingReadsNothing(gpu),
          "W5.4: a control the application destroys inside its motion start's wake or routing reads none of its members afterwards (fixes 2, M1)");
    Check(TestSliderDragFollowsAfterTrackPress(gpu), "W5.4 Slider: after a press on the track the drag follows the pointer exactly (review B, M-2)");
    Check(TestSliderEchoedValueKeepsMotion(gpu), "W5.4 Slider: a change handler that echoes the value keeps the keyboard motion");
    Check(TestSliderTouchSkipsHover(gpu), "W5.4 Slider: a touch press and release never show the hover look (review B, L-4)");
    Check(TestSliderMouseAfterTouchKeepsTheShownLook(gpu), "W5.4 Slider: a mouse after a touch retargets to the hover look from the look shown (fixes 2, L1)");
    Check(TestHiddenPanelProgressSweepIsNotTicked(gpu), "W5.4: an indeterminate ProgressBar in a hidden panel is not ticked, and sweeps again once shown");
    Check(TestRequestOnceKeepsMotionTags(gpu), "W5.4: RequestOnce keeps the motion tags of the control's request (fixes 2, L3)");
    Check(TestMotionFromRestRepaintsTheMoverOnly(gpu),
          "a motion begun from rest wakes the application without repainting the whole view, on its first frame as on the later ones");
    Check(TestTabControlDragRepaintsTheHeaderBandOnly(gpu),
          "W5.9 TabControl: a reorder drag repaints the header band only and only on a slot change; a DPI change ends it with the order unchanged");
    Check(TestTabControlPageChangeGridCost(gpu), "W5.4 TabControl: the cells a Grid page asks over a page change (figures)");
    Check(TestTabControlPageChangeCrossFades(gpu),
          "W5.4 TabControl: the page change cross-fades the content rectangle under curve.page from a picture, the state at once; it lands at once "
          "under reduced motion, over the budget and on a structural change, and a change under a fade pictures what it shows");
    Check(TestTabControlPageChangeAroundReduce(gpu), "W5.14: a TabControl page change around Reduce");
    Check(TestTabControlPageChangeUnderTheReducedForms(gpu),
          "W5.14 TabControl: under Reduce the page change cross-fades on curve.fade with the arriving page live, under Remove it lands at once");
    Check(TestTabControlPageChangePictures(gpu), "W5.4 TabControl: the page change's pictures at progress 0, 0.5 and 1 and at its landing");
    Check(pageIndicator, "W5.4 PageIndicator: the selection position retargets in flight, lands on a structural change and when disabled");
    Check(tabControl,
          "W5.4 TabControl: the selection indicator interpolates the neighbouring tabs, repaints its strip only, retargets in flight and lands on a "
          "structural change, no selection and when disabled");
    std::cout << "PASS the selection motion tests\n";
}
} // namespace SelectionMotionTests
