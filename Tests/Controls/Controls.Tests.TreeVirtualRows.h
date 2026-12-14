#pragma once
// W10.1 the Tree on the list extents (src/Support/ListExtents.h) in the Tree suite: a million rows scroll, hit test, reveal
// and page while reading only the rows in view, and a data change keeps the rows in view where they were (scroll
// anchoring). Included once from DxUi.Tests.Tree.cpp, inside its anonymous namespace, after Controls.Tests.TreeLookup.h
// (ScopedTreeIdLookup, MutableTreeModel, FlatTreeItems) and the shared helpers, so it includes nothing itself.

// A million rows computed from their index, with a lookup of its own; it counts its row reads and lookups.
class CountedMillionTreeModel final : public DxUi::ITreeModel
{
public:
    static constexpr size_t kRows = 1'000'000u;
    mutable size_t reads          = 0u;
    mutable size_t lookups        = 0u;
    mutable size_t lastRead       = 0u;

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return kRows;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        ++reads;
        lastRead  = visibleIndex;
        item.id   = visibleIndex + 1u;
        item.text = L"Row";
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        ++lookups;
        return itemId == 0u || itemId > kRows ? std::nullopt : std::optional<size_t>(static_cast<size_t>(itemId - 1u));
    }
};

inline void TestTreeMillionRowsReadOnlyTheRowsInView()
{
    using namespace DxUi;
    const ScopedTreeIdLookup lookup(Tree::DebugIdLookup::Index);
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
    CountedMillionTreeModel model;
    tree->SetModel(&model);
    host.SetRoot(std::move(root));
    host.SetFocusControl(tree);
    const Detail::WorkCounterScope whole;

    const std::optional<D2D1_RECT_F> top0 = tree->GetVisibleItemHitRect(0u);
    const std::optional<D2D1_RECT_F> top1 = tree->GetVisibleItemHitRect(1u);
    Require(top0.has_value() && top1.has_value(), "the first two rows are on screen");
    const double rowHeight  = static_cast<double>(top1->top) - static_cast<double>(top0->top);
    const double viewport   = 300.0 - 4.0; // the 2 DIP inset above and below
    const size_t rowsInView = static_cast<size_t>(std::ceil(viewport / rowHeight)) + 1u;

    // Scroll to the middle: the first row is the middle row, 5 DIP of it above the viewport.
    tree->DebugSetVerticalScrollOffset((500'000.0 * rowHeight) + 5.0);
    Require(tree->GetFirstVisibleItemIndex() == 500'000u, "the middle row is the first in view");
    model.reads = 0u;
    tree->Paint(host);
    Require(model.reads >= rowsInView - 1u && model.reads <= rowsInView + 1u, "paint reads the rows in view and one more, no other");
    Require(model.lastRead < 500'000u + rowsInView + 1u, "paint reads no row past the viewport's next");

    // Hit test: the point 2.5 rows below the top of the viewport is row 500002; no model row is read to find it.
    {
        const Detail::WorkCounterScope scope;
        const float y = top0->top - 5.0f + static_cast<float>(2.5 * rowHeight);
        Require(tree->FindVisibleItemAtPoint(D2D1::Point2F(40.0f, y)).value_or(0u) == 500'002u, "the hit test finds row 500002");
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(500'002u);
        Require(rect.has_value() && rect->top <= y && rect->bottom > y, "and its rectangle holds the point");
        Require(scope.Delta().lists.treeItemReads == 0u, "the hit test reads no row");
    }

    // Page Down from a focused row in view: one page of rows, the row that takes the focus read once.
    tree->SetFocusedItemId(500'001u); // row 500000
    {
        const Detail::WorkCounterScope scope;
        Require(tree->OnKeyDown(host, VK_NEXT, 0u), "Page Down is handled");
        const size_t pageRows = static_cast<size_t>(std::floor(viewport / rowHeight));
        Require(tree->GetFocusedItemId() == 500'001u + pageRows, "Page Down moves one page of rows");
        Require(scope.Delta().lists.treeItemReads <= 1u, "Page Down reads only the row that takes the focus");
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(500'000u + pageRows);
        Require(rect.has_value() && rect->bottom <= 298.0f + 0.001f, "the new focus is wholly in view");
    }

    // Bring a far row into view: the offset moves to it, with a constant number of reads.
    {
        const Detail::WorkCounterScope scope;
        Require(tree->RequestFocusVisibleItem(900'000u), "a far row takes the focus");
        Require(scope.Delta().lists.treeItemReads <= 2u, "bringing a far row into view reads a constant number of rows");
        const size_t first = tree->GetFirstVisibleItemIndex();
        Require(first <= 900'000u && first + rowsInView >= 900'000u, "the far row is in view");
        model.reads = 0u;
        tree->Paint(host);
        Require(model.reads <= rowsInView + 1u, "paint at the far row reads the rows in view and one more");
    }
    Require(whole.Delta().lists.treeIdIndexBuilds == 0u && tree->DebugGetIdIndexRowCount() == 0u, "a million rows with their own lookup build no id index");
    tree->SetModel(nullptr);
}

// Rows the test edits in place; with `ownLookup` it answers lookups itself, without it it keeps ITreeModel's default.
class AnchorTreeModel final : public DxUi::ITreeModel
{
public:
    std::vector<DxUi::TreeItemData> items;
    bool ownLookup         = true;
    mutable size_t lookups = 0u;

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return items.size();
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item = items.at(visibleIndex);
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        if (! ownLookup)
            return ITreeModel::FindVisibleItemById(itemId);
        ++lookups;
        for (size_t row = 0u; row < items.size(); ++row)
            if (items[row].id == itemId)
                return row;
        return std::nullopt;
    }
    void Insert(size_t at, size_t count, uint64_t firstId)
    {
        const std::vector<DxUi::TreeItemData> added = FlatTreeItems(count, firstId);
        items.insert(items.begin() + static_cast<ptrdiff_t>(at), added.begin(), added.end());
    }
    void Remove(size_t at, size_t count)
    {
        items.erase(items.begin() + static_cast<ptrdiff_t>(at), items.begin() + static_cast<ptrdiff_t>(at + count));
    }
};

// A tree of 200 rows (ids 1 to 200) scrolled so that row 100 (id 101) is the first in view with 7 DIP of it above the
// viewport, painted once (the paint that shows the rows the anchor keeps in place).
struct AnchorTreeFixture
{
    DxUi::WindowHost host;
    DxUi::Tree* tree = nullptr;
    AnchorTreeModel model;
    double rowHeight = 0.0;
    double offset    = 0.0;

    explicit AnchorTreeFixture(bool ownLookup)
    {
        using namespace DxUi;
        model.ownLookup = ownLookup;
        model.items     = FlatTreeItems(200u);
        auto root       = std::make_unique<Panel>();
        tree            = root->AddChild<Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 220.0f, 300.0f));
        tree->SetModel(&model);
        host.SetRoot(std::move(root));
        const std::optional<D2D1_RECT_F> top0 = tree->GetVisibleItemHitRect(0u);
        const std::optional<D2D1_RECT_F> top1 = tree->GetVisibleItemHitRect(1u);
        Require(top0.has_value() && top1.has_value(), "anchor fixture: the first two rows are on screen");
        rowHeight = static_cast<double>(top1->top) - static_cast<double>(top0->top);
        offset    = (100.0 * rowHeight) + 7.0;
        tree->DebugSetVerticalScrollOffset(offset);
        tree->Paint(host);
    }
    [[nodiscard]] uint64_t FirstVisibleId() const
    {
        return model.items.at(tree->GetFirstVisibleItemIndex()).id;
    }
    ~AnchorTreeFixture()
    {
        tree->SetModel(nullptr);
    }
    AnchorTreeFixture(const AnchorTreeFixture&)            = delete;
    AnchorTreeFixture& operator=(const AnchorTreeFixture&) = delete;
    AnchorTreeFixture(AnchorTreeFixture&&)                 = delete;
    AnchorTreeFixture& operator=(AnchorTreeFixture&&)      = delete;
};

// W10.1: rows inserted or removed above the viewport leave the rows in view where they were.
inline void TestTreeDataChangeAboveKeepsTheRowsInView()
{
    using namespace DxUi;
    const ScopedTreeIdLookup lookup(Tree::DebugIdLookup::Index);
    {
        AnchorTreeFixture fixture(true);
        fixture.model.Insert(10u, 5u, 1'000u);
        fixture.tree->NotifyDataChanged();
        Require(fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset + (5.0 * fixture.rowHeight),
                "five rows inserted above move the offset by five rows");
        Require(fixture.FirstVisibleId() == 101u, "the same row stays first in view after an insertion above");
    }
    {
        AnchorTreeFixture fixture(true);
        fixture.model.Remove(10u, 3u);
        fixture.tree->NotifyDataChanged();
        Require(fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset - (3.0 * fixture.rowHeight),
                "three rows removed above move the offset back by three rows");
        Require(fixture.FirstVisibleId() == 101u, "the same row stays first in view after a removal above");
    }
    {
        // Two changes before the next paint: the anchor follows its row through both.
        AnchorTreeFixture fixture(true);
        fixture.model.Insert(0u, 2u, 2'000u);
        fixture.tree->NotifyDataChanged();
        fixture.model.Remove(50u, 4u);
        fixture.tree->NotifyDataChanged();
        Require(fixture.FirstVisibleId() == 101u && fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset - (2.0 * fixture.rowHeight),
                "the anchor follows its row through two changes before a paint");
    }
}

// The anchor row itself removed: today's behaviour, the offset only clamped; a model without its own lookup anchors through
// the tree's id index; a change below the viewport (or none above) leaves the offset bit-equal.
inline void TestTreeDataChangeAnchorRemovedDefaultLookupAndBelow()
{
    using namespace DxUi;
    const ScopedTreeIdLookup lookup(Tree::DebugIdLookup::Index);
    {
        AnchorTreeFixture fixture(true);
        fixture.model.Remove(100u, 1u);
        fixture.tree->NotifyDataChanged();
        Require(fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset, "a removed anchor row leaves the offset as it was (clamped only)");
    }
    {
        AnchorTreeFixture fixture(false);
        fixture.model.Insert(3u, 4u, 3'000u);
        fixture.tree->NotifyDataChanged();
        Require(fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset + (4.0 * fixture.rowHeight) && fixture.FirstVisibleId() == 101u,
                "a model without its own lookup keeps the rows in view through the id index");
    }
    {
        AnchorTreeFixture fixture(true);
        fixture.model.Insert(150u, 6u, 4'000u);
        fixture.model.Remove(190u, 5u);
        fixture.model.items[100].text = L"Renamed";
        fixture.tree->NotifyDataChanged();
        Require(fixture.tree->DebugGetVerticalScrollOffsetDip() == fixture.offset, "changes below the anchor leave the offset bit-equal");
    }
}

// Cost: a data change asks at most one lookup more than before (the anchor's), and a model with its own lookup gets no
// index and has no row read for it.
inline void TestTreeDataChangeAnchorCostsOneLookup()
{
    using namespace DxUi;
    const ScopedTreeIdLookup lookup(Tree::DebugIdLookup::Index);
    AnchorTreeFixture fixture(true);
    fixture.tree->SetFocusedItemId(105u); // a row in view: the focus does not scroll
    fixture.model.Insert(10u, 5u, 1'000u);
    const size_t before = fixture.model.lookups;
    const Detail::WorkCounterScope scope;
    fixture.tree->NotifyDataChanged();
    const Detail::WorkCounters work = scope.Delta();
    Require(fixture.model.lookups - before == 2u, "the focused id and the anchor are looked up once each");
    Require(work.lists.treeItemReads == 0u && work.lists.treeIdIndexBuilds == 0u, "the anchor reads no row and builds no index");
    Require(fixture.FirstVisibleId() == 101u, "and the rows in view stay");
}

inline void RunTreeVirtualRowsTests()
{
    DXUI_RUN_TEST(TestTreeMillionRowsReadOnlyTheRowsInView);
    DXUI_RUN_TEST(TestTreeDataChangeAboveKeepsTheRowsInView);
    DXUI_RUN_TEST(TestTreeDataChangeAnchorRemovedDefaultLookupAndBelow);
    DXUI_RUN_TEST(TestTreeDataChangeAnchorCostsOneLookup);
}
