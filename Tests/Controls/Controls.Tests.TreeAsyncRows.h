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
        if (! decorations)
            return;
        item.iconText    = L"S";
        item.badgeText   = L"Secret badge";
        item.tooltipText = std::format(L"Secret tooltip {}", row.id);
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        ++runCalls;
        if (maxCount == 0u || first >= rows.size())
            return {DxUi::ModelRowState::Ready, maxCount == 0u ? 0u : 1u};
        if (overReport)
            return {rows[first].state, overReport.value()};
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
    bool gone               = false;   // the test marked the model destroyed: RequestRows then counts into *lateRequests
    uint64_t* lateRequests  = nullptr; // outlives the fixture, so a call during its teardown is seen
    mutable std::optional<size_t> replaceAfterReads;
    std::function<void()> replace;
    std::optional<size_t> overReport; // the count every run answers, whatever was asked (a model in breach)
    bool decorations = true;          // false: the rows have their text alone (no icon, badge or tooltip)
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
        // A guard, not a proof: no code on the press path counts a content read today (the counter covers paint, tooltip and
        // type-ahead), so this fails only if a press starts to go through one of those. It would prove that a press uses the
        // identity alone if the counter also covered the press path, or if ITreeModel gave a row's content in a call of its
        // own, apart from the identity GetVisibleItem returns with it, for the model here to count.
        Require(work.Delta().lists.treeRowContentReads == 0u, "guard: a press goes through no counted read of the pending row's content");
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

// Expanding row 0 publishes the model's own pending child rows (one: id 900); the children (901 to 903) replace it later.
class ExpandingPendingTreeDelegate final : public DxUi::ITreeDelegate
{
public:
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        if (itemId != 100u || ! expanded || ! fixture)
            return;
        auto& rows       = fixture->model.rows;
        rows[0].expanded = true;
        for (size_t child = 0u; child < children; ++child)
            rows.insert(rows.begin() + 1, PendingTreeModel::Row{.id = 900u + child, .depth = 1u, .state = DxUi::ModelRowState::Pending});
        ++expansions;
        fixture->tree->NotifyDataChanged();
    }
    PendingTreeFixture* fixture = nullptr;
    size_t expansions           = 0u;
    size_t children             = 1u;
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
        MarkPaintedForTest(*fixture.tree); // W5.4: the windowless host paints nothing; the expand below follows a first paint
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

// W10.3 (decided on 18 December 2026, "Yes, show the text"): the ink of a capture in a rectangle (DIPs): the pixels farther from
// `fill` than half of `ink`'s distance, their bounds in pixels, and the pixel farthest from the fill.
struct TreeTextInk
{
    size_t count  = 0u;
    LONG leftPx   = LONG_MAX;
    LONG rightPx  = -1;
    LONG topPx    = LONG_MAX;
    LONG bottomPx = -1;
    std::array<int, 3> farthest{};
    int farthestDistance = 0;
};

inline std::array<int, 3> TreeCapturePixel(const DxUi::WindowHostBitmapCapture& image, float xDip, float yDip, float scale)
{
    const size_t x      = static_cast<size_t>(std::floor(xDip * scale));
    const size_t y      = static_cast<size_t>(std::floor(yDip * scale));
    const size_t offset = (y * image.widthPx + x) * 4u;
    return {image.bgraPixels[offset + 2u], image.bgraPixels[offset + 1u], image.bgraPixels[offset]};
}

inline int TreeColourDistance(const std::array<int, 3>& a, const std::array<int, 3>& b) noexcept
{
    return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
}

