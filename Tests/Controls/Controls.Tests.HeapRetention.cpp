// W9.5 heap retention, native window clauses (see Controls.Tests.HeapRetention.h). A fresh child process of this executable
// records its private bytes, working set, heap walk (Tests/Support/Support.Tests.HeapWalk.h) and, once the native device stack
// exists, its local video memory, at each step:
//   entry      the first statement of wmain, before any DxUi call of the runner (DLL loading and static initialization are
//              already done: they are part of process entry for any application);
//   command    the child's command starts (the runner's failure host is installed);
//   guard      the activation guard is installed (a thread CBT hook: no window of the child can take activation or focus);
//   built      the FX13 application built on a WindowHost, its window sized to a 1920x1080 client off every monitor and not
//              shown: "pre-show";
//   stack      the host's device stack and nothing more (PresentedFrameAccess::EnsureDeviceStackForTest): the thread's
//              shared Direct3D 11 device and immediate context, Direct2D factory and device and DirectWrite factory, and the
//              host's own Direct2D device context and brush cache; no swap chain, no target bitmap, no frame;
//   device     PrimeForShow: the window's swap chain and its target as well, nothing presented;
//   presented  the host's show path: RenderInitialFrameForShow renders and presents the first frame, then the window is shown
//              without activation (at the bottom of the z-order, off every monitor) and has made its first successful Present;
//   idle       after <idleSeconds> of waiting on its own messages (never busy);
//   hidden     SW_HIDE, then 2 s of message waits (the first hide);
//   reshown    shown again without activation until it presents, then 1 s (the second show);
//   rehidden   SW_HIDE again, then 2 s (the second hide).
// The clauses as restated on 29 November 2026 (the device is kept while a window is hidden), with the idle bound of the
// developer's decision of 2 December 2026 (9 MB from 30 November until then): rehidden minus hidden within 1 MB (FX13),
// and idle minus stack at most 10 MB at 1080p (G13), both judged on the hardware adapter; on WARP the same figures are
// printed and recorded, not judged. Stack minus built is the device stack's own cost, recorded per adapter and not bounded.
// The original clauses beside them, on hardware: hidden minus built (within 1 MB of pre-show) and idle minus entry (at most
// 8 MB above process entry). A verdict is printed, never a test failure (Specs/Testing/Testing_Validation.md). The parent
// runs the children one after another; each is a fresh process.
#include "Controls.Tests.HeapRetention.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PresentedFrame.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Embedded.Tests.PerformanceFixtureFx13.h"
#pragma warning(pop)
#include "Support.Tests.DxgiAdapter.h"
#include "Support.Tests.HeapWalk.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/Trace.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <psapi.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dwrite.lib")

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
constexpr SIZE kClient{1920, 1080};
constexpr uint64_t kSecondHideBound = 1'000'000u; // restated FX13 clause: after the second hide within 1 MB of after the first
// The restated G13 line, the developer's decision of 2 December 2026: an idle native window at most 10 MB private above its
// device stack at 1080p, judged on the hardware adapter. Its history: the plan's 8 MB above process entry (kOriginalIdleBound,
// printed beside it), then 9 MB (9,000,000 B) above the device stack from the decision of 30 November 2026 until 2 December.
constexpr uint64_t kIdleBound         = 10'000'000u;
constexpr uint64_t kOriginalIdleBound = 8'000'000u; // the original G13 line: idle at most 8 MB above process entry, beside it
constexpr uint64_t kPreShowBound      = 1'000'000u; // original FX13 clause: after hide within 1 MB of pre-show
constexpr int kGateRuns               = 5;
constexpr int kGateIdleSeconds        = 5;
constexpr ULONGLONG kPresentWaitMs    = 20'000u;
constexpr size_t kWindowSteps         = 11u;
constexpr size_t kBareSteps           = 12u;

struct StepFigures
{
    char name[16]{};
    uint64_t privateBytes       = 0u;
    uint64_t workingSetBytes    = 0u;
    uint64_t heapLiveBytes      = 0u;
    uint64_t heapCommittedBytes = 0u;
    uint64_t heapFreeCommitted  = 0u;
    uint64_t heapReservedBytes  = 0u;
    uint64_t heapLiveBlocks     = 0u;
    uint64_t heaps              = 0u;
    uint64_t localVideoBytes    = 0u;
    // What became of the heaps of this step's walk (Support.Tests.HeapWalk.h): its validity and the skipped heaps' identity.
    DxUi::TestSupport::HeapWalkCounts walk;
};

// Process entry, recorded by CaptureHeapRetentionProcessEntry in static storage.
StepFigures g_entry{};
DxUi::TestSupport::HeapWalkSample g_entryHeap{};

void Measure(StepFigures& figures, const char* name, DxUi::TestSupport::HeapWalkSample& heap) noexcept
{
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    static_cast<void>(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)));
    DxUi::TestSupport::WalkProcessHeaps(heap);
    static_cast<void>(strcpy_s(figures.name, name));
    figures.privateBytes       = memory.PrivateUsage;
    figures.workingSetBytes    = memory.WorkingSetSize;
    figures.heapLiveBytes      = heap.total.liveBytes;
    figures.heapCommittedBytes = heap.total.committedBytes;
    figures.heapFreeCommitted  = heap.total.FreeCommittedBytes();
    figures.heapReservedBytes  = heap.total.reservedBytes;
    figures.heapLiveBlocks     = heap.total.liveBlocks;
    figures.heaps              = heap.walked;
    figures.walk               = DxUi::TestSupport::CountsOf(heap);
}

struct PresentCount
{
    uint64_t presents = 0u;
};
void RecordPresent(void* context, const DxUi::Detail::Trace::Record& record) noexcept
{
    if (record.event == DxUi::Detail::Trace::Event::Present && SUCCEEDED(record.result))
        ++static_cast<PresentCount*>(context)->presents;
}

// Waits on the thread's own messages for `milliseconds`, pumping the window between waits.
void Wait(AttachedHostWindow& window, ULONGLONG milliseconds)
{
    const ULONGLONG until = GetTickCount64() + milliseconds;
    for (;;)
    {
        window.PumpMessages();
        const ULONGLONG now = GetTickCount64();
        if (now >= until)
            break;
        static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, static_cast<DWORD>((std::min<ULONGLONG>)(until - now, 50u)), QS_ALLINPUT));
    }
}

// Waits on the thread's messages for `milliseconds` without a window (the bare child).
void WaitIdle(ULONGLONG milliseconds) noexcept
{
    const ULONGLONG until = GetTickCount64() + milliseconds;
    while (GetTickCount64() < until)
        static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 50u, QS_ALLINPUT));
}

