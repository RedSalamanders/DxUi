#include "Controls.Tests.UnseenMotion.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support/AnimationDispatcher.h"
#include "Support/WorkCounters.h"

#include <iostream>
#include <memory>

// Unseen motion on the window host (W3.4). Every clause that needs no real-time pacing runs on the host's test clock; the
// hitch clause runs on the dispatcher's own clock, since the clamp under test is that clock's.
namespace
{
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;

// A window host with a ScrollPanel whose content holds an indeterminate ProgressBar, a Slider and a focusable TextField.
struct ScrolledScene
{
    AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    DxUi::ScrollPanel* scroll                      = nullptr;
    DxUi::ProgressBar* bar                         = nullptr;
    DxUi::Slider* slider                           = nullptr;
    DxUi::TextField* field                         = nullptr;
    uint64_t clock                                 = 50'000u;
    ScrolledScene(const ScrolledScene&)            = delete;
    ScrolledScene& operator=(const ScrolledScene&) = delete;
    ScrolledScene(ScrolledScene&&)                 = delete;
    ScrolledScene& operator=(ScrolledScene&&)      = delete;
    explicit ScrolledScene(bool withBar)
    {
        DxUi::WindowHost& host = window.Host();
        host.DebugSetAnimationClockForTest(clock);
        auto root = std::make_unique<DxUi::Panel>();
        scroll    = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 140.0f));
        if (withBar)
        {
            bar = scroll->AddChild<DxUi::ProgressBar>();
            bar->SetBounds(D2D1::RectF(8.0f, 8.0f, 250.0f, 24.0f));
        }
        slider = scroll->AddChild<DxUi::Slider>();
        slider->SetBounds(D2D1::RectF(8.0f, 40.0f, 250.0f, 72.0f));
        slider->SetMinimum(0.0);
        slider->SetMaximum(100.0);
        slider->SetValue(20.0);
        field = scroll->AddChild<DxUi::TextField>(L"caret");
        field->SetBounds(D2D1::RectF(8.0f, 84.0f, 250.0f, 116.0f));
        scroll->SetContentHeight(1'200.0f);
        host.SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        if (bar)
            bar->SetIndeterminate(true);
        Render();
    }
    ~ScrolledScene()
    {
        window.Host().DebugSetAnimationClockForTest(std::nullopt);
    }
    void TickAt(uint64_t at)
    {
        clock = at;
        window.Host().DebugSetAnimationClockForTest(clock);
        static_cast<void>(window.Host().DebugAnimationTickForTest(clock));
    }
    // One whole frame, rendered now (the catch-up runs in it).
    void Render()
    {
        window.PumpMessages(20u);
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture, true), "the unseen-motion window renders a frame");
    }
};

template <class Condition> [[nodiscard]] bool PumpUntilCondition(Condition&& reached)
{
    constexpr ULONGLONG kLimitMs = 20'000u;
    const ULONGLONG started      = GetTickCount64();
    for (ULONGLONG elapsedMs = 0u; elapsedMs < kLimitMs; elapsedMs = GetTickCount64() - started)
    {
        MSG msg{};
        if (PeekMessageW(&msg, nullptr, 0u, 0u, PM_REMOVE) == FALSE)
        {
            static_cast<void>(MsgWaitForMultipleObjectsEx(0u, nullptr, static_cast<DWORD>(kLimitMs - elapsedMs), QS_ALLINPUT, MWMO_INPUTAVAILABLE));
            continue;
        }
        static_cast<void>(DispatchQueuedMessageForTest(msg));
        if (reached())
            return true;
    }
    return false;
}
} // namespace