inline std::array<int, 3> TreeColourBytes(const D2D1_COLOR_F& colour) noexcept
{
    const auto byte = [](float value) noexcept { return static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
    return {byte(colour.r), byte(colour.g), byte(colour.b)};
}

inline TreeTextInk ScanTreeTextInk(
    const DxUi::WindowHostBitmapCapture& image, const D2D1_RECT_F& rectDip, float scale, const std::array<int, 3>& fill, const std::array<int, 3>& ink)
{
    TreeTextInk found;
    const int threshold = (std::max)(24, TreeColourDistance(fill, ink) / 2);
    const LONG left     = (std::max)(0L, static_cast<LONG>(std::floor(rectDip.left * scale)));
    const LONG top      = (std::max)(0L, static_cast<LONG>(std::floor(rectDip.top * scale)));
    const LONG right    = (std::min)(static_cast<LONG>(image.widthPx), static_cast<LONG>(std::ceil(rectDip.right * scale)));
    const LONG bottom   = (std::min)(static_cast<LONG>(image.heightPx), static_cast<LONG>(std::ceil(rectDip.bottom * scale)));
    for (LONG y = top; y < bottom; ++y)
        for (LONG x = left; x < right; ++x)
        {
            const size_t offset            = (static_cast<size_t>(y) * image.widthPx + static_cast<size_t>(x)) * 4u;
            const std::array<int, 3> pixel = {image.bgraPixels[offset + 2u], image.bgraPixels[offset + 1u], image.bgraPixels[offset]};
            const int distance             = TreeColourDistance(pixel, fill);
            if (distance > found.farthestDistance)
            {
                found.farthestDistance = distance;
                found.farthest         = pixel;
            }
            if (distance < threshold)
                continue;
            ++found.count;
            found.leftPx   = (std::min)(found.leftPx, x - left);
            found.rightPx  = (std::max)(found.rightPx, x - left);
            found.topPx    = (std::min)(found.topPx, y - top);
            found.bottomPx = (std::max)(found.bottomPx, y - top);
        }
    return found;
}

// Pixels, in the light, dark and high-contrast themes and right to left: a failed row holds its failed text ("Unavailable") at
// the label's place, from the leading edge, in the colour of ResolveFailedRowTextColor, from the first paint (no grace) and with
// no pill; a pending row within its grace holds no ink; a custom text is the one drawn, in the label's font (the glyphs of a
// ready row with that text); a text too long ends inside the text rectangle. Rows: 0 ready, 1 pending, 2 failed, 3 failed and
// selected, 4 failed and hovered, 5 ready.
inline void TestTreeFailedRowDrawsItsText()
{
    using namespace DxUi;
    struct Case
    {
        int look = 0; // 0 light, 1 dark, 2 high contrast
        bool rtl = false;
    };
    const std::array cases{Case{0, false}, Case{1, false}, Case{2, false}, Case{0, true}};
    const bool ran = RegionFrameProbe::RunOnProbeThread([&]
    {
        for (const Case& test : cases)
        {
            const std::string name = std::format("{}{}",
                                                 test.look == 0   ? "light"
                                                 : test.look == 1 ? "dark"
                                                                  : "high contrast",
                                                 test.rtl ? " right to left" : "");
            PendingTreeModel model(10u, ModelRowState::Ready);
            model.decorations = false;
            model.SetState(1u, 1u, ModelRowState::Pending);
            model.SetState(2u, 3u, ModelRowState::Failed);
            AttachedHostWindow window;
            auto root  = std::make_unique<Panel>();
            auto* tree = root->AddChild<Tree>();
            tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 220.0f));
            if (test.rtl)
                tree->SetFlowDirection(FlowDirection::RightToLeft);
            tree->SetModel(&model);
            ThemePalette theme = MakeDefaultThemePalette(test.look == 1);
            if (test.look == 2)
            {
                ThemeColors colors{.sizeBytes = sizeof(ThemeColors)};
                colors.backgroundArgb          = 0xFF202020u;
                colors.textArgb                = 0xFFFFFFFFu;
                colors.selectionBackgroundArgb = 0xFF8EE3F0u;
                colors.selectionTextArgb       = 0xFF263B50u;
                colors.accentArgb              = 0xFF0078D4u;
                colors.darkMode                = TRUE;
                colors.darkBase                = TRUE;
                colors.highContrast            = TRUE;
                theme                          = MakeThemePalette(colors);
            }
            theme.reducedMotion = true; // hover and selection land at once
            window.Host().SetTheme(theme);
            window.Host().SetRoot(std::move(root));
            window.Host().DebugSetAnimationClockForTest(1'000u);
            const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
            const float scale       = window.Host().GetDpi() / 96.0f;
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(
                        window.Hwnd(), SIZE{static_cast<LONG>(std::lround(260.0f * scale)), static_cast<LONG>(std::lround(240.0f * scale))}),
                    "the failed-row window shows off-screen without activation");
            tree->SetSelectedItemId(103u);
            const std::optional<D2D1_RECT_F> hoveredRow = tree->GetVisibleItemHitRect(4u);
            Require(hoveredRow.has_value(), "row 4 is in view");
            static_cast<void>(tree->OnMouseMove(
                window.Host(), D2D1::Point2F((hoveredRow->left + hoveredRow->right) * 0.5f, (hoveredRow->top + hoveredRow->bottom) * 0.5f), 0u));

            DxUi::WindowHostBitmapCapture first;
            Require(window.Host().DebugCaptureBitmap(first), "the first frame paints");
            const float tolerance = 1.5f / scale + 0.5f;
            // The row's fill: a point of the row above its glyphs, at the trailing end of its text rectangle.
            const auto rowFill = [&](const DxUi::WindowHostBitmapCapture& image, size_t row)
            {
                const D2D1_RECT_F text               = tree->GetItemLayoutMetrics(window.Host(), row).textRect;
                const std::optional<D2D1_RECT_F> hit = tree->GetVisibleItemHitRect(row);
                Require(hit.has_value(), "the row is in view");
                return TreeCapturePixel(image, test.rtl ? text.left + 2.0f : text.right - 2.0f, hit->top + 3.0f, scale);
            };
            const auto expectedColour = [&](size_t row)
            {
                TreeDebugRowVisualState state{};
                Require(tree->DebugGetRowVisualState(theme, row, false, state), "the row's visual state is read");
                const D2D1_COLOR_F ground = CompositeOverBackground(ColorFromArgb(state.fillArgb), theme.surfaceBackground);
                return ResolveFailedRowTextColor(theme, ground, ColorFromArgb(state.textArgb), state.selected);
            };
            for (const size_t row : {size_t{2u}, size_t{3u}, size_t{4u}})
            {
                const std::string where     = std::format("{}: failed row {}", name, row);
                const D2D1_RECT_F text      = tree->GetItemLayoutMetrics(window.Host(), row).textRect;
                const D2D1_COLOR_F expected = expectedColour(row);
                const auto fill             = rowFill(first, row);
                const TreeTextInk ink =
                    ScanTreeTextInk(first, D2D1::RectF(text.left - 4.0f, text.top, text.right + 4.0f, text.bottom), scale, fill, TreeColourBytes(expected));
                Require(ink.count >= 20u, std::format("{} holds its failed text from the first paint ({} ink pixels)", where, ink.count).c_str());
                const float origin   = text.left - 4.0f;
                const float inkLeft  = origin + static_cast<float>(ink.leftPx) / scale;
                const float inkRight = origin + static_cast<float>(ink.rightPx + 1) / scale;
                const float width    = inkRight - inkLeft;
                Require(width >= 40.0f && width <= 110.0f, std::format("{}: the text is one word wide ({:.1f} DIP)", where, width).c_str());
                if (test.rtl)
                    Require(
                        std::abs(inkRight - text.right) <= 3.0f + tolerance,
                        std::format("{}: right to left, the text starts at the right edge ({:.1f} against {:.1f} DIP)", where, inkRight, text.right).c_str());
                else
                    Require(std::abs(inkLeft - text.left) <= 3.0f + tolerance,
                            std::format("{}: the text starts at the leading edge ({:.1f} against {:.1f} DIP)", where, inkLeft, text.left).c_str());
                const auto want = TreeColourBytes(expected);
                Require(TreeColourDistance(ink.farthest, want) * 100 <= TreeColourDistance(fill, want) * 35,
                        std::format("{}: the text is drawn in {:02X}{:02X}{:02X} (its strongest pixel {:02X}{:02X}{:02X} over {:02X}{:02X}{:02X})",
                                    where,
                                    want[0],
                                    want[1],
                                    want[2],
                                    ink.farthest[0],
                                    ink.farthest[1],
                                    ink.farthest[2],
                                    fill[0],
                                    fill[1],
                                    fill[2])
                            .c_str());
            }
            {
                const D2D1_RECT_F text = tree->GetItemLayoutMetrics(window.Host(), 1u).textRect;
                const TreeTextInk ink  = ScanTreeTextInk(
                    first, D2D1::RectF(text.left - 4.0f, text.top, text.right + 4.0f, text.bottom), scale, rowFill(first, 1u), TreeColourBytes(theme.text));
                Require(ink.count == 0u, std::format("{}: the pending row holds no ink within its grace ({} pixels)", name, ink.count).c_str());
            }

            // A custom text is the one drawn, in the label's font: "Secret 100" draws the glyphs of ready row 0.
            tree->SetFailedStateText(L"Secret 100");
            DxUi::WindowHostBitmapCapture custom;
            Require(window.Host().DebugCaptureBitmap(custom), "the custom-text frame paints");
            {
                const D2D1_RECT_F readyText  = tree->GetItemLayoutMetrics(window.Host(), 0u).textRect;
                const D2D1_RECT_F failedText = tree->GetItemLayoutMetrics(window.Host(), 2u).textRect;
                const TreeTextInk ready      = ScanTreeTextInk(custom, readyText, scale, rowFill(custom, 0u), TreeColourBytes(theme.text));
                const TreeTextInk failed     = ScanTreeTextInk(custom, failedText, scale, rowFill(custom, 2u), TreeColourBytes(expectedColour(2u)));
                Require(ready.count > 10u && failed.count > 10u, std::format("{}: both texts have ink ({} and {})", name, ready.count, failed.count).c_str());
                Require(std::abs(ready.leftPx - failed.leftPx) <= 1 && std::abs(ready.rightPx - failed.rightPx) <= 1 &&
                            std::abs(ready.topPx - failed.topPx) <= 1 && std::abs(ready.bottomPx - failed.bottomPx) <= 1,
                        std::format("{}: the custom failed text has the ready label's glyphs (x {}-{} against {}-{} px)",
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

            // A text too long ends in an ellipsis inside the text rectangle, at its trailing end.
            tree->SetFailedStateText(L"This row could not be loaded because the service that holds it did not answer in time, try again later");
            DxUi::WindowHostBitmapCapture longer;
            Require(window.Host().DebugCaptureBitmap(longer), "the long-text frame paints");
            {
                const D2D1_RECT_F text               = tree->GetItemLayoutMetrics(window.Host(), 2u).textRect;
                const std::optional<D2D1_RECT_F> hit = tree->GetVisibleItemHitRect(2u);
                const auto fill                      = TreeCapturePixel(longer, test.rtl ? text.right - 2.0f : text.left + 2.0f, hit->top + 3.0f, scale);
                const TreeTextInk ink                = ScanTreeTextInk(
                    longer, D2D1::RectF(text.left - 8.0f, text.top, text.right + 8.0f, text.bottom), scale, fill, TreeColourBytes(expectedColour(2u)));
                const float origin   = text.left - 8.0f;
                const float inkLeft  = origin + static_cast<float>(ink.leftPx) / scale;
                const float inkRight = origin + static_cast<float>(ink.rightPx + 1) / scale;
                Require(ink.count > 0u && inkLeft >= text.left - tolerance && inkRight <= text.right + tolerance,
                        std::format(
                            "{}: the long text stays inside its rectangle ({:.1f}-{:.1f} in {:.1f}-{:.1f} DIP)", name, inkLeft, inkRight, text.left, text.right)
                            .c_str());
                const float trailingGap = test.rtl ? inkLeft - text.left : text.right - inkRight;
                Require(trailingGap <= 16.0f,
                        std::format("{}: the long text runs to the rectangle's trailing end ({:.1f} DIP short)", name, trailingGap).c_str());
            }
        }
    });
    if (! ran)
        std::cout << "    [W10.3] no interactive window station: the Tree's failed-row pixels were not checked\n";
}

// Cost: a Tree of failed rows alone asks for no tick; after the first paint, which lays the text out once, a frame makes no
// text layout while every failed row in view draws its text.
inline void TestTreeFailedRowsCostNothingPerFrame()
{
    using namespace DxUi;
    PendingTreeModel model(40u, ModelRowState::Failed);
    AttachedHostWindow window;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 160.0f));
    tree->SetModel(&model);
    window.Host().SetRoot(std::move(root));
    window.Host().DebugSetAnimationClockForTest(1'000u);
    const auto restoreClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
    const float scale       = window.Host().GetDpi() / 96.0f;
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(
                window.Hwnd(), SIZE{static_cast<LONG>(std::lround(240.0f * scale)), static_cast<LONG>(std::lround(180.0f * scale))}),
            "the failed-row window shows off-screen without activation");
    {
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "the first frame paints");
    }
    const DxUi::Detail::WorkCounterScope work;
    for (uint64_t at = 1'016u; at <= 1'500u; at += 16u)
    {
        window.Host().DebugSetAnimationClockForTest(at);
        static_cast<void>(window.Host().DebugAnimationTickForTest(at));
    }
    for (int frame = 0; frame < 3; ++frame)
    {
        DxUi::WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "a frame paints");
    }
    const auto delta = work.Delta();
    std::cout << std::format("    [W10.3] Tree, three frames of failed rows: {} texts drawn, {} text layouts made, {} ticks\n",
                             delta.lists.failedRowTexts,
                             delta.resources.textLayout.created,
                             delta.frame.tickCalls);
    Require(delta.frame.tickCalls == 0u, std::format("a view of failed rows alone asks for no tick ({})", delta.frame.tickCalls).c_str());
    Require(delta.lists.failedRowTexts >= 3u * 4u,
            std::format("every failed row in view draws its text in each frame ({})", delta.lists.failedRowTexts).c_str());
    Require(delta.resources.textLayout.created == 0u, std::format("a frame makes no text layout ({})", delta.resources.textLayout.created).c_str());
}

