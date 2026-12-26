// Performance fixtures on the WindowHost: the entry point of DxUi.ControlTests.exe (plan W0.4; Tests/README.md,
// "Performance fixtures"). Fixtures are defined in Tests/Embedded/Embedded.Tests.PerformanceFixtureFx<N>.h and listed in
// Embedded.Tests.PerformanceFixtureCatalog.h; this file runs the ones whose hosts include the window host. A window frame
// is the host's own WM_PAINT: posted messages other than timers are pumped, then UpdateWindow paints whatever is invalid,
// after the host took a frame-latency credit (W3.6), so the paint renders at once.
// Timers never run here: time reaches the host only through the fixture clock (HostPort::AdvanceTime ->
// DebugAnimationTickForTest), so two runs see the same steps. This executable does not count C++ allocations; a receipt
// says so. Nothing here is edited to add a fixture.
#include "Controls.Tests.PerformanceFixtures.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtureFx4.h"
#include "Controls.Tests.PresentedFrame.h"
#include "Embedded.Tests.PerformanceFixtureCatalog.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // scenarios are never copied
#include "Embedded.Tests.PerformanceFixtureSelfTest.h"
#include "Embedded.Tests.ReducedMotionFx11.h"
#pragma warning(pop)

#include "Support.Tests.CallTicks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <dwmapi.h>
#include <dxgi.h>
#include <psapi.h>

#include <cstring>
#include <format>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")

// Instances are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
namespace
{
using namespace PerformanceFixtures;

// A fixture live on a WindowHost of a non-activating test window that forces WARP.
class WindowInstance final : public HostPort
{
public:
    // The accessibility build gate answers as if a UI Automation client listens, whatever the desktop's clients do while the
    // fixture runs (UiaClientsAreListening changes as other processes start and stop listening): the state of a developer
    // desktop and of the retained window receipts. With foreign messages kept from the host (ObserveMessage), the host
    // publishes its snapshot exactly when the fixture's own changes ask for it.
    WindowInstance() : _listenersBefore(DxUi::DebugGetAccessibilitySystemListenersForTest())
    {
        DxUi::DebugSetAccessibilitySystemListenersForTest(true);
    }
    ~WindowInstance() override
    {
        _context.reset();
        _window.reset();
        DxUi::DebugSetAccessibilitySystemListenersForTest(_listenersBefore);
    }
    WindowInstance(const WindowInstance&)            = delete;
    WindowInstance& operator=(const WindowInstance&) = delete;
    WindowInstance(WindowInstance&&)                 = delete;
    WindowInstance& operator=(WindowInstance&&)      = delete;

    void Instantiate(const Definition& definition)
    {
        _definition = &definition;
        _scenario   = definition.create();
    }
    // forceWarp false only for the hardware attribution's present pass (RunWindowPresentAttributionCommand) and the
    // presentation-mode comparison (W0.9), which also names the swap chain's mode.
    void Create(const Variant& variant,
                bool forceWarp                                      = true,
                DxUi::WindowHost::PresentationMode presentationMode = DxUi::WindowHost::PresentationMode::HwndSwapChain)
    {
        _window.emplace(presentationMode, forceWarp);
        _window->SetMessageObserver(&WindowInstance::ObserveMessage, this);
        // The host's animation clock is the fixture clock from the start: a delay scheduled before the first tick (a tooltip's
        // show delay) is measured on it, never on GetTickCount64.
        _window->Host().DebugSetAnimationClockForTest(_now);
        auto theme          = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion = _definition->reducedMotion;
        _window->Host().SetTheme(theme);
        _window->AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        Resize(variant.width, variant.height, variant.dpi);
        _context.emplace(Context{Host::Window, variant, _window->Host(), *this});
        RequireSucceeded(_scenario->Build(*_context), "the performance fixture builds on the window host");
        ShowWindow(_window->Hwnd(), SW_SHOWNOACTIVATE);
    }
    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window->Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window->Hwnd();
    }
    void Step(size_t phase, size_t step)
    {
        // W3.7: a step's input reaches the host while it holds its frame-latency credit, as an idle window's input does, so a
        // pointer move is dispatched at once whatever the display's timing and two runs make the same dispatches.
        Require(AwaitFrameCreditForTest(_window->Host()), "the window fixture's host takes a frame credit before the step's input");
        _scenario->Step(*_context, phase, step);
    }
    void Frame()
    {
        // WM_TIMER and the system's WM_SYSTIMER (0x118, caret blink) stay queued: they depend on the real clock.
        constexpr UINT kSystemTimer = 0x0118u;
        MSG message{};
        for (size_t count = 0u; count < 4096u; ++count)
        {
            if (! PeekMessageW(&message, nullptr, 0u, WM_TIMER - 1u, PM_REMOVE) && ! PeekMessageW(&message, nullptr, kSystemTimer + 1u, 0xFFFFu, PM_REMOVE))
                break;
            // The test window sits off every monitor, so the system posts WM_MOUSELEAVE as soon as the host's TrackMouseEvent asks for
            // it; dispatching it would turn every pointer move into a leave and a re-entry. Only a step's own Leave reaches the host.
            if (message.message == WM_MOUSELEAVE && message.hwnd == Hwnd())
            {
                Note("dropped queued WM_MOUSELEAVE");
                continue;
            }
            if (_events)
                Note("dequeued " + MessageName(message.message) +
                     (message.hwnd == Hwnd() ? " for the host window"
                      : message.hwnd         ? " for another window"
                                             : " for the thread"));
            if (message.message == WM_PAINT && message.hwnd == Hwnd())
            {
                PaintIfTheHostInvalidated(false);
                continue;
            }
            static_cast<void>(DispatchQueuedMessageForTest(message));
        }
        PaintIfTheHostInvalidated(true);
    }

    // Another process may invalidate any window (RedrawWindow from a desktop tool, which also repaints the frame): Windows
    // then sends the fixture window a WM_PAINT the step never asked for, and the host renders a whole extra frame. The host
    // invalidates only through ControlHost::Invalidate, always the whole client area (a resize included, through OnSize), so
    // the window paints exactly when the host invalidated since its last paint. A region nobody in the fixture asked for is
    // validated unpainted and recorded.
    void PaintIfTheHostInvalidated(bool updateWindow)
    {
        const HWND hwnd = _window->Hwnd();
        RECT invalid{};
        if (GetUpdateRect(hwnd, &invalid, FALSE) == FALSE)
            return;
        const uint64_t invalidations = _window->Host().DebugGetInvalidateCount();
        if (invalidations == _paintedInvalidations)
        {
            Note(std::format(
                "a region the host did not invalidate ({},{})-({},{}) validated unpainted", invalid.left, invalid.top, invalid.right, invalid.bottom));
            static_cast<void>(ValidateRect(hwnd, nullptr));
            return;
        }
        _paintedInvalidations = invalidations;
        if (updateWindow)
            Note(std::format("UpdateWindow paints an invalid region ({},{})-({},{})", invalid.left, invalid.top, invalid.right, invalid.bottom));
        // W3.6: the paced host renders a WM_PAINT at once only while it holds a frame-latency credit, else it defers to its next
        // paced frame; taking the credit first keeps one render per step, whatever the display's timing.
        Require(AwaitFrameCreditForTest(_window->Host()), "the window fixture's host takes a frame credit");
        static_cast<void>(UpdateWindow(hwnd));
    }

