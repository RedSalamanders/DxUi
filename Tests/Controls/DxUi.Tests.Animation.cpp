#include "Controls.Tests.AnimatedAssignment.h"
#include "Controls.Tests.AnimationClock.h"
#include "Controls.Tests.CaretClock.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.FrameSchedule.h"
#include "Controls.Tests.HostControlRegressions.h"
#include "Controls.Tests.LayoutTransition.h"
#include "Controls.Tests.MenuSliderMotion.h"
#include "Controls.Tests.MotionValue.h"
#include "Controls.Tests.ScrollMotion.h"
#include "Controls.Tests.UnseenMotion.h"
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.PageTransition.h"
#include "DxUi/FrameRuntime.h"
#include "Support.Tests.ControlMotionRows.h"
#include "Support.Tests.PerformanceCapture.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/AnimationDispatcher.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <array>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>

namespace
{
[[nodiscard]] std::filesystem::path GetAnimationPerfJsonlPathFromEnvironment()
{
    const DWORD required = GetEnvironmentVariableW(L"DXUI_PERF_JSONL_PATH", nullptr, 0u);
    if (required == 0u)
    {
        return {};
    }

    std::wstring value(required, L'\0');
    const DWORD copied = GetEnvironmentVariableW(L"DXUI_PERF_JSONL_PATH", value.data(), required);
    if (copied == 0u)
    {
        return {};
    }

    value.resize(copied);
    return std::filesystem::path(value);
}

[[nodiscard]] uintmax_t GetAnimationFileSizeOrZero(const std::filesystem::path& path) noexcept
{
    std::error_code ec;
    const uintmax_t size = std::filesystem::file_size(path, ec);
    return ec ? 0u : size;
}

[[nodiscard]] std::string ReadAnimationPerfJsonlFromOffset(const std::filesystem::path& path, uintmax_t offset)
{
    std::ifstream input(path, std::ios::binary);
    if (! input)
    {
        return {};
    }

    input.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

[[nodiscard]] size_t CountAnimationMetricRows(std::string_view jsonl, std::string_view metric) noexcept
{
    size_t count     = 0u;
    size_t searchPos = 0u;
    while (searchPos < jsonl.size())
    {
        const size_t position = jsonl.find(metric, searchPos);
        if (position == std::string_view::npos)
        {
            break;
        }
        ++count;
        searchPos = position + metric.size();
    }
    return count;
}

class ScopedAnimationPerfJsonl final
{
public:
    ScopedAnimationPerfJsonl()
    {
        _path = GetAnimationPerfJsonlPathFromEnvironment();
        if (! _path.empty())
        {
            return;
        }

        _path = GetDxUiTestArtifactPath(L"dxui_animation_scheduler_testlocal.jsonl");
        std::error_code ec;
        std::filesystem::remove(_path, ec);
        TestPerformanceCapture::Start(_path, L"DxUiTests", L"Debug");
        _ownsConfiguration = true;
    }

    ~ScopedAnimationPerfJsonl()
    {
        if (_ownsConfiguration)
        {
            TestPerformanceCapture::Stop();
        }
    }

    ScopedAnimationPerfJsonl(const ScopedAnimationPerfJsonl&)            = delete;
    ScopedAnimationPerfJsonl& operator=(const ScopedAnimationPerfJsonl&) = delete;
    ScopedAnimationPerfJsonl(ScopedAnimationPerfJsonl&&)                 = delete;
    ScopedAnimationPerfJsonl& operator=(ScopedAnimationPerfJsonl&&)      = delete;

    [[nodiscard]] const std::filesystem::path& Path() const noexcept
    {
        return _path;
    }

private:
    std::filesystem::path _path;
    bool _ownsConfiguration = false;
};

void PumpAnimationMessagesForMs(uint64_t durationMs)
{
    const uint64_t deadline = GetTickCount64() + durationMs;
    MSG msg{};
    do
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) != FALSE)
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1);
    } while (GetTickCount64() < deadline);
}

struct AnimationTickCapture final
{
    std::vector<uint64_t> ticks;
    size_t keepAliveTicks = 0;
};

bool CaptureAnimationTick(void* context, uint64_t nowTickMs) noexcept
{
    auto* capture = static_cast<AnimationTickCapture*>(context);
    if (! capture)
    {
        return false;
    }

    capture->ticks.push_back(nowTickMs);
    return capture->ticks.size() < capture->keepAliveTicks;
}

void TestFrameRuntimeClockIsMonotonic()
{
    using namespace DxUi;

    FrameClock clock;
    const FrameTimestamp first  = clock.Now();
    const FrameTimestamp second = clock.Now();
    const uint64_t elapsedUs    = clock.ElapsedUs(first, second);

    Require(second.qpc >= first.qpc, "frame runtime QPC timestamps are monotonic");
    Require(elapsedUs < 10'000'000u, "frame runtime elapsed time stays bounded for adjacent monotonic timestamps");
    Require(clock.ElapsedUs(second, first) == 0u, "frame runtime elapsed time clamps reversed timestamps to zero");
}

void TestFrameRuntimeClampsLargeDelta()
{
    using namespace DxUi;

    FrameClock clock;
    FrameBudget budget;
    budget.hitchClampUs = 50'000u;

    Require(clock.SmoothDeltaUs(500'000u, budget) == budget.hitchClampUs, "frame runtime clamps large animation deltas to the hitch budget");
    budget.hitchClampUs = 0u;
    Require(clock.SmoothDeltaUs(500'000u, budget) == 500'000u, "frame runtime leaves large animation deltas unclamped when the budget clamp is disabled");
}

void TestAnimationDispatcherSchedulerPolicyUses120HzTargetAndClampsHitches()
{
    using DxUi::Ui::AnimationDispatcher;

    AnimationDispatcher::GetInstance().Shutdown();
    auto& dispatcher = AnimationDispatcher::GetInstance();

    Require(dispatcher.DebugGetTargetFrameUsForTest() == 8'333u,
            "animation dispatcher scheduler uses an 8,333 us target for synthetic 120 Hz animation pacing");
    const auto hitchTiming = dispatcher.DebugComputeTimingForTest(250'000u);
    Require(hitchTiming.callbackDeltaUs == dispatcher.DebugGetHitchClampUsForTest(), "animation dispatcher scheduler clamps hitch deltas before interpolation");
    Require(hitchTiming.legacyGapMs == 250u, "animation dispatcher legacy tick gap reports the raw elapsed timer delta");
    Require(hitchTiming.legacyOverrun, "animation dispatcher legacy overrun uses the raw elapsed timer delta");
}

void TestAnimationDispatcherActiveSubscribersReceiveMonotonicHighResolutionTicks()
{
    using DxUi::Ui::AnimationDispatcher;

    AnimationDispatcher::GetInstance().Shutdown();
    ScopedAnimationPerfJsonl perfJsonl;
    const std::filesystem::path& perfPath = perfJsonl.Path();
    const uintmax_t startOffset           = GetAnimationFileSizeOrZero(perfPath);

    AnimationTickCapture capture;
    capture.keepAliveTicks        = 3u;
    const uint64_t subscriptionId = AnimationDispatcher::GetInstance().Subscribe(&CaptureAnimationTick, &capture);
    Require(subscriptionId != 0u, "animation dispatcher accepts an active test subscriber");
    PumpAnimationMessagesForMs(250u);

    Require(capture.ticks.size() == 3u, "animation dispatcher active subscriber receives repeated ticks while it remains active");
    for (size_t index = 1; index < capture.ticks.size(); ++index)
    {
        Require(capture.ticks[index] >= capture.ticks[index - 1u], "animation dispatcher tick timestamps are monotonic");
    }

    const std::string appendedMetrics = ReadAnimationPerfJsonlFromOffset(perfPath, startOffset);
    Require(appendedMetrics.find("\"metric\":\"dxui.animation.tick_delta_us\"") != std::string::npos,
            "animation dispatcher emits high-resolution tick delta metrics for active subscribers");
    Require(appendedMetrics.find("\"metric\":\"dxui.animation.jitter_us\"") != std::string::npos,
            "animation dispatcher emits high-resolution jitter metrics for active subscribers");
    Require(appendedMetrics.find("\"metric\":\"dxui.animation.active_count\"") != std::string::npos,
            "animation dispatcher emits active subscriber count metrics");
}

void TestAnimationDispatcherInactiveSubscriberStopsContinuousTicks()
{
    using DxUi::Ui::AnimationDispatcher;

    AnimationDispatcher::GetInstance().Shutdown();

    AnimationTickCapture capture;
    capture.keepAliveTicks        = 1u;
    const uint64_t subscriptionId = AnimationDispatcher::GetInstance().Subscribe(&CaptureAnimationTick, &capture);
    Require(subscriptionId != 0u, "animation dispatcher accepts a one-shot test subscriber");
    PumpAnimationMessagesForMs(180u);

    Require(capture.ticks.size() == 1u, "animation dispatcher stops continuous ticks after the subscriber returns inactive");
}

void TestAnimationDispatcherRetirementDuringTickDefersWindowDestruction()
{
    using DxUi::Ui::AnimationDispatcher;
    auto& dispatcher = AnimationDispatcher::GetInstance();
    dispatcher.Shutdown();
    struct Capture
    {
        HWND window           = nullptr;
        bool invoked          = false;
        bool survivedCallback = false;
    } capture;
    const auto subscription = dispatcher.Subscribe(
        [](void* context, uint64_t) noexcept
    {
        auto& result   = *static_cast<Capture*>(context);
        result.invoked = true;
        AnimationDispatcher::GetInstance().RetireIdleWindow();
        result.survivedCallback = IsWindow(result.window) != FALSE;
        return false;
    },
        &capture);
    Require(subscription != 0u, "retirement fixture obtains an animation subscription");
    for (HWND window = FindWindowExW(HWND_MESSAGE, nullptr, L"DxUi.AnimationDispatcher", nullptr); window;
         window      = FindWindowExW(HWND_MESSAGE, window, L"DxUi.AnimationDispatcher", nullptr))
    {
        if (GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId() &&
            reinterpret_cast<HINSTANCE>(GetClassLongPtrW(window, GCLP_HMODULE)) == GetModuleHandleW(nullptr))
            capture.window = window;
    }
    Require(capture.window != nullptr, "retirement fixture finds its actual module-owned dispatcher HWND");
    SendMessageW(capture.window, WM_TIMER, 1u, 0);
    Require(capture.invoked && capture.survivedCallback, "retirement keeps the native window alive through the active callback");
    Require(! IsWindow(capture.window), "the last inactive subscription retires the window before timer dispatch returns");
    Require(dispatcher.DebugGetActiveSubscriptionCountForTest() == 0u, "retirement leaves no animation subscriber");
}

void TestFrameRuntimeElapsedUsHandlesLargeQpcDelta()
{
    using namespace DxUi;

    LARGE_INTEGER frequency{};
    Require(QueryPerformanceFrequency(&frequency) != 0 && frequency.QuadPart > 0, "frame runtime large-delta test reads a positive QPC frequency");

    constexpr uint64_t kMicrosecondsPerSecond  = 1'000'000u;
    constexpr uint64_t kMaxFrameTimestampQpc   = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    constexpr uint64_t kOverflowThresholdTicks = (std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond) + 1u;

    const uint64_t qpcFrequency      = static_cast<uint64_t>(frequency.QuadPart);
    const uint64_t largeDeltaSeconds = (kOverflowThresholdTicks / qpcFrequency) + 1u;
    Require(largeDeltaSeconds <= kMaxFrameTimestampQpc / qpcFrequency, "frame runtime large-delta QPC value fits in FrameTimestamp");

    const uint64_t largeDeltaQpc = qpcFrequency * largeDeltaSeconds;
    Require(largeDeltaQpc >= kOverflowThresholdTicks, "frame runtime large-delta test reaches the multiply-first overflow threshold");
    Require(largeDeltaQpc > std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond,
            "frame runtime large-delta test exercises the multiply-first overflow path");

    const uint64_t wholeSeconds = largeDeltaQpc / qpcFrequency;
    const uint64_t remainderQpc = largeDeltaQpc % qpcFrequency;
    uint64_t expectedUs         = std::numeric_limits<uint64_t>::max();
    if (wholeSeconds <= std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond)
    {
        const uint64_t quotientUs = wholeSeconds * kMicrosecondsPerSecond;
        Require(remainderQpc <= std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond,
                "frame runtime large-delta remainder microseconds fit in uint64_t");

        const uint64_t remainderUs = (remainderQpc * kMicrosecondsPerSecond) / qpcFrequency;
        Require(remainderUs <= std::numeric_limits<uint64_t>::max() - quotientUs, "frame runtime large-delta expected microseconds fit in uint64_t");
        expectedUs = quotientUs + remainderUs;
    }

    FrameClock clock;
    Require(clock.ElapsedUs(FrameTimestamp{0}, FrameTimestamp{static_cast<int64_t>(largeDeltaQpc)}) == expectedUs,
            "frame runtime elapsed microseconds handles large QPC deltas without overflow");
}

void TestFrameRuntimeElapsedUsHandlesWideCrossSignDelta()
{
    using namespace DxUi;

    LARGE_INTEGER frequency{};
    Require(QueryPerformanceFrequency(&frequency) != 0 && frequency.QuadPart > 0, "frame runtime cross-sign delta test reads a positive QPC frequency");

    constexpr uint64_t kMicrosecondsPerSecond = 1'000'000u;
    constexpr FrameTimestamp kStart{std::numeric_limits<int64_t>::min()};
    constexpr FrameTimestamp kEnd{std::numeric_limits<int64_t>::max()};

    const uint64_t deltaQpc     = static_cast<uint64_t>(kEnd.qpc) - static_cast<uint64_t>(kStart.qpc);
    const uint64_t qpcFrequency = static_cast<uint64_t>(frequency.QuadPart);
    const uint64_t wholeSeconds = deltaQpc / qpcFrequency;
    const uint64_t remainderQpc = deltaQpc % qpcFrequency;

    uint64_t expectedUs = std::numeric_limits<uint64_t>::max();
    if (wholeSeconds <= std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond)
    {
        const uint64_t wholeUs = wholeSeconds * kMicrosecondsPerSecond;
        Require(remainderQpc <= std::numeric_limits<uint64_t>::max() / kMicrosecondsPerSecond,
                "frame runtime cross-sign delta remainder microseconds fit in uint64_t");
        const uint64_t remainderUs = (remainderQpc * kMicrosecondsPerSecond) / qpcFrequency;
        Require(remainderUs <= std::numeric_limits<uint64_t>::max() - wholeUs, "frame runtime cross-sign delta expected microseconds fit in uint64_t");
        expectedUs = wholeUs + remainderUs;
    }

    FrameClock clock;
    Require(clock.ElapsedUs(kStart, kEnd) == expectedUs, "frame runtime elapsed microseconds handles wide cross-sign QPC deltas without signed overflow");
}

void TestFrameRuntimeReducedMotionPolicy()
{
    using namespace DxUi;

    MotionPolicy animatedPolicy;
    Require(animatedPolicy.ShouldAnimate(), "frame runtime animates when reduced motion is disabled");
    RequireFloatNear(animatedPolicy.ResolveProgress(0.25f, 1.0f), 0.25f, 0.0001f, "frame runtime preserves animated progress when reduced motion is disabled");

    MotionPolicy reducedPolicy;
    reducedPolicy.reducedMotion = true;
    Require(! reducedPolicy.ShouldAnimate(), "frame runtime suppresses animation when reduced motion is enabled");
    RequireFloatNear(reducedPolicy.ResolveProgress(0.25f, 1.0f), 1.0f, 0.0001f, "frame runtime snaps to target progress when reduced motion is enabled");
}

void TestButtonHoverAnimationRequestsTicksUntilSettled()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    // A control's motion runs on its host's clock (W5.4, the motion core): the button is in the host's tree.
    auto root             = std::make_unique<Panel>();
    auto* attached        = root->AddChild<ExposedButton>(L"Apply");
    ExposedButton& button = *attached;
    button.SetBounds(D2D1::RectF(0.0f, 0.0f, 96.0f, 32.0f));
    host.SetRoot(std::move(root));
    MarkPaintedForTest(button); // W5.4: the windowless host paints nothing; the hover below is a change after a first paint

    // The host's animation clock is held, so a transition stamps exactly the time the ticks below count from. The hover runs
    // spring.micro (W5.4), which settles in under 600 ms.
    const uint64_t hoverStartTickMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(hoverStartTickMs);
    button.OnHoverChanged(host, true);
    RequireFloatNear(button.DebugGetHoverAnimationProgress(), 0.0f, 0.0001f, "button hover animation starts from the idle progress");
    Require(button.Tick(host, hoverStartTickMs + 70u), "button hover animation advances on the first tick");
    RequireFloatNear(button.DebugGetHoverAnimationProgress(),
                     ReferenceMotionProgress(Detail::MotionToken::SpringMicro, 70u),
                     0.0001f,
                     "button hover animation is where spring.micro puts it");
    Require(button.DebugGetHoverAnimationProgress() > 0.0f && button.DebugGetHoverAnimationProgress() < 1.0f,
            "button hover animation reaches an in-flight progress value");
    Require(! button.Tick(host, hoverStartTickMs + 600u), "button hover animation lands with its last repaint and asks for no further frame");
    RequireFloatNear(button.DebugGetHoverAnimationProgress(), 1.0f, 0.0001f, "button hover animation settles at fully hovered progress");
    Require(! button.Tick(host, hoverStartTickMs + 660u), "settled button hover animation stops requesting ticks");

    const uint64_t fadeStartTickMs = hoverStartTickMs + 1'000u;
    host.DebugSetAnimationClockForTest(fadeStartTickMs);
    button.OnHoverChanged(host, false);
    Require(button.Tick(host, fadeStartTickMs + 70u), "button hover fade-out advances on the first tick");
    Require(button.DebugGetHoverAnimationProgress() > 0.0f && button.DebugGetHoverAnimationProgress() < 1.0f,
            "button hover fade-out exposes an in-flight progress value");
    Require(! button.Tick(host, fadeStartTickMs + 600u), "button hover fade-out lands at idle with its last repaint and asks for no further frame");
    RequireFloatNear(button.DebugGetHoverAnimationProgress(), 0.0f, 0.0001f, "button hover fade-out settles back to idle progress");
    Require(! button.Tick(host, fadeStartTickMs + 660u), "idle button hover animation stops requesting ticks after settling");
    host.DebugSetAnimationClockForTest(std::nullopt);
}

// W5.4 (review L3) on the window host: a state the application sets before the control's first paint on its host lands at
// once (no start, one landing); once the window has rendered the control, the same change moves.
void TestToggleStateBeforeFirstPaintLandsOnWindowHost()
{
    using namespace DxUi;
    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    auto root    = std::make_unique<Panel>();
    auto* toggle = root->AddChild<Toggle>(L"Bound");
    toggle->SetBounds(D2D1::RectF(8.0f, 8.0f, 200.0f, 40.0f));
    window.Host().SetRoot(std::move(root));
    Detail::MotionProbe probe;
    Detail::MotionProbe* const previous = Detail::InstallMotionProbe(&probe);
    toggle->SetChecked(true);
    const size_t startsBefore   = probe.CountFor(*toggle);
    const size_t landingsBefore = probe.CountFor(*toggle, true);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(20u);
    WindowHostBitmapCapture capture;
    const bool rendered = window.Host().DebugCaptureBitmap(capture, true);
    probe.Clear();
    toggle->SetChecked(false);
    const size_t startsAfter = probe.CountFor(*toggle);
    Detail::InstallMotionProbe(previous);
    std::cout << "  window host first paint: before it " << startsBefore << " starts and " << landingsBefore << " landings, after it " << startsAfter
              << " starts\n";
    Require(startsBefore == 0u && landingsBefore == 1u, "a Toggle checked before its first paint on the window host lands (no start, one landing)");
    Require(rendered, "the window renders the toggle");
    Require(startsAfter == 1u, "after the window rendered it, the same change moves (one start)");
}

namespace
{
// The control motion catalog's port on a WindowHost of a non-activating WARP test window: the clock is the host's test clock,
// input is the window's mouse and key messages (sent, positions in device pixels), and a frame ticks the host at the clock
// time and paints what it invalidated, as the performance-fixture window runner does.
class WindowCatalogPort final : public ControlMotionCatalog::CatalogPort
{
public:
    WindowCatalogPort() : _window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true)
    {
        ShowWindow(_window.Hwnd(), SW_SHOWNOACTIVATE);
        _window.PumpMessages(20u);
    }
    WindowCatalogPort(const WindowCatalogPort&)            = delete;
    WindowCatalogPort& operator=(const WindowCatalogPort&) = delete;
    WindowCatalogPort(WindowCatalogPort&&)                 = delete;
    WindowCatalogPort& operator=(WindowCatalogPort&&)      = delete;
    ~WindowCatalogPort() override
    {
        _window.Host().DebugSetAnimationClockForTest(std::nullopt);
    }

    [[nodiscard]] DxUi::ControlHost& Controls() noexcept override
    {
        return _window.Host();
    }
    void DispatchPointer(const DxUi::PointerEvent& event) override
    {
        // The catalog's positions are DIPs (its embedded view is at 96 DPI); the window's messages carry device pixels.
        const auto x          = static_cast<short>(std::lround(_window.Host().DipsToPixels(event.xPixels)));
        const auto y          = static_cast<short>(std::lround(_window.Host().DipsToPixels(event.yPixels)));
        const LPARAM position = MAKELPARAM(x, y);
        switch (event.action)
        {
            case DxUi::PointerAction::Move: SendMessageW(_window.Hwnd(), WM_MOUSEMOVE, 0u, position); break;
            case DxUi::PointerAction::Down: SendMessageW(_window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, position); break;
            case DxUi::PointerAction::Up: SendMessageW(_window.Hwnd(), WM_LBUTTONUP, 0u, position); break;
            case DxUi::PointerAction::Leave: SendMessageW(_window.Hwnd(), WM_MOUSELEAVE, 0u, 0); break;
            case DxUi::PointerAction::MiddleDown:
            case DxUi::PointerAction::MiddleUp:
            case DxUi::PointerAction::Wheel:
            case DxUi::PointerAction::Cancel: Require(false, "the window catalog port sends mouse moves, presses, releases and leaves only"); break;
        }
    }
    void DispatchKey(UINT virtualKey, bool down) override
    {
        SendMessageW(_window.Hwnd(), down ? WM_KEYDOWN : WM_KEYUP, virtualKey, down ? 1 : static_cast<LPARAM>(0xC0000001u));
    }
    [[nodiscard]] bool ReleaseEndsHover() const noexcept override
    {
        return true;
    }
    void Frame(uint64_t clockMs, const char* what) override
    {
        _window.Host().DebugSetAnimationClockForTest(clockMs);
        static_cast<void>(_window.Host().DebugAnimationTickForTest(clockMs));
        // The test window sits off every monitor, so the system posts WM_MOUSELEAVE as soon as the host tracks the mouse; only
        // a row's own Leave reaches the host. Timers depend on the real clock and stay queued.
        constexpr UINT kSystemTimer = 0x0118u;
        MSG message{};
        for (size_t count = 0u; count < 4096u; ++count)
        {
            if (! PeekMessageW(&message, nullptr, 0u, WM_TIMER - 1u, PM_REMOVE) && ! PeekMessageW(&message, nullptr, kSystemTimer + 1u, 0xFFFFu, PM_REMOVE))
                break;
            if (message.message != WM_MOUSELEAVE || message.hwnd != _window.Hwnd())
                static_cast<void>(DispatchQueuedMessageForTest(message));
        }
        Require(AwaitFrameCreditForTest(_window.Host()), what);
        static_cast<void>(UpdateWindow(_window.Hwnd()));
    }

private:
    AttachedHostWindow _window;
};
} // namespace

// W5.4 (review M3, the window host): the control motion catalog's rows on a WindowHost, with the checks that do not read the
// embedded view (Support.Tests.ControlMotionRows.h): one start per field under the row's token, G14 at FX11's four rates, the
// landing releasing the motion block, 0 ticks after it, and reduced motion. C++ allocations are counted by the Embedded suite
// only. The pictures, transition brushes and first-paint checks run on the embedded view (Embedded.Tests.ControlMotionCatalog.h).
// Each theme runs in kWindowCatalogParts tests, the rows of part p being the rows whose index in kRows is p modulo the part
// count, so a row added tomorrow lands in a part without an edit here and each test stays far inside the runner's per-test
// deadline (a frame waits on the swap chain's frame latency, about 5 ms on a window, so a row costs 3 to 11 s and the whole
// catalog of a theme took 3.5 minutes in one test). The cover test below proves that the parts of a theme hold every row once.
constexpr size_t kWindowCatalogParts = 4u;

// A touch contact on a window arrives as WM_POINTER messages about a contact Windows knows (Controls.Tests.PointerContacts
// injects one); the catalog's port sends mouse messages, so that row runs on the embedded view only.
[[nodiscard]] bool RowRunsOnlyOnEmbeddedView(const ControlMotionCatalog::Row& row) noexcept
{
    return std::string_view(row.name) == "Slider touch halo";
}

// The indices in kRows of the rows that run on the window host in `theme` as part `part` (0-based) of kWindowCatalogParts.
[[nodiscard]] std::vector<size_t> WindowCatalogRowsOfPart(ControlMotionCatalog::CatalogTheme theme, size_t part)
{
    using namespace ControlMotionCatalog;
    std::vector<size_t> indices;
    for (size_t index = 0u; index < kRows.size(); ++index)
    {
        Row themed = kRows[index];
        if (index % kWindowCatalogParts == part && ! RowRunsOnlyOnEmbeddedView(kRows[index]) && RowInTheme(kRows[index], theme, themed))
            indices.push_back(index);
    }
    return indices;
}

void RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme theme, const char* themeName, size_t part)
{
    using namespace ControlMotionCatalog;
    size_t rows   = 0u;
    size_t failed = 0u;
    for (const size_t index : WindowCatalogRowsOfPart(theme, part))
    {
        Row themed = kRows[index];
        Require(RowInTheme(kRows[index], theme, themed), "a row of the part runs in the part's theme");
        Scene scene;
        scene.port = std::make_unique<WindowCatalogPort>();
        BuildOnPort(scene, themed);
        ++rows;
        failed += RunRow(themed, scene) ? 0u : 1u;
    }
    std::cout << "  W5.4 control motion catalog on the window host, " << themeName << ", part " << part + 1u << " of " << kWindowCatalogParts << ": " << rows
              << " runs, " << failed << " failed\n";
    Require(failed == 0u, "W5.4: every catalog row holds on the window host");
}

// Makes no window: every row that runs on the window host in a theme runs in exactly one part of that theme, and no part holds
// a row that does not run there.
void TestControlMotionCatalogOnWindowHostPartsCoverEveryRowOnce()
{
    using namespace ControlMotionCatalog;
    constexpr std::array<CatalogTheme, 3> themes{CatalogTheme::Light, CatalogTheme::Dark, CatalogTheme::HighContrast};
    constexpr std::array<const char*, 3> themeNames{"Light", "Dark", "High Contrast"};
    for (size_t themeIndex = 0u; themeIndex < themes.size(); ++themeIndex)
    {
        std::vector<size_t> timesRun(kRows.size(), 0u);
        std::string sizes;
        size_t expected = 0u;
        for (size_t index = 0u; index < kRows.size(); ++index)
        {
            Row themed = kRows[index];
            expected += (! RowRunsOnlyOnEmbeddedView(kRows[index]) && RowInTheme(kRows[index], themes[themeIndex], themed)) ? 1u : 0u;
        }
        for (size_t part = 0u; part < kWindowCatalogParts; ++part)
        {
            const std::vector<size_t> rows = WindowCatalogRowsOfPart(themes[themeIndex], part);
            sizes += (part == 0u ? "" : ", ") + std::to_string(rows.size());
            for (const size_t index : rows)
            {
                Require(index < kRows.size(), "a part names a row of the catalog");
                ++timesRun[index];
            }
        }
        size_t total = 0u;
        for (size_t index = 0u; index < kRows.size(); ++index)
        {
            total += timesRun[index];
            Row themed      = kRows[index];
            const bool runs = ! RowRunsOnlyOnEmbeddedView(kRows[index]) && RowInTheme(kRows[index], themes[themeIndex], themed);
            if (timesRun[index] != (runs ? 1u : 0u))
                std::cout << "  FAIL " << themeNames[themeIndex] << ": row \"" << kRows[index].name << "\" runs in " << timesRun[index] << " parts, not "
                          << (runs ? 1u : 0u) << '\n';
            Require(timesRun[index] == (runs ? 1u : 0u), "every row of a theme runs in exactly one part of it, and no other row runs");
        }
        std::cout << "  window host catalog parts, " << themeNames[themeIndex] << ": " << total << " of " << expected << " rows in parts of " << sizes << '\n';
        Require(total == expected, "the parts of a theme hold as many rows as the theme runs on the window host");
    }
}

void TestControlMotionCatalogOnWindowHostLight1of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Light, "Light", 0u);
}

