#pragma once
// W10.3 asynchronous rows in the Tree (ITreeRowAvailability) in the Tree suite: a row the model has not got keeps its
// identity and structure, its content is never used, a placeholder stands for it, and the readers of rows treat it as the
// Grid's readers treat a pending row. Included once from DxUi.Tests.Tree.cpp, inside its anonymous namespace, after the
// shared helpers, so it includes nothing itself.

// A visible-row list the test edits directly. Every row's content is filled with "Secret <id>", also for a row that is not
// Ready, so a test can prove that no such text reaches a tooltip, a type-ahead match or UI Automation.
class PendingTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeRowAvailability
{
public:
    struct Row
    {
        uint64_t id               = 0u;
        uint32_t depth            = 0u;
        bool hasChildren          = false;
        bool expanded             = false;
        DxUi::ModelRowState state = DxUi::ModelRowState::Ready;
    };
    struct Request
    {
        size_t first        = 0u;
        size_t count        = 0u;
        uint64_t generation = 0u;
    };
    explicit PendingTreeModel(size_t count, DxUi::ModelRowState state)
    {
        for (size_t index = 0u; index < count; ++index)
            rows.push_back(Row{.id = 100u + index, .state = state});
    }
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        // The first count asked once more rows were read than `replaceAfterReads` runs `replace` (the application's code that
        // assigns another model from inside a model call), once.
        if (replaceAfterReads && reads > replaceAfterReads.value())
        {
            replaceAfterReads.reset();
            replace();
        }
        return rows.size();
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        ++reads;
        const Row& row   = rows.at(visibleIndex);
        item.id          = row.id;
        item.depth       = row.depth;
        item.hasChildren = row.hasChildren;
        item.expanded    = row.expanded;
        item.text        = std::format(L"Secret {}", row.id);
        item.iconText    = L"S";
        item.badgeText   = L"Secret badge";
        item.tooltipText = std::format(L"Secret tooltip {}", row.id);
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        ++runCalls;
        if (maxCount == 0u || first >= rows.size())
            return {DxUi::ModelRowState::Ready, maxCount == 0u ? 0u : 1u};
        size_t count = 1u;
        while (count < maxCount && first + count < rows.size() && rows[first + count].state == rows[first].state)
            ++count;
        return {rows[first].state, count};
    }
    void RequestRows(size_t first, size_t count, uint64_t generation) noexcept override
    {
        requests.push_back({first, count, generation});
    }
    void SetState(size_t first, size_t count, DxUi::ModelRowState state)
    {
        for (size_t index = first; index < first + count && index < rows.size(); ++index)
            rows[index].state = state;
    }
    std::vector<Row> rows;
    std::vector<Request> requests;
    mutable size_t reads    = 0u;
    mutable size_t runCalls = 0u;
    bool gone                = false;   // the test marked the model destroyed: RequestRows then counts into *lateRequests
    uint64_t* lateRequests   = nullptr; // outlives the fixture, so a call during its teardown is seen
    mutable std::optional<size_t> replaceAfterReads;
    std::function<void()> replace;
};

// Forty rows through ITreeModel alone: a model that is not an availability.
class PlainTreeRows final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 40u;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item.id   = visibleIndex + 1u;
        item.text = L"Row";
    }
};

// A Tree of 220 x 300 DIP on a host without a window: its paints draw to no device, which is all the counters need.
struct PendingTreeFixture
{
    explicit PendingTreeFixture(size_t count, DxUi::ModelRowState state = DxUi::ModelRowState::Pending) : model(count, state)
    {
        auto root = std::make_unique<DxUi::Panel>();
        panel     = root.get();
        tree      = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
        tree->SetModel(&model);
        host.SetRoot(std::move(root));
        host.DebugSetAnimationClockForTest(nowMs);
    }
    ~PendingTreeFixture()
    {
        host.DebugSetAnimationClockForTest(std::nullopt);
    }
    PendingTreeFixture(const PendingTreeFixture&)            = delete;
    PendingTreeFixture& operator=(const PendingTreeFixture&) = delete;
    PendingTreeFixture(PendingTreeFixture&&)                 = delete;
    PendingTreeFixture& operator=(PendingTreeFixture&&)      = delete;
    void At(uint64_t ms)
    {
        nowMs = ms;
        host.DebugSetAnimationClockForTest(nowMs);
    }
    PendingTreeModel model;
    DxUi::WindowHost host;
    DxUi::Panel* panel = nullptr;
    DxUi::Tree* tree   = nullptr;
    uint64_t nowMs     = 1'000u;
};