    // Diagnostics (Tests/README.md, "Performance fixtures"): what reached the host during one step, so a step whose counters
    // differ between two runs names the event that was in one run and not in the other.
    void BeginStepEvents(std::vector<std::string>& events)
    {
        _events = &events;
        if (const bool listening = UiaClientsAreListening() != FALSE; listening != _uiaListening)
        {
            _uiaListening = listening;
            Note(listening ? "UI Automation clients started listening (UiaClientsAreListening)" : "UI Automation clients stopped listening");
        }
        _snapshotBuilds = DxUi::DebugGetAccessibilitySnapshotBuildCountForTest();
    }
    void EndStepEvents()
    {
        if (! _events)
            return;
        if (const uint64_t builds = DxUi::DebugGetAccessibilitySnapshotBuildCountForTest() - _snapshotBuilds; builds != 0u)
            Note(std::format("{} accessibility snapshot build(s), any thread", builds));
        const auto wake = _window->Host().DebugGetFrameScheduleWakeForTest();
        if (wake.kind != 0u)
            Note(std::format(
                "frame schedule waits: kind {} due {}", wake.kind, wake.dueTickMs >= _now ? std::format("now+{}", wake.dueTickMs - _now) : "earlier"));
        _events = nullptr;
    }

    bool Pointer(const DxUi::PointerEvent& event) override
    {
        const auto x          = static_cast<LONG>(std::lround(event.xPixels));
        const auto y          = static_cast<LONG>(std::lround(event.yPixels));
        const LPARAM position = MAKELPARAM(static_cast<short>(x), static_cast<short>(y));
        const WPARAM keys     = static_cast<WPARAM>(event.modifiers);
        switch (event.action)
        {
            case DxUi::PointerAction::Move: SendMessageW(Hwnd(), WM_MOUSEMOVE, keys, position); break;
            case DxUi::PointerAction::Down: SendMessageW(Hwnd(), WM_LBUTTONDOWN, keys | MK_LBUTTON, position); break;
            case DxUi::PointerAction::Up: SendMessageW(Hwnd(), WM_LBUTTONUP, keys, position); break;
            case DxUi::PointerAction::MiddleDown: SendMessageW(Hwnd(), WM_MBUTTONDOWN, keys | MK_MBUTTON, position); break;
            case DxUi::PointerAction::MiddleUp: SendMessageW(Hwnd(), WM_MBUTTONUP, keys, position); break;
            case DxUi::PointerAction::Leave: SendMessageW(Hwnd(), WM_MOUSELEAVE, 0u, 0); break; // sent, so Frame never drops it
            case DxUi::PointerAction::Cancel: SendMessageW(Hwnd(), WM_CANCELMODE, 0u, 0); break;
            case DxUi::PointerAction::Wheel:
            {
                POINT screen{x, y};
                static_cast<void>(ClientToScreen(Hwnd(), &screen));
                SendMessageW(Hwnd(),
                             WM_MOUSEWHEEL,
                             MAKEWPARAM(static_cast<WORD>(event.modifiers), static_cast<short>(std::lround(event.wheelDelta))),
                             MAKELPARAM(static_cast<short>(screen.x), static_cast<short>(screen.y)));
                break;
            }
        }
        return true;
    }
    bool Key(UINT virtualKey, bool down, UINT) override
    {
        const LPARAM flags = down ? 1 : static_cast<LPARAM>(0xC0000001u);
        SendMessageW(Hwnd(), down ? WM_KEYDOWN : WM_KEYUP, virtualKey, flags);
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
        _window->Host().DebugSetAnimationClockForTest(_now);
        const bool pending = _window->Host().DebugAnimationTickForTest(_now);
        Note(std::format("fixture tick (+{} ms){}", milliseconds, pending ? ", animation still pending" : ""));
    }
    // The client area becomes `width` x `height` device pixels at `dpi`, the DPI delivered as Windows would deliver it.
    void Resize(UINT width, UINT height, float dpi) override
    {
        const HWND hwnd = _window->Hwnd();
        RECT outer{};
        GetWindowRect(hwnd, &outer);
        if (_window->Host().GetDpi() != dpi)
        {
            const auto value = static_cast<WORD>(std::lround(dpi));
            bool handled     = false;
            static_cast<void>(_window->Host().HandleMessage(hwnd, WM_DPICHANGED, MAKEWPARAM(value, value), reinterpret_cast<LPARAM>(&outer), handled));
            Require(_window->Host().GetDpi() == dpi, "the window host takes the fixture's DPI");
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
        GetClientRect(hwnd, &client);
        Require(client.right == static_cast<LONG>(width) && client.bottom == static_cast<LONG>(height), "the window host takes the fixture's size");
    }
    [[nodiscard]] uint64_t NowMs() const noexcept override
    {
        return _now;
    }

private:
    [[nodiscard]] static std::string MessageName(UINT message)
    {
        switch (message)
        {
            case WM_PAINT: return "WM_PAINT";
            case WM_TIMER: return "WM_TIMER";
            case WM_GETOBJECT: return "WM_GETOBJECT";
            case WM_SETTINGCHANGE: return "WM_SETTINGCHANGE";
            case WM_THEMECHANGED: return "WM_THEMECHANGED";
            case WM_DISPLAYCHANGE: return "WM_DISPLAYCHANGE";
            case WM_DWMCOLORIZATIONCOLORCHANGED: return "WM_DWMCOLORIZATIONCOLORCHANGED";
            case WM_MOUSELEAVE: return "WM_MOUSELEAVE";
            case WM_MOUSEMOVE: return "WM_MOUSEMOVE";
            case WM_SETCURSOR: return "WM_SETCURSOR";
            case WM_NCHITTEST: return "WM_NCHITTEST";
            case WM_WINDOWPOSCHANGING: return "WM_WINDOWPOSCHANGING";
            case WM_WINDOWPOSCHANGED: return "WM_WINDOWPOSCHANGED";
            case WM_SIZE: return "WM_SIZE";
            case WM_ERASEBKGND: return "WM_ERASEBKGND";
            case WM_NCPAINT: return "WM_NCPAINT";
            case WM_ACTIVATEAPP: return "WM_ACTIVATEAPP";
            case WM_IME_NOTIFY: return "WM_IME_NOTIFY";
            default: break;
        }
        if (message >= 0xC000u)
        {
            // A registered message: its name shares the atom table of clipboard formats.
            wchar_t name[128]{};
            const int length = GetClipboardFormatNameW(message, name, static_cast<int>(std::size(name)));
            std::string text = "registered ";
            for (int index = 0; index < length; ++index)
                text.push_back(name[index] < 0x80 ? static_cast<char>(name[index]) : '?');
            return text;
        }
        return std::format("message 0x{:04X}", message);
    }
    void Note(std::string event)
    {
        if (_events)
            _events->push_back(std::move(event));
    }
    // A message another thread sends is the desktop's, never the fixture's: a UI Automation client's WM_GETOBJECT (which
    // would publish the host's accessibility snapshot in the middle of a step and split the step's one coalesced
    // publication in two), its WM_GETTEXT, a settings or theme broadcast. DefWindowProc answers it and the host never sees
    // it, so a step's counters cannot depend on what else runs on the desktop. The fixture's own input is sent from this
    // thread or posted by the host itself.
    static bool ObserveMessage(void* context, UINT message, WPARAM, LPARAM lParam)
    {
        auto& self         = *static_cast<WindowInstance*>(context);
        const DWORD send   = InSendMessageEx(nullptr);
        const bool foreign = (send & (ISMEX_SEND | ISMEX_NOTIFY | ISMEX_CALLBACK)) != 0u;
        if (self._events)
        {
            // Every message is recorded, the step's own input included: both runs send that input, so only a difference shows.
            std::string origin = foreign ? " from another thread, answered without the host" : "";
            if (message == WM_GETOBJECT)
                origin += std::format(" (object id {})", static_cast<LONG>(static_cast<DWORD>(lParam)));
            self.Note("window procedure: " + MessageName(message) + origin);
        }
        return foreign;
    }

    const Definition* _definition = nullptr;
    // Declared before the window it may own models for, so the window and its host are destroyed first.
    std::unique_ptr<Scenario> _scenario;
    std::optional<AttachedHostWindow> _window;
    std::optional<Context> _context;
    uint64_t _now = kClockOriginMs;
    std::optional<bool> _listenersBefore;
    uint64_t _paintedInvalidations    = 0u;
    std::vector<std::string>* _events = nullptr;
    std::optional<bool> _uiaListening;
    uint64_t _snapshotBuilds = 0u;
};

[[nodiscard]] PROCESS_MEMORY_COUNTERS_EX ProcessMemory()
{
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    Require(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != FALSE, "process memory");
    return memory;
}

// What reached the host in each step of a run (WindowInstance::BeginStepEvents), indexed like StepAt: phase by phase.
// Real-time durations are kept apart: they always differ and are printed only beside a difference.
struct WindowRunEvents
{
    std::vector<std::vector<std::string>> steps;
    std::vector<int64_t> durationsUs;
};

// One run on the window host, as RunEmbedded does on the embedded host (counters per step after a tracker sweep, memory
// per phase), without the C++ allocation sink, retained statistics or video memory, which this host does not report.
RunRecord RunWindow(const Definition& definition, const Variant& variant, WindowRunEvents* events = nullptr)
{
    Require(definition.Built() && Supports(definition.hosts, Host::Window), "the fixture is built for the window host");
    Require(! variant.hardwareOnly, "the window runner renders on WARP only");
    Require(! definition.settlePreparation, "a fixture that settles preparation within a step runs on the embedded host only");
    RunRecord run;
    run.definition            = &definition;
    run.variant               = &variant;
    run.host                  = Host::Window;
    run.cppAllocationsCounted = false;
    run.adapter               = AdapterRecord{"Microsoft Basic Render Driver (WindowHost forceWarp)", 0x1414u, 0u, true, 0u, 0u};
    run.entryPrivateBytes     = ProcessMemory().PrivateUsage;
    run.phases.resize(definition.phases.size());
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
    {
        run.phases[phase].index = phase;
        run.phases[phase].steps.reserve(definition.phases[phase].steps);
    }
    run.memory.reserve(definition.phases.size() + 3u);
    // W9.5: the heap walks' storage (a walk allocates nothing).
    const auto heapScratch = std::make_unique<DxUi::TestSupport::HeapWalkSample>();
    const auto sample      = [&](std::string_view at, std::string_view phase)
    {
        const auto process = ProcessMemory();
        DxUi::TestSupport::WalkProcessHeaps(*heapScratch);
        MemorySample value{};
        value.at              = at;
        value.phase           = phase;
        value.privateBytes    = process.PrivateUsage;
        value.workingSetBytes = process.WorkingSetSize;
        value.heap            = *heapScratch;
        run.memory.push_back(value);
    };
    std::vector<DxUi::Detail::TrackedResource> storage(262144u);
    sample("device", {});
    WindowInstance instance;
    instance.Instantiate(definition);
    instance.Create(variant);
    run.motion = MotionModeOf(instance.Host().GetTheme());
    sample("built", {});
    {
        DxUi::Detail::ResourceLifetimeTracker tracker(storage);
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        {
            for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
            {
                const auto started = std::chrono::steady_clock::now();
                if (events)
                    instance.BeginStepEvents(events->steps.emplace_back());
                const DxUi::Detail::WorkCounterScope scope;
                instance.Step(phase, step);
                instance.Frame();
                // W9.5: the phase's unswept heap figures, before the last step's sweep; a walk changes no counter.
                const bool lastStep = step + 1u == definition.phases[phase].steps;
                if (lastStep)
                    DxUi::TestSupport::WalkProcessHeaps(*heapScratch);
                const std::optional<DxUi::TestSupport::HeapWalkFigures> unswept =
                    lastStep ? std::optional<DxUi::TestSupport::HeapWalkFigures>(heapScratch->total) : std::nullopt;
                static_cast<void>(tracker.Sweep());
                run.phases[phase].steps.push_back(StepRecord{scope.Delta(), 0u});
                instance.EndStepEvents();
                if (events)
                    events->durationsUs.push_back(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count());
                if (unswept)
                {
                    sample("phase", definition.phases[phase].name);
                    run.memory.back().heapUnswept = unswept;
                }
            }
            if (definition.phases[phase].steps == 0u)
                sample("phase", definition.phases[phase].name);
        }
        run.trackedResources = tracker.Held();
        run.trackerOverflow  = tracker.Overflow();
    }
    ShowWindow(instance.Hwnd(), SW_HIDE);
    sample("hidden", {});
    return run;
}

// The flat index of a phase's step, as StepAt counts.
[[nodiscard]] size_t FlatStepIndex(const Definition& definition, std::string_view phaseName, size_t step)
{
    size_t index = 0u;
    for (const Phase& phase : definition.phases)
    {
        if (phase.name == phaseName)
            return index + step;
        index += phase.steps;
    }
    return index;
}

// Prints one step of both runs: every counter that differs, then what reached the host in either run and not in the other
// (a multiset difference), then both event lists in order. Printed only when the gate fails.
void PrintStepDifference(const RunRecord& first, const RunRecord& second, const WindowRunEvents& a, const WindowRunEvents& b, size_t index)
{
    const std::optional<PhaseStep> at = StepAt(*first.definition, index);
    if (! at || index >= a.steps.size() || index >= b.steps.size())
        return;
    std::cerr << "  -- " << first.definition->phases[at->phase].name << " step " << at->step << " (run times " << a.durationsUs[index] << " us and "
              << b.durationsUs[index] << " us)\n";
    std::vector<std::pair<std::string, uint64_t>> values;
    ForEachCounter(first.phases[at->phase].steps[at->step], [&](std::string_view name, uint64_t value) { values.emplace_back(std::string(name), value); });
    size_t counter = 0u;
    ForEachCounter(second.phases[at->phase].steps[at->step],
                   [&](std::string_view, uint64_t value)
    {
        if (values[counter].second != value)
            std::cerr << "     counter " << values[counter].first << ": " << values[counter].second << " then " << value << '\n';
        ++counter;
    });
    std::map<std::string, int> balance;
    for (const std::string& event : a.steps[index])
        ++balance[event];
    for (const std::string& event : b.steps[index])
        --balance[event];
    for (const auto& [event, count] : balance)
        if (count != 0)
            std::cerr << "     only in the " << (count > 0 ? "first" : "second") << " run (x" << std::abs(count) << "): " << event << '\n';
    for (const auto* run : {&a, &b})
    {
        std::cerr << "     " << (run == &a ? "first" : "second") << " run events:";
        for (const std::string& event : run->steps[index])
            std::cerr << "\n       " << event;
        std::cerr << '\n';
    }
}

void RequireDeterministic(const RunRecord& first,
                          const RunRecord& second,
                          const WindowRunEvents* firstEvents  = nullptr,
                          const WindowRunEvents* secondEvents = nullptr)
{
    if (const std::optional<Difference> difference = FirstDifference(first, second))
    {
        std::cerr << "Nondeterministic performance fixture: " << Describe(first, *difference) << '\n';
        if (firstEvents && secondEvents)
        {
            // The differing step and the one before it: work that slips by a step shows in both.
            const size_t index = FlatStepIndex(*first.definition, difference->phase, difference->step);
            if (index > 0u)
                PrintStepDifference(first, second, *firstEvents, *secondEvents, index - 1u);
            PrintStepDifference(first, second, *firstEvents, *secondEvents, index);
        }
        Require(false, "two consecutive WARP runs of a performance fixture record equal counters");
    }
}

[[nodiscard]] uint64_t HashCapture(const DxUi::WindowHostBitmapCapture& capture) noexcept
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const uint8_t byte : capture.bgraPixels)
    {
        hash ^= byte;
        hash *= 0x100000001B3ull;
    }
    return hash;
}