void TestControlMotionCatalogOnWindowHostLight2of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Light, "Light", 1u);
}

void TestControlMotionCatalogOnWindowHostLight3of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Light, "Light", 2u);
}

void TestControlMotionCatalogOnWindowHostLight4of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Light, "Light", 3u);
}

void TestControlMotionCatalogOnWindowHostDark1of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Dark, "Dark", 0u);
}

void TestControlMotionCatalogOnWindowHostDark2of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Dark, "Dark", 1u);
}

void TestControlMotionCatalogOnWindowHostDark3of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Dark, "Dark", 2u);
}

void TestControlMotionCatalogOnWindowHostDark4of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::Dark, "Dark", 3u);
}

void TestControlMotionCatalogOnWindowHostHighContrast1of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::HighContrast, "High Contrast", 0u);
}

void TestControlMotionCatalogOnWindowHostHighContrast2of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::HighContrast, "High Contrast", 1u);
}

void TestControlMotionCatalogOnWindowHostHighContrast3of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::HighContrast, "High Contrast", 2u);
}

void TestControlMotionCatalogOnWindowHostHighContrast4of4()
{
    RunControlMotionCatalogOnWindowHost(ControlMotionCatalog::CatalogTheme::HighContrast, "High Contrast", 3u);
}

// The window host's counterpart of the embedded host's motion from rest (Embedded.Tests.SelectionMotion.h): a motion begun from
// rest on an HwndSwapChain window subscribes to the dispatcher and marks no region of its own, so its first frame repaints the
// mover only, as its later frames do: a control far from the mover is not painted and no frame is presented whole.
void TestMotionFromRestRepaintsTheMoverOnlyOnWindowHost()
{
    using namespace ControlMotionCatalog;
    std::vector<std::string> failures;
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
    const auto settle = [](Scene& scene, size_t frames)
    {
        for (size_t frame = 0u; frame < frames; ++frame)
        {
            scene.clockMs += 16u;
            Frame(scene, "motion from rest window frame");
        }
    };
    const auto fromRest = [&](const char* name, Scene& scene, const DxUi::Control& distant, auto&& change)
    {
        Require(! static_cast<DxUi::WindowHost&>(scene.port->Controls()).DebugHasActiveAnimationSubscription(),
                "the settled window asks for nothing before the change");
        change();
        Require(static_cast<DxUi::WindowHost&>(scene.port->Controls()).DebugHasActiveAnimationSubscription(), "the change asks for frames");
        PaintCount farPaints{&distant, 0u};
        DxUi::Detail::SetPaintObserverForTest(&PaintCount::Observe, &farPaints);
        DxUi::Detail::FrameWork first{};
        {
            const DxUi::Detail::WorkCounterScope scope;
            settle(scene, 1u);
            first = scope.Delta().frame;
        }
        const size_t firstFar = farPaints.paints;
        farPaints.paints      = 0u;
        DxUi::Detail::FrameWork later{};
        {
            const DxUi::Detail::WorkCounterScope scope;
            settle(scene, 60u);
            later = scope.Delta().frame;
        }
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        std::cout << "  " << name << " from rest on the window host: first frame presents " << first.presents << " (" << first.presentsPartial
                  << " partial), invalidations " << first.invalidations << ", far control paints " << firstFar << "; later frames presents " << later.presents
                  << " (" << later.presentsPartial << " partial), far control paints " << farPaints.paints << '\n';
        if (first.presents == 0u || first.presents != first.presentsPartial)
            failures.push_back(std::string(name) + ": the first frame presents the whole window");
        if (firstFar != 0u || farPaints.paints != 0u)
            failures.push_back(std::string(name) + ": a frame of the motion paints a control far from the mover");
        Require(! static_cast<DxUi::WindowHost&>(scene.port->Controls()).DebugHasActiveAnimationSubscription(), "the landed motion asks for nothing again");
    };
    // A Button's hover fade, beside a far button.
    {
        Scene scene;
        scene.port = std::make_unique<WindowCatalogPort>();
        SetReducedMotion(scene, false);
        auto root         = std::make_unique<DxUi::Panel>();
        auto* const mover = root->AddChild<DxUi::Button>(L"Near");
        auto* const other = root->AddChild<DxUi::Button>(L"Far");
        mover->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
        other->SetBounds(D2D1::RectF(180.0f, 90.0f, 290.0f, 120.0f));
        scene.control = mover;
        scene.centre  = D2D1::Point2F(90.0f, 28.0f);
        scene.port->Controls().SetRoot(std::move(root));
        settle(scene, 61u);
        // Not a focus ring fade: a focus change itself repaints the whole view (ControlHost::SetFocusControl), with or without
        // motion.
        fromRest("Button hover fade", scene, *other, [&] { Hover(scene, true); });
    }
    // A TabControl's selection slide, beside a far button outside the tab control.
    {
        Scene scene;
        scene.port = std::make_unique<WindowCatalogPort>();
        SetReducedMotion(scene, false);
        auto root         = std::make_unique<DxUi::Panel>();
        auto* const tabs  = root->AddChild<DxUi::TabControl>();
        auto* const other = root->AddChild<DxUi::Button>(L"Far");
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"A longer title"));
        static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Six"));
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 290.0f, 70.0f));
        other->SetBounds(D2D1::RectF(180.0f, 90.0f, 290.0f, 120.0f));
        scene.control = tabs;
        scene.port->Controls().SetRoot(std::move(root));
        settle(scene, 61u);
        fromRest("TabControl selection slide", scene, *other, [&] { tabs->SetSelectedIndex(2u); });
    }
    for (const std::string& failure : failures)
        std::cout << "  FAIL " << failure << '\n';
    Require(failures.empty(), "a motion begun from rest on a window host repaints the mover only, on its first frame as on the later ones");
}

void TestButtonReducedMotionSnapsInteractionAnimation()
{
    using namespace DxUi;

    ThemePalette theme  = MakeAnimatedTestThemePalette(true);
    theme.reducedMotion = true;

    WindowHost host;

    EnableMotionForTest(host);
    host.SetTheme(theme);

    // Attached (W5.4 review M2): a button without a host lands every change anyway, so only an attached one proves that
    // reduced motion lands it.
    auto root             = std::make_unique<Panel>();
    ExposedButton& button = *root->AddChild<ExposedButton>(L"Apply");
    button.SetBounds(D2D1::RectF(0.0f, 0.0f, 96.0f, 32.0f));
    host.SetRoot(std::move(root));
    // W5.4: painted, so only reduced motion can land the hover (a state set before a first paint lands anyway).
    MarkPaintedForTest(button);
    host.DebugSetAnimationClockForTest(1'000'000u);
    button.OnHoverChanged(host, true);
    RequireFloatNear(button.DebugGetHoverAnimationProgress(), 1.0f, 0.0001f, "reduced-motion button hover snaps directly to the target progress");
    Require(! button.Tick(host, 1'000'000u), "reduced-motion button hover does not request animation ticks");

    button.OnFocusChanged(host, true);
    RequireFloatNear(button.DebugGetFocusAnimationProgress(), 1.0f, 0.0001f, "reduced-motion button focus snaps directly to the target progress");
    Require(! button.Tick(host, 1'000'080u), "reduced-motion button focus does not request animation ticks");

    // The control: with motion allowed, the same attached button moves (it does not land at once).
    theme.reducedMotion = false;
    host.SetTheme(theme);
    button.OnHoverChanged(host, false);
    RequireFloatNear(button.DebugGetHoverAnimationProgress(), 1.0f, 0.0001f, "with motion the attached button's hover starts where it was");
    Require(button.Tick(host, 1'000'070u), "with motion the attached button's hover asks for frames");
    host.DebugSetAnimationClockForTest(std::nullopt);
}

[[nodiscard]] DxUi::ThemePalette MakeReducedThemeForTest(DxUi::MotionMode form)
{
    DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(true);
    theme.reducedMotion      = true;
    theme.reducedMotionForm  = form;
    return theme;
}

// A Button on a windowless host at a held clock, painted, its discovery tick done: nothing is asked of the host.
struct ReduceFormScene final
{
    static constexpr uint64_t kStartMs = 1'000'000u;
    DxUi::WindowHost host;
    ExposedButton* button = nullptr;

    explicit ReduceFormScene(const DxUi::ThemePalette& theme)
    {
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        button    = root->AddChild<ExposedButton>(L"Apply");
        button->SetBounds(D2D1::RectF(0.0f, 0.0f, 96.0f, 32.0f));
        host.SetRoot(std::move(root));
        MarkPaintedForTest(*button);
        host.DebugSetAnimationClockForTest(kStartMs);
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs));
        Require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "the scene is at rest");
    }
    ReduceFormScene(const ReduceFormScene&)            = delete;
    ReduceFormScene& operator=(const ReduceFormScene&) = delete;
    ReduceFormScene(ReduceFormScene&&)                 = delete;
    ReduceFormScene& operator=(ReduceFormScene&&)      = delete;
    ~ReduceFormScene()
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
};

// Under MotionMode::Reduce a Button hover, a color in place, fades as with full motion; under Remove it lands at once.
void TestButtonHoverFadesUnderReduce()
{
    using namespace DxUi;
    const auto run = [](const ThemePalette& theme)
    {
        ReduceFormScene scene(theme);
        scene.button->OnHoverChanged(scene.host, true);
        std::array<float, 40u> shown{};
        for (size_t step = 0u; step < shown.size(); ++step)
        {
            shown[step]           = scene.button->DebugGetHoverAnimationProgress();
            const uint64_t tickMs = ReduceFormScene::kStartMs + 8u * (step + 1u);
            scene.host.DebugSetAnimationClockForTest(tickMs);
            static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        }
        Require(scene.host.DebugGetFrameScheduleWakeForTest().kind == 0u, "the hover landed and asks for no frame");
        return shown;
    };
    const auto full   = run(MakeAnimatedTestThemePalette(true));
    const auto reduce = run(MakeReducedThemeForTest(MotionMode::Reduce));
    const auto remove = run(MakeReducedThemeForTest(MotionMode::Remove));
    Require(reduce == full, "a button hover under reduce fades as with full motion, frame by frame");
    Require(reduce[1u] < 1.0f && reduce.back() == 1.0f, "it is in between after one frame and lands");
    Require(remove.front() == 1.0f, "under remove it is at its target at once");
}

void TestOpacityFadesUnderReduce()
{
    using namespace DxUi;
    for (const PropertyMotion motion : {PropertyMotion::CurveFade, PropertyMotion::SpringSpatial}) // judged by what it moves
    {
        ReduceFormScene scene(MakeReducedThemeForTest(MotionMode::Reduce));
        scene.button->SetOpacity(0.5f, motion);
        Require(RenderEffectsAccess::Current(*scene.button).opacity == 1.0f, "an opacity set under reduce starts where it was");
        Require(scene.host.DebugGetFrameScheduleWakeForTest().kind != 0u, "and asks for its frames");
        uint64_t tickMs = ReduceFormScene::kStartMs + 32u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        const float shown = RenderEffectsAccess::Current(*scene.button).opacity;
        Require(shown < 1.0f && shown > 0.5f, "32 ms later it is in between");
        tickMs += 2'000u;
        scene.host.DebugSetAnimationClockForTest(tickMs);
        static_cast<void>(scene.host.DebugAnimationTickForTest(tickMs));
        Require(RenderEffectsAccess::Current(*scene.button).opacity == 0.5f && scene.host.DebugGetFrameScheduleWakeForTest().kind == 0u,
                "then it is on its target and asks for nothing");
    }
}

void TestRenderTransformAndClipLandAtOnceUnderReduce()
{
    using namespace DxUi;
    for (const PropertyMotion motion : {PropertyMotion::CurveFade, PropertyMotion::SpringMicro})
    {
        ReduceFormScene scene(MakeReducedThemeForTest(MotionMode::Reduce));
        scene.button->SetClip(D2D1::RectF(0.0f, 0.0f, 90.0f, 30.0f));
        static_cast<void>(scene.host.DebugAnimationTickForTest(ReduceFormScene::kStartMs));
        scene.button->SetRenderTransform(D2D1::Matrix3x2F::Translation(40.0f, 0.0f), motion);
        Require(RenderEffectsAccess::Current(*scene.button).matrix._31 == 40.0f, "a transform set under reduce is at its target at once");
        const float left = RenderEffectsAccess::Current(*scene.button).clipRect.rect.left;
        scene.button->SetClip(D2D1::RectF(10.0f, 0.0f, 90.0f, 30.0f), motion);
        Require(RenderEffectsAccess::Current(*scene.button).clipRect.rect.left == left + 10.0f, "and so is a clip");
        Require(scene.host.DebugGetFrameScheduleWakeForTest().kind == 0u, "and nothing asks for a frame, whatever the token");
    }
}

// Exposes the hover of a Toggle, whose hover wash and knob are two fields of one control.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // a control is neither copied nor moved
class ExposedToggle final : public DxUi::Toggle
{
public:
    using DxUi::Toggle::OnHoverChanged;
    using DxUi::Toggle::Toggle;
    // The hover of any control of the Button family, as the host reports it.
    static void Hover(DxUi::Button& button, DxUi::ControlHost& host)
    {
        (button.*(&ExposedToggle::OnHoverChanged))(host, true);
    }
};
#pragma warning(pop)

// A Toggle on a windowless host at a held clock, painted, its two fields read through the probe.
struct ToggleTurnScene final
{
    static constexpr uint64_t kStartMs = 1'000'000u;
    DxUi::WindowHost host;
    ExposedToggle* toggle = nullptr;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* previous = nullptr;

    explicit ToggleTurnScene(const DxUi::ThemePalette& theme)
    {
        host.SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        toggle    = root->AddChild<ExposedToggle>(L"Wi-Fi");
        toggle->SetBounds(D2D1::RectF(0.0f, 0.0f, 160.0f, 40.0f));
        host.SetRoot(std::move(root));
        MarkPaintedForTest(*toggle);
        host.DebugSetAnimationClockForTest(kStartMs);
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs));
        previous = DxUi::Detail::InstallMotionProbe(&probe);
    }
    ToggleTurnScene(const ToggleTurnScene&)            = delete;
    ToggleTurnScene& operator=(const ToggleTurnScene&) = delete;
    ToggleTurnScene(ToggleTurnScene&&)                 = delete;
    ToggleTurnScene& operator=(ToggleTurnScene&&)      = delete;
    ~ToggleTurnScene()
    {
        DxUi::Detail::InstallMotionProbe(previous);
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
    void Change()
    {
        toggle->OnHoverChanged(host, true);
        toggle->SetChecked(true);
    }
    // Ticks at `offsetMs`, and returns whether the host asks for more.
    bool Tick(uint64_t offsetMs)
    {
        host.DebugSetAnimationClockForTest(kStartMs + offsetMs);
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs + offsetMs));
        return Asks();
    }
    [[nodiscard]] bool Asks() const
    {
        return host.DebugGetFrameScheduleWakeForTest().kind != 0u;
    }
    // Whether the field that started under `token` still moves.
    [[nodiscard]] bool Moves(DxUi::Detail::MotionToken token) const noexcept
    {
        for (size_t index = 0u; index < probe.count; ++index)
            if (const auto& start = probe.starts[index]; ! start.landed && start.token == token && start.scalar && ! start.scalar->IsAtRest())
                return true;
        return false;
    }
};

// One state change of a Toggle moves its hover wash and its checked look: under Reduce both fade, the checked one on the washes'
// token, and nothing moves on spring.control (TestCheckedColorsFadeWhileTheirMarksLandUnderReduce reads the knob's place).
void TestToggleWashAndCheckedColorsFadeUnderReduce()
{
    using namespace DxUi;
    using Detail::MotionToken;
    ToggleTurnScene scene(MakeReducedThemeForTest(MotionMode::Reduce));
    scene.Change();
    Require(scene.probe.CountFor(*scene.toggle) == 2u && scene.probe.CountFor(*scene.toggle, true) == 0u, "both fields start and none lands");
    Require(scene.Moves(MotionToken::SpringMicro) && ! scene.Moves(MotionToken::SpringControl), "both fade, nothing moves as the knob does");
    Require(scene.Tick(16u) && scene.Moves(MotionToken::SpringMicro), "the fades are in flight a frame later");
    Require(! scene.Tick(2'000u) && ! scene.Moves(MotionToken::SpringMicro), "then they have landed and nothing is asked");
}

// A Toggle, a RadioButton, a Button and a Slider on a native window (off-screen, never activated, WARP) at a held clock. The
// hover or press wash of each carries a size or a place beside its colors; what a frame paints of both is read from its pixels.
struct PaintedWashScene final
{
    static constexpr uint64_t kStartMs = 1'000'000u;
    // One frame: the size or the place its wash carries (a diameter or the text's middle, DIP) and a color of that wash, per
    // control in the order of kNames.
    struct Frame final
    {
        std::array<float, 4u> carried{};
        std::array<float, 4u> color{};
        float thumbColor = 0.0f; // the Slider's inner thumb, whose color is not the chrome disc's
    };
    static constexpr std::array<const char*, 4u> kNames{"the Toggle's knob", "the RadioButton's dot", "the Button's text", "the Slider's thumb"};

    AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    ExposedToggle* toggle    = nullptr;
    DxUi::RadioButton* radio = nullptr;
    DxUi::Button* button     = nullptr;
    DxUi::Slider* slider     = nullptr;

    // `theme` with plain colors: each mark stands out from its ground, and a wash moves its color far enough to read.
    [[nodiscard]] static DxUi::ThemePalette Plain(DxUi::ThemePalette theme)
    {
        theme.accent        = D2D1::ColorF(1.0f, 1.0f, 1.0f);
        theme.accentHover   = D2D1::ColorF(1.0f, 1.0f, 0.5f);
        theme.accentPressed = D2D1::ColorF(1.0f, 0.7f, 0.2f);
        theme.hoverFill = theme.pressedFill = D2D1::ColorF(1.0f, 1.0f, 1.0f);
        return theme;
    }
    explicit PaintedWashScene(const DxUi::ThemePalette& theme)
    {
        using namespace DxUi;
        WindowHost& host = window.Host();
        host.SetTheme(Plain(theme));
        auto root = std::make_unique<Panel>();
        toggle    = root->AddChild<ExposedToggle>(L"T");
        radio     = root->AddChild<RadioButton>(L"R");
        button    = root->AddChild<Button>(L"HHH");
        slider    = root->AddChild<Slider>();
        toggle->SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 50.0f));
        radio->SetBounds(D2D1::RectF(10.0f, 60.0f, 210.0f, 100.0f));
        button->SetBounds(D2D1::RectF(10.0f, 110.0f, 110.0f, 150.0f));
        slider->SetBounds(D2D1::RectF(120.0f, 105.0f, 280.0f, 153.0f));
        radio->SetChecked(true);
        slider->SetValue(50.0);
        host.SetRoot(std::move(root));
        Require(TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{640, 400}), "the scene is shown off-screen without activation");
        host.DebugSetAnimationClockForTest(kStartMs);
        host.DebugSetAnimationClockOwnsWakesForTest(true);
        window.PumpMessages();
        static_cast<void>(Capture());
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs));
    }
    PaintedWashScene(const PaintedWashScene&)            = delete;
    PaintedWashScene& operator=(const PaintedWashScene&) = delete;
    PaintedWashScene(PaintedWashScene&&)                 = delete;
    PaintedWashScene& operator=(PaintedWashScene&&)      = delete;
    ~PaintedWashScene()
    {
        window.Host().DebugSetAnimationClockForTest(std::nullopt);
    }
    // The wash: the press of the three buttons, or the hover of every control.
    void Wash(bool press)
    {
        DxUi::WindowHost& host = window.Host();
        if (press)
        {
            toggle->SetPressedVisual(true);
            radio->SetPressedVisual(true);
            button->SetPressedVisual(true);
            return;
        }
        ExposedToggle::Hover(*toggle, host);
        ExposedToggle::Hover(*radio, host);
        ExposedToggle::Hover(*button, host);
        slider->OnHoverChanged(host, true);
    }
    void Tick(uint64_t offsetMs)
    {
        window.Host().DebugSetAnimationClockForTest(kStartMs + offsetMs);
        static_cast<void>(window.Host().DebugAnimationTickForTest(kStartMs + offsetMs));
    }
    // The sum of the channels of the pixel at (x, y), DIP.
    [[nodiscard]] float Level(const DxUi::WindowHostBitmapCapture& capture, float x, float y)
    {
        return PixelLevel(
            capture, static_cast<size_t>(std::lround(window.Host().DipsToPixels(x))), static_cast<size_t>(std::lround(window.Host().DipsToPixels(y))));
    }
    [[nodiscard]] static float PixelLevel(const DxUi::WindowHostBitmapCapture& capture, size_t x, size_t y)
    {
        Require(x < capture.widthPx && y < capture.heightPx, "the pixel is inside the captured surface");
        const size_t offset = (y * capture.widthPx + x) * 4u;
        return static_cast<float>(capture.bgraPixels[offset]) + static_cast<float>(capture.bgraPixels[offset + 1u]) +
               static_cast<float>(capture.bgraPixels[offset + 2u]);
    }
    // The diameter, DIP, of the disc centred on `centre` over the plain ground `groundX` to its right: what each pixel of the
    // row through its middle has of the disc's color, summed.
    [[nodiscard]] float Diameter(const DxUi::WindowHostBitmapCapture& capture, D2D1_POINT_2F centre, float reach, float groundX)
    {
        const float ground = Level(capture, centre.x + groundX, centre.y);
        const float disc   = Level(capture, centre.x, centre.y) - ground;
        Require(std::fabs(disc) > 90.0f, "the disc stands out from its ground");
        const auto first = static_cast<size_t>(std::lround(window.Host().DipsToPixels(centre.x - reach)));
        const auto last  = static_cast<size_t>(std::lround(window.Host().DipsToPixels(centre.x + reach)));
        const auto row   = static_cast<size_t>(std::lround(window.Host().DipsToPixels(centre.y)));
        float covered    = 0.0f;
        for (size_t x = first; x < last; ++x)
            covered += std::clamp((PixelLevel(capture, x, row) - ground) / disc, 0.0f, 1.0f);
        return covered / window.Host().DipsToPixels(1.0f);
    }
    // The middle, DIP, of the button's text across the button, each column weighed by the ink it has over the fill (across: a
    // baseline is put on whole pixels, which would hide a part of the offset).
    [[nodiscard]] float TextMiddle(const DxUi::WindowHostBitmapCapture& capture)
    {
        const D2D1_RECT_F bounds = button->GetBounds();
        const auto pixel         = [&](float dip) { return static_cast<size_t>(std::lround(window.Host().DipsToPixels(dip))); };
        const float ground       = Level(capture, bounds.left + 6.0f, (bounds.top + bounds.bottom) * 0.5f);
        float ink                = 0.0f;
        float moment             = 0.0f;
        for (size_t y = pixel(bounds.top + 6.0f); y < pixel(bounds.bottom - 6.0f); ++y)
            for (size_t x = pixel(bounds.left + 6.0f); x < pixel(bounds.right - 6.0f); ++x)
            {
                const float weight = std::fabs(PixelLevel(capture, x, y) - ground);
                ink += weight;
                moment += weight * static_cast<float>(x);
            }
        Require(ink > 0.0f, "the button paints its text");
        return moment / ink / window.Host().DipsToPixels(1.0f);
    }
    [[nodiscard]] Frame Capture()
    {
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "the frame is painted");
        const D2D1_RECT_F knob       = toggle->GetLayoutMetrics().knobRect;
        const D2D1_RECT_F thumb      = slider->DebugGetThumbRect();
        const D2D1_RECT_F press      = button->GetBounds();
        const D2D1_POINT_2F knobAt   = D2D1::Point2F((knob.left + knob.right) * 0.5f, (knob.top + knob.bottom) * 0.5f);
        const D2D1_POINT_2F thumbAt  = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
        const D2D1_POINT_2F circleAt = D2D1::Point2F(27.0f, 80.0f); // 10 + 1 + 6 + half the 20 DIP circle
        Frame frame;
        frame.carried = {
            Diameter(capture, knobAt, 8.5f, 12.0f), Diameter(capture, circleAt, 7.0f, 8.0f), TextMiddle(capture), Diameter(capture, thumbAt, 11.0f, 11.0f)};
        frame.color      = {Level(capture, 130.0f, 30.0f),
                            Level(capture, 200.0f, 80.0f),
                            Level(capture, press.left + 6.0f, (press.top + press.bottom) * 0.5f),
                            Level(capture, thumbAt.x + 11.0f, thumbAt.y)};
        frame.thumbColor = Level(capture, thumbAt.x, thumbAt.y);
        return frame;
    }
};

