#include "Controls.Tests.SharedDeviceStack.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.RetainedCaches.h"
#include "GraphicsFixture.h"
#include "Support.Tests.DxgiAdapter.h"
#include "Support/AnimationDispatcher.h"
#include "Support/WorkCounters.h"

#include <DxUi/Embedded.h>

#include <dxgi1_4.h>
#include <psapi.h>

#include <array>
#include <chrono>
#include <format>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "dxgi.lib")

// W2.4's G10 clause without focus: the FX4 sessions' device lifetime, with the menu's own popup window replaced by a hidden
// window attached exactly as MenuPopup attaches (a composition swap chain) and rendered with RenderInitialFrameForShow, so
// nothing is shown or activated. The real FX4 ten-session count stays the interactive Menu suite's.
namespace
{
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;

struct SessionWork
{
    uint64_t d3d11Devices       = 0u;
    uint64_t d2dDevices         = 0u;
    uint64_t compositionDevices = 0u;
};

// One popup session on the calling thread: attach, first frame, detach and destroy.
[[nodiscard]] SessionWork RunPopupSession(bool forceWarp = true, DxUi::WindowHostBitmapCapture* firstFrame = nullptr)
{
    const WorkCounterScope scope;
    {
        AttachedHostWindow popup(DxUi::WindowHost::PresentationMode::CompositionSwapChain, forceWarp);
        auto root = std::make_unique<DxUi::Panel>();
        root->AddChild<DxUi::Label>(L"Session item")->SetBounds(D2D1::RectF(4.0f, 4.0f, 116.0f, 28.0f));
        popup.Host().SetRoot(std::move(root));
        SetWindowPos(popup.Hwnd(), nullptr, 0, 0, 120, 90, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Require(popup.Host().RenderInitialFrameForShow(), "a popup session renders its first frame");
        Require(IsWindowVisible(popup.Hwnd()) == FALSE, "a popup session's window is never shown");
        if (firstFrame)
            Require(popup.Host().DebugCaptureBitmap(*firstFrame, true), "a popup session's first frame is read");
    }
    const WorkCounters work = scope.Delta();
    return {work.resources.d3d11Device.created, work.frame.d2dDevices, work.frame.compositionDevices};
}

// An application's EmbeddedHost on the calling thread, on its own WARP device.
struct EmbeddedView final
{
    EmbeddedView()
    {
        Require(SUCCEEDED(gpu.Create(true)) && SUCCEEDED(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics)), "the application's WARP device");
        Require(SUCCEEDED(view.Attach(graphics, StoppedTestClock())), "the application's EmbeddedHost attaches");
    }
    ~EmbeddedView()
    {
        view.Detach();
    }
    EmbeddedView(const EmbeddedView&)            = delete;
    EmbeddedView& operator=(const EmbeddedView&) = delete;
    EmbeddedView(EmbeddedView&&)                 = delete;
    EmbeddedView& operator=(EmbeddedView&&)      = delete;

    GraphicsFixture gpu;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    DxUi::EmbeddedHost view;
};

// Runs `body` on a new thread (nothing of the test thread's own hosts is shared) and reports its failure, if any.
void OnCleanThread(const std::function<std::string()>& body, const char* context)
{
    std::string failure;
    DWORD threadId = 0u;
    std::thread thread([&]
    {
        threadId = GetCurrentThreadId();
        failure  = body();
    });
    thread.join();
    if (! failure.empty())
        std::cerr << "  " << context << ": " << failure << '\n';
    Require(failure.empty(), context);
    Require(! DxUi::HasSharedDeviceBucketForTest(threadId), "nothing of the thread's shared device stack outlives the thread");
}

[[nodiscard]] std::string Expect(bool condition, std::string_view what)
{
    return condition ? std::string() : std::string(what);
}
} // namespace