// Plays a fixture on the window host, one frame per step, and hashes a full frame of the host after each step
// (DebugCaptureBitmap renders the whole client area and reads it back). before(instance, phase, step) runs before a step.
template <typename Before> std::vector<uint64_t> WindowFrameHashes(const Definition& definition, const Variant& variant, Before&& before)
{
    std::vector<uint64_t> hashes;
    WindowInstance instance;
    instance.Instantiate(definition);
    instance.Create(variant);
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
        {
            before(instance, phase, step);
            instance.Step(phase, step);
            instance.Frame();
            DxUi::WindowHostBitmapCapture capture;
            Require(instance.Host().DebugCaptureBitmap(capture, true), "a window fixture frame is captured");
            hashes.push_back(HashCapture(capture));
        }
    return hashes;
}

[[nodiscard]] uint64_t StepCounter(const StepRecord& step, std::string_view name)
{
    const std::optional<uint64_t> value = CounterValue(step, name);
    Require(value.has_value(), "a W2.8 gate names a counter that exists");
    return value.value_or(0u);
}
} // namespace
#pragma warning(pop)

void TestPerformanceFixtureFrameworkOnWindowHost()
{
    const Definition& definition = SelfTest::kDefinition;
    WindowRunEvents firstEvents;
    WindowRunEvents secondEvents;
    const RunRecord first  = RunWindow(definition, SelfTest::kVariants[0], &firstEvents);
    const RunRecord second = RunWindow(definition, SelfTest::kVariants[0], &secondEvents);
    RequireDeterministic(first, second, &firstEvents, &secondEvents);
    Require(first.trackerOverflow == 0u, "the tracker observed every resource the fixture created");
    for (const StepRecord& step : first.Phase("clean").steps)
        Require(step.work.frame.renders == 0u && step.work.frame.paintExecutions == 0u && DxUi::Detail::TotalCreated(step.work) == 0u,
                "a clean self-test step renders nothing and creates nothing on the window host");
    // W4.9: the window host paints the region as the embedded host does: the root and the label, the button culled.
    constexpr uint64_t kTextPaints = SelfTest::kVisibleControls - 1u;
    for (const StepRecord& step : first.Phase("text").steps)
        Require(step.work.frame.renders == 1u && step.work.frame.paintExecutions == kTextPaints && step.work.frame.paintCulled == 1u &&
                    step.work.frame.presentsPartial == 1u,
                "a text change renders once, paints the root and the label, culls the button and presents the region on the window host");
    Require(Summarize(first.Phase("hover"), "frame.treeVisitsHitTest").minimum > 0u, "every pointer step reaches the window host's hit test");
    std::ostringstream receipt;
    WriteReceiptJson(receipt, first);
    Require(receipt.str().find("\"host\":\"window\"") != std::string::npos && receipt.str().find("\"cppAllocations\":\"not counted") != std::string::npos,
            "a window receipt names its host and says it does not count C++ allocations");
}

