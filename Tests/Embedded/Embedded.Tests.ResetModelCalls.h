#pragma once
// A Tree and a Grid ask their model, their delegate and their row availability interface nothing while their host resets its
// interaction state (Specs/UI/UI_ControlsAndLayout.md, "Tree", "Grid"): a detach, the host destroyed, a root replaced and
// ResetInteractionState. Included once from Embedded.Tests.Embedded.cpp after the paint-region tests; uses Check and Hr from
// there. Run alone with `DxUi.EmbeddedTests.exe --test-reset-model-calls` (WARP, no window).
//
// - TestTreeResetAsksNothing, TestGridResetAsksNothing: each control is brought, with motion on, into each of these states: a
//   hovered row at rest, a hover fill in flight, a selection look in flight, a hot scroll bar part, the scroll bar's thumb being
//   dragged, a tooltip shown from a row, the focus inside it with a focused row, and its rows gliding (the Grid, its layout
//   transition on, after a sort; the Tree after a reorder drop). From then on every call into its model,
//   delegate or row availability interface is a fault; each reset runs; the calls made are printed per state and must be 0.
//   The model is not destroyed: the test fails in a plain build, not only under the sanitizer.
#include "Controls/DxUi.LayoutTransition.h"

#include <iostream>
#include <optional>

namespace ResetModelCallTests
{
constexpr UINT kViewWidth  = 640u;
constexpr UINT kViewHeight = 480u;
constexpr size_t kRows     = 200u;

// Every call a model, delegate or availability interface receives; while `forbidden`, each one is also a fault.
struct CallLog
{
    size_t calls           = 0u;
    size_t faults          = 0u;
    bool forbidden         = false;
    const char* firstFault = nullptr;
    void Note(const char* what) noexcept
    {
        ++calls;
        if (! forbidden)
            return;
        ++faults;
        if (! firstFault)
            firstFault = what;
    }
};

class TreeModel final : public DxUi::ITreeModel, public DxUi::ITreeRowAvailability, public DxUi::ITreeDelegate
{
public:
    explicit TreeModel(CallLog& log) noexcept : _log(log)
    {
    }
    TreeModel(const TreeModel&)            = delete;
    TreeModel& operator=(const TreeModel&) = delete;
    TreeModel(TreeModel&&)                 = delete;
    TreeModel& operator=(TreeModel&&)      = delete;
    ~TreeModel() override                  = default;
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        _log.Note("ITreeModel::GetVisibleItemCount");
        return kRows;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        _log.Note("ITreeModel::GetVisibleItem");
        item             = DxUi::TreeItemData{};
        item.id          = 1u + Order(visibleIndex);
        item.text        = L"Row " + std::to_wstring(Order(visibleIndex));
        item.tooltipText = L"Row tooltip";
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        _log.Note("ITreeModel::FindVisibleItemById");
        return itemId >= 1u && itemId <= kRows ? std::optional<size_t>(Place(static_cast<size_t>(itemId - 1u))) : std::nullopt;
    }
    [[nodiscard]] std::shared_ptr<const DxUi::IPreparedTreeAccessibilityRows> CapturePreparedAccessibilityRows() const noexcept override
    {
        _log.Note("ITreeModel::CapturePreparedAccessibilityRows");
        return {};
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstVisibleIndex, size_t maxCount) const noexcept override
    {
        _log.Note("ITreeRowAvailability::GetRowRun");
        return {DxUi::ModelRowState::Ready, (std::min)(maxCount, kRows > firstVisibleIndex ? kRows - firstVisibleIndex : size_t{1u})};
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
        _log.Note("ITreeRowAvailability::RequestRows");
    }
    void OnTreeSelectionChanged(uint64_t) override
    {
        _log.Note("ITreeDelegate::OnTreeSelectionChanged");
    }
    void OnTreeFocusedItemChanged(DxUi::Tree&, std::optional<uint64_t>) override
    {
        _log.Note("ITreeDelegate::OnTreeFocusedItemChanged");
    }
    void OnTreeItemInvoked(uint64_t) override
    {
        _log.Note("ITreeDelegate::OnTreeItemInvoked");
    }
    void OnTreeToggleExpanded(uint64_t, bool) override
    {
        _log.Note("ITreeDelegate::OnTreeToggleExpanded");
    }
    void OnTreeContextMenu(uint64_t, POINT) override
    {
        _log.Note("ITreeDelegate::OnTreeContextMenu");
    }
    void OnTreeReorder(const DxUi::TreeDrop&) override
    {
        _log.Note("ITreeDelegate::OnTreeReorder");
        moved = true; // W5.5: the row moves and the move is published
        if (tree)
            tree->NotifyDataChanged();
    }
    // W5.5: a reorder drop of row 2 after row 10 (rows 3 to 10 move up one).
    bool moved       = false;
    DxUi::Tree* tree = nullptr;
    [[nodiscard]] size_t Order(size_t row) const noexcept
    {
        return ! moved || row < 2u || row > 10u ? row : (row == 10u ? 2u : row + 1u);
    }
    [[nodiscard]] size_t Place(size_t order) const noexcept
    {
        return ! moved || order < 2u || order > 10u ? order : (order == 2u ? 10u : order - 1u);
    }
    void OnTreeSelectionSetChanged(std::span<const uint64_t>) override
    {
        _log.Note("ITreeDelegate::OnTreeSelectionSetChanged");
    }

private:
    CallLog& _log;
};