void TestSharedDeviceStackKeptAcrossEmbeddedOnlyMenuSessions()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        EmbeddedView application;
        if (DxUi::HasSharedDeviceStackForTest(thread))
            return "an EmbeddedHost created a shared native device stack";
        std::vector<SessionWork> sessions;
        for (int session = 0; session < 11; ++session)
            sessions.push_back(RunPopupSession());
        uint64_t later = 0u;
        for (size_t session = 1u; session < sessions.size(); ++session)
            later += sessions[session].d3d11Devices + sessions[session].d2dDevices + sessions[session].compositionDevices;
        std::cout << std::format("  embedded-only menu sessions: first {} D3D11, {} Direct2D, {} DirectComposition devices; sessions 2 to 11: {} devices\n",
                                 sessions[0].d3d11Devices,
                                 sessions[0].d2dDevices,
                                 sessions[0].compositionDevices,
                                 later);
        if (sessions[0].d3d11Devices != 1u || sessions[0].compositionDevices != 1u)
            return "the first session creates the thread's stack: one D3D11 and one DirectComposition device";
        if (later != 0u)
            return "sessions 2 to 11 of an embedded-only application create no D3D11, Direct2D or DirectComposition device";
        if (DxUi::RetainedSharedDeviceStacks(thread) != 1u)
            return "between sessions the thread holds exactly one retained stack";
        application.view.Detach();
        return Expect(! DxUi::HasSharedDeviceBucketForTest(thread), "the stack is released when the last EmbeddedHost detaches");
    },
        "G10: eleven embedded-only menu sessions");
}

void TestSharedDeviceStackReleasedAtLastDetachWithoutEmbeddedHost()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        for (int session = 0; session < 3; ++session)
        {
            const SessionWork work = RunPopupSession();
            if (work.d3d11Devices != 1u || work.compositionDevices != 1u)
                return "without an EmbeddedHost every session creates its stack, as before W2.4";
            if (DxUi::HasSharedDeviceBucketForTest(thread))
                return "without an EmbeddedHost the stack is released at the last detach";
        }
        return {};
    },
        "no EmbeddedHost: released at the last detach");
}

void TestSharedDeviceStackReleasedWithTheLastEmbeddedHost()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        auto first         = std::make_unique<EmbeddedView>();
        auto second        = std::make_unique<EmbeddedView>();
        static_cast<void>(RunPopupSession());
        first.reset();
        if (! DxUi::HasSharedDeviceStackForTest(thread))
            return "the stack survives while a second EmbeddedHost is still attached";
        if (RunPopupSession().d3d11Devices != 0u)
            return "a session with one EmbeddedHost left reuses the stack";
        second.reset();
        return Expect(! DxUi::HasSharedDeviceBucketForTest(thread), "the last EmbeddedHost's detach releases the stack");
    },
        "two EmbeddedHosts");
}

void TestSharedDeviceStackDeviceLossWhileIdle()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        EmbeddedView application;
        static_cast<void>(RunPopupSession());
        DxUi::MarkRetainedSharedDeviceStackLostForTest(thread);
        const SessionWork recovered = RunPopupSession();
        if (recovered.d3d11Devices != 1u || recovered.compositionDevices != 1u)
            return "after a device loss while idle the next session creates exactly one stack";
        return Expect(RunPopupSession().d3d11Devices == 0u, "and the session after it reuses that stack");
    },
        "device loss while idle");
}

void TestSharedDeviceStackRegistryRowCountsAndDrops()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        EmbeddedView application;
        const auto rowEntries = [&]() -> size_t
        {
            std::vector<DxUi::RetainedCacheCount> counts;
            DxUi::RetainedCacheAccess::Count(application.view.Controls(), counts);
            for (const DxUi::RetainedCacheCount& count : counts)
                if (count.name == "SharedDeviceStack.retained")
                    return count.entries;
            return SIZE_MAX;
        };
        if (rowEntries() != 0u)
            return "the registry counts no stack before the first popup";
        static_cast<void>(RunPopupSession());
        if (rowEntries() != 1u)
            return "the registry counts the retained stack";
        application.view.Controls().DebugDropRetainedStateForTest();
        if (rowEntries() != 0u || DxUi::HasSharedDeviceStackForTest(thread))
            return "the registry's drop releases the retained stack";
        if (RunPopupSession().d3d11Devices != 1u)
            return "after the drop the next popup creates a stack again";
        // The application's own release (DxUi::ReleaseRetainedNativeDeviceStack) does the same.
        if (! DxUi::ReleaseRetainedNativeDeviceStack() || DxUi::HasSharedDeviceStackForTest(thread))
            return "ReleaseRetainedNativeDeviceStack releases the kept stack";
        return Expect(! DxUi::ReleaseRetainedNativeDeviceStack(), "ReleaseRetainedNativeDeviceStack reports that nothing was kept");
    },
        "registry row");
}

