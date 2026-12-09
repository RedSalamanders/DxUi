#include "Support/ListExtents.h"

#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace DxUi::Detail
{
namespace
{
constexpr uint64_t kNone = (std::numeric_limits<uint64_t>::max)();

[[nodiscard]] double SanitizeExtent(double extent) noexcept
{
    return std::isfinite(extent) && extent > 0.0 ? extent : 0.0;
}
} // namespace

ListExtents::ListExtents(uint64_t count, double defaultExtent) noexcept
    : _count((std::min)(count, kListExtentsMaxCount)),
      _defaultExtent(SanitizeExtent(defaultExtent))
{
}

ListExtents::ListExtents(const ListExtents& other) : _count(other._count), _defaultExtent(other._defaultExtent)
{
    if (other._size != 0u)
    {
        _exceptions = std::make_unique_for_overwrite<Exception[]>(other._size);
        std::copy_n(other._exceptions.get(), other._size, _exceptions.get());
        _size     = other._size;
        _capacity = other._size;
    }
}

ListExtents& ListExtents::operator=(const ListExtents& other)
{
    if (this != &other)
    {
        ListExtents copy(other);
        *this = std::move(copy);
    }
    return *this;
}

ListExtents::ListExtents(ListExtents&& other) noexcept
    : _count(other._count),
      _defaultExtent(other._defaultExtent),
      _exceptions(std::move(other._exceptions)),
      _size(other._size),
      _capacity(other._capacity)
{
    other._size     = 0u;
    other._capacity = 0u;
}

ListExtents& ListExtents::operator=(ListExtents&& other) noexcept
{
    if (this != &other)
    {
        _count          = other._count;
        _defaultExtent  = other._defaultExtent;
        _exceptions     = std::move(other._exceptions);
        _size           = other._size;
        _capacity       = other._capacity;
        other._size     = 0u;
        other._capacity = 0u;
    }
    return *this;
}

ListExtents ListExtents::FromExtents(std::span<const double> extents, double defaultExtent)
{
    ListExtents list(static_cast<uint64_t>(extents.size()), defaultExtent);
    size_t exceptions = 0u;
    for (const double extent : extents)
        exceptions += SanitizeExtent(extent) != list._defaultExtent ? 1u : 0u;
    if (exceptions == 0u)
        return list;
    list._exceptions = std::make_unique_for_overwrite<Exception[]>(exceptions);
    list._capacity   = exceptions;
    double before    = 0.0;
    for (size_t index = 0u; index != extents.size(); ++index)
    {
        const double extent = SanitizeExtent(extents[index]);
        if (extent == list._defaultExtent)
            continue;
        list._exceptions[list._size++] = Exception{static_cast<uint64_t>(index), extent, before};
        before += extent;
    }
    return list;
}

size_t ListExtents::ExceptionsBefore(uint64_t index) const noexcept
{
    // The number of exceptions whose index is below `index`: a binary search, one step per halving.
    size_t low  = 0u;
    size_t high = _size;
    while (low < high)
    {
        ++Work().lists.listExtentsSteps;
        const size_t middle = low + ((high - low) / 2u);
        if (_exceptions[middle].index < index)
            low = middle + 1u;
        else
            high = middle;
    }
    return low;
}

double ListExtents::TopWith(uint64_t index, size_t exceptionsBefore) const noexcept
{
    if (exceptionsBefore == 0u)
        return static_cast<double>(index) * _defaultExtent;
    const Exception& last = _exceptions[exceptionsBefore - 1u];
    return (static_cast<double>(index - exceptionsBefore) * _defaultExtent) + (last.before + last.extent);
}

double ListExtents::TopOf(uint64_t index) const noexcept
{
    return TopWith(index, _size == 0u ? 0u : ExceptionsBefore(index));
}

double ListExtents::ExtentOf(uint64_t index) const noexcept
{
    if (index >= _count)
        return 0.0;
    if (_size == 0u)
        return _defaultExtent;
    const size_t position = ExceptionsBefore(index);
    return position < _size && _exceptions[position].index == index ? _exceptions[position].extent : _defaultExtent;
}

uint64_t ListExtents::LastAtOrBefore(double offset, bool strict, double* top) const noexcept
{
    // The largest index below the count whose top passes (<= offset, or < offset when strict); kNone when even item 0 does
    // not. Tops never decrease with the index, so the passing items are a prefix: first the exceptions are searched by their
    // tops, which leaves one uniform run whose first top passes and whose end does not; inside it the index comes from one
    // division and is corrected by comparing the very tops TopOf computes, so the answer agrees with TopOf bit for bit.
    const auto passes = [offset, strict](double value) noexcept { return strict ? value < offset : value <= offset; };
    if (_count == 0u || ! passes(0.0))
        return kNone;
    size_t low  = 0u;
    size_t high = _size;
    while (low < high)
    {
        ++Work().lists.listExtentsSteps;
        const size_t middle = low + ((high - low) / 2u);
        if (passes(TopWith(_exceptions[middle].index, middle)))
            low = middle + 1u;
        else
            high = middle;
    }
    const size_t passed     = low;
    const uint64_t best     = passed == 0u ? kNone : _exceptions[passed - 1u].index;
    const uint64_t runStart = passed == 0u ? 0u : best + 1u;
    const uint64_t runEnd   = passed < _size ? _exceptions[passed].index : _count;
    const double startTop   = runStart < runEnd ? TopWith(runStart, passed) : 0.0;
    if (runStart >= runEnd || ! passes(startTop))
    {
        // The passing exception itself (TopOf counts the exceptions before it, one fewer).
        if (top && best != kNone)
            *top = TopWith(best, passed - 1u);
        return best;
    }
    const uint64_t last = runEnd - 1u;
    uint64_t index      = last;
    if (_defaultExtent > 0.0)
    {
        const double estimate = std::floor((offset - startTop) / _defaultExtent);
        const double span     = static_cast<double>(last - runStart);
        index                 = runStart + static_cast<uint64_t>((std::clamp)(estimate, 0.0, span));
    }
    double indexTop = TopWith(index, passed);
    while (index > runStart && ! passes(indexTop))
    {
        ++Work().lists.listExtentsSteps;
        --index;
        indexTop = TopWith(index, passed);
    }
    while (index < last)
    {
        const double nextTop = TopWith(index + 1u, passed);
        if (! passes(nextTop))
            break;
        ++Work().lists.listExtentsSteps;
        ++index;
        indexTop = nextTop;
    }
    if (top)
        *top = indexTop;
    return index;
}

ListExtents::Hit ListExtents::ItemAt(double offset) const noexcept
{
    if (_count == 0u || std::isnan(offset))
        return {};
    double top           = 0.0;
    const uint64_t index = LastAtOrBefore(offset, false, &top);
    if (index == kNone)
        return Hit{0u, offset};
    return Hit{index, offset - top};
}

ListExtents::Range ListExtents::ItemsIn(double viewportTop, double viewportExtent, double overscanBefore, double overscanAfter) const noexcept
{
    const double start = viewportTop - overscanBefore;
    const double stop  = viewportTop + viewportExtent + overscanAfter;
    if (_count == 0u)
        return {};
    const double total = Total();
    if (start >= total)
        return Range{_count, _count, total};
    double firstTop = 0.0;
    uint64_t first  = LastAtOrBefore(start, false, &firstTop);
    if (first == kNone)
    {
        first    = 0u;
        firstTop = 0.0;
    }
    if (! (stop > start))
        return Range{first, first, firstTop};
    const uint64_t last = LastAtOrBefore(stop, true, nullptr);
    if (last == kNone)
        return Range{first, first, firstTop};
    return Range{first, (std::max)(first, last + 1u), firstTop};
}

void ListExtents::RecomputeFrom(size_t position) noexcept
{
    double before = position == 0u ? 0.0 : _exceptions[position - 1u].before + _exceptions[position - 1u].extent;
    for (size_t index = position; index < _size; ++index)
    {
        _exceptions[index].before = before;
        before += _exceptions[index].extent;
    }
}

void ListExtents::EraseRange(size_t first, size_t last) noexcept
{
    if (first >= last)
        return;
    std::move(_exceptions.get() + last, _exceptions.get() + _size, _exceptions.get() + first);
    _size -= last - first;
}

void ListExtents::InsertAt(size_t position, const Exception& exception)
{
    if (_size == _capacity)
    {
        const size_t capacity = (std::max)(size_t{4u}, _capacity * 2u);
        auto grown            = std::make_unique_for_overwrite<Exception[]>(capacity);
        std::copy_n(_exceptions.get(), _size, grown.get());
        _exceptions = std::move(grown);
        _capacity   = capacity;
    }
    std::move_backward(_exceptions.get() + position, _exceptions.get() + _size, _exceptions.get() + _size + 1u);
    _exceptions[position] = exception;
    ++_size;
}

void ListExtents::SetCount(uint64_t count) noexcept
{
    _count = (std::min)(count, kListExtentsMaxCount);
    if (_size != 0u)
        _size = ExceptionsBefore(_count);
}

void ListExtents::SetDefaultExtent(double extent) noexcept
{
    _defaultExtent = SanitizeExtent(extent);
}

void ListExtents::SetExtent(uint64_t index, double extent)
{
    if (index >= _count)
        return;
    extent                = SanitizeExtent(extent);
    const size_t position = _size == 0u ? 0u : ExceptionsBefore(index);
    const bool present    = position < _size && _exceptions[position].index == index;
    if (extent == _defaultExtent)
    {
        if (present)
        {
            EraseRange(position, position + 1u);
            RecomputeFrom(position);
        }
        return;
    }
    if (present)
        _exceptions[position].extent = extent;
    else
        InsertAt(position, Exception{index, extent, 0.0});
    RecomputeFrom(position);
}

void ListExtents::ClearExtent(uint64_t index) noexcept
{
    if (_size == 0u)
        return;
    const size_t position = ExceptionsBefore(index);
    if (position < _size && _exceptions[position].index == index)
    {
        EraseRange(position, position + 1u);
        RecomputeFrom(position);
    }
}

void ListExtents::Insert(uint64_t index, uint64_t count) noexcept
{
    index = (std::min)(index, _count);
    count = (std::min)(count, kListExtentsMaxCount - _count);
    if (count == 0u)
        return;
    _count += count;
    for (size_t position = _size == 0u ? 0u : ExceptionsBefore(index); position < _size; ++position)
        _exceptions[position].index += count;
}

void ListExtents::Remove(uint64_t index, uint64_t count) noexcept
{
    if (index >= _count || count == 0u)
        return;
    count = (std::min)(count, _count - index);
    _count -= count;
    if (_size == 0u)
        return;
    const size_t first = ExceptionsBefore(index);
    const size_t last  = ExceptionsBefore(index + count);
    EraseRange(first, last);
    for (size_t position = first; position < _size; ++position)
        _exceptions[position].index -= count;
    RecomputeFrom(first);
}

double ListScrollableExtent(const ListExtents& list, double viewportExtent, double paddingBefore, double paddingAfter) noexcept
{
    const double viewport = (std::max)(0.0, viewportExtent - paddingBefore - paddingAfter);
    return (std::max)(0.0, list.Total() - viewport);
}

double ClampListOffset(double offset, double scrollableExtent) noexcept
{
    if (! (scrollableExtent > 0.0) || std::isnan(offset))
        return 0.0;
    return (std::clamp)(offset, 0.0, scrollableExtent);
}

double ListOffsetToReveal(const ListExtents& list, uint64_t index, double offset, double viewportExtent) noexcept
{
    const double top    = list.TopOf(index);
    const double extent = list.ExtentOf(index);
    if (top < offset || extent > viewportExtent)
        return top;
    const double bottom = top + extent;
    if (bottom > offset + viewportExtent)
        return bottom - viewportExtent;
    return offset;
}

uint64_t ListPageTarget(const ListExtents& list, uint64_t index, double viewportExtent, bool forward) noexcept
{
    const uint64_t count = list.Count();
    if (count == 0u)
        return 0u;
    index         = (std::min)(index, count - 1u);
    uint64_t step = 1u;
    if (list.ExceptionCount() == 0u)
    {
        const double rows = list.DefaultExtent() > 0.0 ? std::floor(viewportExtent / list.DefaultExtent()) : 0.0;
        step              = rows >= 1.0 ? (rows >= static_cast<double>(count) ? count : static_cast<uint64_t>(rows)) : 1u;
    }
    else if (forward)
    {
        // The farthest item whose top is within one viewport below the top of `index`.
        const ListExtents::Hit hit = list.ItemAt(list.TopOf(index) + (std::max)(0.0, viewportExtent));
        step                       = hit.index > index ? hit.index - index : 1u;
    }
    else
    {
        // The nearest item above whose top is no more than one viewport above the top of `index`.
        const double reach = list.TopOf(index) - (std::max)(0.0, viewportExtent);
        uint64_t target    = index;
        if (reach <= 0.0)
            target = 0u;
        else
        {
            const ListExtents::Hit hit = list.ItemAt(reach);
            target                     = list.TopOf(hit.index) < reach ? hit.index + 1u : hit.index;
        }
        step = target < index ? index - target : 1u;
    }
    if (forward)
        return count - 1u - index < step ? count - 1u : index + step;
    return index < step ? 0u : index - step;
}

namespace
{
// The last boundary at or before an offset that is not before the list (0 or more, a number).
[[nodiscard]] ListBoundary LastBoundaryAtOrBefore(const ListExtents& list, double offset) noexcept
{
    const double total = list.Total();
    if (offset >= total)
        return ListBoundary{list.Count(), total};
    const uint64_t index = list.ItemAt(offset).index; // item 0's top 0 is at or before the offset, so an item passes
    return ListBoundary{index, list.TopOf(index)};
}
} // namespace

ListBoundary SnapListOffset(const ListExtents& list, double offset, ListSnap rule) noexcept
{
    if (list.Count() == 0u)
        return {};
    if (std::isnan(offset) || offset <= 0.0)
        return LastBoundaryAtOrBefore(list, 0.0);
    const ListBoundary before = LastBoundaryAtOrBefore(list, offset);
    if (before.top == offset || before.index >= list.Count())
        return before;
    // The next top lies past the offset (before.index is the last item whose top does not); the items that share it are
    // zero-extent ones, so the boundary there is the last index at or before that top.
    const ListBoundary after = LastBoundaryAtOrBefore(list, list.TopOf(before.index + 1u));
    switch (rule)
    {
        case ListSnap::AtOrBefore: return before;
        case ListSnap::AtOrAfter: return after;
        case ListSnap::Nearest:
        default: return (offset - before.top) < (after.top - offset) ? before : after;
    }
}

double ListAlignedScrollableExtent(const ListExtents& list, double viewportExtent) noexcept
{
    const double raw = ListScrollableExtent(list, viewportExtent);
    if (! (raw > 0.0))
        return 0.0;
    const ListBoundary before = LastBoundaryAtOrBefore(list, raw);
    if (before.top == raw || before.index + 1u >= list.Count())
        return raw;
    return list.TopOf(before.index + 1u);
}

double ListRestingOffset(const ListExtents& list, double offset, double viewportExtent) noexcept
{
    const double raw     = ListScrollableExtent(list, viewportExtent);
    const double aligned = ListAlignedScrollableExtent(list, viewportExtent);
    const double clamped = ClampListOffset(offset, aligned);
    if (clamped <= 0.0)
        return 0.0;
    if (clamped >= aligned || clamped >= raw)
        return aligned;
    return ClampListOffset(SnapListOffset(list, clamped, ListSnap::AtOrBefore).top, aligned);
}

ListAnchor CaptureListAnchor(const ListExtents& list, double offset) noexcept
{
    const ListExtents::Hit hit = list.ItemAt(offset);
    return ListAnchor{hit.index, hit.offsetInItem};
}

double ListOffsetForAnchor(const ListExtents& list, const ListAnchor& anchor) noexcept
{
    if (list.Count() == 0u)
        return 0.0;
    return list.TopOf((std::min)(anchor.index, list.Count() - 1u)) + anchor.offsetInItem;
}

uint64_t MoveListIndexThroughInsert(uint64_t index, uint64_t at, uint64_t count) noexcept
{
    return index >= at ? index + count : index;
}

MovedListIndex MoveListIndexThroughRemove(uint64_t index, uint64_t at, uint64_t count) noexcept
{
    if (index < at)
        return MovedListIndex{index, false};
    if (index - at >= count)
        return MovedListIndex{index - count, false};
    return MovedListIndex{at, true};
}

ListAnchor MoveListAnchorThroughInsert(const ListAnchor& anchor, uint64_t at, uint64_t count) noexcept
{
    return ListAnchor{MoveListIndexThroughInsert(anchor.index, at, count), anchor.offsetInItem};
}

ListAnchor MoveListAnchorThroughRemove(const ListAnchor& anchor, uint64_t at, uint64_t count) noexcept
{
    return ListAnchor{MoveListIndexThroughRemove(anchor.index, at, count).index, anchor.offsetInItem};
}

// The menu popup (W10.1 slice B2).
double ListOffsetToRevealWithMargins(
    const ListExtents& list, uint64_t index, double offset, double viewportExtent, double marginBefore, double marginAfter) noexcept
{
    const double itemTop    = list.TopOf(index);
    const double itemBottom = itemTop + list.ExtentOf(index);
    const double top        = marginBefore > 0.0 ? itemTop - marginBefore : itemTop;
    const double bottom     = marginAfter > 0.0 ? itemBottom + marginAfter : itemBottom;
    if (bottom - top > viewportExtent)
        return ListOffsetToReveal(list, index, offset, viewportExtent);
    if (top < offset)
        return top;
    if (bottom > offset + viewportExtent)
        return bottom - viewportExtent;
    return offset;
}
} // namespace DxUi::Detail