void TestPerformanceFixturesAreDeterministicOnWindowHost()
{
    for (const Definition* definition : kCatalog)
    {
        if (definition->interactiveOnly)
        {
            // Its own gate is in the Menu suite and runs only under test.ps1 -Interactive.
            std::cerr << "    [FIXTURE] " << InteractiveNotRun(*definition) << '\n';
            continue;
        }
        if (! definition->Built() || ! Supports(definition->hosts, Host::Window))
            continue;
        for (const Variant& variant : definition->variants)
        {
            if (variant.hardwareOnly || variant.receiptOnly)
                continue;
            const auto started = std::chrono::steady_clock::now();
            WindowRunEvents firstEvents;
            WindowRunEvents secondEvents;
            const RunRecord first  = RunWindow(*definition, variant, &firstEvents);
            const RunRecord second = RunWindow(*definition, variant, &secondEvents);
            RequireDeterministic(first, second, &firstEvents, &secondEvents);
            std::cerr << "    [FIXTURE] " << definition->id << '@' << variant.name << " (window, WARP): two runs record equal counters ("
                      << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count() << " ms)\n";
        }
    }
}

// W5.14: the gate of the embedded suite (Embedded.Tests.ReducedMotionFx11.h) on the hidden window host.
void TestReducedMotionGatesOnWindowFx11()
{
    const auto check = [](bool passed, const std::string& what) { Require(passed, what.c_str()); };
    const auto run   = [](const Definition& definition, const Variant& variant) { return RunWindow(definition, variant); };
    ReducedMotionFx11::TestMotionOffsetPaintsCount(run(Fx11::kDefinition, Fx11::kVariants[0]), check);
    ReducedMotionFx11::TestReducedFormsOverFx11(run, check);
}

// W3.1's frame-schedule gate on the window host: every window fixture ticks only due requesters and never takes the legacy
// whole-tree path; FX1 editable (G1) ticks its caret at most 20 times in 10 s of the fixture clock. Real dispatcher wakes are
// counted by TestFrameScheduleNativeFx1CaretWakesInRealTime, since this runner never dispatches a timer.
void TestFrameScheduleGatesOnWindowFixtures()
{
    for (const Definition* definition : kCatalog)
    {
        // An interactive-only fixture takes the foreground: its own gate runs in the interactive Menu suite.
        if (definition->interactiveOnly || ! definition->Built() || ! Supports(definition->hosts, Host::Window))
            continue;
        const Variant& variant = definition->variants.front();
        if (variant.hardwareOnly || variant.receiptOnly)
            continue;
        const RunRecord run    = RunWindow(*definition, variant);
        uint64_t editableTicks = 0u;
        uint64_t readOnlyTicks = 0u;
        uint64_t focusTicks    = 0u;
        uint64_t focusRenders  = 0u;
        for (size_t phase = 0u; phase < run.phases.size(); ++phase)
            for (const StepRecord& step : run.phases[phase].steps)
            {
                Require(step.work.frame.tickCalls <= step.work.frame.tickRequesters && step.work.frame.tickLegacyTreeWalks == 0u &&
                            step.work.frame.treeVisitsTick == 0u,
                        "a window fixture step ticks only due requesters and never walks the tree");
                if (definition == &Fx1::kDefinition && phase == Fx1::kEditable)
                    editableTicks += step.work.frame.tickCalls;
                if (definition == &Fx1::kDefinition && phase == Fx1::kReadOnly)
                    readOnlyTicks += step.work.frame.tickCalls;
                if (definition == &Fx1::kDefinition && phase == Fx1::kReadOnlyFocus)
                {
                    focusTicks += step.work.frame.tickCalls;
                    focusRenders += step.work.frame.renders;
                }
            }
        if (definition == &Fx1::kDefinition)
        {
            std::cerr << "    [FIXTURE] FX1 editable (window, fixture clock): " << editableTicks << " caret ticks in 10 s\n";
            // W5.4: the focus change before the read-only phase moves the two fields' focus looks (recorded, not gated).
            std::cerr << "    [FIXTURE] FX1 readonly-focus (window, fixture clock): " << focusTicks << " Tick calls, " << focusRenders << " renders\n";
            // W3.2: the caret blinks for the 5 s caret timeout FX1 pins (10 flips at 530 ms), then nothing is armed; the read-only
            // caret is steady.
            Require(editableTicks <= 20u && editableTicks >= 9u, "G1: FX1 editable ticks its caret at most 20 times in 10 s on the window host");
            Require(readOnlyTicks == 0u, "W3.2: FX1 read-only ticks nothing on the window host");
        }
    }
}