class GridModel final : public DxUi::IGridModel, public DxUi::IGridRowAvailability, public DxUi::IGridDelegate
{
public:
    explicit GridModel(CallLog& log) noexcept : _log(log)
    {
    }
    GridModel(const GridModel&)            = delete;
    GridModel& operator=(const GridModel&) = delete;
    GridModel(GridModel&&)                 = delete;
    GridModel& operator=(GridModel&&)      = delete;
    ~GridModel() override                  = default;
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        _log.Note("IGridModel::GetRowCount");
        return kRows;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        _log.Note("IGridModel::GetColumnCount");
        return 2u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        _log.Note("IGridModel::GetColumn");
        DxUi::GridColumnDesc desc;
        desc.id       = column == 0u ? L"name" : L"size";
        desc.title    = column == 0u ? L"Name" : L"Size";
        desc.widthDip = 160.0f;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        _log.Note("IGridModel::GetCellData");
        cell             = DxUi::GridCellData{};
        cell.text        = L"Cell " + std::to_wstring(row) + L"," + std::to_wstring(column);
        cell.tooltipText = L"Cell tooltip";
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t) const override
    {
        _log.Note("IGridModel::GetRowStyle");
        return {};
    }
    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        _log.Note("IGridModel::GetGroupCount");
        return 0u;
    }
    [[nodiscard]] DxUi::GridGroupDesc GetGroup(size_t) const override
    {
        _log.Note("IGridModel::GetGroup");
        return {};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        _log.Note("IGridModel::GetStableRowId");
        return 1'000u + Order(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        _log.Note("IGridModel::FindRowByStableId");
        return id >= 1'000u && id < 1'000u + kRows ? std::optional<size_t>(Order(static_cast<size_t>(id - 1'000u))) : std::nullopt;
    }
    // A sort of the rows in view (W5.5): the first 16 rows in reverse order; its own inverse.
    bool reversed = false;
    [[nodiscard]] size_t Order(size_t row) const noexcept
    {
        return reversed && row < 16u ? 15u - row : row;
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstRow, size_t maxCount) const noexcept override
    {
        _log.Note("IGridRowAvailability::GetRowRun");
        return {DxUi::ModelRowState::Ready, (std::min)(maxCount, kRows > firstRow ? kRows - firstRow : size_t{1u})};
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
        _log.Note("IGridRowAvailability::RequestRows");
    }
    void OnGridSortRequested(const DxUi::GridSortSpec&) override
    {
        _log.Note("IGridDelegate::OnGridSortRequested");
    }
    void OnGridSelectionChanged(DxUi::Grid&) override
    {
        _log.Note("IGridDelegate::OnGridSelectionChanged");
    }
    void OnGridSelectionChanged() override
    {
        _log.Note("IGridDelegate::OnGridSelectionChanged");
    }
    void OnGridFocusedRowChanged(DxUi::Grid&, std::optional<uint64_t>) override
    {
        _log.Note("IGridDelegate::OnGridFocusedRowChanged");
    }
    void OnGridCheckboxToggled(DxUi::Grid&, size_t, size_t, bool) override
    {
        _log.Note("IGridDelegate::OnGridCheckboxToggled");
    }
    void OnGridCheckboxToggled(size_t, size_t, bool) override
    {
        _log.Note("IGridDelegate::OnGridCheckboxToggled");
    }
    void OnGridRowActivated(DxUi::Grid&, size_t) override
    {
        _log.Note("IGridDelegate::OnGridRowActivated");
    }
    void OnGridRowActivated(size_t) override
    {
        _log.Note("IGridDelegate::OnGridRowActivated");
    }
    void OnGridContextMenu(DxUi::Grid&, size_t, POINT) override
    {
        _log.Note("IGridDelegate::OnGridContextMenu");
    }
    void OnGridContextMenu(size_t, POINT) override
    {
        _log.Note("IGridDelegate::OnGridContextMenu");
    }
    void OnGridGroupToggled(DxUi::Grid&, uint64_t, bool) override
    {
        _log.Note("IGridDelegate::OnGridGroupToggled");
    }
    void OnGridGroupToggled(uint64_t, bool) override
    {
        _log.Note("IGridDelegate::OnGridGroupToggled");
    }
    [[nodiscard]] wil::com_ptr<ID2D1Bitmap1> GetGridIconBitmap(const DxUi::Grid&, int, float, ID2D1DeviceContext*) override
    {
        _log.Note("IGridDelegate::GetGridIconBitmap");
        return {};
    }

private:
    CallLog& _log;
};

enum class Caller
{
    Detach,      // EmbeddedHost::Detach
    Destroy,     // the EmbeddedHost destroyed (its destructor detaches)
    ReplaceRoot, // ControlHost::SetRoot with another root
    Reset,       // ControlHost::ResetInteractionState
};

[[nodiscard]] inline const char* CallerName(Caller caller) noexcept
{
    switch (caller)
    {
        case Caller::Detach: return "detach";
        case Caller::Destroy: return "host destroyed";
        case Caller::ReplaceRoot: return "root replaced";
        case Caller::Reset: return "ResetInteractionState";
    }
    return "?";
}

enum class State
{
    HoveredAtRest,
    HoverFillInFlight,
    SelectionLookInFlight,
    HotScrollbarPart,
    ThumbDragged,
    RowTooltip,
    FocusedRow,
    RowsGlideInFlight, // W5.5: a subject that glides its rows (the Grid with its layout transition on)
};

[[nodiscard]] inline const char* StateName(State state) noexcept
{
    switch (state)
    {
        case State::HoveredAtRest: return "hovered row at rest";
        case State::HoverFillInFlight: return "hover fill in flight";
        case State::SelectionLookInFlight: return "selection look in flight";
        case State::HotScrollbarPart: return "hot scroll bar part";
        case State::ThumbDragged: return "thumb dragged";
        case State::RowTooltip: return "tooltip from a row";
        case State::FocusedRow: return "focus inside, focused row";
        case State::RowsGlideInFlight: return "rows glide in flight";
    }
    return "?";
}

// An embedded view on WARP with motion on, its clock moved by the test, and a root panel; the host can be destroyed early.
struct Scene
{
    std::optional<DxUi::EmbeddedHost> view;
    uint64_t clockMs  = 5'000u;
    DxUi::Panel* root = nullptr;
    [[nodiscard]] static uint64_t Clock(void* context) noexcept
    {
        return static_cast<const Scene*>(context)->clockMs;
    }
    explicit Scene(ID3D11Device* device)
    {
        view.emplace();
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(device, graphics), "reset model calls graphics");
        Hr(view->Attach(std::move(graphics), DxUi::EmbeddedCallbacks{.context = this, .requestPreparation = nullptr, .nowTickMs = &Clock}),
           "reset model calls view attachment");
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = false;
        Host().SetTheme(theme);
        auto panel = std::make_unique<DxUi::Panel>();
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight)));
        root = panel.get();
        Host().SetRoot(std::move(panel));
    }
    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&)                 = delete;
    Scene& operator=(Scene&&)      = delete;
    ~Scene()                       = default;
    [[nodiscard]] DxUi::ControlHost& Host()
    {
        return view->Controls();
    }
    void Frame()
    {
        Hr(view->Prepare(kViewWidth, kViewHeight), "prepare the reset model calls view");
    }
    // The application's clock moves by `ms`, the view advances to it and paints.
    void Step(uint64_t ms)
    {
        clockMs += ms;
        static_cast<void>(view->AdvanceAnimation(clockMs));
        Frame();
    }
    void Settle()
    {
        for (int step = 0; step < 40; ++step)
            Step(50u);
    }
    void Pointer(DxUi::PointerAction action, D2D1_POINT_2F dip)
    {
        DxUi::PointerEvent event{};
        event.xPixels = std::round(dip.x);
        event.yPixels = std::round(dip.y);
        event.action  = action;
        static_cast<void>(view->DispatchPointer(event));
    }
    void Apply(Caller caller)
    {
        switch (caller)
        {
            case Caller::Detach: view->Detach(); break;
            case Caller::Destroy: view.reset(); break;
            case Caller::ReplaceRoot: Host().SetRoot(std::make_unique<DxUi::Panel>()); break;
            case Caller::Reset: Host().ResetInteractionState(); break;
        }
    }
};

