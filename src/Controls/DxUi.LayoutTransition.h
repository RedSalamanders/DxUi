#pragma once
// Layout transitions (performance and motion plan W5.5; Specs/UI/UI_ControlsAndLayout.md, "Layout transitions"). Library-
// internal: nothing here is public API. One before/after recorder that every adopter of a layout glide shares: the items it
// shows move from where they were drawn to where the new layout puts them on spring.spatial, items that appear fade and scale
// in, items that leave are reported as ghosts that fade out. No layout runs during the glide: an adopter lays out once, at
// the change, and paints each frame from its final layout and the recorder's offsets.
//
// Two forms, which one recorder holds together:
// - Items: the adopter records {stable id, layout rectangle} for the items it shows before the change (RecordBefore) and after
//   it (RecordAfter), then commits. One translation motion pair per moved item (not per group of items that moved alike: a
//   panel's children rarely share one delta, and a second change mid-glide must continue each item from its own place and
//   velocity). A panel's children are this form.
// - Bands: an adopter whose items after an index all moved by one known amount (the Tree: every row below a toggled row)
//   says so as one rule instead of one entry per row (ChangeBands). A band offsets every item from its `from` index on along
//   the adopter's main axis; the items [from, key) are the band's revealed range (inserted items that slide out from under
//   the item before `from`), and a band whose kind is Ghost has a picture of the removed items drawn above `key`. Items that
//   were outside the viewport before and enter it during the glide glide with their band, since the rule covers every index.
//
// Rules every caller relies on:
// - Memory: the item buffers are proportional to the items the adopter records (the items it shows), never to its model; they
//   are reused, so a second change of the same size allocates nothing. Bands are a fixed array of kMaxBands inline.
// - Cost: RecordBefore is O(log m) in the moving items m; CommitChange is O(n log n) in the recorded items; ItemVisual is
//   O(log m); ChangeBands, SampleBands and BandOffsetAt are O(kMaxBands). Nothing samples a settle solve per frame (one solve
//   per started motion, at the change), and no call after CommitChange or ChangeBands allocates.
// - Retarget: a change mid-glide starts every motion from the item's current visual place and velocity: the place does not
//   jump and the velocity is continuous (a spring is continued, never restarted from rest). Two bands merge only when they
//   offset the same shown items: an earlier band whose key, moved through the change, is the change's key and whose `from`,
//   moved through it, is at or past the change's index (a removal: is that index; an insertion: the items between are the
//   inserted ones, never drawn). The merged band starts at the change's index and its motion is their sum (the sum of two
//   springs of one token is that spring from the summed state). Any other earlier band stays a band of its own, so after every
//   change each item is drawn at the place, with the velocity and the fades it had just before it.
// - Reduced motion: under MotionMode::Remove every change lands at once and nothing asks for a frame. Under MotionMode::Reduce
//   what moves in space lands and the fade of an item that appears plays: every item is at its layout from the change on (no
//   translation, no band), an item that appears fades in at its place with its scale at 1, and frames are asked until the last
//   of these fades lands. An item that leaves is gone at once and keeps no ghost: the items that take its place are there
//   already, over the picture an adopter draws of it, so its fade would show under them or not at all. A stagger is a delay,
//   not a movement: it holds a fade back, and an item whose move landed keeps its step in the order. When the theme turns to
//   Reduce, the next Advance lands the translations, the bands, the ghosts and the scale; a change of items (CommitChange)
//   lands the translations, the ghosts and the scale and leaves the bands, and ChangeBands lands the bands alone. The fades in
//   flight go on from their opacity. The samples do not know the theme: an adopter that paints between the turn and that call
//   draws no movement itself (the panels do). A turn away from Reduce starts nothing, and a fade begun at the item's size ends
//   at it: while one is in flight, an item's or a ghost's, an item that appears or leaves under full motion keeps its size too,
//   so a chain of changes each made during such a fade grows and shrinks nothing until one comes after the last of them.
// - Time is the host's animation clock in microseconds; every call is made on the owning thread.
#include "Support/Motion.h"

