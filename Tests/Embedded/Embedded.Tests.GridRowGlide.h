#pragma once
// A Grid's rows in view glide to their new places after a data change (plan item W5.5; Specs/UI/UI_ControlsAndLayout.md,
// "Grid", "Layout transitions"), on the embedded host, WARP, the clock driven by the test. Included once from
// Embedded.Tests.Embedded.cpp after the accessibility build cost tests; uses Check, Hr, StoppedTestClock, AnimationRequested and
// the allocation instrument from there. The Embedded suite runs it, and alone with --test-grid-rows-glide <name|all>; a trailing
// --setter-off runs the same tests with the layout transition left off (what the Grid does without it: the "before" runs).
//
// The scene: a Grid of 4 columns of 150 DIP filling a 640 x 480 view (16 rows of 28 DIP under its 32 DIP header), 40 rows with
// stable ids 1000 and up. "The sort" reverses the first 16 rows, so that every row in view stays in view at another place.
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace GridRowGlideTests
{
inline bool g_setterOff = false; // --setter-off: the tests leave the layout transition off

struct Calls
{
    size_t cells  = 0u;
    size_t ids    = 0u;
    size_t styles = 0u;
    size_t other  = 0u;
    [[nodiscard]] size_t Total() const noexcept
    {
        return cells + ids + styles + other;
    }
};

class Model final : public DxUi::IGridModel
{
public:
    explicit Model(size_t rows)
    {
        for (size_t row = 0u; row < rows; ++row)
            ids.push_back(1000u + row);
    }
    std::vector<uint64_t> ids;
    bool stableIds    = true;
    float columnWidth = 150.0f;
    size_t groups     = 0u; // 1: one group (stable id 7) holding every row
    bool collapsed    = false;
    mutable Calls calls;

    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        ++calls.other;
        return ids.size();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        ++calls.other;
        return 4u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        ++calls.other;
        DxUi::GridColumnDesc desc;
        desc.id       = std::wstring(1u, static_cast<wchar_t>(L'a' + column));
        desc.title    = std::wstring(L"Column ") + desc.id;
        desc.widthDip = columnWidth;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        ++calls.cells;
        wchar_t text[48]{};
        static_cast<void>(swprintf_s(text, L"Row %llu, %zu", static_cast<unsigned long long>(ids[row]), column));
        cell.text.assign(text);
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t) const override
    {
        ++calls.styles;
        return {};
    }
    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        ++calls.other;
        return groups;
    }
    [[nodiscard]] DxUi::GridGroupDesc GetGroup(size_t) const override
    {
        ++calls.other;
        return DxUi::GridGroupDesc{.stableId = 7u, .title = L"All rows", .startRowIndex = 0u, .rowCount = ids.size(), .collapsed = collapsed};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        ++calls.ids;
        return stableIds ? ids[row] : DxUi::IGridModel::GetStableRowId(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        ++calls.other;
        if (! stableIds)
            return id < ids.size() ? std::optional<size_t>(static_cast<size_t>(id)) : std::nullopt;
        const auto at = std::find(ids.begin(), ids.end(), id);
        return at == ids.end() ? std::nullopt : std::optional<size_t>(static_cast<size_t>(at - ids.begin()));
    }
    void Sort()
    {
        std::reverse(ids.begin(), ids.begin() + 16);
    }
};

// An embedded WARP view: a Panel root holding one Grid that fills it, painted and settled.
struct GridView
{
    GraphicsFixture& gpu;
    Model& model;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root = nullptr;
    DxUi::Grid* grid  = nullptr;
    uint64_t clockMs  = 1'000'000u;
    float dpi         = 96.0f;
    UINT width        = 0u;
    UINT height       = 0u;

    GridView(GraphicsFixture& device,
             Model& gridModel,
             bool glide,
             UINT widthPx                      = 640u,
             UINT heightPx                     = 480u,
             bool paint                        = true,
             DxUi::EmbeddedCallbacks callbacks = {})
        : gpu(device),
          model(gridModel),
          width(widthPx),
          height(heightPx)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "Grid rows glide graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "Grid rows glide attach");
        SetReducedMotion(false);
        auto panel = std::make_unique<DxUi::Panel>();
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        root = panel.get();
        grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        grid->SetModel(&model);
        if (glide && ! g_setterOff)
            grid->SetLayoutTransitionEnabled(true);
        view.Controls().SetRoot(std::move(panel));
        if (! paint)
            return;
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
        Settle();
    }
    GridView(const GridView&)            = delete;
    GridView& operator=(const GridView&) = delete;
    GridView(GridView&&)                 = delete;
    GridView& operator=(GridView&&)      = delete;
    ~GridView()
    {
        view.Controls().SetRoot({});
    }
    void SetReducedMotion(bool reduced, DxUi::MotionMode form = DxUi::MotionMode::Remove)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        theme.reducedMotionForm  = form;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "Grid rows glide prepare");
    }
    [[nodiscard]] bool TickRequested() const noexcept
    {
        return AnimationRequested(view.GetAnimationRequest());
    }
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        if (TickRequested())
            static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    size_t Settle()
    {
        size_t frames = 0u;
        for (; frames < 300u && TickRequested(); ++frames)
            Advance(16u);
        return frames;
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "Grid rows glide surface read");
        return std::move(surface.bgraPixels);
    }
    [[nodiscard]] bool Gliding() const noexcept
    {
        return DxUi::GridRowGlideAccess::IsGliding(*grid);
    }
    [[nodiscard]] float Offset(uint64_t id)
    {
        return DxUi::GridRowGlideAccess::RowOffset(*grid, view.Controls(), id);
    }
    [[nodiscard]] std::optional<size_t> IndexOf(uint64_t id) const
    {
        const auto at = std::find(model.ids.begin(), model.ids.end(), id);
        return at == model.ids.end() ? std::nullopt : std::optional<size_t>(static_cast<size_t>(at - model.ids.begin()));
    }
    // The tops at rest of the rows in view, by id.
    [[nodiscard]] std::vector<std::pair<uint64_t, float>> RestTops() const
    {
        std::vector<std::pair<uint64_t, float>> tops;
        for (size_t row = 0u; row < model.ids.size(); ++row)
            if (const std::optional<D2D1_RECT_F> rect = grid->GetVisibleRowRect(row); rect && rect->bottom > rect->top)
                tops.emplace_back(model.ids[row], rect->top);
        return tops;
    }
    // The data changes as `change` says and the Grid is told.
    template <typename Change> void ChangeData(Change&& change)
    {
        change(model.ids);
        grid->NotifyDataChanged();
    }
};