// Under Reduce a frame in the middle of a wash paints its colors between their ends and the size or the place the same wash
// carries at its end.
void TestWashSizesLandWhileColorsFadeUnderReduce()
{
    size_t failed = 0u;
    for (const bool press : {false, true})
    {
        PaintedWashScene scene(MakeReducedThemeForTest(DxUi::MotionMode::Reduce));
        const PaintedWashScene::Frame start = scene.Capture();
        scene.Wash(press);
        scene.Tick(16u);
        const PaintedWashScene::Frame middle = scene.Capture();
        scene.Tick(2'000u);
        const PaintedWashScene::Frame end = scene.Capture();
        for (size_t index = 0u; index < PaintedWashScene::kNames.size(); ++index)
        {
            if (press && index == 3u)
                continue; // the Slider's press is a drag: the control motion catalog runs it
            const bool carries = std::fabs(end.carried[index] - start.carried[index]) > 0.5f; // the hover moves no Button text
            const bool fades   = middle.color[index] != start.color[index] && middle.color[index] != end.color[index] &&
                                 (middle.color[index] > start.color[index]) == (end.color[index] > middle.color[index]);
            const bool lands   = std::fabs(middle.carried[index] - end.carried[index]) < 0.1f;
            const bool held    = fades && lands && carries == (press || index != 2u);
            failed += held ? 0u : 1u;
            std::cout << "  " << (press ? "press" : "hover") << ", " << PaintedWashScene::kNames[index] << ": " << start.carried[index] << ", "
                      << middle.carried[index] << ", " << end.carried[index] << " DIP; its wash " << start.color[index] << ", " << middle.color[index] << ", "
                      << end.color[index] << (held ? "\n" : " FAILED\n");
        }
        if (! press)
        {
            const bool fades = middle.thumbColor < start.thumbColor - 3.0f && middle.thumbColor > end.thumbColor + 3.0f;
            failed += fades ? 0u : 1u;
            std::cout << "  hover, the Slider's inner thumb: " << start.thumbColor << ", " << middle.thumbColor << ", " << end.thumbColor
                      << (fades ? "\n" : " FAILED\n");
        }
    }
    Require(failed == 0u, "under reduce a frame in the middle of a wash paints its size at its end and its color in between");
}

// A Slider on a windowless host at a held clock, painted: the rectangles its paint draws the thumb and the touch halo in.
struct SliderSizeScene final
{
    static constexpr uint64_t kStartMs = 1'000'000u;
    enum class Change : uint8_t
    {
        Hover,
        MousePress,
        TouchPress,
        TouchRelease,
    };
    static constexpr std::array<const char*, 4u> kNames{"hover", "mouse press", "touch press", "touch release"};
    // Of a frame: the diameters, DIP, and the level of the colors (0 at rest, 1 hovered or pressed, as the control reports it).
    struct Frame final
    {
        float thumb = 0.0f;
        float halo  = 0.0f;
        float hover = 0.0f;
        float press = 0.0f;
        float touch = 0.0f;
    };
    DxUi::WindowHost host;
    DxUi::Slider* slider = nullptr;

    explicit SliderSizeScene(const DxUi::ThemePalette& theme)
    {
        using namespace DxUi;
        host.SetTheme(theme);
        auto root = std::make_unique<Panel>();
        slider    = root->AddChild<Slider>();
        slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
        slider->SetValue(50.0);
        host.SetRoot(std::move(root));
        MarkPaintedForTest(*slider);
        Tick(0u);
    }
    SliderSizeScene(const SliderSizeScene&)            = delete;
    SliderSizeScene& operator=(const SliderSizeScene&) = delete;
    SliderSizeScene(SliderSizeScene&&)                 = delete;
    SliderSizeScene& operator=(SliderSizeScene&&)      = delete;
    ~SliderSizeScene()
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
    // Ticks at `offsetMs`; whether the host asks for more.
    bool Tick(uint64_t offsetMs)
    {
        host.DebugSetAnimationClockForTest(kStartMs + offsetMs);
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs + offsetMs));
        return host.DebugGetFrameScheduleWakeForTest().kind != 0u;
    }
    void Make(Change change)
    {
        const D2D1_RECT_F thumb    = slider->DebugGetThumbRect();
        const D2D1_POINT_2F centre = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
        if (change == Change::Hover)
        {
            slider->OnHoverChanged(host, true);
            return;
        }
        host.DebugSetPointerDevice(change == Change::MousePress ? DxUi::PointerDevice::Mouse : DxUi::PointerDevice::Touch);
        if (change == Change::TouchRelease)
            Require(slider->OnMouseUp(host, centre, false, 0), "the touch drag ends");
        else
            Require(slider->OnMouseDown(host, centre, false, 0), "a press grabs the thumb");
    }
    [[nodiscard]] Frame Read() const
    {
        const auto width = [](const D2D1_RECT_F& rect) { return rect.right - rect.left; };
        return Frame{width(slider->DebugGetThumbRect()),
                     width(slider->DebugGetTouchHaloRect()),
                     slider->DebugGetHoverAnimationProgress(),
                     slider->DebugGetPressAnimationProgress(),
                     slider->DebugGetTouchHaloProgress()};
    }
};

