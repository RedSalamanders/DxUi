#pragma once
// Crisp geometry of the Grid (plan item W5.13, review findings L1 to L4) on the embedded view, WARP. Included by
// Embedded.Tests.CrispGeometry.h after Embedded.Tests.IncrementalParity.h and Support.Tests.CrispGeometry.h;
// `DxUi.EmbeddedTests.exe --test-crisp-geometry` runs it with the other W5.13 tests.
//
// - TestGridBorderWholeUnderFractionalOffset (L1): under a render-transform slide of 0.4 device pixel in X, the border's
//   right outer column (the partial one) and its bottom row up to that column are drawn over the Grid's whole height and width.
// - TestGridBorderDrawnWhenModelChangesDuringPaint (L2): a cell getter that changes the data during paint ends that paint
//   early; the frame still has the border, pixel for pixel as a whole frame has it.
// - TestGridRowFocusRingClearOfBorder (L3): at 150% the border is two pixels; the row focus ring (1 DIP) shows whole beside it.
// - TestGridSelectedRowKeepsSeparator (L4): at 125% and 175%, selecting a row whose top lies between pixels leaves every pixel
//   row above that top (the separator of the row above) as it was.
#include <DxUi/DxUi.h>

#include <WinUser.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace CrispGridTests
{
using IncrementalParity::Fail;
using IncrementalParity::ParityFrame;

class CrispGridModel final : public DxUi::IGridModel
{
public:
    size_t rows = 6u;
    std::function<void()> onCellData;
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return rows;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id       = column == 0u ? L"name" : L"size";
        desc.title    = column == 0u ? L"Name" : L"Size";
        desc.widthDip = 120.0f;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        if (onCellData)
        {
            const std::function<void()> hook = onCellData;
            hook();
        }
        cell.text = column == 0u ? std::format(L"Item {}", row) : std::format(L"{} KB", row * 7u);
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return row + 1u;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id >= 1u && id <= rows ? std::optional<size_t>(id - 1u) : std::nullopt;
    }
};

struct GridScene final
{
    std::unique_ptr<EmbeddedParity::EmbeddedParityScene> scene;
    std::shared_ptr<CrispGridModel> model  = std::make_shared<CrispGridModel>();
    DxUi::Grid* grid                       = nullptr;
    GridScene()                            = default;
    GridScene(GridScene&&)                 = default;
    GridScene& operator=(GridScene&&)      = default;
    GridScene(const GridScene&)            = delete;
    GridScene& operator=(const GridScene&) = delete;
    ~GridScene()                           = default;
};

[[nodiscard]] inline GridScene MakeGridScene(GraphicsFixture& gpu, UINT dpi, const D2D1_RECT_F& bounds, size_t rows)
{
    GridScene made;
    made.scene = std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get());
    made.scene->SetDpi(dpi);
    made.scene->Host().SetTheme(CrispGeometry::CrispTheme(false));
    made.model->rows = rows;
    auto root        = std::make_unique<DxUi::Panel>();
    made.grid        = root->AddChild<DxUi::Grid>();
    made.grid->SetBounds(bounds);
    made.grid->SetModel(made.model.get());
    made.scene->slots[0] = root.get();
    made.scene->slots[1] = made.grid;
    made.scene->SetRoot(std::move(root));
    return made;
}

[[nodiscard]] inline int Px(float dip, UINT dpi) noexcept
{
    return static_cast<int>(std::lround(dip * static_cast<float>(dpi) / 96.0f));
}

inline void Report(const std::vector<std::string>& failures, std::string_view finding, std::string_view summary, std::string_view pass)
{
    for (const std::string& failure : failures)
        std::cerr << "  embedded W5.13 " << finding << ' ' << failure << '\n';
    if (! failures.empty())
        Fail(std::format("W5.13 {}: {} ({} failure(s))", finding, summary, failures.size()));
    std::cout << "PASS W5.13 " << finding << ' ' << pass << '\n';
}