// A model that is not an availability pays nothing: no block, no GetRowRun; an availability allocates the block once, and
// NotifyRowStatesChanged takes only the current generation from the owner thread.
inline void TestTreeAsyncRowsStateAndNotifications()
{
    using namespace DxUi;
    std::cout << std::format("    [W10.3] sizeof(Tree) = {} bytes\n", sizeof(Tree));
    {
        PlainTreeRows plain;
        WindowHost host;
        auto root  = std::make_unique<Panel>();
        auto* tree = root->AddChild<Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
        tree->SetModel(&plain);
        host.SetRoot(std::move(root));
        const Detail::WorkCounterScope work;
        tree->Paint(host);
        Require(! tree->DebugHasRowAvailabilityState(), "a Tree whose model is not an availability allocates no row state");
        Require(work.Delta().lists.treeRowRuns == 0u && work.Delta().lists.treeRowRequests == 0u && work.Delta().lists.treePlaceholderRows == 0u,
                "and its paint makes no availability call");
        Require(! tree->NotifyRowStatesChanged(0u, 1u, tree->GetRowRequestGeneration()), "a notice without an availability is refused");
        tree->SetPendingStateText(L"");
        Require(! tree->DebugHasRowAvailabilityState(), "an empty pending-state text allocates nothing");
        tree->SetPendingStateText(L"Chargement");
        Require(tree->DebugHasRowAvailabilityState(), "a pending-state text keeps the block");
        tree->SetPendingStateText(L"");
        Require(! tree->DebugHasRowAvailabilityState(), "clearing it releases the block");
    }

    PendingTreeFixture fixture(10u);
    Require(fixture.tree->DebugHasRowAvailabilityState(), "an availability model allocates the row state");
    const uint64_t generation = fixture.tree->GetRowRequestGeneration();
    {
        const Detail::WorkCounterScope work;
        Require(! fixture.tree->NotifyRowStatesChanged(0u, 1u, generation + 1u), "another generation is refused");
        Require(fixture.tree->NotifyRowStatesChanged(0u, 1u, generation), "the current generation is taken");
        Require(work.Delta().lists.treeStaleArrivals == 1u && work.Delta().lists.treeRowArrivals == 1u, "both are counted");
        Require(fixture.model.reads == 0u, "a notice reads no row");
    }
    {
        bool accepted = true;
        DWORD error   = 0u;
        std::thread other([&]
        {
            accepted = fixture.tree->NotifyRowStatesChanged(0u, 1u, generation);
            error    = GetLastError();
        });
        other.join();
        Require(! accepted && error == ERROR_INVALID_THREAD_ID, "a notice from another thread is refused");
    }
    fixture.tree->NotifyDataChanged();
    Require(fixture.tree->GetRowRequestGeneration() != generation, "a published change moves the generation");
    Require(! fixture.tree->NotifyRowStatesChanged(0u, 1u, generation), "and the old generation's notice is stale");
    fixture.tree->SetModel(nullptr);
    Require(! fixture.tree->DebugHasRowAvailabilityState(), "a model that is not an availability releases the block");
}