// The theme turns to Remove with a wash in flight and a frame is painted before the next tick lands it: the sizes the wash
// carries are at their end in that frame, so none goes back from it after a turn from Reduce; the colors are where they were, and
// the tick lands them.
void TestThemeTurnToRemoveNeverTakesAWashSizeBackFromItsEnd()
{
    using DxUi::MotionMode;
    size_t failed = 0u;
    for (const bool reduce : {true, false})
    {
        const DxUi::ThemePalette from = reduce ? MakeReducedThemeForTest(MotionMode::Reduce) : MakeAnimatedTestThemePalette(true);
        const char* const turn        = reduce ? "Reduce to Remove, " : "Full to Remove, ";
        for (const bool press : {false, true})
        {
            PaintedWashScene scene(from);
            const PaintedWashScene::Frame start = scene.Capture();
            scene.Wash(press);
            scene.Tick(16u);
            const PaintedWashScene::Frame before = scene.Capture();
            scene.window.Host().SetTheme(PaintedWashScene::Plain(MakeReducedThemeForTest(MotionMode::Remove)));
            const PaintedWashScene::Frame turned = scene.Capture();
            scene.Tick(24u);
            const PaintedWashScene::Frame landed = scene.Capture();
            Require(scene.window.Host().DebugGetFrameScheduleWakeForTest().kind == 0u, "the tick after the turn lands the wash");
            for (size_t index = 0u; index < PaintedWashScene::kNames.size(); ++index)
            {
                if (press && index == 3u)
                    continue;                                                                        // the Slider's press is a drag: below
                const bool carries = std::fabs(landed.carried[index] - start.carried[index]) > 0.5f; // the hover moves no Button text
                const bool ended   = std::fabs(before.carried[index] - landed.carried[index]) < 0.1f;
                const bool colors  = turned.color[index] == before.color[index] && turned.color[index] != landed.color[index];
                const bool held    = carries == (press || index != 2u) && ended == (reduce || ! carries) &&
                                     std::fabs(turned.carried[index] - landed.carried[index]) < 0.1f && colors;
                failed += held ? 0u : 1u;
                std::cout << "  " << turn << (press ? "press" : "hover") << ", " << PaintedWashScene::kNames[index] << ": " << before.carried[index] << ", "
                          << turned.carried[index] << " after the turn, " << landed.carried[index] << " landed; its wash " << before.color[index] << ", "
                          << turned.color[index] << ", " << landed.color[index] << (held ? "\n" : " FAILED\n");
            }
        }
        using Change = SliderSizeScene::Change;
        for (const Change change : {Change::Hover, Change::MousePress, Change::TouchPress, Change::TouchRelease})
        {
            SliderSizeScene scene(from);
            if (change == Change::TouchRelease)
            {
                scene.Make(Change::TouchPress);
                Require(! scene.Tick(2'000u), "the touch press has landed before its release");
            }
            const uint64_t atMs = change == Change::TouchRelease ? 2'000u : 0u;
            scene.Make(change);
            Require(scene.Tick(atMs + 16u), "the slider's wash is in flight when the theme turns");
            const SliderSizeScene::Frame before = scene.Read();
            scene.host.SetTheme(MakeReducedThemeForTest(MotionMode::Remove));
            const SliderSizeScene::Frame turned = scene.Read();
            const bool asks                     = scene.Tick(atMs + 24u);
            const SliderSizeScene::Frame landed = scene.Read();
            const auto isNear                   = [](float left, float right) { return std::fabs(left - right) < 0.01f; };
            const bool held                     = isNear(turned.thumb, landed.thumb) && isNear(turned.halo, landed.halo) && ! asks &&
                                                  (! reduce || (isNear(before.thumb, landed.thumb) && isNear(before.halo, landed.halo))) &&
                                                  (reduce || ! isNear(before.thumb, landed.thumb) || ! isNear(before.halo, landed.halo));
            failed += held ? 0u : 1u;
            std::cout << "  " << turn << "the Slider's " << SliderSizeScene::kNames[static_cast<size_t>(change)] << ": thumb " << before.thumb << ", "
                      << turned.thumb << ", " << landed.thumb << "; halo " << before.halo << ", " << turned.halo << ", " << landed.halo
                      << (held ? "\n" : " FAILED\n");
        }
    }
    Require(failed == 0u, "a size a wash carries is at its end from the turn to remove on, and its color lands with the next tick");
}

// Under Reduce the thumb and the touch halo have the size of a hover, a mouse press, a touch press and its release from the instant
// of the change, while the level of the colors fades; in High Contrast, which fades none, the level lands with them.
void TestSliderSizesLandWhileColorsFadeUnderReduce()
{
    using Change = SliderSizeScene::Change;
    struct Case final
    {
        Change change;
        float thumb;
        float halo;
    };
    size_t failed = 0u;
    for (const char* const name : {"Light", "Dark", "High Contrast"})
        for (const Case& expected : {Case{Change::Hover, 20.0f, 24.0f},
                                     Case{Change::MousePress, 16.0f, 24.0f},
                                     Case{Change::TouchPress, 16.0f, 48.0f},
                                     Case{Change::TouchRelease, 14.0f, 24.0f}})
        {
            DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(std::string_view(name) == "Dark");
            theme.highContrast       = std::string_view(name) == "High Contrast";
            theme.reducedMotion      = true;
            theme.reducedMotionForm  = DxUi::MotionMode::Reduce;
            SliderSizeScene scene(theme);
            const bool release = expected.change == Change::TouchRelease;
            if (release)
            {
                scene.Make(Change::TouchPress);
                Require(! scene.Tick(2'000u), "the touch press has landed before its release");
            }
            const uint64_t atMs = release ? 2'000u : 0u;
            const auto sized    = [&](const SliderSizeScene::Frame& frame)
            { return std::fabs(frame.thumb - expected.thumb) < 0.01f && std::fabs(frame.halo - expected.halo) < 0.01f; };
            // The colors' whole way: every stretch of the level, summed.
            const auto level = [](const SliderSizeScene::Frame& frame) { return frame.hover + frame.press + frame.touch; };
            const float from = level(scene.Read());
            scene.Make(expected.change);
            const SliderSizeScene::Frame first  = scene.Read();
            const bool asks                     = scene.Tick(atMs + 16u);
            const SliderSizeScene::Frame middle = scene.Read();
            const bool asksOn                   = scene.Tick(atMs + 2'000u);
            const SliderSizeScene::Frame end    = scene.Read();
            const bool between = release ? level(middle) < from && level(middle) > level(end) : level(middle) > from && level(middle) < level(end);
            const bool colors  = theme.highContrast ? ! asks && level(first) == level(end) : asks && level(first) == from && between;
            const bool held    = sized(first) && sized(middle) && sized(end) && colors && ! asksOn && level(end) != from;
            failed += held ? 0u : 1u;
            std::cout << "  " << name << ", " << SliderSizeScene::kNames[static_cast<size_t>(expected.change)] << ": thumb " << first.thumb << ", "
                      << middle.thumb << ", " << end.thumb << "; halo " << first.halo << ", " << middle.halo << ", " << end.halo << "; colors " << from << ", "
                      << level(first) << ", " << level(middle) << ", " << level(end) << (held ? "\n" : " FAILED\n");
        }
    Require(failed == 0u, "under reduce the slider's sizes are at their end from the instant of a change and its colors fade");
}

// The theme turns to Remove with a RadioButton hovered and checked at the same time: its dot, which grows with both, is no
// smaller after the turn.
void TestThemeTurnToRemoveKeepsAGrowingDotAtLeastAsLarge()
{
    // A white dot on a black circle, checked or not.
    const auto plain = [](DxUi::ThemePalette theme)
    {
        theme.inputFill = theme.selectionFill = D2D1::ColorF(0.0f, 0.0f, 0.0f);
        theme.selectionText                   = D2D1::ColorF(1.0f, 1.0f, 1.0f);
        return theme;
    };
    size_t failed = 0u;
    for (const uint64_t atMs : {56u, 64u, 72u, 80u, 96u, 112u})
    {
        PaintedWashScene scene(plain(MakeAnimatedTestThemePalette(true)));
        scene.radio->SetChecked(false);
        scene.Tick(1'000u);
        scene.radio->SetChecked(true);
        ExposedToggle::Hover(*scene.radio, scene.window.Host());
        scene.Tick(1'000u + atMs);
        const float before = scene.Capture().carried[1];
        scene.window.Host().SetTheme(plain(PaintedWashScene::Plain(MakeReducedThemeForTest(DxUi::MotionMode::Remove))));
        const float turned = scene.Capture().carried[1];
        const bool held    = turned >= before - 0.02f;
        failed += held ? 0u : 1u;
        std::cout << "  at " << atMs << " ms: " << before << " DIP, " << turned << " after the turn" << (held ? "\n" : " FAILED\n");
    }
    Require(failed == 0u, "a turn to remove takes no size from a dot that grows");
}

// A Button hover in flight when the theme turns to Remove: it shows what it showed until the next tick, which lands it and asks
// for nothing more. (A guard: it held before the Slider's and the checked colors faded under Reduce.)
void TestButtonHoverInFlightLandsWhenTheThemeTurnsToRemove()
{
    using namespace DxUi;
    ReduceFormScene scene(MakeAnimatedTestThemePalette(true));
    uint64_t invalidations = 0u;
    const auto tick        = [&](uint64_t offsetMs)
    {
        const Detail::WorkCounterScope work;
        scene.host.DebugSetAnimationClockForTest(ReduceFormScene::kStartMs + offsetMs);
        const bool more = scene.host.DebugAnimationTickForTest(ReduceFormScene::kStartMs + offsetMs);
        invalidations   = work.Delta().frame.invalidations;
        return more;
    };
    const auto shown    = [&] { return scene.button->DebugGetHoverAnimationProgress(); };
    const auto wakeKind = [&] { return static_cast<unsigned>(scene.host.DebugGetFrameScheduleWakeForTest().kind); };
    scene.button->OnHoverChanged(scene.host, true);
    Require(tick(40u), "with full motion the hover asks for its next frame");
    const float inFlight = shown();
    Require(inFlight > 0.0f && inFlight < 1.0f, "the hover is in flight when the theme changes");
    scene.host.SetTheme(MakeReducedThemeForTest(MotionMode::Remove));
    Require(shown() == inFlight, "under remove the hover shows what it showed until the next tick");
    Require(wakeKind() == 1u, "and that tick is the next frame's");
    const bool more = tick(48u);
    Require(shown() == 1.0f, "the next tick lands the hover");
    Require(! more && wakeKind() == 0u, "and asks for nothing more");
    Require(invalidations != 0u, "the landing repaints the button");
    static_cast<void>(tick(56u));
    Require(shown() == 1.0f && invalidations == 0u, "one more tick changes nothing");
}

// The theme turns from one mode to another with a fade and a movement in flight (the hover wash and the knob of a Toggle).
void TestThemeTurnsBetweenTheMotionForms()
{
    using namespace DxUi;
    using Detail::MotionToken;
    const ThemePalette full   = MakeAnimatedTestThemePalette(true);
    const ThemePalette reduce = MakeReducedThemeForTest(MotionMode::Reduce);
    const ThemePalette remove = MakeReducedThemeForTest(MotionMode::Remove);
    {
        ToggleTurnScene scene(full);
        scene.Change();
        static_cast<void>(scene.Tick(16u));
        Require(scene.Moves(MotionToken::SpringMicro) && scene.Moves(MotionToken::SpringControl), "with full motion both are in flight");
        scene.host.SetTheme(reduce);
        const bool more = scene.Tick(24u);
        Require(! scene.Moves(MotionToken::SpringControl), "Full to Reduce: the next tick lands the movement");
        Require(more && scene.Moves(MotionToken::SpringMicro), "Full to Reduce: the fade goes on");
        scene.host.SetTheme(full);
        Require(scene.Tick(32u) && scene.Moves(MotionToken::SpringMicro) && ! scene.Moves(MotionToken::SpringControl),
                "Reduce to Full: the fade in flight goes on and the landed movement stays");
        scene.host.SetTheme(reduce);
        scene.host.SetTheme(remove);
        Require(! scene.Tick(40u) && ! scene.Moves(MotionToken::SpringMicro), "Reduce to Remove: the next tick lands the fade");
        scene.probe.Clear();
        scene.host.SetTheme(reduce);
        static_cast<void>(scene.Tick(48u));
        Require(scene.probe.count == 0u && ! scene.Tick(56u), "Remove to Reduce: nothing starts");
    }
    // A Slider's thumb size and chrome color share one field: a turn to Reduce puts the size at its end and the color fades on.
    {
        WindowHost host;
        host.SetTheme(full);
        auto root    = std::make_unique<Panel>();
        auto* slider = root->AddChild<Slider>();
        slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
        host.SetRoot(std::move(root));
        MarkPaintedForTest(*slider);
        const auto restore = wil::scope_exit([&] { host.DebugSetAnimationClockForTest(std::nullopt); });
        const auto tick    = [&](uint64_t tickMs)
        {
            host.DebugSetAnimationClockForTest(tickMs);
            static_cast<void>(host.DebugAnimationTickForTest(tickMs));
        };
        tick(1'000'000u);
        slider->OnHoverChanged(host, true);
        tick(1'000'016u);
        const float growing = slider->DebugGetHoverAnimationProgress();
        const auto diameter = [&] { return slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left; };
        const auto asks     = [&] { return host.DebugGetFrameScheduleWakeForTest().kind != 0u; };
        Require(growing > 0.0f && growing < 1.0f && diameter() > 14.1f && diameter() < 19.9f, "with full motion the thumb is growing");
        host.SetTheme(reduce);
        RequireFloatNear(diameter(), 20.0f, 0.01f, "Full to Reduce: the thumb has its size");
        tick(1'000'024u);
        const float fading = slider->DebugGetHoverAnimationProgress();
        Require(fading > growing && fading < 1.0f && asks(), "Full to Reduce: its color fades on");
        // High Contrast shows no color of that field: nothing fades and nothing is asked.
        ThemePalette highContrast = reduce;
        highContrast.highContrast = true;
        host.SetTheme(highContrast);
        tick(1'000'032u);
        Require(slider->DebugGetHoverAnimationProgress() == 1.0f && ! asks(), "High Contrast under reduce: the next tick lands the thumb");
        slider->OnHoverChanged(host, false);
        Require(slider->DebugGetHoverAnimationProgress() == 0.0f && ! asks(), "High Contrast under reduce: a thumb change lands at once and asks for no tick");
        RequireFloatNear(diameter(), 14.0f, 0.01f, "with its size");
    }
}

// The checked controls on a native window (off-screen, never activated, WARP) at a held clock: where a frame paints the Toggle's
// knob, how large the RadioButton's dot, how wide a Checkbox's mark and the dash of another, and the checked color of each.
struct PaintedCheckedScene final
{
    static constexpr uint64_t kStartMs = 1'000'000u;
    struct Frame final
    {
        std::array<float, 4u> placed{};
        std::array<float, 4u> color{};
    };
    static constexpr std::array<const char*, 4u> kNames{"the Toggle's knob", "the RadioButton's dot", "the Checkbox's mark", "the Checkbox's dash"};

    AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    DxUi::Toggle* toggle     = nullptr;
    DxUi::RadioButton* radio = nullptr;
    DxUi::Checkbox* checkbox = nullptr;
    DxUi::Checkbox* dashed   = nullptr;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* previous = nullptr;

    // `theme` with plain colors: white knobs, dots and marks; an unchecked ground is black, a checked one a dark blue.
    [[nodiscard]] static DxUi::ThemePalette Plain(DxUi::ThemePalette theme)
    {
        theme.inputFill = theme.inputBorder = theme.border = D2D1::ColorF(0.0f, 0.0f, 0.0f);
        theme.selectionFill                                = D2D1::ColorF(0.0f, 0.0f, 0.6f);
        theme.selectionText = theme.toggleKnobFill = theme.toggleKnobCheckedFill = D2D1::ColorF(1.0f, 1.0f, 1.0f);
        return theme;
    }
    PaintedCheckedScene(const DxUi::ThemePalette& theme, bool checked)
    {
        using namespace DxUi;
        WindowHost& host = window.Host();
        host.SetTheme(Plain(theme));
        auto root = std::make_unique<Panel>();
        toggle    = root->AddChild<Toggle>(L"T");
        radio     = root->AddChild<RadioButton>(L"R");
        checkbox  = root->AddChild<Checkbox>(L"C");
        dashed    = root->AddChild<Checkbox>(L"D");
        toggle->SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 50.0f));
        radio->SetBounds(D2D1::RectF(10.0f, 60.0f, 210.0f, 100.0f));
        checkbox->SetBounds(D2D1::RectF(10.0f, 110.0f, 210.0f, 150.0f));
        dashed->SetBounds(D2D1::RectF(220.0f, 10.0f, 300.0f, 50.0f));
        Check(checked);
        host.SetRoot(std::move(root));
        Require(TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{640, 400}), "the scene is shown off-screen without activation");
        host.DebugSetAnimationClockForTest(kStartMs - 2'000u);
        host.DebugSetAnimationClockOwnsWakesForTest(true);
        window.PumpMessages();
        static_cast<void>(Capture());
        // Hovered and settled: the checked dot is larger than the size an unchecked style carries.
        ExposedToggle::Hover(*radio, host);
        static_cast<void>(Tick(0u));
        previous = Detail::InstallMotionProbe(&probe);
    }
    PaintedCheckedScene(const PaintedCheckedScene&)            = delete;
    PaintedCheckedScene& operator=(const PaintedCheckedScene&) = delete;
    PaintedCheckedScene(PaintedCheckedScene&&)                 = delete;
    PaintedCheckedScene& operator=(PaintedCheckedScene&&)      = delete;
    ~PaintedCheckedScene()
    {
        DxUi::Detail::InstallMotionProbe(previous);
        window.Host().DebugSetAnimationClockForTest(std::nullopt);
    }
    void SetTheme(const DxUi::ThemePalette& theme)
    {
        window.Host().SetTheme(Plain(theme));
    }
    void Check(bool checked)
    {
        toggle->SetChecked(checked);
        radio->SetChecked(checked);
        checkbox->SetChecked(checked);
        dashed->SetIndeterminate(checked);
    }
    // Ticks at `offsetMs`; whether the host asks for more.
    bool Tick(uint64_t offsetMs)
    {
        window.Host().DebugSetAnimationClockForTest(kStartMs + offsetMs);
        static_cast<void>(window.Host().DebugAnimationTickForTest(kStartMs + offsetMs));
        return window.Host().DebugGetFrameScheduleWakeForTest().kind != 0u;
    }
    // What the pixels of a box have over the plain color of the pixel at `ground` (all DIP): the middle of the
    // columns that show at least a quarter of the strongest one, and the width, each column counted by its part of that one.
    struct Ink final
    {
        float middle = 0.0f;
        float width  = 0.0f;
    };
    [[nodiscard]] Ink InkIn(const DxUi::WindowHostBitmapCapture& capture, const D2D1_RECT_F& box, D2D1_POINT_2F ground)
    {
        const auto pixel  = [&](float dip) { return static_cast<size_t>(std::lround(window.Host().DipsToPixels(dip))); };
        const float plain = PaintedWashScene::PixelLevel(capture, pixel(ground.x), pixel(ground.y));
        std::vector<float> columns;
        for (size_t x = pixel(box.left); x < pixel(box.right); ++x)
        {
            float strongest = 0.0f;
            for (size_t y = pixel(box.top); y < pixel(box.bottom); ++y)
                strongest = (std::max)(strongest, std::fabs(PaintedWashScene::PixelLevel(capture, x, y) - plain));
            columns.push_back(strongest);
        }
        const float strongest = *std::ranges::max_element(columns);
        if (strongest < 30.0f)
            return Ink{};
        size_t first  = columns.size();
        size_t last   = 0u;
        float covered = 0.0f;
        for (size_t x = 0u; x < columns.size(); ++x)
        {
            covered += columns[x] / strongest;
            if (columns[x] >= strongest * 0.25f)
            {
                first = (std::min)(first, x);
                last  = x + 1u;
            }
        }
        const float scale = window.Host().DipsToPixels(1.0f);
        return Ink{box.left + static_cast<float>(first + last) * 0.5f / scale, covered / scale};
    }
    [[nodiscard]] Frame Capture()
    {
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "the frame is painted");
        const D2D1_RECT_F track = toggle->GetLayoutMetrics().trackRect;
        const float trackY      = (track.top + track.bottom) * 0.5f;
        const float trackX      = (track.left + track.right) * 0.5f;
        const auto level        = [&](float x, float y)
        {
            return PaintedWashScene::PixelLevel(
                capture, static_cast<size_t>(std::lround(window.Host().DipsToPixels(x))), static_cast<size_t>(std::lround(window.Host().DipsToPixels(y))));
        };
        // The circle's middle is at (27, 80), the boxes' at (25, 130) and (235, 30): 1 + 6 DIP in from the left edge, half the mark
        // further.
        Frame frame;
        frame.placed = {
            InkIn(capture, D2D1::RectF(track.left + 2.0f, trackY - 1.0f, track.right - 2.0f, trackY + 1.0f), D2D1::Point2F(trackX, trackY - 8.0f)).middle,
            InkIn(capture, D2D1::RectF(20.0f, 79.0f, 34.0f, 81.0f), D2D1::Point2F(27.0f, 72.5f)).width,
            InkIn(capture, D2D1::RectF(19.0f, 124.0f, 31.0f, 136.0f), D2D1::Point2F(19.0f, 124.0f)).width,
            InkIn(capture, D2D1::RectF(229.0f, 24.0f, 241.0f, 36.0f), D2D1::Point2F(229.0f, 24.0f)).width};
        frame.color = {level(trackX, trackY - 8.0f), level(27.0f, 72.5f), level(19.0f, 124.0f), level(229.0f, 24.0f)};
        return frame;
    }
};

// Under Reduce a checked change fades its colors; the knob, the dot and the mark are at their end from its first frame.
void TestCheckedColorsFadeWhileTheirMarksLandUnderReduce()
{
    size_t failed = 0u;
    for (const bool on : {true, false})
    {
        PaintedCheckedScene scene(MakeReducedThemeForTest(DxUi::MotionMode::Reduce), ! on);
        const PaintedCheckedScene::Frame start = scene.Capture();
        scene.Check(on);
        const PaintedCheckedScene::Frame first = scene.Capture(); // the frame at the change's own instant
        Require(scene.Tick(32u), "the fade asks for its frames");
        const PaintedCheckedScene::Frame middle = scene.Capture();
        Require(! scene.Tick(2'000u), "then it has landed and nothing is asked");
        const PaintedCheckedScene::Frame end = scene.Capture();
        for (size_t index = 0u; index < PaintedCheckedScene::kNames.size(); ++index)
        {
            // A pixel of an edge; the mark is a glyph and the dash a thin line, whose edges weigh a little more in a stronger color.
            const auto isNear  = [index](float left, float right) { return std::fabs(left - right) < (index >= 2u ? 1.5f : 0.7f); };
            const bool changes = std::fabs(end.placed[index] - start.placed[index]) > 5.0f;
            // From the first frame, whose grounds are still those before the change: the dot and the mark that come show their ink
            // there, in its final color, and nothing is left of those that leave.
            const bool lands = isNear(first.placed[index], end.placed[index]) && isNear(middle.placed[index], end.placed[index]);
            const bool fades = first.color[index] == start.color[index] && middle.color[index] != start.color[index] &&
                               middle.color[index] != end.color[index] &&
                               (middle.color[index] > start.color[index]) == (end.color[index] > middle.color[index]);
            const bool held  = changes && lands && fades;
            failed += held ? 0u : 1u;
            std::cout << "  " << (on ? "checked" : "unchecked") << ", " << PaintedCheckedScene::kNames[index] << ": " << start.placed[index] << ", "
                      << first.placed[index] << ", " << middle.placed[index] << ", " << end.placed[index] << " DIP; its ground " << start.color[index] << ", "
                      << first.color[index] << ", " << middle.color[index] << ", " << end.color[index] << (held ? "\n" : " FAILED\n");
        }
    }
    Require(failed == 0u, "under reduce a checked change fades its colors and shows the knob, the dot and the mark at their end");
}

// A mark, a dot and a dash that appear or leave under Reduce, in the default themes: the color of the ink's most covered pixel and
// of the ground beside it at five instants of the fade, and their contrast. What appears is new ink, not a color that changes in
// place: mixed from the color it would have on the unchecked ground, a dark mark on white became a white one on the accent, and
// nearly vanished half way.
void TestAMarkThatAppearsUnderReduceNeverDims()
{
    using namespace DxUi;
    using ControlMotionCatalog::CatalogTheme;
    static constexpr std::array<const char*, 3u> kThemes{"Light", "Dark", "High Contrast"};
    static constexpr std::array<const char*, 3u> kInks{"the Checkbox's mark", "the RadioButton's dot", "the Checkbox's dash"};
    static constexpr std::array<uint64_t, 6u> kAtMs{0u, 35u, 70u, 105u, 140u, 2'000u};
    static constexpr uint64_t kStartMs = 1'000'000u;
    size_t failed                      = 0u;
    for (size_t theme = 0u; theme < kThemes.size(); ++theme)
        for (size_t kind = 0u; kind < kInks.size(); ++kind)
            for (const bool comes : {true, false})
            {
                AttachedHostWindow window{WindowHost::PresentationMode::HwndSwapChain, true};
                WindowHost& host = window.Host();
                host.SetTheme(ControlMotionCatalog::MakeCatalogTheme(static_cast<CatalogTheme>(theme), true, MotionMode::Reduce));
                auto root          = std::make_unique<Panel>();
                Checkbox* box      = nullptr;
                RadioButton* radio = nullptr;
                if (kind == 1u)
                    radio = root->AddChild<RadioButton>(L"R");
                else
                    box = root->AddChild<Checkbox>(L"C");
                (radio ? static_cast<Control&>(*radio) : *box).SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 50.0f));
                const auto set = [&](bool on)
                {
                    if (radio)
                        radio->SetChecked(on);
                    else if (kind == 2u)
                        box->SetIndeterminate(on);
                    else
                        box->SetChecked(on);
                };
                set(! comes);
                host.SetRoot(std::move(root));
                Require(TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{640, 400}), "the scene is shown off-screen without activation");
                const auto restore = wil::scope_exit([&] { host.DebugSetAnimationClockForTest(std::nullopt); });
                host.DebugSetAnimationClockForTest(kStartMs);
                host.DebugSetAnimationClockOwnsWakesForTest(true);
                window.PumpMessages();
                std::array<WindowHostBitmapCapture, 7u> frames; // before the change, then at each instant
                Require(host.DebugCaptureBitmap(frames[0]), "the frame before the change is painted");
                static_cast<void>(host.DebugAnimationTickForTest(kStartMs));
                set(comes);
                for (size_t at = 0u; at < kAtMs.size(); ++at)
                {
                    host.DebugSetAnimationClockForTest(kStartMs + kAtMs[at]);
                    static_cast<void>(host.DebugAnimationTickForTest(kStartMs + kAtMs[at]));
                    Require(host.DebugCaptureBitmap(frames[at + 1u]), "a frame of the fade is painted");
                }
                // The ground's pixel: inside the box or the circle, away from the ink. The ink's: the one that differs most from it
                // in the frame that shows the ink at rest.
                const auto pixel                      = [&](float dip) { return static_cast<size_t>(std::lround(host.DipsToPixels(dip))); };
                const WindowHostBitmapCapture& atRest = comes ? frames.back() : frames.front();
                const size_t groundX                  = kind == 1u ? pixel(27.0f) : pixel(25.0f);
                const size_t groundY                  = kind == 1u ? pixel(23.0f) : pixel(23.5f);
                size_t inkX                           = 0u;
                size_t inkY                           = 0u;
                float strongest                       = -1.0f;
                const float ground                    = PaintedWashScene::PixelLevel(atRest, groundX, groundY);
                for (size_t y = pixel(25.0f); y < pixel(35.0f); ++y)
                    for (size_t x = pixel(20.0f); x < pixel(30.0f); ++x)
                        if (const float ink = std::fabs(PaintedWashScene::PixelLevel(atRest, x, y) - ground); ink > strongest)
                        {
                            strongest = ink;
                            inkX      = x;
                            inkY      = y;
                        }
                const auto luminance = [](const WindowHostBitmapCapture& capture, size_t x, size_t y)
                {
                    const size_t offset = (y * capture.widthPx + x) * 4u;
                    const auto channel  = [&](size_t index) { return static_cast<double>(capture.bgraPixels[offset + index]) / 255.0; };
                    return Detail::RelativeLuminanceFromSrgb(channel(2u), channel(1u), channel(0u));
                };
                std::cout << "  " << kThemes[theme] << ", " << kInks[kind] << (comes ? " comes:" : " leaves:");
                std::array<double, 7u> ratios{};
                for (size_t at = 0u; at < frames.size(); ++at)
                {
                    const auto text = [&](size_t x, size_t y)
                    {
                        const size_t offset = (y * frames[at].widthPx + x) * 4u;
                        return std::format(
                            "{:02X}{:02X}{:02X}", frames[at].bgraPixels[offset + 2u], frames[at].bgraPixels[offset + 1u], frames[at].bgraPixels[offset]);
                    };
                    ratios[at] = Detail::ContrastRatioFromRelativeLuminance(luminance(frames[at], inkX, inkY), luminance(frames[at], groundX, groundY));
                    std::cout << (at == 0u ? std::string(" before ") : std::format("; {} ms ", kAtMs[at - 1u])) << text(inkX, inkY) << " on "
                              << text(groundX, groundY) << std::format(" {:.2f}", ratios[at]);
                }
                // Nothing of the ink is left once it leaves. Ink that comes has its final color at once (read at the dot, whose pixel
                // is covered whole), so no frame has less contrast than one before and one after it.
                bool held = true;
                for (size_t at = 1u; at < frames.size(); ++at)
                {
                    const auto channels = [&](const WindowHostBitmapCapture& capture)
                    {
                        const size_t offset = (inkY * capture.widthPx + inkX) * 4u;
                        return std::array{capture.bgraPixels[offset], capture.bgraPixels[offset + 1u], capture.bgraPixels[offset + 2u]};
                    };
                    const double highestBefore = *std::ranges::max_element(std::span(ratios).subspan(1u, at));
                    const double highestAfter  = *std::ranges::max_element(std::span(ratios).subspan(at));
                    held                       = held && (comes ? ratios[at] >= (std::min)(highestBefore, highestAfter) - 0.05 &&
                                                                      (kind != 1u || channels(frames[at]) == channels(frames.back()))
                                                                : ratios[at] == 1.0);
                }
                held = held && (comes ? ratios.back() : ratios.front()) > 1.5; // there is ink to read (a thin dash covers no pixel whole)
                failed += held ? 0u : 1u;
                std::cout << (held ? "\n" : " FAILED\n");
            }
    Require(failed == 0u, "ink that appears under reduce is painted in its final color and keeps its contrast, ink that leaves is gone at once");
}

// The theme turns between the forms with a checked change in flight: the token the change started on says what it moves, so
// neither the Toggle's knob nor the RadioButton's dot ever steps back.
void TestThemeTurnsWithAToggleCheckedChangeInFlight()
{
    using namespace DxUi;
    using Detail::MotionToken;
    const ThemePalette full   = MakeAnimatedTestThemePalette(true);
    const ThemePalette reduce = MakeReducedThemeForTest(MotionMode::Reduce);
    const ThemePalette remove = MakeReducedThemeForTest(MotionMode::Remove);
    struct Turned final
    {
        PaintedCheckedScene::Frame start, before, turned;
    };
    // A checked change painted 32 ms after it was made, and painted again once the theme turned to `to`.
    const auto turn = [](PaintedCheckedScene& scene, const ThemePalette& to)
    {
        Turned result;
        result.start = scene.Capture();
        scene.Check(true);
        static_cast<void>(scene.Tick(32u));
        result.before = scene.Capture();
        scene.SetTheme(to);
        result.turned = scene.Capture();
        return result;
    };
    const auto isNear    = [](float left, float right) { return std::fabs(left - right) < 0.7f; };
    const float knobGoes = 14.0f; // the knob's way along the track
    // A guard: this block held before the checked colors faded under Reduce.
    {
        PaintedCheckedScene scene(full, false);
        const Turned t                         = turn(scene, reduce);
        const PaintedCheckedScene::Frame start = t.start;
        Require(t.before.placed[0] > start.placed[0] + 0.7f && t.before.placed[0] < start.placed[0] + knobGoes - 0.7f, "with full motion the knob travels");
        Require(t.turned.placed[0] == t.before.placed[0] && t.turned.color[0] == t.before.color[0], "Full to Reduce: the turn itself moves nothing");
        Require(! scene.Tick(40u), "Full to Reduce: the next tick lands the change made as a movement, its colors with it");
        Require(isNear(scene.Capture().placed[0], start.placed[0] + knobGoes), "Full to Reduce: the knob is at its place");
    }
    {
        PaintedCheckedScene scene(reduce, false);
        const Turned t                         = turn(scene, full);
        const PaintedCheckedScene::Frame start = t.start;
        Require(isNear(t.turned.placed[0], start.placed[0] + knobGoes) && t.turned.color[0] == t.before.color[0],
                "Reduce to Full: the knob stays at its place and the colors are where they were");
        Require(scene.Tick(40u), "Reduce to Full: the fade goes on");
        const PaintedCheckedScene::Frame later = scene.Capture();
        Require(isNear(later.placed[0], start.placed[0] + knobGoes) && later.color[0] > t.before.color[0], "Reduce to Full: the colors go on, the knob stays");
        // A second change before the fade lands is one more fade: a knob at its place does not start from part way.
        scene.probe.Clear();
        scene.toggle->SetChecked(false);
        const DxUi::Detail::MotionProbe::Start* const back = scene.probe.FirstFor(*scene.toggle);
        Require(back && back->token == MotionToken::SpringMicro, "Reduce to Full: a change reversed in mid-fade fades back");
        Require(isNear(scene.Capture().placed[0], start.placed[0]), "and its knob is back at once");
        static_cast<void>(scene.Tick(2'000u));
        scene.probe.Clear();
        scene.toggle->SetChecked(true);
        const DxUi::Detail::MotionProbe::Start* const next = scene.probe.FirstFor(*scene.toggle);
        Require(next && next->token == MotionToken::SpringControl, "once it has landed the next change travels as with full motion");
    }
    {
        PaintedCheckedScene scene(reduce, false);
        const Turned t                         = turn(scene, remove);
        const PaintedCheckedScene::Frame start = t.start;
        Require(isNear(t.turned.placed[0], start.placed[0] + knobGoes) && t.turned.color[0] == t.before.color[0],
                "Reduce to Remove: until the next tick the knob stays at its place");
        Require(t.turned.placed[1] == t.before.placed[1] && t.turned.color[1] == t.before.color[1], "Reduce to Remove: and the dot has its size");
        Require(! scene.Tick(40u), "Reduce to Remove: the next tick lands the fade");
        const PaintedCheckedScene::Frame landed = scene.Capture();
        Require(isNear(t.before.placed[1], landed.placed[1]) && landed.placed[1] > 8.0f, "Reduce to Remove: the size it has at its end");
        static_cast<void>(scene.Tick(2'000u));
        Require(landed.color[0] == scene.Capture().color[0], "Reduce to Remove: the colors are at their end");
    }
    {
        PaintedCheckedScene scene(full, false);
        const Turned t                         = turn(scene, remove);
        const PaintedCheckedScene::Frame start = t.start;
        Require(t.before.placed[0] > start.placed[0] + 0.7f && t.before.placed[0] < start.placed[0] + knobGoes - 0.7f, "with full motion the knob travels");
        Require(t.turned.placed[0] == t.before.placed[0] && t.turned.placed[1] == t.before.placed[1] && t.turned.color == t.before.color,
                "Full to Remove: the turn itself moves neither the knob nor the dot");
        Require(! scene.Tick(40u), "Full to Remove: the next tick lands the change");
        const PaintedCheckedScene::Frame landed = scene.Capture();
        Require(isNear(landed.placed[0], start.placed[0] + knobGoes) && landed.placed[1] > t.before.placed[1] + 0.7f,
                "Full to Remove: the knob and the dot are at their end");
    }
    // A guard: this block held before the checked colors faded under Reduce.
    {
        PaintedCheckedScene scene(remove, false);
        scene.Check(true);
        const PaintedCheckedScene::Frame landed = scene.Capture();
        scene.SetTheme(reduce);
        const PaintedCheckedScene::Frame turned = scene.Capture();
        static_cast<void>(scene.Tick(16u)); // releases what the landing left
        Require(scene.probe.CountFor(*scene.toggle) == 0u && ! scene.Tick(32u), "Remove to Reduce: nothing starts");
        Require(turned.placed == landed.placed && turned.color == landed.color, "Remove to Reduce: the landed change stays");
    }
}

// A wheel scroll is a movement: under Reduce the content is at its place at once and no frame is asked.
void TestWheelScrollLandsAtOnceUnderReduce()
{
    using namespace DxUi;
    WindowHost host;
    host.SetTheme(MakeReducedThemeForTest(MotionMode::Reduce));
    auto root   = std::make_unique<Panel>();
    auto* panel = root->AddChild<ScrollPanel>();
    panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
    panel->SetContentHeight(1'000.0f);
    host.SetRoot(std::move(root));
    MarkPaintedForTest(*panel);
    host.DebugSetAnimationClockForTest(1'000'000u);
    const auto restore = wil::scope_exit([&] { host.DebugSetAnimationClockForTest(std::nullopt); });
    static_cast<void>(host.DebugAnimationTickForTest(1'000'000u));
    Require(panel->OnMouseWheel(host, D2D1::Point2F(100.0f, 100.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    const float offset = panel->GetScrollOffset();
    Require(offset > 0.0f && host.DebugGetFrameScheduleWakeForTest().kind == 0u, "the scroll lands at once and asks for no frame");
    static_cast<void>(host.DebugAnimationTickForTest(1'000'100u));
    Require(panel->GetScrollOffset() == offset, "and moves no further");
}
void TestSliderHoverAndPressAnimationRequestsTicksUntilSettled()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root    = std::make_unique<Panel>();
    auto* slider = root->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    host.SetRoot(std::move(root));
    // W5.4 (review L3): a windowless host paints nothing; marked painted so the changes below move.
    MarkPaintedForTest(*slider);

    const float restThumbWidth = slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left;
    const float restHaloWidth  = slider->DebugGetHaloRect().right - slider->DebugGetHaloRect().left;
    RequireFloatNear(restThumbWidth, 14.0f, 0.01f, "slider accent thumb is visible at rest");
    RequireFloatNear(restHaloWidth, 24.0f, 0.01f, "slider chrome disc is 24 DIP at rest");
    RequireFloatNear(slider->GetHitBounds().bottom - slider->GetHitBounds().top, 48.0f, 0.01f, "slider hit band stays 48 DIP at rest");

    // The host's animation clock is held, so a transition stamps exactly the time the ticks below count from. Each tick moves
    // the held clock first, as a host's frame does: the slider's fields are sampled on the host's clock (W5.4).
    const auto tick = [&](uint64_t nowTickMs)
    {
        host.DebugSetAnimationClockForTest(nowTickMs);
        return slider->Tick(host, nowTickMs);
    };
    const uint64_t hoverStartTickMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(hoverStartTickMs);
    slider->OnHoverChanged(host, true);
    RequireFloatNear(slider->DebugGetHoverAnimationProgress(), 0.0f, 0.0001f, "slider hover animation starts from the idle progress");
    Require(tick(hoverStartTickMs + 40u), "slider hover animation advances on the first tick");
    RequireFloatNear(slider->DebugGetHoverAnimationProgress(),
                     ReferenceMotionProgress(Detail::MotionToken::SpringMicro, 40u),
                     0.0001f,
                     "slider hover animation is where spring.micro puts it (W5.4)");
    Require(slider->DebugGetHoverAnimationProgress() > 0.0f && slider->DebugGetHoverAnimationProgress() < 1.0f,
            "slider hover animation reaches an in-flight progress value");
    Require(slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left > restThumbWidth,
            "slider inner thumb grows while the hover animation is in flight");
    RequireFloatNear(slider->DebugGetHaloRect().right - slider->DebugGetHaloRect().left,
                     restHaloWidth,
                     0.01f,
                     "slider chrome disc does not scale while the inner thumb grows");
    // W5.4: spring.micro settles in under 600 ms; the landing tick repaints and asks for no further frame.
    Require(! tick(hoverStartTickMs + 600u), "slider hover animation lands with its last repaint and asks for no further frame");
    RequireFloatNear(slider->DebugGetHoverAnimationProgress(), 1.0f, 0.0001f, "slider hover animation settles at fully hovered progress");
    RequireFloatNear(slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left, 20.0f, 0.01f, "slider inner thumb settles at 20 DIP when hovered");
    RequireFloatNear(slider->DebugGetHaloRect().right - slider->DebugGetHaloRect().left, 24.0f, 0.01f, "slider chrome disc stays 24 DIP when hovered");
    RequireFloatNear(slider->GetHitBounds().bottom - slider->GetHitBounds().top, 48.0f, 0.01f, "slider hit band does not grow with the painted thumb");
    Require(! tick(hoverStartTickMs + 660u), "settled slider hover animation stops requesting ticks");

    const float hoverThumbWidth     = slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left;
    const uint64_t pressStartTickMs = hoverStartTickMs + 1'000u;
    host.DebugSetAnimationClockForTest(pressStartTickMs);
    Require(slider->OnMouseDown(host, D2D1::Point2F(110.0f, 24.0f), false, 0), "slider press starts a pointer gesture");
    Require(tick(pressStartTickMs + 40u), "slider press animation advances on the first tick");
    Require(slider->DebugGetPressAnimationProgress() > 0.0f && slider->DebugGetPressAnimationProgress() < 1.0f,
            "slider press animation reaches an in-flight progress value");
    Require(slider->DebugGetThumbRect().right - slider->DebugGetThumbRect().left < hoverThumbWidth,
            "slider inner thumb shrinks while the press animation is in flight");
    RequireFloatNear(slider->DebugGetHaloRect().right - slider->DebugGetHaloRect().left,
                     24.0f,
                     0.01f,
                     "slider chrome disc stays 24 DIP while pressed so it does not read as the 48 DIP hit band");
    Require(slider->OnMouseUp(host, D2D1::Point2F(110.0f, 24.0f), false, 0), "slider press ends the pointer gesture");
    host.DebugSetAnimationClockForTest(std::nullopt);
}

// A touch contact that drags the slider grows a translucent halo from the chrome disc to the 48 DIP grab area, around the
// finger that covers the thumb, and the halo shrinks away when the drag ends. A mouse drag never shows it, a cancelled drag
// removes it at once, and neither the chrome disc nor the hit band changes with it.
void TestSliderTouchDragShowsTouchHaloUntilItEnds()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root    = std::make_unique<Panel>();
    auto* slider = root->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    slider->SetValue(50.0);
    host.SetRoot(std::move(root));
    // W5.4 (review L3): a windowless host paints nothing; marked painted so the changes below move.
    MarkPaintedForTest(*slider);
    const auto width           = [](const D2D1_RECT_F& rect) { return rect.right - rect.left; };
    const D2D1_RECT_F thumb    = slider->DebugGetThumbRect();
    const D2D1_POINT_2F center = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);

    host.DebugSetPointerDevice(PointerDevice::Mouse);
    // The host's animation clock is held, so a transition stamps exactly the time the ticks below count from. Each tick moves
    // the held clock first, as a host's frame does: the slider's fields are sampled on the host's clock (W5.4).
    const auto tick = [&](uint64_t nowTickMs)
    {
        host.DebugSetAnimationClockForTest(nowTickMs);
        return slider->Tick(host, nowTickMs);
    };
    uint64_t startTickMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseDown(host, center, false, 0), "a mouse press starts a drag");
    static_cast<void>(tick(startTickMs + 200u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 0.0f, 0.0001f, "a mouse drag shows no touch halo");
    RequireFloatNear(width(slider->DebugGetTouchHaloRect()), width(slider->DebugGetHaloRect()), 0.01f, "an idle touch halo is no larger than the chrome disc");
    Require(slider->OnMouseUp(host, center, false, 0), "the mouse drag ends");
    static_cast<void>(tick(startTickMs + 600u));

    // W5.4: the touch halo is the last stretch of the thumb's one spring.micro level (rest, hovered, pressed, touch-pressed),
    // so it grows once the thumb has shrunk to pressed, and lands in under 600 ms.
    host.DebugSetPointerDevice(PointerDevice::Touch);
    startTickMs += 1'000u;
    host.DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseDown(host, center, false, 0), "a touch press starts a drag");
    Require(tick(startTickMs + 100u), "the touch halo animates on the first tick");
    Require(slider->DebugGetTouchHaloProgress() > 0.0f && slider->DebugGetTouchHaloProgress() < 1.0f, "the touch halo grows in flight");
    Require(width(slider->DebugGetTouchHaloRect()) > width(slider->DebugGetHaloRect()) && width(slider->DebugGetTouchHaloRect()) < 48.0f,
            "between the chrome disc and the grab area");
    static_cast<void>(tick(startTickMs + 600u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "the touch halo settles while the contact drags");
    RequireFloatNear(width(slider->DebugGetTouchHaloRect()), 48.0f, 0.01f, "at the 48 DIP grab area");
    RequireFloatNear(width(slider->DebugGetHaloRect()), 24.0f, 0.01f, "the chrome disc does not grow with it");
    RequireFloatNear(slider->GetHitBounds().bottom - slider->GetHitBounds().top, 48.0f, 0.01f, "and neither does the hit band");
    const D2D1_POINT_2F dragged = D2D1::Point2F(center.x + 30.0f, center.y);
    Require(slider->OnMouseMove(host, dragged, 0), "the contact drags the thumb");
    const D2D1_RECT_F followed = slider->DebugGetTouchHaloRect();
    RequireFloatNear((followed.left + followed.right) * 0.5f,
                     (slider->DebugGetThumbRect().left + slider->DebugGetThumbRect().right) * 0.5f,
                     0.01f,
                     "the halo follows the thumb");

    startTickMs += 1'000u;
    host.DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseUp(host, dragged, false, 0), "the touch drag ends");
    Require(tick(startTickMs + 40u), "the touch halo animates out");
    Require(slider->DebugGetTouchHaloProgress() < 1.0f, "the touch halo shrinks once the contact lifts");
    static_cast<void>(tick(startTickMs + 200u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 0.0f, 0.0001f, "and is gone once the drag ended");
    Require(! tick(startTickMs + 600u), "a settled touch halo requests no ticks");

    startTickMs += 1'000u;
    host.DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseDown(host, center, false, 0), "another touch press starts a drag");
    static_cast<void>(tick(startTickMs + 600u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "with its touch halo");
    slider->OnCaptureLost(host);
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 0.0f, 0.0001f, "a cancelled touch drag removes the halo at once");

    // A touch on the track away from the thumb seeks: the thumb moves under the finger and shows the halo there.
    startTickMs += 1'000u;
    host.DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseDown(host, D2D1::Point2F(20.0f, 24.0f), false, 0), "a touch on the track seeks");
    static_cast<void>(tick(startTickMs + 1'000u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "and shows the halo around the thumb it moved");
    Require(slider->OnMouseUp(host, D2D1::Point2F(20.0f, 24.0f), false, 0), "the seek drag ends");
    host.DebugSetPointerDevice(PointerDevice::Mouse);
    host.DebugSetAnimationClockForTest(std::nullopt);
}

void TestSliderTouchHaloStaysInsideItsPaintBoundsAndBehindOverlays()
{
    using namespace DxUi;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class PaintProbe final : public Control
    {
    public:
        explicit PaintProbe(D2D1_COLOR_F color) noexcept : _color(color)
        {
        }

        void Paint(ControlHost& host) const override
        {
            if (ID2D1DeviceContext* const dc = host.GetDeviceContext(); dc)
            {
                if (ID2D1SolidColorBrush* const brush = host.GetSolidBrush(_color); brush)
                {
                    dc->FillRectangle(GetBounds(), brush);
                }
            }
        }

        bool OnMouseDown(ControlHost&, D2D1_POINT_2F, bool, UINT) override
        {
            ++pressCount;
            return true;
        }

        size_t pressCount = 0u;

    private:
        D2D1_COLOR_F _color;
    };
#pragma warning(pop)

    const auto capturePixel = [](const WindowHostBitmapCapture& capture, WindowHost& host, float xDip, float yDip)
    {
        const LONG x = static_cast<LONG>(std::lround(host.DipsToPixels(xDip)));
        const LONG y = static_cast<LONG>(std::lround(host.DipsToPixels(yDip)));
        Require(x >= 0 && y >= 0 && static_cast<UINT>(x) < capture.widthPx && static_cast<UINT>(y) < capture.heightPx,
                "the slider feedback pixel is inside the captured surface");
        const size_t offset = (static_cast<size_t>(y) * capture.widthPx + static_cast<size_t>(x)) * 4u;
        return std::array<uint8_t, 4u>{
            capture.bgraPixels[offset + 0u], capture.bgraPixels[offset + 1u], capture.bgraPixels[offset + 2u], capture.bgraPixels[offset + 3u]};
    };

    AttachedHostWindow window;
    auto root                     = std::make_unique<Panel>();
    auto* adjacent                = root->AddChild<PaintProbe>(D2D1::ColorF(0.0f, 0.65f, 0.2f, 1.0f));
    auto* smallParent             = root->AddChild<Panel>();
    auto* slider                  = smallParent->AddChild<Slider>();
    auto* popup                   = root->AddChild<PopupLayer>();
    const D2D1_COLOR_F popupColor = D2D1::ColorF(0.1f, 0.25f, 0.9f, 1.0f);
    auto* popupPaint              = popup->AddChild<PaintProbe>(popupColor);
    adjacent->SetBounds(D2D1::RectF(72.0f, 34.0f, 152.0f, 50.0f));
    smallParent->SetBounds(D2D1::RectF(72.0f, 50.0f, 152.0f, 82.0f));
    slider->SetBounds(smallParent->GetBounds());
    slider->SetValue(50.0);
    popup->SetBounds(D2D1::RectF(104.0f, 58.0f, 120.0f, 74.0f));
    popupPaint->SetBounds(D2D1::RectF(104.0f, 58.0f, 120.0f, 74.0f));
    window.Host().SetRoot(std::move(root));
    const auto prepareCapture = [](AttachedHostWindow& attachedWindow)
    {
        ShowWindow(attachedWindow.Hwnd(), SW_SHOWNOACTIVATE);
        attachedWindow.PumpMessages();
        RedrawWindow(attachedWindow.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        attachedWindow.PumpMessages();
    };
    prepareCapture(window);

    const D2D1_POINT_2F adjacentPoint = D2D1::Point2F(112.0f, 48.0f);
    Require(window.Host().DebugHitTestControl(adjacentPoint) == adjacent,
            "a point covered only by the clipped touch halo still hit-tests the adjacent control");
    Require(adjacent->OnMouseDown(window.Host(), adjacentPoint, false, 0u) && adjacent->pressCount == 1u,
            "the adjacent control can receive its own pointer press at the halo edge");

    WindowHostBitmapCapture before;
    Require(window.Host().DebugCaptureBitmap(before), "the idle slider and adjacent control capture succeeds");
    window.Host().DebugSetPointerDevice(PointerDevice::Touch);
    const D2D1_RECT_F thumb    = slider->DebugGetThumbRect();
    const D2D1_POINT_2F center = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    // The slider's fields are sampled on the host's clock (W5.4): the clock is held at the press, then moved to the tick.
    const uint64_t startTickMs = window.Host().GetAnimationTickMs();
    window.Host().DebugSetAnimationClockForTest(startTickMs);
    Require(slider->OnMouseDown(window.Host(), center, false, 0u), "a touch press starts the slider drag");
    window.Host().DebugSetAnimationClockForTest(startTickMs + 600u);
    static_cast<void>(slider->Tick(window.Host(), startTickMs + 600u));
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "the deterministic touch halo reaches its full 48 DIP size");

    prepareCapture(window);
    WindowHostBitmapCapture during;
    Require(window.Host().DebugCaptureBitmap(during), "the active touch feedback capture succeeds");
    Require(capturePixel(before, window.Host(), adjacentPoint.x, adjacentPoint.y) == capturePixel(during, window.Host(), adjacentPoint.x, adjacentPoint.y),
            "touch feedback does not paint over the neighboring control above the slider's small parent");
    Require(capturePixel(before, window.Host(), 132.0f, 66.0f) != capturePixel(during, window.Host(), 132.0f, 66.0f),
            "the clipped 48 DIP halo still paints over the slider's own track");
    const auto overlayPixel = capturePixel(during, window.Host(), 112.0f, 66.0f);
    const auto channelNear  = [](uint8_t actual, float expected)
    { return std::abs(static_cast<int>(actual) - static_cast<int>(std::lround(expected * 255.0f))) <= 2; };
    Require(channelNear(overlayPixel[0], popupColor.b) && channelNear(overlayPixel[1], popupColor.g) && channelNear(overlayPixel[2], popupColor.r),
            "a popup overlay paints above the active slider halo");

    static_cast<void>(slider->OnMouseUp(window.Host(), center, false, 0u));
    window.Host().DebugSetPointerDevice(PointerDevice::Mouse);
    window.Host().DebugSetAnimationClockForTest(std::nullopt);

    AttachedHostWindow scrolledWindow;
    auto scrolledRoot    = std::make_unique<Panel>();
    auto* viewport       = scrolledRoot->AddChild<ScrollPanel>();
    auto* scrolledSlider = viewport->AddChild<Slider>();
    viewport->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));
    viewport->SetContentHeight(180.0f);
    scrolledSlider->SetBounds(D2D1::RectF(20.0f, 80.0f, 200.0f, 112.0f));
    scrolledSlider->SetValue(50.0);
    viewport->SetScrollOffset(30.0f);
    scrolledWindow.Host().SetRoot(std::move(scrolledRoot));
    prepareCapture(scrolledWindow);
    WindowHostBitmapCapture scrolledBefore;
    Require(scrolledWindow.Host().DebugCaptureBitmap(scrolledBefore), "the scrolled viewport capture succeeds");
    scrolledWindow.Host().DebugSetPointerDevice(PointerDevice::Touch);
    const D2D1_RECT_F scrolledThumb    = scrolledSlider->DebugGetThumbRect();
    const D2D1_POINT_2F scrolledCenter = D2D1::Point2F((scrolledThumb.left + scrolledThumb.right) * 0.5f, (scrolledThumb.top + scrolledThumb.bottom) * 0.5f);
    const uint64_t scrolledStartTickMs = scrolledWindow.Host().GetAnimationTickMs();
    scrolledWindow.Host().DebugSetAnimationClockForTest(scrolledStartTickMs);
    Require(scrolledSlider->OnMouseDown(scrolledWindow.Host(), scrolledCenter, false, 0u), "the scrolled slider accepts a touch press");
    scrolledWindow.Host().DebugSetAnimationClockForTest(scrolledStartTickMs + 600u);
    static_cast<void>(scrolledSlider->Tick(scrolledWindow.Host(), scrolledStartTickMs + 600u));
    prepareCapture(scrolledWindow);
    WindowHostBitmapCapture scrolledDuring;
    Require(scrolledWindow.Host().DebugCaptureBitmap(scrolledDuring), "the scrolled touch feedback capture succeeds");
    Require(capturePixel(scrolledBefore, scrolledWindow.Host(), 110.0f, 85.0f) == capturePixel(scrolledDuring, scrolledWindow.Host(), 110.0f, 85.0f),
            "the scrolled viewport clip contains halo paint outside its lower edge");
    Require(capturePixel(scrolledBefore, scrolledWindow.Host(), 124.0f, 78.0f) != capturePixel(scrolledDuring, scrolledWindow.Host(), 124.0f, 78.0f),
            "the same transformed clip keeps visible halo paint aligned inside the scrolled viewport");
    Require(scrolledWindow.Host().DebugHitTestControl(D2D1::Point2F(110.0f, 85.0f)) != scrolledSlider,
            "a touch halo beyond the scrolled viewport does not expand the slider's hit target");
    static_cast<void>(scrolledSlider->OnMouseUp(scrolledWindow.Host(), scrolledCenter, false, 0u));
    scrolledWindow.Host().DebugSetPointerDevice(PointerDevice::Mouse);
    scrolledWindow.Host().DebugSetAnimationClockForTest(std::nullopt);
}

void TestSliderReducedMotionSnapsInteractionAndValueAnimation()
{
    using namespace DxUi;

    ThemePalette theme  = MakeAnimatedTestThemePalette(true);
    theme.reducedMotion = true;

    WindowHost host;

    EnableMotionForTest(host);
    host.SetTheme(theme);

    auto root    = std::make_unique<Panel>();
    auto* slider = root->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    slider->SetMinimum(0.0);
    slider->SetMaximum(10.0);
    slider->SetValue(4.0);
    host.SetRoot(std::move(root));
    // W5.4 (review L3): a windowless host paints nothing; marked painted so the changes below move.
    MarkPaintedForTest(*slider);
    host.SetFocusControl(slider);

    slider->OnHoverChanged(host, true);
    RequireFloatNear(slider->DebugGetHoverAnimationProgress(), 1.0f, 0.0001f, "reduced-motion slider hover snaps directly to the target progress");
    Require(! slider->Tick(host, 0u), "reduced-motion slider hover does not request animation ticks");

    Require(slider->OnKeyDown(host, VK_RIGHT, 0), "reduced-motion slider still accepts keyboard steps");
    RequireFloatNear(static_cast<float>(slider->GetValue()), 5.0f, 0.0001f, "reduced-motion slider keyboard steps update the model immediately");
    RequireFloatNear(static_cast<float>(slider->DebugGetDisplayedValue()), 5.0f, 0.0001f, "reduced-motion slider keyboard steps snap the painted thumb");
    Require(! slider->Tick(host, 80u), "reduced-motion slider keyboard steps do not request animation ticks");

    const D2D1_RECT_F thumb    = slider->DebugGetThumbRect();
    const D2D1_POINT_2F center = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    host.DebugSetPointerDevice(PointerDevice::Touch);
    Require(slider->OnMouseDown(host, center, false, 0), "reduced-motion slider still accepts a touch drag");
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 1.0f, 0.0001f, "reduced-motion touch halo snaps in");
    Require(slider->OnMouseUp(host, center, false, 0), "reduced-motion touch drag ends");
    RequireFloatNear(slider->DebugGetTouchHaloProgress(), 0.0f, 0.0001f, "reduced-motion touch halo snaps out");
    Require(! slider->Tick(host, 160u), "reduced-motion touch halo does not request animation ticks");
    host.DebugSetPointerDevice(PointerDevice::Mouse);
}

void TestSliderKeyboardStepsAnimateDisplayedThumb()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    auto root    = std::make_unique<Panel>();
    auto* slider = root->AddChild<Slider>();
    slider->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 48.0f));
    slider->SetMinimum(0.0);
    slider->SetMaximum(10.0);
    slider->SetValue(2.0);
    host.SetRoot(std::move(root));
    // W5.4 (review L3): a windowless host paints nothing; marked painted so the changes below move.
    MarkPaintedForTest(*slider);
    host.SetFocusControl(slider);

    // The host's animation clock is held, so the value animation stamps exactly the time the ticks below count from.
    const uint64_t stepStartTickMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(stepStartTickMs);
    Require(slider->OnKeyDown(host, VK_RIGHT, 0), "slider keyboard step starts a committed value change");
    RequireFloatNear(static_cast<float>(slider->GetValue()), 3.0f, 0.0001f, "slider keyboard step updates the model immediately");
    RequireFloatNear(static_cast<float>(slider->DebugGetDisplayedValue()),
                     2.0f,
                     0.0001f,
                     "slider keyboard step keeps the painted thumb at the previous value until the first tick");
    // Each tick moves the held clock first, as a host's frame does: the thumb is sampled on the host's clock (W5.4).
    const auto tick = [&](uint64_t nowTickMs)
    {
        host.DebugSetAnimationClockForTest(nowTickMs);
        return slider->Tick(host, nowTickMs);
    };
    Require(tick(stepStartTickMs + 70u), "slider value animation advances on the first tick");
    Require(slider->DebugGetDisplayedValue() > 2.0 && slider->DebugGetDisplayedValue() < 3.0, "slider value animation exposes an in-flight painted value");
    RequireFloatNear(static_cast<float>(slider->DebugGetDisplayedValue()),
                     2.0f + ReferenceMotionProgress(Detail::MotionToken::SpringControl, 70u),
                     0.001f,
                     "slider value animation is where spring.control puts it (W5.4)");
    // W5.4: spring.control settles in under 1 s; the landing tick repaints and asks for no further frame.
    Require(! tick(stepStartTickMs + 1'000u), "slider value animation lands with its last repaint and asks for no further frame");
    RequireFloatNear(static_cast<float>(slider->DebugGetDisplayedValue()), 3.0f, 0.0001f, "slider value animation settles on the committed value");
    Require(! tick(stepStartTickMs + 1'060u), "settled slider value animation stops requesting ticks");
    host.DebugSetAnimationClockForTest(std::nullopt);
}

void TestTextFieldTickTracksFocusedCaretAnimation()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(L"alpha");
    field->SetBounds(D2D1::RectF(8.0f, 8.0f, 208.0f, 40.0f)); // a caret owner with no area does not blink
    host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    host.SetRoot(std::move(root));
    host.SetFocusControl(field);

    // The caret sleeps between phase flips: its Tick asks for a deadline at the next flip instead of every frame.
    Require(! field->Tick(host, 0u) && host.DebugGetFrameScheduleWakeForTest().kind == 2u, "focused text field requests its next caret blink deadline");
    host.SetFocusControl(nullptr);
    Require(! field->Tick(host, 1200u) && host.DebugGetFrameScheduleWakeForTest().kind == 0u, "unfocused text field stops requesting caret animation ticks");
}

void TestEditableComboBoxTickTracksFocusedCaretAnimation()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    host.SetRoot(std::move(root));
    combo->SetEditable(true);
    combo->SetText(L"alpha");
    combo->SetBounds(D2D1::RectF(8.0f, 8.0f, 208.0f, 40.0f)); // a caret owner with no area does not blink
    host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    host.SetFocusControl(combo);

    // The caret sleeps between phase flips: its Tick asks for a deadline at the next flip instead of every frame.
    Require(! combo->Tick(host, 0u) && host.DebugGetFrameScheduleWakeForTest().kind == 2u, "focused editable combo requests its next caret blink deadline");
    host.SetFocusControl(nullptr);
    Require(! combo->Tick(host, 1200u) && host.DebugGetFrameScheduleWakeForTest().kind == 0u,
            "unfocused editable combo stops requesting caret animation ticks");
}

void TestPanelOverlayPaintsComboPopupAfterLaterSiblingContent()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Panel root;
    root.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));

    std::vector<std::string> events;
    auto* combo   = root.AddChild<PaintTraceComboBox>(events);
    auto* sibling = root.AddChild<PaintTraceControl>(events, "sibling");
    combo->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    sibling->SetBounds(D2D1::RectF(0.0f, 36.0f, 180.0f, 64.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});

    Require(combo->OnMouseDown(host, D2D1::Point2F(172.0f, 12.0f), false, 0), "trace combo opens popup for overlay pass");
    Require(combo->GetHitBounds().bottom > combo->GetBounds().bottom, "trace combo popup expands hit bounds");

    root.Paint(host);
    root.PaintOverlay(host);

    Require(events.size() == 3u, "overlay pass records combo, sibling, and popup paint events");
    Require(events[0] == "combo-base", "combo body paints in normal pass");
    Require(events[1] == "sibling", "later sibling paints before overlay content");
    Require(events[2] == "combo-popup", "combo popup paints in overlay pass after later sibling content");
}

void TestPopupLayerPaintsOnlyInOverlayPass()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Panel root;
    root.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));

    std::vector<std::string> events;
    auto* background = root.AddChild<PaintTraceControl>(events, "background");
    auto* popupLayer = root.AddChild<PopupLayer>();
    auto* popupChild = popupLayer->AddChild<PaintTraceControl>(events, "popup-child");
    background->SetBounds(D2D1::RectF(0.0f, 0.0f, 180.0f, 28.0f));
    popupLayer->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    popupChild->SetBounds(D2D1::RectF(0.0f, 36.0f, 180.0f, 64.0f));

    root.Paint(host);
    root.PaintOverlay(host);

    Require(events.size() == 2u, "popup layer paints only background and overlay child");
    Require(events[0] == "background", "normal sibling paints in normal pass");
    Require(events[1] == "popup-child", "popup layer child paints only during overlay pass");
}