// L1. The snapped bounds land on whole pixels; an offset of 0.4 pixel moves them between pixels, so the border covers 0.4 of
// the pixel line just past its outer edge on the side it moved to. That line (a column after a slide in X, a row under a
// fractional scroll in Y) must be the border's, not the background's, over the Grid's whole height or width: a render-transform
// slide 0.4 pixel right (the right column) and 0.4 pixel left (the left column). A ScrollPanel parent scrolled 0.4 pixel past a
// whole pixel draws the Grid at that whole pixel (W5.13): its border is the whole top row.
inline void TestGridBorderWholeUnderFractionalOffset(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds{20.0f, 20.0f, 320.0f, 220.0f};
    std::vector<std::string> failures;
    const auto missing = [](const ParityFrame& frame, int fromX, int fromY, int dx, int dy, int count, int outX, int outY)
    {
        int background = 0;
        for (int step = 0; step < count; ++step)
        {
            const int x = fromX + dx * step, y = fromY + dy * step;
            if (CrispGeometry::SameColour(CrispGeometry::PixelOf(frame, x, y), CrispGeometry::PixelOf(frame, x + outX, y + outY)))
                ++background;
        }
        return background;
    };
    for (const UINT dpi : CrispGeometry::kDpis)
    {
        const float scale = static_cast<float>(dpi) / 96.0f;
        const int left = Px(bounds.left, dpi), top = Px(bounds.top, dpi), right = Px(bounds.right, dpi), bottom = Px(bounds.bottom, dpi);
        {
            GridScene made = MakeGridScene(gpu, dpi, bounds, 3u);
            made.grid->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.4f / scale, 0.0f));
            const ParityFrame frame = made.scene->Capture(false);
            if (const int count = missing(frame, right, top, 0, 1, bottom - top, 3, 0); count != 0)
                failures.push_back(
                    std::format("{} dpi, 0.4 px right: the border's outer column {} shows the background in {} of {} rows", dpi, right, count, bottom - top));
            made.grid->SetRenderTransform(D2D1::Matrix3x2F::Translation(-0.4f / scale, 0.0f));
            const ParityFrame back = made.scene->Capture(false);
            if (const int count = missing(back, left - 1, top, 0, 1, bottom - top, -3, 0); count != 0)
                failures.push_back(
                    std::format("{} dpi, 0.4 px left: the border's outer column {} shows the background in {} of {} rows", dpi, left - 1, count, bottom - top));
        }
        {
            // The Grid at 40 DIP in a scrolled panel: scrolled by 20 DIP and 0.4 pixel, its top is 0.4 pixel above row `top`.
            GridScene made = MakeGridScene(gpu, dpi, bounds, 3u);
            auto root      = std::make_unique<DxUi::Panel>();
            auto* scroller = root->AddChild<DxUi::ScrollPanel>();
            scroller->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 400.0f));
            scroller->SetContentHeight(1000.0f);
            made.grid = scroller->AddChild<DxUi::Grid>();
            made.grid->SetBounds(D2D1::RectF(bounds.left, bounds.top + 20.0f, bounds.right, bounds.bottom + 20.0f));
            made.grid->SetModel(made.model.get());
            made.scene->slots[0] = root.get();
            made.scene->slots[1] = made.grid;
            made.scene->SetRoot(std::move(root));
            scroller->SetScrollOffset(20.0f + 0.4f / scale);
            const ParityFrame frame = made.scene->Capture(false);
            const float offsetPx    = scroller->GetScrollOffset() * scale;
            if (std::fabs(offsetPx - std::round(offsetPx)) < 0.3f)
                failures.push_back(
                    std::format("{} dpi: the scroll offset {} px is not 0.4 pixel past a whole pixel, so the case shows nothing", dpi, offsetPx));
            // Since W5.13 (decided 20 December 2026) a ScrollPanel draws its content under the offset rounded to whole device
            // pixels: 0.4 pixel past a whole pixel is drawn at that whole pixel, so the border is the whole row `top` and the row
            // above it is the background's in every column (before, the border covered 0.4 of row `top - 1`).
            if (const int count = missing(frame, left + 2, top, 1, 0, right - left - 4, 0, -1); count != 0)
                failures.push_back(
                    std::format("{} dpi, scrolled 0.4 px up: the border's row {} shows the background in {} of {} columns (scroll offset {} DIP)",
                                dpi,
                                top,
                                count,
                                right - left - 4,
                                scroller->GetScrollOffset()));
            if (const int count = missing(frame, left + 2, top - 1, 1, 0, right - left - 4, 0, -3); count != right - left - 4)
                failures.push_back(std::format(
                    "{} dpi, scrolled 0.4 px up: the row {} above the border is drawn in {} of {} columns, not the background (scroll offset {} DIP)",
                    dpi,
                    top - 1,
                    right - left - 4 - count,
                    right - left - 4,
                    scroller->GetScrollOffset()));
        }
    }
    Report(failures,
           "L1",
           "the Grid's border loses its outer partial pixels under a fractional offset",
           "the Grid's border keeps its outer partial pixels under a 0.4 pixel slide or scroll at every scale");
}