// Pumps until `count.presents` passes `before` (or the deadline). True when it did.
bool WaitForPresent(AttachedHostWindow& window, const PresentCount& count, uint64_t before)
{
    const ULONGLONG deadline = GetTickCount64() + kPresentWaitMs;
    while (count.presents <= before && GetTickCount64() < deadline)
    {
        window.PumpMessages();
        if (count.presents <= before)
            static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 50u, QS_ALLINPUT));
    }
    return count.presents > before;
}

struct ChildRun
{
    bool software = true;
    std::vector<StepFigures> steps;
    // The bare child's wall times (microseconds, QueryPerformanceCounter): D3D11CreateDevice alone and the whole stack to its
    // first draw, for the first creation and the two after a release.
    std::vector<std::pair<std::string, double>> times;
    // The bare child's modules loaded by its first creation, and whether each was still loaded after the first release.
    std::vector<std::pair<std::string, bool>> modules;
    [[nodiscard]] const StepFigures& At(std::string_view name) const
    {
        const auto found = std::ranges::find_if(steps, [&](const StepFigures& step) { return name == step.name; });
        Require(found != steps.end(), "a heap retention child records every step");
        return *found;
    }
    [[nodiscard]] double Time(std::string_view name) const
    {
        const auto found = std::ranges::find_if(times, [&](const auto& time) { return time.first == name; });
        Require(found != times.end(), "a bare heap retention child records every creation time");
        return found->second;
    }
};

[[nodiscard]] int64_t Above(uint64_t after, uint64_t before) noexcept
{
    return static_cast<int64_t>(after) - static_cast<int64_t>(before);
}

struct Spread
{
    int64_t minimum = 0;
    int64_t maximum = 0;
    int64_t median  = 0;
};
[[nodiscard]] Spread SpreadOf(std::vector<int64_t> values)
{
    std::ranges::sort(values);
    Spread spread{values.front(), values.back(), values[values.size() / 2u]};
    if (values.size() % 2u == 0u)
        spread.median = (values[values.size() / 2u - 1u] + values[values.size() / 2u]) / 2;
    return spread;
}

[[nodiscard]] std::wstring OwnExecutable()
{
    std::wstring executable(MAX_PATH, L'\0');
    executable.resize(GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));
    Require(! executable.empty(), "the heap retention parent finds its own executable");
    return executable;
}

// One fresh child; false when it failed (its output is then not read).
[[nodiscard]] bool RunChild(std::wstring_view mode, int idleSeconds, const std::filesystem::path& output, ChildRun& run, size_t expectedSteps)
{
    const std::wstring executable = OwnExecutable();
    std::wstring commandLine      = L"\"" + executable + L"\" --heap-retention-child " + std::wstring(mode) + L" " + std::to_wstring(idleSeconds) + L" \"" +
                                    output.wstring() + L"\" --no-activate";
    STARTUPINFOW startup{};
    startup.cb          = sizeof(startup);
    startup.dwFlags     = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNOACTIVATE;
    PROCESS_INFORMATION process{};
    Require(CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0u, nullptr, nullptr, &startup, &process) != FALSE,
            "the heap retention child process starts");
    const wil::unique_handle processHandle(process.hProcess);
    const wil::unique_handle threadHandle(process.hThread);
    const DWORD deadline = static_cast<DWORD>(idleSeconds) * 1000u + 120'000u;
    Require(WaitForSingleObject(processHandle.get(), deadline) == WAIT_OBJECT_0, "the heap retention child ends in time");
    DWORD exitCode = 1u;
    static_cast<void>(GetExitCodeProcess(processHandle.get(), &exitCode));
    if (exitCode != 0u)
    {
        std::cerr << "  [HEAP] heap retention child failed with exit code " << exitCode << '\n';
        return false;
    }
    std::ifstream input{output};
    std::string line;
    run = {};
    while (std::getline(input, line))
    {
        std::istringstream fields(line);
        std::string kind;
        fields >> kind;
        if (kind == "adapter")
        {
            int software = 1;
            fields >> software;
            run.software = software != 0;
            continue;
        }
        if (kind == "time")
        {
            std::string name;
            double microseconds = 0.0;
            fields >> name >> microseconds;
            if (fields)
                run.times.emplace_back(name, microseconds);
            continue;
        }
        if (kind == "module")
        {
            std::string name;
            int loaded = 0;
            fields >> name >> loaded;
            if (fields)
                run.modules.emplace_back(name, loaded != 0);
            continue;
        }
        StepFigures step;
        static_cast<void>(strncpy_s(step.name, kind.c_str(), _TRUNCATE));
        fields >> step.privateBytes >> step.workingSetBytes >> step.heapLiveBytes >> step.heapCommittedBytes >> step.heapFreeCommitted >>
            step.heapReservedBytes >> step.heapLiveBlocks >> step.heaps >> step.localVideoBytes;
        uint32_t truncated = 0u, debugger = 0u;
        fields >> step.walk.heaps >> step.walk.walked >> step.walk.skipped >> step.walk.faulted >> step.walk.bounded >> step.walk.failed >> truncated >>
            debugger >> std::hex >> step.walk.skippedSet >> std::dec;
        step.walk.truncated       = truncated != 0u;
        step.walk.debuggerPresent = debugger != 0u;
        if (fields)
            run.steps.push_back(step);
    }
    input.close();
    std::error_code ignored;
    std::filesystem::remove(output, ignored);
    return run.steps.size() == expectedSteps;
}

void PrintSteps(const ChildRun& run, std::string_view title)
{
    std::cout << std::format("  [HEAP] {} ({}): step, private B, working set B, heap live B, heap committed B, heap free-but-committed B, "
                             "private not in heaps B, local video B; heaps walked/skipped/faulted/bounded/failed, skipped set\n",
                             title,
                             run.software ? "software adapter" : "hardware adapter");
    for (const StepFigures& step : run.steps)
        std::cout << std::format("    {:<10} {:>11} {:>11} {:>11} {:>11} {:>11} {:>11} {:>11}; {}/{}/{}/{}/{} of {}, {:016x}{}{}\n",
                                 step.name,
                                 step.privateBytes,
                                 step.workingSetBytes,
                                 step.heapLiveBytes,
                                 step.heapCommittedBytes,
                                 step.heapFreeCommitted,
                                 Above(step.privateBytes, step.heapCommittedBytes),
                                 step.localVideoBytes,
                                 step.walk.walked,
                                 step.walk.skipped,
                                 step.walk.faulted,
                                 step.walk.bounded,
                                 step.walk.failed,
                                 step.walk.heaps,
                                 step.walk.skippedSet,
                                 step.walk.truncated ? ", truncated" : "",
                                 step.walk.debuggerPresent ? ", debugger attached" : "");
}

