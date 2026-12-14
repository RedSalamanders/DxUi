#pragma once
// W10.1 the Grid's vertical row arithmetic (src/Support/ListExtents.h; Specs/UI/UI_ControlsAndLayout.md, "Grid data caches").
// A parity reference that keeps one extent per visible item (group headers and the rows of expanded groups, in order) is
// compared, bit for bit, with what the Grid answers for generated grids: each row's top, the body height, the items a
// viewport shows and their rectangles, the row at a point, the offset that reveals a row, Page Up and Page Down, the clamped
// and resting offsets and the aligned scroll extent. Included once from DxUi.Tests.Grid.cpp, inside its anonymous namespace,
// after the shared helpers, so it includes nothing itself.

// Rows computed from their index, in the groups given; the stable id of row r is r + 1.
class ArithmeticGridModel final : public DxUi::IGridModel
{
public:
    struct Group
    {
        size_t start   = 0u;
        size_t count   = 0u;
        bool collapsed = false;
    };
    ArithmeticGridModel(size_t rows, std::vector<Group> groups) : _rows(rows), _groups(std::move(groups))
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _rows;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = columnIndex == 0u ? L"a" : L"b";
        column.title    = columnIndex == 0u ? L"A" : L"B";
        column.widthDip = 80.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        ++cellReads;
        outCell.kind = DxUi::GridCellKind::Text;
        outCell.text = L"x";
    }
    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        return _groups.size();
    }
    [[nodiscard]] DxUi::GridGroupDesc GetGroup(size_t groupIndex) const override
    {
        const Group& group = _groups.at(groupIndex);
        return DxUi::GridGroupDesc{
            .stableId = 5000u + groupIndex, .title = L"G", .startRowIndex = group.start, .rowCount = group.count, .collapsed = group.collapsed};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
    {
        return static_cast<uint64_t>(rowIndex) + 1u;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId == 0u || rowId > _rows ? std::nullopt : std::optional<size_t>(static_cast<size_t>(rowId - 1u));
    }
    [[nodiscard]] const std::vector<Group>& Groups() const noexcept
    {
        return _groups;
    }
    mutable uint64_t cellReads = 0u;

private:
    size_t _rows = 0u;
    std::vector<Group> _groups;
};

// The naive reference: one entry per visible item, its top the running sum of the extents before it (exact: every extent is
// a float, so the sums of a test's few thousand items lose nothing in double).
struct GridArithmeticReference
{
    struct Item
    {
        bool header   = false;
        size_t row    = 0u;
        size_t group  = 0u;
        double top    = 0.0;
        double extent = 0.0;
    };
    std::vector<Item> items;
    std::vector<double> rowTop; // every row; a row of a collapsed group has the top of the item after its group's header
    std::vector<std::optional<size_t>> rowItem;
    double total = 0.0;