// The pixel rectangle where two frames differ ("none" when equal), for the failure messages.
[[nodiscard]] inline std::string DiffBox(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT width)
{
    if (a.size() != b.size() || width == 0u)
        return "sizes differ";
    size_t left = SIZE_MAX, top = SIZE_MAX, right = 0u, bottom = 0u, count = 0u;
    for (size_t at = 0u; at + 3u < a.size(); at += 4u)
        if (a[at] != b[at] || a[at + 1u] != b[at + 1u] || a[at + 2u] != b[at + 2u] || a[at + 3u] != b[at + 3u])
        {
            const size_t x = (at / 4u) % width, y = (at / 4u) / width;
            left = (std::min)(left, x), top = (std::min)(top, y), right = (std::max)(right, x), bottom = (std::max)(bottom, y);
            ++count;
        }
    return count == 0u ? std::string("none") : std::format("{} pixels in x {}..{}, y {}..{}", count, left, right, top, bottom);
}

[[nodiscard]] inline std::optional<float> TopOf(const std::vector<std::pair<uint64_t, float>>& tops, uint64_t id)
{
    for (const auto& [rowId, top] : tops)
        if (rowId == id)
            return top;
    return std::nullopt;
}

// The pixels of a fresh view (the transition off) of the same data, at rest.
[[nodiscard]] inline std::vector<uint8_t> FreshPixels(
    GraphicsFixture& gpu, const Model& source, UINT width = 640u, UINT height = 480u, std::optional<size_t> revealRow = std::nullopt)
{
    Model copy(0u);
    copy.ids = source.ids;
    GridView fresh(gpu, copy, false, width, height);
    if (revealRow)
    {
        fresh.grid->EnsureRowVisible(*revealRow);
        fresh.Frame();
    }
    return fresh.Pixels();
}

// The expected glide of a change: every row in view before and after moves from its old top to its new one.
[[nodiscard]] inline std::vector<std::string> CheckStartedGlide(GridView& view,
                                                                const std::vector<std::pair<uint64_t, float>>& before,
                                                                const std::vector<std::pair<uint64_t, float>>& after,
                                                                size_t& moved,
                                                                size_t& appeared)
{
    std::vector<std::string> failures;
    moved    = 0u;
    appeared = 0u;
    for (const auto& [id, top] : after)
    {
        const std::optional<float> old = TopOf(before, id);
        const float expected           = old ? *old - top : 0.0f;
        if (old && *old != top)
            ++moved;
        else if (! old)
            ++appeared;
        const float drawn = view.Offset(id);
        if (std::fabs(drawn - expected) > 0.01f)
            failures.push_back(std::format("row {}: drawn {} DIP from its place, expected {}", id, drawn, expected));
    }
    return failures;
}

// ---- 1. Off by default ------------------------------------------------------------------------------------------------------
// With the setter off (its default) a sort is drawn at once by the paint after it: no tick asked, no glide block, pixels equal a
// fresh view of the sorted data; the model calls of that paint are printed (the base's figures for the same scene).
inline void TestGridGlideOffChangesNothing(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, false);
    Check(! view.grid->IsLayoutTransitionEnabled(), "W5.5 Grid test 1: the layout transition is off by default");
    model.calls = {};
    view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
    const Calls atChange = model.calls;
    model.calls          = {};
    view.Frame();
    const Calls atPaint            = model.calls;
    const bool asked               = view.TickRequested();
    const size_t frames            = view.Settle();
    const std::vector<uint8_t> now = view.Pixels();
    const bool same                = now == FreshPixels(gpu, model);
    const size_t bytes             = DxUi::GridRowGlideAccess::HeldBytes(*view.grid);
    std::cout << "W5.5 Grid test 1 (off): sizeof(Grid) " << sizeof(DxUi::Grid) << " bytes; at the change " << atChange.Total() << " model calls; the paint "
              << atPaint.cells << " cells, " << atPaint.ids << " ids, " << atPaint.styles << " styles, " << atPaint.other << " other; tick asked " << asked
              << ", frames after " << frames << ", glide block " << bytes << " bytes, pixels equal a fresh view " << same << "\n";
    Check(! asked && frames == 0u && bytes == 0u && same, "W5.5 Grid test 1: with the setter off a sort is drawn at once, asks no frame and holds nothing");
}

// ---- 2. A sort --------------------------------------------------------------------------------------------------------------
// The state is final at the change; the first frame draws every row where it was drawn (the frame equals the frame before the
// change); at the frozen half every row is half way; at rest every row is at its place, the pixels equal a fresh view's, and no
// frame is asked.
inline void TestGridGlideAfterSort(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, true);
    const std::vector<uint8_t> beforePixels = view.Pixels();
    const auto before                       = view.RestTops();
    const size_t recorded                   = DxUi::GridRowGlideAccess::RecordedRows(*view.grid);
    // A sort that keeps each row's index parity (the rows' alternating fill follows the index): every row in view moves.
    view.ChangeData([](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 2, ids.begin() + 16); });
    const auto after = view.RestTops();
    view.Frame();
    size_t moved = 0u, appeared = 0u;
    std::vector<std::string> failures      = CheckStartedGlide(view, before, after, moved, appeared);
    const std::vector<uint8_t> firstPixels = view.Pixels();
    const bool firstEqualsBefore           = firstPixels == beforePixels;
    const std::string difference           = DiffBox(firstPixels, beforePixels, view.width);
    const bool asked                       = view.TickRequested();
    const size_t gliding                   = DxUi::GridRowGlideAccess::MovingRows(*view.grid);
    std::cout << "W5.5 Grid test 2 (sort): " << recorded << " rows recorded, " << moved << " glide, " << appeared << " appear; the first frame against the "
              << "frame before the change: " << difference << "; tick asked " << asked << ", rows gliding " << gliding << "\n";
    if (moved != 16u || ! firstEqualsBefore || ! asked)
        failures.push_back("the first frame does not draw the sixteen rows where they were drawn");
    // The frozen half.
    DxUi::Detail::SetLayoutGlideFrozenForTest(0.5f);
    view.view.MarkDirty();
    view.Frame();
    size_t halfWay = 0u;
    for (const auto& [id, top] : after)
        if (const std::optional<float> old = TopOf(before, id); old && std::fabs(view.Offset(id) - std::round((*old - top) * 0.5f)) <= 0.01f)
            ++halfWay;
    DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt);
    std::cout << "W5.5 Grid test 2: at the frozen half " << halfWay << " of " << moved << " rows are half way\n";
    if (halfWay != moved)
        failures.push_back("a row is not half way at the frozen half");
    const size_t frames = view.Settle();
    const bool atRest   = ! view.Gliding() && ! view.TickRequested();
    const bool equal    = view.Pixels() == FreshPixels(gpu, model);
    std::cout << "W5.5 Grid test 2: settled after " << frames << " frames, at rest " << atRest << ", pixels equal a fresh view " << equal << "\n";
    if (frames < 8u || ! atRest || ! equal)
        failures.push_back("the glide does not land at rest on the fresh view's pixels");
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 2: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 2: after a sort the rows glide from where they were drawn to their places");
}