struct AdapterResult
{
    bool hardware = false;
    std::vector<ChildRun> runs;
    // Restated clauses and the device stack's cost; the original clauses.
    std::vector<int64_t> idleAboveStack, secondHideAboveFirst, stackAboveBuilt;
    std::vector<int64_t> idleAboveEntry, hiddenAbovePreShow, hiddenAboveDevice;
    // Per run: empty when the run is a valid measurement, otherwise why not (InvalidReason).
    std::vector<std::string> invalid;
    [[nodiscard]] bool Valid() const noexcept
    {
        return std::ranges::all_of(invalid, [](const std::string& reason) { return reason.empty(); });
    }
};

[[nodiscard]] std::filesystem::path ChildOutputDirectory()
{
    std::filesystem::path directory = FindRepoRootForDxUiTests() / ".build" / "test-artifacts" / "heap-retention";
    std::filesystem::create_directories(directory);
    return directory;
}

// Why a window child's run is not a valid measurement, or empty: a step's heap walk is not valid (HeapWalkInvalidReason), or
// the set of skipped heaps changed between the device stack and the last step, the steps every judged line spans (process
// entry and pre-show come before the device stack loads its drivers, which may create heaps of their own).
[[nodiscard]] std::string InvalidReason(const ChildRun& run)
{
    std::optional<uint64_t> skippedSet;
    bool fromStack = false;
    for (const StepFigures& step : run.steps)
    {
        if (const char* const reason = DxUi::TestSupport::HeapWalkInvalidReason(step.walk))
            return std::format("{} at step {}", reason, step.name);
        fromStack = fromStack || std::string_view(step.name) == "stack";
        if (! fromStack)
            continue;
        if (skippedSet && *skippedSet != step.walk.skippedSet)
            return std::format("the set of skipped heaps changed at step {}", step.name);
        skippedSet = step.walk.skippedSet;
    }
    return {};
}

[[nodiscard]] bool RunAdapter(bool hardware, int runs, int idleSeconds, AdapterResult& result)
{
    result          = {};
    result.hardware = hardware;
    for (int index = 0; index < runs; ++index)
    {
        ChildRun run;
        const std::filesystem::path output =
            ChildOutputDirectory() / std::format("child-{}-{}-{}.txt", hardware ? "hardware" : "warp", GetCurrentProcessId(), index);
        if (! RunChild(hardware ? L"Hardware" : L"Warp", idleSeconds, output, run, kWindowSteps))
            return false;
        result.idleAboveStack.push_back(Above(run.At("idle").privateBytes, run.At("stack").privateBytes));
        result.secondHideAboveFirst.push_back(Above(run.At("rehidden").privateBytes, run.At("hidden").privateBytes));
        result.stackAboveBuilt.push_back(Above(run.At("stack").privateBytes, run.At("built").privateBytes));
        result.idleAboveEntry.push_back(Above(run.At("idle").privateBytes, run.At("entry").privateBytes));
        result.hiddenAbovePreShow.push_back(Above(run.At("hidden").privateBytes, run.At("built").privateBytes));
        result.hiddenAboveDevice.push_back(Above(run.At("hidden").privateBytes, run.At("device").privateBytes));
        std::string invalid = InvalidReason(run);
        if (invalid.empty() && run.software == hardware)
            invalid = hardware ? "a software adapter supplied the requested hardware run" : "a hardware adapter supplied the requested WARP run";
        result.invalid.push_back(std::move(invalid));
        result.runs.push_back(std::move(run));
    }
    return true;
}

// One line of figures: every value, its spread, and against a bound the verdict of each run and how many met it.
void PrintLine(const char* adapter, std::string_view what, const std::vector<int64_t>& values, std::optional<uint64_t> bound)
{
    const Spread spread = SpreadOf(values);
    std::string list, verdicts;
    size_t met = 0u;
    for (const int64_t value : values)
    {
        list += (list.empty() ? "" : ", ") + std::to_string(value);
        if (bound)
        {
            const bool within = value <= static_cast<int64_t>(*bound);
            met += within ? 1u : 0u;
            verdicts += (verdicts.empty() ? "" : ", ") + std::string(within ? "met" : "NOT MET");
        }
    }
    std::cout << std::format("  [HEAP] {} {}: {} B over {} fresh processes (min {}, median {}, max {}, spread {}){}\n",
                             adapter,
                             what,
                             list,
                             values.size(),
                             spread.minimum,
                             spread.median,
                             spread.maximum,
                             spread.maximum - spread.minimum,
                             bound ? std::format("; bound {} B, per run: {}; met in {} of {}", *bound, verdicts, met, values.size()) : std::string());
}

void PrintAdapter(const AdapterResult& result, int idleSeconds)
{
    const char* const adapter = result.hardware ? "hardware" : "WARP";
    for (size_t index = 0u; index < result.runs.size(); ++index)
    {
        PrintSteps(result.runs[index], std::format("{} run {}", adapter, index + 1u));
        std::cout << std::format("  [HEAP] {} run {}: {}\n",
                                 adapter,
                                 index + 1u,
                                 result.invalid[index].empty() ? std::string("a valid measurement") : "NOT A VALID MEASUREMENT: " + result.invalid[index]);
    }
    // The gate is judged on the hardware adapter; WARP's figures are recorded, not judged (no verdict).
    const bool judge                = result.hardware && result.Valid();
    const auto judged               = [&](uint64_t bound) { return judge ? std::optional<uint64_t>(bound) : std::nullopt; };
    const std::string_view recorded = judge ? "" : " (recorded, not judged)";
    PrintLine(adapter,
              std::format("restated G13, idle native window ({} s) private above its device stack (idle minus stack){}", idleSeconds, recorded),
              result.idleAboveStack,
              judged(kIdleBound));
    PrintLine(adapter,
              std::format("restated FX13, private after the second hide minus after the first hide{}", recorded),
              result.secondHideAboveFirst,
              judged(kSecondHideBound));
    PrintLine(adapter, "the device stack's own cost, recorded and not bounded (stack minus built)", result.stackAboveBuilt, std::nullopt);
    PrintLine(adapter,
              std::format("original G13 line, idle ({} s) private above process entry{}", idleSeconds, recorded),
              result.idleAboveEntry,
              judged(kOriginalIdleBound));
    PrintLine(adapter,
              std::format("original FX13 clause, private after the first hide minus pre-show{}", recorded),
              result.hiddenAbovePreShow,
              judged(kPreShowBound));
    PrintLine(adapter, "beside them, private after the first hide minus the device step (stack and chain created)", result.hiddenAboveDevice, std::nullopt);
}

