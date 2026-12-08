// Plan item W0.10: the scroll prototypes' pixel check and timed run (Controls.Tests.ScrollPrototype.h). Nothing here runs unless
// its environment variable is set. Windows are the non-activating off-screen test windows of the W0.6 capture and of W3.6's
// hardware test: shown without activation at the bottom of the z-order, nothing takes focus or moves the pointer.
#include "Controls.Tests.ScrollPrototype.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PresentedFrame.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // scenarios and ports are never copied
#include "Embedded.Tests.PerformanceFixtureFx9.h"
#pragma warning(pop)
#include "Support.Tests.CallTicks.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/ScrollPrototype.Tests.Hooks.h"
#include "Support/Trace.h"
#include "Support/WorkCounters.h"

#include <dwmapi.h>
#include <dxgi1_6.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iomanip>
#include <optional>
#include <thread>
#include <vector>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // windows and ports are owned in place and never copied
namespace
{
using namespace PerformanceFixtures;
using DxUi::Detail::ScrollPrototypeForTest;
using DxUi::TestSupport::PresentedCaptureStatus;
using DxUi::TestSupport::PresentedWindowImage;
namespace Trace = DxUi::Detail::Trace;

[[nodiscard]] std::wstring EnvironmentValue(const wchar_t* name)
{
    std::array<wchar_t, 1024u> buffer{};
    const DWORD length = GetEnvironmentVariableW(name, buffer.data(), static_cast<DWORD>(buffer.size()));
    return length != 0u && length < buffer.size() ? std::wstring(buffer.data(), length) : std::wstring();
}

// DXUI_W010_PLACEMENT=onscreen (the timed run only): an off-screen window's presents are displayed only while the compositor runs
// for another reason, which an idle desktop does not give. Shows the window, still without activation, topmost, with its whole
// client area on a monitor that runs at 120 Hz, in the corner of that monitor's work area farthest from the pointer. Nothing takes
// focus and the pointer is never moved. Returns an empty string, or the sentence that says why the window cannot be placed.
[[nodiscard]] std::string PlaceWindowOnScreen(HWND hwnd, SIZE clientSizePx)
{
    if (! hwnd || clientSizePx.cx <= 0 || clientSizePx.cy <= 0)
        return "the on-screen placement needs a window and a client size";
    const DxUi::TestSupport::ScopedWindowDpiContext context(hwnd);
    const auto style   = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const auto exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    RECT outer{0, 0, clientSizePx.cx, clientSizePx.cy};
    if (AdjustWindowRectExForDpi(&outer, style, FALSE, exStyle, GetDpiForWindow(hwnd)) == FALSE)
        return "the on-screen placement could not compute the window's frame";
    const LONG width  = outer.right - outer.left;
    const LONG height = outer.bottom - outer.top;
    POINT pointer{};
    if (GetCursorPos(&pointer) == FALSE)
        return "the on-screen placement could not read the pointer position";

    struct Search
    {
        LONG width          = 0;
        LONG height         = 0;
        POINT pointer       = {};
        size_t monitors     = 0u;
        size_t at120        = 0u;
        bool found          = false;
        RECT best           = {};
        double bestDistance = -1.0;
    } search{width, height, pointer};
    // The distance from the pointer to the nearest point of a rectangle; 0 when the pointer is inside it.
    const auto distanceTo = [](const RECT& rect, POINT point) noexcept
    {
        const double dx = std::max({static_cast<double>(rect.left - point.x), 0.0, static_cast<double>(point.x - (rect.right - 1))});
        const double dy = std::max({static_cast<double>(rect.top - point.y), 0.0, static_cast<double>(point.y - (rect.bottom - 1))});
        return std::sqrt(dx * dx + dy * dy);
    };
    struct Callback
    {
        Search* search;
        decltype(distanceTo)* distance;
    } callback{&search, &distanceTo};
    EnumDisplayMonitors(nullptr,
                        nullptr,
                        [](HMONITOR monitor, HDC, LPRECT, LPARAM data) noexcept -> BOOL
    {
        auto& state = *reinterpret_cast<Callback*>(data);
        auto& s     = *state.search;
        ++s.monitors;
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info) == FALSE)
            return TRUE;
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) == FALSE || mode.dmDisplayFrequency != 120u)
            return TRUE;
        ++s.at120;
        const RECT& work = info.rcWork;
        if (work.right - work.left < s.width || work.bottom - work.top < s.height)
            return TRUE;
        for (int corner = 0; corner < 4; ++corner)
        {
            const LONG left = (corner & 1) != 0 ? work.right - s.width : work.left;
            const LONG top  = (corner & 2) != 0 ? work.bottom - s.height : work.top;
            const RECT candidate{left, top, left + s.width, top + s.height};
            const double distance = (*state.distance)(candidate, s.pointer);
            if (distance > s.bestDistance)
            {
                s.bestDistance = distance;
                s.best         = candidate;
                s.found        = true;
            }
        }
        return TRUE;
    },
                        reinterpret_cast<LPARAM>(&callback));
    if (! search.found)
        return std::format("the on-screen placement found no monitor at 120 Hz that can hold the {}x{} client area ({} monitors, {} at 120 Hz)",
                           clientSizePx.cx,
                           clientSizePx.cy,
                           search.monitors,
                           search.at120);
    if (search.bestDistance <= 0.0)
        return "the on-screen placement found the pointer inside every rectangle that could hold the window on a 120 Hz monitor";
    if (SetWindowPos(
            hwnd, HWND_TOPMOST, search.best.left, search.best.top, width, height, SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING | SWP_SHOWWINDOW) ==
        FALSE)
        return "the on-screen placement could not show the window";
    // The frame the system actually applies can differ from the estimate; correct by the measured difference (bounded), keeping the
    // top left corner.
    RECT client{};
    for (int attempt = 0; attempt < 3 && GetClientRect(hwnd, &client) != FALSE && (client.right != clientSizePx.cx || client.bottom != clientSizePx.cy);
         ++attempt)
    {
        RECT window{};
        if (GetWindowRect(hwnd, &window) == FALSE)
            return "the on-screen placement could not read the window rectangle";
        if (SetWindowPos(hwnd,
                         nullptr,
                         0,
                         0,
                         (window.right - window.left) + (clientSizePx.cx - client.right),
                         (window.bottom - window.top) + (clientSizePx.cy - client.bottom),
                         SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING | SWP_NOMOVE | SWP_NOZORDER) == FALSE)
            return "the on-screen placement could not correct the window size";
    }
    if (GetClientRect(hwnd, &client) == FALSE || client.right != clientSizePx.cx || client.bottom != clientSizePx.cy)
        return "the on-screen placement did not give the window the requested client size";
    POINT origin{0, 0};
    ClientToScreen(hwnd, &origin);
    const RECT clientOnScreen{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    HMONITOR monitor = MonitorFromRect(&clientOnScreen, MONITOR_DEFAULTTONULL);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (monitor == nullptr || GetMonitorInfoW(monitor, &monitorInfo) == FALSE || clientOnScreen.left < monitorInfo.rcMonitor.left ||
        clientOnScreen.top < monitorInfo.rcMonitor.top || clientOnScreen.right > monitorInfo.rcMonitor.right ||
        clientOnScreen.bottom > monitorInfo.rcMonitor.bottom)
        return "the on-screen placement left part of the client area off the monitor";
    POINT after{};
    if (GetCursorPos(&after) == FALSE || distanceTo(clientOnScreen, after) <= 0.0)
        return "the pointer is inside the client area of the on-screen window";
    return {};
}