void TestSharedDeviceStackNativeHostUnaffected()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        EmbeddedView application;
        {
            // A native host attached on the thread: popups share its stack, as before W2.4, and the registry counts nothing.
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
            SetWindowPos(window.Hwnd(), nullptr, 0, 0, 160, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (! window.Host().RenderInitialFrameForShow())
                return "the native host renders";
            if (RunPopupSession().d3d11Devices != 0u)
                return "a popup beside an attached native host uses its stack";
            if (DxUi::RetainedSharedDeviceStacks(thread) != 0u)
                return "a stack a native host uses is not a retained resource";
            DxUi::DropRetainedSharedDeviceStack(thread);
            if (DxUi::ReleaseRetainedNativeDeviceStack())
                return "ReleaseRetainedNativeDeviceStack does nothing while a native host is attached";
            if (! DxUi::HasSharedDeviceStackForTest(thread))
                return "the drop never releases a stack a native host uses";
        }
        if (DxUi::RetainedSharedDeviceStacks(thread) != 1u)
            return "the native host's detach keeps the stack while the EmbeddedHost is attached";
        // A native host with the other device policy starts from no stack, as on a thread that never kept one (no
        // ERROR_INVALID_STATE for a policy the retained stack was made under).
        const WorkCounterScope scope;
        AttachedHostWindow hardware(DxUi::WindowHost::PresentationMode::CompositionSwapChain, false);
        SetWindowPos(hardware.Hwnd(), nullptr, 0, 0, 160, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (! hardware.Host().RenderInitialFrameForShow())
            return "a native host with another device policy attaches and renders";
        return Expect(scope.Delta().resources.d3d11Device.created == 1u, "it creates its own stack, as without a retained one");
    },
        "a native host on the thread");
}

// The idle release (developer's decision of 1 December 2026): a kept stack no native host has used for the idle time is
// released by one one-shot deadline on the thread's dispatcher. The tests shorten the idle time with the diagnostics seam and
// pump the thread's messages, as an application's message loop does; every wait is bounded.
namespace
{
using DxUi::SharedDeviceStackIdleReleaseCounts;

constexpr uint64_t kShortIdleMs = 250u;
// The longest a deadline due after kShortIdleMs may take to come on a loaded machine in ASan Debug before a test fails.
constexpr uint64_t kDeadlineLimitMs = 10'000u;

// Dispatches the calling thread's messages until `reached` holds or `limitMs` passed; returns whether it holds.
template <class Condition> [[nodiscard]] bool PumpThreadUntil(Condition&& reached, uint64_t limitMs)
{
    const uint64_t endMs = GetTickCount64() + limitMs;
    for (;;)
    {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE))
            static_cast<void>(DispatchQueuedMessageForTest(message));
        if (reached())
            return true;
        const uint64_t nowMs = GetTickCount64();
        if (nowMs >= endMs)
            return false;
        static_cast<void>(
            MsgWaitForMultipleObjectsEx(0u, nullptr, static_cast<DWORD>((std::min)(endMs - nowMs, uint64_t{50u})), QS_ALLINPUT, MWMO_INPUTAVAILABLE));
    }
}

void PumpThreadFor(uint64_t ms)
{
    static_cast<void>(PumpThreadUntil([] { return false; }, ms));
}

[[nodiscard]] SharedDeviceStackIdleReleaseCounts IdleCounts() noexcept
{
    return DxUi::GetSharedDeviceStackIdleReleaseCountsForTest();
}

// Whether the thread's dispatcher has its one-shot deadline timer armed (for any subscriber).
[[nodiscard]] bool DispatcherDeadlineArmed() noexcept
{
    const auto* const dispatcher = DxUi::Ui::AnimationDispatcher::TryGetInstance();
    return dispatcher && dispatcher->DebugIsDeadlineTimerArmedForTest();
}

[[nodiscard]] std::string DescribeCounts(const SharedDeviceStackIdleReleaseCounts& counts)
{
    return std::format("arms {}, cancels {}, fires {}, releases {}", counts.arms, counts.cancels, counts.fires, counts.releases);
}

[[nodiscard]] std::string ExpectCounts(
    const SharedDeviceStackIdleReleaseCounts& counts, uint64_t arms, uint64_t cancels, uint64_t fires, uint64_t releases, std::string_view what)
{
    if (counts.arms == arms && counts.cancels == cancels && counts.fires == fires && counts.releases == releases)
        return {};
    return std::format("{} (expected arms {}, cancels {}, fires {}, releases {}; have {})", what, arms, cancels, fires, releases, DescribeCounts(counts));
}
} // namespace

