// W9.2 video memory (Specs/Rendering/Rendering_Win32Host.md, "Video memory"): the FX13 application
// (Embedded.Tests.PerformanceFixtureFx13.h, the fixture's own definition) on a native WindowHost at 1920x1080, shown off every
// monitor without activation, then minimized (SW_SHOWMINNOACTIVE), restored (SW_SHOWNOACTIVATE) and hidden (SW_HIDE). Video
// memory is the process's usage of the native device stack's adapter (DxUi::QueryNativeVideoMemory); WARP reports zero, so the
// memory clauses are judged on the hardware adapter only and skipped without one. Every read of the presented image repeats,
// one compositor frame per read, until it equals the expected image: the compositor shows a frame up to a compositor frame late.
#include "Controls.Tests.VideoMemory.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls.Tests.PresentedFrame.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Controls/DxUi.PageTransition.h"
#include "GraphicsFixture.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Embedded.Tests.PerformanceFixtureCatalog.h"
#pragma warning(pop)
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WindowMessages.h"
#include "Support/WorkCounters.h"

#include <crtdbg.h>

#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{
using Mode = DxUi::WindowHost::PresentationMode;
using DxUi::Detail::WorkCounters;
using DxUi::Detail::WorkCounterScope;
using DxUi::TestSupport::PresentedCaptureStatus;
using DxUi::TestSupport::PresentedWindowImage;

constexpr SIZE kClient{1920, 1080};
// Black preserves the exact premultiplied components for the restore pixel comparison.
constexpr COLORREF kBackdrop = RGB(0, 0, 0);

constexpr uint64_t kMiB             = 1024u * 1024u;
constexpr uint64_t kMinimizedBudget = 8u * kMiB; // G13: <= 8 MiB video memory when minimized
constexpr uint32_t kMaxReads        = 30u;

[[nodiscard]] const char* ModeName(Mode mode) noexcept
{
    return mode == Mode::HwndSwapChain ? "HwndSwapChain" : "CompositionSwapChain";
}

[[nodiscard]] uint64_t SurfaceBytes(SIZE client) noexcept
{
    // The swap chain: two B8G8R8A8 buffers of the client area.
    return 2u * 4u * static_cast<uint64_t>(client.cx) * static_cast<uint64_t>(client.cy);
}

// C++ heap allocations on this thread's CRT (Debug CRT only; 0 where the hook is unavailable).
thread_local uint64_t allocations  = 0u;
thread_local bool countAllocations = false;
#if defined(_DEBUG)
int CountAllocation(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
{
    if (countAllocations && (type == _HOOK_ALLOC || type == _HOOK_REALLOC))
        ++allocations;
    return TRUE;
}
// The hook never throws (it only counts); the CRT's typedef cannot say so.
#pragma warning(push)
#pragma warning(disable : 5039)
_CRT_ALLOC_HOOK InstallAllocationHook(_CRT_ALLOC_HOOK hook) noexcept
{
    return _CrtSetAllocHook(hook);
}
#pragma warning(pop)
#endif

// What one restore from minimized cost: the restore message and the frame it presented.
struct RestoreCost
{
    double wallMs           = 0.0;
    uint64_t allocations    = 0u;
    uint64_t swapChains     = 0u;
    uint64_t deviceObjects  = 0u; // every counted Direct2D/DirectWrite/D3D resource creation
    uint64_t renders        = 0u;
    uint64_t presents       = 0u;
    bool allocationsCounted = false;
};

// The FX13 application on a native window of its own, shown off-screen without activation, one whole frame presented.
class Application final
{
public:
    Application(Mode mode, bool forceWarp, SIZE client = kClient) : _window(mode, forceWarp), _mode(mode), _client(client)
    {
        auto theme          = _window.Host().GetTheme();
        theme.reducedMotion = true;
        _window.Host().SetTheme(theme);
        _window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        static_cast<void>(PerformanceFixtures::Fx13::BuildApplication(_window.Host()));
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(_window.Hwnd(), client), "the FX13 window is shown off-screen without activation");
        _window.PumpMessages();
        Require(Host().DebugGetSwapChainSizeForTest().cx == client.cx, "the shown window presents through a swap chain of its client size");
    }
    Application(const Application&)            = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&)                 = delete;
    Application& operator=(Application&&)      = delete;
    ~Application()                             = default;

    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window.Hwnd();
    }
    [[nodiscard]] AttachedHostWindow& Window() noexcept
    {
        return _window;
    }
    [[nodiscard]] bool Composition() const noexcept
    {
        return _mode == Mode::CompositionSwapChain;
    }
    void Pump()
    {
        _window.PumpMessages();
    }
    // The back buffer of a whole frame of the current state, as the compositor should show it over kBackdrop.
    [[nodiscard]] PresentedWindowImage ExpectedImage()
    {
        DxUi::WindowHostBitmapCapture back;
        Require(Host().DebugCaptureBitmap(back), "a whole frame of the application is captured");
        Pump();
        return DxUi::TestSupport::ComposeOverBackdrop(back.widthPx, back.heightPx, back.bgraPixels, Composition(), kBackdrop);
    }
    void Minimize()
    {
        ShowWindow(Hwnd(), SW_SHOWMINNOACTIVE);
        Pump();
        Require(IsIconic(Hwnd()) != FALSE, "the window is minimized");
    }
    // Restores without activation and pumps until the restore's frame is presented; what that cost.
    [[nodiscard]] RestoreCost Restore()
    {
        RestoreCost cost;
#if defined(_DEBUG)
        const _CRT_ALLOC_HOOK previous = InstallAllocationHook(&CountAllocation);
        cost.allocationsCounted        = true;
#endif
        allocations = 0u;
        LARGE_INTEGER frequency{}, start{}, end{};
        QueryPerformanceFrequency(&frequency);
        const WorkCounterScope scope;
        QueryPerformanceCounter(&start);
        countAllocations = true;
        ShowWindow(Hwnd(), SW_SHOWNOACTIVATE);
        Pump();
        countAllocations = false;
        QueryPerformanceCounter(&end);
        const WorkCounters work = scope.Delta();
#if defined(_DEBUG)
        static_cast<void>(InstallAllocationHook(previous));
#endif
        cost.wallMs        = static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
        cost.allocations   = allocations;
        cost.swapChains    = work.frame.swapChains;
        cost.renders       = work.frame.renders;
        cost.presents      = work.frame.presents;
        cost.deviceObjects = DxUi::Detail::TotalCreated(work);
        Require(IsIconic(Hwnd()) == FALSE, "the window is restored");
        return cost;
    }
    void Hide()
    {
        ShowWindow(Hwnd(), SW_HIDE);
        Pump();
        Require(IsWindowVisible(Hwnd()) == FALSE, "the window is hidden");
    }
    void Show()
    {
        ShowWindow(Hwnd(), SW_SHOWNOACTIVATE);
        Pump();
    }

private:
    AttachedHostWindow _window;
    Mode _mode;
    SIZE _client;
};

// Reads the presented image until it equals `expected` (at most kMaxReads compositor frames).
struct PresentedRead
{
    PresentedCaptureStatus status = PresentedCaptureStatus::Captured;
    uint32_t reads                = 0u;
    size_t firstReadDiffering     = 0u;
    size_t differing              = 0u; // after the last read; SIZE_MAX when the sizes differ
};

[[nodiscard]] size_t CountDiffering(const PresentedWindowImage& a, const PresentedWindowImage& b) noexcept
{
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return SIZE_MAX;
    size_t differing = 0u;
    for (size_t pixel = 0u; pixel + 3u < a.bgraPixels.size(); pixel += 4u)
        if (std::memcmp(&a.bgraPixels[pixel], &b.bgraPixels[pixel], 3u) != 0)
            ++differing;
    return differing;
}

template <typename Window> [[nodiscard]] PresentedRead ReadUntilEqual(Window& application, const PresentedWindowImage& expected)
{
    PresentedRead read;
    PresentedWindowImage presented;
    for (uint32_t attempt = 1u; attempt <= kMaxReads; ++attempt)
    {
        application.Pump(); // the capture refuses a window with an update region
        read.status = DxUi::TestSupport::CapturePresentedClient(application.Hwnd(), presented, kBackdrop);
        if (read.status != PresentedCaptureStatus::Captured)
            return read;
        read.reads     = attempt;
        read.differing = CountDiffering(presented, expected);
        if (attempt == 1u)
            read.firstReadDiffering = read.differing;
        if (read.differing == 0u)
            break;
    }
    return read;
}

void RequireWholeFrameShown(Application& application, const PresentedWindowImage& expected, const char* what)
{
    const PresentedRead read = ReadUntilEqual(application, expected);
    if (read.status != PresentedCaptureStatus::Captured || read.differing != 0u)
        std::cerr << std::format("    [VIDEO] {}: {} after {} reads, {} pixels differ ({} on the first read)\n",
                                 what,
                                 DxUi::TestSupport::DescribePresentedCaptureStatus(read.status),
                                 read.reads,
                                 read.differing,
                                 read.firstReadDiffering);
    Require(read.status == PresentedCaptureStatus::Captured && read.differing == 0u, what);
}

[[nodiscard]] DxUi::NativeVideoMemory Video()
{
    DxUi::NativeVideoMemory memory;
    Require(DxUi::QueryNativeVideoMemory(memory), "the thread's native device stack reports its video memory");
    return memory;
}

// Runs `body` on a thread of its own: nothing of the suite thread's hosts shares its native device stack, so "no other host
// holds a swap chain" is this test's own state.
void OnCleanThread(const std::function<void()>& body)
{
    std::thread thread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        // The paired baseline of the hidden release at the next message: DXUI_TEST_RELEASE_INSIDE_HIDE=1 releases inside the hide.
        std::array<wchar_t, 4u> inside{};
        const bool insideHide =
            GetEnvironmentVariableW(L"DXUI_TEST_RELEASE_INSIDE_HIDE", inside.data(), static_cast<DWORD>(inside.size())) != 0u && inside[0] == L'1';
        DxUi::SetHiddenReleaseAtNextMessageForTest(! insideHide);
        const auto restore = wil::scope_exit([] { DxUi::SetHiddenReleaseAtNextMessageForTest(true); });
        body();
    });
    thread.join();
}

// A hardware adapter is the default adapter here: a forced-hardware window on a machine without one runs on WARP.
[[nodiscard]] bool HardwareAvailable()
{
    bool hardware = false;
    OnCleanThread([&]
    {
        AttachedHostWindow window(Mode::HwndSwapChain, false);
        SetWindowPos(window.Hwnd(), nullptr, 0, 0, 64, 64, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        static_cast<void>(window.Host().PrimeForShow());
        DxUi::NativeVideoMemory memory;
        if (! DxUi::QueryNativeVideoMemory(memory))
            return;

        const auto adapter = PresentedFrameTests::ReadAdapterIdentity(window.Host());
        hardware           = ! adapter.software;
        std::cout << std::format("  [VIDEO] probe adapter {} vendor 0x{:04X} device 0x{:04X}, software {}, local usage {} B, non-local usage {} B\n",
                                 adapter.description,
                                 adapter.vendorId,
                                 adapter.deviceId,
                                 adapter.software,
                                 memory.localUsageBytes,
                                 memory.nonLocalUsageBytes);
    });
    return hardware;
}

[[nodiscard]] bool Desktop()
{
    if (DxUi::TestSupport::HasInteractiveWindowStation())
        return true;
    SkipDxUiTest("video memory tests need an interactive desktop compositor");
    return false;
}
} // namespace

namespace
{
[[nodiscard]] uint64_t DefaultAdapterLocal();
void CompositorFrames(int frames, Application* application);

// The EmbeddedHost keeps the thread's native stack after all native windows close. Its own WARP device does not
// use local memory on the hardware adapter being measured.
void OnCleanThreadWithRetainedNativeStack(const std::function<void()>& measurement)
{
    OnCleanThread([&]
    {
        GraphicsFixture gpu;
        Require(SUCCEEDED(gpu.Create(true)), "the application's WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Require(SUCCEEDED(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics)), "the application's pool");
        DxUi::EmbeddedHost view;
        Require(SUCCEEDED(view.Attach(graphics, StoppedTestClock())), "an EmbeddedHost keeps the native stack");
        measurement();
        Require(DxUi::ReleaseRetainedNativeDeviceStack(), "the kept stack is released");
        view.Detach();
    });
}

// What a 1080p FX13 window leaves on the retained stack after its first present and close. No message is pumped after the
// close, and there (measured on the AMD Radeon) only a Direct2D clear returned the window's last 10 MiB, so the reference's
// trim keeps the clear that the unseen trim no longer makes: the reference holds none of Direct2D's caches, and an unseen
// window is compared with it before and after the same clear (RequireUnseenHoldsTheClosedLevel).
[[nodiscard]] uint64_t ClosedWindowLeaves(Mode mode)
{
    uint64_t left = 0u;
    OnCleanThreadWithRetainedNativeStack([&]
    {
        {
            Application application(mode, false);
        }
        DxUi::TrimNativeDeviceStackSteps(true, true, true);
        CompositorFrames(5, nullptr);
        left = Video().localUsageBytes;
    });
    return left;
}

constexpr uint64_t kAllocationSlack = 64u * 1024u; // one allocation granule of the driver

// What Direct2D's caches of the FX13 window may hold on the shared stack while the window is minimized or hidden: the unseen
// trim keeps them (no ClearResources; Rendering_Win32Host.md, "Video memory"), the closed window's reference does not. Measured
// at 1920x1080: nothing on the AMD Radeon (19 December 2026), 262,144 B on the NVIDIA RTX 5080 (20 December 2026, Release and
// Debug). The bound is four times the larger: far below the 2,883,584 B a 1080p scene that fills Direct2D's caches kept on the
// Radeon and below the stack's 32 MiB texture cap, so a window that kept anything near those, or a chain, still fails.
constexpr uint64_t kFx13Direct2DCacheBound = kMiB;

// The probe of what an unseen window holds above its closed window's reference: Direct2D's clear with a flush and a trim through
// the seam (the reference's own trim), the same 5 compositor frames, then the reading.
[[nodiscard]] uint64_t LocalAfterDirect2DClear(Application* application, bool defaultAdapter)
{
    DxUi::TrimNativeDeviceStackSteps(true, true, true);
    CompositorFrames(5, application);
    return defaultAdapter ? DefaultAdapterLocal() : Video().localUsageBytes;
}

// A minimized or hidden window holds its closed window's level plus Direct2D's cache, which the unseen trim keeps: once that
// cache is cleared through the seam it holds no more than its closed window leaves (the chain and everything else are returned),
// and before, no more than that level plus kFx13Direct2DCacheBound. `beside` is what other devices of the process hold on the
// adapter (an application's own device), 0 when nothing else does.
void RequireUnseenHoldsTheClosedLevel(bool minimized, uint64_t unseen, uint64_t cleared, uint64_t closed, uint64_t beside)
{
    const uint64_t cache = unseen > cleared ? unseen - cleared : 0u;
    std::cout << std::format("  [VIDEO] {} window: {} B local, {} B after a Direct2D clear and trim through the seam (Direct2D's cache {} B, bound {} B); "
                             "a closed window leaves {} B{}\n",
                             minimized ? "minimized" : "hidden",
                             unseen,
                             cleared,
                             cache,
                             kFx13Direct2DCacheBound,
                             closed,
                             beside != 0u ? std::format(", beside {} B of the application's device", beside) : std::string{});
    Require(cleared <= beside + closed + kAllocationSlack,
            minimized ? "a minimized window, once Direct2D's cache is cleared, holds no more video memory than its closed window leaves"
                      : "a hidden window, once Direct2D's cache is cleared, holds no more video memory than its closed window leaves");
    Require(unseen <= beside + closed + kFx13Direct2DCacheBound + kAllocationSlack,
            minimized ? "a minimized window holds no more video memory than its closed window leaves plus Direct2D's bounded cache"
                      : "a hidden window holds no more video memory than its closed window leaves plus Direct2D's bounded cache");
}

// G1: nothing is armed and nothing wakes while minimized.
void RequireMinimizedHostIdle(Application& application)
{
    const auto pacer = application.Host().DebugGetFramePacerStateForTest();
    Require(! pacer.waitArmed && ! pacer.skipTimerArmed && application.Host().DebugGetArmedRecoveryRetryDelayMs() == 0u &&
                application.Host().DebugGetFrameScheduleWakeForTest().kind == 0u,
            "a minimized host arms no wait, timer or wake");
    const WorkCounterScope idle;
    const ULONGLONG until = GetTickCount64() + 250u;
    while (GetTickCount64() < until)
    {
        static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 50u, QS_ALLINPUT));
        application.Pump();
    }
    const WorkCounters idleWork = idle.Delta();
    Require(idleWork.frame.renders == 0u && idleWork.frame.presents == 0u && idleWork.frame.pacedFrames == 0u && idleWork.wakes.paintMessage == 0u,
            "a minimized host renders, presents and wakes for nothing");
}

// The unseen spells a CompositionSwapChain window goes through, each a minimize or hide followed by its restore or show: enough
// for a growth per spell to pass the one-time step several times over.
constexpr int kCompositionSpells = 6;

// What the spells may leave on the device, all of them together (Rendering_Win32Host.md, "Video memory"): on the AMD Radeon
// measured, the first spell's trim and show left 503,808 B once and the later ones nothing. A trim that called
// ID2D1Device::ClearResources left 2,097,152 B more at every spell (2,600,960 B the first time), so 6 spells left 13 MB. On the
// NVIDIA RTX 5080 the first spell left -49,152 B and the later ones nothing, with that clear or without it (20 spells).
constexpr uint64_t kTrimResidue = kMiB;

// The process's local video memory once the compositor has had 5 frames.
[[nodiscard]] uint64_t SettledLocal(Application& application)
{
    CompositorFrames(5, &application);
    return Video().localUsageBytes;
}