[[nodiscard]] inline D2D1_POINT_2F Center(const D2D1_RECT_F& rect) noexcept
{
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

constexpr D2D1_POINT_2F kOutside{600.0f, 460.0f}; // in the view, outside the control

// Brings the control into `state` through the subject's row point, thumb rectangle and motion probes; false when the state
// could not be reached (the test then fails: a state not reached proves nothing).
template <typename Subject> [[nodiscard]] bool Enter(Scene& scene, Subject& subject, State state)
{
    const auto row = [&](size_t index) { return subject.RowPoint(index); };
    switch (state)
    {
        case State::HoveredAtRest:
            scene.Pointer(DxUi::PointerAction::Move, row(3u));
            scene.Settle();
            return subject.HoveredRow() && subject.FadingHoverRows() == 0u;
        case State::HoverFillInFlight:
            scene.Pointer(DxUi::PointerAction::Move, row(3u));
            scene.Settle();
            scene.Pointer(DxUi::PointerAction::Move, row(4u));
            scene.Step(16u);
            return subject.FadingHoverRows() != 0u;
        case State::SelectionLookInFlight:
            scene.Pointer(DxUi::PointerAction::Move, row(5u));
            scene.Settle();
            scene.Pointer(DxUi::PointerAction::Down, row(5u));
            scene.Pointer(DxUi::PointerAction::Up, row(5u));
            scene.Step(16u);
            return subject.FadingSelectionRows() != 0u;
        case State::HotScrollbarPart:
            scene.Pointer(DxUi::PointerAction::Move, Center(subject.ThumbRect()));
            scene.Settle();
            return subject.ThumbHot();
        case State::ThumbDragged:
        {
            const D2D1_POINT_2F thumb = Center(subject.ThumbRect());
            scene.Pointer(DxUi::PointerAction::Move, thumb);
            scene.Settle();
            scene.Pointer(DxUi::PointerAction::Down, thumb);
            scene.Pointer(DxUi::PointerAction::Move, D2D1::Point2F(thumb.x, thumb.y + 24.0f));
            scene.Step(16u);
            return subject.ThumbDragging() && scene.Host().GetCapturedControl() == subject.control;
        }
        case State::RowTooltip:
            scene.Pointer(DxUi::PointerAction::Move, row(2u));
            for (int step = 0; step < 80 && ! scene.Host().HasTooltip(); ++step)
                scene.Step(50u);
            return scene.Host().HasTooltip();
        case State::FocusedRow:
            scene.Pointer(DxUi::PointerAction::Move, row(6u));
            scene.Pointer(DxUi::PointerAction::Down, row(6u));
            scene.Pointer(DxUi::PointerAction::Up, row(6u));
            scene.Host().SetFocusControl(subject.control, false);
            scene.Pointer(DxUi::PointerAction::Move, kOutside);
            scene.Settle();
            return scene.Host().GetFocusControl() == subject.control && subject.FocusedRow();
        case State::RowsGlideInFlight:
            if constexpr (requires { subject.StartRowsGlide(scene); })
                return subject.StartRowsGlide(scene);
            else
                return false;
    }
    return false;
}

struct TreeSubject
{
    CallLog log;
    TreeModel model{log};
    DxUi::Tree* control                        = nullptr;
    DxUi::ControlHost* host                    = nullptr;
    TreeSubject()                              = default;
    TreeSubject(const TreeSubject&)            = delete;
    TreeSubject& operator=(const TreeSubject&) = delete;
    TreeSubject(TreeSubject&&)                 = delete;
    TreeSubject& operator=(TreeSubject&&)      = delete;
    ~TreeSubject()                             = default;
    void Add(Scene& scene)
    {
        host    = &scene.Host();
        control = scene.root->AddChild<DxUi::Tree>();
        control->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 400.0f));
        control->SetModel(&model);
        control->SetDelegate(&model);
    }
    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t index) const
    {
        const std::optional<D2D1_RECT_F> rect = control->GetVisibleItemHitRect(index);
        Check(rect.has_value(), "the Tree row is in view");
        return D2D1::Point2F(rect->left + 60.0f, (rect->top + rect->bottom) * 0.5f);
    }
    [[nodiscard]] DxUi::TreeScrollbarVisualState Bar() const
    {
        return control->DebugGetScrollbarVisualState(host->GetTheme());
    }
    [[nodiscard]] D2D1_RECT_F ThumbRect() const
    {
        return Bar().verticalThumbRect;
    }
    [[nodiscard]] bool ThumbHot() const
    {
        return Bar().verticalThumbHovered;
    }
    [[nodiscard]] bool ThumbDragging() const
    {
        return Bar().verticalThumbDragging;
    }
    [[nodiscard]] bool HoveredRow() const
    {
        return control->FindVisibleItemAtPoint(RowPoint(3u)).has_value() && host->DebugGetHoveredControl() == control;
    }
    [[nodiscard]] size_t FadingHoverRows() const
    {
        return control->DebugGetFadingHoverRowCount();
    }
    [[nodiscard]] size_t FadingSelectionRows() const
    {
        return control->DebugGetFadingSelectionRowCount();
    }
    [[nodiscard]] bool FocusedRow() const
    {
        return control->GetFocusedItemId().has_value();
    }
    // W5.5: reordering on, row 2 dragged after row 10 (a whole paint of the drag records the rows), the drop published in the
    // delegate, and the glide one frame in.
    [[nodiscard]] bool StartRowsGlide(Scene& scene)
    {
        model.tree = control;
        control->SetReorderEnabled(true);
        const D2D1_POINT_2F press               = RowPoint(2u);
        const std::optional<D2D1_RECT_F> target = control->GetVisibleItemHitRect(10u);
        if (! target)
            return false;
        const D2D1_POINT_2F release = D2D1::Point2F(press.x, target->top + (target->bottom - target->top) * 0.9f);
        scene.Pointer(DxUi::PointerAction::Move, press);
        scene.Pointer(DxUi::PointerAction::Down, press);
        scene.Step(16u);
        scene.Pointer(DxUi::PointerAction::Move, release);
        scene.Step(16u);
        scene.Pointer(DxUi::PointerAction::Up, release);
        scene.Frame();
        scene.Step(16u);
        return DxUi::TreeTransitionAccess::IsReorderGliding(*control);
    }
};