void TestPanelTickPropagatesAnimatedGrid()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    // W5.4: the Grid's loop runs on its own host, and only an indeterminate marquee asks every frame (a spinner asks a tick per
    // step): the Grid is attached and shows a marquee.
    auto ownedRoot = std::make_unique<Panel>();
    Panel& root    = *ownedRoot;
    root.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    auto* grid = root.AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind     = GridCellKind::Marquee;
    cellData.text     = L"Loading";
    cellData.progress = 0.0f;
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);
    host.SetRoot(std::move(ownedRoot));

    Require(root.Tick(host, 0u), "panel tick propagates animated grid state");
    host.SetRoot(nullptr); // before the model it reads goes
}

void TestGridTickReturnsFalseForTextOnlyCells()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Done";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);

    Require(! grid.Tick(host, 0u), "text-only grid does not request animation ticks");
}

void TestGridTickReturnsTrueForHeaderBusyIndicator()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    // W5.4: the busy header's spinner loops on its own host under curve.loop in 16 steps of 125 ms: its tick asks the host for
    // one tick at its next step and no frame (it asked every frame before).
    auto owned = std::make_unique<Grid>();
    Grid& grid = *owned;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Ready";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);
    grid.SetHeaderBusy(true);
    host.SetRoot(std::move(owned));
    host.DebugSetAnimationClockForTest(1'000u);

    Require(! grid.Tick(host, 1'000u), "header busy indicator asks no frame between its steps");
    const auto wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind == 2u && wake.dueTickMs == 1'125u, "header busy indicator requests an animation tick at its next spinner step");
    host.DebugSetAnimationClockForTest(std::nullopt);
    host.SetRoot(nullptr); // before the model it reads goes
}

void TestGridTickReturnsTrueForSortGlyphTransition()
{
    using namespace DxUi;

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Ready";
    SingleCellGridModel model(std::move(cellData));

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    // The glyph cross-fades on its host's animation clock, held here so that stamps and ticks line up exactly. A grid
    // with no host has nothing to tick it, so its glyph moves at once.
    auto ownedGrid = std::make_unique<Grid>();
    Grid& grid     = *ownedGrid;
    grid.SetModel(&model);
    host.SetRoot(std::move(ownedGrid));
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    MarkPaintedForTest(grid); // W5.4: the windowless host paints nothing; a sort set before a first paint lands at once

    const uint64_t initialTick = 1'000'000u;
    host.DebugSetAnimationClockForTest(initialTick);
    grid.SetSortSpec({0u, SortDirection::Ascending});

    const GridSortGlyphVisualState startState = grid.DebugGetSortGlyphVisualState(theme, 0u, initialTick);
    Require(startState.animating, "sort glyph transition starts animating after none->ascending");
    Require(startState.currentDirection == SortDirection::Ascending, "sort glyph transition targets ascending after first sort");
    Require(startState.currentAlpha <= 0.15f, "sort glyph transition starts faded in from a near-zero alpha");
    Require(startState.previousAlpha <= 0.0001f, "sort glyph transition has no previous glyph when sorting from none");
    Require(grid.Tick(host, initialTick), "sort glyph transition requests animation ticks");

    const GridSortGlyphVisualState midState = grid.DebugGetSortGlyphVisualState(theme, 0u, initialTick + 70u);
    Require(midState.animating, "sort glyph transition remains active mid-animation");
    Require(midState.currentAlpha > 0.0f && midState.currentAlpha < 1.0f, "sort glyph transition fades in the current glyph");

    const uint64_t flipTick = initialTick + 1'000u;
    host.DebugSetAnimationClockForTest(flipTick);
    grid.SetSortSpec({0u, SortDirection::Descending});
    const GridSortGlyphVisualState flipState = grid.DebugGetSortGlyphVisualState(theme, 0u, flipTick);
    Require(flipState.animating, "sort glyph direction flip starts a new animation");
    Require(flipState.currentDirection == SortDirection::Descending, "sort glyph direction flip targets descending");
    Require(flipState.previousDirection == SortDirection::Ascending, "sort glyph direction flip preserves the previous ascending glyph");
    Require(flipState.currentAlpha <= 0.15f, "sort glyph direction flip starts the new glyph near zero alpha");
    Require(flipState.previousAlpha >= 0.85f, "sort glyph direction flip starts the old glyph nearly fully visible");

    const GridSortGlyphVisualState flipMidState = grid.DebugGetSortGlyphVisualState(theme, 0u, flipTick + 70u);
    Require(flipMidState.currentAlpha > 0.0f && flipMidState.currentAlpha < 1.0f, "sort glyph direction flip fades in the new glyph");
    Require(flipMidState.previousAlpha > 0.0f && flipMidState.previousAlpha < 1.0f, "sort glyph direction flip fades out the previous glyph");
    Require(grid.Tick(host, flipTick + 70u), "sort glyph direction flip continues requesting animation ticks mid-transition");

    // W5.4: spring.micro (150 ms response, critically damped) lands about 220 ms after its start (the 140 ms linear fade
    // before it settled at 140 ms).
    const GridSortGlyphVisualState settledState = grid.DebugGetSortGlyphVisualState(theme, 0u, flipTick + 300u);
    Require(! settledState.animating, "completed sort glyph transition stops animating");
    Require(settledState.currentDirection == SortDirection::Descending, "completed sort glyph transition preserves the final descending glyph");
    RequireFloatNear(settledState.currentAlpha, 1.0f, 0.0001f, "completed sort glyph transition leaves the final glyph fully visible");
    RequireFloatNear(settledState.previousAlpha, 0.0f, 0.0001f, "completed sort glyph transition clears the previous glyph");
    Require(! grid.Tick(host, flipTick + 300u), "completed sort glyph transition stops requesting animation ticks");
    const uint64_t settledInvalidations = host.DebugGetInvalidateCount();
    Require(! grid.Tick(host, flipTick + 500u) && host.DebugGetInvalidateCount() == settledInvalidations,
            "a settled sort glyph no longer repaints the grid on ticks other animations drive");
}

void TestReducedMotionSuppressesSortGlyphTransition()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Ready";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);
    grid.SetSortSpec({0u, SortDirection::Ascending});

    const GridSortGlyphVisualState state = grid.DebugGetSortGlyphVisualState(theme, 0u, 1000u);
    Require(! state.animating, "reduced motion suppresses sort glyph animation state");
    Require(state.currentDirection == SortDirection::Ascending, "reduced motion still resolves the final sort glyph direction");
    RequireFloatNear(state.currentAlpha, 1.0f, 0.0001f, "reduced motion resolves sort glyph alpha immediately");
    RequireFloatNear(state.previousAlpha, 0.0f, 0.0001f, "reduced motion does not preserve a previous sort glyph");
    Require(! grid.Tick(host, 1000u), "reduced motion suppresses sort glyph animation ticks");
}

void TestGridScrollbarFeedbackFollowsHoverAndDragState()
{
    using namespace DxUi;

    const auto thumbCenter = [](const D2D1_RECT_F& thumbRect) noexcept
    { return D2D1::Point2F((thumbRect.left + thumbRect.right) * 0.5f, (thumbRect.top + thumbRect.bottom) * 0.5f); };
    const auto trackPointOutsideThumb = [](const D2D1_RECT_F& trackRect, const D2D1_RECT_F& thumbRect, bool vertical) noexcept
    {
        if (vertical)
        {
            const float x = (trackRect.left + trackRect.right) * 0.5f;
            const float y = (thumbRect.top - trackRect.top > 2.0f) ? ((trackRect.top + thumbRect.top) * 0.5f) : ((thumbRect.bottom + trackRect.bottom) * 0.5f);
            return D2D1::Point2F(x, y);
        }

        const float y = (trackRect.top + trackRect.bottom) * 0.5f;
        const float x = (thumbRect.left - trackRect.left > 2.0f) ? ((trackRect.left + thumbRect.left) * 0.5f) : ((thumbRect.right + trackRect.right) * 0.5f);
        return D2D1::Point2F(x, y);
    };

    LargeGridModel model(10'000u, 64u, 96.0f);

    WindowHost host;

    EnableMotionForTest(host);
    const ThemePalette theme = MakeAnimatedTestThemePalette(true);
    host.SetTheme(theme);
    // W5.4: the hot colour moves in the Grid's motion block under spring.micro on its host's animation clock, held here so that
    // starts, ticks and readings line up exactly; a Grid with no host, or not yet painted, lands a hover change at once.
    auto ownedGrid = std::make_unique<Grid>();
    Grid& grid     = *ownedGrid;
    grid.SetModel(&model);
    host.SetRoot(std::move(ownedGrid));
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetRowHeightDip(24.0f);
    MarkPaintedForTest(grid);
    // The clock is set before a change (its start instant) and before each tick and reading. spring.micro (150 ms response,
    // critically damped) lands about 220 ms after its start; the 140 ms linear transition before it settled at 140 ms.
    const auto at     = [&](uint64_t tickMs) { host.DebugSetAnimationClockForTest(tickMs); };
    const auto tickAt = [&](uint64_t tickMs)
    {
        at(tickMs);
        return grid.Tick(host, tickMs);
    };
    uint64_t start = 1'000'000u;
    at(start);

    GridScrollbarVisualState state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "grid scrollbar feedback test exposes a vertical scrollbar");
    Require(state.hasHorizontalScrollbar, "grid scrollbar feedback test exposes a horizontal scrollbar");
    Require(state.verticalTrackArgb == PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback starts with the idle vertical track color");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback starts with the idle vertical thumb color");
    Require(state.horizontalTrackArgb == PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback starts with the idle horizontal track color");
    Require(state.horizontalThumbArgb == PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback starts with the idle horizontal thumb color");
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "grid scrollbar feedback starts with no vertical track hover progress");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "grid scrollbar feedback starts with no vertical thumb hover progress");
    RequireFloatNear(state.horizontalTrackHotProgress, 0.0f, 0.0001f, "grid scrollbar feedback starts with no horizontal track hover progress");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.0f, 0.0001f, "grid scrollbar feedback starts with no horizontal thumb hover progress");

    const D2D1_POINT_2F verticalTrackPoint = trackPointOutsideThumb(state.verticalTrackRect, state.verticalThumbRect, true);
    Require(grid.OnMouseMove(host, verticalTrackPoint, 0), "grid scrollbar feedback handles vertical track hover");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHovered, "grid scrollbar feedback marks the vertical track hovered");
    Require(! state.verticalThumbHovered, "grid scrollbar feedback keeps the vertical thumb distinct from track hover");
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "grid vertical track hover begins from the current track progress");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "grid vertical track hover begins from the current thumb progress");
    Require(tickAt(start), "grid vertical track hover animation asks for frames from its start");
    Require(tickAt(start + 35u), "grid vertical track hover animation continues mid-transition");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHotProgress > 0.0f && state.verticalTrackHotProgress < 1.0f,
            "grid vertical track hover exposes an in-flight track progress value");
    Require(state.verticalThumbHotProgress > 0.0f && state.verticalThumbHotProgress < 0.45f,
            "grid vertical track hover exposes an in-flight thumb warmup value");
    Require(state.verticalTrackArgb != PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback tints the vertical track mid-transition");
    Require(state.verticalThumbArgb != PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback warms the vertical thumb mid-transition");
    uint64_t invalidations = host.DebugGetInvalidateCount();
    Require(! tickAt(start + 300u), "grid vertical track hover lands and asks for no further frame");
    Require(host.DebugGetInvalidateCount() > invalidations, "grid vertical track hover repaints its landing frame");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 1.0f, 0.0001f, "grid vertical track hover settles to a fully warm track");
    RequireFloatNear(state.verticalThumbHotProgress, 0.45f, 0.0001f, "grid vertical track hover settles to the shared thumb warmup strength");

    start += 1'000u;
    at(start);
    const D2D1_POINT_2F verticalThumbPoint = thumbCenter(state.verticalThumbRect);
    Require(grid.OnMouseMove(host, verticalThumbPoint, 0), "grid scrollbar feedback handles vertical thumb hover");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbHovered, "grid scrollbar feedback marks the vertical thumb hovered");
    Require(! state.verticalTrackHovered, "grid scrollbar feedback clears vertical track hover when the thumb is hovered");
    RequireFloatNear(state.verticalThumbHotProgress, 0.45f, 0.0001f, "grid vertical thumb hover continues from the track-hover warmup level");
    Require(tickAt(start), "grid vertical thumb-hover animation asks for frames from its start");
    Require(tickAt(start + 70u), "grid vertical thumb-hover animation continues mid-transition");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbHotProgress > 0.45f && state.verticalThumbHotProgress < 1.0f,
            "grid vertical thumb hover exposes an in-flight hot progress value");
    Require(! tickAt(start + 300u), "grid vertical thumb-hover animation lands and asks for no further frame");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalThumbHotProgress, 1.0f, 0.0001f, "grid vertical thumb hover settles at the hot thumb strength");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumbHot), "grid scrollbar feedback uses the hot vertical thumb color after settling");

    Require(grid.OnMouseDown(host, verticalThumbPoint, false, 0), "grid scrollbar feedback handles vertical thumb drag start");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbDragging, "grid scrollbar feedback marks the vertical thumb as dragging");
    RequireFloatNear(state.verticalThumbHotProgress, 1.0f, 0.0001f, "grid vertical drag keeps the thumb fully hot");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumbHot), "grid scrollbar feedback keeps the vertical thumb hot while dragging");

    const D2D1_POINT_2F dragPoint = D2D1::Point2F(verticalThumbPoint.x, std::min(state.verticalTrackRect.bottom - 6.0f, verticalThumbPoint.y + 24.0f));
    Require(grid.OnMouseMove(host, dragPoint, MK_LBUTTON), "grid scrollbar feedback handles vertical thumb drag movement");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalThumbDragging, "grid scrollbar feedback preserves drag state while the vertical thumb moves");

    const D2D1_POINT_2F dragThumbPoint = thumbCenter(state.verticalThumbRect);
    Require(grid.OnMouseUp(host, dragThumbPoint, false, 0), "grid scrollbar feedback handles vertical thumb drag release");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(! state.verticalThumbDragging, "grid scrollbar feedback clears vertical thumb drag state on release");
    Require(state.verticalThumbHovered, "grid scrollbar feedback keeps the vertical thumb hot when the pointer releases over the thumb");

    start += 1'000u;
    at(start);
    const D2D1_POINT_2F horizontalTrackPoint = trackPointOutsideThumb(state.horizontalTrackRect, state.horizontalThumbRect, false);
    Require(grid.OnMouseMove(host, horizontalTrackPoint, 0), "grid scrollbar feedback handles horizontal track hover");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.horizontalTrackHovered, "grid scrollbar feedback marks the horizontal track hovered");
    Require(! state.horizontalThumbHovered, "grid scrollbar feedback keeps the horizontal thumb distinct from track hover");
    RequireFloatNear(state.horizontalTrackHotProgress, 0.0f, 0.0001f, "grid horizontal track hover begins from the current horizontal track progress");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.0f, 0.0001f, "grid horizontal track hover begins from the current horizontal thumb progress");
    Require(tickAt(start), "grid horizontal track hover animation asks for frames from its start");
    Require(tickAt(start + 35u), "grid horizontal track hover animation continues mid-transition");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.horizontalTrackHotProgress > 0.0f && state.horizontalTrackHotProgress < 1.0f,
            "grid horizontal track hover exposes an in-flight track progress value");
    Require(state.horizontalThumbHotProgress > 0.0f && state.horizontalThumbHotProgress < 0.45f,
            "grid horizontal track hover exposes an in-flight thumb warmup value");
    Require(state.horizontalTrackArgb != PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback tints the horizontal track mid-transition");
    Require(state.horizontalThumbArgb != PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback warms the horizontal thumb mid-transition");
    // The vertical scrollbar, no longer hovered, fades out at the same time; both land by start + 300.
    Require(! tickAt(start + 300u), "grid horizontal track hover lands and asks for no further frame");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.horizontalTrackHotProgress, 1.0f, 0.0001f, "grid horizontal track hover settles to a fully warm track");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.45f, 0.0001f, "grid horizontal track hover settles to the shared thumb warmup strength");

    start += 1'000u;
    at(start);
    Require(grid.OnMouseLeave(host), "grid scrollbar feedback handles mouse leave");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(! state.verticalTrackHovered && ! state.verticalThumbHovered, "grid scrollbar feedback clears vertical hover state on leave");
    Require(! state.horizontalTrackHovered && ! state.horizontalThumbHovered, "grid scrollbar feedback clears horizontal hover state on leave");
    Require(tickAt(start), "grid scrollbar leave animation asks for frames from its start");
    Require(tickAt(start + 35u), "grid scrollbar leave animation continues mid-transition");
    state = grid.DebugGetScrollbarVisualState(theme);
    Require(state.verticalTrackHotProgress >= 0.0f && state.verticalTrackHotProgress < 1.0f, "grid scrollbar leave fades the vertical track back toward idle");
    Require(state.horizontalTrackHotProgress > 0.0f && state.horizontalTrackHotProgress < 1.0f,
            "grid scrollbar leave fades the horizontal track back toward idle");
    Require(state.verticalThumbHotProgress >= 0.0f && state.verticalThumbHotProgress < 1.0f, "grid scrollbar leave fades the vertical thumb back toward idle");
    Require(state.horizontalThumbHotProgress > 0.0f && state.horizontalThumbHotProgress < 0.45f,
            "grid scrollbar leave fades the horizontal thumb back toward idle");
    Require(! tickAt(start + 300u), "grid scrollbar leave animation lands and asks for no further frame");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "grid scrollbar leave settles the vertical track back to idle");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "grid scrollbar leave settles the vertical thumb back to idle");
    RequireFloatNear(state.horizontalTrackHotProgress, 0.0f, 0.0001f, "grid scrollbar leave settles the horizontal track back to idle");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.0f, 0.0001f, "grid scrollbar leave settles the horizontal thumb back to idle");
    Require(state.verticalTrackArgb == PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback restores the idle vertical track color on leave");
    Require(state.verticalThumbArgb == PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback restores the idle vertical thumb color on leave");
    Require(state.horizontalTrackArgb == PackColorForTest(theme.scrollbarTrack), "grid scrollbar feedback restores the idle horizontal track color on leave");
    Require(state.horizontalThumbArgb == PackColorForTest(theme.scrollbarThumb), "grid scrollbar feedback restores the idle horizontal thumb color on leave");
    invalidations = host.DebugGetInvalidateCount();
    Require(! tickAt(start + 400u) && host.DebugGetInvalidateCount() == invalidations, "settled grid scrollbar animation stops requesting ticks and repaints");
}

void TestGridScrollbarReducedMotionSnapsFeedback()
{
    using namespace DxUi;

    const auto trackPointOutsideThumb = [](const D2D1_RECT_F& trackRect, const D2D1_RECT_F& thumbRect, bool vertical) noexcept
    {
        if (vertical)
        {
            const float x = (trackRect.left + trackRect.right) * 0.5f;
            const float y = (thumbRect.top - trackRect.top > 2.0f) ? ((trackRect.top + thumbRect.top) * 0.5f) : ((thumbRect.bottom + trackRect.bottom) * 0.5f);
            return D2D1::Point2F(x, y);
        }

        const float y = (trackRect.top + trackRect.bottom) * 0.5f;
        const float x = (thumbRect.left - trackRect.left > 2.0f) ? ((trackRect.left + thumbRect.left) * 0.5f) : ((thumbRect.right + trackRect.right) * 0.5f);
        return D2D1::Point2F(x, y);
    };

    ThemePalette theme  = MakeAnimatedTestThemePalette(true);
    theme.reducedMotion = true;

    WindowHost host;

    EnableMotionForTest(host);
    host.SetTheme(theme);
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetRowHeightDip(24.0f);

    LargeGridModel model(10'000u, 64u, 96.0f);
    grid.SetModel(&model);

    GridScrollbarVisualState state         = grid.DebugGetScrollbarVisualState(theme);
    const D2D1_POINT_2F verticalTrackPoint = trackPointOutsideThumb(state.verticalTrackRect, state.verticalThumbRect, true);
    Require(grid.OnMouseMove(host, verticalTrackPoint, 0), "reduced-motion grid scrollbar handles vertical track hover");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 1.0f, 0.0001f, "reduced-motion grid scrollbar snaps the vertical track to fully warm");
    RequireFloatNear(state.verticalThumbHotProgress, 0.45f, 0.0001f, "reduced-motion grid scrollbar snaps the vertical thumb to the shared warmup value");
    Require(! grid.Tick(host, 0u), "reduced-motion grid scrollbar does not request animation ticks");

    const D2D1_POINT_2F horizontalTrackPoint = trackPointOutsideThumb(state.horizontalTrackRect, state.horizontalThumbRect, false);
    Require(grid.OnMouseMove(host, horizontalTrackPoint, 0), "reduced-motion grid scrollbar handles horizontal track hover");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.horizontalTrackHotProgress, 1.0f, 0.0001f, "reduced-motion grid scrollbar snaps the horizontal track to fully warm");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.45f, 0.0001f, "reduced-motion grid scrollbar snaps the horizontal thumb to the shared warmup value");

    Require(grid.OnMouseLeave(host), "reduced-motion grid scrollbar handles mouse leave");
    state = grid.DebugGetScrollbarVisualState(theme);
    RequireFloatNear(state.verticalTrackHotProgress, 0.0f, 0.0001f, "reduced-motion grid scrollbar snaps the vertical track back to idle");
    RequireFloatNear(state.verticalThumbHotProgress, 0.0f, 0.0001f, "reduced-motion grid scrollbar snaps the vertical thumb back to idle");
    RequireFloatNear(state.horizontalTrackHotProgress, 0.0f, 0.0001f, "reduced-motion grid scrollbar snaps the horizontal track back to idle");
    RequireFloatNear(state.horizontalThumbHotProgress, 0.0f, 0.0001f, "reduced-motion grid scrollbar snaps the horizontal thumb back to idle");
}