// ---- 3. An insert above the view, an insert in it, a removal -------------------------------------------------------------
inline void TestGridGlideAfterInsertAndRemoval(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    struct Case
    {
        const char* name;
        std::optional<size_t> reveal; // a row the view scrolls to first
        std::function<void(std::vector<uint64_t>&)> change;
        size_t moved;
        size_t appeared;
    };
    const Case cases[]{
        {"insert above the view", 25u, [](std::vector<uint64_t>& ids) { ids.insert(ids.begin(), 999u); }, 15u, 1u},
        {"insert in the view", std::nullopt, [](std::vector<uint64_t>& ids) { ids.insert(ids.begin() + 5, 999u); }, 10u, 1u},
        {"removal", std::nullopt, [](std::vector<uint64_t>& ids) { ids.erase(ids.begin() + 3); }, 12u, 1u},
    };
    for (const Case& test : cases)
    {
        Model model(40u);
        GridView view(gpu, model, true);
        if (test.reveal)
        {
            view.grid->EnsureRowVisible(*test.reveal);
            view.Frame();
            view.Settle();
        }
        const auto before = view.RestTops();
        view.ChangeData(test.change);
        const auto after = view.RestTops();
        view.Frame();
        size_t moved = 0u, appeared = 0u;
        for (const std::string& failure : CheckStartedGlide(view, before, after, moved, appeared))
            failures.push_back(std::format("{}: {}", test.name, failure));
        const size_t frames = view.Settle();
        const bool equal    = view.Pixels() == FreshPixels(gpu, model, 640u, 480u, test.reveal);
        std::cout << "W5.5 Grid test 3 (" << test.name << "): " << moved << " rows glide, " << appeared << " appear; settled after " << frames
                  << " frames, at rest " << ! view.Gliding() << ", pixels equal a fresh view " << equal << "\n";
        if (moved != test.moved || appeared != test.appeared || frames < 8u || view.Gliding() || view.TickRequested() || ! equal)
            failures.push_back(std::format(
                "{}: {} rows glide (expected {}), {} appear (expected {}), {} frames", test.name, moved, test.moved, appeared, test.appeared, frames));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 3: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 3: after an insert above or in the view and a removal the rows in view glide, the others appear");
}

// ---- 4. No glide: ids that are row indices; more rows in view than the record holds -------------------------------------
inline void TestGridGlideWithoutIdsOrWithTooManyRows(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    {
        Model model(40u);
        model.stableIds = false; // IGridModel::GetStableRowId: the row index
        GridView view(gpu, model, true);
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
        view.Frame();
        const bool equal = view.Pixels() == FreshPixels(gpu, model);
        std::cout << "W5.5 Grid test 4 (default ids): gliding " << view.Gliding() << ", tick asked " << view.TickRequested() << ", pixels equal a fresh view "
                  << equal << "\n";
        if (view.Gliding() || view.TickRequested() || ! equal)
            failures.push_back("a model without stable ids glides");
    }
    {
        Model model(200u);
        GridView view(gpu, model, true, 400u, 32u + 135u * 28u);
        const size_t recorded = DxUi::GridRowGlideAccess::RecordedRows(*view.grid);
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
        view.Frame();
        std::cout << "W5.5 Grid test 4 (135 rows in view): " << recorded << " recorded, gliding " << view.Gliding() << ", tick asked " << view.TickRequested()
                  << "\n";
        if (recorded != 0u || view.Gliding() || view.TickRequested())
            failures.push_back("more rows in view than the record holds glide");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 4: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 4: a model without stable ids and a view of more than 128 rows draw the change at once");
}

// ---- 5. Landings ----------------------------------------------------------------------------------------------------------
// "Never": a cause before the change, then the change and a frame: nothing glides and no frame is asked. "Lands": a glide in
// flight, the cause, then one frame: nothing glides, and no frame is asked after it.
inline void TestGridGlideLandings(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto sort = [](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); };
    using Cause     = std::function<void(GridView&)>;
    const std::vector<std::pair<const char*, Cause>> causes{
        {"reduced motion", [](GridView& view) { view.SetReducedMotion(true); }},
        {"the Reduce form", [](GridView& view) { view.SetReducedMotion(true, DxUi::MotionMode::Reduce); }},
        {"hidden",
         [](GridView& view)
    {
        view.grid->SetVisible(false);
        view.grid->SetVisible(true);
    }},
        {"disabled", [](GridView& view) { view.grid->SetEnabled(false); }},
        {"new model", [](GridView& view) { view.grid->SetModel(&view.model); }},
        {"columns",
         [](GridView& view)
    {
        const std::vector<DxUi::GridColumnLayoutEntry> layout{{L"a", 1u, 150.0f}, {L"b", 0u, 150.0f}, {L"c", 2u, 150.0f}, {L"d", 3u, 150.0f}};
        view.grid->ApplyColumnLayout(layout);
    }},
        {"row height", [](GridView& view) { view.grid->SetRowHeightDip(32.0f); }},
        {"size", [](GridView& view) { view.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 620.0f, 470.0f)); }},
        {"DPI",
         [](GridView& view)
    {
        view.dpi = 120.0f;
        view.Frame();
    }},
        {"density", [](GridView& view) { view.grid->SetDensity(DxUi::Density::Compact); }},
        {"flow direction", [](GridView& view) { view.grid->SetFlowDirection(DxUi::FlowDirection::RightToLeft); }},
        {"scroll by the application", [](GridView& view) { view.grid->EnsureRowVisible(30u); }},
    };
    for (const auto& [what, cause] : causes)
    {
        {
            // The cause since the last paint (the DPI: the next frame's), then the change; the next frame draws both.
            Model model(40u);
            GridView view(gpu, model, true);
            if (std::string_view(what) == "hidden")
            {
                view.grid->SetVisible(false);
                view.ChangeData(sort);
                view.grid->SetVisible(true);
            }
            else
            {
                if (std::string_view(what) == "DPI")
                    view.dpi = 120.0f;
                else
                    cause(view);
                view.ChangeData(sort);
            }
            view.Frame();
            const bool moving = view.Gliding();
            const bool asked  = view.TickRequested();
            std::cout << "W5.5 Grid test 5 (never: " << what << "): gliding " << moving << ", tick asked " << asked << "\n";
            if (moving || asked)
                failures.push_back(std::format("{} before the change: the change glides", what));
        }
        {
            Model model(40u);
            GridView view(gpu, model, true);
            view.ChangeData(sort);
            view.Frame();
            view.Advance(16u);
            view.Advance(16u);
            const bool before = view.Gliding();
            cause(view);
            // Hidden, the Grid also frees the glide's block (its next whole paint makes it again).
            if (std::string_view(what) == "hidden" && DxUi::GridRowGlideAccess::HeldBytes(*view.grid) != 0u)
                failures.push_back("hidden, the Grid keeps the glide's block");
            view.Advance(16u);
            const bool after = view.Gliding();
            view.Advance(16u);
            const bool asked = view.TickRequested();
            std::cout << "W5.5 Grid test 5 (lands: " << what << "): gliding before " << before << ", after " << after << ", a frame later tick asked " << asked
                      << "\n";
            if (! before || after || asked)
                failures.push_back(std::format("{} does not land the glide at once", what));
        }
    }
    {
        // Before the first paint, and in no host.
        Model model(40u);
        GridView view(gpu, model, true, 640u, 480u, false);
        view.ChangeData(sort);
        view.Frame();
        std::cout << "W5.5 Grid test 5 (never: before the first paint): gliding " << view.Gliding() << ", tick asked " << view.TickRequested() << "\n";
        if (view.Gliding())
            failures.push_back("a change before the first paint glides");
    }
    {
        // The setter turned off, and the Grid taken out of its host, under a glide.
        Model model(40u);
        GridView view(gpu, model, true);
        view.ChangeData(sort);
        view.Frame();
        view.Advance(16u);
        const bool before = view.Gliding();
        view.grid->SetLayoutTransitionEnabled(false);
        const size_t bytes = DxUi::GridRowGlideAccess::HeldBytes(*view.grid);
        view.Advance(16u);
        const bool asked = view.TickRequested();
        const bool equal = view.Pixels() == FreshPixels(gpu, model);
        std::cout << "W5.5 Grid test 5 (lands: setter off): gliding before " << before << ", block " << bytes << " bytes, a frame later tick asked " << asked
                  << ", pixels at rest " << equal << "\n";
        if (! before || bytes != 0u || asked || ! equal)
            failures.push_back("turning the setter off does not land the glide");
        view.grid->SetLayoutTransitionEnabled(true);
        view.view.MarkDirty(); // the block comes back at the next whole paint
        view.Frame();
        view.ChangeData(sort);
        view.Frame();
        const bool again                     = view.Gliding();
        std::unique_ptr<DxUi::Control> taken = view.root->TakeChild(0u);
        static_cast<void>(view.root->CompactChildren());
        const bool out = DxUi::GridRowGlideAccess::IsGliding(*static_cast<DxUi::Grid*>(taken.get()));
        view.Advance(16u);
        std::cout << "W5.5 Grid test 5 (lands: out of its host): gliding before " << again << ", after " << out << ", a frame later tick asked "
                  << view.TickRequested() << "\n";
        if (! again || out || view.TickRequested())
            failures.push_back("taken out of its host, the Grid keeps gliding");
        view.grid = nullptr;
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 5: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 5: nothing glides where it must not, and every landing cause lands at once with no frame after");
}