[[nodiscard]] const char* PrototypeName(ScrollPrototypeForTest prototype) noexcept
{
    switch (prototype)
    {
        case ScrollPrototypeForTest::Band: return "band";
        case ScrollPrototypeForTest::Layer: return "layer";
        case ScrollPrototypeForTest::Off: break;
    }
    return "off";
}

// The process-wide switch for one case; Off again afterwards.
class ScopedPrototype final
{
public:
    explicit ScopedPrototype(ScrollPrototypeForTest prototype) noexcept : _previous(DxUi::Detail::GetScrollPrototypeForTest())
    {
        DxUi::Detail::SetScrollPrototypeForTest(prototype);
    }
    ~ScopedPrototype()
    {
        DxUi::Detail::SetScrollPrototypeForTest(_previous);
    }
    ScopedPrototype(const ScopedPrototype&)            = delete;
    ScopedPrototype& operator=(const ScopedPrototype&) = delete;
    ScopedPrototype(ScopedPrototype&&)                 = delete;
    ScopedPrototype& operator=(ScopedPrototype&&)      = delete;

private:
    ScrollPrototypeForTest _previous = ScrollPrototypeForTest::Off;
};

// FX9 (default variant) live on a WindowHost of a non-activating, per-monitor aware test window placed off every monitor at the
// bottom of the z-order, with a client area of exactly the variant's pixels at the variant's DPI.
class ScrollWindow final : public HostPort
{
public:
    ScrollWindow(DxUi::WindowHost::PresentationMode mode, bool forceWarp, bool onScreen = false) : _window(mode, forceWarp)
    {
        _window.SetMessageObserver(&ScrollWindow::ObserveMessage, this);
        auto& host = _window.Host();
        host.DebugSetAnimationClockForTest(_now);
        auto theme          = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion = Fx9::kDefinition.reducedMotion;
        host.SetTheme(theme);
        _window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        const Variant& variant = Fx9::kVariants[0];
        Resize(variant.width, variant.height, variant.dpi);
        const SIZE client{static_cast<LONG>(variant.width), static_cast<LONG>(variant.height)};
        if (onScreen)
        {
            const std::string refusal = PlaceWindowOnScreen(Hwnd(), client);
            Require(refusal.empty(), refusal.c_str());
        }
        else
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(Hwnd(), client),
                    "the W0.10 window shows without activation, off-screen, with the variant's client size");
        _scenario = Fx9::kDefinition.create();
        _context.emplace(Context{Host::Window, variant, host, *this});
        RequireSucceeded(_scenario->Build(*_context), "FX9 builds on the window host");
        Frame();
    }
    ~ScrollWindow() override
    {
        _context.reset();
    }
    ScrollWindow(const ScrollWindow&)            = delete;
    ScrollWindow& operator=(const ScrollWindow&) = delete;
    ScrollWindow(ScrollWindow&&)                 = delete;
    ScrollWindow& operator=(ScrollWindow&&)      = delete;

    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window.Hwnd();
    }
    void Step(size_t phase, size_t step)
    {
        _scenario->Step(*_context, phase, step);
    }
    // One wheel event at the Grid's centre (FX9's layout: the Grid spans 8 DIP to 66% of the width less 4, 8 DIP from top and bottom).
    void Wheel(float delta)
    {
        const Variant& variant = Fx9::kVariants[0];
        const float scale      = variant.dpi / 96.0f;
        const float width      = static_cast<float>(variant.width) / scale;
        const float height     = static_cast<float>(variant.height) / scale;
        const float right      = std::floor(width * 0.66f) - 4.0f;
        DxUi::PointerEvent event{DxUi::PointerAction::Wheel, (8.0f + right) * 0.5f * scale, height * 0.5f * scale};
        event.wheelDelta = delta;
        static_cast<void>(Pointer(event));
    }
    // Posted messages other than timers, then the host's paint, which renders at once with a frame-latency credit (W3.6).
    void Frame()
    {
        constexpr UINT kSystemTimer = 0x0118u;
        MSG message{};
        for (size_t count = 0u; count < 4096u; ++count)
        {
            if (! PeekMessageW(&message, nullptr, 0u, WM_TIMER - 1u, PM_REMOVE) && ! PeekMessageW(&message, nullptr, kSystemTimer + 1u, 0xFFFFu, PM_REMOVE))
                break;
            // Off every monitor, the system posts WM_MOUSELEAVE as soon as the host tracks the pointer; FX9's hover must stay.
            if (message.message == WM_MOUSELEAVE && message.hwnd == Hwnd())
                continue;
            if (message.message == WM_PAINT && message.hwnd == Hwnd())
            {
                Paint();
                continue;
            }
            static_cast<void>(DispatchQueuedMessageForTest(message));
        }
        Paint();
    }
    void Paint()
    {
        if (GetUpdateRect(Hwnd(), nullptr, FALSE) == FALSE)
            return;
        Require(AwaitFrameCreditForTest(Host()), "the W0.10 host takes a frame credit");
        static_cast<void>(UpdateWindow(Hwnd()));
    }

    bool Pointer(const DxUi::PointerEvent& event) override
    {
        const auto x          = static_cast<LONG>(std::lround(event.xPixels));
        const auto y          = static_cast<LONG>(std::lround(event.yPixels));
        const LPARAM position = MAKELPARAM(static_cast<short>(x), static_cast<short>(y));
        switch (event.action)
        {
            case DxUi::PointerAction::Move: SendMessageW(Hwnd(), WM_MOUSEMOVE, 0u, position); break;
            case DxUi::PointerAction::Wheel:
            {
                POINT screen{x, y};
                static_cast<void>(ClientToScreen(Hwnd(), &screen));
                SendMessageW(Hwnd(),
                             WM_MOUSEWHEEL,
                             MAKEWPARAM(0u, static_cast<short>(std::lround(event.wheelDelta))),
                             MAKELPARAM(static_cast<short>(screen.x), static_cast<short>(screen.y)));
                break;
            }
            case DxUi::PointerAction::Down:
            case DxUi::PointerAction::Up:
            case DxUi::PointerAction::MiddleDown:
            case DxUi::PointerAction::MiddleUp:
            case DxUi::PointerAction::Leave:
            case DxUi::PointerAction::Cancel: Require(false, "FX9 sends only pointer moves and wheel notches"); break;
        }
        return true;
    }
    bool Key(UINT virtualKey, bool down, UINT) override
    {
        SendMessageW(Hwnd(), down ? WM_KEYDOWN : WM_KEYUP, virtualKey, down ? 1 : static_cast<LPARAM>(0xC0000001u));
        return true;
    }
    bool Character(wchar_t character, UINT) override
    {
        SendMessageW(Hwnd(), WM_CHAR, character, 1);
        return true;
    }
    void AdvanceTime(uint64_t milliseconds) override
    {
        _now += milliseconds;
        Host().DebugSetAnimationClockForTest(_now);
        static_cast<void>(Host().DebugAnimationTickForTest(_now));
    }
    void Resize(UINT width, UINT height, float dpi) override
    {
        const HWND hwnd = Hwnd();
        RECT outer{};
        GetWindowRect(hwnd, &outer);
        if (Host().GetDpi() != dpi)
        {
            const auto value = static_cast<WORD>(std::lround(dpi));
            bool handled     = false;
            static_cast<void>(Host().HandleMessage(hwnd, WM_DPICHANGED, MAKEWPARAM(value, value), reinterpret_cast<LPARAM>(&outer), handled));
            Require(Host().GetDpi() == dpi, "the W0.10 host takes FX9's DPI");
        }
        RECT client{};
        GetWindowRect(hwnd, &outer);
        GetClientRect(hwnd, &client);
        SetWindowPos(hwnd,
                     nullptr,
                     0,
                     0,
                     (outer.right - outer.left) - (client.right - client.left) + static_cast<LONG>(width),
                     (outer.bottom - outer.top) - (client.bottom - client.top) + static_cast<LONG>(height),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    [[nodiscard]] uint64_t NowMs() const noexcept override
    {
        return _now;
    }

private:
    // Messages other threads send (a desktop UI Automation client) are answered without the host, as the fixture runner does.
    static bool ObserveMessage(void*, UINT, WPARAM, LPARAM)
    {
        return (InSendMessageEx(nullptr) & (ISMEX_SEND | ISMEX_NOTIFY | ISMEX_CALLBACK)) != 0u;
    }

    std::unique_ptr<Scenario> _scenario; // declared first: the window and its host go first
    AttachedHostWindow _window;
    std::optional<Context> _context;
    uint64_t _now = kClockOriginMs;
};

// FX9's warm-up and hover phases, a frame after each step.
void RunFx9Preamble(ScrollWindow& window)
{
    for (size_t step = 0u; step < Fx9::kWarmSteps; ++step)
    {
        window.Step(0u, step);
        window.Frame();
    }
    for (size_t step = 0u; step < Fx9::kHoverSteps; ++step)
    {
        window.Step(Fx9::kHoverPhase, step);
        window.Frame();
    }
}

// Reads the presented image until `shown` accepts it; a pending paint renders first (PrintWindow would paint it).
PresentedCaptureStatus CaptureWhen(ScrollWindow& window, const std::function<bool(const PresentedWindowImage&)>& shown, PresentedWindowImage& image)
{
    PresentedCaptureStatus status = PresentedCaptureStatus::PaintPending;
    for (int attempt = 0; attempt < 8 && status == PresentedCaptureStatus::PaintPending; ++attempt)
    {
        status = DxUi::TestSupport::WaitForPresentedFrame(window.Hwnd(), shown, image, RGB(0xF0, 0x80, 0x00), 60u);
        if (status == PresentedCaptureStatus::PaintPending)
            window.Frame();
    }
    return status;
}

struct PixelDifference
{
    size_t count = 0u;
    RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
};

[[nodiscard]] PixelDifference Difference(const PresentedWindowImage& a, const PresentedWindowImage& b) noexcept
{
    PixelDifference d{};
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
    {
        d.count = SIZE_MAX;
        return d;
    }
    for (UINT y = 0u; y < a.heightPx; ++y)
        for (UINT x = 0u; x < a.widthPx; ++x)
        {
            const size_t index = (static_cast<size_t>(y) * a.widthPx + x) * 4u;
            if (std::memcmp(&a.bgraPixels[index], &b.bgraPixels[index], 4u) == 0)
                continue;
            ++d.count;
            d.box.left   = std::min(d.box.left, static_cast<LONG>(x));
            d.box.top    = std::min(d.box.top, static_cast<LONG>(y));
            d.box.right  = std::max(d.box.right, static_cast<LONG>(x) + 1);
            d.box.bottom = std::max(d.box.bottom, static_cast<LONG>(y) + 1);
        }
    return d;
}

enum class PixelOutcome : uint8_t
{
    Passed,
    NoHardwareAdapter,
    NoInteractiveDesktop,
};

// One adapter, one presentation mode, one prototype: FX9's warm-up and hover, then 24 notches down (FX9's step), 4 steps of ten
// notches (more than the viewport: outside the gate, the prototype must fall back to a whole repaint) and 6 notches up. After every
// step the presented image of the prototype window equals that of a reference window stepped the same way and repainted whole.
PixelOutcome RunPixelCase(bool forceWarp, DxUi::WindowHost::PresentationMode mode, ScrollPrototypeForTest prototype)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return PixelOutcome::NoInteractiveDesktop;
    const bool composition     = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    const std::string caseName = std::format("{}-{}-{}", forceWarp ? "warp" : "hardware", composition ? "composition" : "hwnd", PrototypeName(prototype));
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the W0.10 windows are per-monitor DPI aware");
    const ScopedPrototype scopedPrototype(prototype);
    ScrollWindow reference(mode, forceWarp);
    ScrollWindow probe(mode, forceWarp);
    const auto adapter = PresentedFrameTests::ReadAdapterIdentity(probe.Host());
    if (forceWarp)
        Require(adapter.software, "the WARP case renders on a software adapter");
    else if (adapter.software)
        return PixelOutcome::NoHardwareAdapter;
    RunFx9Preamble(reference);
    RunFx9Preamble(probe);

    struct Kind
    {
        const char* name;
        float delta;
        size_t steps;
        bool expectPrototype;
    };
    // The layer goes on long enough to be rebuilt near the end of its surface (about every 100 notches).
    const bool layer = prototype == ScrollPrototypeForTest::Layer;
    const std::array kinds{Kind{"notch-down", -120.0f, layer ? 110u : 24u, true}, Kind{"page-down", -1200.0f, 4u, false}, Kind{"notch-up", 120.0f, 6u, true}};
    const std::filesystem::path evidence =
        FindRepoRootForDxUiTests() / L".build" / L"test-artifacts" / L"w0-10" /
        std::filesystem::path(std::format("{}-{}", PresentedFrameTests::PlatformName(), PresentedFrameTests::ConfigurationName()));
    PresentedWindowImage previousReference;
    Require(CaptureWhen(reference, {}, previousReference) == PresentedCaptureStatus::Captured, "the reference window's first image");
    size_t stepIndex = 0u, failures = 0u, prototypeFrames = 0u, expectedPrototypeFrames = 0u, wholeOnLargeSteps = 0u;
    bool saved = false;
    for (const Kind& kind : kinds)
        for (size_t step = 0u; step < kind.steps; ++step, ++stepIndex)
        {
            // The clock's tick and any message still queued (the hover phase's last ones, on a fast build) paint in a frame of their own,
            // so the frame measured below holds the wheel notch alone.
            probe.AdvanceTime(8u);
            probe.Frame();
            const auto before = DxUi::Detail::GetScrollPrototypeStatisticsForTest();
            probe.Wheel(kind.delta);
            probe.Frame();
            const auto after        = DxUi::Detail::GetScrollPrototypeStatisticsForTest();
            const bool viaPrototype = after.scrollFrames == before.scrollFrames + 1u;
            prototypeFrames += viaPrototype ? 1u : 0u;
            expectedPrototypeFrames += kind.expectPrototype ? 1u : 0u;
            wholeOnLargeSteps += ! kind.expectPrototype && ! viaPrototype ? 1u : 0u;
            if (kind.expectPrototype && ! viaPrototype)
                std::cerr << std::format("    [W0.10] {} step {} ({}): not through the prototype; frames whole {}, fallbacks {} (not pure {}, made whole "
                                         "by the region path {})\n",
                                         caseName,
                                         stepIndex,
                                         kind.name,
                                         after.wholeFrames - before.wholeFrames,
                                         after.fallbacks - before.fallbacks,
                                         after.fallbacksNotPure - before.fallbacksNotPure,
                                         after.fallbacksRegionWhole - before.fallbacksRegionWhole);
            // The reference: the same input, plus an invalidation the prototype cannot attribute to the scroll, so it paints whole.
            reference.AdvanceTime(8u);
            reference.Frame();
            reference.Wheel(kind.delta);
            reference.Host().Invalidate();
            reference.Frame();
            PresentedWindowImage expected;
            Require(CaptureWhen(reference, [&](const PresentedWindowImage& image) { return image.bgraPixels != previousReference.bgraPixels; }, expected) ==
                        PresentedCaptureStatus::Captured,
                    "the reference window shows its new frame");
            previousReference = expected;
            PresentedWindowImage actual;
            const auto status = CaptureWhen(probe, [&](const PresentedWindowImage& image) { return image.bgraPixels == expected.bgraPixels; }, actual);
            if (status == PresentedCaptureStatus::Captured)
                continue;
            Require(status == PresentedCaptureStatus::FrameNotShown, "the prototype window's presented image is readable");
            const PixelDifference d = Difference(actual, expected);
            ++failures;
            std::cerr << std::format("    [W0.10] {} step {} ({}): {} differing pixels in ({},{})-({},{}); via prototype {}\n",
                                     caseName,
                                     stepIndex,
                                     kind.name,
                                     d.count,
                                     d.box.left,
                                     d.box.top,
                                     d.box.right,
                                     d.box.bottom,
                                     viaPrototype ? 1 : 0);
            if (! saved)
            {
                saved = true;
                PresentedFrameTests::SaveImage(
                    evidence, caseName + std::format("-step{}-presented", stepIndex), actual.widthPx, actual.heightPx, actual.bgraPixels);
                PresentedFrameTests::SaveImage(
                    evidence, caseName + std::format("-step{}-whole-repaint", stepIndex), expected.widthPx, expected.heightPx, expected.bgraPixels);
            }
        }
    const auto statistics = DxUi::Detail::GetScrollPrototypeStatisticsForTest();
    std::cerr << std::format("    [W0.10] pixels {} adapter=\"{}\" steps={} differingSteps={} prototypeFrames={} of {} expected, whole frames on the "
                             "page steps {} of 4, fallbacks so far {}, present failures so far {}, layer bytes {}, layer builds {}\n",
                             caseName,
                             adapter.description,
                             stepIndex,
                             failures,
                             prototypeFrames,
                             expectedPrototypeFrames,
                             wholeOnLargeSteps,
                             statistics.fallbacks,
                             statistics.presentFailures,
                             statistics.layerBytes,
                             statistics.layerBuilds)
              << std::flush;
    Require(! layer || statistics.layerBuilds >= 3u, "W0.10: the layer was built, rebuilt near the end of its surface and rebuilt after the page steps");
    Require(failures == 0u, "W0.10: the prototype's presented image equals a whole repaint after every scroll step");
    Require(prototypeFrames == expectedPrototypeFrames && wholeOnLargeSteps == 4u,
            "W0.10: every notch step went through the prototype and every page step fell back to a whole repaint");
    return PixelOutcome::Passed;
}