// One unseen spell of a CompositionSwapChain window and its show (Rendering_Win32Host.md, "Video memory": the compositor may
// keep a released chain until the window's next show). Required, the library's part: the minimize or hide releases the chain,
// flushes and trims once; the host holds no chain while unseen; the process's video memory while unseen is not above `before`,
// this spell's shown level; after the restore or show it is within kTrimResidue of `shown`, the level before the first spell, so
// the spells do not add up (what this spell left since `before` is reported). Reported,
// the system's part, with the closed window's reference: whether the chain's memory came back while unseen
// ("returned": at least half of surfaceBytes below this spell's shown level) or the compositor kept it until the show. No verdict reads `closed`.
void RequireCompositionSpell(Application& application, bool minimize, uint64_t shown, uint64_t closed, int spell, const std::function<void()>& whileUnseen)
{
    const uint64_t before = Video().localUsageBytes; // this spell's shown level (settled: the first spell's is `shown`)
    const WorkCounterScope unseenScope;
    if (minimize)
        application.Minimize();
    else
        application.Hide();
    const WorkCounters work = unseenScope.Delta();
    const bool holdsChain   = application.Host().DebugGetSwapChainSizeForTest().cx != 0;
    const uint64_t unseen   = SettledLocal(application);
    if (whileUnseen)
        whileUnseen();
    if (minimize)
        static_cast<void>(application.Restore());
    else
        application.Show();
    const uint64_t shownAgain = SettledLocal(application);
    const uint64_t returned   = before > unseen ? before - unseen : 0u;
    std::cout << std::format(
        "  [VIDEO] {} hardware 1920x1080, spell {} of {}: shown {} B (first spell {} B), {} {} B local, a closed window leaves {} B; "
        "returned {} B while unseen: {}; shown again {} B (left {} B, {} B since the first spell); released {} trims {} clears {} flushes {}{}\n",
        ModeName(Mode::CompositionSwapChain),
        spell,
        kCompositionSpells,
        before,
        shown,
        minimize ? "minimized" : "hidden",
        unseen,
        closed,
        returned,
        returned * 2u >= SurfaceBytes(kClient) ? "returned" : "kept by the compositor",
        shownAgain,
        static_cast<int64_t>(shownAgain) - static_cast<int64_t>(before),
        static_cast<int64_t>(shownAgain) - static_cast<int64_t>(shown),
        work.memory.swapChainsReleasedUnseen,
        work.memory.deviceTrims,
        work.memory.direct2dClears,
        work.memory.immediateContextFlushes,
        minimize ? std::format("; G13 minimized line {} B: {}", kMinimizedBudget, unseen <= kMinimizedBudget ? "met" : "NOT MET") : std::string{});
    Require(work.memory.swapChainsReleasedUnseen == 1u && work.memory.deviceTrims == 1u && work.memory.direct2dClears == 0u &&
                work.memory.immediateContextFlushes == 2u,
            minimize ? "minimizing a composition window releases the swap chain, flushes and trims the native device stack once"
                     : "hiding a composition window releases the swap chain, flushes and trims the native device stack once");
    Require(! holdsChain, minimize ? "a minimized composition host holds no swap chain" : "a hidden composition host holds no swap chain");
    Require(unseen <= before + kAllocationSlack,
            minimize ? "a minimized composition window holds no more video memory than just before the minimize"
                     : "a hidden composition window holds no more video memory than just before the hide");
    Require(shownAgain <= shown + kTrimResidue + kAllocationSlack,
            minimize ? "a composition window restored is back at its video memory before the first minimize, plus the one-time residue"
                     : "a composition window shown again is back at its video memory before the first hide, plus the one-time residue");
}

// HwndSwapChain: the hide releases the chain and trims once, and the hidden window returns its surface, judged against what
// its closed window leaves.
void RequireHiddenWindowReturnsItsSurface(Application& application, uint64_t closed)
{
    // Keep the memory comparison free of the staging allocation used by the pixel oracle.
    const DxUi::NativeVideoMemory shown = Video();
    const WorkCounterScope hide;
    application.Hide();
    const WorkCounters work = hide.Delta();
    CompositorFrames(5, &application); // Use the same compositor interval as the closed window.
    const DxUi::NativeVideoMemory hidden = Video();
    const uint64_t returned              = shown.localUsageBytes > hidden.localUsageBytes ? shown.localUsageBytes - hidden.localUsageBytes : 0u;
    const uint64_t surface               = SurfaceBytes(kClient);
    const uint64_t above                 = shown.localUsageBytes > closed ? shown.localUsageBytes - closed : 0u;
    std::cout << std::format("  [VIDEO] {} hardware 1920x1080: shown {} B, hidden {} B local; returned {} B = {:.1f}% of surfaceBytes {} B ({}); "
                             "{:.1f}% of the {} B the window held above what its closed window leaves ({} B)\n",
                             ModeName(Mode::HwndSwapChain),
                             shown.localUsageBytes,
                             hidden.localUsageBytes,
                             returned,
                             100.0 * static_cast<double>(returned) / static_cast<double>(surface),
                             surface,
                             returned * 10u >= surface * 9u ? "met" : "NOT MET",
                             above ? 100.0 * static_cast<double>(returned) / static_cast<double>(above) : 0.0,
                             above,
                             closed);
    Require(work.memory.swapChainsReleasedUnseen == 1u && work.memory.deviceTrims == 1u && work.memory.direct2dClears == 0u,
            "hiding releases the swap chain and trims the native device stack once");
    Require(application.Host().DebugGetSwapChainSizeForTest().cx == 0, "a hidden host holds no swap chain");
    RequireUnseenHoldsTheClosedLevel(false, hidden.localUsageBytes, LocalAfterDirect2DClear(&application, false), closed, 0u);
}

// The number of spells DXUI_TEST_UNSEEN_SPELLS_REPORT asks for (the report below), 0 when it is not set.
[[nodiscard]] int UnseenSpellsToReport() noexcept
{
    std::array<wchar_t, 8u> value{};
    const DWORD length = GetEnvironmentVariableW(L"DXUI_TEST_UNSEEN_SPELLS_REPORT", value.data(), static_cast<DWORD>(value.size()));
    if (length == 0u || length >= value.size())
        return 0;
    int spells = 0;
    for (DWORD index = 0u; index < length && value[index] >= L'0' && value[index] <= L'9'; ++index)
        spells = spells * 10 + (value[index] - L'0');
    return spells;
}

// Report only, run alone by name with DXUI_TEST_UNSEEN_SPELLS_REPORT=<spells>: does a trim that makes Direct2D's clear leave
// video memory behind at every hide or minimize on this adapter (Rendering_Win32Host.md, "Video memory": the unseen trim made
// one until 19 December 2026)? In both modes, the FX13 window goes through <spells> minimizes (or hides), each restored (or
// shown), once as the library trims and once with a Direct2D clear, flush and trim through the seam after each minimize or
// hide. Prints each spell's levels; asserts nothing.
void ReportUnseenSpells(bool minimize, int spells)
{
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
        for (const bool clear : {false, true})
            OnCleanThread([&]
            {
                Application application(mode, false);
                const uint64_t first = SettledLocal(application);
                uint64_t previous    = first;
                for (int spell = 1; spell <= spells; ++spell)
                {
                    if (minimize)
                        application.Minimize();
                    else
                        application.Hide();
                    if (clear)
                        DxUi::TrimNativeDeviceStackSteps(true, true, true);
                    const uint64_t unseen = SettledLocal(application);
                    if (minimize)
                        static_cast<void>(application.Restore());
                    else
                        application.Show();
                    const uint64_t shown = SettledLocal(application);
                    std::cout << std::format("  [SPELLS] {} {} {} the clear, spell {} of {}: shown before {} B; {} {} B; shown again {} B "
                                             "(this spell {} B, since before the first {} B)\n",
                                             ModeName(mode),
                                             minimize ? "minimize" : "hide",
                                             clear ? "with" : "without",
                                             spell,
                                             spells,
                                             previous,
                                             minimize ? "minimized" : "hidden",
                                             unseen,
                                             shown,
                                             static_cast<int64_t>(shown) - static_cast<int64_t>(previous),
                                             static_cast<int64_t>(shown) - static_cast<int64_t>(first));
                    previous = shown;
                }
            });
}
} // namespace

// Gate clause 1 (hardware FX13): "minimized native window <= 8 MiB local video memory", in both modes. Judged as worded and
// reported (NOT MET on the hardware measured: the device keeps a floor once it has presented). Asserted in both modes: the
// minimize releases the chain and trims the stack once, the host holds no chain, and the minimize arms nothing and wakes
// nothing (G1). HwndSwapChain: a minimized window holds nothing more than its closed window would leave on the device once
// Direct2D's cache, which the unseen trim keeps, is cleared through the seam, and at most kFx13Direct2DCacheBound more before.
// CompositionSwapChain: the compositor may keep the released chain until the restore (Rendering_Win32Host.md, "Video
// memory"), so over kCompositionSpells minimizes, each restored, a minimized window holds no more than just before its minimize
// and every restore is back at the level before the first minimize plus at most the one-time residue (kTrimResidue), so the
// spells do not add up; whether the chain came back while minimized is reported, not required. A window
// created and never shown costs no video memory.
void TestVideoMemoryMinimizedWindowWithinBudgetOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the minimized video memory budget is judged on a hardware adapter (WARP reports no video memory)");
        return;
    }
    if (const int spells = UnseenSpellsToReport(); spells > 0)
    {
        ReportUnseenSpells(true, spells);
        return;
    }
    OnCleanThread([&]
    {
        const uint64_t before = DefaultAdapterLocal();
        AttachedHostWindow window(Mode::HwndSwapChain, false);
        static_cast<void>(PerformanceFixtures::Fx13::BuildApplication(window.Host()));
        SetWindowPos(window.Hwnd(), nullptr, 0, 0, 1920, 1080, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        window.PumpMessages();
        const uint64_t created = DefaultAdapterLocal();
        std::cout << std::format("  [VIDEO] an FX13 window created at 1920x1080 and never shown: {} B local (before it: {} B)\n", created, before);
        Require(created == before, "a window that was never shown costs no video memory");
    });
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        const uint64_t closed = ClosedWindowLeaves(mode);
        OnCleanThread([&]
        {
            Application application(mode, false);
            if (application.Composition())
            {
                const uint64_t shown = SettledLocal(application);
                for (int spell = 1; spell <= kCompositionSpells; ++spell)
                    RequireCompositionSpell(application, true, shown, closed, spell, [&] { RequireMinimizedHostIdle(application); });
                return;
            }
            const DxUi::NativeVideoMemory shown = Video();
            const WorkCounterScope minimize;
            application.Minimize();
            const WorkCounters work                 = minimize.Delta();
            const DxUi::NativeVideoMemory minimized = Video();
            std::cout << std::format("  [VIDEO] {} hardware 1920x1080: shown {} B, minimized {} B local ({} B non-local); a closed window leaves {} B; "
                                     "returned {} B; G13 minimized line {} B: {}\n",
                                     ModeName(mode),
                                     shown.localUsageBytes,
                                     minimized.localUsageBytes,
                                     minimized.nonLocalUsageBytes,
                                     closed,
                                     shown.localUsageBytes - minimized.localUsageBytes,
                                     kMinimizedBudget,
                                     minimized.localUsageBytes <= kMinimizedBudget ? "met" : "NOT MET");
            Require(work.memory.swapChainsReleasedUnseen == 1u && work.memory.deviceTrims == 1u && work.memory.direct2dClears == 0u,
                    "minimizing releases the swap chain and trims the native device stack once");
            Require(application.Host().DebugGetSwapChainSizeForTest().cx == 0, "a minimized host holds no swap chain");
            RequireMinimizedHostIdle(application);
            RequireUnseenHoldsTheClosedLevel(true, minimized.localUsageBytes, LocalAfterDirect2DClear(&application, false), closed, 0u);
        });
    }
}

// Gate clause 2: "hiding returns at least 90% of surfaceBytes on an owned device". surfaceBytes is the window's swap chain,
// 2 x 4 bytes per client pixel (16,588,800 B at 1920x1080). Both readings are reported: the return against surfaceBytes as
// worded, and the return against what the window held above what its closed window leaves. Asserted in HwndSwapChain mode: the
// hide releases the chain and trims the stack once, the host holds no chain, and a hidden window holds no more than its closed
// window leaves once Direct2D's cache is cleared through the seam (kFx13Direct2DCacheBound more before). In
// CompositionSwapChain mode the compositor may keep the released chain until the show (Rendering_Win32Host.md,
// "Video memory"), so over kCompositionSpells hides, each shown again, the same release and the absence of a chain are asserted,
// a hidden window holds no more than just before its hide and every show is back at the level before the first hide plus at most
// the one-time residue (kTrimResidue), so the spells do not add up; whether the chain came back while hidden is reported, not
// required. In both modes, shown again, the window
// presents a whole frame equal to its image before the hide.
void TestVideoMemoryHiddenWindowReturnsItsSurfaceOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the hidden video memory return is judged on a hardware adapter (WARP reports no video memory)");
        return;
    }
    if (const int spells = UnseenSpellsToReport(); spells > 0)
    {
        ReportUnseenSpells(false, spells);
        return;
    }
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        const uint64_t closed = ClosedWindowLeaves(mode);
        OnCleanThread([&]
        {
            Application application(mode, false);
            if (application.Composition())
            {
                const uint64_t shown = SettledLocal(application);
                for (int spell = 1; spell <= kCompositionSpells; ++spell)
                    RequireCompositionSpell(application, false, shown, closed, spell, nullptr);
            }
            else
                RequireHiddenWindowReturnsItsSurface(application, closed);

            // Check the before and after pixels on a separate hide/show cycle, after collecting the memory measurements.
            application.Show();
            const PresentedWindowImage before = application.ExpectedImage();
            const uint64_t rendersBefore      = application.Host().DebugGetRenderCount();
            application.Hide();
            application.Show();
            std::cout << std::format("  [VIDEO] shown again: {} renders, chain {}x{}, last present 0x{:08X}\n",
                                     application.Host().DebugGetRenderCount() - rendersBefore,
                                     application.Host().DebugGetSwapChainSizeForTest().cx,
                                     application.Host().DebugGetSwapChainSizeForTest().cy,
                                     static_cast<uint32_t>(application.Host().DebugGetLastPresentResult()));
            RequireWholeFrameShown(application, before, "the shown window presents a whole frame equal to its image before the hide");
        });
    }
}

// The first frame after a restore from minimized is whole and correct, in both modes on WARP and on hardware; and what a restore
// costs with W9.2 and without it (the paired baseline of SetUnseenVideoMemoryReleaseForTest).
void TestVideoMemoryRestorePresentsAWholeFrame()
{
    if (! Desktop())
        return;
    const bool hardware = HardwareAvailable();
    for (const bool warp : {true, false})
    {
        if (! warp && ! hardware)
        {
            SkipDxUiTest("the hardware restore case needs a hardware Direct3D adapter");
            continue;
        }
        for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
            for (const bool release : {false, true})
                OnCleanThread([&]
                {
                    DxUi::SetUnseenVideoMemoryReleaseForTest(release);
                    const auto restoreSetting = wil::scope_exit([] { DxUi::SetUnseenVideoMemoryReleaseForTest(true); });
                    Application application(mode, warp);
                    const PresentedWindowImage expected = application.ExpectedImage();
                    constexpr int kRounds               = 5;
                    RestoreCost total;
                    uint32_t staleFirstReads = 0u, maxReads = 0u;
                    for (int round = 0; round < kRounds; ++round)
                    {
                        application.Minimize();
                        const RestoreCost cost = application.Restore();
                        Require(cost.renders >= 1u && cost.presents >= 1u, "the restore presents a frame");
                        Require(application.Host().DebugGetSwapChainSizeForTest().cx == kClient.cx, "the restored chain has the client's size");
                        const PresentedRead read = ReadUntilEqual(application, expected);
                        Require(read.status == PresentedCaptureStatus::Captured && read.differing == 0u,
                                "the frame presented at the restore is whole and equals the image before the minimize");
                        staleFirstReads += read.firstReadDiffering != 0u ? 1u : 0u;
                        maxReads = (std::max)(maxReads, read.reads);
                        total.wallMs += cost.wallMs;
                        total.allocations += cost.allocations;
                        total.swapChains += cost.swapChains;
                        total.deviceObjects += cost.deviceObjects;
                        total.renders += cost.renders;
                        total.presents += cost.presents;
                        total.allocationsCounted = cost.allocationsCounted;
                    }
                    std::cout << std::format(
                        "  [RESTORE] {} {} {}: per restore {:.2f} ms (not judged), {} C++ allocations{}, {} swap chains, {} device objects, "
                        "{} renders, {} presents; first read stale in {} of {} restores, at most {} reads\n",
                        warp ? "warp" : "hardware",
                        ModeName(mode),
                        release ? "with W9.2" : "without W9.2 (baseline)",
                        total.wallMs / kRounds,
                        total.allocations / kRounds,
                        total.allocationsCounted ? "" : " (not counted in this build)",
                        static_cast<double>(total.swapChains) / kRounds,
                        static_cast<double>(total.deviceObjects) / kRounds,
                        static_cast<double>(total.renders) / kRounds,
                        static_cast<double>(total.presents) / kRounds,
                        staleFirstReads,
                        kRounds,
                        maxReads);
                    // W9.2's rule: the first read after a restore already shows the restore's whole frame (a composition chain
                    // becomes its visual's content only with its first frame). The baseline is reported, not judged.
                    // HwndSwapChain: the first read after every restore shows the restore's whole frame. CompositionSwapChain: a first
                    // read can be one compositor frame early, with W9.2's content rule and without it alike (W0.9 saw it too); the
                    // second read shows the whole frame. Both are recorded in the receipt.
                    if (release && mode == Mode::HwndSwapChain)
                        Require(staleFirstReads == 0u, "the first read after every restore shows the restore's whole frame");
                    if (release)
                        Require(maxReads <= 2u, "the restore's whole frame is shown by the second read at the latest");
                });
    }
}

// A restore to another size than the window had before the minimize: the chain is made at the new size and the frame is whole.
void TestVideoMemoryRestoreToAnotherSize()
{
    if (! Desktop())
        return;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
        OnCleanThread([&]
        {
            Application application(mode, true, SIZE{800, 600});
            const UINT dpiBefore = GetDpiForWindow(application.Hwnd());
            application.Minimize();
            WINDOWPLACEMENT placement{};
            placement.length = sizeof(placement);
            Require(GetWindowPlacement(application.Hwnd(), &placement) != FALSE, "the minimized window's placement");
            placement.rcNormalPosition.right += 160;
            placement.rcNormalPosition.bottom += 90;
            placement.showCmd = SW_SHOWMINNOACTIVE;
            Require(SetWindowPlacement(application.Hwnd(), &placement) != FALSE, "the restore size changes while minimized");
            application.Pump();
            static_cast<void>(application.Restore());
            RECT client{};
            GetClientRect(application.Hwnd(), &client);
            const SIZE chain = application.Host().DebugGetSwapChainSizeForTest();
            // What the system made of the asked placement. SetWindowPlacement brings a window placed off screen onto a monitor; on
            // a desktop whose monitors have different scales that monitor can have another DPI than the one the window was made
            // at, and the window is then scaled with it (seen: 960 x 690 asked at 144 DPI, 639 x 458 given at 96). The exact
            // size is required where the DPI did not change; elsewhere the size must be another one than before the minimize.
            RECT outer{};
            GetWindowRect(application.Hwnd(), &outer);
            const UINT dpiAfter = GetDpiForWindow(application.Hwnd());
            std::cout << std::format("  [VIDEO] {} restore to another size: asked ({},{})-({},{}), restored at ({},{})-({},{}), client {}x{}, "
                                     "chain {}x{}, DPI {} then {}\n",
                                     ModeName(mode),
                                     placement.rcNormalPosition.left,
                                     placement.rcNormalPosition.top,
                                     placement.rcNormalPosition.right,
                                     placement.rcNormalPosition.bottom,
                                     outer.left,
                                     outer.top,
                                     outer.right,
                                     outer.bottom,
                                     client.right,
                                     client.bottom,
                                     chain.cx,
                                     chain.cy,
                                     dpiBefore,
                                     dpiAfter);
            if (dpiAfter == dpiBefore)
                Require(client.right == 960 && client.bottom == 690, "the window is restored at its new size");
            else
                Require(client.right > 0 && client.bottom > 0 && (client.right != 800 || client.bottom != 600),
                        "the window is restored at another size on a monitor of another DPI");
            Require(chain.cx == client.right && chain.cy == client.bottom, "the restored chain has the new client size");
            const PresentedWindowImage expected = application.ExpectedImage();
            RequireWholeFrameShown(application, expected, "the frame at the new size is whole");
        });
}