    GridArithmeticReference(const ArithmeticGridModel& model, double rowHeight, double headerHeight)
    {
        const auto& groups = model.Groups();
        size_t group       = 0u;
        double top         = 0.0;
        rowTop.assign(model.GetRowCount(), 0.0);
        rowItem.assign(model.GetRowCount(), std::nullopt);
        for (size_t row = 0u; row < model.GetRowCount(); ++row)
        {
            if (group < groups.size() && row == groups[group].start)
            {
                items.push_back(Item{.header = true, .row = row, .group = group, .top = top, .extent = headerHeight});
                top += headerHeight;
            }
            const bool inGroup = group < groups.size() && row >= groups[group].start;
            rowTop[row]        = top;
            if (! (inGroup && groups[group].collapsed))
            {
                rowItem[row] = items.size();
                items.push_back(Item{.header = false, .row = row, .group = 0u, .top = top, .extent = rowHeight});
                top += rowHeight;
            }
            if (inGroup && row + 1u == groups[group].start + groups[group].count)
                ++group;
        }
        total = top;
    }
    [[nodiscard]] double Raw(double viewport) const noexcept
    {
        return (std::max)(0.0, total - viewport);
    }
    // The first item top at or after the raw extent; the raw extent itself when it lies inside the last item.
    [[nodiscard]] double Aligned(double viewport) const noexcept
    {
        const double raw = Raw(viewport);
        if (raw <= 0.0)
            return 0.0;
        for (const Item& item : items)
            if (item.top >= raw)
                return item.top;
        return raw;
    }
    [[nodiscard]] double Clamped(double offset, double viewport) const noexcept
    {
        const double aligned = Aligned(viewport);
        return std::isfinite(offset) && aligned > 0.0 ? std::clamp(offset, 0.0, aligned) : 0.0;
    }
    // A resting offset: at or past the raw extent the aligned one, otherwise the last item top at or before the offset.
    [[nodiscard]] double Resting(double offset, double viewport) const noexcept
    {
        const double aligned = Aligned(viewport);
        const double clamped = Clamped(offset, viewport);
        if (clamped <= 0.0)
            return 0.0;
        if (clamped >= aligned || clamped >= Raw(viewport))
            return aligned;
        double best = 0.0;
        for (const Item& item : items)
            if (item.top <= clamped)
                best = item.top;
        return std::clamp(best, 0.0, aligned);
    }
    // The rows a viewport at `offset` shows: a row that reaches into it by more than a thousandth of a DIP at either edge, a
    // group header that reaches into it at all.
    [[nodiscard]] std::vector<Item> Shown(double offset, double viewport) const
    {
        constexpr double kEpsilon = 0.001;
        std::vector<Item> shown;
        if (viewport <= 0.0)
            return shown;
        const double bottom = offset + viewport;
        for (const Item& item : items)
        {
            const bool in = item.header ? (item.top < bottom && item.top + item.extent > offset)
                                        : (item.top < bottom - kEpsilon && item.top + item.extent > offset + kEpsilon);
            if (in)
                shown.push_back(item);
        }
        return shown;
    }
    // EnsureRowVisible: the smallest movement, a row taller than the viewport bottom-aligned, then clamped and rested.
    [[nodiscard]] double Revealed(size_t row, double offset, double viewport) const noexcept
    {
        if (! rowItem[row])
            return offset;
        const Item& item = items[*rowItem[row]];
        double target    = offset;
        if (item.top < offset)
            target = item.top;
        else if (viewport > 0.0 && item.top + item.extent > offset + viewport)
            target = item.top + item.extent - viewport;
        return Resting(Clamped(target, viewport), viewport);
    }
    // Page Down: the last row whose top is within one page below the row's top (at least the next row); Page Up: the first row
    // whose top is within one page above it (at least the previous row). A page is the viewport, at least one row.
    [[nodiscard]] size_t Paged(size_t row, double page, bool forward) const
    {
        std::vector<const Item*> rows;
        size_t current = 0u;
        for (const Item& item : items)
            if (! item.header)
            {
                if (item.row == row)
                    current = rows.size();
                rows.push_back(&item);
            }
        const double top = rowTop[row];
        size_t next      = current;
        if (forward)
        {
            size_t found = 0u;
            while (found < rows.size() && rows[found]->top <= top + page)
                ++found;
            next = found == 0u ? 0u : found - 1u;
            if (next <= current && current + 1u < rows.size())
                next = current + 1u;
        }
        else
        {
            size_t found = 0u;
            while (found < rows.size() && rows[found]->top < top - page)
                ++found;
            next = found;
            if (next >= current && current != 0u)
                next = current - 1u;
        }
        return rows[next]->row;
    }
};

struct GridArithmeticCase
{
    const char* name = "";
    size_t rows      = 0u;
    std::vector<ArithmeticGridModel::Group> groups;
    float rowHeightBase = 28.0f;
    bool compact        = false;
    float height        = 240.0f;
};

[[nodiscard]] inline std::vector<ArithmeticGridModel::Group> MixedArithmeticGroups(size_t rows)
{
    // An ungrouped run first, groups of 1 to 12 rows with ungrouped runs between some, every third collapsed, and a last
    // group that is collapsed (so the last item is a group header).
    std::vector<ArithmeticGridModel::Group> groups;
    size_t row = 5u;
    for (size_t group = 0u; row < rows; ++group)
    {
        const size_t count = (std::min)(rows - row, 1u + (group * 7u) % 12u);
        const bool last    = row + count >= rows;
        groups.push_back({row, count, last || group % 3u == 1u});
        row += count + (group % 4u == 2u ? 3u : 0u);
    }
    return groups;
}