template <class Body> void RunOnFixtureThread(Body&& body)
{
    std::exception_ptr failure;
    uint64_t blockedActivations = 0u, blockedFocus = 0u;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the W0.10 fixture cannot activate or focus desktop windows");
            body();
            blockedActivations = blocker.BlockedActivationCount();
            blockedFocus       = blocker.BlockedFocusCount();
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
    Require(blockedActivations == 0u && blockedFocus == 0u, "the W0.10 fixture never tried to activate or focus");
}

// --- Timed run ---------------------------------------------------------------------------------------------------------------

struct PresentRecords
{
    std::vector<uint64_t> qpc;
    std::vector<int32_t> results;
    size_t overflow = 0u;
    static void Sink(void* context, const Trace::Record& record) noexcept
    {
        auto& self = *static_cast<PresentRecords*>(context);
        if (record.event != Trace::Event::Present)
            return;
        if (self.qpc.size() == self.qpc.capacity())
        {
            ++self.overflow;
            return;
        }
        self.qpc.push_back(record.qpcTimestamp);
        self.results.push_back(record.result);
    }
};

[[nodiscard]] uint64_t ThreadCycles() noexcept
{
    ULONG64 cycles = 0u;
    static_cast<void>(QueryThreadCycleTime(GetCurrentThread(), &cycles));
    return cycles;
}