// A loop scrolled out of its ScrollPanel's viewport is held: its host schedules no tick and wakes nothing (0 Tick calls).
// Scrolled back, the frame that shows it ticks it first, at the frame's time, so it paints in phase with a bar that ticked
// all along on the same clock; after that frame the host waits on the dispatcher for the next one with no further input.
void TestUnseenMotionNativeLoopHoldsAndCatchesUpBeforePaint()
{
    ScrolledScene scene(true);
    ScrolledScene reference(true);
    DxUi::WindowHost& host         = scene.window.Host();
    const DxUi::ThemePalette theme = host.GetTheme();
    for (uint64_t at = 50'016u; at <= 50'160u; at += 16u)
    {
        scene.TickAt(at);
        reference.TickAt(at);
    }
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 1u, "the seen loop asks for every frame");

    uint64_t heldUnseen = 0u;
    {
        const WorkCounterScope scrolled;
        scene.scroll->SetScrollOffset(600.0f);
        scene.Render();
        heldUnseen = scrolled.Delta().frame.tickHeldUnseen;
    }
    for (uint64_t at = 50'176u; at <= 50'716u; at += 16u)
    {
        {
            // The counters are the thread's: the scene's wake is measured alone, the reference's outside the scope.
            const WorkCounterScope out;
            scene.TickAt(at);
            const WorkCounters work = out.Delta();
            Require(work.frame.tickCalls == 0u, "W3.4: 0 ticks from a loop scrolled out of view");
        }
        reference.TickAt(at);
    }
    Require(heldUnseen == 1u, "the scrolled-out loop is found unseen once, by the frame that scrolled it out");
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 0u && ! host.DebugHasActiveAnimationSubscription(),
            "W3.4: a host whose only motion is unseen holds no wake and no dispatcher subscription");

    scene.scroll->SetScrollOffset(0.0f);
    const WorkCounterScope shown;
    scene.Render();
    const WorkCounters work = shown.Delta();
    Require(work.frame.tickCatchUps == 1u && work.frame.catchUpLayoutRepeats == 0u, "W3.4: the frame that shows the loop ticks it once first");
    reference.Render();
    const D2D1_RECT_F caught   = scene.bar->DebugGetIndeterminateSegmentRect(theme);
    const D2D1_RECT_F expected = reference.bar->DebugGetIndeterminateSegmentRect(theme);
    Require(caught.left == expected.left && caught.right == expected.right, "W3.4: the shown loop is in phase with one that ticked all along");
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 1u && host.DebugHasActiveAnimationSubscription(),
            "W3.4: after the catch-up frame the host is subscribed for the next frame without other input");
    std::cout << "  native unseen loop: " << work.frame.tickCatchUps << " catch-up tick(s), held from " << 50'176u << " to " << 50'716u << " ms\n";
}

// W3.4 answer 3(a): the disclosure chevron runs on the host's clock; a stall while it is seen does not jump it, because the
// native clock adds at most its hitch clamp for one frame. A stall longer than the whole rotation leaves it unfinished.
void TestUnseenMotionNativeDisclosureDoesNotJumpOnAHitchWhileSeen()
{
    auto& dispatcher = DxUi::Ui::AnimationDispatcher::GetInstance();
    AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
    auto root    = std::make_unique<DxUi::Panel>();
    auto* button = root->AddChild<DxUi::Button>(L"Details");
    button->SetBounds(D2D1::RectF(8.0f, 8.0f, 200.0f, 40.0f));
    button->SetDisclosureExpanded(false);
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(50u);
    button->SetDisclosureExpanded(true);
    uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    Require(PumpUntilCondition([&] { return DxUi::Detail::Work().frame.tickCalls != ticks; }), "the rotation ticks");
    const float before = button->DebugGetDisclosureAnimationProgress();
    Require(before < 1.0f, "the rotation is in flight");
    const uint64_t clampMs = dispatcher.DebugGetHitchClampUsForTest() / 1'000u;
    // A stall twice the rotation's whole 240 ms: an unclamped clock would finish it at the next tick.
    Sleep(static_cast<DWORD>((std::max)(clampMs * 4u, uint64_t{480u})));
    ticks = DxUi::Detail::Work().frame.tickCalls;
    Require(PumpUntilCondition([&] { return DxUi::Detail::Work().frame.tickCalls != ticks; }), "the rotation ticks after the stall");
    const float after = button->DebugGetDisclosureAnimationProgress();
    std::cout << "  native disclosure across a stall: " << before << " -> " << after << " (clamp " << clampMs << " ms)\n";
    Require(after > before && after < 1.0f, "W3.4: a stall while seen moves the chevron by at most the clock's hitch clamp, not the stall");
}

