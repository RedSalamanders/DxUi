#pragma once
// W10.1 the menu popup's row arithmetic (DxUi.Menu.cpp, through the seam Detail::MenuPopupRowsForTest) in the Control suite:
// no window, no device, no focus. Every query is compared with a naive reference that keeps one top per row: the row
// rectangles, the row at a point, the content height and scroll extent, the clamped offset, the first row the paint reads
// and the offset that reveals a row, on generated menus (uniform rows; separators, headers and sliders; rows measured late;
// a menu taller than its popup; the padding at both ends; an empty menu; one row; a compact theme; a fractional DPI).
// Then the cost at 10,000 and 100,000 rows. Included once from DxUi.Tests.Controls.cpp after the shared helpers.
#include "Controls/DxUi.Internal.h"
#include "Support/Utilities.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace MenuPopupRowsTests
{
// The menu's own constants (DxUi.Menu.cpp), as the reference reads them.
inline constexpr double kPaddingTopDip    = 4.0;
inline constexpr double kPaddingBottomDip = 4.0;
inline constexpr double kSeparatorDip     = 9.0;
inline constexpr double kSliderDip        = 72.0;
inline constexpr float kBorderDip         = 1.0f;

struct MenuSpec
{
    const char* name = "";
    std::vector<DxUi::MenuFlyoutItem> items;
    std::vector<float> lateHeightsDip; // empty: no row is measured late
    DxUi::ThemePalette theme;
    float menuWidthDip  = 240.0f;
    float menuHeightDip = 300.0f;
    UINT dpi            = USER_DEFAULT_SCREEN_DPI;
};

// One top per row, plus the end: tops[i] is the top of row i in content coordinates (the top padding included), tops[n] the
// bottom of the last row.
struct Reference
{
    std::vector<double> tops;
    std::vector<bool> navigable;
    float contentHeightDip = 0.0f;
    bool needsScrollbar    = false;
    float scrollExtentDip  = 0.0f;
    float contentWidthDip  = 0.0f;
    float menuWidthDip     = 0.0f;
    float menuHeightDip    = 0.0f;
    std::optional<size_t> firstNavigable;
    std::optional<size_t> lastNavigable;
};

inline Reference BuildReference(const MenuSpec& spec)
{
    Reference reference;
    const size_t count     = spec.items.size();
    const double rowDip    = DxUi::ResolveMenuItemHeightDip(spec.theme);
    const double headerDip = DxUi::ResolveMenuHeaderHeightDip(spec.theme);
    double top             = kPaddingTopDip;
    for (size_t i = 0; i < count; ++i)
    {
        const auto& item = spec.items[i];
        reference.tops.push_back(top);
        double extent = rowDip;
        if (item.kind == DxUi::MenuItemKind::Separator)
            extent = kSeparatorDip;
        else if (item.kind == DxUi::MenuItemKind::Header)
            extent = headerDip;
        else if (item.kind == DxUi::MenuItemKind::Slider)
            extent = kSliderDip;
        else if (i < spec.lateHeightsDip.size() && spec.lateHeightsDip[i] > 0.0f)
            extent = spec.lateHeightsDip[i];
        top += extent;
        const bool navigable =
            item.enabled && item.kind != DxUi::MenuItemKind::Separator && item.kind != DxUi::MenuItemKind::Header && item.kind != DxUi::MenuItemKind::Info;
        reference.navigable.push_back(navigable);
        if (navigable && ! reference.firstNavigable.has_value())
            reference.firstNavigable = i;
        if (navigable)
            reference.lastNavigable = i;
    }
    reference.tops.push_back(top);
    reference.contentHeightDip = static_cast<float>(top + kPaddingBottomDip);
    reference.menuWidthDip     = spec.menuWidthDip;
    reference.menuHeightDip    = spec.menuHeightDip;
    reference.needsScrollbar =
        spec.menuHeightDip > 0.0f && reference.contentHeightDip - spec.menuHeightDip > DxUi::Detail::PixelToDip(0.5f, static_cast<float>(spec.dpi));
    const bool described = ! spec.lateHeightsDip.empty();
    reference.scrollExtentDip =
        described && ! reference.needsScrollbar ? 0.0f : static_cast<float>((std::max)(0.0, double{reference.contentHeightDip} - spec.menuHeightDip));
    reference.contentWidthDip = reference.needsScrollbar ? spec.menuWidthDip - DxUi::kScrollbarThicknessDip : spec.menuWidthDip;
    return reference;
}

inline float ReferenceClamp(const Reference& reference, float offset)
{
    return (std::clamp)(offset, 0.0f, reference.scrollExtentDip);
}

inline D2D1_RECT_F ReferenceItemRect(const Reference& reference, size_t index)
{
    if (index + 1u >= reference.tops.size())
        return D2D1::RectF();
    return D2D1::RectF(
        kBorderDip, static_cast<float>(reference.tops[index]), reference.contentWidthDip - kBorderDip, static_cast<float>(reference.tops[index + 1u]));
}

inline std::optional<size_t> ReferenceHitTest(const Reference& reference, float offset, D2D1_POINT_2F point)
{
    if (! (point.x >= 0.0f && point.x < reference.contentWidthDip && point.y >= 0.0f && point.y < reference.menuHeightDip))
        return std::nullopt;
    const float contentY = point.y + offset; // the popup maps the point to content coordinates in float
    const size_t count   = reference.tops.size() - 1u;
    for (size_t i = 0; i < count; ++i)
    {
        if (reference.tops[i] <= contentY && contentY < reference.tops[i + 1u])
            return reference.navigable[i] ? std::optional<size_t>(i) : std::nullopt;
    }
    return std::nullopt;
}

inline size_t ReferenceFirstPainted(const Reference& reference, float offset)
{
    size_t first = 0u;
    for (size_t j = 0; j < reference.tops.size(); ++j)
    {
        if (reference.tops[j] <= offset)
            first = j;
    }
    return first;
}

inline float ReferenceReveal(const Reference& reference, size_t index, float offset)
{
    if (index + 1u >= reference.tops.size() || ! reference.needsScrollbar)
        return offset;
    const double itemTop    = reference.tops[index];
    const double itemBottom = reference.tops[index + 1u];
    double top              = reference.firstNavigable == index ? 0.0 : itemTop;
    double bottom           = reference.lastNavigable == index ? (std::max)(itemBottom, double{reference.contentHeightDip}) : itemBottom;
    if (bottom - top > reference.menuHeightDip)
    {
        top    = itemTop;
        bottom = itemBottom;
    }
    double revealed = offset;
    if (bottom - top > reference.menuHeightDip || top < offset)
        revealed = top;
    else if (bottom > double{offset} + reference.menuHeightDip)
        revealed = bottom - reference.menuHeightDip;
    return ReferenceClamp(reference, static_cast<float>(revealed));
}

[[noreturn]] inline void FailParity(const MenuSpec& spec, const std::string& what)
{
    const std::string message = std::string("menu popup rows (") + spec.name + "): " + what;
    Require(false, message.c_str());
    std::abort();
}

inline bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// The offsets a query is asked at: before the list, the padding, every row top and a quarter DIP around it, the middle and
// the end of the scroll range, and past it.
inline std::vector<float> ProbeOffsets(const Reference& reference)
{
    std::vector<float> offsets{-10.0f,
                               0.0f,
                               0.5f,
                               3.75f,
                               4.0f,
                               4.25f,
                               reference.scrollExtentDip * 0.5f,
                               reference.scrollExtentDip - 0.25f,
                               reference.scrollExtentDip,
                               reference.scrollExtentDip + 7.0f,
                               1.0e7f};
    for (const double top : reference.tops)
    {
        offsets.push_back(static_cast<float>(top) - 0.25f);
        offsets.push_back(static_cast<float>(top));
        offsets.push_back(static_cast<float>(top) + 0.25f);
    }
    return offsets;
}

inline void CheckMenuAgainstReference(const MenuSpec& spec)
{
    const Reference reference = BuildReference(spec);
    DxUi::Detail::MenuPopupRowsForTest popup(spec.items, spec.theme, spec.lateHeightsDip, spec.menuWidthDip, spec.menuHeightDip, spec.dpi);
    const size_t count = spec.items.size();

    if (popup.ContentHeightDip() != reference.contentHeightDip)
        FailParity(spec, "content height");
    if (popup.NeedsScrollbar() != reference.needsScrollbar)
        FailParity(spec, "scroll bar");
    if (popup.ScrollExtentDip() != reference.scrollExtentDip)
        FailParity(spec, "scroll extent");
    if (popup.ScrollOffsetDip() != 0.0f)
        FailParity(spec, "a new popup's offset");
    for (size_t i = 0; i <= count + 1u; ++i)
    {
        if (! SameRect(popup.ItemRectDip(i), ReferenceItemRect(reference, i)))
            FailParity(spec, "row rectangle " + std::to_string(i));
    }

    const std::vector<float> offsets = ProbeOffsets(reference);
    for (size_t o = 0; o < offsets.size(); ++o)
    {
        const float clamped = popup.SetScrollOffsetDip(offsets[o]);
        if (clamped != ReferenceClamp(reference, offsets[o]))
            FailParity(spec, "clamped offset at probe " + std::to_string(o));
        if (popup.FirstPaintedItem() != ReferenceFirstPainted(reference, clamped))
            FailParity(spec, "first painted row at probe " + std::to_string(o));
        for (size_t i = 0; i < count; ++i)
        {
            D2D1_RECT_F expected = ReferenceItemRect(reference, i);
            expected.top -= clamped;
            expected.bottom -= clamped;
            if (! SameRect(popup.VisibleItemRectDip(i), expected))
                FailParity(spec, "visible row rectangle " + std::to_string(i) + " at probe " + std::to_string(o));
        }

        // The row at a point: on each row boundary in view and a quarter DIP around it, the viewport's edges, and beside it.
        std::vector<float> ys{-1.0f, 0.0f, 0.25f, reference.menuHeightDip - 0.25f, reference.menuHeightDip, reference.menuHeightDip + 1.0f};
        for (const double top : reference.tops)
        {
            const float y = static_cast<float>(top) - clamped;
            if (y < -1.0f || y > reference.menuHeightDip + 1.0f)
                continue;
            ys.push_back(y - 0.25f);
            ys.push_back(y);
            ys.push_back(y + 0.25f);
        }
        const float xs[] = {-0.5f, 0.0f, 10.0f, reference.contentWidthDip - 0.25f, reference.contentWidthDip, spec.menuWidthDip - 1.0f};
        for (const float y : ys)
        {
            for (const float x : xs)
            {
                const D2D1_POINT_2F point = D2D1::Point2F(x, y);
                if (popup.HitTest(point) != ReferenceHitTest(reference, clamped, point))
                    FailParity(spec, "row at a point at probe " + std::to_string(o));
            }
        }
    }

    // Reveal every row from offsets at the start, inside and at the end of the range, and from one row top in three.
    std::vector<float> from{0.0f, reference.scrollExtentDip * 0.5f, reference.scrollExtentDip};
    for (size_t i = 0; i < reference.tops.size(); i += 3u)
        from.push_back(ReferenceClamp(reference, static_cast<float>(reference.tops[i]) + 0.25f));
    for (size_t f = 0; f < from.size(); ++f)
    {
        for (size_t i = 0; i <= count; ++i)
        {
            const float start = popup.SetScrollOffsetDip(from[f]);
            if (popup.RevealItem(i) != ReferenceReveal(reference, i, start))
                FailParity(spec, "offset that reveals row " + std::to_string(i) + " from start " + std::to_string(f));
        }
    }
}

inline DxUi::MenuFlyoutItem MakeItem(DxUi::MenuItemKind kind, bool enabled = true)
{
    DxUi::MenuFlyoutItem item;
    item.kind    = kind;
    item.text    = L"Row";
    item.enabled = enabled;
    return item;
}

inline std::vector<DxUi::MenuFlyoutItem> UniformItems(size_t count)
{
    return std::vector<DxUi::MenuFlyoutItem>(count, MakeItem(DxUi::MenuItemKind::Standard));
}

// Headers, separators, a slider, an Info row and disabled rows, `repeats` times, between a header and an Info row (so the
// first and the last rows are not navigable and the padding edge rule reveals past them).
inline std::vector<DxUi::MenuFlyoutItem> MixedItems(size_t repeats)
{
    using DxUi::MenuItemKind;
    std::vector<DxUi::MenuFlyoutItem> items;
    items.push_back(MakeItem(MenuItemKind::Header));
    items.push_back(MakeItem(MenuItemKind::Separator));
    for (size_t r = 0; r < repeats; ++r)
    {
        items.push_back(MakeItem(MenuItemKind::Standard));
        items.push_back(MakeItem(MenuItemKind::Toggle));
        items.push_back(MakeItem(MenuItemKind::Radio, false));
        items.push_back(MakeItem(MenuItemKind::Separator));
        items.push_back(MakeItem(MenuItemKind::Slider));
        items.push_back(MakeItem(MenuItemKind::Header));
        items.push_back(MakeItem(MenuItemKind::Info));
        items.push_back(MakeItem(MenuItemKind::Radio));
    }
    items.push_back(MakeItem(MenuItemKind::Separator));
    items.push_back(MakeItem(MenuItemKind::Info));
    return items;
}

inline std::vector<MenuSpec> GeneratedMenus()
{
    DxUi::ThemePalette standard;
    DxUi::ThemePalette compact;
    compact.density = DxUi::Density::Compact;
    std::vector<MenuSpec> menus;
    const auto add = [&](const char* name, std::vector<DxUi::MenuFlyoutItem> items, const DxUi::ThemePalette& theme, float height)
    {
        MenuSpec spec;
        spec.name          = name;
        spec.items         = std::move(items);
        spec.theme         = theme;
        spec.menuHeightDip = height;
        menus.push_back(std::move(spec));
        return &menus.back();
    };

    add("uniform, scrolls", UniformItems(40u), standard, 300.0f);
    add("uniform, fits", UniformItems(40u), standard, 1300.0f);
    add("mixed kinds, scrolls", MixedItems(5u), standard, 260.0f);
    add("mixed kinds, compact", MixedItems(5u), compact, 190.0f);
    add("mixed kinds, fits", MixedItems(2u), standard, 2000.0f);
    {
        // Rows with a description, measured late (every third row, two heights), in a popup they overflow.
        MenuSpec* spec = add("rows measured late, scrolls", UniformItems(30u), standard, 220.0f);
        spec->lateHeightsDip.assign(30u, 0.0f);
        for (size_t i = 0; i < 30u; i += 3u)
            spec->lateHeightsDip[i] = i % 2u == 0u ? 47.0f : 63.0f;
    }
    {
        MenuSpec* spec = add("mixed kinds measured late", MixedItems(4u), compact, 240.0f);
        spec->lateHeightsDip.assign(spec->items.size(), 0.0f);
        for (size_t i = 2; i < spec->items.size(); i += 4u)
            spec->lateHeightsDip[i] = 51.0f;
    }
    {
        // Less than half a pixel of slack: no scroll bar, and a described popup has no scroll range either.
        MenuSpec* spec       = add("rows measured late, half-pixel slack", UniformItems(3u), standard, 114.625f);
        spec->lateHeightsDip = {47.0f, 0.0f, 0.0f};
    }
    add("uniform, half-pixel slack", UniformItems(4u), standard, 127.625f);
    add("empty", {}, standard, 8.0f);
    add("one row", UniformItems(1u), standard, 38.0f);
    add("one row, taller than the popup", UniformItems(1u), standard, 20.0f);
    {
        MenuSpec* spec = add("uniform, 150 percent", UniformItems(40u), standard, DxUi::Detail::PixelToDip(451.0f, 144.0f));
        spec->dpi      = 144u;
    }
    {
        MenuSpec* spec = add("mixed kinds, 125 percent, compact", MixedItems(6u), compact, DxUi::Detail::PixelToDip(377.0f, 120.0f));
        spec->dpi      = 120u;
    }
    return menus;
}

struct RowCosts
{
    uint64_t clamp      = 0u;
    uint64_t firstPaint = 0u;
    uint64_t hitTest    = 0u;
    uint64_t reveal     = 0u;
};

// The list extents' search steps (lists.listExtentsSteps) of the clamp, the paint's first row, a hit test in the middle of
// the viewport and the reveal of a far row, on a menu of `count` standard rows; with `describedEvery` > 0 every such row is
// described (measured late, 47 DIP). Building the popup (its rows, once per open) is outside the measured scopes.
inline RowCosts MeasureRowCosts(size_t count, size_t describedEvery)
{
    using DxUi::Detail::WorkCounterScope;
    std::vector<float> late;
    if (describedEvery > 0u)
    {
        late.assign(count, 0.0f);
        for (size_t i = 0; i < count; i += describedEvery)
            late[i] = 47.0f;
    }
    const DxUi::ThemePalette theme;
    DxUi::Detail::MenuPopupRowsForTest popup(UniformItems(count), theme, late, 240.0f, 400.0f, USER_DEFAULT_SCREEN_DPI);
    Require(popup.NeedsScrollbar(), "a large menu overflows its popup");
    RowCosts costs;
    {
        const WorkCounterScope work;
        static_cast<void>(popup.SetScrollOffsetDip(popup.ScrollExtentDip() * 0.5f));
        costs.clamp = work.Delta().lists.listExtentsSteps;
    }
    {
        const WorkCounterScope work;
        const size_t first = popup.FirstPaintedItem();
        costs.firstPaint   = work.Delta().lists.listExtentsSteps;
        Require(first > 0u && first < count, "the middle of a large menu paints from a row in the middle");
    }
    {
        const WorkCounterScope work;
        const auto hit = popup.HitTest(D2D1::Point2F(20.0f, 200.0f));
        costs.hitTest  = work.Delta().lists.listExtentsSteps;
        Require(hit.has_value(), "a point in the middle of a large menu hits a row");
    }
    {
        const size_t target = count - count / 7u;
        const WorkCounterScope work;
        static_cast<void>(popup.RevealItem(target));
        costs.reveal               = work.Delta().lists.listExtentsSteps;
        const D2D1_RECT_F revealed = popup.VisibleItemRectDip(target);
        Require(revealed.top >= 0.0f && revealed.bottom <= 400.0f, "a far row of a large menu is revealed");
    }
    return costs;
}
} // namespace MenuPopupRowsTests