// Paint: a pending row's content is never used, one GetRowRun covers a viewport of one state, one want is sent, and the
// placeholders wait for the 150 ms grace, then pulse in 50 ms steps until no pending row is in view.
inline void TestTreePendingRowsPaintPlaceholdersAndPulse()
{
    using namespace DxUi;
    PendingTreeFixture fixture(100u);
    const size_t rowsInView = [&]
    {
        const std::optional<D2D1_RECT_F> top0 = fixture.tree->GetVisibleItemHitRect(0u);
        Require(top0.has_value(), "the first row is on screen");
        return static_cast<size_t>(std::ceil(296.0 / (top0->bottom - top0->top)));
    }();
    {
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        const auto lists = work.Delta().lists;
        Require(lists.treeRowContentReads == 0u, "no pending row's content is used");
        Require(lists.treeRowRuns == 1u && fixture.model.runCalls == 1u,
                std::format("a viewport of pending rows is one GetRowRun ({})", lists.treeRowRuns).c_str());
        Require(lists.treePlaceholderRows == 0u, "within the grace no placeholder is drawn");
        Require(fixture.model.requests.size() == 1u && fixture.model.requests[0].first == 0u && fixture.model.requests[0].count >= rowsInView &&
                    fixture.model.requests[0].generation == fixture.tree->GetRowRequestGeneration(),
                "the rows in view are asked once, with the current generation");
    }
    fixture.tree->Paint(fixture.host);
    Require(fixture.model.requests.size() == 1u, "a repaint of the same view asks nothing again");
    fixture.At(1'150u);
    {
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.host.DebugAnimationTickForTest(1'150u));
        Require(work.Delta().frame.tickCalls >= 1u, "the schedule ticks the Tree at the end of the grace");
        fixture.tree->Paint(fixture.host);
        const auto lists = work.Delta().lists;
        Require(lists.treePlaceholderRows >= rowsInView - 1u && lists.treePlaceholderRows <= rowsInView + 1u,
                std::format("past the grace every pending row in view draws its placeholder ({} drawn)", lists.treePlaceholderRows).c_str());
        Require(lists.treeRowContentReads == 0u, "and still no content is used");
    }
    // The pulse: 20 steps a second, each one tick and one repaint of the placeholders, no model call; no tick between two steps
    // (a frame halfway is offered and not taken).
    size_t steps = 0u, ticksBetween = 0u;
    for (uint64_t at = 1'200u; at <= 3'150u; at += 50u)
    {
        {
            fixture.At(at - 25u);
            const Detail::WorkCounterScope between;
            static_cast<void>(fixture.host.DebugAnimationTickForTest(at - 25u));
            ticksBetween += between.Delta().frame.tickCalls;
        }
        fixture.At(at);
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
        const auto delta = work.Delta();
        Require(delta.lists.treeRowRuns == 0u && delta.lists.treeRowRequests == 0u, "a pulse tick asks the model nothing");
        steps += delta.frame.tickCalls >= 1u ? 1u : 0u;
        fixture.tree->Paint(fixture.host);
    }
    Require(steps == 40u, std::format("40 pulse steps in 2,000 ms ({})", steps).c_str());
    Require(ticksBetween == 0u, std::format("and no tick between two steps ({})", ticksBetween).c_str());

    // Every row arrives: the placeholders go, and the pulse asks no more ticks.
    fixture.model.SetState(0u, 100u, ModelRowState::Ready);
    Require(fixture.tree->NotifyRowStatesChanged(0u, 100u, fixture.tree->GetRowRequestGeneration()), "the arrival is taken");
    {
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        Require(work.Delta().lists.treePlaceholderRows == 0u && work.Delta().lists.treeRowContentReads >= rowsInView - 1u,
                "the arrived rows draw their content");
    }
    {
        // The step the last pulsing paint asked is already in the schedule (the schedule withdraws no deadline; an early wake is
        // harmless): it may wake the Tree once, which then repaints nothing and asks nothing more.
        const Detail::WorkCounterScope work;
        fixture.At(3'200u);
        static_cast<void>(fixture.host.DebugAnimationTickForTest(3'200u));
        Require(work.Delta().frame.tickCalls <= 1u, "at most the step already asked wakes the Tree");
        Require(work.Delta().lists.treeRowRuns == 0u && work.Delta().lists.treeRowRequests == 0u, "and it asks the model nothing");
    }
    {
        const Detail::WorkCounterScope work;
        for (uint64_t at = 3'250u; at <= 5'250u; at += 50u)
        {
            fixture.At(at);
            static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
        }
        Require(work.Delta().frame.tickCalls == 0u, std::format("no pending row in view: no tick ({})", work.Delta().frame.tickCalls).c_str());
    }
}

// The other readers: a pending row is hit, focused, selected and navigated by its identity; hovering it shows no tooltip;
// type-ahead skips it unread; its layout metrics have no icon and no badge.
inline void TestTreePendingRowsOtherReaders()
{
    using namespace DxUi;
    PendingTreeFixture fixture(10u, ModelRowState::Ready);
    fixture.model.SetState(1u, 4u, ModelRowState::Pending);
    fixture.model.SetState(5u, 1u, ModelRowState::Failed);
    fixture.host.SetFocusControl(fixture.tree);
    const std::optional<D2D1_RECT_F> rect1 = fixture.tree->GetVisibleItemHitRect(1u);
    Require(rect1.has_value(), "the pending row has a place");
    const D2D1_POINT_2F inRow1 = D2D1::Point2F(rect1->left + 60.0f, (rect1->top + rect1->bottom) * 0.5f);
    Require(fixture.tree->FindVisibleItemAtPoint(inRow1) == std::optional<size_t>(1u), "hit testing finds the pending row");
    {
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.tree->OnMouseMove(fixture.host, inRow1, 0u));
        Require(! fixture.host.HasTooltip(), "hovering a pending row shows no tooltip");
        Require(work.Delta().lists.treeRowContentReads == 0u, "and uses no content of it");
    }
    {
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.tree->OnMouseDown(fixture.host, inRow1, false, 0u));
        static_cast<void>(fixture.tree->OnMouseUp(fixture.host, inRow1, false, 0u));
        Require(fixture.tree->GetSelectedItemId() == 101u && fixture.tree->GetFocusedItemId() == 101u, "a press selects and focuses the pending row");
        Require(work.Delta().lists.treeRowContentReads == 0u, "by its identity alone");
    }
    Require(fixture.tree->OnKeyDown(fixture.host, VK_DOWN, 0u) && fixture.tree->GetFocusedItemId() == 102u, "Down moves over pending rows");
    const TreeItemLayoutMetrics pendingLayout = fixture.tree->GetItemLayoutMetrics(fixture.host, 2u);
    const TreeItemLayoutMetrics readyLayout   = fixture.tree->GetItemLayoutMetrics(fixture.host, 0u);
    Require(readyLayout.hasIcon && readyLayout.hasBadge, "a ready row lays out its icon and badge");
    Require(! pendingLayout.hasIcon && ! pendingLayout.hasBadge, "a pending row lays out neither");
    {
        // Type-ahead from the focused row 2: rows 3 and 4 (pending) and 5 (failed) are skipped unread; row 6 matches.
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.tree->OnChar(fixture.host, L's', 0u));
        Require(fixture.tree->GetFocusedItemId() == 106u,
                std::format("type-ahead skips the rows that are not ready (focus {})", fixture.tree->GetFocusedItemId().value_or(0u)).c_str());
        Require(work.Delta().lists.treeRowContentReads == 1u, "and reads the text of the matching ready row alone");
    }
}

// Expanding row 0 publishes one pending child row of the model's own (id 900); the children (901 to 903) replace it later.
class ExpandingPendingTreeDelegate final : public DxUi::ITreeDelegate
{
public:
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        if (itemId != 100u || ! expanded || ! fixture)
            return;
        auto& rows       = fixture->model.rows;
        rows[0].expanded = true;
        rows.insert(rows.begin() + 1, PendingTreeModel::Row{.id = 900u, .depth = 1u, .state = DxUi::ModelRowState::Pending});
        ++expansions;
        fixture->tree->NotifyDataChanged();
    }
    PendingTreeFixture* fixture = nullptr;
    size_t expansions           = 0u;
};

inline void TestTreeExpandWithPendingChildren()
{
    using namespace DxUi;
    PendingTreeFixture fixture(40u, ModelRowState::Ready);
    fixture.model.rows[0].hasChildren = true;
    ExpandingPendingTreeDelegate delegate;
    delegate.fixture = &fixture;
    fixture.tree->SetDelegate(&delegate);
    fixture.tree->NotifyDataChanged();
    fixture.tree->Paint(fixture.host);
    Require(fixture.model.requests.empty(), "a Tree of ready rows asks for nothing");

    Require(fixture.tree->RequestExpandedState(0u, true) && delegate.expansions == 1u, "the expand reaches the model");
    Require(fixture.model.rows.size() == 41u && fixture.model.rows[1].id == 900u, "the model published its pending child");
    const auto asksRow1 = [&]
    {
        return std::ranges::count_if(fixture.model.requests, [&](const PendingTreeModel::Request& request) {
            return request.first <= 1u && request.first + request.count > 1u && request.generation == fixture.tree->GetRowRequestGeneration();
        });
    };
    // The rows' glide lands first (the clock is frozen otherwise), then two paints of the expanded rows.
    for (uint64_t at = 1'050u; at <= 2'000u; at += 50u)
    {
        fixture.At(at);
        static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
    }
    fixture.tree->Paint(fixture.host);
    fixture.tree->Paint(fixture.host);
    Require(asksRow1() == 1, std::format("the Tree asks for the pending child once ({} wants)", fixture.model.requests.size()).c_str());
    fixture.At(2'200u);
    static_cast<void>(fixture.host.DebugAnimationTickForTest(2'200u));
    {
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        Require(work.Delta().lists.treePlaceholderRows == 1u,
                std::format("the pending child draws one placeholder ({})", work.Delta().lists.treePlaceholderRows).c_str());
    }

    // The focus, the selection and the first row in view, all below the pending child.
    const std::optional<D2D1_RECT_F> top0 = fixture.tree->GetVisibleItemHitRect(0u);
    const std::optional<D2D1_RECT_F> top1 = fixture.tree->GetVisibleItemHitRect(1u);
    Require(top0.has_value() && top1.has_value(), "the first rows are in view");
    fixture.tree->SetSelectedItemId(110u);
    fixture.tree->SetFocusedItemId(110u);
    fixture.tree->DebugSetVerticalScrollOffset(5.0 * (top1->top - top0->top));
    fixture.tree->Paint(fixture.host);
    const uint64_t firstIdBefore = fixture.model.rows[fixture.tree->GetFirstVisibleItemIndex()].id;

    // The children arrive: the model replaces its pending row with three ready ones and publishes the change.
    auto& rows = fixture.model.rows;
    rows.erase(rows.begin() + 1);
    for (uint64_t child = 0u; child < 3u; ++child)
        rows.insert(rows.begin() + 1 + static_cast<ptrdiff_t>(child), PendingTreeModel::Row{.id = 901u + child, .depth = 1u});
    fixture.tree->NotifyDataChanged();
    fixture.tree->Paint(fixture.host);
    Require(fixture.tree->GetSelectedItemId() == 110u && fixture.tree->GetFocusedItemId() == 110u, "focus and selection stay on their item");
    Require(fixture.model.rows[fixture.tree->GetFirstVisibleItemIndex()].id == firstIdBefore, "the first row in view stays in view");
    {
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        Require(work.Delta().lists.treePlaceholderRows == 0u, "no placeholder is left");
    }
}

// The application replaces the model from inside the model call of the scroll edge fade (the count asked after the rows are
// read), with the background drawn and the fade on: the paint stops there. No state of the old model is used after it, and the
// new model receives no want computed from the old one's rows; its own paint asks it with its own generation.
inline void TestTreeModelReplacedDuringPaint()
{
    using namespace DxUi;
    const auto replaceDuringPaint = [](PendingTreeFixture& fixture, ITreeModel* next)
    {
        size_t readsAt = 0u, runsAt = 0u;
        fixture.model.replaceAfterReads = 0u;
        fixture.model.replace           = [&]
        {
            readsAt = fixture.model.reads;
            runsAt  = fixture.model.runCalls;
            fixture.tree->SetModel(next);
        };
        fixture.tree->Paint(fixture.host);
        Require(! fixture.model.replaceAfterReads.has_value(), "the model is replaced during the paint, after its rows");
        Require(fixture.model.reads == readsAt && fixture.model.runCalls == runsAt && fixture.model.requests.empty(),
                "the old model is not used after its replacement");
    };
    {
        PendingTreeFixture fixture(100u);
        replaceDuringPaint(fixture, nullptr);
        Require(! fixture.tree->DebugHasRowAvailabilityState(), "no model: the row state is gone");
    }
    {
        PendingTreeFixture fixture(100u);
        PlainTreeRows plain;
        replaceDuringPaint(fixture, &plain);
        Require(! fixture.tree->DebugHasRowAvailabilityState(), "a model that is not an availability: the row state is gone");
        fixture.tree->Paint(fixture.host);
    }
    {
        PendingTreeFixture fixture(100u);
        PendingTreeModel next(100u, ModelRowState::Pending);
        replaceDuringPaint(fixture, &next);
        Require(next.requests.empty(), std::format("the new model receives no want from the old one's paint ({})", next.requests.size()).c_str());
        fixture.tree->Paint(fixture.host);
        Require(next.requests.size() == 1u && next.requests[0].generation == fixture.tree->GetRowRequestGeneration(),
                "its own paint asks it once, with the current generation");
    }
}

// Expands or collapses a row in place: the model publishes no new row.
class ExpandInPlaceTreeDelegate final : public DxUi::ITreeDelegate
{
public:
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        for (PendingTreeModel::Row& row : fixture->model.rows)
            if (row.id == itemId)
                row.expanded = expanded;
        fixture->tree->NotifyDataChanged();
    }
    PendingTreeFixture* fixture = nullptr;
};

// A chevron that turns on a row that is not ready asks for ticks until its turn ends, as on a ready row: a failed row with
// children expanded without new rows, and a pending row during its grace (whose own tick comes at 150 ms, after the window
// checked here).
inline void TestTreeChevronTurnsOnRowsNotReady()
{
    using namespace DxUi;
    for (const ModelRowState state : {ModelRowState::Ready, ModelRowState::Failed, ModelRowState::Pending})
    {
        PendingTreeFixture fixture(10u, ModelRowState::Ready);
        fixture.model.rows[0].hasChildren = true;
        fixture.model.SetState(0u, 1u, state);
        ExpandInPlaceTreeDelegate delegate;
        delegate.fixture = &fixture;
        fixture.tree->SetDelegate(&delegate);
        fixture.tree->Paint(fixture.host);
        Require(fixture.tree->RequestExpandedState(0u, true) && fixture.model.rows[0].expanded, "the row expands in place");
        fixture.tree->Paint(fixture.host);
        uint64_t lateTicks = 0u;
        for (uint64_t at = 1'016u; at <= 1'144u; at += 16u)
        {
            fixture.At(at);
            const Detail::WorkCounterScope work;
            static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
            if (at >= 1'096u)
                lateTicks += work.Delta().frame.tickCalls;
            fixture.tree->Paint(fixture.host);
        }
        Require(lateTicks >= 3u,
                std::format("the chevron of a {} row keeps its ticks while it turns ({} ticks from 96 to 144 ms)",
                            state == ModelRowState::Ready    ? "ready"
                            : state == ModelRowState::Failed ? "failed"
                                                             : "pending",
                            lateTicks)
                    .c_str());
    }
}

// Three cases of the wants and the pulse: a hidden Tree sends one empty want; a model switch drops the old model's want unsent
// (the old model hears nothing more); under reduced motion the bars are drawn, steady, and ask for no tick.
inline void TestTreePendingRowsHiddenSwitchedAndReducedMotion()
{
    using namespace DxUi;
    {
        PendingTreeFixture fixture(100u);
        fixture.tree->Paint(fixture.host);
        Require(fixture.model.requests.size() == 1u && fixture.model.requests[0].count != 0u, "the shown Tree asks for its rows");
        fixture.tree->SetVisible(false);
        Require(fixture.model.requests.size() == 2u && fixture.model.requests[1].count == 0u &&
                    fixture.model.requests[1].generation == fixture.tree->GetRowRequestGeneration(),
                std::format("hidden, it sends one empty want ({} wants)", fixture.model.requests.size()).c_str());
        fixture.tree->SetVisible(true);
        fixture.tree->Paint(fixture.host);
        Require(fixture.model.requests.size() == 3u && fixture.model.requests[2].count != 0u, "shown again, its next paint asks again");
    }
    {
        PendingTreeFixture fixture(100u);
        fixture.tree->Paint(fixture.host);
        Require(fixture.model.requests.size() == 1u, "the first model is asked");
        PendingTreeModel next(100u, ModelRowState::Pending);
        fixture.tree->SetModel(&next);
        fixture.tree->SetVisible(false);
        Require(fixture.model.requests.size() == 1u, "a model switch sends the old model nothing, not even an empty want");
        Require(next.requests.empty(), "and the new model has no want to cancel");
    }
    {
        PendingTreeFixture fixture(100u);
        ThemePalette theme  = fixture.host.GetTheme();
        theme.reducedMotion = true;
        fixture.host.SetTheme(theme);
        fixture.tree->Paint(fixture.host);
        fixture.At(1'150u);
        static_cast<void>(fixture.host.DebugAnimationTickForTest(1'150u));
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        Require(work.Delta().lists.treePlaceholderRows > 0u, "under reduced motion the bars are drawn past the grace");
        for (uint64_t at = 1'166u; at <= 1'500u; at += 16u)
        {
            fixture.At(at);
            static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
            fixture.tree->Paint(fixture.host);
        }
        Require(work.Delta().frame.tickCalls == 0u, std::format("and they pulse not: no tick ({})", work.Delta().frame.tickCalls).c_str());
    }
}

// Only a hidden Tree sends the empty want; a Tree removed from its host, moved to another host or torn down with it calls nothing
// on its model, forgets its want locally and asks again for the rows in view once it is put back in a host and painted.
inline void TestTreeRemovalAndTeardownCallNothingOnTheModel()
{
    using namespace DxUi;
    {
        PendingTreeFixture fixture(100u);
        fixture.tree->Paint(fixture.host);
        Require(fixture.model.requests.size() == 1u, "the shown Tree asks once");
        std::unique_ptr<Control> taken = fixture.panel->TakeChild(0u);
        Require(taken.get() == fixture.tree, "the Tree is taken out of its host");
        Require(fixture.model.requests.size() == 1u, "removed from its host, the Tree calls nothing on its model");
        fixture.host.SetRoot(std::move(taken));
        fixture.tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f)); // a root takes the size of its host: this one has no window
        fixture.tree->Paint(fixture.host);
        Require(fixture.model.requests.size() == 2u && fixture.model.requests[1].count != 0u &&
                    fixture.model.requests[1].generation == fixture.tree->GetRowRequestGeneration(),
                std::format("attached again and painted, the Tree asks once more for the rows in view ({} wants)", fixture.model.requests.size()).c_str());
    }
    {
        uint64_t late = 0u;
        {
            PendingTreeFixture fixture(100u);
            fixture.model.lateRequests = &late;
            fixture.tree->Paint(fixture.host);
            Require(fixture.model.requests.size() == 1u, "the shown Tree asks once");
            fixture.model.gone = true;
            fixture.host.Detach();
            Require(fixture.model.requests.size() == 1u && late == 0u, "the host's Detach calls nothing on the model");
        }
        Require(late == 0u, "the host's destruction calls nothing on the model");
    }
    {
        uint64_t late = 0u;
        {
            PendingTreeFixture fixture(100u);
            fixture.model.lateRequests = &late;
            fixture.tree->Paint(fixture.host);
            fixture.model.gone = true;
        }
        Require(late == 0u, "a host destroyed with a request outstanding calls nothing on the model");
    }
}

// A hovered row's tooltip does not outlive the row's content: a notice whose range holds the hovered row begins the tooltip's
// hide, one whose range does not leaves the tooltip alone; a row that becomes ready again shows its tooltip at the next move.
// On a shown, non-activating window, whose host ticks its tooltip, at a frozen clock.
inline void TestTreeTooltipEndsWhenItsRowLeavesReady()
{
    using namespace DxUi;
    PendingTreeModel model(10u, ModelRowState::Ready);
    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
    tree->SetModel(&model);
    window.Host().SetRoot(std::move(root));
    uint64_t nowMs = 1'000u;
    window.Host().DebugSetAnimationClockForTest(nowMs);
    const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto& host            = window.Host();
    const auto pointInRow = [&](size_t row, float dx)
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(row);
        Require(rect.has_value(), "the row is in view");
        return D2D1::Point2F(rect->left + 60.0f + dx, (rect->top + rect->bottom) * 0.5f);
    };
    const auto advance = [&](uint64_t ms)
    {
        nowMs += ms;
        host.DebugSetAnimationClockForTest(nowMs);
        static_cast<void>(host.DebugAnimationTickForTest(nowMs));
    };
    static_cast<void>(tree->OnMouseMove(host, pointInRow(3u, 0.0f), 0u));
    Require(host.HasTooltip() && host.GetTooltipText() == L"Secret tooltip 103", "the ready hovered row shows its tooltip");

    model.SetState(4u, 2u, ModelRowState::Pending);
    const size_t reads = model.reads;
    model.runCalls     = 0u;
    Require(tree->NotifyRowStatesChanged(4u, 2u, tree->GetRowRequestGeneration()), "rows 4 and 5 go back to pending");
    Require(model.reads == reads && model.runCalls == 0u, "the notice reads nothing from the model");
    advance(300u);
    Require(host.HasTooltip() && host.GetTooltipText() == L"Secret tooltip 103", "a notice that does not hold the hovered row keeps its tooltip");

    model.SetState(3u, 1u, ModelRowState::Failed);
    Require(tree->NotifyRowStatesChanged(2u, 2u, tree->GetRowRequestGeneration()), "rows 2 and 3 change state");
    Require(model.reads == reads && model.runCalls == 0u, "the notice reads nothing from the model");
    advance(300u);
    Require(! host.HasTooltip(), "the tooltip of a hovered row that left Ready hides");

    model.SetState(3u, 1u, ModelRowState::Ready);
    Require(tree->NotifyRowStatesChanged(3u, 1u, tree->GetRowRequestGeneration()), "row 3 is ready again");
    advance(300u);
    Require(! host.HasTooltip(), "a row that becomes ready under the resting pointer pops nothing up");
    static_cast<void>(tree->OnMouseMove(host, pointInRow(3u, 2.0f), 0u));
    Require(host.HasTooltip() && host.GetTooltipText() == L"Secret tooltip 103", "the next pointer move shows the tooltip");
}

inline void RunTreeAsyncRowsTests()
{
    DXUI_RUN_TEST(TestTreeTooltipEndsWhenItsRowLeavesReady);
    DXUI_RUN_TEST(TestTreeRemovalAndTeardownCallNothingOnTheModel);
    DXUI_RUN_TEST(TestTreePendingRowsHiddenSwitchedAndReducedMotion);
    DXUI_RUN_TEST(TestTreeChevronTurnsOnRowsNotReady);
    DXUI_RUN_TEST(TestTreeModelReplacedDuringPaint);
    DXUI_RUN_TEST(TestTreeExpandWithPendingChildren);
    DXUI_RUN_TEST(TestTreePendingRowsOtherReaders);
    DXUI_RUN_TEST(TestTreeAsyncRowsStateAndNotifications);
    DXUI_RUN_TEST(TestTreePendingRowsPaintPlaceholdersAndPulse);
}
