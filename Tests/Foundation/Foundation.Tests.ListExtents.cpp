#include "Support/ListExtents.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#if defined(_DEBUG)
#include <crtdbg.h>
#endif

// The list extents (src/Support/ListExtents.h; performance and motion plan W10.1): every query against a naive reference that
// keeps one extent per item, the exactness rules at a million and a billion items, the helpers (scroll extent, clamp, reveal,
// page, anchoring), the memory of a list (proportional to its exceptions) and the cost of a query (logarithmic in them).
namespace
{
using DxUi::Detail::ListAnchor;
using DxUi::Detail::ListExtents;

bool g_passed = true;

void Expect(bool condition, const char* what, uint64_t detail = 0u)
{
    if (! condition)
    {
        std::fprintf(stderr, "FAIL: list extents: %s (%llu)\n", what, static_cast<unsigned long long>(detail));
        g_passed = false;
    }
}

// One extent per item: an exception is an item with its own extent, every other item has the default.
class Reference final
{
public:
    std::vector<std::optional<double>> items;
    double defaultExtent = 0.0;

    [[nodiscard]] double ExtentOf(size_t index) const
    {
        return index < items.size() ? items[index].value_or(defaultExtent) : 0.0;
    }
    [[nodiscard]] std::vector<double> Tops() const
    {
        std::vector<double> tops(items.size() + 1u, 0.0);
        for (size_t item = 0u; item < items.size(); ++item)
            tops[item + 1u] = tops[item] + ExtentOf(item);
        return tops;
    }
};

[[nodiscard]] double Sanitize(double extent)
{
    return std::isfinite(extent) && extent > 0.0 ? extent : 0.0;
}

// The largest index whose top passes, from the tops; 0 when none does (the first item).
[[nodiscard]] size_t ReferenceLast(const std::vector<double>& tops, double offset, bool strict, bool* none = nullptr)
{
    const size_t count = tops.size() - 1u;
    size_t found       = 0u;
    bool any           = false;
    for (size_t item = 0u; item < count; ++item)
    {
        if (strict ? tops[item] < offset : tops[item] <= offset)
        {
            found = item;
            any   = true;
        }
    }
    if (none)
        *none = ! any;
    return found;
}

void CompareWithReference(const ListExtents& list, const Reference& reference, std::mt19937_64& random)
{
    const size_t count = reference.items.size();
    Expect(list.Count() == count, "count", count);
    const std::vector<double> tops = reference.Tops();
    for (size_t item = 0u; item <= count; ++item)
    {
        Expect(list.TopOf(item) == tops[item], "TopOf equals the reference bit for bit", item);
        Expect(list.ExtentOf(item) == reference.ExtentOf(item), "ExtentOf equals the reference", item);
    }
    Expect(list.Total() == tops[count], "Total equals the reference", count);
    if (count == 0u)
        return;
    std::vector<double> offsets{-1.0, -0.0, 0.0, tops[count], tops[count] + 1.0, std::numeric_limits<double>::infinity()};
    for (size_t item = 0u; item <= count; ++item)
    {
        offsets.push_back(tops[item]);
        offsets.push_back(tops[item] - (1.0 / 128.0));
        offsets.push_back(tops[item] + (1.0 / 128.0));
    }
    std::uniform_real_distribution<double> anywhere(-10.0, tops[count] + 10.0);
    for (int sample = 0; sample < 64; ++sample)
        offsets.push_back(anywhere(random));
    for (const double offset : offsets)
    {
        const ListExtents::Hit hit = list.ItemAt(offset);
        const size_t expected      = ReferenceLast(tops, offset, false);
        Expect(hit.index == expected, "ItemAt equals the reference", expected);
        Expect(hit.offsetInItem == offset - tops[hit.index], "ItemAt's offset inside the item", hit.index);
    }
    std::uniform_int_distribution<int> extentSteps(0, 64 * 80);
    for (int sample = 0; sample < 48; ++sample)
    {
        const double top    = anywhere(random);
        const double extent = extentSteps(random) / 64.0;
        const double before = extentSteps(random) / 256.0;
        const double after  = extentSteps(random) / 256.0;
        const auto range    = list.ItemsIn(top, extent, before, after);
        const double start  = top - before;
        const double stop   = top + extent + after;
        size_t first        = 0u;
        size_t end          = 0u;
        if (start >= tops[count])
        {
            first = count;
            end   = count;
        }
        else
        {
            first = ReferenceLast(tops, start, false);
            end   = first;
            if (stop > start)
            {
                bool none         = false;
                const size_t last = ReferenceLast(tops, stop, true, &none);
                end               = none ? first : (std::max)(first, last + 1u);
            }
        }
        Expect(range.first == first && range.end == end, "ItemsIn equals the reference", first);
        Expect(range.firstTop == tops[(std::min)(first, count)], "ItemsIn's first top", first);
    }
}

// (a) Every query equals a naive reference, bit for bit, through random sequences of every mutation.
void TestAgainstReference()
{
    std::mt19937_64 random(0x10a1u);
    std::uniform_int_distribution<int> extentSteps(0, 64 * 64); // multiples of 1/64 up to 64: every sum is exact
    const auto randomExtent = [&] { return extentSteps(random) / 64.0; };
    for (int round = 0; round < 6; ++round)
    {
        Reference reference;
        reference.defaultExtent = 1.0 + randomExtent();
        std::uniform_int_distribution<size_t> initial(0u, 2000u);
        reference.items.resize(initial(random));
        ListExtents list(reference.items.size(), reference.defaultExtent);
        CompareWithReference(list, reference, random);
        for (int step = 0; step < 40; ++step)
        {
            const size_t count = reference.items.size();
            std::uniform_int_distribution<size_t> anyIndex(0u, count + 2u);
            std::uniform_int_distribution<size_t> few(0u, 40u);
            std::uniform_int_distribution<int> operation(0, 7);
            switch (operation(random))
            {
                case 0:
                {
                    const size_t newCount = (std::min)(size_t{2000u}, std::uniform_int_distribution<size_t>(0u, 2000u)(random));
                    list.SetCount(newCount);
                    reference.items.resize(newCount);
                    break;
                }
                case 1:
                {
                    const double extent = (step % 9) == 0 ? 0.0 : randomExtent();
                    list.SetDefaultExtent(extent);
                    reference.defaultExtent = extent;
                    break;
                }
                case 2:
                case 3:
                {
                    // Several exceptions at once, some at the default (which clears one) and some of extent 0.
                    for (int item = 0; item < 12; ++item)
                    {
                        const size_t index  = anyIndex(random);
                        const double extent = (item % 5) == 0 ? reference.defaultExtent : ((item % 7) == 0 ? 0.0 : randomExtent());
                        list.SetExtent(index, extent);
                        if (index < reference.items.size())
                            reference.items[index] = extent == reference.defaultExtent ? std::nullopt : std::optional<double>{extent};
                    }
                    break;
                }
                case 4:
                {
                    const size_t index = anyIndex(random);
                    list.ClearExtent(index);
                    if (index < reference.items.size())
                        reference.items[index].reset();
                    break;
                }
                case 5:
                {
                    const size_t index = (std::min)(anyIndex(random), count);
                    const size_t added = (std::min)(few(random), size_t{2000u} - count);
                    list.Insert(index, added);
                    reference.items.insert(reference.items.begin() + static_cast<ptrdiff_t>(index), added, std::nullopt);
                    break;
                }
                case 6:
                {
                    const size_t index = anyIndex(random);
                    const size_t taken = few(random);
                    list.Remove(index, taken);
                    if (index < count)
                    {
                        const size_t end = (std::min)(count, index + taken);
                        reference.items.erase(reference.items.begin() + static_cast<ptrdiff_t>(index), reference.items.begin() + static_cast<ptrdiff_t>(end));
                    }
                    break;
                }
                default:
                {
                    // A bulk build from the reference's own sequence gives the same list.
                    std::vector<double> extents(reference.items.size());
                    for (size_t item = 0u; item < extents.size(); ++item)
                        extents[item] = reference.ExtentOf(item);
                    ListExtents built = ListExtents::FromExtents(extents, reference.defaultExtent);
                    for (size_t item = 0u; item < reference.items.size(); ++item)
                        reference.items[item] = extents[item] == reference.defaultExtent ? std::nullopt : std::optional<double>{extents[item]};
                    list = built; // copy assignment
                    break;
                }
            }
            CompareWithReference(list, reference, random);
        }
        const ListExtents copy(list);
        CompareWithReference(copy, reference, random);
    }
    // Negative and non-finite extents are stored as 0.
    ListExtents list(4u, -3.0);
    Expect(list.DefaultExtent() == 0.0 && list.Total() == 0.0, "a negative default extent is 0");
    list.SetDefaultExtent(std::numeric_limits<double>::quiet_NaN());
    Expect(list.DefaultExtent() == 0.0, "a NaN default extent is 0");
    list.SetDefaultExtent(10.0);
    list.SetExtent(1u, std::numeric_limits<double>::infinity());
    list.SetExtent(2u, -5.0);
    Expect(list.ExtentOf(1u) == 0.0 && list.ExtentOf(2u) == 0.0 && list.Total() == 20.0, "infinite and negative exceptions are 0");
    Expect(Sanitize(-1.0) == 0.0, "reference sanitize");
}

// (b) Exactness at a million and a billion items, uniform and with exceptions.
void ExpectBoundariesAgree(const ListExtents& list, uint64_t index, const char* what)
{
    if (list.ExtentOf(index) <= 0.0)
        return;
    const double top  = list.TopOf(index);
    const double next = list.TopOf(index + 1u);
    Expect(list.ItemAt(top).index == index, what, index);
    Expect(list.ItemAt(std::nextafter(next, -std::numeric_limits<double>::infinity())).index == index, what, index);
    Expect(list.ItemAt(top).offsetInItem == 0.0, "the offset inside an item at its top is 0", index);
}

void TestExactness()
{
    const double extents[]  = {28.0, 22.96, static_cast<double>(22.96f), 20.5, 1.0 / 3.0};
    const uint64_t counts[] = {1'000'000u, 1'000'000'000u};
    std::mt19937_64 random(0xe8acu);
    for (const uint64_t count : counts)
    {
        std::vector<uint64_t> samples;
        for (uint64_t index = 0u; index < 2000u; ++index)
        {
            samples.push_back(index);
            samples.push_back(count - 1u - index);
        }
        for (uint64_t power = 1u; power < count; power *= 2u)
        {
            samples.push_back(power - 1u);
            samples.push_back(power);
        }
        std::uniform_int_distribution<uint64_t> anywhere(0u, count - 1u);
        for (int sample = 0; sample < 20000; ++sample)
            samples.push_back(anywhere(random));
        for (const double extent : extents)
        {
            const ListExtents uniform(count, extent);
            for (const uint64_t index : samples)
            {
                Expect(uniform.TopOf(index) == static_cast<double>(index) * extent, "a uniform top is one multiplication", index);
                ExpectBoundariesAgree(uniform, index, "paint and hit test agree at a uniform boundary");
            }
            Expect(uniform.Total() == static_cast<double>(count) * extent, "a uniform total", count);
            Expect(uniform.ItemAt(-1.0).index == 0u && uniform.ItemAt(-1.0).offsetInItem == -1.0, "an offset before the list answers the first item");
            Expect(uniform.ItemAt(uniform.Total()).index == count - 1u, "the end answers the last item");
            Expect(uniform.ItemAt(std::numeric_limits<double>::infinity()).index == count - 1u, "infinity answers the last item");
            Expect(uniform.ItemAt(std::numeric_limits<double>::quiet_NaN()).index == 0u, "NaN answers the first item");

            // The same with a few exceptions spread over the list.
            ListExtents mixed(count, extent);
            for (uint64_t index = 3u; index < count; index = index * 7u + 11u)
                mixed.SetExtent(index, (index % 2u) ? 44.5 : 9.0);
            mixed.SetExtent(count - 1u, 100.25);
            for (const uint64_t index : samples)
                ExpectBoundariesAgree(mixed, index, "paint and hit test agree at a boundary with exceptions");
            Expect(mixed.ItemAt(mixed.Total()).index == count - 1u, "the end answers the last item with exceptions");
        }
    }

    // A zero extent: the item shares its top with the next one and is never the item at an offset, except as the last
    // item for an offset at or past the end; a range never starts at one, and one inside a range is part of it.
    ListExtents zeros(6u, 10.0);
    zeros.SetExtent(2u, 0.0);
    zeros.SetExtent(5u, 0.0);
    Expect(zeros.TopOf(2u) == 20.0 && zeros.TopOf(3u) == 20.0, "a zero-extent item shares its top with the next");
    Expect(zeros.ItemAt(20.0).index == 3u, "the item at a zero-extent item's top is the next item");
    Expect(zeros.ItemAt(19.0).index == 1u, "the item before a zero-extent item");
    Expect(zeros.ItemAt(40.0).index == 5u && zeros.Total() == 40.0, "a trailing zero-extent item answers at the end");
    Expect(zeros.ItemAt(39.0).index == 4u, "a trailing zero-extent item is not hit before the end");
    const auto across = zeros.ItemsIn(15.0, 10.0);
    Expect(across.first == 1u && across.end == 4u && across.firstTop == 10.0, "a range includes a zero-extent item inside it");
    const auto atZero = zeros.ItemsIn(20.0, 5.0);
    Expect(atZero.first == 3u && atZero.end == 4u, "a range never starts at a zero-extent item");
    ListExtents empty;
    Expect(empty.ItemAt(5.0).index == 0u && empty.Total() == 0.0 && empty.ItemsIn(0.0, 10.0).end == 0u, "an empty list");
    const ListExtents flat(1000u, 0.0);
    Expect(flat.ItemAt(0.0).index == 999u && flat.Total() == 0.0, "a list whose items all have extent 0");
}

// (c) The helpers: scroll extent and clamp, reveal, page and anchoring.
void TestHelpers()
{
    using namespace DxUi::Detail;
    const ListExtents rows(100u, 28.0);
    Expect(ListScrollableExtent(rows, 280.0) == 2520.0, "the scrollable extent");
    Expect(ListScrollableExtent(rows, 288.0, 4.0, 4.0) == 2520.0, "padding that scrolls with the items");
    Expect(ListScrollableExtent(rows, 5000.0) == 0.0, "nothing scrolls when everything fits");
    Expect(ClampListOffset(-3.0, 10.0) == 0.0 && ClampListOffset(11.0, 10.0) == 10.0 && ClampListOffset(4.5, 10.0) == 4.5, "clamp");
    Expect(ClampListOffset(4.5, 0.0) == 0.0 && ClampListOffset(std::numeric_limits<double>::quiet_NaN(), 10.0) == 0.0, "clamp of nothing or NaN");

    // Reveal: an item above aligns its top, one below its bottom, one inside does not move, a tall one aligns its top.
    Expect(ListOffsetToReveal(rows, 2u, 100.0, 280.0) == 56.0, "reveal above");
    Expect(ListOffsetToReveal(rows, 20u, 100.0, 280.0) == (21.0 * 28.0) - 280.0, "reveal below");
    Expect(ListOffsetToReveal(rows, 5u, 100.0, 280.0) == 100.0, "reveal inside");
    ListExtents tall(10u, 28.0);
    tall.SetExtent(6u, 500.0);
    Expect(ListOffsetToReveal(tall, 6u, 0.0, 280.0) == tall.TopOf(6u), "a tall item aligns its top");

    // Page: uniform is exactly index +- max(1, floor(viewport / extent)), clamped to the list.
    for (const double viewport : {1.0, 27.9, 28.0, 56.0, 280.0, 290.5, 10000.0})
    {
        const uint64_t rowsPerPage = (std::max)(uint64_t{1u}, static_cast<uint64_t>(std::floor(viewport / 28.0)));
        for (const uint64_t index : {uint64_t{0u}, uint64_t{1u}, uint64_t{9u}, uint64_t{50u}, uint64_t{98u}, uint64_t{99u}})
        {
            Expect(ListPageTarget(rows, index, viewport, true) == (std::min)(uint64_t{99u}, index + rowsPerPage), "page forward", index);
            Expect(ListPageTarget(rows, index, viewport, false) == (index > rowsPerPage ? index - rowsPerPage : 0u), "page back", index);
        }
    }
    // With exceptions: at least one item away, and the target's top within one viewport of the start's.
    ListExtents mixed(50u, 20.0);
    mixed.SetExtent(10u, 300.0);
    mixed.SetExtent(11u, 5.0);
    for (uint64_t index = 0u; index < 50u; ++index)
    {
        const uint64_t forward = ListPageTarget(mixed, index, 100.0, true);
        const uint64_t back    = ListPageTarget(mixed, index, 100.0, false);
        Expect(index == 49u ? forward == 49u : (forward > index && (forward == index + 1u || mixed.TopOf(forward) - mixed.TopOf(index) <= 100.0)),
               "page forward with exceptions",
               index);
        Expect(index == 0u ? back == 0u : (back < index && (back + 1u == index || mixed.TopOf(index) - mixed.TopOf(back) <= 100.0)),
               "page back with exceptions",
               index);
        if (forward + 1u < 50u && forward > index + 1u)
            Expect(mixed.TopOf(forward + 1u) - mixed.TopOf(index) > 100.0, "page forward goes as far as a viewport allows", index);
    }
    Expect(ListPageTarget(mixed, 9u, 100.0, true) == 10u, "a tall item is one page");

    // Anchoring: the anchor item stays at the same place through an insertion, a removal and a resize above, inside and
    // below the viewport; a removed anchor hands its place to the next surviving item.
    const auto screenTop = [](const ListExtents& list, const ListAnchor& anchor, double offset) { return list.TopOf(anchor.index) - offset; };
    ListExtents base(400u, 28.0);
    base.SetExtent(3u, 60.0);
    base.SetExtent(150u, 10.5);
    const double offset     = base.TopOf(120u) + 7.25;
    const ListAnchor anchor = CaptureListAnchor(base, offset);
    Expect(anchor.index == 120u && anchor.offsetInItem == 7.25, "the anchor is the first item in view and the offset inside it");
    const double before = screenTop(base, anchor, offset);
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughInsert(anchor, 40u, 5u); // above
        list.Insert(40u, 5u);
        list.SetExtent(41u, 90.0);
        const double after = ListOffsetForAnchor(list, moved);
        Expect(moved.index == 125u && screenTop(list, moved, after) == before && after == offset + (4.0 * 28.0) + 90.0, "insert above keeps the anchor");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughInsert(anchor, 120u, 3u); // at the anchor: before it
        list.Insert(120u, 3u);
        const double after = ListOffsetForAnchor(list, moved);
        Expect(moved.index == 123u && screenTop(list, moved, after) == before, "insert at the anchor keeps the anchor");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughInsert(anchor, 122u, 4u); // inside the viewport, below the anchor
        list.Insert(122u, 4u);
        const double after = ListOffsetForAnchor(list, moved);
        Expect(moved.index == 120u && after == offset, "insert inside the viewport below the anchor moves nothing");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughInsert(anchor, 300u, 9u); // below
        list.Insert(300u, 9u);
        Expect(ListOffsetForAnchor(list, moved) == offset, "insert below keeps the offset bit-equal");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughRemove(anchor, 2u, 10u); // above, an exception included
        list.Remove(2u, 10u);
        const double after = ListOffsetForAnchor(list, moved);
        Expect(moved.index == 110u && screenTop(list, moved, after) == before && after == offset - (9.0 * 28.0) - 60.0, "remove above keeps the anchor");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughRemove(anchor, 118u, 4u); // the anchor itself
        list.Remove(118u, 4u);
        const double after = ListOffsetForAnchor(list, moved);
        Expect(moved.index == 118u && screenTop(list, moved, after) == list.TopOf(118u) - after && after == list.TopOf(118u) + 7.25,
               "a removed anchor hands its place to the next surviving item");
        const auto removed = MoveListIndexThroughRemove(120u, 118u, 4u);
        Expect(removed.removed && removed.index == 118u, "a removed index is the next surviving item");
        Expect(! MoveListIndexThroughRemove(117u, 118u, 4u).removed && MoveListIndexThroughRemove(130u, 118u, 4u).index == 126u, "indices around a removal");
    }
    {
        ListExtents list       = base;
        const ListAnchor moved = MoveListAnchorThroughRemove(anchor, 200u, 50u); // below, an exception included
        list.Remove(200u, 50u);
        Expect(ListOffsetForAnchor(list, moved) == offset, "remove below keeps the offset bit-equal");
    }
    {
        ListExtents list = base;
        list.SetExtent(30u, 77.5); // resize above
        const double after = ListOffsetForAnchor(list, anchor);
        Expect(screenTop(list, anchor, after) == before && after == offset + (77.5 - 28.0), "a resize above keeps the anchor");
        list.SetExtent(121u, 99.0); // resize inside, below the anchor
        Expect(ListOffsetForAnchor(list, anchor) == after, "a resize below the anchor moves nothing");
        list.SetExtent(120u, 40.0); // the anchor itself grows: its top stays
        Expect(ListOffsetForAnchor(list, anchor) == after, "a resized anchor keeps its top");
    }
    Expect(MoveListIndexThroughInsert(5u, 5u, 2u) == 7u && MoveListIndexThroughInsert(4u, 5u, 2u) == 4u, "indices around an insertion");
}

// (f) Boundaries: SnapListOffset, ListAlignedScrollableExtent and ListRestingOffset against references that keep one top per
// item. A boundary is a top tops[j], j in [0, count]; it names the last index with that top.
struct ReferenceBoundary
{
    size_t index = 0u;
    double top   = 0.0;
};

[[nodiscard]] ReferenceBoundary ReferenceLastWithTop(const std::vector<double>& tops, double top)
{
    const auto found = std::upper_bound(tops.begin(), tops.end(), top);
    const size_t at  = static_cast<size_t>(found - tops.begin()) - 1u;
    return ReferenceBoundary{at, tops[at]};
}

[[nodiscard]] ReferenceBoundary ReferenceSnap(const std::vector<double>& tops, double offset, DxUi::Detail::ListSnap rule)
{
    const size_t count = tops.size() - 1u;
    if (count == 0u)
        return {};
    if (std::isnan(offset) || offset <= 0.0)
        return ReferenceLastWithTop(tops, 0.0);
    if (offset >= tops[count])
        return ReferenceLastWithTop(tops, tops[count]);
    const ReferenceBoundary before = ReferenceLastWithTop(tops, offset);                  // the largest top at or before the offset
    const double nextTop           = *std::lower_bound(tops.begin(), tops.end(), offset); // the smallest top at or after it
    const ReferenceBoundary after  = ReferenceLastWithTop(tops, nextTop);
    switch (rule)
    {
        case DxUi::Detail::ListSnap::AtOrBefore: return before;
        case DxUi::Detail::ListSnap::AtOrAfter: return after;
        case DxUi::Detail::ListSnap::Nearest:
        default: return (offset - before.top) < (after.top - offset) ? before : after;
    }
}

// The Grid's AlignVerticalScrollExtentToVisibleItemBoundary: the smallest item top (below the count) at or after the raw
// extent, or the raw extent when there is none.
[[nodiscard]] double ReferenceAligned(const std::vector<double>& tops, double viewport)
{
    const size_t count = tops.size() - 1u;
    const double raw   = (std::max)(0.0, tops[count] - (std::max)(0.0, viewport));
    if (raw <= 0.0)
        return 0.0;
    const auto found = std::lower_bound(tops.begin(), tops.begin() + static_cast<ptrdiff_t>(count), raw);
    return found == tops.begin() + static_cast<ptrdiff_t>(count) ? raw : *found;
}

// The Grid's NormalizeVerticalScrollOffset.
[[nodiscard]] double ReferenceResting(const std::vector<double>& tops, double offset, double viewport)
{
    const size_t count   = tops.size() - 1u;
    const double raw     = (std::max)(0.0, tops[count] - (std::max)(0.0, viewport));
    const double aligned = ReferenceAligned(tops, viewport);
    const double clamped = (aligned > 0.0 && ! std::isnan(offset)) ? (std::clamp)(offset, 0.0, aligned) : 0.0;
    if (clamped <= 0.0)
        return 0.0;
    if (clamped >= aligned || clamped >= raw)
        return aligned;
    return (std::min)(aligned, ReferenceLastWithTop(tops, clamped).top);
}

void CompareBoundaries(const ListExtents& list, const std::vector<double>& tops, const std::vector<double>& offsets, const std::vector<double>& viewports)
{
    using DxUi::Detail::ListSnap;
    for (const double offset : offsets)
    {
        for (const ListSnap rule : {ListSnap::AtOrBefore, ListSnap::Nearest, ListSnap::AtOrAfter})
        {
            const auto snapped  = DxUi::Detail::SnapListOffset(list, offset, rule);
            const auto expected = ReferenceSnap(tops, offset, rule);
            Expect(snapped.index == expected.index && snapped.top == expected.top, "SnapListOffset equals the reference", expected.index);
            Expect(snapped.top == list.TopOf(snapped.index), "a boundary's top is TopOf its index", snapped.index);
        }
    }
    for (const double viewport : viewports)
    {
        Expect(DxUi::Detail::ListAlignedScrollableExtent(list, viewport) == ReferenceAligned(tops, viewport), "the aligned extent equals the reference");
        for (const double offset : offsets)
            Expect(DxUi::Detail::ListRestingOffset(list, offset, viewport) == ReferenceResting(tops, offset, viewport),
                   "the resting offset equals the reference");
    }
}

void TestBoundaries()
{
    using DxUi::Detail::ListSnap;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    std::mt19937_64 random(0xb0d1u);
    std::uniform_int_distribution<int> extentSteps(0, 64 * 64); // multiples of 1/64: every sum is exact

    // Random small lists, mixed extents with zeros, every top and the offsets around it.
    for (int round = 0; round < 8; ++round)
    {
        const size_t count  = std::uniform_int_distribution<size_t>(0u, 600u)(random);
        const double extent = round == 7 ? 0.0 : 1.0 + (extentSteps(random) / 64.0);
        ListExtents list(count, extent);
        std::vector<double> tops(count + 1u, 0.0);
        for (size_t item = 0u; item < count; ++item)
        {
            double own = extent;
            if ((item % 11u) == 3u)
                own = 0.0;
            else if ((item % 7u) == 5u)
                own = extentSteps(random) / 64.0;
            list.SetExtent(item, own);
            tops[item + 1u] = tops[item] + own;
        }
        std::vector<double> offsets{-1.0, -0.0, 0.0, nan, inf, tops[count], tops[count] + 1.0};
        for (const double top : tops)
        {
            offsets.push_back(top);
            offsets.push_back(top + (1.0 / 128.0));
            offsets.push_back(top - (1.0 / 128.0));
        }
        for (size_t item = 0u; item < count; ++item)
            offsets.push_back((tops[item] + tops[item + 1u]) / 2.0); // a tie between two boundaries
        std::uniform_real_distribution<double> anywhere(-5.0, tops[count] + 5.0);
        for (int sample = 0; sample < 64; ++sample)
            offsets.push_back(anywhere(random));
        std::vector<double> viewports{-1.0, 0.0, 1.0 / 128.0, extent / 2.0, extent, 3.5 * extent, tops[count], tops[count] + 10.0};
        for (int sample = 0; sample < 8; ++sample)
            viewports.push_back(anywhere(random));
        CompareBoundaries(list, tops, offsets, viewports);
    }

    // A million items with one top per item: uniform (tops by the uniform rule, one multiplication) and mixed (accumulated,
    // exact in multiples of 1/64), with zero-extent exceptions and a tall last item.
    {
        constexpr size_t count = 1'000'000u;
        std::vector<size_t> samples;
        for (size_t index = 0u; index < 300u; ++index)
        {
            samples.push_back(index);
            samples.push_back(count - 1u - index);
        }
        std::uniform_int_distribution<size_t> anyIndex(0u, count - 1u);
        for (int sample = 0; sample < 3000; ++sample)
            samples.push_back(anyIndex(random));
        for (const double extent : {28.0, 22.96, 22.984375})
        {
            for (const bool mixed : {false, true})
            {
                if (mixed && extent == 22.96)
                    continue; // accumulated sums of 22.96 are not exact; the uniform rule covers it
                ListExtents list(count, extent);
                std::vector<double> tops(count + 1u, 0.0);
                for (size_t item = 0u; item < count; ++item)
                {
                    double own = extent;
                    if (mixed && (item % 37u) == 5u)
                        own = (item % 3u) == 0u ? 0.0 : ((item % 2u) ? 44.5 : 9.0);
                    if (mixed && item + 1u == count)
                        own = 100.25;
                    if (own != extent)
                        list.SetExtent(item, own); // appended in index order: O(1) each
                    tops[item + 1u] = mixed ? tops[item] + own : static_cast<double>(item + 1u) * extent;
                }
                std::vector<double> offsets{-3.0, 0.0, tops[count], tops[count] + 3.0};
                for (const size_t index : samples)
                {
                    const double top  = tops[index];
                    const double next = tops[index + 1u];
                    offsets.push_back(top);
                    offsets.push_back(top + ((next - top) / 4.0));
                    offsets.push_back((top + next) / 2.0);
                    offsets.push_back(std::nextafter(next, -inf));
                }
                const std::vector<double> viewports{0.0, extent * 8.0, (extent * 8.0) + 3.0, 280.5, tops[count] + 1.0};
                CompareBoundaries(list, tops, offsets, viewports);
            }
        }
    }

    // A billion items: one top per item does not fit in memory, so the reference top is the sum the definition gives,
    // index * extent plus what each exception before it adds (exact in multiples of 1/64).
    {
        constexpr uint64_t count = 1'000'000'000u;
        for (const double extent : {28.0, 20.5})
        {
            ListExtents list(count, extent);
            std::vector<std::pair<uint64_t, double>> exceptions;
            for (uint64_t index = 3u; index < count - 100u; index = index * 7u + 11u)
                exceptions.emplace_back(index, (index % 3u) == 0u ? 0.0 : 44.5);
            for (const auto& [index, own] : exceptions)
                list.SetExtent(index, own);
            const auto referenceExtent = [&](uint64_t index)
            {
                for (const auto& [at, own] : exceptions)
                    if (at == index)
                        return own;
                return index < count ? extent : 0.0;
            };
            const auto referenceTop = [&](uint64_t index)
            {
                double top = static_cast<double>(index) * extent;
                for (const auto& [at, own] : exceptions)
                    if (at < index)
                        top += own - extent;
                return top;
            };
            std::vector<uint64_t> samples{0u, 1u, 2u, 3u, 4u, count - 2u, count - 1u};
            for (const auto& [at, own] : exceptions)
            {
                samples.push_back(at);
                samples.push_back(at + 1u);
                if (at > 0u)
                    samples.push_back(at - 1u);
            }
            std::uniform_int_distribution<uint64_t> anywhere(0u, count - 1u);
            for (int sample = 0; sample < 2000; ++sample)
                samples.push_back(anywhere(random));
            for (const uint64_t index : samples)
            {
                const double own = referenceExtent(index);
                if (own <= 0.0)
                    continue;
                const double top = referenceTop(index);
                uint64_t next    = index + 1u;
                while (next < count && referenceExtent(next) <= 0.0)
                    ++next; // the boundary names the last index with that top
                const double nextTop = referenceTop(next);
                for (const double fraction : {0.0, 0.25, 0.5, 0.75})
                {
                    const double offset = top + (own * fraction);
                    const auto before   = DxUi::Detail::SnapListOffset(list, offset, ListSnap::AtOrBefore);
                    const auto after    = DxUi::Detail::SnapListOffset(list, offset, ListSnap::AtOrAfter);
                    const auto nearest  = DxUi::Detail::SnapListOffset(list, offset, ListSnap::Nearest);
                    Expect(before.index == index && before.top == top, "a billion items: at or before", index);
                    Expect(fraction == 0.0 ? (after.index == index && after.top == top) : (after.index == next && after.top == nextTop),
                           "a billion items: at or after",
                           index);
                    Expect(nearest.index == (fraction < 0.5 ? index : next), "a billion items: nearest, a tie goes to the later", index);
                }
            }
            // The aligned extent and the resting offset near the end, where the last items are uniform: a viewport of k items
            // and a fraction leaves the raw extent inside item count - k - 1, so the aligned extent is the top of count - k.
            const double total = referenceTop(count);
            Expect(list.Total() == total, "a billion items: the total", count);
            for (const uint64_t rows : {uint64_t{1u}, uint64_t{8u}, uint64_t{30u}})
            {
                const double whole = static_cast<double>(rows) * extent;
                Expect(DxUi::Detail::ListAlignedScrollableExtent(list, whole) == total - whole, "a billion items: an aligned extent on a boundary stays");
                const double aligned = DxUi::Detail::ListAlignedScrollableExtent(list, whole + 3.0);
                Expect(aligned == referenceTop(count - rows), "a billion items: the aligned extent", rows);
                Expect(DxUi::Detail::ListRestingOffset(list, total, whole + 3.0) == aligned, "a billion items: the end rests at the aligned extent");
                Expect(DxUi::Detail::ListRestingOffset(list, referenceTop(count / 2u) + 1.0, whole + 3.0) == referenceTop(count / 2u),
                       "a billion items: a resting offset snaps at or before");
            }
        }
    }

    // Edges: an empty list, a list whose items all have extent 0, a viewport taller than the list, a viewport shorter than
    // the last item.
    {
        const ListExtents empty;
        Expect(DxUi::Detail::SnapListOffset(empty, 10.0, ListSnap::Nearest).index == 0u && DxUi::Detail::ListAlignedScrollableExtent(empty, 10.0) == 0.0 &&
                   DxUi::Detail::ListRestingOffset(empty, 10.0, 10.0) == 0.0,
               "an empty list");
        const ListExtents flat(1000u, 0.0);
        const auto flatSnap = DxUi::Detail::SnapListOffset(flat, 5.0, ListSnap::AtOrBefore);
        Expect(flatSnap.index == 1000u && flatSnap.top == 0.0 && DxUi::Detail::SnapListOffset(flat, -5.0, ListSnap::AtOrAfter).index == 1000u,
               "a list of zero-extent items has one boundary, the end");
        const ListExtents rows(10u, 30.0);
        Expect(DxUi::Detail::ListAlignedScrollableExtent(rows, 500.0) == 0.0 && DxUi::Detail::ListRestingOffset(rows, 40.0, 500.0) == 0.0,
               "a viewport taller than the list scrolls nothing");
        Expect(DxUi::Detail::ListAlignedScrollableExtent(rows, 10.0) == 290.0 && DxUi::Detail::ListRestingOffset(rows, 285.0, 10.0) == 270.0,
               "a viewport shorter than the last item keeps the raw extent");
        Expect(DxUi::Detail::SnapListOffset(rows, -1.0, ListSnap::AtOrAfter).top == 0.0 &&
                   DxUi::Detail::SnapListOffset(rows, 400.0, ListSnap::AtOrBefore).index == 10u,
               "an offset before the list snaps to the first boundary, one past the end to the end");
        Expect(DxUi::Detail::SnapListOffset(rows, 45.0, ListSnap::Nearest).index == 2u &&
                   DxUi::Detail::SnapListOffset(rows, 44.0, ListSnap::Nearest).index == 1u,
               "a tie goes to the later boundary");
    }

    // Cost: with a million exceptions a snap is two item searches and three tops.
    {
        ListExtents list(1'000'000'000u, 22.96);
        for (uint64_t index = 0u; index < 1'000'000'000u; index += 1000u)
            list.SetExtent(index, 30.0 + static_cast<double>(index % 7u));
        std::uniform_int_distribution<uint64_t> anywhere(0u, list.Count() - 1u);
        uint64_t worstSnap    = 0u;
        uint64_t worstAligned = 0u;
        for (int sample = 0; sample < 500; ++sample)
        {
            const double offset = list.TopOf(anywhere(random)) + 5.0;
            DxUi::Detail::WorkCounterScope work;
            const auto snapped = DxUi::Detail::SnapListOffset(list, offset, ListSnap::Nearest);
            worstSnap          = (std::max)(worstSnap, work.Delta().lists.listExtentsSteps);
            work.Restart();
            const double resting = DxUi::Detail::ListRestingOffset(list, offset, 600.0 + static_cast<double>(sample));
            worstAligned         = (std::max)(worstAligned, work.Delta().lists.listExtentsSteps);
            Expect(snapped.top <= offset + 30.0 && resting <= list.Total(), "a snap near the offset", snapped.index);
        }
        Expect(worstSnap <= (2u * 40u) + (3u * 21u), "a snap takes two searches and three tops", worstSnap);
        Expect(worstAligned <= 3u * ((2u * 40u) + (3u * 21u)), "a resting offset takes a bounded number of steps", worstAligned);
        std::printf("List boundaries cost with 10^6 exceptions: SnapListOffset %llu, ListRestingOffset %llu steps at most.\n",
                    static_cast<unsigned long long>(worstSnap),
                    static_cast<unsigned long long>(worstAligned));
    }
}

#if defined(_DEBUG)
int g_allocations = 0;
int CountAllocations(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
{
    if (type == _HOOK_ALLOC || type == _HOOK_REALLOC)
        ++g_allocations;
    return 1;
}
#endif

// (d) Memory: proportional to the exceptions. A uniform list allocates nothing: HeapBytes is 0 in every configuration, and in
// a debug build the CRT allocation hook sees no allocation while one is built and queried.
void TestMemory()
{
#if defined(_DEBUG)
    // The hook that was there is put back; the CRT calls hooks from C, so it is held as a function that does not throw.
    using AllocationHook = int(__cdecl*)(int, void*, size_t, int, long, const unsigned char*, int) noexcept;
    g_allocations        = 0;
    const auto previous  = reinterpret_cast<AllocationHook>(_CrtSetAllocHook(&CountAllocations));
#endif
    double sink = 0.0;
    {
        const ListExtents uniform(1'000'000'000u, 28.0);
        sink += uniform.TopOf(500'000'000u) + uniform.ItemAt(1.0e9).offsetInItem + static_cast<double>(uniform.ItemsIn(1.0e9, 600.0).end);
        sink += DxUi::Detail::ListOffsetToReveal(uniform, 7u, 0.0, 280.0) + static_cast<double>(DxUi::Detail::ListPageTarget(uniform, 7u, 280.0, true));
        Expect(uniform.HeapBytes() == 0u && uniform.ExceptionCount() == 0u, "a uniform list holds nothing on the heap");
    }
#if defined(_DEBUG)
    _CrtSetAllocHook(previous);
    Expect(g_allocations == 0, "a uniform list allocates nothing (CRT allocation hook)", static_cast<uint64_t>(g_allocations));
#endif
    ListExtents billion(1'000'000'000u, 28.0);
    billion.SetExtent(10u, 40.0);
    billion.SetExtent(500'000'000u, 12.0);
    billion.SetExtent(999'999'999u, 100.0);
    Expect(billion.ExceptionCount() == 3u, "a billion items with three exceptions hold three entries");
    Expect(billion.HeapBytes() <= 4u * 24u, "and the heap holds no more than a small array", billion.HeapBytes());
    Expect(billion.Total() == (999'999'997.0 * 28.0) + 152.0 && sink > 0.0, "a billion items' total");
}

// (e) Cost: with a million exceptions a query takes about log2(10^6) = 20 search steps plus a constant correction. The
// diagnostics counter lists.listExtentsSteps counts every halving and every correction step.
void TestCost()
{
    ListExtents list(1'000'000'000u, 22.96);
    for (uint64_t index = 0u; index < 1'000'000'000u; index += 1000u)
        list.SetExtent(index, 30.0 + static_cast<double>(index % 7u)); // appended in order: O(1) each
    Expect(list.ExceptionCount() == 1'000'000u, "a million exceptions");
    std::mt19937_64 random(0xc057u);
    std::uniform_int_distribution<uint64_t> anywhere(0u, list.Count() - 1u);
    uint64_t worstTop    = 0u;
    uint64_t worstItemAt = 0u;
    uint64_t worstRange  = 0u;
    for (int sample = 0; sample < 2000; ++sample)
    {
        const uint64_t index = anywhere(random);
        DxUi::Detail::WorkCounterScope work;
        const double top = list.TopOf(index);
        worstTop         = (std::max)(worstTop, work.Delta().lists.listExtentsSteps);
        work.Restart();
        const auto hit = list.ItemAt(top + 3.0);
        worstItemAt    = (std::max)(worstItemAt, work.Delta().lists.listExtentsSteps);
        Expect(hit.index == index, "the item at a top is that item", index);
        work.Restart();
        const auto range = list.ItemsIn(top, 900.0, 28.0, 28.0);
        worstRange       = (std::max)(worstRange, work.Delta().lists.listExtentsSteps);
        Expect(range.first <= index && range.end > index, "the range holds the item at its top", index);
    }
    Expect(worstTop <= 21u, "TopOf takes at most 21 steps with a million exceptions", worstTop);
    Expect(worstItemAt <= 40u, "ItemAt takes at most 40 steps with a million exceptions", worstItemAt);
    Expect(worstRange <= 44u, "ItemsIn (two searches) takes at most 44 steps with a million exceptions", worstRange);
    std::printf("List extents cost with 10^6 exceptions: TopOf %llu, ItemAt %llu, ItemsIn %llu steps at most.\n",
                static_cast<unsigned long long>(worstTop),
                static_cast<unsigned long long>(worstItemAt),
                static_cast<unsigned long long>(worstRange));
}

// The menu popup (W10.1 slice B2): reveal with margins against the rule written out with one top per item, on mixed extents,
// every item from offsets across the list, with no margin, margins that fit and margins that do not.
void TestRevealWithMargins()
{
    using DxUi::Detail::ListOffsetToReveal;
    using DxUi::Detail::ListOffsetToRevealWithMargins;
    ListExtents list(40u, 30.0);
    std::vector<double> tops{0.0};
    for (uint64_t i = 0; i < 40u; ++i)
    {
        const double extent = i % 7u == 3u ? 9.0 : (i % 11u == 5u ? 72.0 : 30.0);
        if (extent != 30.0)
            list.SetExtent(i, extent);
        tops.push_back(tops.back() + extent);
    }
    const double viewports[] = {20.0, 100.0, 333.25};
    const double margins[]   = {0.0, -5.0, 4.0, 4.0 + 123.0, 10'000.0};
    for (const double viewport : viewports)
    {
        for (double offset = -10.0; offset < tops.back() + 20.0; offset += 17.25)
        {
            for (uint64_t i = 0; i < 40u; ++i)
            {
                Expect(ListOffsetToRevealWithMargins(list, i, offset, viewport, 0.0, 0.0) == ListOffsetToReveal(list, i, offset, viewport),
                       "reveal with no margin is ListOffsetToReveal",
                       i);
                for (const double before : margins)
                {
                    for (const double after : margins)
                    {
                        double top    = tops[i] - (before > 0.0 ? before : 0.0);
                        double bottom = tops[i + 1u] + (after > 0.0 ? after : 0.0);
                        if (bottom - top > viewport)
                        {
                            top    = tops[i];
                            bottom = tops[i + 1u];
                        }
                        double expected = offset;
                        if (bottom - top > viewport || top < offset)
                            expected = top;
                        else if (bottom > offset + viewport)
                            expected = bottom - viewport;
                        Expect(ListOffsetToRevealWithMargins(list, i, offset, viewport, before, after) == expected,
                               "reveal with margins equals the per-item rule",
                               i);
                    }
                }
            }
        }
    }
    uint64_t steps = 0u;
    {
        ListExtents many(1'000'000u, 30.0);
        for (uint64_t i = 0; i < 1'000'000u; i += 50u)
            many.SetExtent(i, 47.0);
        const DxUi::Detail::WorkCounterScope work;
        static_cast<void>(ListOffsetToRevealWithMargins(many, 777'777u, 0.0, 400.0, 4.0, 4.0));
        steps = work.Delta().lists.listExtentsSteps;
    }
    Expect(steps <= 42u, "reveal with margins is two searches over 20,000 exceptions", steps);
}
} // namespace

bool TestListExtents()
{
    g_passed = true;
    TestAgainstReference();
    TestExactness();
    TestHelpers();
    TestBoundaries();
    TestMemory();
    TestCost();
    TestRevealWithMargins();
    return g_passed;
}