// A DPI change while minimized (the host's WM_DPICHANGED seam, a simulation: no monitor moves): the restore presents at the new
// DPI, whole.
void TestVideoMemoryDpiChangeWhileMinimized()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application application(Mode::HwndSwapChain, true, SIZE{800, 600});
        application.Minimize();
        bool handled = false;
        static_cast<void>(application.Host().HandleMessage(application.Hwnd(), WM_DPICHANGED, MAKEWPARAM(144, 144), 0, handled));
        Require(application.Host().GetDpi() == 144.0f, "the minimized host takes the new DPI");
        Require(application.Host().DebugGetSwapChainSizeForTest().cx == 0, "the DPI change while minimized makes no swap chain");
        static_cast<void>(application.Restore());
        const PresentedWindowImage expected = application.ExpectedImage();
        RequireWholeFrameShown(application, expected, "the restore after a DPI change presents a whole frame");
        // Back to 96 DPI before the window goes.
        static_cast<void>(application.Host().HandleMessage(application.Hwnd(), WM_DPICHANGED, MAKEWPARAM(96, 96), 0, handled));
    });
}

// Device loss while minimized: the restore recovers with one new device stack and presents a whole frame.
void TestVideoMemoryDeviceLossWhileMinimized()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application application(Mode::HwndSwapChain, true, SIZE{800, 600});
        application.Minimize();
        application.Host().DebugSimulateDeviceLoss();
        application.Pump();
        const WorkCounterScope recovery;
        static_cast<void>(application.Restore());
        for (int turn = 0; turn < 20 && application.Host().DebugGetSwapChainSizeForTest().cx == 0; ++turn)
        {
            static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 50u, QS_ALLINPUT));
            application.Pump();
        }
        const WorkCounters work = recovery.Delta();
        Require(work.resources.d3d11Device.created <= 1u, "recovery after a loss while minimized creates at most one device");
        Require(application.Host().DebugGetSwapChainSizeForTest().cx == 800, "the restored host presents again after the loss");
        const PresentedWindowImage expected = application.ExpectedImage();
        RequireWholeFrameShown(application, expected, "the restore after a device loss presents a whole frame");
    });
}

// A failed swap-chain creation at the restore (the size-resource fault seam, stage 1): an ordinary failure leaves the host to
// try again at its next paint; a device-removed failure takes the device-loss path and its recovery retry.
void TestVideoMemoryRestoreFailureRetries()
{
    if (! Desktop())
        return;
    for (const HRESULT failure : {E_OUTOFMEMORY, DXGI_ERROR_DEVICE_REMOVED})
        OnCleanThread([&]
        {
            Application application(Mode::HwndSwapChain, true, SIZE{800, 600});
            application.Host().DebugSetRecoveryRetryClockForTest(0u);
            application.Minimize();
            application.Host().DebugSetNextSizeResourceFailureForTest(1u, failure);
            static_cast<void>(application.Restore());
            Require(application.Host().DebugGetSwapChainSizeForTest().cx == 0, "the failed creation leaves no chain");
            if (failure == DXGI_ERROR_DEVICE_REMOVED)
            {
                Require(application.Host().DebugGetArmedRecoveryRetryDelayMs() != 0u, "a device-removed failure arms the recovery retry");
                application.Host().DebugAdvanceRecoveryRetryClockForTest(application.Host().DebugGetArmedRecoveryRetryDelayMs());
            }
            else
            {
                application.Host().Invalidate();
            }
            application.Pump();
            Require(application.Host().DebugGetSwapChainSizeForTest().cx == 800, "the host presents again after the failed restore");
            const PresentedWindowImage expected = application.ExpectedImage();
            RequireWholeFrameShown(application, expected, "the retry presents a whole frame");
            application.Host().DebugSetRecoveryRetryClockForTest(std::nullopt);
        });
}

// Another host of the thread still presents: minimizing one window releases its chain and does not trim the shared device.
void TestVideoMemoryOtherHostKeepsTheDeviceUntrimmed()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application first(Mode::HwndSwapChain, true, SIZE{640, 480});
        Application second(Mode::HwndSwapChain, true, SIZE{640, 480});
        const WorkCounterScope scope;
        first.Minimize();
        WorkCounters work = scope.Delta();
        Require(work.memory.swapChainsReleasedUnseen == 1u && work.memory.deviceTrims == 0u && work.memory.direct2dClears == 0u,
                "a visible host on the thread keeps the device untrimmed");
        second.Minimize();
        work = scope.Delta();
        Require(work.memory.swapChainsReleasedUnseen == 2u && work.memory.deviceTrims == 1u, "the last host minimized trims the device once");
        static_cast<void>(first.Restore());
        static_cast<void>(second.Restore());
    });
}

// A popup-like window (composition chain, as MenuPopup attaches) whose content draws the canonical transient surface (shadow
// effect passes, gradients, rim) on the shared device: rendered hidden with RenderInitialFrameForShow, then shown.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
class TransientSurfaceProbe final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        const D2D1_RECT_F bounds = GetBounds();
        DxUi::PaintTransientSurface(host, D2D1::RectF(bounds.left + 12.0f, bounds.top + 12.0f, bounds.right - 12.0f, bounds.bottom - 12.0f));
    }
};
#pragma warning(pop)

struct PopupOpen
{
    WorkCounters work{};
    DxUi::WindowHostBitmapCapture frame;
};

class PopupLike final
{
public:
    PopupLike() : _window(Mode::CompositionSwapChain, true)
    {
        auto root = std::make_unique<DxUi::Panel>();
        root->AddChild<TransientSurfaceProbe>()->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 140.0f));
        root->AddChild<DxUi::Label>(L"Popup item")->SetBounds(D2D1::RectF(28.0f, 28.0f, 192.0f, 52.0f));
        _window.Host().SetRoot(std::move(root));
        SetWindowPos(_window.Hwnd(), HWND_BOTTOM, -32000, -32000, 220, 140, SWP_NOACTIVATE);
    }
    PopupLike(const PopupLike&)            = delete;
    PopupLike& operator=(const PopupLike&) = delete;
    PopupLike(PopupLike&&)                 = delete;
    PopupLike& operator=(PopupLike&&)      = delete;
    ~PopupLike()                           = default;

    // One open as a menu opens: the first frame rendered while hidden, then the show; its counters, then its frame.
    [[nodiscard]] PopupOpen Open()
    {
        PopupOpen open;
        const WorkCounterScope scope;
        Require(_window.Host().RenderInitialFrameForShow(), "the popup renders its first frame before the show");
        ShowWindow(_window.Hwnd(), SW_SHOWNOACTIVATE);
        RedrawWindow(_window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE); // off screen a show exposes nothing
        _window.PumpMessages();
        open.work = scope.Delta();
        Require(_window.Host().DebugCaptureBitmap(open.frame, true), "the popup's frame is captured");
        _window.PumpMessages();
        return open;
    }
    void Hide()
    {
        ShowWindow(_window.Hwnd(), SW_HIDE);
        _window.PumpMessages();
    }

private:
    AttachedHostWindow _window;
};

void RequireSameOpen(const PopupOpen& before, const PopupOpen& after, const char* what)
{
    std::cout << std::format("  [POPUP] {}: renders {} then {}, presents {} then {}, show paints validated {} then {}, devices {} then {}\n",
                             what,
                             before.work.frame.renders,
                             after.work.frame.renders,
                             before.work.frame.presents,
                             after.work.frame.presents,
                             before.work.frame.showPaintsValidated,
                             after.work.frame.showPaintsValidated,
                             before.work.resources.d3d11Device.created,
                             after.work.resources.d3d11Device.created);
    Require(after.work.resources.d3d11Device.created == 0u && after.work.frame.d2dDevices == 0u, "the popup's open creates no device");
    Require(after.work.frame.renders == 1u && after.work.frame.showPaintsValidated == 1u, "the popup's open renders once, as before the trim");
    Require(before.frame.widthPx == after.frame.widthPx && before.frame.heightPx == after.frame.heightPx && before.frame.bgraPixels == after.frame.bgraPixels,
            "the popup's open after the trim renders the same pixels");
}

// W2.4 survives W9.2's trim: the shared stack is kept, and a popup opened right after a minimize and restore (or a hide and
// show) of the last presenting window, or shown again after it was itself hidden while the main window was minimized, renders
// once and the same pixels.
void TestVideoMemoryPopupAfterMinimizeRendersOnce()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application application(Mode::HwndSwapChain, true, SIZE{640, 480});
        PopupOpen reference;
        {
            PopupLike popup;
            reference = popup.Open();
        }
        // A popup opened right after a minimize and restore of the window (which trimmed the stack).
        {
            const WorkCounterScope trim;
            application.Minimize();
            Require(trim.Delta().memory.deviceTrims == 1u, "the minimize trimmed the shared stack");
            static_cast<void>(application.Restore());
            PopupLike popup;
            RequireSameOpen(reference, popup.Open(), "after a minimize and restore");
        }
        // The same after a hide and show.
        {
            application.Hide();
            application.Show();
            PopupLike popup;
            RequireSameOpen(reference, popup.Open(), "after a hide and show");
        }
        // A popup hidden while the window is minimized (its chain released, the stack trimmed), then opened again.
        {
            PopupLike popup;
            static_cast<void>(popup.Open());
            application.Minimize();
            const WorkCounterScope trim;
            popup.Hide();
            Require(trim.Delta().memory.deviceTrims == 1u, "hiding the last presenting popup trimmed the shared stack");
            RequireSameOpen(reference, popup.Open(), "a popup shown again after its hide trimmed the stack");
            popup.Hide();
            static_cast<void>(application.Restore());
        }
    });
}

// What WARP reports, for the receipt: QueryNativeVideoMemory succeeds on the software adapter and reports zero usage.
void TestVideoMemoryWarpReportsNoVideoMemory()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application application(Mode::HwndSwapChain, true, SIZE{640, 480});
        const DxUi::NativeVideoMemory shown = Video();
        application.Minimize();
        const DxUi::NativeVideoMemory minimized = Video();
        std::cout << std::format("  [VIDEO] WARP: software {} shown local {} non-local {}; minimized local {} non-local {}; budget local {}\n",
                                 shown.softwareAdapter,
                                 shown.localUsageBytes,
                                 shown.nonLocalUsageBytes,
                                 minimized.localUsageBytes,
                                 minimized.nonLocalUsageBytes,
                                 shown.localBudgetBytes);
        Require(shown.softwareAdapter, "a forced-WARP window reports the software adapter");
        static_cast<void>(application.Restore());
    });
}

// While an EmbeddedHost is attached on the thread (W2.4 keeps the native stack alive) a minimized native window still releases
// its chain and the stack is trimmed. The application's own device (here a hardware GraphicsFixture with its 1080p target)
// counts in the process's usage too: the number is reported with and without that share. Beside that device the minimized window
// holds its closed window's level once Direct2D's cache is cleared through the seam, and at most kFx13Direct2DCacheBound more before.
void TestVideoMemoryMinimizedWithEmbeddedHostAttachedOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the minimized video memory with an EmbeddedHost is measured on a hardware adapter");
        return;
    }
    const uint64_t closed = ClosedWindowLeaves(Mode::HwndSwapChain);
    OnCleanThread([&]
    {
        GraphicsFixture gpu;
        gpu.width  = 1920u;
        gpu.height = 1080u;
        Require(SUCCEEDED(gpu.Create(false)), "the application's hardware device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Require(SUCCEEDED(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics)), "the application's pool");
        DxUi::EmbeddedHost view;
        Require(SUCCEEDED(view.Attach(graphics, StoppedTestClock())), "the application's EmbeddedHost attaches");
        const uint64_t application = DefaultAdapterLocal(); // the application's own device and 1080p target
        {
            Application window(Mode::HwndSwapChain, false);
            const uint64_t shown = DefaultAdapterLocal();
            window.Minimize();
            const uint64_t minimized = DefaultAdapterLocal();
            std::cout << std::format("  [VIDEO] hardware with an EmbeddedHost attached: the application's device alone {} B; shown {} B; minimized {} B "
                                     "(returned {} B; the native share {} B, a closed window leaves {} B); G13 minimized line {} B: {}\n",
                                     application,
                                     shown,
                                     minimized,
                                     shown - minimized,
                                     minimized - application,
                                     closed,
                                     kMinimizedBudget,
                                     minimized <= kMinimizedBudget ? "met" : "NOT MET");
            // Beside the application's device, as without an EmbeddedHost: the closed window's level, plus Direct2D's bounded cache
            // until that cache is cleared through the seam.
            RequireUnseenHoldsTheClosedLevel(true, minimized, LocalAfterDirect2DClear(&window, true), closed, application);
        }
        view.Detach();
    });
}
// Stated limits, each measured once on hardware: a child host whose top-level is minimized keeps its chain (it receives no
// message at the restore), and a window under WM_SETREDRAW FALSE keeps its chain (no hide is announced).
void TestVideoMemoryStatedLimitsOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the stated limits are measured on a hardware adapter");
        return;
    }
    OnCleanThread([&]
    {
        const wil::unique_hwnd parent(CreateWindowExW(
            WS_EX_NOACTIVATE, L"STATIC", L"", WS_OVERLAPPEDWINDOW, -32000, -32000, 1920, 1080, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
        Require(parent != nullptr, "the child host's plain top-level window");
        AttachedHostWindow child(Mode::HwndSwapChain, false);
        static_cast<void>(PerformanceFixtures::Fx13::BuildApplication(child.Host()));
        SetWindowLongPtrW(child.Hwnd(), GWL_STYLE, WS_CHILD | WS_VISIBLE);
        SetParent(child.Hwnd(), parent.get());
        RECT client{};
        GetClientRect(parent.get(), &client);
        SetWindowPos(child.Hwnd(), nullptr, 0, 0, client.right, client.bottom, SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
        child.Host().Invalidate();
        child.PumpMessages();
        const uint64_t shownLocal = DefaultAdapterLocal();
        ShowWindow(parent.get(), SW_SHOWMINNOACTIVE);
        child.PumpMessages();
        const uint64_t minimizedLocal = DefaultAdapterLocal();
        const SIZE chain              = child.Host().DebugGetSwapChainSizeForTest();
        std::cout << std::format("  [LIMIT] child host {}x{} under a minimized top-level: shown {} B local, minimized {} B local, chain {}x{} kept\n",
                                 client.right,
                                 client.bottom,
                                 shownLocal,
                                 minimizedLocal,
                                 chain.cx,
                                 chain.cy);
        ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
        child.PumpMessages();
        SetParent(child.Hwnd(), nullptr);
    });
    OnCleanThread([&]
    {
        Application application(Mode::HwndSwapChain, false);
        const uint64_t shownLocal = DefaultAdapterLocal();
        SendMessageW(application.Hwnd(), WM_SETREDRAW, FALSE, 0);
        application.Pump();
        const uint64_t blockedLocal = DefaultAdapterLocal();
        std::cout << std::format("  [LIMIT] 1920x1080 window under WM_SETREDRAW FALSE: shown {} B local, blocked {} B local, chain {}x{} kept\n",
                                 shownLocal,
                                 blockedLocal,
                                 application.Host().DebugGetSwapChainSizeForTest().cx,
                                 application.Host().DebugGetSwapChainSizeForTest().cy);
        SendMessageW(application.Hwnd(), WM_SETREDRAW, TRUE, 0);
        RedrawWindow(application.Hwnd(), nullptr, nullptr, RDW_INVALIDATE);
        application.Pump();
    });
}

namespace
{
// Steady frames of a fixture on a hardware window under one Direct2D texture cap: counters the cap could change, per run.
struct SteadyWork
{
    uint64_t renders = 0u, paints = 0u, created = 0u, bitmaps = 0u, effects = 0u, commandLists = 0u, layouts = 0u, shadowPasses = 0u;
    uint64_t allocations                     = 0u;
    bool operator==(const SteadyWork&) const = default;
};
struct FrameCost
{
    uint64_t created = 0u, allocations = 0u;
    double wallMs = 0.0;
};
struct SteadyRun
{
    SteadyWork work;
    uint64_t localAfterSteps = 0u;
    uint64_t localAfterTrim  = 0u;
    FrameCost normalFrame;
    FrameCost frameAfterTrim;
};

[[nodiscard]] FrameCost WholeFrame(WindowFixtureSession& session)
{
    FrameCost cost;
#if defined(_DEBUG)
    const _CRT_ALLOC_HOOK previous = InstallAllocationHook(&CountAllocation);
#endif
    allocations = 0u;
    LARGE_INTEGER frequency{}, start{}, end{};
    QueryPerformanceFrequency(&frequency);
    const WorkCounterScope scope;
    QueryPerformanceCounter(&start);
    countAllocations = true;
    session.Host().Invalidate();
    session.Frame();
    countAllocations = false;
    QueryPerformanceCounter(&end);
#if defined(_DEBUG)
    static_cast<void>(InstallAllocationHook(previous));
#endif
    cost.created     = DxUi::Detail::TotalCreated(scope.Delta());
    cost.allocations = allocations;
    cost.wallMs      = static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
    return cost;
}

[[nodiscard]] SteadyRun RunSteady(const PerformanceFixtures::Definition& definition, const PerformanceFixtures::Variant& variant, UINT64 cap)
{
    SteadyRun run;
    OnCleanThread([&]
    {
        const auto session = OpenWindowFixtureSession(definition, variant, false, Mode::HwndSwapChain);
        session->Frame();
        wil::com_ptr<ID2D1Device> d2d;
        session->Host().GetDeviceContext()->GetDevice(d2d.put());
        Require(d2d != nullptr, "the session's Direct2D device");
        d2d->SetMaximumTextureMemory(cap);
#if defined(_DEBUG)
        const _CRT_ALLOC_HOOK previous = InstallAllocationHook(&CountAllocation);
#endif
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
            for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
            {
                session->Step(phase, step);
                const bool measured = definition.phases[phase].kind != PerformanceFixtures::PhaseKind::Warmup;
                allocations         = 0u;
                countAllocations    = measured;
                const WorkCounterScope scope;
                session->Frame();
                countAllocations = false;
                if (! measured)
                    continue;
                const WorkCounters work = scope.Delta();
                run.work.renders += work.frame.renders;
                run.work.paints += work.frame.paintExecutions;
                run.work.created += DxUi::Detail::TotalCreated(work);
                run.work.bitmaps += work.resources.bitmap.created;
                run.work.effects += work.resources.effect.created;
                run.work.commandLists += work.resources.commandList.created;
                run.work.layouts += work.resources.textLayout.created;
                run.work.shadowPasses += work.frame.shadowPasses;
                run.work.allocations += allocations;
            }
#if defined(_DEBUG)
        static_cast<void>(InstallAllocationHook(previous));
#endif
        run.normalFrame     = WholeFrame(*session);
        run.localAfterSteps = Video().localUsageBytes;
        DxUi::TrimNativeDeviceStackSteps(true, true, true); // an idle ClearResources and trim of the shown window
        run.localAfterTrim = Video().localUsageBytes;
        run.frameAfterTrim = WholeFrame(*session);
    });
    return run;
}

// The default Direct2D texture cap of a device, read from a device of DxUi's own creation sequence that nothing capped.
[[nodiscard]] UINT64 DefaultTextureCap()
{
    wil::com_ptr<ID3D11Device> device;
    wil::com_ptr<ID2D1Factory1> factory;
    wil::com_ptr<IDXGIDevice> dxgi;
    wil::com_ptr<ID2D1Device> d2d;
    if (FAILED(D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0u, D3D11_SDK_VERSION, device.put(), nullptr, nullptr)) ||
        FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(factory.put()))) || FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.put()))) ||
        FAILED(factory->CreateDevice(dxgi.get(), d2d.put())))
        return 0u;
    return d2d->GetMaximumTextureMemory();
}
} // namespace