void TestSharedDeviceStackReleasedAfterIdle()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
        EmbeddedView application;
        // Every counted resource the session creates is observed until it is destroyed (the stack's D3D11 device included).
        std::array<DxUi::Detail::TrackedResource, 1024u> storage{};
        const WorkCounterScope scope;
        std::optional<DxUi::Detail::ResourceLifetimeTracker> tracker(std::in_place, storage);
        static_cast<void>(RunPopupSession());
        if (DxUi::RetainedSharedDeviceStacks(thread) != 1u)
            return "the session leaves a kept stack";
        if (! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest() || ! DispatcherDeadlineArmed())
            return "the last native detach arms the idle deadline on the thread's dispatcher";
        if (const std::string failure = ExpectCounts(IdleCounts(), 1u, 0u, 0u, 0u, "one deadline armed, nothing fired"); ! failure.empty())
            return failure;
        if (! PumpThreadUntil([&] { return ! DxUi::HasSharedDeviceStackForTest(thread); }, kDeadlineLimitMs))
            return std::format("the kept stack is released after the idle time ({}; still kept after {} ms)", DescribeCounts(IdleCounts()), kDeadlineLimitMs);
        if (const std::string failure = ExpectCounts(IdleCounts(), 1u, 0u, 1u, 1u, "the deadline fired once and released the stack"); ! failure.empty())
            return failure;
        if (DxUi::RetainedSharedDeviceStacks(thread) != 0u || DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
            return "after the release nothing is kept and nothing is armed";
        if (! DxUi::HasSharedDeviceBucketForTest(thread))
            return "the thread's record stays while its EmbeddedHost is attached (only the stack goes)";
        // Objects that referenced the device are swept before it can reach zero: sweep until a pass destroys nothing.
        while (tracker->Sweep() != 0u)
        {
        }
        const WorkCounters work     = scope.Delta();
        const uint64_t aliveDevices = work.resources.d3d11Device.created - work.resources.d3d11Device.destroyed;
        std::cout << std::format("  idle release: D3D11 devices created {}, destroyed {}; {}\n",
                                 work.resources.d3d11Device.created,
                                 work.resources.d3d11Device.destroyed,
                                 DescribeCounts(IdleCounts()));
        if (work.resources.d3d11Device.created != 1u || aliveDevices != 0u)
            return "the session's one D3D11 device is destroyed by the idle release: 0 alive";
        tracker.reset();
        application.view.Detach();
        return Expect(! DxUi::HasSharedDeviceBucketForTest(thread), "nothing of the stack is left after the last detach");
    },
        "idle release: released after the idle time");
}

void TestSharedDeviceStackReopenBeforeIdleCreatesNoDevice()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        // Eleven sessions spaced by a fifth of the idle time: together they last longer than one idle time, so a deadline
        // a reopen failed to cancel would release the stack between two of them.
        constexpr uint64_t kIdleMs = 1'500u;
        constexpr uint64_t kGapMs  = kIdleMs / 5u;
        DxUi::SetSharedDeviceStackIdleTimeForTest(kIdleMs);
        EmbeddedView application;
        uint64_t later           = 0u;
        const uint64_t startedMs = GetTickCount64();
        for (int session = 0; session < 11; ++session)
        {
            const SessionWork work = RunPopupSession();
            if (session > 0)
                later += work.d3d11Devices + work.d2dDevices + work.compositionDevices;
            PumpThreadFor(kGapMs);
        }
        const uint64_t elapsedMs                        = GetTickCount64() - startedMs;
        const SharedDeviceStackIdleReleaseCounts counts = IdleCounts();
        std::cout << std::format("  eleven sessions {} ms apart over {} ms (idle time {} ms): devices after the first {}; {}\n",
                                 kGapMs,
                                 elapsedMs,
                                 kIdleMs,
                                 later,
                                 DescribeCounts(counts));
        if (elapsedMs <= kIdleMs)
            return "the sessions together outlast one idle time (else the test proves nothing)";
        if (later != 0u)
            return "sessions 2 to 11 closer together than the idle time create no D3D11, Direct2D or DirectComposition device";
        // One deadline per idle period: each detach arms one, each reopen cancels it.
        if (const std::string failure = ExpectCounts(counts, 11u, 10u, 0u, 0u, "eleven deadlines armed, ten cancelled by the reopens, none fired");
            ! failure.empty())
            return failure;
        if (DxUi::RetainedSharedDeviceStacks(thread) != 1u || ! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
            return "after the last session the stack is kept with one deadline armed";
        application.view.Detach();
        if (DxUi::IsSharedDeviceStackIdleReleaseArmedForTest() || IdleCounts().cancels != 11u)
            return "the last EmbeddedHost's detach cancels the pending deadline";
        return Expect(! DxUi::HasSharedDeviceBucketForTest(thread), "and releases the stack");
    },
        "idle release: reopens before the idle time");
}

