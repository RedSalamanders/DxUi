#pragma once
// Performance fixtures: the host-neutral model (Specs/Testing/Testing_Validation.md, "Performance fixtures"; plan item
// W0.4). A fixture is defined once, in its own header (Embedded.Tests.PerformanceFixtureFx<N>.h), as a Definition and a
// Scenario. Every consumer drives that one definition: the counter and memory receipt, the hardware timing harness
// (FrameTiming), the determinism gate, the incremental-versus-fresh pixel oracle and item gate tests. The two runners live
// in the executables' entry points: Embedded.Tests.PerformanceFixtures.h (EmbeddedHost, with the C++ allocation sink) and
// Controls.Tests.PerformanceFixtures.cpp (WindowHost). This header compiles in both test executables, so a fixture header
// uses only DxUi, the standard library and what is declared here: never Check, Require, GraphicsFixture or a host window.
#include <DxUi/DxUi.h>
#include <DxUi/Embedded.h>

#include "Support.Tests.HeapWalk.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Scenarios and records are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
namespace PerformanceFixtures
{
// The hosts a fixture runs on. A runner skips a fixture that does not name its host.
enum class Host : uint8_t
{
    Embedded = 1u,
    Window   = 2u,
};
using HostMask                       = uint8_t;
inline constexpr HostMask kEmbedded  = 1u;
inline constexpr HostMask kWindow    = 2u;
inline constexpr HostMask kBothHosts = kEmbedded | kWindow;

[[nodiscard]] constexpr bool Supports(HostMask hosts, Host host) noexcept
{
    return (hosts & static_cast<HostMask>(host)) != 0u;
}
[[nodiscard]] constexpr std::string_view HostName(Host host) noexcept
{
    return host == Host::Embedded ? "embedded" : "window";
}

// One size of the scene: the device-pixel surface or client area and its DPI. variants[0] is the default. A hardware-only
// variant is declared for hardware timing and receipts; WARP runs, the determinism gate among them, leave it out. A
// receipt-only variant is a full-size scene too heavy for the ordinary suites: receipts and hardware timing run it on any
// adapter, and the suites' determinism gate leaves it out (its own runs are compared with performance-fixtures.ps1).
struct Variant
{
    std::string_view name; // stable lowercase id used on command lines and in receipt names: "default", "uhd-192dpi"
    UINT width        = 0u;
    UINT height       = 0u;
    float dpi         = 96.0f;
    bool hardwareOnly = false;
    bool receiptOnly  = false;
};

// A warm-up phase settles first-use state (device resources, caches, process-wide DirectWrite state): its counters are
// recorded but two runs in one process may differ there, so the determinism gate compares measured phases only.
enum class PhaseKind : uint8_t
{
    Warmup,
    Measured,
};
struct Phase
{
    std::string_view name; // lowercase id: "warm", "clean", "dirty", "hover"
    size_t steps   = 0u;   // steps the receipt and the determinism gate record; a step is one action and one frame
    PhaseKind kind = PhaseKind::Measured;
    std::string_view description;
};

// What a step may do to its host besides changing the controls it built: input in device pixels of the variant, the
// frozen fixture clock and the host size. Both runners implement it; nothing here waits, sleeps or reads the real clock.
class HostPort
{
public:
    HostPort()                           = default;
    HostPort(const HostPort&)            = delete;
    HostPort& operator=(const HostPort&) = delete;
    HostPort(HostPort&&)                 = delete;
    HostPort& operator=(HostPort&&)      = delete;
    virtual ~HostPort()                  = default;
    // Pointer input; a WindowHost receives the matching mouse message. Returns whether the host handled it.
    virtual bool Pointer(const DxUi::PointerEvent& event) = 0;
    // Keyboard input. On a WindowHost, modifier state comes from the real keyboard, so a window step sends no modifiers.
    virtual bool Key(UINT virtualKey, bool down, UINT modifiers = 0u) = 0;
    virtual bool Character(wchar_t character, UINT modifiers = 0u)    = 0;
    // Advances the fixture clock, which starts at kClockOriginMs for every run, and delivers one animation tick at the new
    // time when the host has animation pending. The only source of time a step sees.
    virtual void AdvanceTime(uint64_t milliseconds) = 0;
    // Changes the host's pixel size and DPI; the next frame renders at the new size.
    virtual void Resize(UINT width, UINT height, float dpi) = 0;
    [[nodiscard]] virtual uint64_t NowMs() const noexcept   = 0;
};
inline constexpr uint64_t kClockOriginMs = 1'000'000u;

struct Context
{
    Host host;
    const Variant& variant;
    DxUi::ControlHost& controls; // the host's control tree: Build sets its root
    HostPort& port;
};

// One live instance of a fixture on one host. The runner owns it and its host and destroys the host first, so a scenario
// may own the models its controls borrow. Build and Step never render: the runner renders exactly one frame after every
// step (none after Build, so a fixture whose steps need prepared layout, such as hit testing, starts with a warm-up
// phase). The state after a step depends only on the steps applied before it and the frames rendered after each, never on
// the real clock or randomness, which lets the pixel oracle replay any prefix on a new instance and compare.
class Scenario
{
public:
    Scenario()                           = default;
    Scenario(const Scenario&)            = delete;
    Scenario& operator=(const Scenario&) = delete;
    Scenario(Scenario&&)                 = delete;
    Scenario& operator=(Scenario&&)      = delete;
    virtual ~Scenario()                  = default;
    // Only for a scene that owns its EmbeddedHost and is shared verbatim with a benchmark (FX5's ComplexUiScene): attach and
    // build it on `device` and return its host. The runner then uses that host and calls Build with it. Default: none, and
    // the runner supplies an attached host with the fixture's theme.
    virtual DxUi::EmbeddedHost* AttachOwnEmbeddedHost(ID3D11Device* /*device*/, HRESULT& result)
    {
        result = S_OK;
        return nullptr;
    }
    virtual HRESULT Build(Context& context) = 0;
    // Applies step `step` of phase `phase` (an index into Definition::phases). Every step index must be accepted, also beyond
    // the phase's declared count: the timing harness plays the timed phase for as many frames as it measures.
    virtual void Step(Context& context, size_t phase, size_t step) = 0;
};

// The fixture as the plan declares it. Fixture headers define one constexpr Definition each; see the catalog.
struct Definition
{
    std::string_view id;    // "FX5"
    std::string_view title; // one line
    std::string_view scenario;
    std::span<const std::string_view> budgets; // plan budgets this fixture proves: "G2", "G3"
    HostMask hosts = 0u;
    std::span<const Variant> variants;
    std::span<const Phase> phases;
    std::string_view timedPhase;               // the phase performance-timing.ps1 -Phase Dirty plays; -Phase Clean renders unchanged frames
    std::span<const std::string_view> sources; // repository paths of the scene; the receipt hashes them with the framework's own
    bool reducedMotion                    = true;
    std::unique_ptr<Scenario> (*create)() = nullptr; // nullptr: declared by the plan, not built yet
    // Nonzero: the embedded runner also counts, per step, the C++ allocations of at least this many bytes
    // ("cppLargeAllocations"), such as copies of a document of that size; 0 leaves that counter out of the receipt.
    size_t largeAllocationBytes = 0u;
    // The fixture's models tally their own allocations (GridModelAllocationScope): the embedded runner then also reports, per
    // step, "model.cellDataAllocations" and "model.treeItemAllocations", the parts of cppAllocations made inside its Grid
    // and Tree models' callbacks (FX9).
    bool countsModelAllocations = false;
    // Each step's frame repeats, within the same step, until the host needs no further preparation: one step is then one
    // action with every owner turn of cooperative preparation it causes (FX8's rich document). Honored by the embedded
    // runner; a fixture that sets it runs on the embedded host only.
    bool settlePreparation = false;
    // Takes the foreground: only the interactive run executes it (Tests/README.md, "Performance fixtures"). Its own runner in
    // DxUi.ControlTests.exe runs it, under test.ps1 -Interactive or performance-fixtures.ps1 -Interactive, never through a
    // Scenario, so `create` stays nullptr. Every other runner, gate, receipt command and the timing harness skips it, says
    // "<id>: interactive, not run" and never fails on it.
    bool interactiveOnly = false;
    // The timed phase's Step(phase, n) does the same kind of work for every n past its declared step count (FX5's
    // ComplexUiScene::Update is periodic). Otherwise performance-timing.ps1 times only the declared steps: after the last
    // one, the scene is rebuilt and the phases before the timed phase replayed, outside the timed frames, and the next
    // frame plays step 0 again. A wheel phase that scrolled on past its declared steps would reach the end of its list
    // and time thousands of frames that change nothing.
    bool timedPhaseRepeats = false;