// ---- 6. The state is at once --------------------------------------------------------------------------------------------
// From the change on (before any frame, and in the first frame of the glide) the hit test, the selection, the focus, the row
// rectangles and UI Automation's element and rectangle at a row's place are those of the rows at rest.
inline void TestGridGlideStateAtOnce(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, true);
    AccessibilityBuildCost::Client client(view.view, 0x5C2B55u, view.width, view.height);
    static_cast<void>(client.Publish());
    view.grid->SetFocusedRowId(1003u);
    static_cast<void>(view.grid->RequestSelectRow(3u, 0u));
    view.Frame();
    std::vector<std::string> failures;
    const auto check = [&](const char* when)
    {
        const std::optional<size_t> selected  = view.IndexOf(1003u); // row 3 moves to row 12
        const std::optional<D2D1_RECT_F> rect = selected ? view.grid->GetVisibleRowRect(*selected) : std::nullopt;
        if (! selected || ! rect)
        {
            failures.push_back(std::format("{}: the selected row is not in view", when));
            return;
        }
        const D2D1_POINT_2F center{(rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f};
        const std::optional<size_t> hit = view.grid->FindRowAtPoint(DxUi::PointDip{center.x, center.y});
        const bool selection            = view.grid->IsRowSelected(*selected) && ! view.grid->IsRowSelected(3u);
        const bool focus                = view.grid->GetFocusedRowId() == std::optional<uint64_t>(1003u);
        static_cast<void>(client.Publish());
        wil::com_ptr_nothrow<IRawElementProviderFragment> element;
        Hr(client.Provider()->ElementProviderFromPoint(center.x, center.y, element.put()), "W5.5 Grid test 6: UIA element from point");
        UiaRect bounds{};
        if (element)
            Hr(element->get_BoundingRectangle(&bounds), "W5.5 Grid test 6: UIA bounding rectangle");
        const bool uia = element && std::fabs(bounds.top - static_cast<double>(rect->top)) <= 0.5 &&
                         std::fabs(bounds.height - static_cast<double>(rect->bottom - rect->top)) <= 0.5;
        std::cout << "W5.5 Grid test 6 (" << when << "): row 1003 at index " << *selected << ", top " << rect->top << "; hit " << (hit ? *hit : 999u)
                  << ", selected " << selection << ", focused " << focus << ", UIA rectangle top " << bounds.top << " height " << bounds.height
                  << "; drawn offset " << view.Offset(1003u) << "\n";
        if (hit != selected || ! selection || ! focus || ! uia)
            failures.push_back(std::format("{}: the state is not the rows' at rest", when));
    };
    view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
    check("at the change");
    view.Frame();
    check("in the first frame");
    if (! view.Gliding() || view.Offset(1003u) == 0.0f)
        failures.push_back("the selected row does not glide");
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 6: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 6: the hit test, selection, focus, row rectangles and UI Automation use the rows at rest from the change on");
}

