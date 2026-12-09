#pragma once
// The list extents (performance and motion plan W10.1; Specs/UI/UI_ControlsAndLayout.md, "Tree refresh and input routing",
// for the Tree's scroll anchoring; Specs/Core/Core_PerformanceAndResources.md for its counter). Private: nothing here is public
// API. A ListExtents is the vertical extents of a list of N items along one axis: one default extent and sparse exceptions (an
// item with its own extent: a group header, a separator, a tall row). It knows no Direct2D, window or model. The Tree builds
// one on the stack for each call (uniform rows, no state); the menu popup, the ComboBox popup and the Grid move onto it in
// later slices of W10.1.
//
// Rules every caller relies on:
// - Units: offsets and extents are double, counts and indices 64-bit. An extent (default or exception) that is negative or
//   not finite is stored as 0. Counts are limited to kListExtentsMaxCount (2^53), so every index converts to double exactly.
// - Memory: proportional to the number of exceptions, never to N. A list with no exception allocates nothing.
// - Cost: every query is O(log E) in the number of exceptions E and independent of N. SetExtent, ClearExtent, Insert, Remove
//   and SetCount are O(E); SetDefaultExtent is O(1); FromExtents is O(n) in the length of the sequence it is given.
// - Exactness: with no exception TopOf(i) is exactly double(i) * defaultExtent (one multiplication, no accumulation). With
//   exceptions it is double(i - k) * defaultExtent + (the sum of the k exceptions before i). TopOf is defined beyond the count
//   too: the list continues there with default items (an animation's before-positions use it).
// - Item at an offset: the largest index i < N with TopOf(i) <= offset, so ItemAt(TopOf(i)) is i and the offset just before
//   TopOf(i + 1) answers i for every item with a positive extent: paint and hit test never disagree at a boundary. An offset
//   before the list (or not a number) answers the first item, one at or past the end the last.
// - Zero extent: an item of extent 0 shares its top with the next item and is never the item at an offset, except as the last
//   item for an offset at or past the end. A range never starts at one; one between two items of the range is part of it.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace DxUi::Detail
{
inline constexpr uint64_t kListExtentsMaxCount = uint64_t{1} << 53u;

class ListExtents final
{
public:
    struct Hit
    {
        uint64_t index      = 0u;
        double offsetInItem = 0.0; // offset - TopOf(index); negative before the list, beyond the extent past its end
    };

    // The items [first, end) that intersect a span, and the top of the first.
    struct Range
    {
        uint64_t first  = 0u;
        uint64_t end    = 0u;
        double firstTop = 0.0;
    };

    ListExtents() noexcept = default;
    ListExtents(uint64_t count, double defaultExtent) noexcept;
    ListExtents(const ListExtents& other);
    ListExtents& operator=(const ListExtents& other);
    ListExtents(ListExtents&& other) noexcept;
    ListExtents& operator=(ListExtents&& other) noexcept;
    ~ListExtents() = default;

    // A list whose item i has extents[i]; an extent equal to defaultExtent is no exception. O(n), memory O(exceptions).
    [[nodiscard]] static ListExtents FromExtents(std::span<const double> extents, double defaultExtent);

    // Mutations. SetCount drops the exceptions at or past the new count. SetExtent to the default extent clears the exception;
    // an index at or past the count is ignored. Insert adds `count` default items before `index` (clamped to the count), and
    // the exceptions from it on move after them; Remove takes away the items [index, index + count) clipped to the list.
    void SetCount(uint64_t count) noexcept;
    void SetDefaultExtent(double extent) noexcept;
    void SetExtent(uint64_t index, double extent);
    void ClearExtent(uint64_t index) noexcept;
    void Insert(uint64_t index, uint64_t count) noexcept;
    void Remove(uint64_t index, uint64_t count) noexcept;

    [[nodiscard]] uint64_t Count() const noexcept
    {
        return _count;
    }
    [[nodiscard]] double DefaultExtent() const noexcept
    {
        return _defaultExtent;
    }
    [[nodiscard]] size_t ExceptionCount() const noexcept
    {
        return _size;
    }
    // Bytes the list holds on the heap (its exceptions); 0 for a list that never had one. The storage is a plain array, not a
    // std::vector, so not even a debug iterator proxy is allocated for a uniform list.
    [[nodiscard]] size_t HeapBytes() const noexcept
    {
        return _capacity * sizeof(Exception);
    }

    [[nodiscard]] double TopOf(uint64_t index) const noexcept;
    [[nodiscard]] double ExtentOf(uint64_t index) const noexcept; // 0 at or past the count
    [[nodiscard]] double Total() const noexcept
    {
        return TopWith(_count, _size); // TopOf(Count()) without the search: every exception lies before the count
    }
    [[nodiscard]] Hit ItemAt(double offset) const noexcept; // {0, 0} for an empty list

    // The items that intersect [viewportTop - overscanBefore, viewportTop + viewportExtent + overscanAfter). An empty span
    // or one wholly past the end gives an empty range (first == end) whose firstTop is TopOf(first).
    [[nodiscard]] Range ItemsIn(double viewportTop, double viewportExtent, double overscanBefore = 0.0, double overscanAfter = 0.0) const noexcept;

private:
    struct Exception
    {
        uint64_t index = 0u;
        double extent  = 0.0;
        double before  = 0.0; // the sum of the extents of the exceptions before this one
    };

    [[nodiscard]] size_t ExceptionsBefore(uint64_t index) const noexcept;
    [[nodiscard]] double TopWith(uint64_t index, size_t exceptionsBefore) const noexcept;
    [[nodiscard]] uint64_t LastAtOrBefore(double offset, bool strict, double* top) const noexcept;
    void RecomputeFrom(size_t position) noexcept;
    void EraseRange(size_t first, size_t last) noexcept;
    void InsertAt(size_t position, const Exception& exception);

    uint64_t _count       = 0u;
    double _defaultExtent = 0.0;
    std::unique_ptr<Exception[]> _exceptions;
    size_t _size     = 0u;
    size_t _capacity = 0u;
};

// The largest offset of a viewport of `viewportExtent` over the list with a padding that scrolls with the items before the
// first and after the last (the popups' 4 DIP; the Tree's inset is outside its viewport, so it passes 0): never negative.
[[nodiscard]] double ListScrollableExtent(const ListExtents& list, double viewportExtent, double paddingBefore = 0.0, double paddingAfter = 0.0) noexcept;
// An offset clamped to [0, scrollableExtent]; 0 when nothing scrolls or the offset is not a number.
[[nodiscard]] double ClampListOffset(double offset, double scrollableExtent) noexcept;
// The offset that brings item `index` fully into a viewport at `offset` with the smallest movement; an item taller than the
// viewport has its top aligned. The caller clamps the result.
[[nodiscard]] double ListOffsetToReveal(const ListExtents& list, uint64_t index, double offset, double viewportExtent) noexcept;
// The item one page from `index`, forward or back, clamped to the list: at least one item away while there is one. With no
// exception it is exactly index +- max(1, floor(viewportExtent / defaultExtent)); otherwise the farthest item whose top is
// within one viewport of the top of `index`.
[[nodiscard]] uint64_t ListPageTarget(const ListExtents& list, uint64_t index, double viewportExtent, bool forward) noexcept;

// Item boundaries: the tops TopOf(j) for j in [0, Count()], the last one being the end, Total(). A position kept as a whole item
// (the ComboBox popup's scroll index) or a resting offset snapped to an item (the Grid) is one of them. Each boundary names the
// last index that has that top: a zero-extent item shares its top with the next one, so the boundary names the item that shows
// there, and the end of a list whose last items have extent 0 is Count(). Every function here is O(log E) and allocates nothing.
enum class ListSnap : uint8_t
{
    AtOrBefore, // the last boundary at or before the offset
    Nearest,    // the nearer of the two around the offset; a tie goes to the later one, as std::lround rounds an index
    AtOrAfter,  // the first boundary at or after the offset
};
struct ListBoundary
{
    uint64_t index = 0u;  // in [0, Count()]
    double top     = 0.0; // TopOf(index), bit for bit
};
// An offset snapped to a boundary by the rule. An offset on a boundary stays; one before the list (0 or less, or not a number)
// snaps to the first boundary, one at or past the end to the end, under every rule. An empty list answers {0, 0}.
[[nodiscard]] ListBoundary SnapListOffset(const ListExtents& list, double offset, ListSnap rule) noexcept;
// The scrollable extent (ListScrollableExtent with no padding) moved forward to the next item top, so that a viewport at the
// largest offset starts at the top of an item and shows whole items from there (the space past the last item stays empty).
// The end is no item top: when the raw extent lies inside the last item (a viewport shorter than it) it stays as it is. 0 when
// nothing scrolls. (The Grid's AlignVerticalScrollExtentToVisibleItemBoundary.)
[[nodiscard]] double ListAlignedScrollableExtent(const ListExtents& list, double viewportExtent) noexcept;
// A resting offset: clamped to the aligned extent, an offset at or past the raw scrollable extent rests at the aligned extent,
// any other snaps to the boundary at or before it. (The Grid's NormalizeVerticalScrollOffset.)
[[nodiscard]] double ListRestingOffset(const ListExtents& list, double offset, double viewportExtent) noexcept;

// Scroll anchoring: the first item that intersects a viewport at an offset, and the offset inside it.
struct ListAnchor
{
    uint64_t index      = 0u;
    double offsetInItem = 0.0;
};
[[nodiscard]] ListAnchor CaptureListAnchor(const ListExtents& list, double offset) noexcept;
// After items were inserted, removed or resized (and the anchor's index moved through them), the offset that puts the anchor
// item at the same place. The caller clamps the result.
[[nodiscard]] double ListOffsetForAnchor(const ListExtents& list, const ListAnchor& anchor) noexcept;
// An index moved through an insertion of `count` items before `at`.
[[nodiscard]] uint64_t MoveListIndexThroughInsert(uint64_t index, uint64_t at, uint64_t count) noexcept;
// An index moved through the removal of [at, at + count). A removed index becomes the next surviving item (at), and
// `removed` says so; past the new end the caller takes the last item.
struct MovedListIndex
{
    uint64_t index = 0u;
    bool removed   = false;
};
[[nodiscard]] MovedListIndex MoveListIndexThroughRemove(uint64_t index, uint64_t at, uint64_t count) noexcept;
// The anchor moved through an insertion or a removal; a removed anchor item hands its place to the next surviving item with
// the same offset inside it.
[[nodiscard]] ListAnchor MoveListAnchorThroughInsert(const ListAnchor& anchor, uint64_t at, uint64_t count) noexcept;
[[nodiscard]] ListAnchor MoveListAnchorThroughRemove(const ListAnchor& anchor, uint64_t at, uint64_t count) noexcept;

// The menu popup (W10.1 slice B2). ListOffsetToReveal for item `index` with `marginBefore` above it and `marginAfter` below it
// brought into view with it (the menu's padding, and the rows before its first or after its last navigable row) when the item
// and its margins fit in the viewport; otherwise the item alone, as ListOffsetToReveal reveals it. A margin that is not above 0
// counts as 0. The caller clamps the result.
[[nodiscard]] double ListOffsetToRevealWithMargins(
    const ListExtents& list, uint64_t index, double offset, double viewportExtent, double marginBefore, double marginAfter) noexcept;
} // namespace DxUi::Detail
