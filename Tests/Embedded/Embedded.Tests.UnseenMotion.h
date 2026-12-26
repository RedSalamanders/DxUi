#pragma once
// Unseen motion (plan item W3.4; Specs/Rendering/Rendering_Win32Host.md, "Unseen motion"; Specs/Rendering/
// Rendering_EmbeddedD3D11.md, "Animation request") on the embedded host. Included once from Embedded.Tests.Embedded.cpp after
// the animation request tests, the incremental-parity scene and the performance fixtures; uses Check and Hr from there.
//
// - TestLoneUnseenLoop: a view whose only motion is an indeterminate ProgressBar scrolled out reports no animation request and
//   ticks nothing; scrolled back, the preparation that shows it ticks it first (from the view's timeline, not from 0), asks the
//   application for the next frame without other input, and requests every frame again.
// - TestUnseenTransitionLandsOnce: a Slider transition that starts and ends unseen costs one Tick, at its settle time, where it
//   lands; nothing before. Prints what the landing costs (invalidations, preparations, pixels).
// - TestTransitionUnseenHalfway: a transition scrolled out half way and back is where the clock puts it, equal to a twin that
//   stayed seen: never back at its start.
// - TestSelectionMotionHeldWhileUnseen: a moving PageIndicator or TabControl selection scrolled out is held (0 ticks) and the
//   frame that shows it again catches it up once, where the clock puts it (W5.4).
// - TestSchedulingIgnoresThePaintRegionSwitch: the same steps with paint regions off and on tick, hold and catch up alike.
// - TestDisclosureLongDeltaLandsWhereTheClockSays: the application's clock is the motion clock, hitches included.
// - TestTreeRowsOutOfViewNeedNoTicks: a Tree chevron whose row is collapsed away or scrolled out of the Tree's viewport keeps no
//   frames, only the one tick at its settle, which lands it unseen; the paint that shows the row again before that asks for
//   its frames again.
// - TestCatchUpCostWithAThousandHeldRequests: frames test nothing while nothing that can show a control changed; a scroll
//   tests every motion request once.
// - TestUnseenCaretCost: what a focused caret scrolled out of view costs per flip today (W3.2's rules stay untouched).
// - TestStoppedWhileUnseenFreezesAtTheClockPhase: a bar paused or disabled while held freezes at the clock's phase.
// - TestOutOfMotionWhileUnseenFreezesAtTheClockPhase: so does a bar put out of motion (reduced motion) while held.
// - TestSecondUnseenTransitionGetsItsDeadline: a landed transition's residue never hides a later transition's deadline.
// - TestWholeTreeTickKeepsAHeldLoopHeld, TestTreeInstalledBySetRootIsHeld: the compatibility whole-tree walk (an anonymous
//   RequestAnimation, an embedded root's discovery tick) keeps library motion tagged and held.
// - TestScrollbarRetargetStartsFromTheClock: a scrollbar transition retargeted between ticks starts from the clock.
// - TestLoneLoopShownAgainFollowsARunningApplicationClock: with a running application clock, a lone loop shown again shows
//   the phase that clock gives.
// - TestFx11UnseenMotionGate: FX11's gate clauses.
// - TestUnseenMotionParity: the "unseen-motion" oracle script and its negative control, which differs at step 5.
// - MeasureUnseenMotionCost (--measure-unseen-motion-cost, not in the default list): wake cost with 1,000 held requests.
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.UnseenMotion.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <iostream>