void TestGridTickReturnsTrueForIndeterminateMarquee()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    // W5.4: the marquee's loop runs on the Grid's own host: the Grid is attached, in a Panel root (a root takes the host's size).
    auto owned = std::make_unique<Panel>();
    Grid& grid = *owned->AddChild<Grid>();
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind     = GridCellKind::Marquee;
    cellData.text     = L"Waiting";
    cellData.progress = 0.0f;
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);
    host.SetRoot(std::move(owned));

    Require(grid.Tick(host, 0u), "indeterminate marquee grid requests animation ticks");

    // W5.14: on a window that paints, the band counts as away from its place while the loop moves it, not where it rests.
    {
        AttachedHostWindow window;
        window.Host().DebugSetAnimationClockForTest(1'000u);
        window.Host().SetTheme(theme);
        auto root     = std::make_unique<Panel>();
        Grid& painted = *root->AddChild<Grid>();
        painted.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        painted.SetModel(&model);
        window.Host().SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        const auto paints = [&window]
        {
            Require(window.Host().RenderInitialFrameForShow(), "prepare the marquee grid");
            WindowHostBitmapCapture picture{};
            const DxUi::Detail::WorkCounterScope scope;
            Require(window.Host().DebugCaptureBitmap(picture), "paint the marquee grid");
            return scope.Delta().frame.motionOffsetPaints;
        };
        static_cast<void>(paints());
        static_cast<void>(window.Host().DebugAnimationTickForTest(1'000u)); // the loop begins here: 2,000 ms, still at its middle
        for (const uint64_t elapsed : {300u, 700u, 1'300u, 1'700u})
        {
            window.Host().DebugSetAnimationClockForTest(1'000u + elapsed);
            static_cast<void>(window.Host().DebugAnimationTickForTest(1'000u + elapsed));
            Require(paints() == 1u, "a marquee cell's traveling band counts once per paint");
        }
        ThemePalette still  = theme;
        still.reducedMotion = true;
        for (const MotionMode form : {MotionMode::Reduce, MotionMode::Remove})
        {
            still.reducedMotionForm = form;
            window.Host().SetTheme(still);
            static_cast<void>(paints());
            Require(paints() == 0u, "a still marquee cell counts nothing");
        }
        window.Host().SetRoot(nullptr);
    }
    host.SetRoot(nullptr); // before the model it reads goes
}

void TestGridTickReturnsFalseForDeterminateProgress()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind     = GridCellKind::Marquee;
    cellData.text     = L"Halfway";
    cellData.progress = 0.5f;
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);

    Require(! grid.Tick(host, 0u), "determinate progress cell does not request animation ticks");
}

void TestGridTickReturnsFalseForSpinnerWhenReducedMotionEnabled()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Spinner;
    cellData.text = L"Loading";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);

    Require(! grid.Tick(host, 0u), "reduced-motion theme suppresses spinner animation ticks");
}

void TestGridTickReturnsFalseForHeaderBusyIndicatorWhenReducedMotionEnabled()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Ready";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);
    grid.SetHeaderBusy(true);

    Require(! grid.Tick(host, 0u), "reduced-motion theme suppresses header busy animation ticks");
}

void TestGridTickReturnsFalseForIndeterminateMarqueeWhenReducedMotionEnabled()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind     = GridCellKind::Marquee;
    cellData.text     = L"Waiting";
    cellData.progress = 0.0f;
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);

    Require(! grid.Tick(host, 0u), "reduced-motion theme suppresses marquee animation ticks");
}

// W3.2: under reduced motion the caret is steady (shown, nothing scheduled), as the rich editor's already was.
void TestTextFieldCaretIsSteadyUnderReducedMotion()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    auto owned  = std::make_unique<TextField>(L"alpha");
    auto& field = *owned;
    host.SetRoot(std::move(owned));
    host.SetFocusControl(&field);

    Require(! field.Tick(host, 0u) && host.DebugGetFrameScheduleWakeForTest().kind == 0u && field.DebugIsCaretVisible(),
            "reduced motion makes the text caret steady: shown, with no blink deadline");
}

void TestEditableComboBoxCaretIsSteadyUnderReducedMotion()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    auto owned  = std::make_unique<ComboBox>();
    auto& combo = *owned;
    host.SetRoot(std::move(owned));
    combo.SetEditable(true);
    combo.SetText(L"alpha");
    host.SetFocusControl(&combo);

    Require(! combo.Tick(host, 0u) && host.DebugGetFrameScheduleWakeForTest().kind == 0u && combo.DebugIsCaretVisible(),
            "reduced motion makes the editable combo caret steady: shown, with no blink deadline");
}

std::unique_ptr<DxUi::Panel> MakeAnimatedPage(std::wstring title, const D2D1_RECT_F& heroBounds, std::wstring_view heroKey)
{
    using namespace DxUi;

    auto page    = std::make_unique<Panel>();
    auto* label  = page->AddChild<Label>(std::move(title));
    auto* button = page->AddChild<Button>(L"Open");
    label->SetBounds(D2D1::RectF(12.0f, 12.0f, 240.0f, 40.0f));
    button->SetBounds(heroBounds);
    button->SetPrimary(true);
    button->SetConnectedAnimationKey(std::wstring(heroKey));
    return page;
}