[[nodiscard]] uint64_t Qpc() noexcept
{
    LARGE_INTEGER value{};
    static_cast<void>(QueryPerformanceCounter(&value));
    return static_cast<uint64_t>(value.QuadPart);
}

[[nodiscard]] double Percentile(std::vector<double> values, double fraction)
{
    if (values.empty())
        return 0.0;
    std::sort(values.begin(), values.end());
    const auto index = static_cast<size_t>(std::clamp(fraction * static_cast<double>(values.size() - 1u) + 0.5, 0.0, static_cast<double>(values.size() - 1u)));
    return values[index];
}

struct VideoMemory
{
    bool applicable        = false;
    uint64_t localBytes    = 0u;
    uint64_t nonLocalBytes = 0u;
};

// IDXGIAdapter3::QueryVideoMemoryInfo for the adapter the host renders on (W0.3's method; WARP: not applicable).
[[nodiscard]] VideoMemory QueryHostVideoMemory(DxUi::ControlHost& host)
{
    VideoMemory memory{};
    ID2D1DeviceContext* const context = host.GetDeviceContext();
    if (! context)
        return memory;
    wil::com_ptr_nothrow<ID2D1Device> device;
    context->GetDevice(device.put());
    wil::com_ptr_nothrow<ID2D1Device2> device2;
    wil::com_ptr_nothrow<IDXGIDevice> dxgi;
    wil::com_ptr_nothrow<IDXGIAdapter> adapter;
    wil::com_ptr_nothrow<IDXGIAdapter3> adapter3;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(device.query_to(device2.put())) || FAILED(device2->GetDxgiDevice(dxgi.put())) || FAILED(dxgi->GetAdapter(adapter.put())) ||
        FAILED(adapter.query_to(adapter3.put())) || FAILED(adapter3->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u)
        return memory;
    DXGI_QUERY_VIDEO_MEMORY_INFO local{}, nonLocal{};
    if (FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(adapter3->QueryVideoMemoryInfo(0u, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal)))
        return memory;
    memory.applicable    = true;
    memory.localBytes    = local.CurrentUsage;
    memory.nonLocalBytes = nonLocal.CurrentUsage;
    return memory;
}