struct GridSubject
{
    CallLog log;
    GridModel model{log};
    DxUi::Grid* control                        = nullptr;
    DxUi::ControlHost* host                    = nullptr;
    GridSubject()                              = default;
    GridSubject(const GridSubject&)            = delete;
    GridSubject& operator=(const GridSubject&) = delete;
    GridSubject(GridSubject&&)                 = delete;
    GridSubject& operator=(GridSubject&&)      = delete;
    ~GridSubject()                             = default;
    void Add(Scene& scene)
    {
        host    = &scene.Host();
        control = scene.root->AddChild<DxUi::Grid>();
        control->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 400.0f));
        control->SetModel(&model);
        control->SetDelegate(&model);
    }
    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t index) const
    {
        const std::optional<D2D1_RECT_F> rect = control->GetVisibleCellRect(index, 0u);
        Check(rect.has_value(), "the Grid row is in view");
        return Center(*rect);
    }
    [[nodiscard]] DxUi::GridScrollbarVisualState Bar() const
    {
        return control->DebugGetScrollbarVisualState(host->GetTheme());
    }
    [[nodiscard]] D2D1_RECT_F ThumbRect() const
    {
        return Bar().verticalThumbRect;
    }
    [[nodiscard]] bool ThumbHot() const
    {
        return Bar().verticalThumbHovered;
    }
    [[nodiscard]] bool ThumbDragging() const
    {
        return Bar().verticalThumbDragging;
    }
    [[nodiscard]] bool HoveredRow() const
    {
        return control->DebugGetHoveredRow().has_value();
    }
    [[nodiscard]] size_t FadingHoverRows() const
    {
        return control->DebugGetFadingHoverRowCount();
    }
    [[nodiscard]] size_t FadingSelectionRows() const
    {
        return control->DebugGetFadingSelectionRowCount();
    }
    [[nodiscard]] bool FocusedRow() const
    {
        return control->GetFocusedRowId().has_value();
    }
    // W5.5: the layout transition on, the rows in view sorted, and the glide one frame in.
    [[nodiscard]] bool StartRowsGlide(Scene& scene)
    {
        control->SetLayoutTransitionEnabled(true);
        scene.view->MarkDirty(); // the record comes from a whole paint
        scene.Step(16u);
        model.reversed = true;
        control->NotifyDataChanged();
        scene.Frame();
        scene.Step(16u);
        return DxUi::GridRowGlideAccess::IsGliding(*control);
    }
};