void TestEasingCurvesStayBoundedAndMonotonic()
{
    using namespace DxUi;

    const std::array<float, 5u> samplePoints{0.0f, 0.2f, 0.5f, 0.8f, 1.0f};

    float previousLinear = -1.0f;
    float previousFast   = -1.0f;
    float previousPoint  = -1.0f;
    for (const float sample : samplePoints)
    {
        const float linear = EvaluateEasing(EasingCurve::Linear, sample);
        const float fast   = EvaluateEasing(EasingCurve::FastDecelerate, sample);
        const float point  = EvaluateEasing(EasingCurve::PointToPoint, sample);
        Require(linear >= 0.0f && linear <= 1.0f, "linear easing remains in [0, 1]");
        Require(fast >= 0.0f && fast <= 1.0f, "fast-decelerate easing remains in [0, 1]");
        Require(point >= 0.0f && point <= 1.0f, "point-to-point easing remains in [0, 1]");
        Require(linear >= previousLinear, "linear easing stays monotonic");
        Require(fast >= previousFast, "fast-decelerate easing stays monotonic");
        Require(point >= previousPoint, "point-to-point easing stays monotonic");
        previousLinear = linear;
        previousFast   = fast;
        previousPoint  = point;
    }

    RequireFloatNear(EvaluateEasing(EasingCurve::Linear, 0.5f), 0.5f, 0.0001f, "linear easing keeps the midpoint unchanged");
    Require(EvaluateEasing(EasingCurve::FastDecelerate, 0.5f) > 0.80f, "fast-decelerate easing front-loads progress at the midpoint");
    Require(EvaluateEasing(EasingCurve::PointToPoint, 0.5f) > EvaluateEasing(EasingCurve::Linear, 0.5f),
            "point-to-point easing still advances faster than linear at the midpoint");
    Require(std::fabs(EvaluateEasing(EasingCurve::PointToPoint, 0.5f) - EvaluateEasing(EasingCurve::FastDecelerate, 0.5f)) > 0.01f,
            "point-to-point easing remains meaningfully distinct from the direct-entrance curve");
}

void TestPageHostPageTransitionAnimatesAndSettles()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);

    auto root      = std::make_unique<Panel>();
    auto* pageHost = root->AddChild<PageHost>();
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    host.SetRoot(std::move(root));

    pageHost->SetPage(MakeAnimatedPage(L"First", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"));
    pageHost->SetPage(MakeAnimatedPage(L"Second", D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f), L"hero"), L"hero");

    Require(pageHost->HasActiveTransition(), "page host starts a transition when replacing a page on a live host");
    const PageHostDebugState startState = pageHost->DebugGetTransitionState(0u);
    Require(startState.active, "page host debug state reports an active transition at the start");
    RequireFloatNear(startState.linearProgress, 0.0f, 0.0001f, "page host transition starts at zero progress");

    const uint64_t midTick = startState.startTickMs + 125u;
    Require(pageHost->Tick(host, midTick), "page host mid-transition tick keeps the host subscribed");
    const PageHostDebugState midState = pageHost->DebugGetTransitionState(midTick);
    Require(midState.active, "page host transition remains active mid-flight");
    Require(midState.linearProgress > 0.0f && midState.linearProgress < 1.0f, "page host transition exposes in-flight progress");
    Require(midState.incomingOpacity > 0.0f && midState.incomingOpacity < 1.0f, "page host transition fades the incoming page in");
    Require(midState.outgoingOpacity > 0.0f && midState.outgoingOpacity < 1.0f, "page host transition fades the outgoing page out");
    Require(midState.incomingOffsetXDip > 0.0f, "page host transition keeps an in-flight entrance offset");
    Require(midState.outgoingOffsetXDip < 0.0f, "page host transition moves the outgoing page toward the trailing edge");

    // W5.6: the connected element flies on spring.spatial, which lands after the pages' curve.page: the transition ends with it.
    Require(! pageHost->Tick(host, startState.startTickMs + 1000u), "page host completion tick asks for no other tick");
    Require(! pageHost->HasActiveTransition(), "page host transition settles once the duration elapses");
    const PageHostDebugState settledState = pageHost->DebugGetTransitionState(startState.startTickMs + 1000u);
    Require(! settledState.active, "page host debug state clears the active flag after settling");
    RequireFloatNear(settledState.incomingOpacity, 1.0f, 0.0001f, "page host leaves the incoming page fully visible after settling");
    RequireFloatNear(settledState.outgoingOpacity, 0.0f, 0.0001f, "page host removes the outgoing page after settling");
}

void TestPageHostConnectedAnimationInterpolatesSharedElementRect()
{
    using namespace DxUi;

    const D2D1_RECT_F sourceHeroBounds = D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f);
    const D2D1_RECT_F targetHeroBounds = D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f);

    WindowHost host;

    EnableMotionForTest(host);
    auto root      = std::make_unique<Panel>();
    auto* pageHost = root->AddChild<PageHost>();
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    host.SetRoot(std::move(root));

    pageHost->SetPage(MakeAnimatedPage(L"First", sourceHeroBounds, L"hero"));
    pageHost->SetPage(MakeAnimatedPage(L"Second", targetHeroBounds, L"hero"), L"hero");

    const PageHostDebugState startState = pageHost->DebugGetTransitionState(0u);
    const uint64_t midTick              = startState.startTickMs + 125u;
    pageHost->Tick(host, midTick);
    const PageHostDebugState midState = pageHost->DebugGetTransitionState(midTick);

    Require(midState.hasConnectedAnimation, "page host shared-element transition records a connected animation");
    Require(midState.currentConnectedRectDip.left > sourceHeroBounds.left && midState.currentConnectedRectDip.left < targetHeroBounds.left,
            "page host connected animation interpolates the shared element's left edge");
    Require(midState.currentConnectedRectDip.top > sourceHeroBounds.top && midState.currentConnectedRectDip.top < targetHeroBounds.top,
            "page host connected animation interpolates the shared element's top edge");
    Require(midState.currentConnectedRectDip.right > sourceHeroBounds.right && midState.currentConnectedRectDip.right < targetHeroBounds.right,
            "page host connected animation interpolates the shared element's right edge");
    Require(midState.currentConnectedRectDip.bottom > sourceHeroBounds.bottom && midState.currentConnectedRectDip.bottom < targetHeroBounds.bottom,
            "page host connected animation interpolates the shared element's bottom edge");
}

void TestPageHostConnectedOverlayAnimationEmitsCompositionGateMetrics()
{
    using namespace DxUi;

    DxUi::Ui::AnimationDispatcher::GetInstance().Shutdown();

    ScopedAnimationPerfJsonl perfJsonl;
    Require(! perfJsonl.Path().empty(), "connected overlay animation gate has a perf JSONL sink");

    const D2D1_RECT_F sourceHeroBounds = D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f);
    const D2D1_RECT_F targetHeroBounds = D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f);

    std::string appendedMetrics;
    {
        AttachedHostWindow window;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();

        ThemePalette theme  = window.Host().GetTheme();
        theme.reducedMotion = false;
        window.Host().SetTheme(theme);

        auto root      = std::make_unique<Panel>();
        auto* pageHost = root->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        window.Host().SetRoot(std::move(root));

        pageHost->SetPage(MakeAnimatedPage(L"First", sourceHeroBounds, L"hero"));

        WindowHostBitmapCapture warmCapture;
        Require(window.Host().DebugCaptureBitmap(warmCapture), "connected overlay animation gate warm capture succeeds");
        Require(warmCapture.widthPx > 0u && warmCapture.heightPx > 0u && ! warmCapture.bgraPixels.empty(),
                "connected overlay animation gate warm capture has pixels");

        const uintmax_t metricOffset = GetAnimationFileSizeOrZero(perfJsonl.Path());
        pageHost->SetPage(MakeAnimatedPage(L"Second", targetHeroBounds, L"hero"), L"hero");
        DxUi::Debug::Perf::Emit(L"dxui.animation.allowed_surface", L"lightweight_overlay_transform", 0u, 1u, 0u, S_OK);

        Require(pageHost->HasActiveTransition(), "connected overlay animation gate starts a transition");
        Require(pageHost->DebugGetTransitionState(0u).hasConnectedAnimation, "connected overlay animation gate uses connected overlay surface");

        for (int sample = 0; sample < 10 && pageHost->HasActiveTransition(); ++sample)
        {
            PumpAnimationMessagesForMs(18u);
            window.PumpMessages();

            WindowHostBitmapCapture capture;
            Require(window.Host().DebugCaptureBitmap(capture), "connected overlay animation gate capture succeeds");
            Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "connected overlay animation gate capture has pixels");
        }

        appendedMetrics = ReadAnimationPerfJsonlFromOffset(perfJsonl.Path(), metricOffset);
    }

    constexpr std::array<std::string_view, 6> kExpectedMetrics = {{
        "\"metric\":\"dxui.animation.tick_delta_us\"",
        "\"metric\":\"dxui.animation.jitter_us\"",
        "\"metric\":\"dxui.frame.total_us\"",
        "\"metric\":\"dxui.frame.render_us\"",
        "\"metric\":\"dxui.frame.present_us\"",
        "\"metric\":\"dxui.animation.allowed_surface\"",
    }};
    for (const std::string_view metric : kExpectedMetrics)
    {
        Require(appendedMetrics.find(metric) != std::string::npos, "connected overlay animation gate emits required metric");
    }

    Require(CountAnimationMetricRows(appendedMetrics, "\"metric\":\"dxui.animation.connected_overlay.paint\"") > 0u,
            "connected overlay animation gate paints the allowed overlay transform surface");
    Require(CountAnimationMetricRows(appendedMetrics, "\"metric\":\"dxui.animation.jitter_us\"") >= 2u,
            "connected overlay animation gate records multiple animation jitter samples");

    DxUi::Ui::AnimationDispatcher::GetInstance().Shutdown();
}

void TestPageHostReducedMotionSnapsTransition()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    auto root      = std::make_unique<Panel>();
    auto* pageHost = root->AddChild<PageHost>();
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    host.SetRoot(std::move(root));

    pageHost->SetPage(MakeAnimatedPage(L"First", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"));
    pageHost->SetPage(MakeAnimatedPage(L"Second", D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f), L"hero"), L"hero");

    Require(! pageHost->HasActiveTransition(), "reduced-motion page host snaps directly to the replacement page");
    const PageHostDebugState state = pageHost->DebugGetTransitionState(0u);
    Require(! state.active, "reduced-motion page host clears transition state immediately");
    RequireFloatNear(state.incomingOpacity, 1.0f, 0.0001f, "reduced-motion page host leaves the incoming page fully visible");
}

// The Reduce form on the window host: the two pages cross-fade in place on curve.fade (140 ms) and nothing moves.
void TestPageHostCrossFadesInPlaceUnderReduce()
{
    using namespace DxUi;

    WindowHost host;
    host.SetTheme(MakeReducedThemeForTest(MotionMode::Reduce));
    auto root      = std::make_unique<Panel>();
    auto* pageHost = root->AddChild<PageHost>();
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    host.SetRoot(std::move(root));
    pageHost->SetPage(MakeAnimatedPage(L"First", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"));
    constexpr uint64_t kStartMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(kStartMs);
    static_cast<void>(host.DebugAnimationTickForTest(kStartMs));

    Detail::MotionProbe probe;
    Detail::MotionProbe* const previous = Detail::InstallMotionProbe(&probe);
    const auto restore                  = wil::scope_exit([&]() noexcept
    {
        Detail::InstallMotionProbe(previous);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    pageHost->SetPage(MakeAnimatedPage(L"Second", D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f), L"hero"), L"hero");
    Require(pageHost->HasActiveTransition(), "under reduce a page change cross-fades");
    const Detail::MotionProbe::Start* const started = probe.FirstFor(*pageHost);
    Require(probe.CountFor(*pageHost) == 1u && started && started->token == Detail::MotionToken::CurveFade, "it makes one start, on curve.fade");

    Detail::MotionValue reference(0.0f, Detail::MotionToken::CurveFade);
    reference.Retarget(1.0f, kStartMs * 1'000u, MotionPolicy{false});
    size_t ticks      = 0u;
    uint64_t landedMs = 0u;
    bool more         = true;
    while (more && ticks < 100u)
    {
        ++ticks;
        const uint64_t nowMs = kStartMs + ticks * 10u;
        host.DebugSetAnimationClockForTest(nowMs);
        more                           = host.DebugAnimationTickForTest(nowMs);
        const PageHostDebugState state = pageHost->DebugGetTransitionState(nowMs);
        if (! state.active)
        {
            landedMs = landedMs == 0u ? ticks * 10u : landedMs;
            continue;
        }
        Require(state.incomingOffsetXDip == 0.0f && state.outgoingOffsetXDip == 0.0f && ! state.hasConnectedAnimation,
                "under reduce no page is offset and nothing flies");
        RequireFloatNear(state.incomingOpacity, reference.SampleAt(nowMs * 1'000u).value, 0.0001f, "the new page's opacity follows curve.fade");
    }
    std::cout << "  page change under reduce at 100 Hz: landed at " << landedMs << " ms, " << ticks << " ticks\n";
    Require(landedMs == 140u && ticks == 14u, "the cross-fade lands at 140 ms and asks for no tick more");
    Require(host.DebugGetFrameScheduleWakeForTest().kind == 0u, "nothing is asked after the landing");
}

// The theme that turns while a page change is in flight, on the window host: the next tick lands a cross-fade under Remove and a
// slide under Reduce.
void TestPageHostFollowsAThemeThatTurnsInMidChange()
{
    using namespace DxUi;

    const auto run = [](const ThemePalette& before, const ThemePalette& after, bool slides)
    {
        WindowHost host;
        host.SetTheme(before);
        auto root      = std::make_unique<Panel>();
        auto* pageHost = root->AddChild<PageHost>();
        pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
        host.SetRoot(std::move(root));
        pageHost->SetPage(MakeAnimatedPage(L"First", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"));
        const auto tick = [&](uint64_t nowMs)
        {
            host.DebugSetAnimationClockForTest(nowMs);
            return host.DebugAnimationTickForTest(nowMs);
        };
        const auto restore = wil::scope_exit([&]() noexcept { host.DebugSetAnimationClockForTest(std::nullopt); });
        static_cast<void>(tick(1'000'000u));
        pageHost->SetPage(MakeAnimatedPage(L"Second", D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f), L"hero"), L"hero");
        static_cast<void>(tick(1'000'050u));
        const PageHostDebugState moving = pageHost->DebugGetTransitionState(1'000'050u);
        Require(moving.active && (moving.incomingOffsetXDip != 0.0f) == slides, "the page change is in flight when the theme turns");
        host.SetTheme(after);
        const bool more = tick(1'000'060u);
        Require(! pageHost->HasActiveTransition(), "the next tick lands the page change");
        RequireFloatNear(pageHost->DebugGetTransitionState(1'000'060u).incomingOpacity, 1.0f, 0.0001f, "with the new page fully visible");
        Require(! more && host.DebugGetFrameScheduleWakeForTest().kind == 0u, "and asks for no other");
        const Detail::WorkCounterScope afterLanding;
        static_cast<void>(tick(1'000'070u));
        Require(afterLanding.Delta().frame.tickCalls == 0u && host.DebugGetFrameScheduleWakeForTest().kind == 0u, "nothing is ticked after it");
    };
    ThemePalette full  = MakeAnimatedTestThemePalette(true);
    full.reducedMotion = false;
    run(MakeReducedThemeForTest(MotionMode::Reduce), MakeReducedThemeForTest(MotionMode::Remove), false);
    run(full, MakeReducedThemeForTest(MotionMode::Reduce), true);
}

// The TabControl's page fade on a native window (off-screen, never activated) under the two forms.
void TestTabControlPageFadesUnderReduce()
{
    using namespace DxUi;

    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    WindowHost& host = window.Host();
    host.SetTheme(MakeReducedThemeForTest(MotionMode::Reduce));
    auto root        = std::make_unique<Panel>();
    auto* const tabs = root->AddChild<TabControl>();
    for (int index = 0; index < 2; ++index)
        tabs->AddTab<Panel>(L"Tab")->AddChild<Button>(L"Page")->SetBounds(D2D1::RectF(20.0f, 50.0f, 160.0f, 80.0f));
    tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 160.0f));
    host.SetRoot(std::move(root));
    Require(TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{480, 320}), "the scene is shown off-screen without activation");
    constexpr uint64_t kStartMs = 1'000'000u;
    host.DebugSetAnimationClockForTest(kStartMs);
    host.DebugSetAnimationClockOwnsWakesForTest(true);
    window.PumpMessages();
    WindowHostBitmapCapture capture;
    Require(host.DebugCaptureBitmap(capture), "the tab control is painted");

    Detail::MotionProbe probe;
    Detail::MotionProbe* const previous = Detail::InstallMotionProbe(&probe);
    const auto restore                  = wil::scope_exit([&]() noexcept
    {
        Detail::InstallMotionProbe(previous);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    const auto starts                   = [&](Detail::MotionToken token)
    {
        size_t found = 0u;
        for (size_t index = 0u; index < (std::min)(probe.count, Detail::MotionProbe::kCapacity); ++index)
            found += probe.starts[index].control == tabs && ! probe.starts[index].landed && probe.starts[index].token == token ? 1u : 0u;
        return found;
    };
    tabs->SetSelectedIndex(1u);
    Require(PageTransitionAccess::TabPagePictureBytes(*tabs) != 0u && starts(Detail::MotionToken::CurveFade) == 1u && probe.CountFor(*tabs) == 1u,
            "under reduce the page change makes a picture and one start, on curve.fade");
    uint64_t landedMs = 0u;
    for (uint64_t elapsed = 10u; elapsed <= 400u && landedMs == 0u; elapsed += 10u)
    {
        host.DebugSetAnimationClockForTest(kStartMs + elapsed);
        static_cast<void>(host.DebugAnimationTickForTest(kStartMs + elapsed));
        Require(host.DebugCaptureBitmap(capture), "a frame of the fade is painted");
        if (PageTransitionAccess::TabPagePictureBytes(*tabs) == 0u)
            landedMs = elapsed;
    }
    std::cout << "  tab page change under reduce at 100 Hz: landed at " << landedMs << " ms\n";
    Require(landedMs == 140u, "the fade lands at 140 ms and releases its picture");

    host.SetTheme(MakeReducedThemeForTest(MotionMode::Remove));
    static_cast<void>(host.DebugAnimationTickForTest(kStartMs + 500u));
    Require(host.DebugCaptureBitmap(capture), "the tab control is painted under remove");
    probe.Clear();
    tabs->SetSelectedIndex(0u);
    Require(PageTransitionAccess::TabPagePictureBytes(*tabs) == 0u && probe.CountFor(*tabs) == 0u, "under remove the page changes at once, with no picture");
}

// A page change made while the page host's panel is hidden lands at once. A panel ticks only visible children, so a transition
// begun there would receive no ticks and would keep the page that leaves until the next show. Nothing is left to resume: shown
// again, the page host shows its page at rest, so the incoming page neither stays transparent nor refuses input.
void TestPageHostPageChangeWhileHiddenLandsAtOnce()
{
    using namespace DxUi;

    WindowHost host;

    EnableMotionForTest(host);
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = false;
    host.SetTheme(theme);

    auto root      = std::make_unique<Panel>();
    auto* holder   = root->AddChild<Panel>();
    auto* pageHost = holder->AddChild<PageHost>();
    holder->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    pageHost->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    host.SetRoot(std::move(root));
    pageHost->SetPage(MakeAnimatedPage(L"First", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"));

    holder->SetVisible(false);
    pageHost->SetPage(MakeAnimatedPage(L"Second", D2D1::RectF(184.0f, 120.0f, 296.0f, 156.0f), L"hero"), L"hero");
    Require(! pageHost->HasActiveTransition(), "replacing the page of a hidden page host lands at once");
    Require(! host.DebugHasActiveAnimationSubscription(), "a page change made while hidden keeps no animation ticking");

    holder->SetVisible(true);
    pageHost->Paint(host);
    Require(! pageHost->HasActiveTransition() && ! host.DebugHasActiveAnimationSubscription(),
            "shown again, the page host shows its page at rest and asks for no tick");

    // The contrast: the same change made while the page host is shown begins a transition.
    pageHost->SetPage(MakeAnimatedPage(L"Third", D2D1::RectF(20.0f, 52.0f, 116.0f, 88.0f), L"hero"), L"hero");
    Require(pageHost->HasActiveTransition(), "the same change made while shown begins a transition");
}

// An open list has nothing that moves on its own: only an editable field's caret blinks, so an open non-editable combo
// box keeps no frames ticking.
void TestOpenComboBoxListKeepsNoFramesTicking()
{
    using namespace DxUi;

    WindowHost host;
    EnableMotionForTest(host);
    auto root   = std::make_unique<Panel>();
    auto* combo = root->AddChild<ComboBox>();
    combo->SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 42.0f));
    combo->SetItems({ComboBox::Item{L"one", L"One"}, ComboBox::Item{L"two", L"Two"}});
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 26), handled));
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(100, 26), handled));
    Require(combo->IsPopupOpen(), "a click opens the list");
    Require(! combo->Tick(host, GetTickCount64()), "the open list requests no further ticks");
}

void TestAnimationDispatcherShutdownAndSaturationAtSupportedLimits()
{
    DxUi::Ui::AnimationDispatcher& dispatcher = DxUi::Ui::AnimationDispatcher::GetInstance();
    dispatcher.Shutdown();

    struct State final
    {
        DxUi::Ui::AnimationDispatcher* dispatcher = nullptr;
        size_t firstCalls                         = 0u;
        size_t staleSiblingCalls                  = 0u;
        size_t newSiblingCalls                    = 0u;
        uint64_t newId                            = 0u;
    };
    State state{&dispatcher};

    const auto onFirstTick = [](void* context, uint64_t) noexcept -> bool
    {
        auto* s = static_cast<State*>(context);
        ++s->firstCalls;
        s->dispatcher->Shutdown();
        // Re-entrant subscribe inside tick after Shutdown must survive under the new epoch.
        s->newId = s->dispatcher->Subscribe(
            [](void* ctx, uint64_t) noexcept -> bool
        {
            auto* st = static_cast<State*>(ctx);
            ++st->newSiblingCalls;
            return false;
        },
            s);
        return true;
    };
    const auto onStaleTick = [](void* context, uint64_t) noexcept -> bool
    {
        ++static_cast<State*>(context)->staleSiblingCalls;
        return false;
    };

    const uint64_t firstId = dispatcher.Subscribe(onFirstTick, &state);
    const uint64_t staleId = dispatcher.Subscribe(onStaleTick, &state);
    Require(firstId != 0u && staleId != 0u, "initial subscribers register");

    const ULONGLONG deadline = GetTickCount64() + 1'500u;
    while (state.newSiblingCalls == 0u && GetTickCount64() < deadline)
    {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0u, 0u, PM_REMOVE) != FALSE)
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1u);
    }
    Require(state.firstCalls == 1u, "first tick runs once before re-entrant Shutdown");
    Require(state.staleSiblingCalls == 0u, "sibling subscribed before Shutdown never runs after Shutdown inside OnTimerTick");
    Require(state.newId != 0u && state.newSiblingCalls == 1u, "re-entrant Subscribe after Shutdown runs once without loss or duplication");

    // Re-entrant SubscribeSchedule inside a tick callback does not corrupt _subscriptions or lose deadlines.
    struct ReentrantScheduleState final
    {
        DxUi::Ui::AnimationDispatcher* dispatcher = nullptr;
        uint64_t addedId                          = 0u;
        size_t addedWakes                         = 0u;
    } schedState{&dispatcher};
    const uint64_t outerSched = dispatcher.SubscribeSchedule(
        [](void* context, uint64_t nowMs) noexcept -> DxUi::Ui::AnimationDispatcher::Wake
    {
        auto* s = static_cast<ReentrantScheduleState*>(context);
        if (s->addedId == 0u)
        {
            s->addedId = s->dispatcher->SubscribeSchedule(
                [](void* ctx2, uint64_t) noexcept -> DxUi::Ui::AnimationDispatcher::Wake
            {
                ++static_cast<ReentrantScheduleState*>(ctx2)->addedWakes;
                return {};
            },
                s,
                {DxUi::Ui::AnimationDispatcher::WakeKind::Deadline, nowMs});
        }
        return {};
    },
        &schedState,
        {DxUi::Ui::AnimationDispatcher::WakeKind::Continuous, 0u});
    const ULONGLONG schedDeadline = GetTickCount64() + 1'500u;
    while (schedState.addedWakes == 0u && GetTickCount64() < schedDeadline)
    {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0u, 0u, PM_REMOVE) != FALSE)
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1u);
    }
    dispatcher.Unsubscribe(outerSched);
    if (schedState.addedId != 0u)
        dispatcher.Unsubscribe(schedState.addedId);
    Require(schedState.addedWakes == 1u, "re-entrant SubscribeSchedule fires cleanly once without corruption");

    // Boundary values: UINT64_MAX and USER_TIMER_MAXIMUM deadlines saturate without overflow or negative QPC wrap.
    const uint64_t farId = dispatcher.SubscribeSchedule([](void*, uint64_t) noexcept -> DxUi::Ui::AnimationDispatcher::Wake {
        return {};
    }, nullptr, {DxUi::Ui::AnimationDispatcher::WakeKind::Deadline, (std::numeric_limits<uint64_t>::max)()});
    Require(farId != 0u && dispatcher.DebugIsDeadlineTimerArmedForTest(), "UINT64_MAX deadline arms timer cleanly via USER_TIMER_MAXIMUM clamp");
    const uint64_t maxTimerId = dispatcher.SubscribeSchedule([](void*, uint64_t) noexcept -> DxUi::Ui::AnimationDispatcher::Wake {
        return {};
    }, nullptr, {DxUi::Ui::AnimationDispatcher::WakeKind::Deadline, dispatcher.GetCurrentTickMs() + static_cast<uint64_t>(USER_TIMER_MAXIMUM)});
    Require(maxTimerId != 0u && dispatcher.DebugGetArmedDeadlineTickMsForTest() != 0u, "USER_TIMER_MAXIMUM deadline arms without overflow");

    dispatcher.BeginPacedTimeline();
    const auto s1 = dispatcher.AdvancePacedTimeline(1'000u, 8'333u);
    const auto s2 = dispatcher.AdvancePacedTimeline((std::numeric_limits<uint64_t>::max)(), 8'333u);
    Require(s2.tickMs >= s1.tickMs && s2.sampleQpc >= 1'000u, "AdvancePacedTimeline saturates UINT64_MAX QPC cleanly without wrap");
    dispatcher.EndPacedTimeline();
    dispatcher.Unsubscribe(farId);
    dispatcher.Unsubscribe(maxTimerId);
    dispatcher.Shutdown();
}

} // namespace