inline void TestMenuPopupRowsCostDoesNotGrowWithTheCount()
{
    using MenuPopupRowsTests::MeasureRowCosts;
    using MenuPopupRowsTests::RowCosts;
    for (const size_t describedEvery : {size_t{0u}, size_t{50u}})
    {
        const RowCosts tenThousand     = MeasureRowCosts(10'000u, describedEvery);
        const RowCosts hundredThousand = MeasureRowCosts(100'000u, describedEvery);
        std::printf("Menu popup rows, %s: 10,000 rows clamp %llu, first painted %llu, hit test %llu, reveal %llu steps; "
                    "100,000 rows clamp %llu, first painted %llu, hit test %llu, reveal %llu steps.\n",
                    describedEvery == 0u ? "uniform" : "every 50th row described",
                    static_cast<unsigned long long>(tenThousand.clamp),
                    static_cast<unsigned long long>(tenThousand.firstPaint),
                    static_cast<unsigned long long>(tenThousand.hitTest),
                    static_cast<unsigned long long>(tenThousand.reveal),
                    static_cast<unsigned long long>(hundredThousand.clamp),
                    static_cast<unsigned long long>(hundredThousand.firstPaint),
                    static_cast<unsigned long long>(hundredThousand.hitTest),
                    static_cast<unsigned long long>(hundredThousand.reveal));
        // Ten times the rows (and ten times the described rows) adds at most log2(10) < 4 halvings to each search: a
        // query here is at most five searches (the reveal: a row's extent and top, then the helper's own).
        Require(hundredThousand.clamp <= tenThousand.clamp + 20u && hundredThousand.firstPaint <= tenThousand.firstPaint + 20u &&
                    hundredThousand.hitTest <= tenThousand.hitTest + 20u && hundredThousand.reveal <= tenThousand.reveal + 20u,
                "the clamp, the first painted row, the hit test and the reveal grow by a logarithm at most");
        // 2,000 described rows: one search is at most about 12 halvings and a couple of boundary corrections.
        Require(hundredThousand.clamp <= 80u && hundredThousand.firstPaint <= 80u && hundredThousand.hitTest <= 80u && hundredThousand.reveal <= 80u,
                "each query is a few searches over the described rows, never a walk over the rows");
        if (describedEvery == 0u)
            Require(hundredThousand.firstPaint == tenThousand.firstPaint && hundredThousand.hitTest == tenThousand.hitTest &&
                        hundredThousand.reveal == tenThousand.reveal && hundredThousand.clamp == tenThousand.clamp,
                    "a menu of standard rows costs the same at any count");
    }
}

inline void TestMenuPopupRowsMatchAPerRowReference()
{
    for (const MenuPopupRowsTests::MenuSpec& spec : MenuPopupRowsTests::GeneratedMenus())
        MenuPopupRowsTests::CheckMenuAgainstReference(spec);
}

inline void RunMenuPopupRowsTests()
{
    DXUI_RUN_TEST(TestMenuPopupRowsMatchAPerRowReference);
    DXUI_RUN_TEST(TestMenuPopupRowsCostDoesNotGrowWithTheCount);
}