// W9.2's Direct2D texture cap and the idle trim it does not build, measured on hardware on the heaviest window fixtures: what
// Direct2D's caches hold at steady state (what a ClearResources and Trim of the shown window returns), that steady frames under
// the cap do the same work as under Direct2D's default, and what the frame after an idle trim costs against a normal one.
void TestVideoMemoryTextureCapAndIdleTrimOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the texture cap is measured on a hardware adapter");
        return;
    }
    const UINT64 defaultCap = DefaultTextureCap();
    constexpr UINT64 kCap   = 32u * kMiB; // kNativeDirect2DTextureMemoryBytes in DxUi.WindowHost.cpp
    std::cout << std::format("  [CAP] Direct2D's default texture cap {} B; DxUi's {} B\n", defaultCap, kCap);
    constexpr PerformanceFixtures::Variant kTextPage200{"page-200pct", 1600u, 1200u, 192.0f, false, false};
    const PerformanceFixtures::Variant* const fx5Uhd = PerformanceFixtures::Fx5::kDefinition.FindVariant("uhd-192dpi");
    const std::pair<const PerformanceFixtures::Definition*, const PerformanceFixtures::Variant*> cases[] = {
        {&PerformanceFixtures::Fx5::kDefinition, &PerformanceFixtures::Fx5::kVariants[0]},
        {&PerformanceFixtures::Fx5::kDefinition, fx5Uhd},
        {&PerformanceFixtures::Fx1::kDefinition, &PerformanceFixtures::Fx1::kVariants[0]},
        {&PerformanceFixtures::Fx1::kDefinition, &kTextPage200},
        {&PerformanceFixtures::Fx13::kDefinition, &PerformanceFixtures::Fx13::kVariants[0]},
    };
    for (const auto& [definition, variant] : cases)
    {
        Require(variant != nullptr, "the fixture declares the variant");
        const SteadyRun capped   = RunSteady(*definition, *variant, kCap);
        const SteadyRun uncapped = RunSteady(*definition, *variant, defaultCap != 0u ? defaultCap : UINT64_MAX);
        const uint64_t returned  = capped.localAfterSteps > capped.localAfterTrim ? capped.localAfterSteps - capped.localAfterTrim : 0u;
        std::cout << std::format(
            "  [CAP] {}@{} {}x{} {} DPI: steady {} B local; an idle ClearResources and Trim returns {} B; steady work equal under both caps: {} "
            "({} renders, {} paints, {} objects created, {} bitmaps, {} effects, {} command lists, {} layouts, {} shadow passes, {} "
            "allocations; uncapped {} objects, {} allocations)\n",
            definition->id,
            variant->name,
            variant->width,
            variant->height,
            variant->dpi,
            capped.localAfterSteps,
            returned,
            capped.work == uncapped.work,
            capped.work.renders,
            capped.work.paints,
            capped.work.created,
            capped.work.bitmaps,
            capped.work.effects,
            capped.work.commandLists,
            capped.work.layouts,
            capped.work.shadowPasses,
            capped.work.allocations,
            uncapped.work.created,
            uncapped.work.allocations);
        std::cout << std::format(
            "  [IDLE] {}@{}: normal whole frame {} objects, {} allocations, {:.2f} ms; frame after the idle trim {} objects, {} allocations, "
            "{:.2f} ms (not judged)\n",
            definition->id,
            variant->name,
            capped.normalFrame.created,
            capped.normalFrame.allocations,
            capped.normalFrame.wallMs,
            capped.frameAfterTrim.created,
            capped.frameAfterTrim.allocations,
            capped.frameAfterTrim.wallMs);
        Require(capped.work == uncapped.work, "steady frames under DxUi's texture cap do the same work as under Direct2D's default");
    }
}

namespace
{
// The process's local usage on the default hardware adapter, readable before any DxUi device exists.
[[nodiscard]] uint64_t DefaultAdapterLocal()
{
    wil::com_ptr<IDXGIFactory1> factory;
    wil::com_ptr<IDXGIAdapter1> adapter;
    wil::com_ptr<IDXGIAdapter3> adapter3;
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) || FAILED(factory->EnumAdapters1(0u, adapter.put())) ||
        FAILED(adapter->QueryInterface(IID_PPV_ARGS(adapter3.put()))) || FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)))
        return 0u;
    return local.CurrentUsage;
}

void Row(const char* mode, const char* step)
{
    std::cout << std::format("  [STEPS] {:<20} | {:<70} | {:>10} B\n", mode, step, DefaultAdapterLocal());
}

void CompositorFrames(int frames, Application* application)
{
    for (int frame = 0; frame < frames; ++frame)
    {
        static_cast<void>(DwmFlush());
        if (application)
            application->Pump();
    }
}
} // namespace

// The diagnosis of the minimized number, one row per step, in both modes on hardware: what remains after each part of the
// release and after 1, 5 and 30 compositor frames (DwmFlush), against the device's own baseline (the stack and a 1x1 chain of a
// window never shown). Report only.
void TestVideoMemoryReleaseStepsOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the release steps are read on a hardware adapter");
        return;
    }
    OnCleanThread([&]
    {
        Row("-", "before any window");
        {
            AttachedHostWindow window(Mode::HwndSwapChain, false);
            SetWindowPos(window.Hwnd(), nullptr, 0, 0, 1, 1, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            static_cast<void>(window.Host().PrimeForShow());
            Row("-", "device baseline: native stack and a 1x1 chain, never shown");
            DxUi::TrimNativeDeviceStack();
            CompositorFrames(5, nullptr);
            Row("-", "device baseline after a trim and 5 compositor frames");
        }
        Row("-", "after the last window closed (stack released)");
    });
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        const char* const name = ModeName(mode);
        OnCleanThread([&]
        {
            DxUi::SetUnseenVideoMemoryReleaseForTest(false);
            const auto restoreSetting = wil::scope_exit([] { DxUi::SetUnseenVideoMemoryReleaseForTest(true); });
            Application application(mode, false);
            Row(name, "shown 1920x1080 (pre-W9.2 path)");
            application.Minimize();
            Row(name, "minimized: chain released by the zero-size rule only");
            CompositorFrames(1, &application);
            Row(name, "  + 1 compositor frame");
            CompositorFrames(4, &application);
            Row(name, "  + 5 compositor frames");
            DxUi::TrimNativeDeviceStackSteps(true, false, false);
            Row(name, "  + Direct2D ClearResources(0)");
            DxUi::TrimNativeDeviceStackSteps(false, true, false);
            Row(name, "  + ClearState and Flush");
            DxUi::TrimNativeDeviceStackSteps(false, false, true);
            Row(name, "  + IDXGIDevice3::Trim");
            CompositorFrames(30, &application);
            Row(name, "  + 30 compositor frames");
            static_cast<void>(application.Restore());
        });
        OnCleanThread([&]
        {
            Application application(mode, false);
            Row(name, "shown 1920x1080 (W9.2)");
            application.Minimize();
            Row(name, "minimized with W9.2 (content cleared, chain released, trim)");
            CompositorFrames(1, &application);
            Row(name, "  + 1 compositor frame");
            CompositorFrames(4, &application);
            Row(name, "  + 5 compositor frames");
            CompositorFrames(25, &application);
            Row(name, "  + 30 compositor frames");
            DxUi::TrimNativeDeviceStackSteps(false, true, false);
            Row(name, "  + ClearState and Flush (a second flush, after the frames)");
            application.Host().DebugSimulateDeviceLoss(); // drops the host's device context and the whole stack
            application.Pump();
            CompositorFrames(5, &application);
            Row(name, "  + the host's device resources and the stack discarded (simulated loss)");
            static_cast<void>(application.Restore());
            Row(name, "restored");
        });
    }
}

// Whose is the remainder: the window closed while an EmbeddedHost keeps the native stack (W2.4), then that stack trimmed
// and released. Report only.
void TestVideoMemoryRemainderOwnerOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the remainder is read on a hardware adapter");
        return;
    }
    OnCleanThread([&]
    {
        GraphicsFixture gpu;
        Require(SUCCEEDED(gpu.Create(true)), "the application's WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Require(SUCCEEDED(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics)), "the application's pool");
        DxUi::EmbeddedHost view;
        Require(SUCCEEDED(view.Attach(graphics, StoppedTestClock())), "an EmbeddedHost keeps the native stack");
        {
            Application application(Mode::HwndSwapChain, false);
            Row("HwndSwapChain", "shown 1920x1080, EmbeddedHost attached (WARP)");
            application.Minimize();
            Row("HwndSwapChain", "minimized with W9.2");
        }
        CompositorFrames(5, nullptr);
        Row("HwndSwapChain", "window destroyed, stack kept for the EmbeddedHost, 5 frames");
        DxUi::TrimNativeDeviceStack();
        CompositorFrames(30, nullptr);
        Row("HwndSwapChain", "  + trim of the kept stack and 30 frames");
        DxUi::DiagnoseNativeDeviceStackForTest(DxUi::NativeDeviceStackDiagnosis::PurgeDirect2DWithOneByteTextureCap);
        DxUi::TrimNativeDeviceStackSteps(false, true, true);
        CompositorFrames(5, nullptr);
        Row("HwndSwapChain", "  + Direct2D purged under a 1-byte texture cap, flush, trim");
        DxUi::DiagnoseNativeDeviceStackForTest(DxUi::NativeDeviceStackDiagnosis::DropDirect2DDevice);
        DxUi::TrimNativeDeviceStackSteps(false, true, true);
        CompositorFrames(5, nullptr);
        Row("HwndSwapChain", "  + the stack's Direct2D device released, flush, trim");
        Require(DxUi::ReleaseRetainedNativeDeviceStack(), "the kept stack is released");
        CompositorFrames(5, nullptr);
        Row("HwndSwapChain", "  + ReleaseRetainedNativeDeviceStack and 5 frames");
        view.Detach();
    });
}

namespace
{
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
// One drawing feature over the whole control, for the bisection of what the device keeps after a real frame.
class FeatureProbe final : public DxUi::Control
{
public:
    explicit FeatureProbe(int feature) : _feature(feature)
    {
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc      = host.GetDeviceContext();
        ID2D1SolidColorBrush* const brush = host.GetSolidBrush(D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f));
        if (! dc || ! brush)
            return;
        const D2D1_RECT_F bounds = GetBounds();
        const D2D1_RECT_F inner  = D2D1::RectF(bounds.left + 40.0f, bounds.top + 40.0f, bounds.right - 40.0f, bounds.bottom - 40.0f);
        wil::com_ptr<ID2D1Factory> factory;
        dc->GetFactory(factory.put());
        switch (_feature)
        {
            case 1: dc->FillRectangle(inner, brush); break;
            case 2: break; // text: a Label sibling draws it
            case 3:
            case 4:
            case 5:
            {
                wil::com_ptr<ID2D1RoundedRectangleGeometry> rounded;
                if (FAILED(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(inner, 24.0f, 24.0f), rounded.put())))
                    return;
                D2D1_LAYER_PARAMETERS1 parameters = D2D1::LayerParameters1(D2D1::InfiniteRect(), _feature == 4 ? nullptr : rounded.get());
                if (_feature == 4)
                    parameters.opacity = 0.5f;
                if (_feature == 3)
                    parameters.maskAntialiasMode = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE;
                dc->PushLayer(parameters, nullptr);
                dc->FillRectangle(bounds, brush);
                dc->PopLayer();
                break;
            }
            case 6: DxUi::PaintTransientSurface(host, inner); break;
            default: break;
        }
    }

private:
    int _feature;
};
#pragma warning(pop)

[[nodiscard]] uint64_t KeptAfterScene(int feature, SIZE client)
{
    {
        AttachedHostWindow window(Mode::HwndSwapChain, false);
        window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        if (feature == 7)
            static_cast<void>(PerformanceFixtures::Fx13::BuildApplication(window.Host()));
        else
        {
            auto root = std::make_unique<DxUi::Panel>();
            if (feature != 0)
                root->AddChild<FeatureProbe>(feature)->SetBounds(D2D1::RectF(0.0f, 0.0f, 1000.0f, 600.0f));
            if (feature == 2)
                root->AddChild<DxUi::Label>(L"One line of text")->SetBounds(D2D1::RectF(16.0f, 16.0f, 400.0f, 48.0f));
            window.Host().SetRoot(std::move(root));
        }
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), client), "the bisection window is shown off-screen");
        window.PumpMessages();
    }
    DxUi::TrimNativeDeviceStackSteps(true, true, true); // with the clear, as ClosedWindowLeaves
    CompositorFrames(5, nullptr);
    const uint64_t kept = DefaultAdapterLocal();
    Require(DxUi::ReleaseRetainedNativeDeviceStack(), "the kept stack is released between scenes");
    CompositorFrames(5, nullptr);
    return kept;
}
} // namespace

// The bisection: which drawing makes the device keep video memory after the window is gone (the stack kept by an EmbeddedHost,
// trimmed), and whether it scales with the target. Report only.
void TestVideoMemoryKeptBySceneOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("the bisection is read on a hardware adapter");
        return;
    }
    OnCleanThread([&]
    {
        GraphicsFixture gpu;
        Require(SUCCEEDED(gpu.Create(true)), "the application's WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Require(SUCCEEDED(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics)), "the application's pool");
        DxUi::EmbeddedHost view;
        Require(SUCCEEDED(view.Attach(graphics, StoppedTestClock())), "an EmbeddedHost keeps the native stack");
        const char* const names[] = {"clear and present only",
                                     "+ a filled rectangle",
                                     "+ one line of text",
                                     "a rounded per-primitive layer mask",
                                     "a layer with opacity",
                                     "a rounded layer mask (aliased default)",
                                     "the transient surface (shadow effect)",
                                     "FX13"};
        for (const SIZE size : {SIZE{1280, 720}, SIZE{1920, 1080}, SIZE{3840, 2160}})
            for (int feature = 0; feature <= 7; ++feature)
            {
                if (size.cx != 1920 && feature != 0 && feature != 7)
                    continue;
                std::cout << std::format("  [SCENE] {}x{} {:<42} kept {:>10} B\n", size.cx, size.cy, names[feature], KeptAfterScene(feature, size));
            }
        view.Detach();
    });
}