#include <DxUi/FrameRuntime.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace DxUi::Detail
{
// The progress the layout glide seam freezes the recorder's samples at; below 0, none (always, without DXUI_ENABLE_DIAGNOSTICS).
[[nodiscard]] float LayoutGlideFrozenProgress() noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Test seam (no public API; W5.5's gallery tile of a panel mid-glide): while a progress in [0, 1] is set on this thread, the
// panels' layout glides animate whatever the theme's reduced motion says, every motion this recorder samples reads
// start + progress * (target - start) (as the motion probe's frozen progress does: a moved child half way at 0.5, a removed
// child's picture at half its opacity), and a panel's glide neither advances, lands nor asks for frames. nullopt restores.
void SetLayoutGlideFrozenForTest(std::optional<float> progress) noexcept;
#endif

struct LayoutRect
{
    float left   = 0.0f;
    float top    = 0.0f;
    float right  = 0.0f;
    float bottom = 0.0f;
};

// Where an item is drawn now, relative to its layout rectangle: a translation, an opacity and a scale about its center, and
// the translation's velocity (DIPs per second).
struct LayoutItemVisual
{
    float dx        = 0.0f;
    float dy        = 0.0f;
    float opacity   = 1.0f;
    float scale     = 1.0f;
    float velocityX = 0.0f;
    float velocityY = 0.0f;
};

struct LayoutTransitionOptions
{
    // The delay between consecutive animated items in the after order (an item that is already moving is never delayed: its
    // velocity carries on). 0: no stagger. The design-system stagger is GetMotionSpec(token).staggerUs.
    uint32_t staggerUs = 0u;
    // The scale an appearing item grows from, and a ghost shrinks to.
    float appearScaleFrom = 0.92f;
};

// An item that left at the last change: its visual rectangle then (the adopter's coordinates) and its fade toward 0.
struct LayoutGhost
{
    uint64_t id = 0u;
    LayoutRect rect{};
    MotionValue fade{1.0f, MotionToken::CurveFade};
};

enum class LayoutBandKind : uint8_t
{
    Plain,  // moved items only
    Reveal, // the items [from, key) were inserted: they slide out from under item from - 1 and fade in
    Ghost,  // items were removed before `key`: the adopter draws their picture above `key`, fading out
};

// One band's state at an instant: every item at index >= from is offset by `offset` along the main axis.
struct LayoutBandSample
{
    uint64_t from  = 0u;
    uint64_t key   = 0u;
    float offset   = 0.0f;
    float velocity = 0.0f;
    float extent   = 0.0f; // the main-axis extent of the inserted or removed items
    // Round 5 (fourth review, finding 3): the offset the band started from. The offset goes from it to 0, so an adopter that
    // draws no overshoot draws every band on the side of its start: min(offset, 0) when start < 0, else max(offset, 0). A
    // band's kind does not give that side: a reveal merged with a collapse still below its place starts above 0.
    float start = 0.0f;
    // Reveal: how far the revealed items are shown (their opacity): 1 + offset / extent for a band that starts above its
    // place (start < 0); one that starts below it (start > 0: a reveal that reverses a collapse of more items) goes from the
    // fade of the picture it replaces to 1 as its offset goes to 0. Ghost: the picture's opacity, 1 when the band starts (the
    // picture holds the removed items as they were drawn, fades included) and 0 at rest: its offset over its start offset.
    float fraction      = 1.0f;
    LayoutBandKind kind = LayoutBandKind::Plain;
};

// A structural change of an adopter's indexed items: `inserted` items at `at`, or `removed` items [at, at + removed), whose
// main-axis extent is `extent`. The items after the change moved by +extent (inserted) or -extent (removed). A change of no
// items is a shift: every item moved by -extent (signed; an adopter's scroll that the change moved, as a clamp does). A
// shift is the recorder's one shift band (from item 0, merged with an earlier shift, Plain) and keeps the Ghost band's
// picture. `shift` is the shift the same change made (round 4: one call, so making room for one band never lands the other).
struct LayoutBandChange
{
    uint64_t at       = 0u;
    uint64_t inserted = 0u;
    uint64_t removed  = 0u;
    float extent      = 0.0f;
    bool ghost        = false; // a removal whose items the adopter will draw from a picture
    float shift       = 0.0f;  // with an insertion or removal: the signed shift the same change made (0: none)
    // The remaining offset below which the band lands, in the adopter's units: an adopter that draws the offset on whole
    // device pixels passes half a device pixel, so no frame is asked once the offset can no longer show. 0: the token's
    // settle epsilon.
    float settleDistance = 0.0f;
};

class LayoutTransitionRecorder final
{
public:
    // At most four bands of items and the one shift band (round 4: a change's shift never takes an item band's place).
    static constexpr size_t kMaxItemBands = 4u;
    static constexpr size_t kMaxBands     = kMaxItemBands + 1u;

    LayoutTransitionRecorder() noexcept                                  = default;
    LayoutTransitionRecorder(const LayoutTransitionRecorder&)            = delete;
    LayoutTransitionRecorder& operator=(const LayoutTransitionRecorder&) = delete;

    // ---- Items -----------------------------------------------------------------------------------------------------------
    // Starts a change at nowUs: the before and after buffers are emptied (their storage stays).
    void BeginChange(uint64_t nowUs) noexcept;
    // An item the adopter shows now, at `layout` (its layout rectangle before the change): the recorder adds the offset it
    // has at the change's instant, so the item continues from where it is drawn, with its velocity.
    void RecordBefore(uint64_t id, const LayoutRect& layout) noexcept;
    // An item the adopter shows after the change, at its new layout rectangle, in the adopter's order (the stagger order).
    void RecordAfter(uint64_t id, const LayoutRect& layout) noexcept;
    // Starts the motions: a moved item glides from its before place to its layout, an item only after appears, an item only
    // before becomes a ghost. Under reduced motion: "Reduced motion" above.
    void CommitChange(const MotionPolicy& policy, const LayoutTransitionOptions& options = {}) noexcept;
    // Where item `id` is drawn at nowUs relative to its layout rectangle; at rest for an item that does not move.
    [[nodiscard]] LayoutItemVisual ItemVisual(uint64_t id, uint64_t nowUs) const noexcept;
    [[nodiscard]] std::span<const LayoutGhost> Ghosts() const noexcept
    {
        return _ghosts;
    }
    // A ghost at nowUs: its opacity and scale (its translation is 0: its rectangle is where it was drawn).
    [[nodiscard]] LayoutItemVisual GhostVisual(const LayoutGhost& ghost, uint64_t nowUs) const noexcept;
    [[nodiscard]] size_t MovingItemCount() const noexcept
    {
        return _moving.size();
    }

    // ---- Bands -----------------------------------------------------------------------------------------------------------
    // A structural change: existing bands' indices move through it, any Ghost band loses its picture (one picture at a time:
    // the newest), and a band from the change on starts at the items' visual offset, merged with a band of the same items (see
    // "Retarget" above: the same key, and a `from` at or past the change); its
    // shift (or a change of no items) merges into the shift band. A fifth band of items lands the earlier band nearest its
    // rest first, never one the change makes. Under reduced motion every band lands. Returns whether a band moves after it.
    bool ChangeBands(const LayoutBandChange& change, uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // The bands at nowUs, ordered by `from`; returns how many.
    size_t SampleBands(uint64_t nowUs, std::span<LayoutBandSample, kMaxBands> out) const noexcept;
    // The main-axis offset of the item at `index` at nowUs: the sum of the offsets of the bands from at or before it.
    [[nodiscard]] float BandOffsetAt(uint64_t index, uint64_t nowUs) const noexcept;
    [[nodiscard]] size_t BandCount() const noexcept
    {
        return _bandCount;
    }
    // Whether a Ghost band (one whose picture the adopter draws) remains.
    [[nodiscard]] bool HasGhostBand() const noexcept;

    // ---- Shared ----------------------------------------------------------------------------------------------------------
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _moving.empty() && _ghosts.empty() && _bandCount == 0u;
    }
    // The instant the last motion lands; 0 at rest.
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return IsAtRest() ? 0u : _settleUs;
    }
    // The next frame while anything moves; nothing at rest.
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept;
    // Lands everything once nowUs reaches the settle instant (at once, what the reduced-motion form lands); returns whether
    // anything still moves or fades.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // At rest at once; the buffers keep their storage.
    void Land() noexcept;
    // Frees the buffers' storage too (the adopter leaves its host or is destroyed).
    void Release() noexcept;
    // Bytes held on the heap: the capacity of the item buffers.
    [[nodiscard]] size_t HeapBytes() const noexcept;

private:
    struct Before
    {
        uint64_t id = 0u;
        LayoutRect visual{};
        float velocityX = 0.0f;
        float velocityY = 0.0f;
        MotionValue appear{1.0f, MotionToken::CurveFade};
        bool matched = false;
    };
    struct After
    {
        uint64_t id = 0u;
        LayoutRect layout{};
    };
    struct Moving
    {
        uint64_t id = 0u;
        MotionValue x{0.0f, MotionToken::SpringSpatial};
        MotionValue y{0.0f, MotionToken::SpringSpatial};
        MotionValue appear{1.0f, MotionToken::CurveFade};
    };
    struct Band
    {
        uint64_t from       = 0u;
        uint64_t key        = 0u;
        float extent        = 0.0f;
        LayoutBandKind kind = LayoutBandKind::Plain;
        MotionValue offset{0.0f, MotionToken::SpringSpatial};
        uint64_t settleUs   = 0u;    // solved once, when the band starts
        float startValue    = 0.0f;  // the offset it started from (a Ghost band's fade is relative to it)
        float startFraction = 0.0f;  // round 5: a Reveal band started below its place (startValue > 0): its fade then
        bool shift          = false; // the shift band: from item 0, holds no items, indices never move it
    };

    [[nodiscard]] const Moving* FindMoving(uint64_t id) const noexcept;
    [[nodiscard]] const LayoutGhost* FindGhost(uint64_t id) const noexcept;
    void NoteSettle(const MotionValue& motion) noexcept;
    // Every translation, band, ghost and scale lands; the fades of the items that appear stay in flight.
    void LandMovements() noexcept;
    void RemoveBand(size_t index) noexcept;
    // M3: lands every band that has reached its rest at nowUs (its offset crossed 0 from where it started, or it settled):
    // an adopter that draws no overshoot shows it at rest, so a later change neither sums nor shows that overshoot. With
    // `whileOthersMove` (Advance) only when another band still moves: a band alone keeps its spring to its settle instant.
    void LandArrivedBands(uint64_t nowUs, bool whileOthersMove) noexcept;
    void NoteBandSettle() noexcept;

    std::vector<Before> _before;
    std::vector<After> _after;
    std::vector<Moving> _moving;      // sorted by id
    std::vector<Moving> _nextMoving;  // CommitChange builds here, then swaps
    std::vector<LayoutGhost> _ghosts; // sorted by id
    std::vector<LayoutGhost> _nextGhosts;
    std::array<Band, kMaxBands> _bands{};
    size_t _bandCount      = 0u;
    uint64_t _changeUs     = 0u;
    uint64_t _itemSettleUs = 0u;
    uint64_t _bandSettleUs = 0u;
    uint64_t _settleUs     = 0u;    // the later of the two
    float _appearScaleFrom = 0.92f; // 1 while the fades in flight, ghosts included, began or went on where sizes land
};
} // namespace DxUi::Detail