void TestSharedDeviceStackReopenAfterIdleCreatesOneDevice()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
        EmbeddedView application;
        DxUi::WindowHostBitmapCapture fresh;
        if (const SessionWork first = RunPopupSession(true, &fresh); first.d3d11Devices != 1u)
            return "the first session creates the stack";
        DxUi::WindowHostBitmapCapture kept;
        if (RunPopupSession(true, &kept).d3d11Devices != 0u)
            return "a session on the kept stack creates no device";
        if (! PumpThreadUntil([&] { return ! DxUi::HasSharedDeviceStackForTest(thread); }, kDeadlineLimitMs))
            return "the kept stack is released after the idle time";
        DxUi::WindowHostBitmapCapture reopened;
        const SessionWork after = RunPopupSession(true, &reopened);
        std::cout << std::format("  reopen after the idle release: {} D3D11, {} Direct2D, {} DirectComposition devices\n",
                                 after.d3d11Devices,
                                 after.d2dDevices,
                                 after.compositionDevices);
        if (after.d3d11Devices != 1u || after.d2dDevices != 1u || after.compositionDevices != 1u)
            return "the first popup after an idle release creates exactly one stack (one D3D11, Direct2D and DirectComposition device)";
        if (reopened.widthPx == 0u || reopened.bgraPixels != fresh.bgraPixels || reopened.bgraPixels != kept.bgraPixels)
            return "its first frame has the pixels of a session on a fresh and on a kept stack";
        if (DxUi::RetainedSharedDeviceStacks(thread) != 1u || ! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
            return "the new stack is kept again, with a new deadline";
        return ExpectCounts(IdleCounts(), 3u, 1u, 1u, 1u, "three idle periods armed, the second session cancelled one, one fired and released");
    },
        "idle release: reopen after the idle time");
}
void TestSharedDeviceStackIdleKeptWhileNativeHostAttached()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
        EmbeddedView application;
        {
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
            SetWindowPos(window.Hwnd(), nullptr, 0, 0, 160, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (! window.Host().RenderInitialFrameForShow())
                return "the native window host renders";
            static_cast<void>(RunPopupSession());
            // Many idle times with a native window host alive on the thread: nothing is armed, nothing is released.
            PumpThreadFor(kShortIdleMs * 4u);
            if (! DxUi::HasSharedDeviceStackForTest(thread) || DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
                return "while a native window host is attached the stack stays and no deadline is armed";
            if (const std::string failure = ExpectCounts(IdleCounts(), 0u, 0u, 0u, 0u, "a popup closed beside a native window host arms nothing");
                ! failure.empty())
                return failure;
            if (RunPopupSession().d3d11Devices != 0u)
                return "a popup beside the native window host still uses its stack";
        }
        // The window host's detach is the last native one: from now on the stack is kept, and released after the idle time.
        if (! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
            return "the last native detach arms the deadline";
        if (! PumpThreadUntil([&] { return ! DxUi::HasSharedDeviceStackForTest(thread); }, kDeadlineLimitMs))
            return "the stack is released one idle time after the last native host";
        return ExpectCounts(IdleCounts(), 1u, 0u, 1u, 1u, "one deadline, armed at the last native detach, released the stack");
    },
        "idle release: a native window host on the thread");
}