// L2. A whole frame is the reference; then a cell getter calls NotifyDataChanged during one paint (the paint's guard then
// ends it early) and the border pixels of that frame must be the reference's.
inline void TestGridBorderDrawnWhenModelChangesDuringPaint(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds{20.0f, 20.0f, 320.0f, 220.0f};
    std::vector<std::string> failures;
    for (const UINT dpi : {96u, 144u})
    {
        GridScene made                             = MakeGridScene(gpu, dpi, bounds, 4u);
        const ParityFrame reference                = made.scene->Capture(false);
        EmbeddedParity::EmbeddedParityScene& scene = *made.scene;
        made.grid->NotifyDataChanged();
        size_t calls           = 0u;
        made.model->onCellData = [&]
        {
            if (calls++ == 0u)
                made.grid->NotifyDataChanged();
        };
        static_cast<void>(scene.view.Prepare(scene.WidthPx(), scene.HeightPx(), static_cast<float>(dpi)));
        made.model->onCellData = nullptr;
        DxUi::WindowHostBitmapCapture surface;
        Hr(scene.view.DebugReadSurfaceForTest(surface), "L2 surface read");
        ParityFrame frame;
        frame.widthPx  = surface.widthPx;
        frame.heightPx = surface.heightPx;
        frame.dpi      = static_cast<float>(dpi);
        frame.bgra     = std::move(surface.bgraPixels);
        if (calls == 0u)
        {
            failures.push_back(std::format("{} dpi: the paint never read a cell, so it never ended early", dpi));
            continue;
        }
        const int left = Px(bounds.left, dpi), top = Px(bounds.top, dpi), right = Px(bounds.right, dpi) - 1, bottom = Px(bounds.bottom, dpi) - 1;
        int differing = 0;
        for (int x = left; x <= right; ++x)
            for (const int y : {top, bottom})
                differing += CrispGeometry::PixelOf(frame, x, y) != CrispGeometry::PixelOf(reference, x, y) ? 1 : 0;
        for (int y = top; y <= bottom; ++y)
            for (const int x : {left, right})
                differing += CrispGeometry::PixelOf(frame, x, y) != CrispGeometry::PixelOf(reference, x, y) ? 1 : 0;
        if (differing != 0)
            failures.push_back(
                std::format("{} dpi: {} pixels of the border's outer ring differ from a whole frame's after the paint ended early", dpi, differing));
    }
    Report(failures,
           "L2",
           "a Grid paint that ends early because its data changed leaves the frame without its border",
           "a Grid paint that ends early because its data changed still draws its border");
}

// L3. At 150% the border covers two pixels. The ring's ink beside it (its coverage, column by column, measured against the
// row's fill and the ring's full colour) adds up to the ring's 1 DIP: none of it lies under the border. And the ring's outer
// column, the first inside the border, is the ring's full colour over the row's height.
inline void TestGridRowFocusRingClearOfBorder(GraphicsFixture& gpu)
{
    constexpr UINT dpi       = 144u;
    const D2D1_RECT_F bounds = {20.0f, 20.0f, 320.0f, 220.0f};
    std::vector<std::string> failures;
    GridScene made = MakeGridScene(gpu, dpi, bounds, 4u);
    static_cast<void>(made.scene->Capture(false));
    made.scene->Host().SetFocusControl(made.grid, false);
    made.scene->Key(VK_DOWN);
    const ParityFrame frame               = made.scene->Capture(false);
    const std::optional<uint64_t> focused = made.grid->GetFocusedRowId();
    const std::optional<D2D1_RECT_F> row  = focused ? made.grid->GetVisibleRowRect(static_cast<size_t>(*focused - 1u)) : std::nullopt;
    if (! row)
        Fail("W5.13 L3: the keyboard did not focus a visible row");
    const int hairline  = CrispGeometry::ExpectedHairlinePx(static_cast<float>(dpi));
    const int inner     = Px(bounds.left, dpi) + hairline; // the first column inside the border
    const int middle    = Px((row->top + row->bottom) * 0.5f, dpi);
    const uint32_t fill = CrispGeometry::PixelOf(frame, inner + 6, middle);
    const auto distance = [](uint32_t a, uint32_t b) noexcept
    {
        int largest = 0;
        for (int shift = 0; shift < 32; shift += 8)
            largest = (std::max)(largest, std::abs(static_cast<int>((a >> shift) & 0xFFu) - static_cast<int>((b >> shift) & 0xFFu)));
        return largest;
    };
    uint32_t ring = fill;
    for (int x = inner; x < inner + 4; ++x)
        if (distance(CrispGeometry::PixelOf(frame, x, middle), fill) > distance(ring, fill))
            ring = CrispGeometry::PixelOf(frame, x, middle);
    const int full = distance(ring, fill);
    if (full < 16)
        Fail(std::format("W5.13 L3: no focus ring beside the border (row fill {:08X}, strongest pixel {:08X})", fill, ring));
    float coverage = 0.0f;
    for (int x = inner; x < inner + 4; ++x)
        coverage += static_cast<float>(distance(CrispGeometry::PixelOf(frame, x, middle), fill)) / static_cast<float>(full);
    const float expected = static_cast<float>(dpi) / 96.0f; // the ring's 1 DIP
    if (std::fabs(coverage - expected) > 0.2f)
        failures.push_back(
            std::format("the ring's ink inside the border covers {:.2f} pixels, not its {:.2f} (part of it lies under the border)", coverage, expected));
    for (int y = Px(row->top + 4.0f, dpi); y < Px(row->bottom - 4.0f, dpi); ++y)
        if (! CrispGeometry::SameColour(CrispGeometry::PixelOf(frame, inner, y), ring))
        {
            failures.push_back(
                std::format("the ring's outer column {} is {:08X} at row {}, not the ring's {:08X}", inner, CrispGeometry::PixelOf(frame, inner, y), y, ring));
            break;
        }
    Report(failures,
           "L3",
           "the Grid's row focus ring lies partly under the two-pixel border at 150%",
           "the Grid's row focus ring is whole beside the two-pixel border at 150%");
}