// ---- 7. A second change under a glide -------------------------------------------------------------------------------------
// The second change starts every row from where it is drawn: in its first frame each row in view before and after is drawn at
// the place it was drawn just before the change.
inline void TestGridGlideSecondChangeKeepsPlaces(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, true);
    view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
    view.Frame();
    for (int frame = 0; frame < 4; ++frame)
        view.Advance(16u);
    std::vector<std::pair<uint64_t, float>> drawn;
    for (const auto& [id, top] : view.RestTops())
        drawn.emplace_back(id, top + view.Offset(id));
    view.ChangeData([](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 4, ids.begin() + 16); });
    view.Frame();
    size_t kept = 0u, jumped = 0u;
    for (const auto& [id, top] : view.RestTops())
        if (const std::optional<float> was = TopOf(drawn, id))
            (std::fabs(top + view.Offset(id) - *was) <= 0.01f ? kept : jumped) += 1u;
    const size_t frames = view.Settle();
    std::cout << "W5.5 Grid test 7 (second change): " << kept << " rows drawn where they were, " << jumped << " jumped; settled after " << frames
              << " frames\n";
    Check(kept == 16u && jumped == 0u && ! view.Gliding(), "W5.5 Grid test 7: a second change under a glide starts every row from where it is drawn");
}

// ---- 8. Frames ---------------------------------------------------------------------------------------------------------------
// Two views in lockstep at 60 Hz, at 96 and 120 DPI: one paints its regions, the other whole frames from a fresh preparation.
// The pointer enters a row at the third frame (a hover fill) and selects a row at the sixth (a selection look), both under the
// glide. Every frame of the glide and two after it are equal; every glide frame of the region view repaints the body alone (no
// whole frame, no more pixels than the body holds). The Grid is 220 DIP tall in a 640 x 480 view: a region over half the view is
// painted whole by the host whatever its source. The model calls of one glide frame are printed.
inline void TestGridGlideRegionFramesEqualWholeFrames(GraphicsFixture& gpu)
{
    const auto whole = [](auto&& operation)
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        operation();
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
    };
    constexpr float kTallDip = 220.0f;
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 120.0f})
    {
        const UINT side = static_cast<UINT>(std::lround(640.0f * dpi / 96.0f));
        const UINT tall = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
        Model regionModel(40u);
        Model wholeModel(40u);
        std::optional<GridView> regions;
        std::optional<GridView> full;
        regions.emplace(gpu, regionModel, true, side, tall, false);
        regions->dpi = dpi;
        regions->grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, kTallDip));
        regions->Frame();
        regions->Settle();
        whole([&]
        {
            full.emplace(gpu, wholeModel, true, side, tall, false);
            full->dpi = dpi;
            full->grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, kTallDip));
            full->Frame();
            full->Settle();
        });
        const auto sort = [](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 2, ids.begin() + 16); };
        regions->ChangeData(sort);
        whole([&] { full->ChangeData(sort); });
        const double scale    = dpi / 96.0;
        const uint64_t bodyPx = static_cast<uint64_t>(std::ceil(640.0 * scale) * std::ceil((kTallDip - 32.0) * scale));
        size_t frames = 0u, glideFrames = 0u, differing = 0u, overBody = 0u, restFrames = 0u;
        Calls frameCalls{};
        for (size_t step = 0u; step < 80u; ++step)
        {
            const bool moving = regions->Gliding();
            if (step == 3u || step == 6u)
            {
                const auto pointer = [&](GridView& view, DxUi::PointerAction action)
                {
                    DxUi::PointerEvent event{};
                    event.xPixels = static_cast<float>(std::round(200.0 * scale));
                    event.yPixels = static_cast<float>(std::round((32.0 + 28.0 * (step == 3u ? 4.5 : 2.5)) * scale));
                    event.action  = action;
                    static_cast<void>(view.view.DispatchPointer(event));
                };
                pointer(*regions, DxUi::PointerAction::Move);
                whole([&] { pointer(*full, DxUi::PointerAction::Move); });
                if (step == 6u)
                {
                    for (const DxUi::PointerAction action : {DxUi::PointerAction::Down, DxUi::PointerAction::Up})
                    {
                        pointer(*regions, action);
                        whole([&] { pointer(*full, action); });
                    }
                }
            }
            regionModel.calls = {};
            const DxUi::Detail::WorkCounterScope scope;
            if (step == 0u)
                regions->Frame();
            else
                regions->Advance(16u);
            const DxUi::Detail::WorkCounters delta = scope.Delta();
            if (step == 2u)
                frameCalls = regionModel.calls;
            whole([&]
            {
                if (step == 0u)
                    full->Frame();
                else
                    full->Advance(16u);
            });
            ++frames;
            glideFrames += moving ? 1u : 0u;
            if (regions->Pixels() != full->Pixels())
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: the region frame differs from the whole frame", dpi, step));
            }
            // The pointer's own frames (3 and 6) repaint what the hover and the click change besides.
            if (step != 0u && step != 3u && step != 6u && moving && (delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted > bodyPx))
            {
                ++overBody;
                failures.push_back(std::format("{} DPI frame {}: painted {} pixels (whole {}), the body holds {}",
                                               dpi,
                                               step,
                                               delta.frame.pixelsPainted,
                                               delta.frame.paintRegionFull,
                                               bodyPx));
            }
            restFrames = moving || regions->TickRequested() ? 0u : restFrames + 1u;
            if (step > 6u && restFrames >= 2u)
                break;
        }
        std::cout << "W5.5 Grid test 8 (" << dpi << " DPI): " << frames << " frames compared (" << glideFrames << " of the glide), " << differing << " differ; "
                  << overBody << " glide frames painted beyond the body; one glide frame asked " << frameCalls.cells << " cells, " << frameCalls.ids << " ids, "
                  << frameCalls.styles << " styles, " << frameCalls.other << " other\n";
        if (glideFrames < 8u)
            failures.push_back(std::format("{} DPI: the rows did not glide", dpi));
        regions.reset();
        whole([&] { full.reset(); });
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 8: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 8: glide frames equal whole frames, a hover and a selection under the glide included, and repaint the body alone");
}