// Prints every state and reset with the calls it made; returns the failures.
template <typename Subject> [[nodiscard]] inline std::vector<std::string> RunResetAsksNothing(GraphicsFixture& gpu, const char* name)
{
    constexpr std::array<State, 8u> kStates{State::HoveredAtRest,
                                            State::HoverFillInFlight,
                                            State::SelectionLookInFlight,
                                            State::HotScrollbarPart,
                                            State::ThumbDragged,
                                            State::RowTooltip,
                                            State::FocusedRow,
                                            State::RowsGlideInFlight};
    constexpr std::array<Caller, 4u> kCallers{Caller::Detach, Caller::Destroy, Caller::ReplaceRoot, Caller::Reset};
    std::vector<std::string> failures;
    for (const State state : kStates)
        for (const Caller caller : kCallers)
        {
            if constexpr (! requires(Subject& subject, Scene& scene) { subject.StartRowsGlide(scene); })
                if (state == State::RowsGlideInFlight)
                    continue; // a subject that glides no rows
            Subject subject;  // outlives the scene
            Scene scene(gpu.device.get());
            subject.Add(scene);
            scene.Frame();
            scene.Step(16u);
            const bool reached    = Enter(scene, subject, state);
            subject.log.forbidden = true;
            scene.Apply(caller);
            subject.log.forbidden = false;
            std::cout << "  " << name << ", " << StateName(state) << ", " << CallerName(caller) << ": " << subject.log.faults << " calls"
                      << (subject.log.firstFault ? std::string(" (first ") + subject.log.firstFault + ")" : std::string())
                      << (reached ? "" : " [state not reached]") << '\n';
            if (! reached)
                failures.push_back(std::format("{}, {}, {}: the state was not reached", name, StateName(state), CallerName(caller)));
            if (subject.log.faults != 0u)
                failures.push_back(
                    std::format("{}, {}, {}: {} calls, first {}", name, StateName(state), CallerName(caller), subject.log.faults, subject.log.firstFault));
        }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    if (failures.empty())
        std::cout << "PASS a " << name << " asks its model nothing at a detach, a destroyed host, a root replaced or ResetInteractionState\n";
    return failures;
}

[[nodiscard]] inline std::vector<std::string> TestTreeResetAsksNothing(GraphicsFixture& gpu)
{
    return RunResetAsksNothing<TreeSubject>(gpu, "Tree");
}

[[nodiscard]] inline std::vector<std::string> TestGridResetAsksNothing(GraphicsFixture& gpu)
{
    return RunResetAsksNothing<GridSubject>(gpu, "Grid");
}

// Both controls run before the verdict, so a failing run names every state of each that called its model.
inline void RunAll(GraphicsFixture& gpu)
{
    const std::vector<std::string> tree = TestTreeResetAsksNothing(gpu);
    const std::vector<std::string> grid = TestGridResetAsksNothing(gpu);
    Check(tree.empty(), "a Tree asks its model, delegate and row availability nothing while its host resets its interaction state");
    Check(grid.empty(), "a Grid asks its model, delegate and row availability nothing while its host resets its interaction state");
}
} // namespace ResetModelCallTests
