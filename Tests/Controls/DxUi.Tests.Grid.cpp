#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.GridDataPaths.h"
#include "Controls.Tests.GridMultilineFixtures.h"
#include "Controls.Tests.RegionFrameProbe.h"
#include "Support.Tests.FatalChildren.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <crtdbg.h>

#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_set>

namespace
{
// Keep fatal callback symbols distinct under Release ICF and LTCG.
static std::atomic<unsigned> controlFatalOriginMarker{};
[[noreturn]] __declspec(noinline) void GridCellThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(211u, std::memory_order_relaxed);
    throw error;
}
[[noreturn]] __declspec(noinline) void GridGroupThrowOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(212u, std::memory_order_relaxed);
    throw error;
}

template <typename Metrics, typename = void> struct HasVisibleCellDataReadCount : std::false_type
{
};

template <typename Metrics>
struct HasVisibleCellDataReadCount<Metrics, std::void_t<decltype(std::declval<Metrics>().visibleCellDataReadCount)>> : std::true_type
{
};

template <typename Metrics> [[nodiscard]] std::optional<uint64_t> TryGetVisibleCellDataReadCount(const Metrics& metrics)
{
    if constexpr (HasVisibleCellDataReadCount<Metrics>::value)
    {
        return metrics.visibleCellDataReadCount;
    }
    else
    {
        return std::nullopt;
    }
}

class MutableTextGridModel final : public DxUi::IGridModel
{
public:
    struct Column
    {
        std::wstring id;
        std::wstring title;
        float widthDip = 180.0f;
    };

    struct Row
    {
        uint64_t id;
        std::vector<std::wstring> cells;
    };

    MutableTextGridModel(std::vector<Row> rows, std::vector<Column> columns = {{L"value", L"Value", 180.0f}})
        : _rows(std::move(rows)),
          _columns(std::move(columns))
    {
    }

    void SetRows(std::vector<Row> rows)
    {
        _rows = std::move(rows);
    }

    void SetColumns(std::vector<Column> columns)
    {
        _columns = std::move(columns);
    }

    mutable std::function<void()> onGetRowCount;
    mutable std::function<void()> onGetGroupCount;
    mutable std::function<void()> onGetStableRowId;
    mutable std::function<void()> onGetCellData;
    mutable size_t cellDataCalls   = 0u;
    bool checkboxCells             = false;
    bool throwCellData             = false;
    mutable size_t groupCountCalls = 0u;
    mutable std::vector<uintptr_t> cellAddresses; // W10.1 review H1: where each cell handed to GetCellData lay

    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        InvokeOnce(onGetRowCount);
        return _rows.size();
    }

    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return _columns.size();
    }

    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        ++groupCountCalls;
        InvokeOnce(onGetGroupCount);
        return 0u;
    }

    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        const Column& source = _columns.at(columnIndex);
        return DxUi::GridColumnDesc{.id = source.id, .title = source.title, .widthDip = source.widthDip};
    }

    __declspec(noinline) void GetCellData(size_t rowIndex, size_t columnIndex, DxUi::GridCellData& outCell) const override
    {
        ++cellDataCalls;
        cellAddresses.push_back(reinterpret_cast<uintptr_t>(&outCell));
        InvokeOnce(onGetCellData);
        if (throwCellData)
        {
            const std::runtime_error error("synthetic Grid getter failure");
            GridCellThrowOrigin(error);
        }
        outCell.kind = checkboxCells ? DxUi::GridCellKind::Checkbox : DxUi::GridCellKind::Text;
        outCell.text = _rows.at(rowIndex).cells.at(columnIndex);
    }

    [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
    {
        InvokeOnce(onGetStableRowId);
        return _rows[rowIndex].id;
    }

    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        for (size_t index = 0u; index < _rows.size(); ++index)
        {
            if (_rows[index].id == rowId)
            {
                return index;
            }
        }
        return std::nullopt;
    }

private:
    static void InvokeOnce(std::function<void()>& callback) noexcept
    {
        std::function<void()> invoke = std::move(callback);
        callback                     = {};
        if (invoke)
        {
            invoke();
        }
    }

    std::vector<Row> _rows;
    std::vector<Column> _columns;
};

void TestGridKeyboardCheckboxQueryStopsAfterGetterRetiresTheGrid()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"toggle"}}});
    model.checkboxCells = true;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    size_t cellQueries  = 0u;
    model.onGetCellData = [&]
    {
        ++cellQueries;
        host.SetRoot(nullptr);
    };
    Require(grid->OnKeyDown(host, VK_SPACE, 0u), "Space is consumed when the checkbox lookup retires its Grid");
    Require(host.GetRoot() == nullptr, "the checkbox cell getter retired the root");
    Require(cellQueries == 1u, "the keyboard path stops after its first retiring cell getter");
}

// W10.1 review H1 (the address sanitizer's scenario): the hovered cell's getter retires the root, and with it the Grid, and
// then writes the cell it was handed (MutableTextGridModel::GetCellData). That cell must not be storage of the freed Grid.
void TestGridPointerMoveCellGetterRetiresTheGrid()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"first"}}, {20u, {L"second"}}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(0u, 0u);
    Require(cell.has_value(), "the first cell is visible");
    size_t cellQueries  = 0u;
    model.onGetCellData = [&]
    {
        ++cellQueries;
        host.SetRoot(nullptr);
    };
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f), 0u));
    Require(host.GetRoot() == nullptr, "the hovered cell's getter retired the root");
    Require(cellQueries == 1u, "the pointer move stops after its retiring cell getter");
}

void GridKeyboardGetterFixture(bool fatalChild)
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"toggle"}}});
    model.checkboxCells = true;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    if (fatalChild)
    {
        model.throwCellData = true;
        (void)grid->OnKeyDown(host, VK_SPACE, 0u);
        return;
    }
    Require(DxUiFailureTests::ExpectFatalChild(L"grid-keyboard-getter-throw"), "keyboard model callback exception terminates its owned child");
    const auto previousRoot = host.GetRoot();
    const auto callsBefore  = model.cellDataCalls;
    Require(grid->OnKeyDown(host, VK_SPACE, 0u), "healthy checkbox lookup handles Space");
    // Resolve the checkbox column, then revalidate its cell before toggling.
    Require(model.cellDataCalls - callsBefore == 2u && host.GetRoot() == previousRoot,
            "healthy checkbox lookup revalidates the cell and keeps the same Grid installed");
}
void TestGridKeyboardCheckboxQueryContainsModelGetterExceptions()
{
    GridKeyboardGetterFixture(false);
}

void GridGroupGetterFixture(bool fatalChild)
{
    using namespace DxUi;

    class ThrowingGroupModel final : public IGridModel
    {
    public:
        bool fail{};
        [[nodiscard]] size_t GetRowCount() const noexcept override
        {
            return 1u;
        }

        [[nodiscard]] size_t GetColumnCount() const noexcept override
        {
            return 1u;
        }

        [[nodiscard]] GridColumnDesc GetColumn(size_t) const override
        {
            return GridColumnDesc{.id = L"value", .title = L"Value", .widthDip = 120.0f};
        }

        void GetCellData(size_t, size_t, GridCellData& outCell) const override
        {
            outCell.kind = GridCellKind::Text;
            outCell.text = L"value";
        }

        [[nodiscard]] size_t GetGroupCount() const noexcept override
        {
            return 1u;
        }

        [[nodiscard]] __declspec(noinline) GridGroupDesc GetGroup(size_t) const override
        {
            if (fail)
            {
                const std::runtime_error error("synthetic group getter failure");
                GridGroupThrowOrigin(error);
            }
            return {.stableId = 1u, .title = L"group", .rowCount = 1u};
        }

        [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
        {
            return rowId == 1u ? std::optional<size_t>{0u} : std::nullopt;
        }

        [[nodiscard]] uint64_t GetStableRowId(size_t) const noexcept override
        {
            return 1u;
        }
    } model;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    MutableTextGridModel oldModel({{99u, {L"old"}}});
    grid.SetModel(&oldModel);
    const std::array<uint64_t, 1u> oldSelection{99u};
    grid.SetSelectedRowIds(oldSelection);
    Require(grid.GetSelectionModel().GetCount() == 1u, "old model has a selection before replacement failure");
    model.fail = fatalChild;
    if (! fatalChild)
        Require(DxUiFailureTests::ExpectFatalChild(L"grid-group-getter-throw"), "group model callback exception terminates its owned child");
    grid.SetModel(&model);
    if (fatalChild)
    {
        (void)grid.GetVisibleColumnCount();
        return;
    }

    Require(grid.GetModel() == &model && grid.GetSelectionModel().GetCount() == 1u && grid.GetSelectionModel().IsSelected(1u) &&
                ! grid.GetSelectionModel().IsSelected(99u),
            "new-model reconciliation installs the borrowed model and selects its nearest visible replacement row");
    Require(grid.GetVisibleColumnCount() == 1u, "Grid geometry exposes its healthy visible column");
}
void TestGridNoexceptGeometryContainsThrowingGroupGetter()
{
    GridGroupGetterFixture(false);
}
// W10.1 review L6: the pointer leaving a hovered row repaints that row (Grid::InvalidateHoverRows), which resolves the groups and
// may ask the model for them. A group getter that throws there goes through the failure policy as every other model call of
// the pointer events does (its owned child ends as a fatal failure at the getter), never out of OnMouseLeave. Re-review finding 7:
// this test guards that end, not the guard itself: the Failure::Scope that InvalidateHoverRows opens makes the same fatal end
// (the same record, origin symbol and exit code) with the model call made directly, so no check can tell the two apart.
void GridHoverGroupGetterFixture(bool fatalChild)
{
    using namespace DxUi;

    class GrowingGroupModel final : public IGridModel
    {
    public:
        bool fail{};
        size_t groupCount = 1u;
        [[nodiscard]] size_t GetRowCount() const noexcept override
        {
            return 4u;
        }
        [[nodiscard]] size_t GetColumnCount() const noexcept override
        {
            return 1u;
        }
        [[nodiscard]] GridColumnDesc GetColumn(size_t) const override
        {
            return GridColumnDesc{.id = L"value", .title = L"Value", .widthDip = 120.0f};
        }
        void GetCellData(size_t, size_t, GridCellData& outCell) const override
        {
            outCell.kind = GridCellKind::Text;
            outCell.text = L"value";
        }
        [[nodiscard]] size_t GetGroupCount() const noexcept override
        {
            return groupCount;
        }
        [[nodiscard]] __declspec(noinline) GridGroupDesc GetGroup(size_t groupIndex) const override
        {
            if (fail)
            {
                const std::runtime_error error("synthetic hover group getter failure");
                GridGroupThrowOrigin(error);
            }
            const size_t rows = 4u / groupCount;
            return {.stableId = 100u + groupIndex, .title = L"group", .startRowIndex = groupIndex * rows, .rowCount = rows};
        }
        [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
        {
            return rowId < 4u ? std::optional<size_t>{static_cast<size_t>(rowId)} : std::nullopt;
        }
        [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
        {
            return rowIndex;
        }
    } model;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 200.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(1u, 0u);
    Require(cell.has_value(), "the second row is visible");
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f), 0u));
    Require(grid->DebugGetHoveredRow() == std::optional<size_t>{1u}, "the pointer hovers the second row");
    // The model now reports another group count, which its cached groups no longer match: the leave asks it for its groups.
    model.groupCount = 2u;
    model.fail       = fatalChild;
    if (fatalChild)
    {
        static_cast<void>(grid->OnMouseLeave(host));
        return;
    }
    Require(DxUiFailureTests::ExpectFatalChild(L"grid-hover-group-getter-throw"),
            "a throwing group getter on the hover path ends its owned child as a fatal failure");
    model.groupCount = 1u;
    Require(grid->OnMouseLeave(host), "the leave is handled with a healthy group getter");
    Require(! grid->DebugGetHoveredRow().has_value(), "the leave clears the hovered row");
}
void TestGridHoverLeaveContainsAThrowingGroupGetter()
{
    GridHoverGroupGetterFixture(false);
}

// W10.1 review L8: a pointer move whose hovered cell does not resolve (here the model drops a column while it is asked for the
// cell, without NotifyDataChanged) still leaves the hover state and the picture in agreement: the move either keeps the row
// hovered before, or repaints for the row it now hovers.
void TestGridHoverOfAnUnresolvedCellRepaints()
{
    using namespace DxUi;

    class ShrinkingModel final : public IGridModel
    {
    public:
        mutable size_t columns = 2u;
        bool shrinkOnCellQuery{};
        [[nodiscard]] size_t GetRowCount() const noexcept override
        {
            return 6u;
        }
        [[nodiscard]] size_t GetColumnCount() const noexcept override
        {
            return columns;
        }
        [[nodiscard]] GridColumnDesc GetColumn(size_t column) const override
        {
            return GridColumnDesc{.id = std::to_wstring(column), .title = L"Value", .widthDip = 100.0f};
        }
        void GetCellData(size_t, size_t, GridCellData& outCell) const override
        {
            if (shrinkOnCellQuery)
                columns = 1u;
            outCell.text = L"value";
        }
        [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
        {
            return rowId < 6u ? std::optional<size_t>{static_cast<size_t>(rowId)} : std::nullopt;
        }
    } model;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 200.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    const auto centre                       = [](const D2D1_RECT_F& r) { return D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f); };
    const std::optional<D2D1_RECT_F> first  = grid->GetVisibleCellRect(1u, 0u);
    const std::optional<D2D1_RECT_F> second = grid->GetVisibleCellRect(2u, 1u);
    Require(first.has_value() && second.has_value(), "the cells are visible");
    static_cast<void>(grid->OnMouseMove(host, centre(*first), 0u));
    Require(grid->DebugGetHoveredRow() == std::optional<size_t>{1u}, "the pointer hovers the second row");
    model.shrinkOnCellQuery = true;
    const uint64_t before   = host.DebugGetInvalidateCount();
    static_cast<void>(grid->OnMouseMove(host, centre(*second), 0u));
    const std::optional<size_t> hovered = grid->DebugGetHoveredRow();
    const uint64_t invalidations        = host.DebugGetInvalidateCount() - before;
    Require(hovered == std::optional<size_t>{1u} || invalidations > 0u,
            std::format("W10.1 review L8: the move hovers row {} and invalidates {} time(s): the picture keeps the old hover",
                        hovered ? std::to_string(*hovered) : std::string("none"),
                        invalidations)
                .c_str());
}
template <int Kind> void GridGetterFailureChild()
{
    if constexpr (Kind == 1)
        GridGroupGetterFixture(true);
    else if constexpr (Kind == 2)
        GridHoverGroupGetterFixture(true);
    else
        GridKeyboardGetterFixture(true);
}
[[maybe_unused]] const bool gridGetterFailureChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"grid-keyboard-getter-throw", "GridCellThrowOrigin", GridGetterFailureChild<0>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"grid-group-getter-throw", "GridGroupThrowOrigin", GridGetterFailureChild<1>}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"grid-hover-group-getter-throw", "GridGroupThrowOrigin", GridGetterFailureChild<2>});

void TestGridSetModelStopsAfterAGroupGetterReplacesItsRoot()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"first"}}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    bool replacedRoot     = false;
    model.onGetGroupCount = [&]
    {
        replacedRoot = true;
        host.SetRoot(nullptr);
    };
    grid->SetModel(&model);

    Require(replacedRoot, "SetModel queried the armed group getter");
    Require(host.GetRoot() == nullptr, "the getter retired the Grid root during SetModel");
}

void TestGridSetModelDetectsSamePointerReentrantReplacement()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"first"}}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    const size_t beforeQueries = model.groupCountCalls;
    size_t nestedQueries       = 0u;
    model.onGetGroupCount      = [&]
    {
        const size_t nestedBefore = model.groupCountCalls;
        grid->SetModel(&model);
        nestedQueries = model.groupCountCalls - nestedBefore;
    };
    grid->SetModel(&model);

    Require(grid->GetModel() == &model, "the nested same-pointer SetModel leaves its model installed");
    Require(nestedQueries > 0u && model.groupCountCalls - beforeQueries == nestedQueries + 1u,
            "the stale outer SetModel stops immediately after the group getter completes its nested same-pointer replacement");
}

void TestGridNotifyDataChangedStopsAfterAGroupGetterReplacesItsRoot()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"first"}}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    bool replacedRoot     = false;
    model.onGetGroupCount = [&]
    {
        replacedRoot = true;
        host.SetRoot(nullptr);
    };
    grid->NotifyDataChanged();

    Require(replacedRoot, "NotifyDataChanged queried the armed group getter");
    Require(host.GetRoot() == nullptr, "the getter retired the Grid root during NotifyDataChanged");
}

void TestGridNotifyDataChangedStopsAfterAGroupGetterReplacesItsModel()
{
    using namespace DxUi;

    MutableTextGridModel originalModel({{10u, {L"original"}}});
    MutableTextGridModel replacementModel({{30u, {L"replacement"}}});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&originalModel);
    host.SetRoot(std::move(root));

    size_t replacementQueriesAtReturn = 0u;
    originalModel.onGetGroupCount     = [&]
    {
        grid->SetModel(&replacementModel);
        replacementQueriesAtReturn = replacementModel.groupCountCalls;
    };
    grid->NotifyDataChanged();

    Require(grid->GetModel() == &replacementModel, "the one-shot group getter installed the replacement model");
    Require(replacementQueriesAtReturn > 0u && replacementModel.groupCountCalls == replacementQueriesAtReturn,
            "the interrupted NotifyDataChanged performs no extra queries after its getter completes the replacement SetModel");
}

void TestGridPaintStopsAfterCellGetterReplacesItsRoot()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"cell"}}});
    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();

    bool replacedRoot   = false;
    model.onGetCellData = [&]
    {
        replacedRoot = true;
        window.Host().SetRoot(nullptr);
    };
    WindowHostBitmapCapture capture;
    Require(! window.Host().DebugCaptureBitmap(capture), "the nonactivating capture discards a frame whose cell getter retires Grid");

    Require(replacedRoot, "paint read the armed cell getter");
    Require(window.Host().GetRoot() == nullptr, "the cell getter retired the Grid root during Paint");
    Require(window.Host().DebugCaptureBitmap(capture), "a later capture successfully paints the current empty root");
}

// W10.1 review H1: the cell the Grid hands GetCellData on the paint path and on the pointer-move path lies outside the Grid
// object (its caller's stack), so a model that retires the Grid inside the call may still write the cell it was handed.
void TestGridCellHandedToTheModelLivesOutsideTheGrid()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"first"}}, {20u, {L"second"}}});
    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetModel(&model);
    window.Host().SetRoot(std::move(root));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();

    const uintptr_t gridBegin = reinterpret_cast<uintptr_t>(grid);
    const auto insideGrid     = [gridBegin](uintptr_t address) { return address >= gridBegin && address < gridBegin + sizeof(Grid); };
    model.cellAddresses.clear();
    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "the Grid paints");
    Require(! model.cellAddresses.empty(), "the paint asks the model for its cells");
    Require(std::ranges::none_of(model.cellAddresses, insideGrid), "the cell a paint hands the model lies outside the Grid");

    model.cellAddresses.clear();
    const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(1u, 0u);
    Require(cell.has_value(), "the second row's cell is visible");
    static_cast<void>(grid->OnMouseMove(window.Host(), D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f), 0u));
    Require(! model.cellAddresses.empty(), "the pointer move asks the model for the hovered cell");
    Require(std::ranges::none_of(model.cellAddresses, insideGrid), "the cell a pointer move hands the model lies outside the Grid");
}

void TestGridSelectionNotificationStopsAfterDelegateReplacesModel()
{
    using namespace DxUi;

    MutableTextGridModel firstModel({{10u, {L"first"}}, {20u, {L"second"}}});
    MutableTextGridModel replacementModel({{30u, {L"replacement"}}, {40u, {L"next"}}});
    struct SwappingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridFocusedRowChanged;
        using IGridDelegate::OnGridSelectionChanged;
        MutableTextGridModel* replacement = nullptr;
        size_t focusNotifications         = 0u;
        std::optional<uint64_t> lastFocusedRow;

        void OnGridSelectionChanged(Grid& sender) override
        {
            if (replacement)
            {
                MutableTextGridModel* const model = std::exchange(replacement, nullptr);
                sender.SetModel(model);
            }
        }

        void OnGridFocusedRowChanged(Grid&, std::optional<uint64_t> rowId) override
        {
            ++focusNotifications;
            lastFocusedRow = rowId;
        }
    } delegate;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    grid->SetSelectionMode(GridSelectionMode::Extended);
    grid->SetModel(&firstModel);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    delegate.replacement = &replacementModel;

    const bool requestCompleted = grid->RequestSelectRow(0u, 0u);

    Require(! requestCompleted, "selection dispatch reports that its original model context ended");
    Require(grid->GetModel() == &replacementModel, "the selection callback installed the replacement model");
    Require(grid->GetSelectionModel().GetCount() == 1u && grid->GetSelectionModel().IsSelected(30u),
            "the replacement model's own reconciliation remains intact");
    Require(delegate.focusNotifications == 1u && delegate.lastFocusedRow == std::optional<uint64_t>(30u),
            "the outer selection pass stops after the nested replacement notification and does not publish stale focus");
}

void TestSortCycle()
{
    using DxUi::NextSortDirection;
    using DxUi::SortDirection;

    Require(NextSortDirection(SortDirection::None) == SortDirection::Ascending, "sort cycle none->ascending");
    Require(NextSortDirection(SortDirection::Ascending) == SortDirection::Descending, "sort cycle ascending->descending");
    Require(NextSortDirection(SortDirection::Descending) == SortDirection::None, "sort cycle descending->none");
}

void TestVisibleSpan()
{
    using DxUi::ComputeVisibleSpan;

    const auto span = ComputeVisibleSpan(1'000'000u, 24.0f, 240.0f, 120.0f);
    Require(span.beginIndex == 10u, "visible span begin index");
    Require(span.endIndex == 16u, "visible span end index");
    Require(span.offsetDip == 0.0f, "visible span offset");
}

void TestSelectionModel()
{
    using DxUi::GridSelectionModel;

    GridSelectionModel selection;
    selection.SetSingle(10u);
    Require(selection.GetCount() == 1u, "selection single count");
    Require(selection.IsSelected(10u), "selection single id");

    selection.Toggle(20u);
    Require(selection.GetCount() == 2u, "selection toggle add");
    selection.Toggle(10u);
    Require(! selection.IsSelected(10u), "selection toggle remove");

    const std::vector<uint64_t> ordered{5u, 6u, 7u, 8u, 9u, 10u};
    selection.SetRange(ordered, 6u, 9u);
    Require(selection.GetCount() == 4u, "selection range count");
    Require(selection.IsSelected(6u) && selection.IsSelected(9u), "selection range endpoints");

    selection.PreserveOrdered(std::vector<uint64_t>{9u, 7u, 6u, 12u});
    const auto preserved = selection.GetOrderedSelection();
    Require(preserved.size() == 3u, "selection preserve size");
    Require(preserved[0] == 9u && preserved[1] == 7u && preserved[2] == 6u, "selection preserve order");
    std::vector<uint64_t> manyVisible;
    std::vector<uint64_t> manyRequested;
    for (uint64_t id = 20000u; id > 0u; --id)
    {
        manyVisible.push_back(id);
        if ((id % 2u) == 0u)
            manyRequested.push_back(id);
    }
    manyRequested.push_back(20000u);
    manyRequested.push_back(999999u);
    selection.AssignInOrder(manyVisible, manyRequested, 20000u);
    Require(selection.GetCount() == 10000u && selection.GetAnchor() == 20000u && selection.IsSelected(20000u) && selection.IsSelected(2u) &&
                ! selection.IsSelected(19999u) && ! selection.IsSelected(999999u),
            "bulk assignment filters duplicates and missing ids and retains its anchor");
    Require(selection.GetOrderedSelection().front() == 20000u && selection.GetOrderedSelection().back() == 2u,
            "bulk assignment retains visible order independently of membership order");
    const std::array<uint64_t, 5u> repeatedVisible{4u, 2u, 4u, 3u, 2u};
    const std::array<uint64_t, 4u> repeatedRequested{2u, 4u, 2u, 99u};
    selection.AssignInOrder(repeatedVisible, repeatedRequested, 2u);
    Require(selection.GetOrderedSelection().size() == 2u && selection.GetOrderedSelection()[0] == 4u && selection.GetOrderedSelection()[1] == 2u,
            "bulk assignment keeps each selected ID once in its first visible position");
}

// The exception contract of the selection model is unchanged by its ascending copy: the mutators that set one id or flip one stay
// noexcept, the two that take a list may throw, and the questions (IsSelected above all, which a paint asks) never throw.
static_assert(noexcept(std::declval<DxUi::GridSelectionModel&>().Clear()));
static_assert(noexcept(std::declval<DxUi::GridSelectionModel&>().SetSingle(0u)));
static_assert(noexcept(std::declval<DxUi::GridSelectionModel&>().Toggle(0u)));
static_assert(! noexcept(std::declval<DxUi::GridSelectionModel&>().SetRange(std::declval<const std::vector<uint64_t>&>(), 0u, 0u)));
static_assert(! noexcept(std::declval<DxUi::GridSelectionModel&>().PreserveOrdered(std::declval<const std::vector<uint64_t>&>())));
static_assert(noexcept(std::declval<const DxUi::GridSelectionModel&>().IsSelected(0u)));
static_assert(noexcept(std::declval<const DxUi::GridSelectionModel&>().GetAnchor()));
static_assert(noexcept(std::declval<const DxUi::GridSelectionModel&>().GetCount()));
static_assert(noexcept(std::declval<const DxUi::GridSelectionModel&>().GetOrderedSelection()));

// The selection model as it behaved before its membership test became a binary search: one vector in selection order, every
// question answered by scanning it. The tests below hold the model to this copy of that logic, operation by operation.
struct LinearSelectionReference
{
    std::vector<uint64_t> ids;
    std::optional<uint64_t> anchor;

    void Clear()
    {
        ids.clear();
        anchor.reset();
    }

    void SetSingle(uint64_t rowId)
    {
        ids.assign(1u, rowId);
        anchor = rowId;
    }

    void Toggle(uint64_t rowId)
    {
        anchor        = rowId;
        const auto it = std::ranges::find(ids, rowId);
        if (it != ids.end())
        {
            ids.erase(it);
            return;
        }

        ids.push_back(rowId);
    }

    void SetRange(const std::vector<uint64_t>& orderedRowIds, uint64_t anchorRowId, uint64_t currentRowId)
    {
        const auto anchorIt  = std::ranges::find(orderedRowIds, anchorRowId);
        const auto currentIt = std::ranges::find(orderedRowIds, currentRowId);
        if (anchorIt == orderedRowIds.end() || currentIt == orderedRowIds.end())
        {
            SetSingle(currentRowId);
            return;
        }

        const auto [first, last] = std::minmax(anchorIt, currentIt);
        ids.assign(first, last + 1);
        anchor = anchorRowId;
    }

    void PreserveOrdered(const std::vector<uint64_t>& orderedRowIds)
    {
        // The range anchor is independent of membership, so model reconciliation updates it even when no rows are selected.
        if (anchor && ! std::ranges::contains(orderedRowIds, anchor.value()))
        {
            anchor.reset();
        }
        if (ids.empty())
        {
            return;
        }

        const std::unordered_set<uint64_t> wanted(ids.begin(), ids.end());
        ids.clear();
        for (const uint64_t rowId : orderedRowIds)
        {
            if (wanted.contains(rowId))
            {
                ids.push_back(rowId);
            }
        }
    }

    [[nodiscard]] bool IsSelected(uint64_t rowId) const
    {
        return std::ranges::find(ids, rowId) != ids.end();
    }
};

// SplitMix64 from a fixed seed: the operations of a run, and so a failure, repeat exactly on every toolchain.
class SelectionRandom
{
public:
    explicit SelectionRandom(uint64_t seed) noexcept : _state(seed)
    {
    }

    [[nodiscard]] uint64_t Next() noexcept
    {
        _state += 0x9E3779B97F4A7C15ull;
        uint64_t mixed = _state;
        mixed          = (mixed ^ (mixed >> 30u)) * 0xBF58476D1CE4E5B9ull;
        mixed          = (mixed ^ (mixed >> 27u)) * 0x94D049BB133111EBull;
        return mixed ^ (mixed >> 31u);
    }

    [[nodiscard]] size_t Below(size_t limit) noexcept
    {
        return static_cast<size_t>(Next() % limit);
    }

    void Shuffle(std::vector<uint64_t>& values) noexcept
    {
        for (size_t index = values.size(); index > 1u; --index)
        {
            std::swap(values[index - 1u], values[Below(index)]);
        }
    }

private:
    uint64_t _state;
};

// The two sizes at which the model changes how it works, as Core_PerformanceAndResources.md states them: a selection of at most
// kScanLimit ids is answered by a scan and a larger one by a binary search, and the buffer of a selection that held room for more than
// kReleaseLimit ids is given back when the selection that replaces it needs at most half of that room.
constexpr size_t kScanLimit    = 1024u;
constexpr size_t kReleaseLimit = 4096u;

// Whether the model's two buffers hold at least their ids, and, when `roomWasGivenBack` is required (right after a mutator that
// replaces the selection), neither keeps more than the documented room: more than kReleaseLimit ids' worth of capacity for a
// selection of at most half of it.
[[nodiscard]] bool BuffersFollowTheRoomRule(const DxUi::GridSelectionModel& model, bool roomWasGivenBack)
{
    const DxUi::GridSelectionBufferDebugState buffers = model.DebugGetBuffers();
    const size_t count                                = model.GetCount();
    if (buffers.orderedIds < count || buffers.sortedIds < count)
    {
        return false;
    }
    return ! roomWasGivenBack ||
           ((buffers.orderedIds <= kReleaseLimit || count > buffers.orderedIds / 2u) && (buffers.sortedIds <= kReleaseLimit || count > buffers.sortedIds / 2u));
}

// What a randomized run reached, so that a test can require that its operations did cover the cases it exists for.
struct SelectionRunCoverage
{
    size_t rangesOverRepeatedIds         = 0u;
    size_t rangesFallingBackToOneId      = 0u;
    size_t preservesThatDropIds          = 0u;
    size_t preservesThatChangeNothing    = 0u;
    size_t togglesThatDeselectAnchor     = 0u;
    size_t togglesThatLeaveACopy         = 0u;
    size_t selectionsOfHalfTheIds        = 0u;
    size_t selectionsWithinTheScanLimit  = 0u; // Selections of kScanLimit ids or fewer, not counting the empty selection.
    size_t selectionsPastTheScanLimit    = 0u;
    size_t selectionsPastTheReleaseLimit = 0u;
    size_t clearsThatGaveRoomBack        = 0u;
    size_t singlesThatGaveRoomBack       = 0u;
    size_t rangesThatGaveRoomBack        = 0u;
    size_t rangesThatKeptRoom            = 0u; // A range over more than half the room of a large buffer, which reuses it.
    size_t preservesThatGaveRoomBack     = 0u;
};

[[nodiscard]] bool HasRepeatedId(const std::vector<uint64_t>& ids)
{
    const std::unordered_set<uint64_t> distinct(ids.begin(), ids.end());
    return distinct.size() != ids.size();
}

// Applies `operationCount` random mutators to a GridSelectionModel and to the linear reference over `universeSize` scattered ids
// (plus the largest uint64_t), and after each one requires that the model answers as the reference does: its count, its order,
// its anchor and, for every id of the universe and a few others, IsSelected, which must also agree with membership in the model's
// own GetOrderedSelection. Lists given to SetRange and PreserveOrdered are shuffled, ascending, descending, or repeat ids. After
// each mutator that replaces the selection, the model must also keep no more room than the documented rule allows.
//
// A `wide` run is for universes of thousands of ids, whose selections reach past kScanLimit and kReleaseLimit. Its lists are long,
// a third of its ranges run from the first id of a list to the last (as Ctrl+A does) and a third span a few ids (as the click that
// follows it does), and it asks IsSelected of a sample of ids after each operation and of every id after every 25th.
[[nodiscard]] SelectionRunCoverage RunRandomSelectionOperations(uint64_t seed, size_t universeSize, size_t operationCount, bool wide = false)
{
    using DxUi::GridSelectionModel;

    SelectionRandom random(seed);
    // Draws the sample of a wide run's questions, so that asking them cannot change the operations of the run.
    SelectionRandom sampler(seed ^ 0x5A17ull);
    std::vector<uint64_t> universe;
    for (size_t index = 0u; index < universeSize; ++index)
    {
        universe.push_back(static_cast<uint32_t>(static_cast<uint32_t>(index) * 2654435761u));
    }
    universe.push_back((std::numeric_limits<uint64_t>::max)());
    std::vector<uint64_t> probes(universe);
    probes.push_back((std::numeric_limits<uint64_t>::max)() - 1u);
    probes.push_back(uint64_t{1} << 40u);

    GridSelectionModel model;
    LinearSelectionReference reference;
    SelectionRunCoverage coverage;
    const char* operation = "construction";
    size_t step           = 0u;
    // Whether the last operation replaced the selection (as Toggle does not), so that the room rule must hold after it.
    bool replaced = false;

    const auto fail = [&](const char* property)
    {
        const std::string message =
            std::format("selection model {} after {} (step {} of a run over {} ids, seed {:#x})", property, operation, step, universe.size(), seed);
        Require(false, message.c_str());
    };

    const auto verify = [&]
    {
        const std::span<const uint64_t> ordered = model.GetOrderedSelection();
        if (model.GetCount() != reference.ids.size())
        {
            fail("keeps the linear reference's count");
        }
        if (! std::ranges::equal(ordered, reference.ids))
        {
            fail("keeps the linear reference's selection order");
        }
        if (model.GetAnchor() != reference.anchor)
        {
            fail("keeps the linear reference's anchor");
        }
        if (! BuffersFollowTheRoomRule(model, replaced))
        {
            fail(replaced ? "keeps more room for a smaller selection than the room rule allows" : "holds fewer ids' room than ids");
        }
        if (wide)
        {
            const std::unordered_set<uint64_t> members(reference.ids.begin(), reference.ids.end());
            const auto ask = [&](uint64_t id)
            {
                if (model.IsSelected(id) != members.contains(id))
                {
                    fail("answers IsSelected differently from the linear reference");
                }
            };
            if (step % 25u == 0u)
            {
                for (const uint64_t id : probes)
                {
                    ask(id);
                }
            }
            else
            {
                for (size_t sample = 0u; sample < 40u; ++sample)
                {
                    ask(probes[sampler.Below(probes.size())]);
                }
                for (size_t sample = 0u; sample < 40u && ! ordered.empty(); ++sample)
                {
                    ask(ordered[sampler.Below(ordered.size())]);
                }
                if (! ordered.empty())
                {
                    ask(ordered.front());
                    ask(ordered.back());
                }
            }
        }
        else
        {
            for (const uint64_t id : probes)
            {
                const bool answer = model.IsSelected(id);
                if (answer != (std::ranges::find(ordered, id) != ordered.end()))
                {
                    fail("answers IsSelected differently from membership in its GetOrderedSelection");
                }
                if (answer != reference.IsSelected(id))
                {
                    fail("answers IsSelected differently from the linear reference");
                }
            }
        }
        const size_t count = reference.ids.size();
        if (count >= universe.size() / 2u)
        {
            ++coverage.selectionsOfHalfTheIds;
        }
        if (count > 0u && count <= kScanLimit)
        {
            ++coverage.selectionsWithinTheScanLimit;
        }
        if (count > kScanLimit)
        {
            ++coverage.selectionsPastTheScanLimit;
        }
        if (count > kReleaseLimit)
        {
            ++coverage.selectionsPastTheReleaseLimit;
        }
    };

    // A list in the order of some model's rows: shuffled, ascending or descending, or, as a model that gave one stable id to two
    // rows would, drawing the same id again. A wide run's lists hold 60 to 100 percent of the universe.
    const auto makeList = [&]
    {
        std::vector<uint64_t> list;
        const size_t length = wide ? universe.size() * 8u / 10u + random.Below(universe.size() * 2u / 10u + 1u) : 1u + random.Below(universe.size());
        const size_t mode   = random.Below(4u);
        if (mode == 3u)
        {
            for (size_t index = 0u; index < length; ++index)
            {
                list.push_back(universe[random.Below(universe.size())]);
            }
            return list;
        }
        list = universe;
        random.Shuffle(list);
        list.resize(length);
        if (mode == 1u)
        {
            std::ranges::sort(list);
        }
        else if (mode == 2u)
        {
            std::ranges::sort(list, std::greater<>());
        }
        return list;
    };

    // The mix of operations, as the share of a hundred below which each kind is chosen. A wide run makes more ranges and Clears, so
    // that a selection past the release limit is followed by each of the ways of replacing it.
    const size_t toggleBelow   = wide ? 25u : 38u;
    const size_t rangeBelow    = wide ? 50u : 58u;
    const size_t preserveBelow = wide ? 65u : 73u;
    const size_t singleBelow   = wide ? 85u : 90u;

    for (step = 0u; step < operationCount; ++step)
    {
        const size_t choice                                  = random.Below(100u);
        const std::optional<uint64_t> anchorBefore           = reference.anchor;
        const size_t countBefore                             = reference.ids.size();
        const DxUi::GridSelectionBufferDebugState roomBefore = model.DebugGetBuffers();
        const bool hadRoomToGiveBack                         = roomBefore.orderedIds > kReleaseLimit;
        replaced                                             = true;
        if (choice < toggleBelow)
        {
            operation = "Toggle";
            replaced  = false;
            // Most toggles name a selected id, so removal of an ordinary member, deselection of the current anchor, and removal
            // of one repeated occurrence all recur. Toggling membership leaves the touched id as the anchor.
            const uint64_t id =
                (! reference.ids.empty() && random.Below(5u) < 3u) ? reference.ids[random.Below(reference.ids.size())] : probes[random.Below(probes.size())];
            const bool selectedBefore = reference.IsSelected(id);
            model.Toggle(id);
            reference.Toggle(id);
            if (selectedBefore && anchorBefore == id && ! reference.IsSelected(id) && reference.anchor == anchorBefore)
            {
                ++coverage.togglesThatDeselectAnchor;
            }
            if (selectedBefore && reference.IsSelected(id))
            {
                ++coverage.togglesThatLeaveACopy;
            }
        }
        else if (choice < rangeBelow)
        {
            operation                        = "SetRange";
            const std::vector<uint64_t> list = makeList();
            const auto pick                  = [&]
            {
                // One time in eight an id that need not be in the list, which makes the range fall back to that one id.
                return random.Below(8u) == 0u ? probes[random.Below(probes.size())] : list[random.Below(list.size())];
            };
            uint64_t anchorId  = 0u;
            uint64_t currentId = 0u;
            const size_t shape = wide ? random.Below(3u) : 2u;
            if (shape == 0u)
            {
                // Ctrl+A over the list.
                anchorId  = list.front();
                currentId = list.back();
            }
            else if (shape == 1u)
            {
                // The click on a row near another that follows a larger selection.
                const size_t at = random.Below(list.size());
                anchorId        = list[at];
                currentId       = list[(std::min)(list.size() - 1u, at + random.Below(40u))];
            }
            else
            {
                anchorId  = pick();
                currentId = pick();
            }
            if (! std::ranges::contains(list, anchorId) || ! std::ranges::contains(list, currentId))
            {
                ++coverage.rangesFallingBackToOneId;
            }
            model.SetRange(list, anchorId, currentId);
            reference.SetRange(list, anchorId, currentId);
            if (HasRepeatedId(reference.ids))
            {
                ++coverage.rangesOverRepeatedIds;
            }
            const DxUi::GridSelectionBufferDebugState roomAfter = model.DebugGetBuffers();
            if (hadRoomToGiveBack && roomAfter.orderedIds < roomBefore.orderedIds)
            {
                ++coverage.rangesThatGaveRoomBack;
            }
            if (hadRoomToGiveBack && reference.ids.size() > roomBefore.orderedIds / 2u && roomAfter == roomBefore)
            {
                ++coverage.rangesThatKeptRoom;
            }
        }
        else if (choice < preserveBelow)
        {
            operation                             = "PreserveOrdered";
            const std::vector<uint64_t> idsBefore = reference.ids;
            std::vector<uint64_t> list;
            const size_t listMode = random.Below(3u);
            if (listMode == 0u)
            {
                list = makeList();
            }
            else if (listMode == 1u)
            {
                // What a data change gives: the selection in a new order, minus some rows, plus rows that were not selected.
                std::vector<uint64_t> shuffled(reference.ids);
                random.Shuffle(shuffled);
                for (const uint64_t id : shuffled)
                {
                    if (random.Below(4u) != 0u)
                    {
                        list.push_back(id);
                    }
                }
                for (size_t extra = 0u; extra < 3u; ++extra)
                {
                    list.push_back(probes[random.Below(probes.size())]);
                }
                random.Shuffle(list);
            }
            else
            {
                // The usual data change: the selection as it is, with rows that were not selected among it.
                list = reference.ids;
                for (size_t extra = 0u; extra < 3u; ++extra)
                {
                    const uint64_t id = probes[random.Below(probes.size())];
                    if (! reference.IsSelected(id))
                    {
                        list.insert(list.begin() + static_cast<std::ptrdiff_t>(random.Below(list.size() + 1u)), id);
                    }
                }
            }
            model.PreserveOrdered(list);
            reference.PreserveOrdered(list);
            if (reference.ids.size() < countBefore)
            {
                ++coverage.preservesThatDropIds;
            }
            if (! idsBefore.empty() && reference.ids == idsBefore)
            {
                ++coverage.preservesThatChangeNothing;
            }
            // A PreserveOrdered that changes nothing leaves the buffers as they are; one that changes the selection replaces them.
            replaced = reference.ids != idsBefore;
            if (hadRoomToGiveBack && model.DebugGetBuffers().orderedIds < roomBefore.orderedIds)
            {
                ++coverage.preservesThatGaveRoomBack;
            }
        }
        else if (choice < singleBelow)
        {
            operation         = "SetSingle";
            const uint64_t id = probes[random.Below(probes.size())];
            model.SetSingle(id);
            reference.SetSingle(id);
            if (hadRoomToGiveBack && model.DebugGetBuffers().orderedIds < roomBefore.orderedIds)
            {
                ++coverage.singlesThatGaveRoomBack;
            }
        }
        else
        {
            operation = "Clear";
            model.Clear();
            reference.Clear();
            if (hadRoomToGiveBack && model.DebugGetBuffers() == DxUi::GridSelectionBufferDebugState{})
            {
                ++coverage.clearsThatGaveRoomBack;
            }
        }
        verify();
    }
    return coverage;
}

void AddSelectionCoverage(SelectionRunCoverage& total, const SelectionRunCoverage& run)
{
    total.rangesOverRepeatedIds += run.rangesOverRepeatedIds;
    total.rangesFallingBackToOneId += run.rangesFallingBackToOneId;
    total.preservesThatDropIds += run.preservesThatDropIds;
    total.preservesThatChangeNothing += run.preservesThatChangeNothing;
    total.togglesThatDeselectAnchor += run.togglesThatDeselectAnchor;
    total.togglesThatLeaveACopy += run.togglesThatLeaveACopy;
    total.selectionsOfHalfTheIds += run.selectionsOfHalfTheIds;
    total.selectionsWithinTheScanLimit += run.selectionsWithinTheScanLimit;
    total.selectionsPastTheScanLimit += run.selectionsPastTheScanLimit;
    total.selectionsPastTheReleaseLimit += run.selectionsPastTheReleaseLimit;
    total.clearsThatGaveRoomBack += run.clearsThatGaveRoomBack;
    total.singlesThatGaveRoomBack += run.singlesThatGaveRoomBack;
    total.rangesThatGaveRoomBack += run.rangesThatGaveRoomBack;
    total.rangesThatKeptRoom += run.rangesThatKeptRoom;
    total.preservesThatGaveRoomBack += run.preservesThatGaveRoomBack;
}

void TestSelectionModelMatchesTheLinearReferenceOverRandomOperations()
{
    SelectionRunCoverage total;
    // A crowded universe of a dozen ids (every operation collides with the last), a mid-sized one, and a larger one whose
    // selections grow past a hundred ids; then one of two ids, where every list is nearly a repeat.
    for (const auto& [seed, ids, operations] : {std::tuple{0x5E1EC7ull, size_t{12}, size_t{4000}},
                                                std::tuple{0xA11CE5ull, size_t{48}, size_t{4000}},
                                                std::tuple{0xB0B5ull, size_t{257}, size_t{3000}},
                                                std::tuple{0xC0FFEEull, size_t{1}, size_t{500}}})
    {
        AddSelectionCoverage(total, RunRandomSelectionOperations(seed, ids, operations));
    }
    // The runs are only as strong as the cases they reach.
    Require(total.rangesOverRepeatedIds > 0u, "randomized selection runs reach a range over a list that repeats an id");
    Require(total.rangesFallingBackToOneId > 0u, "randomized selection runs reach a range whose anchor or current id is not in the list");
    Require(total.preservesThatDropIds > 0u, "randomized selection runs reach a PreserveOrdered that drops selected ids");
    Require(total.preservesThatChangeNothing > 0u, "randomized selection runs reach a PreserveOrdered that leaves the selection as it was");
    Require(total.togglesThatDeselectAnchor > 0u, "randomized selection runs reach a Toggle that deselects the anchor while retaining it as the range anchor");
    Require(total.togglesThatLeaveACopy > 0u, "randomized selection runs reach a Toggle that leaves another copy of its id selected");
    Require(total.selectionsOfHalfTheIds > 0u, "randomized selection runs reach selections of half the ids or more");
    Require(total.selectionsWithinTheScanLimit > 0u, "randomized selection runs reach selections that the model scans");
}

// The same differential run over universes whose selections grow past the sizes at which the model changes how it works: 1,300 ids,
// where Ctrl+A leaves the scan limit (1,024) a few hundred ids behind, and 5,200, where a selection passes the release limit (4,096)
// and the clicks that follow it give the room back. Selections of 1,025 ids and more are answered by a binary search of the ascending
// copy, which the order of the ids in the selection (a shuffle of it) does not help, so the runs would fail if it searched the wrong copy.
void TestSelectionModelMatchesTheLinearReferenceOnBothSidesOfItsScanAndReleaseLimits()
{
    SelectionRunCoverage total;
    for (const auto& [seed, ids, operations] : {std::tuple{0x71DE5ull, size_t{1300}, size_t{700}}, std::tuple{0x1A61Eull, size_t{5200}, size_t{500}}})
    {
        AddSelectionCoverage(total, RunRandomSelectionOperations(seed, ids, operations, true));
    }
    Require(total.selectionsWithinTheScanLimit > 0u, "wide randomized selection runs reach selections that the model scans");
    Require(total.selectionsPastTheScanLimit > 0u, "wide randomized selection runs reach selections that the model searches");
    Require(total.selectionsPastTheReleaseLimit > 0u, "wide randomized selection runs reach selections larger than the release limit");
    Require(total.clearsThatGaveRoomBack > 0u, "wide randomized selection runs reach a Clear that gives room back");
    Require(total.singlesThatGaveRoomBack > 0u, "wide randomized selection runs reach a SetSingle that gives room back");
    Require(total.rangesThatGaveRoomBack > 0u, "wide randomized selection runs reach a SetRange that gives room back");
    Require(total.rangesThatKeptRoom > 0u, "wide randomized selection runs reach a SetRange that reuses the room of a large buffer");
    Require(total.preservesThatGaveRoomBack > 0u, "wide randomized selection runs reach a PreserveOrdered that gives room back");
    Require(total.preservesThatDropIds > 0u, "wide randomized selection runs reach a PreserveOrdered that drops selected ids");
    Require(total.togglesThatDeselectAnchor > 0u,
            "wide randomized selection runs reach a Toggle that deselects the anchor while retaining it as the range anchor");
}

void TestSelectionModelKeepsEveryOccurrenceOfAnIdThatARangeRepeats()
{
    using DxUi::GridSelectionModel;

    // A list that gives one id to two rows. The range from the first 2 to the 4 holds the second 2 as well, and the model keeps
    // both, as it always has: the count, the order and the anchor are those of the slice of the list.
    GridSelectionModel selection;
    const std::vector<uint64_t> list{1u, 2u, 3u, 2u, 4u};
    selection.SetRange(list, 2u, 4u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{2u, 3u, 2u, 4u}),
            "a range over a repeated id keeps every occurrence in list order");
    Require(selection.GetCount() == 4u, "a range over a repeated id counts every occurrence");
    Require(selection.IsSelected(2u) && selection.IsSelected(3u) && selection.IsSelected(4u), "a range over a repeated id selects the ids of its slice");
    Require(! selection.IsSelected(1u), "a range over a repeated id leaves out the ids before its slice");
    Require(selection.GetAnchor() == std::optional<uint64_t>(2u), "a range over a repeated id anchors at the id it started from");

    selection.Toggle(2u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{3u, 2u, 4u}), "toggling a repeated id removes its first occurrence only");
    Require(selection.IsSelected(2u), "an id held twice stays selected when one occurrence is toggled off");
    Require(selection.GetAnchor() == std::optional<uint64_t>(2u), "toggling a repeated id keeps the touched id as the anchor");

    selection.Toggle(2u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{3u, 4u}), "toggling the second occurrence of a repeated id removes it");
    Require(! selection.IsSelected(2u), "an id is not selected once its last occurrence is toggled off");
    Require(selection.GetAnchor() == std::optional<uint64_t>(2u), "toggling a repeated id twice keeps the touched id as the anchor");

    // PreserveOrdered keeps each occurrence a list gives of a selected id, in the list's order.
    selection.SetSingle(7u);
    selection.Toggle(8u);
    selection.PreserveOrdered(std::vector<uint64_t>{8u, 7u, 8u, 9u});
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{8u, 7u, 8u}),
            "PreserveOrdered keeps every occurrence its list gives of a selected id");
    selection.Toggle(8u);
    Require(selection.IsSelected(8u) && selection.GetCount() == 2u, "an id PreserveOrdered kept twice stays selected after one toggle");
}

void TestSelectionModelRangeRunsBothWaysAndFallsBackToTheCurrentId()
{
    using DxUi::GridSelectionModel;

    GridSelectionModel selection;
    const std::vector<uint64_t> list{5u, 6u, 7u, 8u};

    selection.SetRange(list, 8u, 6u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{6u, 7u, 8u}), "a range made backwards keeps the list's order");
    Require(selection.GetAnchor() == std::optional<uint64_t>(8u), "a range made backwards anchors at the id it started from");
    Require(! selection.IsSelected(5u) && selection.IsSelected(6u) && selection.IsSelected(7u) && selection.IsSelected(8u),
            "a range made backwards selects its slice");

    selection.SetRange(list, 7u, 7u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{7u}), "a range whose ends are one id selects that id");
    Require(! selection.IsSelected(6u) && ! selection.IsSelected(8u), "a range replaces the earlier selection, its ascending copy included");

    selection.SetRange(list, 99u, 6u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{6u}), "a range whose anchor is not in the list selects the current id");
    Require(selection.GetAnchor() == std::optional<uint64_t>(6u), "a range whose anchor is not in the list anchors at the current id");
    Require(! selection.IsSelected(7u), "a range that falls back to one id drops the earlier selection");

    selection.SetRange(list, 5u, 99u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{99u}), "a range whose current id is not in the list selects that id");
    Require(selection.IsSelected(99u) && ! selection.IsSelected(5u) && ! selection.IsSelected(6u),
            "a range that falls back to an id outside the list selects only that id");
    Require(selection.GetAnchor() == std::optional<uint64_t>(99u), "a range whose current id is not in the list anchors at it");
}

void TestSelectionModelToggleAlwaysMovesTheRangeAnchorToTheTouchedRow()
{
    using DxUi::GridSelectionModel;

    GridSelectionModel selection;
    selection.SetSingle(10u);
    selection.Toggle(20u);
    selection.Toggle(30u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(30u), "each Ctrl toggle moves the anchor to the touched row");

    selection.Toggle(30u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(30u) && ! selection.IsSelected(30u), "deselecting the touched row leaves it as the anchor");

    selection.Toggle(10u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(10u), "toggling a different row moves the anchor to that row");
    Require(! selection.IsSelected(10u) && selection.IsSelected(20u), "toggling off the anchor removes only its id");

    selection.Toggle(20u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(20u) && selection.GetCount() == 0u, "toggling off the last id retains the touched anchor");
    Require(! selection.IsSelected(20u), "toggling off the last id leaves nothing selected");

    selection.Toggle(7u);
    selection.Toggle(8u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(8u), "the latest id toggled into an empty selection becomes the anchor");

    // The anchor moves to the first id of the selection order, not to a neighbor or the smallest id.
    selection.SetRange(std::vector<uint64_t>{4u, 3u, 2u, 1u}, 2u, 4u);
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{4u, 3u, 2u}) && selection.GetAnchor() == std::optional<uint64_t>(2u),
            "a range selects its slice and anchors at its starting id");
    selection.Toggle(2u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(2u), "toggling off the range anchor keeps the touched id as anchor");
}

void TestSelectionModelPreserveOrderedKeepsSelectedIdsInTheGivenOrder()
{
    using DxUi::GridSelectionModel;

    GridSelectionModel selection;
    selection.SetRange(std::vector<uint64_t>{1u, 2u, 3u, 4u, 5u, 6u}, 3u, 6u);
    Require(selection.GetAnchor() == std::optional<uint64_t>(3u), "the range anchors at its starting id");

    // The usual data change leaves the selection as it was: its ids in its order, among rows that were never selected.
    selection.PreserveOrdered(std::vector<uint64_t>{1u, 3u, 2u, 4u, 5u, 9u, 6u});
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{3u, 4u, 5u, 6u}),
            "PreserveOrdered leaves a selection that its list does not change");
    Require(selection.IsSelected(3u) && selection.IsSelected(4u) && selection.IsSelected(5u) && selection.IsSelected(6u),
            "PreserveOrdered that changes nothing keeps every id selected");
    Require(! selection.IsSelected(1u) && ! selection.IsSelected(2u) && ! selection.IsSelected(9u), "PreserveOrdered that changes nothing selects no other id");
    Require(selection.GetAnchor() == std::optional<uint64_t>(3u), "PreserveOrdered that changes nothing keeps the anchor");

    // The same ids in another order, as after a sort: the selection takes the list's order and every id stays selected.
    selection.PreserveOrdered(std::vector<uint64_t>{6u, 5u, 4u, 3u});
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{6u, 5u, 4u, 3u}),
            "PreserveOrdered gives a selection the order of its list when it keeps every id");
    Require(selection.IsSelected(3u) && selection.IsSelected(4u) && selection.IsSelected(5u) && selection.IsSelected(6u),
            "PreserveOrdered keeps every id selected through a new order");
    Require(selection.GetAnchor() == std::optional<uint64_t>(3u), "PreserveOrdered keeps the anchor through a new order");

    selection.PreserveOrdered(std::vector<uint64_t>{6u, 2u, 4u, 3u, 9u});
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{6u, 4u, 3u}),
            "PreserveOrdered keeps the selected ids in its list's order");
    Require(! selection.IsSelected(5u), "PreserveOrdered drops a selected id its list leaves out");
    Require(! selection.IsSelected(2u) && ! selection.IsSelected(9u), "PreserveOrdered never selects an id its list adds");
    Require(selection.IsSelected(6u) && selection.IsSelected(4u) && selection.IsSelected(3u), "PreserveOrdered keeps the selected ids it lists");
    Require(selection.GetAnchor() == std::optional<uint64_t>(3u), "PreserveOrdered keeps an anchor that survives");

    selection.PreserveOrdered(std::vector<uint64_t>{6u, 4u});
    Require(std::ranges::equal(selection.GetOrderedSelection(), std::vector<uint64_t>{6u, 4u}) && ! selection.IsSelected(3u),
            "PreserveOrdered drops the anchor's id with the others");
    Require(! selection.GetAnchor(), "PreserveOrdered clears an anchor that is no longer visible");

    selection.PreserveOrdered(std::vector<uint64_t>{1u, 2u});
    Require(selection.GetCount() == 0u && ! selection.GetAnchor().has_value(), "PreserveOrdered that keeps nothing leaves no selection and no anchor");
    Require(! selection.IsSelected(6u) && ! selection.IsSelected(4u), "PreserveOrdered that keeps nothing leaves nothing selected");

    selection.PreserveOrdered(std::vector<uint64_t>{6u, 4u});
    Require(selection.GetCount() == 0u && ! selection.IsSelected(6u), "PreserveOrdered on an empty selection selects nothing");

    selection.SetSingle(10u);
    selection.Toggle(10u);
    Require(selection.GetCount() == 0u && selection.GetAnchor() == std::optional<uint64_t>(10u),
            "deselecting the last row leaves it as an independent range anchor");
    selection.PreserveOrdered(std::vector<uint64_t>{10u, 11u});
    Require(selection.GetAnchor() == std::optional<uint64_t>(10u), "an empty selection keeps its deselected anchor while that row remains visible");
    selection.PreserveOrdered(std::vector<uint64_t>{11u});
    Require(! selection.GetAnchor(), "model reconciliation clears a deselected anchor whose row left the visible list");
}

void TestSelectionModelMembershipFollowsEveryMutator()
{
    using DxUi::GridSelectionModel;

    std::vector<uint64_t> row;
    for (uint64_t id = 10u; id < 20u; ++id)
    {
        row.push_back(id);
    }
    const auto selectedIds = [&](const GridSelectionModel& model)
    {
        std::vector<uint64_t> held;
        for (const uint64_t id : row)
        {
            if (model.IsSelected(id))
            {
                held.push_back(id);
            }
        }
        return held;
    };

    GridSelectionModel selection;
    selection.SetRange(row, 10u, 19u);
    Require(selectedIds(selection) == row, "a range over a row selects each of its ids");

    selection.SetSingle(15u);
    Require(selectedIds(selection) == std::vector<uint64_t>{15u}, "SetSingle replaces the membership of an earlier selection");

    selection.Toggle(12u);
    selection.Toggle(18u);
    Require(selectedIds(selection) == (std::vector<uint64_t>{12u, 15u, 18u}), "Toggle adds ids to the membership");
    selection.Toggle(15u);
    Require(selectedIds(selection) == (std::vector<uint64_t>{12u, 18u}), "Toggle removes an id from the membership");

    selection.SetRange(row, 13u, 14u);
    Require(selectedIds(selection) == (std::vector<uint64_t>{13u, 14u}), "a range replaces the membership of an earlier selection");

    selection.PreserveOrdered(std::vector<uint64_t>{19u, 14u, 11u});
    Require(selectedIds(selection) == std::vector<uint64_t>{14u}, "PreserveOrdered leaves only the selected ids it lists as members");

    selection.Toggle(11u);
    selection.Clear();
    Require(selectedIds(selection).empty() && selection.GetCount() == 0u, "Clear leaves no id a member");

    selection.Toggle(19u);
    Require(selectedIds(selection) == std::vector<uint64_t>{19u}, "a Toggle after Clear adds to an empty membership");
}

void TestSelectionModelKeepsSelectionOrderForAScatteredLargeSelection()
{
    using DxUi::GridSelectionModel;

    // 20,000 scattered ids in the order of the rows that Ctrl+A selects. The selection keeps the rows' order, which is not the
    // ascending order that membership is answered from.
    std::vector<uint64_t> rows;
    for (uint32_t row = 0u; row < 20'000u; ++row)
    {
        rows.push_back(static_cast<uint32_t>(row * 2654435761u));
    }
    Require(! std::ranges::is_sorted(rows), "the large selection's ids are scattered");

    GridSelectionModel selection;
    selection.SetRange(rows, rows.front(), rows.back());
    Require(selection.GetCount() == rows.size(), "Ctrl+A over scattered ids selects every row");
    Require(std::ranges::equal(selection.GetOrderedSelection(), rows), "Ctrl+A over scattered ids keeps the rows' order, not the ascending order");
    Require(selection.GetAnchor() == std::optional<uint64_t>(rows.front()), "Ctrl+A anchors at its first row");

    const std::unordered_set<uint64_t> held(rows.begin(), rows.end());
    size_t wrongAnswers = 0u;
    for (const uint64_t id : rows)
    {
        wrongAnswers += selection.IsSelected(id) ? 0u : 1u;
        wrongAnswers += (held.contains(id + 1u) || ! selection.IsSelected(id + 1u)) ? 0u : 1u;
        wrongAnswers += (held.contains(id - 1u) || ! selection.IsSelected(id - 1u)) ? 0u : 1u;
    }
    Require(wrongAnswers == 0u, "membership of a large scattered selection answers true for its ids and false for their neighbors");

    // A data change that removes every other row keeps the rest in their order.
    std::vector<uint64_t> remaining;
    for (size_t index = 1u; index < rows.size(); index += 2u)
    {
        remaining.push_back(rows[index]);
    }
    selection.PreserveOrdered(remaining);
    Require(std::ranges::equal(selection.GetOrderedSelection(), remaining), "PreserveOrdered over a large scattered selection keeps the surviving rows' order");
    size_t staleAnswers = 0u;
    for (size_t index = 0u; index < rows.size(); ++index)
    {
        staleAnswers += selection.IsSelected(rows[index]) == (index % 2u == 1u) ? 0u : 1u;
    }
    Require(staleAnswers == 0u, "membership of a large scattered selection follows PreserveOrdered");
    Require(! selection.GetAnchor().has_value(), "PreserveOrdered clears an anchor whose row left the visible model");
}

void TestSelectionModelCopiesAnswerMembershipIndependently()
{
    using DxUi::GridSelectionModel;

    GridSelectionModel original;
    original.SetRange(std::vector<uint64_t>{1u, 2u, 3u}, 1u, 3u);
    GridSelectionModel copy = original;
    copy.Toggle(2u);
    copy.Toggle(9u);
    Require(original.IsSelected(2u) && ! original.IsSelected(9u) && original.GetCount() == 3u,
            "changing a copy of a selection leaves the original's membership");
    Require(! copy.IsSelected(2u) && copy.IsSelected(9u) && copy.GetCount() == 3u, "a copy of a selection answers membership for its own changes");

    original = copy;
    Require(! original.IsSelected(2u) && original.IsSelected(9u) && original.IsSelected(1u) && original.GetCount() == 3u,
            "assigning a selection copies its membership");
}

// The ids of rows whose stable ids follow no order: row r has r * 2654435761 (mod 2^32), so the order in which rows are selected is not
// the ascending order that a binary search needs.
[[nodiscard]] std::vector<uint64_t> ScatteredRowIds(size_t count)
{
    std::vector<uint64_t> rows;
    rows.reserve(count);
    for (size_t row = 0u; row < count; ++row)
    {
        rows.push_back(static_cast<uint32_t>(static_cast<uint32_t>(row) * 2654435761u));
    }
    return rows;
}

// A data change over a long list, which asks about every row of it: whatever the selection holds, exactly its rows are kept, in the
// order of the list. The ids are hashes of the rows (the finalizer of MurmurHash3), so that nothing about them helps a search or the
// table that PreserveOrdered consults first, and rows that are not selected are let through it now and then.
void TestSelectionModelPreserveOrderedOverALongListKeepsExactlyTheSelectedRows()
{
    using DxUi::GridSelectionModel;

    constexpr size_t kRows = 60'000u;
    std::vector<uint64_t> rows;
    for (uint32_t row = 0u; row < kRows; ++row)
    {
        uint32_t id = row;
        id ^= id >> 16u;
        id *= 0x85EBCA6Bu;
        id ^= id >> 13u;
        id *= 0xC2B2AE35u;
        id ^= id >> 16u;
        rows.push_back(id);
    }
    // The same rows backwards, without every third: what a descending sort that also dropped rows would leave.
    std::vector<uint64_t> reorderedRows;
    for (size_t index = rows.size(); index-- > 0u;)
    {
        if (index % 3u != 0u)
        {
            reorderedRows.push_back(rows[index]);
        }
    }

    // Selections of 1 id to every row: clicked one by one in an order unlike the rows' (up to 1,100 ids, which is more than the
    // model scans) or made as a range (30,000 rows and all 60,000).
    for (const size_t clicks : {size_t{1}, size_t{2}, size_t{9}, size_t{70}, size_t{1100}, size_t{30'000}, size_t{60'000}})
    {
        GridSelectionModel model;
        std::unordered_set<uint64_t> selected;
        if (clicks <= 1100u)
        {
            for (size_t click = 0u; click < clicks; ++click)
            {
                const uint64_t id = rows[(click * 7'919u) % kRows];
                if (click == 0u)
                {
                    model.SetSingle(id);
                }
                else
                {
                    model.Toggle(id);
                }
                selected.insert(id);
            }
        }
        else
        {
            model.SetRange(rows, rows.front(), rows[clicks - 1u]);
            selected.insert(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(clicks));
        }
        Require(model.GetCount() == clicks && selected.size() == clicks, "the selection of a long list holds the rows that were selected");

        for (const std::vector<uint64_t>* list : {&rows, &reorderedRows})
        {
            std::vector<uint64_t> expected;
            for (const uint64_t id : *list)
            {
                if (selected.contains(id))
                {
                    expected.push_back(id);
                }
            }
            model.PreserveOrdered(*list);
            const std::string label = std::format("PreserveOrdered over {} rows of a selection of {} ids", list->size(), clicks);
            Require(std::ranges::equal(model.GetOrderedSelection(), expected),
                    (label + " keeps exactly the rows that were selected, in the list's order").c_str());
            size_t wrong = 0u;
            selected     = std::unordered_set<uint64_t>(expected.begin(), expected.end());
            for (const uint64_t id : rows)
            {
                wrong += model.IsSelected(id) == selected.contains(id) ? 0u : 1u;
            }
            Require(wrong == 0u, (label + " answers membership for every row of the list").c_str());
        }
    }
}

// A selection that grows by one id at a time past the size at which the model stops scanning and starts to search, and shrinks back
// across it, answers membership correctly at every size: for every id around the limit, and for ids at the two ends of the selection
// order (the first and the newest) and a spread of others at every other size.
void TestSelectionModelAnswersMembershipAtEverySizeAroundItsScanLimit()
{
    using DxUi::GridSelectionModel;

    const size_t universe            = kScanLimit + 80u;
    const std::vector<uint64_t> rows = ScatteredRowIds(universe);
    const auto foreign               = [](size_t index) { return uint64_t{0x1'0000'0000u} + index; };
    std::vector<char> selected(universe, 0);
    GridSelectionModel model;

    const auto check = [&](const char* phase, size_t first, size_t last)
    {
        // The ids selected now are rows[first, last).
        const size_t size       = last - first;
        const bool nearTheLimit = size + 12u >= kScanLimit && size <= kScanLimit + 12u;
        size_t wrong            = model.GetCount() == size ? 0u : 1u;
        for (size_t row = 0u; row < universe; row += (nearTheLimit || size < 3u) ? 1u : 7u)
        {
            wrong += model.IsSelected(rows[row]) == (selected[row] != 0) ? 0u : 1u;
        }
        if (size > 0u)
        {
            wrong += model.IsSelected(rows[first]) ? 0u : 1u;
            wrong += model.IsSelected(rows[last - 1u]) ? 0u : 1u;
        }
        wrong += model.IsSelected(foreign(size)) ? 1u : 0u;
        wrong += model.IsSelected((std::numeric_limits<uint64_t>::max)()) ? 1u : 0u;
        const std::string message = std::format("membership of a selection of {} ids ({}) answers as the selection says", size, phase);
        Require(wrong == 0u, message.c_str());
    };

    check("empty", 0u, 0u);
    for (size_t row = 0u; row < universe; ++row)
    {
        model.Toggle(rows[row]);
        selected[row] = 1;
        check("growing", 0u, row + 1u);
    }
    Require(model.GetCount() > kScanLimit && std::ranges::equal(model.GetOrderedSelection(), rows),
            "the selection grew past the scan limit in the order of its rows");
    for (size_t row = 0u; row < universe; ++row)
    {
        model.Toggle(rows[row]);
        selected[row] = 0;
        check("shrinking", row + 1u, universe);
    }
    Require(model.GetCount() == 0u && model.GetAnchor() == std::optional<uint64_t>(rows.back()),
            "the last toggled row remains the range anchor after the selection shrinks to nothing");
}

// The room of a model's buffers. A selection that took room for more than kReleaseLimit ids gives it back when the selection that
// replaces it needs at most half of it (Clear, SetSingle, SetRange and a PreserveOrdered that drops ids), and keeps it otherwise.
void TestSelectionModelGivesBackTheRoomOfALargeSelection()
{
    using DxUi::GridSelectionBufferDebugState;
    using DxUi::GridSelectionModel;

    const auto selectAll = [](GridSelectionModel& model, const std::vector<uint64_t>& rows) { model.SetRange(rows, rows.front(), rows.back()); };

    // A selection of exactly kReleaseLimit ids keeps its room through Clear: only a selection of more ids gives it back.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(kReleaseLimit);
        GridSelectionModel model;
        selectAll(model, rows);
        const GridSelectionBufferDebugState held = model.DebugGetBuffers();
        Require(held.orderedIds >= rows.size() && held.sortedIds >= rows.size(),
                "a selection of the release limit's size holds room for its ids in both copies");
        model.Clear();
        Require(model.DebugGetBuffers() == held, "Clear keeps the room of a selection of exactly the release limit's size");
        selectAll(model, rows);
        Require(model.DebugGetBuffers() == held, "Ctrl+A again reuses the room that Clear kept");
    }

    // One id more, and Clear gives both copies' room back.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(kReleaseLimit + 1u);
        GridSelectionModel model;
        selectAll(model, rows);
        const GridSelectionBufferDebugState held = model.DebugGetBuffers();
        Require(held.orderedIds > kReleaseLimit && held.sortedIds > kReleaseLimit,
                "a selection of more than the release limit's size holds room for more than that");
        model.Clear();
        Require(model.DebugGetBuffers() == GridSelectionBufferDebugState{},
                "Clear gives back the room of both copies of a selection larger than the release limit");
        Require(model.GetCount() == 0u && ! model.GetAnchor().has_value() && ! model.IsSelected(rows.front()),
                "Clear still empties a selection whose room it gave back");

        // The model is as good as a new one: it selects, toggles, preserves and clears again.
        selectAll(model, rows);
        Require(model.GetCount() == rows.size() && model.IsSelected(rows[1234]) && model.IsSelected(rows.back()),
                "a model whose room was given back selects again");
        model.Toggle(rows[1234]);
        Require(! model.IsSelected(rows[1234]) && model.IsSelected(rows[1235]) && model.GetCount() == rows.size() - 1u,
                "a model whose room was given back toggles");
        model.Clear();
        model.Clear();
        Require(model.DebugGetBuffers() == GridSelectionBufferDebugState{}, "Clear of an empty model with no room leaves it so");
    }

    // The click that follows Ctrl+A: SetSingle gives back the room of both copies, and the one id it selects is found.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(10'000u);
        GridSelectionModel model;
        selectAll(model, rows);
        model.SetSingle(rows[777]);
        const GridSelectionBufferDebugState after = model.DebugGetBuffers();
        Require(after.orderedIds >= 1u && after.orderedIds <= kReleaseLimit, "SetSingle gives back the room of the ordered ids of a large selection");
        Require(after.sortedIds >= 1u && after.sortedIds <= kReleaseLimit, "SetSingle gives back the room of the ascending copy of a large selection");
        Require(model.GetCount() == 1u && model.IsSelected(rows[777]) && ! model.IsSelected(rows[778]), "SetSingle after a large selection selects its one id");
        Require(model.GetAnchor() == std::optional<uint64_t>(rows[777]), "SetSingle after a large selection anchors at its id");
    }

    // A SetRange whose selection needs half of the room or less (the Shift+click after Ctrl+A) gives the room back, and one that needs
    // more than half reuses it, so that stepping a large range by a row does not allocate every time.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(10'000u);
        GridSelectionModel model;
        selectAll(model, rows);
        const GridSelectionBufferDebugState held = model.DebugGetBuffers();
        const size_t half                        = held.orderedIds / 2u;
        Require(held.orderedIds == held.sortedIds && half > kReleaseLimit / 2u, "the large selection holds equal room in both copies");

        model.SetRange(rows, rows.front(), rows[half]);
        Require(model.GetCount() == half + 1u, "the range after Ctrl+A selects the rows from the anchor to the clicked row");
        Require(model.DebugGetBuffers() == held, "a SetRange over more than half of the room keeps that room");
        selectAll(model, rows);
        model.SetRange(rows, rows.front(), rows[half - 1u]);
        Require(model.GetCount() == half, "the range of exactly half of the room selects the rows from the anchor to the clicked row");
        const GridSelectionBufferDebugState smaller = model.DebugGetBuffers();
        Require(smaller.orderedIds < held.orderedIds && smaller.sortedIds < held.sortedIds,
                "a SetRange over exactly half of the room gives back the room of both copies");
        Require(smaller.orderedIds >= half && smaller.sortedIds >= half, "a SetRange that gave room back holds room for its ids");
        Require(model.IsSelected(rows.front()) && model.IsSelected(rows[half - 1u]) && ! model.IsSelected(rows[half]) &&
                    model.GetAnchor() == std::optional<uint64_t>(rows.front()),
                "a SetRange that gave room back selects its range and anchors at its first id");
        Require(std::ranges::equal(model.GetOrderedSelection(), std::span<const uint64_t>(rows).first(half)),
                "a SetRange that gave room back keeps the rows' order");

        selectAll(model, rows);
        model.SetRange(rows, rows[500], rows[100]);
        const GridSelectionBufferDebugState shortRange = model.DebugGetBuffers();
        Require(shortRange.orderedIds >= 401u && shortRange.orderedIds <= kReleaseLimit && shortRange.sortedIds >= 401u &&
                    shortRange.sortedIds <= kReleaseLimit,
                "a short SetRange after a large selection leaves room for a short selection");
        Require(model.IsSelected(rows[300]) && ! model.IsSelected(rows[99]) && ! model.IsSelected(rows[501]) &&
                    model.GetAnchor() == std::optional<uint64_t>(rows[500]),
                "a short range run backwards after a large selection selects its rows and anchors at its first id");
    }

    // A data change that drops almost every row (PreserveOrdered) leaves room for the rows that remain; one that drops nothing keeps
    // the buffers it has.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(10'000u);
        GridSelectionModel model;
        selectAll(model, rows);
        const GridSelectionBufferDebugState held = model.DebugGetBuffers();
        model.PreserveOrdered(rows);
        Require(model.DebugGetBuffers() == held, "a PreserveOrdered that drops nothing keeps its buffers");

        // Ten of the selected rows among 8,000 rows that were never selected.
        const std::vector<uint64_t> others = ScatteredRowIds(20'000u);
        std::vector<uint64_t> list(rows.begin() + 9000, rows.begin() + 9010);
        list.insert(list.end(), others.begin() + 12'000, others.end());
        model.PreserveOrdered(list);
        Require(model.GetCount() == 10u && model.IsSelected(rows[9005]) && ! model.IsSelected(rows[8999]),
                "PreserveOrdered keeps the rows of the list that were selected");
        const GridSelectionBufferDebugState kept = model.DebugGetBuffers();
        Require(kept.orderedIds >= 10u && kept.orderedIds <= kReleaseLimit && kept.sortedIds >= 10u && kept.sortedIds <= kReleaseLimit,
                "PreserveOrdered leaves room for the few rows that remain of a large selection, however long the list is");
    }

    // Toggle adds or removes one id and leaves the room as it is, whatever is selected after it.
    {
        const std::vector<uint64_t> rows = ScatteredRowIds(10'000u);
        GridSelectionModel model;
        selectAll(model, rows);
        const GridSelectionBufferDebugState held = model.DebugGetBuffers();
        for (size_t row = 0u; row < 9'990u; ++row)
        {
            model.Toggle(rows[row]);
        }
        Require(model.GetCount() == 10u && model.DebugGetBuffers() == held, "Toggle leaves the room of a selection that shrinks to a few ids");
    }
}

// What a user does to a Grid: Ctrl+A over a list longer than the release limit, then a click on one row, then Ctrl+A and a
// Shift+click on a row near the first. The model keeps no room for the selection it replaced.
void TestGridGivesBackTheRoomOfALargeSelectionWhenAClickReplacesIt()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetSelectionMode(GridSelectionMode::Extended);
    const std::vector<uint64_t> rowIds = ScatteredRowIds(6000u);
    MutableRowGridModel model;
    model.SetRowIds(rowIds);
    grid.SetModel(&model);

    Require(grid.OnSelectAll(host), "select all handles a list longer than the release limit");
    const GridSelectionBufferDebugState everyRow = grid.GetSelectionModel().DebugGetBuffers();
    Require(grid.GetSelectionModel().GetCount() == 6000u && everyRow.orderedIds >= 6000u && everyRow.sortedIds >= 6000u,
            "select all holds room for every row of the list");

    Require(grid.RequestSelectRow(100u, 0u), "a click handles a row of a selection larger than the release limit");
    const GridSelectionBufferDebugState clicked = grid.GetSelectionModel().DebugGetBuffers();
    Require(clicked.orderedIds <= kReleaseLimit && clicked.sortedIds <= kReleaseLimit,
            "a click gives back the room of the selection larger than the release limit that it replaces");
    Require(grid.GetSelectionModel().GetCount() == 1u && grid.IsRowSelected(100u) && ! grid.IsRowSelected(101u) && ! grid.IsRowSelected(5999u),
            "a click on a row after Ctrl+A selects that row alone");

    Require(grid.OnSelectAll(host), "select all handles the list again");
    Require(grid.GetSelectionModel().GetCount() == 6000u && grid.IsRowSelected(0u) && grid.IsRowSelected(5999u), "select all selects every row again");
    Require(grid.RequestSelectRow(40u, MK_SHIFT), "Shift+click handles a row of a selection larger than the release limit");
    const GridSelectionBufferDebugState ranged = grid.GetSelectionModel().DebugGetBuffers();
    Require(ranged.orderedIds <= kReleaseLimit && ranged.sortedIds <= kReleaseLimit,
            "Shift+click gives back the room of the selection larger than the release limit that it replaces");
    Require(grid.GetSelectionModel().GetCount() == 41u && grid.IsRowSelected(0u) && grid.IsRowSelected(40u) && ! grid.IsRowSelected(41u),
            "Shift+click after Ctrl+A selects the rows from the anchor to the clicked row");
}

void TestGridSelectionOfALargeListFollowsGesturesAndDataChanges()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetSelectionMode(GridSelectionMode::Extended);

    // 4,000 rows whose stable ids are scattered, so the selection's order and its ascending copy differ.
    std::vector<uint64_t> rowIds;
    for (uint32_t row = 0u; row < 4000u; ++row)
    {
        rowIds.push_back(static_cast<uint32_t>(row * 2654435761u));
    }
    MutableRowGridModel model;
    model.SetRowIds(rowIds);
    grid.SetModel(&model);

    const auto selectedRows = [&]
    {
        std::vector<size_t> rows;
        for (size_t row = 0u; row < model.GetRowCount(); ++row)
        {
            if (grid.IsRowSelected(row))
            {
                rows.push_back(row);
            }
        }
        return rows;
    };
    const auto rowsInRange = [](size_t first, size_t last)
    {
        std::vector<size_t> rows;
        for (size_t row = first; row <= last; ++row)
        {
            rows.push_back(row);
        }
        return rows;
    };

    Require(grid.OnSelectAll(host), "select all handles a large list");
    Require(selectedRows() == rowsInRange(0u, 3999u) && grid.GetSelectionModel().GetCount() == 4000u, "select all selects every row of a large list");
    Require(grid.GetSelectionModel().GetAnchor() == std::optional<uint64_t>(rowIds.front()), "select all anchors at the first row");

    Require(grid.RequestSelectRow(1234u, MK_CONTROL), "Ctrl+click handles a row of a large selection");
    std::vector<size_t> allButOne = rowsInRange(0u, 1233u);
    for (size_t row = 1235u; row < 4000u; ++row)
    {
        allButOne.push_back(row);
    }
    Require(selectedRows() == allButOne, "Ctrl+click removes one row from a large selection");

    Require(grid.RequestSelectRow(100u, 0u), "click handles a row of a large list");
    Require(selectedRows() == std::vector<size_t>{100u}, "a click replaces a large selection with its row");

    Require(grid.RequestSelectRow(300u, MK_SHIFT), "Shift+click handles a row of a large list");
    Require(selectedRows() == rowsInRange(100u, 300u), "Shift+click selects the rows from the anchor to the clicked row");
    Require(grid.RequestSelectRow(150u, MK_CONTROL), "Ctrl+click handles a row inside a range");
    std::vector<size_t> rangeWithoutOne = rowsInRange(100u, 149u);
    for (size_t row = 151u; row <= 300u; ++row)
    {
        rangeWithoutOne.push_back(row);
    }
    Require(selectedRows() == rangeWithoutOne, "Ctrl+click removes one row from a range");
    Require(grid.GetSelectionModel().GetAnchor() == std::optional<uint64_t>(rowIds[150]), "Ctrl+click moves the range anchor to the row it toggled");

    // Rows 200 to 2,999 leave the list: the selected rows that remain keep their order, and every other row stops being selected.
    std::vector<uint64_t> remainingIds(rowIds.begin(), rowIds.begin() + 200);
    remainingIds.insert(remainingIds.end(), rowIds.begin() + 3000, rowIds.end());
    model.SetRowIds(remainingIds);
    grid.NotifyDataChanged();
    std::vector<size_t> survivors = rowsInRange(100u, 149u);
    for (size_t row = 151u; row <= 199u; ++row)
    {
        survivors.push_back(row);
    }
    Require(selectedRows() == survivors, "a data change leaves selected only the selected rows that remain");
    std::vector<uint64_t> survivingIds;
    for (const size_t row : survivors)
    {
        survivingIds.push_back(remainingIds[row]);
    }
    Require(std::ranges::equal(grid.GetSelectionModel().GetOrderedSelection(), survivingIds), "a data change keeps the surviving selection in row order");
    Require(grid.GetSelectionModel().GetAnchor() == std::optional<uint64_t>(rowIds[150]), "a data change keeps the moved anchor while its row remains visible");
}

void TestGridShiftKeyboardRangeContinuesFromTheReachedRow()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    grid->SetSelectionMode(GridSelectionMode::Extended);
    MultiRowGridModel model(30u);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    grid->GetSelectionModel().SetSingle(model.GetStableRowId(10u));
    grid->SetFocusedRowId(model.GetStableRowId(10u));
    Require(grid->OnKeyDown(host, VK_UP, MK_SHIFT), "Shift+Up handles its first key");
    Require(grid->OnKeyDown(host, VK_UP, MK_SHIFT), "Shift+Up handles its second key");
    const auto upwardSelection = grid->GetSelectionModel().GetOrderedSelection();
    Require(std::ranges::equal(upwardSelection, std::array<uint64_t, 3>{8u, 9u, 10u}), "repeated Shift+Up extends the visible range from the row reached");
    Require(grid->GetPrimarySelectedRow() == std::optional<size_t>(8u), "the upward range endpoint is the Grid's primary row");
    Require(grid->GetFocusedRowId() == std::optional<uint64_t>(8u), "the upward range endpoint is independently tracked as the focused row");
    const std::vector<uint64_t> selectionBeforeFocusMove(grid->GetSelectionModel().GetOrderedSelection().begin(),
                                                         grid->GetSelectionModel().GetOrderedSelection().end());
    Require(grid->OnKeyDown(host, VK_DOWN, MK_CONTROL), "Ctrl+Down handles a focus-only move");
    Require(grid->GetFocusedRowId() == std::optional<uint64_t>(9u), "Ctrl+Down moves focus by one visible row");
    Require(std::ranges::equal(grid->GetSelectionModel().GetOrderedSelection(), selectionBeforeFocusMove), "Ctrl+Down leaves selected membership unchanged");
    Require(grid->GetSelectionModel().GetAnchor() == std::optional<uint64_t>(10u), "Ctrl+Down leaves the range anchor unchanged");
    Require(grid->OnKeyDown(host, VK_SPACE, MK_CONTROL), "Ctrl+Space handles a focused-row toggle");
    Require(grid->GetFocusedRowId() == 9u && ! grid->GetSelectionModel().IsSelected(9u), "Ctrl+Space toggles focused membership without moving focus");
    Require(grid->GetSelectionModel().GetAnchor() == 9u, "Ctrl+Space moves the range anchor to its toggled row");

    Require(grid->RequestSelectRow(10u, 0u), "a plain request resets the range anchor and current row");
    Require(grid->OnKeyDown(host, VK_HOME, MK_SHIFT), "Shift+Home handles the range to the first row");
    Require(grid->GetPrimarySelectedRow() == std::optional<size_t>(0u), "Shift+Home makes row zero current");
    Require(grid->OnKeyDown(host, VK_DOWN, MK_SHIFT), "Shift+Down continues from row zero");
    const auto continuedSelection = grid->GetSelectionModel().GetOrderedSelection();
    Require(std::ranges::equal(continuedSelection, std::array<uint64_t, 10>{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u}),
            "Shift+Down extends the range from row zero rather than restarting at its anchor");
    Require(grid->GetPrimarySelectedRow() == std::optional<size_t>(1u), "the continued range follows its new endpoint");
}

void TestGridUiAutomationAddIsIdempotentAndPreservesTheRangeAnchor()
{
    using namespace DxUi;

    Grid grid;
    MultiRowGridModel model(8u);
    grid.SetSelectionMode(GridSelectionMode::Extended);
    grid.SetModel(&model);
    const std::vector<uint64_t> initialRange{1u, 2u, 3u};
    grid.GetSelectionModel().SetRange(initialRange, 2u, 3u);
    const std::vector<uint64_t> before(grid.GetSelectionModel().GetOrderedSelection().begin(), grid.GetSelectionModel().GetOrderedSelection().end());
    Require(grid.RequestAddRowSelection(5u), "AddToSelection accepts a visible row");
    Require(grid.GetSelectionModel().IsSelected(5u), "AddToSelection adds the requested row");
    Require(grid.GetSelectionModel().GetAnchor() == std::optional<uint64_t>(2u), "AddToSelection preserves the current range anchor");
    Require(grid.GetFocusedRowId() == std::optional<uint64_t>(5u), "AddToSelection moves focus to the requested row");
    Require(grid.RequestAddRowSelection(5u), "AddToSelection of a selected row is handled");
    Require(grid.GetSelectionModel().IsSelected(5u) && grid.GetSelectionModel().GetCount() == before.size() + 1u,
            "AddToSelection of an already selected row is idempotent");
    Require(grid.GetSelectionModel().GetAnchor() == std::optional<uint64_t>(2u), "repeated AddToSelection still preserves the range anchor");
}

void TestGridFocusAndSelectionReconcileStableRowIdsWithoutUndoingClear()
{
    using namespace DxUi;

    MutableRowGridModel model;
    model.SetRowIds({11u, 22u, 33u, 44u});
    Grid grid;
    grid.SetSelectionMode(GridSelectionMode::Extended);
    grid.SetModel(&model);
    grid.GetSelectionModel().SetSingle(22u);
    grid.GetSelectionModel().Toggle(33u);
    grid.SetFocusedRowId(22u);

    model.SetRowIds({44u, 22u, 11u, 33u});
    grid.NotifyDataChanged();
    Require(grid.GetFocusedRowId() == 22u, "reordering rows preserves focus by stable identity");
    Require(std::ranges::equal(grid.GetSelectionModel().GetOrderedSelection(), std::array<uint64_t, 2>{22u, 33u}),
            "reordering rows preserves selected membership in current model order");

    model.SetRowIds({44u, 11u, 33u});
    grid.NotifyDataChanged();
    Require(grid.GetFocusedRowId() == 11u, "deleting the focused row chooses the nearest row at its former index");
    Require(std::ranges::equal(grid.GetSelectionModel().GetOrderedSelection(), std::array<uint64_t, 1>{33u}),
            "deleting focus does not replace surviving selection membership");

    model.SetRowIds({44u, 11u});
    grid.NotifyDataChanged();
    Require(grid.GetFocusedRowId() == 11u && std::ranges::equal(grid.GetSelectionModel().GetOrderedSelection(), std::array<uint64_t, 1>{11u}),
            "deleting the last selected row chooses the focused replacement only because selection was nonempty");

    grid.GetSelectionModel().Clear();
    model.SetRowIds({44u});
    grid.NotifyDataChanged();
    Require(! grid.GetSelectionModel().GetCount() && grid.GetFocusedRowId() == 44u,
            "reconciling an intentional clear moves focus but does not silently select the replacement");
}

void TestGridCopyQuotesTsvFieldsAndPreservesUnicode()
{
    using namespace DxUi;

    GridMultilineFixtures::TextTableModel model(
        {{L"plain", L"tab\tfield", L"quote\"field"}, {L"line\r\nbreak", L"مرحبا🙂", L""}}, {120.0f, 120.0f, 120.0f}, false);
    Grid grid;
    grid.SetSelectionMode(GridSelectionMode::Extended);
    grid.SetModel(&model);
    const std::vector<uint64_t> selectedRows{0u, 1u};
    grid.GetSelectionModel().SetRange(selectedRows, 0u, 1u);
    const std::wstring expected = L"plain\t\"tab\tfield\"\t\"quote\"\"field\"\r\n\"line\r\nbreak\"\tمرحبا🙂\t";
    Require(grid.BuildSelectionTsv() == expected, "TSV quotes separator-bearing fields, doubles embedded quotes, and preserves Unicode");
}

void TestGridCopyOrdersOutOfOrderSelectionByVisibleRows()
{
    using namespace DxUi;

    GridMultilineFixtures::TextTableModel model({{L"first"}, {L"second"}, {L"third"}}, {120.0f}, false);
    Grid grid;
    grid.SetSelectionMode(GridSelectionMode::Extended);
    grid.SetModel(&model);
    grid.GetSelectionModel().SetSingle(2u);
    grid.GetSelectionModel().Toggle(0u);

    Require(grid.BuildSelectionTsv() == L"first\r\nthird", "copy sorts reverse-inserted selection by visible model row order");
}

void TestGridRightToLeftMirrorsColumnGeometryAndHitTesting()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 160.0f));
    GridMultilineFixtures::TextTableModel model({{L"first", L"second"}}, {120.0f, 120.0f}, false);
    grid.SetModel(&model);
    grid.SetFlowDirection(FlowDirection::RightToLeft);
    const WindowHost host;
    const GridCellLayoutMetrics first  = grid.GetCellLayoutMetrics(host, 0u, 0u);
    const GridCellLayoutMetrics second = grid.GetCellLayoutMetrics(host, 0u, 1u);
    Require(first.cellRect.left > second.cellRect.left, "RTL places model column zero to the right of model column one");
    const auto hit = grid.FindCellAtPoint(
        MakePointDip(D2D1::Point2F((first.cellRect.left + first.cellRect.right) * 0.5f, (first.cellRect.top + first.cellRect.bottom) * 0.5f)));
    Require(hit == std::optional<std::pair<size_t, size_t>>(std::pair<size_t, size_t>{0u, 0u}),
            "RTL hit testing maps the right-hand cell to model column zero");
}

// Q2 and Q3 of the 10 October review: F1 belongs to the application (Help), so the grid binds no key to full-value
// inspection; InspectFocusedCell is the command an application offers, typically in its context menu.
void TestGridInspectsTheFocusedCellOnlyOnRequest()
{
    using namespace DxUi;

    const auto verifyFlow = [](FlowDirection flowDirection)
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetFlowDirection(flowDirection);
        std::vector<std::vector<std::wstring>> cells(40u, std::vector<std::wstring>{L"first value", L"second value", L"short"});
        cells[0][2] = L"the complete value for inspection";
        GridMultilineFixtures::TextTableModel model(std::move(cells), {150.0f, 150.0f, 150.0f}, false);
        grid->SetModel(&model);
        host.SetRoot(std::move(root));
        const auto detachBorrowedModel = wil::scope_exit([&]() noexcept { host.SetRoot(nullptr); });
        Require(! grid->InspectFocusedCell() && ! host.IsTooltipInspectionActive(), "a grid without a focused row inspects nothing");
        Require(grid->RequestFocusCell(0u, 2u), "a cell can be focused without activating the host window");
        Require(! grid->OnKeyDown(host, VK_F1, 0u) && ! host.IsTooltipInspectionActive(), "F1 is left to the application's Help");
        Require(grid->IsFocusedCellClipped(), "the focused cell draws less than its whole value");

        // Scroll the focused row out of view: inspection reveals it before it opens.
        for (int notch = 0; notch < 10; ++notch)
            static_cast<void>(grid->OnMouseWheel(host, D2D1::Point2F(40.0f, 80.0f), -static_cast<float>(WHEEL_DELTA), 0u));
        SettleScrollMotionForTest(host, *grid);
        Require(! grid->GetVisibleCellRect(0u, 2u).has_value(), "the focused cell is scrolled out of view");
        Require(grid->InspectFocusedCell(), "InspectFocusedCell opens the inspection surface");
        Require(grid->GetVisibleCellRect(0u, 2u).has_value(), "inspection reveals the focused cell");
        Require(host.IsTooltipInspectionActive() && host.GetTooltipText() == L"the complete value for inspection",
                "the persistent inspection surface shows the complete value of the focused cell");
    };

    verifyFlow(FlowDirection::LeftToRight);
    verifyFlow(FlowDirection::RightToLeft);

    Grid detached;
    GridMultilineFixtures::TextTableModel model({{L"value"}}, {150.0f}, false);
    detached.SetModel(&model);
    detached.SetFocusedRowId(model.GetStableRowId(0u));
    Require(! detached.InspectFocusedCell(), "a grid outside a host inspects nothing");
    detached.SetModel(nullptr);
}

// Q3 of the 10 October review: a touch double-tap activates its row, as a double-click does, and opens no inspection.
void TestGridTouchDoubleTapActivatesTheRowLikeTheMouse()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"tapped row"}}, {20u, {L"selected row"}}});
    struct Delegate final : IGridDelegate
    {
        using IGridDelegate::OnGridRowActivated;
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void()> onSelectionChanged;
        std::vector<size_t> activatedRows;

        void OnGridSelectionChanged(Grid&) override
        {
            if (onSelectionChanged)
            {
                onSelectionChanged();
            }
        }

        void OnGridRowActivated(Grid&, size_t rowIndex) override
        {
            activatedRows.push_back(rowIndex);
        }
    };

    Delegate delegate;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetModel(&model);
    grid->SetSelectionMode(GridSelectionMode::Extended);
    grid->GetSelectionModel().SetSingle(20u);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    host.DebugSetPointerDevice(PointerDevice::Touch);
    delegate.onSelectionChanged = [&]
    {
        model.SetRows({{20u, {L"selected row"}}, {10u, {L"tapped row"}}});
        grid->NotifyDataChanged();
    };

    const D2D1_RECT_F tappedRect = grid->GetVisibleCellRect(0u, 0u).value();
    const D2D1_POINT_2F center   = D2D1::Point2F((tappedRect.left + tappedRect.right) * 0.5f, (tappedRect.top + tappedRect.bottom) * 0.5f);
    Require(grid->OnMouseDoubleClick(host, center, false, 0u), "a touch double-tap on a row is handled");
    Require(std::ranges::equal(delegate.activatedRows, std::array<size_t, 1>{1u}), "the double-tap activates the tapped stable row at its new model index");
    Require(! host.IsTooltipInspectionActive(), "a double-tap opens no inspection");
}

void TestGridMouseDoubleClickReResolvesActivatedRowAfterSelectionCallbackReordersModel()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"clicked row"}}, {20u, {L"selected row"}}});
    struct Delegate final : IGridDelegate
    {
        using IGridDelegate::OnGridRowActivated;
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void()> onSelectionChanged;
        std::vector<size_t> activatedRows;

        void OnGridSelectionChanged(Grid&) override
        {
            if (onSelectionChanged)
            {
                onSelectionChanged();
            }
        }

        void OnGridRowActivated(Grid&, size_t rowIndex) override
        {
            activatedRows.push_back(rowIndex);
        }
    };

    Delegate delegate;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetModel(&model);
    grid->SetSelectionMode(GridSelectionMode::Extended);
    grid->GetSelectionModel().SetSingle(20u);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    delegate.onSelectionChanged = [&]
    {
        model.SetRows({{20u, {L"selected row"}}, {10u, {L"clicked row"}}});
        grid->NotifyDataChanged();
    };

    const D2D1_RECT_F clickedRect = grid->GetVisibleCellRect(0u, 0u).value();
    const D2D1_POINT_2F center    = D2D1::Point2F((clickedRect.left + clickedRect.right) * 0.5f, (clickedRect.top + clickedRect.bottom) * 0.5f);
    Require(grid->OnMouseDoubleClick(host, center, false, 0u), "ordinary mouse double-click handles a reordered clicked row");
    Require(std::ranges::equal(delegate.activatedRows, std::array<size_t, 1>{1u}), "row activation reports the clicked stable row at its new model index");
}

void TestGridMouseDoubleClickCancelsActivationWhenSelectionCallbackRemovesClickedRow()
{
    using namespace DxUi;

    MutableTextGridModel model({{10u, {L"removed clicked row"}}, {20u, {L"selected row"}}});
    struct Delegate final : IGridDelegate
    {
        using IGridDelegate::OnGridRowActivated;
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void()> onSelectionChanged;
        size_t activationCount = 0u;

        void OnGridSelectionChanged(Grid&) override
        {
            if (onSelectionChanged)
            {
                onSelectionChanged();
            }
        }

        void OnGridRowActivated(Grid&, size_t) override
        {
            ++activationCount;
        }
    };

    Delegate delegate;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetModel(&model);
    grid->SetSelectionMode(GridSelectionMode::Extended);
    grid->GetSelectionModel().SetSingle(20u);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));
    bool removed                = false;
    delegate.onSelectionChanged = [&]
    {
        if (! removed)
        {
            removed = true;
            model.SetRows({{20u, {L"selected row"}}});
            grid->NotifyDataChanged();
        }
    };

    const D2D1_RECT_F clickedRect = grid->GetVisibleCellRect(0u, 0u).value();
    const D2D1_POINT_2F center    = D2D1::Point2F((clickedRect.left + clickedRect.right) * 0.5f, (clickedRect.top + clickedRect.bottom) * 0.5f);
    Require(grid->OnMouseDoubleClick(host, center, false, 0u), "ordinary mouse double-click is consumed when its callback removes the clicked row");
    Require(removed && delegate.activationCount == 0u, "removed stable row does not receive a stale activation callback");
}

void TestDisabledGridRejectsSelectionAndCheckboxRequests()
{
    using namespace DxUi;
    struct CountingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridCheckboxToggled;
        using IGridDelegate::OnGridSelectionChanged;
        void OnGridCheckboxToggled(size_t, size_t, bool) override
        {
            ++checkboxChanges;
        }
        void OnGridSelectionChanged(Grid&) override
        {
            ++selectionChanges;
        }
        size_t checkboxChanges  = 0u;
        size_t selectionChanges = 0u;
    };

    CheckboxGridModel model(0u);
    model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}});
    CountingDelegate delegate;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    const uint64_t selectedId = model.GetStableRowId(1u);
    grid->GetSelectionModel().SetSingle(selectedId);
    host.SetRoot(std::move(root));
    grid->SetEnabled(false);

    Require(! grid->RequestSelectRow(0u, 0u), "a disabled Grid rejects a row selection request");
    Require(! grid->RequestRemoveRowSelection(1u), "a disabled Grid rejects a row removal request");
    Require(! grid->RequestToggleCheckboxCell(host, 0u, 0u), "a disabled Grid rejects a checkbox request");
    const auto selection = grid->GetSelectionModel().GetOrderedSelection();
    Require(selection.size() == 1u && selection.front() == selectedId, "disabled requests leave the selection unchanged");
    Require(! model.IsChecked(0u) && delegate.checkboxChanges == 0u && delegate.selectionChanges == 0u,
            "disabled requests leave cell state and callbacks unchanged");
}

void TestGridCheckboxRequestSucceedsWhenItsDelegatePublishesTheToggle()
{
    using namespace DxUi;

    struct NotifyingDelegate final : RecordingGridDelegate
    {
        using RecordingGridDelegate::OnGridCheckboxToggled;
        explicit NotifyingDelegate(CheckboxGridModel& sourceModel) : model(&sourceModel)
        {
        }

        void OnGridCheckboxToggled(Grid& sender, size_t rowIndex, size_t columnIndex, bool checked) override
        {
            ++toggleCount;
            lastChecked = checked;
            Require(model->SetChecked(rowIndex, columnIndex, checked), "the notifying delegate applies the requested checkbox state");
            sender.NotifyDataChanged();
        }

        CheckboxGridModel* model = nullptr;
        size_t toggleCount       = 0u;
        bool lastChecked         = false;
    };

    CheckboxGridModel model(0u);
    model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}});
    NotifyingDelegate delegate(model);
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));

    Require(grid->RequestToggleCheckboxCell(host, 0u, 0u), "a checkbox request remains accepted when its delegate publishes the changed model");
    Require(model.IsChecked(0u), "the notifying delegate applies the requested checked state");
    Require(delegate.toggleCount == 1u && delegate.lastChecked, "the accepted request invokes its checkbox delegate exactly once with the new state");
}

void TestGridVisibleWorkMetricsStayBoundedForLargeDatasets()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetRowHeightDip(24.0f);

    LargeGridModel model(1'000'000u, 64u, 96.0f);
    grid.SetModel(&model);

    const GridVisibleWorkMetrics metrics = grid.GetVisibleWorkMetrics();
    Require(metrics.visibleRowCount == 5u, "large grid visible-work metrics include the bottom partially visible body row");
    Require(metrics.visibleColumnCount == 4u, "large grid visible-work metrics clamp visible columns");
    Require(metrics.visibleCellCount == 20u, "large grid visible-work metrics include cell work for partially visible body rows");
    const std::optional<uint64_t> cellDataReadCount = TryGetVisibleCellDataReadCount(metrics);
    Require(cellDataReadCount.has_value(), "large grid visible-work metrics expose bounded cell-data read count");
    Require(cellDataReadCount.value_or(UINT64_MAX) == metrics.visibleCellCount, "large grid reads cell data once per visible cell for visible-work metrics");
    Require(metrics.hasVerticalScrollbar, "large grid visible-work metrics detect vertical scrollbar");
    Require(metrics.hasHorizontalScrollbar, "large grid visible-work metrics detect horizontal scrollbar");
}

void TestGroupedGridVisibleWorkMetricsIncludeHeaders()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });
    grid.SetModel(&model);

    const GridVisibleWorkMetrics metrics = grid.GetVisibleWorkMetrics();
    Require(metrics.visibleRowCount == 4u, "grouped grid visible-work metrics include the bottom partially visible row");
    Require(metrics.visibleGroupHeaderCount == 2u, "grouped grid visible-work metrics count visible headers");
    Require(metrics.visibleColumnCount == 1u, "grouped grid visible-work metrics keep visible column count");
    Require(metrics.visibleCellCount == 4u, "grouped grid visible-work metrics include cell work for partially visible rows");
    Require(metrics.hasVerticalScrollbar, "grouped grid visible-work metrics detect vertical scrollbar");
    Require(! metrics.hasHorizontalScrollbar, "grouped grid visible-work metrics avoid horizontal scrollbar when not needed");
}

void TestGridPartiallyVisibleBottomRowIsPaintedAndHitTestable()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 100.0f));
    grid->SetHeaderHeightDip(20.0f);
    grid->SetRowHeightDip(30.0f);

    LargeGridModel model(10u, 1u, 120.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 100.0f));

    Require(grid->GetVisibleRowCount() == 3u, "grid counts the bottom partially visible body row");
    Require(grid->GetVisibleRowAt(2u).value_or(static_cast<size_t>(-1)) == 2u, "grid exposes the bottom partially visible row by visible index");

    const std::optional<D2D1_RECT_F> rowRect = grid->GetVisibleRowRect(2u);
    Require(rowRect.has_value(), "grid exposes a rect for the bottom partially visible row");
    Require(rowRect->top >= 79.5f && rowRect->bottom <= 100.5f && rowRect->bottom > rowRect->top,
            "grid clips the bottom partially visible row to the viewport");

    const std::optional<D2D1_RECT_F> cellRect = grid->GetVisibleCellRect(2u, 0u);
    Require(cellRect.has_value(), "grid exposes a cell rect for the bottom partially visible row");
    Require(cellRect->bottom > cellRect->top, "grid bottom partially visible cell rect has area");

    const D2D1_POINT_2F bottomRowPoint = D2D1::Point2F(48.0f, 90.0f);
    Require(grid->FindRowAtPoint(MakePointDip(bottomRowPoint)).value_or(static_cast<size_t>(-1)) == 2u, "grid hit-tests the bottom partially visible row");
    Require(grid->OnMouseMove(host, bottomRowPoint, 0u), "grid hover handles the bottom partially visible row");
    Require(grid->OnMouseDown(host, bottomRowPoint, false, 0u), "grid click handles the bottom partially visible row");
    Require(grid->GetPrimarySelectedRow().value_or(static_cast<size_t>(-1)) == 2u, "grid click selects the bottom partially visible row");
}

void TestGroupedGridProgrammaticSelectionAllowsOffscreenExpandedRows()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(40u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Commands", .startRowIndex = 0u, .rowCount = 40u},
    });
    grid.SetModel(&model);

    constexpr size_t offscreenRowIndex = 25u;
    Require(! grid.GetVisibleRowRect(offscreenRowIndex).has_value(), "grouped grid test row starts outside the current viewport");
    Require(grid.RequestSelectRow(offscreenRowIndex, 0u), "grouped grid programmatic selection accepts offscreen expanded rows");
    Require(grid.GetPrimarySelectedRow().value_or(static_cast<size_t>(-1)) == offscreenRowIndex,
            "grouped grid programmatic selection records the offscreen expanded row");
}

void TestGridMouseWheelReportsUnhandledAtScrollEdges()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);

    LargeGridModel shortModel(2u, 1u, 120.0f);
    grid->SetModel(&shortModel);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    Require(! grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -static_cast<float>(WHEEL_DELTA), 0u),
            "grid wheel returns unhandled when there is no vertical extent");

    LargeGridModel longModel(80u, 1u, 120.0f);
    grid->SetModel(&longModel);
    grid->DebugSetScrollOffsets(0.0f, 0.0f);
    Require(! grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), static_cast<float>(WHEEL_DELTA), 0u),
            "grid wheel returns unhandled at the top edge for upward wheel input");
    Require(grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -static_cast<float>(WHEEL_DELTA), 0u),
            "grid wheel returns handled when the wheel changes the vertical offset");

    grid->DebugSetScrollOffsets(1'000'000.0f, 0.0f);
    Require(! grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -static_cast<float>(WHEEL_DELTA), 0u),
            "grid wheel returns unhandled at the bottom edge for downward wheel input");
}

// A grid of 80 rows of 24 DIP under a 32 DIP header whose body shows ten rows.
struct WheelGridFixture
{
    DxUi::WindowHost host;
    MultiRowGridModel model{80u};
    DxUi::Grid* grid = nullptr;

    WheelGridFixture(const WheelGridFixture&)            = delete;
    WheelGridFixture& operator=(const WheelGridFixture&) = delete;
    WheelGridFixture(WheelGridFixture&&)                 = delete;
    WheelGridFixture& operator=(WheelGridFixture&&)      = delete;
    ~WheelGridFixture()                                  = default;

    WheelGridFixture()
    {
        auto root = std::make_unique<DxUi::Panel>();
        grid      = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetModel(&model);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    }

    // The row drawn at the top of the body.
    [[nodiscard]] size_t TopRow() const
    {
        return grid->FindRowAtPoint(DxUi::MakePointDip(20.0f, 32.0f + 12.0f)).value_or(std::numeric_limits<size_t>::max());
    }

    // A notch animates (W5.7): the wheel lands its motion, as the frames that follow it would, before the test reads the rows.
    bool Wheel(float delta)
    {
        const bool handled = grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), delta, 0u);
        SettleScrollMotionForTest(host, *grid);
        return handled;
    }
};

// A precision touchpad sends a notch as several small deltas. The grid keeps where they lead unrounded and draws the row
// nearest to it, so four 30-unit deltas scroll the three rows one 120-unit notch does, and four in the other direction
// return to the row they started from. Any other scroll starts the wheel from where it left the grid.
void TestGridWheelKeepsAnUnsnappedTargetForPartialNotches()
{
    WheelGridFixture fixture;
    ApplyWheelScrollLinesForTest(fixture.host, 3u);
    fixture.grid->DebugSetScrollOffsets(10.0f * 24.0f, 0.0f);
    Require(fixture.TopRow() == 10u, "the wheel test starts with row 10 at the top");

    // Both directions run before any check, so a failure reports where each left the grid.
    bool downHandled = true;
    for (int step = 0; step < 4; ++step)
        downHandled = fixture.Wheel(-30.0f) && downHandled;
    const size_t afterDown = fixture.TopRow();
    bool upHandled         = true;
    for (int step = 0; step < 4; ++step)
        upHandled = fixture.Wheel(30.0f) && upHandled;
    const size_t afterUp      = fixture.TopRow();
    const std::string message = std::format("four downward 30-unit deltas move from row 10 to row 13 and four upward ones return to row 10 "
                                            "(observed: row {} after the downward deltas, row {} after the upward ones)",
                                            afterDown,
                                            afterUp);
    Require(afterDown == 13u && afterUp == 10u, message.c_str());
    Require(downHandled && upHandled, "each 30-unit delta that moves the wheel's target is handled");

    // A row and a quarter down, then a row is revealed elsewhere: the next delta starts from the revealed row.
    Require(fixture.Wheel(-30.0f) && fixture.Wheel(-20.0f), "two small downward deltas are handled");
    fixture.grid->EnsureRowVisible(60u);
    const size_t revealedTop = fixture.TopRow();
    Require(revealedTop > 40u && revealedTop <= 60u, "revealing row 60 scrolls the grid to it");
    Require(fixture.Wheel(-30.0f), "a downward delta after the reveal is handled");
    Require(fixture.TopRow() == revealedTop + 1u, "a scroll other than the wheel resets the wheel's target");

    ApplyWheelScrollLinesForTest(fixture.host, std::nullopt);
}

// A notch scrolls the lines the user chose in the mouse settings, read again when a window host receives WM_SETTINGCHANGE;
// "one screen at a time" (WHEEL_PAGESCROLL) scrolls the rows the body shows.
void TestGridWheelScrollsTheUsersLinesPerNotch()
{
    WheelGridFixture fixture;
    ApplyWheelScrollLinesForTest(fixture.host, 5u);
    Require(fixture.TopRow() == 0u, "the grid starts at its first row");
    Require(fixture.Wheel(-static_cast<float>(WHEEL_DELTA)), "a notch is handled");
    Require(fixture.TopRow() == 5u, "with the setting at 5 one notch moves 5 rows");

    DxUi::DebugSetWheelScrollLinesForTest(7u);
    Require(fixture.Wheel(-static_cast<float>(WHEEL_DELTA)) && fixture.TopRow() == 10u, "a changed setting waits for WM_SETTINGCHANGE");
    ApplyWheelScrollLinesForTest(fixture.host, 7u);
    Require(fixture.Wheel(-static_cast<float>(WHEEL_DELTA)) && fixture.TopRow() == 17u, "WM_SETTINGCHANGE applies the new setting");

    ApplyWheelScrollLinesForTest(fixture.host, WHEEL_PAGESCROLL);
    Require(fixture.Wheel(static_cast<float>(WHEEL_DELTA)) && fixture.TopRow() == 7u, "with one screen at a time a notch moves the ten rows the body shows");

    ApplyWheelScrollLinesForTest(fixture.host, 0u);
    Require(! fixture.Wheel(-static_cast<float>(WHEEL_DELTA)) && fixture.TopRow() == 7u, "with the setting at 0 the wheel scrolls nothing");

    ApplyWheelScrollLinesForTest(fixture.host, std::nullopt);
}

// W5.7: the offset a grid draws, in full precision.
[[nodiscard]] double GridOffsetDip(const DxUi::Grid& grid)
{
    return grid.DebugGetVerticalScrollOffsetDip(); // the drawn offset: the metrics report it clamped into the range (M7)
}

// The pointer of the events a test dispatches straight to a control: a contact of `device` with `id`, sampled at timeUs.
void SetTestContact(DxUi::WindowHost& host, DxUi::PointerDevice device, uint32_t id, uint64_t timeUs)
{
    DxUi::PointerDetails details;
    details.device = device;
    details.id     = id;
    details.timeUs = timeUs;
    host.DebugSetPointerDetails(details);
}

// W5.7 (FX3): the grid scrolls by pixel. A fraction of a notch moves its exact share of the notch's distance, sixty of them
// sum to their total within 1e-3 DIP, and a key still brings the focused row fully into view, aligned to the body's edge.
void TestGridWheelScrollsByPixelAndKeysBringTheRowIntoView()
{
    WheelGridFixture fixture;
    ApplyWheelScrollLinesForTest(fixture.host, 3u);
    const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(fixture.host, std::nullopt); });
    Require(fixture.grid->RequestSelectRow(11u, 0u), "row 11 is selected and focused at the top of the grid");

    Require(fixture.Wheel(-10.0f), "a tenth-and-a-bit of a notch is handled");
    Require(std::abs(GridOffsetDip(*fixture.grid) - 6.0) <= 1e-9, "a 10-unit delta scrolls 10/120 of three 24 DIP rows: 6 DIP, not a whole row");
    const std::optional<D2D1_RECT_F> second = fixture.grid->GetVisibleRowRect(1u);
    Require(second.has_value() && second->top == 32.0f + 24.0f - 6.0f, "row 1 is drawn 6 DIP above its unscrolled place");

    for (int delta = 1; delta < 60; ++delta)
        static_cast<void>(fixture.Wheel(-10.0f));
    const double sum = GridOffsetDip(*fixture.grid);
    Require(std::abs(sum - 360.0) <= 1e-3, std::format("sixty 10-unit deltas sum to 360 DIP within 1e-3 (observed {:.6f})", sum).c_str());

    fixture.grid->DebugSetVerticalScrollOffset(10.0 * 24.0 + 12.0);
    Require(fixture.grid->OnKeyDown(fixture.host, VK_UP, 0u), "Up moves the focus from row 11 to row 10");
    const std::optional<D2D1_RECT_F> focused = fixture.grid->GetVisibleRowRect(10u);
    Require(focused.has_value() && focused->top == 32.0f && focused->bottom == 56.0f,
            "the focused row half hidden above the body is brought fully into view, aligned to the body's top");
    Require(GridOffsetDip(*fixture.grid) == 240.0, "and the grid stands on the row's boundary");
}

// W5.7: the offset is a double, so a grid of a million 24 DIP rows (24M DIP, past float's 2^24) places every row exactly.
void TestGridKeepsExactRowsBeyondFloatPrecision()
{
    DxUi::WindowHost host;
    MultiRowGridModel model{1'000'000u};
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));

    constexpr double kFar = (800'000.0 * 24.0) + 7.0; // 19'200'007: odd, so no float holds it
    grid->DebugSetVerticalScrollOffset(kFar);
    Require(GridOffsetDip(*grid) == kFar, "a pixel offset past 2^24 DIP is kept exactly");
    // Row 800000 starts 7 DIP above the body (its rectangle is clipped there); the next rows show where it is placed.
    const std::optional<D2D1_RECT_F> row  = grid->GetVisibleRowRect(800'001u);
    const std::optional<D2D1_RECT_F> next = grid->GetVisibleRowRect(800'002u);
    Require(row.has_value() && row->top == 32.0f + 17.0f, "row 800001 is drawn 17 DIP below the body's top, not rounded to a float offset");
    Require(next.has_value() && next->top == 32.0f + 41.0f, "and the next row 24 DIP below it");

    ApplyWheelScrollLinesForTest(host, 3u);
    const auto restoreLines = wil::scope_exit([&] { ApplyWheelScrollLinesForTest(host, std::nullopt); });
    Require(grid->OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -1.0f, 0u), "a 1-unit delta far down the grid is handled");
    SettleScrollMotionForTest(host, *grid);
    Require(std::abs(GridOffsetDip(*grid) - (kFar + 0.6)) <= 1e-6, "and moves the grid 0.6 DIP, which float offsets that far down cannot");
}

// W5.7: a touch contact pans the grid. Within 8 DIP nothing moves; past it the content follows the contact exactly; the pan
// selects nothing; a tap (a press released within the slop) selects the row it pressed. The mouse never pans.
void TestGridTouchPanFollowsTheContactAndATapSelects()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });

    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    host.CaptureMouse(&grid); // as the host captures a handled press: the pan's capture (W5.7 review H2 drops a pan without one)
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'008'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 145.0f), 0u));
    Require(GridOffsetDip(grid) == 0.0 && ! grid.GetPrimarySelectedRow().has_value(), "a contact within the 8 DIP slop neither scrolls nor selects");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(&grid), "a still finger within the slop is no held gesture: it may still long-press");
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'016'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 140.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'024'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 100.0f), 0u));
    Require(GridOffsetDip(grid) == 40.0, "past the slop the content follows the contact exactly: 40 DIP up, 40 DIP scrolled");
    Require(DxUi::HeldPressAccess::PressIsHeldGesture(&grid), "a started pan is a held gesture: its lift never long-presses");
    SetTestContact(host, DxUi::PointerDevice::Touch, 8u, 1'028'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(200.0f, 200.0f), false, 0u));
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(200.0f, 120.0f), 0u));
    Require(GridOffsetDip(grid) == 40.0, "a second finger is ignored");
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'032'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.ReleaseMouseCapture();
    Require(! grid.GetPrimarySelectedRow().has_value(), "a pan selects nothing");
    Require(! DxUi::HeldPressAccess::PressIsHeldGesture(&grid), "and after its lift no gesture is held");
    SettleScrollMotionForTest(host, grid); // under reduced motion (the test theme) a fling stops at the lift
    Require(GridOffsetDip(grid) == 40.0, "with reduced motion the content stays where the contact left it");

    SetTestContact(host, DxUi::PointerDevice::Touch, 9u, 2'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    Require(! grid.GetPrimarySelectedRow().has_value(), "a touch press waits for its release before it selects");
    SetTestContact(host, DxUi::PointerDevice::Touch, 9u, 2'050'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 152.0f), false, 0u));
    Require(grid.GetPrimarySelectedRow().value_or(0u) == 6u, "a tap selects the row under its press: (150 - 32 + 40) / 24 is row 6");

    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 200.0f), false, 0u));
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 120.0f), 0u));
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 120.0f), false, 0u));
    Require(GridOffsetDip(grid) == 40.0, "the mouse never pans");
}

// W5.7: with motion on, a release at speed flings: the content keeps going, slows and stops on its own; a further tick
// at rest moves nothing and asks for no frame (FX9: 0 frames at rest after the settle).
void TestGridTouchFlingDecaysAndRestsWithoutFrames()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });

    // 1000 DIP/s upward: 8 DIP every 8 ms, sampled on the contact's own clock.
    float y = 250.0f;
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 5'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, y), false, 0u));
    for (uint64_t sample = 1u; sample <= 12u; ++sample)
    {
        y -= 8.0f;
        tickMs += 8u;
        host.DebugSetAnimationClockForTest(tickMs);
        SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 5'000'000u + (sample * 8'000u));
        static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, y), 0u));
    }
    const double atLift = GridOffsetDip(grid);
    Require(atLift == 80.0, "the pan scrolled what the contact travelled past the slop (the takeover at 16 DIP, then ten moves of 8 DIP)");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 5'000'000u + (12u * 8'000u));
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, y), false, 0u));

    Require(grid.Tick(host, tickMs + 100u), "a fling asks for the next frame");
    const double early = GridOffsetDip(grid);
    Require(early > atLift + 50.0, "100 ms after a 1000 DIP/s release the content has moved on");
    static_cast<void>(grid.Tick(host, tickMs + 10'000u));
    const double rested = GridOffsetDip(grid);
    // x(inf) = x0 + v0 * tau = 80 + 1000 * 0.325; the stop at 10 DIP/s leaves at most 10 * 0.325 short.
    Require(rested > atLift + 300.0 && rested <= atLift + 325.0 + 1e-6, std::format("the fling travels v0 * tau (observed {:.3f})", rested - atLift).c_str());
    Require(! grid.Tick(host, tickMs + 10'016u) && GridOffsetDip(grid) == rested, "at rest a tick moves nothing and asks for no frame");
}

namespace
{
// A 1000 DIP/s upward touch release on the fixture's grid (as in the fling test above); returns with the fling in flight at
// `tickMs`, the host's animation clock.
void StartGridFling(WheelGridFixture& fixture, uint64_t& tickMs, uint32_t contactId)
{
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    float y                = 250.0f;
    const uint64_t baseUs  = tickMs * 1'000u;
    SetTestContact(host, DxUi::PointerDevice::Touch, contactId, baseUs);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, y), false, 0u));
    host.CaptureMouse(&grid); // as the host captures a handled press
    for (uint64_t sample = 1u; sample <= 12u; ++sample)
    {
        y -= 8.0f;
        tickMs += 8u;
        host.DebugSetAnimationClockForTest(tickMs);
        SetTestContact(host, DxUi::PointerDevice::Touch, contactId, baseUs + (sample * 8'000u));
        static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, y), 0u));
    }
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, y), false, 0u));
    host.ReleaseMouseCapture();
    tickMs += 16u;
    host.DebugSetAnimationClockForTest(tickMs);
    static_cast<void>(grid.Tick(host, tickMs));
}
} // namespace

// W5.7 review M3 and L3: a press that stops a moving list activates nothing. A tap during a fling stops it where it is drawn
// and selects no row; a mouse press stops it too (the list does not slide on under the pointer).
void TestGridPressThatStopsAFlingActivatesNothing()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });

    StartGridFling(fixture, tickMs, 3u);
    const double caught = GridOffsetDip(grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 4u, (tickMs * 1'000u) + 1u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    Require(GridOffsetDip(grid) == caught, "a contact catches the fling where it is drawn");
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    Require(! grid.GetPrimarySelectedRow().has_value(), "W5.7 review M3: the tap that stopped the fling selects nothing");
    Require(! grid.Tick(host, tickMs + 100u) && GridOffsetDip(grid) == caught, "and the list rests where it was caught");

    tickMs += 200u;
    host.DebugSetAnimationClockForTest(tickMs);
    StartGridFling(fixture, tickMs, 5u);
    const double stopped = GridOffsetDip(grid);
    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    Require(! grid.Tick(host, tickMs + 100u) && GridOffsetDip(grid) == stopped, "W5.7 review L3: a mouse press stops the fling");
}

// W5.7 review M2: a contact that goes down during a bounce catches the content where it is, overscroll included, and a pan
// from there continues through the rubber band's inverse (no snap to the edge).
void TestGridContactCatchesABounceWhereItIs()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });

    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(&grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'100'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 110.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'200'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 210.0f), 0u));
    Require(GridOffsetDip(grid) < 0.0, "a pan down at the top overscrolls through the rubber band");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'400'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 210.0f), false, 0u));
    host.ReleaseMouseCapture();
    tickMs += 50u;
    host.DebugSetAnimationClockForTest(tickMs);
    Require(grid.Tick(host, tickMs), "the release springs back");
    const double bouncing = GridOffsetDip(grid);
    Require(bouncing < 0.0, "50 ms into the spring back the content is still overscrolled");

    SetTestContact(host, DxUi::PointerDevice::Touch, 6u, 2'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(&grid);
    Require(GridOffsetDip(grid) == bouncing, "W5.7 review M2: a contact catches the bounce where it is, without a snap to the edge");
    SetTestContact(host, DxUi::PointerDevice::Touch, 6u, 2'010'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 90.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 6u, 2'020'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 89.0f), 0u));
    Require(GridOffsetDip(grid) > bouncing && GridOffsetDip(grid) < 0.0, "and a pan from there continues from the overscroll");
    SetTestContact(host, DxUi::PointerDevice::Touch, 6u, 2'030'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 89.0f), false, 0u));
    host.ReleaseMouseCapture();
    static_cast<void>(grid.Tick(host, tickMs + 60'000u));
    Require(GridOffsetDip(grid) == 0.0, "the release springs back to the edge");
}

// W5.7 review M1: a key during a touch pan ends the pan properly: the list rests inside its range and the next notch
// animates again.
void TestGridKeyDuringAPanEndsIt()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });
    Require(grid.RequestSelectRow(0u, 0u), "row 0 is selected and focused");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(&grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'010'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 110.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'020'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 160.0f), 0u));
    Require(GridOffsetDip(grid) < 0.0, "the pan overscrolls at the top");
    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    static_cast<void>(grid.OnKeyDown(host, VK_DOWN, 0u));
    Require(GridOffsetDip(grid) >= 0.0, "W5.7 review M1: a key ends the pan inside the range");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'030'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 160.0f), false, 0u));
    host.ReleaseMouseCapture();
    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    Require(grid.OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -120.0f, 0u), "a notch after it is handled");
    Require(grid.Tick(host, host.GetAnimationTickMs() + 16u), "W5.7 review M1: and springs again (the axis left the pan)");
}

// W5.7 review H2: a grid whose pan lost its capture without a capture-loss callback takes the next press: the stale pan is
// dropped and the list rests inside its range. (Taking the grid out of the tree is not such a case: Panel::TakeChild cancels
// the capture with OnCaptureLost while the grid is still attached, which ends the pan; the first half checks that, and a
// hidden or disabled grid is told too.) The silent case left is a capture ended by another party, here
// ControlHost::ReleaseMouseCapture called while the grid pans.
void TestGridDetachedMidPanTakesTheNextPress()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid* grid       = fixture.grid;
    EnableMotionForTest(host);
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'000'000u);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'010'000u);
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, 110.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'020'000u);
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, 160.0f), 0u));
    Require(GridOffsetDip(*grid) < 0.0, "the pan overscrolls at the top");
    std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(host.GetRoot())->TakeChild(0u);
    Require(taken.get() == grid && host.GetCapturedControl() == nullptr, "the grid leaves the tree mid-pan; the host forgets its capture");
    host.SetRoot(std::move(taken));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(20.0f, 32.0f + 24.0f + 12.0f), false, 0u));
    static_cast<void>(grid->OnMouseUp(host, D2D1::Point2F(20.0f, 32.0f + 24.0f + 12.0f), false, 0u));
    Require(GridOffsetDip(*grid) == 0.0, "a grid taken out mid-pan heard its capture lost: the pan ended inside the range");
    Require(grid->GetPrimarySelectedRow().value_or(99u) == 1u, "and the mouse press selects the row under it");

    SetTestContact(host, DxUi::PointerDevice::Touch, 4u, 2'000'000u);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 4u, 2'010'000u);
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, 110.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 4u, 2'020'000u);
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, 160.0f), 0u));
    Require(GridOffsetDip(*grid) < 0.0, "a second pan overscrolls at the top");
    host.ReleaseMouseCapture(); // another party ends the capture without telling the grid
    host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(20.0f, 32.0f + 48.0f + 12.0f), false, 0u));
    static_cast<void>(grid->OnMouseUp(host, D2D1::Point2F(20.0f, 32.0f + 48.0f + 12.0f), false, 0u));
    Require(GridOffsetDip(*grid) == 0.0, "W5.7 review H2: the stale pan is dropped and the list rests inside its range");
    Require(grid->GetPrimarySelectedRow().value_or(99u) == 2u, "W5.7 review H2: and the mouse press selects the row under it");
}

// W5.7 review M5: no narrowing to float before a row is chosen. One DIP before the boundary of row 800000 (past 2^24 DIP)
// row 799999 still shows its last DIP.
void TestGridKeepsTheRowAtAFarBoundary()
{
    DxUi::WindowHost host;
    MultiRowGridModel model{1'000'000u};
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid->DebugSetVerticalScrollOffset((800'000.0 * 24.0) - 1.0);
    const std::optional<D2D1_RECT_F> row = grid->GetVisibleRowRect(799'999u);
    Require(row.has_value(), "W5.7 review M5: row 799999 keeps its last DIP on screen at offset 800000 * 24 - 1");
    const std::optional<D2D1_RECT_F> next = grid->GetVisibleRowRect(800'000u);
    Require(next.has_value() && next->top == 33.0f, "and row 800000 starts 1 DIP below the body's top");
}

// W5.7 review point 13: a contact that leaves the slop sideways (the grid pans only vertically) is no tap: nothing is
// selected at its release, and nothing scrolls.
void TestGridSidewaysSwipeIsNoTap()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 150.0f), false, 0u));
    host.CaptureMouse(&grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'010'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(80.0f, 151.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 7u, 1'020'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(80.0f, 151.0f), false, 0u));
    host.ReleaseMouseCapture();
    Require(! grid.GetPrimarySelectedRow().has_value(), "W5.7 review point 13: a sideways swipe selects nothing at its release");
    Require(GridOffsetDip(grid) == 0.0, "and scrolls nothing");
}

// W5.7 review L2: once a pan takes the gesture the rows move under the contact, so the grid drops its hovered row and its
// tooltip there.
namespace
{
class TooltipRowsGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 80u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Name";
        column.widthDip = 180.0f;
        return column;
    }
    void GetCellData(size_t rowIndex, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        outCell.kind        = DxUi::GridCellKind::Text;
        outCell.text        = std::format(L"Row {:02}", rowIndex);
        outCell.tooltipText = std::format(L"Tooltip of row {:02}", rowIndex);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 80u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};
} // namespace

void TestGridPanTakeoverDropsHoverAndTooltip()
{
    DxUi::WindowHost host;
    TooltipRowsGridModel model;
    auto root        = std::make_unique<DxUi::Panel>();
    DxUi::Grid& grid = *root->AddChild<DxUi::Grid>();
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);
    grid.SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    const auto restore = wil::scope_exit([&] { host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse); });

    SetTestContact(host, DxUi::PointerDevice::Mouse, 0u, 1'000'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 92.0f), 0u));
    Require(grid.DebugGetHoveredRow() == std::optional<size_t>(2u) && host.HasTooltip(), "the mouse hovers row 2 and shows its tooltip");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'010'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 92.0f), false, 0u));
    host.CaptureMouse(&grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'020'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 72.0f), 0u));
    Require(! grid.DebugGetHoveredRow().has_value() && ! host.HasTooltip(), "W5.7 review L2: the pan takeover drops the hovered row and the tooltip");
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'030'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 72.0f), false, 0u));
    host.ReleaseMouseCapture();
}

// W5.7 review (a): a notch springs over frames the HOST schedules. In flight the body shows a row cut at each edge (eleven
// rows in a body of ten); at rest the grid stands on the notch's row boundary with ten rows, and the host asks for nothing.
void TestGridWheelSpringRunsOnTheHostsFrames()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    ApplyWheelScrollLinesForTest(host, 3u);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        ApplyWheelScrollLinesForTest(host, std::nullopt);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    Require(grid.GetVisibleWorkMetrics().visibleRowCount == 10u, "at rest at the top the body shows ten whole rows");
    Require(grid.OnMouseWheel(host, D2D1::Point2F(20.0f, 80.0f), -static_cast<float>(WHEEL_DELTA), 0u), "a notch is handled");
    Require(GridOffsetDip(grid) < 72.0, "the notch does not land at once");
    bool sawInFlight = false;
    bool asking      = true;
    int frames       = 0;
    for (; frames < 200 && asking; ++frames)
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        asking              = host.DebugAnimationTickForTest(tickMs);
        const double offset = GridOffsetDip(grid);
        if (asking && offset > 0.0 && offset < 72.0 && std::fmod(offset, 24.0) != 0.0)
        {
            const uint64_t rows = grid.GetVisibleWorkMetrics().visibleRowCount;
            Require(rows == 11u, std::format("in flight at {:.3f} DIP the body shows eleven rows (observed {})", offset, rows).c_str());
            sawInFlight = true;
        }
    }
    Require(sawInFlight && frames > 2, std::format("the host's frames show the spring in flight ({} frames)", frames).c_str());
    Require(! asking && GridOffsetDip(grid) == 72.0, std::format("the spring lands on three rows (observed {:.3f})", GridOffsetDip(grid)).c_str());
    Require(grid.GetVisibleWorkMetrics().visibleRowCount == 10u, "at rest the body shows ten whole rows again");
}

// W5.7 review L9: a fling frame on a grouped grid of 10,000 groups walks no group. The scroll extent (aligned to a visible
// item's boundary) depends only on the groups, the rows, the row and header heights and the viewport, so it is computed once
// and kept until one of those changes; a frame then costs the same with ten groups or ten thousand.
void TestGroupedGridFlingFrameWalksNoGroup()
{
    DxUi::WindowHost host;
    GroupedGridModel model{30'000u};
    std::vector<GroupedGridModel::Group> groups;
    groups.reserve(10'000u);
    for (size_t group = 0u; group < 10'000u; ++group)
        groups.push_back({.stableId = 1'000u + group, .title = L"Group", .startRowIndex = group * 3u, .rowCount = 3u, .collapsed = (group % 7u) == 3u});
    model.SetGroups(std::move(groups));
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 272.0f));
    EnableMotionForTest(host);
    uint64_t tickMs = 1'000u;
    host.DebugSetAnimationClockForTest(tickMs);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });

    // A 1000 DIP/s upward release, as in TestGridTouchFlingDecaysAndRestsWithoutFrames.
    float y               = 250.0f;
    const uint64_t baseUs = tickMs * 1'000u;
    SetTestContact(host, DxUi::PointerDevice::Touch, 4u, baseUs);
    static_cast<void>(grid->OnMouseDown(host, D2D1::Point2F(20.0f, y), false, 0u));
    host.CaptureMouse(grid);
    for (uint64_t sample = 1u; sample <= 12u; ++sample)
    {
        y -= 8.0f;
        tickMs += 8u;
        host.DebugSetAnimationClockForTest(tickMs);
        SetTestContact(host, DxUi::PointerDevice::Touch, 4u, baseUs + (sample * 8'000u));
        static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, y), 0u));
    }
    static_cast<void>(grid->OnMouseUp(host, D2D1::Point2F(20.0f, y), false, 0u));
    host.ReleaseMouseCapture();
    const double atLift = GridOffsetDip(*grid);

#if DXUI_ENABLE_DIAGNOSTICS
    // The suite verifies every cached path against its uncached computation (a whole walk and group collection each): the
    // frames are measured as an application runs them, without it.
    const DxUi::Grid::DataPathVerification verification = DxUi::Grid::DebugGetDataPathVerification();
    DxUi::Grid::DebugSetDataPathVerification(DxUi::Grid::DataPathVerification::Off);
    const auto restoreVerification = wil::scope_exit([verification] { DxUi::Grid::DebugSetDataPathVerification(verification); });
#endif
    constexpr int kFrames = 20;
    uint64_t walks        = 0u;
    uint64_t rebuilds     = 0u;
    uint64_t mostVisited  = 0u;
    double elapsedUs      = 0.0;
    for (int frame = 0; frame < kFrames; ++frame)
    {
        tickMs += 16u;
        host.DebugSetAnimationClockForTest(tickMs);
        const DxUi::Detail::WorkCounterScope work;
        const auto started = std::chrono::steady_clock::now();
        static_cast<void>(grid->Tick(host, tickMs));
        elapsedUs += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
        walks += work.Delta().lists.gridGroupWalks;
        rebuilds += work.Delta().lists.gridGroupLayoutRebuilds + work.Delta().lists.gridCollectOrderedGroups;

        // W5.7 re-review L-h: the frame's walk of the visible body (paint and the visible-work metrics run the same one)
        // steps through the groups in view plus a constant, not every group above them.
        const DxUi::Detail::WorkCounterScope bodyWork;
        static_cast<void>(grid->GetVisibleWorkMetrics());
        mostVisited = std::max(mostVisited, bodyWork.Delta().lists.gridGroupsVisited);
    }
    // 272 DIP less a 32 DIP header shows at most eleven 24 DIP items, so at most eleven groups; two more for the edges.
    Require(mostVisited <= 13u,
            std::format("W5.7 re-review L-h: a fling frame's body walk visits the groups in view (most {} of 10,000 groups)", mostVisited).c_str());
    std::cout << std::format(
        "W5.7 L9 grouped fling (10,000 groups): {:.2f} group walks, {:.2f} group collections and {:.1f} us per Grid::Tick frame over {} frames\n",
        static_cast<double>(walks) / kFrames,
        static_cast<double>(rebuilds) / kFrames,
        elapsedUs / kFrames,
        kFrames);
    Require(GridOffsetDip(*grid) > atLift + 100.0, "the grid flings on over the measured frames");
    Require(walks == 0u, std::format("W5.7 review L9: a fling frame walks no group ({} walks over {} frames)", walks, kFrames).c_str());

    // W5.7 review of round four, L2: deep in the list (near group 5,000 of 10,000) the body walk still starts at the first group
    // in view, found by its binary search, not at group 0: the same bound holds there.
    grid->DebugSetVerticalScrollOffset(468'000.0);
    static_cast<void>(grid->Tick(host, tickMs + 16u));
    {
        const DxUi::Detail::WorkCounterScope deepWork;
        static_cast<void>(grid->GetVisibleWorkMetrics());
        const uint64_t deepVisited = deepWork.Delta().lists.gridGroupsVisited;
        Require(GridOffsetDip(*grid) > 400'000.0 && deepVisited <= 13u,
                std::format("W5.7 review L2: deep in the list (offset {:.1f}) the body walk visits the groups in view (most {} of 10,000 groups)",
                            GridOffsetDip(*grid),
                            deepVisited)
                    .c_str());
    }

    // What the extent depends on still reaches it: collapsing every group shortens it at once.
    model.SetGroups({{.stableId = 1u, .title = L"All", .startRowIndex = 0u, .rowCount = 30'000u, .collapsed = true}});
    grid->NotifyDataChanged();
    static_cast<void>(grid->Tick(host, tickMs + 60'000u));
    Require(GridOffsetDip(*grid) == 0.0, "a model change that leaves nothing to scroll lands the grid at its top");
}

// W5.7 review M7: what the application reads of a grid (its visible-work metrics) stays inside the range while a pan shows
// an overscroll; only the picture is displaced (row 0 is drawn below the header).
void TestGridReportsNoOverscroll()
{
    WheelGridFixture fixture;
    DxUi::WindowHost& host = fixture.host;
    DxUi::Grid& grid       = *fixture.grid;
    EnableMotionForTest(host);
    host.DebugSetAnimationClockForTest(1'000u);
    const auto restore = wil::scope_exit([&]
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
        host.DebugSetPointerDevice(DxUi::PointerDevice::Mouse);
    });
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'000'000u);
    static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(20.0f, 100.0f), false, 0u));
    host.CaptureMouse(&grid);
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'010'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 110.0f), 0u));
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'020'000u);
    static_cast<void>(grid.OnMouseMove(host, D2D1::Point2F(20.0f, 160.0f), 0u));
    const std::optional<D2D1_RECT_F> first = grid.GetVisibleRowRect(0u);
    Require(first.has_value() && first->top > 32.0f, "the pan down at the top shows an overscroll: row 0 is drawn below the header");
    const DxUi::GridVisibleWorkMetrics metrics = grid.GetVisibleWorkMetrics();
    Require(metrics.verticalScrollOffsetDip == 0.0 && metrics.verticalScrollDip == 0.0f,
            std::format("W5.7 review M7: the grid reports offset 0 during the overscroll (observed {:.3f})", metrics.verticalScrollOffsetDip).c_str());
    SetTestContact(host, DxUi::PointerDevice::Touch, 3u, 1'030'000u);
    static_cast<void>(grid.OnMouseUp(host, D2D1::Point2F(20.0f, 160.0f), false, 0u));
    host.ReleaseMouseCapture();
}

// W5.7 review M8: the full-precision offset was appended to GridVisibleWorkMetrics, so positional initialisation of the
// fields before it keeps its meaning.
void TestGridVisibleWorkMetricsKeepTheirOrder()
{
    const DxUi::GridVisibleWorkMetrics metrics{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9.0f, 10.0f, true, true};
    Require(metrics.hasVerticalScrollbar && metrics.hasHorizontalScrollbar && metrics.verticalScrollOffsetDip == 0.0,
            "W5.7 review M8: the two scroll bar flags still follow the float offsets; the double offset comes last");
}

// Ctrl+Shift+click follows the Windows list convention: it adds the visible rows from the anchor to the clicked row to
// the selection, skips the rows of collapsed groups and keeps the anchor.
void TestGridCtrlShiftClickAddsTheAnchorRangeToTheSelection()
{
    using namespace DxUi;

    const auto selectedRows = [](const Grid& grid)
    {
        std::vector<uint64_t> rows(grid.GetSelectionModel().GetOrderedSelection().begin(), grid.GetSelectionModel().GetOrderedSelection().end());
        std::ranges::sort(rows);
        return rows;
    };
    const auto click = [](WindowHost& host, Grid& grid, size_t row, UINT modifiers)
    {
        const std::optional<D2D1_RECT_F> rect = grid.GetVisibleCellRect(row, 0u);
        Require(rect.has_value(), "the row to click is on screen");
        const D2D1_POINT_2F point = D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
        Require(grid.OnMouseDown(host, point, false, modifiers), "the grid handles the press on the row");
        static_cast<void>(grid.OnMouseUp(host, point, false, modifiers));
    };

    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 480.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        MultiRowGridModel model(30u);
        grid->SetModel(&model);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 480.0f));

        click(host, *grid, 2u, MK_CONTROL);
        click(host, *grid, 10u, MK_CONTROL);
        Require(selectedRows(*grid) == std::vector<uint64_t>{2u, 10u}, "Ctrl+click selects rows 2 and 10");
        click(host, *grid, 14u, MK_CONTROL | MK_SHIFT);
        Require(selectedRows(*grid) == std::vector<uint64_t>{2u, 10u, 11u, 12u, 13u, 14u}, "Ctrl+Shift+click on row 14 selects {2, 10-14}");
        Require(grid->GetSelectionModel().GetAnchor() == std::optional<uint64_t>(10u), "Ctrl+Shift+click keeps the anchor");
        Require(grid->GetFocusedRowId() == std::optional<uint64_t>(14u) && grid->GetPrimarySelectedRow() == std::optional<size_t>(14u),
                "the clicked row is focused and primary");

        // From the same anchor, a range that ends above it adds rows 6-9 and keeps every row already selected.
        click(host, *grid, 6u, MK_CONTROL | MK_SHIFT);
        Require(selectedRows(*grid) == std::vector<uint64_t>{2u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u},
                "a second Ctrl+Shift+click adds the range above the anchor");
        Require(grid->GetSelectionModel().GetAnchor() == std::optional<uint64_t>(10u), "the anchor stays through a second Ctrl+Shift+click");

        // Shift+click alone still replaces the selection with the range.
        click(host, *grid, 12u, MK_SHIFT);
        Require(selectedRows(*grid) == std::vector<uint64_t>{10u, 11u, 12u}, "Shift+click still replaces the selection with the anchor range");
    }

    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 480.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        GroupedGridModel model(30u);
        model.SetGroups({
            GroupedGridModel::Group{.stableId = 100u, .title = L"First", .startRowIndex = 0u, .rowCount = 10u},
            GroupedGridModel::Group{.stableId = 200u, .title = L"Collapsed", .startRowIndex = 10u, .rowCount = 5u, .collapsed = true},
            GroupedGridModel::Group{.stableId = 300u, .title = L"Last", .startRowIndex = 15u, .rowCount = 15u},
        });
        grid->SetModel(&model);
        host.SetRoot(std::move(root));
        host.GetRoot()->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 480.0f));

        click(host, *grid, 1u, 0u);
        click(host, *grid, 5u, MK_CONTROL);
        click(host, *grid, 17u, MK_CONTROL | MK_SHIFT);
        Require(selectedRows(*grid) == std::vector<uint64_t>{1u, 5u, 6u, 7u, 8u, 9u, 15u, 16u, 17u},
                "Ctrl+Shift+click adds the visible range and skips the rows of a collapsed group");
        Require(grid->GetSelectionModel().GetAnchor() == std::optional<uint64_t>(5u), "the anchor stays across a collapsed group");
    }
}

void TestGroupedGridLongRunScrollKeepsVisibleRowRects()
{
    using namespace DxUi;

    class WideGroupedGridModel final : public IGridModel
    {
    public:
        [[nodiscard]] size_t GetRowCount() const noexcept override
        {
            return 80u;
        }

        [[nodiscard]] size_t GetColumnCount() const noexcept override
        {
            return 2u;
        }

        [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
        {
            return GridColumnDesc{
                .id          = columnIndex == 0u ? L"command" : L"key",
                .title       = columnIndex == 0u ? L"Command" : L"Key",
                .widthDip    = columnIndex == 0u ? 460.0f : 220.0f,
                .minWidthDip = columnIndex == 0u ? 260.0f : 140.0f,
            };
        }

        void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
        {
            outCell.kind = GridCellKind::Text;
            outCell.text = std::format(L"R{}C{}", rowIndex, columnIndex);
        }

        [[nodiscard]] size_t GetGroupCount() const noexcept override
        {
            return 2u;
        }

        [[nodiscard]] GridGroupDesc GetGroup(size_t groupIndex) const override
        {
            return groupIndex == 0u ? GridGroupDesc{.stableId = 10u, .title = L"Function Bar", .startRowIndex = 0u, .rowCount = 12u}
                                    : GridGroupDesc{.stableId = 20u, .title = L"Folder View", .startRowIndex = 12u, .rowCount = 68u};
        }

        [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
        {
            if (rowId >= GetRowCount())
            {
                return std::nullopt;
            }

            return static_cast<size_t>(rowId);
        }
    };

    WideGroupedGridModel model;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(16.0f, 96.0f, 544.0f, 604.0f));
    grid->SetHeaderHeightDip(30.0f);
    grid->SetRowHeightDip(48.0f);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 560.0f, 620.0f));

    ThemePalette compactTheme = MakeDefaultThemePalette(true);
    compactTheme.density      = Density::Compact;
    host.SetTheme(compactTheme);

    const GridVisibleWorkMetrics initialMetrics = grid->GetVisibleWorkMetrics();
    Require(initialMetrics.visibleRowCount > 0u, "wide grouped grid starts with visible rows");
    Require(initialMetrics.visibleColumnCount == 2u, "wide grouped grid starts with both columns partly visible");
    Require(initialMetrics.hasVerticalScrollbar, "wide grouped grid starts with a vertical scrollbar");
    Require(initialMetrics.hasHorizontalScrollbar, "wide grouped grid starts with a horizontal scrollbar");

    grid->DebugSetScrollOffsets(2761.76f, 0.0f);
    const std::optional<size_t> boundaryFirstVisibleRow = grid->GetVisibleRowAt(0u);
    Require(boundaryFirstVisibleRow.has_value(), "wide grouped grid exposes a first visible row at a density-scaled row boundary");
    const std::optional<D2D1_RECT_F> boundaryRowRect = boundaryFirstVisibleRow ? grid->GetVisibleRowRect(boundaryFirstVisibleRow.value()) : std::nullopt;
    Require(boundaryRowRect.has_value(), "wide grouped grid skips zero-height rows at a density-scaled row boundary");
    if (boundaryRowRect.has_value())
    {
        RequireRectHasArea(boundaryRowRect.value(), "wide grouped grid boundary first visible row rect has area");
    }
    const std::optional<D2D1_RECT_F> boundaryKeyCellRect =
        boundaryFirstVisibleRow ? grid->GetVisibleCellRect(boundaryFirstVisibleRow.value(), 1u) : std::nullopt;
    Require(boundaryKeyCellRect.has_value(), "wide grouped grid keeps boundary first visible key-cell rect visible");
    if (boundaryKeyCellRect.has_value())
    {
        RequireRectHasArea(boundaryKeyCellRect.value(), "wide grouped grid boundary first visible key-cell rect has area");
    }
    grid->DebugSetScrollOffsets(0.0f, 0.0f);

    Require(grid->OnMouseWheel(host, D2D1::Point2F(0.0f, 0.0f), -static_cast<float>(WHEEL_DELTA), 0u), "wide grouped grid handles overlap probe wheel scroll");
    bool reachedScrollEdge = false;
    for (size_t chunk = 0u; chunk < 8u; ++chunk)
    {
        for (size_t detent = 0u; detent < 12u; ++detent)
        {
            if (! reachedScrollEdge)
            {
                reachedScrollEdge = ! grid->OnMouseWheel(host, D2D1::Point2F(0.0f, 0.0f), -static_cast<float>(WHEEL_DELTA), 0u);
            }
        }
        SettleScrollMotionForTest(host, *grid);

        const GridVisibleWorkMetrics metrics = grid->GetVisibleWorkMetrics();
        Require(metrics.visibleRowCount > 0u, "wide grouped grid keeps bounded visible rows after wheel chunks");
        Require(metrics.visibleRowCount <= initialMetrics.visibleRowCount + 1u, "wide grouped grid keeps visible row work bounded after wheel chunks");
        Require(metrics.visibleColumnCount == initialMetrics.visibleColumnCount, "wide grouped grid keeps visible column work stable after wheel chunks");

        const std::optional<size_t> firstVisibleRow = grid->GetVisibleRowAt(0u);
        Require(firstVisibleRow.has_value(), "wide grouped grid exposes a first visible row after wheel chunks");
        const std::optional<D2D1_RECT_F> rowRect = firstVisibleRow ? grid->GetVisibleRowRect(firstVisibleRow.value()) : std::nullopt;
        Require(rowRect.has_value(), "wide grouped grid exposes a non-empty first visible row rect after wheel chunks");
        if (rowRect.has_value())
        {
            RequireRectHasArea(rowRect.value(), "wide grouped grid first visible row rect has area after wheel chunks");
            const std::optional<D2D1_RECT_F> headerRect = grid->GetVisibleColumnHeaderRect(0u);
            Require(headerRect.has_value(), "wide grouped grid exposes a visible header rect after wheel chunks");
            if (headerRect.has_value())
            {
                Require(rowRect->top >= headerRect->bottom - 0.5f, "wide grouped grid first visible row stays below the sticky header after wheel chunks");
            }
        }

        const std::optional<D2D1_RECT_F> keyCellRect = firstVisibleRow ? grid->GetVisibleCellRect(firstVisibleRow.value(), 1u) : std::nullopt;
        Require(keyCellRect.has_value(), "wide grouped grid exposes a non-empty first visible key-cell rect after wheel chunks");
        if (keyCellRect.has_value())
        {
            RequireRectHasArea(keyCellRect.value(), "wide grouped grid first visible key-cell rect has area after wheel chunks");
        }
    }
}

void TestScrollPanelForwardsCapturedChildGridScrollbarDrag()
{
    using namespace DxUi;

    WindowHost host;
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    scroll->SetContentHeight(160.0f);
    auto* grid = scroll->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    grid->SetHeaderHeightDip(24.0f);
    grid->SetRowHeightDip(24.0f);

    LargeGridModel model(200u, 1u, 180.0f);
    grid->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    const ThemePalette theme       = MakeDefaultThemePalette(true);
    GridScrollbarVisualState state = grid->DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "scroll-panel child grid exposes a vertical scrollbar");
    RequireRectHasArea(state.verticalThumbRect, "scroll-panel child grid exposes a visible scrollbar thumb");

    const LONG thumbX = static_cast<LONG>(std::lround((state.verticalThumbRect.left + state.verticalThumbRect.right) * 0.5f));
    const LONG thumbY = static_cast<LONG>(std::lround((state.verticalThumbRect.top + state.verticalThumbRect.bottom) * 0.5f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(thumbX, thumbY), handled));
    Require(handled, "scroll-panel child grid handles scrollbar thumb mouse-down");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(thumbX, 220), handled));
    Require(handled, "scroll-panel forwards captured child scrollbar mouse-move outside the viewport");
    Require(grid->GetVisibleWorkMetrics().verticalScrollDip > 0.5f, "scroll-panel child grid scrollbar thumb drag moves the vertical scroll offset");

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(thumbX, 220), handled));
    Require(handled, "scroll-panel child grid handles scrollbar thumb mouse-up");
    state = grid->DebugGetScrollbarVisualState(theme);
    Require(! state.verticalThumbDragging, "scroll-panel child grid clears scrollbar drag state on mouse-up");
}

void TestGridScrollbarThumbGutterDragThroughWindowHost()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    grid->SetHeaderHeightDip(24.0f);
    grid->SetRowHeightDip(24.0f);

    LargeGridModel model(200u, 1u, 180.0f);
    grid->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    const ThemePalette theme             = MakeDefaultThemePalette(true);
    const GridScrollbarVisualState state = grid->DebugGetScrollbarVisualState(theme);
    Require(state.hasVerticalScrollbar, "grid exposes a vertical scrollbar for thumb gutter drag");
    RequireRectHasArea(state.verticalThumbRect, "grid exposes a visible vertical scrollbar thumb for gutter drag");

    const LONG gutterX = static_cast<LONG>(std::floor(state.verticalTrackRect.left + 1.0f));
    const LONG thumbY  = static_cast<LONG>(std::lround((state.verticalThumbRect.top + state.verticalThumbRect.bottom) * 0.5f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(gutterX, thumbY), handled));
    Require(handled, "grid handles scrollbar thumb gutter mouse-down as a drag");

    static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(gutterX, thumbY + 48), handled));
    Require(handled, "grid handles captured scrollbar thumb gutter mouse-move");
    Require(grid->GetVisibleWorkMetrics().verticalScrollDip > 0.5f, "grid thumb gutter drag moves the vertical scroll offset");

    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0, MAKELPARAM(gutterX, thumbY + 48), handled));
    Require(handled, "grid handles captured scrollbar thumb gutter mouse-up");
}

void TestGroupedGridLayoutOffsetsRowsBelowHeaders()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });
    grid.SetModel(&model);

    const GridCellLayoutMetrics row0Metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    const GridCellLayoutMetrics row2Metrics = grid.GetCellLayoutMetrics(host, 2u, 0u);
    const GridCellLayoutMetrics row3Metrics = grid.GetCellLayoutMetrics(host, 3u, 0u);

    RequireFloatNear(row0Metrics.cellRect.top, 60.0f, 0.5f, "grouped grid first row begins below the first group header");
    RequireFloatNear(row2Metrics.cellRect.top, 108.0f, 0.5f, "grouped grid ungrouped row keeps prior group header offset");
    RequireFloatNear(row3Metrics.cellRect.top - row2Metrics.cellRect.top, 52.0f, 0.5f, "grouped grid inserts a header gap before the next group");
}

void TestHeaderlessGridStartsFirstRowAtTopEdge()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(0.0f);

    MultiRowGridModel model(3u);
    grid.SetModel(&model);

    const GridCellLayoutMetrics row0Metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    const GridCellLayoutMetrics row1Metrics = grid.GetCellLayoutMetrics(host, 1u, 0u);
    RequireFloatNear(row0Metrics.cellRect.top, 0.0f, 0.5f, "headerless grid first row starts at the top edge");
    RequireFloatNear(row1Metrics.cellRect.top - row0Metrics.cellRect.top, 24.0f, 0.5f, "headerless grid still spaces rows by row height");
}

void TestGroupedGridHeaderClickDoesNotSelectRows()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    RecordingGridDelegate delegate;
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0), "grouped grid group-header click is handled");
    Require(grid->GetSelectionModel().GetCount() == 0u, "grouped grid group-header click does not select any row");
    Require(delegate.selectionChangedCount == 0u, "grouped grid group-header click does not notify row selection changes");
}

void TestGroupedGridHeaderRightClickDoesNotDispatchRowContextMenu()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    RecordingGridDelegate delegate;
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), true, 0), "grouped grid group-header right-click is handled");
    Require(delegate.contextMenuCount == 0u, "grouped grid group-header right-click does not dispatch a row context menu");
    Require(grid->GetSelectionModel().GetCount() == 0u, "grouped grid group-header right-click does not synthesize row selection");
}

void TestGroupedGridCollapsedGroupsHideRowsFromVisibleWork()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 220.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(32.0f);
    static_cast<Panel*>(root.get())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 220.0f));

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u, .collapsed = true},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });
    grid->SetModel(&model);
    host.SetRoot(std::move(root));

    const GridVisibleWorkMetrics metrics = grid->GetVisibleWorkMetrics();
    Require(metrics.visibleRowCount == 4u, "collapsed grouped grid hides collapsed rows from visible-work row count");
    Require(metrics.visibleGroupHeaderCount == 2u, "collapsed grouped grid keeps group headers visible");
    Require(metrics.visibleCellCount == 4u, "collapsed grouped grid only counts fully visible row cells");
    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 68.0f), false, 0), "collapsed grouped grid keeps the first visible body row hit-testable");
    Require(grid->GetSelectionModel().GetOrderedSelection().front() == model.GetStableRowId(2u),
            "collapsed grouped grid keeps the ungrouped row after the collapsed section visible");

    host.SetFocusControl(grid);
    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_KEYDOWN, VK_END, 0, handled));
    Require(handled, "collapsed grouped grid handles keyboard navigation to the last visible row");
    Require(grid->GetSelectionModel().GetOrderedSelection().front() == model.GetStableRowId(5u),
            "collapsed grouped grid keeps trailing ungrouped rows visible after grouped sections");
}

void TestGroupedGridNotifyDataChangedRehomesSelectionWhenGroupCollapsesExternally()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(1u));

    Require(model.SetGroupCollapsed(10u, true), "grouped grid test model collapses the requested group externally");
    grid.NotifyDataChanged();

    Require(delegate.selectionChangedCount == 1u, "grouped grid data-change collapse notifies when selection moves");
    Require(grid.GetSelectionModel().GetCount() == 1u, "grouped grid data-change collapse keeps one visible row selected");
    Require(grid.GetSelectionModel().GetOrderedSelection().front() == model.GetStableRowId(2u),
            "grouped grid data-change collapse rehomes selection to the nearest visible row");
}

void TestGroupedGridMouseAndKeyboardCollapseReportReplacementFocus()
{
    using namespace DxUi;

    class FocusDelegate final : public CollapsibleGroupedGridDelegate
    {
    public:
        using CollapsibleGroupedGridDelegate::OnGridFocusedRowChanged;

        explicit FocusDelegate(GroupedGridModel& model) : CollapsibleGroupedGridDelegate(model)
        {
        }

        void OnGridFocusedRowChanged(Grid&, std::optional<uint64_t> rowId) override
        {
            ++focusChangeCount;
            lastFocusedRowId = rowId;
        }

        size_t focusChangeCount = 0u;
        std::optional<uint64_t> lastFocusedRowId;
    };

    const auto verify = [](std::string_view name, auto&& collapse)
    {
        GroupedGridModel model(6u);
        model.SetGroups({GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
                         GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u}});
        FocusDelegate delegate(model);
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        grid->SetFocusedRowId(model.GetStableRowId(1u));
        host.SetRoot(std::move(root));
        const auto detachBorrowedObjects = wil::scope_exit([&]() noexcept { host.SetRoot(nullptr); });

        Require(collapse(host, *grid), std::format("{}: collapse input is handled", name).c_str());
        Require(model.IsGroupCollapsed(10u), std::format("{}: input collapses the group containing current focus", name).c_str());
        Require(grid->GetFocusedRowId() == model.GetStableRowId(2u), std::format("{}: focus moves to the nearest visible row", name).c_str());
        Require(delegate.focusChangeCount == 1u && delegate.lastFocusedRowId == model.GetStableRowId(2u),
                std::format("{}: delegate receives the replacement focused row", name).c_str());
    };

    verify("Grid mouse group collapse", [](WindowHost& host, Grid& grid) { return grid.OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0u); });
    verify("Grid keyboard group collapse", [](WindowHost& host, Grid& grid) { return grid.OnKeyDown(host, VK_LEFT, 0u); });
}

void TestGroupedGridAllCollapsedKeyboardExpansion()
{
    using namespace DxUi;
    for (bool rtl : {false, true})
    {
        for (int key : {rtl ? VK_LEFT : VK_RIGHT, VK_RETURN, VK_SPACE})
        {
            GroupedGridModel model(4u);
            model.SetGroups({{10u, L"Drafts", 0u, 2u, true}, {20u, L"Published", 2u, 2u, true}});
            CollapsibleGroupedGridDelegate delegate(model);
            WindowHost host;
            auto root  = std::make_unique<Panel>();
            auto* grid = root->AddChild<Grid>();
            grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
            grid->SetFlowDirection(rtl ? FlowDirection::RightToLeft : FlowDirection::LeftToRight);
            grid->SetModel(&model);
            grid->SetDelegate(&delegate);
            host.SetRoot(std::move(root));
            const auto detachBorrowedObjects = wil::scope_exit([&]() noexcept { host.SetRoot(nullptr); });
            Require(grid->OnKeyDown(host, VK_HOME, 0u) && grid->OnKeyDown(host, VK_DOWN, 0u), "Home and Down reach the first collapsed header");
            Require(! grid->GetPrimarySelectedRow().has_value() && delegate.groupToggleCount == 0u,
                    "header navigation neither selects a hidden row nor expands");
            Require(! grid->OnKeyDown(host, 'Z', 0u), "unrelated keys remain unhandled with no visible rows");
            Require(grid->OnKeyDown(host, static_cast<UINT>(key), 0u), "the expand key, Enter and Space open an all-collapsed grid");
            Require(delegate.groupToggleCount == 1u && delegate.lastGroupStableId == 10u && ! delegate.lastGroupCollapsed,
                    "keyboard expansion requests the first header once");
            Require(! model.IsGroupCollapsed(10u) && model.IsGroupCollapsed(20u), "only the first group is expanded");
            Require(grid->GetVisibleRowCount() == 2u, "expanded rows become reachable");
        }
    }
}

void TestGroupedGridAllCollapsedExpansionCallbackMayRetireGrid()
{
    using namespace DxUi;
    class RetiringDelegate final : public RecordingGridDelegate
    {
    public:
        using RecordingGridDelegate::OnGridGroupToggled;
        explicit RetiringDelegate(WindowHost& host) : _host(&host)
        {
        }
        void OnGridGroupToggled(Grid&, uint64_t id, bool collapsed) override
        {
            RecordingGridDelegate::OnGridGroupToggled(id, collapsed);
            _host->SetRoot(std::make_unique<Panel>());
        }

    private:
        WindowHost* _host = nullptr;
    };
    GroupedGridModel model(2u);
    model.SetGroups({{10u, L"Drafts", 0u, 2u, true}});
    WindowHost host;
    RetiringDelegate delegate(host);
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    const auto lifetime = GetControlLifetimeToken(*grid);
    host.SetRoot(std::move(root));
    Require(grid->OnKeyDown(host, VK_RIGHT, 0u), "expansion remains handled when its callback retires the grid");
    Require(lifetime.expired() && delegate.groupToggleCount == 1u, "the retired grid is never revisited after the expansion callback");
}

void TestGroupedGridFocusCallbackMayRetireGridDuringMouseAndKeyboardCollapse()
{
    using namespace DxUi;

    class RetiringDelegate final : public CollapsibleGroupedGridDelegate
    {
    public:
        using CollapsibleGroupedGridDelegate::OnGridFocusedRowChanged;

        RetiringDelegate(GroupedGridModel& model, WindowHost& host) : CollapsibleGroupedGridDelegate(model), _host(&host)
        {
        }

        void OnGridFocusedRowChanged(Grid&, std::optional<uint64_t> rowId) override
        {
            ++focusChangeCount;
            replacementFocus = rowId;
            _host->SetRoot(std::make_unique<Panel>());
            invalidationsAfterRetirement = _host->DebugGetInvalidateCount();
        }

        size_t focusChangeCount = 0u;
        std::optional<uint64_t> replacementFocus;
        uint64_t invalidationsAfterRetirement = 0u;

    private:
        WindowHost* _host = nullptr;
    };

    const auto verify = [](std::string_view name, auto&& collapse)
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        GroupedGridModel model(6u);
        model.SetGroups({GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
                         GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u}});
        RetiringDelegate delegate(model, host);
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        grid->SetFocusedRowId(model.GetStableRowId(1u));
        host.SetRoot(std::move(root));
        const auto detachBorrowedObjects = wil::scope_exit([&]() noexcept { host.SetRoot(nullptr); });

        Require(collapse(host, *grid), std::format("{}: collapse input is handled", name).c_str());
        Require(model.IsGroupCollapsed(10u), std::format("{}: callback dispatches the group collapse", name).c_str());
        Require(delegate.focusChangeCount == 1u && delegate.replacementFocus == model.GetStableRowId(2u),
                std::format("{}: focus callback observed the nearest replacement row before retiring the grid", name).c_str());
        Require(host.GetRoot() != nullptr, std::format("{}: focus callback installed its replacement root", name).c_str());
        Require(host.DebugGetInvalidateCount() == delegate.invalidationsAfterRetirement,
                std::format("{}: retired grid performs no invalidation after the callback", name).c_str());
    };

    verify("Grid mouse collapse retirement", [](WindowHost& host, Grid& grid) { return grid.OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0u); });
    verify("Grid keyboard collapse retirement", [](WindowHost& host, Grid& grid) { return grid.OnKeyDown(host, VK_LEFT, 0u); });
}

void TestGroupedGridCaptureGroupLayoutReportsStableCollapsedState()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u, .collapsed = true},
    });

    grid.SetModel(&model);
    const auto layout = grid.CaptureGroupLayout();
    Require(layout.size() == 2u, "grouped grid capture returns one entry per visible group");
    Require(layout[0].groupStableId == 10u && ! layout[0].collapsed, "grouped grid capture preserves first group stable id and collapsed state");
    Require(layout[1].groupStableId == 20u && layout[1].collapsed, "grouped grid capture preserves second group stable id and collapsed state");
}

void TestGroupedGridApplyGroupLayoutRestoresCollapsedStateByStableId()
{
    using namespace DxUi;

    class FocusRecordingDelegate final : public CollapsibleGroupedGridDelegate
    {
    public:
        using CollapsibleGroupedGridDelegate::OnGridFocusedRowChanged;

        explicit FocusRecordingDelegate(GroupedGridModel& model) : CollapsibleGroupedGridDelegate(model)
        {
        }

        void OnGridFocusedRowChanged(Grid&, std::optional<uint64_t> rowId) override
        {
            ++focusChangedCount;
            lastFocusedRowId = rowId;
        }

        size_t focusChangedCount = 0u;
        std::optional<uint64_t> lastFocusedRowId;
    };

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u, .collapsed = true},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    FocusRecordingDelegate delegate(model);
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(3u));
    Require(! grid.GetFocusedRowId().has_value(), "the selected row is independent of Grid focus before reconciliation");

    const std::array layoutToApply{
        GridGroupLayoutEntry{.groupStableId = 20u, .collapsed = true},
        GridGroupLayoutEntry{.groupStableId = 999u, .collapsed = true},
        GridGroupLayoutEntry{.groupStableId = 10u, .collapsed = false},
    };
    grid.ApplyGroupLayout(layoutToApply);

    Require(delegate.groupToggleCount == 2u, "grouped grid apply layout toggles only the matching changed groups");
    Require(! model.IsGroupCollapsed(10u), "grouped grid apply layout expands the matched first group by stable id");
    Require(model.IsGroupCollapsed(20u), "grouped grid apply layout collapses the matched second group by stable id");
    Require(delegate.selectionChangedCount == 1u, "grouped grid apply layout notifies when collapse hides the selected row");
    Require(grid.GetSelectionModel().GetCount() == 1u, "grouped grid apply layout keeps one visible row selected");
    Require(grid.GetSelectionModel().GetOrderedSelection().front() == model.GetStableRowId(5u),
            "grouped grid apply layout rehomes selection to the first visible row after the collapsed group");
    Require(grid.GetFocusedRowId() == model.GetStableRowId(5u) && delegate.focusChangedCount == 1u && delegate.lastFocusedRowId == model.GetStableRowId(5u),
            "grouped grid apply layout reports the focus replacement after collapsing the focused group");

    const auto capturedLayout = grid.CaptureGroupLayout();
    Require(capturedLayout.size() == 2u, "grouped grid capture after apply still returns one entry per group");
    Require(capturedLayout[0].groupStableId == 10u && ! capturedLayout[0].collapsed,
            "grouped grid capture after apply reports the restored first-group collapse state");
    Require(capturedLayout[1].groupStableId == 20u && capturedLayout[1].collapsed,
            "grouped grid capture after apply reports the restored second-group collapse state");
}

void TestGroupedGridApplyGroupLayoutStopsWhenDelegateIsCleared()
{
    using namespace DxUi;

    struct ClearingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridGroupToggled;
        size_t calls = 0u;

        void OnGridGroupToggled(Grid& sender, uint64_t, bool) override
        {
            ++calls;
            sender.SetDelegate(nullptr);
        }
    };

    Grid grid;
    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u, .collapsed = true},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u, .collapsed = true},
    });
    ClearingDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    const std::array layout{
        GridGroupLayoutEntry{.groupStableId = 10u, .collapsed = false},
        GridGroupLayoutEntry{.groupStableId = 20u, .collapsed = false},
    };
    grid.ApplyGroupLayout(layout);

    Require(delegate.calls == 1u, "group layout stops invoking a delegate after its callback clears the delegate");
}

void TestGroupedGridKeyboardCollapsePreservesOnlyRowsOutsideCollapsedGroup()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetRowHeightDip(24.0f);
    grid.SetHeaderHeightDip(32.0f);

    GroupedGridModel model(6u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });

    CollapsibleGroupedGridDelegate delegate(model);
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(0u));
    grid.GetSelectionModel().Toggle(model.GetStableRowId(2u));
    grid.GetSelectionModel().Toggle(model.GetStableRowId(3u));
    grid.GetSelectionModel().Toggle(model.GetStableRowId(1u));

    Require(grid.OnKeyDown(host, VK_LEFT, 0), "grouped grid keyboard collapse handles left-arrow on an expanded group");
    Require(delegate.groupToggleCount == 1u, "grouped grid keyboard collapse toggles exactly one group");
    Require(delegate.lastGroupStableId == 10u && delegate.lastGroupCollapsed, "grouped grid keyboard collapse targets the owning expanded group");
    Require(model.IsGroupCollapsed(10u), "grouped grid keyboard collapse updates the model collapse state");
    Require(delegate.selectionChangedCount == 1u, "grouped grid keyboard collapse notifies when hidden rows are dropped from the selection");

    const auto selection = grid.GetSelectionModel().GetOrderedSelection();
    Require(selection.size() == 2u, "grouped grid keyboard collapse preserves only rows outside the collapsed group");
    Require(selection[0] == model.GetStableRowId(2u) && selection[1] == model.GetStableRowId(3u),
            "grouped grid keyboard collapse preserves surviving selection order without row-id rescans");
}

void TestGroupedGridCopySkipsRowsHiddenByCollapsedGroups()
{
    using namespace DxUi;

    ClipboardHostWindow window;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetSelectionMode(GridSelectionMode::Extended);

    GroupedGridModel model(5u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 1u},
    });

    grid.SetModel(&model);

    // The model publishes its collapse (the grid reads groups as of its last notification), then a selection that still names
    // a row of the collapsed group is set directly, without a refresh that would drop it.
    Require(model.SetGroupCollapsed(10u, true), "grouped grid copy test collapses the selected group externally");
    grid.NotifyDataChanged();
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(0u));
    grid.GetSelectionModel().Toggle(model.GetStableRowId(2u));
    Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before grouped grid copy");
    Require(grid.OnCopy(window.Host()), "grouped grid copy handles visible selected rows after collapse");

    const std::optional<std::wstring> copiedText = ReadClipboardUnicodeTextForTest(window.Hwnd());
    Require(copiedText.has_value(), "grouped grid copy writes text after collapse");
    Require(copiedText.value() == L"Row 02", "grouped grid copy omits selected rows hidden by collapsed groups");
}

void TestGroupedGridVisibleRowOrdinalFollowsCollapsedLayout()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GroupedGridModel model(9u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 3u, .collapsed = true},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 4u, .rowCount = 2u},
    });
    grid.SetModel(&model);

    Require(! grid.FindVisibleRowOrdinal(0u).has_value(), "grouped grid visible ordinal omits first collapsed group row");
    Require(! grid.FindVisibleRowOrdinal(2u).has_value(), "grouped grid visible ordinal omits last collapsed group row");
    Require(grid.FindVisibleRowOrdinal(3u).value_or(static_cast<size_t>(-1)) == 0u,
            "grouped grid visible ordinal counts the first ungrouped row after a collapsed group");
    Require(grid.FindVisibleRowOrdinal(4u).value_or(static_cast<size_t>(-1)) == 1u,
            "grouped grid visible ordinal counts the first expanded grouped row after preceding visible rows");
    Require(grid.FindVisibleRowOrdinal(5u).value_or(static_cast<size_t>(-1)) == 2u, "grouped grid visible ordinal counts expanded grouped rows in order");
    Require(grid.FindVisibleRowOrdinal(8u).value_or(static_cast<size_t>(-1)) == 5u,
            "grouped grid visible ordinal counts trailing ungrouped rows after grouped sections");
}

void TestGroupedGridSelectAllSkipsRowsHiddenByCollapsedGroups()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
    grid.SetSelectionMode(GridSelectionMode::Extended);

    GroupedGridModel model(7u);
    model.SetGroups({
        GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u, .collapsed = true},
        GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
    });
    grid.SetModel(&model);

    Require(grid.OnSelectAll(host), "grouped grid select-all handles visible rows when a group is collapsed");

    const auto selection = grid.GetSelectionModel().GetOrderedSelection();
    Require(selection.size() == 5u, "grouped grid select-all excludes rows hidden by collapsed groups");
    Require(selection[0] == model.GetStableRowId(2u) && selection[1] == model.GetStableRowId(3u) && selection[2] == model.GetStableRowId(4u) &&
                selection[3] == model.GetStableRowId(5u) && selection[4] == model.GetStableRowId(6u),
            "grouped grid select-all preserves visible row-id order without hidden collapsed-group rows");
}

void TestGridApplyColumnLayoutCapturesDisplayOrderAndWidths()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    grid.SetModel(&model);
    const std::array layoutToApply{
        GridColumnLayoutEntry{.columnId = L"path", .displayIndex = 0u, .widthDip = 240.0f},
        GridColumnLayoutEntry{.columnId = L"modified", .displayIndex = 1u, .widthDip = 180.0f},
        GridColumnLayoutEntry{.columnId = L"name", .displayIndex = 2u, .widthDip = 140.0f},
    };
    grid.ApplyColumnLayout(layoutToApply);

    const auto layout = grid.CaptureColumnLayout();
    Require(layout.size() == 3u, "grid capture returns one entry per visible model column");
    Require(layout[0].columnId == L"path", "grid capture reports restored first column id");
    Require(layout[1].columnId == L"modified", "grid capture reports restored second column id");
    Require(layout[2].columnId == L"name", "grid capture reports restored third column id");
    Require(layout[0].displayIndex == 0u && layout[1].displayIndex == 1u && layout[2].displayIndex == 2u,
            "grid capture normalizes display indexes after layout restore");
    RequireFloatNear(layout[0].widthDip, 240.0f, 0.1f, "grid capture keeps restored first-column width");
    RequireFloatNear(layout[1].widthDip, 180.0f, 0.1f, "grid capture keeps restored second-column width");
    RequireFloatNear(layout[2].widthDip, 140.0f, 0.1f, "grid capture keeps restored third-column width");

    const GridCellLayoutMetrics pathMetrics     = grid.GetCellLayoutMetrics(host, 0u, 1u);
    const GridCellLayoutMetrics modifiedMetrics = grid.GetCellLayoutMetrics(host, 0u, 2u);
    const GridCellLayoutMetrics nameMetrics     = grid.GetCellLayoutMetrics(host, 0u, 0u);
    RequireFloatNear(pathMetrics.cellRect.left, 0.0f, 0.1f, "grid restored first column starts at the left edge");
    RequireFloatNear(modifiedMetrics.cellRect.left, 240.0f, 0.1f, "grid restored second column starts after the restored first width");
    RequireFloatNear(nameMetrics.cellRect.left, 420.0f, 0.1f, "grid restored third column starts after the restored leading widths");

    const std::optional<D2D1_RECT_F> firstDisplayHeader  = grid.GetVisibleDisplayColumnHeaderRect(0u);
    const std::optional<D2D1_RECT_F> secondDisplayHeader = grid.GetVisibleDisplayColumnHeaderRect(1u);
    const std::optional<D2D1_RECT_F> modelNameHeader     = grid.GetVisibleColumnHeaderRect(0u);
    Require(firstDisplayHeader.has_value(), "grid exposes a restored first display-column header rect");
    Require(secondDisplayHeader.has_value(), "grid exposes a restored second display-column header rect");
    Require(modelNameHeader.has_value(), "grid exposes the restored model-column header rect");
    if (firstDisplayHeader.has_value() && secondDisplayHeader.has_value() && modelNameHeader.has_value())
    {
        RequireFloatNear(firstDisplayHeader->left, 0.0f, 0.1f, "grid first display header rect follows display order");
        RequireFloatNear(
            firstDisplayHeader->right - firstDisplayHeader->left, 240.0f, 0.1f, "grid first display header rect uses restored first display width");
        RequireFloatNear(secondDisplayHeader->left, 240.0f, 0.1f, "grid second display header rect follows display order");
        RequireFloatNear(modelNameHeader->left, 420.0f, 0.1f, "grid model-column header rect still resolves by model index");
    }
}

void TestGridApplyColumnLayoutAppendsMissingColumnsInModelOrder()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    grid.SetModel(&model);
    const std::array layoutToApply{
        GridColumnLayoutEntry{.columnId = L"path", .displayIndex = 0u, .widthDip = 240.0f},
        GridColumnLayoutEntry{.columnId = L"unknown", .displayIndex = 1u, .widthDip = 300.0f},
    };
    grid.ApplyColumnLayout(layoutToApply);

    const auto layout = grid.CaptureColumnLayout();
    Require(layout.size() == 3u, "grid capture still returns all model columns after partial restore");
    Require(layout[0].columnId == L"path", "grid restore keeps explicitly ordered column first");
    Require(layout[1].columnId == L"name", "grid restore appends first missing column in original model order");
    Require(layout[2].columnId == L"modified", "grid restore appends remaining missing columns in original model order");
    RequireFloatNear(layout[0].widthDip, 240.0f, 0.1f, "grid restore applies width to explicitly restored column");
    RequireFloatNear(layout[1].widthDip, 160.0f, 0.1f, "grid restore keeps default width for first missing column");
    RequireFloatNear(layout[2].widthDip, 180.0f, 0.1f, "grid restore keeps default width for second missing column");
}

void TestGridCopyUsesRestoredDisplayOrder()
{
    using namespace DxUi;

    AttachedHostWindow window;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    grid.SetModel(&model);
    grid.GetSelectionModel().SetSingle(1u);
    const std::array layoutToApply{
        GridColumnLayoutEntry{.columnId = L"path", .displayIndex = 0u, .widthDip = 240.0f},
        GridColumnLayoutEntry{.columnId = L"modified", .displayIndex = 1u, .widthDip = 180.0f},
        GridColumnLayoutEntry{.columnId = L"name", .displayIndex = 2u, .widthDip = 140.0f},
    };
    grid.ApplyColumnLayout(layoutToApply);

    Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "clipboard initialized before grid copy");
    bool copied = false;
    std::optional<std::wstring> copiedText;
    for (int attempt = 0; attempt < 10; ++attempt)
    {
        if (grid.OnCopy(window.Host()))
        {
            copiedText = ReadClipboardUnicodeTextForTest(window.Hwnd());
            if (copiedText && copiedText.value() == L"C:\\Data\t2026-03-15\talpha.txt")
            {
                copied = true;
                break;
            }
        }

        Sleep(10);
    }

    Require(copied, "grid copy handles restored selection");
    Require(copiedText.has_value(), "grid copy writes clipboard text");
    Require(copiedText.value() == L"C:\\Data\t2026-03-15\talpha.txt", "grid copy follows restored display order");
}

void TestGridHeaderDragReordersColumnsWithoutTriggeringSort()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    Require(grid.OnMouseDown(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid header drag handles initial mouse-down");
    Require(grid.OnMouseMove(host, D2D1::Point2F(300.0f, 12.0f), MK_LBUTTON), "grid header drag handles mouse-move");
    Require(grid.OnMouseUp(host, D2D1::Point2F(300.0f, 12.0f), false, 0), "grid header drag handles mouse-up");

    const auto layout = grid.CaptureColumnLayout();
    Require(layout.size() == 3u, "grid header drag keeps all columns");
    Require(layout[0].columnId == L"path", "grid header drag moves path column to the first display slot");
    Require(layout[1].columnId == L"name", "grid header drag moves name column after the path column");
    Require(layout[2].columnId == L"modified", "grid header drag leaves the last column in place");
    Require(delegate.sortRequestedCount == 0u, "grid header drag does not trigger sort");
}

void TestGridHeaderClickStillRequestsSortWithoutReordering()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    Require(grid.OnMouseDown(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid header click handles mouse-down");
    Require(grid.OnMouseUp(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid header click handles mouse-up");

    const auto layout = grid.CaptureColumnLayout();
    Require(layout.size() == 3u, "grid header click keeps all columns");
    Require(layout[0].columnId == L"name" && layout[1].columnId == L"path" && layout[2].columnId == L"modified",
            "grid header click keeps the original column order");
    Require(delegate.sortRequestedCount == 1u, "grid header click requests one sort");
    Require(delegate.lastSortSpec.columnIndex == 0u, "grid header click sorts the clicked model column");
    Require(delegate.lastSortSpec.direction == SortDirection::Ascending, "grid header click starts sort at ascending");
}

void TestGridHeaderClickMovesSortGlyphToClickedColumn()
{
    using namespace DxUi;

    WindowHost host;
    ThemePalette theme  = host.GetTheme();
    theme.reducedMotion = true;
    host.SetTheme(theme);

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    class ApplyingSortDelegate final : public RecordingGridDelegate
    {
    public:
        explicit ApplyingSortDelegate(Grid& targetGrid) noexcept : _grid(&targetGrid)
        {
        }

        void OnGridSortRequested(const GridSortSpec& sortSpec) override
        {
            RecordingGridDelegate::OnGridSortRequested(sortSpec);
            _grid->SetSortSpec(sortSpec);
        }

    private:
        Grid* _grid = nullptr;
    } delegate(grid);

    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    grid.SetSortSpec({1u, SortDirection::Ascending});

    const GridSortGlyphVisualState pathBefore = grid.DebugGetSortGlyphVisualState(theme, 1u, GetTickCount64() + 200u);
    Require(pathBefore.currentDirection == SortDirection::Ascending, "grid sort glyph starts on the Path column before header click");

    Require(grid.OnMouseDown(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid sort glyph click handles mouse-down");
    Require(grid.OnMouseUp(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid sort glyph click handles mouse-up");

    const uint64_t settledTick               = GetTickCount64() + 200u;
    const GridSortGlyphVisualState nameAfter = grid.DebugGetSortGlyphVisualState(theme, 0u, settledTick);
    const GridSortGlyphVisualState pathAfter = grid.DebugGetSortGlyphVisualState(theme, 1u, settledTick);
    Require(delegate.sortRequestedCount == 1u, "grid sort glyph click requests one delegated sort");
    Require(delegate.lastSortSpec.columnIndex == 0u, "grid sort glyph click requests the clicked Name column");
    Require(nameAfter.currentDirection == SortDirection::Ascending, "grid sort glyph moves to the clicked Name column");
    Require(pathAfter.currentDirection == SortDirection::None, "grid sort glyph leaves the previous Path column after delegated sort");
    Require(! pathAfter.reservesSpace, "the previous Path column gives its title the glyph space back");
}

void TestGridHeaderDragReorderRoundTripsThroughCapturedLayout()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    grid.SetModel(&model);

    Require(grid.OnMouseDown(host, D2D1::Point2F(80.0f, 12.0f), false, 0), "grid reorder roundtrip handles initial mouse-down");
    Require(grid.OnMouseMove(host, D2D1::Point2F(300.0f, 12.0f), MK_LBUTTON), "grid reorder roundtrip handles drag move");
    Require(grid.OnMouseUp(host, D2D1::Point2F(300.0f, 12.0f), false, 0), "grid reorder roundtrip handles drag mouse-up");

    const auto capturedLayout = grid.CaptureColumnLayout();
    Require(capturedLayout.size() == 3u, "grid reorder roundtrip captures all columns");

    Grid restoredGrid;
    restoredGrid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));
    restoredGrid.SetModel(&model);
    restoredGrid.ApplyColumnLayout(capturedLayout);

    const auto restoredLayout = restoredGrid.CaptureColumnLayout();
    Require(restoredLayout.size() == capturedLayout.size(), "grid reorder roundtrip restores the captured layout size");
    Require(restoredLayout[0].columnId == L"path", "grid reorder roundtrip restores the reordered first column");
    Require(restoredLayout[1].columnId == L"name", "grid reorder roundtrip restores the reordered second column");
    Require(restoredLayout[2].columnId == L"modified", "grid reorder roundtrip restores the reordered third column");
}

void TestGridHeaderDragReordersColumnToEarlierDisplaySlot()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 140.0f));

    ColumnLayoutGridModel model;
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    Require(grid.OnMouseDown(host, D2D1::Point2F(460.0f, 12.0f), false, 0), "grid reverse header drag handles initial mouse-down");
    Require(grid.OnMouseMove(host, D2D1::Point2F(40.0f, 12.0f), MK_LBUTTON), "grid reverse header drag handles mouse-move");
    Require(grid.OnMouseUp(host, D2D1::Point2F(40.0f, 12.0f), false, 0), "grid reverse header drag handles mouse-up");

    const auto layout = grid.CaptureColumnLayout();
    Require(layout.size() == 3u, "grid reverse header drag keeps all columns");
    Require(layout[0].columnId == L"modified", "grid reverse header drag moves the trailing column into the first display slot");
    Require(layout[1].columnId == L"name", "grid reverse header drag shifts the former first column after the moved column");
    Require(layout[2].columnId == L"path", "grid reverse header drag shifts the former middle column after the moved column");
    Require(delegate.sortRequestedCount == 0u, "grid reverse header drag does not trigger sort");
}

void TestGridRightClickInvokesContextMenuForHitRow()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    MultiRowGridModel model(3u);
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    const D2D1_POINT_2F rowPoint = D2D1::Point2F(48.0f, 74.0f);
    Require(grid.OnMouseDown(host, rowPoint, true, 0), "grid right-click is handled");
    Require(delegate.contextMenuCount == 1u, "grid right-click invokes one context menu");
    Require(delegate.lastContextMenuRow == 1u, "grid right-click targets the hit row");
    RequirePointNear(delegate.lastContextMenuPoint, POINT{48, 74}, "grid right-click uses the hit point as its screen anchor");
    // A second right-click within the double-click time is another press, as for every control without a meaning of
    // its own for it: the row's menu opens again.
    static_cast<void>(grid.OnMouseUp(host, rowPoint, true, 0));
    Require(grid.OnMouseDoubleClick(host, rowPoint, true, 0), "a second right-click on the row is handled");
    Require(delegate.contextMenuCount == 2u && delegate.lastContextMenuRow == 1u, "a second right-click opens the row's menu again");
}

void TestGridRightClickPreservesExtendedSelectionForSelectedHitRow()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid.SetSelectionMode(GridSelectionMode::Extended);

    MultiRowGridModel model(4u);
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(0u));
    grid.GetSelectionModel().Toggle(model.GetStableRowId(2u));

    const D2D1_POINT_2F rowPoint = D2D1::Point2F(48.0f, 102.0f);
    Require(grid.OnMouseDown(host, rowPoint, true, 0), "grid right-click on selected extended row is handled");
    Require(delegate.contextMenuCount == 1u, "grid preserved-selection right-click invokes one context menu");
    Require(delegate.lastContextMenuRow == 2u, "grid preserved-selection right-click targets the hit row");
    Require(grid.GetSelectionModel().GetCount() == 2u, "grid right-click should preserve multi-selection on selected hit row");
    Require(grid.GetSelectionModel().IsSelected(model.GetStableRowId(0u)), "grid right-click should keep the first selected row");
    Require(grid.GetSelectionModel().IsSelected(model.GetStableRowId(2u)), "grid right-click should keep the hit selected row");
}

void TestGridSelectionChangeNotifiesDelegateOnUserSelection()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    MultiRowGridModel model(3u);
    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    Require(grid.OnMouseDown(host, D2D1::Point2F(48.0f, 74.0f), false, 0), "grid left-click is handled");
    Require(delegate.selectionChangedCount == 1u, "grid selection change notifies delegate on pointer selection");
}

void TestGridPointerSelectionSurvivesDelegateModelSwap()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    MultiRowGridModel model(3u);
    ModelSwappingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);

    Require(grid.OnMouseDown(host, D2D1::Point2F(48.0f, 74.0f), false, 0), "grid click remains handled when the selection delegate swaps the model");
    Require(delegate.selectionChangedCount == 2u, "grid model-swap delegate observes both the initial selection and the model-clear reconciliation");
    Require(grid.GetSelectionModel().GetCount() == 0u, "grid clears selection when the delegate swaps the model away");
}

void TestGridSelectionChangeReportsSenderGrid()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    MultiRowGridModel model(4u);
    RecordingGridDelegate delegate;
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    Require(grid->OnMouseDown(host, D2D1::Point2F(40.0f, 44.0f), false, 0), "grid sender-selection test handles pointer selection");
    Require(delegate.selectionChangedCount == 1u, "grid sender-selection test notifies exactly once");
    Require(delegate.lastSelectionSender == grid, "grid sender-selection test reports the originating grid");
}

void TestGridSelectionChangeNotifiesDelegateOnDataChange()
{
    using namespace DxUi;

    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    MutableRowGridModel model;
    model.SetRowIds({10u, 20u, 30u});

    RecordingGridDelegate delegate;
    grid.SetModel(&model);
    grid.SetDelegate(&delegate);
    Require(grid.RequestSelectRow(1u, 0u), "a user selection focuses and selects the row before it is deleted");
    const size_t selectionChangesBeforeDeletion = delegate.selectionChangedCount;

    model.SetRowIds({10u, 30u});
    grid.NotifyDataChanged();

    Require(delegate.selectionChangedCount == selectionChangesBeforeDeletion + 1u, "grid data change notifies when deletion selects the replacement row");
    Require(std::ranges::equal(grid.GetSelectionModel().GetOrderedSelection(), std::array<uint64_t, 1u>{30u}),
            "deleting the selected row selects the row now at its former index");
    Require(grid.GetFocusedRowId() == std::optional<uint64_t>(30u), "deleting the focused row moves focus to that replacement");
}

void TestGridCellLayoutMetricsReserveSpaceForCheckboxAndBadge()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind      = GridCellKind::Checkbox;
    cellData.text      = L"Enabled";
    cellData.checked   = true;
    cellData.badgeText = L"Live";
    cellData.badgeTone = AdornmentTone::Info;

    SingleCellGridModel model(cellData);
    grid.SetModel(&model);

    const GridCellLayoutMetrics metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    Require(metrics.hasCheckbox, "grid checkbox layout reports checkbox presence");
    Require(! metrics.hasIcon, "grid checkbox layout does not fabricate icon presence");
    Require(metrics.hasBadge, "grid checkbox layout reports badge presence");
    RequireRectHasArea(metrics.checkboxRect, "grid checkbox layout checkbox rect has area");
    RequireRectHasArea(metrics.badgeRect, "grid checkbox layout badge rect has area");
    RequireRectHasArea(metrics.textRect, "grid checkbox layout text rect has area");
    Require(metrics.textRect.left >= metrics.checkboxRect.right, "grid checkbox text starts after the checkbox indicator");
    Require(metrics.textRect.right <= metrics.badgeRect.left, "grid checkbox text stops before the badge rect");
}

void TestGridCellLayoutMetricsReserveSpaceForIconAndBadge()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind      = GridCellKind::IconText;
    cellData.iconText  = L"*";
    cellData.text      = L"Plugin";
    cellData.badgeText = L"Beta";
    cellData.badgeTone = AdornmentTone::Warning;

    SingleCellGridModel model(cellData);
    grid.SetModel(&model);

    const GridCellLayoutMetrics metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    Require(! metrics.hasCheckbox, "grid icon layout does not fabricate checkbox presence");
    Require(metrics.hasIcon, "grid icon layout reports icon presence");
    Require(metrics.hasBadge, "grid icon layout reports badge presence");
    RequireRectHasArea(metrics.iconRect, "grid icon layout icon rect has area");
    RequireRectHasArea(metrics.badgeRect, "grid icon layout badge rect has area");
    RequireRectHasArea(metrics.textRect, "grid icon layout text rect has area");
    Require(metrics.textRect.left >= metrics.iconRect.right, "grid icon text starts after the icon rect");
    Require(metrics.textRect.right <= metrics.badgeRect.left, "grid icon text stops before the badge rect");
}

void TestGridIconTextUsesIconFontForFluentGlyphs()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind     = GridCellKind::IconText;
    cellData.iconText = std::wstring(1u, static_cast<wchar_t>(0xE8A5));
    cellData.text     = L"alpha.txt";
    SingleCellGridModel model(cellData);
    grid.SetModel(&model);

    GridDebugCellVisualState state{};
    Require(grid.DebugGetCellVisualState(host.GetTheme(), 0u, 0u, state), "grid fluent icon font test resolves cell visuals");
    Require(state.hasIcon, "grid fluent icon font test reports icon text");
    Require(state.iconUsesIconFont, "grid fluent private-use glyphs use the icon font instead of the body text font");

    cellData.iconText = L"*";
    SingleCellGridModel plainModel(cellData);
    grid.SetModel(&plainModel);
    Require(grid.DebugGetCellVisualState(host.GetTheme(), 0u, 0u, state), "grid plain icon font test resolves cell visuals");
    Require(state.hasIcon, "grid plain icon font test reports icon text");
    Require(! state.iconUsesIconFont, "grid non-Fluent icon text keeps the small text font");
}

void TestGridIconIndexReservesIconSpaceWithoutTextGlyph()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind      = GridCellKind::IconText;
    cellData.iconIndex = 42;
    cellData.text      = L"alpha.txt";
    SingleCellGridModel model(cellData);
    grid.SetModel(&model);

    const GridCellLayoutMetrics metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    Require(metrics.hasIcon, "grid icon-index layout reports icon presence without icon text");
    RequireRectHasArea(metrics.iconRect, "grid icon-index layout reserves icon rect");

    const GridVisibleWorkMetrics workMetrics = grid.GetVisibleWorkMetrics();
    Require(workMetrics.visibleIconCellCount == 1u, "grid visible-work metrics count icon-index cells as icon work");

    GridDebugCellVisualState state{};
    Require(grid.DebugGetCellVisualState(host.GetTheme(), 0u, 0u, state), "grid icon-index visual test resolves cell visuals");
    Require(state.hasIcon, "grid icon-index visual test reports icon presence");
    Require(! state.iconUsesIconFont, "grid icon-index visual test does not require icon-font glyph fallback");
}

void TestGridCellLayoutMetricsCenterDedicatedColorSwatch()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind           = GridCellKind::ColorSwatch;
    cellData.hasSwatchValue = true;
    cellData.swatchArgb     = 0xFF33AA55u;

    SingleCellGridModel model(cellData);
    grid.SetModel(&model);

    const GridCellLayoutMetrics metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    Require(! metrics.hasCheckbox, "grid swatch layout does not fabricate checkbox presence");
    Require(! metrics.hasIcon, "grid swatch layout does not fabricate icon presence");
    Require(metrics.hasSwatch, "grid swatch layout reports swatch presence");
    RequireRectHasArea(metrics.swatchRect, "grid swatch layout swatch rect has area");
    Require(metrics.textRect.right <= metrics.textRect.left + 0.5f, "grid swatch layout collapses the text rect for a dedicated swatch cell");

    const float swatchCenterX = (metrics.swatchRect.left + metrics.swatchRect.right) * 0.5f;
    const float cellCenterX   = (metrics.cellRect.left + metrics.cellRect.right) * 0.5f;
    RequireFloatNear(swatchCenterX, cellCenterX, 1.0f, "grid swatch layout centers the swatch inside the cell");
}

void TestGridDoubleClickActivatesHitRow()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    MultiRowGridModel model(3u);
    RecordingGridDelegate delegate;
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);

    const std::optional<D2D1_RECT_F> cellRect = grid->GetVisibleCellRect(1u, 0u);
    Require(cellRect.has_value(), "grid exposes the visible cell rect for double-click activation");
    const LONG x = static_cast<LONG>(std::lround((cellRect->left + cellRect->right) * 0.5f));
    const LONG y = static_cast<LONG>(std::lround((cellRect->top + cellRect->bottom) * 0.5f));

    bool handled = false;
    static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDBLCLK, 0, MAKELPARAM(x, y), handled));
    Require(handled, "grid double-click is handled");
    Require(delegate.rowActivatedCount == 1u, "grid double-click activates one row");
    Require(delegate.lastActivatedSender == grid, "grid double-click reports the sender grid");
    Require(delegate.lastActivatedRow == 1u, "grid double-click activates the hit row");
}

void TestDedicatedStateImageColumnCentersIconAndCollapsesText()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    StateImageColumnGridModel model;
    grid.SetModel(&model);

    const GridCellLayoutMetrics metrics = grid.GetCellLayoutMetrics(host, 0u, 0u);
    Require(! metrics.hasCheckbox, "dedicated state-image column does not fabricate checkbox presence");
    Require(metrics.hasIcon, "dedicated state-image column reports icon presence");
    Require(! metrics.hasBadge, "dedicated state-image column does not fabricate badge presence");
    RequireRectHasArea(metrics.iconRect, "dedicated state-image column icon rect has area");
    Require(metrics.textRect.right <= metrics.textRect.left + 0.5f, "dedicated state-image column collapses the text rect");

    const float iconCenterX = (metrics.iconRect.left + metrics.iconRect.right) * 0.5f;
    const float cellCenterX = (metrics.cellRect.left + metrics.cellRect.right) * 0.5f;
    RequireFloatNear(iconCenterX, cellCenterX, 1.0f, "dedicated state-image icon is centered within the column");
}

void TestGridExplicitTooltipUsesCellTooltipText()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind        = GridCellKind::Text;
    cellData.text        = L"Open";
    cellData.tooltipText = L"Open runs the selected shortcut immediately.";
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const D2D1_POINT_2F hoverPoint =
        D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for explicit tooltip");
    Require(host.HasTooltip(), "grid explicit tooltip is shown for short cell text");
    Require(host.GetTooltipText() == L"Open runs the selected shortcut immediately.", "grid explicit tooltip uses the cell tooltip text");

    Require(grid->OnMouseLeave(host), "grid mouse leave clears explicit tooltip");
    Require(! host.HasTooltip(), "grid explicit tooltip clears on mouse leave");
}

void TestGridIgnoresExplicitTooltipThatRepeatsCellText()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind        = GridCellKind::Text;
    cellData.text        = L"Alternate View";
    cellData.tooltipText = cellData.text;
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const D2D1_POINT_2F hoverPoint =
        D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for repeated explicit tooltip");
    Require(! host.HasTooltip(), "grid suppresses an explicit tooltip that repeats the visible cell text");
}

void TestGridIgnoresExplicitTooltipThatRepeatsIconBadgeCellText()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 280.0f, 120.0f));

    GridCellData cellData;
    cellData.kind        = GridCellKind::IconText;
    cellData.iconText    = L"*";
    cellData.text        = L"Plugin";
    cellData.badgeText   = L"Beta";
    cellData.tooltipText = L"Plugin [Beta]";
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const D2D1_POINT_2F hoverPoint =
        D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid icon-badge cell hover is handled for repeated explicit tooltip");
    Require(! host.HasTooltip(), "grid suppresses an explicit tooltip that repeats the full icon-badge cell text");
}

void TestGridExplicitTooltipOverridesLongTextFallback()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 120.0f));

    GridCellData cellData;
    cellData.kind        = GridCellKind::Text;
    cellData.text        = L"This is a deliberately long fallback text that would normally trigger the default grid tooltip heuristic.";
    cellData.tooltipText = L"Conflict with Assign Shortcut.";
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const D2D1_POINT_2F hoverPoint =
        D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for tooltip precedence");
    Require(host.HasTooltip(), "grid explicit tooltip is shown when long text fallback is also available");
    Require(host.GetTooltipText() == L"Conflict with Assign Shortcut.", "grid explicit tooltip overrides the long-text fallback tooltip");
}

void TestGridLongTextFallbackTooltipRequiresClippedText()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 120.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"This long result name is still fully visible when the column is wide enough.";
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const std::array<GridColumnLayoutEntry, 1u> wideLayout{GridColumnLayoutEntry{.columnId = L"status", .displayIndex = 0u, .widthDip = 560.0f}};
    grid->ApplyColumnLayout(wideLayout);
    GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    D2D1_POINT_2F hoverPoint = D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for visible long text");
    Require(! host.HasTooltip(), "grid does not show a long-text fallback tooltip when the cell text is fully visible");

    host.ClearTooltip();
    const std::array<GridColumnLayoutEntry, 1u> narrowLayout{GridColumnLayoutEntry{.columnId = L"status", .displayIndex = 0u, .widthDip = 96.0f}};
    grid->ApplyColumnLayout(narrowLayout);
    metrics    = grid->GetCellLayoutMetrics(host, 0u, 0u);
    hoverPoint = D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for clipped long text");
    Require(host.HasTooltip(), "grid shows the long-text fallback tooltip when the visible text is clipped");
}

void TestGridRepeatedExplicitTooltipShowsWhenCellTextIsClipped()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 140.0f, 120.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 140.0f, 120.0f));

    GridCellData cellData;
    cellData.kind        = GridCellKind::Text;
    cellData.text        = L"Clipped repeated tooltip text";
    cellData.tooltipText = cellData.text;
    SingleCellGridModel model(std::move(cellData));
    grid->SetModel(&model);

    const std::array<GridColumnLayoutEntry, 1u> narrowLayout{GridColumnLayoutEntry{.columnId = L"status", .displayIndex = 0u, .widthDip = 80.0f}};
    grid->ApplyColumnLayout(narrowLayout);
    const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const D2D1_POINT_2F hoverPoint =
        D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);

    Require(grid->OnMouseMove(host, hoverPoint, 0), "grid cell hover is handled for clipped repeated explicit tooltip");
    Require(host.HasTooltip(), "grid shows a repeated explicit tooltip when the visible text is clipped");
    Require(host.GetTooltipText() == L"Clipped repeated tooltip text", "grid uses the repeated explicit tooltip for clipped visible text");
}

void TestGridScrolledSingleLineCaptionOffersTooltip()
{
    using namespace DxUi;

    // Paint lays single-line captions out against the full cell, so a horizontal scroll that hides the start of a
    // caption clips it: hovering its visible part must offer the complete value, as for a clamped multiline cell.
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));
    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Twenty-four chars long!!";
    SingleCellGridModel model(cellData);
    grid->SetModel(&model);
    const std::array<GridColumnLayoutEntry, 1> columns{{{L"status", 0u, 600.0f}}};
    grid->ApplyColumnLayout(columns);
    const auto hoverVisiblePart = [&](const char* context)
    {
        host.ClearTooltip();
        const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
        Require(grid->OnMouseMove(host, D2D1::Point2F(150.0f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f), 0), context);
    };
    hoverVisiblePart("an unscrolled single-line caption is hovered");
    Require(! host.HasTooltip(), "a caption the viewport shows completely offers no tooltip");
    grid->DebugSetScrollOffsets(0.0f, 40.0f);
    hoverVisiblePart("a single-line caption scrolled under the left edge is hovered");
    Require(host.HasTooltip() && host.GetTooltipText() == L"Twenty-four chars long!!", "a caption the viewport cuts offers its complete value");
}

void TestGridMultilineTooltipFollowsPaintedLines()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 260.0f));

    GridCellData cellData;
    cellData.kind      = GridCellKind::Text;
    cellData.text      = L"Ligne 1\nLigne 2";
    cellData.multiline = true;
    SingleCellGridModel model(cellData);
    grid->SetModel(&model);

    const auto hoverCell = [&](std::wstring text, const char* context)
    {
        cellData.text = std::move(text);
        model         = SingleCellGridModel(cellData);
        grid->NotifyDataChanged();
        host.ClearTooltip();
        const GridCellLayoutMetrics metrics = grid->GetCellLayoutMetrics(host, 0u, 0u);
        const D2D1_POINT_2F hoverPoint =
            D2D1::Point2F((metrics.cellRect.left + metrics.cellRect.right) * 0.5f, (metrics.cellRect.top + metrics.cellRect.bottom) * 0.5f);
        Require(grid->OnMouseMove(host, hoverPoint, 0), context);
    };

    // The default 28-DIP row leaves a 22-DIP text area. With the default clamp of
    // two lines only "Ligne 1..." paints, so hovering must offer the full value.
    hoverCell(L"Ligne 1\nLigne 2", "grid multiline cell with an omitted line is hovered");
    Require(host.HasTooltip(), "a multiline cell that paints an omission marker shows a tooltip");
    Require(host.GetTooltipText() == L"Ligne 1\nLigne 2", "the multiline tooltip carries the complete model value");

    // A taller row paints both lines completely; nothing is omitted.
    grid->SetRowHeightDip(64.0f);
    hoverCell(L"Ligne 1\nLigne 2", "grid multiline cell with two complete lines is hovered");
    Require(! host.HasTooltip(), "a multiline cell whose lines all paint shows no tooltip");

    // Wrapping alone omits nothing: a paragraph wider than the column that wraps
    // within the clamp and row paints completely, unlike an unwrapped caption.
    grid->SetRowHeightDip(160.0f);
    grid->SetLineClamp(8u);
    hoverCell(L"Une phrase assez longue pour passer a la ligne dans la colonne", "grid wrapped multiline cell is hovered");
    Require(! host.HasTooltip(), "a wrapped multiline cell that paints completely shows no tooltip");

    // Paint lays text out against the full cell. When a horizontally scrolled
    // viewport hides part of the painted text, the full value is offered as for
    // single-line cells; short text that stays in view is not.
    const std::array<GridColumnLayoutEntry, 1u> wideLayout{GridColumnLayoutEntry{.columnId = L"status", .displayIndex = 0u, .widthDip = 560.0f}};
    grid->ApplyColumnLayout(wideLayout);
    hoverCell(L"Court\nTexte", "grid short multiline cell in a wide column is hovered");
    Require(! host.HasTooltip(), "short multiline text inside the viewport shows no tooltip");
    hoverCell(L"Une seule longue phrase qui continue bien au-dela de la partie visible de cette colonne tres large",
              "grid multiline cell extending past the viewport is hovered");
    Require(host.HasTooltip(), "multiline text that the viewport hides horizontally shows a tooltip");
}

void TestGridFolderViewVisualModeUsesFolderLikeRowHighlights()
{
    using namespace DxUi;

    class StyledGridModel final : public IGridModel
    {
    public:
        [[nodiscard]] size_t GetRowCount() const noexcept override
        {
            return 1u;
        }

        [[nodiscard]] size_t GetColumnCount() const noexcept override
        {
            return 1u;
        }

        [[nodiscard]] GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
        {
            return GridColumnDesc{.id = L"name", .title = L"Name", .widthDip = 180.0f};
        }

        void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, GridCellData& outCell) const override
        {
            outCell.kind = GridCellKind::Text;
            outCell.text = L"alpha.txt";
        }

        [[nodiscard]] GridRowStyle GetRowStyle(size_t /*rowIndex*/) const override
        {
            GridRowStyle style{};
            style.rainbowSeed             = L"alpha.txt";
            style.folderViewRainbowHash32 = 123u;
            return style;
        }

        [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
        {
            return rowId == 0u ? std::optional<size_t>(0u) : std::nullopt;
        }
    };

    ThemePalette theme = MakeDefaultThemePalette(true);
    theme.rainbowMode  = true;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    StyledGridModel model;
    grid->SetModel(&model);
    grid->SetVisualMode(GridVisualMode::FolderView);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 120.0f));
    host.SetTheme(theme);
    host.SetFocusControl(grid);

    Require(grid->GetVisualMode() == GridVisualMode::FolderView, "grid records folder-view visual mode");
    Require(grid->RequestSelectRow(0u, 0u), "grid folder-view visual mode test selects the row");

    GridDebugRowVisualState selectedState{};
    Require(grid->DebugGetRowVisualState(theme, 0u, selectedState), "grid exposes selected folder-view row visual state");
    Require(selectedState.selected, "grid folder-view selected row reports selected state");
    Require(selectedState.usesRainbow, "grid folder-view selected row uses the rainbow selection tint in rainbow mode");
    Require(selectedState.fillArgb == PackColor(RainbowFolderViewSelectionTint(123u, theme.dark)),
            "grid folder-view selected row uses the folder-view rainbow highlight formula when a stable hash is supplied");

    Require(grid->RequestRemoveRowSelection(0u), "grid folder-view visual mode test clears selection");
    GridDebugRowVisualState idleState{};
    Require(grid->DebugGetRowVisualState(theme, 0u, idleState), "grid exposes idle folder-view row visual state");
    Require(! idleState.selected, "grid folder-view idle row reports unselected state");
    Require(! idleState.usesRainbow, "grid folder-view idle row does not tint every row in rainbow mode");
    Require(idleState.fillArgb == 0u, "grid folder-view idle row paints no full-row background");

    Require(grid->OnMouseMove(host, D2D1::Point2F(24.0f, 48.0f), 0u), "grid folder-view hover is handled");
    GridDebugRowVisualState hoverState{};
    Require(grid->DebugGetRowVisualState(theme, 0u, hoverState), "grid exposes hovered folder-view row visual state");
    Require(! hoverState.usesRainbow, "grid folder-view hover uses the normal hover fill instead of rainbow row tint");
    Require(hoverState.fillArgb == PackColor(theme.hoverFill), "grid folder-view hover uses the theme hover fill");
}

void TestGridInactiveSelectionTextTracksThePaintedGround()
{
    using namespace DxUi;

    MultiRowGridModel model(2u);
    Grid grid;
    grid.SetModel(&model);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(0u));

    for (const bool dark : {false, true})
    {
        const ThemePalette theme = MakeDefaultThemePalette(dark);
        GridDebugRowVisualState state{};
        Require(grid.DebugGetRowVisualState(theme, 0u, state), "Grid resolves the selected row for each default theme polarity");
        const D2D1_COLOR_F paintedFill = CompositeOverBackground(ColorFromArgb(state.fillArgb), theme.surfaceBackground);
        Require(state.textArgb == PackColor(ResolveInactiveSelectionTextColor(theme, theme.selectionText, theme.surfaceBackground)),
                "Grid inactive selection text uses the shared text color resolved against its painted ground");
        Require(state.textArgb == PackColor(ChooseContrastingTextColor(paintedFill)),
                "Grid inactive selection text contrasts against the composited selection fill");
    }

    const auto checkHighContrastPair = [&](uint32_t backgroundArgb, uint32_t textArgb, uint32_t selectionArgb, uint32_t selectionTextArgb, bool darkBase)
    {
        ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
        colors.backgroundArgb          = backgroundArgb;
        colors.textArgb                = textArgb;
        colors.selectionBackgroundArgb = selectionArgb;
        colors.selectionTextArgb       = selectionTextArgb;
        colors.accentArgb              = 0xFF0078D4u;
        colors.darkMode                = darkBase ? TRUE : FALSE;
        colors.darkBase                = darkBase ? TRUE : FALSE;
        colors.highContrast            = TRUE;
        const ThemePalette theme       = MakeThemePalette(colors);
        GridDebugRowVisualState state{};
        Require(grid.DebugGetRowVisualState(theme, 0u, state), "Grid resolves the selected row for a supplied high-contrast palette");
        Require(state.textArgb == PackColor(theme.selectionText), "Grid preserves the explicit High Contrast HighlightText pair");
    };
    checkHighContrastPair(0xFF202020u, 0xFFFFFFFFu, 0xFF8EE3F0u, 0xFF263B50u, true);  // Aquatic-like.
    checkHighContrastPair(0xFFFFFAEFu, 0xFF3D3D3Du, 0xFF903909u, 0xFFFFF5E3u, false); // Desert-like.
}

void TestGridEmptyModelDoesNotHitTestBodyRows()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    EmptyGridModel model;
    grid.SetModel(&model);

    const bool handled = grid.OnMouseMove(host, D2D1::Point2F(40.0f, 68.0f), 0);
    Require(! handled, "empty grid body hover is ignored");
    Require(model.cellAccessCount == 0u, "empty grid does not request out-of-range cell data");
}

void TestGridSetModelNullCancelsActiveColumnResize()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    MultiRowGridModel model(3u);
    grid.SetModel(&model);

    Require(grid.OnMouseDown(host, D2D1::Point2F(178.0f, 12.0f), false, 0), "grid header resize drag starts");
    grid.SetModel(nullptr);
    Require(! grid.OnMouseMove(host, D2D1::Point2F(208.0f, 12.0f), MK_LBUTTON), "grid ignores resize mouse-move after model reset");
    Require(! grid.OnMouseUp(host, D2D1::Point2F(208.0f, 12.0f), false, 0), "grid ignores resize mouse-up after model reset");
}

// A Grid on a real window that never takes the focus, its columns wider than the window and its rows higher: messages are sent.
struct GridSecondButtonScene final
{
    AttachedHostWindow window{DxUi::WindowHost::PresentationMode::HwndSwapChain, true};
    LargeGridModel model{200u, 6u, 120.0f};
    RecordingGridDelegate delegate;
    DxUi::Grid* grid      = nullptr;
    size_t captureChanges = 0u;

    GridSecondButtonScene()
    {
        using namespace DxUi;
        const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 160.0f);
        auto root                = std::make_unique<Panel>();
        grid                     = root->AddChild<Grid>();
        grid->SetBounds(bounds);
        grid->SetHeaderHeightDip(24.0f);
        grid->SetRowHeightDip(24.0f);
        grid->SetFocusable(false); // a press that takes no focus on its window
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        root->SetBounds(bounds);
        window.Host().SetRoot(std::move(root));
        window.SetMessageObserver(
            [](void* context, UINT message, WPARAM, LPARAM)
        {
            if (message == WM_CAPTURECHANGED)
                ++static_cast<GridSecondButtonScene*>(context)->captureChanges;
            return false;
        },
            this);
    }
    GridSecondButtonScene(const GridSecondButtonScene&)            = delete;
    GridSecondButtonScene& operator=(const GridSecondButtonScene&) = delete;
    GridSecondButtonScene(GridSecondButtonScene&&)                 = delete;
    GridSecondButtonScene& operator=(GridSecondButtonScene&&)      = delete;
    ~GridSecondButtonScene()
    {
        window.SetMessageObserver(nullptr, nullptr);
        static_cast<DxUi::Panel*>(window.Host().GetRoot())->ClearChildren(); // before the model and the delegate it borrows
    }

    void Send(UINT message, WPARAM buttons, D2D1_POINT_2F at)
    {
        const float scale = static_cast<float>(window.Host().GetDpi()) / 96.0f;
        static_cast<void>(SendMessageW(
            window.Hwnd(), message, buttons, MAKELPARAM(static_cast<int>(std::lround(at.x * scale)), static_cast<int>(std::lround(at.y * scale)))));
    }
    [[nodiscard]] bool HoldsCapture()
    {
        return GetCapture() == window.Hwnd() && window.Host().GetCapturedControl() == grid;
    }
    // A drag from `from` over `middle` to `to`, with a right click in its middle (at `clickAt`) or without one.
    void Drag(D2D1_POINT_2F from, D2D1_POINT_2F middle, D2D1_POINT_2F to, std::optional<D2D1_POINT_2F> clickAt)
    {
        Send(WM_LBUTTONDOWN, MK_LBUTTON, from);
        Send(WM_MOUSEMOVE, MK_LBUTTON, middle);
        Require(HoldsCapture(), "grid second button: the drag holds the capture");
        captureChanges = 0u;
        if (clickAt)
        {
            Send(WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, *clickAt);
            Send(WM_RBUTTONUP, MK_LBUTTON, *clickAt);
            Require(HoldsCapture() && captureChanges == 0u, "grid second button: a right click leaves the capture to the drag");
        }
        Send(WM_MOUSEMOVE, MK_LBUTTON, to);
        Require(HoldsCapture() && captureChanges == 0u, "grid second button: the drag holds the capture to its end");
        Send(WM_LBUTTONUP, 0u, to);
        Require(GetCapture() != window.Hwnd() && ! window.Host().GetCapturedControl(), "grid second button: the left release lets the capture go");
    }
};

// A second mouse button pressed and released while a column's edge is dragged leaves the drag alone: the left button's release
// ends it, with the width of the whole drag.
void TestGridRightClickLeavesAColumnResizeAlone()
{
    const auto width = [](bool rightClick)
    {
        GridSecondButtonScene scene;
        const std::optional<D2D1_RECT_F> cell = scene.grid->GetVisibleCellRect(0u, 0u);
        Require(cell.has_value(), "grid second button: the first cell is visible");
        const auto edge = [&](float offset) { return D2D1::Point2F(cell->right - 1.0f + offset, 12.0f); };
        scene.Drag(edge(0.0f), edge(20.0f), edge(50.0f), rightClick ? std::optional(edge(20.0f)) : std::nullopt);
        const auto pointer = scene.grid->DebugGetPointerState();
        Require(pointer.headerResizeDownCount == 1u && ! pointer.resizeActive, "grid second button: one resize, over at the left release");
        // Moves after the release resize nothing.
        const float released = scene.grid->CaptureColumnLayout()[0].widthDip;
        scene.Send(WM_MOUSEMOVE, 0u, edge(70.0f));
        Require(scene.grid->CaptureColumnLayout()[0].widthDip == released, "grid second button: the resize ended at the left release");
        return released;
    };
    const float whole = width(false);
    Require(whole > 150.0f, "grid second button: the drag widens the column");
    Require(width(true) == whole, "grid second button: a right click leaves a column resize alone");
}

// The same for the thumb of either scroll bar, with the right click on the thumb and, for the vertical one, over a row.
void TestGridRightClickLeavesAVerticalThumbDragAlone()
{
    enum class Click
    {
        None,
        OnThumb,
        OverARow,
    };
    const auto offset = [](Click click)
    {
        GridSecondButtonScene scene;
        const DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
        const auto state               = scene.grid->DebugGetScrollbarVisualState(theme);
        RequireRectHasArea(state.verticalThumbRect, "grid second button: a vertical thumb");
        const float x = (state.verticalThumbRect.left + state.verticalThumbRect.right) * 0.5f;
        const float y = (state.verticalThumbRect.top + state.verticalThumbRect.bottom) * 0.5f;
        std::optional<D2D1_POINT_2F> clickAt;
        if (click != Click::None)
            clickAt = D2D1::Point2F(click == Click::OnThumb ? x : 60.0f, y + 20.0f);
        scene.Drag(D2D1::Point2F(x, y), D2D1::Point2F(x, y + 20.0f), D2D1::Point2F(x, y + 50.0f), clickAt);
        Require(! scene.grid->DebugGetScrollbarVisualState(theme).verticalThumbDragging, "grid second button: the thumb drag is over at the left release");
        return scene.grid->GetVisibleWorkMetrics().verticalScrollDip;
    };
    const auto whole = offset(Click::None);
    Require(whole > 100.0f, "grid second button: the drag scrolls the rows");
    Require(offset(Click::OnThumb) == whole, "grid second button: a right click leaves a vertical thumb drag alone");
    Require(offset(Click::OverARow) == whole, "grid second button: a right click over a row leaves a vertical thumb drag alone");
}

void TestGridRightClickLeavesAHorizontalThumbDragAlone()
{
    const auto offset = [](bool rightClick)
    {
        GridSecondButtonScene scene;
        const DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
        const auto state               = scene.grid->DebugGetScrollbarVisualState(theme);
        RequireRectHasArea(state.horizontalThumbRect, "grid second button: a horizontal thumb");
        const auto thumb = [&](float moved)
        {
            return D2D1::Point2F((state.horizontalThumbRect.left + state.horizontalThumbRect.right) * 0.5f + moved,
                                 (state.horizontalThumbRect.top + state.horizontalThumbRect.bottom) * 0.5f);
        };
        scene.Drag(thumb(0.0f), thumb(20.0f), thumb(50.0f), rightClick ? std::optional(thumb(20.0f)) : std::nullopt);
        Require(! scene.grid->DebugGetScrollbarVisualState(theme).horizontalThumbDragging, "grid second button: the thumb drag is over at the left release");
        const std::optional<D2D1_RECT_F> cell = scene.grid->GetVisibleCellRect(0u, 1u);
        Require(cell.has_value(), "grid second button: the second column is visible");
        return cell->left;
    };
    const float whole = offset(false);
    Require(whole < 100.0f, "grid second button: the drag scrolls the columns");
    Require(offset(true) == whole, "grid second button: a right click leaves a horizontal thumb drag alone");
}

// A header press that has not moved still sorts at the left button's release.
void TestGridRightClickLeavesAHeaderPressAlone()
{
    const D2D1_POINT_2F header = D2D1::Point2F(50.0f, 12.0f);
    GridSecondButtonScene scene;
    scene.Drag(header, header, header, header);
    Require(scene.delegate.sortRequestedCount == 1u && scene.delegate.lastSortSpec.columnIndex == 0u,
            "grid second button: a right click leaves a header press alone");
}

// A header drag still drops its column once, where the left button is released.
void TestGridRightClickLeavesAHeaderReorderAlone()
{
    const D2D1_POINT_2F header = D2D1::Point2F(50.0f, 12.0f);
    GridSecondButtonScene scene;
    const D2D1_POINT_2F middle = D2D1::Point2F(100.0f, 12.0f);
    scene.Drag(header, middle, D2D1::Point2F(220.0f, 12.0f), middle);
    const auto layout  = scene.grid->CaptureColumnLayout();
    const auto pointer = scene.grid->DebugGetPointerState();
    Require(layout[0].columnId == L"col-1" && layout[1].columnId == L"col-0" && layout[2].columnId == L"col-2" && ! pointer.reorderActive &&
                pointer.headerReorderStartCount == 1u && pointer.headerReorderCommitCount == 1u && scene.delegate.sortRequestedCount == 0u,
            "grid second button: a right click leaves a header reorder drag alone");
}

// A right click with no gesture: the row under it is selected and its menu asked for once, and nothing holds the capture after it.
void TestGridRightClickAloneSelectsItsRowAndAsksForItsMenu()
{
    GridSecondButtonScene scene;
    const D2D1_POINT_2F row = D2D1::Point2F(60.0f, 24.0f + 24.0f * 1.5f);
    scene.Send(WM_RBUTTONDOWN, MK_RBUTTON, row);
    scene.Send(WM_RBUTTONUP, 0u, row);
    Require(scene.delegate.contextMenuCount == 1u && scene.delegate.lastContextMenuRow == 1u && scene.delegate.selectionChangedCount == 1u &&
                scene.grid->GetSelectionModel().GetCount() == 1u && GetCapture() != scene.window.Hwnd() && ! scene.window.Host().GetCapturedControl(),
            "grid second button: a right click alone selects its row, asks for its menu once and holds nothing");
}

// A gesture whose left release never reaches the window ends when the right button's release leaves no button down, and when the
// pointer moves with no button down after the application released the host's capture: nothing resizes, scrolls or is dropped.
void TestGridDragEndsWhenItsLeftReleaseIsLost()
{
    using namespace DxUi;
    std::string failed;
    for (const char* gesture : {"a column resize", "a header reorder", "a vertical thumb", "a horizontal thumb"})
    {
        for (const bool rightClick : {true, false})
        {
            GridSecondButtonScene scene;
            const std::string_view name{gesture};
            const std::optional<D2D1_RECT_F> cell = scene.grid->GetVisibleCellRect(0u, 0u);
            Require(cell.has_value(), "grid lost left release: the first cell is visible");
            const auto bars      = scene.grid->DebugGetScrollbarVisualState(MakeDefaultThemePalette(true));
            const auto middle    = [](const D2D1_RECT_F& rect) { return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f); };
            const bool vertical  = name == "a vertical thumb";
            D2D1_POINT_2F origin = D2D1::Point2F(50.0f, 12.0f);
            if (name == "a column resize")
                origin = D2D1::Point2F(cell->right - 1.0f, 12.0f);
            else if (vertical)
                origin = middle(bars.verticalThumbRect);
            else if (name == "a horizontal thumb")
                origin = middle(bars.horizontalThumbRect);
            const auto at    = [&](float travel) { return D2D1::Point2F(origin.x + (vertical ? 0.0f : travel), origin.y + (vertical ? travel : 0.0f)); };
            const auto state = [&]
            {
                const auto metrics = scene.grid->GetVisibleWorkMetrics();
                return std::tuple(scene.grid->CaptureColumnLayout()[0].widthDip, metrics.verticalScrollDip, metrics.horizontalScrollDip);
            };
            const auto dragging = [&]
            {
                const auto pointer = scene.grid->DebugGetPointerState();
                const auto shown   = scene.grid->DebugGetScrollbarVisualState(MakeDefaultThemePalette(true));
                return pointer.resizeActive || pointer.reorderActive || shown.verticalThumbDragging || shown.horizontalThumbDragging;
            };
            scene.Send(WM_LBUTTONDOWN, MK_LBUTTON, at(0.0f));
            scene.Send(WM_MOUSEMOVE, MK_LBUTTON, at(20.0f));
            Require(scene.HoldsCapture() && dragging(), "grid lost left release: the drag is on and holds the capture");
            const auto before = state();
            if (rightClick)
            {
                scene.Send(WM_RBUTTONDOWN, MK_RBUTTON, at(20.0f));
                scene.Send(WM_RBUTTONUP, 0u, at(20.0f));
            }
            else
            {
                scene.window.Host().ReleaseMouseCapture();
            }
            const bool ended = ! dragging();
            scene.Send(WM_MOUSEMOVE, 0u, at(40.0f));
            const auto pointer = scene.grid->DebugGetPointerState();
            if (ended != rightClick || dragging() || state() != before || GetCapture() == scene.window.Hwnd() || scene.window.Host().GetCapturedControl() ||
                pointer.headerReorderCommitCount != 0u || scene.grid->CaptureColumnLayout()[0].columnId != L"col-0" || scene.delegate.sortRequestedCount != 0u)
                failed.append(failed.empty() ? "" : "; ").append(gesture).append(rightClick ? " (a right click)" : " (the host's capture released)");
        }
    }
    const bool passed = failed.empty();
    failed.insert(0u, "grid lost left release: a drag goes on without its button and its capture: ");
    Require(passed, failed.c_str());
}

void TestGridHeaderResizeZoneRequestsHorizontalResizeCursor()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    MultiRowGridModel model(3u);
    grid->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));

    Require(host.DebugResolveCursorKindForPoint(D2D1::Point2F(40.0f, 12.0f)) == WindowHostCursorKind::Default,
            "grid normal header body uses the default cursor");
    Require(host.DebugResolveCursorKindForPoint(D2D1::Point2F(178.0f, 12.0f)) == WindowHostCursorKind::HorizontalResize,
            "grid header resize hit zone requests the horizontal resize cursor");

    Require(grid->OnMouseDown(host, D2D1::Point2F(178.0f, 12.0f), false, 0), "grid starts resize from the resize cursor zone");
    host.CaptureMouse(grid);
    Require(host.DebugResolveCursorKindForPoint(D2D1::Point2F(80.0f, 90.0f)) == WindowHostCursorKind::HorizontalResize,
            "active grid resize capture keeps the horizontal resize cursor");
}

void TestGridHeaderBusyColumnAloneDoesNotAnimate()
{
    using namespace DxUi;

    WindowHost host;
    Grid grid;
    grid.SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));

    GridCellData cellData;
    cellData.kind = GridCellKind::Text;
    cellData.text = L"Ready";
    SingleCellGridModel model(std::move(cellData));
    grid.SetModel(&model);
    grid.SetHeaderBusyColumn(0u);

    Require(! grid.Tick(host, 0u), "header busy column alone does not request animation ticks");
}

void TestGridCompactDensityShrinksHeaderAndRowMetrics()
{
    using namespace DxUi;

    struct Metrics final
    {
        float headerHeightDip = 0.0f;
        float rowHeightDip    = 0.0f;
    };

    const auto captureMetrics = [](Density density) noexcept
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 220.0f));
        grid->SetRowHeightDip(46.0f);
        grid->SetHeaderHeightDip(30.0f);

        MultiRowGridModel model(4u);
        grid->SetModel(&model);

        host.SetRoot(std::move(root));
        static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 220.0f));

        ThemePalette theme = MakeDefaultThemePalette(true);
        theme.density      = density;
        host.SetTheme(theme);

        const GridCellLayoutMetrics row0 = grid->GetCellLayoutMetrics(host, 0u, 0u);
        const GridCellLayoutMetrics row1 = grid->GetCellLayoutMetrics(host, 1u, 0u);
        return Metrics{
            .headerHeightDip = row0.cellRect.top - grid->GetBounds().top,
            .rowHeightDip    = row1.cellRect.top - row0.cellRect.top,
        };
    };

    const Metrics standard = captureMetrics(Density::Standard);
    const Metrics compact  = captureMetrics(Density::Compact);

    Require(standard.headerHeightDip > 0.0f, "standard grid exposes a measurable header height");
    Require(standard.rowHeightDip > 0.0f, "standard grid exposes a measurable row height");
    Require(compact.headerHeightDip > 0.0f, "compact grid exposes a measurable header height");
    Require(compact.rowHeightDip > 0.0f, "compact grid exposes a measurable row height");
    Require(compact.headerHeightDip < standard.headerHeightDip, "compact grid density reduces the effective header height");
    Require(compact.rowHeightDip < standard.rowHeightDip, "compact grid density reduces the effective row height");
}

void TestGridEffectiveRowHeightBypassesDensityScaling()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    grid->SetHeaderHeightDip(0.0f);
    grid->SetRowHeightDip(46.0f);
    grid->SetEffectiveRowHeightDip(24.0f);

    MultiRowGridModel model(2u);
    grid->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));

    ThemePalette compactTheme = MakeDefaultThemePalette(true);
    compactTheme.density      = Density::Compact;
    host.SetTheme(compactTheme);

    GridCellLayoutMetrics row0 = grid->GetCellLayoutMetrics(host, 0u, 0u);
    GridCellLayoutMetrics row1 = grid->GetCellLayoutMetrics(host, 1u, 0u);
    RequireFloatNear(row1.cellRect.top - row0.cellRect.top, 24.0f, 0.5f, "effective row height is not compact-density scaled");

    grid->SetRowHeightDip(46.0f);
    row0 = grid->GetCellLayoutMetrics(host, 0u, 0u);
    row1 = grid->GetCellLayoutMetrics(host, 1u, 0u);
    Require(row1.cellRect.top - row0.cellRect.top < 46.0f, "SetRowHeightDip returns to density-scaled row metrics");
}

void TestGridRowMetricsClampToSegoeVariableBodyLineHeight()
{
    using namespace DxUi;

    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));
    grid->SetRowHeightDip(12.0f);
    grid->SetHeaderHeightDip(0.0f);

    MultiRowGridModel model(2u);
    grid->SetModel(&model);

    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));

    ThemePalette compactTheme = MakeDefaultThemePalette(true);
    compactTheme.density      = Density::Compact;
    host.SetTheme(compactTheme);

    const GridCellLayoutMetrics row0 = grid->GetCellLayoutMetrics(host, 0u, 0u);
    const GridCellLayoutMetrics row1 = grid->GetCellLayoutMetrics(host, 1u, 0u);
    RequireFloatNear(row1.cellRect.top - row0.cellRect.top,
                     kMinimumInteractiveTextRowHeightDip,
                     0.5f,
                     "grid compact rows clamp to the shared Segoe UI Variable body line-height minimum");
}

// Copy carries the complete model values, never what the trimmed paint shows. Every multiline cell of this grid is trimmed (hovering
// offers its value, which only a clipped or omitted cell does) and holds what a consumer's data does: CR LF and U+2028 and U+2029
// paragraph breaks, a zero-width-joiner emoji, a 5,000-unit word, decomposed accents, Arabic, trailing separators the paint ignores.
// Ctrl+C and OnCopy put those values on the clipboard exactly (every unit, across rows and columns, in display order), quoting any
// field containing a quote, tab or line break and doubling embedded quotes.
void TestGridCopyOfTrimmedMultilineCellsIsExact()
{
    using namespace DxUi;
    using namespace GridMultilineFixtures;
    const std::vector<std::vector<std::wstring>> values{
        {L"Première ligne\r\nDeuxième ligne\r\nTroisième ligne masquée",
         L"Un\u2028Deux\u2028Trois\u2028Quatre",
         L"Équipe \U0001F468\u200D\U0001F469\u200D\U0001F467\nAppareil \U0001F4F7\nAgrumes \U0001F34A"},
        {std::wstring(5000u, L'\u00E9'), L"Cre\u0301me bru\u0302le\u0301e\nDeuxie\u0300me ligne\nTroisie\u0300me ligne", L"Ligne A\r\nLigne B\r\nLigne C\r\n"},
        {L"\u2029Début\u2029Milieu\u2029Fin", L"مرحبا بالعالم\nالسطر الثاني\nالسطر الثالث", L"Fin de ligne avec espace \r\nsuite masquée\u2028\u2028"},
    };
    AttachedHostWindow window(WindowHost::PresentationMode::CompositionSwapChain);
    ConfigureHostPlace(window, 96u, false, Density::Standard, D2D1::SizeF(520.0f, 360.0f));
    TextTableModel model(values, {150.0f, 150.0f, 150.0f});
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(10.0f, 10.0f, 510.0f, 350.0f));
    grid->SetHeaderHeightDip(30.0f);
    grid->SetRowHeightDip(48.0f);
    grid->SetLineClamp(2u);
    grid->SetModel(&model);
    window.Host().SetRoot(std::move(root));
    const auto detachModel = wil::scope_exit([&] { grid->SetModel(nullptr); });
    static_cast<void>(CaptureWindow(window, "a grid of trimmed multiline cells"));
    Require(grid->DebugGetTextLayoutStatistics().displayCapacity > 0u, "the grid laid out omitted tails");
    for (size_t row = 0u; row < values.size(); ++row)
        for (size_t column = 0u; column < values[row].size(); ++column)
        {
            window.Host().ClearTooltip();
            const D2D1_RECT_F cell = grid->GetCellLayoutMetrics(window.Host(), row, column).cellRect;
            Require(grid->OnMouseMove(window.Host(), D2D1::Point2F((cell.left + cell.right) * 0.5f, (cell.top + cell.bottom) * 0.5f), 0u),
                    "the cell is hovered");
            Require(window.Host().HasTooltip() && window.Host().GetTooltipText() == values[row][column],
                    "the cell is trimmed and its tooltip is the complete value");
        }

    const auto expected = [&](std::span<const size_t> rows, std::span<const size_t> columns)
    {
        std::wstring text;
        for (const size_t row : rows)
        {
            if (! text.empty())
                text.append(L"\r\n");
            for (size_t index = 0u; index < columns.size(); ++index)
            {
                if (index != 0u)
                    text.push_back(L'\t');
                const std::wstring& field = values[row][columns[index]];
                const bool quote          = field.find_first_of(L"\"\t\r\n\v\f\x85\u2028\u2029") != std::wstring::npos;
                if (! quote)
                {
                    text.append(field);
                    continue;
                }
                text.push_back(L'\"');
                for (const wchar_t codeUnit : field)
                {
                    text.push_back(codeUnit);
                    if (codeUnit == L'\"')
                        text.push_back(L'\"');
                }
                text.push_back(L'\"');
            }
        }
        return text;
    };
    const auto copied = [&](const char* context)
    {
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "the clipboard starts with a sentinel");
        Require(grid->OnKeyDown(window.Host(), 'C', MK_CONTROL), context);
        const std::optional<std::wstring> text = ReadClipboardUnicodeTextForTest(window.Hwnd());
        Require(text.has_value(), "Ctrl+C wrote the clipboard");
        return text.value_or(std::wstring{});
    };
    constexpr std::array<size_t, 3> allRows{0u, 1u, 2u};
    constexpr std::array<size_t, 3> modelOrder{0u, 1u, 2u};
    Require(grid->OnKeyDown(window.Host(), 'A', MK_CONTROL), "Ctrl+A selects every row");
    const std::wstring everything = copied("Ctrl+C copies the selected trimmed cells");
    const std::wstring wanted     = expected(allRows, modelOrder);
    if (everything != wanted)
        std::cerr << "    [DIFFERENCE] copied " << everything.size() << " units, expected " << wanted.size() << '\n';
    Require(everything == wanted, "Ctrl+C copies every trimmed cell exactly: every unit of every value, across rows and columns");
    Require(everything.find(std::wstring(5000u, L'\u00E9')) != std::wstring::npos, "the 5,000-unit word is whole");
    // One row at a time, through OnCopy as well as the key.
    for (size_t row = 0u; row < values.size(); ++row)
    {
        grid->GetSelectionModel().SetSingle(model.GetStableRowId(row));
        Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "the clipboard starts with a sentinel");
        Require(grid->OnCopy(window.Host()), "OnCopy copies one row");
        const std::optional<std::wstring> one = ReadClipboardUnicodeTextForTest(window.Hwnd());
        const std::array<size_t, 1> rows{row};
        Require(one.has_value() && one.value() == expected(rows, modelOrder), "OnCopy copies one trimmed row exactly");
        Require(copied("Ctrl+C copies one row") == expected(rows, modelOrder), "Ctrl+C copies one trimmed row exactly");
    }
    // The columns in the order the user arranged them.
    const std::array columnLayout{GridColumnLayoutEntry{.columnId = L"c2", .displayIndex = 0u, .widthDip = 150.0f},
                                  GridColumnLayoutEntry{.columnId = L"c0", .displayIndex = 1u, .widthDip = 150.0f},
                                  GridColumnLayoutEntry{.columnId = L"c1", .displayIndex = 2u, .widthDip = 150.0f}};
    grid->ApplyColumnLayout(columnLayout);
    static_cast<void>(CaptureWindow(window, "the columns in another order"));
    Require(grid->OnKeyDown(window.Host(), 'A', MK_CONTROL), "Ctrl+A selects every row again");
    constexpr std::array<size_t, 3> displayOrder{2u, 0u, 1u};
    Require(copied("Ctrl+C copies the reordered columns") == expected(allRows, displayOrder), "copy follows the display order of the columns");

    // With nothing selected Ctrl+C belongs to the application, and the clipboard keeps what it holds.
    grid->GetSelectionModel().Clear();
    Require(SetClipboardUnicodeTextForTest(window.Hwnd(), L"sentinel"), "the clipboard starts with a sentinel");
    Require(! grid->OnKeyDown(window.Host(), 'C', MK_CONTROL), "Ctrl+C with nothing selected is left unhandled");
    Require(ReadClipboardUnicodeTextForTest(window.Hwnd()) == std::optional<std::wstring>(L"sentinel"), "Ctrl+C with nothing selected keeps the clipboard");
}

// The retained-layout tables (DxUi.Internal.h): 32 ways a set, a mixed 64-bit key hash choosing the set. A table doubles while a set
// is full of the values of the current and the previous paint, stops at its ceiling, evicts the least recently used way of a full set
// there, and halves by one step per paint while a paint uses under an eighth of it, down to its first 32 entries. The Grid's ceiling is
// 16,384 entries, which a window would need 16,385 distinct cells to pass, so the real tables run here with synthetic entries at that
// ceiling (the Rendering suite runs a grid at a lowered one).
void TestGridTextLayoutTableStopsAtItsCeilingEvictsTheLeastRecentlyUsedAndHalves()
{
    using namespace DxUi;
    struct Entry
    {
        std::wstring text;
        uint64_t keyHash = 0u;
        uint64_t lastUse = 0u;
        std::shared_ptr<int> layout;
    };
    constexpr size_t initialEntries = 32u;
    const Grid probe;
    const size_t ceiling = probe.DebugGetTextLayoutEntryLimit();
    Require(ceiling == 16384u, "the grid's layout tables stop at 16,384 entries");
    const auto keyOf  = [](size_t value) { return L"valeur " + std::to_wstring(value); };
    const auto hashOf = [](const std::wstring& key) { return HashTextLayoutKey(key, 100.0f, 40.0f, 0u); };

    // A table and what a paint does to it, as the grid does: a paint starts a generation, looks its values up (each found, or
    // rebuilt in the entry the table offers) and ends by releasing what it did not use.
    struct Bed
    {
        std::vector<Entry> table;
        size_t maximumEntries = 0u;
        uint64_t generation   = 1u;
        uint64_t hits         = 0u;
        uint64_t misses       = 0u;

        void BeginPaint()
        {
            ++generation;
            hits   = 0u;
            misses = 0u;
        }

        void Touch(size_t value)
        {
            const std::wstring key = L"valeur " + std::to_wstring(value);
            const uint64_t hash    = HashTextLayoutKey(key, 100.0f, 40.0f, 0u);
            bool hit               = false;
            Entry& entry           = FindTextLayoutEntry(
                table, hash, generation, initialEntries, maximumEntries, [&](const Entry& candidate) { return candidate.text == key; }, hit);
            Require(table.size() <= maximumEntries, "a table never grows past its ceiling");
            if (hit)
                ++hits;
            else
            {
                ++misses;
                entry.text    = key;
                entry.keyHash = hash;
                entry.layout  = std::make_shared<int>(static_cast<int>(value));
            }
            entry.lastUse = generation;
            Require(entry.text == key && entry.layout && *entry.layout == static_cast<int>(value),
                    "a lookup returns the entry of its own value, never another's");
        }

        void EndPaint()
        {
            EndTextLayoutPaint(table, generation, initialEntries, [](Entry& entry) noexcept { entry.layout.reset(); });
        }

        [[nodiscard]] size_t LiveLayouts() const
        {
            return static_cast<size_t>(std::ranges::count_if(table, [](const Entry& entry) { return static_cast<bool>(entry.layout); }));
        }

        [[nodiscard]] bool Holds(size_t value) const
        {
            const std::wstring key = L"valeur " + std::to_wstring(value);
            return std::ranges::any_of(table, [&](const Entry& entry) { return entry.layout && entry.text == key; });
        }
    };

    // Growth: more distinct values than the ceiling holds, in every paint.
    Bed big;
    big.maximumEntries      = ceiling;
    constexpr size_t values = 20000u;
    for (int paint = 1; paint <= 3; ++paint)
    {
        big.BeginPaint();
        for (size_t value = 0u; value < values; ++value)
            big.Touch(value);
        std::cout << "Grid layout table at its ceiling, paint " << paint << ": " << values << " values, " << big.hits << " hits, " << big.misses
                  << " misses, table " << big.table.size() << " entries\n";
        Require(big.table.size() == ceiling, "a table that more values than it holds fill grows to its ceiling and no further");
        Require(big.hits + big.misses == values, "every lookup hit or rebuilt its entry");
        Require(paint == 1 ? big.hits == 0u : big.hits > 0u, "the first paint builds everything; later paints hit what the table kept");
        Require(big.misses >= values - ceiling, "a table holds no more layouts than its entries, so the rest are rebuilt");
        big.EndPaint();
        Require(big.LiveLayouts() <= ceiling, "the table holds at most its ceiling of layouts");
    }

    // Halving: paints that use a few values return the excess, one halving a paint, down to the first 32 entries, and the values
    // in use are still found after every step.
    size_t entries = big.table.size();
    for (const size_t used : {100u, 100u, 100u, 100u, 100u, 100u, 3u, 3u, 3u, 3u, 3u, 3u})
    {
        big.BeginPaint();
        for (size_t value = 0u; value < used; ++value)
            big.Touch(value);
        big.EndPaint();
        const bool halves = entries > initialEntries && used * 8u < entries;
        entries           = halves ? entries / 2u : entries;
        std::cout << "Grid layout table halving: " << used << " values used, table " << big.table.size() << " entries\n";
        Require(big.table.size() == entries, "a paint that uses under an eighth of a table halves it, once");
    }
    Require(big.table.size() == initialEntries, "a table that little is used returns to its first 32 entries");
    big.BeginPaint();
    for (size_t value = 0u; value < 3u; ++value)
        big.Touch(value);
    Require(big.hits == 3u && big.misses == 0u, "the few values in use were kept through every halving");

    // Eviction at the ceiling, on a table of 64 entries (two sets): in a paint that meets new values, a full set whose ways all
    // belong to the current and the previous paint gives up a least recently used way, one of the previous paint's, for a new value.
    // (What a paint did not use is released when it ends, so this is checked while the paint runs.)
    Bed tight;
    tight.maximumEntries = 64u;
    tight.table.resize(64u);
    const size_t setOfZero = FindTextLayoutSetStart(hashOf(keyOf(0u)), 64u);
    std::vector<size_t> inSet;
    for (size_t value = 1000u; inSet.size() < 33u; ++value)
        if (FindTextLayoutSetStart(hashOf(keyOf(value)), 64u) == setOfZero)
            inSet.push_back(value);
    tight.BeginPaint();
    for (size_t index = 0u; index < 16u; ++index)
        tight.Touch(inSet[index]);
    tight.EndPaint();
    tight.BeginPaint();
    for (size_t index = 16u; index < 32u; ++index)
        tight.Touch(inSet[index]); // The first 16 are the previous paint's: they fill the set with these.
    for (size_t index = 0u; index < 32u; ++index)
        Require(tight.Holds(inSet[index]), "a set holds the 16 values of the previous paint and the 16 of this one");
    tight.Touch(inSet[32]);
    size_t olderLeft = 0u;
    size_t newerLeft = 0u;
    for (size_t index = 0u; index < 16u; ++index)
        olderLeft += tight.Holds(inSet[index]) ? 1u : 0u;
    for (size_t index = 16u; index < 32u; ++index)
        newerLeft += tight.Holds(inSet[index]) ? 1u : 0u;
    std::cout << "Grid layout table eviction: of the 16 older values of the set " << olderLeft << " keep a layout, of the 16 newer " << newerLeft
              << ", and the new one is " << (tight.Holds(inSet[32]) ? "held" : "missing") << '\n';
    Require(tight.Holds(inSet[32]) && olderLeft == 15u && newerLeft == 16u,
            "a full set at the ceiling evicts one least recently used way, one the previous paint used, for a new value");
    Require(tight.table.size() == 64u, "the small table kept its ceiling");
    tight.EndPaint();
}

// A grid whose selection delegate replaces every control stops using itself after the click, the arrow key or the
// Ctrl+A that changed its selection (AddressSanitizer catches one that does not).
void TestGridSelectionDelegateReplacementStopsTheInput()
{
    using namespace DxUi;
    struct ReplacingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void()> onSelection;
        void OnGridSelectionChanged(Grid& /*sender*/) override
        {
            if (onSelection)
                onSelection();
        }
    };
    const auto run = [](std::string_view name, auto&& input)
    {
        // The model and the delegate outlive the host, whose grid still holds them when a check fails.
        MultiRowGridModel model(12u);
        ReplacingDelegate delegate;
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        host.SetRoot(std::move(root));
        host.SetFocusControl(grid);
        bool replaced        = false;
        delegate.onSelection = [&]
        {
            if (! replaced)
            {
                replaced = true;
                host.SetRoot(std::make_unique<Panel>());
            }
        };
        input(host, *grid);
        Require(replaced, std::format("{}: the selection's delegate replaced the controls", name).c_str());
    };
    run("Grid click", [](WindowHost& host, Grid& grid) { static_cast<void>(grid.OnMouseDown(host, D2D1::Point2F(60.0f, 80.0f), false, 0u)); });
    run("Grid Down", [](WindowHost& host, Grid& grid) { static_cast<void>(grid.OnKeyDown(host, VK_DOWN, 0u)); });
    run("Grid Ctrl+A", [](WindowHost& host, Grid& grid) { static_cast<void>(grid.OnSelectAll(host)); });
}

// Collapsing the group of the selected row, by the Left key or a press on the group's header, changes the selection too: a
// grid whose selection delegate then replaces every control neither reads itself again (AddressSanitizer catches one that
// does) nor invalidates the replacement.
void TestGridGroupCollapseSelectionDelegateReplacementStopsTheInput()
{
    using namespace DxUi;
    struct ReplacingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridGroupToggled;
        using IGridDelegate::OnGridSelectionChanged;
        explicit ReplacingDelegate(GroupedGridModel& groups) : model(&groups)
        {
        }
        void OnGridGroupToggled(uint64_t groupStableId, bool collapsed) override
        {
            Require(model->SetGroupCollapsed(groupStableId, collapsed), "the delegate collapses the requested group");
        }
        void OnGridSelectionChanged(Grid& /*sender*/) override
        {
            if (onSelection)
                onSelection();
        }
        GroupedGridModel* model = nullptr;
        std::function<void()> onSelection;
    };
    const auto run = [](std::string_view name, auto&& input)
    {
        // The model and the delegate outlive the host, whose grid still holds them when a check fails.
        GroupedGridModel model(6u);
        model.SetGroups({
            GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
            GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
        });
        ReplacingDelegate delegate(model);
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        grid->GetSelectionModel().SetSingle(model.GetStableRowId(0u));
        host.SetRoot(std::move(root));
        bool replaced          = false;
        uint64_t invalidations = 0u;
        delegate.onSelection   = [&]
        {
            if (! replaced)
            {
                replaced = true;
                host.SetRoot(std::make_unique<Panel>());
                invalidations = host.DebugGetInvalidateCount();
            }
        };
        Require(input(host, *grid), std::format("{}: the collapse is handled", name).c_str());
        Require(replaced && model.IsGroupCollapsed(10u),
                std::format("{}: the group collapsed and the selection's delegate replaced the controls", name).c_str());
        Require(host.DebugGetInvalidateCount() == invalidations, std::format("{}: the destroyed grid never invalidates the replacement", name).c_str());
    };
    run("Grid Left in a group", [](WindowHost& host, Grid& grid) { return grid.OnKeyDown(host, VK_LEFT, 0u); });
    run("Grid group header press", [](WindowHost& host, Grid& grid) { return grid.OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0u); });
}

// A model change that changes the selection runs the selection's delegate too: the application's own (NotifyDataChanged,
// SetModel, SetSelectionMode), and a checkbox toggle whose delegate takes the selected row away, as a list of things to do
// drops one that is done. A grid whose selection delegate then replaces every control neither reads itself again
// (AddressSanitizer catches one that does) nor invalidates the replacement.
void TestGridSelectionDelegateReplacementDuringModelChangesStopsTheGrid()
{
    using namespace DxUi;
    struct ReplacingDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridCheckboxToggled;
        using IGridDelegate::OnGridSelectionChanged;
        void OnGridCheckboxToggled(size_t /*rowIndex*/, size_t /*columnIndex*/, bool /*checked*/) override
        {
            if (onCheckbox)
                onCheckbox();
        }
        void OnGridSelectionChanged(Grid& /*sender*/) override
        {
            if (onSelection)
                onSelection();
        }
        std::function<void()> onCheckbox;
        std::function<void()> onSelection;
    };
    const auto run = [](std::string_view name, auto&& change)
    {
        // The model and the delegate outlive the host, whose grid still holds them when a check fails.
        CheckboxGridModel model(1u);
        model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}, CheckboxGridModel::Row{.label = L"Gamma"}});
        ReplacingDelegate delegate;
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
        grid->SetModel(&model);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        grid->GetSelectionModel().SetSingle(model.GetStableRowId(2u));
        grid->SetDelegate(&delegate);
        host.SetRoot(std::move(root));
        delegate.onCheckbox    = [&] { model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}}); };
        bool replaced          = false;
        uint64_t invalidations = 0u;
        delegate.onSelection   = [&]
        {
            if (! replaced)
            {
                replaced = true;
                host.SetRoot(std::make_unique<Panel>());
                invalidations = host.DebugGetInvalidateCount();
            }
        };
        change(host, *grid, model);
        Require(replaced, std::format("{}: the selection's delegate replaced the controls", name).c_str());
        Require(host.DebugGetInvalidateCount() == invalidations, std::format("{}: the destroyed grid never invalidates the replacement", name).c_str());
    };
    run("Grid::NotifyDataChanged",
        [](WindowHost& /*host*/, Grid& grid, CheckboxGridModel& model)
    {
        model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}});
        grid.NotifyDataChanged();
    });
    run("Grid::SetModel", [](WindowHost& /*host*/, Grid& grid, CheckboxGridModel& /*model*/) { grid.SetModel(nullptr); });
    run("Grid::SetSelectionMode",
        [](WindowHost& /*host*/, Grid& grid, CheckboxGridModel& model)
    {
        grid.GetSelectionModel().Toggle(model.GetStableRowId(0u));
        grid.SetSelectionMode(GridSelectionMode::Single);
    });
    run("Grid checkbox Space", [](WindowHost& host, Grid& grid, CheckboxGridModel& /*model*/) {
        Require(grid.OnKeyDown(host, VK_SPACE, 0u), "Space on the selected row toggles its checkbox");
    });
}

void TestGridToggleDelegatesMayDestroyTheGridBeforeReturning()
{
    using namespace DxUi;
    struct CheckboxDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridCheckboxToggled;
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void(Grid&)> onCheckbox;
        std::function<void()> onSelection;
        void OnGridCheckboxToggled(Grid& sender, size_t, size_t, bool) override
        {
            if (onCheckbox)
            {
                onCheckbox(sender);
            }
        }
        void OnGridSelectionChanged(Grid&) override
        {
            if (onSelection)
            {
                onSelection();
            }
        }
    };

    const auto runCheckbox = [](std::string_view name, bool nestedNotify)
    {
        CheckboxGridModel model(0u);
        model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}, CheckboxGridModel::Row{.label = L"Gamma"}});
        CheckboxDelegate delegate;
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 360.0f, 240.0f));
        grid->SetModel(&model);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        grid->GetSelectionModel().SetSingle(model.GetStableRowId(2u));
        grid->SetDelegate(&delegate);
        host.SetRoot(std::move(root));
        bool replaced        = false;
        delegate.onSelection = [&]
        {
            if (! replaced)
            {
                replaced = true;
                host.SetRoot(std::make_unique<Panel>());
            }
        };
        delegate.onCheckbox = [&](Grid& sender)
        {
            if (nestedNotify)
            {
                model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}});
                sender.NotifyDataChanged();
            }
            else
            {
                host.SetRoot(std::make_unique<Panel>());
                replaced = true;
            }
        };

        Require(! grid->RequestToggleCheckboxCell(host, 2u, 0u), std::format("{}: the request reports that its Grid was destroyed", name).c_str());
        Require(replaced, std::format("{}: the checkbox callback destroyed the Grid directly or through NotifyDataChanged", name).c_str());
    };
    runCheckbox("Grid checkbox callback destroys Grid", false);
    runCheckbox("Grid checkbox callback publishes a removal", true);

    struct GroupDelegate final : IGridDelegate
    {
        using IGridDelegate::OnGridGroupToggled;
        using IGridDelegate::OnGridSelectionChanged;
        std::function<void(Grid&, uint64_t, bool)> onGroup;
        std::function<void()> onSelection;
        void OnGridGroupToggled(Grid& sender, uint64_t groupId, bool collapsed) override
        {
            if (onGroup)
            {
                onGroup(sender, groupId, collapsed);
            }
        }
        void OnGridSelectionChanged(Grid&) override
        {
            if (onSelection)
            {
                onSelection();
            }
        }
    };
    const auto runGroup = [](std::string_view name, bool nestedNotify, auto&& input)
    {
        GroupedGridModel model(6u);
        model.SetGroups({
            GroupedGridModel::Group{.stableId = 10u, .title = L"Favorites", .startRowIndex = 0u, .rowCount = 2u},
            GroupedGridModel::Group{.stableId = 20u, .title = L"Folders", .startRowIndex = 3u, .rowCount = 2u},
        });
        GroupDelegate delegate;
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(32.0f);
        grid->SetModel(&model);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        grid->GetSelectionModel().SetSingle(model.GetStableRowId(0u));
        grid->SetDelegate(&delegate);
        host.SetRoot(std::move(root));
        bool replaced        = false;
        delegate.onSelection = [&]
        {
            if (! replaced)
            {
                replaced = true;
                host.SetRoot(std::make_unique<Panel>());
            }
        };
        delegate.onGroup = [&](Grid& sender, uint64_t groupId, bool collapsed)
        {
            Require(model.SetGroupCollapsed(groupId, collapsed), "the group callback applies its requested state");
            if (nestedNotify)
            {
                sender.NotifyDataChanged();
            }
            else
            {
                host.SetRoot(std::make_unique<Panel>());
                replaced = true;
            }
        };
        static_cast<void>(input(host, *grid));
        Require(replaced, std::format("{}: the group callback destroyed the Grid directly or through NotifyDataChanged", name).c_str());
    };

    runGroup("Grid group header callback destroys Grid", false, [](WindowHost& host, Grid& grid) {
        return grid.OnMouseDown(host, D2D1::Point2F(40.0f, 46.0f), false, 0u);
    });
    runGroup("Grid keyboard group callback publishes a collapse", true, [](WindowHost& host, Grid& grid) { return grid.OnKeyDown(host, VK_LEFT, 0u); });
    runGroup("Grid ApplyGroupLayout callback publishes a collapse",
             true,
             [](WindowHost&, Grid& grid)
    {
        const std::array layout{GridGroupLayoutEntry{.groupStableId = 10u, .collapsed = true}};
        grid.ApplyGroupLayout(layout);
    });
}

// A grid press or double click that focuses the grid, given a focus callback that replaces every control, touches the
// destroyed grid no further (AddressSanitizer catches one that does).
void TestGridInputLeavesAGridTheFocusCallbackDestroyed()
{
    using namespace DxUi;
    MultiRowGridModel model(12u);
    const auto add = [&](Panel& root)
    {
        auto* grid = root.AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 40.0f, 360.0f, 240.0f));
        grid->SetModel(&model);
        return grid;
    };
    const D2D1_POINT_2F cell = D2D1::Point2F(60.0f, 120.0f);
    RequireFocusReplacementLeavesControlAlone(
        "Grid press", add, [&](WindowHost& host, Control& grid) { static_cast<void>(grid.OnMouseDown(host, cell, false, 0u)); });
    RequireFocusReplacementLeavesControlAlone(
        "Grid double click", add, [&](WindowHost& host, Control& grid) { static_cast<void>(grid.OnMouseDoubleClick(host, cell, false, 0u)); });
}

// A delegate that reacts to the selection elsewhere in the window, as a Delete command enabling its toolbar button does.
class ToolbarTogglingGridDelegate final : public RecordingGridDelegate
{
public:
    using RecordingGridDelegate::OnGridCheckboxToggled;
    using RecordingGridDelegate::OnGridSelectionChanged;

    void OnGridSelectionChanged(DxUi::Grid& sender) override
    {
        RecordingGridDelegate::OnGridSelectionChanged(sender);
        if (toolbarButton)
            toolbarButton->SetEnabled(! toolbarButton->IsEnabled());
    }

    void OnGridFocusedRowChanged(DxUi::Grid&, std::optional<uint64_t>) override
    {
        ++focusChanged;
    }

    void OnGridCheckboxToggled(size_t rowIndex, size_t columnIndex, bool checked) override
    {
        ++checkboxToggles;
        if (checkboxModel)
            Require(checkboxModel->SetChecked(rowIndex, columnIndex, checked), "the delegate applies the requested checkbox state");
    }

    DxUi::Button* toolbarButton      = nullptr;
    CheckboxGridModel* checkboxModel = nullptr;
    size_t focusChanged              = 0u;
    size_t checkboxToggles           = 0u;
};

template <typename Model> class ToolbarGridFixture final
{
public:
    explicit ToolbarGridFixture(Model& model)
    {
        auto root = std::make_unique<DxUi::Panel>();
        grid      = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
        grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
        grid->SetModel(&model);
        grid->SetDelegate(&delegate);
        button = root->AddChild<DxUi::Button>(std::wstring(L"Delete"));
        button->SetBounds(D2D1::RectF(330.0f, 0.0f, 420.0f, 30.0f));
        host.SetRoot(std::move(root));
        static_cast<DxUi::Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 440.0f, 260.0f));
    }

    ToolbarGridFixture(const ToolbarGridFixture&)            = delete;
    ToolbarGridFixture& operator=(const ToolbarGridFixture&) = delete;
    ToolbarGridFixture(ToolbarGridFixture&&)                 = delete;
    ToolbarGridFixture& operator=(ToolbarGridFixture&&)      = delete;

    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t row) const
    {
        const auto rect = grid->GetVisibleRowRect(row);
        Require(rect.has_value(), "the row is visible");
        return D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f);
    }

    DxUi::WindowHost host;
    ToolbarTogglingGridDelegate delegate;
    DxUi::Grid* grid     = nullptr;
    DxUi::Button* button = nullptr;
};

// CR-5 of the 10 October review: a callback that changes another control (and so the host's layout epoch) used to end the
// rest of the gesture, losing its focus report, its context menu, its reveal and the UI Automation result.
void TestGridGesturesContinueWhenACallbackChangesAnotherControl()
{
    {
        MultiRowGridModel model(60u);
        ToolbarGridFixture fixture(model);
        fixture.delegate.toolbarButton = fixture.button;
        Require(fixture.grid->OnMouseDown(fixture.host, fixture.RowPoint(3u), true, 0u), "a right-click on an unselected row is handled");
        Require(fixture.grid->GetSelectionModel().IsSelected(model.GetStableRowId(3u)) && fixture.delegate.contextMenuCount == 1u &&
                    fixture.delegate.lastContextMenuRow == 3u && fixture.delegate.focusChanged == 1u,
                "a right-click selects its row, reports the focus and opens the menu although the selection callback changed a toolbar button");
        Require(fixture.grid->RequestAddRowSelection(4u) && fixture.grid->GetSelectionModel().IsSelected(model.GetStableRowId(4u)),
                "a UI Automation AddToSelection succeeds although its callback changed a toolbar button");
        Require(fixture.delegate.focusChanged == 2u, "the AddToSelection reports the focus");
    }
    {
        MultiRowGridModel model(60u);
        ToolbarGridFixture fixture(model);
        fixture.delegate.toolbarButton = fixture.button;
        const size_t lastVisible       = fixture.grid->GetVisibleRowCount() - 1u;
        static_cast<void>(fixture.grid->RequestSelectRow(*fixture.grid->GetVisibleRowAt(lastVisible), 0u));
        const std::optional<size_t> firstVisibleBefore = fixture.grid->GetVisibleRowAt(0u);
        for (size_t step = 0u; step < 3u; ++step)
            Require(fixture.grid->OnKeyDown(fixture.host, VK_DOWN, 0u), "Down is handled");
        const std::optional<size_t> focusedRow = model.FindRowByStableId(fixture.grid->GetFocusedRowId().value_or(0u));
        Require(focusedRow && fixture.grid->GetVisibleRowRect(*focusedRow).has_value() && fixture.grid->GetVisibleRowAt(0u) != firstVisibleBefore,
                "Down past the viewport edge reveals the focused row although each selection callback changed a toolbar button");
    }
    {
        CheckboxGridModel model(0u);
        model.SetRows({CheckboxGridModel::Row{.label = L"Alpha"}, CheckboxGridModel::Row{.label = L"Beta"}, CheckboxGridModel::Row{.label = L"Gamma"}});
        ToolbarGridFixture fixture(model);
        fixture.delegate.toolbarButton            = fixture.button;
        fixture.delegate.checkboxModel            = &model;
        const DxUi::GridCellLayoutMetrics metrics = fixture.grid->GetCellLayoutMetrics(fixture.host, 1u, 0u);
        Require(metrics.hasCheckbox, "the first column draws a checkbox");
        const D2D1_POINT_2F checkbox =
            D2D1::Point2F((metrics.checkboxRect.left + metrics.checkboxRect.right) * 0.5f, (metrics.checkboxRect.top + metrics.checkboxRect.bottom) * 0.5f);
        Require(fixture.grid->OnMouseDown(fixture.host, checkbox, false, 0u), "a click on the checkbox of an unselected row is handled");
        Require(fixture.grid->GetSelectionModel().IsSelected(model.GetStableRowId(1u)) && fixture.delegate.checkboxToggles == 1u && model.IsChecked(1u),
                "the click selects the row and toggles its checkbox although the selection callback changed a toolbar button");
    }
}

void TestGridClickSurvivesAFocusHandlerThatChangesAnotherControl()
{
    MultiRowGridModel model(60u);
    ToolbarGridFixture fixture(model);
    fixture.host.SetOnFocusChanged([&](DxUi::Control* focused)
    {
        if (focused == fixture.grid)
            fixture.button->SetEnabled(false);
    });
    Require(fixture.grid->OnMouseDown(fixture.host, fixture.RowPoint(2u), false, 0u), "the first click into the grid is handled");
    Require(fixture.grid->GetSelectionModel().IsSelected(model.GetStableRowId(2u)) && ! fixture.button->IsEnabled(),
            "the first click selects its row although the focus handler disabled a toolbar button");

    // A focus handler that refreshes the rows in place, leaving another row where the pointer was aimed, consumes it.
    MutableRowGridModel refreshed;
    refreshed.SetRowIds({10u, 11u, 12u, 13u});
    ToolbarGridFixture refreshing(refreshed);
    refreshing.host.SetOnFocusChanged([&](DxUi::Control* focused)
    {
        if (focused != refreshing.grid)
            return;
        refreshed.SetRowIds({13u, 12u, 11u, 10u});
        refreshing.grid->NotifyDataChanged();
    });
    Require(refreshing.grid->OnMouseDown(refreshing.host, refreshing.RowPoint(1u), false, 0u), "the click into the refreshed grid is handled");
    Require(refreshing.grid->GetSelectionModel().GetCount() == 0u && refreshing.delegate.selectionChangedCount == 0u,
            "a focus handler that put another row under the pointer consumes the click");
}

// The right-click menu opens for the row that was pressed, found again by id after the selection callbacks.
void TestGridRightClickMenuFollowsThePressedRow()
{
    class ReorderingGridDelegate final : public RecordingGridDelegate
    {
    public:
        using RecordingGridDelegate::OnGridSelectionChanged;

        void OnGridSelectionChanged(DxUi::Grid& sender) override
        {
            RecordingGridDelegate::OnGridSelectionChanged(sender);
            if (rowsAfterSelection.empty())
                return;
            model->SetRowIds(std::exchange(rowsAfterSelection, {}));
            sender.NotifyDataChanged();
        }

        MutableRowGridModel* model = nullptr;
        std::vector<uint64_t> rowsAfterSelection;
    };

    MutableRowGridModel model;
    model.SetRowIds({10u, 11u, 12u, 13u});
    ToolbarGridFixture fixture(model);
    ReorderingGridDelegate delegate;
    delegate.model = &model;
    fixture.grid->SetDelegate(&delegate);
    fixture.host.SetFocusControl(fixture.grid);

    delegate.rowsAfterSelection = {13u, 12u, 11u, 10u};
    Require(fixture.grid->OnMouseDown(fixture.host, fixture.RowPoint(1u), true, 0u), "the right-click is handled");
    Require(fixture.grid->GetSelectionModel().IsSelected(11u) && delegate.contextMenuCount == 1u && delegate.lastContextMenuRow == 2u,
            "the menu opens for the pressed row at the index the selection callback moved it to");

    delegate.rowsAfterSelection = {10u, 11u, 13u};
    Require(fixture.grid->OnMouseDown(fixture.host, fixture.RowPoint(1u), true, 0u), "the right-click on another row is handled");
    Require(delegate.contextMenuCount == 1u, "no menu opens for a row the selection callback removed");
}

// CR-26 of the 10 October review: a new delegate keeps the grid's rows, so their UI Automation identity
// (GetModelAssignmentGeneration) survives it; assigning a model, even the same one again, retires that identity.
void TestGridModelAssignmentGenerationIgnoresDelegateChanges()
{
    MultiRowGridModel model(4u);
    DxUi::Grid grid;
    grid.SetModel(&model);
    const uint64_t assigned = grid.GetModelAssignmentGeneration();
    RecordingGridDelegate first;
    RecordingGridDelegate second;
    grid.SetDelegate(&first);
    grid.SetDelegate(&second);
    Require(grid.GetModelAssignmentGeneration() == assigned, "a new delegate keeps the rows' identity");
    grid.SetModel(&model);
    Require(grid.GetModelAssignmentGeneration() != assigned, "assigning the model again retires the old rows' identity");
}

// CR-8 of the 10 October review: a selection the application publishes tells the keys where they are.
void TestGridKeysStartFromAPublishedSelection()
{
    MultiRowGridModel model(60u);
    ToolbarGridFixture fixture(model);
    DxUi::Grid& grid = *fixture.grid;
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(5u));
    grid.NotifyDataChanged();
    Require(! grid.GetFocusedRowId().has_value() && fixture.delegate.focusChanged == 0u,
            "a selection published with NotifyDataChanged leaves the focus, and reports no focus change");
    Require(grid.OnKeyDown(fixture.host, VK_RETURN, 0u) && fixture.delegate.rowActivatedCount == 1u && fixture.delegate.lastActivatedRow == 5u,
            "Enter activates the published row, not the first one");
    Require(grid.OnKeyDown(fixture.host, VK_DOWN, 0u) && grid.GetPrimarySelectedRow() == 6u, "Down moves on from the published row");

    // A selection published without NotifyDataChanged still names the row the keys start from.
    grid.SetFocusedRowId(std::nullopt);
    grid.GetSelectionModel().SetSingle(model.GetStableRowId(20u));
    Require(grid.OnKeyDown(fixture.host, VK_DOWN, 0u) && grid.GetPrimarySelectedRow() == 21u, "the keys start from the last selected row");

    // SetSelectedRowIds is silent and leaves the focus and the anchor on its last visible row.
    const size_t selectionReports                  = fixture.delegate.selectionChangedCount;
    const std::array<uint64_t, 4u> requestedRowIds = {model.GetStableRowId(30u), model.GetStableRowId(40u), 999u, model.GetStableRowId(35u)};
    grid.SetSelectedRowIds(requestedRowIds);
    Require(fixture.delegate.selectionChangedCount == selectionReports, "SetSelectedRowIds reports nothing");
    Require(grid.GetSelectionModel().GetCount() == 3u && grid.GetFocusedRowId() == model.GetStableRowId(35u) &&
                grid.GetSelectionModel().GetAnchor() == model.GetStableRowId(35u),
            "the listed rows that exist are selected, and the last one is the focus and the anchor");
    Require(grid.GetVisibleRowRect(35u).has_value(), "the focused row is revealed");
    Require(grid.OnKeyDown(fixture.host, VK_DOWN, MK_SHIFT) && grid.GetSelectionModel().GetCount() == 2u &&
                grid.GetSelectionModel().IsSelected(model.GetStableRowId(35u)) && grid.GetSelectionModel().IsSelected(model.GetStableRowId(36u)),
            "Shift+Down extends the range from that anchor");
}

// CR-7 and CR-10 of the 10 October review: the focused row shows a focus ring of its own, and Ctrl with any movement key
// moves that focus alone.
void TestGridFocusedRowIsDrawnAndCtrlKeysMoveOnlyTheFocus()
{
    MultiRowGridModel model(60u);
    ToolbarGridFixture fixture(model);
    DxUi::Grid& grid               = *fixture.grid;
    const DxUi::ThemePalette theme = fixture.host.GetTheme();
    fixture.host.SetFocusControl(&grid);
    Require(grid.RequestSelectRow(5u, 0u), "row 5 is selected");
    for (const int key : {VK_END, VK_HOME, VK_NEXT, VK_PRIOR, VK_DOWN, VK_UP})
    {
        Require(grid.OnKeyDown(fixture.host, static_cast<UINT>(key), MK_CONTROL), "a Ctrl movement key is handled");
        Require(grid.GetSelectionModel().GetCount() == 1u && grid.GetSelectionModel().IsSelected(model.GetStableRowId(5u)),
                "a Ctrl movement key leaves the selection as it was");
    }
    Require(grid.OnKeyDown(fixture.host, VK_END, MK_CONTROL), "Ctrl+End is handled");
    Require(grid.GetFocusedRowId() == model.GetStableRowId(59u) && grid.GetVisibleRowRect(59u).has_value(),
            "Ctrl+End moves the focus to the last row and reveals it");

    DxUi::GridDebugRowVisualState focused{};
    Require(grid.DebugGetRowVisualState(theme, 59u, true, focused), "the focused row has a visual state");
    Require(focused.current && ! focused.selected && focused.showFocus && focused.focusArgb != 0u,
            "the focused, unselected row draws a focus ring while keyboard focus is visible");
    DxUi::GridDebugRowVisualState selected{};
    Require(grid.DebugGetRowVisualState(theme, 5u, true, selected), "the selected row has a visual state");
    Require(selected.selected && ! selected.current && ! selected.showFocus, "only the focused row draws the focus ring");
    DxUi::GridDebugRowVisualState pointer{};
    Require(grid.DebugGetRowVisualState(theme, 59u, false, pointer), "the focused row has a visual state without keyboard cues");
    Require(! pointer.showFocus, "pointer use without keyboard cues draws no focus ring");
    DxUi::ThemePalette highContrast = theme;
    highContrast.highContrast       = true;
    Require(grid.DebugGetRowVisualState(highContrast, 59u, false, pointer) && pointer.showFocus, "high contrast always draws the focus ring");

    Require(grid.OnKeyDown(fixture.host, VK_SPACE, MK_CONTROL) && grid.GetSelectionModel().IsSelected(model.GetStableRowId(59u)) &&
                grid.GetSelectionModel().IsSelected(model.GetStableRowId(5u)),
            "Ctrl+Space then toggles the focused row into the selection");
}

// CR-11 of the 10 October review: Ctrl+Left and Ctrl+Right choose the current column, which the focused row outlines.
void TestGridCtrlLeftAndRightChooseTheCurrentColumn()
{
    using namespace DxUi;
    for (const FlowDirection flowDirection : {FlowDirection::LeftToRight, FlowDirection::RightToLeft})
    {
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* grid = root->AddChild<Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 180.0f));
        grid->SetFlowDirection(flowDirection);
        GridMultilineFixtures::TextTableModel model({{L"first value", L"second value", L"the complete value for inspection"}}, {150.0f, 150.0f, 150.0f}, false);
        grid->SetModel(&model);
        host.SetRoot(std::move(root));
        const auto detachBorrowedModel = wil::scope_exit([&]() noexcept { host.SetRoot(nullptr); });
        host.SetFocusControl(grid);
        Require(grid->RequestSelectRow(0u, 0u), "the row is selected and focused");
        const UINT forward  = flowDirection == FlowDirection::RightToLeft ? VK_LEFT : VK_RIGHT;
        const UINT backward = flowDirection == FlowDirection::RightToLeft ? VK_RIGHT : VK_LEFT;

        GridDebugRowVisualState state{};
        Require(grid->DebugGetRowVisualState(host.GetTheme(), 0u, true, state) && state.showFocus && ! state.showCurrentCell,
                "before the keyboard chooses a column the focused row outlines no cell");
        Require(grid->OnKeyDown(host, forward, MK_CONTROL) && grid->OnKeyDown(host, forward, MK_CONTROL), "Ctrl toward the end is handled twice");
        Require(grid->InspectFocusedCell() && host.GetTooltipText() == L"the complete value for inspection",
                "two steps toward the end make the third column current, and it is revealed for inspection");
        host.ClearTooltip();
        Require(grid->DebugGetRowVisualState(host.GetTheme(), 0u, true, state) && state.showCurrentCell,
                "once the keyboard chose a column the focused row outlines its cell");
        Require(grid->OnKeyDown(host, forward, MK_CONTROL), "Ctrl toward the end stays on the last column");
        Require(grid->OnKeyDown(host, backward, MK_CONTROL) && grid->InspectFocusedCell() && host.GetTooltipText() == L"second value",
                "Ctrl toward the start moves back one column");
        host.ClearTooltip();
        Require(grid->GetSelectionModel().GetCount() == 1u && grid->GetFocusedRowId() == model.GetStableRowId(0u),
                "choosing a column changes neither the selection nor the focused row");

        const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(0u, 1u);
        Require(cell.has_value(), "the current cell is visible");
        Require(grid->OnMouseDown(host, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f), false, 0u),
                "a click on a cell is handled");
        Require(grid->DebugGetRowVisualState(host.GetTheme(), 0u, true, state) && ! state.showCurrentCell, "a click returns to the row outline alone");
    }

    // With one column there is no current column to choose: the keys stay the application's accelerators.
    MultiRowGridModel singleColumn(4u);
    ToolbarGridFixture fixture(singleColumn);
    fixture.host.SetFocusControl(fixture.grid);
    Require(fixture.grid->RequestSelectRow(1u, 0u), "a row of the one-column grid is selected");
    Require(! fixture.grid->OnKeyDown(fixture.host, VK_RIGHT, MK_CONTROL) && ! fixture.grid->OnKeyDown(fixture.host, VK_LEFT, MK_CONTROL),
            "a one-column grid leaves Ctrl+Left and Ctrl+Right unhandled");
}

// The usual delegate publishes each toggle with NotifyDataChanged before it returns; a saved layout still restores every group.
void TestGridApplyGroupLayoutRestoresEveryGroupWhenTheDelegatePublishes()
{
    using namespace DxUi;

    class PublishingGroupDelegate final : public RecordingGridDelegate
    {
    public:
        using RecordingGridDelegate::OnGridGroupToggled;

        explicit PublishingGroupDelegate(GroupedGridModel& model) noexcept : _model(&model)
        {
        }

        void OnGridGroupToggled(Grid& sender, uint64_t groupStableId, bool collapsed) override
        {
            RecordingGridDelegate::OnGridGroupToggled(groupStableId, collapsed);
            Require(_model->SetGroupCollapsed(groupStableId, collapsed), "the delegate applies the requested group state");
            sender.NotifyDataChanged();
        }

    private:
        GroupedGridModel* _model;
    };

    GroupedGridModel model(9u);
    model.SetGroups({GroupedGridModel::Group{.stableId = 11u, .title = L"One", .startRowIndex = 0u, .rowCount = 3u},
                     GroupedGridModel::Group{.stableId = 12u, .title = L"Two", .startRowIndex = 3u, .rowCount = 3u},
                     GroupedGridModel::Group{.stableId = 13u, .title = L"Three", .startRowIndex = 6u, .rowCount = 3u}});
    PublishingGroupDelegate delegate(model);
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    grid->SetModel(&model);
    grid->SetDelegate(&delegate);
    host.SetRoot(std::move(root));

    const std::array<GridGroupLayoutEntry, 3u> layout{GridGroupLayoutEntry{.groupStableId = 11u, .collapsed = true},
                                                      GridGroupLayoutEntry{.groupStableId = 12u, .collapsed = true},
                                                      GridGroupLayoutEntry{.groupStableId = 13u, .collapsed = true}};
    grid->ApplyGroupLayout(layout);
    Require(delegate.groupToggleCount == 3u && model.IsGroupCollapsed(11u) && model.IsGroupCollapsed(12u) && model.IsGroupCollapsed(13u),
            "a saved layout collapses every group although the delegate publishes each toggle");
}

void TestGridKeyboardViewportAndColumnIdentity()
{
    using namespace DxUi;
    MutableTextGridModel model({{10u, {L"first"}}}, {{L"old", L"Old", 100.0f}});
    ToolbarGridFixture fixture(model);
    bool queried        = false;
    model.onGetRowCount = [&] { queried = true; };
    Require(! fixture.grid->OnKeyDown(fixture.host, 'Q', 0u) && ! queried, "unhandled keys leave the model and row enumeration untouched");
    model.onGetRowCount  = {};
    const auto oldHeader = fixture.grid->GetVisibleColumnHeaderRect(0u);
    Require(oldHeader.has_value(), "initial column width is prepared");
    model.SetColumns({{L"new", L"New", 160.0f}});
    fixture.grid->NotifyDataChanged();
    const auto newHeader = fixture.grid->GetVisibleColumnHeaderRect(0u);
    Require(newHeader && newHeader->right - newHeader->left > oldHeader->right - oldHeader->left + 30.0f,
            "same-count column replacement discards stale width and order");

    MultiRowGridModel many(100u);
    ToolbarGridFixture tall(many);
    tall.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 300.0f));
    Require(tall.grid->RequestSelectRow(0u, 0u) && tall.grid->OnKeyDown(tall.host, VK_NEXT, 0u), "page down moves in a tall viewport");
    const auto tallRow = tall.grid->GetFocusedRowId();
    tall.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 140.0f));
    Require(tall.grid->RequestSelectRow(0u, 0u) && tall.grid->OnKeyDown(tall.host, VK_NEXT, 0u), "page down moves in a short viewport");
    const auto shortRow = tall.grid->GetFocusedRowId();
    Require(tallRow && shortRow && *tallRow > *shortRow && *shortRow > 0u, "page distance follows actual viewport height");
}
void TestGridGrowingViewportRevealsTheFirstBodyRow()
{
    using namespace DxUi;
    MultiRowGridModel model(12u);
    ToolbarGridFixture fixture(model);
    auto& grid = *fixture.grid;
    grid.SetBounds(D2D1::RectF(0.f, 0.f, 320.f, 120.f));
    Require(grid.OnMouseWheel(fixture.host, D2D1::Point2F(40.f, 60.f), -1200.f, 0u), "small grid viewport actually scrolls");
    SettleScrollMotionForTest(fixture.host, grid);
    Require(! grid.GetVisibleRowRect(0u), "the first row is outside the scrolled small viewport");
    grid.SetBounds(D2D1::RectF(0.f, 0.f, 320.f, 600.f));
    const auto header = grid.GetVisibleColumnHeaderRect(0u);
    Require(header.has_value() && grid.GetVisibleRowRect(0u).has_value(), "growing to fit all rows clamps the old grid scroll offset");
    const auto point = D2D1::Point2F(header->left + 8.f, header->bottom + 2.f);
    Require(grid.OnMouseDown(fixture.host, point, false, 0u), "first body row remains clickable after viewport growth");
    static_cast<void>(grid.OnMouseUp(fixture.host, point, false, 0u));
    Require(grid.GetSelectionModel().GetCount() == 1u && grid.GetFocusedRowId() == model.GetStableRowId(0u),
            "the first body hit selects authored row zero after growing the scrolled viewport");
}
void TestGridHeaderSettersRequestTheirOwnRepaint()
{
    using namespace DxUi;
    MultiRowGridModel model(4u);
    ToolbarGridFixture fixture(model);
    auto before = fixture.host.DebugGetInvalidateCount();
    fixture.grid->SetHeaderBusyColumn(0u);
    Require(fixture.host.DebugGetInvalidateCount() > before, "setting the attached grid busy header explicitly invalidates");
    before = fixture.host.DebugGetInvalidateCount();
    fixture.grid->SetHeaderBusyColumn(std::nullopt);
    Require(fixture.host.DebugGetInvalidateCount() > before, "clearing the attached grid busy header explicitly invalidates");
    before = fixture.host.DebugGetInvalidateCount();
    fixture.grid->SetSortSpec({0u, SortDirection::Ascending});
    Require(fixture.host.DebugGetInvalidateCount() > before, "setting the attached grid sort direction explicitly invalidates");
    before = fixture.host.DebugGetInvalidateCount();
    fixture.grid->SetSortSpec({0u, SortDirection::Descending});
    Require(fixture.host.DebugGetInvalidateCount() > before, "changing the attached grid sort direction explicitly invalidates");
}
void TestGridSetModelReleasesThePreviousBorrowedModelOnReturn()
{
    using namespace DxUi;
    auto previous = std::make_unique<MutableTextGridModel>(std::vector<MutableTextGridModel::Row>{{7u, {L"retired source"}}});
    MutableTextGridModel replacement({{101u, {L"new first row"}}, {102u, {L"new second row"}}});
    ToolbarGridFixture fixture(*previous);
    const std::array<std::uint64_t, 1u> selected{7u};
    fixture.grid->SetSelectedRowIds(selected);
    fixture.grid->SetModel(&replacement);
    previous.reset();
    Require(fixture.grid->GetModel() == &replacement, "normal SetModel return retains only the new borrowed model");
    const auto header = fixture.grid->GetVisibleColumnHeaderRect(0u);
    Require(header.has_value(), "column geometry remains usable after the previous borrowed model is destroyed");
    const auto point = D2D1::Point2F(header->left + 8.f, header->bottom + 2.f);
    Require(fixture.grid->OnMouseDown(fixture.host, point, false, 0u), "new model row hit testing remains usable after old-model retirement");
    static_cast<void>(fixture.grid->OnMouseUp(fixture.host, point, false, 0u));
    Require(fixture.grid->GetFocusedRowId() == 101u && fixture.grid->GetSelectionModel().GetCount() == 1u,
            "geometry and input resolve the replacement model's independently authored identity");
}

#include "Controls.Tests.GridVirtualRows.h"

// --- W10.3 slice 1: a model reports rows as pending (IGridRowAvailability); the Grid reads no content of them, draws a
// placeholder bar per cell after a grace of 150 ms, asks for the rows it wants and repaints the rows that arrive.

// Three columns: leading text (150 DIP), trailing text (150 DIP), checkboxes (60 DIP). Row r has the id 1000 + r.
class PendingRowsGridModel final : public DxUi::IGridModel, public DxUi::IGridRowAvailability
{
public:
    struct Request
    {
        size_t first        = 0u;
        size_t count        = 0u;
        uint64_t generation = 0u;
    };
    explicit PendingRowsGridModel(size_t rows) : _states(rows, DxUi::ModelRowState::Pending)
    {
        requests.reserve(64u);
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _states.size();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return columnCount;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id            = std::to_wstring(column);
        desc.title         = L"C" + desc.id;
        desc.widthDip      = column == 2u ? 60.0f : columnWidthDip;
        desc.multiline     = false;
        desc.kind          = column == 2u ? DxUi::GridColumnKind::Checkbox : DxUi::GridColumnKind::Text;
        desc.textAlignment = column == 1u ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        ++cellReads;
        if (_states.at(row) != DxUi::ModelRowState::Ready)
            ++pendingCellReads;
        rowsRead.insert(row);
        if (onGetCellData)
            onGetCellData(row);
        if (column == 0u && (spinnerRow == row || marqueeRow == row))
        {
            cell.kind = spinnerRow == row ? DxUi::GridCellKind::Spinner : DxUi::GridCellKind::Marquee;
            cell.text = L"busy"; // a marquee keeps progress 0: indeterminate
        }
        else if (spinners && column == 0u)
            cell.kind = DxUi::GridCellKind::Spinner;
        else if (column == 2u)
        {
            cell.kind    = DxUi::GridCellKind::Checkbox;
            cell.checked = row % 2u == 0u;
        }
        else
        {
            cell.text = std::format(L"Row {} {}", row, column);
            if (tooltips)
                cell.tooltipText = std::format(L"Tooltip of row {}", row);
        }
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t row) const override
    {
        ++styleReads;
        if (_states.at(row) != DxUi::ModelRowState::Ready)
            ++pendingStyleReads;
        return {};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return 1000u + row;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id >= 1000u && id - 1000u < _states.size() ? std::optional<size_t>(static_cast<size_t>(id - 1000u)) : std::nullopt;
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        ++runCalls;
        if (maxCount == 0u || first >= _states.size())
            return {DxUi::ModelRowState::Ready, maxCount == 0u ? 0u : 1u};
        size_t count = 1u;
        while (count < maxCount && first + count < _states.size() && _states[first + count] == _states[first])
            ++count;
        return {_states[first], count};
    }
    void RequestRows(size_t first, size_t count, uint64_t generation) noexcept override
    {
        if (gone && lateRequests)
            ++*lateRequests; // the application destroyed its model: no call may reach it now
        requests.push_back({first, count, generation});
    }
    void SetState(size_t first, size_t count, DxUi::ModelRowState state)
    {
        for (size_t row = first; row < first + count && row < _states.size(); ++row)
            _states[row] = state;
    }
    void ResetCounts() noexcept
    {
        cellReads = pendingCellReads = styleReads = pendingStyleReads = runCalls = 0u;
        rowsRead.clear();
    }
    mutable uint64_t cellReads         = 0u;
    mutable uint64_t pendingCellReads  = 0u;
    mutable uint64_t styleReads        = 0u;
    mutable uint64_t pendingStyleReads = 0u;
    mutable uint64_t runCalls          = 0u;
    mutable std::set<size_t> rowsRead;
    std::vector<Request> requests;
    std::function<void(size_t)> onGetCellData;
    bool gone              = false;   // the test marked the model destroyed: RequestRows then counts into *lateRequests
    uint64_t* lateRequests = nullptr; // outlives the fixture, so a call during its teardown is seen
    bool spinners          = false;   // column 0 of every row is a spinner (W10.3 slice 2)
    std::optional<size_t> spinnerRow; // W5.4: column 0 of this row alone is a spinner
    std::optional<size_t> marqueeRow; // W5.4: column 0 of this row alone is an indeterminate marquee
    bool tooltips        = false;     // every text cell has an explicit tooltip
    size_t columnCount   = 3u;        // columns past the third are text columns (the slice 1b measurement has six)
    float columnWidthDip = 150.0f;    // the width of the text columns

private:
    std::vector<DxUi::ModelRowState> _states;
};

// A Grid of 400 x 200 DIP (24 DIP header and rows) on an attached, non-activating window, its clock frozen at 1,000 ms.
// Paint() draws it whole (a capture, which presents nothing).
class PendingGridWindow final
{
public:
    explicit PendingGridWindow(size_t rows) : model(rows)
    {
        auto root = std::make_unique<DxUi::Panel>();
        panel     = root.get();
        grid      = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 200.0f)); // no horizontal scrollbar
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(24.0f);
        grid->SetModel(&model);
        window.Host().SetRoot(std::move(root));
        window.Host().DebugSetAnimationClockForTest(nowMs);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    }
    ~PendingGridWindow()
    {
        window.Host().DebugSetAnimationClockForTest(std::nullopt);
    }
    PendingGridWindow(const PendingGridWindow&)            = delete;
    PendingGridWindow& operator=(const PendingGridWindow&) = delete;
    PendingGridWindow(PendingGridWindow&&)                 = delete;
    PendingGridWindow& operator=(PendingGridWindow&&)      = delete;
    void At(uint64_t ms)
    {
        nowMs = ms;
        window.Host().DebugSetAnimationClockForTest(nowMs);
    }
    void Paint()
    {
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "the pending Grid paints");
    }
    // The model rows the body shows, by hit testing its first and last pixel rows.
    [[nodiscard]] std::pair<size_t, size_t> ViewRows() const
    {
        const std::optional<size_t> first = grid->FindRowAtPoint(DxUi::PointDip{10.0f, 25.0f});
        const std::optional<size_t> last  = grid->FindRowAtPoint(DxUi::PointDip{10.0f, 197.0f});
        Require(first.has_value() && last.has_value(), "the body shows rows");
        return {*first, *last};
    }
    PendingRowsGridModel model;
    AttachedHostWindow window;
    DxUi::Panel* panel = nullptr;
    DxUi::Grid* grid   = nullptr;
    uint64_t nowMs     = 1'000u;
};

// Test 1: a pending row's content is never read; one GetRowRun covers a viewport of one state.
void TestGridPendingRowsReadNoContent()
{
    std::cout << std::format("    [W10.3] sizeof(Grid) = {} bytes\n", sizeof(DxUi::Grid));
    PendingGridWindow fixture(100u);
    const DxUi::Detail::WorkCounterScope work;
    fixture.Paint();
    Require(fixture.model.pendingCellReads == 0u && fixture.model.pendingStyleReads == 0u,
            std::format("a pending row's GetCellData and GetRowStyle are never called ({} cell reads, {} style reads)",
                        fixture.model.pendingCellReads,
                        fixture.model.pendingStyleReads)
                .c_str());
    Require(fixture.model.runCalls == 1u && work.Delta().lists.gridRowRuns == 1u,
            std::format("a viewport of pending rows is one GetRowRun ({} calls)", fixture.model.runCalls).c_str());

    fixture.model.SetState(0u, 4u, DxUi::ModelRowState::Ready);
    fixture.model.ResetCounts();
    fixture.Paint();
    Require(fixture.model.pendingCellReads == 0u && fixture.model.pendingStyleReads == 0u, "still no content read of a pending row");
    Require(fixture.model.cellReads > 0u && fixture.model.rowsRead == std::set<size_t>{0u, 1u, 2u, 3u}, "the ready rows are read, and only they");
    Require(fixture.model.styleReads == 4u, "each ready row's style is read once");
    Require(fixture.model.runCalls == 2u, std::format("a ready run and a pending run: two GetRowRun ({} calls)", fixture.model.runCalls).c_str());
}

// The rows of a PendingRowsGridModel through IGridModel alone: a model that is not an availability, whose every row is read.
class PlainForwardingGridModel final : public DxUi::IGridModel
{
public:
    explicit PlainForwardingGridModel(const PendingRowsGridModel& rows) noexcept : _rows(&rows)
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _rows->GetRowCount();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return _rows->GetColumnCount();
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        return _rows->GetColumn(column);
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        _rows->GetCellData(row, column, cell);
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t row) const override
    {
        return _rows->GetRowStyle(row);
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return _rows->GetStableRowId(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return _rows->FindRowByStableId(id);
    }

private:
    const PendingRowsGridModel* _rows;
};

// Grid close round, point 1: every assignment of an availability model keeps the asynchronous-row block, the same pointer again
// and another availability alike; only a model that is not an availability drops it, and its rows are read as before W10.3.
void TestGridReassignedAvailabilityKeepsPendingRows()
{
    PendingGridWindow fixture(100u);
    const auto paintReadsNoPendingRow = [&](PendingRowsGridModel& model, const char* assignment)
    {
        model.ResetCounts();
        const size_t requestsBefore = model.requests.size();
        fixture.Paint();
        std::cout << std::format("    {}: {} pending cell reads, {} pending style reads, {} GetRowRun, {} wants sent\n",
                                 assignment,
                                 model.pendingCellReads,
                                 model.pendingStyleReads,
                                 model.runCalls,
                                 model.requests.size() - requestsBefore);
        Require(
            model.pendingCellReads == 0u && model.pendingStyleReads == 0u,
            std::format("{}: no content of a pending row is read ({} cell reads, {} style reads)", assignment, model.pendingCellReads, model.pendingStyleReads)
                .c_str());
        Require(model.runCalls > 0u, std::format("{}: the Grid asks the row availability", assignment).c_str());
        Require(model.requests.size() == requestsBefore + 1u, std::format("{}: the paint sends one want", assignment).c_str());
    };
    paintReadsNoPendingRow(fixture.model, "first assignment");
    fixture.grid->SetModel(&fixture.model);
    paintReadsNoPendingRow(fixture.model, "the same model again");
    PendingRowsGridModel other(100u);
    fixture.grid->SetModel(&other);
    paintReadsNoPendingRow(other, "another availability model");
    PlainForwardingGridModel plain(other);
    fixture.grid->SetModel(&plain);
    other.ResetCounts();
    fixture.Paint();
    Require(other.runCalls == 0u && other.pendingCellReads > 0u, "a model that is not an availability: its rows are read, none is asked for availability");
    fixture.grid->SetModel(&other);
    paintReadsNoPendingRow(other, "an availability model after a plain one");
    std::cout << "PASS Grid close round: every assignment of an availability model keeps its pending rows unread\n";
}

// Test 2: one want for a resting viewport, with one viewport of overscan each side, replacing the previous one; none after an
// arrival that covers it; a jump far away waits until the list rests 50 ms.
void TestGridPendingRowsAreRequestedOnceWithOverscan()
{
    PendingGridWindow fixture(1'000u);
    const DxUi::Detail::WorkCounterScope work;
    fixture.Paint();
    const auto [first, last] = fixture.ViewRows();
    const size_t viewRows    = last - first + 1u;
    Require(fixture.model.requests.size() == 1u && work.Delta().lists.gridRowRequests == 1u,
            std::format("one RequestRows for a resting viewport ({} made)", fixture.model.requests.size()).c_str());
    const PendingRowsGridModel::Request want = fixture.model.requests.back();
    Require(want.first == 0u && want.count == last + 1u + viewRows && want.generation == fixture.grid->GetRowRequestGeneration(),
            std::format("the want is the view [{}, {}] and one viewport after it (clipped at row 0): [{}, +{}) generation {}",
                        first,
                        last,
                        want.first,
                        want.count,
                        want.generation)
                .c_str());
    fixture.Paint();
    Require(fixture.model.requests.size() == 1u, "a repaint of the same view asks nothing more");

    // A small scroll stays inside the want: nothing asked.
    fixture.grid->DebugSetVerticalScrollOffset(24.0 * static_cast<double>(viewRows / 2u));
    fixture.Paint();
    Require(fixture.model.requests.size() == 1u, "a scroll inside the want asks nothing");

    // A jump far away is outside the want: the request waits until the list has rested 50 ms, then replaces the want.
    fixture.grid->DebugSetVerticalScrollOffset(24.0 * 500.0);
    fixture.Paint();
    Require(fixture.model.requests.size() == 1u, "a view outside the want asks nothing at once");
    static_cast<void>(fixture.grid->Tick(fixture.window.Host(), fixture.nowMs + 49u));
    Require(fixture.model.requests.size() == 1u, "nothing before the list has rested 50 ms");
    fixture.At(fixture.nowMs + 50u);
    static_cast<void>(fixture.window.Host().DebugAnimationTickForTest(fixture.nowMs));
    const auto [farFirst, farLast] = fixture.ViewRows();
    Require(fixture.model.requests.size() == 2u, "the resting list asks once, at the deadline the schedule ticks");
    const PendingRowsGridModel::Request farWant = fixture.model.requests.back();
    const size_t farRows                        = farLast - farFirst + 1u;
    Require(farWant.first == farFirst - farRows && farWant.count == 3u * farRows,
            std::format("the far want is the view [{}, {}] with one viewport each side: [{}, +{})", farFirst, farLast, farWant.first, farWant.count).c_str());

    // The rows arrive: the paint that shows them asks nothing.
    fixture.model.SetState(farWant.first, farWant.count, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(farWant.first, farWant.count, farWant.generation), "the arrival is accepted");
    fixture.Paint();
    Require(fixture.model.requests.size() == 2u, "no RequestRows after an arrival that covers the view");
}

// Test 3 and test 6: an arrival repaints only the arrived rows in view and reads nothing itself; an arrival made from inside
// the Grid's own paint (a cell read) is neither lost nor recursive. Native region frames at 96 DPI; the model counts the reads.
void TestGridRowArrivalRepaintsOnlyTheArrivedRows()
{
    const bool ran = RegionFrameProbe::RunOnProbeThread([]
    {
        PendingRowsGridModel model(200u);
        AttachedHostWindow window;
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(24.0f);
        grid->SetModel(&model);
        window.Host().SetRoot(std::move(root));
        // Slice 1b: the dispatcher's wakes run at the frozen test clock too, so the placeholders' pulse steps (due 50 ms after the
        // clock) never come due while the frames below are pumped: the frames counted are the arrival's alone.
        window.Host().DebugSetAnimationClockOwnsWakesForTest(true);
        window.Host().DebugSetAnimationClockForTest(10'000u);
        const auto restoreClock = wil::scope_exit([&]
        {
            window.Host().DebugSetAnimationClockForTest(std::nullopt);
            window.Host().DebugSetAnimationClockOwnsWakesForTest(false);
        });
        RegionFrameProbe::PlaceAt96Dpi(window, SIZE{320, 220});
        // The shown window settles past the grace (the placeholders shown, no deadline of the Grid left): frames until a round
        // of the schedule and the pump presents nothing.
        for (const uint64_t nowMs : {10'000u, 10'200u})
        {
            window.Host().DebugSetAnimationClockForTest(nowMs);
            for (int round = 0; round < 16; ++round)
            {
                const DxUi::Detail::WorkCounterScope settle;
                static_cast<void>(window.Host().DebugAnimationTickForTest(nowMs));
                RegionFrameProbe::PumpFrames(window);
                if (settle.Delta().frame.presents == 0u)
                    break;
            }
        }
        Require(! grid->DebugGetPlaceholderRowRects().empty(), "past the grace, the pending rows show their placeholders");
        const uint64_t generation = grid->GetRowRequestGeneration();

        // Rows 2 and 3 arrive; row 150 (out of view) with them.
        model.SetState(2u, 2u, DxUi::ModelRowState::Ready);
        model.SetState(150u, 1u, DxUi::ModelRowState::Ready);
        model.ResetCounts();
        {
            const DxUi::Detail::WorkCounterScope work;
            Require(grid->NotifyRowStatesChanged(2u, 2u, generation) && grid->NotifyRowStatesChanged(150u, 1u, generation), "the arrivals are accepted");
            Require(model.runCalls == 0u && model.cellReads == 0u && model.styleReads == 0u, "an arrival reads no row of the model");
            Require(work.Delta().lists.gridRowArrivals == 2u, "both arrivals are counted");
            RegionFrameProbe::PumpFrames(window);
            const auto frame = work.Delta().frame;
            std::cout << std::format(
                "    [W10.3] arrival of rows 2-3: {} present(s), {} partial, {} pixels\n", frame.presents, frame.presentsPartial, frame.presentPixels);
            DxUi::Detail::ForEachWorkCounter(work.Delta(),
                                             [](const char* group, const char* name, uint64_t value)
            {
                if (value != 0u && std::string_view(group) == "frame")
                    std::cout << std::format("      {}.{} = {}\n", group, name, value);
            });
            Require(frame.presentsPartial >= 1u && frame.presentPixels > 0u && frame.presentPixels <= 304u * 52u,
                    std::format("the arrival presents the two rows alone ({} pixels)", frame.presentPixels).c_str());
            Require(model.rowsRead == std::set<size_t>{2u, 3u} && model.pendingCellReads == 0u, "the frame reads the arrived rows alone");
        }

        std::cout << "    [W10.3] the arrival's region frame is verified\n";
        // Test 6: row 0 arrives from inside the paint, while row 4 (ready) is read: row 0 was already drawn pending.
        model.SetState(4u, 1u, DxUi::ModelRowState::Ready);
        bool inNotify       = false;
        bool notified       = false;
        uint64_t recursion  = 0u;
        model.onGetCellData = [&](size_t row)
        {
            if (inNotify)
                ++recursion;
            if (row != 4u || notified)
                return;
            notified = true;
            model.SetState(0u, 1u, DxUi::ModelRowState::Ready);
            inNotify = true;
            Require(grid->NotifyRowStatesChanged(0u, 1u, generation), "the arrival made during the paint is accepted");
            inNotify = false;
        };
        // The model changes row 0 in the middle of row 4's region frame, so that frame ends with row 0 still drawn pending and
        // its repaint asked of the next frame: the frame verifier, which compares each frame with a whole paint of the state at
        // its end, would call that row stale. It is off for these frames; the reads below show the next frame repaints row 0.
        const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
        DxUi::Detail::SetPaintRegionVerificationForTest(false);
        const auto restoreVerification = wil::scope_exit([verifying] { DxUi::Detail::SetPaintRegionVerificationForTest(verifying); });
        static_cast<void>(grid->NotifyRowStatesChanged(4u, 1u, generation));
        model.ResetCounts();
        RegionFrameProbe::PumpFrames(window);
        model.onGetCellData = nullptr;
        Require(notified && recursion == 0u, "the arrival made during the paint paints nothing inside the call");
        Require(model.rowsRead.contains(0u) && model.rowsRead.contains(4u), "the row that arrived during the paint is repainted by a later frame (not lost)");
    });
    if (! ran)
        std::cout << "    [W10.3] no interactive window station: the region frames were not run\n";
}

// Test 4: a stale generation, a model that is not an availability and another thread are refused, and repaint nothing.
void TestGridRowArrivalRefusals()
{
    PendingGridWindow fixture(100u);
    fixture.Paint();
    const uint64_t generation = fixture.grid->GetRowRequestGeneration();
    fixture.grid->NotifyDataChanged();
    Require(fixture.grid->GetRowRequestGeneration() != generation, "a published change moves the generation");
    fixture.Paint();
    {
        const DxUi::Detail::WorkCounterScope work;
        const uint64_t invalidations = fixture.window.Host().DebugGetInvalidateCount();
        Require(! fixture.grid->NotifyRowStatesChanged(0u, 4u, generation), "a stale generation is refused");
        Require(work.Delta().lists.gridStaleArrivals == 1u && work.Delta().lists.gridRowArrivals == 0u, "the stale arrival is counted");
        Require(work.Delta().frame.invalidations == 0u && fixture.window.Host().DebugGetInvalidateCount() == invalidations,
                "the stale arrival repaints nothing");
    }
    Require(fixture.grid->NotifyRowStatesChanged(0u, 4u, fixture.grid->GetRowRequestGeneration()), "the current generation is accepted");

    DWORD refusal = 0u;
    bool refused  = false;
    std::thread foreign([&]
    {
        SetLastError(0u);
        refused = ! fixture.grid->NotifyRowStatesChanged(0u, 1u, fixture.grid->GetRowRequestGeneration());
        refusal = GetLastError();
    });
    foreign.join();
    Require(refused && refusal == ERROR_INVALID_THREAD_ID, "an arrival from another thread is refused and reported");

    ArithmeticGridModel plain(50u, {});
    fixture.grid->SetModel(&plain);
    Require(! fixture.grid->NotifyRowStatesChanged(0u, 1u, fixture.grid->GetRowRequestGeneration()), "a model that is not an availability is refused");
    fixture.grid->SetModel(nullptr);
}

// The generation to answer with is the one of the control's latest request: a model that answers an older request after the
// data changed is refused, and its rows stay drawn as placeholders (nothing is repainted); the same rows delivered under
// GetRowRequestGeneration() draw.
void TestGridAnswerUnderAnOlderGenerationLeavesPlaceholders()
{
    PendingGridWindow fixture(100u);
    fixture.Paint();
    const uint64_t requested = fixture.grid->GetRowRequestGeneration();
    fixture.grid->NotifyDataChanged();
    Require(fixture.grid->GetRowRequestGeneration() != requested, "the data change moves the generation");
    fixture.Paint();
    fixture.At(1'200u);
    static_cast<void>(fixture.window.Host().DebugAnimationTickForTest(1'200u));
    {
        const DxUi::Detail::WorkCounterScope work;
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells > 0u, "past the grace the pending rows draw placeholders");
    }
    fixture.model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
    const uint64_t invalidations = fixture.window.Host().DebugGetInvalidateCount();
    Require(! fixture.grid->NotifyRowStatesChanged(0u, 100u, requested), "an answer under the generation of the earlier request is refused");
    Require(fixture.window.Host().DebugGetInvalidateCount() == invalidations,
            "and repaints nothing: the rows stay drawn as placeholders until another repaint");
    Require(fixture.grid->NotifyRowStatesChanged(0u, 100u, fixture.grid->GetRowRequestGeneration()),
            "the same answer under GetRowRequestGeneration() is taken");
    Require(fixture.window.Host().DebugGetInvalidateCount() != invalidations, "and repaints the rows in view");
    fixture.model.ResetCounts();
    const DxUi::Detail::WorkCounterScope work;
    fixture.Paint();
    Require(work.Delta().lists.gridPlaceholderCells == 0u && fixture.model.cellReads > 0u, "the delivered rows draw their content");
}

// Test 5: no bar before the pending episode is 150 ms old, the bar after; rows scrolled in later show theirs at once; data is
// never delayed; the grace deadline keeps a request the Grid already holds.
void TestGridPlaceholdersWaitForTheGrace()
{
    PendingGridWindow fixture(1'000u);
    auto& host = fixture.window.Host();
    {
        const DxUi::Detail::WorkCounterScope work;
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells == 0u, "no bar at the start of the episode");
    }
    // Rows that arrive during the grace draw their content at once.
    fixture.model.SetState(0u, 2u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(0u, 2u, fixture.grid->GetRowRequestGeneration()), "the early arrival is accepted");
    fixture.At(1'100u);
    fixture.model.ResetCounts();
    {
        const DxUi::Detail::WorkCounterScope work;
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells == 0u && fixture.model.rowsRead == std::set<size_t>{0u, 1u},
                "100 ms in: the arrived rows draw their content, the pending ones nothing");
    }
    Require(host.DebugScheduleHoldsControlForTest(fixture.grid), "the Grid holds a tick for the end of the grace");
    fixture.At(1'149u);
    static_cast<void>(host.DebugAnimationTickForTest(1'149u));
    {
        const DxUi::Detail::WorkCounterScope work;
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells == 0u, "149 ms in: still no bar");
    }
    fixture.At(1'150u);
    {
        const DxUi::Detail::WorkCounterScope work;
        static_cast<void>(host.DebugAnimationTickForTest(1'150u));
        Require(work.Delta().frame.tickCalls >= 1u, "the schedule ticks the Grid at the end of the grace");
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells > 0u, "150 ms in: the pending cells draw their bars");
    }
    // Rows scrolled in during an episode older than 150 ms show their bars at once.
    fixture.grid->DebugSetVerticalScrollOffset(24.0 * 3.0);
    {
        const DxUi::Detail::WorkCounterScope work;
        fixture.Paint();
        Require(work.Delta().lists.gridPlaceholderCells > 0u, "rows scrolled in later show their bars at once");
    }

    // A Grid whose busy header spins keeps its spinner's wakes: the grace deadline does not replace them. W5.4: the spinner
    // loops on curve.loop in steps of 125 ms and asks one tick per step (it asked every frame before): the frame after the paint
    // starts its loop, and the first frame past 125 ms from that start (frame 9, before the grace ends at 150 ms) is its next step.
    PendingGridWindow busy(100u);
    busy.grid->SetHeaderBusy(true);
    busy.Paint();
    for (uint64_t frame = 1u; frame <= 9u; ++frame)
    {
        const DxUi::Detail::WorkCounterScope work;
        busy.At(1'000u + frame * 16u);
        static_cast<void>(busy.window.Host().DebugAnimationTickForTest(busy.nowMs));
        const bool ticked = work.Delta().frame.tickCalls >= 1u;
        if (frame == 1u || frame == 9u)
            Require(ticked, std::format("the busy Grid is ticked at frame {} of the grace (its spinner's loop starts, then steps)", frame).c_str());
    }
}

// Test 7: hidden: one empty want, once; removed from its host, moved or torn down with it: nothing is called on the model; nothing is sent to a replaced model.
void TestGridPendingWantIsCancelledWhenHiddenOrRemoved()
{
    PendingGridWindow fixture(1'000u);
    fixture.Paint();
    Require(fixture.model.requests.size() == 1u && fixture.model.requests.back().count > 0u, "the shown Grid wants its rows");
    fixture.grid->SetVisible(false);
    Require(fixture.model.requests.size() == 2u && fixture.model.requests.back().count == 0u, "hiding the Grid sends an empty want");
    fixture.grid->SetVisible(true);
    fixture.grid->SetVisible(false);
    Require(fixture.model.requests.size() == 2u, "the empty want is sent once");
    fixture.grid->SetVisible(true);
    fixture.Paint();
    Require(fixture.model.requests.size() == 3u && fixture.model.requests.back().count > 0u, "shown again, the Grid wants its rows again");
    std::unique_ptr<DxUi::Control> removed = fixture.panel->TakeChild(0u);
    Require(removed.get() == fixture.grid, "the Grid is taken out of its host");
    Require(fixture.model.requests.size() == 3u, "removed from its host, the Grid calls nothing on its model (only a hidden one does)");
    removed.reset();
    Require(fixture.model.requests.size() == 3u, "a destroyed Grid sends nothing");

    // Removed with a request outstanding, the Grid forgets it locally: put back in its host and painted, it asks again for the rows
    // in view, with the current generation.
    {
        PendingGridWindow moved(1'000u);
        moved.Paint();
        Require(moved.model.requests.size() == 1u, "the shown Grid asks once");
        std::unique_ptr<DxUi::Control> taken = moved.panel->TakeChild(0u);
        Require(moved.model.requests.size() == 1u, "taken out of its host: nothing is sent");
        moved.window.Host().SetRoot(std::move(taken)); // put back in a host: as its root
        moved.Paint();
        Require(moved.model.requests.size() == 2u && moved.model.requests.back().count > 0u &&
                    moved.model.requests.back().generation == moved.grid->GetRowRequestGeneration(),
                "attached again and painted, the Grid asks once more for the rows in view, with the current generation");
    }

    // The host torn down (Detach, then its destruction) with a request outstanding: the model, marked gone first, is not called.
    {
        uint64_t late = 0u;
        {
            PendingGridWindow torn(1'000u);
            torn.model.lateRequests = &late;
            torn.Paint();
            Require(torn.model.requests.size() == 1u, "the shown Grid asks once");
            torn.model.gone = true;
            torn.window.Host().Detach();
            Require(torn.model.requests.size() == 1u && late == 0u, "the host's Detach calls nothing on the model");
        }
        Require(late == 0u, "the host's destruction calls nothing on the model");
    }
    {
        uint64_t late = 0u;
        {
            PendingGridWindow torn(1'000u);
            torn.model.lateRequests = &late;
            torn.Paint();
            torn.model.gone = true;
        }
        Require(late == 0u, "a window that closes with a request outstanding calls nothing on the model");
    }

    // A replaced model hears nothing more.
    PendingGridWindow replaced(1'000u);
    replaced.Paint();
    Require(replaced.model.requests.size() == 1u, "the first model is asked its rows");
    PendingRowsGridModel next(10u);
    next.SetState(0u, 10u, DxUi::ModelRowState::Ready);
    replaced.grid->SetModel(&next);
    replaced.grid->SetVisible(false);
    Require(replaced.model.requests.size() == 1u && next.requests.empty(), "nothing is sent to a replaced model, nor a want the new one never had");
}

// Test 8: the bar itself, by pixels. Row 0 plain, row 1 alternate, row 2 selected, row 3 hovered; light, dark and High
// Contrast at 96 and 144 DPI, and right to left. A bar lies in the cell's content rectangle (8 DIP sides, 3 DIP top and
// bottom), centred, 8 DIP high, 40 to 85 % of the content width from the column's leading edge; a checkbox column has a
// 12 DIP square. The same rows draw the same bars every time.
void TestGridPlaceholderBarsByPixels()
{
    enum class Look : uint8_t
    {
        Light,
        Dark,
        HighContrast,
    };
    struct Case
    {
        Look look        = Look::Light;
        UINT dpi         = 96u;
        bool rtl         = false;
        const char* name = "";
    };
    const std::array cases{Case{Look::Light, 96u, false, "light 96"},
                           Case{Look::Dark, 96u, false, "dark 96"},
                           Case{Look::HighContrast, 96u, false, "high contrast 96"},
                           Case{Look::Light, 144u, false, "light 144"},
                           Case{Look::Dark, 144u, false, "dark 144"},
                           Case{Look::HighContrast, 144u, false, "high contrast 144"},
                           Case{Look::Light, 96u, true, "light 96 right to left"}};
    const bool ran = RegionFrameProbe::RunOnProbeThread([&]
    {
        for (const Case& test : cases)
        {
            const float scale = static_cast<float>(test.dpi) / 96.0f;
            PendingRowsGridModel model(40u);
            AttachedHostWindow window;
            auto root  = std::make_unique<DxUi::Panel>();
            auto* grid = root->AddChild<DxUi::Grid>();
            grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 380.0f, 140.0f));
            grid->SetRowHeightDip(24.0f);
            grid->SetHeaderHeightDip(24.0f);
            if (test.rtl)
                grid->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
            grid->SetModel(&model);
            DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(test.look == Look::Dark);
            theme.reducedMotion      = true; // hover and selection land at once; the grace is not motion and still holds
            if (test.look == Look::HighContrast)
            {
                theme.highContrast      = true;
                theme.windowBackground  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f);
                theme.surfaceBackground = D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f);
                theme.text              = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
                theme.disabledText      = D2D1::ColorF(0.0f, 1.0f, 0.0f, 1.0f);
            }
            window.Host().SetTheme(theme);
            window.Host().SetRoot(std::move(root));
            window.Host().DebugSetAnimationClockForTest(5'000u);
            const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
            const SIZE clientPx{static_cast<LONG>(std::lround(400.0f * scale)), static_cast<LONG>(std::lround(160.0f * scale))};
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the bar window shows off-screen without activation");
            RECT outer{};
            GetWindowRect(window.Hwnd(), &outer);
            bool handled = false;
            static_cast<void>(
                window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(test.dpi, test.dpi), reinterpret_cast<LPARAM>(&outer), handled));
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the bar window keeps its size");
            Require(window.Host().GetDpi() == static_cast<float>(test.dpi), std::format("{}: the window paints at its DPI", test.name).c_str());
            const uint64_t row2 = 1002u;
            grid->SetSelectedRowIds(std::span<const uint64_t>(&row2, 1u));
            const std::optional<D2D1_RECT_F> hoverCell = grid->GetVisibleCellRect(3u, 0u);
            Require(hoverCell.has_value(), "row 3 is in view");
            static_cast<void>(grid->OnMouseMove(window.Host(), D2D1::Point2F(hoverCell->left + 4.0f, (hoverCell->top + hoverCell->bottom) * 0.5f), 0u));

            DxUi::WindowHostBitmapCapture grace;
            Require(window.Host().DebugCaptureBitmap(grace), "the grace frame paints");
            window.Host().DebugSetAnimationClockForTest(5'200u);
            DxUi::WindowHostBitmapCapture bars;
            Require(window.Host().DebugCaptureBitmap(bars), "the bar frame paints");
            DxUi::WindowHostBitmapCapture again;
            Require(window.Host().DebugCaptureBitmap(again), "the bars paint again");
            Require(again.bgraPixels == bars.bgraPixels, std::format("{}: the same rows draw the same bars", test.name).c_str());
            Require(grace.widthPx == bars.widthPx && grace.heightPx == bars.heightPx, "the captures have one size");

            const auto pixel = [&](const DxUi::WindowHostBitmapCapture& image, LONG x, LONG y)
            {
                const size_t offset = (static_cast<size_t>(y) * image.widthPx + static_cast<size_t>(x)) * 4u;
                return std::array<int, 3>{image.bgraPixels[offset + 2u], image.bgraPixels[offset + 1u], image.bgraPixels[offset]};
            };
            const auto differs = [&](LONG x, LONG y)
            {
                const auto a = pixel(grace, x, y);
                const auto b = pixel(bars, x, y);
                return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) > 6;
            };
            for (size_t row = 0u; row < 4u; ++row)
            {
                for (size_t column = 0u; column < 3u; ++column)
                {
                    const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, column);
                    Require(cell.has_value(), "the cell is in view");
                    const D2D1_RECT_F content = D2D1::RectF(cell->left + 8.0f, cell->top + 3.0f, cell->right - 8.0f, cell->bottom - 3.0f);
                    const float centreY       = (content.top + content.bottom) * 0.5f;
                    const LONG yPx            = static_cast<LONG>(std::floor(centreY * scale));
                    LONG minX = LONG_MAX, maxX = -1;
                    for (LONG x = static_cast<LONG>(std::floor(cell->left * scale)); x < static_cast<LONG>(std::ceil(cell->right * scale)); ++x)
                        if (differs(x, yPx))
                        {
                            minX = (std::min)(minX, x);
                            maxX = (std::max)(maxX, x);
                        }
                    const std::string where = std::format("{}: row {} column {}", test.name, row, column);
                    Require(maxX >= 0, std::format("{} draws a placeholder", where).c_str());
                    const LONG midX = (minX + maxX) / 2;
                    LONG minY = LONG_MAX, maxY = -1;
                    for (LONG y = static_cast<LONG>(std::floor(cell->top * scale)); y < static_cast<LONG>(std::ceil(cell->bottom * scale)); ++y)
                        if (differs(midX, y))
                        {
                            minY = (std::min)(minY, y);
                            maxY = (std::max)(maxY, y);
                        }
                    const float widthDip       = static_cast<float>(maxX - minX + 1) / scale;
                    const float heightDip      = static_cast<float>(maxY - minY + 1) / scale;
                    const float tolerance      = 1.5f / scale + 0.5f;
                    const bool checkbox        = column == 2u;
                    const float expectedHeight = checkbox ? 12.0f : 8.0f;
                    Require(
                        std::abs(heightDip - expectedHeight) <= tolerance &&
                            std::abs(static_cast<float>(minY + maxY + 1) * 0.5f / scale - centreY) <= tolerance,
                        std::format("{}: the placeholder is {} DIP high, centred (found {:.2f} DIP at {}-{} px)", where, expectedHeight, heightDip, minY, maxY)
                            .c_str());
                    const float contentWidth = content.right - content.left;
                    if (checkbox)
                        Require(std::abs(widthDip - 12.0f) <= tolerance,
                                std::format("{}: the checkbox placeholder is a 12 DIP square ({:.2f})", where, widthDip).c_str());
                    else
                        Require(widthDip >= 0.40f * contentWidth - tolerance && widthDip <= 0.85f * contentWidth + tolerance,
                                std::format("{}: the bar is 40 to 85 % of the content width ({:.2f} of {:.2f} DIP)", where, widthDip, contentWidth).c_str());
                    // Leading edge: column 1 is trailing-aligned; right to left mirrors both.
                    const bool startsLeft   = (column == 1u) == test.rtl;
                    const float edgeDip     = startsLeft ? static_cast<float>(minX) / scale : static_cast<float>(maxX + 1) / scale;
                    const float expectedDip = startsLeft ? content.left : content.right;
                    Require(std::abs(edgeDip - expectedDip) <= tolerance,
                            std::format("{}: the placeholder starts at the column's leading edge ({:.2f} against {:.2f} DIP)", where, edgeDip, expectedDip)
                                .c_str());
                    // Colour: a tint of the row's fill in light and dark; hollow (the fill inside, an outline) in High Contrast.
                    const auto fill   = pixel(grace, midX, yPx);
                    const auto centre = pixel(bars, midX, yPx);
                    if (test.look == Look::HighContrast)
                    {
                        Require(std::abs(fill[0] - centre[0]) + std::abs(fill[1] - centre[1]) + std::abs(fill[2] - centre[2]) <= 6,
                                std::format("{}: the High Contrast placeholder is hollow", where).c_str());
                        if (row != 2u)
                        {
                            const auto top    = pixel(bars, midX, minY);
                            const auto inside = pixel(bars, midX, minY + 1);
                            const auto edge   = top[1] >= inside[1] ? top : inside;
                            Require(edge[1] > edge[0] + 40 && edge[1] > edge[2] + 40,
                                    std::format("{}: the High Contrast outline is GrayText ({},{},{})", where, edge[0], edge[1], edge[2]).c_str());
                        }
                    }
                    else if (row != 2u)
                    {
                        const float amount = test.look == Look::Dark ? 0.12f : 0.10f;
                        for (size_t channel = 0u; channel < 3u; ++channel)
                        {
                            const float ink      = channel == 0u ? theme.text.r : channel == 1u ? theme.text.g : theme.text.b;
                            const float expected = static_cast<float>(fill[channel]) + (ink * 255.0f - static_cast<float>(fill[channel])) * amount;
                            Require(std::abs(static_cast<float>(centre[channel]) - expected) <= 4.0f,
                                    std::format("{}: the bar is the text over the row fill at {:.0f} % (channel {}: {} against {:.1f})",
                                                where,
                                                amount * 100.0f,
                                                channel,
                                                centre[channel],
                                                expected)
                                        .c_str());
                        }
                    }
                }
            }
        }
    });
    if (! ran)
        std::cout << "    [W10.3] no interactive window station: the placeholder pixels were not checked\n";
}
} // namespace

// --- W10.3 slice 2: the Grid's other readers leave a pending row alone.

// Step 1: the animation probe skips pending runs; a Grid resting on pending rows asks for no frame because of them.
void TestGridAnimationProbeSkipsPendingRows()
{
    PendingGridWindow fixture(100u);
    fixture.model.spinners = true;
    fixture.model.ResetCounts();
    // SetModel left the probe's answer unknown, so this tick asks the model about the visible cells.
    Require(! fixture.grid->Tick(fixture.window.Host(), fixture.nowMs), "a Grid resting on pending rows asks for no frame because of them");
    Require(fixture.model.pendingCellReads == 0u,
            std::format("the animation probe reads no cell of a pending row ({} reads)", fixture.model.pendingCellReads).c_str());
    Require(fixture.model.runCalls == 1u, std::format("one GetRowRun covers the pending rows in view ({} calls)", fixture.model.runCalls).c_str());

    fixture.model.SetState(0u, 2u, DxUi::ModelRowState::Ready);
    fixture.grid->NotifyDataChanged(); // the probe's answer is unknown again
    fixture.model.ResetCounts();
    Require(fixture.grid->Tick(fixture.window.Host(), fixture.nowMs), "a ready row with a spinner still asks for frames");
    Require(fixture.model.pendingCellReads == 0u && ! fixture.model.rowsRead.empty() && *fixture.model.rowsRead.rbegin() < 2u,
            "the probe reads ready rows only");
    Require(fixture.model.runCalls == 2u, std::format("a ready run and a pending run: two GetRowRun ({} calls)", fixture.model.runCalls).c_str());
}

// Step 2: the hovered pending row draws hover, no cell is read and no tooltip is scheduled; once the row arrives under the
// resting pointer nothing pops up, and the next pointer move shows the tooltip.
void TestGridHoverOfAPendingRowReadsNoCell()
{
    PendingGridWindow fixture(100u);
    fixture.model.tooltips = true;
    fixture.model.SetState(0u, 1u, DxUi::ModelRowState::Ready);
    auto& host = fixture.window.Host();
    fixture.Paint();
    fixture.model.ResetCounts();

    const auto pointInRow = [](size_t row, float x) { return D2D1::Point2F(x, 24.0f + 24.0f * static_cast<float>(row) + 10.0f); };
    static_cast<void>(fixture.grid->OnMouseMove(host, pointInRow(3u, 10.0f), 0u));
    Require(fixture.grid->DebugGetHoveredRow() == std::optional<size_t>(3u), "the pending row is hovered (it draws hover)");
    Require(fixture.model.pendingCellReads == 0u,
            std::format("a pointer move over a pending row reads no cell ({} reads)", fixture.model.pendingCellReads).c_str());
    Require(! host.HasTooltip(), "a pending row schedules no tooltip");

    // The row arrives under the resting pointer: nothing pops up by itself.
    fixture.model.SetState(3u, 1u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(3u, 1u, fixture.grid->GetRowRequestGeneration()), "the arrival is accepted");
    fixture.Paint();
    Require(! host.HasTooltip(), "a row that arrives under the resting pointer pops nothing up");

    // The next pointer move shows it.
    static_cast<void>(fixture.grid->OnMouseMove(host, pointInRow(3u, 12.0f), 0u));
    Require(host.HasTooltip() && host.GetTooltipText() == L"Tooltip of row 3", "the next pointer move shows the arrived row's tooltip");
}

// A hovered row's tooltip does not outlive the row's content: a notice whose range holds the hovered row begins the tooltip's
// hide, one whose range does not leaves the tooltip alone. Neither reads the model.
void TestGridTooltipEndsWhenItsRowLeavesReady()
{
    PendingGridWindow fixture(100u);
    fixture.model.tooltips = true;
    fixture.model.SetState(0u, 6u, DxUi::ModelRowState::Ready);
    auto& host = fixture.window.Host();
    fixture.Paint();
    const auto pointInRow = [](size_t row, float x) { return D2D1::Point2F(x, 24.0f + 24.0f * static_cast<float>(row) + 10.0f); };
    static_cast<void>(fixture.grid->OnMouseMove(host, pointInRow(3u, 10.0f), 0u));
    Require(host.HasTooltip() && host.GetTooltipText() == L"Tooltip of row 3", "the ready hovered row shows its tooltip");
    const auto advance = [&](uint64_t ms)
    {
        fixture.At(fixture.nowMs + ms);
        static_cast<void>(host.DebugAnimationTickForTest(fixture.nowMs));
    };

    // Rows 4 and 10 go back to pending: the hovered row 3 is not in the range, and its tooltip stays.
    fixture.model.SetState(4u, 1u, DxUi::ModelRowState::Pending);
    fixture.model.SetState(10u, 1u, DxUi::ModelRowState::Failed);
    fixture.model.ResetCounts();
    Require(fixture.grid->NotifyRowStatesChanged(4u, 1u, fixture.grid->GetRowRequestGeneration()) &&
                fixture.grid->NotifyRowStatesChanged(10u, 1u, fixture.grid->GetRowRequestGeneration()),
            "the notices are accepted");
    Require(fixture.model.runCalls == 0u && fixture.model.cellReads == 0u, "a notice reads nothing from the model");
    advance(300u);
    Require(host.HasTooltip() && host.GetTooltipText() == L"Tooltip of row 3", "a notice that does not hold the hovered row keeps its tooltip");

    // The hovered row goes back to pending: its tooltip hides.
    fixture.model.SetState(3u, 1u, DxUi::ModelRowState::Pending);
    Require(fixture.grid->NotifyRowStatesChanged(2u, 3u, fixture.grid->GetRowRequestGeneration()), "rows 2 to 4 change state");
    Require(fixture.model.runCalls == 0u && fixture.model.cellReads == 0u, "the notice reads nothing from the model");
    advance(300u);
    Require(! host.HasTooltip(), "the tooltip of a hovered row that left Ready hides");

    // Ready again: nothing pops up by itself; the next pointer move shows it.
    fixture.model.SetState(3u, 1u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(3u, 1u, fixture.grid->GetRowRequestGeneration()), "row 3 arrives again");
    advance(300u);
    Require(! host.HasTooltip(), "a row that becomes ready under the resting pointer pops nothing up");
    static_cast<void>(fixture.grid->OnMouseMove(host, pointInRow(3u, 12.0f), 0u));
    Require(host.HasTooltip() && host.GetTooltipText() == L"Tooltip of row 3", "the next pointer move shows the tooltip");
}

// A keyboard inspection of the focused cell does not outlive the row's content: a notice whose range holds the focused row
// clears it, one whose range does not leaves it alone.
void TestGridInspectionEndsWhenTheFocusedRowLeavesReady()
{
    PendingGridWindow fixture(100u);
    fixture.model.SetState(0u, 6u, DxUi::ModelRowState::Ready);
    auto& host = fixture.window.Host();
    fixture.Paint();
    host.SetFocusControl(fixture.grid, false);
    Require(fixture.grid->RequestSelectRow(2u, 0u) && fixture.grid->GetFocusedRowId() == 1002u, "row 2 is focused");
    Require(fixture.grid->InspectFocusedCell() && host.IsTooltipInspectionActive(), "the focused cell is inspected");

    fixture.model.SetState(4u, 2u, DxUi::ModelRowState::Pending);
    fixture.model.ResetCounts();
    Require(fixture.grid->NotifyRowStatesChanged(4u, 2u, fixture.grid->GetRowRequestGeneration()), "rows 4 and 5 go back to pending");
    Require(fixture.model.runCalls == 0u && fixture.model.cellReads == 0u, "the notice reads no row of the model");
    Require(host.IsTooltipInspectionActive(), "a notice that does not hold the focused row keeps the inspection");

    fixture.model.SetState(2u, 1u, DxUi::ModelRowState::Failed);
    Require(fixture.grid->NotifyRowStatesChanged(1u, 2u, fixture.grid->GetRowRequestGeneration()), "rows 1 and 2 change state");
    Require(fixture.model.runCalls == 0u && fixture.model.cellReads == 0u, "the notice reads no row of the model");
    Require(! host.IsTooltipInspectionActive() && ! host.HasTooltip(), "the inspection of a focused row that left Ready is cleared");
}

// Step 3: a press on a pending row selects and focuses it and reads no cell; a double-click activates the row; no checkbox of a
// pending row toggles, by pointer, key or call.
void TestGridPressOfAPendingRowReadsNoCell()
{
    struct Delegate final : DxUi::IGridDelegate
    {
        using IGridDelegate::OnGridCheckboxToggled;
        using IGridDelegate::OnGridRowActivated;
        void OnGridCheckboxToggled(DxUi::Grid&, size_t, size_t, bool) override
        {
            ++toggled;
        }
        void OnGridRowActivated(DxUi::Grid&, size_t rowIndex) override
        {
            activatedRows.push_back(rowIndex);
        }
        size_t toggled = 0u;
        std::vector<size_t> activatedRows;
    };
    PendingGridWindow fixture(100u);
    Delegate delegate;
    fixture.grid->SetDelegate(&delegate);
    auto& host = fixture.window.Host();
    fixture.Paint();
    const D2D1_RECT_F cell     = fixture.grid->GetVisibleCellRect(3u, 2u).value();
    const D2D1_POINT_2F center = D2D1::Point2F((cell.left + cell.right) * 0.5f, (cell.top + cell.bottom) * 0.5f);
    // The selection's accessibility snapshot reads no content of a pending row either (W10.3 slice 3): the press reads nothing.
    fixture.model.ResetCounts();
    static_cast<void>(fixture.grid->OnMouseDown(host, center, false, 0u));
    static_cast<void>(fixture.grid->OnMouseUp(host, center, false, 0u));
    Require(
        fixture.model.pendingCellReads == 0u && fixture.model.pendingStyleReads == 0u,
        std::format("a press on a pending row reads no cell ({} cells, {} styles)", fixture.model.pendingCellReads, fixture.model.pendingStyleReads).c_str());
    fixture.model.ResetCounts();
    Require(fixture.grid->GetFocusedRowId() == 1003u && fixture.grid->GetSelectionModel().GetCount() == 1u, "the press selects and focuses the row");
    Require(delegate.toggled == 0u, "a pending cell is not a checkbox");

    Require(fixture.grid->OnMouseDoubleClick(host, center, false, 0u), "the double-click is handled");
    Require(delegate.activatedRows == std::vector<size_t>{3u}, "a double-click activates the pending row");
    Require(fixture.model.pendingCellReads == 0u && delegate.toggled == 0u, "and reads no cell and toggles nothing");

    Require(! fixture.grid->RequestToggleCheckboxCell(host, 3u, 2u), "a pending row's checkbox is not toggled by a call");
    static_cast<void>(fixture.grid->OnKeyDown(host, VK_SPACE, 0u));
    Require(delegate.toggled == 0u && fixture.model.pendingCellReads == 0u, "nor by the space key, and no cell is read");

    // Ready, the same row's checkbox toggles as before.
    fixture.model.SetState(3u, 1u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->RequestToggleCheckboxCell(host, 3u, 2u) && delegate.toggled == 1u, "a ready row's checkbox toggles");
}

// Step 4: Ctrl+C with any selected row pending or failed is refused (the key stays unhandled, nothing is read or requested);
// a selection of ready rows copies as before.
void TestGridCopyIsRefusedWithAPendingRowSelected()
{
    PendingGridWindow fixture(100u);
    auto& host = fixture.window.Host();
    fixture.grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
    fixture.model.SetState(0u, 2u, DxUi::ModelRowState::Ready);
    fixture.Paint();
    fixture.grid->GetSelectionModel().SetSingle(1000u);
    fixture.grid->GetSelectionModel().Toggle(1001u);
    Require(fixture.grid->BuildSelectionTsv() == L"Row 0 0\tRow 0 1\t[x]\r\nRow 1 0\tRow 1 1\t[ ]", "ready rows copy as before");

    fixture.model.SetState(5u, 1u, DxUi::ModelRowState::Failed);
    fixture.grid->GetSelectionModel().Toggle(1005u);
    fixture.model.ResetCounts();
    const size_t requests = fixture.model.requests.size();
    Require(fixture.grid->BuildSelectionTsv().empty() && ! fixture.grid->OnCopy(host), "a selection with a failed row is not copied: the key stays unhandled");
    Require(fixture.model.cellReads == 0u && fixture.model.requests.size() == requests,
            std::format("the refusal reads no cell ({}) and requests nothing", fixture.model.cellReads).c_str());

    fixture.grid->GetSelectionModel().SetSingle(1003u);
    Require(fixture.grid->BuildSelectionTsv().empty() && ! fixture.grid->OnCopy(host), "a pending row alone is not copied either");
    Require(fixture.model.cellReads == 0u, "and reads no cell");
}

// Step 5: inspection, metrics and debug state read no content of a pending row.
void TestGridInspectionAndMetricsOfPendingRowsReadNoContent()
{
    PendingGridWindow fixture(100u);
    auto& host = fixture.window.Host();
    fixture.model.SetState(0u, 1u, DxUi::ModelRowState::Ready);
    fixture.model.SetState(5u, 1u, DxUi::ModelRowState::Failed);
    fixture.Paint();
    const D2D1_RECT_F cell     = fixture.grid->GetVisibleCellRect(3u, 0u).value();
    const D2D1_POINT_2F center = D2D1::Point2F((cell.left + cell.right) * 0.5f, (cell.top + cell.bottom) * 0.5f);
    static_cast<void>(fixture.grid->OnMouseDown(host, center, false, 0u)); // focuses the pending row 3
    static_cast<void>(fixture.grid->OnMouseUp(host, center, false, 0u));
    Require(fixture.grid->GetFocusedRowId() == 1003u, "the pending row is focused");
    fixture.model.ResetCounts();

    Require(! fixture.grid->InspectFocusedCell() && ! fixture.grid->IsFocusedCellClipped(), "a pending focused cell inspects nothing and is not clipped");
    Require(fixture.model.cellReads == 0u, std::format("inspection reads no cell ({} reads)", fixture.model.cellReads).c_str());

    const DxUi::GridCellLayoutMetrics pendingCheckbox = fixture.grid->GetCellLayoutMetrics(host, 3u, 2u);
    const DxUi::GridCellLayoutMetrics readyCheckbox   = fixture.grid->GetCellLayoutMetrics(host, 0u, 2u);
    Require(! pendingCheckbox.hasCheckbox && readyCheckbox.hasCheckbox, "a pending cell has the metrics of an empty text cell");
    Require(fixture.model.pendingCellReads == 0u, "the layout metrics read no cell of a pending row");

    fixture.model.ResetCounts();
    const DxUi::GridVisibleWorkMetrics work = fixture.grid->GetVisibleWorkMetrics();
    Require(fixture.model.pendingCellReads == 0u,
            std::format("the work metrics read no cell of a pending row ({} reads)", fixture.model.pendingCellReads).c_str());
    Require(
        work.visibleCellDataReadCount == 3u && work.visiblePendingCellCount == (work.visibleRowCount - 1u) * 3u &&
            work.visibleCellCount == work.visibleRowCount * 3u,
        std::format("the work metrics count pending cells apart ({} read, {} pending)", work.visibleCellDataReadCount, work.visiblePendingCellCount).c_str());

    fixture.model.ResetCounts();
    const DxUi::ThemePalette& theme = host.GetTheme();
    DxUi::GridDebugRowVisualState ready, pending, failed;
    Require(fixture.grid->DebugGetRowVisualState(theme, 0u, ready) && fixture.grid->DebugGetRowVisualState(theme, 3u, pending) &&
                fixture.grid->DebugGetRowVisualState(theme, 5u, failed),
            "the row visual states resolve");
    Require(fixture.model.pendingStyleReads == 0u,
            std::format("the row visual state reads no style of a pending row ({} reads)", fixture.model.pendingStyleReads).c_str());
    Require(! ready.pending && pending.pending && ! pending.failed && failed.pending && failed.failed, "the row state reports pending and failed");
    Require(pending.placeholderOutlineArgb != 0u || pending.placeholderFillArgb != 0u, "and the placeholder's colours");
    DxUi::GridDebugCellVisualState readyCell, pendingCell;
    Require(fixture.grid->DebugGetCellVisualState(theme, 0u, 2u, readyCell) && fixture.grid->DebugGetCellVisualState(theme, 3u, 2u, pendingCell),
            "the cell visual states resolve");
    Require(fixture.model.pendingCellReads == 0u && fixture.model.pendingStyleReads == 0u, "the cell visual state reads nothing of a pending row");
    Require(readyCell.hasCheckbox && ! readyCell.pending && pendingCell.pending && ! pendingCell.hasCheckbox,
            "the cell state reports pending, with no checkbox");
}

// Step 6: a pending row's identity is synchronous, so hit testing, a Shift range, select-all and arrow-key navigation over pending
// rows behave as over ready rows. Hit testing reads no content, and neither do the paths that change the selection or the focus,
// with the accessibility snapshot they refresh (W10.3 slice 3); their outcome is that of a grid whose rows are all ready.
struct PendingPathOutcome
{
    std::optional<size_t> hit;
    std::vector<uint64_t> range;
    size_t selectAllCount                            = 0u;
    uint64_t focusedAfterDown                        = 0u;
    uint64_t focusedAfterCtrlDown                    = 0u;
    bool operator==(const PendingPathOutcome&) const = default;
};

PendingPathOutcome RunPendingPaths(bool ready, uint64_t& hitTestReads, uint64_t& pendingPathReads)
{
    PendingGridWindow fixture(100u);
    auto& host = fixture.window.Host();
    if (ready)
        fixture.model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
    fixture.grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
    fixture.Paint();
    PendingPathOutcome outcome;
    fixture.model.ResetCounts();
    outcome.hit  = fixture.grid->FindRowAtPoint(DxUi::PointDip{10.0f, 24.0f + 24.0f * 3.0f + 1.0f});
    hitTestReads = fixture.model.cellReads + fixture.model.styleReads;

    Require(fixture.grid->RequestSelectRow(1u, 0u) && fixture.grid->RequestSelectRow(5u, MK_SHIFT), "a Shift range spans the rows");
    const auto selection = fixture.grid->GetSelectionModel().GetOrderedSelection();
    outcome.range.assign(selection.begin(), selection.end());
    std::ranges::sort(outcome.range);
    Require(fixture.grid->OnSelectAll(host), "select all is handled");
    outcome.selectAllCount = fixture.grid->GetSelectionModel().GetCount();
    Require(fixture.grid->RequestSelectRow(2u, 0u) && fixture.grid->OnKeyDown(host, VK_DOWN, 0u), "Down moves");
    outcome.focusedAfterDown = fixture.grid->GetFocusedRowId().value_or(0u);
    Require(fixture.grid->OnKeyDown(host, VK_DOWN, MK_CONTROL), "Ctrl+Down moves the focus alone");
    outcome.focusedAfterCtrlDown = fixture.grid->GetFocusedRowId().value_or(0u);
    pendingPathReads             = fixture.model.pendingCellReads + fixture.model.pendingStyleReads;
    return outcome;
}

void TestGridUnchangedPathsOverPendingRows()
{
    uint64_t pendingReads            = 0u;
    uint64_t readyReads              = 0u;
    uint64_t pendingPathReads        = 0u;
    uint64_t readyPathReads          = 0u;
    const PendingPathOutcome pending = RunPendingPaths(false, pendingReads, pendingPathReads);
    const PendingPathOutcome ready   = RunPendingPaths(true, readyReads, readyPathReads);
    Require(pending.hit == std::optional<size_t>(3u), "hit testing finds a pending row");
    Require(pendingReads == 0u && readyReads == 0u, "hit testing reads no content");
    Require(pendingPathReads == 0u,
            std::format("selection, select-all and focus over pending rows read no content of them ({} reads)", pendingPathReads).c_str());
    Require(pending.range == std::vector<uint64_t>{1001u, 1002u, 1003u, 1004u, 1005u}, "a Shift range spans the pending rows");
    Require(pending.selectAllCount == 100u, "select all selects the pending rows");
    Require(pending == ready, "hit testing, ranges, select-all and arrow keys give the outcome of ready rows");
}

// --- W10.3 slice 1b: the placeholder bars pulse slowly (curve.loop, 2,000 ms; full, half, full), in 50 ms steps.

// The bar of a row's first cell as a whole capture draws it: its distance from the row's fill beside it, summed over the three
// channels. The bar is a tint of that fill, so the distance is the bar's opacity times the tint.
int PlaceholderBarContrast(PendingGridWindow& fixture, size_t row)
{
    DxUi::WindowHostBitmapCapture capture;
    Require(fixture.window.Host().DebugCaptureBitmap(capture), "the pending Grid paints");
    const std::optional<D2D1_RECT_F> cell = fixture.grid->GetVisibleCellRect(row, 0u);
    Require(cell.has_value(), "the row is in view");
    const float scale = fixture.window.Host().GetDpi() / 96.0f;
    const auto pixel  = [&](float xDip, float yDip)
    {
        const size_t x      = static_cast<size_t>(std::floor(xDip * scale));
        const size_t y      = static_cast<size_t>(std::floor(yDip * scale));
        const size_t offset = (y * capture.widthPx + x) * 4u;
        return std::array<int, 3>{capture.bgraPixels[offset + 2u], capture.bgraPixels[offset + 1u], capture.bgraPixels[offset]};
    };
    const float centreY = (cell->top + cell->bottom) * 0.5f;
    const auto bar      = pixel(cell->left + 14.0f, centreY); // inside the bar: it is at least 40 % of the 134 DIP content wide
    const auto fill     = pixel(cell->right - 5.0f, centreY); // beyond the bar (at most 85 % of the content), before the separator
    return std::abs(bar[0] - fill[0]) + std::abs(bar[1] - fill[1]) + std::abs(bar[2] - fill[2]);
}

// Point 1: the shape. The origin is the paint that shows the bars (the end of the grace); there the bar has its full colour, 1,000
// ms later half its opacity, 2,000 ms later its full colour again, with no jump at the wrap. Under reduced motion it is full at
// every instant.
void TestGridPlaceholderPulseShape()
{
    PendingGridWindow fixture(100u);
    fixture.Paint(); // the episode's grace starts at 1,000 ms
    fixture.At(1'150u);
    const int full = PlaceholderBarContrast(fixture, 0u); // the bars show: the pulse's origin
    Require(full >= 30, std::format("the bar is visible against its row ({} levels)", full).c_str());
    fixture.At(2'150u);
    const int half = PlaceholderBarContrast(fixture, 0u);
    Require(std::abs(2 * half - full) <= 6, std::format("1,000 ms after the origin the bar has half its opacity ({} against {} levels)", half, full).c_str());
    fixture.At(3'150u);
    const int again = PlaceholderBarContrast(fixture, 0u);
    Require(std::abs(again - full) <= 3, std::format("2,000 ms after the origin the bar is full again ({} against {} levels)", again, full).c_str());
    fixture.At(3'140u);
    const int beforeWrap = PlaceholderBarContrast(fixture, 0u);
    fixture.At(3'160u);
    const int afterWrap = PlaceholderBarContrast(fixture, 0u);
    Require(std::abs(beforeWrap - afterWrap) <= 3, std::format("the wrap has no jump ({} levels before it, {} after)", beforeWrap, afterWrap).c_str());
    std::cout << std::format(
        "    [W10.3 1b] bar contrast: full {}, half {}, full again {}, around the wrap {} and {}\n", full, half, again, beforeWrap, afterWrap);

    for (const DxUi::MotionMode form : {DxUi::MotionMode::Remove, DxUi::MotionMode::Reduce}) // a pulse is a loop: it rests in both
    {
        PendingGridWindow reduced(100u);
        DxUi::ThemePalette theme = reduced.window.Host().GetTheme();
        theme.reducedMotion      = true;
        theme.reducedMotionForm  = form;
        reduced.window.Host().SetTheme(theme);
        reduced.Paint();
        reduced.At(1'150u);
        const int reducedFull = PlaceholderBarContrast(reduced, 0u);
        for (const uint64_t ms : {1'650u, 2'150u, 2'650u, 3'150u})
        {
            reduced.At(ms);
            const int contrast = PlaceholderBarContrast(reduced, 0u);
            Require(contrast == reducedFull,
                    std::format("under reduced motion the bar is full at every instant ({} against {} levels at {} ms)", contrast, reducedFull, ms).c_str());
        }
    }
}

// C++ heap allocations on this thread's CRT while counted (Debug CRT only; 0 where the hook is unavailable).
thread_local uint64_t pulseAllocations  = 0u;
thread_local bool countPulseAllocations = false;
#if defined(_DEBUG)
int CountPulseAllocation(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
{
    if (countPulseAllocations && (type == _HOOK_ALLOC || type == _HOOK_REALLOC))
        ++pulseAllocations;
    return TRUE;
}
// The hook never throws (it only counts); the CRT's typedef cannot say so.
#pragma warning(push)
#pragma warning(disable : 5039)
_CRT_ALLOC_HOOK InstallPulseAllocationHook(_CRT_ALLOC_HOOK hook) noexcept
{
    return _CrtSetAllocHook(hook);
}
#pragma warning(pop)
#endif

// The Grid's deadline in the host's frame schedule: its due time, or none when the schedule waits for nothing.
std::optional<uint64_t> ScheduledDeadline(DxUi::WindowHost& host)
{
    const auto wake = host.DebugGetFrameScheduleWakeForTest();
    Require(wake.kind != 1u, "the schedule never asks for every frame for a resting pending Grid");
    return wake.kind == 2u ? std::optional<uint64_t>(wake.dueTickMs) : std::nullopt;
}

// A fixture shown past its grace: the bars show at 1,150 ms, the pulse's origin.
void ShowPlaceholders(PendingGridWindow& fixture)
{
    fixture.Paint();
    fixture.At(1'150u);
    static_cast<void>(fixture.window.Host().DebugAnimationTickForTest(1'150u));
    fixture.Paint();
}

// Point 2: steps, not frames. Over 2,000 ms of driven clock a Grid resting on placeholders asks 40 deadlines, one every 50 ms
// from the origin (the 40th at the end of the period: the step at the origin itself is the paint that showed the bars), each a
// RequestAt that the schedule serves; none under reduced motion, none with no pulsing bar in view (failed rows alone, or ready
// rows), none hidden or out of its host, none once every row has arrived, and during the grace none but the grace's own tick. A
// step allocates nothing, sends no row request, moves no episode and republishes nothing for UI Automation.
void TestGridPlaceholderPulseAsksForStepsNotFrames()
{
    PendingGridWindow fixture(100u);
    auto& host = fixture.window.Host();
    fixture.Paint();
    Require(ScheduledDeadline(host) == std::optional<uint64_t>(1'150u), "during the grace the Grid asks the grace's own tick alone");
    ShowPlaceholders(fixture);
    const size_t requestsBefore = fixture.model.requests.size();
    size_t steps                = 0u;
    uint64_t allocations        = 0u;
    {
        const DxUi::Detail::WorkCounterScope work;
        for (;;)
        {
            const std::optional<uint64_t> due = ScheduledDeadline(host);
            Require(due.has_value(), std::format("the resting Grid asks its next pulse step (after {} steps)", steps).c_str());
            if (*due > 1'150u + 2'000u)
                break;
            Require(*due == 1'150u + 50u * (steps + 1u), std::format("step {} is due 50 ms after the last ({} ms)", steps + 1u, *due).c_str());
            fixture.At(*due);
            const uint64_t invalidations = host.DebugGetInvalidateCount();
#if defined(_DEBUG)
            const _CRT_ALLOC_HOOK previous = InstallPulseAllocationHook(&CountPulseAllocation);
            pulseAllocations               = 0u;
            countPulseAllocations          = true;
#endif
            static_cast<void>(host.DebugAnimationTickForTest(*due));
#if defined(_DEBUG)
            countPulseAllocations = false;
            static_cast<void>(InstallPulseAllocationHook(previous));
            allocations += pulseAllocations;
#endif
            Require(host.DebugGetInvalidateCount() > invalidations, std::format("step {} repaints the bars", steps + 1u).c_str());
            fixture.Paint();
            ++steps;
        }
        const auto delta = work.Delta();
        Require(steps == 40u, std::format("2,000 ms of pulse are 40 steps ({})", steps).c_str());
        Require(delta.lists.gridRowRequests == 0u && fixture.model.requests.size() == requestsBefore, "a pulse step sends no row request");
        Require(delta.accessibility.undeclaredInvalidations == 0u && delta.accessibility.recordsMarked == 0u,
                std::format("a pulse step republishes nothing for UI Automation ({} undeclared, {} marked)",
                            delta.accessibility.undeclaredInvalidations,
                            delta.accessibility.recordsMarked)
                    .c_str());
        std::cout << std::format("    [W10.3 1b] {} steps in 2,000 ms: {} ticks, {} invalidations, {} allocations in the ticks\n",
                                 steps,
                                 delta.frame.tickCalls,
                                 delta.frame.invalidations,
                                 allocations);
    }
    Require(allocations == 0u, std::format("a pulse step allocates nothing ({} allocations)", allocations).c_str());

    // Every row arrives: nothing more is asked.
    fixture.model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(0u, 100u, fixture.grid->GetRowRequestGeneration()), "the arrival is accepted");
    fixture.Paint();
    if (const std::optional<uint64_t> due = ScheduledDeadline(host))
    {
        fixture.At(*due);
        static_cast<void>(host.DebugAnimationTickForTest(*due));
        fixture.Paint();
    }
    Require(! ScheduledDeadline(host).has_value(), "once every row has arrived the Grid asks nothing");

    // Reduced motion: no step.
    PendingGridWindow reduced(100u);
    DxUi::ThemePalette theme = reduced.window.Host().GetTheme();
    theme.reducedMotion      = true;
    reduced.window.Host().SetTheme(theme);
    ShowPlaceholders(reduced);
    Require(! ScheduledDeadline(reduced.window.Host()).has_value(), "under reduced motion the bars ask for no step");

    // Failed rows alone in view: their bars do not pulse, so nothing is asked.
    PendingGridWindow failed(100u);
    failed.model.SetState(0u, 100u, DxUi::ModelRowState::Failed);
    ShowPlaceholders(failed);
    Require(! ScheduledDeadline(failed.window.Host()).has_value(), "failed rows' bars ask for no step");

    // Pending rows out of view: the ready rows in view ask nothing.
    PendingGridWindow scrolled(100u);
    ShowPlaceholders(scrolled);
    scrolled.model.SetState(0u, 20u, DxUi::ModelRowState::Ready);
    Require(scrolled.grid->NotifyRowStatesChanged(0u, 20u, scrolled.grid->GetRowRequestGeneration()), "the arrival is accepted");
    scrolled.Paint();
    if (const std::optional<uint64_t> due = ScheduledDeadline(scrolled.window.Host()))
    {
        scrolled.At(*due);
        static_cast<void>(scrolled.window.Host().DebugAnimationTickForTest(*due));
        scrolled.Paint();
    }
    Require(! ScheduledDeadline(scrolled.window.Host()).has_value(), "with no placeholder row in view the Grid asks nothing");

    // Hidden, then out of its host: a step that comes due repaints nothing and asks no next one.
    PendingGridWindow hidden(100u);
    auto& hiddenHost = hidden.window.Host();
    ShowPlaceholders(hidden);
    Require(ScheduledDeadline(hiddenHost).has_value(), "the shown Grid pulses");
    hidden.grid->SetVisible(false);
    for (int round = 0; round < 3; ++round)
    {
        const std::optional<uint64_t> due = ScheduledDeadline(hiddenHost);
        if (! due)
            break;
        hidden.At(*due);
        const uint64_t invalidations = hiddenHost.DebugGetInvalidateCount();
        static_cast<void>(hiddenHost.DebugAnimationTickForTest(*due));
        Require(hiddenHost.DebugGetInvalidateCount() == invalidations, "a step due while the Grid is hidden repaints nothing");
        hidden.Paint();
    }
    Require(! ScheduledDeadline(hiddenHost).has_value(), "the hidden Grid asks for no step");

    PendingGridWindow taken(100u);
    auto& takenHost = taken.window.Host();
    ShowPlaceholders(taken);
    Require(ScheduledDeadline(takenHost).has_value(), "the shown Grid pulses");
    std::unique_ptr<DxUi::Control> removed = taken.panel->TakeChild(0u);
    Require(removed.get() == taken.grid, "the Grid is taken out of its host");
    for (int round = 0; round < 3; ++round)
    {
        const std::optional<uint64_t> due = ScheduledDeadline(takenHost);
        if (! due)
            break;
        taken.At(*due);
        static_cast<void>(takenHost.DebugAnimationTickForTest(*due));
        taken.Paint();
    }
    Require(! ScheduledDeadline(takenHost).has_value(), "out of its host the Grid asks for no step");
}

// Point 3: only the bars' rows. Native region frames at 96 DPI, rows 1 and 4 ready among pending rows and row 6 failed: a pulse
// step invalidates the pending rows' rectangles alone; its frame paints no cell of a ready row, reads no cell and no row style of
// the model, presents within those rectangles, and leaves the window as a whole paint of the same state draws it.
void TestGridPlaceholderPulseRepaintsOnlyTheBarsRows()
{
    const bool ran = RegionFrameProbe::RunOnProbeThread([]
    {
        PendingRowsGridModel model(200u);
        model.SetState(1u, 1u, DxUi::ModelRowState::Ready);
        model.SetState(4u, 1u, DxUi::ModelRowState::Ready);
        model.SetState(6u, 1u, DxUi::ModelRowState::Failed);
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness; // the presented-image capture reads an unscaled window
        Require(awareness.Applied(), "the pulse window is per-monitor DPI aware");
        AttachedHostWindow window;
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 200.0f));
        grid->SetRowHeightDip(24.0f);
        grid->SetHeaderHeightDip(24.0f);
        grid->SetModel(&model);
        window.Host().SetRoot(std::move(root));
        window.Host().DebugSetAnimationClockOwnsWakesForTest(true);
        window.Host().DebugSetAnimationClockForTest(10'000u);
        const auto restoreClock = wil::scope_exit([&]
        {
            window.Host().DebugSetAnimationClockForTest(std::nullopt);
            window.Host().DebugSetAnimationClockOwnsWakesForTest(false);
        });
        RegionFrameProbe::PlaceAt96Dpi(window, SIZE{320, 220});
        for (const uint64_t nowMs : {10'000u, 10'200u})
        {
            window.Host().DebugSetAnimationClockForTest(nowMs);
            for (int round = 0; round < 16; ++round)
            {
                const DxUi::Detail::WorkCounterScope settle;
                static_cast<void>(window.Host().DebugAnimationTickForTest(nowMs));
                RegionFrameProbe::PumpFrames(window);
                if (settle.Delta().frame.presents == 0u)
                    break;
            }
        }
        const std::vector<D2D1_RECT_F> rects(grid->DebugGetPlaceholderRowRects().begin(), grid->DebugGetPlaceholderRowRects().end());
        Require(! rects.empty(), "past the grace, the pending rows show their placeholders");
        uint64_t rectPixels = 0u;
        for (const D2D1_RECT_F& rect : rects)
        {
            Require(! grid->GetVisibleCellRect(1u, 0u) || rect.top != grid->GetVisibleCellRect(1u, 0u)->top, "a ready row is no bar row");
            Require(! grid->GetVisibleCellRect(6u, 0u) || rect.top != grid->GetVisibleCellRect(6u, 0u)->top, "a failed row's bars do not pulse");
            rectPixels +=
                static_cast<uint64_t>(std::ceil(rect.right) - std::floor(rect.left)) * static_cast<uint64_t>(std::ceil(rect.bottom) - std::floor(rect.top));
        }
        // The frame verifier's whole reference paint of each region frame reads every ready row in view: it is off for the counted
        // frames (the presented image is compared with a whole draw below instead).
        const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
        DxUi::Detail::SetPaintRegionVerificationForTest(false);
        const auto restoreVerification = wil::scope_exit([verifying] { DxUi::Detail::SetPaintRegionVerificationForTest(verifying); });
        for (int step = 0; step < 3; ++step)
        {
            const auto wake = window.Host().DebugGetFrameScheduleWakeForTest();
            Require(wake.kind == 2u, "the resting Grid asks its next pulse step");
            window.Host().DebugSetAnimationClockForTest(wake.dueTickMs);
            model.ResetCounts();
            const DxUi::Detail::WorkCounterScope work;
            static_cast<void>(window.Host().DebugAnimationTickForTest(wake.dueTickMs));
            RegionFrameProbe::PumpFrames(window);
            const auto delta = work.Delta();
            std::cout << std::format("    [W10.3 1b] pulse step at {} ms: {} present(s), {} partial, {} pixels ({} in the bar rows), {} bars\n",
                                     wake.dueTickMs,
                                     delta.frame.presents,
                                     delta.frame.presentsPartial,
                                     delta.frame.presentPixels,
                                     rectPixels,
                                     delta.lists.gridPlaceholderCells);
            Require(delta.frame.presentsPartial >= 1u && delta.frame.presentPixels > 0u && delta.frame.presentPixels <= rectPixels,
                    std::format("the step presents within the bar rows ({} pixels, {} in the rows)", delta.frame.presentPixels, rectPixels).c_str());
            Require(delta.lists.gridPlaceholderCells > 0u, "the step draws the bars");
            std::string readRows;
            for (const size_t row : model.rowsRead)
                readRows += std::format(" {}", row);
            Require(model.cellReads == 0u && model.styleReads == 0u && model.runCalls <= rects.size(),
                    std::format("the step reads no cell and no row style ({} cells, {} styles; rows read:{}; {} dirty rectangles presented)",
                                model.cellReads,
                                model.styleReads,
                                readRows,
                                delta.frame.presentDirtyRects)
                        .c_str());
            Require(delta.text.gridCellGlyphRunDraws == 0u && delta.text.gridCellLayoutDraws == 0u, "the step paints no cell of a ready row");
            const std::string mismatch = RegionFrameProbe::PresentedAgainstWholeDraw(window, false);
            Require(mismatch.empty(), std::format("painted incrementally, the step's frame equals a whole paint: {}", mismatch).c_str());
        }
    });
    if (! ran)
        std::cout << "    [W10.3 1b] no interactive window station: the pulse's region frames were not run\n";
}

// Point 4: in phase. Rows that arrive mid-pulse draw their content at once and the bars that remain continue without a jump; a
// row that becomes pending later joins at the Grid's phase; a failed row's bar does not change.
void TestGridPlaceholderPulseStaysInPhase()
{
    PendingGridWindow fixture(100u);
    fixture.model.SetState(4u, 1u, DxUi::ModelRowState::Failed);
    ShowPlaceholders(fixture); // the origin: 1,150 ms
    const int full       = PlaceholderBarContrast(fixture, 2u);
    const int failedFull = PlaceholderBarContrast(fixture, 4u);
    fixture.At(1'650u); // a quarter period: three quarters of the opacity
    const int before = PlaceholderBarContrast(fixture, 2u);
    Require(std::abs(4 * before - 3 * full) <= 12,
            std::format("a quarter period in, the bar has three quarters of its opacity ({} of {} levels)", before, full).c_str());

    fixture.model.SetState(0u, 2u, DxUi::ModelRowState::Ready);
    Require(fixture.grid->NotifyRowStatesChanged(0u, 2u, fixture.grid->GetRowRequestGeneration()), "the arrival is accepted");
    fixture.model.ResetCounts();
    const int after = PlaceholderBarContrast(fixture, 2u);
    Require(fixture.model.rowsRead.contains(0u) && fixture.model.rowsRead.contains(1u), "rows that arrive mid-pulse draw their content at once");
    Require(after == before, std::format("the bars that remain continue without a jump ({} against {} levels)", after, before).c_str());

    fixture.At(2'150u); // half the period: half the opacity
    fixture.model.SetState(0u, 1u, DxUi::ModelRowState::Pending);
    Require(fixture.grid->NotifyRowStatesChanged(0u, 1u, fixture.grid->GetRowRequestGeneration()), "the change is accepted");
    const int joined = PlaceholderBarContrast(fixture, 0u);
    const int shared = PlaceholderBarContrast(fixture, 2u);
    Require(joined == shared && std::abs(2 * shared - full) <= 6,
            std::format("a row that becomes pending later joins at the Grid's phase ({} and {} levels, full {})", joined, shared, full).c_str());
    const int failedLater = PlaceholderBarContrast(fixture, 4u);
    Require(failedLater == failedFull, std::format("a failed row's bar does not change ({} against {} levels)", failedLater, failedFull).c_str());
    std::cout << std::format("    [W10.3 1b] in phase: full {}, quarter {}, after the arrival {}, half {} and {}, failed {} then {}\n",
                             full,
                             before,
                             after,
                             joined,
                             shared,
                             failedFull,
                             failedLater);
}

// Hazard: a window that is not seen. The native window is hidden, then minimized without activation, while a pulse step is due:
// what the schedule does with the step is printed (the host is not changed by this slice).
void TestGridPlaceholderPulseInAnUnseenWindow()
{
    for (const int how : {SW_HIDE, SW_SHOWMINNOACTIVE})
    {
        PendingGridWindow fixture(100u);
        auto& host = fixture.window.Host();
        ShowPlaceholders(fixture);
        const std::optional<uint64_t> due = ScheduledDeadline(host);
        Require(due.has_value(), "the shown Grid pulses");
        ShowWindow(fixture.window.Hwnd(), how);
        fixture.At(*due);
        const DxUi::Detail::WorkCounterScope work;
        const uint64_t invalidations       = host.DebugGetInvalidateCount();
        const bool waiting                 = host.DebugAnimationTickForTest(*due);
        const auto unseen                  = work.Delta().frame;
        const std::optional<uint64_t> next = ScheduledDeadline(host);
        std::cout << std::format("    [W10.3 1b] {} window, step due at {} ms: {} Grid tick(s), {} held while hidden, {} invalidation(s), "
                                 "schedule waiting {}, next deadline {}\n",
                                 how == SW_HIDE ? "hidden" : "minimized",
                                 *due,
                                 unseen.tickCalls,
                                 unseen.tickHeldWhileHidden,
                                 host.DebugGetInvalidateCount() - invalidations,
                                 waiting,
                                 next ? std::to_string(*next) : std::string("none"));
        ShowWindow(fixture.window.Hwnd(), SW_SHOWNOACTIVATE);
        const DxUi::Detail::WorkCounterScope shown;
        static_cast<void>(host.DebugAnimationTickForTest(*due));
        fixture.Paint();
        const std::optional<uint64_t> after = ScheduledDeadline(host);
        std::cout << std::format("    [W10.3 1b] shown again: {} Grid tick(s), next deadline {}\n",
                                 shown.Delta().frame.tickCalls,
                                 after ? std::to_string(*after) : std::string("none"));
    }
}

// Point 5: what the pulse costs, measured on request only (DXUI_W103_PULSE_MEASUREMENTS=1; nothing is asserted about the numbers).
// A Grid of 30 visible rows by 6 columns in a 1,200 by 800 DIP window, light theme, at 96 and 144 DPI, on WARP and on the default
// adapter: for 200 pulse steps the time on the UI thread of the tick plus the frame it causes (median, 95th percentile, maximum),
// the pixels presented per step, and the same for 200 whole repaints; with all 30 rows pending, then 3. The lines go to standard
// error and to the file DXUI_W103_PULSE_LOG names (.build/w10-3-slice1b/pulse-cost.log under the current directory by default).
void TestGridPlaceholderPulseCostIsMeasured()
{
    std::array<wchar_t, 8> measure{};
    if (GetEnvironmentVariableW(L"DXUI_W103_PULSE_MEASUREMENTS", measure.data(), static_cast<DWORD>(measure.size())) == 0u || measure[0] != L'1')
    {
        std::cout << "    [EVIDENCE ONLY] W10.3 pulse costs not measured: set DXUI_W103_PULSE_MEASUREMENTS=1 to measure\n";
        return;
    }
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the pulse measurement presents to a window");
        return;
    }
    std::array<wchar_t, MAX_PATH> logPath{};
    const DWORD logLength = GetEnvironmentVariableW(L"DXUI_W103_PULSE_LOG", logPath.data(), static_cast<DWORD>(logPath.size()));
    std::ofstream log(logLength != 0u && logLength < logPath.size() ? std::wstring(logPath.data()) : std::wstring(L".build\\w10-3-slice1b\\pulse-cost.log"),
                      std::ios::app);
    const auto emit = [&](const std::string& line)
    {
        std::cerr << line << '\n';
        if (log)
            log << line << '\n' << std::flush;
    };
    std::string adapterName = "unknown";
    {
        wil::com_ptr<IDXGIFactory1> factory;
        wil::com_ptr<IDXGIAdapter1> adapter;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) && SUCCEEDED(factory->EnumAdapters1(0u, adapter.put())) &&
            SUCCEEDED(adapter->GetDesc1(&desc)))
        {
            adapterName.clear();
            for (const wchar_t c : std::wstring_view(desc.Description))
                adapterName += c < 128 ? static_cast<char>(c) : '?';
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u)
                adapterName += " (software)";
        }
    }
#if defined(_DEBUG)
    const char* const build = "Debug";
#else
    const char* const build = "Release";
#endif
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const auto microseconds = [&](const LARGE_INTEGER& from, const LARGE_INTEGER& to)
    { return static_cast<double>(to.QuadPart - from.QuadPart) * 1'000'000.0 / static_cast<double>(frequency.QuadPart); };
    const auto summary = [](std::vector<double> samples)
    {
        std::sort(samples.begin(), samples.end());
        const size_t p95 = (samples.size() * 95u + 99u) / 100u - 1u;
        return std::format("median {:.1f} us, p95 {:.1f} us, max {:.1f} us", samples[samples.size() / 2u], samples[p95], samples.back());
    };
    constexpr size_t kSteps = 200u;
    for (const bool warp : {true, false})
        for (const UINT dpi : {96u, 144u})
            for (const size_t pendingRows : {size_t{30u}, size_t{3u}})
            {
                const bool ran = RegionFrameProbe::RunOnProbeThread([&]
                {
                    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
                    Require(awareness.Applied(), "the measurement window is per-monitor DPI aware");
                    const float scale = static_cast<float>(dpi) / 96.0f;
                    PendingRowsGridModel model(100u);
                    model.columnCount    = 6u;
                    model.columnWidthDip = 190.0f;
                    if (pendingRows != 30u)
                    {
                        model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
                        for (const size_t row : {size_t{5u}, size_t{15u}, size_t{25u}})
                            model.SetState(row, 1u, DxUi::ModelRowState::Pending);
                    }
                    AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, warp);
                    auto& host = window.Host();
                    auto root  = std::make_unique<DxUi::Panel>();
                    auto* grid = root->AddChild<DxUi::Grid>();
                    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 1200.0f, 24.0f + 30.0f * 25.0f)); // 30 rows in view
                    grid->SetRowHeightDip(25.0f);
                    grid->SetHeaderHeightDip(24.0f);
                    grid->SetModel(&model);
                    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
                    theme.reducedMotion      = false;
                    host.SetTheme(theme);
                    host.SetRoot(std::move(root));
                    host.DebugSetAnimationClockOwnsWakesForTest(true);
                    host.DebugSetAnimationClockForTest(10'000u);
                    const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
                    DxUi::Detail::SetPaintRegionVerificationForTest(false);
                    const auto restore = wil::scope_exit([&]
                    {
                        DxUi::Detail::SetPaintRegionVerificationForTest(verifying);
                        host.DebugSetAnimationClockForTest(std::nullopt);
                        host.DebugSetAnimationClockOwnsWakesForTest(false);
                    });
                    const SIZE clientPx{static_cast<LONG>(std::lround(1200.0f * scale)), static_cast<LONG>(std::lround(800.0f * scale))};
                    window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx),
                            "the measurement window shows off-screen without activation");
                    RECT outer{};
                    GetWindowRect(window.Hwnd(), &outer);
                    bool handled = false;
                    static_cast<void>(host.HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&outer), handled));
                    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the measurement window keeps its size");
                    Require(host.GetDpi() == static_cast<float>(dpi), "the measurement window paints at its DPI");
                    for (const uint64_t nowMs : {10'000u, 10'200u})
                    {
                        host.DebugSetAnimationClockForTest(nowMs);
                        for (int round = 0; round < 16; ++round)
                        {
                            const DxUi::Detail::WorkCounterScope settle;
                            static_cast<void>(host.DebugAnimationTickForTest(nowMs));
                            RegionFrameProbe::PumpFrames(window);
                            if (settle.Delta().frame.presents == 0u)
                                break;
                        }
                    }
                    const size_t barRows = grid->DebugGetPlaceholderRowRects().size();
                    std::vector<double> steps, wholes;
                    uint64_t stepPixels = 0u, wholePixels = 0u, stepPresents = 0u, wholePresents = 0u;
                    FILETIME created{}, exited{}, kernelBefore{}, userBefore{}, kernelAfter{}, userAfter{};
                    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernelBefore, &userBefore);
                    for (size_t step = 0u; step < kSteps; ++step)
                    {
                        const auto wake = host.DebugGetFrameScheduleWakeForTest();
                        Require(wake.kind == 2u, "the resting Grid asks its next pulse step");
                        host.DebugSetAnimationClockForTest(wake.dueTickMs);
                        Require(AwaitFrameCreditForTest(host), "a credit for the step's frame");
                        const DxUi::Detail::WorkCounterScope work;
                        LARGE_INTEGER start{}, end{};
                        QueryPerformanceCounter(&start);
                        static_cast<void>(host.DebugAnimationTickForTest(wake.dueTickMs));
                        static_cast<void>(UpdateWindow(window.Hwnd()));
                        QueryPerformanceCounter(&end);
                        steps.push_back(microseconds(start, end));
                        RegionFrameProbe::PumpFrames(window);
                        stepPixels += work.Delta().frame.presentPixels;
                        stepPresents += work.Delta().frame.presents;
                    }
                    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernelAfter, &userAfter);
                    const auto ticks = [](const FILETIME& time) { return (static_cast<uint64_t>(time.dwHighDateTime) << 32u) | time.dwLowDateTime; };
                    const double stepThreadCpuUs = static_cast<double>((ticks(kernelAfter) - ticks(kernelBefore)) + (ticks(userAfter) - ticks(userBefore))) /
                                                   10.0 / static_cast<double>(kSteps);
                    for (size_t sample = 0u; sample < kSteps; ++sample)
                    {
                        Require(AwaitFrameCreditForTest(host), "a credit for the whole frame");
                        const DxUi::Detail::WorkCounterScope work;
                        LARGE_INTEGER start{}, end{};
                        QueryPerformanceCounter(&start);
                        static_cast<void>(InvalidateRect(window.Hwnd(), nullptr, FALSE));
                        static_cast<void>(UpdateWindow(window.Hwnd()));
                        QueryPerformanceCounter(&end);
                        wholes.push_back(microseconds(start, end));
                        RegionFrameProbe::PumpFrames(window);
                        wholePixels += work.Delta().frame.presentPixels;
                        wholePresents += work.Delta().frame.presents;
                    }
                    emit(std::format("[W10.3 1b pulse cost] {} build, {} ({}), {} DPI, {} pending rows in view ({} bar rows kept), {}x{} px: pulse step "
                                     "(tick + its frame) {}; {} pixels per step ({} presents); UI thread CPU {:.1f} us per step | whole repaint {}; {} "
                                     "pixels per repaint ({} presents)",
                                     build,
                                     warp ? "WARP" : "default adapter",
                                     warp ? "forced" : adapterName,
                                     dpi,
                                     pendingRows,
                                     barRows,
                                     clientPx.cx,
                                     clientPx.cy,
                                     summary(steps),
                                     stepPixels / kSteps,
                                     stepPresents,
                                     stepThreadCpuUs,
                                     summary(wholes),
                                     wholePixels / kSteps,
                                     wholePresents));
                });
                if (! ran)
                    emit("[W10.3 1b pulse cost] no interactive window station: not measured");
            }
}

// --- W10.3: a failed row draws its failed-state text (decided by the developer on 18 December 2026, "Yes, show the text").

namespace
{
// The ink of a capture inside a rectangle (DIPs): the pixels farther from `fill` than half of `ink`'s distance from it, summed
// over the three channels, with their bounds in pixels; and the pixel farthest from the fill, the one a glyph's stem covers
// whole.
struct FailedTextInk
{
    size_t count  = 0u;
    LONG leftPx   = LONG_MAX;
    LONG rightPx  = -1;
    LONG topPx    = LONG_MAX;
    LONG bottomPx = -1;
    int farthest  = 0;
    std::array<int, 3> farthestColour{};
    std::vector<std::pair<LONG, LONG>> pixels; // relative to the rectangle's top-left pixel
};

[[nodiscard]] std::array<int, 3> CapturePixel(const DxUi::WindowHostBitmapCapture& image, LONG x, LONG y)
{
    const size_t offset = (static_cast<size_t>(y) * image.widthPx + static_cast<size_t>(x)) * 4u;
    return {image.bgraPixels[offset + 2u], image.bgraPixels[offset + 1u], image.bgraPixels[offset]};
}

[[nodiscard]] int ColourDistance(const std::array<int, 3>& a, const std::array<int, 3>& b) noexcept
{
    return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
}

[[nodiscard]] std::array<int, 3> ColourBytes(const D2D1_COLOR_F& colour) noexcept
{
    const auto byte = [](float value) noexcept { return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
    return {byte(colour.r), byte(colour.g), byte(colour.b)};
}

[[nodiscard]] FailedTextInk ScanFailedTextInk(const DxUi::WindowHostBitmapCapture& image,
                                              const D2D1_RECT_F& rectDip,
                                              float scale,
                                              const std::array<int, 3>& fill,
                                              const std::array<int, 3>& ink,
                                              const std::vector<float>& skipXDip = {})
{
    FailedTextInk found;
    const int threshold = (std::max)(24, ColourDistance(fill, ink) / 2);
    const LONG left     = (std::max)(0L, static_cast<LONG>(std::floor(rectDip.left * scale)));
    const LONG top      = (std::max)(0L, static_cast<LONG>(std::floor(rectDip.top * scale)));
    const LONG right    = (std::min)(static_cast<LONG>(image.widthPx), static_cast<LONG>(std::ceil(rectDip.right * scale)));
    const LONG bottom   = (std::min)(static_cast<LONG>(image.heightPx), static_cast<LONG>(std::ceil(rectDip.bottom * scale)));
    for (LONG y = top; y < bottom; ++y)
        for (LONG x = left; x < right; ++x)
        {
            if (std::ranges::any_of(skipXDip, [&](float skip) { return std::abs(static_cast<float>(x) + 0.5f - skip * scale) <= 1.5f * scale + 0.5f; }))
                continue;
            const auto colour  = CapturePixel(image, x, y);
            const int distance = ColourDistance(colour, fill);
            if (distance > found.farthest)
            {
                found.farthest       = distance;
                found.farthestColour = colour;
            }
            if (distance < threshold)
                continue;
            ++found.count;
            found.leftPx   = (std::min)(found.leftPx, x);
            found.rightPx  = (std::max)(found.rightPx, x);
            found.topPx    = (std::min)(found.topPx, y);
            found.bottomPx = (std::max)(found.bottomPx, y);
            found.pixels.emplace_back(x - left, y - top);
        }
    return found;
}

enum class FailedTextLook : uint8_t
{
    Light,
    Dark,
    HighContrast,
};

// The light and dark default palettes, and a high-contrast palette as the system gives one (Aquatic's colours).
[[nodiscard]] DxUi::ThemePalette FailedTextTheme(FailedTextLook look)
{
    if (look != FailedTextLook::HighContrast)
        return DxUi::MakeDefaultThemePalette(look == FailedTextLook::Dark);
    DxUi::ThemeColors colors{.sizeBytes = sizeof(DxUi::ThemeColors)};
    colors.backgroundArgb          = 0xFF202020u;
    colors.textArgb                = 0xFFFFFFFFu;
    colors.selectionBackgroundArgb = 0xFF8EE3F0u;
    colors.selectionTextArgb       = 0xFF263B50u;
    colors.accentArgb              = 0xFF0078D4u;
    colors.darkMode                = TRUE;
    colors.darkBase                = TRUE;
    colors.highContrast            = TRUE;
    return DxUi::MakeThemePalette(colors);
}

[[nodiscard]] const char* FailedTextLookName(FailedTextLook look) noexcept
{
    return look == FailedTextLook::Light ? "light" : look == FailedTextLook::Dark ? "dark" : "high contrast";
}

// The text colour the Grid's failed row `row` must draw, from the resolved colours of the row (its fill over the Grid's surface).
[[nodiscard]] D2D1_COLOR_F ExpectedGridFailedTextColour(const DxUi::Grid& grid, const DxUi::ThemePalette& theme, size_t row, D2D1_COLOR_F* painted = nullptr)
{
    DxUi::GridDebugRowVisualState state{};
    Require(grid.DebugGetRowVisualState(theme, row, state), "the row's visual state is read");
    Require(state.failed, "the row is failed");
    const D2D1_COLOR_F fill = DxUi::CompositeOverBackground(DxUi::ColorFromArgb(state.fillArgb), DxUi::ResolveGridSurfaceVisualStyle(theme).fill);
    if (painted)
        *painted = fill;
    return DxUi::ResolveFailedRowTextColor(theme, fill, DxUi::ColorFromArgb(state.textArgb), state.selected);
}

// The model's rows for the pixel test: 0 pending, 1 failed, 2 failed and selected, 3 ready, 4 failed and hovered, 5 ready.
void SetFailedTextRows(PendingRowsGridModel& model)
{
    model.SetState(0u, 40u, DxUi::ModelRowState::Ready);
    model.SetState(0u, 1u, DxUi::ModelRowState::Pending);
    model.SetState(1u, 2u, DxUi::ModelRowState::Failed);
    model.SetState(4u, 1u, DxUi::ModelRowState::Failed);
}
} // namespace

// Pixels, in the light, dark and high-contrast themes at 96 and 144 DPI, and right to left: a failed row holds its failed text
// ("Unavailable") from the leading edge of its columns' extent, in the colour of ResolveFailedRowTextColor, from the first paint
// (no grace), and no column separator crosses it; a pending row within its grace holds no ink; a custom text is the one drawn,
// in the row's own font (the same glyphs as a ready cell's text); a text too long ends inside the body.
void TestGridFailedRowDrawsItsText()
{
    struct Case
    {
        FailedTextLook look = FailedTextLook::Light;
        UINT dpi            = 96u;
        bool rtl            = false;
    };
    const std::array cases{Case{FailedTextLook::Light, 96u, false},
                           Case{FailedTextLook::Dark, 96u, false},
                           Case{FailedTextLook::HighContrast, 96u, false},
                           Case{FailedTextLook::Light, 144u, false},
                           Case{FailedTextLook::Dark, 144u, false},
                           Case{FailedTextLook::HighContrast, 144u, false},
                           Case{FailedTextLook::Light, 96u, true}};
    const bool ran = RegionFrameProbe::RunOnProbeThread([&]
    {
        for (const Case& test : cases)
        {
            const std::string name = std::format("{} {}{}", FailedTextLookName(test.look), test.dpi, test.rtl ? " right to left" : "");
            const float scale      = static_cast<float>(test.dpi) / 96.0f;
            PendingRowsGridModel model(40u);
            SetFailedTextRows(model);
            AttachedHostWindow window;
            auto root  = std::make_unique<DxUi::Panel>();
            auto* grid = root->AddChild<DxUi::Grid>();
            grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 380.0f, 170.0f));
            grid->SetRowHeightDip(24.0f);
            grid->SetHeaderHeightDip(24.0f);
            if (test.rtl)
                grid->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
            grid->SetModel(&model);
            DxUi::ThemePalette theme = FailedTextTheme(test.look);
            theme.reducedMotion      = true; // hover and selection land at once
            window.Host().SetTheme(theme);
            window.Host().SetRoot(std::move(root));
            window.Host().DebugSetAnimationClockForTest(5'000u);
            const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
            const SIZE clientPx{static_cast<LONG>(std::lround(400.0f * scale)), static_cast<LONG>(std::lround(190.0f * scale))};
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the failed-row window shows off-screen without activation");
            RECT outer{};
            GetWindowRect(window.Hwnd(), &outer);
            bool handled = false;
            static_cast<void>(
                window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(test.dpi, test.dpi), reinterpret_cast<LPARAM>(&outer), handled));
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the failed-row window keeps its size");
            Require(window.Host().GetDpi() == static_cast<float>(test.dpi), std::format("{}: the window paints at its DPI", name).c_str());
            const uint64_t selectedRow = 1002u;
            grid->SetSelectedRowIds(std::span<const uint64_t>(&selectedRow, 1u));
            const std::optional<D2D1_RECT_F> hoverCell = grid->GetVisibleCellRect(4u, 0u);
            Require(hoverCell.has_value(), "row 4 is in view");
            static_cast<void>(grid->OnMouseMove(window.Host(), D2D1::Point2F(hoverCell->left + 4.0f, (hoverCell->top + hoverCell->bottom) * 0.5f), 0u));

            // The first paint: the pending row is in its grace; the failed rows draw their text at once.
            DxUi::WindowHostBitmapCapture first;
            Require(window.Host().DebugCaptureBitmap(first), "the first frame paints");

            const auto rowBox = [&](size_t row)
            {
                float left = (std::numeric_limits<float>::max)(), right = std::numeric_limits<float>::lowest();
                std::optional<D2D1_RECT_F> cell;
                for (size_t column = 0u; column < 3u; ++column)
                {
                    cell = grid->GetVisibleCellRect(row, column);
                    Require(cell.has_value(), "the cell is in view");
                    left  = (std::min)(left, cell->left);
                    right = (std::max)(right, cell->right);
                }
                return D2D1::RectF(left + 8.0f, cell->top + 3.0f, right - 8.0f, cell->bottom - 3.0f);
            };
            const auto columnEdges = [&](size_t row)
            {
                std::vector<float> edges;
                for (size_t column = 0u; column < 3u; ++column)
                {
                    const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, column);
                    edges.push_back(cell->left);
                    edges.push_back(cell->right);
                }
                return edges;
            };
            // The row's fill: a point of the row above any glyph, at the trailing end of its box.
            const auto rowFill = [&](const DxUi::WindowHostBitmapCapture& image, size_t row)
            {
                const D2D1_RECT_F box = rowBox(row);
                const float x         = test.rtl ? box.left + 2.0f : box.right - 2.0f;
                return CapturePixel(image, static_cast<LONG>(std::floor(x * scale)), static_cast<LONG>(std::floor((box.top + 1.0f) * scale)));
            };
            const float tolerance = 1.5f / scale + 0.5f;
            for (const size_t row : {size_t{1u}, size_t{2u}, size_t{4u}})
            {
                const std::string where     = std::format("{}: failed row {}", name, row);
                const D2D1_RECT_F box       = rowBox(row);
                const D2D1_COLOR_F expected = ExpectedGridFailedTextColour(*grid, theme, row);
                const auto fill             = rowFill(first, row);
                const FailedTextInk ink =
                    ScanFailedTextInk(first, D2D1::RectF(box.left - 4.0f, box.top, box.right + 4.0f, box.bottom), scale, fill, ColourBytes(expected));
                Require(ink.count >= 20u, std::format("{} holds its failed text from the first paint ({} ink pixels)", where, ink.count).c_str());
                const float inkLeft  = static_cast<float>(ink.leftPx) / scale;
                const float inkRight = static_cast<float>(ink.rightPx + 1) / scale;
                const float width    = inkRight - inkLeft;
                Require(width >= 40.0f && width <= 110.0f, std::format("{}: the text is one word wide ({:.1f} DIP)", where, width).c_str());
                if (test.rtl)
                    Require(
                        std::abs(inkRight - box.right) <= 3.0f + tolerance,
                        std::format("{}: right to left, the text starts at the right edge ({:.1f} against {:.1f} DIP)", where, inkRight, box.right).c_str());
                else
                    Require(std::abs(inkLeft - box.left) <= 3.0f + tolerance,
                            std::format("{}: the text starts at the leading edge ({:.1f} against {:.1f} DIP)", where, inkLeft, box.left).c_str());
                const int reach = ColourDistance(fill, ColourBytes(expected));
                Require(ColourDistance(ink.farthestColour, ColourBytes(expected)) * 100 <= reach * 35,
                        std::format("{}: the text is drawn in {:02X}{:02X}{:02X} (its strongest pixel {:02X}{:02X}{:02X} over {:02X}{:02X}{:02X})",
                                    where,
                                    ColourBytes(expected)[0],
                                    ColourBytes(expected)[1],
                                    ColourBytes(expected)[2],
                                    ink.farthestColour[0],
                                    ink.farthestColour[1],
                                    ink.farthestColour[2],
                                    fill[0],
                                    fill[1],
                                    fill[2])
                            .c_str());
                // No column separator: above the glyphs, the row's fill runs through the column edges.
                for (const float edge : columnEdges(row))
                    for (float dx = -1.0f; dx <= 1.0f; dx += 1.0f / scale)
                    {
                        const float x = edge + dx;
                        if (x <= box.left || x >= box.right)
                            continue; // the Grid's own edges: only the edges between columns cross the text's box
                        const auto above =
                            CapturePixel(first, static_cast<LONG>(std::floor(x * scale)), static_cast<LONG>(std::floor((box.top + 1.0f) * scale)));
                        Require(ColourDistance(above, fill) <= 12,
                                std::format("{}: no column separator crosses the failed row (at {:.1f} DIP)", where, x).c_str());
                    }
            }
            {
                const D2D1_RECT_F box   = rowBox(0u);
                const auto fill         = rowFill(first, 0u);
                const FailedTextInk ink = ScanFailedTextInk(
                    first, D2D1::RectF(box.left - 4.0f, box.top, box.right + 4.0f, box.bottom), scale, fill, ColourBytes(theme.text), columnEdges(0u));
                Require(ink.count == 0u, std::format("{}: the pending row holds no ink within its grace ({} pixels)", name, ink.count).c_str());
            }

            // A custom text is the one drawn, in the row's own font: "Row 3 0" draws the glyphs of ready row 3's first cell.
            grid->SetFailedStateText(L"Row 3 0");
            DxUi::WindowHostBitmapCapture custom;
            Require(window.Host().DebugCaptureBitmap(custom), "the custom-text frame paints");
            {
                const std::optional<D2D1_RECT_F> readyCell  = grid->GetVisibleCellRect(3u, 0u);
                const std::optional<D2D1_RECT_F> failedCell = grid->GetVisibleCellRect(1u, 0u);
                Require(readyCell.has_value() && failedCell.has_value(), "rows 1 and 3 are in view");
                const D2D1_RECT_F readyRect = D2D1::RectF(readyCell->left + 4.0f, readyCell->top + 2.0f, readyCell->right - 4.0f, readyCell->bottom - 2.0f);
                const D2D1_RECT_F failedRect =
                    D2D1::RectF(failedCell->left + 4.0f, failedCell->top + 2.0f, failedCell->right - 4.0f, failedCell->bottom - 2.0f);
                const FailedTextInk ready = ScanFailedTextInk(custom, readyRect, scale, rowFill(custom, 3u), ColourBytes(theme.text));
                const FailedTextInk failed =
                    ScanFailedTextInk(custom, failedRect, scale, rowFill(custom, 1u), ColourBytes(ExpectedGridFailedTextColour(*grid, theme, 1u)));
                Require(ready.count > 10u && failed.count > 10u, std::format("{}: both texts have ink ({} and {})", name, ready.count, failed.count).c_str());
                const LONG readyTop  = static_cast<LONG>(std::floor(readyRect.top * scale));
                const LONG failedTop = static_cast<LONG>(std::floor(failedRect.top * scale));
                Require(std::abs(ready.leftPx - failed.leftPx) <= 1 && std::abs(ready.rightPx - failed.rightPx) <= 1 &&
                            std::abs((ready.topPx - readyTop) - (failed.topPx - failedTop)) <= 1 &&
                            std::abs((ready.bottomPx - readyTop) - (failed.bottomPx - failedTop)) <= 1,
                        std::format("{}: the custom failed text has the ready cell's glyphs (x {}-{} against {}-{} px)",
                                    name,
                                    failed.leftPx,
                                    failed.rightPx,
                                    ready.leftPx,
                                    ready.rightPx)
                            .c_str());
                const size_t larger  = (std::max)(ready.count, failed.count);
                const size_t smaller = (std::min)(ready.count, failed.count);
                Require((larger - smaller) * 100u <= larger * 20u,
                        std::format("{}: and as much ink ({} against {} pixels)", name, failed.count, ready.count).c_str());
            }

            // A text too long ends in an ellipsis inside the box: the ink reaches the box's trailing end and stops there.
            grid->SetFailedStateText(L"This row could not be loaded because the service that holds it did not answer in time, try again later");
            DxUi::WindowHostBitmapCapture longer;
            Require(window.Host().DebugCaptureBitmap(longer), "the long-text frame paints");
            {
                const D2D1_RECT_F box   = rowBox(1u);
                const auto fill         = CapturePixel(longer,
                                                       static_cast<LONG>(std::floor((test.rtl ? box.right - 2.0f : box.left + 2.0f) * scale)),
                                                       static_cast<LONG>(std::floor((box.top + 1.0f) * scale)));
                const FailedTextInk ink = ScanFailedTextInk(longer,
                                                            D2D1::RectF(box.left - 8.0f, box.top, box.right + 8.0f, box.bottom),
                                                            scale,
                                                            fill,
                                                            ColourBytes(ExpectedGridFailedTextColour(*grid, theme, 1u)));
                const float inkLeft     = static_cast<float>(ink.leftPx) / scale;
                const float inkRight    = static_cast<float>(ink.rightPx + 1) / scale;
                Require(inkLeft >= box.left - tolerance && inkRight <= box.right + tolerance,
                        std::format("{}: the long text stays inside its box ({:.1f}-{:.1f} in {:.1f}-{:.1f} DIP)", name, inkLeft, inkRight, box.left, box.right)
                            .c_str());
                const float trailingGap = test.rtl ? inkLeft - box.left : box.right - inkRight;
                Require(trailingGap <= 16.0f, std::format("{}: the long text runs to the box's trailing end ({:.1f} DIP short)", name, trailingGap).c_str());
            }
            grid->SetFailedStateText(L"");
        }
    });
    if (! ran)
        std::cout << "    [W10.3] no interactive window station: the failed-row pixels were not checked\n";
}

namespace
{
struct HeaderLineCase
{
    FailedTextLook look = FailedTextLook::Light;
    UINT dpi            = 96u;
    bool rtl            = false;
};

// A Grid of two text columns (150 DIP each) narrower than its 380 DIP body, five ready rows, a 24 DIP header, on an attached
// non-activating window at `test.dpi`; `body` runs on it.
template <typename Body> void RunOnHeaderLineGrid(const HeaderLineCase& test, Body&& body)
{
    const float scale = static_cast<float>(test.dpi) / 96.0f;
    PendingRowsGridModel model(5u);
    model.SetState(0u, 5u, DxUi::ModelRowState::Ready);
    model.columnCount = 2u;
    AttachedHostWindow window;
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 380.0f, 170.0f));
    grid->SetRowHeightDip(24.0f);
    grid->SetHeaderHeightDip(24.0f);
    if (test.rtl)
        grid->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
    grid->SetModel(&model);
    DxUi::ThemePalette theme = FailedTextTheme(test.look);
    theme.reducedMotion      = true;
    window.Host().SetTheme(theme);
    window.Host().SetRoot(std::move(root));
    window.Host().DebugSetAnimationClockForTest(5'000u);
    const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
    const SIZE clientPx{static_cast<LONG>(std::lround(400.0f * scale)), static_cast<LONG>(std::lround(190.0f * scale))};
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the header-line window shows off-screen without activation");
    RECT outer{};
    GetWindowRect(window.Hwnd(), &outer);
    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(test.dpi, test.dpi), reinterpret_cast<LPARAM>(&outer), handled));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the header-line window keeps its size");
    Require(window.Host().GetDpi() == static_cast<float>(test.dpi), "the window paints at its DPI");
    body(window, *grid, theme, scale);
}

[[nodiscard]] const char* HeaderLineCaseName(const HeaderLineCase& test, std::string& storage)
{
    storage = std::format("{} {} DPI{}", FailedTextLookName(test.look), test.dpi, test.rtl ? " right to left" : "");
    return storage.c_str();
}
} // namespace

// Pixels: the line along the bottom of the header shows under every column header and beyond the last column, in the colour of
// the Grid's header border and as thick under a column header as beyond the columns, in the light, dark and high-contrast themes
// at 96, 120, 144 and 168 DPI and right to left; a hovered, a pressed, a resized and a dragged column header keep it; the first
// row starts where the header ends and its fill is untouched by the line.
void TestGridHeaderLineShowsUnderEveryColumnHeader()
{
    std::vector<HeaderLineCase> cases;
    for (const FailedTextLook look : {FailedTextLook::Light, FailedTextLook::Dark, FailedTextLook::HighContrast})
        for (const UINT dpi : {96u, 120u, 144u, 168u})
            cases.push_back({look, dpi, false});
    for (const UINT dpi : {96u, 120u, 144u, 168u})
        cases.push_back({FailedTextLook::Light, dpi, true});
    const bool ran = RegionFrameProbe::RunOnProbeThread(
        [&]
    {
        for (const HeaderLineCase& test : cases)
        {
            std::string storage;
            const std::string name = HeaderLineCaseName(test, storage);
            RunOnHeaderLineGrid(test,
                                [&](AttachedHostWindow& window, DxUi::Grid& grid, const DxUi::ThemePalette& theme, float scale)
            {
                const auto expected = ColourBytes(DxUi::ResolveGridSurfaceVisualStyle(theme).headerBorder);
                const LONG bottomPx = static_cast<LONG>(std::lround(24.0f * scale));
                const LONG linePx   = bottomPx - 1;
                const auto header0  = grid.GetVisibleColumnHeaderRect(0u);
                const auto header1  = grid.GetVisibleColumnHeaderRect(1u);
                Require(header0.has_value() && header1.has_value(), "both column headers are in view");
                const auto mid     = [](const D2D1_RECT_F& rect) { return (rect.left + rect.right) * 0.5f; };
                const float lowest = test.rtl ? (std::min)(header0->left, header1->left) : (std::max)(header0->right, header1->right);
                const float beyond = test.rtl ? lowest - 20.0f : lowest + 20.0f;
                Require(beyond > 4.0f && beyond < 376.0f, std::format("{}: the columns are narrower than the body", name).c_str());
                struct Spot
                {
                    const char* what;
                    float xDip;
                };
                const std::array spots{Spot{"under the first column header", mid(*header0)},
                                       Spot{"under the second column header", mid(*header1)},
                                       Spot{"beyond the last column", beyond}};
                const auto thickness = [&](const DxUi::WindowHostBitmapCapture& image, float xDip)
                {
                    const LONG x = static_cast<LONG>(std::floor(xDip * scale));
                    LONG count   = 0;
                    for (LONG y = linePx; y >= 0 && ColourDistance(CapturePixel(image, x, y), expected) <= 9; --y)
                        ++count;
                    return count;
                };
                const auto checkLine = [&](const DxUi::WindowHostBitmapCapture& image, const char* state)
                {
                    LONG beyondThickness = thickness(image, beyond);
                    Require(beyondThickness >= 1, std::format("{}: {}: the line shows beyond the last column", name, state).c_str());
                    for (const Spot& spot : spots)
                    {
                        const LONG found = thickness(image, spot.xDip);
                        Require(found == beyondThickness,
                                std::format("{}: {}: the line {} is {} px thick, as beyond the columns ({} px)", name, state, spot.what, found, beyondThickness)
                                    .c_str());
                    }
                    return beyondThickness;
                };

                DxUi::WindowHostBitmapCapture plain;
                Require(window.Host().DebugCaptureBitmap(plain), "the plain frame paints");
                const LONG lineThickness = checkLine(plain, "plain");
                std::cout << std::format("    [header line] {}: {} px\n", name, lineThickness);

                // The first row starts where the header ends: its fill is under the line's last pixel row and not the line's colour.
                const auto firstCell = grid.GetVisibleCellRect(0u, 0u);
                Require(firstCell.has_value() && std::abs(firstCell->top - 24.0f) < 0.01f,
                        std::format("{}: the first row starts at the header's bottom", name).c_str());
                {
                    const LONG x    = static_cast<LONG>(std::floor((test.rtl ? firstCell->right - 3.0f : firstCell->left + 3.0f) * scale));
                    const auto edge = CapturePixel(plain, x, bottomPx);
                    const auto deep = CapturePixel(plain, x, bottomPx + 3);
                    Require(ColourDistance(edge, deep) <= 6, std::format("{}: the first row's top pixel row is its own fill", name).c_str());
                    Require(ColourDistance(edge, expected) > 6, std::format("{}: the line does not reach the first row", name).c_str());
                }

                const auto point = [](float x) { return D2D1::Point2F(x, 12.0f); };
                // Hovered.
                static_cast<void>(grid.OnMouseMove(window.Host(), point(mid(*header0)), 0u));
                DxUi::WindowHostBitmapCapture hovered;
                Require(window.Host().DebugCaptureBitmap(hovered), "the hovered frame paints");
                {
                    const LONG x = static_cast<LONG>(std::floor(mid(*header0) * scale));
                    Require(test.look == FailedTextLook::HighContrast || ColourDistance(CapturePixel(hovered, x, 2), CapturePixel(plain, x, 2)) > 0,
                            std::format("{}: the hovered header paints its hover fill", name).c_str());
                }
                checkLine(hovered, "hovered");
                // Pressed.
                static_cast<void>(grid.OnMouseMove(window.Host(), point(mid(*header1)), 0u));
                Require(grid.OnMouseDown(window.Host(), point(mid(*header1)), false, 0u), "the header press is handled");
                DxUi::WindowHostBitmapCapture pressed;
                Require(window.Host().DebugCaptureBitmap(pressed), "the pressed frame paints");
                {
                    const LONG x = static_cast<LONG>(std::floor(mid(*header1) * scale));
                    Require(test.look == FailedTextLook::HighContrast || ColourDistance(CapturePixel(pressed, x, 2), CapturePixel(plain, x, 2)) > 0,
                            std::format("{}: the pressed header paints its pressed fill", name).c_str());
                }
                checkLine(pressed, "pressed");
                static_cast<void>(grid.OnMouseUp(window.Host(), point(mid(*header1)), false, 0u)); // a click: nothing is reordered
                // Resized: the press on the edge between the columns, then a move.
                const float edgeDip   = test.rtl ? header0->left : header0->right;
                const float insideDip = edgeDip + (test.rtl ? 1.0f : -1.0f);
                static_cast<void>(grid.OnMouseMove(window.Host(), point(insideDip), 0u));
                Require(grid.OnMouseDown(window.Host(), point(insideDip), false, 0u), "the press on the column edge is handled");
                static_cast<void>(grid.OnMouseMove(window.Host(), point(insideDip + (test.rtl ? -12.0f : 12.0f)), MK_LBUTTON));
                DxUi::WindowHostBitmapCapture resized;
                Require(window.Host().DebugCaptureBitmap(resized), "the resized frame paints");
                const auto widened = grid.GetVisibleColumnHeaderRect(0u);
                Require(widened.has_value() && std::abs((widened->right - widened->left) - (header0->right - header0->left)) > 4.0f,
                        std::format("{}: the header is being resized", name).c_str());
                {
                    const LONG found = thickness(resized, mid(*widened));
                    Require(found == lineThickness,
                            std::format("{}: resized: the line under the resized header is {} px thick, not {}", name, found, lineThickness).c_str());
                    checkLine(resized, "resized");
                }
                static_cast<void>(grid.OnMouseUp(window.Host(), point(insideDip), false, 0u));
                // Dragged: the first header moves over the second one.
                const auto first  = grid.GetVisibleColumnHeaderRect(0u);
                const auto second = grid.GetVisibleColumnHeaderRect(1u);
                Require(first.has_value() && second.has_value(), "both column headers are still in view");
                Require(grid.OnMouseDown(window.Host(), point(mid(*first)), false, 0u), "the header press before the drag is handled");
                static_cast<void>(grid.OnMouseMove(window.Host(), point(mid(*second)), MK_LBUTTON));
                DxUi::WindowHostBitmapCapture dragged;
                Require(window.Host().DebugCaptureBitmap(dragged), "the dragged frame paints");
                checkLine(dragged, "dragged");
                static_cast<void>(grid.OnMouseUp(window.Host(), point(mid(*second)), false, 0u));
            });
        }
    },
        true); // the header presses ask for focus: refused here, and expected
    if (! ran)
        std::cout << "    [header line] no interactive window station: the header-line pixels were not checked\n";
}

// A frame that repaints one hovered column header's rectangle only is the whole frame there: the line along the header's bottom
// is whole inside it (a header hover invalidates the whole Grid; the rectangle is the smallest region a paint could take).
void TestGridHeaderHoverRegionFrameEqualsWholeFrame()
{
    const bool ran = RegionFrameProbe::RunOnProbeThread([&]
    {
        for (const UINT dpi : {96u, 144u})
        {
            const HeaderLineCase test{FailedTextLook::Light, dpi, false};
            RunOnHeaderLineGrid(test,
                                [&](AttachedHostWindow& window, DxUi::Grid& grid, const DxUi::ThemePalette&, float scale)
            {
                const auto header0 = grid.GetVisibleColumnHeaderRect(0u);
                Require(header0.has_value(), "the first column header is in view");
                static_cast<void>(grid.OnMouseMove(window.Host(), D2D1::Point2F((header0->left + header0->right) * 0.5f, 12.0f), 0u));
                DxUi::WindowHostBitmapCapture whole;
                Require(window.Host().DebugCaptureBitmap(whole), "the whole frame paints");
                const RECT region{static_cast<LONG>(std::floor(header0->left * scale)),
                                  static_cast<LONG>(std::floor(header0->top * scale)),
                                  static_cast<LONG>(std::ceil(header0->right * scale)),
                                  static_cast<LONG>(std::ceil(header0->bottom * scale))};
                DxUi::WindowHostBitmapCapture partial;
                Require(window.Host().DebugRenderDirtyRectForTest(region, partial), "the region frame renders");
                Require(partial.widthPx == whole.widthPx && partial.heightPx == whole.heightPx, "the frames have one size");
                size_t differing = 0u;
                for (LONG y = region.top; y < region.bottom; ++y)
                    for (LONG x = region.left; x < region.right; ++x)
                        if (ColourDistance(CapturePixel(partial, x, y), CapturePixel(whole, x, y)) > 0)
                            ++differing;
                Require(differing == 0u, std::format("{} DPI: the header's region frame has {} pixels unlike the whole frame", dpi, differing).c_str());
            });
        }
    });
    if (! ran)
        std::cout << "    [header line] no interactive window station: the region frame was not checked\n";
}

// The contrast of the failed text, from the resolved colours (not by eye): in the light, dark and high-contrast themes, on a
// normal, a hovered and a selected row of a Grid and of a Tree, the text's colour over the row's painted fill reaches 4.5:1;
// on a normal row it is errorText.
void TestFailedRowTextContrast()
{
    std::cout << "    [W10.3] failed text contrast (control, theme, row, text, background, ratio):\n";
    const auto ratio = [](const D2D1_COLOR_F& a, const D2D1_COLOR_F& b)
    {
        const auto luminance = [](const D2D1_COLOR_F& colour)
        {
            const auto linear = [](float channel)
            {
                const double value = std::clamp(static_cast<double>(channel), 0.0, 1.0);
                return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * linear(colour.r) + 0.7152 * linear(colour.g) + 0.0722 * linear(colour.b);
        };
        const double la = luminance(a), lb = luminance(b);
        return ((std::max)(la, lb) + 0.05) / ((std::min)(la, lb) + 0.05);
    };
    const auto hex = [](const D2D1_COLOR_F& colour)
    {
        const auto bytes = ColourBytes(colour);
        return std::format("{:02X}{:02X}{:02X}", bytes[0], bytes[1], bytes[2]);
    };
    const auto check = [&](const char* control,
                           FailedTextLook look,
                           const char* row,
                           const DxUi::ThemePalette& theme,
                           const D2D1_COLOR_F& text,
                           const D2D1_COLOR_F& ground,
                           bool selected)
    {
        const double contrast = ratio(text, ground);
        std::cout << std::format("      {} | {} | {} | {} | {} | {:.2f}\n", control, FailedTextLookName(look), row, hex(text), hex(ground), contrast);
        Require(contrast >= 4.5, std::format("{} {} {} row: the failed text reaches 4.5:1 ({:.2f})", control, FailedTextLookName(look), row, contrast).c_str());
        // A normal row says it in the error colour; a hovered row keeps it where it stays readable (the light hover fill is too
        // close to errorText for 4.5:1: the row's own text is drawn there).
        if (! selected && std::string_view(row) == "normal")
            Require(hex(text) == hex(theme.errorText),
                    std::format(
                        "{} {} {} row: the failed text is errorText ({} against {})", control, FailedTextLookName(look), row, hex(text), hex(theme.errorText))
                        .c_str());
    };
    for (const FailedTextLook look : {FailedTextLook::Light, FailedTextLook::Dark, FailedTextLook::HighContrast})
    {
        const DxUi::ThemePalette theme = FailedTextTheme(look);
        {
            PendingRowsGridModel model(10u);
            model.SetState(0u, 10u, DxUi::ModelRowState::Failed);
            DxUi::WindowHost host;
            auto root  = std::make_unique<DxUi::Panel>();
            auto* grid = root->AddChild<DxUi::Grid>();
            grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 200.0f));
            grid->SetRowHeightDip(24.0f);
            grid->SetHeaderHeightDip(24.0f);
            grid->SetModel(&model);
            host.SetTheme(theme);
            host.SetRoot(std::move(root));
            const uint64_t selectedRow = 1003u;
            grid->SetSelectedRowIds(std::span<const uint64_t>(&selectedRow, 1u));
            const std::optional<D2D1_RECT_F> hoverCell = grid->GetVisibleCellRect(2u, 0u);
            Require(hoverCell.has_value(), "row 2 is in view");
            static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(hoverCell->left + 4.0f, (hoverCell->top + hoverCell->bottom) * 0.5f), 0u));
            for (const auto& [index, row, selected] :
                 {std::tuple{size_t{1u}, "normal", false}, std::tuple{size_t{2u}, "hovered", false}, std::tuple{size_t{3u}, "selected", true}})
            {
                D2D1_COLOR_F ground{};
                const D2D1_COLOR_F text = ExpectedGridFailedTextColour(*grid, theme, index, &ground);
                check("Grid", look, row, theme, text, ground, selected);
            }
        }
        {
            class FailedTreeRows final : public DxUi::ITreeModel, public DxUi::ITreeRowAvailability
            {
            public:
                [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
                {
                    return 10u;
                }
                void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
                {
                    item.id   = 100u + visibleIndex;
                    item.text = L"Row";
                }
                [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t, size_t maxCount) const noexcept override
                {
                    return {DxUi::ModelRowState::Failed, (std::max)(size_t{1u}, maxCount)};
                }
                void RequestRows(size_t, size_t, uint64_t) noexcept override
                {
                }
            };
            FailedTreeRows model;
            DxUi::WindowHost host;
            auto root  = std::make_unique<DxUi::Panel>();
            auto* tree = root->AddChild<DxUi::Tree>();
            tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
            tree->SetModel(&model);
            host.SetTheme(theme);
            host.SetRoot(std::move(root));
            tree->SetSelectedItemId(103u);
            const std::optional<D2D1_RECT_F> hovered = tree->GetVisibleItemHitRect(2u);
            Require(hovered.has_value(), "row 2 is in view");
            static_cast<void>(tree->OnMouseMove(host, D2D1::Point2F(hovered->left + 60.0f, (hovered->top + hovered->bottom) * 0.5f), 0u));
            for (const auto& [index, row, selected] :
                 {std::tuple{size_t{1u}, "normal", false}, std::tuple{size_t{2u}, "hovered", false}, std::tuple{size_t{3u}, "selected", true}})
            {
                DxUi::TreeDebugRowVisualState state{};
                Require(tree->DebugGetRowVisualState(theme, index, false, state), "the Tree row's visual state is read");
                Require(state.selected == selected, "the Tree row has the selection asked");
                const D2D1_COLOR_F ground = DxUi::CompositeOverBackground(DxUi::ColorFromArgb(state.fillArgb), theme.surfaceBackground);
                const D2D1_COLOR_F text   = DxUi::ResolveFailedRowTextColor(theme, ground, DxUi::ColorFromArgb(state.textArgb), selected);
                check("Tree", look, row, theme, text, ground, selected);
            }
        }
    }
}

// Cost: a view of failed rows alone asks for no tick and no frame; after its first paint, which lays the text out once, a frame
// makes no text layout and allocates no more than the frame of a Grid whose rows draw nothing in their cells (pending, in the
// grace).
void TestGridFailedRowsCostNothingPerFrame()
{
    PendingGridWindow failed(100u);
    failed.model.SetState(0u, 100u, DxUi::ModelRowState::Failed);
    auto& host = failed.window.Host();
    {
        const DxUi::Detail::WorkCounterScope work;
        failed.Paint();
        Require(work.Delta().resources.textLayout.created >= 1u, "the first paint lays the failed text out");
    }
    Require(! ScheduledDeadline(host).has_value(), "a view of failed rows alone asks for no tick");
    PendingGridWindow pending(100u);
    pending.Paint();
    const auto countFrames = [](PendingGridWindow& fixture)
    {
        uint64_t allocations = 0u;
        for (int frame = 0; frame < 3; ++frame)
        {
#if defined(_DEBUG)
            const _CRT_ALLOC_HOOK previous = InstallPulseAllocationHook(&CountPulseAllocation);
            pulseAllocations               = 0u;
            countPulseAllocations          = true;
#endif
            fixture.Paint();
#if defined(_DEBUG)
            countPulseAllocations = false;
            static_cast<void>(InstallPulseAllocationHook(previous));
            allocations += pulseAllocations;
#endif
        }
        return allocations;
    };
    const DxUi::Detail::WorkCounterScope work;
    const uint64_t failedAllocations = countFrames(failed);
    const auto delta                 = work.Delta();
    const uint64_t pendingFrames     = countFrames(pending);
    std::cout << std::format("    [W10.3] three frames of failed rows: {} texts drawn, {} text layouts made, {} allocations ({} for rows in their grace)\n",
                             delta.lists.failedRowTexts,
                             delta.resources.textLayout.created,
                             failedAllocations,
                             pendingFrames);
    Require(delta.lists.failedRowTexts >= 3u * 7u,
            std::format("every failed row in view draws its text in each frame ({})", delta.lists.failedRowTexts).c_str());
    Require(delta.resources.textLayout.created == 0u, std::format("a frame makes no text layout ({})", delta.resources.textLayout.created).c_str());
    Require(
        failedAllocations <= pendingFrames,
        std::format("a frame of failed rows allocates no more than one of rows that draw nothing ({} against {})", failedAllocations, pendingFrames).c_str());
    Require(! ScheduledDeadline(host).has_value(), "and still asks for no tick");
}

// --- W5.4, slice two: a cell's spinner and indeterminate marquee loop on curve.loop through the motion core.

// What one second of driven clock asks of the host: the ticks the frame schedule asked for (every frame or a deadline), the
// deadlines, and the repaints those ticks made (the window's update rectangle after each tick, in device pixels).
struct GridLoopSecond final
{
    size_t ticks      = 0u;
    size_t frameWakes = 0u;
    size_t repaints   = 0u;
    uint64_t pixels   = 0u;
    std::vector<uint64_t> deadlines;
};
GridLoopSecond DriveGridLoopSecond(PendingGridWindow& fixture)
{
    auto& host         = fixture.window.Host();
    const HWND hwnd    = fixture.window.Hwnd();
    const uint64_t end = fixture.nowMs + 1'000u;
    GridLoopSecond second;
    while (second.ticks < 1'000u)
    {
        const auto wake = host.DebugGetFrameScheduleWakeForTest();
        if (wake.kind == 0u)
            break;
        const uint64_t next = wake.kind == 1u ? fixture.nowMs + 16u : (std::max)(wake.dueTickMs, fixture.nowMs);
        if (next > end)
            break;
        if (wake.kind == 1u)
            ++second.frameWakes;
        else
            second.deadlines.push_back(next);
        fixture.At(next);
        static_cast<void>(host.DebugAnimationTickForTest(next));
        ++second.ticks;
        RECT update{};
        if (GetUpdateRect(hwnd, &update, FALSE))
        {
            ++second.repaints;
            second.pixels += static_cast<uint64_t>(update.right - update.left) * static_cast<uint64_t>(update.bottom - update.top);
        }
        ValidateRect(hwnd, nullptr);
        fixture.Paint();
        ValidateRect(hwnd, nullptr);
    }
    return second;
}

// Ticks whatever the schedule asks next (once), then reports whether it waits for nothing.
bool GridScheduleGoesQuiet(PendingGridWindow& fixture)
{
    auto& host = fixture.window.Host();
    if (const auto wake = host.DebugGetFrameScheduleWakeForTest(); wake.kind != 0u)
    {
        const uint64_t next = wake.kind == 1u ? fixture.nowMs + 16u : (std::max)(wake.dueTickMs, fixture.nowMs);
        fixture.At(next);
        static_cast<void>(host.DebugAnimationTickForTest(next));
        fixture.Paint();
    }
    return host.DebugGetFrameScheduleWakeForTest().kind == 0u;
}

// A Grid with one spinner cell in view: after the frame that starts its loop, it asks one tick per step of the spinner
// (curve.loop's 2,000 ms in 16 steps of 125 ms, four turns of its four glyphs) and no frame between two steps, and each step
// repaints. Scrolled out of view, or hidden, it asks nothing more. An indeterminate marquee asks every frame while it shows.
// The numbers of one second are printed for the plan (frames asked, pixels repainted).
void TestGridSpinnerAsksOneTickPerStep()
{
    PendingGridWindow fixture(100u);
    fixture.model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
    fixture.model.spinnerRow = 1u;
    auto& host               = fixture.window.Host();
    const float scale        = host.GetDpi() / 96.0f;
    const auto gridPixels    = static_cast<uint64_t>(std::lround(400.0f * scale) * std::lround(200.0f * scale));
    fixture.Paint();
    ValidateRect(fixture.window.Hwnd(), nullptr);
    const GridLoopSecond spinner = DriveGridLoopSecond(fixture);
    std::cout << std::format("    [W5.4] one spinner cell in view, one second: {} ticks ({} every-frame wakes, {} deadlines), {} repaints, {} pixels "
                             "invalidated (the Grid is {} pixels)\n",
                             spinner.ticks,
                             spinner.frameWakes,
                             spinner.deadlines.size(),
                             spinner.repaints,
                             spinner.pixels,
                             gridPixels);
    Require(spinner.frameWakes <= 1u,
            std::format("past the frame that starts its loop the spinner asks no frame ({} every-frame wakes)", spinner.frameWakes).c_str());
    Require(spinner.deadlines.size() >= 7u, std::format("the spinner asks a tick per step ({} in one second)", spinner.deadlines.size()).c_str());
    for (size_t index = 1u; index < spinner.deadlines.size(); ++index)
        Require(spinner.deadlines[index] - spinner.deadlines[index - 1u] == 125u,
                std::format("steps are 125 ms apart ({} ms, then {} ms)", spinner.deadlines[index - 1u], spinner.deadlines[index]).c_str());
    Require(spinner.repaints == spinner.deadlines.size(),
            std::format("each step repaints once ({} repaints, {} steps)", spinner.repaints, spinner.deadlines.size()).c_str());

    // Scrolled out of view: the tick that sees it stops the loop, then nothing is asked.
    fixture.grid->DebugSetVerticalScrollOffset(24.0 * 60.0);
    fixture.Paint();
    Require(GridScheduleGoesQuiet(fixture), "a Grid whose spinner cell scrolled out of view asks no frame and no deadline");
    // Back in view, then hidden.
    fixture.grid->DebugSetVerticalScrollOffset(0.0);
    fixture.Paint();
    static_cast<void>(DriveGridLoopSecond(fixture));
    fixture.grid->SetVisible(false);
    Require(GridScheduleGoesQuiet(fixture), "a hidden Grid's spinner asks no frame and no deadline");

    PendingGridWindow marquee(100u);
    marquee.model.SetState(0u, 100u, DxUi::ModelRowState::Ready);
    marquee.model.marqueeRow = 1u;
    marquee.Paint();
    ValidateRect(marquee.window.Hwnd(), nullptr);
    const GridLoopSecond band = DriveGridLoopSecond(marquee);
    std::cout << std::format("    [W5.4] one indeterminate marquee cell in view, one second: {} ticks ({} every-frame wakes, {} deadlines), {} repaints, "
                             "{} pixels invalidated\n",
                             band.ticks,
                             band.frameWakes,
                             band.deadlines.size(),
                             band.repaints,
                             band.pixels);
    Require(band.frameWakes >= 50u && band.repaints >= 50u, "an indeterminate marquee asks and repaints every frame while it shows");
    marquee.grid->DebugSetVerticalScrollOffset(24.0 * 60.0);
    marquee.Paint();
    Require(GridScheduleGoesQuiet(marquee), "a Grid whose marquee cell scrolled out of view asks no frame and no deadline");
}

void RunGridTests()
{
#if DXUI_ENABLE_DIAGNOSTICS
    // Every Grid test reads its grids' cached group layouts, column descriptions and selection epochs against the uncached
    // computations they replace (plan W2.5): a cache or a model that breaks its notification rule ends the run.
    DxUi::Grid::DebugSetDataPathVerification(DxUi::Grid::DataPathVerification::Fatal);
    const auto stopVerifying = wil::scope_exit([] { DxUi::Grid::DebugSetDataPathVerification(DxUi::Grid::DataPathVerification::Off); });
#endif
    DXUI_RUN_TEST(TestGridPendingRowsReadNoContent);
    DXUI_RUN_TEST(TestGridReassignedAvailabilityKeepsPendingRows);
    DXUI_RUN_TEST(TestGridPendingRowsAreRequestedOnceWithOverscan);
    DXUI_RUN_TEST(TestGridRowArrivalRepaintsOnlyTheArrivedRows);
    DXUI_RUN_TEST(TestGridRowArrivalRefusals);
    DXUI_RUN_TEST(TestGridPlaceholdersWaitForTheGrace);
    DXUI_RUN_TEST(TestGridPendingWantIsCancelledWhenHiddenOrRemoved);
    DXUI_RUN_TEST(TestGridPlaceholderBarsByPixels);
    DXUI_RUN_TEST(TestGridFailedRowDrawsItsText);
    DXUI_RUN_TEST(TestGridHeaderLineShowsUnderEveryColumnHeader);
    DXUI_RUN_TEST(TestGridHeaderHoverRegionFrameEqualsWholeFrame);
    DXUI_RUN_TEST(TestFailedRowTextContrast);
    DXUI_RUN_TEST(TestGridFailedRowsCostNothingPerFrame);
    DXUI_RUN_TEST(TestGridAnimationProbeSkipsPendingRows);
    DXUI_RUN_TEST(TestGridHoverOfAPendingRowReadsNoCell);
    DXUI_RUN_TEST(TestGridTooltipEndsWhenItsRowLeavesReady);
    DXUI_RUN_TEST(TestGridAnswerUnderAnOlderGenerationLeavesPlaceholders);
    DXUI_RUN_TEST(TestGridInspectionEndsWhenTheFocusedRowLeavesReady);
    DXUI_RUN_TEST(TestGridPressOfAPendingRowReadsNoCell);
    DXUI_RUN_TEST(TestGridCopyIsRefusedWithAPendingRowSelected);
    DXUI_RUN_TEST(TestGridInspectionAndMetricsOfPendingRowsReadNoContent);
    DXUI_RUN_TEST(TestGridUnchangedPathsOverPendingRows);
    DXUI_RUN_TEST(TestGridPlaceholderPulseShape);
    DXUI_RUN_TEST(TestGridPlaceholderPulseAsksForStepsNotFrames);
    DXUI_RUN_TEST(TestGridPlaceholderPulseRepaintsOnlyTheBarsRows);
    DXUI_RUN_TEST(TestGridPlaceholderPulseStaysInPhase);
    DXUI_RUN_TEST(TestGridPlaceholderPulseInAnUnseenWindow);
    DXUI_RUN_TEST(TestGridPlaceholderPulseCostIsMeasured);
    DXUI_RUN_TEST(TestGridSpinnerAsksOneTickPerStep);
    DXUI_RUN_TEST(TestGridGesturesContinueWhenACallbackChangesAnotherControl);
    DXUI_RUN_TEST(TestGridClickSurvivesAFocusHandlerThatChangesAnotherControl);
    DXUI_RUN_TEST(TestGridRightClickMenuFollowsThePressedRow);
    DXUI_RUN_TEST(TestGridApplyGroupLayoutRestoresEveryGroupWhenTheDelegatePublishes);
    DXUI_RUN_TEST(TestGridKeysStartFromAPublishedSelection);
    DXUI_RUN_TEST(TestGridModelAssignmentGenerationIgnoresDelegateChanges);
    DXUI_RUN_TEST(TestGridFocusedRowIsDrawnAndCtrlKeysMoveOnlyTheFocus);
    DXUI_RUN_TEST(TestGridKeyboardViewportAndColumnIdentity);
    DXUI_RUN_TEST(TestGridGrowingViewportRevealsTheFirstBodyRow);
    DXUI_RUN_TEST(TestGridHeaderSettersRequestTheirOwnRepaint);
    DXUI_RUN_TEST(TestGridSetModelReleasesThePreviousBorrowedModelOnReturn);
    DXUI_RUN_TEST(TestGridCtrlLeftAndRightChooseTheCurrentColumn);
    DXUI_RUN_TEST(TestGridSetModelStopsAfterAGroupGetterReplacesItsRoot);
    DXUI_RUN_TEST(TestGridKeyboardCheckboxQueryStopsAfterGetterRetiresTheGrid);
    DXUI_RUN_TEST(TestGridKeyboardCheckboxQueryContainsModelGetterExceptions);
    DXUI_RUN_TEST(TestGridNoexceptGeometryContainsThrowingGroupGetter);
    DXUI_RUN_TEST(TestGridHoverLeaveContainsAThrowingGroupGetter);
    DXUI_RUN_TEST(TestGridHoverOfAnUnresolvedCellRepaints);
    DXUI_RUN_TEST(TestGridSetModelDetectsSamePointerReentrantReplacement);
    DXUI_RUN_TEST(TestGridNotifyDataChangedStopsAfterAGroupGetterReplacesItsRoot);
    DXUI_RUN_TEST(TestGridNotifyDataChangedStopsAfterAGroupGetterReplacesItsModel);
    DXUI_RUN_TEST(TestGridPaintStopsAfterCellGetterReplacesItsRoot);
    DXUI_RUN_TEST(TestGridPointerMoveCellGetterRetiresTheGrid);
    DXUI_RUN_TEST(TestGridCellHandedToTheModelLivesOutsideTheGrid);
    DXUI_RUN_TEST(TestGridSelectionNotificationStopsAfterDelegateReplacesModel);
    DXUI_RUN_TEST(TestGridInputLeavesAGridTheFocusCallbackDestroyed);
    DXUI_RUN_TEST(TestGridSelectionDelegateReplacementStopsTheInput);
    DXUI_RUN_TEST(TestGridGroupCollapseSelectionDelegateReplacementStopsTheInput);
    DXUI_RUN_TEST(TestGridSelectionDelegateReplacementDuringModelChangesStopsTheGrid);
    DXUI_RUN_TEST(TestGridToggleDelegatesMayDestroyTheGridBeforeReturning);
    DXUI_RUN_TEST(TestSortCycle);
    DXUI_RUN_TEST(TestVisibleSpan);
    DXUI_RUN_TEST(TestSelectionModel);
    DXUI_RUN_TEST(TestSelectionModelMatchesTheLinearReferenceOverRandomOperations);
    DXUI_RUN_TEST(TestSelectionModelMatchesTheLinearReferenceOnBothSidesOfItsScanAndReleaseLimits);
    DXUI_RUN_TEST(TestSelectionModelKeepsEveryOccurrenceOfAnIdThatARangeRepeats);
    DXUI_RUN_TEST(TestSelectionModelRangeRunsBothWaysAndFallsBackToTheCurrentId);
    DXUI_RUN_TEST(TestSelectionModelToggleAlwaysMovesTheRangeAnchorToTheTouchedRow);
    DXUI_RUN_TEST(TestSelectionModelPreserveOrderedKeepsSelectedIdsInTheGivenOrder);
    DXUI_RUN_TEST(TestSelectionModelMembershipFollowsEveryMutator);
    DXUI_RUN_TEST(TestSelectionModelKeepsSelectionOrderForAScatteredLargeSelection);
    DXUI_RUN_TEST(TestSelectionModelCopiesAnswerMembershipIndependently);
    DXUI_RUN_TEST(TestSelectionModelPreserveOrderedOverALongListKeepsExactlyTheSelectedRows);
    DXUI_RUN_TEST(TestSelectionModelAnswersMembershipAtEverySizeAroundItsScanLimit);
    DXUI_RUN_TEST(TestSelectionModelGivesBackTheRoomOfALargeSelection);
    DXUI_RUN_TEST(TestGridSelectionOfALargeListFollowsGesturesAndDataChanges);
    DXUI_RUN_TEST(TestGridShiftKeyboardRangeContinuesFromTheReachedRow);
    DXUI_RUN_TEST(TestGridUiAutomationAddIsIdempotentAndPreservesTheRangeAnchor);
    DXUI_RUN_TEST(TestGridFocusAndSelectionReconcileStableRowIdsWithoutUndoingClear);
    DXUI_RUN_TEST(TestGridCopyQuotesTsvFieldsAndPreservesUnicode);
    DXUI_RUN_TEST(TestGridCopyOrdersOutOfOrderSelectionByVisibleRows);
    DXUI_RUN_TEST(TestGridRightToLeftMirrorsColumnGeometryAndHitTesting);
    DXUI_RUN_TEST(TestGridInspectsTheFocusedCellOnlyOnRequest);
    DXUI_RUN_TEST(TestGridTouchDoubleTapActivatesTheRowLikeTheMouse);
    DXUI_RUN_TEST(TestGridMouseDoubleClickReResolvesActivatedRowAfterSelectionCallbackReordersModel);
    DXUI_RUN_TEST(TestGridMouseDoubleClickCancelsActivationWhenSelectionCallbackRemovesClickedRow);
    DXUI_RUN_TEST(TestDisabledGridRejectsSelectionAndCheckboxRequests);
    DXUI_RUN_TEST(TestGridCheckboxRequestSucceedsWhenItsDelegatePublishesTheToggle);
    DXUI_RUN_TEST(TestGridGivesBackTheRoomOfALargeSelectionWhenAClickReplacesIt);
    DXUI_RUN_TEST(TestGridVisibleWorkMetricsStayBoundedForLargeDatasets);
    DXUI_RUN_TEST(TestGroupedGridVisibleWorkMetricsIncludeHeaders);
    DXUI_RUN_TEST(TestGridPartiallyVisibleBottomRowIsPaintedAndHitTestable);
    DXUI_RUN_TEST(TestGroupedGridProgrammaticSelectionAllowsOffscreenExpandedRows);
    DXUI_RUN_TEST(TestGridMouseWheelReportsUnhandledAtScrollEdges);
    DXUI_RUN_TEST(TestGridWheelKeepsAnUnsnappedTargetForPartialNotches);
    DXUI_RUN_TEST(TestGridWheelScrollsTheUsersLinesPerNotch);
    DXUI_RUN_TEST(TestGridWheelScrollsByPixelAndKeysBringTheRowIntoView);
    DXUI_RUN_TEST(TestGridKeepsExactRowsBeyondFloatPrecision);
    DXUI_RUN_TEST(TestGridTouchPanFollowsTheContactAndATapSelects);
    DXUI_RUN_TEST(TestGridTouchFlingDecaysAndRestsWithoutFrames);
    DXUI_RUN_TEST(TestGridPressThatStopsAFlingActivatesNothing);
    DXUI_RUN_TEST(TestGridContactCatchesABounceWhereItIs);
    DXUI_RUN_TEST(TestGridKeyDuringAPanEndsIt);
    DXUI_RUN_TEST(TestGridDetachedMidPanTakesTheNextPress);
    DXUI_RUN_TEST(TestGridKeepsTheRowAtAFarBoundary);
    DXUI_RUN_TEST(TestGridSidewaysSwipeIsNoTap);
    DXUI_RUN_TEST(TestGridWheelSpringRunsOnTheHostsFrames);
    DXUI_RUN_TEST(TestGroupedGridFlingFrameWalksNoGroup);
    DXUI_RUN_TEST(TestGridReportsNoOverscroll);
    DXUI_RUN_TEST(TestGridPanTakeoverDropsHoverAndTooltip);
    DXUI_RUN_TEST(TestGridVisibleWorkMetricsKeepTheirOrder);
    DXUI_RUN_TEST(TestGridCtrlShiftClickAddsTheAnchorRangeToTheSelection);
    DXUI_RUN_TEST(TestGroupedGridLongRunScrollKeepsVisibleRowRects);
    DXUI_RUN_TEST(TestScrollPanelForwardsCapturedChildGridScrollbarDrag);
    DXUI_RUN_TEST(TestGridScrollbarThumbGutterDragThroughWindowHost);
    DXUI_RUN_TEST(TestGroupedGridLayoutOffsetsRowsBelowHeaders);
    DXUI_RUN_TEST(TestHeaderlessGridStartsFirstRowAtTopEdge);
    DXUI_RUN_TEST(TestGroupedGridHeaderClickDoesNotSelectRows);
    DXUI_RUN_TEST(TestGroupedGridHeaderRightClickDoesNotDispatchRowContextMenu);
    DXUI_RUN_TEST(TestGroupedGridCollapsedGroupsHideRowsFromVisibleWork);
    DXUI_RUN_TEST(TestGroupedGridNotifyDataChangedRehomesSelectionWhenGroupCollapsesExternally);
    DXUI_RUN_TEST(TestGroupedGridMouseAndKeyboardCollapseReportReplacementFocus);
    DXUI_RUN_TEST(TestGroupedGridAllCollapsedKeyboardExpansion);
    DXUI_RUN_TEST(TestGroupedGridAllCollapsedExpansionCallbackMayRetireGrid);
    DXUI_RUN_TEST(TestGroupedGridFocusCallbackMayRetireGridDuringMouseAndKeyboardCollapse);
    DXUI_RUN_TEST(TestGroupedGridCaptureGroupLayoutReportsStableCollapsedState);
    DXUI_RUN_TEST(TestGroupedGridApplyGroupLayoutRestoresCollapsedStateByStableId);
    DXUI_RUN_TEST(TestGroupedGridApplyGroupLayoutStopsWhenDelegateIsCleared);
    DXUI_RUN_TEST(TestGroupedGridKeyboardCollapsePreservesOnlyRowsOutsideCollapsedGroup);
    DXUI_RUN_TEST(TestGroupedGridCopySkipsRowsHiddenByCollapsedGroups);
    DXUI_RUN_TEST(TestGroupedGridVisibleRowOrdinalFollowsCollapsedLayout);
    DXUI_RUN_TEST(TestGroupedGridSelectAllSkipsRowsHiddenByCollapsedGroups);
    DXUI_RUN_TEST(TestGridApplyColumnLayoutCapturesDisplayOrderAndWidths);
    DXUI_RUN_TEST(TestGridApplyColumnLayoutAppendsMissingColumnsInModelOrder);
    DXUI_RUN_TEST(TestGridCopyUsesRestoredDisplayOrder);
    DXUI_RUN_TEST(TestGridHeaderDragReordersColumnsWithoutTriggeringSort);
    DXUI_RUN_TEST(TestGridHeaderClickStillRequestsSortWithoutReordering);
    DXUI_RUN_TEST(TestGridHeaderClickMovesSortGlyphToClickedColumn);
    DXUI_RUN_TEST(TestGridHeaderDragReorderRoundTripsThroughCapturedLayout);
    DXUI_RUN_TEST(TestGridHeaderDragReordersColumnToEarlierDisplaySlot);
    DXUI_RUN_TEST(TestGridRightClickInvokesContextMenuForHitRow);
    DXUI_RUN_TEST(TestGridRightClickPreservesExtendedSelectionForSelectedHitRow);
    DXUI_RUN_TEST(TestGridSelectionChangeNotifiesDelegateOnUserSelection);
    DXUI_RUN_TEST(TestGridPointerSelectionSurvivesDelegateModelSwap);
    DXUI_RUN_TEST(TestGridSelectionChangeReportsSenderGrid);
    DXUI_RUN_TEST(TestGridSelectionChangeNotifiesDelegateOnDataChange);
    DXUI_RUN_TEST(TestGridCellLayoutMetricsReserveSpaceForCheckboxAndBadge);
    DXUI_RUN_TEST(TestGridCellLayoutMetricsReserveSpaceForIconAndBadge);
    DXUI_RUN_TEST(TestGridIconTextUsesIconFontForFluentGlyphs);
    DXUI_RUN_TEST(TestGridIconIndexReservesIconSpaceWithoutTextGlyph);
    DXUI_RUN_TEST(TestGridCellLayoutMetricsCenterDedicatedColorSwatch);
    DXUI_RUN_TEST(TestGridDoubleClickActivatesHitRow);
    DXUI_RUN_TEST(TestDedicatedStateImageColumnCentersIconAndCollapsesText);
    DXUI_RUN_TEST(TestGridExplicitTooltipUsesCellTooltipText);
    DXUI_RUN_TEST(TestGridIgnoresExplicitTooltipThatRepeatsCellText);
    DXUI_RUN_TEST(TestGridIgnoresExplicitTooltipThatRepeatsIconBadgeCellText);
    DXUI_RUN_TEST(TestGridExplicitTooltipOverridesLongTextFallback);
    DXUI_RUN_TEST(TestGridLongTextFallbackTooltipRequiresClippedText);
    DXUI_RUN_TEST(TestGridRepeatedExplicitTooltipShowsWhenCellTextIsClipped);
    DXUI_RUN_TEST(TestGridMultilineTooltipFollowsPaintedLines);
    DXUI_RUN_TEST(TestGridCopyOfTrimmedMultilineCellsIsExact);
    DXUI_RUN_TEST(TestGridTextLayoutTableStopsAtItsCeilingEvictsTheLeastRecentlyUsedAndHalves);
    DXUI_RUN_TEST(TestGridScrolledSingleLineCaptionOffersTooltip);
    DXUI_RUN_TEST(TestGridFolderViewVisualModeUsesFolderLikeRowHighlights);
    DXUI_RUN_TEST(TestGridInactiveSelectionTextTracksThePaintedGround);
    DXUI_RUN_TEST(TestGridEmptyModelDoesNotHitTestBodyRows);
    DXUI_RUN_TEST(TestGridSetModelNullCancelsActiveColumnResize);
    DXUI_RUN_TEST(TestGridRightClickLeavesAColumnResizeAlone);
    DXUI_RUN_TEST(TestGridRightClickLeavesAVerticalThumbDragAlone);
    DXUI_RUN_TEST(TestGridRightClickLeavesAHorizontalThumbDragAlone);
    DXUI_RUN_TEST(TestGridRightClickLeavesAHeaderPressAlone);
    DXUI_RUN_TEST(TestGridRightClickLeavesAHeaderReorderAlone);
    DXUI_RUN_TEST(TestGridRightClickAloneSelectsItsRowAndAsksForItsMenu);
    DXUI_RUN_TEST(TestGridDragEndsWhenItsLeftReleaseIsLost);
    DXUI_RUN_TEST(TestGridHeaderResizeZoneRequestsHorizontalResizeCursor);
    DXUI_RUN_TEST(TestGridHeaderBusyColumnAloneDoesNotAnimate);
    DXUI_RUN_TEST(TestGridCompactDensityShrinksHeaderAndRowMetrics);
    DXUI_RUN_TEST(TestGridEffectiveRowHeightBypassesDensityScaling);
    DXUI_RUN_TEST(TestGridRowMetricsClampToSegoeVariableBodyLineHeight);
    DXUI_RUN_TEST(TestGridDataPathsEqualTheUncachedImplementationForSeededModels);
    DXUI_RUN_TEST(TestGridDataCachesFillOncePerNotification);
    DXUI_RUN_TEST(TestGridDataPathVerificationCatchesAModelThatDoesNotNotify);
    DXUI_RUN_TEST(TestSelectionModelEpochMovesExactlyWhenTheOrderedSelectionChanges);
    DXUI_RUN_TEST(TestSelectionModelAssignInOrderMatchesTheHashSetMembership);
    DXUI_RUN_TEST(TestGridRowArithmeticMatchesAReferenceWithOneExtentPerItem);
    DXUI_RUN_TEST(TestGridRowWorkDoesNotGrowWithTheRowCount);
}