void TestSharedDeviceStackIdleDeadlineCancelled()
{
    enum class Cancel
    {
        ExplicitRelease,
        LastEmbeddedHostDetach,
        EmbeddedHostDestruction,
        RegistryDrop,
    };
    for (const Cancel cancel : {Cancel::ExplicitRelease, Cancel::LastEmbeddedHostDetach, Cancel::EmbeddedHostDestruction, Cancel::RegistryDrop})
    {
        const char* const name = cancel == Cancel::ExplicitRelease           ? "ReleaseRetainedNativeDeviceStack"
                                 : cancel == Cancel::LastEmbeddedHostDetach  ? "the last EmbeddedHost's Detach"
                                 : cancel == Cancel::EmbeddedHostDestruction ? "the last EmbeddedHost's destruction"
                                                                             : "the registry's drop";
        OnCleanThread(
            [cancel, name]() -> std::string
        {
            const DWORD thread = GetCurrentThreadId();
            DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
            auto application = std::make_unique<EmbeddedView>();
            static_cast<void>(RunPopupSession());
            if (! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest() || IdleCounts().arms != 1u)
                return "the deadline is armed before it is cancelled";
            switch (cancel)
            {
                case Cancel::ExplicitRelease:
                    if (! DxUi::ReleaseRetainedNativeDeviceStack())
                        return "ReleaseRetainedNativeDeviceStack releases the kept stack";
                    break;
                case Cancel::LastEmbeddedHostDetach: application->view.Detach(); break;
                case Cancel::EmbeddedHostDestruction:
                {
                    // The last EmbeddedHost's own destructor, with no Detach before it: a second view attaches, the first
                    // detaches (one is left, so the deadline stays), then the second is destroyed.
                    std::optional<DxUi::EmbeddedHost> view(std::in_place);
                    if (FAILED(view->Attach(application->graphics, StoppedTestClock())))
                        return "a second EmbeddedHost attaches";
                    application->view.Detach();
                    if (! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
                        return "while one EmbeddedHost is left the deadline stays armed";
                    view.reset();
                    break;
                }
                case Cancel::RegistryDrop: application->view.Controls().DebugDropRetainedStateForTest(); break;
            }
            if (DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
                return std::format("{} cancels the pending deadline", name);
            // Well past the deadline: no callback runs, and the dispatcher keeps no timer for it.
            PumpThreadFor(kShortIdleMs * 4u);
            const SharedDeviceStackIdleReleaseCounts counts = IdleCounts();
            std::cout << std::format("  pending deadline cancelled by {}: {}\n", name, DescribeCounts(counts));
            if (counts.cancels != 1u || counts.fires != 0u || counts.releases != 0u)
                return std::format("after {} the cancelled deadline never runs ({})", name, DescribeCounts(counts));
            if (DispatcherDeadlineArmed())
                return "the dispatcher keeps no deadline timer for a cancelled deadline";
            if (DxUi::HasSharedDeviceStackForTest(thread))
                return "the stack is gone";
            application.reset();
            return {};
        },
            name);
    }
}

void TestSharedDeviceStackIdleArmsOncePerIdlePeriod()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
        // No EmbeddedHost: the last detach releases the stack itself, so nothing is kept and nothing is armed.
        static_cast<void>(RunPopupSession());
        if (DxUi::HasSharedDeviceBucketForTest(thread) || DxUi::IsSharedDeviceStackIdleReleaseArmedForTest() || IdleCounts().arms != 0u)
            return "with no kept stack nothing is armed";
        EmbeddedView application;
        PumpThreadFor(kShortIdleMs * 2u);
        if (IdleCounts().arms != 0u || DispatcherDeadlineArmed())
            return "an EmbeddedHost with no stack kept arms nothing";
        static_cast<void>(RunPopupSession());
        if (IdleCounts().arms != 1u)
            return "one idle period, one arming";
        if (! PumpThreadUntil([&] { return IdleCounts().fires == 1u; }, kDeadlineLimitMs))
            return "the deadline fires";
        // After it fired: no timer of the feature is left, and the thread has no wake from it however long it idles.
        const WorkCounterScope idle;
        PumpThreadFor(kShortIdleMs * 4u);
        const WorkCounters work                         = idle.Delta();
        const SharedDeviceStackIdleReleaseCounts counts = IdleCounts();
        std::cout << std::format("  after the idle release: {} deadline wakes, {} periodic wakes over {} ms; {}\n",
                                 work.wakes.deadlineTimer,
                                 work.wakes.animationTimer,
                                 kShortIdleMs * 4u,
                                 DescribeCounts(counts));
        if (work.wakes.deadlineTimer != 0u || work.wakes.animationTimer != 0u || DispatcherDeadlineArmed())
            return "after the deadline fired the thread has 0 wake-ups from it (never periodic)";
        return ExpectCounts(counts, 1u, 0u, 1u, 1u, "exactly one arming and one firing for the idle period");
    },
        "idle release: one arming per idle period");
}

namespace
{
// What the deadline's test hook does: opens a popup on the thread at the very moment the deadline fires.
struct OpenAtDeadline
{
    OpenAtDeadline()                                 = default;
    ~OpenAtDeadline()                                = default;
    OpenAtDeadline(const OpenAtDeadline&)            = delete;
    OpenAtDeadline& operator=(const OpenAtDeadline&) = delete;
    OpenAtDeadline(OpenAtDeadline&&)                 = delete;
    OpenAtDeadline& operator=(OpenAtDeadline&&)      = delete;

    std::optional<AttachedHostWindow> popup;
    uint64_t devicesCreated = 0u;
    bool rendered           = false;
};

void OpenPopupAtDeadline(void* context)
{
    auto& open = *static_cast<OpenAtDeadline*>(context);
    const WorkCounterScope scope;
    open.popup.emplace(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
    SetWindowPos(open.popup->Hwnd(), nullptr, 0, 0, 120, 90, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    open.rendered       = open.popup->Host().RenderInitialFrameForShow();
    open.devicesCreated = scope.Delta().resources.d3d11Device.created;
}
} // namespace

void TestSharedDeviceStackIdleDeadlineAtNativeAttach()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs);
        EmbeddedView application;
        static_cast<void>(RunPopupSession());