// ---- 9. Allocations, bytes ----------------------------------------------------------------------------------------------
// Once warm (one glide made, then undone), the same glide's frames (each tick and preparation, from the frame after the change
// to the settle) allocate nothing in Release. A Debug build's region paint of a Grid allocates (its diagnostics) on every frame,
// a hover frame at rest as much: there no glide frame may allocate more than that hover frame. The block's bytes and
// sizeof(Grid) are printed.
inline void TestGridGlideAllocatesNothing(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, true);
    view.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 220.0f)); // region frames (test 8)
    view.Frame();
    view.Settle();
    const auto sort = [](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 2, ids.begin() + 16); };
    view.ChangeData(sort);
    view.Frame();
    view.Settle();
    const auto unsort = [](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 14, ids.begin() + 16); };
    view.ChangeData(unsort); // back: the second sort draws what the first drew
    view.Frame();
    view.Settle();
    view.ChangeData(sort);
    view.Frame();
    const bool gliding  = view.Gliding();
    const bool counting = std::exchange(countAllocations, true);
    const size_t before = allocations;
    size_t frames = 0u, mostInFrame = 0u;
    for (; frames < 300u && view.TickRequested(); ++frames)
    {
        const size_t frameBefore = allocations;
        view.Advance(16u);
        mostInFrame = (std::max)(mostInFrame, allocations - frameBefore);
    }
    const size_t made = allocations - before;
    // A hover fill's frame at rest, for comparison.
    DxUi::PointerEvent event{};
    event.xPixels = 200.0f;
    event.yPixels = 32.0f + 28.0f * 1.5f;
    event.action  = DxUi::PointerAction::Move;
    static_cast<void>(view.view.DispatchPointer(event));
    const size_t restBefore = allocations;
    view.Advance(16u);
    const size_t restMade = allocations - restBefore;
    countAllocations      = counting;
    std::cout << "W5.5 Grid test 9: " << frames << " glide frames made " << made << " allocations (at most " << mostInFrame << " in one; a hover frame at rest "
              << restMade << "); the glide block holds " << DxUi::GridRowGlideAccess::HeldBytes(*view.grid) << " bytes at rest; sizeof(Grid) "
              << sizeof(DxUi::Grid) << " bytes\n";
#ifdef NDEBUG
    const bool allocatesNothing = made == 0u;
#else
    const bool allocatesNothing = mostInFrame <= restMade;
#endif
    Check(gliding && frames >= 8u && allocatesNothing, "W5.5 Grid test 9: once warm, a glide's frames allocate nothing");
}

// ---- 11. UI Automation ------------------------------------------------------------------------------------------------------
// With a UI Automation client, the glide changes nothing it reads: after the change's own paint, no frame of the glide, no
// landing forced in flight (the setter turned off, the host resetting its interaction state) and no frame after makes an undeclared invalidation or a
// whole publication.
inline void TestGridGlideDeclaresItsFrames(GraphicsFixture& gpu)
{
    Model model(40u);
    GridView view(gpu, model, true);
    AccessibilityBuildCost::Client client(view.view, 0x5C2B56u, view.width, view.height);
    static_cast<void>(client.Publish());
    DxUi::PointerEvent over{};
    over.xPixels        = 200.0f;
    over.yPixels        = 32.0f + 28.0f * 13.5f;
    over.action         = DxUi::PointerAction::Move;
    const auto sort     = [](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 2, ids.begin() + 16); };
    uint64_t undeclared = 0u, wholeBuilds = 0u, publications = 0u;
    size_t frames         = 0u;
    size_t steps          = 0u;
    int round             = 0;
    bool firstAfterChange = false, inReset = false, afterReset = false;
    bool glided         = true;
    bool landed         = true;
    const auto measured = [&](auto&& step)
    {
        const DxUi::Detail::WorkCounterScope work;
        step();
        static_cast<void>(client.Publish());
        const DxUi::Detail::WorkCounters delta = work.Delta();
        // Counted: every step but the host's reset (its own hover exit is undeclared, as without a glide), and no whole build but
        // the first publication after a change (the data changed).
        if (round != 2 || ! inReset)
            undeclared += delta.accessibility.undeclaredInvalidations;
        if (! firstAfterChange && ! (round == 2 && afterReset))
            wholeBuilds += delta.accessibility.snapshotBuilds;
        firstAfterChange = false;
        if (inReset)
            inReset = false;
        else if (afterReset)
            afterReset = true;
        publications += delta.accessibility.incrementalPublications;
        if (delta.accessibility.undeclaredInvalidations != 0u || delta.accessibility.snapshotBuilds != 0u)
            std::cout << "W5.5 Grid test 11: step " << steps << ": undeclared " << delta.accessibility.undeclaredInvalidations << ", whole builds "
                      << delta.accessibility.snapshotBuilds << "\n";
        ++steps;
    };
    // 1. A glide to its landing. 2. The setter turned off in flight. 3. The host resets its
    // interaction state in flight, the pointer over a row.
    for (; round < 3; ++round)
    {
        if (round == 2)
        {
            static_cast<void>(view.view.DispatchPointer(over)); // the Grid is hovered
            view.Settle();
            static_cast<void>(client.Publish());
        }
        view.ChangeData(sort);
        view.Frame(); // the change's own paint: the data changed
        static_cast<void>(client.Publish());
        glided           = glided && view.Gliding();
        firstAfterChange = true;
        if (round == 0)
            for (; frames < 300u && view.TickRequested(); ++frames)
                measured([&] { view.Advance(16u); });
        else
        {
            measured([&] { view.Advance(16u); });
            measured([&]
            {
                if (round == 1)
                    view.grid->SetLayoutTransitionEnabled(false);
                else
                {
                    inReset = true;
                    view.view.Controls().ResetInteractionState(); // the pointer is over the Grid
                    afterReset = true;                            // for the steps after it
                }
            });
            landed = landed && ! view.Gliding();
            measured([&] { view.Advance(16u); });
            view.grid->SetLayoutTransitionEnabled(true);
            view.view.MarkDirty();
            view.Frame();
            view.Settle();
            static_cast<void>(client.Publish());
        }
    }
    std::cout << "W5.5 Grid test 11: " << frames << " glide frames and two landings in flight: undeclared invalidations " << undeclared
              << ", whole publications built " << wholeBuilds << ", incremental publications " << publications << ", glided " << glided << ", landed " << landed
              << "\n";
    Check(glided && landed && frames >= 8u && undeclared == 0u && wholeBuilds == 0u,
          "W5.5 Grid test 11: the glide's frames and landings make no undeclared invalidation and no whole publication");
}

// ---- 10. Cost of one glide --------------------------------------------------------------------------------------------------
// A Grid of 4 columns at 1280 x 720 (24 rows in view), the sort with the transition off and on: frames and model calls from
// the change to rest.
inline void TestGridGlideCost(GraphicsFixture& gpu)
{
    for (const bool glide : {false, true})
    {
        Model model(60u);
        model.columnWidth = 300.0f;
        GridView view(gpu, model, glide, 1280u, 720u);
        model.calls = {};
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 24); });
        view.Frame();
        const Calls first   = model.calls;
        model.calls         = {};
        const size_t frames = view.Settle();
        const Calls rest    = model.calls;
        std::cout << "W5.5 Grid test 10 (1280 x 720, 4 columns, transition " << (glide && ! g_setterOff ? "on" : "off") << "): the change and its paint "
                  << first.cells << " cells, " << first.ids << " ids, " << first.styles << " styles, " << first.other << " other; then " << frames
                  << " frames: " << rest.cells << " cells, " << rest.ids << " ids, " << rest.styles << " styles, " << rest.other << " other ("
                  << (frames ? rest.cells / frames : 0u) << " cells and " << (frames ? rest.ids / frames : 0u) << " ids per frame)\n";
    }
}