void WriteSteps(std::ostream& output, const ChildRun& run)
{
    output << "\"steps\":[";
    for (size_t step = 0u; step < run.steps.size(); ++step)
    {
        const StepFigures& figures = run.steps[step];
        output << (step ? "," : "") << "{\"step\":\"" << figures.name << "\",\"privateBytes\":" << figures.privateBytes
               << ",\"workingSetBytes\":" << figures.workingSetBytes << ",\"heapLiveBytes\":" << figures.heapLiveBytes
               << ",\"heapLiveBlocks\":" << figures.heapLiveBlocks << ",\"heapCommittedBytes\":" << figures.heapCommittedBytes
               << ",\"heapFreeCommittedBytes\":" << figures.heapFreeCommitted << ",\"heapReservedBytes\":" << figures.heapReservedBytes
               << ",\"heaps\":" << figures.heaps << ",\"localVideoBytes\":" << figures.localVideoBytes << ",\"walk\":{"
               << "\"heaps\":" << figures.walk.heaps << ",\"walked\":" << figures.walk.walked << ",\"skipped\":" << figures.walk.skipped
               << ",\"faulted\":" << figures.walk.faulted << ",\"bounded\":" << figures.walk.bounded << ",\"failed\":" << figures.walk.failed
               << ",\"truncated\":" << (figures.walk.truncated ? "true" : "false")
               << ",\"debuggerPresent\":" << (figures.walk.debuggerPresent ? "true" : "false") << ",\"skippedSet\":\""
               << std::format("{:016x}", figures.walk.skippedSet) << "\"}}";
    }
    output << ']';
}

void WriteList(std::ostream& output, const char* name, const std::vector<int64_t>& values)
{
    output << ",\"" << name << "\":[";
    for (size_t index = 0u; index < values.size(); ++index)
        output << (index ? "," : "") << values[index];
    output << ']';
}

void WriteAdapterJson(std::ostream& output, const AdapterResult& result)
{
    output << "{\"adapter\":\"" << (result.hardware ? "hardware" : "WARP") << "\",\"judged\":" << (result.hardware && result.Valid() ? "true" : "false")
           << ",\"runs\":[";
    for (size_t index = 0u; index < result.runs.size(); ++index)
    {
        const std::string& invalid = result.invalid[index];
        output << (index ? "," : "") << "{\"softwareAdapter\":" << (result.runs[index].software ? "true" : "false")
               << ",\"valid\":" << (invalid.empty() ? "true" : "false");
        if (! invalid.empty())
            output << ",\"invalidReason\":\"" << invalid << '"';
        output << ',';
        WriteSteps(output, result.runs[index]);
        output << '}';
    }
    output << ']';
    WriteList(output, "idlePrivateAboveDeviceStackBytes", result.idleAboveStack);
    WriteList(output, "secondHideAboveFirstHideBytes", result.secondHideAboveFirst);
    WriteList(output, "deviceStackPrivateBytes", result.stackAboveBuilt);
    WriteList(output, "originalIdlePrivateAboveEntryBytes", result.idleAboveEntry);
    WriteList(output, "originalHiddenPrivateAbovePreShowBytes", result.hiddenAbovePreShow);
    WriteList(output, "hiddenPrivateAboveDeviceBytes", result.hiddenAboveDevice);
    output << '}';
}

[[nodiscard]] bool Desktop()
{
    if (DxUi::TestSupport::HasInteractiveWindowStation())
        return true;
    SkipDxUiTest("the heap retention window tests need an interactive desktop compositor");
    return false;
}

void RunGate(bool hardware)
{
    if (! Desktop())
        return;
    AdapterResult result;
    Require(RunAdapter(hardware, kGateRuns, kGateIdleSeconds, result), "every heap retention child completes");
    if (hardware && std::ranges::all_of(result.runs, &ChildRun::software))
    {
        SkipDxUiTest("no hardware adapter: the hardware heap retention clause is judged on a hardware adapter");
        return;
    }
    for (const ChildRun& run : result.runs)
    {
        Require(run.software == ! hardware, "each child renders on the adapter it was asked for");
        Require(run.At("entry").privateBytes > 0u && run.At("entry").heaps > 0u, "process entry was recorded with its heap walk");
        Require(run.At("stack").localVideoBytes == 0u || ! hardware || run.At("presented").localVideoBytes > run.At("stack").localVideoBytes,
                "the device stack sample precedes the swap chain and its first frame");
        Require(run.At("presented").localVideoBytes > 0u || ! hardware, "a hardware child presents through video memory");
    }
    PrintAdapter(result, kGateIdleSeconds);
    // The verdicts are printed; a measurement that is not valid fails.
    static_cast<void>(CheckDxUiTestResult(
        result.Valid(), "every heap retention child is a valid measurement (its heap walks valid, one skipped set from the device stack on)"));
}

// The bare attribution child's objects: no DxUi object at all, no window. A Direct3D 11 device, a Direct2D device context, a
// DirectWrite factory and two 1920x1080 B8G8R8A8 textures (the size of a swap chain's two buffers; no swap chain is made, since a
// windowless child has nothing to present to), one frame drawn into the first.
struct BareStack
{
    wil::com_ptr_nothrow<ID3D11Device> device;
    wil::com_ptr_nothrow<ID3D11DeviceContext> context;
    wil::com_ptr_nothrow<ID2D1Factory1> d2dFactory;
    wil::com_ptr_nothrow<IDXGIDevice> dxgi;
    wil::com_ptr_nothrow<ID2D1Device> d2dDevice;
    wil::com_ptr_nothrow<ID2D1DeviceContext> d2dContext;
    wil::com_ptr_nothrow<IDWriteFactory> write;
    wil::com_ptr_nothrow<IDWriteTextFormat> format;
    wil::com_ptr_nothrow<IDWriteTextLayout> layout;
    std::array<wil::com_ptr_nothrow<ID3D11Texture2D>, 2> buffers;
    wil::com_ptr_nothrow<IDXGISurface> surface;
    wil::com_ptr_nothrow<ID2D1Bitmap1> target;
    wil::com_ptr_nothrow<ID2D1SolidColorBrush> brush;
};

[[nodiscard]] double MicrosecondsSince(const LARGE_INTEGER& start) noexcept
{
    LARGE_INTEGER now{}, frequency{};
    static_cast<void>(QueryPerformanceCounter(&now));
    static_cast<void>(QueryPerformanceFrequency(&frequency));
    return static_cast<double>(now.QuadPart - start.QuadPart) * 1'000'000.0 / static_cast<double>(frequency.QuadPart);
}