// One frame-statistics sample of the timed run, read after a frame: the swap chain's present-call count and its last displayed present.
struct PresentSample
{
    UINT presentCallCount    = 0u; // IDXGISwapChain::GetLastPresentCount
    UINT presentCount        = 0u; // DXGI_FRAME_STATISTICS::PresentCount: the last present displayed
    UINT presentRefreshCount = 0u; // DXGI_FRAME_STATISTICS::PresentRefreshCount: the vertical blank it was displayed at
    UINT syncRefreshCount    = 0u;
    int64_t syncQpcTime      = 0;
};

struct MissedFrameWindow
{
    bool valid = false;
    PresentSample first{};
    PresentSample last{};
    int64_t presents  = 0; // presents displayed after the first sample's, up to the last sample's
    int64_t refreshes = 0; // vertical blanks between the two displayed presents
    int64_t missed    = 0; // refreshes - presents: blanks that showed no new frame of the grid phase
};

// The presents of the grid phase let through before the first sample: the swap chain's queue has reached its steady depth by then.
constexpr UINT kMissedFrameSettlePresents = 8u;

// Both samples lie inside the measured grid phase. The first is the first sample whose displayed present is a present of the grid phase
// past its first kMissedFrameSettlePresents (baselinePresentCount: the present-call count before the phase's first frame); before the
// repair it was the first sample of all, whose displayed present was still the preamble's, so the count took in the idle blanks before
// the phase (3 in every judged run of 7 December 2026). The last is the last sample, read after four compositor flushes past the
// phase's last frame: its displayed present is the phase's final present, or one of its last few while the compositor is behind.
[[nodiscard]] MissedFrameWindow SelectMissedFrameWindow(const std::vector<PresentSample>& samples, UINT baselinePresentCount) noexcept
{
    MissedFrameWindow window{};
    for (const PresentSample& sample : samples)
    {
        if (! window.valid)
        {
            if (sample.presentCount <= baselinePresentCount + kMissedFrameSettlePresents)
                continue;
            window.valid = true;
            window.first = sample;
        }
        window.last = sample;
    }
    if (! window.valid)
        return window;
    window.presents  = static_cast<int64_t>(window.last.presentCount) - static_cast<int64_t>(window.first.presentCount);
    window.refreshes = static_cast<int64_t>(window.last.presentRefreshCount) - static_cast<int64_t>(window.first.presentRefreshCount);
    window.missed    = window.refreshes - window.presents;
    return window;
}