void RunAnimationTests()
{
    DXUI_RUN_TEST(TestEmbeddedTransitionsUseApplicationClockIncludingZero);
    DXUI_RUN_TEST(TestEmbeddedButtonHoverTransitionAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedSliderVisualTransitionsAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedCaretRestartsVisibleAndBlinksAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedTreeExpansionAnimatesAndCompletesAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedGridSortGlyphSettlesAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedFirstTooltipHonorsItsDelayAtAnyEpoch);
    DXUI_RUN_TEST(TestEmbeddedAnimationClockSkipsPausesInTicking);
    DXUI_RUN_TEST(TestEmbeddedAnimationClockContinuesAcrossAttachments);
    DXUI_RUN_TEST(TestTransferredTransitionsResumeOnALowerHostClock);
    DXUI_RUN_TEST(TestNativeAnimationClockIsTheDispatcherTimeline);
    DXUI_RUN_TEST(TestNativeTransitionStartsOnTheDispatcherTimelineAfterAStall);
    DXUI_RUN_TEST(TestNativeTestTickSettlesWithoutLeavingADispatcherEntry);
    DXUI_RUN_TEST(TestFrameRuntimeClockIsMonotonic);
    DXUI_RUN_TEST(TestFrameRuntimeClampsLargeDelta);
    DXUI_RUN_TEST(TestAnimationDispatcherSchedulerPolicyUses120HzTargetAndClampsHitches);
    DXUI_RUN_TEST(TestAnimationDispatcherActiveSubscribersReceiveMonotonicHighResolutionTicks);
    DXUI_RUN_TEST(TestAnimationDispatcherInactiveSubscriberStopsContinuousTicks);
    DXUI_RUN_TEST(TestAnimationDispatcherRetirementDuringTickDefersWindowDestruction);
    DXUI_RUN_TEST(TestFrameScheduleTicksOnlyDueRequesters);
    DXUI_RUN_TEST(TestFrameScheduleLegacyRequestStillAnimatesDerivedControl);
    DXUI_RUN_TEST(TestFrameScheduleHiddenHostHoldsItsSchedule);
    DXUI_RUN_TEST(TestFrameScheduleDispatcherArmsOneTimerForTheEarliestDeadline);
    DXUI_RUN_TEST(TestFrameScheduleFirstTickAfterIdleAddsNoPhantomFrame);
    DXUI_RUN_TEST(TestFrameScheduleLifetimeFuzz);
    DXUI_RUN_TEST(TestFrameScheduleNativeFx1CaretWakesInRealTime);
    DXUI_RUN_TEST(TestFrameScheduleDispatcherThreadExitWithoutFailureHost);
    DXUI_RUN_TEST(TestFrameScheduleHiddenHostResumesWhenVisibleAgain);
    DXUI_RUN_TEST(TestFrameScheduleHiddenControlLandsWhenShown);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedEmptiedScheduleRebases);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedBlurInFlightEmptiesWhenTheLookLands);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedTextFieldLooksInFlightAtDestroyDetachAndHide);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedComboBoxLooksInFlightAtDestroyDetachHideAndDisable);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedComboBoxPopupHighlightFadesFromRowToRow);
    DXUI_RUN_TEST(TestFrameScheduleEmbeddedComboBoxPopupHighlightLandings);
    DXUI_RUN_TEST(TestFrameScheduleRequestsBeforeAttachArmTheDispatcher);
    DXUI_RUN_TEST(TestFrameScheduleWakeHonoursCancelsAndTicksOnce);
    DXUI_RUN_TEST(TestFrameScheduleRefusesForeignThreadRequests);
    DXUI_RUN_TEST(TestFrameScheduleClockContinuesWhenThePeriodicTimerStops);
    DXUI_RUN_TEST(TestFrameScheduleLifetimeFuzzThroughDispatcher);
    DXUI_RUN_TEST(TestFrameScheduleTimerRearmsAfterTheFailureHostReturns);
    DXUI_RUN_TEST(TestFrameScheduleHostOutlivingItsThreadDispatcherDetachesSafely);
    DXUI_RUN_TEST(TestFrameScheduleHiddenAncestorTooltipYieldsAndRestores);
    DXUI_RUN_TEST(TestFrameScheduleEffectHoverWakeSurvivesADestroyingCallback);
    DXUI_RUN_TEST(TestFrameScheduleEffectHoverMarkOnHostsThatCannotTick);
    DXUI_RUN_TEST(TestAnimationDispatcherShutdownAndSaturationAtSupportedLimits);
    DXUI_RUN_TEST(TestUnseenMotionNativeLoopHoldsAndCatchesUpBeforePaint);
    DXUI_RUN_TEST(TestUnseenMotionNativeDisclosureDoesNotJumpOnAHitchWhileSeen);
    DXUI_RUN_TEST(TestUnseenMotionNativeCostOfUnseenWork);
    DXUI_RUN_TEST(TestUnseenMotionNativeCatchUpAfterAnAncestorShowsAgain);
    DXUI_RUN_TEST(TestUnseenMotionNativeLoopPhaseDoesNotDependOnTheFirstTick);
    DXUI_RUN_TEST(TestUnseenMotionNativeWindowShownAgainCatchesUpItsFirstFrame);
    DXUI_RUN_TEST(TestCaretClockSettingsCases);
    DXUI_RUN_TEST(TestCaretClockServesEveryCaretOwner);
    DXUI_RUN_TEST(TestCaretClockReadOnlyCaretIsSteady);
    DXUI_RUN_TEST(TestCaretClockInputRestartsPhaseAndTimeout);
    DXUI_RUN_TEST(TestCaretClockSettingChangeWhileFocused);
    DXUI_RUN_TEST(TestCaretClockOneOwnerPerHost);
    DXUI_RUN_TEST(TestCaretClockEmbeddedHiddenPopupAndHiddenOwner);
    DXUI_RUN_TEST(TestCaretClockNativeSettingChangeAndDeviceLoss);
    DXUI_RUN_TEST(TestCaretClockRestartsWhenAnAncestorShowsAgain);
    DXUI_RUN_TEST(TestCaretClockDisabledWhileFocusedSchedulesNothing);
    DXUI_RUN_TEST(TestCaretClockDisabledAncestor);
    DXUI_RUN_TEST(TestCaretClockOwnerWithoutAreaSchedulesNothing);
    DXUI_RUN_TEST(TestFrameRuntimeElapsedUsHandlesLargeQpcDelta);
    DXUI_RUN_TEST(TestFrameRuntimeElapsedUsHandlesWideCrossSignDelta);
    DXUI_RUN_TEST(TestFrameRuntimeReducedMotionPolicy);
    DXUI_RUN_TEST(TestButtonHoverAnimationRequestsTicksUntilSettled);
    DXUI_RUN_TEST(TestButtonReducedMotionSnapsInteractionAnimation);
    DXUI_RUN_TEST(TestToggleStateBeforeFirstPaintLandsOnWindowHost);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostPartsCoverEveryRowOnce);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostLight1of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostLight2of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostLight3of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostLight4of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostDark1of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostDark2of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostDark3of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostDark4of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostHighContrast1of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostHighContrast2of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostHighContrast3of4);
    DXUI_RUN_TEST(TestControlMotionCatalogOnWindowHostHighContrast4of4);
    DXUI_RUN_TEST(TestMotionFromRestRepaintsTheMoverOnlyOnWindowHost);
    RunMenuSliderMotionTests();
    DXUI_RUN_TEST(TestSliderHoverAndPressAnimationRequestsTicksUntilSettled);
    DXUI_RUN_TEST(TestSliderTouchDragShowsTouchHaloUntilItEnds);
    DXUI_RUN_TEST(TestSliderTouchHaloStaysInsideItsPaintBoundsAndBehindOverlays);
    DXUI_RUN_TEST(TestSliderReducedMotionSnapsInteractionAndValueAnimation);
    DXUI_RUN_TEST(TestSliderKeyboardStepsAnimateDisplayedThumb);
    DXUI_RUN_TEST(TestTextFieldTickTracksFocusedCaretAnimation);
    DXUI_RUN_TEST(TestEditableComboBoxTickTracksFocusedCaretAnimation);
    DXUI_RUN_TEST(TestOpenComboBoxListKeepsNoFramesTicking);
    DXUI_RUN_TEST(TestPanelOverlayPaintsComboPopupAfterLaterSiblingContent);
    DXUI_RUN_TEST(TestPopupLayerPaintsOnlyInOverlayPass);
    DXUI_RUN_TEST(TestPanelTickPropagatesAnimatedGrid);
    DXUI_RUN_TEST(TestGridTickReturnsFalseForTextOnlyCells);
    DXUI_RUN_TEST(TestGridTickReturnsTrueForHeaderBusyIndicator);
    DXUI_RUN_TEST(TestGridTickReturnsTrueForSortGlyphTransition);
    DXUI_RUN_TEST(TestReducedMotionSuppressesSortGlyphTransition);
    DXUI_RUN_TEST(TestGridScrollbarFeedbackFollowsHoverAndDragState);
    DXUI_RUN_TEST(TestGridScrollbarReducedMotionSnapsFeedback);
    DXUI_RUN_TEST(TestGridTickReturnsTrueForIndeterminateMarquee);
    DXUI_RUN_TEST(TestGridTickReturnsFalseForDeterminateProgress);
    DXUI_RUN_TEST(TestGridTickReturnsFalseForSpinnerWhenReducedMotionEnabled);
    DXUI_RUN_TEST(TestGridTickReturnsFalseForHeaderBusyIndicatorWhenReducedMotionEnabled);
    DXUI_RUN_TEST(TestGridTickReturnsFalseForIndeterminateMarqueeWhenReducedMotionEnabled);
    DXUI_RUN_TEST(TestTextFieldCaretIsSteadyUnderReducedMotion);
    DXUI_RUN_TEST(TestEditableComboBoxCaretIsSteadyUnderReducedMotion);
    DXUI_RUN_TEST(TestEasingCurvesStayBoundedAndMonotonic);
    DXUI_RUN_TEST(TestPageHostPageTransitionAnimatesAndSettles);
    DXUI_RUN_TEST(TestPageHostConnectedAnimationInterpolatesSharedElementRect);
    DXUI_RUN_TEST(TestPageHostConnectedOverlayAnimationEmitsCompositionGateMetrics);
    DXUI_RUN_TEST(TestPageHostReducedMotionSnapsTransition);
    DXUI_RUN_TEST(TestPageHostCrossFadesInPlaceUnderReduce);
    DXUI_RUN_TEST(TestPageHostFollowsAThemeThatTurnsInMidChange);
    DXUI_RUN_TEST(TestTabControlPageFadesUnderReduce);
    DXUI_RUN_TEST(TestPageHostPageChangeWhileHiddenLandsAtOnce);
    DXUI_RUN_TEST(TestMotionSpringRegimesFollowTheirClosedForms);
    DXUI_RUN_TEST(TestMotionRetargetKeepsValueAndVelocityContinuous);
    DXUI_RUN_TEST(TestMotionSamplesMatchAtEveryFrameRate);
    DXUI_RUN_TEST(TestMotionSpringSettlesWithinItsBound);
    DXUI_RUN_TEST(TestMotionTimedCurvesStepsRepeatAndReverse);
    DXUI_RUN_TEST(TestMotionBezierSolverKeepsEasingCallers);
    DXUI_RUN_TEST(TestMotionSequenceAndStagger);
    DXUI_RUN_TEST(TestMotionValueAsksNoTickAfterSettle);
    DXUI_RUN_TEST(TestMotionValueAsksNoTickUnderReducedMotion);
    DXUI_RUN_TEST(TestMotionTimedRetargetLimitsCarriedVelocity);
    DXUI_RUN_TEST(TestMotionTimedToSpringLimitsCarriedVelocity);
    DXUI_RUN_TEST(TestMotionSpecChangeInFlightKeepsValueAndVelocity);
    DXUI_RUN_TEST(TestMotionSpringSettleBoundIsTrueAndTight);
    DXUI_RUN_TEST(TestMotionNonFiniteInputSnaps);
    DXUI_RUN_TEST(TestMotionSameInstantRetargetsAndAlternatingTarget);
    DXUI_RUN_TEST(TestMotionSameInstantChangesOfEveryKind);
    DXUI_RUN_TEST(TestMotionRestartRetargetUnlandedAndSampleUnlanded);
    DXUI_RUN_TEST(TestMotionSequencePlayOnMovingValue);
    DXUI_RUN_TEST(TestMotionTimeAndPolicyRules);
    DXUI_RUN_TEST(TestMotionPolicyModesAndClasses);
    DXUI_RUN_TEST(TestMotionValuesUnderReduceFollowTheirClass);
    DXUI_RUN_TEST(TestButtonHoverFadesUnderReduce);
    DXUI_RUN_TEST(TestOpacityFadesUnderReduce);
    DXUI_RUN_TEST(TestRenderTransformAndClipLandAtOnceUnderReduce);
    DXUI_RUN_TEST(TestToggleWashAndCheckedColorsFadeUnderReduce);
    DXUI_RUN_TEST(TestWashSizesLandWhileColorsFadeUnderReduce);
    DXUI_RUN_TEST(TestThemeTurnToRemoveNeverTakesAWashSizeBackFromItsEnd);
    DXUI_RUN_TEST(TestThemeTurnToRemoveKeepsAGrowingDotAtLeastAsLarge);
    DXUI_RUN_TEST(TestSliderSizesLandWhileColorsFadeUnderReduce);
    DXUI_RUN_TEST(TestButtonHoverInFlightLandsWhenTheThemeTurnsToRemove);
    DXUI_RUN_TEST(TestThemeTurnsBetweenTheMotionForms);
    DXUI_RUN_TEST(TestCheckedColorsFadeWhileTheirMarksLandUnderReduce);
    DXUI_RUN_TEST(TestAMarkThatAppearsUnderReduceNeverDims);
    DXUI_RUN_TEST(TestThemeTurnsWithAToggleCheckedChangeInFlight);
    DXUI_RUN_TEST(TestWheelScrollLandsAtOnceUnderReduce);
    DXUI_RUN_TEST(TestLayoutTransitionMovedItemGlidesToItsLayout);
    DXUI_RUN_TEST(TestLayoutTransitionInsertedItemFadesAndScalesIn);
    DXUI_RUN_TEST(TestLayoutTransitionRemovedItemBecomesAGhost);
    DXUI_RUN_TEST(TestLayoutTransitionRetargetKeepsPlaceAndVelocity);
    DXUI_RUN_TEST(TestLayoutTransitionStaggerDelaysLaterItems);
    DXUI_RUN_TEST(TestLayoutTransitionReducedMotionLandsAtOnce);
    DXUI_RUN_TEST(TestLayoutTransitionReduceKeepsOnlyTheFadeOfAnItemThatAppears);
    DXUI_RUN_TEST(TestLayoutTransitionGhostKeepsItsSizeAfterReduce);
    DXUI_RUN_TEST(TestLayoutTransitionBuffersAreReused);
    DXUI_RUN_TEST(TestLayoutTransitionBandsMoveAndMergeContinuously);
    DXUI_RUN_TEST(TestLayoutTransitionBandsSettleWithinHalfAPixel);
    DXUI_RUN_TEST(TestLayoutTransitionBandsInsertAtTheEndOfARevealedRange);
    DXUI_RUN_TEST(TestLayoutTransitionBandsRemoveARunThatEndsAtAnEnclosingKey);
    DXUI_RUN_TEST(TestLayoutTransitionBandsReversalsAndInnerBandsStillMerge);
    DXUI_RUN_TEST(TestLayoutTransitionBandsRevealFromBelowItsPlace);
    DXUI_RUN_TEST(TestScrollWheelNotchesAccumulateAndRetargetWithContinuousVelocity);
    DXUI_RUN_TEST(TestScrollFractionalWheelDeltasMoveByTheirSum);
    DXUI_RUN_TEST(TestScrollReleaseVelocityIsTheLeastSquaresSlope);
    DXUI_RUN_TEST(TestScrollFlingDecaysAndStops);
    DXUI_RUN_TEST(TestScrollFlingStopsAtAnEdgeOrBounces);
    DXUI_RUN_TEST(TestScrollRubberBandIsInvertibleAndReversalMovesAtOnce);
    DXUI_RUN_TEST(TestScrollMotionUnderReducedMotion);
    DXUI_RUN_TEST(TestScrollWheelDuringFlingContinuesFromItsMotion);
    DXUI_RUN_TEST(TestScrollMotionAsksNothingAtRest);
    DXUI_RUN_TEST(TestScrollWheelNotchesAccumulator);
    DXUI_RUN_TEST(TestScrollWheelDuringABounceStartsWhereTheContentIsDrawn);
    DXUI_RUN_TEST(TestScrollFlingOnAClockThatWentBackLandsWhereDrawn);
    DXUI_RUN_TEST(TestScrollLongHeldWheelTargetsTheExactSum);
    DXUI_RUN_TEST(TestScrollFeelFlingOnAClockThatWentBackLandsWhereDrawn);
    DXUI_RUN_TEST(TestScrollFeelPressStopsARichTextEditorSpring);
    DXUI_RUN_TEST(TestScrollFeelSubclassChainingToPanelTickStillScrolls);
    DXUI_RUN_TEST(TestScrollFeelPanelPanCancelsTheChildPress);
    DXUI_RUN_TEST(TestScrollFeelVerticalSliderKeepsItsDrag);
    DXUI_RUN_TEST(TestScrollFeelPenPansAndNeitherABarrelPenNorTheMouseDoes);
    DXUI_RUN_TEST(TestScrollFeelHostStampsTheContactTime);
    DXUI_RUN_TEST(TestScrollFeelFlingSurvivesTheScrollerLeaving);
    DXUI_RUN_TEST(TestScrollFeelEdgeFadeIsAThemeToken);
    DXUI_RUN_TEST(TestScrollFeelPopupWheelLinesCarryTheirRemainder);
    DXUI_RUN_TEST(TestScrollFeelPanelTakesNoCaptureAfterThePressLetGo);
    DXUI_RUN_TEST(TestScrollFeelTapThatStopsAFlingReachesNoChild);
    DXUI_RUN_TEST(TestScrollFeelSubclassesKeepTheirDrag);
    DXUI_RUN_TEST(TestScrollFeelPanelLeavesAHorizontalTouchDragToAField);
    DXUI_RUN_TEST(TestScrollFeelPanelReportsNoOverscroll);
    DXUI_RUN_TEST(TestScrollFeelAnchorsFollowTheDrawnOffset);
    DXUI_RUN_TEST(TestScrollFeelPanelDetachedInABounceRestsInItsRange);
    DXUI_RUN_TEST(TestScrollFeelNativeTapSelectsAGridRow);
    DXUI_RUN_TEST(TestScrollFeelPanelWheelSpringRunsOnTheHostsFrames);
    DXUI_RUN_TEST(TestScrollFeelPanChainsToTheOuterPanelAtTheBound);
    DXUI_RUN_TEST(TestScrollFeelPanAtTheBoundRubberBandsWhenNothingOuterMoves);
    DXUI_RUN_TEST(TestScrollFeelScrollerLeavingMidPanEndsThePan);
    DXUI_RUN_TEST(TestScrollFeelPanelHiddenInABounceRestsInItsRange);
    DXUI_RUN_TEST(TestScrollFeelSetModelDropsThePendingTap);
    DXUI_RUN_TEST(TestScrollFeelPanelReportsNoChangeThatChangedNothing);
    DXUI_RUN_TEST(TestScrollFeelEveryMousePressStopsAMovingList);
    DXUI_RUN_TEST(TestScrollFeelEveryKeyEndsAGridPan);
    DXUI_RUN_TEST(TestScrollFeelUnhandledKeyLeavesAListSpringAlone);
    DXUI_RUN_TEST(TestScrollFeelEndingAGestureAsksNoModel);
    DXUI_RUN_TEST(TestScrollFeelWheelSpringStaysInsideARangeThatShrank);
    DXUI_RUN_TEST(TestScrollFeelTextFieldSubclassKeepsAVerticalPenDrag);
    DXUI_RUN_TEST(TestScrollFeelScrollerMovedToAnotherHostMidPanEndsThePan);
    DXUI_RUN_TEST(TestScrollFeelPageSwitchMidPanEndsThePan);
    DXUI_RUN_TEST(TestScrollFeelTouchPansAScrollerInAPageHost);
    DXUI_RUN_TEST(TestScrollFeelPageSwitchStopsAFling);
    DXUI_RUN_TEST(TestScrollFeelPageSwitchEndsATouchPanAtSetPage);
    DXUI_RUN_TEST(TestAnimatedColorPairsTakeThePerceptualPathAboveThreshold);
    DXUI_RUN_TEST(TestAnimatedColorTransparentToOpaqueHasNoDarkFringe);
    DXUI_RUN_TEST(TestAnimatedColorRetargetKeepsItsSpaceAndVelocity);
    DXUI_RUN_TEST(TestAnimatedColorAtRestIgnoresItsOwnTarget);
    DXUI_RUN_TEST(TestAnimatedColorLoopsAndStepsAsAWhole);
    DXUI_RUN_TEST(TestAnimatedColorIgnoresNonFiniteTargets);
    DXUI_RUN_TEST(TestAnimatedMotionStateFoldsTheFields);
    DXUI_RUN_TEST(TestAnimatedAssignmentNoOpMakesNoInvalidation);
    DXUI_RUN_TEST(TestAnimatedAssignmentRoutesPaintEachFrameNeverLayout);
    DXUI_RUN_TEST(TestAnimatedAssignmentLandsAtOnceUnderReducedMotion);
    DXUI_RUN_TEST(TestAnimatedAssignmentLandsWhenReducedMotionTurnsOn);
    DXUI_RUN_TEST(TestAnimatedAssignmentNonFiniteTarget);
    DXUI_RUN_TEST(TestAnimatedAssignmentStepsTokenWaitsForItsJumps);
    DXUI_RUN_TEST(TestAnimatedAssignmentSurvivesLeavingItsHost);
    DXUI_RUN_TEST(TestAnimatedColorSameInstantAndPastSettleChooseTheSpaceAgain);
    DXUI_RUN_TEST(TestAnimatedColorOkLabHasNoDarkFringe);
    DXUI_RUN_TEST(TestAnimatedFieldsSolveNoSettleBoundPerFrame);
    DXUI_RUN_TEST(TestAnimatedAssignmentStatedClassTagsItsWakes);
    DXUI_RUN_TEST(TestAnimatedBrushesInOnePaintAndTheirOverflow);
    DXUI_RUN_TEST(TestTransitionBrushPoolShrinksAfterRegionFrames);
    DXUI_RUN_TEST(TestTransitionBrushPoolShrinksOnTheLandingFrame);
    DXUI_RUN_TEST(TestNotedColorsPastTheScopeLimit);
    DXUI_RUN_TEST(TestAnimatedAssignmentMovesAcrossHostsAndInsideRouting);
    DXUI_RUN_TEST(TestAnimatedFloatEntersLoopsAndStepsInFlight);
    DXUI_RUN_TEST(TestAnimatedAssignmentTwoStepsFieldsKeepTheEarlierJump);
    DXUI_RUN_TEST(TestAnimatedAssignmentMovedToAHostBehindAsksForAFrame);
}
