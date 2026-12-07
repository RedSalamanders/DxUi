#pragma once
// Unseen motion (plan item W3.4; Specs/Rendering/Rendering_Win32Host.md, "Unseen motion"): the "unseen-motion" script of the
// incremental-versus-fresh oracle, shared by the embedded suite (Tests/Embedded/Embedded.Tests.UnseenMotion.h) and the native
// suite (Tests/Controls/Controls.Tests.IncrementalParity.cpp). Include after Support.Tests.IncrementalParity.h.
//
// The incremental scene holds the motion it cannot see: an indeterminate ProgressBar, a Slider's value, a ThroughputGraph's
// latest value and a disclosure chevron inside a ScrollPanel that scrolls them out and back, and a ProgressBar on a TabControl
// page that is unselected and selected again. The fresh scene holds nothing (MotionScheduleAccess::IsSeen is true while the
// oracle prepares it), so it ticks every frame on the same clock: the two frames agree only if motion shown again is at its
// clock-correct state in the first frame that shows it, a loop in phase and a transition finished or mid-way, never restarted.
// A ProgressBar outside the ScrollPanel animates throughout, so an embedded view's timeline advances in both scenes alike.
//
// The negative control's subject is a test class, TickStampControl, held and caught up through the diagnostics seam
// Detail::SetMotionStateForTest. Since W5.4 no library class paints state that only its own Tick advances: every held library
// control draws its motion from the host clock, so a skipped catch-up leaves their pixels right (which the scripts without the
// stamp check positively). Do not replace the subject with a library control: none of them can fail the negative control.
#include <DxUi/DxUi.h>

#include <array>
#include <memory>
#include <typeinfo>

namespace UnseenMotionScript
{
using namespace IncrementalParity;

enum UnseenSlot : size_t
{
    kUnseenRoot,
    kKeeper,
    kScroll,
    kScrolledBar,
    kScrolledSlider,
    kScrolledGraph,
    kScrolledDisclosure,
    kTabs,
    kTabBar,
    kScrolledTickStamp,
    kUnseenSlotCount,
};
static_assert(kUnseenSlotCount <= kParitySlots);

inline constexpr float kOutOfViewOffsetDip = 900.0f;

// Test-only: its picture is the time from its first paint to its own last Tick, which nothing else advances (relative, as a
// library loop's phase is, so two scenes whose clocks differ by an offset agree). Held while scrolled out and shown again
// without a catch-up, it still paints the tick before it went out.
class TickStampControl final : public DxUi::Control
{
public:
    TickStampControl() noexcept
    {
        // It paints only within its bounds and changes its pixels only through its own invalidation: a host can then tell
        // when it is out of view and hold it, as it does a library control.
        DeclarePaintOverhang();
    }
    TickStampControl(const TickStampControl&)            = delete;
    TickStampControl(TickStampControl&&)                 = delete;
    TickStampControl& operator=(const TickStampControl&) = delete;
    TickStampControl& operator=(TickStampControl&&)      = delete;
    ~TickStampControl() override                         = default;

    // Its motion, as the seam asks a stated class: a loop that never settles.
    static void StateMotion(const DxUi::ControlHost&, const DxUi::Control&, bool& loop, uint64_t& settleTickMs) noexcept
    {
        loop         = true;
        settleTickMs = 0u;
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        // Its loop is asked for by its first paint, as a library control's is, once the host has laid it out: a request
        // made before then would find it unseen and hold it from the start.
        if (! _requested)
        {
            _requested = true;
            _originMs  = host.GetAnimationTickMs();
            DxUi::MotionScheduleAccess::RequestMotion(host, *this, true, 0u);
        }
        ID2D1DeviceContext* const context = host.GetDeviceContext();
        if (! context)
            return;
        const D2D1_RECT_F bounds = GetBounds();
        const uint64_t shownMs   = _ticked ? _tickedMs - _originMs : 0u;
        const float fraction     = static_cast<float>(shownMs % kPeriodMs) / static_cast<float>(kPeriodMs);
        const D2D1_RECT_F filled = D2D1::RectF(bounds.left, bounds.top, bounds.left + (bounds.right - bounds.left) * fraction, bounds.bottom);
        if (ID2D1SolidColorBrush* const brush = host.GetSolidBrush(D2D1::ColorF(0.1f, 0.4f, 0.8f, 1.0f)))
            context->FillRectangle(filled, brush);
    }
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        if (! _ticked || nowTickMs != _tickedMs)
        {
            _ticked   = true;
            _tickedMs = nowTickMs;
            Invalidate(host);
        }
        return true;
    }

private:
    static constexpr uint64_t kPeriodMs = 997u;
    uint64_t _tickedMs                  = 0u;
    bool _ticked                        = false;
    mutable uint64_t _originMs          = 0u;
    mutable bool _requested             = false;
};