        // A popup opened by the deadline's own firing (the hook runs before the deadline decides): it is attached first, so
        // the deadline releases nothing and the popup uses the kept stack.
        OpenAtDeadline open;
        DxUi::SetSharedDeviceStackIdleReleaseHookForTest(&OpenPopupAtDeadline, &open);
        const bool fired = PumpThreadUntil([] { return IdleCounts().fires == 1u; }, kDeadlineLimitMs);
        DxUi::SetSharedDeviceStackIdleReleaseHookForTest(nullptr, nullptr);
        std::cout << std::format(
            "  popup opened at the deadline: rendered {}, {} D3D11 devices created; {}\n", open.rendered, open.devicesCreated, DescribeCounts(IdleCounts()));
        if (! fired || ! open.popup)
            return "the deadline fires and opens the popup";
        if (! open.rendered || open.devicesCreated != 0u)
            return "the popup opened at the deadline renders on the kept stack, creating no device";
        if (IdleCounts().releases != 0u || ! DxUi::HasSharedDeviceStackForTest(thread))
            return "a deadline that fires while a native attachment is made releases nothing";
        open.popup->Host().Invalidate();
        if (! open.popup->Host().RenderInitialFrameForShow())
            return "the popup renders again after the deadline";
        open.popup.reset();
        if (IdleCounts().arms != 2u || ! DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
            return "the popup's detach starts a new idle period";

        // A deadline already due but not yet dispatched when a popup attaches: the attachment cancels it first.
        Sleep(static_cast<DWORD>(kShortIdleMs * 2u));
        {
            AttachedHostWindow popup(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
            if (DxUi::IsSharedDeviceStackIdleReleaseArmedForTest())
                return "a native attachment cancels the due deadline";
            PumpThreadFor(kShortIdleMs * 2u);
            if (IdleCounts().fires != 1u || ! DxUi::HasSharedDeviceStackForTest(thread))
                return "a deadline due before the attachment never runs after it";
            const WorkCounterScope scope;
            SetWindowPos(popup.Hwnd(), nullptr, 0, 0, 120, 90, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (! popup.Host().RenderInitialFrameForShow() || scope.Delta().resources.d3d11Device.created != 0u)
                return "the popup renders on the kept stack";
        }
        if (! PumpThreadUntil([&] { return ! DxUi::HasSharedDeviceStackForTest(thread); }, kDeadlineLimitMs))
            return "the next idle period releases the stack";
        return ExpectCounts(IdleCounts(), 3u, 1u, 2u, 1u, "three idle periods: one fired at an attachment, one cancelled, one released");
    },
        "idle release: a deadline at a native attachment");
}

namespace
{
struct ProcessMemory
{
    uint64_t privateBytes  = 0u;
    uint64_t localBytes    = 0u; // dedicated video memory on a discrete adapter
    uint64_t nonLocalBytes = 0u;
    bool hardware          = false;
};

// The process's private bytes and its video memory use on the default adapter, after a short pause so that a release the
// driver completes asynchronously is seen.
[[nodiscard]] ProcessMemory ReadProcessMemory()
{
    PumpThreadFor(300u);
    ProcessMemory memory;
    wil::com_ptr<IDXGIFactory1> factory;
    wil::com_ptr<IDXGIAdapter1> adapter;
    wil::com_ptr<IDXGIAdapter3> adapter3;
    DXGI_ADAPTER_DESC1 description{};
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    DXGI_QUERY_VIDEO_MEMORY_INFO nonLocal{};
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) && SUCCEEDED(factory->EnumAdapters1(0u, adapter.put())) &&
        SUCCEEDED(adapter->GetDesc1(&description)) && SUCCEEDED(adapter->QueryInterface(IID_PPV_ARGS(adapter3.put()))) &&
        SUCCEEDED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) &&
        SUCCEEDED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal)))
    {
        memory.localBytes    = local.CurrentUsage;
        memory.nonLocalBytes = nonLocal.CurrentUsage;
        memory.hardware      = ! DxUi::TestSupport::IsSoftwareAdapter(description);
    }
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
        memory.privateBytes = counters.PrivateUsage;
    return memory;
}

[[nodiscard]] double MiB(uint64_t from, uint64_t to) noexcept
{
    return (static_cast<double>(to) - static_cast<double>(from)) / (1024.0 * 1024.0);
}