// W3.4 additions B and answer 2, measured (not gated): what an unseen transition's landing and an unseen caret's flips cost
// today on the window host, whose every invalidation still marks the whole window (W4.9).
void TestUnseenMotionNativeCostOfUnseenWork()
{
    {
        ScrolledScene scene(false);
        DxUi::WindowHost& host = scene.window.Host();
        scene.scroll->SetScrollOffset(600.0f);
        scene.Render();
        Require(scene.slider->RequestValue(host, 80.0), "an unseen value animation starts");
        const auto wake = host.DebugGetFrameScheduleWakeForTest();
        Require(wake.kind == 2u, "an unseen transition waits for one deadline: its settle time");
        {
            const WorkCounterScope early;
            scene.TickAt(wake.dueTickMs - 1u);
            Require(early.Delta().frame.tickCalls == 0u, "nothing ticks before the settle time");
        }
        const WorkCounterScope landing;
        scene.TickAt(wake.dueTickMs);
        scene.window.PumpMessages(100u);
        const WorkCounters work = landing.Delta();
        Require(work.frame.tickCalls == 1u && scene.slider->DebugGetDisplayedValue() == 80.0, "W3.4: one Tick at the settle time lands it");
        Require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "and nothing is left scheduled");
        std::cout << "  native unseen landing: " << work.frame.tickCalls << " tick, " << work.frame.invalidations << " invalidation(s), " << work.frame.renders
                  << " render(s), " << work.frame.presents << " present(s)\n";
    }
    {
        ScrolledScene scene(false);
        DxUi::WindowHost& host = scene.window.Host();
        host.DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{530u, 0u});
        host.SetFocusControl(scene.field, false);
        // W5.4: the field's focus look moves under spring.micro; it lands before the caret is counted.
        scene.TickAt(scene.clock + 1'000u);
        scene.TickAt(scene.clock + 16u);
        scene.scroll->SetScrollOffset(600.0f);
        scene.Render();
        const WorkCounterScope flips;
        size_t flipCount = 0u;
        for (; flipCount < 10u; ++flipCount)
        {
            const auto wake = host.DebugGetFrameScheduleWakeForTest();
            if (wake.kind != 2u)
                break;
            scene.TickAt(wake.dueTickMs);
            scene.window.PumpMessages(50u);
        }
        const WorkCounters work = flips.Delta();
        Require(flipCount == 10u, "an unseen focused caret keeps blinking (W3.2's rules are untouched by W3.4)");
        std::cout << "  native unseen caret: " << flipCount << " flips at 530 ms (" << (1'000.0 / 530.0) << " wakes/s): " << work.frame.tickCalls << " ticks, "
                  << work.frame.invalidations << " invalidations, " << work.frame.renders << " renders, " << work.frame.presents << " presents\n";
        host.SetFocusControl(nullptr, false);
        host.DebugSetCaretBlinkSettingsForTest(std::nullopt);
    }
}