    [[nodiscard]] constexpr bool Built() const noexcept
    {
        return (create != nullptr || interactiveOnly) && ! phases.empty() && ! variants.empty() && hosts != 0u;
    }
    [[nodiscard]] constexpr const Variant* FindVariant(std::string_view name) const noexcept
    {
        for (const Variant& variant : variants)
            if (variant.name == name)
                return &variant;
        return nullptr;
    }
    [[nodiscard]] constexpr std::optional<size_t> FindPhase(std::string_view name) const noexcept
    {
        for (size_t index = 0u; index < phases.size(); ++index)
            if (phases[index].name == name)
                return index;
        return std::nullopt;
    }
};

// ---- Replay ----------------------------------------------------------------------------------------------------------
// A fixture's steps as one sequence, phase after phase: what the incremental-versus-fresh oracle (W0.5,
// Support.Tests.IncrementalParity.h) replays. Its ParityScript build function builds the scenario on the scene's host,
// and its step function maps oracle step k (1-based) to StepAt(definition, k - 1) and applies it through a HostPort over
// the oracle scene. A fixture that owns its host (FX5) is replayed by its own runner instead.
struct PhaseStep
{
    size_t phase = 0u;
    size_t step  = 0u;
};
[[nodiscard]] constexpr size_t TotalSteps(const Definition& definition) noexcept
{
    size_t total = 0u;
    for (const Phase& phase : definition.phases)
        total += phase.steps;
    return total;
}
// The phase and step at `index` (0-based) of the whole sequence; nullopt past its end.
[[nodiscard]] constexpr std::optional<PhaseStep> StepAt(const Definition& definition, size_t index) noexcept
{
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
    {
        if (index < definition.phases[phase].steps)
            return PhaseStep{phase, index};
        index -= definition.phases[phase].steps;
    }
    return std::nullopt;
}

// ---- Records ---------------------------------------------------------------------------------------------------------

// The work of one step: the action and its frame. cppAllocations is the C++ allocation sink, counted only where the
// executable replaces the allocation functions (the Embedded suite).
struct StepRecord
{
    DxUi::Detail::WorkCounters work{};
    uint64_t cppAllocations      = 0u;
    uint64_t cppLargeAllocations = 0u; // of at least Definition::largeAllocationBytes; 0 where not counted
    // Of cppAllocations, those made inside the fixture's Grid model's GetCellData and its Tree model's GetVisibleItem
    // (Definition::countsModelAllocations; the models' GridModelAllocationScope, Embedded.Tests.PerformanceGridModels.h): the
    // share that is application code, not the library's. 0 where not counted.
    uint64_t modelCellDataAllocations = 0u;
    uint64_t modelTreeItemAllocations = 0u;
};

// Process and host memory at one point of a run (the W0.3 fields). Absent parts are not measurable on that host or adapter.
struct MemorySample
{
    std::string_view at;    // "device", "built", "phase" (after the named phase's last step), "hidden"
    std::string_view phase; // for "phase" samples
    uint64_t privateBytes    = 0u;
    uint64_t workingSetBytes = 0u;
    std::optional<int64_t> trackedLiveBytes; // live C++ bytes since the scene build began (Embedded suite only)
    std::optional<DxUi::EmbeddedStatistics> retained;
    bool video                        = false; // a hardware adapter reported video memory
    uint64_t localVideoUsageBytes     = 0u;
    uint64_t localVideoBudgetBytes    = 0u;
    uint64_t nonLocalVideoUsageBytes  = 0u;
    uint64_t nonLocalVideoBudgetBytes = 0u;
    // W9.5: the heap walk of the process heaps (Support.Tests.HeapWalk.h), taken after the run's resource tracker was swept
    // (a "phase" sample follows the sweep of the phase's last step; "built" and the hidden samples have no tracker). Like
    // private bytes and working set, advisory: never compared by the determinism gate. heapUnswept is the same walk taken
    // before that last sweep, while the tracker still held every layout created in the step (phase samples only).
    std::optional<DxUi::TestSupport::HeapWalkSample> heap;
    std::optional<DxUi::TestSupport::HeapWalkFigures> heapUnswept;
};

// W9.5: a heap walk inside a phase, after the sweep of `step` (RunOptions::heapTraceEverySteps). Advisory, as above.
// Each point keeps what became of the heaps of its walk: a point feeds the peak of gate clause 1, so its validity counts as
// a sample's does.
struct HeapTracePoint
{
    std::string_view phase;
    size_t step = 0u;
    DxUi::TestSupport::HeapWalkFigures figures;
    DxUi::TestSupport::HeapWalkCounts counts;
};

struct PhaseRecord
{
    size_t index = 0u;
    std::vector<StepRecord> steps;
};

struct AdapterRecord
{
    std::string description;
    UINT vendorId       = 0u;
    UINT deviceId       = 0u;
    bool software       = true;
    uint64_t driver     = 0u; // UMD version from CheckInterfaceSupport
    uint64_t videoBytes = 0u;
};

// One registered retained cache after the last phase (W9.1): its registry name, live entries and resident bytes
// (bytesCounted false: the registry row has no byte count).
struct CacheRecord
{
    std::string name;
    uint64_t entries  = 0u;
    bool bytesCounted = false;
    uint64_t bytes    = 0u;
};

// The Grid cell probe after the last phase (W9.1, restated by W9.4): first the G13 per-cell counter below, then every
// visible Grid hidden and shown twice, a frame each time, each heap sample after a sweep of the run's resource tracker
// (which otherwise keeps every layout created since its last sweep alive, so an unswept sample counts released layouts).
// Recorded: the cell entries released (those holding a layout and the single-line cells drawn from captured glyph runs),
// the live heap bytes the first hide returned and the bytes the second show added over the second hide (the cells' own
// rebuild: their layouts or runs, entries and strings, after the first cycle filled what process-wide caches it fills).
// Live heap bytes are the busy blocks of every process heap: exact at the moment, but they include any concurrent
// allocation of another thread.
struct GridCellRelease
{
    uint64_t cells         = 0u; // layouts + glyphRunCells
    uint64_t layouts       = 0u;
    uint64_t glyphRunCells = 0u;
    // The G13 per-cell counter (W9.4), sampled before the hide after a sweep of the run's resource tracker: the Grids'
    // registry row bytes (entries, key strings, captured runs, spares), the value layouts they keep (refused and multiline
    // cells) times DirectWrite's bytes per layout measured in this process, over the visible cells (rows times columns).
    uint64_t visibleCells  = 0u;
    uint64_t rowBytes      = 0u;
    uint64_t keptLayouts   = 0u;
    uint64_t refusedCells  = 0u;
    int64_t bytesPerLayout = 0; // 0: not measurable here (the process heaps did not grow: AddressSanitizer)
    [[nodiscard]] std::optional<uint64_t> RetainedBytesPerVisibleCell() const noexcept
    {
        if (visibleCells == 0u || (keptLayouts != 0u && bytesPerLayout <= 0))
            return std::nullopt;
        return (rowBytes + keptLayouts * static_cast<uint64_t>((std::max)(bytesPerLayout, int64_t{0}))) / visibleCells;
    }
    int64_t releasedHeapBytes = 0;
    int64_t rebuiltHeapBytes  = 0;
};

struct RunRecord
{
    const Definition* definition = nullptr;
    const Variant* variant       = nullptr;
    Host host                    = Host::Embedded;
    bool hardware                = false;
    bool cppAllocationsCounted   = false;
    bool drawCallsCounted        = false; // counting COM wrappers installed: frame.drawCalls is meaningful
    AdapterRecord adapter;
    // The form of motion the host's theme asks for once the scene is built: a variant may ask for another one than its definition.
    DxUi::MotionMode motion = DxUi::MotionMode::Full;
    std::vector<PhaseRecord> phases;
    std::vector<MemorySample> memory;
    uint64_t entryPrivateBytes = 0u;
    uint64_t trackedResources  = 0u;
    uint64_t trackerOverflow   = 0u;
    // G13 inputs (W9.1), set by a runner that observes them: the controls and the editors (TextField, ComboBox) of the
    // built tree, the registered caches after the last phase and the Grid cell release probe.
    std::optional<uint64_t> controls;
    std::optional<uint64_t> editors;
    std::optional<uint64_t> richEditors; // RichTextEditor controls: their history is not in largestTextHistoryBytes
    std::vector<CacheRecord> caches;
    std::optional<GridCellRelease> gridCells;
    std::vector<HeapTracePoint> heapTrace; // W9.5, empty unless the runner was asked for it