// Registers TickStampControl's motion with the seam for its lifetime (thread-local, as the seam is).
class TickStampMotionRegistration final
{
public:
    TickStampMotionRegistration() noexcept
    {
        DxUi::Detail::SetMotionStateForTest(&typeid(TickStampControl), &TickStampControl::StateMotion);
    }
    ~TickStampMotionRegistration()
    {
        DxUi::Detail::SetMotionStateForTest(nullptr, nullptr);
    }
    TickStampMotionRegistration(const TickStampMotionRegistration&)            = delete;
    TickStampMotionRegistration(TickStampMotionRegistration&&)                 = delete;
    TickStampMotionRegistration& operator=(const TickStampMotionRegistration&) = delete;
    TickStampMotionRegistration& operator=(TickStampMotionRegistration&&)      = delete;
};

template <typename Scene, bool kWithTickStamp = true> void BuildUnseenMotionScene(Scene& scene)
{
    // A native scene's window is hidden by default, and a hidden host ticks nothing: this script needs it shown (without
    // activation, off screen).
    if constexpr (requires { scene.ShowWithoutActivation(); })
        scene.ShowWithoutActivation();
    DxUi::ThemePalette theme = ParityTheme(false);
    theme.reducedMotion      = false;
    scene.Host().SetTheme(theme);
    auto root          = std::make_unique<DxUi::Panel>();
    auto& slots        = scene.slots;
    slots[kUnseenRoot] = root.get();
    auto* keeper       = root->AddChild<DxUi::ProgressBar>();
    keeper->SetBounds(D2D1::RectF(12, 12, 300, 28));
    keeper->SetIndeterminate(true);
    slots[kKeeper] = keeper;

    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(12, 40, 320, 300));
    auto* bar = scroll->AddChild<DxUi::ProgressBar>();
    bar->SetBounds(D2D1::RectF(20, 52, 290, 68));
    bar->SetIndeterminate(true);
    auto* slider = scroll->AddChild<DxUi::Slider>();
    slider->SetBounds(D2D1::RectF(20, 80, 290, 112));
    slider->SetMinimum(0.0);
    slider->SetMaximum(100.0);
    slider->SetValue(20.0);
    auto* graph = scroll->AddChild<DxUi::ThroughputGraph>();
    graph->SetBounds(D2D1::RectF(20, 120, 290, 220));
    const std::array<DxUi::ThroughputGraphSample, 2u> samples{DxUi::ThroughputGraphSample{.value = 1.0}, DxUi::ThroughputGraphSample{.value = 2.0}};
    graph->SetSamples(samples);
    auto* disclosure = scroll->AddChild<DxUi::Button>(L"Details");
    disclosure->SetBounds(D2D1::RectF(20, 232, 200, 264));
    disclosure->SetDisclosureExpanded(false);
    TickStampControl* stamp = nullptr;
    if constexpr (kWithTickStamp)
    {
        stamp = scroll->AddChild<TickStampControl>();
        stamp->SetBounds(D2D1::RectF(20, 272, 290, 286));
    }
    scroll->SetContentHeight(1'400.0f);
    slots[kScroll]             = scroll;
    slots[kScrolledBar]        = bar;
    slots[kScrolledSlider]     = slider;
    slots[kScrolledGraph]      = graph;
    slots[kScrolledDisclosure] = disclosure;

    auto* tabs = root->AddChild<DxUi::TabControl>();
    tabs->SetBounds(D2D1::RectF(340, 40, 640, 300));
    auto* busy   = tabs->AddTab<DxUi::Panel>(L"Busy");
    auto* tabBar = busy->AddChild<DxUi::ProgressBar>();
    tabBar->SetBounds(D2D1::RectF(360, 120, 620, 136));
    tabBar->SetIndeterminate(true);
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Other"));
    slots[kTabs]              = tabs;
    slots[kTabBar]            = tabBar;
    slots[kScrolledTickStamp] = stamp;
    scene.SetRoot(std::move(root));
}

