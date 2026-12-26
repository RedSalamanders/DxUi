#pragma once
// FX9 Large-list scroll (plan W0.4): a Grid over a synthetic 100,000-row or 1,000,000-row model beside a Tree over a
// synthetic 10,000-row model, each scrolled continuously for 10 s of the frozen fixture clock at 120 Hz, one wheel notch
// per frame. Both models answer every row arithmetically and store no rows, so any memory that grows with the row count is
// the library's. Missed frames (G6) are a hardware timing verdict and stay "not measured" here; the receipt records the
// work of every scroll step and the memory of each row count. It runs on the embedded host only: the window runner
// presents every frame of its off-screen window (about 90 ms per frame on WARP in x64 Debug), so 2,440 frames twice
// outlast the Rendering suite's 300 s test deadline; native presented-frame evidence for G6 comes from the W0.8 trace.
// The last phase (W2.6) presses navigation keys on the focused Tree: its model overrides FindVisibleItemById, so the gate
// is that each key reads the model's row for the focused item and no other.
// The receipt-only variant async (W10.3) runs the same phases over models that are also row availabilities and delay every
// range they are asked for (DelayedRows below); its gate is TestFx9AsyncRowsGate (Embedded.Tests.PerformanceGridDataPaths.h).
#include "Embedded.Tests.PerformanceFixture.h"
#include "Embedded.Tests.PerformanceGridModels.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <vector>