[[nodiscard]] inline std::vector<GridArithmeticCase> GridArithmeticCases()
{
    std::vector<GridArithmeticCase> cases;
    cases.push_back({"an empty grid", 0u, {}});
    cases.push_back({"one row", 1u, {}});
    cases.push_back({"one row in a group", 1u, {{0u, 1u, false}}});
    cases.push_back({"500 uniform rows", 500u, {}});
    cases.push_back({"groups, some collapsed", 300u, MixedArithmeticGroups(300u)});
    cases.push_back({"groups under taller rows (headers of their own extent)", 300u, MixedArithmeticGroups(300u), 40.0f});
    cases.push_back({"groups at compact density under fractional rows", 300u, MixedArithmeticGroups(300u), 31.5f, true});
    cases.push_back({"a viewport shorter than a row", 60u, MixedArithmeticGroups(60u), 28.0f, false, 50.0f});
    {
        GridArithmeticCase all{"every group collapsed", 400u, {}};
        for (size_t group = 0u; group < 40u; ++group)
            all.groups.push_back({group * 10u, 10u, true});
        cases.push_back(std::move(all));
    }
    return cases;
}

inline void CheckGridArithmeticCase(const GridArithmeticCase& testCase)
{
    using namespace DxUi;
    using Probe = ControlModelQueryAccess::GridVerticalProbe;
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, testCase.height)); // 208 DIP of body under the 32 DIP header: it cuts a row
    grid->SetRowHeightDip(testCase.rowHeightBase);
    ArithmeticGridModel model(testCase.rows, testCase.groups);
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    if (testCase.compact)
    {
        ThemePalette theme = MakeDefaultThemePalette(true);
        theme.density      = Density::Compact;
        host.SetTheme(theme);
    }
    const float scale        = testCase.compact ? 0.82f : 1.0f;
    const float rowHeight    = (std::max)(20.0f, testCase.rowHeightBase * scale);
    const float headerHeight = (std::max)(20.0f, 28.0f * scale);
    const GridArithmeticReference reference(model, static_cast<double>(rowHeight), static_cast<double>(headerHeight));
    const auto fail = [&](const std::string& what) { Require(false, std::format("{}: {}", testCase.name, what).c_str()); };

    // Row tops, the body, the extents.
    const Probe first     = ControlModelQueryAccess::ProbeGridVertical(*grid, 0u, 0.0);
    const double viewport = first.viewportDip;
    if (first.bodyHeightDip != reference.total)
        fail(std::format("body height {} is the reference {}", first.bodyHeightDip, reference.total));
    if (first.rawExtentDip != reference.Raw(viewport) || first.alignedExtentDip != reference.Aligned(viewport))
        fail(std::format(
            "extents {} / {} are the reference {} / {}", first.rawExtentDip, first.alignedExtentDip, reference.Raw(viewport), reference.Aligned(viewport)));
    for (size_t row = 0u; row < testCase.rows; ++row)
        if (ControlModelQueryAccess::ProbeGridVertical(*grid, row, 0.0).rowTopDip != reference.rowTop[row])
            fail(std::format("row {} has its reference top {}", row, reference.rowTop[row]));

    // Offsets: the top, the middle, the end, fractional pixels, and a thousandth's either side of an item boundary.
    const double aligned = reference.Aligned(viewport);
    std::vector<double> offsets{0.0, aligned, aligned * 0.5 + 0.37, -12.0, aligned + 50.0, 1.0e12};
    for (size_t index = 0u; index < reference.items.size(); index += (std::max)(size_t{1}, reference.items.size() / 23u))
    {
        const auto& item = reference.items[index];
        for (const double delta : {0.0, 0.5, 1.0 / 64.0, 0.0005, -0.0005, item.extent - 0.0005, item.extent - 0.25})
            offsets.push_back(item.top + delta);
    }
    for (const double offset : offsets)
    {
        // A pixel offset is clamped and kept (no resting); the probe's resting offset is the rule keys and the application use.
        grid->DebugSetVerticalScrollOffset(offset);
        const double kept = grid->DebugGetVerticalScrollOffsetDip();
        if (kept != reference.Clamped(offset, viewport))
            fail(std::format("offset {} is kept as {}, the reference clamps it to {}", offset, kept, reference.Clamped(offset, viewport)));
        const Probe probe = ControlModelQueryAccess::ProbeGridVertical(*grid, 0u, offset);
        if (probe.restingOffsetDip != reference.Resting(offset, viewport))
            fail(std::format("offset {} rests at {}, the reference at {}", offset, probe.restingOffsetDip, reference.Resting(offset, viewport)));

        const std::vector<GridArithmeticReference::Item> shown = reference.Shown(kept, viewport);
        if (probe.items.size() != shown.size())
            fail(std::format("at {} the viewport shows {} items, the reference {}", kept, probe.items.size(), shown.size()));
        for (size_t index = 0u; index < shown.size(); ++index)
        {
            const auto& expected = shown[index];
            const auto& actual   = probe.items[index];
            const float top      = probe.viewportTopDip + static_cast<float>(expected.top - kept);
            const float bottom   = top + (expected.header ? headerHeight : rowHeight);
            if (actual.header != expected.header || actual.rowIndex != expected.row || (expected.header && actual.groupIndex != expected.group) ||
                actual.topDip != top || actual.bottomDip != bottom)
                fail(std::format("at {} item {} is the reference's (header {}, row {}, top {})", kept, index, expected.header, expected.row, top));
            // A point in the middle of a whole item hits its row, or no row on a group header.
            if (top >= probe.viewportTopDip && bottom <= probe.viewportTopDip + static_cast<float>(viewport))
            {
                const std::optional<size_t> hit = grid->FindRowAtPoint(PointDip{20.0f, (top + bottom) * 0.5f});
                if (hit != (expected.header ? std::nullopt : std::optional<size_t>(expected.row)))
                    fail(std::format("at {} the middle of item {} hits its row", kept, index));
            }
        }

        // Resting offsets through the application's setter (clamped, then rested).
        grid->DebugSetScrollOffsets(static_cast<float>(offset), 0.0f);
        const double rested = grid->DebugGetVerticalScrollOffsetDip();
        if (rested != reference.Resting(static_cast<double>(static_cast<float>(offset)), viewport))
            fail(std::format("offset {} set by the application rests at {}", offset, rested));
    }

    // Bringing rows into view from several offsets, and paging from several rows.
    const size_t rowStride = (std::max)(size_t{1}, testCase.rows / 37u);
    for (size_t row = 0u; row < testCase.rows; row += rowStride)
        for (const double start : {0.0, aligned * 0.5 + 0.37, aligned})
        {
            grid->DebugSetVerticalScrollOffset(start);
            const double before = grid->DebugGetVerticalScrollOffsetDip();
            grid->EnsureRowVisible(row);
            const double expected = reference.Revealed(row, before, viewport);
            if (grid->DebugGetVerticalScrollOffsetDip() != expected)
                fail(std::format("revealing row {} from {} lands at {}, the reference at {}", row, before, grid->DebugGetVerticalScrollOffsetDip(), expected));
        }
    const double page = static_cast<double>((std::max)(rowHeight, static_cast<float>(viewport)));
    for (size_t row = 0u; row < testCase.rows; row += rowStride)
    {
        if (! reference.rowItem[row])
            continue;
        for (const bool forward : {true, false})
        {
            Require(grid->RequestSelectRow(row, 0u), "the row is selected");
            Require(grid->OnKeyDown(host, forward ? VK_NEXT : VK_PRIOR, 0u), "the page key is handled");
            const std::optional<uint64_t> focus = grid->GetFocusedRowId();
            const size_t expected               = reference.Paged(row, page, forward);
            if (focus != std::optional<uint64_t>(expected + 1u))
                fail(std::format(
                    "{} from row {} reaches row {}, the reference row {}", forward ? "Page Down" : "Page Up", row, focus.value_or(0u) - 1u, expected));
        }
    }
}