// ---- 12. The application retires the Grid inside a landing's repaint request ---------------------------------------------
// An embedded host calls the application's requestPreparation at once from a direct call, and the application may retire the
// Grid there. Under a glide, each cause that lands it runs with a requestPreparation that takes the Grid out of its parent and
// destroys it; the view then goes on to rest. A glide frame (the Tick, which checks its lifetime) is the case already guarded.
// What it proves is seen under the sanitizer: no use after free.
struct GridDropper
{
    DxUi::Panel* root  = nullptr;
    DxUi::Grid** grid  = nullptr;
    bool armed         = false;
    bool dropped       = false;
    bool glidingAtDrop = false;
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<GridDropper*>(context);
        if (! self.armed || ! self.root || ! self.grid || ! *self.grid)
            return;
        self.armed                           = false;
        self.glidingAtDrop                   = DxUi::GridRowGlideAccess::IsGliding(**self.grid);
        *self.grid                           = nullptr;
        std::unique_ptr<DxUi::Control> taken = self.root->TakeChild(0u);
        self.dropped                         = taken != nullptr;
    }
};

// Collapses the group the application asks for, publishing nothing (the Grid reads the toggle afresh).
struct GroupToggles final : public DxUi::IGridDelegate
{
    Model* model = nullptr;
    using DxUi::IGridDelegate::OnGridGroupToggled;
    void OnGridGroupToggled(DxUi::Grid&, uint64_t, bool collapsed) override
    {
        model->collapsed = collapsed;
    }
};

inline void TestGridGlideLandingsLetTheApplicationRetireTheGrid(GraphicsFixture& gpu)
{
    using Step = std::function<void(GridView&)>;
    struct Case
    {
        const char* what = "";
        Step setup;
        Step cause;
        bool grouped = false;
    };
    const auto pointer = [](GridView& view, DxUi::PointerAction action)
    {
        DxUi::PointerEvent event{};
        event.xPixels = 200.0f;
        event.yPixels = 32.0f + 28.0f * 3.5f;
        event.action  = action;
        static_cast<void>(view.view.DispatchPointer(event));
    };
    const std::vector<Case> cases{
        {"hidden", {}, [](GridView& view) { view.grid->SetVisible(false); }},
        {"an ancestor hidden", {}, [](GridView& view) { view.root->SetVisible(false); }},
        {"disabled", {}, [](GridView& view) { view.grid->SetEnabled(false); }},
        {"new model", {}, [](GridView& view) { view.grid->SetModel(&view.model); }},
        {"a data change in reduced motion", [](GridView& view) { view.SetReducedMotion(true); }, [](GridView& view) { view.grid->NotifyDataChanged(); }},
        {"a data change under the Reduce form",
         [](GridView& view) { view.SetReducedMotion(true, DxUi::MotionMode::Reduce); },
         [](GridView& view) { view.grid->NotifyDataChanged(); }},
        {"the host's reset, the Grid captured",
         [pointer](GridView& view) { pointer(view, DxUi::PointerAction::Down); },
         [](GridView& view) { view.view.Controls().ResetInteractionState(); }},
        {"the host's reset, the Grid hovered",
         [pointer](GridView& view) { pointer(view, DxUi::PointerAction::Move); },
         [](GridView& view) { view.view.Controls().ResetInteractionState(); }},
        {"a group toggled by the application",
         {},
         [](GridView& view)
    {
        const DxUi::GridGroupLayoutEntry collapse[]{{7u, true}};
        view.grid->ApplyGroupLayout(collapse);
    },
         true},
        {"a glide frame",
         {},
         [](GridView& view)
    {
        view.clockMs += 16u;
        static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
    }},
    };
    std::vector<std::string> failures;
    for (const Case& test : cases)
    {
        Model model(40u);
        model.groups = test.grouped ? 1u : 0u;
        GroupToggles toggles;
        toggles.model = &model;
        GridDropper dropper;
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &GridDropper::Request;
        callbacks.context            = &dropper;
        GridView view(gpu, model, true, 640u, 480u, true, callbacks);
        dropper.root = view.root;
        dropper.grid = &view.grid;
        if (test.grouped)
            view.grid->SetDelegate(&toggles);
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 16); });
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        if (test.setup)
            test.setup(view);
        view.Frame(); // the setup's repaint: the next request is the cause's
        const bool gliding = view.Gliding();
        dropper.armed      = true;
        test.cause(view);
        dropper.armed = false;
        static_cast<void>(view.root->CompactChildren());
        view.root->SetVisible(true);
        view.Frame();
        const size_t frames = view.Settle();
        std::cout << "W5.5 Grid test 12 (" << test.what << "): gliding at the cause " << gliding << ", retired " << dropper.dropped << " (still gliding then "
                  << dropper.glidingAtDrop << "), the view settled after " << frames << " frames\n";
        if (! gliding || ! dropper.dropped || view.grid)
            failures.push_back(std::format("{}: the application did not retire the gliding Grid", test.what));
    }
    // The same causes with an application that keeps the Grid: a landing asks no repaint itself, so the cause's own must cover
    // the whole Grid. It is 220 DIP tall in the 640 x 480 view, so a repaint of its body alone would be a smaller region.
    constexpr float kTallDip   = 220.0f;
    constexpr uint64_t kGridPx = static_cast<uint64_t>(640.0f * kTallDip);
    for (const Case& test : cases)
    {
        if (std::string_view(test.what) == "a glide frame")
            continue;
        Model model(40u);
        model.groups = test.grouped ? 1u : 0u;
        GroupToggles toggles;
        toggles.model = &model;
        GridView view(gpu, model, true, 640u, 480u, false);
        view.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, kTallDip));
        if (test.grouped)
            view.grid->SetDelegate(&toggles);
        view.Frame();
        view.Settle();
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 6); });
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        if (test.setup)
            test.setup(view);
        view.Frame();
        const bool gliding = view.Gliding();
        test.cause(view);
        const bool landed = ! view.Gliding();
        const DxUi::Detail::WorkCounterScope scope;
        view.Frame();
        const DxUi::Detail::WorkCounters delta = scope.Delta();
        const bool whole                       = delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted >= kGridPx;
        std::cout << "W5.5 Grid test 12 (" << test.what << ", the Grid kept): gliding at the cause " << gliding << ", landed " << landed
                  << ", the next frame paints " << delta.frame.pixelsPainted << " pixels (the Grid " << kGridPx << "), whole view "
                  << delta.frame.paintRegionFull << '\n';
        if (! gliding || ! landed || ! whole)
            failures.push_back(std::format("{}: the landing's cause did not repaint the whole Grid", test.what));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 12: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 12: the application retires the Grid inside the request of any landing and the view goes on");
}