// W9.2 corrections: a window unseen beside other shown windows, the counters of each unseen transition, the cost of a show after
// a hide, and a composition content commit that fails.
namespace
{
constexpr int kSettleFrames = 10;

void SettleFrames(const std::vector<Application*>& applications)
{
    for (int frame = 0; frame < kSettleFrames; ++frame)
    {
        static_cast<void>(DwmFlush());
        for (Application* application : applications)
            application->Pump();
    }
}

// What the same window returns when it is alone on its thread (its release is then followed by the trim).
[[nodiscard]] uint64_t ReturnedWhenAlone(Mode mode, bool minimize)
{
    uint64_t returned = 0u;
    OnCleanThread([&]
    {
        Application alone(mode, false);
        SettleFrames({&alone});
        const uint64_t shown = Video().localUsageBytes;
        ShowWindow(alone.Hwnd(), minimize ? SW_SHOWMINNOACTIVE : SW_HIDE);
        alone.Pump();
        SettleFrames({&alone});
        const uint64_t unseen = Video().localUsageBytes;
        returned              = shown > unseen ? shown - unseen : 0u;
        std::cout << std::format(
            "  [ALONE] {} {}: shown {} B, unseen {} B, returned {} B local\n", ModeName(mode), minimize ? "minimized" : "hidden", shown, unseen, returned);
        ShowWindow(alone.Hwnd(), SW_SHOWNOACTIVATE);
        alone.Pump();
    });
    return returned;
}

struct TransitionCounters
{
    uint64_t released                                                       = 0u;
    uint64_t trims                                                          = 0u;
    uint64_t clears                                                         = 0u;
    uint64_t flushes                                                        = 0u;
    uint64_t chains                                                         = 0u;
    [[nodiscard]] bool operator==(const TransitionCounters&) const noexcept = default;
};

[[nodiscard]] std::string Describe(const TransitionCounters& counters)
{
    return std::format(
        "released {} trims {} clears {} flushes {} chains {}", counters.released, counters.trims, counters.clears, counters.flushes, counters.chains);
}

// A hide releases at the WindowHost.HiddenRelease message it posts. The negative control (run alone, by name):
// DXUI_TEST_DROP_HIDDEN_RELEASE=1 removes that message before it is dispatched, so a hide releases nothing.
void DropHiddenReleasesIfAsked(HWND hwnd)
{
    std::array<wchar_t, 4u> value{};
    if (GetEnvironmentVariableW(L"DXUI_TEST_DROP_HIDDEN_RELEASE", value.data(), static_cast<DWORD>(value.size())) == 0u || value[0] != L'1')
        return;
    const UINT message = DxUi::WndMsg::WindowHostHiddenRelease().value;
    MSG dropped{};
    while (message != 0u && PeekMessageW(&dropped, hwnd, message, message, PM_REMOVE) != FALSE)
        std::cout << "  [TRANSITION] negative control: the hidden release message is dropped\n";
}

// Runs one transition on the application's window and compares its counters with the contract's. The pump after it
// dispatches the release a hide posts.
void RunTransition(Application& application, const char* what, const std::function<void()>& transition, const TransitionCounters& expected, int& mismatches)
{
    const WorkCounterScope scope;
    transition();
    DropHiddenReleasesIfAsked(application.Hwnd());
    application.Pump();
    const WorkCounters work = scope.Delta();
    const TransitionCounters actual{
        work.memory.swapChainsReleasedUnseen, work.memory.deviceTrims, work.memory.direct2dClears, work.memory.immediateContextFlushes, work.frame.swapChains};
    std::cout << std::format(
        "  [TRANSITION] {:<46}: {}{}\n", what, Describe(actual), actual == expected ? "" : std::format("  (expected {})", Describe(expected)));
    if (! (actual == expected))
        ++mismatches;
}

void ShowCommand(Application& application, int command)
{
    ShowWindow(application.Hwnd(), command);
}

void PositionFlags(Application& application, UINT flags)
{
    SetWindowPos(application.Hwnd(), nullptr, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}
} // namespace

// A window minimized or hidden while other windows of its thread stay shown and idle returns its chain's video memory at once,
// not at the other windows' next present: the release submits the chain's destruction even where the trim is skipped. Both
// modes, a minimize and a hide, with one and with two other shown windows; judged against the same window alone on its thread.
void TestVideoMemoryUnseenBesideShownWindowsReturnsItsChainOnHardware()
{
    if (! Desktop())
        return;
    if (! HardwareAvailable())
    {
        SkipDxUiTest("video memory is read on a hardware adapter");
        return;
    }
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
        for (const bool minimize : {true, false})
            for (const int others : {1, 2})
            {
                const uint64_t alone = ReturnedWhenAlone(mode, minimize);
                Require(alone > 0u, "the window alone on its thread returns video memory");
                OnCleanThread([&]
                {
                    std::vector<std::unique_ptr<Application>> shownOthers;
                    std::vector<Application*> all;
                    for (int index = 0; index < others; ++index)
                    {
                        shownOthers.push_back(std::make_unique<Application>(Mode::HwndSwapChain, false, SIZE{320, 200}));
                        all.push_back(shownOthers.back().get());
                    }
                    Application big(mode, false);
                    all.push_back(&big);
                    SettleFrames(all);
                    const uint64_t shown = Video().localUsageBytes;
                    const WorkCounterScope scope;
                    ShowWindow(big.Hwnd(), minimize ? SW_SHOWMINNOACTIVE : SW_HIDE);
                    SettleFrames(all);
                    const WorkCounters work = scope.Delta();
                    const uint64_t unseen   = Video().localUsageBytes;
                    const uint64_t returned = shown > unseen ? shown - unseen : 0u;
                    std::cout << std::format("  [BESIDE] {} {} beside {} shown idle window(s): shown {} B, unseen {} B, returned {} B (alone {} B) | released "
                                             "{} trims {} flushes {}\n",
                                             ModeName(mode),
                                             minimize ? "minimized" : "hidden",
                                             others,
                                             shown,
                                             unseen,
                                             returned,
                                             alone,
                                             work.memory.swapChainsReleasedUnseen,
                                             work.memory.deviceTrims,
                                             work.memory.immediateContextFlushes);
                    Require(work.memory.deviceTrims == 0u, "a shown window of the thread keeps the device untrimmed");
                    Require(returned * 10u >= alone * 9u, "the window's chain leaves video memory while the others stay shown and idle");
                    ShowWindow(big.Hwnd(), SW_SHOWNOACTIVATE);
                    big.Pump();
                });
            }
}

// The counters of each unseen transition, exactly. A host that has released for being unseen does nothing more until it has had
// a swap chain again: a hide of a minimized window, a show-minimized and a repeated hide release and trim nothing. Both modes
// (WARP; counters only), alone on the thread and beside another shown window (the trim is skipped, the flush is not).
void TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce()
{
    if (! Desktop())
        return;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        std::cout << std::format("  [TRANSITION] {} alone on its thread\n", ModeName(mode));
        OnCleanThread([&]
        {
            Application application(mode, true, SIZE{640, 480});
            int mismatches = 0;
            //                                                                              released trims clears flushes chains
            RunTransition(application, "minimize", [&] { ShowCommand(application, SW_SHOWMINNOACTIVE); }, {1u, 1u, 0u, 2u, 0u}, mismatches);
            RunTransition(application, "hide of the minimized window", [&] { ShowCommand(application, SW_HIDE); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "show minimized", [&] { ShowCommand(application, SW_SHOWMINNOACTIVE); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "restore", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            RunTransition(application, "hide", [&] { ShowCommand(application, SW_HIDE); }, {1u, 1u, 0u, 2u, 0u}, mismatches);
            RunTransition(
                application, "SetWindowPos hide of the hidden window", [&] { PositionFlags(application, SWP_HIDEWINDOW); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "show", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            RunTransition(application, "minimize (again)", [&] { ShowCommand(application, SW_SHOWMINNOACTIVE); }, {1u, 1u, 0u, 2u, 0u}, mismatches);
            RunTransition(application, "hide", [&] { ShowCommand(application, SW_HIDE); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "show minimized", [&] { ShowCommand(application, SW_SHOWMINNOACTIVE); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "restore", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            RunTransition(application, "SetWindowPos hide", [&] { PositionFlags(application, SWP_HIDEWINDOW); }, {1u, 1u, 0u, 2u, 0u}, mismatches);
            RunTransition(application, "SetWindowPos show", [&] { PositionFlags(application, SWP_SHOWWINDOW); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            Require(mismatches == 0, "every unseen transition releases and trims once, and a host already released does nothing more");
        });
        std::cout << std::format("  [TRANSITION] {} beside another shown window\n", ModeName(mode));
        OnCleanThread([&]
        {
            Application other(Mode::HwndSwapChain, true, SIZE{320, 200});
            Application application(mode, true, SIZE{640, 480});
            int mismatches = 0;
            RunTransition(application, "minimize", [&] { ShowCommand(application, SW_SHOWMINNOACTIVE); }, {1u, 0u, 0u, 2u, 0u}, mismatches);
            RunTransition(application, "hide of the minimized window", [&] { ShowCommand(application, SW_HIDE); }, {0u, 0u, 0u, 0u, 0u}, mismatches);
            RunTransition(application, "restore", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            RunTransition(application, "hide", [&] { ShowCommand(application, SW_HIDE); }, {1u, 0u, 0u, 2u, 0u}, mismatches);
            RunTransition(application, "show", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            for (const HRESULT failure : {DXGI_ERROR_INVALID_CALL, DXGI_ERROR_DEVICE_REMOVED})
            {
                auto& host          = application.Host();
                const auto failures = host.DebugGetResizeFailureCount();
                host.DebugSetNextSizeResourceFailureForTest(4u, failure);
                RunTransition(application, "hide with refused shrink", [&] { ShowCommand(application, SW_HIDE); }, {1u, 0u, 0u, 2u, 0u}, mismatches);
                Require(host.DebugGetResizeFailureCount() == failures + 1u && host.DebugGetSwapChainSizeForTest().cx == 0 &&
                            host.DebugGetArmedRecoveryRetryDelayMs() == 0u && other.Host().DebugGetSwapChainSizeForTest().cx == 320,
                        "a failed retirement resize leaves no hidden chain or retry and preserves the visible peer");
                RunTransition(application, "show after refused shrink", [&] { ShowCommand(application, SW_SHOWNOACTIVATE); }, {0u, 0u, 0u, 0u, 1u}, mismatches);
            }
            Require(mismatches == 0, "an unseen window beside a shown one releases its chain and flushes once, and trims nothing");
        });
    }
}

// What a show after a hide costs, with the release and without it (SetUnseenVideoMemoryReleaseForTest(false): the hidden window
// keeps its chain, as before W9.2). With it the show creates a chain and presents a whole frame; without it the show costs no
// chain. Wall times are on a shared machine and not judged. Report; the asserted facts are the counts.
void TestVideoMemoryShowAfterHideCost()
{
    if (! Desktop())
        return;
    const bool hardware = HardwareAvailable();
    for (const bool warp : {true, false})
    {
        if (! warp && ! hardware)
        {
            SkipDxUiTest("the hardware show case needs a hardware Direct3D adapter");
            continue;
        }
        for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
            for (const bool release : {false, true})
                OnCleanThread([&]
                {
                    DxUi::SetUnseenVideoMemoryReleaseForTest(release);
                    const auto restoreSetting = wil::scope_exit([] { DxUi::SetUnseenVideoMemoryReleaseForTest(true); });
                    Application application(mode, warp);
                    const PresentedWindowImage expected = application.ExpectedImage();
                    constexpr int kRounds               = 5;
                    RestoreCost total;
                    uint32_t staleFirstReads = 0u;
                    for (int round = 0; round < kRounds; ++round)
                    {
                        application.Hide();
                        const RestoreCost cost = application.Restore();
                        total.wallMs += cost.wallMs;
                        total.allocations += cost.allocations;
                        total.swapChains += cost.swapChains;
                        total.deviceObjects += cost.deviceObjects;
                        total.renders += cost.renders;
                        total.presents += cost.presents;
                        total.allocationsCounted = cost.allocationsCounted;
                        const PresentedRead read = ReadUntilEqual(application, expected);
                        Require(read.status == PresentedCaptureStatus::Captured && read.differing == 0u,
                                "the show after a hide presents the image the window had");
                        staleFirstReads += read.firstReadDiffering != 0u ? 1u : 0u;
                    }
                    std::cout << std::format("  [SHOW] {} {} {}: per show {:.2f} ms (shared machine, not judged), {} C++ allocations{}, {:.1f} swap chains, "
                                             "{:.1f} device objects, {:.1f} renders, {:.1f} presents; first read stale in {} of {}\n",
                                             warp ? "warp" : "hardware",
                                             ModeName(mode),
                                             release ? "with W9.2" : "without W9.2 (baseline)",
                                             total.wallMs / kRounds,
                                             total.allocations / kRounds,
                                             total.allocationsCounted ? "" : " (not counted in this build)",
                                             static_cast<double>(total.swapChains) / kRounds,
                                             static_cast<double>(total.deviceObjects) / kRounds,
                                             static_cast<double>(total.renders) / kRounds,
                                             static_cast<double>(total.presents) / kRounds,
                                             staleFirstReads,
                                             kRounds);
                    Require(release ? total.swapChains == static_cast<uint64_t>(kRounds) : total.swapChains == 0u,
                            "a show after a hide creates one chain with the release and none without it");
                    if (release)
                        Require(total.renders >= static_cast<uint64_t>(kRounds) && total.presents >= static_cast<uint64_t>(kRounds),
                                "the show presents a whole frame");
                });
    }
}

// A composition chain whose first frame is presented but whose content commit fails (injected: the seam makes no real
// SetContent or Commit, so the window shows nothing of the chain): the failure arms the recovery retry (one frame, then
// doubling), the retry commits again, and the window shows its frame once a commit has succeeded, without anything else
// invalidating it. The retry does not reset its backoff on a good present while the commit is pending.
void TestVideoMemoryCompositionCommitFailureRetries()
{
    if (! Desktop())
        return;
    OnCleanThread([&]
    {
        Application application(Mode::CompositionSwapChain, true, SIZE{640, 480});
        const PresentedWindowImage expected = application.ExpectedImage();
        DxUi::WindowHost& host              = application.Host();
        host.DebugSetRecoveryRetryClockForTest(0u);
        const auto clock = wil::scope_exit([&] { host.DebugSetRecoveryRetryClockForTest(std::nullopt); });
        application.Minimize();
        ShowWindow(application.Hwnd(), SW_SHOWNOACTIVATE);
        DxUi::SetNextCompositionContentResultForTest(E_FAIL);
        DxUi::Detail::SetNextPresentResultForTest(DXGI_STATUS_OCCLUDED);
        Require(host.RenderInitialFrameForShow(), "render the restored attachment with the initial present unable to complete");
        Require(host.DebugGetLastPresentResult() == DXGI_STATUS_OCCLUDED && ! host.DebugIsFrameReadyForShowForTest(),
                "an occluded present does not publish or satisfy the restored frame");
        Require(host.DebugGetArmedRecoveryRetryDelayMs() == 16u, "the initial present arms one retry");
        host.DebugAdvanceRecoveryRetryClockForTest(16u);
        Require(host.DebugGetArmedRecoveryRetryDelayMs() == 0u, "the timer requests a paint without attempting to commit an unpresented chain");
        application.Pump();
        Require(host.DebugGetSwapChainSizeForTest().cx == 640, "the restore presents into a new chain");
        Require(host.DebugGetLastPresentResult() == S_OK && host.DebugGetArmedRecoveryRetryDelayMs() == 32u,
                "the first successful present attempts the first content commit, whose failure keeps the backoff");
        const PresentedRead whileFailing = ReadUntilEqual(application, expected);
        std::cout << std::format(
            "  [COMMIT] while the commit has failed: reads {}, {} pixels differ from the frame\n", whileFailing.reads, whileFailing.differing);
        Require(whileFailing.status == PresentedCaptureStatus::Captured && whileFailing.differing != 0u,
                "the window does not show the frame while its content commit has failed");
        DxUi::SetNextCompositionContentResultForTest(E_FAIL);
        host.DebugAdvanceRecoveryRetryClockForTest(32u);
        Require(host.DebugGetArmedRecoveryRetryDelayMs() == 64u, "the retry commits again, fails again and waits twice as long");
        host.DebugAdvanceRecoveryRetryClockForTest(64u);
        Require(host.DebugGetArmedRecoveryRetryDelayMs() == 0u, "the third commit succeeds and nothing stays armed");
        application.Pump();
        Require(host.DebugGetArmedRecoveryRetryDelayMs() == 0u, "the frame the retry asked for arms nothing");
        RequireWholeFrameShown(application, expected, "the window shows its frame once the commit has succeeded");
    });
}

// The message orders and the idle state of a window that is minimized or hidden. They guard what a later change to the window
// host can break: the frame presented after any order of minimize, hide, show and restore, and nothing waking while unseen.
namespace
{
void PumpFor(const AttachedHostWindow& window, uint64_t durationMs)
{
    const ULONGLONG until = GetTickCount64() + durationMs;
    while (GetTickCount64() < until)
    {
        static_cast<void>(MsgWaitForMultipleObjectsEx(0u, nullptr, 10u, QS_ALLINPUT, MWMO_INPUTAVAILABLE));
        window.PumpMessages(50u);
    }
}

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
// Shadow effect passes, gradients and the rim of the canonical transient surface: Direct2D resources a trim releases.
class SurfaceControl final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        const D2D1_RECT_F bounds = GetBounds();
        DxUi::PaintTransientSurface(host, D2D1::RectF(bounds.left + 12.0f, bounds.top + 12.0f, bounds.right - 12.0f, bounds.bottom - 12.0f));
    }
};
// An every-frame animation that is not library motion (never held as unseen motion, W3.4): it asks for every frame and repaints.
class AnimatingControl final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        if (auto* brush = host.GetSolidBrush(D2D1::ColorF(0.1f, 0.6f, 0.3f, 1.0f)))
        {
            const D2D1_RECT_F bounds = GetBounds();
            const float x            = bounds.left + static_cast<float>(ticks % 50u) * 4.0f;
            host.GetDeviceContext()->FillRectangle(D2D1::RectF(x, bounds.top, x + 10.0f, bounds.bottom), brush);
        }
    }
    bool Tick(DxUi::ControlHost& host, uint64_t) override
    {
        ++ticks;
        host.Invalidate();
        host.RequestAnimation(*this);
        return true;
    }
    uint64_t ticks = 0u;
};
#pragma warning(pop)

// A small static scene (or an animating one) on a window of the test's own.
class SceneWindow final
{
public:
    SceneWindow(Mode mode, bool warp, SIZE client = SIZE{480, 320}, bool animate = false) : _window(mode, warp), _mode(mode)
    {
        if (! animate)
        {
            auto theme          = _window.Host().GetTheme();
            theme.reducedMotion = true;
            _window.Host().SetTheme(theme);
        }
        auto root = std::make_unique<DxUi::Panel>();
        root->AddChild<SurfaceControl>()->SetBounds(D2D1::RectF(200.0f, 20.0f, 460.0f, 200.0f));
        _label = root->AddChild<DxUi::Label>(L"Before the minimize");
        _label->SetBounds(D2D1::RectF(16.0f, 16.0f, 190.0f, 40.0f));
        root->AddChild<DxUi::Button>(L"A button")->SetBounds(D2D1::RectF(16.0f, 60.0f, 150.0f, 92.0f));
        auto* progress = root->AddChild<DxUi::ProgressBar>();
        progress->SetBounds(D2D1::RectF(16.0f, 240.0f, 460.0f, 260.0f));
        progress->SetValue(40.0);
        progress->SetIndeterminate(animate);
        AnimatingControl* animating = nullptr;
        if (animate)
        {
            animating = root->AddChild<AnimatingControl>();
            animating->SetBounds(D2D1::RectF(16.0f, 270.0f, 300.0f, 300.0f));
        }
        _window.Host().SetRoot(std::move(root));
        if (animating)
            _window.Host().RequestAnimation(*animating);
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(_window.Hwnd(), client), "the scene window is shown off-screen without activation");
        Pump();
    }
    SceneWindow(const SceneWindow&)            = delete;
    SceneWindow& operator=(const SceneWindow&) = delete;
    SceneWindow(SceneWindow&&)                 = delete;
    SceneWindow& operator=(SceneWindow&&)      = delete;
    ~SceneWindow()                             = default;

    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window.Hwnd();
    }
    [[nodiscard]] AttachedHostWindow& Window() noexcept
    {
        return _window;
    }
    [[nodiscard]] DxUi::Label& LabelControl() noexcept
    {
        return *_label;
    }
    void Pump()
    {
        _window.PumpMessages();
    }
    [[nodiscard]] PresentedWindowImage ExpectedImage()
    {
        DxUi::WindowHostBitmapCapture back;
        Require(Host().DebugCaptureBitmap(back), "a whole frame of the scene is captured");
        Pump();
        return DxUi::TestSupport::ComposeOverBackdrop(back.widthPx, back.heightPx, back.bgraPixels, _mode == Mode::CompositionSwapChain, kBackdrop);
    }

private:
    AttachedHostWindow _window;
    Mode _mode;
    DxUi::Label* _label = nullptr;
};
} // namespace

// Orders and bursts of the window messages. After each sequence the presented image must be the whole frame of the current
// state; HwndSwapChain on the first read (as TestVideoMemoryRestorePresentsAWholeFrame asserts), composition by the second. Both
// modes, on WARP and (when present) on the hardware adapter.
void TestVideoMemoryMessageOrdersPresentWholeFrames()
{
    if (! Desktop())
        return;
    const bool hardware = HardwareAvailable();
    struct Sequence
    {
        const char* name;
        std::function<void(SceneWindow&)> run;
    };
    const std::vector<Sequence> sequences = {
        {"minimize, restore",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"minimize, restore in one burst (no pump between)",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, show (ShowWindow)",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, show in one burst (no pump between)",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, show (SetWindowPos only)",
         [](SceneWindow& p)
    {
        SetWindowPos(p.Hwnd(), nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        p.Pump();
        SetWindowPos(p.Hwnd(), nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        p.Pump();
    }},
        {"hide (ShowWindow), show (SetWindowPos)",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        SetWindowPos(p.Hwnd(), nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        p.Pump();
    }},
        {"minimize, hide, show minimized, restore",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, minimize (shows it minimized), restore",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"minimize, change content, restore",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        p.LabelControl().SetText(L"Changed while minimized");
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, change content, show",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        p.LabelControl().SetText(L"Changed while hidden");
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"deferred damage, redraw suppression, targeted invalidation",
         [](SceneWindow& p)
    {
        // The frame presented after the stalled object is removed is unpaced (no waitable object is left), and an unpaced
        // present queues behind a frame the compositor has not taken yet (Rendering_Win32Host.md, "Frame pacing"). The scene's
        // own first frame is retired first, so that the order's frame is the only one queued, as every paced frame is.
        static_cast<void>(AwaitFrameCreditForTest(p.Host()));
        wil::unique_handle stalled(CreateSemaphoreW(nullptr, 0, 1, nullptr));
        Require(static_cast<bool>(stalled), "create a frame-latency object that withholds the next unit");
        p.Host().DebugSetFramePacerWaitableForTest(stalled.get());
        p.LabelControl().SetText(L"Changed before redraw stopped");
        static_cast<void>(UpdateWindow(p.Hwnd()));
        Require(p.Host().DebugGetFramePacerStateForTest().deferred, "the current damage is waiting for frame credit");

        SendMessageW(p.Hwnd(), WM_SETREDRAW, FALSE, 0);
        const WorkCounterScope suppressed;
        p.LabelControl().SetText(L"Changed while redraw stopped");
        p.Pump();
        Require(suppressed.Delta().frame.renders == 0u && suppressed.Delta().frame.presents == 0u, "suppressed redraw paints and presents nothing");

        SendMessageW(p.Hwnd(), WM_SETREDRAW, TRUE, 0);
        p.Host().DebugSetFramePacerWaitableForTest(nullptr);
        constexpr RECT targeted{0, 0, 1, 1};
        Require(InvalidateRect(p.Hwnd(), &targeted, FALSE) != FALSE, "invalidate one pixel after redraw resumes");
        p.Pump();
    }},
        {"minimize, WM_DISPLAYCHANGE, restore",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        SendMessageW(p.Hwnd(), WM_DISPLAYCHANGE, 32u, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, WM_DISPLAYCHANGE, show",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        SendMessageW(p.Hwnd(), WM_DISPLAYCHANGE, 32u, MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)));
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
        {"hide, RenderInitialFrameForShow while hidden, show",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        p.LabelControl().SetText(L"Primed while hidden");
        Require(p.Host().RenderInitialFrameForShow(), "the hidden host renders its first frame for the show");
        const WorkCounterScope show;
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
        std::cout << std::format(
            "      primed show: {} renders, {} show paints validated\n", show.Delta().frame.renders, show.Delta().frame.showPaintsValidated);
    }},
        {"minimize, restore, then a region frame",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
        p.LabelControl().SetText(L"A region frame after it");
        p.Pump();
    }},
        {"hide, show, then two region frames",
         [](SceneWindow& p)
    {
        ShowWindow(p.Hwnd(), SW_HIDE);
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
        p.LabelControl().SetText(L"Region frame one");
        p.Pump();
        p.LabelControl().SetText(L"Region frame two");
        p.Pump();
    }},
        {"region frame painted, minimize before its present is read, restore",
         [](SceneWindow& p)
    {
        p.LabelControl().SetText(L"Painted then minimized");
        ShowWindow(p.Hwnd(), SW_SHOWMINNOACTIVE); // the invalidation has not painted yet
        p.Pump();
        ShowWindow(p.Hwnd(), SW_SHOWNOACTIVATE);
        p.Pump();
    }},
    };
    int failures = 0;
    for (const bool warp : {true, false})
    {
        if (! warp && ! hardware)
        {
            SkipDxUiTest("the hardware message-order cases need a hardware Direct3D adapter");
            continue;
        }
        for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
            for (const Sequence& sequence : sequences)
                OnCleanThread([&]
                {
                    SceneWindow scene(mode, warp);
                    const WorkCounterScope scope;
                    sequence.run(scene);
                    const WorkCounters work = scope.Delta();
                    RECT client{};
                    GetClientRect(scene.Hwnd(), &client);
                    const SIZE chain                    = scene.Host().DebugGetSwapChainSizeForTest();
                    const PresentedWindowImage expected = scene.ExpectedImage();
                    const PresentedRead read            = ReadUntilEqual(scene, expected);
                    const bool firstOk                  = read.firstReadDiffering == 0u;
                    const bool ok                       = read.status == PresentedCaptureStatus::Captured && read.differing == 0u && chain.cx == client.right &&
                                                          chain.cy == client.bottom && (mode == Mode::CompositionSwapChain || firstOk) && read.reads <= 2u;
                    std::cout << std::format(
                        "  [ORDERS] {} {} {:<62}: {} | reads {} first-diff {} last-diff {} chain {}x{} client {}x{} | released {} trims {} "
                        "clears {} flushes {} chains {} renders {} presents {} partial {}\n",
                        warp ? "warp" : "hw  ",
                        ModeName(mode),
                        sequence.name,
                        ok ? "ok" : "FAIL",
                        read.reads,
                        read.firstReadDiffering,
                        read.differing,
                        chain.cx,
                        chain.cy,
                        client.right,
                        client.bottom,
                        work.memory.swapChainsReleasedUnseen,
                        work.memory.deviceTrims,
                        work.memory.direct2dClears,
                        work.memory.immediateContextFlushes,
                        work.frame.swapChains,
                        work.frame.renders,
                        work.frame.presents,
                        work.frame.presentsPartial);
                    if (! ok)
                        ++failures;
                });
    }
    Require(failures == 0, "every message order presents the whole frame of the current state");
}

// An animating window (an indeterminate progress bar, motion on) minimized or hidden is idle: no wake, no render, no present, no
// subscription; and it animates again after the restore or show.
void TestVideoMemoryIdleWhileUnseen()
{
    if (! Desktop())
        return;
    struct Way
    {
        const char* name;
        std::function<void(HWND)> unseen;
        std::function<void(HWND)> seen;
    };
    const std::vector<Way> ways = {
        {"minimize", [](HWND h) { ShowWindow(h, SW_SHOWMINNOACTIVE); }, [](HWND h) { ShowWindow(h, SW_SHOWNOACTIVATE); }},
        {"ShowWindow hide", [](HWND h) { ShowWindow(h, SW_HIDE); }, [](HWND h) { ShowWindow(h, SW_SHOWNOACTIVATE); }},
        {"SetWindowPos hide",
         [](HWND h) { SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); },
         [](HWND h) { SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }},
    };
    int failures = 0;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
        for (const Way& way : ways)
            OnCleanThread([&]
            {
                SceneWindow scene(mode, true, SIZE{480, 320}, true);
                PumpFor(scene.Window(), 300u);
                {
                    const WorkCounterScope animating;
                    PumpFor(scene.Window(), 300u);
                    std::cout << std::format("  [IDLE] {} {}: shown 300 ms: {} renders, {} paced frames, {} periodic wakes\n",
                                             ModeName(mode),
                                             way.name,
                                             animating.Delta().frame.renders,
                                             animating.Delta().frame.pacedFrames,
                                             animating.Delta().wakes.animationTimer);
                    Require(animating.Delta().frame.renders >= 3u, "the scene animates while shown");
                }
                const WorkCounterScope unseen;
                way.unseen(scene.Hwnd());
                const WorkCounters transition = unseen.Delta();
                PumpFor(scene.Window(), 700u);
                const WorkCounters idle = unseen.Delta();
                const auto pacer        = scene.Host().DebugGetFramePacerStateForTest();
                const bool subscribed   = scene.Host().DebugHasActiveAnimationSubscription();
                // One WM_PAINT for the invalidation pending at the minimize is tolerated (it renders nothing); a second is a wake.
                const uint64_t wakes = idle.wakes.animationTimer + idle.wakes.deadlineTimer + idle.wakes.pacerTimer + (idle.wakes.paintMessage > 1u ? 1u : 0u);
                const bool idleOk    = idle.frame.renders == 0u && idle.frame.presents == 0u && wakes == 0u && idle.wakes.pacedFrame <= 1u && ! subscribed &&
                                       ! pacer.waitArmed && ! pacer.skipTimerArmed && scene.Host().DebugGetArmedRecoveryRetryDelayMs() == 0u;
                const WorkCounterScope seen;
                way.seen(scene.Hwnd());
                PumpFor(scene.Window(), 400u);
                const WorkCounters back = seen.Delta();
                const bool resumed      = back.frame.renders >= 3u && scene.Host().DebugGetSwapChainSizeForTest().cx == 480;
                std::cout << std::format("  [IDLE] {} {:<18}: idle {} (renders {} presents {} animTimer {} deadline {} pacerTimer {} paced {} paint {} "
                                         "subscribed {} waitArmed {} skipTimer {}; transition animTimer {} paced {}) | resumed {} ({} renders)\n",
                                         ModeName(mode),
                                         way.name,
                                         idleOk ? "ok" : "FAIL",
                                         idle.frame.renders,
                                         idle.frame.presents,
                                         idle.wakes.animationTimer,
                                         idle.wakes.deadlineTimer,
                                         idle.wakes.pacerTimer,
                                         idle.wakes.pacedFrame,
                                         idle.wakes.paintMessage,
                                         subscribed,
                                         pacer.waitArmed,
                                         pacer.skipTimerArmed,
                                         transition.wakes.animationTimer,
                                         transition.wakes.pacedFrame,
                                         resumed ? "ok" : "FAIL",
                                         back.frame.renders);
                if (! idleOk || ! resumed)
                    ++failures;
            });
    Require(failures == 0, "an animating host is idle while minimized or hidden and animates again when seen");
}

// A message delivered while the host is inside its frame (here: sent by a control's own Paint) takes nothing away from that frame:
// the release, discard or resize it asks for is carried out when the frame has ended, and the frame presents nothing that no
// longer exists (Rendering_Win32Host.md, "Video memory").
namespace
{
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
// Runs its action once, from inside its Paint, after it has drawn: a message sent while the frame is in flight.
class ActionInPaintControl final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost& host) const override
    {
        if (auto* brush = host.GetSolidBrush(D2D1::ColorF(0.8f, 0.2f, 0.2f, 1.0f)))
            host.GetDeviceContext()->FillRectangle(GetBounds(), brush);
        if (armed && action)
        {
            armed = false;
            // The action may destroy this control (a destroy, a detach): nothing of it is used afterwards.
            const std::function<void()> run = action;
            run();
        }
    }
    std::function<void()> action;
    mutable bool armed = false;
};
#pragma warning(pop)

// Adds the control to the scene's root, lets the scene settle, then arms it and asks for a frame. `fired` counts the action's runs.
[[nodiscard]] WorkCounters RunActionInPaint(SceneWindow& scene, std::function<void()> action, uint32_t& fired)
{
    fired         = 0u;
    auto* control = static_cast<DxUi::Panel*>(scene.Host().GetRoot())->AddChild<ActionInPaintControl>();
    control->SetBounds(D2D1::RectF(300.0f, 220.0f, 340.0f, 236.0f));
    control->action = [&fired, inner = std::move(action)]
    {
        ++fired;
        inner();
    };
    scene.Pump();
    control->armed = true;
    const WorkCounterScope scope;
    scene.Host().Invalidate();
    scene.Pump();
    return scope.Delta();
}

// The first read of the shown window equals the whole frame (HwndSwapChain), or the second one does (composition, whose first
// read after a new chain may be a compositor frame late), with a chain of the client's size.
[[nodiscard]] bool ShowsWholeFrame(SceneWindow& scene, const PresentedWindowImage& expected, Mode mode, const std::string& what)
{
    RECT client{};
    GetClientRect(scene.Hwnd(), &client);
    const SIZE chain         = scene.Host().DebugGetSwapChainSizeForTest();
    const PresentedRead read = ReadUntilEqual(scene, expected);
    const bool ok = read.status == PresentedCaptureStatus::Captured && read.differing == 0u && chain.cx == client.right && chain.cy == client.bottom &&
                    (mode == Mode::CompositionSwapChain ? read.reads <= 2u : read.firstReadDiffering == 0u);
    std::cout << std::format("  [IN FLIGHT] {} {}: {} (reads {}, first read {} pixels differ, last {}; chain {}x{}, client {}x{})\n",
                             ModeName(mode),
                             what,
                             ok ? "whole frame" : "FAIL",
                             read.reads,
                             read.firstReadDiffering,
                             read.differing,
                             chain.cx,
                             chain.cy,
                             client.right,
                             client.bottom);
    return ok;
}
} // namespace

// A hide (ShowWindow, SetWindowPos) or a minimize from inside a control's Paint: the frame in flight ends without presenting, the
// chain is released once that frame has ended (the window then holds what a hide holds), and the show presents a whole, right
// frame. Both modes. Before the rule, the release ran inside the frame and the frame presented through the released chain.
void TestVideoMemoryHideFromPaintReleasesAfterTheFrame()
{
    if (! Desktop())
        return;
    struct Way
    {
        const char* name;
        int command;
        bool setWindowPos;
    };
    uint32_t failures = 0u;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
        for (const Way way : {Way{"ShowWindow(SW_HIDE)", SW_HIDE, false},
                              Way{"SetWindowPos(SWP_HIDEWINDOW)", SW_HIDE, true},
                              Way{"ShowWindow(SW_SHOWMINNOACTIVE)", SW_SHOWMINNOACTIVE, false}})
            OnCleanThread([&]
            {
                SceneWindow scene(mode, true);
                const HWND hwnd = scene.Hwnd();
                std::cerr << std::format("  [IN FLIGHT] {} {} from Paint\n", ModeName(mode), way.name) << std::flush;
                uint32_t fired          = 0u;
                const WorkCounters work = RunActionInPaint(scene,
                                                           [&]
                {
                    if (way.setWindowPos)
                        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    else
                        ShowWindow(hwnd, way.command);
                },
                                                           fired);
                const SIZE chain        = scene.Host().DebugGetSwapChainSizeForTest();
                const bool unseen       = IsWindowVisible(hwnd) == FALSE || IsIconic(hwnd) != FALSE;
                const bool afterOk =
                    fired == 1u && unseen && chain.cx == 0 && chain.cy == 0 && work.memory.swapChainsReleasedUnseen == 1u && work.frame.presents == 0u;
                std::cout << std::format("  [IN FLIGHT] {} {}: fired {} unseen {} chain {}x{} | released {} trims {} renders {} presents {}{}\n",
                                         ModeName(mode),
                                         way.name,
                                         fired,
                                         unseen,
                                         chain.cx,
                                         chain.cy,
                                         work.memory.swapChainsReleasedUnseen,
                                         work.memory.deviceTrims,
                                         work.frame.renders,
                                         work.frame.presents,
                                         afterOk ? "" : "  FAIL");
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                scene.Pump();
                const PresentedWindowImage expected = scene.ExpectedImage();
                const bool shownOk                  = ShowsWholeFrame(scene, expected, mode, std::format("show after {} from Paint", way.name));
                if (! afterOk || ! shownOk)
                    ++failures;
            });
    Require(failures == 0u, "a hide or minimize from Paint ends the frame unpresented, releases after it and the show presents a whole frame");
}

// The other entries with the same shape, each from inside a control's Paint: a DPI change, a (simulated) device loss, a nested
// paint (UpdateWindow), the window destroyed, and the presentation mode changed (detach, then attach in HWND mode). Each
// frame ends on what it started with; afterwards the window presents a whole, right frame (or, destroyed, holds nothing and
// leaves the other window of its thread presenting). Both modes, on WARP. Run under ASan Debug for the lifetimes.
void TestVideoMemoryTeardownFromPaintWaitsForTheFrame()
{
    if (! Desktop())
        return;
    uint32_t failures = 0u;
    bool handled      = false;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        OnCleanThread([&]
        {
            SceneWindow scene(mode, true);
            uint32_t fired          = 0u;
            const WorkCounters work = RunActionInPaint(
                scene, [&] { static_cast<void>(scene.Host().HandleMessage(scene.Hwnd(), WM_DPICHANGED, MAKEWPARAM(144, 144), 0, handled)); }, fired);
            std::cout << std::format(
                "  [IN FLIGHT] {} DPI change from Paint: fired {} renders {} presents {}\n", ModeName(mode), fired, work.frame.renders, work.frame.presents);
            scene.Pump();
            const PresentedWindowImage expected = scene.ExpectedImage();
            // The frame in flight drew part of the scene at the old DPI: it presents nothing (the frame after it does).
            if (fired != 1u || work.frame.presents >= work.frame.renders || ! ShowsWholeFrame(scene, expected, mode, "after a DPI change from Paint"))
                ++failures;
            static_cast<void>(scene.Host().HandleMessage(scene.Hwnd(), WM_DPICHANGED, MAKEWPARAM(96, 96), 0, handled));
            scene.Pump();
        });
        OnCleanThread([&]
        {
            SceneWindow scene(mode, true);
            uint32_t fired          = 0u;
            const WorkCounters work = RunActionInPaint(scene, [&] { scene.Host().DebugSimulateDeviceLoss(); }, fired);
            std::cout << std::format(
                "  [IN FLIGHT] {} device loss from Paint: fired {} renders {} presents {}\n", ModeName(mode), fired, work.frame.renders, work.frame.presents);
            for (int turn = 0; turn < 20 && scene.Host().DebugGetSwapChainSizeForTest().cx == 0; ++turn)
            {
                static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 20u, QS_ALLINPUT));
                scene.Pump();
            }
            const PresentedWindowImage expected = scene.ExpectedImage();
            if (fired != 1u || ! ShowsWholeFrame(scene, expected, mode, "after a device loss from Paint"))
                ++failures;
        });
        OnCleanThread([&]
        {
            SceneWindow scene(mode, true);
            uint32_t fired          = 0u;
            const WorkCounters work = RunActionInPaint(scene,
                                                       [&]
            {
                InvalidateRect(scene.Hwnd(), nullptr, FALSE);
                UpdateWindow(scene.Hwnd());
            },
                                                       fired);
            std::cout << std::format(
                "  [IN FLIGHT] {} nested paint from Paint: fired {} renders {} presents {}\n", ModeName(mode), fired, work.frame.renders, work.frame.presents);
            scene.Pump();
            const PresentedWindowImage expected = scene.ExpectedImage();
            if (fired != 1u || ! ShowsWholeFrame(scene, expected, mode, "after a nested paint from Paint"))
                ++failures;
        });
        OnCleanThread([&]
        {
            SceneWindow other(mode, true);
            {
                SceneWindow scene(mode, true);
                const HWND hwnd         = scene.Hwnd();
                uint32_t fired          = 0u;
                const WorkCounters work = RunActionInPaint(scene, [hwnd] { DestroyWindow(hwnd); }, fired);
                const bool gone         = IsWindow(hwnd) == FALSE && scene.Host().DebugGetSwapChainSizeForTest().cx == 0;
                std::cout << std::format("  [IN FLIGHT] {} window destroyed from Paint: fired {} gone {} renders {} presents {}\n",
                                         ModeName(mode),
                                         fired,
                                         gone,
                                         work.frame.renders,
                                         work.frame.presents);
                if (fired != 1u || ! gone)
                    ++failures;
            }
            other.Host().Invalidate();
            other.Pump();
            const PresentedWindowImage expected = other.ExpectedImage();
            if (! ShowsWholeFrame(other, expected, mode, "the other window after one was destroyed from Paint"))
                ++failures;
        });
        // From composition to HWND only: a window that has presented through an HWND chain shows nothing of a composition chain
        // attached after it, from Paint or outside any frame alike (not a frame-in-flight matter; measured, not changed here).
        if (mode == Mode::CompositionSwapChain)
            OnCleanThread([&]
            {
                const Mode otherMode = Mode::HwndSwapChain;
                SceneWindow scene(mode, true);
                DxUi::WindowHost& host  = scene.Host();
                const HWND hwnd         = scene.Hwnd();
                bool attached           = false;
                uint32_t fired          = 0u;
                const WorkCounters work = RunActionInPaint(scene,
                                                           [&]
                {
                    host.Detach();
                    attached  = host.Attach(hwnd, DxUi::WindowHost::AttachOptions{.presentationMode = otherMode, .forceWarp = true});
                    auto root = std::make_unique<DxUi::Panel>();
                    root->AddChild<DxUi::Label>(L"Attached again")->SetBounds(D2D1::RectF(16.0f, 16.0f, 190.0f, 40.0f));
                    host.SetRoot(std::move(root));
                },
                                                           fired);
                std::cout << std::format("  [IN FLIGHT] {} presentation mode changed from Paint: fired {} attached {} renders {} presents {}\n",
                                         ModeName(mode),
                                         fired,
                                         attached,
                                         work.frame.renders,
                                         work.frame.presents);
                scene.Pump();
                DxUi::WindowHostBitmapCapture back;
                Require(host.DebugCaptureBitmap(back), "a whole frame of the attached-again host is captured");
                scene.Pump();
                const PresentedWindowImage expected =
                    DxUi::TestSupport::ComposeOverBackdrop(back.widthPx, back.heightPx, back.bgraPixels, otherMode == Mode::CompositionSwapChain, kBackdrop);
                if (fired != 1u || ! attached || ! ShowsWholeFrame(scene, expected, otherMode, "after the presentation mode changed from Paint"))
                    ++failures;
            });
    }
    Require(failures == 0u, "a DPI change, a device loss, a nested paint, a destroy and a mode change from Paint wait for the frame to end");
}

// The trim a hide skips beside a shown window is owed, and given once when the last window holding a chain closes; a show of the
// owed window, or a trim made meanwhile, settles it, and a window destroyed while hidden takes its debt with it. WARP, counters
// only, both modes; under ASan Debug this is also the window destroyed while unseen.
void TestVideoMemoryOwedTrimGivenWhenTheLastChainCloses()
{
    if (! Desktop())
        return;
    int mismatches = 0;
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        struct Case
        {
            const char* name;
            // Runs between the hide of the large window (beside the shown small one) and the close of the small one; returns the
            // trims it expects itself to make.
            std::function<uint64_t(std::unique_ptr<Application>& unseen, Application& shown)> between;
            uint64_t trimsAtClose;
        };
        const std::vector<Case> cases = {
            {"nothing between", [](std::unique_ptr<Application>&, Application&) -> uint64_t { return 0u; }, 1u},
            {"the hidden window shown again",
             [](std::unique_ptr<Application>& unseen, Application&) -> uint64_t
        {
            unseen->Show();
            return 0u;
        },
             0u},
            {"the shown window minimized (its release trims)",
             [](std::unique_ptr<Application>&, Application& shown) -> uint64_t
        {
            shown.Minimize();
            return 1u;
        },
             0u},
            {"the hidden window destroyed while hidden",
             [](std::unique_ptr<Application>& unseen, Application&) -> uint64_t
        {
            unseen.reset();
            return 0u;
        },
             0u},
        };
        for (const Case& testCase : cases)
            OnCleanThread([&]
            {
                auto shown  = std::make_unique<Application>(Mode::HwndSwapChain, true, SIZE{320, 200});
                auto unseen = std::make_unique<Application>(mode, true, SIZE{640, 480});
                const WorkCounterScope hide;
                ShowWindow(unseen->Hwnd(), SW_HIDE);
                unseen->Pump();
                const uint64_t hideTrims = hide.Delta().memory.deviceTrims;
                const WorkCounterScope between;
                const uint64_t expectedBetween = testCase.between(unseen, *shown);
                const uint64_t betweenTrims    = between.Delta().memory.deviceTrims;
                const WorkCounterScope close;
                shown.reset();
                if (unseen)
                    unseen->Pump();
                const uint64_t closeTrims = close.Delta().memory.deviceTrims;
                const bool ok             = hideTrims == 0u && betweenTrims == expectedBetween && closeTrims == testCase.trimsAtClose;
                std::cout << std::format("  [OWED] {} {}: trims at the hide {}, between {}, at the close {}{}\n",
                                         ModeName(mode),
                                         testCase.name,
                                         hideTrims,
                                         betweenTrims,
                                         closeTrims,
                                         ok ? "" : std::format("  (expected 0, {}, {})", expectedBetween, testCase.trimsAtClose));
                if (! ok)
                    ++mismatches;
                if (unseen)
                    unseen->Show();
            });
    }
    Require(mismatches == 0, "a skipped trim is given once when the last chain closes, and settled by a show or another trim");
}

// The restated hardware gate compares the unseen window with what closing it leaves on the same device, after the same
// presentations. Report the first-present floor too, so growth retained by the device stays visible across lifecycles.
void TestVideoMemoryUnseenWindowHoldsTheFloorOnHardware()
{
    if (! Desktop())
        return;
    // The pixel verifier allocates a staging texture on every whole restore. Leave those readbacks out of
    // this residency measurement. The restore tests separately check the exact image that presents.
    const bool verification        = DxUi::Detail::GetPaintRegionVerificationForTest();
    const auto restoreVerification = wil::scope_exit([verification]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(verification); });
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    if (! HardwareAvailable())
    {
        SkipDxUiTest("video memory is read on a hardware adapter");
        return;
    }
    constexpr uint64_t kAboveFloor = 256u * 1024u;
    constexpr int kCycles          = 3;
    uint32_t failures              = 0u;
    const auto closeAndMeasure     = [](std::unique_ptr<Application>& application)
    {
        application.reset();
        DxUi::TrimNativeDeviceStack();
        SettleFrames({});
        return Video().localUsageBytes;
    };
    for (const Mode mode : {Mode::HwndSwapChain, Mode::CompositionSwapChain})
    {
        const uint64_t firstFloor = ClosedWindowLeaves(mode);
        std::cout << std::format("  [FLOOR] {} first-present floor {} B\n", ModeName(mode), firstFloor);
        for (const int unseen : {SW_SHOWMINNOACTIVE, SW_HIDE})
            for (int cycles = 1; cycles <= kCycles; ++cycles)
                OnCleanThreadWithRetainedNativeStack([&]
                {
                    auto application = std::make_unique<Application>(mode, false);
                    SettleFrames({application.get()});
                    for (int cycle = 1; cycle <= cycles; ++cycle)
                    {
                        if (cycle != 1)
                        {
                            application->Show();
                            SettleFrames({application.get()});
                        }
                        const WorkCounterScope scope;
                        ShowWindow(application->Hwnd(), unseen);
                        application->Pump();
                        const WorkCounters work = scope.Delta();
                        Require(work.memory.swapChainsReleasedUnseen == 1u && work.memory.deviceTrims == 1u &&
                                    application->Host().DebugGetSwapChainSizeForTest().cx == 0,
                                "each unseen transition releases its chain and trims the stack once");
                        SettleFrames({application.get()});
                    }
                    const uint64_t held  = Video().localUsageBytes;
                    const uint64_t floor = closeAndMeasure(application);
                    const int64_t above  = static_cast<int64_t>(held) - static_cast<int64_t>(floor);
                    const bool ok        = above <= static_cast<int64_t>(kAboveFloor);
                    failures += ok ? 0u : 1u;
                    std::cout << std::format("  [FLOOR] {} {} after {} cycle(s): held {} B, same-device closed floor {} B, "
                                             "window retains {} B, device floor changes by {} B from its first present{}\n",
                                             ModeName(mode),
                                             unseen == SW_HIDE ? "hidden" : "minimized",
                                             cycles,
                                             held,
                                             floor,
                                             above,
                                             static_cast<int64_t>(floor) - static_cast<int64_t>(firstFloor),
                                             ok ? "" : "  OVER 256 KiB");
                });
        OnCleanThreadWithRetainedNativeStack([&]
        {
            auto big              = std::make_unique<Application>(mode, false);
            uint64_t hiddenBeside = 0u;
            uint64_t trims        = 0u;
            {
                auto other = std::make_unique<Application>(Mode::HwndSwapChain, false, SIZE{320, 200});
                SettleFrames({big.get(), other.get()});
                big->Hide();
                Require(big->Host().DebugGetSwapChainSizeForTest().cx == 0, "hiding beside a shown window releases the hidden window's chain");
                SettleFrames({big.get(), other.get()});
                hiddenBeside = Video().localUsageBytes;
                const WorkCounterScope scope;
                other.reset(); // the shown window closes; the hidden one stays
                big->Pump();
                trims = scope.Delta().memory.deviceTrims;
            }
            SettleFrames({big.get()});
            const uint64_t held  = Video().localUsageBytes;
            const uint64_t floor = closeAndMeasure(big);
            const int64_t above  = static_cast<int64_t>(held) - static_cast<int64_t>(floor);
            const bool ok        = above <= static_cast<int64_t>(kAboveFloor) && trims == 1u;
            failures += ok ? 0u : 1u;
            std::cout << std::format("  [FLOOR] {} hidden beside a shown window: {} B; after that window closed: holds {} B, same-device closed floor {} B, "
                                     "window retains {} B, device floor changes by {} B from its first present, trims {}{}\n",
                                     ModeName(mode),
                                     hiddenBeside,
                                     held,
                                     floor,
                                     above,
                                     static_cast<int64_t>(floor) - static_cast<int64_t>(firstFloor),
                                     trims,
                                     ok ? "" : "  FAIL");
        });
    }
    Require(failures == 0u, "a minimized or hidden window holds at most 256 KiB above its device's floor, also after the last shown window closes");
}