    [[nodiscard]] const PhaseRecord& Phase(std::string_view name) const
    {
        const std::optional<size_t> index = definition->FindPhase(name);
        return phases.at(index.value());
    }
};

[[nodiscard]] inline DxUi::MotionMode MotionModeOf(const DxUi::ThemePalette& theme) noexcept
{
    return theme.reducedMotion ? theme.reducedMotionForm : DxUi::MotionMode::Full;
}
[[nodiscard]] constexpr std::string_view MotionModeName(DxUi::MotionMode mode) noexcept
{
    switch (mode)
    {
        case DxUi::MotionMode::Reduce: return "reduce";
        case DxUi::MotionMode::Remove: return "remove";
        case DxUi::MotionMode::Full:
        default: return "full";
    }
}

// Every counter a record carries, by qualified name: "cppAllocations", "created" (resources over every kind), "churn",
// then each W0.1 counter as "<group>.<name>" (resource kinds as "resources.<kind>.created" and ".destroyed").
template <typename Visitor> void ForEachCounter(const StepRecord& step, Visitor&& visit)
{
    visit(std::string_view("cppAllocations"), step.cppAllocations);
    visit(std::string_view("cppLargeAllocations"), step.cppLargeAllocations);
    visit(std::string_view("model.cellDataAllocations"), step.modelCellDataAllocations);
    visit(std::string_view("model.treeItemAllocations"), step.modelTreeItemAllocations);
    visit(std::string_view("created"), DxUi::Detail::TotalCreated(step.work));
    visit(std::string_view("churn"), DxUi::Detail::Churn(step.work));
    DxUi::Detail::ForEachWorkCounter(step.work,
                                     [&](const char* group, const char* name, uint64_t value)
    {
        std::array<char, 96> qualified{};
        size_t length = 0u;
        for (const char* part : {group, ".", name})
            for (; *part && length + 1u < qualified.size(); ++part)
                qualified[length++] = *part;
        visit(std::string_view(qualified.data(), length), value);
    });
}

[[nodiscard]] inline std::optional<uint64_t> CounterValue(const StepRecord& step, std::string_view name)
{
    std::optional<uint64_t> found;
    ForEachCounter(step,
                   [&](std::string_view counter, uint64_t value)
    {
        if (counter == name)
            found = value;
    });
    return found;
}

struct CounterSummary
{
    uint64_t minimum = 0u;
    uint64_t maximum = 0u;
    uint64_t total   = 0u;
};

// Minimum, maximum and total of one counter over a phase's steps. Throws std::out_of_range for an unknown counter, which
// ends a test run as an unexpected exception: a gate must name counters that exist.
[[nodiscard]] inline CounterSummary Summarize(const PhaseRecord& phase, std::string_view name)
{
    CounterSummary summary{};
    bool first = true;
    for (const StepRecord& step : phase.steps)
    {
        const std::optional<uint64_t> value = CounterValue(step, name);
        if (! value)
            throw std::out_of_range("unknown performance fixture counter");
        summary.minimum = first ? *value : (std::min)(summary.minimum, *value);
        summary.maximum = (std::max)(summary.maximum, *value);
        summary.total += *value;
        first = false;
    }
    return summary;
}

// The first counter that differs between two runs of one fixture, variant and host, in measured phases.
struct Difference
{
    std::string phase;
    size_t step = 0u;
    std::string counter;
    uint64_t first  = 0u;
    uint64_t second = 0u;
};

[[nodiscard]] inline std::optional<Difference> FirstDifference(const RunRecord& first, const RunRecord& second)
{
    if (first.definition != second.definition || first.variant != second.variant || first.host != second.host || first.phases.size() != second.phases.size())
        return Difference{"<run>", 0u, "<fixture, variant or host>", 0u, 0u};
    for (size_t phase = 0u; phase < first.phases.size(); ++phase)
    {
        const auto& declared = first.definition->phases[phase];
        if (declared.kind != PhaseKind::Measured)
            continue;
        const auto& a = first.phases[phase].steps;
        const auto& b = second.phases[phase].steps;
        if (a.size() != b.size())
            return Difference{std::string(declared.name), (std::min)(a.size(), b.size()), "<step count>", a.size(), b.size()};
        for (size_t step = 0u; step < a.size(); ++step)
        {
            std::vector<std::pair<std::string, uint64_t>> values;
            ForEachCounter(a[step], [&](std::string_view name, uint64_t value) { values.emplace_back(std::string(name), value); });
            size_t index = 0u;
            std::optional<Difference> difference;
            ForEachCounter(b[step],
                           [&](std::string_view, uint64_t value)
            {
                if (! difference && values[index].second != value)
                    difference = Difference{std::string(declared.name), step, values[index].first, values[index].second, value};
                ++index;
            });
            if (difference)
                return difference;
        }
    }
    return std::nullopt;
}

[[nodiscard]] inline std::string Describe(const RunRecord& run, const Difference& difference)
{
    return std::string(run.definition->id) + ' ' + std::string(run.variant->name) + ' ' + std::string(HostName(run.host)) + " phase " + difference.phase +
           " step " + std::to_string(difference.step) + ": " + difference.counter + " was " + std::to_string(difference.first) + " in the first run and " +
           std::to_string(difference.second) + " in the second";
}

// ---- G13 memory budget lines (W9.1) ------------------------------------------------------------------------------------
// Every receipt reports each line of budget G13 (plan section 1) as a counter, compared with its budget. A line a fixture
// cannot observe is "not measured" with the reason; the private-bytes line is advisory, a band compared between paired
// runs (same-binary drift is about 0.3 MB), and never judged. A counted line over its budget must be a recorded exception
// naming the item that closes it; when that item lands it deletes its row below, and the gate then enforces the budget.
// A row whose line is within budget is stale and fails the gate too, so a fixed line cannot keep its exception.
struct BudgetLine
{
    std::string_view id;
    std::string_view statement; // the plan's words
    std::string_view counter;   // what the receipt reports
    uint64_t limit = 0u;        // bytes
    bool advisory  = false;
};
inline constexpr std::array kG13Lines{
    // The plan's line said 8 MB above process entry; the developer's decision of 2 December 2026 (9 MB from 30 November until
    // then) restated it as below, judged on the hardware adapter by W9.5's native window gate (Controls.Tests.HeapRetention.cpp).
    // A fixture counts from process entry, its device stack included, so here the line stays an advisory band, never a verdict.
    BudgetLine{"idle-private",
               "idle native window <= 10 MB private above its device stack at 1080p (judged by the W9.5 window gate on hardware)",
               "private bytes after the last phase, shown, minus private bytes at process entry (device stack included)",
               10'000'000u,
               true},
    BudgetLine{"minimized-video",
               "<= 8 MiB video memory when minimized",
               "local video memory usage of the process, hidden (a hidden embedded view is its minimized state)",
               8u * 1024u * 1024u},
    BudgetLine{"per-control",
               "<= 912 B per control all-in on the FX12 10,000-control form",
               "tracked live C++ bytes after the build divided by the controls of the built tree (host attachment included)",
               912u},
    BudgetLine{"per-grid-cell",
               "<= 1 KB per visible single-line Grid cell",
               "steady-state retained bytes per visible Grid cell after a tracker sweep: the registry row of the Grids' cell entries plus the "
               "layouts they keep times DirectWrite's bytes per layout measured in this process (process-wide DirectWrite and Direct2D caches "
               "not counted)",
               1'000u},
    BudgetLine{"text-history",
               "<= 4 MiB text history per editor",
               "EmbeddedStatistics::largestTextHistoryBytes after the last phase (TextField and ComboBox; RichTextEditor history is not counted)",
               4u * 1024u * 1024u},
};

struct BudgetException
{
    std::string_view fixture;
    std::string_view line;
    std::string_view closingItem;
    std::string_view finding;
};
inline constexpr std::array kG13Exceptions{
    // The per-control line is judged on every fixture at the one limit of the FX12 form (W9.6, 24 November 2026). A fixture over it
    // holds few controls, so what is shared divides over few: the host attachment (at most 7,488 tracked bytes, the whole two-control
    // tree of FX14) and data that is no control's own state (documents, item lists, models). Measured on WARP, x64 Release.
    // Only the fixtures whose gate calls G13Failures (FX5, FX13) enforce a row; the others report it in their receipts.
    BudgetException{"FX1",
                    "per-control",
                    "W9.6",
                    "4 controls, 35,277 B each (141,111 B in all): the host attachment and a 64 Ki-unit multiline document are shared by 4 controls"},
    BudgetException{"FX2",
                    "per-control",
                    "W9.6",
                    "3 controls, 26,028 B each (78,086 B in all, draw calls counted): the host attachment and the ComboBox lists of 500 and 100 items are "
                    "shared by 3 controls"},
    BudgetException{
        "FX3",
        "per-control",
        "W9.6",
        "2 controls, 4,240 B each (8,480 B in all, draw calls counted): the host attachment is shared by 2 controls and the Grid's model is synthetic"},
    BudgetException{"FX6",
                    "per-control",
                    "W9.6",
                    "6 controls, 22,686 B each (136,119 B in all): the host attachment and a hidden 64 Ki-unit multiline document are shared by 6 controls"},
    BudgetException{
        "FX7", "per-control", "W9.6", "3 controls, 90,470 B each (271,410 B in all): the host attachment and a 65,472-unit document are shared by 3 controls"},
    BudgetException{"FX8",
                    "per-control",
                    "W9.6",
                    "1 control, 67,922 B (default variant, draw calls counted): one RichTextEditor holds the whole document, so the host attachment and the "
                    "document are that control's"},
    BudgetException{
        "FX9", "per-control", "W9.6", "3 controls, 3,158 B each (9,476 B in all): the host attachment is shared by 3 controls; the models are synthetic"},
    BudgetException{"FX10",
                    "per-control",
                    "W9.6",
                    "54 controls, 999 B each (53,994 B in all): the host attachment, the Grid's 500-row model, the editors' text and a RichTextEditor document "
                    "are shared by 54 controls"},
    BudgetException{"FX11",
                    "per-control",
                    "W9.6",
                    "12 controls, 1,324 B each (15,888 B in all, draw calls counted): the host attachment, at most 7,488 B, is shared by 12 controls"},
    BudgetException{
        "FX14", "per-control", "W9.6", "2 controls, 3,744 B each (7,488 B in all, draw calls counted): the host attachment is shared by 2 controls"},
    BudgetException{"FX5",
                    "minimized-video",
                    "the developer's decision on the G13 minimized line (W9.2)",
                    "hidden 24,940,544 B (the view's 3,686,400 B surface released, its destruction not yet submitted); FX5 attaches its own host, so no "
                    "hint is sampled; after the application's own ClearState and Trim 13,082,624 B, all of it on the application's device (its 720p "
                    "target and the device's floor once it has rendered)"},
    BudgetException{"FX13", "per-control", "W9.6", "35 controls (971 B each, 34,008 B in all): the host attachment, at most 7,488 B, is shared by 35 controls"},
    // W9.2: an embedded view's process usage is mostly the application's: the line is judged on a native window
    // (Controls.Tests.VideoMemory.cpp), where it is not met either (the device's floor). Measured on the RTX 5080, Debug.
    BudgetException{"FX13",
                    "minimized-video",
                    "the developer's decision on the G13 minimized line (W9.2)",
                    "hidden 26,906,624 B; after DxUi's ClearCachedResources hint 26,906,624 B (DxUi's Direct2D caches held nothing measurable); after "
                    "the application's own ClearState and Trim 17,997,824 B: the view's 8,294,400 B surface is returned, the rest is the application's "
                    "(its 1080p target and its device's floor)"},
};

enum class BudgetVerdict : uint8_t
{
    Met,
    Exceeded,
    Advisory,
    NotMeasured,
};
struct BudgetResult
{
    const BudgetLine* line = nullptr;
    std::optional<uint64_t> value;
    std::string_view reason; // why a line is not measured
    BudgetVerdict verdict            = BudgetVerdict::NotMeasured;
    const BudgetException* exception = nullptr;
};

[[nodiscard]] constexpr const BudgetException* FindBudgetException(std::string_view fixture, std::string_view line) noexcept
{
    for (const BudgetException& exception : kG13Exceptions)
        if (exception.fixture == fixture && exception.line == line)
            return &exception;
    return nullptr;
}

[[nodiscard]] inline std::array<BudgetResult, kG13Lines.size()> EvaluateG13(const RunRecord& run)
{
    const MemorySample* built  = nullptr;
    const MemorySample* shown  = nullptr; // after the last phase
    const MemorySample* hidden = nullptr;
    for (const MemorySample& sample : run.memory)
    {
        if (sample.at == "built")
            built = &sample;
        else if (sample.at == "phase")
            shown = &sample;
        else if (sample.at == "hidden")
            hidden = &sample;
    }
    std::array<BudgetResult, kG13Lines.size()> results{};
    for (size_t index = 0u; index < kG13Lines.size(); ++index)
    {
        BudgetResult& result      = results[index];
        result.line               = &kG13Lines[index];
        const std::string_view id = result.line->id;
        if (id == "idle-private")
        {
            if (shown)
                result.value = shown->privateBytes > run.entryPrivateBytes ? shown->privateBytes - run.entryPrivateBytes : 0u;
            else
                result.reason = "no sample after the last phase";
        }
        else if (id == "minimized-video")
        {
            if (hidden && hidden->video)
                result.value = hidden->localVideoUsageBytes;
            else
                result.reason = "software adapter: rendering uses system memory, which private bytes count";
        }
        else if (id == "per-control")
        {
            if (built && built->trackedLiveBytes && run.controls && *run.controls)
                result.value = static_cast<uint64_t>((std::max)(*built->trackedLiveBytes, int64_t{0})) / *run.controls;
            else
                result.reason = "this executable does not replace the allocation functions";
        }
        else if (id == "per-grid-cell")
        {
            if (run.gridCells && run.gridCells->visibleCells && run.gridCells->RetainedBytesPerVisibleCell())
                result.value = run.gridCells->RetainedBytesPerVisibleCell();
            else if (run.gridCells && run.gridCells->visibleCells)
                result.reason = "a layout's DirectWrite bytes could not be measured: the process heaps did not grow (AddressSanitizer allocates outside them)";
            else
                result.reason = run.gridCells ? "the fixture shows no Grid cell" : "the run did not probe Grid cell release";
        }
        else if (id == "text-history")
        {
            if (run.editors && *run.editors && shown && shown->retained)
                result.value = shown->retained->largestTextHistoryBytes;
            else if (run.editors && ! *run.editors && run.richEditors.value_or(0u))
                result.reason = "the fixture's editors are RichTextEditors, whose piece-shared history has no byte count yet (W9.3)";
            else
                result.reason = run.editors && ! *run.editors ? "the fixture has no TextField or ComboBox" : "this host does not report EmbeddedStatistics";
        }
        if (result.line->advisory && result.value)
            result.verdict = BudgetVerdict::Advisory;
        else if (result.value)
            result.verdict = *result.value <= result.line->limit ? BudgetVerdict::Met : BudgetVerdict::Exceeded;
        result.exception = FindBudgetException(run.definition->id, id);
    }
    return results;
}

// The gate on a run: a counted line over its budget without a recorded exception, or a recorded exception on a line
// within its budget. Empty when the run passes.
[[nodiscard]] inline std::vector<std::string> G13Failures(const RunRecord& run)
{
    std::vector<std::string> failures;
    for (const BudgetResult& result : EvaluateG13(run))
    {
        const std::string line = std::string(run.definition->id) + " G13 " + std::string(result.line->id) + ": ";
        if (result.verdict == BudgetVerdict::Exceeded && ! result.exception)
            failures.push_back(line + std::to_string(*result.value) + " bytes exceed the budget of " + std::to_string(result.line->limit));
        else if (result.verdict == BudgetVerdict::Met && result.exception)
            failures.push_back(line + std::to_string(*result.value) + " bytes meet the budget: delete the recorded exception of " +
                               std::string(result.exception->closingItem));
    }
    return failures;
}

// ---- Heap retention (W9.5) -------------------------------------------------------------------------------------------
// Gate clause 1 of W9.5: on FX9 (10 s of scrolling) and FX3, the growth of free-but-committed heap bytes after warm-up is at
// most 2 MB (2,000,000 B, the plan's MB as in G13). The baseline is the swept heap walk after the last warm-up phase; the
// growth is the largest free-but-committed figure of every later measured point (each measured phase's end sample and the
// in-phase trace) minus the baseline. Hidden samples are not in it (clause 2 judges a hide). Advisory like every heap figure:
// the determinism gate never compares it. Judged on the hardware adapter, as a printed verdict that fails no test; what fails
// is a run that is not a valid measurement (HeapRetention::Valid).
inline constexpr uint64_t kHeapRetentionGrowthLimitBytes = 2'000'000u;
struct HeapRetention
{
    bool measured = false;
    std::string_view baselinePhase;
    uint64_t baselineFreeCommittedBytes = 0u;
    uint64_t baselineCommittedBytes     = 0u;
    uint64_t baselineLiveBytes          = 0u;
    int64_t peakGrowthBytes             = 0;
    std::string_view peakPhase;
    std::optional<size_t> peakStep;      // nullopt: the phase's end sample
    int64_t endGrowthBytes          = 0; // the last measured phase's end sample
    int64_t endCommittedGrowthBytes = 0;
    int64_t endLiveGrowthBytes      = 0;
    size_t points                   = 0u;
    // Whether the run is a valid measurement: every walk of the run (each memory sample and each trace point between them)
    // valid (HeapWalkInvalidReason) and the same set of skipped heaps in all of them. Empty when valid; a gate fails otherwise
    // and judges no figure. The counts beside the baseline and the peak are those of their walks.
    std::string invalidReason;
    size_t walks = 0u;
    DxUi::TestSupport::HeapWalkCounts baselineCounts;
    DxUi::TestSupport::HeapWalkCounts peakCounts;
    [[nodiscard]] bool Valid() const noexcept
    {
        return measured && invalidReason.empty();
    }
};

[[nodiscard]] inline HeapRetention EvaluateHeapRetention(const RunRecord& run)
{
    HeapRetention result;
    const auto kindOf = [&](std::string_view phase) -> std::optional<PhaseKind>
    {
        if (const std::optional<size_t> index = run.definition->FindPhase(phase))
            return run.definition->phases[*index].kind;
        return std::nullopt;
    };
    // The validity of the run: every walk, in samples and between them, and one set of skipped heaps throughout.
    std::optional<uint64_t> skippedSet;
    const auto check = [&](const DxUi::TestSupport::HeapWalkCounts& counts, std::string_view where)
    {
        ++result.walks;
        if (! result.invalidReason.empty())
            return;
        if (const char* const reason = DxUi::TestSupport::HeapWalkInvalidReason(counts))
            result.invalidReason = std::string(reason) + " (" + std::string(where) + ")";
        else if (skippedSet && *skippedSet != counts.skippedSet)
            result.invalidReason = "the set of skipped heaps changed during the run (" + std::string(where) + ")";
        skippedSet = counts.skippedSet;
    };
    for (const MemorySample& sample : run.memory)
        if (sample.heap)
            check(DxUi::TestSupport::CountsOf(*sample.heap), std::string(sample.at) + " " + std::string(sample.phase));
    for (const HeapTracePoint& point : run.heapTrace)
        check(point.counts, std::string(point.phase) + " step " + std::to_string(point.step));
    const MemorySample* baseline = nullptr;
    for (const MemorySample& sample : run.memory)
        if (sample.at == "phase" && sample.heap && kindOf(sample.phase) == PhaseKind::Warmup)
            baseline = &sample;
    if (! baseline)
        return result;
    result.baselineCounts                          = DxUi::TestSupport::CountsOf(*baseline->heap);
    const auto growth                              = [](uint64_t after, uint64_t before) { return static_cast<int64_t>(after) - static_cast<int64_t>(before); };
    const DxUi::TestSupport::HeapWalkFigures& base = baseline->heap->total;
    result.measured                                = true;
    result.baselinePhase                           = baseline->phase;
    result.baselineFreeCommittedBytes              = base.FreeCommittedBytes();
    result.baselineCommittedBytes                  = base.committedBytes;
    result.baselineLiveBytes                       = base.liveBytes;
    bool first                                     = true;
    const auto consider                            = [&](const DxUi::TestSupport::HeapWalkFigures& figures,
                                                         const DxUi::TestSupport::HeapWalkCounts& counts,
                                                         std::string_view phase,
                                                         std::optional<size_t> step)
    {
        const int64_t value = growth(figures.FreeCommittedBytes(), result.baselineFreeCommittedBytes);
        ++result.points;
        if (first || value > result.peakGrowthBytes)
        {
            result.peakGrowthBytes = value;
            result.peakPhase       = phase;
            result.peakStep        = step;
            result.peakCounts      = counts;
        }
        first = false;
    };
    for (const HeapTracePoint& point : run.heapTrace)
        if (kindOf(point.phase) == PhaseKind::Measured)
            consider(point.figures, point.counts, point.phase, point.step);
    for (const MemorySample& sample : run.memory)
        if (sample.at == "phase" && sample.heap && kindOf(sample.phase) == PhaseKind::Measured)
        {
            consider(sample.heap->total, DxUi::TestSupport::CountsOf(*sample.heap), sample.phase, std::nullopt);
            result.endGrowthBytes          = growth(sample.heap->total.FreeCommittedBytes(), result.baselineFreeCommittedBytes);
            result.endCommittedGrowthBytes = growth(sample.heap->total.committedBytes, result.baselineCommittedBytes);
            result.endLiveGrowthBytes      = growth(sample.heap->total.liveBytes, result.baselineLiveBytes);
        }
    if (result.points == 0u)
        result.measured = false;
    return result;
}

// ---- Receipt JSON ----------------------------------------------------------------------------------------------------
// The native part of a receipt; performance-fixtures.ps1 adds provenance, input hashes and the README.

inline void WriteJsonString(std::ostream& output, std::string_view text)
{
    output << '"';
    for (const char c : text)
    {
        if (c == '"' || c == '\\')
            output << '\\' << c;
        else if (static_cast<unsigned char>(c) < 0x20u || static_cast<unsigned char>(c) >= 0x7Fu)
            output << '?';
        else
            output << c;
    }
    output << '"';
}

inline void WriteRetainedJson(std::ostream& output, const DxUi::EmbeddedStatistics& stats)
{
    output << "{\"surfaceBytes\":" << stats.surfaceBytes << ",\"cachedBrushes\":" << stats.cachedBrushes << ",\"cachedTextFormats\":" << stats.cachedTextFormats
           << ",\"retainedTextLayouts\":" << stats.retainedTextLayouts << ",\"retainedTextLayoutUnits\":" << stats.retainedTextLayoutUnits
           << ",\"retainedBitmaps\":" << stats.retainedBitmaps << ",\"retainedBitmapBytes\":" << stats.retainedBitmapBytes
           << ",\"retainedCacheEntries\":" << stats.retainedCacheEntries << ",\"retainedCacheBytes\":" << stats.retainedCacheBytes
           << ",\"largestTextHistoryBytes\":" << stats.largestTextHistoryBytes << '}';
}

// The G13 lines of a run and the registered caches behind retainedCacheEntries and retainedCacheBytes (W9.1).
inline void WriteBudgetLinesJson(std::ostream& output, const RunRecord& run)
{
    output << "{\"G13\":[";
    bool first = true;
    for (const BudgetResult& result : EvaluateG13(run))
    {
        output << (first ? "" : ",") << "{\"line\":";
        WriteJsonString(output, result.line->id);
        output << ",\"budget\":";
        WriteJsonString(output, result.line->statement);
        output << ",\"counter\":";
        WriteJsonString(output, result.line->counter);
        output << ",\"limitBytes\":" << result.line->limit << ",\"measuredBytes\":";
        if (result.value)
            output << *result.value;
        else
            output << "null";
        output << ",\"status\":\"";
        switch (result.verdict)
        {
            case BudgetVerdict::Met: output << "met"; break;
            case BudgetVerdict::Exceeded: output << (result.exception ? "recorded exception" : "exceeded"); break;
            case BudgetVerdict::Advisory: output << "advisory"; break;
            case BudgetVerdict::NotMeasured: output << "not measured"; break;
        }
        output << '"';
        if (! result.reason.empty())
        {
            output << ",\"reason\":";
            WriteJsonString(output, result.reason);
        }
        if (result.exception)
        {
            output << ",\"exception\":{\"closingItem\":";
            WriteJsonString(output, result.exception->closingItem);
            output << ",\"finding\":";
            WriteJsonString(output, result.exception->finding);
            output << '}';
        }
        output << '}';
        first = false;
    }
    output << "]}";
}

inline void WriteCachesJson(std::ostream& output, const RunRecord& run)
{
    output << '[';
    for (size_t index = 0u; index < run.caches.size(); ++index)
    {
        const CacheRecord& cache = run.caches[index];
        output << (index ? "," : "") << "{\"name\":";
        WriteJsonString(output, cache.name);
        output << ",\"entries\":" << cache.entries << ",\"residentBytes\":";
        if (cache.bytesCounted)
            output << cache.bytes;
        else
            output << "null";
        output << '}';
    }
    output << ']';
}

inline void WriteHeapFiguresJson(std::ostream& output, const DxUi::TestSupport::HeapWalkFigures& figures)
{
    output << "{\"liveBytes\":" << figures.liveBytes << ",\"liveBlocks\":" << figures.liveBlocks << ",\"freeCommittedBytes\":" << figures.FreeCommittedBytes()
           << ",\"freeListedBytes\":" << figures.freeListedBytes << ",\"freeListedBlocks\":" << figures.freeListedBlocks
           << ",\"unlistedCommittedBytes\":" << figures.UnlistedCommittedBytes() << ",\"committedBytes\":" << figures.committedBytes
           << ",\"reservedBytes\":" << figures.reservedBytes << ",\"largeBytes\":" << figures.largeBytes << ",\"largeBlocks\":" << figures.largeBlocks
           << ",\"overheadBytes\":" << figures.liveOverheadBytes + figures.freeOverheadBytes << '}';
}

// What became of the heaps of one walk, written beside its figures (members of the enclosing object).
inline void WriteHeapCountsJson(std::ostream& output, const DxUi::TestSupport::HeapWalkCounts& counts)
{
    output << "\"heaps\":" << counts.heaps << ",\"walked\":" << counts.walked << ",\"skipped\":" << counts.skipped << ",\"faulted\":" << counts.faulted
           << ",\"bounded\":" << counts.bounded << ",\"failed\":" << counts.failed << ",\"truncated\":" << (counts.truncated ? "true" : "false")
           << ",\"debuggerPresent\":" << (counts.debuggerPresent ? "true" : "false") << ",\"skippedSet\":\"" << std::format("{:016x}", counts.skippedSet)
           << '"';
}

// The heap walk of one sample: the totals, the walk's own counts, the skipped heaps' handles, and the live and listed free
// bytes by size class.
inline void WriteHeapSampleJson(std::ostream& output, const DxUi::TestSupport::HeapWalkSample& heap)
{
    output << "{\"total\":";
    WriteHeapFiguresJson(output, heap.total);
    output << ',';
    WriteHeapCountsJson(output, DxUi::TestSupport::CountsOf(heap));
    output << ",\"skippedHeaps\":[";
    bool firstSkipped = true;
    for (const DxUi::TestSupport::HeapWalkHeap& entry : heap.perHeap)
        if (entry.outcome == DxUi::TestSupport::HeapWalkOutcome::Skipped)
        {
            output << (firstSkipped ? "" : ",") << '"' << std::format("{:#x}", entry.handle) << '"';
            firstSkipped = false;
        }
    output << "],\"lowFragmentationHeaps\":" << DxUi::TestSupport::LowFragmentationHeaps(heap);
    for (const auto& [name, classes] :
         {std::pair{"liveBytesBySizeClass", &heap.liveBytesByClass}, std::pair{"freeListedBytesBySizeClass", &heap.freeListedBytesByClass}})
    {
        output << ",\"" << name << "\":[";
        for (size_t index = 0u; index < classes->size(); ++index)
            output << (index ? "," : "") << (*classes)[index];
        output << ']';
    }
    output << '}';
}

inline void WriteMemoryJson(std::ostream& output, const RunRecord& run)
{
    const auto delta = [](uint64_t after, uint64_t before) { return static_cast<int64_t>(after) - static_cast<int64_t>(before); };
    output << "{\"entryPrivateBytes\":" << run.entryPrivateBytes << ",\"heapWalk\":{\"status\":\"advisory: not compared by the determinism gate\","
           << "\"systemHeap\":" << (DxUi::TestSupport::HeapWalkUsesSystemHeap() ? "true" : "false")
           << ",\"method\":\"the process heap and every heap with its low-fragmentation front end on walked under its own lock, every other heap "
              "listed and skipped, nothing read from it and its bytes in no figure (Tests/Support/Support.Tests.HeapWalk.h); heaps, walked, "
              "skipped, faulted, bounded and failed count them in each sample and each trace point, with skippedSet naming the skipped heaps "
              "(their handles in each sample); a run whose walks are not all valid or whose skipped set changes is not a valid measurement; after a sweep of "
              "the run's resource tracker; freeCommittedBytes is committed bytes minus live blocks and their "
              "headers; size class n holds blocks of (8 << n, 16 << n] "
              "bytes\"},\"videoMemory\":{\"applicable\":"
           << (run.adapter.software ? "false" : "true");
    if (run.adapter.software)
        output << ",\"reason\":\"software adapter: rendering uses system memory, which privateBytes counts\"";
    output << "},\"trackedLiveBytes\":";
    if (run.cppAllocationsCounted)
        output << "\"measured from the scene build onwards\"";
    else
        output << "\"not measured: this executable does not replace the allocation functions\"";
    output << ",\"samples\":[";
    for (size_t index = 0u; index < run.memory.size(); ++index)
    {
        const MemorySample& sample = run.memory[index];
        output << (index ? "," : "") << "{\"at\":";
        WriteJsonString(output, sample.at);
        if (! sample.phase.empty())
        {
            output << ",\"phase\":";
            WriteJsonString(output, sample.phase);
        }
        output << ",\"privateBytes\":" << sample.privateBytes << ",\"workingSetBytes\":" << sample.workingSetBytes;
        if (sample.trackedLiveBytes)
            output << ",\"trackedLiveBytes\":" << *sample.trackedLiveBytes;
        if (sample.video)
            output << ",\"localVideoUsageBytes\":" << sample.localVideoUsageBytes << ",\"localVideoBudgetBytes\":" << sample.localVideoBudgetBytes
                   << ",\"nonLocalVideoUsageBytes\":" << sample.nonLocalVideoUsageBytes << ",\"nonLocalVideoBudgetBytes\":" << sample.nonLocalVideoBudgetBytes;
        if (sample.retained)
        {
            output << ",\"retained\":";
            WriteRetainedJson(output, *sample.retained);
        }
        if (sample.heap)
        {
            output << ",\"heap\":";
            WriteHeapSampleJson(output, *sample.heap);
        }
        if (sample.heapUnswept)
        {
            output << ",\"heapUnswept\":";
            WriteHeapFiguresJson(output, *sample.heapUnswept);
        }
        output << '}';
    }
    output << ']';
    if (! run.heapTrace.empty())
    {
        output << ",\"heapTrace\":[";
        for (size_t index = 0u; index < run.heapTrace.size(); ++index)
        {
            const HeapTracePoint& point = run.heapTrace[index];
            output << (index ? "," : "") << "{\"phase\":";
            WriteJsonString(output, point.phase);
            output << ",\"step\":" << point.step << ",\"heap\":";
            WriteHeapFiguresJson(output, point.figures);
            output << ',';
            WriteHeapCountsJson(output, point.counts);
            output << '}';
        }
        output << ']';
    }
    if (const HeapRetention retention = EvaluateHeapRetention(run); retention.measured)
    {
        output << ",\"heapRetention\":{\"status\":\"advisory\",\"baselinePhase\":";
        WriteJsonString(output, retention.baselinePhase);
        output << ",\"baselineFreeCommittedBytes\":" << retention.baselineFreeCommittedBytes
               << ",\"peakFreeCommittedGrowthBytes\":" << retention.peakGrowthBytes << ",\"peakPhase\":";
        WriteJsonString(output, retention.peakPhase);
        output << ",\"peakStep\":";
        if (retention.peakStep)
            output << *retention.peakStep;
        else
            output << "\"phase end\"";
        output << ",\"endFreeCommittedGrowthBytes\":" << retention.endGrowthBytes << ",\"endCommittedGrowthBytes\":" << retention.endCommittedGrowthBytes
               << ",\"endLiveGrowthBytes\":" << retention.endLiveGrowthBytes << ",\"points\":" << retention.points
               << ",\"limitBytes\":" << kHeapRetentionGrowthLimitBytes << ",\"walks\":" << retention.walks
               << ",\"valid\":" << (retention.Valid() ? "true" : "false");
        if (! retention.invalidReason.empty())
        {
            output << ",\"invalidReason\":";
            WriteJsonString(output, retention.invalidReason);
        }
        output << ",\"baselineHeaps\":{";
        WriteHeapCountsJson(output, retention.baselineCounts);
        output << "},\"peakHeaps\":{";
        WriteHeapCountsJson(output, retention.peakCounts);
        output << "}}";
    }
    // Hiding is how an embedded view is minimized: the "hidden" sample, and the one before it is the shown state (W9.2's
    // samples of the application's hint and trim follow it).
    const auto hiddenSample = std::ranges::find(run.memory, std::string_view("hidden"), &MemorySample::at);
    if (hiddenSample != run.memory.end() && hiddenSample != run.memory.begin())
    {
        // The shown state is the last phase's sample, not W10.1's "shown-trimmed" one that follows it.
        const MemorySample& shown  = *(hiddenSample - ((hiddenSample - 1)->at == "shown-trimmed" ? 2 : 1));
        const MemorySample& hidden = *hiddenSample;
        output << ",\"hiddenResidencyDelta\":{\"privateBytes\":" << delta(hidden.privateBytes, shown.privateBytes)
               << ",\"workingSetBytes\":" << delta(hidden.workingSetBytes, shown.workingSetBytes);
        if (shown.retained && hidden.retained)
            output << ",\"surfaceBytes\":" << delta(hidden.retained->surfaceBytes, shown.retained->surfaceBytes)
                   << ",\"retainedTextLayouts\":" << delta(hidden.retained->retainedTextLayouts, shown.retained->retainedTextLayouts)
                   << ",\"retainedBitmapBytes\":" << delta(hidden.retained->retainedBitmapBytes, shown.retained->retainedBitmapBytes);
        if (shown.video && hidden.video)
            output << ",\"localVideoBytes\":" << delta(hidden.localVideoUsageBytes, shown.localVideoUsageBytes)
                   << ",\"nonLocalVideoBytes\":" << delta(hidden.nonLocalVideoUsageBytes, shown.nonLocalVideoUsageBytes);
        output << "},\"minimizedResidency\":\"hidden\"";
    }
    output << ",\"controlBytes\":{\"Control\":" << sizeof(DxUi::Control) << ",\"Label\":" << sizeof(DxUi::Label) << ",\"Button\":" << sizeof(DxUi::Button)
           << ",\"Toggle\":" << sizeof(DxUi::Toggle) << ",\"Checkbox\":" << sizeof(DxUi::Checkbox) << ",\"RadioButton\":" << sizeof(DxUi::RadioButton)
           << ",\"ThroughputGraphSample\":" << sizeof(DxUi::ThroughputGraphSample) << '}';
    if (run.controls)
        output << ",\"controls\":" << *run.controls;
    if (run.gridCells)
        output << ",\"gridCellRelease\":{\"cells\":" << run.gridCells->cells << ",\"layouts\":" << run.gridCells->layouts
               << ",\"glyphRunCells\":" << run.gridCells->glyphRunCells << ",\"releasedHeapBytes\":" << run.gridCells->releasedHeapBytes
               << ",\"rebuiltHeapBytes\":" << run.gridCells->rebuiltHeapBytes << ",\"visibleCells\":" << run.gridCells->visibleCells
               << ",\"rowBytes\":" << run.gridCells->rowBytes << ",\"keptLayouts\":" << run.gridCells->keptLayouts
               << ",\"refusedCells\":" << run.gridCells->refusedCells << ",\"bytesPerLayout\":" << run.gridCells->bytesPerLayout << '}';
    output << ",\"retainedCaches\":";
    WriteCachesJson(output, run);
    output << '}';
}

// Per phase: every counter as one value per step ("series") and its minimum, maximum and total ("summary").
inline void WritePhasesJson(std::ostream& output, const RunRecord& run)
{
    output << '[';
    for (size_t phase = 0u; phase < run.phases.size(); ++phase)
    {
        const auto& declared = run.definition->phases[phase];
        const auto& steps    = run.phases[phase].steps;
        output << (phase ? "," : "") << "{\"name\":";
        WriteJsonString(output, declared.name);
        output << ",\"kind\":\"" << (declared.kind == PhaseKind::Warmup ? "warmup" : "measured") << "\",\"description\":";
        WriteJsonString(output, declared.description);
        output << ",\"steps\":" << steps.size() << ",\"series\":{";
        std::vector<std::string> names;
        if (! steps.empty())
            ForEachCounter(steps.front(),
                           [&](std::string_view name, uint64_t)
            {
                const bool counted = name == "cppAllocations"        ? run.cppAllocationsCounted
                                     : name == "cppLargeAllocations" ? run.cppAllocationsCounted && run.definition->largeAllocationBytes != 0u
                                     : name == "model.cellDataAllocations" || name == "model.treeItemAllocations"
                                         ? run.cppAllocationsCounted && run.definition->countsModelAllocations
                                         : true;
                if (counted)
                    names.emplace_back(name);
            });
        bool first = true;
        for (const std::string& name : names)
        {
            output << (first ? "" : ",") << '"' << name << "\":[";
            for (size_t step = 0u; step < steps.size(); ++step)
                output << (step ? "," : "") << CounterValue(steps[step], name).value();
            output << ']';
            first = false;
        }
        output << "},\"summary\":{";
        first = true;
        for (const std::string& name : names)
        {
            const CounterSummary summary = Summarize(run.phases[phase], name);
            output << (first ? "" : ",") << '"' << name << "\":{\"min\":" << summary.minimum << ",\"max\":" << summary.maximum << ",\"total\":" << summary.total
                   << '}';
            first = false;
        }
        output << "}}";
    }
    output << ']';
}

inline void WriteDriverVersion(std::ostream& output, uint64_t driver)
{
    output << '"' << (driver >> 48u) << '.' << ((driver >> 32u) & 0xFFFFu) << '.' << ((driver >> 16u) & 0xFFFFu) << '.' << (driver & 0xFFFFu) << '"';
}

[[nodiscard]] constexpr const char* ConfigurationName() noexcept
{
#if defined(__SANITIZE_ADDRESS__)
    return "ASan Debug";
#elif defined(_DEBUG)
    return "Debug";
#else
    return "Release";
#endif
}

// The executable-written receipt of one run. Timing is never measured here: performance-timing.ps1 owns it.
inline void WriteReceiptJson(std::ostream& output, const RunRecord& run)
{
    const Definition& definition = *run.definition;
    const Variant& variant       = *run.variant;
    output << "{\"schema\":1,\"workloadOwner\":\"DxUi\",\"fixture\":\"dxui-performance-fixture-v1\",\"fixtureId\":";
    WriteJsonString(output, definition.id);
    output << ",\"title\":";
    WriteJsonString(output, definition.title);
    output << ",\"scenario\":";
    WriteJsonString(output, definition.scenario);
    output << ",\"budgets\":[";
    for (size_t index = 0u; index < definition.budgets.size(); ++index)
    {
        output << (index ? "," : "");
        WriteJsonString(output, definition.budgets[index]);
    }
    output << "],\"host\":\"" << HostName(run.host) << "\",\"variant\":{\"name\":";
    WriteJsonString(output, variant.name);
    output << ",\"width\":" << variant.width << ",\"height\":" << variant.height << ",\"dpi\":" << variant.dpi
           << ",\"hardwareOnly\":" << (variant.hardwareOnly ? "true" : "false")
           << "},\"reducedMotion\":" << (run.motion != DxUi::MotionMode::Full ? "true" : "false") << ",\"motionForm\":\"" << MotionModeName(run.motion) << "\""
           << ",\"renderer\":\"" << (run.hardware ? "Hardware" : "WARP") << "\",\"configuration\":\"" << ConfigurationName()
           << "\",\"iteratorDebugLevel\":" << _ITERATOR_DEBUG_LEVEL << ",\"compiler\":" << _MSC_FULL_VER << ",\"adapter\":{\"description\":";
    WriteJsonString(output, run.adapter.description);
    output << ",\"vendorId\":" << run.adapter.vendorId << ",\"deviceId\":" << run.adapter.deviceId
           << ",\"software\":" << (run.adapter.software ? "true" : "false") << ",\"driverVersion\":";
    WriteDriverVersion(output, run.adapter.driver);
    output << ",\"dedicatedVideoBytes\":" << run.adapter.videoBytes << "},\"cppAllocations\":"
           << (run.cppAllocationsCounted ? "\"counted per step\"" : "\"not counted: this executable does not replace the allocation functions\"");
    if (run.cppAllocationsCounted && definition.largeAllocationBytes != 0u)
        output << ",\"cppLargeAllocationMinimumBytes\":" << definition.largeAllocationBytes;
    output << ",\"drawCalls\":"
           << (run.drawCallsCounted ? "\"counted per step by the counting COM wrappers\""
                                    : "\"not counted: frame.drawCalls is 0 without the counting wrappers\"")
           << ",\"trackedResources\":" << run.trackedResources << ",\"trackerOverflow\":" << run.trackerOverflow << ",\"phases\":";
    WritePhasesJson(output, run);
    output << ",\"memory\":";
    WriteMemoryJson(output, run);
    output << ",\"budgetLines\":";
    WriteBudgetLinesJson(output, run);
    output << ",\"timing\":{\"status\":\"not measured\",\"reason\":\"timing comes only from performance-timing.ps1 on a hardware adapter in a quiet "
              "window (W0.2); counts and memory are recorded here\"}}\n";
}

// The catalog's metadata, for performance-fixtures.ps1: which fixtures exist, are built, run where, and what they hash.
template <size_t Count> void WriteCatalogJson(std::ostream& output, const std::array<const Definition*, Count>& catalog)
{
    output << "{\"schema\":1,\"fixtures\":[";
    for (size_t index = 0u; index < catalog.size(); ++index)
    {
        const Definition& definition = *catalog[index];
        output << (index ? "," : "") << "{\"id\":";
        WriteJsonString(output, definition.id);
        output << ",\"title\":";
        WriteJsonString(output, definition.title);
        output << ",\"scenario\":";
        WriteJsonString(output, definition.scenario);
        output << ",\"built\":" << (definition.Built() ? "true" : "false") << ",\"interactiveOnly\":" << (definition.interactiveOnly ? "true" : "false")
               << ",\"hosts\":[";
        bool first = true;
        for (const Host host : {Host::Embedded, Host::Window})
            if (Supports(definition.hosts, host))
            {
                output << (first ? "" : ",") << '"' << HostName(host) << '"';
                first = false;
            }
        output << "],\"budgets\":[";
        for (size_t budget = 0u; budget < definition.budgets.size(); ++budget)
        {
            output << (budget ? "," : "");
            WriteJsonString(output, definition.budgets[budget]);
        }
        output << "],\"variants\":[";
        for (size_t variant = 0u; variant < definition.variants.size(); ++variant)
        {
            const Variant& value = definition.variants[variant];
            output << (variant ? "," : "") << "{\"name\":";
            WriteJsonString(output, value.name);
            output << ",\"width\":" << value.width << ",\"height\":" << value.height << ",\"dpi\":" << value.dpi
                   << ",\"hardwareOnly\":" << (value.hardwareOnly ? "true" : "false") << '}';
        }
        output << "],\"phases\":[";
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        {
            const Phase& value = definition.phases[phase];
            output << (phase ? "," : "") << "{\"name\":";
            WriteJsonString(output, value.name);
            output << ",\"steps\":" << value.steps << ",\"kind\":\"" << (value.kind == PhaseKind::Warmup ? "warmup" : "measured") << "\",\"description\":";
            WriteJsonString(output, value.description);
            output << '}';
        }
        output << "],\"timedPhase\":";
        WriteJsonString(output, definition.timedPhase);
        output << ",\"sources\":[";
        for (size_t source = 0u; source < definition.sources.size(); ++source)
        {
            output << (source ? "," : "");
            WriteJsonString(output, definition.sources[source]);
        }
        output << "]}";
    }
    output << "]}\n";
}

// What every ordinary runner, gate, receipt command and the timing harness says of an interactive-only fixture it skips.
[[nodiscard]] inline std::string InteractiveNotRun(const Definition& definition)
{
    return std::string(definition.id) + ": interactive, not run";
}

// Parses "FX5" or "FX5@uhd-192dpi" into the fixture id and variant name (empty: the default variant).
struct FixtureSelection
{
    std::string id;
    std::string variant;
};
[[nodiscard]] inline FixtureSelection ParseSelection(std::wstring_view text)
{
    FixtureSelection selection;
    const size_t at = text.find(L'@');
    for (const wchar_t c : text.substr(0u, at))
        selection.id.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    if (at != std::wstring_view::npos)
        for (const wchar_t c : text.substr(at + 1u))
            selection.variant.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    return selection;
}
} // namespace PerformanceFixtures
#pragma warning(pop)