void RunTimed(const std::filesystem::path& output)
{
    const std::wstring presentation = EnvironmentValue(L"DXUI_W010_PRESENTATION");
    const std::wstring adapterName  = EnvironmentValue(L"DXUI_W010_ADAPTER");
    const std::wstring stepName     = EnvironmentValue(L"DXUI_W010_STEP");
    const std::wstring framesText   = EnvironmentValue(L"DXUI_W010_FRAMES");
    const bool composition          = presentation == L"composition";
    const bool forceWarp            = adapterName == L"warp";
    const bool large                = stepName == L"large";
    Require(presentation.empty() || presentation == L"hwnd" || composition, "DXUI_W010_PRESENTATION is hwnd or composition");
    Require(adapterName.empty() || adapterName == L"hardware" || forceWarp, "DXUI_W010_ADAPTER is hardware or warp");
    Require(stepName.empty() || stepName == L"fx9" || large, "DXUI_W010_STEP is fx9 or large");
    size_t frames = Fx9::kScrollSteps;
    if (! framesText.empty())
    {
        frames = 0u;
        for (const wchar_t c : framesText)
        {
            Require(c >= L'0' && c <= L'9' && frames < 1'000'000u, "DXUI_W010_FRAMES is a whole number");
            frames = frames * 10u + static_cast<size_t>(c - L'0');
        }
    }
    Require(frames >= 10u, "a W0.10 run has at least 10 frames");
    const ScrollPrototypeForTest prototype = DxUi::Detail::GetScrollPrototypeForTest();
    Require(prototype != ScrollPrototypeForTest::Layer || composition, "the Layer prototype runs in CompositionSwapChain only");
    const auto mode = composition ? DxUi::WindowHost::PresentationMode::CompositionSwapChain : DxUi::WindowHost::PresentationMode::HwndSwapChain;

    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the W0.10 window is per-monitor DPI aware");
    const std::wstring placement = EnvironmentValue(L"DXUI_W010_PLACEMENT");
    Require(placement.empty() || placement == L"onscreen", "DXUI_W010_PLACEMENT is onscreen or unset");
    const bool onScreen = placement == L"onscreen";
    ScrollWindow window(mode, forceWarp, onScreen);
    auto& host            = window.Host();
    const auto adapter    = PresentedFrameTests::ReadAdapterIdentity(host);
    const bool pacedChain = host.DebugGetFramePacerStateForTest().paced;
    RECT windowRect{};
    static_cast<void>(GetWindowRect(window.Hwnd(), &windowRect));
    RunFx9Preamble(window);
    // Let the preamble's frames retire.
    for (int index = 0; index < 4; ++index)
        static_cast<void>(DwmFlush());

    PresentRecords records;
    records.qpc.reserve(frames + 64u);
    records.results.reserve(frames + 64u);
    std::vector<double> cycles, stepUs;
    cycles.reserve(frames);
    stepUs.reserve(frames);
    std::vector<int32_t> statuses;
    // The present-call count before the grid phase: its presents are the ones after it (SelectMissedFrameWindow).
    UINT baselinePresentCount = 0u;
    {
        DXGI_FRAME_STATISTICS preamble{};
        static_cast<void>(host.DebugGetPresentStatisticsForTest(baselinePresentCount, preamble));
    }
    std::vector<PresentSample> presentSamples;
    presentSamples.reserve(frames + 8u);
    const auto sampleOf = [](UINT count, const DXGI_FRAME_STATISTICS& stats) noexcept
    { return PresentSample{count, stats.PresentCount, stats.PresentRefreshCount, stats.SyncRefreshCount, stats.SyncQPCTime.QuadPart}; };
    size_t statisticsFailures = 0u, framesWithoutPresent = 0u;
    const auto before           = DxUi::Detail::GetScrollPrototypeStatisticsForTest();
    const uint64_t qpcFrequency = []
    {
        LARGE_INTEGER value{};
        static_cast<void>(QueryPerformanceFrequency(&value));
        return static_cast<uint64_t>(value.QuadPart);
    }();
    FILETIME creation{}, exitTime{}, kernel0{}, user0{}, kernel1{}, user1{};
    static_cast<void>(GetThreadTimes(GetCurrentThread(), &creation, &exitTime, &kernel0, &user0));
    // The host's public frame metrics: wall time of its render (paint and EndDraw) and of its Present, per frame.
    struct FrameMetrics
    {
        uint64_t renderUs  = 0u;
        uint64_t presentUs = 0u;
    } frameMetrics;
    std::vector<double> renderUs, presentUs;
    renderUs.reserve(frames);
    presentUs.reserve(frames);
    uint64_t pixelsPainted         = 0u;
    const uint64_t snapshotsBefore = DxUi::DebugGetAccessibilitySnapshotBuildCountForTest();
    DxUi::SetFrameMetricSink(
        [](void* context, std::wstring_view metric, uint64_t value) noexcept
    {
        auto& metrics = *static_cast<FrameMetrics*>(context);
        if (metric == L"dxui.frame.render_us")
            metrics.renderUs += value;
        else if (metric == L"dxui.frame.present_us")
            metrics.presentUs += value;
    },
        &frameMetrics);
    const auto clearMetricSink = wil::scope_exit([] { DxUi::SetFrameMetricSink(nullptr, nullptr); });
    const uint64_t qpc0        = Qpc();
    const uint64_t ticks0      = NativeWorkTests::ReadCallTicks();
    {
        Trace::InstallSinkForTest(&PresentRecords::Sink, &records);
        const auto removeSink = wil::scope_exit([] { Trace::InstallSinkForTest(nullptr, nullptr); });
        for (size_t step = 0u; step < frames; ++step)
        {
            // The pacer's credit: the previous frame retired (W3.6). Waiting is not the frame's work.
            Require(AwaitFrameCreditForTest(host), "the W0.10 host takes a frame credit");
            const DxUi::Detail::WorkCounterScope work;
            const uint64_t c0 = ThreadCycles();
            const uint64_t t0 = Qpc();
            if (large)
            {
                window.AdvanceTime(step % 3u == 2u ? 9u : 8u);
                window.Wheel(-1200.0f);
            }
            else
                window.Step(Fx9::kGridPhase, step % Fx9::kScrollSteps);
            window.Frame();
            cycles.push_back(static_cast<double>(ThreadCycles() - c0));
            stepUs.push_back(static_cast<double>(Qpc() - t0) * 1.0e6 / static_cast<double>(qpcFrequency));
            const auto delta = work.Delta();
            framesWithoutPresent += delta.frame.presents == 0u ? 1u : 0u;
            pixelsPainted += delta.frame.pixelsPainted;
            renderUs.push_back(static_cast<double>(frameMetrics.renderUs));
            presentUs.push_back(static_cast<double>(frameMetrics.presentUs));
            frameMetrics = FrameMetrics{};
            UINT count   = 0u;
            DXGI_FRAME_STATISTICS stats{};
            if (! host.DebugGetPresentStatisticsForTest(count, stats) || stats.PresentCount == 0u)
            {
                ++statisticsFailures;
                continue;
            }
            presentSamples.push_back(sampleOf(count, stats));
        }
    }
    // The last presents retire; their statistics close the run.
    for (int index = 0; index < 4; ++index)
    {
        static_cast<void>(DwmFlush());
        UINT count = 0u;
        DXGI_FRAME_STATISTICS stats{};
        if (host.DebugGetPresentStatisticsForTest(count, stats) && stats.PresentCount != 0u)
            presentSamples.push_back(sampleOf(count, stats));
    }
    const uint64_t qpc1   = Qpc();
    const uint64_t ticks1 = NativeWorkTests::ReadCallTicks();
    static_cast<void>(GetThreadTimes(GetCurrentThread(), &creation, &exitTime, &kernel1, &user1));
    const auto fileTime           = [](const FILETIME& value) { return (static_cast<uint64_t>(value.dwHighDateTime) << 32u) | value.dwLowDateTime; };
    const double threadCpuSeconds = static_cast<double>((fileTime(kernel1) - fileTime(kernel0)) + (fileTime(user1) - fileTime(user0))) / 1.0e7;
    const double elapsedSeconds   = static_cast<double>(qpc1 - qpc0) / static_cast<double>(qpcFrequency);
    const double ticksPerSecond   = elapsedSeconds > 0.0 ? static_cast<double>(ticks1 - ticks0) / elapsedSeconds : 0.0;
    const auto after              = DxUi::Detail::GetScrollPrototypeStatisticsForTest();

    PROCESS_MEMORY_COUNTERS_EX processMemory{};
    processMemory.cb = sizeof(processMemory);
    static_cast<void>(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&processMemory), sizeof(processMemory)));
    const VideoMemory video = QueryHostVideoMemory(host);

    // Missed frames: the vertical blanks between two displayed presents of the grid phase, both past its settling presents, less the
    // presents displayed between them (SelectMissedFrameWindow).
    const MissedFrameWindow missedWindow = SelectMissedFrameWindow(presentSamples, baselinePresentCount);
    const bool haveFirst                 = missedWindow.valid;
    const PresentSample& firstSample     = missedWindow.first;
    const PresentSample& lastSample      = missedWindow.last;
    const int64_t presentDelta           = missedWindow.presents;
    const int64_t refreshDelta           = missedWindow.refreshes;
    const int64_t syncRefreshDelta = haveFirst ? static_cast<int64_t>(lastSample.syncRefreshCount) - static_cast<int64_t>(firstSample.syncRefreshCount) : 0;
    const int64_t syncQpcDelta     = haveFirst ? lastSample.syncQpcTime - firstSample.syncQpcTime : 0;
    const double refreshHz         = syncQpcDelta > 0 && syncRefreshDelta > 0
                                         ? static_cast<double>(syncRefreshDelta) * static_cast<double>(qpcFrequency) / static_cast<double>(syncQpcDelta)
                                         : 0.0;
    size_t presentOk = 0u, presentOther = 0u, presentFailed = 0u, presentOccluded = 0u, latePresents = 0u;
    for (const int32_t result : records.results)
    {
        presentOk += result == S_OK ? 1u : 0u;
        presentOccluded += result == DXGI_STATUS_OCCLUDED ? 1u : 0u;
        presentOther += result != S_OK && result >= 0 ? 1u : 0u;
        presentFailed += result < 0 ? 1u : 0u;
    }
    const double periodQpc = refreshHz > 0.0 ? static_cast<double>(qpcFrequency) / refreshHz : 0.0;
    for (size_t index = 1u; index < records.qpc.size(); ++index)
        latePresents += periodQpc > 0.0 && static_cast<double>(records.qpc[index] - records.qpc[index - 1u]) > 1.5 * periodQpc ? 1u : 0u;
    const auto ms = [&](double value) { return ticksPerSecond > 0.0 ? value * 1000.0 / ticksPerSecond : 0.0; };

    if (output.has_parent_path())
        std::filesystem::create_directories(output.parent_path());
    // Every value first: one stream statement per field keeps the evaluation order defined (C4866).
    const double cyclesMedian = Percentile(cycles, 0.5), cyclesP95 = Percentile(cycles, 0.95), cyclesMax = Percentile(cycles, 1.0);
    const double cpuMsMedian = ms(cyclesMedian), cpuMsP95 = ms(cyclesP95), stepUsMedian = Percentile(stepUs, 0.5), stepUsP95 = Percentile(stepUs, 0.95);
    const char* const prototypeName = PrototypeName(prototype);
    const char* const variantLetter = prototype == ScrollPrototypeForTest::Band ? "b" : prototype == ScrollPrototypeForTest::Layer ? "c" : "a";
    const std::string configuration = std::string(PresentedFrameTests::PlatformName()) + '-' + PresentedFrameTests::ConfigurationName();
    const Variant& variant          = Fx9::kVariants[0];
    std::string json;
    json += std::format("{{\"schema\":1,\"item\":\"W0.10\",\"method\":\"dxui-w010-scroll-run-v1\",\"fixture\":\"FX9\",\"fixtureVariant\":\"{}\",\"width\":{},"
                        "\"height\":{},\"dpi\":{}",
                        variant.name,
                        variant.width,
                        variant.height,
                        variant.dpi);
    json += std::format(",\"phase\":\"grid\",\"step\":\"{}\",\"prototype\":\"{}\",\"variant\":\"{}\",\"presentation\":\"{}\",\"configuration\":\"{}\"",
                        large ? "large (10 notches, more than the viewport)" : "fx9 (one notch)",
                        prototypeName,
                        variantLetter,
                        composition ? "CompositionSwapChain" : "HwndSwapChain",
                        configuration);
    json += std::format(",\"adapter\":{{\"description\":\"{}\",\"vendorId\":{},\"deviceId\":{},\"software\":{},\"driverVersion\":\"{}\",\"requested\":\"{}\"}}",
                        adapter.description,
                        adapter.vendorId,
                        adapter.deviceId,
                        adapter.software,
                        adapter.driverVersion,
                        forceWarp ? "warp" : "hardware (the default adapter)");
    json += std::format(",\"window\":{{\"left\":{},\"top\":{},\"placementMode\":\"{}\",\"placement\":\"{}\"}}",
                        windowRect.left,
                        windowRect.top,
                        onScreen ? "on-screen" : "off-screen",
                        onScreen ? "topmost on a 120 Hz monitor, in the work-area corner farthest from the pointer, shown without activation"
                                 : "off every monitor at the bottom of the z-order, shown without activation");
    json += std::format(",\"pacedChain\":{},\"frames\":{},\"elapsedSeconds\":{}", pacedChain, frames, elapsedSeconds);
    json += std::format(",\"statistics\":{{\"available\":{},\"failures\":{},\"firstPresentCount\":{},\"lastPresentCount\":{},\"firstPresentRefreshCount\":{},"
                        "\"lastPresentRefreshCount\":{},\"syncRefreshDelta\":{},\"syncQpcDelta\":{},\"qpcFrequency\":{},\"firstPresentCallCount\":{},"
                        "\"lastPresentCallCount\":{},\"baselinePresentCount\":{},\"settlePresents\":{},\"samples\":{}}}",
                        haveFirst,
                        statisticsFailures,
                        firstSample.presentCount,
                        lastSample.presentCount,
                        firstSample.presentRefreshCount,
                        lastSample.presentRefreshCount,
                        syncRefreshDelta,
                        syncQpcDelta,
                        qpcFrequency,
                        firstSample.presentCallCount,
                        lastSample.presentCallCount,
                        baselinePresentCount,
                        kMissedFrameSettlePresents,
                        presentSamples.size());
    const uint64_t snapshotBuilds = DxUi::DebugGetAccessibilitySnapshotBuildCountForTest() - snapshotsBefore;
    const double renderUsMedian = Percentile(renderUs, 0.5), renderUsP95 = Percentile(renderUs, 0.95);
    const double presentUsMedian = Percentile(presentUs, 0.5), presentUsP95 = Percentile(presentUs, 0.95);
    json += std::format(",\"hostFrame\":{{\"renderUsMedian\":{},\"renderUsP95\":{},\"presentUsMedian\":{},\"presentUsP95\":{},\"pixelsPaintedPerFrame\":{},"
                        "\"accessibilitySnapshotBuilds\":{},\"source\":\"DxUi::SetFrameMetricSink (dxui.frame.render_us, dxui.frame.present_us), work counter "
                        "frame.pixelsPainted\"}}",
                        renderUsMedian,
                        renderUsP95,
                        presentUsMedian,
                        presentUsP95,
                        static_cast<double>(pixelsPainted) / static_cast<double>(frames),
                        snapshotBuilds);
    json += std::format(",\"refreshHzFromStatistics\":{},\"displayedPresents\":{},\"refreshes\":{},\"missedFrames\":{},\"missedFramesMethod\":\"{}\","
                        "\"framesWithoutPresent\":{}",
                        refreshHz,
                        presentDelta,
                        refreshDelta,
                        refreshDelta - presentDelta,
                        "dxui-w010-missed-v2 (both samples in the grid phase, past its first 8 presents)",
                        framesWithoutPresent);
    json += std::format(
        ",\"presents\":{{\"traced\":{},\"overflow\":{},\"ok\":{},\"occluded\":{},\"otherStatus\":{},\"failed\":{},\"intervalsOverOneAndAHalfPeriods\":{}}}",
        records.qpc.size(),
        records.overflow,
        presentOk,
        presentOccluded,
        presentOther,
        presentFailed,
        latePresents);
    json += std::format(
        ",\"uiThread\":{{\"cyclesPerFrameMedian\":{},\"cyclesPerFrameP95\":{},\"cyclesPerFrameMax\":{},\"cpuMsPerFrameMedian\":{},\"cpuMsPerFrameP95\":{},"
        "\"stepWallUsMedian\":{},\"stepWallUsP95\":{},\"threadCpuSeconds\":{},\"cycleTicksPerSecond\":{},"
        "\"cycleClock\":\"QueryThreadCycleTime around input, render and present of each frame (the wait for the frame credit excluded)\"}}",
        cyclesMedian,
        cyclesP95,
        cyclesMax,
        cpuMsMedian,
        cpuMsP95,
        stepUsMedian,
        stepUsP95,
        threadCpuSeconds,
        ticksPerSecond);
    json += std::format(",\"memory\":{{\"privateBytes\":{},\"workingSetBytes\":{},\"peakWorkingSetBytes\":{},\"videoApplicable\":{},\"videoLocalBytes\":{},"
                        "\"videoNonLocalBytes\":{},\"layerBytesEstimate\":{}}}",
                        processMemory.PrivateUsage,
                        processMemory.WorkingSetSize,
                        processMemory.PeakWorkingSetSize,
                        video.applicable,
                        video.localBytes,
                        video.nonLocalBytes,
                        after.layerBytes);
    json += std::format(
        ",\"prototypeStatistics\":{{\"scrollFrames\":{},\"wholeFrames\":{},\"fallbacks\":{},\"presentFailures\":{},\"bandPixels\":{},\"layerBuilds\":{}}}}}\n",
        after.scrollFrames - before.scrollFrames,
        after.wholeFrames - before.wholeFrames,
        after.fallbacks - before.fallbacks,
        after.presentFailures - before.presentFailures,
        after.bandPixels - before.bandPixels,
        after.layerBuilds - before.layerBuilds);
    std::ofstream out(output, std::ios::binary);
    Require(bool(out), "the W0.10 run report opens");
    out << json;
    out.close();
    Require(bool(out), "the W0.10 run report is written");
    const std::string summary =
        std::format("    [W0.10] {} {} {}: {} frames in {:.2f} s, missed {} ({} refreshes, {} displayed; late present intervals in the trace {}), {:.1f} Hz, "
                    "UI cycles median {:.0f}, scroll frames {}, report {}\n",
                    prototypeName,
                    composition ? "composition" : "hwnd",
                    adapter.description,
                    frames,
                    elapsedSeconds,
                    refreshDelta - presentDelta,
                    refreshDelta,
                    presentDelta,
                    latePresents,
                    refreshHz,
                    cyclesMedian,
                    after.scrollFrames - before.scrollFrames,
                    output.string());
    std::cout << summary;
}
} // namespace
#pragma warning(pop)