// W10.1 (Rendering_Win32Host.md, "Video memory"): a motion that shows a picture made for it (a TabControl page change, a PageHost
// transition, a StackPanel's layout glide, a Tree collapse) when its native window is hidden, minimized or has its presentation
// turned off lands through its control's own landing, so the window holds no picture while unseen; nothing ticks or wakes while
// it is unseen, and the first frame after the show is the frame of the motion at rest.
namespace
{
enum class PictureHolder : uint8_t
{
    TabControl,
    PageHost,
    PanelGlide,
    Tree,
};

[[nodiscard]] const char* HolderName(PictureHolder holder) noexcept
{
    switch (holder)
    {
        case PictureHolder::TabControl: return "TabControl page change";
        case PictureHolder::PageHost: return "PageHost transition";
        case PictureHolder::PanelGlide: return "StackPanel glide";
        case PictureHolder::Tree: return "Tree collapse";
    }
    return "?";
}

// One folder of six rows, then two rows; the delegate applies a toggle and publishes it.
class CollapsingTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return expanded ? 9u : 3u;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& outItem) const override
    {
        outItem            = DxUi::TreeItemData{};
        const size_t shown = expanded ? 6u : 0u;
        if (visibleIndex == 0u)
        {
            outItem.id          = 1u;
            outItem.text        = L"Folder";
            outItem.hasChildren = true;
            outItem.expanded    = expanded;
        }
        else if (visibleIndex <= shown)
        {
            outItem.id       = 100u + visibleIndex;
            outItem.parentId = 1u;
            outItem.depth    = 1u;
            outItem.text     = std::format(L"Row {}", visibleIndex);
        }
        else
        {
            outItem.id   = 200u + visibleIndex - shown;
            outItem.text = std::format(L"After {}", visibleIndex - shown);
        }
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool value) override
    {
        if (itemId != 1u)
            return;
        expanded = value;
        if (tree)
            tree->NotifyDataChanged();
    }
    bool expanded    = true;
    DxUi::Tree* tree = nullptr;
};

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // never copied
// A page that runs the application's action when its PageHost lets it go (the transition's landing detaches it).
class LeavingPage final : public DxUi::Panel
{
public:
    std::function<void()> onDetach;
    bool detached = false;

protected:
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        DxUi::Panel::PropagateHost(host);
        if (host)
            return;
        detached = true;
        if (auto action = std::exchange(onDetach, nullptr))
            action();
    }
};
#pragma warning(pop)