namespace DxUi
{
class Tree;
// The Tree's glide as its Paint draws it at one instant (DIPs, the Tree's paint coordinates). Rows from band b's first row up
// to the next band's are segment b + 1 (segment 0: the rows above every band) and move by offsetDip of their segment: the sum
// of the offsets of the bands before them, rounded to whole device pixels. A collapse's picture is drawn at ghostDest,
// shown between the bottom of the row above it (ghostClipTop) and the top of the rows below it (ghostRowsBelowTop).
struct TreeGlideGeometry
{
    std::array<Detail::LayoutBandSample, Detail::LayoutTransitionRecorder::kMaxBands> bands{};
    size_t bandCount = 0u;
    std::array<float, Detail::LayoutTransitionRecorder::kMaxBands + 1u> offsetDip{};
    // M2: per segment from 1, the largest clip top of the bands before it (each band's: the bottom of the row above its first
    // row, as drawn), so a band that starts inside another's revealed range keeps that band's clip. Segment 0 has none (0).
    std::array<float, Detail::LayoutTransitionRecorder::kMaxBands + 1u> clipTopDip{};
    size_t ghostSegment = 0u; // the segment the picture moves with; 0: no picture is drawn
    Detail::LayoutRect ghostDest{};
    float ghostClipTop      = 0.0f;
    float ghostRowsBelowTop = 0.0f;
};

// M2: the opacity Paint gives row `index` of `segment`: the product of the fractions of the Reveal bands [firstBand, segment)
// whose revealed range [from, key) holds it (every band that encloses it, its own segment's included).
[[nodiscard]] inline float TreeRowOpacity(const TreeGlideGeometry& geometry, size_t segment, uint64_t index, size_t firstBand = 0u) noexcept
{
    float opacity = 1.0f;
    for (size_t band = firstBand; band < segment && band < geometry.bandCount; ++band)
        if (geometry.bands[band].kind == Detail::LayoutBandKind::Reveal && index < geometry.bands[band].key)
            opacity *= geometry.bands[band].fraction;
    return opacity;
}

// Round 5 (fourth review, finding 1): the opacity Paint gives a collapse's picture (the Ghost band `ghostBand`) besides its own
// fade: the product of the fractions of the Reveal bands before it whose revealed range held the removed rows. The picture
// holds only the fades of the bands inside the run (MakeCollapseGhost); an enclosing band whose range ended with the run is no
// longer merged into the collapse's, and the removal moved its key to the picture's index: its range is [from, key], key in.
[[nodiscard]] inline float TreePictureOpacity(const TreeGlideGeometry& geometry, size_t ghostBand) noexcept
{
    float opacity = 1.0f;
    for (size_t band = 0u; band < ghostBand && band < geometry.bandCount; ++band)
        if (geometry.bands[band].kind == Detail::LayoutBandKind::Reveal && geometry.bands[ghostBand].from <= geometry.bands[band].key)
            opacity *= geometry.bands[band].fraction;
    return opacity;
}

// The Tree's glide as tests and statistics read it (src/Controls/DxUi.Tree.cpp).
struct TreeTransitionAccess final
{
    // What Paint draws at nowUs; empty at rest or without a host.
    [[nodiscard]] static TreeGlideGeometry Geometry(const Tree& tree, uint64_t nowUs) noexcept;
    // The bytes the glide holds: its block (recorder and bands inline) and the recorder's item buffers; 0 at rest. Not the ghost.
    [[nodiscard]] static size_t HeldBytes(const Tree& tree) noexcept;
    // The pixel bytes of the collapse's ghost; 0 without one.
    [[nodiscard]] static uint64_t GhostBytes(const Tree& tree) noexcept;
    // Row `index`'s offset and velocity along the vertical axis at nowUs (DIPs, DIPs per second); 0 at rest.
    [[nodiscard]] static Detail::MotionSample RowMotion(const Tree& tree, uint64_t index, uint64_t nowUs) noexcept;
    [[nodiscard]] static size_t BandCount(const Tree& tree) noexcept;
    // The rows' glide after a reorder drop (Tree::ReorderGlide): whether rows glide now, how many (at most the record's 128),
    // whether a drop waits for its data change, the bytes the glide holds on the heap (0 without its block), and where the row of
    // item `itemId` is drawn relative to its place at rest at the host's clock (DIPs, whole device pixels; 0 for a row that does
    // not glide).
    [[nodiscard]] static bool IsReorderGliding(const Tree& tree) noexcept;
    [[nodiscard]] static size_t ReorderMovingRows(const Tree& tree) noexcept;
    [[nodiscard]] static bool IsReorderDropMarked(const Tree& tree) noexcept;
    [[nodiscard]] static size_t ReorderHeldBytes(const Tree& tree) noexcept;
    [[nodiscard]] static float ReorderRowOffset(const Tree& tree, uint64_t itemId) noexcept;
};

class Grid;
class ControlHost;
// The Grid's rows' glide (W5.5, Grid::SetLayoutTransitionEnabled) as tests and statistics read it (src/Controls/DxUi.Grid.cpp).
struct GridRowGlideAccess final
{
    // Whether rows glide now.
    [[nodiscard]] static bool IsGliding(const Grid& grid) noexcept;
    // How many rows glide (at most the record's 128).
    [[nodiscard]] static size_t MovingRows(const Grid& grid) noexcept;
    // Where the row of stable id `rowId` is drawn relative to its place at rest at the host's clock (DIPs, whole device pixels):
    // 0 for a row that does not glide.
    [[nodiscard]] static float RowOffset(const Grid& grid, const ControlHost& host, uint64_t rowId) noexcept;
    // The bytes the glide holds on the heap: its block (0 without one).
    [[nodiscard]] static size_t HeldBytes(const Grid& grid) noexcept;
    // How many rows the last whole paint recorded (0 when the record is not valid: none, too many rows, forgotten).
    [[nodiscard]] static size_t RecordedRows(const Grid& grid) noexcept;
};
} // namespace DxUi
