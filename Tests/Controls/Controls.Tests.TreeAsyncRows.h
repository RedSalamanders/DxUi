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
        uint64_t id                = 0u;
        uint32_t depth             = 0u;
        bool hasChildren           = false;
        bool expanded              = false;
        DxUi::ModelRowState state  = DxUi::ModelRowState::Ready;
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
};

// A Tree of 220 x 300 DIP on a host without a window: its paints draw to no device, which is all the counters need.
struct PendingTreeFixture
{
    explicit PendingTreeFixture(size_t count, DxUi::ModelRowState state = DxUi::ModelRowState::Pending) : model(count, state)
    {
        auto root = std::make_unique<DxUi::Panel>();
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
    DxUi::Tree* tree = nullptr;
    uint64_t nowMs   = 1'000u;
};

// A model that is not an availability pays nothing: no block, no GetRowRun; an availability allocates the block once, and
// NotifyRowStatesChanged takes only the current generation from the owner thread.
inline void TestTreeAsyncRowsStateAndNotifications()
{
    using namespace DxUi;
    std::cout << std::format("    [W10.3] sizeof(Tree) = {} bytes\n", sizeof(Tree));
    {
        CountedMillionTreeModel plain;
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
        std::thread other([&] {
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

inline void RunTreeAsyncRowsTests()
{
    DXUI_RUN_TEST(TestTreeAsyncRowsStateAndNotifications);
}