[[nodiscard]] std::unique_ptr<DxUi::Panel> MakeTransitionPage(const wchar_t* text)
{
    auto page                = std::make_unique<DxUi::Panel>();
    DxUi::Button* const hero = page->AddChild<DxUi::Button>(text);
    hero->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    hero->SetConnectedAnimationKey(L"hero"); // flies in a change that names it
    page->AddChild<DxUi::Label>(text)->SetBounds(D2D1::RectF(20.0f, 70.0f, 300.0f, 94.0f));
    return page;
}

// One picture holder on a WARP window of the test's own, motion on, shown off-screen without activation.
class PictureScene final
{
public:
    explicit PictureScene(PictureHolder holder, bool shown = true) : _window(Mode::HwndSwapChain, true), _holder(holder)
    {
        auto theme          = _window.Host().GetTheme();
        theme.reducedMotion = false;
        _window.Host().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        switch (holder)
        {
            case PictureHolder::TabControl:
                _tabs = root->AddChild<DxUi::TabControl>();
                for (int index = 0; index < 3; ++index)
                {
                    auto* const page = _tabs->AddTab<DxUi::Panel>(std::format(L"Tab {}", index));
                    page->AddChild<DxUi::Button>(std::format(L"Page {}", index))->SetBounds(D2D1::RectF(20.0f, 50.0f, 160.0f, 80.0f));
                }
                _tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 240.0f));
                break;
            case PictureHolder::PageHost:
                _pageHost = root->AddChild<DxUi::PageHost>();
                _pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 240.0f));
                _pageHost->SetPage(MakeTransitionPage(L"First page"));
                break;
            case PictureHolder::PanelGlide:
                _stack = root->AddChild<DxUi::StackPanel>();
                _stack->SetBounds(D2D1::RectF(10.0f, 10.0f, 300.0f, 200.0f));
                _stack->SetGap(6);
                _stack->SetLayoutTransitionEnabled(true);
                for (int index = 0; index < 4; ++index)
                    _stack->SetChildExtent(_stack->AddChild<DxUi::Button>(std::format(L"Item {}", index + 1)), 22);
                _stack->ApplyLayout();
                break;
            case PictureHolder::Tree:
                _tree = root->AddChild<DxUi::Tree>();
                _tree->SetModel(&_model);
                _tree->SetDelegate(&_model);
                _model.tree = _tree;
                _tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 300.0f));
                break;
        }
        _window.Host().SetRoot(std::move(root));
        if (! shown)
            return;
        Show();
        if (_stack)
        {
            // The glide pictures a removed child only once its panel was laid out and painted with the glide on, in its host.
            _stack->ApplyLayout();
            _window.Host().Invalidate();
            _window.PumpMessages();
        }
    }
    PictureScene(const PictureScene&)            = delete;
    PictureScene& operator=(const PictureScene&) = delete;
    PictureScene(PictureScene&&)                 = delete;
    PictureScene& operator=(PictureScene&&)      = delete;
    ~PictureScene()
    {
        DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt);
    }

    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window.Hwnd();
    }
    [[nodiscard]] AttachedHostWindow& Window() noexcept
    {
        return _window;
    }
    void Show()
    {
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(_window.Hwnd(), SIZE{480, 320}), "the picture scene is shown off-screen without activation");
        _window.PumpMessages();
    }
    // Makes the scene's window a child of a plain top-level window, shown off-screen without activation, and returns that one.
    HWND PutBelowParent()
    {
        _parent.reset(CreateWindowExW(
            WS_EX_NOACTIVATE, L"STATIC", L"", WS_OVERLAPPEDWINDOW, -32000, -32000, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
        Require(_parent != nullptr, "the scene's plain top-level window");
        SetWindowLongPtrW(Hwnd(), GWL_STYLE, WS_CHILD | WS_VISIBLE);
        SetParent(Hwnd(), _parent.get());
        SetWindowPos(Hwnd(), nullptr, 0, 0, 480, 320, SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        ShowWindow(_parent.get(), SW_SHOWNOACTIVATE);
        Host().Invalidate();
        _window.PumpMessages();
        Settle();
        return _parent.get();
    }
    [[nodiscard]] HWND Parent() const noexcept
    {
        return _parent.get();
    }
    // Starts the motion; its picture is made at once (the change, or the frame painted next, for the PageHost). The PageHost's
    // transition and the glide are held at half way by their diagnostics seams, so no frame before the hide lands them.
    void Start()
    {
        switch (_holder)
        {
            case PictureHolder::TabControl: _tabs->SetSelectedIndex(1u); break;
            case PictureHolder::PageHost:
                _pageHost->SetPage(MakeTransitionPage(L"Second page"));
                _pageHost->DebugFreezeTransitionProgress(0.5f);
                for (int frame = 0; frame < 20 && Bytes() == 0u; ++frame)
                    PumpFor(_window, 20u);
                break;
            case PictureHolder::PanelGlide:
                DxUi::Detail::SetLayoutGlideFrozenForTest(0.5f);
                _stack->TakeChild(0u).reset();
                static_cast<void>(_stack->CompactChildren());
                _stack->ApplyLayout();
                break;
            case PictureHolder::Tree: static_cast<void>(_tree->RequestExpandedState(0u, false)); break;
        }
    }
    // The change Start makes, with no seam: the TabControl's next page or the PageHost's.
    void ChangePage()
    {
        if (_tabs)
            _tabs->SetSelectedIndex(1u);
        else
            _pageHost->SetPage(MakeTransitionPage(L"Second page"));
    }
    [[nodiscard]] DxUi::PageHost* Pages() const noexcept
    {
        return _pageHost;
    }
    [[nodiscard]] uint64_t Bytes() const noexcept
    {
        switch (_holder)
        {
            case PictureHolder::TabControl: return DxUi::PageTransitionAccess::TabPagePictureBytes(*_tabs);
            case PictureHolder::PageHost: return DxUi::PageTransitionAccess::SnapshotBytes(*_pageHost);
            case PictureHolder::PanelGlide: return DxUi::PaintExtentAccess::LayoutGlidePictureBytes(*_stack);
            case PictureHolder::Tree: return DxUi::TreeTransitionAccess::GhostBytes(*_tree);
        }
        return 0u;
    }
    // Lets every motion of the scene land with no seam holding it, and waits until the host asks for no frame.
    void Settle()
    {
        if (_pageHost)
            _pageHost->DebugUnfreezeTransitionProgress();
        DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt);
        if (_stack)
            _stack->ApplyLayout();
        for (int step = 0; step < 400 && (Host().DebugHasActiveAnimationSubscription() || Bytes() != 0u || (_pageHost && _pageHost->HasActiveTransition()));
             ++step)
            PumpFor(_window, 25u);
        PumpFor(_window, 50u);
    }
    [[nodiscard]] std::vector<uint8_t> WholeFrame()
    {
        DxUi::WindowHostBitmapCapture back;
        Require(Host().DebugCaptureBitmap(back), "a whole frame of the picture scene is captured");
        _window.PumpMessages();
        return std::move(back.bgraPixels);
    }

private:
    wil::unique_hwnd _parent; // outlives the scene's window, its child
    AttachedHostWindow _window;
    PictureHolder _holder;
    CollapsingTreeModel _model;
    DxUi::TabControl* _tabs   = nullptr;
    DxUi::PageHost* _pageHost = nullptr;
    DxUi::StackPanel* _stack  = nullptr;
    DxUi::Tree* _tree         = nullptr;
};

struct UnseenWay
{
    const char* name;
    std::function<void(PictureScene&)> unseen;
    std::function<void(PictureScene&)> seen;
};

[[nodiscard]] std::vector<UnseenWay> UnseenWays()
{
    return {
        {"hide", [](PictureScene& scene) { ShowWindow(scene.Hwnd(), SW_HIDE); }, [](PictureScene& scene) { ShowWindow(scene.Hwnd(), SW_SHOWNOACTIVATE); }},
        {"minimize",
         [](PictureScene& scene) { ShowWindow(scene.Hwnd(), SW_SHOWMINNOACTIVE); },
         [](PictureScene& scene) { ShowWindow(scene.Hwnd(), SW_SHOWNOACTIVATE); }},
        {"presentation off",
         [](PictureScene& scene) { Require(scene.Host().SetNativePresentationVisible(false) == S_OK, "the presentation is turned off"); },
         [](PictureScene& scene) { Require(scene.Host().SetNativePresentationVisible(true) == S_OK, "the presentation is turned on"); }},
    };
}
} // namespace

