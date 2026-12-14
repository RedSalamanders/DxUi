#pragma once
// Scrolling feel on the EmbeddedHost (plan W5.7; Specs/UI/UI_InputAndAccessibility.md, "Scrolling feel"): an application
// that passes its own sample times (PointerEvent::pointer.timeUs) has them kept, one that passes none has its events
// stamped, a touch pan follows the contact exactly and flings from the application's times, and once the fling settles the
// view asks for no advance and prepares nothing (FX9: 0 frames at rest after the settle). Included once, from
// Embedded.Tests.Embedded.cpp (GraphicsFixture, Check, Hr, StoppedTestClock, AnimationRequested).
#include <algorithm>
#include <memory>

namespace EmbeddedScrollFeel
{
// Scenes are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
// An EmbeddedHost at 96 DPI on the suite's WARP device, motion on: a 300 x 200 ScrollPanel over 1000 DIP of content.
class PanScene final
{
public:
    explicit PanScene(ID3D11Device* device)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "scroll feel graphics pool");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "scroll feel attachment");
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = false;
        view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        scroll    = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        scroll->SetContentHeight(1'000.0f);
        view.Controls().SetRoot(std::move(root));
        Hr(view.Prepare(320, 240), "prepare the scroll feel scene");
    }
    ~PanScene()
    {
        view.Detach();
    }
    bool Dispatch(DxUi::PointerAction action, float x, float y, uint64_t timeUs)
    {
        DxUi::PointerEvent event{action, x, y};
        event.pointer = DxUi::PointerDetails{.device = DxUi::PointerDevice::Touch, .id = 5u, .timeUs = timeUs};
        return view.DispatchPointer(event);
    }

    DxUi::EmbeddedHost view;
    DxUi::ScrollPanel* scroll = nullptr;
};
#pragma warning(pop)

__declspec(noinline) inline void TestScrollFeelEmbeddedPanFlingsOnTheApplicationsTimesAndRests(GraphicsFixture& gpu)
{
    PanScene scene(gpu.device.get());
    // Settle the root's discovery tick first, so every later request belongs to the pan.
    uint64_t appMs = 1'000u;
    for (int discovery = 0; discovery < 4 && AnimationRequested(scene.view.GetAnimationRequest()); ++discovery)
        static_cast<void>(scene.view.AdvanceAnimation(appMs += 16u));

    // 1000 DIP/s upward: 8 DIP every 8 ms on the application's own sample clock.
    uint64_t timeUs = 7'000'000u;
    float y         = 190.0f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, 100.0f, y, timeUs), "a touch press on the panel is handled");
    Check(scene.view.Controls().GetPointerDetails().timeUs == timeUs, "the host keeps the sample time the application gave");
    for (int sample = 0; sample < 8; ++sample)
    {
        y -= 8.0f;
        timeUs += 8'000u;
        static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 100.0f, y, timeUs));
    }
    Check(scene.scroll->GetScrollOffset() == 48.0f, "past the 8 DIP slop the content follows the contact exactly (takeover at 16 DIP, six moves of 8)");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 100.0f, y, timeUs), "the lift is handled");
    const float atLift = scene.scroll->GetScrollOffset();
    Check(AnimationRequested(scene.view.GetAnimationRequest()), "a release at 1000 DIP/s flings: the view asks for advances");

    size_t advances = 0u;
    static_cast<void>(scene.view.AdvanceAnimation(appMs += 16u)); // the first advance after a pause sets the baseline
    while (AnimationRequested(scene.view.GetAnimationRequest()) && advances < 1'000u)
    {
        static_cast<void>(scene.view.AdvanceAnimation(appMs += 16u));
        ++advances;
    }
    const float rested = scene.scroll->GetScrollOffset();
    Check(rested > atLift + 300.0f && rested <= atLift + 325.5f, "the fling travels v0 * tau = 325 DIP less the stop's share, then rests");
    Check(advances < 1'000u && ! AnimationRequested(scene.view.GetAnimationRequest()), "W5.7 FX9: at rest the view asks for no advance");
    Hr(scene.view.Prepare(320, 240), "prepare the settled frame");
    const auto settled = scene.view.GetStatistics();
    Check(! AnimationRequested(scene.view.AdvanceAnimation(appMs + 1'000u)) && ! scene.view.NeedsPreparation(), "a later advance at rest does nothing");
    Check(scene.view.Prepare(320, 240) == S_FALSE && scene.view.GetStatistics().preparations == settled.preparations, "and prepares nothing: 0 frames at rest");

    static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Move, 120.0f, 120.0f})); // the mouse, no time given
    Check(scene.view.Controls().GetPointerDetails().timeUs != 0u, "an event without a sample time is stamped by the host");
}

// W5.7 review point 12: the embedded host reads no clock of its own. An event without a sample time is stamped from the
// application's clock (the embedded animation clock), so a pan dispatched at one application instant has no velocity and
// does not fling.
__declspec(noinline) inline void TestScrollFeelEmbeddedUnstampedEventsUseTheApplicationsClock(GraphicsFixture& gpu)
{
    PanScene scene(gpu.device.get());
    uint64_t appMs = 1'000u;
    for (int discovery = 0; discovery < 4 && AnimationRequested(scene.view.GetAnimationRequest()); ++discovery)
        static_cast<void>(scene.view.AdvanceAnimation(appMs += 16u));
    float y = 190.0f;
    Check(scene.Dispatch(DxUi::PointerAction::Down, 100.0f, y, 0u), "an unstamped touch press on the panel is handled");
    const uint64_t applicationUs = scene.view.Controls().GetAnimationTickMs() * 1'000u;
    Check(scene.view.Controls().GetPointerDetails().timeUs == (std::max<uint64_t>)(applicationUs, 1u),
          "W5.7 review point 12: an event without a sample time carries the application's clock, not the host's own");
    for (int sample = 0; sample < 8; ++sample)
    {
        y -= 8.0f;
        static_cast<void>(scene.Dispatch(DxUi::PointerAction::Move, 100.0f, y, 0u));
    }
    Check(scene.scroll->GetScrollOffset() == 48.0f, "the unstamped pan follows the contact");
    Check(scene.Dispatch(DxUi::PointerAction::Up, 100.0f, y, 0u), "the lift is handled");
    Check(! AnimationRequested(scene.view.GetAnimationRequest()),
          "W5.7 review point 12: samples at one application instant have no velocity: the lift does not fling");
}

inline void Run(GraphicsFixture& gpu)
{
    TestScrollFeelEmbeddedPanFlingsOnTheApplicationsTimesAndRests(gpu);
    TestScrollFeelEmbeddedUnstampedEventsUseTheApplicationsClock(gpu);
}
} // namespace EmbeddedScrollFeel