inline void TestGridRowArithmeticMatchesAReferenceWithOneExtentPerItem()
{
    for (const GridArithmeticCase& testCase : GridArithmeticCases())
        CheckGridArithmeticCase(testCase);
}

// What the visible-body walk (paint's and GetVisibleWorkMetrics': a window-less host draws nothing, so the metrics, which read each
// visible cell once, stand for the paint), a hover change, a key and a scroll step read at 1,000, 100,000 and 1,000,000 rows, and the bytes the row
// arithmetic holds. The rows read are the rows in view whatever the count, the list's search steps grow at most with the
// logarithm of the count, and the row arithmetic holds nothing per row (at most one exception per group header).
struct GridRowWork
{
    uint64_t paintReads     = 0u;
    uint64_t paintSteps     = 0u;
    uint64_t hoverReads     = 0u;
    uint64_t hoverSteps     = 0u;
    uint64_t keyReads       = 0u;
    uint64_t keySteps       = 0u;
    uint64_t scrollReads    = 0u;
    uint64_t scrollSteps    = 0u;
    uint64_t builds         = 0u; // row-extents builds and group walks over all of the above
    size_t rowExtentsBytes  = 0u;
    size_t groupLayoutBytes = 0u;
};

[[nodiscard]] inline GridRowWork MeasureGridRowWork(size_t rows, bool grouped)
{
    using namespace DxUi;
    std::vector<ArithmeticGridModel::Group> groups;
    if (grouped)
        for (size_t start = 0u; start + 100u <= rows; start += 100u)
            groups.push_back({start, 90u, (start / 100u) % 10u == 3u});
    WindowHost host;
    auto root  = std::make_unique<Panel>();
    auto* grid = root->AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 240.0f));
    grid->SetRowHeightDip(grouped ? 40.0f : 28.0f); // grouped: every group header is an exception of the list
    ArithmeticGridModel model(rows, std::move(groups));
    grid->SetModel(&model);
    host.SetRoot(std::move(root));
    grid->EnsureRowVisible(rows / 2u + 1u);
    static_cast<void>(grid->GetVisibleWorkMetrics());

    GridRowWork work;
    const auto measure = [&](auto&& action, uint64_t& reads, uint64_t& steps)
    {
        const Detail::WorkCounterScope scope;
        model.cellReads = 0u;
        action();
        reads = model.cellReads;
        steps = scope.Delta().lists.listExtentsSteps;
        work.builds += scope.Delta().lists.gridRowExtentsBuilds + scope.Delta().lists.gridGroupWalks + scope.Delta().lists.gridGroupLayoutRebuilds;
    };
    measure([&] { static_cast<void>(grid->GetVisibleWorkMetrics()); }, work.paintReads, work.paintSteps);
    const std::optional<size_t> shownRow   = grid->GetVisibleRowAt(1u);
    const std::optional<D2D1_RECT_F> shown = shownRow ? grid->GetVisibleRowRect(*shownRow) : std::nullopt;
    Require(shown.has_value(), "a row is in view");
    const float y = (shown->top + shown->bottom) * 0.5f;
    static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, y), 0u));
    measure([&] { static_cast<void>(grid->OnMouseMove(host, D2D1::Point2F(20.0f, y + 40.0f), 0u)); }, work.hoverReads, work.hoverSteps);
    Require(grid->RequestSelectRow(*shownRow, 0u), "a row is selected");
    measure([&] { static_cast<void>(grid->OnKeyDown(host, VK_NEXT, 0u)); }, work.keyReads, work.keySteps);
    measure(
        [&]
    {
        grid->DebugSetVerticalScrollOffset(grid->DebugGetVerticalScrollOffsetDip() + 333.25);
        static_cast<void>(grid->GetVisibleWorkMetrics());
    },
        work.scrollReads,
        work.scrollSteps);
    const auto probe      = ControlModelQueryAccess::ProbeGridVertical(*grid, 0u, 0.0);
    work.rowExtentsBytes  = probe.rowExtentsBytes;
    work.groupLayoutBytes = probe.groupLayoutBytes;
    return work;
}