// The count a model answers is in [1, maxCount]. One that answers more is cut to the count asked, as the Grid cuts it: the rows
// of one state in view stay one GetRowRun wherever the view starts, for a count that wraps too.
inline void TestTreePaintClampsAnOverReportedRun()
{
    using namespace DxUi;
    size_t most = 0u;
    for (const size_t answered : {size_t{90u}, size_t{1'000u}, (std::numeric_limits<size_t>::max)()})
    {
        PendingTreeFixture fixture(100u);
        fixture.model.overReport              = answered;
        const std::optional<D2D1_RECT_F> top0 = fixture.tree->GetVisibleItemHitRect(0u);
        Require(top0.has_value(), "the first row is on screen");
        fixture.tree->DebugSetVerticalScrollOffset(5.0 * (top0->bottom - top0->top));
        fixture.tree->Paint(fixture.host);
        std::cout << std::format("    pending rows scrolled to row 5, runs answered {}: {} GetRowRun calls in one paint\n", answered, fixture.model.runCalls);
        most = (std::max)(most, fixture.model.runCalls);
    }
    Require(most == 1u, std::format("one GetRowRun for the rows in view ({})", most).c_str());
}

// Part way through an expansion the rows drawn reach past the rows in view at rest: still one GetRowRun per run that shares a state.
inline void TestTreeGlideFrameAsksOnePerRun()
{
    using namespace DxUi;
    PendingTreeFixture fixture(100u, ModelRowState::Ready);
    ThemePalette theme  = fixture.host.GetTheme();
    theme.reducedMotion = false;
    fixture.host.SetTheme(theme);
    fixture.model.rows[0].hasChildren = true;
    ExpandingPendingTreeDelegate delegate;
    delegate.fixture  = &fixture;
    delegate.children = 8u;
    fixture.tree->SetDelegate(&delegate);
    fixture.tree->NotifyDataChanged();
    fixture.tree->Paint(fixture.host);
    Require(fixture.tree->RequestExpandedState(0u, true) && delegate.expansions == 1u, "the expand reaches the model");
    size_t most = 0u, frames = 0u;
    for (uint64_t at = 1'000u; at <= 1'160u; at += 16u)
    {
        fixture.At(at);
        static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
        if (! fixture.tree->DebugGetExpansionAnimationItemId())
            break;
        const size_t before = fixture.model.runCalls;
        fixture.tree->Paint(fixture.host);
        most = (std::max)(most, fixture.model.runCalls - before);
        ++frames;
    }
    std::cout << std::format("    a Tree expanding 8 rows, {} glide frames: at most {} GetRowRun calls in one, for 3 runs\n", frames, most);
    Require(frames >= 4u, "the expansion glides");
    Require(most <= 3u, std::format("a glide frame asks one GetRowRun per run ({})", most).c_str());
}

#if DXUI_ENABLE_DIAGNOSTICS
// A paint of the frame verifier draws the same and changes nothing, on a clock that moved on since the frame too: it does not show
// the pending episode (whose pulse would then count from the verifier's instant) and sends no request for rows.
inline void TestTreeVerifierPaintChangesNothing()
{
    using namespace DxUi;
    const auto verifierPaint = [](PendingTreeFixture& fixture)
    {
        const bool previous               = Detail::g_paintVerificationActive;
        Detail::g_paintVerificationActive = true;
        const auto restore                = wil::scope_exit([previous]() noexcept { Detail::g_paintVerificationActive = previous; });
        const Detail::WorkCounterScope work;
        fixture.tree->Paint(fixture.host);
        return work.Delta().lists.treePlaceholderRows;
    };
    const auto ticksAt = [](PendingTreeFixture& fixture, uint64_t at)
    {
        fixture.At(at);
        const Detail::WorkCounterScope work;
        static_cast<void>(fixture.host.DebugAnimationTickForTest(at));
        return work.Delta().frame.tickCalls;
    };
    PendingTreeFixture fixture(100u);
    fixture.tree->Paint(fixture.host);
    fixture.At(1'200u);
    const uint64_t bars = verifierPaint(fixture);
    // The frame's own paint at 1,320 shows the episode: its first pulse step is 50 ms later, at 1,370.
    static_cast<void>(ticksAt(fixture, 1'320u));
    fixture.tree->Paint(fixture.host);
    const uint64_t early = ticksAt(fixture, 1'355u);
    const uint64_t due   = ticksAt(fixture, 1'370u);
    fixture.tree->NotifyDataChanged(); // the want's generation is gone: the next frame asks again
    const size_t before = fixture.model.requests.size();
    static_cast<void>(verifierPaint(fixture));
    const size_t verifierWants = fixture.model.requests.size() - before;
    fixture.tree->Paint(fixture.host);
    const size_t frameWants = fixture.model.requests.size() - before - verifierWants;
    std::cout << std::format(
        "    a verifier paint past the grace: {} bars, ticks before the pulse is due {}, when due {}, row requests {} (the frame after {})\n",
        bars,
        early,
        due,
        verifierWants,
        frameWants);
    Require(bars != 0u, "a verifier paint draws the placeholders the frame draws");
    Require(early == 0u && due != 0u, "a verifier paint leaves the pending episode as it was");
    Require(verifierWants == 0u && frameWants == 1u, "a verifier paint asks for no rows");
}
#endif
inline void RunTreeAsyncRowsTests()
{
    DXUI_RUN_TEST(TestTreePaintClampsAnOverReportedRun);
    DXUI_RUN_TEST(TestTreeGlideFrameAsksOnePerRun);
#if DXUI_ENABLE_DIAGNOSTICS
    DXUI_RUN_TEST(TestTreeVerifierPaintChangesNothing);
#endif
    DXUI_RUN_TEST(TestTreeFailedRowDrawsItsText);
    DXUI_RUN_TEST(TestTreeFailedRowsCostNothingPerFrame);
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