namespace PerformanceFixtures::Fx9
{
inline constexpr size_t kGridRows      = 100'000u;
inline constexpr size_t kMillionRows   = 1'000'000u;
inline constexpr size_t kTreeRows      = 10'000u;
inline constexpr size_t kGridColumns   = 5u;
inline constexpr size_t kWarmSteps     = 4u;
inline constexpr size_t kScrollSteps   = 1'200u; // 10 s at 120 Hz
inline constexpr float kWheelNotchDown = -120.0f;

inline constexpr std::array kBudgets{std::string_view("G6"), std::string_view("G15"), std::string_view("G13")};
inline constexpr std::array kVariants{
    // The suites' variant: the 100,000-row Grid.
    Variant{"default", 1280u, 720u, 96.0f, false, false},
    // The same screen over 1,000,000 rows: its memory beside default's shows what grows with the row count.
    Variant{"rows-1m", 1280u, 720u, 96.0f, false, true},
    // W9.4 reads cell memory at 1080p and 4K; G6 is judged at 120 Hz on hardware (W0.8, W4.9, W5).
    Variant{"fhd", 1920u, 1080u, 96.0f, false, true},
    Variant{"uhd-192dpi", 3840u, 2160u, 192.0f, false, true},
    // W10.1: rows-1m over the lean Grid model, so a hover frame's allocations outside the models are the library's alone.
    Variant{"rows-1m-lean", 1280u, 720u, 96.0f, false, true},
    // W10.3: default's scene over models that have no row until kAsyncDelaySteps steps after the list asked for it.
    Variant{"async", 1280u, 720u, 96.0f, false, true},
};
inline constexpr size_t kHoverSteps = 20u;
inline constexpr size_t kHoverPhase = 1u;
inline constexpr size_t kGridPhase  = 2u;
inline constexpr size_t kTreePhase  = 3u;
// W2.6: keys on the focused Tree after the scroll phases. Step 0 focuses it and focuses its first visible row (a scripted
// SetFocusedItemId, no key); every other step is one key press and release, in the order below.
inline constexpr size_t kTreeKeysPhase = 4u;
inline constexpr std::array<UINT, 24> kTreeKeys{VK_DOWN, VK_DOWN, VK_DOWN,  VK_DOWN, VK_DOWN, VK_DOWN, VK_DOWN, VK_DOWN, VK_UP, VK_UP,   VK_UP,   VK_UP,
                                                VK_NEXT, VK_NEXT, VK_PRIOR, VK_DOWN, VK_DOWN, VK_UP,   VK_END,  VK_UP,   VK_UP, VK_HOME, VK_DOWN, VK_DOWN};
inline constexpr std::array kPhases{
    Phase{"warm", kWarmSteps, PhaseKind::Warmup, "reveal the middle row of the Grid; one wheel notch on the Grid and one on the Tree; two unchanged frames"},
    Phase{"hover", kHoverSteps, PhaseKind::Measured, "the pointer moves between two Grid rows 40 DIP apart: one hover change per frame"},
    Phase{"grid", kScrollSteps, PhaseKind::Measured, "the clock advances 8 or 9 ms (120 Hz) and one wheel notch down scrolls the Grid"},
    Phase{"tree", kScrollSteps, PhaseKind::Measured, "the clock advances 8 or 9 ms (120 Hz) and one wheel notch down scrolls the Tree"},
    Phase{"tree-keys",
          1u + kTreeKeys.size(),
          PhaseKind::Measured,
          "the Tree takes focus on its first visible row, then one key per frame: Down, Up, Page Down, Page Up, End and Home (W2.6)"},
};
inline constexpr std::array kSources{std::string_view("Tests/Embedded/Embedded.Tests.PerformanceFixtureFx9.h")};

// Rows are computed from their index; nothing per row is stored. A lean model (variant rows-1m-lean, W10.1) writes the
// same cells into the cell's own strings without building a temporary: it allocates only while those strings grow, so a
// frame's allocations outside it are the library's.
class SyntheticGridModel final : public DxUi::IGridModel
{
public:
    explicit SyntheticGridModel(size_t rows, bool lean = false) noexcept : _rows(rows), _lean(lean)
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _rows;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return kGridColumns;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        static constexpr std::array<const wchar_t*, kGridColumns> kTitles{L"Name", L"Size", L"Kind", L"Modified", L"Owner"};
        static constexpr std::array<float, kGridColumns> kWidths{260.0f, 110.0f, 120.0f, 130.0f, 130.0f};
        DxUi::GridColumnDesc desc;
        desc.id        = std::to_wstring(column);
        desc.title     = kTitles[column % kGridColumns];
        desc.widthDip  = kWidths[column % kGridColumns];
        desc.multiline = false;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        const GridModelAllocationScope tally; // W10.1: the receipt's model.cellDataAllocations
        ++g_gridModelCellCalls;
        static constexpr std::array<const wchar_t*, 7> kKinds{L"Document", L"Image", L"Archive", L"Spreadsheet", L"Video", L"Folder", L"Text"};
        static constexpr std::array<const wchar_t*, 5> kOwners{L"Ana", L"Bao", L"Chidi", L"Dana", L"Emil"};
        if (_lean)
        {
            std::array<wchar_t, 64> buffer{};
            constexpr ptrdiff_t kBufferSize = 64;
            const auto assign               = [&](const auto& written) { cell.text.assign(buffer.data(), written.out); };
            switch (column)
            {
                case 0u: assign(std::format_to_n(buffer.data(), kBufferSize, L"Record {:07} report.dat", row)); break;
                case 1u: assign(std::format_to_n(buffer.data(), kBufferSize, L"{} KB", (static_cast<uint64_t>(row) * 2'654'435'761u) % 1'000'000u)); break;
                case 2u: cell.text.assign(kKinds[row % kKinds.size()]); break;
                case 3u: assign(std::format_to_n(buffer.data(), kBufferSize, L"2026-{:02}-{:02}", 1u + row % 12u, 1u + (row / 12u) % 28u)); break;
                default: cell.text.assign(kOwners[(row / 3u) % kOwners.size()]); break;
            }
            return;
        }
        switch (column)
        {
            case 0u: cell.text = std::format(L"Record {:07} report.dat", row); break;
            case 1u: cell.text = std::format(L"{} KB", (static_cast<uint64_t>(row) * 2'654'435'761u) % 1'000'000u); break;
            case 2u: cell.text = kKinds[row % kKinds.size()]; break;
            case 3u: cell.text = std::format(L"2026-{:02}-{:02}", 1u + row % 12u, 1u + (row / 12u) % 28u); break;
            default: cell.text = kOwners[(row / 3u) % kOwners.size()]; break;
        }
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id < _rows ? std::optional<size_t>(static_cast<size_t>(id)) : std::nullopt;
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return row;
    }

private:
    size_t _rows = 0u;
    bool _lean   = false;
};

// A fully expanded tree in preorder: every 50 rows one folder, then seven groups of one group row and six items. FX9 never
// toggles it and keeps 10,000 rows. W5.5's gate (Embedded.Tests.TreeDataPaths.h) builds it with a row count, collapses and
// expands its folders through its delegate (a sorted set of collapsed folders, reserved up front, so a toggle allocates
// nothing here) and has it write its texts in place (no string allocation of the model's own per row read).
class SyntheticTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    static constexpr size_t kFolderRows = 50u;

    SyntheticTreeModel() noexcept = default;
    // The gate's form: `rows` (a multiple of 50), folders that toggle, texts written in place.
    explicit SyntheticTreeModel(size_t rows) : _rows(rows), _textInPlace(true)
    {
        _collapsed.reserve(rows / kFolderRows);
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _tree = tree;
    }

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return _rows - ((kFolderRows - 1u) * _collapsed.size());
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        const GridModelAllocationScope tally(g_treeModelAllocations); // W10.1: the receipt's model.treeItemAllocations
        ++g_treeModelItemCalls;
        const size_t index    = IdAt(visibleIndex);
        const size_t inFolder = index % kFolderRows;
        const size_t inGroup  = inFolder == 0u ? 0u : (inFolder - 1u) % 7u;
        item.id               = index;
        if (inFolder == 0u)
        {
            item.depth    = 0u;
            item.parentId = std::nullopt;
            SetText(item, L"Folder {}", index / kFolderRows);
        }
        else if (inGroup == 0u)
        {
            item.depth    = 1u;
            item.parentId = index - inFolder;
            SetText(item, L"Group {}", index);
        }
        else
        {
            item.depth    = 2u;
            item.parentId = index - inGroup;
            SetText(item, L"Item {} of group {}", inGroup, index - inGroup);
        }
        item.hasChildren = item.depth < 2u;
        item.expanded    = item.hasChildren && ! (inFolder == 0u && IsCollapsed(index / kFolderRows));
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t id) const noexcept override
    {
        if (id >= _rows)
            return std::nullopt;
        const size_t folder = static_cast<size_t>(id) / kFolderRows;
        if (id % kFolderRows != 0u && IsCollapsed(folder))
            return std::nullopt;
        const auto before = static_cast<size_t>(std::lower_bound(_collapsed.begin(), _collapsed.end(), folder) - _collapsed.begin());
        return static_cast<size_t>(id) - ((kFolderRows - 1u) * before);
    }
    // Folders toggle; a group stays open (its request is refused: nothing changes, nothing is published).
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        if (itemId >= _rows || itemId % kFolderRows != 0u)
            return;
        const size_t folder  = static_cast<size_t>(itemId) / kFolderRows;
        const auto at        = std::lower_bound(_collapsed.begin(), _collapsed.end(), folder);
        const bool collapsed = at != _collapsed.end() && *at == folder;
        if (expanded == ! collapsed)
            return;
        if (expanded)
            _collapsed.erase(at);
        else
            _collapsed.insert(at, folder);
        if (_tree)
            _tree->NotifyDataChanged();
    }

private:
    [[nodiscard]] bool IsCollapsed(size_t folder) const noexcept
    {
        return std::binary_search(_collapsed.begin(), _collapsed.end(), folder);
    }
    // The model row of visible row `visibleIndex`: each collapsed folder before it hides its 49 rows.
    [[nodiscard]] size_t IdAt(size_t visibleIndex) const noexcept
    {
        size_t hidden = 0u;
        for (const size_t folder : _collapsed)
        {
            if (visibleIndex <= (folder * kFolderRows) - hidden)
                break;
            hidden += kFolderRows - 1u;
        }
        return visibleIndex + hidden;
    }
    template <typename... Args> void SetText(DxUi::TreeItemData& item, std::wformat_string<Args...> format, Args&&... args) const
    {
        if (! _textInPlace)
        {
            item.text = std::format(format, std::forward<Args>(args)...);
            return;
        }
        item.text.clear();
        std::format_to(std::back_inserter(item.text), format, std::forward<Args>(args)...);
    }

    size_t _rows      = kTreeRows;
    bool _textInPlace = false;
    std::vector<size_t> _collapsed; // sorted folder numbers
    DxUi::Tree* _tree = nullptr;
};

// ---- W10.3: the async variant's models -------------------------------------------------------------------------------
// Every range a list asks for (RequestRows) is delivered kAsyncDelaySteps fixture steps later, at the start of a step, on
// the owner thread, through the list's NotifyRowStatesChanged with the generation the request carried: what an
// application's message loop does when its data source answers. Ranges a later want replaced are delivered too. A row is
// Pending until a range holding it is delivered, then Ready for the rest of the run. Nothing is answered inside RequestRows.
inline constexpr size_t kAsyncDelaySteps = 6u; // 50 ms of the fixture clock at 120 Hz

// What the gate reads (TestFx9AsyncRowsGate), one tally per list, reset when the scene is built.
struct AsyncRowTally
{
    uint64_t requests          = 0u; // RequestRows calls, empty wants included
    uint64_t emptyRequests     = 0u; // count 0: the list wants nothing
    uint64_t explainedRequests = 0u; // non-empty, after a Pending row outside the last want was answered (the scroll's)
    uint64_t reRequests        = 0u; // non-empty, without such a row since the last request
    // Re-requests of a step beyond the arrivals accepted in that step (the gate: none).
    uint64_t reRequestsOverArrivals = 0u;
    uint64_t arrivals               = 0u; // NotifyRowStatesChanged calls the list accepted
    uint64_t refusedArrivals        = 0u;
    uint64_t pendingRowsAnswered    = 0u; // rows GetRowRun answered Pending
    uint64_t pendingContentReads    = 0u; // Grid only: GetCellData or GetRowStyle of a row not delivered
    uint64_t offThreadCalls         = 0u; // calls on another thread than the one that built the scene
    // Rows GetRowRun answered Ready, per step of the run (in phase order, as RunEmbedded records them).
    std::vector<uint64_t> readyRowsByStep;
};
inline thread_local AsyncRowTally g_fx9AsyncGridRows;
inline thread_local AsyncRowTally g_fx9AsyncTreeRows;

// The availability of one list's rows: Grid rows by index, Tree rows by visible index (FX9 never collapses its tree).
template <typename List> class DelayedRows
{
public:
    explicit DelayedRows(AsyncRowTally& tally) : _tally(&tally), _owner(GetCurrentThreadId())
    {
        _ready.reserve(256u);
        _asked.reserve(256u);
    }
    DelayedRows(const DelayedRows&)            = delete;
    DelayedRows& operator=(const DelayedRows&) = delete;
    DelayedRows(DelayedRows&&)                 = delete;
    DelayedRows& operator=(DelayedRows&&)      = delete;
    ~DelayedRows()                             = default;

    void Bind(List* list) noexcept
    {
        _list = list;
    }
    // The start of a fixture step: each range asked kAsyncDelaySteps steps ago arrives, in the order asked.
    void BeginStep()
    {
        ++_step;
        _stepArrivals   = 0u;
        _stepReRequests = 0u;
        size_t kept     = 0u;
        for (size_t index = 0u; index < _asked.size(); ++index)
        {
            const Asked asked = _asked[index];
            if (asked.dueStep > _step)
                _asked[kept++] = asked;
            else
                Deliver(asked);
        }
        _asked.resize(kept);
    }
    [[nodiscard]] bool IsReady(size_t row) const noexcept
    {
        const auto after = std::upper_bound(_ready.begin(), _ready.end(), row, [](size_t value, const Interval& interval) { return value < interval.first; });
        return after != _ready.begin() && row < std::prev(after)->end;
    }
    [[nodiscard]] DxUi::ModelRowRun Run(size_t first, size_t maxCount) const noexcept
    {
        NoteThread();
        if (maxCount == 0u)
            return {DxUi::ModelRowState::Ready, 0u};
        const auto after = std::upper_bound(_ready.begin(), _ready.end(), first, [](size_t value, const Interval& interval) { return value < interval.first; });
        const bool ready = after != _ready.begin() && first < std::prev(after)->end;
        const size_t end = ready ? std::prev(after)->end : (after != _ready.end() ? after->first : SIZE_MAX);
        const size_t count = (std::min)(maxCount, end - first);
        if (ready)
        {
            if (_step != 0u && _step <= _tally->readyRowsByStep.size())
                _tally->readyRowsByStep[_step - 1u] += count;
            return {DxUi::ModelRowState::Ready, count};
        }
        _tally->pendingRowsAnswered += count;
        // The rule of a new want (UI_ControlsAndLayout.md, "Requests"): a pending row outside the last want, or no current want.
        if (_last.count == 0u || _last.generation != _list->GetRowRequestGeneration() || first < _last.first || first + count > _last.first + _last.count)
            _outsideSeen = true;
        return {DxUi::ModelRowState::Pending, count};
    }
    void Request(size_t first, size_t count, uint64_t generation) noexcept
    {
        NoteThread();
        ++_tally->requests;
        if (count == 0u)
            ++_tally->emptyRequests;
        else if (_outsideSeen)
            ++_tally->explainedRequests;
        else
        {
            ++_tally->reRequests;
            if (++_stepReRequests > _stepArrivals)
                ++_tally->reRequestsOverArrivals;
        }
        _outsideSeen = false;
        _last        = Asked{first, count, generation, 0u};
        if (count != 0u)
            _asked.push_back(Asked{first, count, generation, _step + kAsyncDelaySteps});
    }

private:
    struct Interval
    {
        size_t first = 0u;
        size_t end   = 0u;
    };
    struct Asked
    {
        size_t first        = 0u;
        size_t count        = 0u;
        uint64_t generation = 0u;
        size_t dueStep      = 0u;
    };
    void NoteThread() const noexcept
    {
        if (GetCurrentThreadId() != _owner)
            ++_tally->offThreadCalls;
    }
    void Deliver(const Asked& asked)
    {
        // The rows become Ready, merged into the sorted, disjoint intervals.
        size_t first    = asked.first;
        size_t end      = asked.first + asked.count;
        const auto from = std::lower_bound(_ready.begin(), _ready.end(), first, [](const Interval& interval, size_t value) { return interval.end < value; });
        auto to         = from;
        for (; to != _ready.end() && to->first <= end; ++to)
        {
            first = (std::min)(first, to->first);
            end   = (std::max)(end, to->end);
        }
        _ready.insert(_ready.erase(from, to), Interval{first, end});
        if (_list->NotifyRowStatesChanged(asked.first, asked.count, asked.generation))
        {
            ++_tally->arrivals;
            ++_stepArrivals;
        }
        else
            ++_tally->refusedArrivals;
    }

    AsyncRowTally* _tally = nullptr;
    DWORD _owner          = 0u;
    List* _list           = nullptr;
    std::vector<Interval> _ready; // sorted, disjoint
    std::vector<Asked> _asked;    // in the order asked
    Asked _last;
    mutable bool _outsideSeen = false;
    size_t _step              = 0u; // steps begun
    uint64_t _stepArrivals    = 0u;
    uint64_t _stepReRequests  = 0u;
};

class AsyncGridModel final : public DxUi::IGridModel, public DxUi::IGridRowAvailability
{
public:
    explicit AsyncGridModel(size_t rows) : _content(rows), _rows(g_fx9AsyncGridRows)
    {
    }
    void Bind(DxUi::Grid* grid) noexcept
    {
        _rows.Bind(grid);
    }
    void BeginStep()
    {
        _rows.BeginStep();
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _content.GetRowCount();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return _content.GetColumnCount();
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        return _content.GetColumn(column);
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        if (! _rows.IsReady(row))
            ++g_fx9AsyncGridRows.pendingContentReads;
        _content.GetCellData(row, column, cell);
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t row) const override
    {
        if (! _rows.IsReady(row))
            ++g_fx9AsyncGridRows.pendingContentReads;
        return DxUi::IGridModel::GetRowStyle(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return _content.FindRowByStableId(id);
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return _content.GetStableRowId(row);
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstRow, size_t maxCount) const noexcept override
    {
        return _rows.Run(firstRow, maxCount);
    }
    void RequestRows(size_t firstRow, size_t count, uint64_t generation) noexcept override
    {
        _rows.Request(firstRow, count, generation);
    }

private:
    SyntheticGridModel _content;
    DelayedRows<DxUi::Grid> _rows;
};

class AsyncTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeRowAvailability
{
public:
    AsyncTreeModel() : _rows(g_fx9AsyncTreeRows)
    {
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _rows.Bind(tree);
    }
    void BeginStep()
    {
        _rows.BeginStep();
    }
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return _content.GetVisibleItemCount();
    }
    // A pending row is read for its identity and structure; the Tree drops its text (the contract allows it to be set).
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        _content.GetVisibleItem(visibleIndex, item);
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t id) const noexcept override
    {
        return _content.FindVisibleItemById(id);
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstVisibleIndex, size_t maxCount) const noexcept override
    {
        return _rows.Run(firstVisibleIndex, maxCount);
    }
    void RequestRows(size_t firstVisibleIndex, size_t count, uint64_t generation) noexcept override
    {
        _rows.Request(firstVisibleIndex, count, generation);
    }

private:
    SyntheticTreeModel _content;
    DelayedRows<DxUi::Tree> _rows;
};

class Scene final : public Scenario
{
public:
    HRESULT Build(Context& context) override
    {
        const bool lean  = context.variant.name == "rows-1m-lean";
        const bool async = context.variant.name == "async";
        _grid.emplace(context.variant.name == "rows-1m" || lean ? kMillionRows : kGridRows, lean);
        const float width  = static_cast<float>(context.variant.width) * 96.0f / context.variant.dpi;
        const float height = static_cast<float>(context.variant.height) * 96.0f / context.variant.dpi;
        const float split  = std::floor(width * 0.66f);
        auto root          = std::make_unique<DxUi::Panel>();
        _gridControl       = root->AddChild<DxUi::Grid>();
        _gridControl->SetBounds(D2D1::RectF(8.0f, 8.0f, split - 4.0f, height - 8.0f));
        _treeControl = root->AddChild<DxUi::Tree>();
        _treeControl->SetBounds(D2D1::RectF(split + 4.0f, 8.0f, width - 8.0f, height - 8.0f));
        if (async)
        {
            size_t steps = 0u;
            for (const Phase& phase : kPhases)
                steps += phase.steps;
            for (AsyncRowTally* tally : {&g_fx9AsyncGridRows, &g_fx9AsyncTreeRows})
            {
                *tally = AsyncRowTally{};
                tally->readyRowsByStep.assign(steps, 0u);
            }
            _asyncGrid.emplace(kGridRows);
            _asyncGrid->Bind(_gridControl);
            _gridControl->SetModel(&*_asyncGrid);
            _asyncTree.emplace();
            _asyncTree->Bind(_treeControl);
            _treeControl->SetModel(&*_asyncTree);
        }
        else
        {
            _gridControl->SetModel(&*_grid);
            _treeControl->SetModel(&_tree);
        }
        context.controls.SetRoot(std::move(root));
        return S_OK;
    }
    void Step(Context& context, size_t phase, size_t step) override
    {
        if (_asyncGrid)
        {
            _asyncGrid->BeginStep();
            _asyncTree->BeginStep();
        }
        if (phase == 0u)
        {
            switch (step)
            {
                case 0u: _gridControl->EnsureRowVisible(_grid->GetRowCount() / 2u); break;
                case 1u: Wheel(context, *_gridControl); break;
                case 2u: Wheel(context, *_treeControl); break;
                default: break;
            }
            return;
        }
        if (phase == kHoverPhase)
        {
            const D2D1_RECT_F bounds = _gridControl->GetBounds();
            const float scale        = context.variant.dpi / 96.0f;
            const float y            = (bounds.top + bounds.bottom) * 0.5f + (step % 2u == 0u ? 0.0f : 40.0f);
            static_cast<void>(context.port.Pointer({DxUi::PointerAction::Move, (bounds.left + 120.0f) * scale, y * scale}));
            return;
        }
        if (phase == kTreeKeysPhase)
        {
            if (step == 0u)
            {
                context.controls.SetFocusControl(_treeControl, false);
                _treeControl->SetFocusedItemId(static_cast<uint64_t>(_treeControl->GetFirstVisibleItemIndex()));
                return;
            }
            const UINT key = kTreeKeys[(step - 1u) % kTreeKeys.size()];
            static_cast<void>(context.port.Key(key, true));
            static_cast<void>(context.port.Key(key, false));
            return;
        }
        // 8, 8, 9 ms: three frames per 25 ms, so 1,200 steps are exactly 10 s of the fixture clock.
        context.port.AdvanceTime(step % 3u == 2u ? 9u : 8u);
        if (phase == kGridPhase)
            Wheel(context, *_gridControl);
        else if (phase == kTreePhase)
            Wheel(context, *_treeControl);
    }

private:
    // One notch down at the control's centre, in device pixels; a window host receives WM_MOUSEWHEEL there.
    static void Wheel(Context& context, const DxUi::Control& control)
    {
        const D2D1_RECT_F bounds = control.GetBounds();
        const float scale        = context.variant.dpi / 96.0f;
        DxUi::PointerEvent event{DxUi::PointerAction::Wheel, (bounds.left + bounds.right) * 0.5f * scale, (bounds.top + bounds.bottom) * 0.5f * scale};
        event.wheelDelta = kWheelNotchDown;
        static_cast<void>(context.port.Pointer(event));
    }