[[nodiscard]] bool CreateBareDevice(BareStack& stack, bool hardware, double& deviceUs) noexcept
{
    LARGE_INTEGER start{};
    static_cast<void>(QueryPerformanceCounter(&start));
    const HRESULT created = D3D11CreateDevice(nullptr,
                                              hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
                                              nullptr,
                                              D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                              nullptr,
                                              0u,
                                              D3D11_SDK_VERSION,
                                              stack.device.put(),
                                              nullptr,
                                              stack.context.put());
    deviceUs              = MicrosecondsSince(start);
    if (FAILED(created))
        return false;

    wil::com_ptr_nothrow<IDXGIDevice> device;
    wil::com_ptr_nothrow<IDXGIAdapter> adapter;
    wil::com_ptr_nothrow<IDXGIAdapter1> adapter1;
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(stack.device.query_to(device.put())) || FAILED(device->GetAdapter(adapter.put())) || FAILED(adapter.query_to(adapter1.put())) ||
        FAILED(adapter1->GetDesc1(&description)) || DxUi::TestSupport::IsSoftwareAdapter(description) == hardware)
    {
        std::fputs("heap retention bare child: could not verify the requested DXGI adapter type.\n", stderr);
        return false;
    }
    return true;
}

[[nodiscard]] bool CreateBareDirect2D(BareStack& stack) noexcept
{
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), nullptr, stack.d2dFactory.put_void())) &&
           SUCCEEDED(stack.device->QueryInterface(IID_PPV_ARGS(stack.dxgi.put()))) &&
           SUCCEEDED(stack.d2dFactory->CreateDevice(stack.dxgi.get(), stack.d2dDevice.put())) &&
           SUCCEEDED(stack.d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, stack.d2dContext.put()));
}

[[nodiscard]] bool CreateBareText(BareStack& stack) noexcept
{
    constexpr std::wstring_view kText = L"Heap retention attribution";
    return SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), stack.write.put_unknown())) &&
           SUCCEEDED(stack.write->CreateTextFormat(
               L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", stack.format.put())) &&
           SUCCEEDED(stack.write->CreateTextLayout(kText.data(), static_cast<UINT32>(kText.size()), stack.format.get(), 400.0f, 40.0f, stack.layout.put()));
}

[[nodiscard]] bool DrawBareFrame(BareStack& stack) noexcept
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(kClient.cx), desc.Height = static_cast<UINT>(kClient.cy), desc.MipLevels = 1u, desc.ArraySize = 1u;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM, desc.SampleDesc.Count = 1u, desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    for (auto& buffer : stack.buffers)
        if (FAILED(stack.device->CreateTexture2D(&desc, nullptr, buffer.put())))
            return false;
    const D2D1_BITMAP_PROPERTIES1 properties =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(stack.buffers[0]->QueryInterface(IID_PPV_ARGS(stack.surface.put()))) ||
        FAILED(stack.d2dContext->CreateBitmapFromDxgiSurface(stack.surface.get(), &properties, stack.target.put())))
        return false;
    stack.d2dContext->SetTarget(stack.target.get());
    stack.d2dContext->BeginDraw();
    stack.d2dContext->Clear(D2D1::ColorF(0.2f, 0.2f, 0.2f));
    if (SUCCEEDED(stack.d2dContext->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f), stack.brush.put())))
        stack.d2dContext->DrawTextLayout(D2D1::Point2F(8.0f, 8.0f), stack.layout.get(), stack.brush.get());
    if (FAILED(stack.d2dContext->EndDraw()))
        return false;
    stack.context->Flush();
    return true;
}

// The whole stack to its first frame, timed: D3D11CreateDevice alone, and the whole.
[[nodiscard]] bool CreateBareStack(BareStack& stack, bool hardware, double& deviceUs, double& stackUs) noexcept
{
    LARGE_INTEGER start{};
    static_cast<void>(QueryPerformanceCounter(&start));
    const bool created = CreateBareDevice(stack, hardware, deviceUs) && CreateBareDirect2D(stack) && CreateBareText(stack) && DrawBareFrame(stack);
    stackUs            = MicrosecondsSince(start);
    return created;
}

// Releases every object of the stack: the Direct2D context lets go of its target, the immediate context unbinds everything
// (ClearState) and submits what is pending (Flush), then every reference is released, the device last. The shared DirectWrite
// factory is the process's: releasing this reference does not destroy it.
void ReleaseBareStack(BareStack& stack) noexcept
{
    if (stack.d2dContext)
        stack.d2dContext->SetTarget(nullptr);
    if (stack.context)
    {
        stack.context->ClearState();
        stack.context->Flush();
    }
    stack.brush.reset();
    stack.target.reset();
    stack.surface.reset();
    for (auto& buffer : stack.buffers)
        buffer.reset();
    stack.layout.reset();
    stack.format.reset();
    stack.write.reset();
    stack.d2dContext.reset();
    stack.d2dDevice.reset();
    stack.dxgi.reset();
    stack.d2dFactory.reset();
    stack.context.reset();
    stack.device.reset();
}

// The full paths of the process's loaded modules.
[[nodiscard]] std::vector<std::wstring> LoadedModules()
{
    std::vector<HMODULE> handles(1024u);
    DWORD needed = 0u;
    if (! EnumProcessModules(GetCurrentProcess(), handles.data(), static_cast<DWORD>(handles.size() * sizeof(HMODULE)), &needed))
        return {};
    handles.resize((std::min)(handles.size(), static_cast<size_t>(needed / sizeof(HMODULE))));
    std::vector<std::wstring> names;
    for (const HMODULE handle : handles)
    {
        std::wstring name(MAX_PATH, L'\0');
        name.resize(GetModuleFileNameExW(GetCurrentProcess(), handle, name.data(), static_cast<DWORD>(name.size())));
        if (! name.empty())
            names.push_back(std::move(name));
    }
    std::ranges::sort(names);
    return names;
}