// Starts a transition on every scrolled control from where it stands.
template <typename Scene> void StartScrolledTransitions(Scene& scene, Rng& rng)
{
    auto& slots         = scene.slots;
    auto* slider        = static_cast<DxUi::Slider*>(slots[kScrolledSlider]);
    auto* graph         = static_cast<DxUi::ThroughputGraph*>(slots[kScrolledGraph]);
    auto* button        = static_cast<DxUi::Button*>(slots[kScrolledDisclosure]);
    const double target = slider->GetValue() < 50.0 ? 80.0 : 20.0;
    static_cast<void>(slider->RequestValue(scene.Host(), target));
    const std::array<DxUi::ThroughputGraphSample, 2u> samples{DxUi::ThroughputGraphSample{.value = 1.0},
                                                              DxUi::ThroughputGraphSample{.value = 1.0 + static_cast<double>(rng.Below(40u))}};
    graph->SetSamples(samples);
    button->SetDisclosureExpanded(! button->GetDisclosureExpanded().value_or(false));
}

template <typename Scene> void ScrollTo(Scene& scene, float offsetDip)
{
    static_cast<DxUi::ScrollPanel*>(scene.slots[kScroll])->SetScrollOffset(offsetDip);
}

template <typename Scene> void SelectTab(Scene& scene, size_t index)
{
    static_cast<DxUi::TabControl*>(scene.slots[kTabs])->SetSelectedIndex(index);
}

template <typename Scene> void StepUnseenMotion(Scene& scene, Rng& rng, size_t step)
{
    // A fixed opening covers each case once; random steps follow.
    switch (step)
    {
        case 1u:
            NoteStep("transitions start, seen");
            StartScrolledTransitions(scene, rng);
            scene.Advance(16u);
            return;
        case 2u:
            NoteStep("in flight");
            scene.Advance(40u);
            return;
        case 3u:
            NoteStep("scrolled out half way");
            ScrollTo(scene, kOutOfViewOffsetDip);
            scene.Advance(16u);
            return;
        case 4u:
            NoteStep("unseen, the clock runs");
            scene.Advance(30u + rng.Below(60u));
            return;
        case 5u:
            NoteStep("scrolled back: mid-way or finished, from the clock");
            ScrollTo(scene, 0.0f);
            return;
        case 6u:
            NoteStep("transitions start and the panel scrolls out at once");
            StartScrolledTransitions(scene, rng);
            ScrollTo(scene, kOutOfViewOffsetDip);
            return;
        case 7u:
        case 8u:
        case 9u:
            NoteStep("unseen while they settle");
            scene.Advance(120u);
            return;
        case 10u:
            NoteStep("scrolled back after they landed");
            ScrollTo(scene, 0.0f);
            return;
        case 11u:
            NoteStep("the busy tab is unselected");
            SelectTab(scene, 1u);
            scene.Advance(16u);
            return;
        case 12u:
            NoteStep("the clock runs while it is hidden");
            scene.Advance(170u + rng.Below(400u));
            return;
        case 13u:
            NoteStep("the busy tab is selected again");
            SelectTab(scene, 0u);
            return;
        default: break;
    }
    switch (rng.Below(6u))
    {
        case 0u:
            NoteStep("advance");
            scene.Advance(8u + rng.Below(120u));
            break;
        case 1u:
            NoteStep("scroll out");
            ScrollTo(scene, 300.0f + static_cast<float>(rng.Below(600u)));
            break;
        case 2u:
            NoteStep("scroll back part way or whole");
            ScrollTo(scene, rng.Below(2u) == 0u ? 0.0f : static_cast<float>(rng.Below(120u)));
            break;
        case 3u:
            NoteStep("transitions start");
            StartScrolledTransitions(scene, rng);
            break;
        case 4u:
            NoteStep("tab switch");
            SelectTab(scene, rng.Below(2u));
            break;
        default:
            NoteStep("long advance");
            scene.Advance(200u + rng.Below(800u));
            break;
    }
}

inline constexpr std::array<uint64_t, 2u> kUnseenMotionSeeds{0x5EED0340A1u, 0x5EED0340B2u};
template <typename Scene, bool kWithTickStamp = true> [[nodiscard]] ParityScript<Scene> UnseenMotionScript()
{
    return {kWithTickStamp ? "unseen-motion" : "unseen-motion-library",
            kUnseenMotionSeeds,
            40u,
            &BuildUnseenMotionScene<Scene, kWithTickStamp>,
            &StepUnseenMotion<Scene>};
}
} // namespace UnseenMotionScript