[[nodiscard]] std::string DescribeMemory(const ProcessMemory& from, const ProcessMemory& to)
{
    return std::format("private {:+.1f} MiB, dedicated {:+.1f} MiB, non-local {:+.1f} MiB",
                       MiB(from.privateBytes, to.privateBytes),
                       MiB(from.localBytes, to.localBytes),
                       MiB(from.nonLocalBytes, to.nonLocalBytes));
}

// One popup session on the default (hardware) adapter as a real menu opens one: rendered before the show, shown off screen
// without activation, hidden, detached. Returns the time from the attach to the first presented frame.
[[nodiscard]] double RunShownHardwarePopupSession()
{
    const auto started = std::chrono::steady_clock::now();
    AttachedHostWindow popup(DxUi::WindowHost::PresentationMode::CompositionSwapChain, false);
    auto root = std::make_unique<DxUi::Panel>();
    root->AddChild<DxUi::Label>(L"Session item")->SetBounds(D2D1::RectF(4.0f, 4.0f, 116.0f, 28.0f));
    popup.Host().SetRoot(std::move(root));
    SetWindowPos(popup.Hwnd(), nullptr, 0, 0, 320, 420, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    Require(popup.Host().RenderInitialFrameForShow(), "a hardware popup session renders its first frame");
    const double firstFrameMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    ShowWindow(popup.Hwnd(), SW_SHOWNOACTIVATE);
    popup.PumpMessages(1'000u);
    SetWindowPos(popup.Hwnd(), nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    popup.PumpMessages(1'000u);
    return firstFrameMs;
}
} // namespace

void TestSharedDeviceStackIdleReleaseMemoryOnHardware()
{
    OnCleanThread(
        []() -> std::string
    {
        const DWORD thread = GetCurrentThreadId();
        DxUi::SetSharedDeviceStackIdleTimeForTest(kShortIdleMs * 4u);
        EmbeddedView application;
        const ProcessMemory before = ReadProcessMemory();
        const double freshMs       = RunShownHardwarePopupSession();
        // Read before the deadline: the stack is still kept (the idle time is four times the read's pause).
        const bool keptAtRead    = DxUi::RetainedSharedDeviceStacks(thread) == 1u;
        const ProcessMemory kept = ReadProcessMemory();
        if (! keptAtRead || DxUi::RetainedSharedDeviceStacks(thread) != 1u)
            return "the stack is kept after the session while the memory is read";
        if (! PumpThreadUntil([&] { return ! DxUi::HasSharedDeviceStackForTest(thread); }, kDeadlineLimitMs))
            return "the kept stack is released after the idle time";
        const ProcessMemory released = ReadProcessMemory();
        // The first frame after an idle release (no stack), against one on a kept stack.
        const double afterReleaseMs = RunShownHardwarePopupSession();
        const double keptStackMs    = RunShownHardwarePopupSession();
        std::cout << std::format("  [idle release] adapter: {}\n", kept.hardware ? "hardware (default adapter)" : "software");
        std::cout << std::format("  [idle release] kept stack against before the session: {}\n", DescribeMemory(before, kept));
        std::cout << std::format("  [idle release] after the idle release against before the session: {}\n", DescribeMemory(before, released));
        std::cout << std::format("  [idle release] the release returned: {}\n", DescribeMemory(released, kept));
        std::cout << std::format(
            "  [idle release] attach to first frame: first session {:.1f} ms, after the idle release {:.1f} ms, on the kept stack {:.1f} ms\n",
            freshMs,
            afterReleaseMs,
            keptStackMs);
        application.view.Detach();
        if (! kept.hardware)
            return {}; // WARP holds about 2 MiB: within noise, printed only
        // Judged only as "returns": the release gives back at least half of what the kept stack held, in private bytes and
        // dedicated video memory.
        const auto returned = [](uint64_t from, uint64_t at, uint64_t to) noexcept { return at <= from || (at - (std::min)(at, to)) * 2u >= at - from; };
        if (! returned(before.localBytes, kept.localBytes, released.localBytes))
            return "the idle release returns the kept stack's dedicated video memory";
#if defined(__SANITIZE_ADDRESS__)
        // AddressSanitizer keeps freed heap blocks in its quarantine, so private bytes do not come back there: printed only.
        return {};
#else
        return Expect(returned(before.privateBytes, kept.privateBytes, released.privateBytes), "the idle release returns the kept stack's private bytes");
#endif
    },
        "idle release: memory on hardware");
}