void TestScrollPrototypePresentedImageEqualsWholeRepaint()
{
    if (EnvironmentValue(L"DXUI_W010_PIXELS") != L"1")
    {
        std::cout << "    [W0.10] pixel check not run: set DXUI_W010_PIXELS=1 (performance-scroll.ps1 does)\n";
        return;
    }
    struct Case
    {
        bool warp;
        DxUi::WindowHost::PresentationMode mode;
        ScrollPrototypeForTest prototype;
    };
    constexpr auto hwnd        = DxUi::WindowHost::PresentationMode::HwndSwapChain;
    constexpr auto composition = DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    constexpr std::array cases{Case{true, hwnd, ScrollPrototypeForTest::Band},
                               Case{true, composition, ScrollPrototypeForTest::Band},
                               Case{true, composition, ScrollPrototypeForTest::Layer},
                               Case{false, hwnd, ScrollPrototypeForTest::Band},
                               Case{false, composition, ScrollPrototypeForTest::Band},
                               Case{false, composition, ScrollPrototypeForTest::Layer}};
    for (const Case& testCase : cases)
    {
        PixelOutcome outcome = PixelOutcome::Passed;
        RunOnFixtureThread([&] { outcome = RunPixelCase(testCase.warp, testCase.mode, testCase.prototype); });
        if (outcome == PixelOutcome::NoInteractiveDesktop)
        {
            SkipDxUiTest("the W0.10 pixel check needs an interactive desktop compositor");
            return;
        }
        if (outcome == PixelOutcome::NoHardwareAdapter)
            std::cout << "    [CAPABILITY SKIP] W0.10 hardware case: no hardware adapter\n";
    }
}