// The bare attribution child: entry, command, guard, then the stack step by step to its first frame (d3d11, d2d, dwrite,
// drawn), idle, then twice a release of every device object (released, after 2 s) and a creation again to the first frame
// (recreated). Writes its steps, its creation times and the modules its first creation loaded.
[[nodiscard]] int RunBareChild(bool hardware, int idleSeconds, const wchar_t* outputPath, std::array<StepFigures, 16>& steps, size_t& count)
{
    auto heap = std::make_unique<DxUi::TestSupport::HeapWalkSample>();
    std::vector<std::pair<std::string, double>> times;
    Measure(steps[count++], "guard", *heap);
    const std::vector<std::wstring> modulesBefore = LoadedModules();
    BareStack stack;
    LARGE_INTEGER start{};
    static_cast<void>(QueryPerformanceCounter(&start));
    double deviceUs = 0.0;
    if (! CreateBareDevice(stack, hardware, deviceUs))
        return 1;
    Measure(steps[count++], "d3d11", *heap);
    if (! CreateBareDirect2D(stack))
        return 1;
    Measure(steps[count++], "d2d", *heap);
    if (! CreateBareText(stack))
        return 1;
    Measure(steps[count++], "dwrite", *heap);
    if (! DrawBareFrame(stack))
        return 1;
    const double stackUs = MicrosecondsSince(start); // includes the three samples above (heap walks)
    Measure(steps[count++], "drawn", *heap);
    times.emplace_back("create1Device", deviceUs);
    times.emplace_back("create1StackWithSamples", stackUs);
    std::vector<std::wstring> loaded = LoadedModules();
    std::vector<std::wstring> added;
    std::ranges::set_difference(loaded, modulesBefore, std::back_inserter(added));
    WaitIdle(static_cast<ULONGLONG>(idleSeconds) * 1000u);
    Measure(steps[count++], "idle", *heap);
    for (int cycle = 0; cycle < 2; ++cycle)
    {
        ReleaseBareStack(stack);
        WaitIdle(2'000u);
        Measure(steps[count++], cycle == 0 ? "released" : "released2", *heap);
        if (cycle == 0)
            loaded = LoadedModules();
        double againDeviceUs = 0.0, againStackUs = 0.0;
        if (! CreateBareStack(stack, hardware, againDeviceUs, againStackUs))
            return 1;
        times.emplace_back(cycle == 0 ? "create2Device" : "create3Device", againDeviceUs);
        times.emplace_back(cycle == 0 ? "create2Stack" : "create3Stack", againStackUs);
        Measure(steps[count++], cycle == 0 ? "recreated" : "recreated2", *heap);
    }
    std::ofstream output{std::filesystem::path(outputPath), std::ios::binary};
    for (size_t index = 0u; index < count; ++index)
    {
        const StepFigures& step = steps[index];
        output << step.name << ' ' << step.privateBytes << ' ' << step.workingSetBytes << ' ' << step.heapLiveBytes << ' ' << step.heapCommittedBytes << ' '
               << step.heapFreeCommitted << ' ' << step.heapReservedBytes << ' ' << step.heapLiveBlocks << ' ' << step.heaps << ' ' << step.localVideoBytes
               << ' ' << step.walk.heaps << ' ' << step.walk.walked << ' ' << step.walk.skipped << ' ' << step.walk.faulted << ' ' << step.walk.bounded << ' '
               << step.walk.failed << ' ' << (step.walk.truncated ? 1 : 0) << ' ' << (step.walk.debuggerPresent ? 1 : 0) << ' ' << std::hex
               << step.walk.skippedSet << std::dec << '\n';
    }
    for (const auto& [name, microseconds] : times)
        output << "time " << name << ' ' << std::format("{:.1f}", microseconds) << '\n';
    for (const std::wstring& module : added)
    {
        const bool stillLoaded = std::ranges::binary_search(loaded, module);
        std::string base;
        for (const wchar_t unit : std::filesystem::path(module).filename().wstring())
            base.push_back(unit < 128 ? static_cast<char>(unit) : '?');
        output << "module " << base << ' ' << (stillLoaded ? 1 : 0) << '\n';
    }
    output << "adapter " << (hardware ? 0 : 1) << '\n';
    output.close();
    return output ? 0 : 1;
}

int RunHeapRetentionChild(int argc, wchar_t** argv)
{
    const std::wstring_view mode = argc > 2 ? std::wstring_view(argv[2]) : std::wstring_view();
    if (argc != 6 || (mode != L"Hardware" && mode != L"Warp" && mode != L"BareHardware" && mode != L"BareWarp") ||
        std::wstring_view(argv[5]) != L"--no-activate")
    {
        std::fputs("--heap-retention-child requires Hardware|Warp|BareHardware|BareWarp, idle seconds, an output path and --no-activate.\n", stderr);
        return 2;
    }
    const bool bare       = mode.starts_with(L"Bare");
    const bool hardware   = mode == L"Hardware" || mode == L"BareHardware";
    const int idleSeconds = _wtoi(argv[3]);
    if (idleSeconds < 0 || idleSeconds > 600)
        return 2;
    auto heap = std::make_unique<DxUi::TestSupport::HeapWalkSample>();
    std::array<StepFigures, 16> steps{};
    size_t count   = 0u;
    steps[count++] = g_entry;
    Measure(steps[count++], "command", *heap);
    DxUi::TestSupport::ScopedWindowActivationBlocker guard;
    if (! guard.Start())
    {
        std::fputs("heap retention child: the activation guard could not be installed.\n", stderr);
        return 1;
    }
    if (bare)
        return RunBareChild(hardware, idleSeconds, argv[4], steps, count);
    bool software = true;
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Measure(steps[count++], "guard", *heap);
        PresentCount presents;
        DxUi::Detail::Trace::InstallSinkForTest(&RecordPresent, &presents);
        const auto uninstall = wil::scope_exit([]() noexcept { DxUi::Detail::Trace::InstallSinkForTest(nullptr, nullptr); });
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, ! hardware);
        auto theme          = window.Host().GetTheme();
        theme.reducedMotion = true;
        window.Host().SetTheme(theme);
        window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        static_cast<void>(PerformanceFixtures::Fx13::BuildApplication(window.Host()));
        // The 1920x1080 client off every monitor, not shown: what PlacePresentedCaptureWindow does, without SWP_SHOWWINDOW.
        {
            const DxUi::TestSupport::ScopedWindowDpiContext context(window.Hwnd());
            RECT outer{0, 0, kClient.cx, kClient.cy};
            const auto style   = static_cast<DWORD>(GetWindowLongPtrW(window.Hwnd(), GWL_STYLE));
            const auto exStyle = static_cast<DWORD>(GetWindowLongPtrW(window.Hwnd(), GWL_EXSTYLE));
            static_cast<void>(AdjustWindowRectExForDpi(&outer, style, FALSE, exStyle, GetDpiForWindow(window.Hwnd())));
            static_cast<void>(SetWindowPos(window.Hwnd(),
                                           HWND_BOTTOM,
                                           -32000,
                                           -32000,
                                           outer.right - outer.left,
                                           outer.bottom - outer.top,
                                           SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING));
        }
        window.PumpMessages();
        if (IsWindowVisible(window.Hwnd()) != FALSE || presents.presents != 0u)
        {
            std::fputs("heap retention child: the window must not be shown before the pre-show sample.\n", stderr);
            return 1;
        }
        Measure(steps[count++], "built", *heap);
        const auto video = [](StepFigures& figures)
        {
            DxUi::NativeVideoMemory memory;
            if (DxUi::QueryNativeVideoMemory(memory))
                figures.localVideoBytes = memory.localUsageBytes;
        };
        // The device stack alone, before any swap chain or frame (restated G13 line's reference point).
        if (! DxUi::PresentedFrameAccess::EnsureDeviceStackForTest(window.Host()) || presents.presents != 0u)
        {
            std::fputs("heap retention child: the device stack could not be created without a swap chain.\n", stderr);
            return 1;
        }
        Measure(steps[count], "stack", *heap);
        video(steps[count++]);
        if (! window.Host().PrimeForShow())
        {
            std::fputs("heap retention child: PrimeForShow failed.\n", stderr);
            return 1;
        }
        Measure(steps[count], "device", *heap);
        video(steps[count++]);
        // The host's own show path: the first frame is rendered and presented for the show, then the window is shown.
        if (! window.Host().RenderInitialFrameForShow() || ! DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), kClient))
        {
            std::fputs("heap retention child: the window was not shown off-screen without activation.\n", stderr);
            return 1;
        }
        if (! WaitForPresent(window, presents, 0u))
        {
            std::fprintf(stderr,
                         "heap retention child: the shown window did not present (%llu renders, last present 0x%08X).\n",
                         static_cast<unsigned long long>(window.Host().DebugGetRenderCount()),
                         static_cast<unsigned>(window.Host().DebugGetLastPresentResult()));
            return 1;
        }
        window.PumpMessages();
        Measure(steps[count], "presented", *heap);
        video(steps[count++]);
        Wait(window, static_cast<ULONGLONG>(idleSeconds) * 1000u);
        Measure(steps[count], "idle", *heap);
        video(steps[count++]);
        ShowWindow(window.Hwnd(), SW_HIDE);
        Wait(window, 2'000u);
        Measure(steps[count], "hidden", *heap);
        video(steps[count++]);
        const uint64_t before = presents.presents;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        if (! WaitForPresent(window, presents, before))
        {
            std::fputs("heap retention child: the window shown again did not present.\n", stderr);
            return 1;
        }
        Wait(window, 1'000u);
        Measure(steps[count], "reshown", *heap);
        video(steps[count++]);
        ShowWindow(window.Hwnd(), SW_HIDE);
        Wait(window, 2'000u);
        Measure(steps[count], "rehidden", *heap);
        video(steps[count++]);
        // Inspect the adapter after the last sample so the identity diagnostics stay outside the measured workload.
        const auto adapter = PresentedFrameTests::ReadAdapterIdentity(window.Host());
        software           = adapter.software;
        std::fprintf(stderr,
                     "heap retention child adapter %s (0x%04X:0x%04X, %s).\n",
                     adapter.description.c_str(),
                     adapter.vendorId,
                     adapter.deviceId,
                     software ? "software" : "hardware");
        if (guard.BlockedActivationCount() != 0u || guard.BlockedFocusCount() != 0u)
            std::fprintf(stderr,
                         "heap retention child: the guard refused %llu activations and %llu focus transfers.\n",
                         static_cast<unsigned long long>(guard.BlockedActivationCount()),
                         static_cast<unsigned long long>(guard.BlockedFocusCount()));
    }
    std::ofstream output{std::filesystem::path(argv[4]), std::ios::binary};
    for (size_t index = 0u; index < count; ++index)
    {
        const StepFigures& step = steps[index];
        output << step.name << ' ' << step.privateBytes << ' ' << step.workingSetBytes << ' ' << step.heapLiveBytes << ' ' << step.heapCommittedBytes << ' '
               << step.heapFreeCommitted << ' ' << step.heapReservedBytes << ' ' << step.heapLiveBlocks << ' ' << step.heaps << ' ' << step.localVideoBytes
               << ' ' << step.walk.heaps << ' ' << step.walk.walked << ' ' << step.walk.skipped << ' ' << step.walk.faulted << ' ' << step.walk.bounded << ' '
               << step.walk.failed << ' ' << (step.walk.truncated ? 1 : 0) << ' ' << (step.walk.debuggerPresent ? 1 : 0) << ' ' << std::hex
               << step.walk.skippedSet << std::dec << '\n';
    }
    output << "adapter " << (software ? 1 : 0) << '\n';
    output.close();
    return output ? 0 : 1;
}

// The bare experiment's figures of one adapter: what creation cost, what each release returned (and its share of what the
// creation cost), what each creation again cost, and the times.
void PrintBareAdapter(bool hardware, const std::vector<ChildRun>& runs)
{
    const char* const adapter = hardware ? "hardware" : "WARP";
    std::vector<int64_t> created, returned1, again1, returned2, again2, workingReturned1;
    std::string share1, share2, deviceTimes, againTimes, again2Times, stackAgain;
    for (const ChildRun& run : runs)
    {
        const int64_t cost = Above(run.At("idle").privateBytes, run.At("guard").privateBytes);
        created.push_back(cost);
        returned1.push_back(Above(run.At("idle").privateBytes, run.At("released").privateBytes));
        again1.push_back(Above(run.At("recreated").privateBytes, run.At("released").privateBytes));
        returned2.push_back(Above(run.At("recreated").privateBytes, run.At("released2").privateBytes));
        again2.push_back(Above(run.At("recreated2").privateBytes, run.At("released2").privateBytes));
        workingReturned1.push_back(Above(run.At("idle").workingSetBytes, run.At("released").workingSetBytes));
        const auto percent = [](int64_t part, int64_t whole) { return whole > 0 ? 100.0 * static_cast<double>(part) / static_cast<double>(whole) : 0.0; };
        share1 += std::format("{}{:.1f}%", share1.empty() ? "" : ", ", percent(returned1.back(), cost));
        share2 += std::format("{}{:.1f}%", share2.empty() ? "" : ", ", percent(returned2.back(), again1.back()));
        deviceTimes += std::format("{}{:.0f}", deviceTimes.empty() ? "" : ", ", run.Time("create1Device"));
        againTimes += std::format("{}{:.0f}", againTimes.empty() ? "" : ", ", run.Time("create2Device"));
        again2Times += std::format("{}{:.0f}", again2Times.empty() ? "" : ", ", run.Time("create3Device"));
        stackAgain += std::format("{}{:.0f}/{:.0f}", stackAgain.empty() ? "" : ", ", run.Time("create2Stack"), run.Time("create3Stack"));
    }
    PrintLine(adapter, "bare: the stack's cost to its first frame, idle minus guard", created, std::nullopt);
    PrintLine(adapter, "bare: the first release returns (idle minus released)", returned1, std::nullopt);
    std::cout << std::format("  [HEAP] {} bare: share of the creation's cost the first release returns, per run: {}\n", adapter, share1);
    PrintLine(adapter, "bare: working set the first release returns", workingReturned1, std::nullopt);
    PrintLine(adapter, "bare: creating it again costs (recreated minus released)", again1, std::nullopt);
    PrintLine(adapter, "bare: the second release returns (recreated minus released2)", returned2, std::nullopt);
    std::cout << std::format("  [HEAP] {} bare: share of the second creation's cost the second release returns, per run: {}\n", adapter, share2);
    PrintLine(adapter, "bare: creating it a third time costs (recreated2 minus released2)", again2, std::nullopt);
    std::cout << std::format(
        "  [HEAP] {} bare: D3D11CreateDevice wall time, us: first {}; second {}; third {}\n", adapter, deviceTimes, againTimes, again2Times);
    std::cout << std::format("  [HEAP] {} bare: the whole stack to its first frame again, us (second/third): {}\n", adapter, stackAgain);
    std::string kept, unloaded;
    for (const auto& [name, stillLoaded] : runs.front().modules)
        (stillLoaded ? kept : unloaded) += (stillLoaded ? (kept.empty() ? "" : ", ") : (unloaded.empty() ? "" : ", ")) + name;
    std::cout << std::format("  [HEAP] {} bare (run 1): modules the first creation loaded, still loaded after its release: {}; unloaded: {}\n",
                             adapter,
                             kept.empty() ? "none" : kept,
                             unloaded.empty() ? "none" : unloaded);
}

int RunHeapRetentionCommand(int argc, wchar_t** argv)
{
    if (argc != 6 || std::wstring_view(argv[5]) != L"--no-activate")
    {
        std::fputs("--heap-retention requires an output path, a run count, idle seconds and --no-activate.\n", stderr);
        return 2;
    }
    const int runs        = _wtoi(argv[3]);
    const int idleSeconds = _wtoi(argv[4]);
    if (runs < 1 || runs > 50 || idleSeconds < 0 || idleSeconds > 600)
    {
        std::fputs("--heap-retention runs 1 to 50 children, each idle 0 to 600 s.\n", stderr);
        return 2;
    }
    const std::filesystem::path outputPath(argv[2]);
    if (outputPath.has_parent_path())
        std::filesystem::create_directories(outputPath.parent_path());
    if (std::wstring_view(argv[1]) == L"--heap-retention-bare")
    {
        // The attribution experiment (no DxUi, no window), hardware then WARP; printed, and each run's steps written as JSON.
        std::ostringstream json;
        json << "{\"schema\":2,\"workloadOwner\":\"DxUi\",\"fixture\":\"dxui-heap-retention-bare-device-v2\",\"configuration\":\""
             << PerformanceFixtures::ConfigurationName() << "\",\"determinismGate\":false,\"runs\":[";
        bool first = true;
        for (const bool hardware : {true, false})
        {
            std::vector<ChildRun> adapterRuns;
            for (int index = 0; index < runs; ++index)
            {
                ChildRun run;
                const std::filesystem::path child =
                    ChildOutputDirectory() / std::format("bare-{}-{}-{}.txt", hardware ? "hardware" : "warp", GetCurrentProcessId(), index);
                if (! RunChild(hardware ? L"BareHardware" : L"BareWarp", idleSeconds, child, run, kBareSteps))
                    return 1;
                PrintSteps(run, std::format("bare device, {} run {}", hardware ? "hardware" : "WARP", index + 1));
                json << (first ? "" : ",") << "{\"adapter\":\"" << (hardware ? "hardware" : "WARP") << "\",";
                WriteSteps(json, run);
                json << ",\"timesUs\":{";
                for (size_t time = 0u; time < run.times.size(); ++time)
                    json << (time ? "," : "") << '"' << run.times[time].first << "\":" << std::format("{:.1f}", run.times[time].second);
                json << "},\"modulesLoadedByFirstCreation\":[";
                for (size_t module = 0u; module < run.modules.size(); ++module)
                    json << (module ? "," : "") << "{\"name\":\"" << run.modules[module].first
                         << "\",\"loadedAfterRelease\":" << (run.modules[module].second ? "true" : "false") << '}';
                json << "]}";
                first = false;
                adapterRuns.push_back(std::move(run));
            }
            PrintBareAdapter(hardware, adapterRuns);
        }
        json << "]}\n";
        std::ofstream output{outputPath, std::ios::binary};
        output << json.str();
        return output ? 0 : 1;
    }
    std::ostringstream adapters;
    bool valid = true;
    for (const bool hardware : {true, false})
    {
        AdapterResult result;
        if (! RunAdapter(hardware, runs, idleSeconds, result))
            return 1;
        PrintAdapter(result, idleSeconds);
        valid = valid && result.Valid();
        adapters << (hardware ? "" : ",");
        WriteAdapterJson(adapters, result);
    }
    std::ofstream output{outputPath, std::ios::binary};
    output << "{\"schema\":2,\"workloadOwner\":\"DxUi\",\"fixture\":\"dxui-heap-retention-window-v2\",\"fixtureId\":\"FX13\",\"configuration\":\""
           << PerformanceFixtures::ConfigurationName() << "\",\"compiler\":" << _MSC_FULL_VER << ",\"clientWidthPx\":" << kClient.cx
           << ",\"clientHeightPx\":" << kClient.cy << ",\"idleSeconds\":" << idleSeconds
           << ",\"systemHeap\":" << (DxUi::TestSupport::HeapWalkUsesSystemHeap() ? "true" : "false")
           << ",\"determinismGate\":false,\"boundsBytes\":{\"idleAboveDeviceStack\":" << kIdleBound << ",\"secondHideAboveFirstHide\":" << kSecondHideBound
           << ",\"originalHiddenAbovePreShow\":" << kPreShowBound << ",\"originalIdleAboveEntry\":" << kOriginalIdleBound
           << "},\"judgedAdapter\":\"hardware\",\"adapters\":[" << adapters.str() << "],\"valid\":" << (valid ? "true" : "false") << "}\n";
    output.close();
    // The receipt is written either way; a measurement that is not valid fails the command.
    if (! valid)
        std::fputs("--heap-retention: not a valid measurement (see each run's invalidReason)\n", stderr);
    return output && valid ? 0 : 1;
}
} // namespace

void CaptureHeapRetentionProcessEntry() noexcept
{
    Measure(g_entry, "entry", g_entryHeap);
}

int RunHeapRetentionCommandLine(int argc, wchar_t** argv)
{
    if (argc < 2)
        return -1;
    const std::wstring_view command(argv[1]);
    if (command == L"--heap-retention-child")
        return RunHeapRetentionChild(argc, argv);
    if (command == L"--heap-retention" || command == L"--heap-retention-bare")
        return RunHeapRetentionCommand(argc, argv);
    return -1;
}

// The restated clauses and the original ones on both adapters (WARP folds its swap chain and rendering into private bytes).
// Every value and the spread are reported; on the hardware adapter with each run's verdict, met or NOT MET, which is printed
// and never fails the test (Measurements/PerformanceAndMotion_2026-11-13/W9.5); on WARP recorded, not judged.
void TestHeapRetentionNativeWindowOnHardware()
{
    RunGate(true);
}
void TestHeapRetentionNativeWindowOnWarp()
{
    RunGate(false);
}