// W3.4 fix 2: a host hidden only through an ancestor latches that at a wake, and only a later wake releases the latch;
// with only held loops nothing wakes it again (no probe). The catch-up reads the window's visibility now, never that latch:
// after the ancestor shows, the frame that scrolls a held loop back catches it up and asks for the next frame. The wake that
// sets the latch is driven here by DebugAnimationTickForTest.
namespace
{
bool RunHiddenAncestorLatchCase(bool hideAncestor)
{
    wil::unique_hwnd parent(CreateWindowExW(
        WS_EX_NOACTIVATE, L"STATIC", L"unseen motion parent", WS_OVERLAPPED, -32000, -32000, 360, 240, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
    Require(parent != nullptr, "the parent window is created");
    AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
    SetWindowLongPtrW(window.Hwnd(), GWL_STYLE, WS_CHILD | WS_VISIBLE);
    Require(SetParent(window.Hwnd(), parent.get()) != nullptr || GetLastError() == ERROR_SUCCESS, "the host window becomes a child");
    SetWindowPos(window.Hwnd(), nullptr, 0, 0, 320, 200, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    DxUi::WindowHost& host = window.Host();
    EnableMotionForTest(host);
    uint64_t clock = 70'000u;
    host.DebugSetAnimationClockForTest(clock);
    const auto releaseClock = wil::scope_exit([&host]() noexcept { host.DebugSetAnimationClockForTest(std::nullopt); });
    auto root               = std::make_unique<DxUi::Panel>();
    auto* scroll            = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 140.0f));
    auto* bar = scroll->AddChild<DxUi::ProgressBar>();
    bar->SetBounds(D2D1::RectF(8.0f, 8.0f, 250.0f, 24.0f));
    scroll->SetContentHeight(1'200.0f);
    host.SetRoot(std::move(root));
    ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
    bar->SetIndeterminate(true);
    const auto render = [&]
    {
        window.PumpMessages(20u);
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture, true), "the window renders a frame");
    };
    const auto tickAt = [&](uint64_t at)
    {
        clock = at;
        host.DebugSetAnimationClockForTest(clock);
        static_cast<void>(host.DebugAnimationTickForTest(clock));
    };
    render();
    for (uint64_t at = 70'016u; at <= 70'160u; at += 16u)
        tickAt(at);
    scroll->SetScrollOffset(600.0f);
    render();
    tickAt(70'176u);
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "the scrolled-out loop is held and nothing is scheduled");
    // The ancestor hides; one wake observes it.
    if (hideAncestor)
        ShowWindow(parent.get(), SW_HIDE);
    tickAt(70'200u);
    if (hideAncestor)
        ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
    window.PumpMessages(50u);
    // Scrolled back: the frame that shows the loop should tick it first and subscribe for the next frame.
    for (uint64_t at = 70'216u; at <= 70'700u; at += 16u)
    {
        clock = at;
        host.DebugSetAnimationClockForTest(clock);
    }
    scroll->SetScrollOffset(0.0f);
    const WorkCounterScope shown;
    render();
    const WorkCounters work = shown.Delta();
    const auto wake         = host.DebugGetFrameScheduleWakeForTest();
    std::cout << "  native hidden-ancestor latch (ancestor hidden " << hideAncestor << "): " << work.frame.tickCatchUps << " catch-up(s), wake kind "
              << static_cast<int>(wake.kind) << ", subscribed " << host.DebugHasActiveAnimationSubscription() << '\n';
    const bool caughtUp = work.frame.tickCatchUps == 1u && wake.kind == 1u;
    SetParent(window.Hwnd(), nullptr);
    return caughtUp;
}
} // namespace

void TestUnseenMotionNativeCatchUpAfterAnAncestorShowsAgain()
{
    Require(RunHiddenAncestorLatchCase(false), "control: without the ancestor's hide, the frame that scrolls the loop back catches it up");
    Require(RunHiddenAncestorLatchCase(true),
            "W3.4: after an ancestor's hide and show, the frame that scrolls a held loop back catches it up and asks for frames");
}

// W3.4 (the native oracle's intermittent step-1 difference): a loop started before its bar had a host is seeded by its
// first paint on the host's clock, so its phase never depends on when its first tick happens to come. Two hosts paint at the
// same clock; one is ticked at that clock and 16 ms later, the other only 16 ms later (its first wake came late): the same
// segment.
void TestUnseenMotionNativeLoopPhaseDoesNotDependOnTheFirstTick()
{
    struct Scene
    {
        Scene()                        = default;
        Scene(const Scene&)            = delete;
        Scene& operator=(const Scene&) = delete;
        Scene(Scene&&)                 = delete;
        Scene& operator=(Scene&&)      = delete;
        ~Scene()                       = default;
        AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
        DxUi::ProgressBar* bar = nullptr;
    };
    Scene scenes[2];
    for (Scene& scene : scenes)
    {
        DxUi::WindowHost& host = scene.window.Host();
        EnableMotionForTest(host);
        host.DebugSetAnimationClockForTest(90'000u);
        auto root = std::make_unique<DxUi::Panel>();
        scene.bar = root->AddChild<DxUi::ProgressBar>();
        scene.bar->SetBounds(D2D1::RectF(8.0f, 8.0f, 250.0f, 24.0f));
        scene.bar->SetIndeterminate(true); // no host yet: the loop has no start
        host.SetRoot(std::move(root));
        ShowWindow(scene.window.Hwnd(), SW_SHOWNOACTIVATE);
        DxUi::WindowHostBitmapCapture capture;
        Require(host.DebugCaptureBitmap(capture, true), "the loop's first frame renders at 90,000 ms");
    }
    const auto releaseClocks = wil::scope_exit([&scenes]() noexcept
    {
        for (Scene& scene : scenes)
            scene.window.Host().DebugSetAnimationClockForTest(std::nullopt);
    });
    const auto tickAt        = [](Scene& scene, uint64_t at)
    {
        scene.window.Host().DebugSetAnimationClockForTest(at);
        static_cast<void>(scene.window.Host().DebugAnimationTickForTest(at));
    };
    tickAt(scenes[0], 90'000u);
    tickAt(scenes[0], 90'016u);
    tickAt(scenes[1], 90'016u);
    tickAt(scenes[0], 90'500u);
    tickAt(scenes[1], 90'500u);
    const DxUi::ThemePalette theme = scenes[0].window.Host().GetTheme();
    const D2D1_RECT_F early        = scenes[0].bar->DebugGetIndeterminateSegmentRect(theme);
    const D2D1_RECT_F late         = scenes[1].bar->DebugGetIndeterminateSegmentRect(theme);
    std::cout << "  loop at 90,500 ms, first ticked at 90,000: (" << early.left << ", " << early.right << "); first ticked at 90,016: (" << late.left << ", "
              << late.right << ")\n";
    Require(early.left == late.left && early.right == late.right && early.right > early.left,
            "W3.4: a loop's phase depends on the clock since its first paint, not on when its first tick came");
}

// W3.4: a window host that cannot be seen holds its motion as a control outside every viewport does. A seen loop in a window
// that is minimized, hidden, has its presentation turned off or whose parent is hidden gets no Tick and presents nothing for
// 528 ms of the clock; shown again, the first frame it presents shows the phase of a twin ticked all along (the catch-up ticks
// it before that frame paints), and the next wake keeps it in phase. The show's messages are dispatched one by one and the
// segment is read at the window's first present; a child shown again by its parent gets no message, so its frame is rendered
// at once.
void TestUnseenMotionNativeWindowShownAgainCatchesUpItsFirstFrame()
{
    enum class Mode
    {
        Minimize,
        HideWindow,
        PresentationOff,
        HiddenParent
    };
    constexpr const char* kNames[] = {"minimized", "hidden", "presentation off", "hidden parent"};
    for (const Mode mode : {Mode::Minimize, Mode::HideWindow, Mode::PresentationOff, Mode::HiddenParent})
    {
        const char* const name = kNames[static_cast<int>(mode)];
        wil::unique_hwnd parent;
        ScrolledScene scene(true);
        ScrolledScene twin(true);
        DxUi::WindowHost& host = scene.window.Host();
        if (mode == Mode::HiddenParent)
        {
            parent.reset(CreateWindowExW(WS_EX_NOACTIVATE,
                                         L"STATIC",
                                         L"unseen motion parent",
                                         WS_OVERLAPPED,
                                         -32000,
                                         -32000,
                                         360,
                                         240,
                                         nullptr,
                                         nullptr,
                                         GetModuleHandleW(nullptr),
                                         nullptr));
            Require(parent != nullptr, "the parent window is created");
            SetWindowLongPtrW(scene.window.Hwnd(), GWL_STYLE, WS_CHILD | WS_VISIBLE);
            static_cast<void>(SetParent(scene.window.Hwnd(), parent.get()));
            SetWindowPos(scene.window.Hwnd(), nullptr, 0, 0, 320, 200, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
            scene.Render();
        }
        const auto unparent = wil::scope_exit([&]() noexcept
        {
            if (parent)
                static_cast<void>(SetParent(scene.window.Hwnd(), nullptr));
        });
        uint64_t at         = 50'016u;
        for (; at <= 50'160u; at += 16u)
        {
            scene.TickAt(at);
            twin.TickAt(at);
        }
        at -= 16u;
        Require(host.DebugGetFrameScheduleWakeForTest().kind == 1u, "the seen loop asks for every frame");
        switch (mode)
        {
            case Mode::Minimize: ShowWindow(scene.window.Hwnd(), SW_SHOWMINNOACTIVE); break;
            case Mode::HideWindow: ShowWindow(scene.window.Hwnd(), SW_HIDE); break;
            case Mode::PresentationOff: Require(SUCCEEDED(host.SetNativePresentationVisible(false)), "the presentation turns off"); break;
            case Mode::HiddenParent: ShowWindow(parent.get(), SW_HIDE); break;
        }
        scene.window.PumpMessages(20u);
        // The counters are the thread's: the scene's wakes are measured alone, the twin's outside their scope. Nothing is pumped
        // meanwhile, so neither window paints.
        uint64_t sceneTicks    = 0u;
        uint64_t scenePresents = 0u;
        const auto sceneWake   = [&](uint64_t wakeAt)
        {
            const WorkCounterScope hidden;
            scene.TickAt(wakeAt);
            const WorkCounters delta = hidden.Delta();
            sceneTicks += delta.frame.tickCalls;
            scenePresents += delta.frame.presents;
        };
        at += 16u;
        sceneWake(at); // the wake that observes the hide
        twin.TickAt(at);
        for (at += 16u; at <= 50'700u; at += 16u)
        {
            sceneWake(at);
            twin.TickAt(at);
        }
        at -= 16u;
        const bool subscribed = host.DebugHasActiveAnimationSubscription();
        switch (mode)
        {
            case Mode::Minimize:
            case Mode::HideWindow: ShowWindow(scene.window.Hwnd(), SW_SHOWNOACTIVATE); break;
            case Mode::PresentationOff: Require(SUCCEEDED(host.SetNativePresentationVisible(true)), "the presentation turns on"); break;
            case Mode::HiddenParent: ShowWindow(parent.get(), SW_SHOWNOACTIVATE); break;
        }
        // The scene's own presents: the twin's window paints in the same message loop.
        const auto scenePresentAttempts = [&host] { return host.DebugGetFullPresentAttemptCount() + host.DebugGetPartialPresentAttemptCount(); };
        const uint64_t presentsBefore   = scenePresentAttempts();
        const WorkCounterScope shown;
        const DxUi::ThemePalette theme = host.GetTheme();
        D2D1_RECT_F first{};
        bool presented = false;
        if (mode == Mode::HiddenParent)
        {
            // No message reaches a child window when its parent shows it again, and a dispatcher wake may come before its
            // first paint: the frame is rendered at once, before any message is dispatched (a capture renders through the
            // same frame, catch-up included).
            DxUi::WindowHostBitmapCapture capture;
            presented = host.DebugCaptureBitmap(capture, true);
            first     = scene.bar->DebugGetIndeterminateSegmentRect(theme);
        }
        for (const ULONGLONG started = GetTickCount64(); ! presented && GetTickCount64() - started < 2'000u;)
        {
            MSG message{};
            if (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE))
                static_cast<void>(DispatchQueuedMessageForTest(message));
            else
                static_cast<void>(MsgWaitForMultipleObjectsEx(0u, nullptr, 20u, QS_ALLINPUT, MWMO_INPUTAVAILABLE));
            if (scenePresentAttempts() != presentsBefore && host.DebugGetLastPresentResult() == S_OK)
            {
                presented = true;
                first     = scene.bar->DebugGetIndeterminateSegmentRect(theme);
            }
        }
        const WorkCounters work    = shown.Delta();
        const D2D1_RECT_F expected = twin.bar->DebugGetIndeterminateSegmentRect(theme);
        scene.window.PumpMessages(50u);
        scene.TickAt(at + 16u);
        twin.TickAt(at + 16u);
        const D2D1_RECT_F next     = scene.bar->DebugGetIndeterminateSegmentRect(theme);
        const D2D1_RECT_F nextTwin = twin.bar->DebugGetIndeterminateSegmentRect(theme);
        std::cout << "  window " << name << " for " << (at - 50'160u) << " ms of the clock: " << sceneTicks << " tick(s) and " << scenePresents
                  << " present(s) while unseen, subscribed " << subscribed << "; first frame after the show " << (presented ? "" : "NOT ") << "presented: ("
                  << first.left << ", " << first.right << ") vs twin (" << expected.left << ", " << expected.right << "), " << work.frame.tickCatchUps
                  << " catch-up(s); next wake (" << next.left << ", " << next.right << ") vs twin (" << nextTwin.left << ", " << nextTwin.right << ")\n";
        Require(sceneTicks == 0u && scenePresents == 0u, "W3.4: a window that cannot be seen ticks and presents nothing");
        Require(mode == Mode::HiddenParent || ! subscribed, "W3.4: a window that cannot be seen leaves its dispatcher");
        Require(presented, "the window presents a frame after the show");
        // A scheduled tick or the paint itself can catch the loop up. Both deliver the same phase at the first successful frame.
        Require(first.left == expected.left && first.right == expected.right && expected.right > expected.left,
                "W3.4: the first frame a window presents after the show shows its loop at the phase the clock gives it");
        Require(next.left == nextTwin.left && next.right == nextTwin.right, "W3.4: the loop runs on in phase after the show");
    }
}