PerformanceFixtures::RunRecord RunWindowFixture(const PerformanceFixtures::Definition& definition, const PerformanceFixtures::Variant& variant)
{
    return RunWindow(definition, variant);
}

namespace
{
// W0.9: the one WindowInstance (the one model of a window fixture) behind a public handle, in a chosen swap-chain mode and on
// WARP or the default hardware adapter. The comparison reads and drives the host and its window through it.
class WindowFixtureSessionImpl final : public WindowFixtureSession
{
public:
    WindowFixtureSessionImpl(const Definition& definition, const Variant& variant, bool forceWarp, DxUi::WindowHost::PresentationMode mode)
    {
        _instance.Instantiate(definition);
        _instance.Create(variant, forceWarp, mode);
    }
    WindowFixtureSessionImpl(const WindowFixtureSessionImpl&)            = delete;
    WindowFixtureSessionImpl& operator=(const WindowFixtureSessionImpl&) = delete;
    WindowFixtureSessionImpl(WindowFixtureSessionImpl&&)                 = delete;
    WindowFixtureSessionImpl& operator=(WindowFixtureSessionImpl&&)      = delete;
    [[nodiscard]] DxUi::WindowHost& Host() noexcept override
    {
        return _instance.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept override
    {
        return _instance.Hwnd();
    }
    void Step(size_t phase, size_t step) override
    {
        _instance.Step(phase, step);
    }
    void Frame() override
    {
        _instance.Frame();
    }
    void Resize(UINT width, UINT height, float dpi) override
    {
        _instance.Resize(width, height, dpi);
    }

private:
    WindowInstance _instance;
};
} // namespace

std::unique_ptr<WindowFixtureSession> OpenWindowFixtureSession(const PerformanceFixtures::Definition& definition,
                                                               const PerformanceFixtures::Variant& variant,
                                                               bool forceWarp,
                                                               DxUi::WindowHost::PresentationMode mode)
{
    return std::make_unique<WindowFixtureSessionImpl>(definition, variant, forceWarp, mode);
}

// W2.8's gate on the window host: FX12 (default and typography-120) forces no full visual re-preparation and creates,
// evicts or trims no text format in a measured step; FX11's Tree expand and collapse phases (the transitions that animate a
// color, a row's fade) create no brush after their first frame and draw through the host's transition brushes.
void TestFormatBrushCacheGatesOnWindowFixtures()
{
    for (const char* name : {"default", "typography-120"})
    {
        const Variant* variant = Fx12::kDefinition.FindVariant(name);
        Require(variant != nullptr, "FX12 declares the W2.8 variants");
        const RunRecord run = RunWindow(Fx12::kDefinition, *variant);
        for (size_t phase = 0u; phase < Fx12::kPhases.size(); ++phase)
        {
            if (Fx12::kPhases[phase].kind != PhaseKind::Measured)
                continue;
            const auto& steps = run.phases[phase].steps;
            for (size_t step = 0u; step < steps.size(); ++step)
            {
                const uint64_t full    = StepCounter(steps[step], "frame.fullVisualPreparations");
                const uint64_t trims   = StepCounter(steps[step], "text.formatCacheTrims");
                const uint64_t evicted = StepCounter(steps[step], "text.formatEvictions");
                const uint64_t created = StepCounter(steps[step], "resources.textFormat.created");
                if (full != 0u || trims != 0u || evicted != 0u || created != 0u)
                    std::cerr << "FX12@" << name << " (window) " << Fx12::kPhases[phase].name << " step " << step << ": full preparations " << full
                              << ", trims " << trims << ", formats evicted " << evicted << ", formats created " << created << '\n';
                Require(full == 0u, "W2.8: an FX12 frame forces no full visual re-preparation on the window host");
                Require(trims == 0u && evicted == 0u && created == 0u, "W2.8: an FX12 frame creates, evicts and trims no text format on the window host");
            }
        }
    }
    const RunRecord motion = RunWindow(Fx11::kDefinition, Fx11::kVariants[0]);
    for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
        for (const Fx11::Transition transition : {Fx11::Transition::TreeExpand, Fx11::Transition::TreeCollapse})
        {
            const size_t phase = Fx11::PhaseIndex(rate, transition);
            const auto& steps  = motion.phases[phase].steps;
            uint64_t reuses    = 0u;
            // W5.5: an expand's rows stay under their parent at the toggle and come into view as they slide out, so its fade is
            // first drawn a step or two after the state change: the first step after it that takes a brush (made or reused)
            // may make the fade's brushes, no later one does (the rows of a frame share their fade colors' brushes, so a row
            // coming into view takes none). A collapse makes none after the state change.
            size_t firstDraw = 0u;
            for (size_t step = 0u; step < steps.size(); ++step)
            {
                const uint64_t reused  = StepCounter(steps[step], "frame.brushColorReuses");
                const uint64_t created = StepCounter(steps[step], "resources.brush.created");
                reuses += reused;
                if (transition == Fx11::Transition::TreeExpand && firstDraw == 0u && step > 0u && (reused != 0u || created != 0u))
                    firstDraw = step;
                if (step != 0u && step != firstDraw && created != 0u)
                    std::cerr << "FX11 (window) " << Fx11::kPhases[phase].name << " step " << step << ": " << created << " brushes created\n";
                Require(step == 0u || step == firstDraw || created == 0u,
                        "W2.8: an FX11 color transition creates no brush after the first frame that draws it on the window host");
            }
            // W5.5: a collapse fades one picture of its removed rows (an opacity, no color), so only an expand draws a fade's
            // colors, through the window host's transition brushes; a collapse asks for none.
            if (transition == Fx11::Transition::TreeExpand)
                Require(reuses > 0u, "W2.8: an FX11 Tree fade draws its colors through the window host's transition brushes");
            else
                Require(reuses == 0u, "W5.5: an FX11 Tree collapse fades its picture and asks for no transition brush on the window host");
        }
}

// W2.8 on the window host: a device lost in the middle of a Tree fade drops both brush maps, and every frame equals that of an
// uninterrupted run; a DPI change with FX12's 120 typographies live creates and evicts no text format, and the frame equals a
// fresh host's (every registered retained cache dropped).
void TestFormatBrushCachesAcrossDeviceLossAndDpiOnWindowHost()
{
    const size_t lossPhase                = Fx11::PhaseIndex(1u, Fx11::Transition::TreeExpand); // 60 Hz
    constexpr size_t lossStep             = 6u;
    const std::vector<uint64_t> steady    = WindowFrameHashes(Fx11::kDefinition, Fx11::kVariants[0], [](WindowInstance&, size_t, size_t) {});
    bool lost                             = false;
    const std::vector<uint64_t> recovered = WindowFrameHashes(Fx11::kDefinition,
                                                              Fx11::kVariants[0],
                                                              [&](WindowInstance& instance, size_t phase, size_t step)
    {
        if (phase != lossPhase || step != lossStep)
            return;
        instance.Host().DebugSimulateDeviceLoss();
        Require(instance.Host().DebugGetBrushCacheSize() == 0u, "W2.8: a device loss drops the keyed brushes");
        lost = true;
    });
    Require(lost && steady.size() == recovered.size(), "both FX11 plays render every step");
    for (size_t index = 0u; index < steady.size(); ++index)
        if (steady[index] != recovered[index])
        {
            const std::optional<PhaseStep> at = StepAt(Fx11::kDefinition, index);
            std::cerr << "FX11 (window) " << Fx11::kPhases[at->phase].name << " step " << at->step << " differs after the device loss\n";
            Require(false, "W2.8: frames after a device loss in the middle of a Tree fade equal an uninterrupted run's");
        }

    const Variant& typography = *Fx12::kDefinition.FindVariant("typography-120");
    WindowInstance instance;
    instance.Instantiate(Fx12::kDefinition);
    instance.Create(typography);
    for (size_t step = 0u; step < Fx12::kPhases[Fx12::kWarm].steps; ++step)
    {
        instance.Step(Fx12::kWarm, step);
        instance.Frame();
    }
    const size_t formats = instance.Host().DebugGetConfiguredTextFormatCount();
    Require(formats >= 120u, "the typography scene holds its 120 live formats");
    {
        const DxUi::Detail::WorkCounterScope scope;
        instance.Resize(typography.width, typography.height, 144.0f);
        instance.Host().Invalidate();
        instance.Frame();
        const DxUi::Detail::WorkCounters work = scope.Delta();
        Require(work.resources.textFormat.created == 0u && work.text.formatEvictions == 0u && work.text.formatCacheTrims == 0u,
                "W2.8: a DPI change keeps every live format on the window host");
        std::cerr << "    [W2.8] FX12@typography-120 at 144 DPI (window): " << work.frame.fullVisualPreparations << " full visual preparations\n";
    }
    Require(instance.Host().DebugGetConfiguredTextFormatCount() == formats, "the format map is unchanged by the DPI change");
    DxUi::WindowHostBitmapCapture incremental;
    DxUi::WindowHostBitmapCapture fresh;
    Require(instance.Host().DebugCaptureBitmap(incremental, true), "capture after the DPI change");
    instance.Host().DebugDropRetainedStateForTest();
    Require(instance.Host().DebugCaptureBitmap(fresh, true), "capture after dropping every retained cache");
    Require(incremental.bgraPixels == fresh.bgraPixels, "W2.8: after a DPI change with 120 formats live the window host draws what a fresh host draws");
}

namespace
{
// FX11's warm-up, then its 60 Hz Tree expand and collapse windows on the fixture clock (held between steps), on the window
// host at `dpi`: the full frame captured after every step of the two Tree windows.
std::vector<std::vector<uint8_t>> Fx11TreeWindowFrames(float dpi, bool nominalBox)
{
    DxUi::Detail::SetTreeNominalTextBoxForTest(nominalBox);
    const Variant variant{"scaled", static_cast<UINT>(480.0f * dpi / 96.0f), static_cast<UINT>(360.0f * dpi / 96.0f), dpi, false};
    std::vector<std::vector<uint8_t>> frames;
    {
        WindowInstance instance;
        instance.Instantiate(Fx11::kDefinition);
        instance.Create(variant);
        for (size_t step = 0u; step < Fx11::kPhases[Fx11::kWarm].steps; ++step)
        {
            instance.Step(Fx11::kWarm, step);
            instance.Frame();
        }
        for (const Fx11::Transition transition : {Fx11::Transition::TreeExpand, Fx11::Transition::TreeCollapse})
        {
            const size_t phase = Fx11::PhaseIndex(1u, transition); // 60 Hz
            for (size_t step = 0u; step < Fx11::kPhases[phase].steps; ++step)
            {
                instance.Step(phase, step);
                instance.Frame();
                DxUi::WindowHostBitmapCapture capture;
                Require(instance.Host().DebugCaptureBitmap(capture, true), "an FX11 Tree frame is captured on the window host");
                frames.push_back(std::move(capture.bgraPixels));
            }
        }
    }
    DxUi::Detail::SetTreeNominalTextBoxForTest(true);
    return frames;
}
} // namespace

// W6.3's stable layout box, pixel proof on the window host: a Tree row drawn at its origin with its nominal box size draws
// exactly what the old rectangle (bottom - top of the moved positions) drew, in every sampled frame of an expand and a
// collapse (25 fixture-clock times each, 0 to 400 ms of a 320 ms slide), at 100, 125, 150 and 200 %. The frames move (most
// differ from the one before), so the comparison is not of still images.
void TestTreeNominalTextBoxDrawsTheSamePixelsOnWindowHost()
{
    for (const float dpi : {96.0f, 120.0f, 144.0f, 192.0f})
    {
        const auto derived = Fx11TreeWindowFrames(dpi, false);
        const auto nominal = Fx11TreeWindowFrames(dpi, true);
        Require(derived.size() == nominal.size() && derived.size() >= 16u, "both FX11 Tree plays capture every step");
        size_t differingPixels = 0u, differingFrames = 0u, movingFrames = 0u;
        for (size_t frame = 0u; frame < derived.size(); ++frame)
        {
            Require(derived[frame].size() == nominal[frame].size(), "FX11 Tree frames have one size");
            size_t pixels = 0u;
            for (size_t offset = 0u; offset + 4u <= derived[frame].size(); offset += 4u)
                pixels += std::memcmp(derived[frame].data() + offset, nominal[frame].data() + offset, 4u) != 0 ? 1u : 0u;
            differingPixels += pixels;
            differingFrames += pixels != 0u ? 1u : 0u;
            movingFrames += frame > 0u && derived[frame] != derived[frame - 1u] ? 1u : 0u;
            if (pixels != 0u)
                std::cerr << "FX11 Tree (window, " << dpi << " DPI) frame " << frame << ": " << pixels << " pixels differ\n";
        }
        std::cerr << "    [W6.3] FX11 Tree expand and collapse (window, " << dpi << " DPI): " << derived.size() << " frames, " << movingFrames << " moving, "
                  << differingFrames << " differing, " << differingPixels << " pixels differ\n";
        Require(movingFrames >= 16u, "the sampled FX11 Tree frames show the rows moving");
        Require(differingPixels == 0u, "W6.3: a Tree row drawn with its nominal box draws the same pixels as the old rectangle");
    }
}

int RunWindowFixtureFrameHashCommand(int argc, wchar_t** argv)
{
    if (argc != 4)
    {
        std::fputs("--fixture-frame-hashes requires FX<N>[@variant] and an output path.\n", stderr);
        return 2;
    }
    const FixtureSelection selection = ParseSelection(argv[2]);
    const Definition* definition     = FindFixture(selection.id);
    const Variant* variant           = definition ? FindVariant(*definition, selection.variant) : nullptr;
    if (! definition || definition->interactiveOnly || ! definition->Built() || ! Supports(definition->hosts, Host::Window) || ! variant ||
        variant->hardwareOnly)
    {
        std::fputs("--fixture-frame-hashes names no WARP variant of a fixture built for the window host.\n", stderr);
        return 2;
    }
    const std::vector<uint64_t> hashes = WindowFrameHashes(*definition, *variant, [](WindowInstance&, size_t, size_t) {});
    const std::filesystem::path path(argv[3]);
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream output{path, std::ios::binary};
    Require(bool(output), "frame hash file");
    size_t index = 0u;
    for (size_t phase = 0u; phase < definition->phases.size(); ++phase)
        for (size_t step = 0u; step < definition->phases[phase].steps; ++step)
            output << definition->phases[phase].name << ' ' << step << ' ' << std::hex << hashes[index++] << std::dec << '\n';
    output.close();
    Require(bool(output), "frame hashes written");
    std::cout << definition->id << '@' << variant->name << " (window): " << hashes.size() << " frame hashes written to " << path.string() << '\n';
    return 0;
}

// W3.3's gate on FX14 on the window host, through the fixture clock: the tooltip is ticked once at its show deadline and
// once at its hide deadline, never between them. Real dispatcher wakes are counted by
// TestTooltipDeadlinesWakeOnlyAtShowAndHideInRealTime (Tooltip suite), since this runner never dispatches a timer.
void TestTooltipDeadlineGatesOnWindowFx14()
{
    const RunRecord run   = RunWindow(Fx14::kDefinition, Fx14::kVariants[0]);
    uint64_t tooltipTicks = 0u;
    for (const Phase& phase : Fx14::kPhases)
    {
        if (phase.kind != PhaseKind::Measured)
            continue;
        const uint64_t ticks    = Summarize(run.Phase(phase.name), "frame.tooltipDeadlineTicks").total;
        const uint64_t controls = Summarize(run.Phase(phase.name), "frame.tickCalls").total;
        std::cerr << "    [FIXTURE] FX14 " << phase.name << " (window, fixture clock): " << ticks << " tooltip deadline ticks, " << controls
                  << " control Tick calls\n";
        const bool atDeadline = phase.name == "show" || phase.name == "hide";
        Require(ticks == (atDeadline ? 1u : 0u), "FX14: the tooltip is ticked once at its show and once at its hide deadline, never between them");
        Require(controls == 0u, "FX14: no Tick call between the deadlines");
        tooltipTicks += ticks;
    }
    Require(tooltipTicks == 2u, "G1: FX14 ticks the tooltip twice per show on the window host (fixture clock), at its show and its hide deadline");
}

int RunWindowFixtureReceiptCommand(int argc, wchar_t** argv)
{
    const bool interactive = argc == 5 && std::wstring_view(argv[4]) == L"--interactive";
    // W9.5's same-binary baseline: region paints release nothing from the host's text layout table, as before W9.5.
    // DerivedBox: a Tree draws its rows' text into boxes sized bottom - top of moved positions, as before the stable box; it combines with RegionKeep.
    const std::wstring_view experiment = argc == 5 ? std::wstring_view(argv[4]) : std::wstring_view();
    const bool regionKeep              = experiment == L"RegionKeep" || experiment == L"RegionKeep+DerivedBox";
    const bool derivedBox              = experiment == L"DerivedBox" || experiment == L"RegionKeep+DerivedBox";
    if (argc != 4 && ! interactive && ! regionKeep && ! derivedBox)
    {
        std::fputs("--fixture-receipt requires FX<N>[@variant] and an output path, and --interactive for an interactive-only fixture "
                   "(or RegionKeep, W9.5's baseline; DerivedBox, the stable box's baseline; or RegionKeep+DerivedBox).\n",
                   stderr);
        return 2;
    }
    if (regionKeep)
        DxUi::Detail::SetTextLayoutRegionReleaseForTest(false);
    if (derivedBox)
        DxUi::Detail::SetTreeNominalTextBoxForTest(false);
    const FixtureSelection selection = ParseSelection(argv[2]);
    const Definition* definition     = FindFixture(selection.id);
    const Variant* variant           = definition ? FindVariant(*definition, selection.variant) : nullptr;
    if (definition && definition->interactiveOnly)
    {
        // Only performance-fixtures.ps1 -Interactive passes --interactive, from a child of the desktop lease.
        if (! interactive)
        {
            std::cout << InteractiveNotRun(*definition) << '\n';
            return 0;
        }
        if (! variant)
        {
            std::fputs("--fixture-receipt names no variant of that fixture.\n", stderr);
            return 2;
        }
        return RunInteractiveFixtureReceipt(*definition, *variant, std::filesystem::path(argv[3]));
    }
    if (interactive)
    {
        std::fputs("--interactive applies only to an interactive-only fixture.\n", stderr);
        return 2;
    }
    if (! definition || ! definition->Built() || ! Supports(definition->hosts, Host::Window) || ! variant || variant->hardwareOnly)
    {
        std::fputs("--fixture-receipt names no WARP variant of a fixture built for the window host.\n", stderr);
        return 2;
    }
    const RunRecord run = RunWindow(*definition, *variant);
    const std::filesystem::path path(argv[3]);
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream output{path, std::ios::binary};
    Require(bool(output), "performance fixture receipt file");
    WriteReceiptJson(output, run);
    output.close();
    Require(bool(output), "performance fixture receipt written");
    return 0;
}

namespace
{
// A WindowHost frame's public metrics (DxUi::SetFrameMetricSink), in microseconds of wall time.
struct PresentFrameMetrics
{
    uint64_t totalUs   = 0u;
    uint64_t renderUs  = 0u;
    uint64_t presentUs = 0u;
    uint32_t frames    = 0u;
};
void CollectPresentFrameMetric(void* context, std::wstring_view metric, uint64_t value) noexcept
{
    auto& metrics = *static_cast<PresentFrameMetrics*>(context);
    if (metric == L"dxui.frame.total_us")
    {
        metrics.totalUs = value;
        ++metrics.frames;
    }
    else if (metric == L"dxui.frame.render_us")
        metrics.renderUs = value;
    else if (metric == L"dxui.frame.present_us")
        metrics.presentUs = value;
}

[[nodiscard]] uint64_t PresentThreadCycles()
{
    ULONG64 cycles = 0u;
    Require(QueryThreadCycleTime(GetCurrentThread(), &cycles) != FALSE, "present attribution thread cycles");
    return cycles;
}

void WritePresentJsonString(std::ostream& output, std::wstring_view text)
{
    output << '"';
    for (const wchar_t c : text)
        output << (c == L'"' || c == L'\\' ? "\\" : "") << (c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?');
    output << '"';
}
} // namespace

// DxUi.ControlTests.exe --present-attribution <output.json> <FX<N>[@variant]> Hardware|Warp <minFrames> <minMilliseconds>: the
// window-host pass of the hardware attribution method (plan W0.7; Specs/Core/Core_PerformanceAndResources.md, "Hardware
// attribution method"). Full frames (ControlHost::Invalidate with nothing changed) of a fixture on a WindowHost of the
// non-activating test window, which sits off every monitor as the window runner places it: nothing takes focus, moves the
// pointer or covers the desktop. Each frame is the host's own WM_PAINT (UpdateWindow), which renders the whole client area and
// calls Present(1, 0). The host's public frame metrics give its render and Present wall times, QueryThreadCycleTime around the
// paint the UI-thread cycles. DwmFlush after each frame lets the compositor take the frame first, so Present measures its own
// cost rather than a wait for a free buffer.
int RunWindowPresentAttributionCommand(int argc, wchar_t** argv)
{
    size_t minimumFrames = 0u;
    size_t milliseconds  = 0u;
    const auto parse     = [](std::wstring_view text, size_t& value)
    {
        value = 0u;
        if (text.empty() || text.size() > 9u)
            return false;
        for (const wchar_t c : text)
        {
            if (c < L'0' || c > L'9')
                return false;
            value = value * 10u + static_cast<size_t>(c - L'0');
        }
        return true;
    };
    if (argc != 7 || (std::wstring_view(argv[4]) != L"Hardware" && std::wstring_view(argv[4]) != L"Warp") || ! parse(argv[5], minimumFrames) ||
        ! parse(argv[6], milliseconds) || minimumFrames == 0u)
    {
        std::fputs("--present-attribution requires an output path, FX<N>[@variant], Hardware|Warp, minimum frames and minimum milliseconds.\n", stderr);
        return 2;
    }
    const FixtureSelection selection = ParseSelection(argv[3]);
    const Definition* definition     = FindFixture(selection.id);
    const Variant* variant           = definition ? FindVariant(*definition, selection.variant) : nullptr;
    if (! definition || ! definition->Built() || definition->interactiveOnly || ! Supports(definition->hosts, Host::Window) || ! variant ||
        definition->settlePreparation)
    {
        std::fputs("--present-attribution names no variant of a fixture built for the window host.\n", stderr);
        return 2;
    }
    const bool hardware = std::wstring_view(argv[4]) == L"Hardware";

    WindowInstance instance;
    instance.Instantiate(*definition);
    instance.Create(*variant, ! hardware);
    HMONITOR monitor = MonitorFromWindow(instance.Hwnd(), MONITOR_DEFAULTTONEAREST);

    const auto adapter = PresentedFrameTests::ReadHostAdapter(instance.Host());
    DXGI_ADAPTER_DESC1 desc{};
    RequireSucceeded(adapter->GetDesc1(&desc), "present attribution adapter description");
    const bool software = DxUi::TestSupport::IsSoftwareAdapter(desc);
    if (hardware == software)
    {
        std::fputs("--present-attribution could not create the requested rendering adapter.\n", stderr);
        return 2;
    }
    uint64_t driver = 0u;
    LARGE_INTEGER version{};
    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version)))
        driver = static_cast<uint64_t>(version.QuadPart);
    bool monitorOnAdapter = false;
    wil::com_ptr<IDXGIOutput> adapterOutput;
    for (UINT index = 0u; SUCCEEDED(adapter->EnumOutputs(index, adapterOutput.put())); ++index)
    {
        DXGI_OUTPUT_DESC outputDesc{};
        if (SUCCEEDED(adapterOutput->GetDesc(&outputDesc)) && outputDesc.Monitor == monitor)
        {
            monitorOnAdapter = true;
            break;
        }
        adapterOutput.reset();
    }

    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    static_cast<void>(GetMonitorInfoW(monitor, &monitorInfo));
    RECT windowRect{};
    static_cast<void>(GetWindowRect(instance.Hwnd(), &windowRect));

    PresentFrameMetrics metrics;
    DxUi::SetFrameMetricSink(&CollectPresentFrameMetric, &metrics);
    const auto clearSink           = wil::scope_exit([] { DxUi::SetFrameMetricSink(nullptr, nullptr); });
    constexpr size_t kWarmupFrames = 60u;
    const auto frame               = [&]
    {
        instance.Host().Invalidate();
        instance.Frame();
    };
    for (size_t index = 0u; index < kWarmupFrames; ++index)
    {
        frame();
        static_cast<void>(DwmFlush());
    }
    std::vector<uint64_t> cycles, renderUs, presentUs, totalUs, presents, renders;
    using Clock = std::chrono::steady_clock;
    LARGE_INTEGER qpc0{}, qpc1{};
    static_cast<void>(QueryPerformanceCounter(&qpc0));
    const uint64_t ticks0 = NativeWorkTests::ReadCallTicks();
    const auto started    = Clock::now();
    size_t missingMetrics = 0u;
    for (;;)
    {
        const double elapsed = std::chrono::duration<double>(Clock::now() - started).count();
        if (cycles.size() >= minimumFrames && elapsed * 1000.0 >= static_cast<double>(milliseconds))
            break;
        metrics.frames = 0u;
        const DxUi::Detail::WorkCounterScope scope;
        const uint64_t before = PresentThreadCycles();
        frame();
        cycles.push_back(PresentThreadCycles() - before);
        const DxUi::Detail::WorkCounters work = scope.Delta();
        missingMetrics += metrics.frames == 1u ? 0u : 1u;
        renderUs.push_back(metrics.renderUs);
        presentUs.push_back(metrics.presentUs);
        totalUs.push_back(metrics.totalUs);
        presents.push_back(work.frame.presents);
        renders.push_back(work.frame.renders);
        static_cast<void>(DwmFlush());
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - started).count();
    static_cast<void>(QueryPerformanceCounter(&qpc1));
    const uint64_t ticks1 = NativeWorkTests::ReadCallTicks();
    LARGE_INTEGER frequency{};
    static_cast<void>(QueryPerformanceFrequency(&frequency));
    const double clockSeconds = static_cast<double>(qpc1.QuadPart - qpc0.QuadPart) / static_cast<double>(frequency.QuadPart);
    ShowWindow(instance.Hwnd(), SW_HIDE);

    const std::filesystem::path path(argv[2]);
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream output{path, std::ios::binary};
    Require(bool(output), "present attribution report file");
    output << std::setprecision(10) << "{\"schema\":1,\"method\":\"dxui-frame-attribution-v1\",\"pass\":\"present\",\"fixture\":\"" << definition->id
           << (variant == &definition->variants.front() ? std::string() : '@' + std::string(variant->name)) << "\",\"width\":" << variant->width
           << ",\"height\":" << variant->height << ",\"dpi\":" << variant->dpi << ",\"renderer\":\"" << (hardware ? "Hardware" : "WARP")
           << "\",\"adapter\":{\"description\":";
    WritePresentJsonString(output, desc.Description);
    output << ",\"vendorId\":" << desc.VendorId << ",\"deviceId\":" << desc.DeviceId << ",\"driverVersion\":\"" << (driver >> 48u) << '.'
           << ((driver >> 32u) & 0xFFFFu) << '.' << ((driver >> 16u) & 0xFFFFu) << '.' << (driver & 0xFFFFu) << "\",\"luid\":\""
           << DxUi::TestSupport::AdapterLuidText(desc.AdapterLuid) << "\",\"software\":" << (software ? "true" : "false")
           << ",\"selection\":\"WindowHost DXGI device\"}"
           << ",\"window\":{\"left\":" << windowRect.left << ",\"top\":" << windowRect.top << ",\"nonActivating\":true,\"monitor\":";
    WritePresentJsonString(output, monitorInfo.szDevice);
    output << ",\"monitorOnAdapter\":" << (monitorOnAdapter ? "true" : "false") << "},\"presentation\":\"HwndSwapChain, Present(1, 0)\""
           << ",\"pacing\":\"DwmFlush after every frame\",\"warmupFrames\":" << kWarmupFrames << ",\"frames\":" << cycles.size()
           << ",\"elapsedSeconds\":" << seconds << ",\"minimumFrames\":" << minimumFrames
           << ",\"minimumSeconds\":" << static_cast<double>(milliseconds) / 1000.0 << ",\"framesWithoutMetrics\":" << missingMetrics << ",\"tickSource\":\""
#if defined(_M_X64)
           << "rdtsc"
#else
           << "QueryPerformanceCounter"
#endif
           << "\",\"ticksPerSecond\":" << (clockSeconds > 0.0 ? static_cast<double>(ticks1 - ticks0) / clockSeconds : 0.0) << ",\"samples\":{";
    const auto series = [&](const char* name, const std::vector<uint64_t>& values, bool first)
    {
        output << (first ? "" : ",") << '"' << name << "\":[";
        for (size_t index = 0u; index < values.size(); ++index)
            output << (index ? "," : "") << values[index];
        output << ']';
    };
    series("frameCycles", cycles, true);
    series("renderUs", renderUs, false);
    series("presentUs", presentUs, false);
    series("totalUs", totalUs, false);
    series("presents", presents, false);
    series("renders", renders, false);
    output << "}}\n";
    output.close();
    Require(bool(output), "present attribution report written");
    return 0;
}