namespace UnseenMotionTests
{
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;
using Kind  = DxUi::EmbeddedAnimationRequest::Kind;
using Scene = EmbeddedAnimationRequestTests::View;

constexpr UINT kWidth  = 320u;
constexpr UINT kHeight = 200u;

// A ScrollPanel (0,0)-(300,120) of 1,000 DIP of content at the top of a view; its controls are placed by the tests.
struct ScrolledView
{
    Scene scene{1'000u};
    DxUi::ScrollPanel* scroll = nullptr;
    ScrolledView()
    {
        scroll = scene.root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
        scroll->SetContentHeight(1'000.0f);
    }
    ScrolledView(const ScrolledView&)            = delete;
    ScrolledView& operator=(const ScrolledView&) = delete;
    ScrolledView(ScrolledView&&)                 = delete;
    ScrolledView& operator=(ScrolledView&&)      = delete;
    ~ScrolledView()                              = default;
    [[nodiscard]] DxUi::EmbeddedHost& View() noexcept
    {
        return scene.view;
    }
    [[nodiscard]] DxUi::ControlHost& Host() noexcept
    {
        return scene.view.Controls();
    }
    void Frame()
    {
        Hr(scene.view.Prepare(kWidth, kHeight), "prepare the unseen-motion view");
    }
    DxUi::EmbeddedAnimationRequest Advance(uint64_t atMs)
    {
        return scene.view.AdvanceAnimation(atMs);
    }
    DxUi::ProgressBar* AddBar(DxUi::Panel& parent, float top)
    {
        auto* bar = parent.AddChild<DxUi::ProgressBar>();
        bar->SetBounds(D2D1::RectF(8.0f, top, 280.0f, top + 16.0f));
        bar->SetIndeterminate(true);
        return bar;
    }
    DxUi::Slider* AddSlider(DxUi::Panel& parent, float top)
    {
        auto* slider = parent.AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(8.0f, top, 280.0f, top + 32.0f));
        slider->SetMinimum(0.0);
        slider->SetMaximum(100.0);
        slider->SetValue(20.0);
        return slider;
    }
};

[[nodiscard]] inline bool SameSegment(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.right == b.right && a.top == b.top && a.bottom == b.bottom;
}

// Runs the lone-loop steps on a view and its seen twin, both advanced at the same times; returns the scene's counters.
inline WorkCounters RunLoneLoop(bool verify)
{
    ScrolledView view;
    ScrolledView twin;
    auto* bar     = view.AddBar(*view.scroll, 8.0f);
    auto* twinBar = twin.AddBar(*twin.scroll, 8.0f);
    view.Frame();
    twin.Frame();
    const DxUi::ThemePalette theme = view.Host().GetTheme();
    uint64_t at                    = 2'000u;
    for (; at <= 2'300u; at += 20u)
    {
        static_cast<void>(view.Advance(at));
        static_cast<void>(twin.Advance(at));
        view.Frame();
        twin.Frame();
    }
    const WorkCounterScope scope;
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    // The application advances at the time it would have slept to, then sleeps on what it is told.
    const WorkCounterScope held;
    const DxUi::EmbeddedAnimationRequest request = view.Advance(at);
    if (verify)
    {
        Check(held.Delta().frame.tickCalls == 0u, "W3.4: the advance after the loop scrolled out ticks nothing");
        Check(request.kind == Kind::None && view.View().GetAnimationRequest().kind == Kind::None,
              "W3.4 (answer 4): a view whose only motion is unseen reports no animation request");
    }
    // The application slept: the view's timeline stands where the last advance put it, as the twin's does (it is not advanced).
    const D2D1_RECT_F held0 = bar->DebugGetIndeterminateSegmentRect(theme);

    view.scroll->SetScrollOffset(0.0f);
    const size_t wakesBefore = view.scene.wakes.calls;
    const WorkCounterScope shown;
    view.Frame();
    if (verify)
    {
        const WorkCounters work = shown.Delta();
        Check(work.frame.tickCatchUps == 1u && work.frame.catchUpLayoutRepeats == 0u,
              "W3.4: the preparation that shows the loop ticks it once, before it paints");
        Check(view.scene.wakes.calls > wakesBefore, "W3.4 (addition C): the preparation asks the application for the next frame without other input");
        Check(view.View().GetAnimationRequest().kind != Kind::None, "W3.4: the shown loop asks for frames again");
        // The application slept, so the view's timeline stood still: the loop continues from where the timeline is, which
        // is where the twin that ticked all along is too; never from phase 0.
        twin.Frame();
        Check(SameSegment(bar->DebugGetIndeterminateSegmentRect(theme), twinBar->DebugGetIndeterminateSegmentRect(theme)),
              "W3.4: the first frame that shows the loop continues from the view's timeline");
        Check(SameSegment(held0, bar->DebugGetIndeterminateSegmentRect(theme)) && held0.right > held0.left,
              "with no time passed on the timeline, it shows the segment it showed when it left: no restart from phase 0");
    }
    return scope.Delta();
}

inline void TestLoneUnseenLoop()
{
    static_cast<void>(RunLoneLoop(true));
    std::cout << "PASS a lone unseen loop requests nothing and resumes from the view's timeline\n";
}

// Additions A: the scheduling of unseen motion does not depend on the paint-region switch.
inline void TestSchedulingIgnoresThePaintRegionSwitch()
{
    const WorkCounters on = RunLoneLoop(false);
    DxUi::Detail::SetPaintRegionsEnabledForTest(false);
    const auto restore     = wil::scope_exit([]() noexcept { DxUi::Detail::SetPaintRegionsEnabledForTest(true); });
    const WorkCounters off = RunLoneLoop(false);
    std::cout << "  regions on: " << on.frame.tickCalls << " ticks, " << on.frame.tickHeldUnseen << " held, " << on.frame.tickCatchUps
              << " caught up; off: " << off.frame.tickCalls << ", " << off.frame.tickHeldUnseen << ", " << off.frame.tickCatchUps << '\n';
    Check(on.frame.tickCalls == off.frame.tickCalls && on.frame.tickHeldUnseen == off.frame.tickHeldUnseen && on.frame.tickCatchUps == off.frame.tickCatchUps &&
              on.frame.tickHeldUnseen != 0u,
          "W3.4 (addition A): tick counts with paint regions off equal those with regions on");
    std::cout << "PASS unseen-motion scheduling ignores the paint-region switch\n";
}

inline void TestUnseenTransitionLandsOnce()
{
    ScrolledView view;
    auto* slider = view.AddSlider(*view.scroll, 40.0f);
    view.Frame();
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    Check(slider->RequestValue(view.Host(), 80.0), "an unseen value animation starts");
    DxUi::EmbeddedAnimationRequest request = view.View().GetAnimationRequest();
    Check(request.kind == Kind::Deadline, "W3.4: an unseen transition asks for one deadline, not every frame");
    // After the idle pause the first advance only takes the baseline; the deadline is then the settle time.
    request = view.Advance(5'000u);
    Check(request.kind == Kind::Deadline && request.dueTickMs > 5'000u, "the deadline is the settle time on the application's clock");
    const uint64_t due = request.dueTickMs;
    uint64_t ticks = 0u, invalidations = 0u, preparations = 0u, pixels = 0u;
    for (uint64_t at = 5'016u; at < due; at += 16u)
    {
        const WorkCounterScope early;
        static_cast<void>(view.Advance(at));
        ticks += early.Delta().frame.tickCalls;
    }
    Check(ticks == 0u, "W3.4: nothing ticks an unseen transition before it settles");
    const WorkCounterScope landing;
    request = view.Advance(due);
    view.Frame();
    const WorkCounters work = landing.Delta();
    ticks                   = work.frame.tickCalls;
    invalidations           = work.frame.invalidations;
    preparations            = work.frame.preparations;
    pixels                  = work.frame.pixelsPainted;
    Check(ticks == 1u && slider->DebugGetDisplayedValue() == 80.0, "W3.4: one Tick at the settle time lands it at its target");
    Check(request.kind == Kind::None && view.View().GetAnimationRequest().kind == Kind::None, "and nothing is left requested");
    std::cout << "  embedded unseen landing (addition B, measured): " << ticks << " tick, " << invalidations << " invalidation(s) ("
              << work.accessibility.undeclaredInvalidations << " undeclared), " << preparations << " preparation(s), " << work.frame.paintRegionFull
              << " whole and " << work.frame.paintRegionRects << " region rectangle(s), " << pixels << " pixels painted\n";
    std::cout << "PASS an unseen transition lands with one Tick at its settle time\n";
}

inline void TestTransitionUnseenHalfway()
{
    ScrolledView view;
    auto* inside  = view.AddSlider(*view.scroll, 40.0f);
    auto* outside = view.AddSlider(*view.scene.root, 150.0f);
    view.Frame();
    static_cast<void>(view.Advance(3'000u));
    Check(inside->RequestValue(view.Host(), 80.0) && outside->RequestValue(view.Host(), 80.0), "two value animations start together");
    static_cast<void>(view.Advance(3'000u)); // the baseline after the pause
    static_cast<void>(view.Advance(3'016u));
    view.Frame();
    Check(inside->DebugGetDisplayedValue() == outside->DebugGetDisplayedValue() && inside->DebugGetDisplayedValue() > 20.0, "both are in flight together");
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    const double heldAt = inside->DebugGetDisplayedValue();
    static_cast<void>(view.Advance(3'048u));
    static_cast<void>(view.Advance(3'080u));
    Check(inside->DebugGetDisplayedValue() == heldAt, "the unseen one is not ticked");
    view.scroll->SetScrollOffset(0.0f);
    view.Frame();
    const double shown = inside->DebugGetDisplayedValue();
    Check(shown == outside->DebugGetDisplayedValue() && shown > heldAt && shown < 80.0,
          "W3.4: shown again half way, it is where the clock puts it, equal to its seen twin, never back at its start");
    std::cout << "PASS a transition unseen half way resumes from the clock\n";
}

inline void TestDisclosureLongDeltaLandsWhereTheClockSays()
{
    // Two views, the same rotation; one advanced in 8 ms steps, the other by one long delta while the chevron is seen.
    float stepped = 0.0f, jumped = 0.0f;
    for (const bool longDelta : {false, true})
    {
        ScrolledView view;
        auto* button = view.scene.root->AddChild<DxUi::Button>(L"Details");
        button->SetBounds(D2D1::RectF(8.0f, 150.0f, 200.0f, 182.0f));
        button->SetDisclosureExpanded(false);
        view.Frame();
        button->SetDisclosureExpanded(true);
        static_cast<void>(view.Advance(4'000u)); // the baseline
        static_cast<void>(view.Advance(4'016u));
        if (longDelta)
            static_cast<void>(view.Advance(4'136u));
        else
            for (uint64_t at = 4'024u; at <= 4'136u; at += 8u)
                static_cast<void>(view.Advance(at));
        (longDelta ? jumped : stepped) = button->DebugGetDisclosureAnimationProgress();
    }
    std::cout << "  disclosure at 136 ms (spring.control, W5.4): stepped " << stepped << ", one 120 ms delta " << jumped << '\n';
    Check(jumped == stepped && jumped > 0.0f && jumped < 1.0f,
          "W3.4 (answer 3): a 120 ms delta while seen lands the chevron where the application's clock says, as 8 ms steps do");
    std::cout << "PASS the disclosure chevron follows the application's clock\n";
}

// A tree of 40 rows; row 0 and row 2 are folders with no children (toggling them turns only their chevron); row 1 is a folder
// whose one child (row 2 while open) is such a folder. The delegate applies every toggle at once, or later when `deferred`.
class ChevronModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 40u - (parentOpen ? 0u : 1u);
    }
    void GetVisibleItem(size_t index, DxUi::TreeItemData& item) const override
    {
        item       = {};
        size_t row = index;
        if (! parentOpen && row >= 2u)
            ++row;
        item.id          = 100u + row;
        item.text        = L"Row " + std::to_wstring(row);
        item.hasChildren = row <= 2u;
        item.expanded    = row == 0u ? emptyOpen : row == 1u ? parentOpen : row == 2u ? childOpen : false;
        item.depth       = row == 2u ? 1u : 0u;
        if (row == 2u)
            item.parentId = 101u;
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        if (deferred)
            return;
        if (itemId == 100u)
            emptyOpen = expanded;
        else if (itemId == 101u)
            parentOpen = expanded;
        else if (itemId == 102u)
            childOpen = expanded;
        if (tree)
            tree->NotifyDataChanged();
    }
    bool emptyOpen = false, parentOpen = true, childOpen = false, deferred = false;
    DxUi::Tree* tree = nullptr;
};

inline void Wheel(ScrolledView& view, float delta)
{
    DxUi::PointerEvent event{DxUi::PointerAction::Wheel, 150.0f, 60.0f};
    event.wheelDelta = delta;
    static_cast<void>(view.View().DispatchPointer(event));
}

inline void TestTreeRowsOutOfViewNeedNoTicks()
{
    ScrolledView view;
    ChevronModel model;
    view.scroll->SetVisible(false); // the Tree takes its place
    auto* tree = view.scene.root->AddChild<DxUi::Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
    tree->SetModel(&model);
    tree->SetDelegate(&model);
    model.tree = tree;
    view.Frame();
    static_cast<void>(view.Advance(6'000u));

    // Scrolled out of the Tree's own viewport: row 0's chevron turns, then the rows scroll by a page.
    Check(tree->RequestExpandedState(0u, true), "row 0's chevron turns");
    static_cast<void>(view.Advance(6'000u));
    static_cast<void>(view.Advance(6'016u));
    view.Frame();
    // Not a whole number of notches, so the Tree scrolls at once (W5.7) and its scroll asks for no frames of its own: the frames
    // counted below are the chevron's alone.
    Wheel(view, -359.0f);
    view.Frame();
    Check(tree->GetFirstVisibleItemIndex() > 0u, "the rows scrolled");
    {
        // An application that presents every frame meanwhile: the chevron asks for none of them, only for the one tick at its
        // settle (about 420 ms after the change), which would land it unseen.
        const WorkCounterScope out;
        uint32_t frameRequests = 0u;
        for (uint64_t at = 6'032u; at <= 6'200u; at += 16u)
        {
            frameRequests += view.View().GetAnimationRequest().kind == Kind::Continuous ? 1u : 0u;
            static_cast<void>(view.Advance(at));
        }
        const auto unseen = view.View().GetAnimationRequest();
        std::cout << "  Tree chevron scrolled out: " << frameRequests << " frame request(s), " << out.Delta().frame.tickCalls << " tick(s) in 168 ms, then "
                  << (unseen.kind == Kind::Deadline ? "a deadline at "
                      : unseen.kind == Kind::None   ? "nothing requested, "
                                                    : "every frame requested, ")
                  << unseen.dueTickMs << " ms\n";
        Check(frameRequests <= 1u && unseen.kind != Kind::Continuous, "W3.4 (answer 6): a chevron scrolled out of the Tree's viewport keeps no frames");
        Check(unseen.kind == Kind::Deadline && unseen.dueTickMs > 6'200u && unseen.dueTickMs < 6'600u, "it asks only for the one tick at its settle");
        Check(out.Delta().frame.tickCalls <= 1u, "at most the tick that finds it gone");
    }
    // Scrolled back while it still turns: the paint that shows it asks for its ticks again.
    Wheel(view, 1'199.0f); // at once, as above
    view.Frame();
    Check(tree->GetFirstVisibleItemIndex() == 0u, "the rows scrolled back");
    Check(view.View().GetAnimationRequest().kind == Kind::Continuous, "W3.4: the paint that shows the turning chevron asks for frames again");

    // Collapsed away: row 2's chevron turns, then its parent collapses with no slide (the delegate applies it later).
    for (uint64_t at = 6'216u; at < 6'800u && view.View().GetAnimationRequest().kind != Kind::None; at += 16u)
    {
        static_cast<void>(view.Advance(at));
        view.Frame();
    }
    Check(tree->RequestExpandedState(2u, true), "row 2's chevron turns");
    static_cast<void>(view.Advance(7'000u));
    static_cast<void>(view.Advance(7'016u));
    view.Frame();
    model.parentOpen = false;
    model.deferred   = true;
    tree->NotifyDataChanged();
    view.Frame();
    const WorkCounterScope collapsed;
    uint32_t frameRequests = 0u;
    for (uint64_t at = 7'032u; at <= 7'200u; at += 16u)
    {
        frameRequests += view.View().GetAnimationRequest().kind == Kind::Continuous ? 1u : 0u;
        static_cast<void>(view.Advance(at));
    }
    const auto gone  = view.View().GetAnimationRequest();
    const auto early = collapsed.Delta().frame.tickCalls;
    Check(frameRequests <= 1u && gone.kind != Kind::Continuous && early <= 1u, "W3.4 (answer 6): a chevron whose row was collapsed away keeps no frames");
    Check(gone.kind == Kind::Deadline && gone.dueTickMs > 7'200u && gone.dueTickMs < 7'600u, "it asks only for the one tick at its settle");
    // That tick lands it unseen and leaves nothing requested.
    static_cast<void>(view.Advance(gone.dueTickMs));
    const auto landing = collapsed.Delta().frame.tickCalls - early;
    std::cout << "  Tree chevron collapsed away: " << frameRequests << " frame request(s), " << early << " tick(s) in 168 ms, a deadline at " << gone.dueTickMs
              << " ms, " << landing << " tick(s) there\n";
    Check(landing == 1u && view.View().GetAnimationRequest().kind == Kind::None, "the tick at its settle lands it unseen and nothing is left requested");
    std::cout << "PASS Tree chevrons out of view need no ticks\n";
}

// W5.7 review (b): the same W3.4 property with a real whole notch, whose spring asks for frames of its own: a turning chevron
// that the spring scrolls away adds no frames to the spring's.
inline void TestTreeRowsOutOfViewNeedNoTicksWithAWholeNotch()
{
    ScrolledView view;
    ChevronModel model;
    view.scroll->SetVisible(false); // the Tree takes its place
    auto* tree = view.scene.root->AddChild<DxUi::Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
    tree->SetModel(&model);
    tree->SetDelegate(&model);
    model.tree = tree;
    view.Frame();
    uint64_t at = 9'000u;
    static_cast<void>(view.Advance(at));
    // The frames the view asks for: a deadline is not one of them, the application sleeps until it.
    const auto settle = [&]
    {
        int frames = 0;
        for (; frames < 200 && view.View().GetAnimationRequest().kind == Kind::Continuous; ++frames)
        {
            static_cast<void>(view.Advance(at += 16u));
            view.Frame();
        }
        return frames;
    };

    // The spring alone: three whole notches down and back, nothing else moving.
    Wheel(view, -360.0f);
    view.Frame();
    const int springFrames = settle();
    Check(springFrames > 1 && tree->GetFirstVisibleItemIndex() > 0u, "W5.7: the whole notches scroll the rows over several frames");
    Check(view.View().GetAnimationRequest().kind == Kind::None, "and the spring leaves nothing requested");
    Wheel(view, 1'200.0f);
    view.Frame();
    const int backFrames = settle();
    Check(backFrames > 1 && tree->GetFirstVisibleItemIndex() == 0u, "and whole notches back scroll the rows back over several frames");
    Check(view.View().GetAnimationRequest().kind == Kind::None, "and the spring back leaves nothing requested");

    // Row 0's chevron turns (spring.control, about 420 ms) while it shows; the same notches then scroll it away. Once the spring lands, the frames
    // stop: the chevron, still turning when the spring is shorter than it, keeps none of its own, only the one tick at its settle.
    Check(tree->RequestExpandedState(0u, true), "row 0's chevron turns");
    static_cast<void>(view.Advance(at += 16u));
    view.Frame();
    Wheel(view, -360.0f);
    view.Frame();
    const int withChevron = settle();
    const bool meaningful = springFrames * 16 < 420;
    const auto unseen     = view.View().GetAnimationRequest();
    std::cout << "  whole notch: spring alone " << springFrames << " frames (back " << backFrames << "), with the turning chevron scrolled away " << withChevron
              << " frames; the chevron outlasts the spring: " << (meaningful ? "yes" : "no") << "; left requested: "
              << (unseen.kind == Kind::Deadline ? "one deadline"
                  : unseen.kind == Kind::None   ? "nothing"
                                                : "every frame")
              << "\n";
    Check(unseen.kind != Kind::Continuous && withChevron <= springFrames + 1,
          "W3.4 with a whole notch: a chevron the spring scrolled away keeps no frames beyond the spring's");
    Check(unseen.kind == (meaningful ? Kind::Deadline : Kind::None), "a chevron that outlasts the spring asks only for the one tick at its settle");
    if (unseen.kind == Kind::Deadline)
    {
        const WorkCounterScope landing;
        static_cast<void>(view.Advance(unseen.dueTickMs));
        Check(landing.Delta().frame.tickCalls == 1u && view.View().GetAnimationRequest().kind == Kind::None,
              "the tick at its settle lands it unseen and nothing is left requested");
    }
    std::cout << "PASS Tree chevrons out of view need no ticks with a whole notch\n";
}

inline void TestCatchUpCostWithAThousandHeldRequests()
{
    ScrolledView view;
    for (size_t index = 0u; index < 1'000u; ++index)
        static_cast<void>(view.AddBar(*view.scroll, 8.0f + static_cast<float>(index % 40u) * 20.0f));
    auto* keeper = view.AddBar(*view.scene.root, 150.0f);
    view.Frame();
    static_cast<void>(view.Advance(8'000u));
    static_cast<void>(view.Advance(8'016u));
    view.Frame();
    view.scroll->SetScrollOffset(880.0f); // the end of the content: every bar is above the viewport
    view.Frame();
    {
        const WorkCounterScope frames;
        for (uint64_t at = 8'032u; at <= 8'512u; at += 16u)
        {
            static_cast<void>(view.Advance(at));
            view.Frame();
        }
        const WorkCounters work = frames.Delta();
        std::cout << "  1,000 held loops, 31 frames of a seen keeper: " << work.frame.tickCalls << " ticks, " << work.frame.motionSeenRefreshes
                  << " visibility tests, " << work.frame.tickCatchUps << " catch-ups\n";
        Check(work.frame.tickCalls == 31u && work.frame.motionSeenRefreshes == 0u,
              "W3.4 (addition E): with 1,000 held requests a frame that changes nothing that can show them tests none of them");
    }
    {
        const WorkCounterScope scroll;
        view.scroll->SetScrollOffset(870.0f);
        view.Frame();
        const WorkCounters work = scroll.Delta();
        std::cout << "  a scroll that shows none of them: " << work.frame.motionSeenRefreshes << " test of 1,001 requests, " << work.frame.tickCatchUps
                  << " catch-ups\n";
        Check(work.frame.motionSeenRefreshes == 1u && work.frame.tickCatchUps == 0u, "a scroll tests the requests once and shows none");
    }
    Check(keeper->IsIndeterminate(), "the keeper animates throughout");
    std::cout << "PASS the catch-up pass is gated on what can show a control\n";
}

inline void TestUnseenCaretCost()
{
    ScrolledView view;
    view.Host().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    const auto restore = wil::scope_exit([&]() noexcept { view.Host().DebugSetCaretBlinkSettingsForTest(std::nullopt); });
    auto* field        = view.scroll->AddChild<DxUi::TextField>(L"caret");
    field->SetBounds(D2D1::RectF(8.0f, 40.0f, 280.0f, 72.0f));
    view.Frame();
    view.Host().SetFocusControl(field, false);
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    DxUi::EmbeddedAnimationRequest request = view.Advance(9'000u);
    // W5.4: the field's focus look moves under spring.micro; an advance a second later lands it before the caret is counted.
    request = view.Advance(10'000u);
    const WorkCounterScope flips;
    size_t count = 0u;
    for (; count < 10u && request.kind == Kind::Deadline; ++count)
    {
        request = view.Advance(request.dueTickMs);
        view.Frame();
    }
    const WorkCounters work = flips.Delta();
    Check(count == 10u, "an unseen focused caret keeps its deadlines (W3.2 untouched by W3.4)");
    std::cout << "  embedded unseen caret (answer 2, measured): " << count << " flips at 530 ms = " << (1'000.0 / 530.0) << " application wakes/s; "
              << work.frame.tickCalls << " ticks, " << work.frame.invalidations << " invalidations, " << work.frame.preparations << " preparations, "
              << work.frame.pixelsPainted << " pixels painted\n";
    std::cout << "PASS the unseen caret's cost is recorded\n";
}

// FX11's W3.4 gate: on the page slid out, 0 ticks after the slide settles (the page is destroyed with it); in the
// scrolled-out phase, the indeterminate ProgressBar ticks 0 times while out, the Slider lands with one Tick that asks for no
// further frame, and the frame that scrolls them back catches the bar up once.
inline void TestFx11UnseenMotionGate()
{
    using namespace PerformanceFixtures;
    const RunRecord run      = RunEmbedded(Fx11::kDefinition, Fx11::kVariants[0]);
    const PhaseRecord& slide = run.Phase("progress-slide-60hz");
    uint64_t afterSettle     = 0u;
    for (size_t step = Fx11::kProgressSettledStep; step < slide.steps.size(); ++step)
        afterSettle += slide.steps[step].work.frame.tickCalls;
    std::cout << "FX11 progress-slide-60hz: " << afterSettle << " ticks after the slide settles\n";
    Check(afterSettle == 0u, "W3.4: FX11 0 ticks from the ProgressBar on the page slid out, after the slide settles");

    const PhaseRecord& scrolled = run.Phase("unseen-60hz");
    uint64_t whileOut = 0u, catchUps = 0u;
    for (size_t step = Fx11::kUnseenOutStep + 1u; step < Fx11::kUnseenBackStep; ++step)
        whileOut += scrolled.steps[step].work.frame.tickCalls;
    catchUps = scrolled.steps[Fx11::kUnseenBackStep].work.frame.tickCatchUps;
    std::cout << "FX11 unseen-60hz: " << whileOut << " tick(s) while scrolled out (the Slider's landing), " << catchUps << " catch-up(s) on return\n";
    Check(whileOut == 1u, "W3.4: FX11 scrolled out: 0 ticks from the loop and one Tick for the transition, at its settle time");
    // The loop alone. Before W5.4 two requests were held and caught up here: the loop's, and the one the Slider's landing Tick
    // made (its value animation returned "changed" at the landing tick, so it asked for one more frame that then did nothing:
    // a tick after landing). On the motion core the landing Tick invalidates the landed value and returns what AdvanceAnimated
    // returns, false (the catalog's "0 ticks after landing"); the frame that scrolls the Slider back paints that landed value.
    Check(catchUps == 1u, "W3.4: FX11 the frame that scrolls them back catches the loop up once, and the landed Slider asks for nothing");
}

inline void TestUnseenMotionParity(GraphicsFixture& gpu)
{
    // The negative control's subject is the script's test-only TickStampControl, held through the diagnostics seam: since W5.4
    // no library control paints state only its own Tick advances, so none of them can show a skipped catch-up (checked below).
    using UnseenParityScene = EmbeddedParity::EmbeddedParityScene;
    const UnseenMotionScript::TickStampMotionRegistration registration;
    const auto make = [&] { return std::make_unique<UnseenParityScene>(gpu.device.get()); };
    const WorkCounterScope scope;
    RunParityScript(UnseenMotionScript::UnseenMotionScript<UnseenParityScene>(), make, "embedded", EmbeddedParity::kReplay);
    const WorkCounters work = scope.Delta();
    std::cout << "  embedded unseen-motion oracle: " << work.frame.tickHeldUnseen << " held, " << work.frame.tickCatchUps << " caught up\n";
    Check(work.frame.tickHeldUnseen > 0u && work.frame.tickCatchUps > 0u, "W3.4: the embedded oracle compares frames that held and caught up motion");
    // The test-only subject is held and caught up like a library class: one seed with it against one without.
    const auto counted = [&](auto script)
    {
        const WorkCounterScope once;
        const std::string found = RunParityScriptOnce(script, UnseenMotionScript::kUnseenMotionSeeds[0], make);
        if (! found.empty())
            std::cout << "  " << script.name << ": " << found << '\n';
        Check(found.empty(), "W3.4: the seed renders identically");
        return once.Delta().frame;
    };
    const auto withStamp    = counted(UnseenMotionScript::UnseenMotionScript<UnseenParityScene, true>());
    const auto withoutStamp = counted(UnseenMotionScript::UnseenMotionScript<UnseenParityScene, false>());
    std::cout << "  embedded unseen-motion test subject: held " << withStamp.tickHeldUnseen << " vs " << withoutStamp.tickHeldUnseen << ", caught up "
              << withStamp.tickCatchUps << " vs " << withoutStamp.tickCatchUps << " without it\n";
    Check(withStamp.tickHeldUnseen > withoutStamp.tickHeldUnseen && withStamp.tickCatchUps > withoutStamp.tickCatchUps,
          "W5.4: the test-only subject is held while unseen and caught up when shown again");
    DxUi::Detail::SetMotionCatchUpDisabledForTest(true);
    const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetMotionCatchUpDisabledForTest(false); });
    const std::string difference =
        RunParityScriptOnce(UnseenMotionScript::UnseenMotionScript<UnseenParityScene>(), UnseenMotionScript::kUnseenMotionSeeds[0], make);
    std::cout << "  embedded unseen-motion negative control: " << difference << '\n';
    Check(difference.find("pixels differ") != std::string::npos && difference.find("TickStampControl") != std::string::npos,
          "W3.4: motion shown one frame late differs from a scene that ticked it all along, at the test-only subject");
    // W5.4: the library controls alone draw held motion from the host clock, so without the catch-up they still agree.
    const std::string library =
        RunParityScriptOnce(UnseenMotionScript::UnseenMotionScript<UnseenParityScene, false>(), UnseenMotionScript::kUnseenMotionSeeds[0], make);
    std::cout << "  embedded unseen-motion library controls without catch-up: " << (library.empty() ? "0 differences" : library) << '\n';
    Check(library.empty(), "W5.4: held library motion is drawn from the clock: no difference without the catch-up");
    // The first hold (scrolled out at step 3, held through step 4) is shown again at step 5: there the late frame must differ
    // (W3.4: before the discovery walk kept motion tagged, nothing was held at steps 3-4 and the first difference was
    // step 25).
    Check(difference.starts_with("step 5 "), "W3.4: the negative control differs at the step that first shows held motion again");
}

// W3.4 fix 4: a bar paused or disabled while held unseen freezes at the phase the clock gives it then, as a twin ticked
// all along does; shown again it paints that phase, not the one it had when it went out of view.
inline void TestStoppedWhileUnseenFreezesAtTheClockPhase()
{
    for (const bool disable : {false, true})
    {
        ScrolledView view;
        ScrolledView twin;
        auto* bar     = view.AddBar(*view.scroll, 8.0f);
        auto* twinBar = twin.AddBar(*twin.scroll, 8.0f);
        // Keepers outside the panel keep both timelines advancing alike.
        static_cast<void>(view.AddBar(*view.scene.root, 150.0f));
        static_cast<void>(twin.AddBar(*twin.scene.root, 150.0f));
        view.Frame();
        twin.Frame();
        const DxUi::ThemePalette theme = view.Host().GetTheme();
        uint64_t at                    = 2'000u;
        for (; at <= 2'200u; at += 20u)
        {
            static_cast<void>(view.Advance(at));
            static_cast<void>(twin.Advance(at));
            view.Frame();
            twin.Frame();
        }
        // Only the view's bar goes out of view; the twin's stays seen and is ticked all along (the oracle's reference).
        view.scroll->SetScrollOffset(600.0f);
        for (; at <= 2'900u; at += 20u)
        {
            static_cast<void>(view.Advance(at));
            static_cast<void>(twin.Advance(at));
            view.Frame();
            twin.Frame();
        }
        if (disable)
        {
            bar->SetEnabled(false);
            twinBar->SetEnabled(false);
        }
        else
        {
            bar->SetAnimationPaused(true);
            twinBar->SetAnimationPaused(true);
        }
        view.scroll->SetScrollOffset(0.0f);
        view.Frame();
        twin.Frame();
        const D2D1_RECT_F shown    = bar->DebugGetIndeterminateSegmentRect(theme);
        const D2D1_RECT_F expected = twinBar->DebugGetIndeterminateSegmentRect(theme);
        std::cout << "  " << (disable ? "disabled" : "paused") << " while unseen: shown segment (" << shown.left << ", " << shown.right
                  << "), ticked-all-along twin (" << expected.left << ", " << expected.right << ")\n";
        Check(SameSegment(shown, expected) && expected.right > expected.left,
              disable ? "W3.4: a bar disabled while held unseen shows the phase the clock gave it at the disable"
                      : "W3.4: a bar paused while held unseen shows the phase the clock gave it at the pause");
    }
    std::cout << "PASS a loop stopped while unseen freezes at the clock's phase\n";
}

// W3.4: a loop put out of motion (reduced motion turned on) while held unseen stops at the phase the clock gives it then, as a
// paused or disabled one does, and runs again from it when motion returns; compared with a twin whose bar stays seen and is
// ticked all along, at the phase each stopped at and once running again. Three cases: the view's bar seen throughout (the
// control: both sides must agree); held, and shown again in the step motion returns; held, and still out of view for 300 ms
// after motion returns, then shown.
inline void TestOutOfMotionWhileUnseenFreezesAtTheClockPhase()
{
    enum class Case
    {
        Seen,
        ShownWhenMotionReturns,
        ShownLater
    };
    for (const Case which : {Case::Seen, Case::ShownWhenMotionReturns, Case::ShownLater})
    {
        ScrolledView view;
        ScrolledView twin;
        auto* bar     = view.AddBar(*view.scroll, 8.0f);
        auto* twinBar = twin.AddBar(*twin.scroll, 8.0f);
        // Keepers outside the panel keep both timelines advancing alike.
        static_cast<void>(view.AddBar(*view.scene.root, 150.0f));
        static_cast<void>(twin.AddBar(*twin.scene.root, 150.0f));
        view.Frame();
        twin.Frame();
        const auto step = [&](uint64_t at)
        {
            for (ScrolledView* side : {&view, &twin})
            {
                side->scene.clock.nowMs = at;
                static_cast<void>(side->Advance(at));
                side->Frame();
            }
        };
        const auto setReduced = [](ScrolledView& side, bool reduced)
        {
            auto theme          = side.Host().GetTheme();
            theme.reducedMotion = reduced;
            side.Host().SetTheme(theme);
        };
        uint64_t at = 2'000u;
        for (; at <= 2'200u; at += 20u)
            step(at);
        if (which != Case::Seen)
            view.scroll->SetScrollOffset(600.0f);
        for (; at <= 2'400u; at += 20u)
            step(at);
        setReduced(view, true);
        setReduced(twin, true);
        for (; at <= 2'900u; at += 20u)
            step(at);
        // The phase each bar stopped at, read through a palette with motion (reduced motion paints a resting segment).
        DxUi::ThemePalette moving     = view.Host().GetTheme();
        moving.reducedMotion          = false;
        const D2D1_RECT_F stopped     = bar->DebugGetIndeterminateSegmentRect(moving);
        const D2D1_RECT_F twinStopped = twinBar->DebugGetIndeterminateSegmentRect(moving);
        setReduced(view, false);
        setReduced(twin, false);
        if (which == Case::ShownLater)
        {
            for (const uint64_t end = at + 300u; at <= end; at += 20u)
                step(at);
        }
        view.scroll->SetScrollOffset(0.0f);
        for (const uint64_t end = at + 100u; at <= end; at += 20u)
            step(at);
        const DxUi::ThemePalette theme = view.Host().GetTheme();
        const D2D1_RECT_F shown        = bar->DebugGetIndeterminateSegmentRect(theme);
        const D2D1_RECT_F expected     = twinBar->DebugGetIndeterminateSegmentRect(theme);
        // A seen bar starts again at the preparation that paints it, a held one at the advance after motion returns; on the
        // embedded host the first advance after a pause takes the baseline, so the two may stand one step apart: the twin one
        // step on is the other admitted answer.
        twin.scene.clock.nowMs = at;
        static_cast<void>(twin.Advance(at));
        twin.Frame();
        const D2D1_RECT_F expectedNext = twinBar->DebugGetIndeterminateSegmentRect(theme);
        const char* const name         = which == Case::Seen                     ? "seen throughout"
                                         : which == Case::ShownWhenMotionReturns ? "held, shown as motion returns"
                                                                                 : "held, shown 300 ms after motion returns";
        std::cout << "  out of motion for 500 ms, " << name << ": stopped at (" << stopped.left << ", " << stopped.right << ") vs twin (" << twinStopped.left
                  << ", " << twinStopped.right << "); running again (" << shown.left << ", " << shown.right << ") vs twin (" << expected.left << ", "
                  << expected.right << "), twin one step on (" << expectedNext.left << ", " << expectedNext.right << ")\n";
        Check(SameSegment(stopped, twinStopped) && twinStopped.right > twinStopped.left,
              which == Case::Seen ? "control: a loop put out of motion while seen stops where its twin stops"
                                  : "W3.4: a loop put out of motion while held unseen stops at the phase the clock gives it then");
        Check((SameSegment(shown, expected) || (which != Case::Seen && SameSegment(shown, expectedNext))) && expected.right > expected.left,
              which == Case::Seen ? "control: a loop put back in motion while seen agrees with its twin"
                                  : "W3.4: a loop put back in motion while held runs again from the phase it stopped at");
    }
    std::cout << "PASS a loop put out of motion while unseen freezes at the clock's phase\n";
}

// W3.4 fix 3: a transition whose landing Tick asks for a final frame leaves a residue that is held, never woken for; a
// second transition of the same control that starts while it is still unseen gets its own deadline and its one Tick there.
inline void TestSecondUnseenTransitionGetsItsDeadline()
{
    ScrolledView view;
    auto* slider = view.AddSlider(*view.scroll, 40.0f);
    view.Frame();
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    Check(slider->RequestValue(view.Host(), 80.0), "a first unseen value animation starts");
    DxUi::EmbeddedAnimationRequest request = view.Advance(5'000u);
    const uint64_t due                     = request.dueTickMs;
    request                                = view.Advance(due);
    view.Frame();
    Check(slider->DebugGetDisplayedValue() == 80.0 && request.kind == Kind::None,
          "the first unseen transition lands at its settle time, and its residue wakes nothing");
    Check(slider->RequestValue(view.Host(), 20.0), "a second unseen value animation starts");
    request = view.View().GetAnimationRequest();
    std::cout << "  second unseen transition: request kind " << static_cast<int>(request.kind) << " (0 None, 1 Continuous, 2 Deadline)\n";
    Check(request.kind == Kind::Deadline, "W3.4: the second unseen transition asks for one deadline, its settle time");
    // After the idle pause the first advance only takes the baseline; the deadline is then the second settle time.
    request = view.Advance(due + 16u);
    Check(request.kind == Kind::Deadline && request.dueTickMs > due + 16u, "the second deadline is its settle time on the application's clock");
    uint64_t early = 0u, landing = 0u;
    const uint64_t second = request.dueTickMs;
    {
        const WorkCounterScope scope;
        for (uint64_t t = due + 32u; t < second; t += 16u)
            static_cast<void>(view.Advance(t));
        early = scope.Delta().frame.tickCalls;
    }
    {
        const WorkCounterScope scope;
        request = view.Advance(second);
        landing = scope.Delta().frame.tickCalls;
    }
    std::cout << "  second unseen transition: " << early << " tick(s) before its settle time, " << landing << " at it; displayed "
              << slider->DebugGetDisplayedValue() << '\n';
    Check(early == 0u && landing == 1u && slider->DebugGetDisplayedValue() == 20.0 && request.kind == Kind::None,
          "W3.4: the second unseen transition is ticked once, at its settle time, and lands");
    std::cout << "PASS a later unseen transition keeps its own deadline\n";
}

// W3.4 fix 1: the compatibility whole-tree tick (ControlHost::RequestAnimation() with no control) ticks a held loop; the
// loop states its motion and stays held.
inline void TestWholeTreeTickKeepsAHeldLoopHeld()
{
    ScrolledView view;
    auto* bar = view.AddBar(*view.scroll, 8.0f);
    view.Frame();
    static_cast<void>(view.Advance(2'000u));
    view.Frame();
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    DxUi::EmbeddedAnimationRequest request = view.Advance(2'016u);
    Check(request.kind == Kind::None, "the scrolled-out loop is held");
    view.Host().RequestAnimation();
    static_cast<void>(view.Advance(2'032u));
    uint64_t ticks = 0u;
    {
        const WorkCounterScope scope;
        for (uint64_t at = 2'048u; at <= 2'208u; at += 16u)
            request = view.Advance(at);
        ticks = scope.Delta().frame.tickCalls;
    }
    std::cout << "  after one whole-tree tick, 11 advances while still unseen: " << ticks << " tick(s), request kind " << static_cast<int>(request.kind)
              << '\n';
    Check(ticks == 0u && request.kind == Kind::None && bar->IsIndeterminate(), "W3.4: a loop still unseen after a whole-tree tick stays held");
    std::cout << "PASS a whole-tree tick keeps held motion held\n";
}

// W3.4 fix 1: the ordinary application pattern, the tree built and then installed with SetRoot. The embedded root's
// discovery tick walks it at the first advance; a loop scrolled out is held from then on, and a transition that starts unseen
// before that advance gets its one Tick at its settle time.
inline void TestTreeInstalledBySetRootIsHeld()
{
    Scene scene{1'000u};
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
    auto* bar = scroll->AddChild<DxUi::ProgressBar>();
    bar->SetBounds(D2D1::RectF(8.0f, 8.0f, 280.0f, 24.0f));
    bar->SetIndeterminate(true);
    auto* slider = scroll->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(8.0f, 40.0f, 280.0f, 72.0f));
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(20.0);
    scroll->SetContentHeight(1'000.0f);
    scene.view.Controls().SetRoot(std::move(root));
    Hr(scene.view.Prepare(kWidth, kHeight), "prepare the installed tree");
    scroll->SetScrollOffset(600.0f);
    Hr(scene.view.Prepare(kWidth, kHeight), "prepare the installed tree scrolled out");
    Check(slider->RequestValue(scene.view.Controls(), 80.0), "an unseen value animation starts before the first advance");
    // The first advance after the pause takes the baseline and walks the whole tree once (the discovery tick).
    DxUi::EmbeddedAnimationRequest request = scene.view.AdvanceAnimation(2'000u);
    std::cout << "  installed tree after its first advance: request kind " << static_cast<int>(request.kind) << ", due " << request.dueTickMs << '\n';
    Check(request.kind == Kind::Deadline, "W3.4: after the discovery tick the installed tree asks only for the transition's deadline");
    const uint64_t due = request.dueTickMs;
    uint64_t early = 0u, landing = 0u, after = 0u;
    {
        const WorkCounterScope scope;
        for (uint64_t at = 2'016u; at < due; at += 16u)
        {
            request = scene.view.AdvanceAnimation(at);
            Hr(scene.view.Prepare(kWidth, kHeight), "prepare the installed tree");
        }
        early = scope.Delta().frame.tickCalls;
    }
    {
        const WorkCounterScope scope;
        request = scene.view.AdvanceAnimation(due);
        Hr(scene.view.Prepare(kWidth, kHeight), "prepare the installed tree");
        landing = scope.Delta().frame.tickCalls;
    }
    {
        const WorkCounterScope scope;
        for (uint64_t at = due + 16u; at <= due + 176u; at += 16u)
            request = scene.view.AdvanceAnimation(at);
        after = scope.Delta().frame.tickCalls;
    }
    std::cout << "  installed tree, scrolled out: " << early << " tick(s) before the settle time, " << landing << " at it, " << after << " after; request kind "
              << static_cast<int>(request.kind) << ", bar seen " << DxUi::MotionScheduleAccess::IsSeen(scene.view.Controls(), *bar) << '\n';
    Check(early == 0u && landing == 1u && slider->DebugGetDisplayedValue() == 80.0,
          "W3.4: the unseen transition of an installed tree gets one Tick, at its settle time, where it lands");
    Check(after == 0u && request.kind == Kind::None, "W3.4: the unseen loop of an installed tree is held from its first advance");
    std::cout << "PASS a tree installed with SetRoot holds its unseen motion\n";
}

// W3.4 fix 6: a scrollbar transition retargeted between ticks starts from where the clock puts it, as Button and Slider
// transitions do: the Tree's track retargeted 24 ms after its last tick equals a twin that was ticked just before the retarget.
inline void TestScrollbarRetargetStartsFromTheClock()
{
    float progress[2]{};
    for (const bool tickedBeforeRetarget : {true, false})
    {
        ScrolledView view;
        ChevronModel model;
        view.scroll->SetVisible(false);
        auto* tree = view.scene.root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 120.0f));
        tree->SetModel(&model);
        tree->SetDelegate(&model);
        model.tree = tree;
        view.Frame();
        const DxUi::ThemePalette theme             = view.Host().GetTheme();
        const DxUi::TreeScrollbarVisualState state = tree->DebugGetScrollbarVisualState(theme);
        Check(state.hasVerticalScrollbar, "the tree shows a vertical scrollbar");
        const auto move = [&](float x, float y)
        {
            DxUi::PointerEvent event{DxUi::PointerAction::Move, x, y};
            static_cast<void>(view.View().DispatchPointer(event));
        };
        const D2D1_RECT_F track = state.verticalTrackRect;
        view.scene.clock.nowMs  = 6'000u;
        static_cast<void>(view.Advance(6'000u));
        move((track.left + track.right) * 0.5f, track.bottom - 4.0f);
        static_cast<void>(view.Advance(6'000u)); // the baseline after the pause
        view.scene.clock.nowMs = 6'016u;
        static_cast<void>(view.Advance(6'016u));
        view.scene.clock.nowMs = 6'040u;
        if (tickedBeforeRetarget)
            static_cast<void>(view.Advance(6'040u));
        move(40.0f, 20.0f); // off the scrollbar: the track's transition turns back at 6,040
        view.scene.clock.nowMs = 6'056u;
        static_cast<void>(view.Advance(6'056u));
        progress[tickedBeforeRetarget ? 0 : 1] = tree->DebugGetScrollbarVisualState(theme).verticalTrackHotProgress;
    }
    std::cout << "  scrollbar retarget at 6,040: ticked just before " << progress[0] << ", last ticked at 6,016 " << progress[1] << '\n';
    Check(progress[0] > 0.0f && std::fabs(progress[0] - progress[1]) < 0.0005f,
          "W3.4: a scrollbar transition retargeted between ticks starts from where the clock puts it");
    std::cout << "PASS a scrollbar retarget starts from the clock\n";
}

// W3.4 finding 7: the application's clock is the motion clock. A loop that was the view's only
// motion, scrolled out while the application slept on None, is shown again by a preparation at the application's current time:
// that frame's catch-up shows the phase the application's clock gives (no rebase was pending), as a twin ticked all along.
inline void TestLoneLoopShownAgainFollowsARunningApplicationClock()
{
    ScrolledView view;
    ScrolledView twin;
    auto* bar     = view.AddBar(*view.scroll, 8.0f);
    auto* twinBar = twin.AddBar(*twin.scroll, 8.0f);
    view.Frame();
    twin.Frame();
    const DxUi::ThemePalette theme = view.Host().GetTheme();
    const auto at                  = [&](uint64_t ms)
    {
        view.scene.clock.nowMs = ms;
        twin.scene.clock.nowMs = ms;
    };
    uint64_t now = 2'000u;
    for (; now <= 2'200u; now += 20u)
    {
        at(now);
        static_cast<void>(view.Advance(now));
        static_cast<void>(twin.Advance(now));
        view.Frame();
        twin.Frame();
    }
    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    at(now);
    const DxUi::EmbeddedAnimationRequest request = view.Advance(now);
    Check(request.kind == Kind::None, "the view's only loop is held: the application sleeps");
    // The application sleeps; the twin is advanced on the same running clock.
    for (now += 20u; now <= 2'930u; now += 20u)
    {
        at(now);
        static_cast<void>(twin.Advance(now));
        twin.Frame();
    }
    at(now);
    view.scroll->SetScrollOffset(0.0f);
    const WorkCounterScope shown;
    view.Frame();
    const D2D1_RECT_F caught = bar->DebugGetIndeterminateSegmentRect(theme);
    static_cast<void>(twin.Advance(now));
    twin.Frame();
    const D2D1_RECT_F expected = twinBar->DebugGetIndeterminateSegmentRect(theme);
    std::cout << "  lone loop shown again at " << now << " ms on a running application clock: segment (" << caught.left << ", " << caught.right
              << "), ticked all along (" << expected.left << ", " << expected.right << ")\n";
    Check(shown.Delta().frame.tickCatchUps == 1u && SameSegment(caught, expected),
          "W3.4: the frame that shows a lone loop again catches it up to the application's clock");
    std::cout << "PASS a lone loop shown again follows the application's clock\n";
}

// W3.4: what a wake and a smooth-scroll frame cost with 1,000 held requests below a ScrollPanel, each bar at depth 8
// (measured, not judged; Release; `DxUi.EmbeddedTests.exe --measure-unseen-motion-cost`).
inline int MeasureUnseenMotionCost()
{
    ScrolledView view;
    for (size_t index = 0u; index < 1'000u; ++index)
    {
        DxUi::Panel* parent = view.scroll;
        for (int depth = 0; depth < 7; ++depth)
        {
            auto* panel = parent->AddChild<DxUi::Panel>();
            panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 1'000.0f));
            parent = panel;
        }
        static_cast<void>(view.AddBar(*parent, 8.0f + static_cast<float>(index % 40u) * 20.0f));
    }
    static_cast<void>(view.AddBar(*view.scene.root, 150.0f));
    view.Frame();
    uint64_t at = 8'000u;
    static_cast<void>(view.Advance(at));
    view.Frame();
    view.scroll->SetScrollOffset(880.0f);
    view.Frame();
    static_cast<void>(view.Advance(at += 16u));
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const auto us        = [&](LONGLONG ticks) { return static_cast<double>(ticks) * 1'000'000.0 / static_cast<double>(frequency.QuadPart); };
    constexpr int kWakes = 400;
    LONGLONG wakeTicks   = 0;
    for (int index = 0; index < kWakes; ++index)
    {
        LARGE_INTEGER begin{}, end{};
        QueryPerformanceCounter(&begin);
        static_cast<void>(view.Advance(at += 16u));
        QueryPerformanceCounter(&end);
        wakeTicks += end.QuadPart - begin.QuadPart;
    }
    // A smooth scroll that keeps them all out of view: every frame moves the hit revision, so every frame tests every request.
    LONGLONG scrollTicks = 0;
    uint64_t refreshes   = 0u;
    for (int index = 0; index < kWakes; ++index)
    {
        view.scroll->SetScrollOffset(index % 2 == 0 ? 870.0f : 880.0f);
        const WorkCounterScope scope;
        LARGE_INTEGER begin{}, end{};
        QueryPerformanceCounter(&begin);
        static_cast<void>(view.Advance(at += 16u));
        QueryPerformanceCounter(&end);
        scrollTicks += end.QuadPart - begin.QuadPart;
        refreshes += scope.Delta().frame.motionSeenRefreshes;
    }
    std::cout << "unseen-motion cost, 1,000 held loops at depth 8 below a ScrollPanel and one seen keeper:\n"
              << "  wake with nothing moved: " << us(wakeTicks) / kWakes << " us\n"
              << "  wake of a smooth-scroll frame (all retested): " << us(scrollTicks) / kWakes << " us (" << refreshes << " refreshes in " << kWakes
              << " frames)\n";
    return 0;
}

// W5.4: PageIndicator and TabControl state their motion (MotionScheduleAccess::State), so a selection that moves while its
// control is scrolled out is held (0 ticks) and the frame that shows it again catches it up, at the position the clock gives it
// (equal to a twin that stayed seen), still in flight. Each control is run alone, so the counts are its own.
template <typename Control, typename Add, typename Shown> inline void RunSelectionHeldWhileUnseen(const char* name, Add&& add, Shown&& shown, uint32_t target)
{
    ScrolledView view;
    ScrolledView twin;
    Control* const held = add(*view.scroll);
    Control* const seen = add(*twin.scroll);
    view.Frame();
    twin.Frame();
    static_cast<void>(view.Advance(3'000u));
    static_cast<void>(twin.Advance(3'000u));
    held->SetSelectedIndex(target);
    seen->SetSelectedIndex(target);
    for (const uint64_t at : {3'000u, 3'016u}) // the baseline after the pause, then one frame
    {
        static_cast<void>(view.Advance(at));
        static_cast<void>(twin.Advance(at));
    }
    view.Frame();
    twin.Frame();
    const float start = shown(*held);
    Check(start == shown(*seen) && start > 0.0f && start < static_cast<float>(target), "the selection moves on both");

    view.scroll->SetScrollOffset(600.0f);
    view.Frame();
    WorkCounters unseen{};
    bool deadlinesOnly = true; // a held transition asks for one deadline (its settle time), never every frame
    for (const uint64_t at : {3'048u, 3'080u, 3'112u})
    {
        const WorkCounterScope scope;
        deadlinesOnly = view.Advance(at).kind == Kind::Deadline && deadlinesOnly;
        view.Frame();
        unseen.frame.tickCalls += scope.Delta().frame.tickCalls;
        static_cast<void>(twin.Advance(at));
        twin.Frame();
    }
    view.scroll->SetScrollOffset(0.0f);
    const WorkCounterScope back;
    view.Frame();
    const WorkCounters shownAgain = back.Delta();
    twin.Frame();
    const float caught = shown(*held);
    std::cout << "  " << name << " scrolled out: " << unseen.frame.tickCalls << " ticks, " << (deadlinesOnly ? "a deadline" : "frames")
              << " requested; shown again: " << shownAgain.frame.tickCatchUps << " caught up, position " << caught << " (seen twin " << shown(*seen) << ")\n";
    Check(unseen.frame.tickCalls == 0u && deadlinesOnly, "W5.4: a moving selection scrolled out is held: 0 ticks, only its settle deadline asked for");
    Check(shownAgain.frame.tickCatchUps == 1u, "W5.4: the frame that shows it again catches it up once, before it paints");
    Check(caught == shown(*seen) && caught > start && caught < static_cast<float>(target),
          "W5.4: shown again, it is where the clock puts it, equal to its seen twin, still in flight");
}

inline void TestSelectionMotionHeldWhileUnseen()
{
    RunSelectionHeldWhileUnseen<DxUi::PageIndicator>("PageIndicator",
                                                     [](DxUi::Panel& parent)
    {
        auto* const indicator = parent.AddChild<DxUi::PageIndicator>();
        indicator->SetBounds(D2D1::RectF(8.0f, 8.0f, 280.0f, 28.0f));
        indicator->SetPageCount(5u);
        return indicator;
    },
                                                     [](const DxUi::PageIndicator& indicator) { return indicator.DebugGetShownSelectionPosition(); },
                                                     4u);
    RunSelectionHeldWhileUnseen<DxUi::TabControl>("TabControl",
                                                  [](DxUi::Panel& parent)
    {
        auto* const tabs = parent.AddChild<DxUi::TabControl>();
        tabs->SetBounds(D2D1::RectF(8.0f, 8.0f, 280.0f, 100.0f));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
        return tabs;
    },
                                                  // The chrome's left edge in tab units: 0 on the first tab, 1 on the second.
                                                  [](const DxUi::TabControl& tabs)
    {
        const float first  = tabs.DebugGetTabRect(0u).left;
        const float second = tabs.DebugGetTabRect(1u).left;
        return (tabs.DebugGetSelectionIndicatorRect().left - first) / (second - first);
    },
                                                  1u);
    std::cout << "PASS a moving PageIndicator and TabControl selection is held while unseen and caught up when shown\n";
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestLoneUnseenLoop();
    TestSchedulingIgnoresThePaintRegionSwitch();
    TestUnseenTransitionLandsOnce();
    TestTransitionUnseenHalfway();
    TestSelectionMotionHeldWhileUnseen();
    TestDisclosureLongDeltaLandsWhereTheClockSays();
    TestTreeRowsOutOfViewNeedNoTicks();
    TestTreeRowsOutOfViewNeedNoTicksWithAWholeNotch();
    TestCatchUpCostWithAThousandHeldRequests();
    TestUnseenCaretCost();
    TestStoppedWhileUnseenFreezesAtTheClockPhase();
    TestOutOfMotionWhileUnseenFreezesAtTheClockPhase();
    TestSecondUnseenTransitionGetsItsDeadline();
    TestWholeTreeTickKeepsAHeldLoopHeld();
    TestTreeInstalledBySetRootIsHeld();
    TestScrollbarRetargetStartsFromTheClock();
    TestLoneLoopShownAgainFollowsARunningApplicationClock();
    TestFx11UnseenMotionGate();
    TestUnseenMotionParity(gpu);
}
} // namespace UnseenMotionTests