    std::optional<SyntheticGridModel> _grid;
    SyntheticTreeModel _tree;
    std::optional<AsyncGridModel> _asyncGrid; // variant async (W10.3)
    std::optional<AsyncTreeModel> _asyncTree;
    DxUi::Grid* _gridControl = nullptr;
    DxUi::Tree* _treeControl = nullptr;
};

inline constexpr Definition kDefinition{
    .id         = "FX9",
    .title      = "Large-list scroll",
    .scenario   = "A Grid (five single-line text columns) over a synthetic 100,000-row model (variant rows-1m: 1,000,000 rows; rows-1m-lean: the same "
                  "over a model that writes its cells without allocating once their strings have grown), revealed at its middle row "
                  "(variants default and rows-1m at 1280x720, fhd at 1920x1080, uhd-192dpi at 3840x2160 and 192 DPI), "
                  "beside a Tree over a synthetic, fully expanded 10,000-row model; absolute layout, reduced motion. A hover phase moves the pointer between two "
                  "Grid rows (20 frames); then each list is scrolled for 10 s of the "
                  "frozen fixture clock at 120 Hz, one wheel notch down per frame (1,200 frames each); a last phase focuses the Tree and presses 24 "
                  "navigation keys, one per frame. The models compute every row from its index and store "
                  "none. Variant async (W10.3) runs default's scene over the same rows behind row availabilities: each range the Grid or the Tree asks "
                  "for (RequestRows) arrives 6 steps later, at the start of a step, through NotifyRowStatesChanged with its generation, and a row is "
                  "Pending until then. G6 (missed frames) is a hardware timing verdict: not measured here; the receipt records the work of every scroll "
                  "step and memory per row count.",
    .budgets    = kBudgets,
    .hosts      = kEmbedded,
    .variants   = kVariants,
    .phases     = kPhases,
    .timedPhase = "grid",
    .sources    = kSources,
    .create     = []() -> std::unique_ptr<Scenario> { return std::make_unique<Scene>(); },
    // W10.1: the Grid model's own allocations are reported beside cppAllocations, so the library's share is the rest.
    .countsModelAllocations = true,
};
} // namespace PerformanceFixtures::Fx9