void TestScrollPrototypeMissedFrameWindow()
{
    // The judged run of 7 December 2026, window-b-hwnd-fx9-round2.json: 1,200 frames, no late present interval in the trace, firstPresentCount
    // 4, lastPresentCount 1204, firstPresentRefreshCount 49718, lastPresentRefreshCount 50921, missed 3. The preamble's last present is 4
    // (the call count before the grid phase); its presents are 5 to 1204, the displayed present lags two calls, and the four DwmFlush
    // calls before the loop leave four blanks between present 4 and present 5. Every later present is one blank after the one before.
    constexpr UINT baseline = 4u, frames = 1200u, preambleRefresh = 49718u;
    const auto samplesOf = [&](UINT lateFrom)
    {
        const auto refreshOf = [&](UINT present)
        {
            if (present <= baseline)
                return preambleRefresh;
            return preambleRefresh + 4u + (present - baseline - 1u) + (lateFrom != 0u && present >= lateFrom ? 1u : 0u);
        };
        std::vector<PresentSample> samples;
        for (UINT step = 0u; step < frames + 4u; ++step)
        {
            const UINT calls     = baseline + std::min(step + 1u, frames);
            const UINT displayed = step >= frames ? calls : calls >= baseline + 3u ? calls - 2u : baseline;
            samples.push_back(PresentSample{calls, displayed, refreshOf(displayed), 0u, 0});
        }
        return samples;
    };
    const auto clean = samplesOf(0u);
    Require(clean.front().presentCount == baseline && clean.back().presentCount == baseline + frames &&
                static_cast<int64_t>(clean.back().presentRefreshCount) - static_cast<int64_t>(clean.front().presentRefreshCount) == 1203,
            "the canned samples reproduce the judged run's statistics (1203 refreshes from present 4 to present 1204)");
    const MissedFrameWindow window = SelectMissedFrameWindow(clean, baseline);
    std::cout << "    [W0.10] missed-frame window: presents " << window.first.presentCount << " to " << window.last.presentCount << ", " << window.refreshes
              << " refreshes, " << window.presents << " presents, missed " << window.missed << '\n';
    Require(window.valid && window.first.presentCount > baseline + kMissedFrameSettlePresents,
            "the first sample is a present of the grid phase after the queue settled");
    Require(window.last.presentCount == baseline + frames, "the last sample is the grid phase's last present");
    Require(window.presents == static_cast<int64_t>(window.last.presentCount) - static_cast<int64_t>(window.first.presentCount),
            "the frame count is the presents between the two samples");
    Require(window.missed == 0, "a run with no late frame reports 0 missed frames");

    const MissedFrameWindow late = SelectMissedFrameWindow(samplesOf(600u), baseline);
    Require(late.valid && late.missed == 1, "one present displayed a blank late is one missed frame");

    std::vector<PresentSample> preambleOnly(8u, PresentSample{baseline, baseline, preambleRefresh, 0u, 0});
    Require(! SelectMissedFrameWindow(preambleOnly, baseline).valid, "samples that show only the preamble's present measure nothing");
}

void TestScrollPrototypeTimedRun()
{
    const std::wstring output = EnvironmentValue(L"DXUI_W010_RUN");
    if (output.empty())
    {
        std::cout << "    [W0.10] timed run not run: set DXUI_W010_RUN=<report.json> (performance-scroll.ps1 does)\n";
        return;
    }
    RunOnFixtureThread([&] { RunTimed(std::filesystem::path(output)); });
}
