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
#include "Embedded.Tests.ControlMotionCatalog.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <algorithm>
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

    // The setter: the tab and its page at once; one start of the position from tab 0 toward tab 2.
    tabs->SetSelectedIndex(2u);
    require(tabs->GetSelectedIndex() == std::optional<size_t>{2u} && tabs->GetSelectedPage() == third && third->IsVisible() && ! first->IsVisible(),
            "the setter selects the tab and switches the page at once");
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*tabs);
    require(probe.CountFor(*tabs) == 1u && started && started->token == MotionToken::SpringSpatial && started->scalar,
            "the setter makes one spring.spatial start of an animated scalar");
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
        // painted by the change's own frame, then no more while the indicator moves.
        TabsFrames(scene, 1u);
        PaintCount count{deep, 0u};
        const uint64_t fullBefore = DxUi::Detail::Work().frame.paintRegionFull;
        DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &count);
        TabsFrames(scene, 3u);
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        require(started->scalar && ! started->scalar->IsAtRest(), "the indicator is still moving after four frames");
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
    require(probe.CountFor(*tabs) == 0u && probe.CountFor(*tabs, true) == 1u, "a disabled control's selection lands at once");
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

    PaintCount tabPaints{tabs, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &tabPaints);
    require(tabs->OnMouseMove(host, D2D1::Point2F(mid0 + 10.0f, y), 0u), "a move within the slot is handled");
    TabsFrames(scene, 1u);
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    if (tabPaints.paints != 0u)
        std::cout << "  TabControl drag move within the slot: " << tabPaints.paints << " paints\n";
    require(tabPaints.paints == 0u, "a drag move that does not change the slot repaints nothing");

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
    Check(pageIndicator, "W5.4 PageIndicator: the selection position retargets in flight, lands on a structural change and when disabled");
    Check(tabControl,
          "W5.4 TabControl: the selection indicator interpolates the neighbouring tabs, repaints its strip only, retargets in flight and lands on a "
          "structural change, no selection and when disabled");
    std::cout << "PASS the selection motion tests\n";
}
} // namespace SelectionMotionTests