// L4. The Grid's top lies between pixels, so some row's top does too, with more than half a pixel past the edge: the row above
// draws its separator up to the rounded edge, and the selected row's fill must not reach over it.
inline void TestGridSelectedRowKeepsSeparator(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const UINT dpi : {120u, 168u})
    {
        // A 32 DIP header and 28 DIP rows (whole pixels at both scales): every row's top is as far past a pixel edge as the
        // first's, 0.75 pixel at 125% (42.2 DIP) and 0.9 pixel at 175% (42.8 DIP).
        const D2D1_RECT_F bounds{20.0f, dpi == 120u ? 10.2f : 10.8f, 320.0f, 260.0f};
        const float scale = static_cast<float>(dpi) / 96.0f;
        GridScene made    = MakeGridScene(gpu, dpi, bounds, 6u);
        made.grid->SetHeaderHeightDip(32.0f);
        made.grid->SetRowHeightDip(28.0f);
        const ParityFrame unselected = made.scene->Capture(false);
        std::optional<size_t> chosen;
        float topPx = 0.0f;
        for (size_t index = 1u; index < 5u && ! chosen; ++index)
            if (const std::optional<D2D1_RECT_F> rect = made.grid->GetVisibleRowRect(index))
            {
                const float px       = rect->top * scale;
                const float fraction = px - std::floor(px);
                if (fraction > 0.55f && fraction < 0.95f)
                {
                    chosen = index;
                    topPx  = px;
                }
            }
        if (! chosen)
        {
            failures.push_back(std::format("{} dpi: no visible row's top lies more than half a pixel past a pixel edge", dpi));
            continue;
        }
        const uint64_t id = *chosen + 1u;
        made.grid->SetSelectedRowIds(std::span<const uint64_t>(&id, 1u));
        const ParityFrame selected = made.scene->Capture(false);
        const int edge             = static_cast<int>(std::lround(topPx)); // the separator above ends at this pixel edge
        const int from = Px(bounds.left + 8.0f, dpi), to = Px(bounds.left + 200.0f, dpi);
        int changed = 0;
        for (int y = edge - CrispGeometry::ExpectedHairlinePx(static_cast<float>(dpi)) - 2; y < edge; ++y)
            for (int x = from; x < to; ++x)
                changed += CrispGeometry::PixelOf(selected, x, y) != CrispGeometry::PixelOf(unselected, x, y) ? 1 : 0;
        if (changed != 0)
            failures.push_back(std::format(
                "{} dpi: selecting row {} (top at {:.2f} px) changed {} pixels above row {} (the separator above it)", dpi, *chosen, topPx, changed, edge));
    }
    Report(failures,
           "L4",
           "a selected Grid row's fill covers part of the separator above it",
           "a selected Grid row leaves the separator above it whole at 125 and 175%");
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestGridBorderWholeUnderFractionalOffset(gpu);
    TestGridBorderDrawnWhenModelChangesDuringPaint(gpu);
    TestGridRowFocusRingClearOfBorder(gpu);
    TestGridSelectedRowKeepsSeparator(gpu);
}
} // namespace CrispGridTests