// ---- 13. A second change after region frames ----------------------------------------------------------------------------
// Test 7 on a Grid 220 DIP tall in a 640 x 480 view, whose glide frames are region paints (the body alone, asserted): a second
// change while the first glide runs, and one after it landed, start every row from where the frame before drew it. A third
// pass lands the first glide by disabling and enabling the Grid and changes the data again with no paint between, so the
// record kept through the landing is the one the change reads: every row starts from where the landing put it. That pass
// covers a path that was already right; it did not fail before it was written.
inline void TestGridGlideSecondChangeAfterRegionFrames(GraphicsFixture& gpu)
{
    constexpr float kTallDip   = 220.0f;
    constexpr uint64_t kBodyPx = static_cast<uint64_t>(640.0f * (kTallDip - 32.0f));
    std::vector<std::string> failures;
    enum class Landing
    {
        None,
        ByFrames,
        BySetters
    };
    for (const Landing landing : {Landing::None, Landing::ByFrames, Landing::BySetters})
    {
        const bool landed      = landing == Landing::ByFrames;
        const char* const when = landing == Landing::None       ? "under the first"
                                 : landing == Landing::ByFrames ? "after the first landed"
                                                                : "after the setters landed the first, no paint between";
        Model model(40u);
        GridView view(gpu, model, true, 640u, 480u, false);
        view.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, kTallDip));
        view.Frame();
        view.Settle();
        view.ChangeData([](std::vector<uint64_t>& ids) { std::rotate(ids.begin(), ids.begin() + 2, ids.begin() + 16); });
        view.Frame();
        size_t regionFrames = 0u, wholeFrames = 0u;
        const auto frame = [&]
        {
            const DxUi::Detail::WorkCounterScope scope;
            view.Advance(16u);
            const DxUi::Detail::WorkCounters delta = scope.Delta();
            (delta.frame.paintRegionFull == 0u && delta.frame.pixelsPainted <= kBodyPx ? regionFrames : wholeFrames) += 1u;
        };
        for (int step = 0; step < 4; ++step)
            frame();
        while (landed && view.TickRequested() && regionFrames + wholeFrames < 300u)
            frame();
        const bool gliding  = view.Gliding();
        size_t offAtLanding = 0u; // rows the last frame drew away from the places the setters' landing puts them
        if (landing == Landing::BySetters)
        {
            for (const auto& [id, top] : view.RestTops())
                offAtLanding += std::fabs(view.Offset(id)) > 0.01f ? 1u : 0u;
            view.grid->SetEnabled(false);
            view.grid->SetEnabled(true);
            if (view.Gliding())
                failures.push_back(std::format("{}: the setters did not land the first glide", when));
        }
        std::vector<std::pair<uint64_t, float>> drawn;
        for (const auto& [id, top] : view.RestTops())
            drawn.emplace_back(id, top + view.Offset(id));
        view.ChangeData([](std::vector<uint64_t>& ids) { std::reverse(ids.begin(), ids.begin() + 7); });
        view.Frame();
        size_t kept = 0u, jumped = 0u;
        for (const auto& [id, top] : view.RestTops())
            if (const std::optional<float> was = TopOf(drawn, id))
                (std::fabs(top + view.Offset(id) - *was) <= 0.01f ? kept : jumped) += 1u;
        const bool glides   = view.Gliding();
        const size_t frames = view.Settle();
        std::cout << "W5.5 Grid test 13 (second change " << when << "): " << regionFrames << " region frames, " << wholeFrames
                  << " whole; gliding at the change " << gliding << "; " << kept << " rows drawn where they were, " << jumped << " jumped; the second glides "
                  << glides << ", settled after " << frames << " frames";
        if (landing == Landing::BySetters)
            std::cout << "; " << offAtLanding << " rows were still off their places at the landing";
        std::cout << '\n';
        if (wholeFrames != 0u || regionFrames < 4u)
            failures.push_back(std::format("{}: the glide's frames are not region paints", when));
        if (gliding == landed)
            failures.push_back(std::format("{}: the first glide is not where the scene needs it", when));
        if (kept < 7u || jumped != 0u || ! glides || view.Gliding())
            failures.push_back(std::format("{}: {} rows jumped at the second change", when, jumped));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Grid test 13: " << failure << '\n';
    Check(failures.empty(), "W5.5 Grid test 13: after region frames, a second change starts every row from where it is drawn");
}

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestGridGlideOffChangesNothing", &TestGridGlideOffChangesNothing},
    {L"TestGridGlideAfterSort", &TestGridGlideAfterSort},
    {L"TestGridGlideAfterInsertAndRemoval", &TestGridGlideAfterInsertAndRemoval},
    {L"TestGridGlideWithoutIdsOrWithTooManyRows", &TestGridGlideWithoutIdsOrWithTooManyRows},
    {L"TestGridGlideLandings", &TestGridGlideLandings},
    {L"TestGridGlideStateAtOnce", &TestGridGlideStateAtOnce},
    {L"TestGridGlideSecondChangeKeepsPlaces", &TestGridGlideSecondChangeKeepsPlaces},
    {L"TestGridGlideRegionFramesEqualWholeFrames", &TestGridGlideRegionFramesEqualWholeFrames},
    {L"TestGridGlideAllocatesNothing", &TestGridGlideAllocatesNothing},
    {L"TestGridGlideCost", &TestGridGlideCost},
    {L"TestGridGlideDeclaresItsFrames", &TestGridGlideDeclaresItsFrames},
    {L"TestGridGlideLandingsLetTheApplicationRetireTheGrid", &TestGridGlideLandingsLetTheApplicationRetireTheGrid},
    {L"TestGridGlideSecondChangeAfterRegionFrames", &TestGridGlideSecondChangeAfterRegionFrames},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-grid-rows-glide <name|all> [--setter-off]: returns 1 for an unknown name.
inline int Run(GraphicsFixture& gpu, std::wstring_view name)
{
    bool ran = false;
    for (const auto& [testName, test] : kTests)
    {
        if (name == L"all" || name == testName)
        {
            test(gpu);
            ran = true;
        }
    }
    if (! ran)
        std::wcerr << L"unknown Grid rows glide test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace GridRowGlideTests