void TestVideoMemoryUnseenWindowLandsTransitionPictures()
{
    if (! Desktop())
        return;
    int failures = 0;
    for (const UnseenWay& way : UnseenWays())
        for (const PictureHolder holder : {PictureHolder::TabControl, PictureHolder::PageHost, PictureHolder::PanelGlide, PictureHolder::Tree})
            OnCleanThread([&]
            {
                PictureScene scene(holder);
                scene.Start();
                const uint64_t before = scene.Bytes();
                // Unseen: the release a hide posts, and 600 ms more (a slower machine only waits longer: nothing may come).
                const WorkCounterScope unseen;
                way.unseen(scene);
                scene.Window().PumpMessages();
                const uint64_t after = scene.Bytes();
                PumpFor(scene.Window(), 600u);
                const WorkCounters idle  = unseen.Delta();
                const uint64_t afterIdle = scene.Bytes();
                // One WM_PAINT is tolerated (it renders nothing), and one paced frame already posted at the hide, as
                // TestVideoMemoryIdleWhileUnseen tolerates them.
                const uint64_t wakes = idle.wakes.animationTimer + idle.wakes.deadlineTimer + idle.wakes.pacerTimer + (idle.wakes.paintMessage > 1u ? 1u : 0u);
                const bool quiet     = idle.frame.renders == 0u && idle.frame.presents == 0u && idle.frame.tickCalls == 0u && wakes == 0u &&
                                       idle.wakes.pacedFrame <= 1u && ! scene.Host().DebugHasActiveAnimationSubscription();
                // Shown again: the first frame is the frame of the scene at rest.
                way.seen(scene);
                scene.Window().PumpMessages();
                const std::vector<uint8_t> shown = scene.WholeFrame();
                scene.Settle();
                const std::vector<uint8_t> rest = scene.WholeFrame();
                const bool sameFrame            = ! shown.empty() && shown == rest;
                const bool ok                   = before > 0u && after == 0u && afterIdle == 0u && quiet && sameFrame;
                std::cout << std::format("  [PICTURE] {:<16} {:<22}: held {} B before, {} B after the release, {} B after 600 ms unseen; unseen renders {} "
                                         "presents {} ticks {} animTimer {} deadline {} pacerTimer {} paced {} paint {}; first frame shown {} the frame "
                                         "at rest{}\n",
                                         way.name,
                                         HolderName(holder),
                                         before,
                                         after,
                                         afterIdle,
                                         idle.frame.renders,
                                         idle.frame.presents,
                                         idle.frame.tickCalls,
                                         idle.wakes.animationTimer,
                                         idle.wakes.deadlineTimer,
                                         idle.wakes.pacerTimer,
                                         idle.wakes.pacedFrame,
                                         idle.wakes.paintMessage,
                                         sameFrame ? "is" : "is NOT",
                                         ok ? "" : "  FAIL");
                failures += ok ? 0 : 1;
            });
    Require(failures == 0, "a window hidden, minimized or with its presentation off lands its motions' pictures and holds none while unseen");
}

// A page change made while the window shows nothing (hidden, minimized, its presentation or its redraw off, hidden only through an
// ancestor window, or never shown) lands at once: nothing is started, held or asked, the page that left a PageHost is gone when
// SetPage returns, and the first frame shown again is the new page at rest. "hide", "minimize", "presentation off" and "redraw off"
// are guards: they passed before the window was asked itself. "redraw off, shown" is a window made visible inside its redraw block.
void TestVideoMemoryPageChangeWhileUnseenLandsAtOnce()
{
    if (! Desktop())
        return;
    int failures                = 0;
    std::vector<UnseenWay> ways = UnseenWays();
    ways.push_back({"redraw off", [](PictureScene& scene) { SendMessageW(scene.Hwnd(), WM_SETREDRAW, FALSE, 0); }, [](PictureScene& scene) {
        SendMessageW(scene.Hwnd(), WM_SETREDRAW, TRUE, 0);
    }});
    ways.push_back({"redraw off, shown",
                    [](PictureScene& scene)
    {
        SendMessageW(scene.Hwnd(), WM_SETREDRAW, FALSE, 0);
        ShowWindow(scene.Hwnd(), SW_SHOWNOACTIVATE);
        Require(IsWindowVisible(scene.Hwnd()) != FALSE, "a show inside a redraw block makes the window visible");
    },
                    [](PictureScene& scene) { SendMessageW(scene.Hwnd(), WM_SETREDRAW, TRUE, 0); }});
    ways.push_back({"parent hidden", [](PictureScene& scene) { ShowWindow(scene.PutBelowParent(), SW_HIDE); }, [](PictureScene& scene) {
        ShowWindow(scene.Parent(), SW_SHOWNOACTIVATE);
    }});
    ways.push_back({"parent minimized", [](PictureScene& scene) { ShowWindow(scene.PutBelowParent(), SW_SHOWMINNOACTIVE); }, [](PictureScene& scene) {
        ShowWindow(scene.Parent(), SW_SHOWNOACTIVATE);
    }});
    ways.push_back({"never shown", [](PictureScene&) {}, [](PictureScene& scene) { scene.Show(); }});
    for (const UnseenWay& way : ways)
        for (const PictureHolder holder : {PictureHolder::TabControl, PictureHolder::PageHost})
        {
            const bool neverShown = std::string_view(way.name) == "never shown";
            // A TabControl never painted lands its page change for that reason alone, and a window never shown paints nothing.
            if (neverShown && holder == PictureHolder::TabControl)
                continue;
            OnCleanThread([&]
            {
                PictureScene scene(holder, ! neverShown);
                scene.Settle();
                way.unseen(scene);
                scene.Window().PumpMessages();
                DxUi::PageHost* const pages     = scene.Pages();
                const std::weak_ptr<int> leaves = pages ? DxUi::GetControlLifetimeToken(*pages->GetPage()) : std::weak_ptr<int>{};
                scene.ChangePage();
                const bool active    = pages && pages->HasActiveTransition();
                const bool gone      = ! pages || leaves.expired();
                const uint64_t bytes = scene.Bytes();
                // The selected tab's chrome moves on its own: a window that gets no message when its parent goes still wakes for it.
                const bool chromeMoves = ! pages && scene.Parent();
                const bool asks        = ! chromeMoves && scene.Host().DebugHasActiveAnimationSubscription();
                way.seen(scene);
                scene.Window().PumpMessages();
                const bool plays                 = pages && pages->HasActiveTransition();
                const std::vector<uint8_t> shown = scene.WholeFrame();
                scene.Settle();
                const std::vector<uint8_t> rest = scene.WholeFrame();
                // The rows of the page area: a TabControl's strip (32 DIP of the window's 320 pixels, at up to 175%) has its own motion.
                const size_t first   = pages ? 0u : shown.size() / 5u;
                const bool sameFrame = ! shown.empty() && shown.size() == rest.size() &&
                                       std::equal(shown.begin() + static_cast<ptrdiff_t>(first), shown.end(), rest.begin() + static_cast<ptrdiff_t>(first));
                const bool ok        = ! active && gone && bytes == 0u && ! asks && ! plays && sameFrame;
                std::cout << std::format("  [PAGE CHANGE] {:<16} {:<12}: transition {}, page that left {}, {} B held, frames asked {}; shown again: transition "
                                         "{}, its first frame {} the page at rest{}\n",
                                         way.name,
                                         HolderName(holder),
                                         active,
                                         gone ? "gone" : "held",
                                         bytes,
                                         asks,
                                         plays,
                                         sameFrame ? "is" : "is NOT",
                                         ok ? "" : "  FAIL");
                failures += ok ? 0 : 1;
            });
        }
    Require(failures == 0, "a page changed in a window that shows nothing lands at once and holds nothing");
}

// A transition that began while the window was shown is held while the window is hidden only through its parent (it gets no message). A
// page change made then lands it with everything it holds: its pages, its pictures and their context, a connected flight, the
// composite a retarget left for the next paint, and the page a retarget keeps when no picture of it was made.
void TestVideoMemoryPageChangeOverAHeldTransitionReleasesIt()
{
    if (! Desktop())
        return;
    enum class Held : uint8_t
    {
        Flight,
        Composite,
        LivePage,
    };
    int failures = 0;
    for (const Held what : {Held::Flight, Held::Composite, Held::LivePage})
        OnCleanThread([&]
        {
            PictureScene scene(PictureHolder::PageHost);
            const HWND parent           = scene.PutBelowParent();
            DxUi::PageHost* const pages = scene.Pages();
            if (what == Held::LivePage)
                DxUi::Detail::SetPageSnapshotBudgetForTest(1000u);
            const auto budget = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
            std::vector<std::weak_ptr<int>> leaving;
            const auto change = [&](const wchar_t* text)
            {
                leaving.push_back(DxUi::GetControlLifetimeToken(*pages->GetPage()));
                pages->SetPage(MakeTransitionPage(text), L"hero");
            };
            change(L"Second page");
            pages->DebugFreezeTransitionProgress(0.5f);
            static_cast<void>(scene.WholeFrame()); // painted: its pictures are made
            const bool flies = pages->DebugGetTransitionState(0u).hasConnectedAnimation;
            if (what != Held::Flight)
                change(L"Third page"); // starts from what is shown, at a paint that does not come
            ShowWindow(parent, SW_HIDE);
            const uint64_t before = scene.Bytes();
            const bool holds      = pages->HasActiveTransition() && ! leaving.back().expired() && (what != Held::LivePage || ! leaving.front().expired()) &&
                                    (what == Held::LivePage ? before == 0u : before > 0u) && (what != Held::Flight || flies);
            change(L"Last page");
            const DxUi::Control* const last = pages->GetPage();
            const bool gone                 = std::all_of(leaving.begin(), leaving.end(), [](const std::weak_ptr<int>& page) { return page.expired(); });
            const bool clear = ! pages->HasActiveTransition() && ! pages->DebugGetTransitionState(0u).hasConnectedAnimation && scene.Bytes() == 0u &&
                               DxUi::PageTransitionAccess::SnapshotCount(*pages) == 0u && ! DxUi::PageTransitionAccess::HoldsContext(*pages);
            ShowWindow(parent, SW_SHOWNOACTIVATE);
            scene.Window().PumpMessages();
            const bool plays                 = pages->HasActiveTransition();
            const std::vector<uint8_t> shown = scene.WholeFrame();
            scene.Settle();
            const bool atRest = ! plays && pages->GetPage() == last && ! shown.empty() && shown == scene.WholeFrame();
            const bool ok     = holds && gone && clear && atRest;
            std::cout << std::format("  [PAGE CHANGE] over a held transition {}: held {} ({} B, flight {}), pages that left {}, {}; shown again {} at rest{}\n",
                                     static_cast<int>(what),
                                     holds,
                                     before,
                                     flies,
                                     gone ? "gone" : "held",
                                     clear ? "nothing held" : "something held",
                                     atRest ? "is" : "is NOT",
                                     ok ? "" : "  FAIL");
            failures += ok ? 0 : 1;
        });
    Require(failures == 0, "a page change made while the window is hidden through its parent releases the transition held before it");
}

// The window is asked itself: a window noticed hidden through its parent, then shown again with it, animates the page change made at
// once, before any message, wake or paint told its host.
void TestVideoMemoryPageChangeAsTheParentIsShownAgainAnimates()
{
    if (! Desktop())
        return;
    int failures = 0;
    for (const PictureHolder holder : {PictureHolder::TabControl, PictureHolder::PageHost})
        OnCleanThread([&]
        {
            PictureScene scene(holder);
            const HWND parent = scene.PutBelowParent();
            ShowWindow(parent, SW_HIDE);
            scene.Host().RequestAnimation(*scene.Host().GetRoot()); // the host notices at a change of its schedule
            ShowWindow(parent, SW_SHOWNOACTIVATE);
            scene.ChangePage();
            const DxUi::PageHost* const pages = scene.Pages();
            const uint64_t bytes              = scene.Bytes(); // a PageHost's picture is made by the next frame
            const bool animates               = pages ? pages->HasActiveTransition() : bytes > 0u;
            scene.Settle();
            const bool landed = scene.Bytes() == 0u && (! pages || ! pages->HasActiveTransition());
            const bool ok     = animates && landed;
            std::cout << std::format("  [PAGE CHANGE] parent shown again {:<12}: animates {}, {} B held; then landed {}{}\n",
                                     HolderName(holder),
                                     animates,
                                     bytes,
                                     landed,
                                     ok ? "" : "  FAIL");
            failures += ok ? 0 : 1;
        });
    Require(failures == 0, "a page changed as the parent window is shown again animates");
}

// A picture held below an Expander whose collapse is in flight when the window goes unseen: the content left the logical tree at the
// toggle and is still painted, so its picture is on the window's account until the release lands it.
void TestVideoMemoryUnseenWindowLandsPicturesInACollapsingExpander()
{
    if (! Desktop())
        return;
    int failures = 0;
    for (const char* const way : {"hide", "minimize"})
        OnCleanThread([&]
        {
            AttachedHostWindow window(Mode::HwndSwapChain, true);
            auto theme          = window.Host().GetTheme();
            theme.reducedMotion = false;
            window.Host().SetTheme(theme);
            auto root         = std::make_unique<DxUi::Panel>();
            auto* const outer = root->AddChild<DxUi::StackPanel>();
            outer->SetBounds(D2D1::RectF(10.0f, 10.0f, 410.0f, 300.0f));
            outer->SetLayoutTransitionEnabled(true); // the collapse moves only in a panel that glides
            auto* const expander = outer->AddChild<DxUi::Expander>(L"Section");
            Require(SUCCEEDED(expander->SetContentHeight(180.0f)), "the section's content height");
            auto* const stack = expander->SetContent<DxUi::StackPanel>();
            stack->SetGap(6);
            stack->SetLayoutTransitionEnabled(true);
            for (int index = 0; index < 4; ++index)
                stack->SetChildExtent(stack->AddChild<DxUi::Button>(std::format(L"Item {}", index + 1)), 22);
            outer->SetChildExtent(expander, 240);
            expander->SetExpanded(true);
            window.Host().SetRoot(std::move(root));
            outer->ApplyLayout();
            stack->ApplyLayout();
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{480, 320}), "the scene is shown off-screen without activation");
            window.PumpMessages();
            PumpFor(window, 1'500u); // the expansion settles
            stack->ApplyLayout();
            window.Host().Invalidate();
            window.PumpMessages();
            const auto unfreeze = wil::scope_exit([]() noexcept { DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt); });
            DxUi::Detail::SetLayoutGlideFrozenForTest(0.5f);
            stack->TakeChild(0u).reset();
            static_cast<void>(stack->CompactChildren());
            stack->ApplyLayout();
            const uint64_t before = DxUi::PaintExtentAccess::LayoutGlidePictureBytes(*stack);
            expander->SetExpanded(false);
            const bool collapsing = ! expander->IsExpanded() && expander->DebugIsRevealMoving() && stack->IsVisible();
            ShowWindow(window.Hwnd(), std::string_view(way) == "hide" ? SW_HIDE : SW_SHOWMINNOACTIVE);
            window.PumpMessages();
            PumpFor(window, 100u);
            const uint64_t after = DxUi::PaintExtentAccess::LayoutGlidePictureBytes(*stack);
            const bool ok        = before > 0u && collapsing && after == 0u;
            std::cout << std::format("  [COLLAPSING] {:<8}: picture {} B before, collapse in flight {}, {} B held while unseen{}\n",
                                     way,
                                     before,
                                     collapsing,
                                     after,
                                     ok ? "" : "  FAIL");
            failures += ok ? 0 : 1;
        });
    Require(failures == 0, "an unseen window holds no picture below an Expander whose collapse was in flight");
}

// The landing at the release can run application code: the PageHost's page that leaves is detached, and its detach takes the
// host's root away, or destroys another holder found by the same walk. Nothing of a destroyed control is used (Debug heap checks,
// the sanitizer), and the window is shown again normally.
void TestVideoMemoryUnseenLandingSurvivesApplicationCode()
{
    if (! Desktop())
        return;
    int failures = 0;
    for (const bool takeRoot : {true, false})
        for (const char* const way : {"hide", "minimize"})
            OnCleanThread([&]
            {
                AttachedHostWindow window(Mode::HwndSwapChain, true);
                auto theme          = window.Host().GetTheme();
                theme.reducedMotion = false;
                window.Host().SetTheme(theme);
                auto root              = std::make_unique<DxUi::Panel>();
                DxUi::Panel* const top = root.get();
                auto* const pageHost   = root->AddChild<DxUi::PageHost>();
                pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 150.0f));
                auto leaving            = std::make_unique<LeavingPage>();
                LeavingPage* const page = leaving.get();
                const auto pageLifetime = DxUi::GetControlLifetimeToken(*page);
                leaving->AddChild<DxUi::Button>(L"Leaving")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
                pageHost->SetPage(std::move(leaving));
                auto* const tabs = root->AddChild<DxUi::TabControl>();
                for (int index = 0; index < 2; ++index)
                    tabs->AddTab<DxUi::Panel>(std::format(L"Tab {}", index))
                        ->AddChild<DxUi::Button>(L"Page")
                        ->SetBounds(D2D1::RectF(20.0f, 50.0f, 160.0f, 80.0f));
                tabs->SetBounds(D2D1::RectF(0.0f, 160.0f, 400.0f, 300.0f));
                const auto tabsLifetime = DxUi::GetControlLifetimeToken(*tabs);
                window.Host().SetRoot(std::move(root));
                Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{480, 320}), "the scene is shown off-screen without activation");
                window.PumpMessages();
                bool ran       = false;
                page->onDetach = [&]
                {
                    ran = true;
                    if (takeRoot)
                        window.Host().SetRoot(nullptr);
                    else
                        static_cast<void>(top->TakeChild(1u)); // the TabControl, found after the PageHost, is destroyed
                };
                pageHost->SetPage(MakeTransitionPage(L"Arriving"));
                pageHost->DebugFreezeTransitionProgress(0.5f);
                for (int frame = 0; frame < 20 && DxUi::PageTransitionAccess::SnapshotBytes(*pageHost) == 0u; ++frame)
                    PumpFor(window, 20u);
                const bool pageHeld = DxUi::PageTransitionAccess::SnapshotBytes(*pageHost) > 0u;
                tabs->SetSelectedIndex(1u);
                const bool tabsHeld = DxUi::PageTransitionAccess::TabPagePictureBytes(*tabs) > 0u;
                ShowWindow(window.Hwnd(), std::string_view(way) == "hide" ? SW_HIDE : SW_SHOWMINNOACTIVE);
                window.PumpMessages();
                const bool ranUnseen = ran;
                const bool rootGone  = window.Host().GetRoot() == nullptr;
                const bool tabsGone  = tabsLifetime.expired();
                ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
                window.PumpMessages();
                PumpFor(window, 100u);
                const bool ok = pageHeld && tabsHeld && ranUnseen && pageLifetime.expired() && (takeRoot ? rootGone : (tabsGone && ! rootGone));
                std::cout << std::format("  [LANDING] {} {:<8}: pictures held before {} / {}, the page's detach ran while unseen {}, root gone {}, tab control "
                                         "destroyed {}{}\n",
                                         takeRoot ? "root taken away  " : "sibling destroyed",
                                         way,
                                         pageHeld,
                                         tabsHeld,
                                         ranUnseen,
                                         rootGone,
                                         tabsGone,
                                         ok ? "" : "  FAIL");
                failures += ok ? 0 : 1;
            });
    Require(failures == 0, "the landing at an unseen release survives application code that changes the tree");
}