inline void TestGridRowWorkDoesNotGrowWithTheRowCount()
{
    using namespace DxUi;
#if DXUI_ENABLE_DIAGNOSTICS
    // The suite's data-path verification lists every visible row to check the cached answers: the counts are an application's.
    const Grid::DataPathVerification verification = Grid::DebugGetDataPathVerification();
    Grid::DebugSetDataPathVerification(Grid::DataPathVerification::Off);
    const auto restore = wil::scope_exit([verification] { Grid::DebugSetDataPathVerification(verification); });
#endif
    constexpr std::array<size_t, 3u> kCounts{1'000u, 100'000u, 1'000'000u};
    for (const bool grouped : {false, true})
    {
        std::array<GridRowWork, 3u> work{};
        for (size_t index = 0u; index < kCounts.size(); ++index)
        {
            work[index]          = MeasureGridRowWork(kCounts[index], grouped);
            const GridRowWork& w = work[index];
            std::printf("W10.1 Grid %s, %zu rows: rows read paint %llu, hover %llu, Page Down %llu, scroll step %llu; list steps paint %llu, hover %llu, "
                        "key %llu, scroll %llu; builds %llu; row extents %zu B, group layout %zu B\n",
                        grouped ? "grouped (a group per 100 rows)" : "ungrouped",
                        kCounts[index],
                        static_cast<unsigned long long>(w.paintReads),
                        static_cast<unsigned long long>(w.hoverReads),
                        static_cast<unsigned long long>(w.keyReads),
                        static_cast<unsigned long long>(w.scrollReads),
                        static_cast<unsigned long long>(w.paintSteps),
                        static_cast<unsigned long long>(w.hoverSteps),
                        static_cast<unsigned long long>(w.keySteps),
                        static_cast<unsigned long long>(w.scrollSteps),
                        static_cast<unsigned long long>(w.builds),
                        w.rowExtentsBytes,
                        w.groupLayoutBytes);
            Require(w.paintReads > 0u && w.scrollReads > 0u, "a paint reads the rows in view");
            Require(w.builds == 0u, "a paint, a hover change, a key and a scroll step build no row extents and walk no group");
        }
        const GridRowWork& few = work.front();
        for (size_t index = 1u; index < kCounts.size(); ++index)
        {
            const GridRowWork& many = work[index];
            // A search over n headers takes about log2(n) steps, and an action makes a fixed number of searches, so the steps of
            // an action grow with log2 of the row count: from 1k to 1M rows they about quadruple, where a walk would grow 1000
            // times. The bound allows the step count to grow by the row count's log2 ratio plus one.
            uint64_t log2Ratio = 0u;
            for (size_t ratio = kCounts[index] / kCounts.front(); ratio > 1u; ratio /= 2u)
                ++log2Ratio;
            const auto withinLog = [&](uint64_t manySteps, uint64_t fewSteps) { return manySteps <= fewSteps * (log2Ratio + 1u) + 8u; };
            Require(many.paintReads == few.paintReads && many.hoverReads == few.hoverReads && many.keyReads == few.keyReads &&
                        many.scrollReads == few.scrollReads,
                    "the rows read are the rows in view, whatever the row count");
            Require(withinLog(many.paintSteps, few.paintSteps) && withinLog(many.hoverSteps, few.hoverSteps) && withinLog(many.keySteps, few.keySteps) &&
                        withinLog(many.scrollSteps, few.scrollSteps),
                    "the list's search steps grow no faster than the logarithm of the row count");
            if (! grouped)
                Require(many.rowExtentsBytes == 0u && many.groupLayoutBytes == few.groupLayoutBytes, "an ungrouped grid's row arithmetic holds no bytes");
            else
                Require(many.rowExtentsBytes <= 2u * 24u * (kCounts[index] / 100u) + 512u,
                        "a grouped grid's row extents hold one exception per header at most");
        }
    }
}
