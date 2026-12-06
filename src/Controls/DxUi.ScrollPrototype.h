#pragma once
// Plan item W0.10 prototype (never merged; see src/Support/ScrollPrototype.Tests.Hooks.h). Library-internal: what a Grid's
// vertical scroll told its host since the host's last frame, kept beside the host in a small per-thread table so that no public
// type changes. Every entry point returns at once while the switch is Off.
#include "Support/ScrollPrototype.Tests.Hooks.h"
#include <DxUi/DxUi.h>

#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027 28182)
#include <wil/com.h>
#pragma warning(pop)

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <optional>

namespace DxUi
{
class ControlHost;
class Control;
} // namespace DxUi

namespace DxUi::Detail::ScrollPrototype
{
inline std::atomic<ScrollPrototypeForTest> g_mode{ScrollPrototypeForTest::Off};
inline thread_local ScrollPrototypeStatisticsForTest t_statistics{};

[[nodiscard]] inline ScrollPrototypeForTest Mode() noexcept
{
    return g_mode.load(std::memory_order_relaxed);
}

// The Layer variant's retained surface on a window host.
struct Layer
{
    wil::com_ptr_nothrow<IDCompositionVisual2> parent; // the host's swap-chain visual the layer was added to
    wil::com_ptr_nothrow<IDCompositionVisual2> visual;
    wil::com_ptr_nothrow<IDCompositionVirtualSurface> surface;
    RECT bodyPx{};                         // the clip (window pixels) the layer was built for
    int64_t originScrollPx = 0;            // the scroller's offset when the layer was built: content row 0 of the body is surface row kOrigin
    int64_t drawnTop = 0, drawnBottom = 0; // surface rows drawn since the build, after the latest trim
    bool valid = false;
};
// The virtual surface is 2^14 rows tall; the layer starts in its middle and is rebuilt (the whole body drawn again, at the middle)
// when the scroll nears either end: about every 100 frames of FX9's step. Not taller: the compositor samples the surface in single
// precision through normalized coordinates, so the rows of a tall surface are blended with their neighbours. At 2^24 rows every
// other frame was shifted by half a pixel; at 2^20 text edges were off by 2 to 5 levels (both seen on WARP by the pixel check).
inline constexpr LONG kLayerSurfaceHeight = 1 << 14;
inline constexpr LONG kLayerOrigin        = 1 << 13;

struct HostState
{
    const ControlHost* host = nullptr;
    // Since the host's last frame: every invalidation, and those the scroll notes below account for.
    uint64_t invalidations       = 0u;
    uint64_t scrollInvalidations = 0u;
    const Control* scroller      = nullptr;
    bool mixedScrollers          = false;
    D2D1_RECT_F bodyDip{};
    D2D1_RECT_F barDip{};
    float deltaDip  = 0.0f; // > 0: the content moved up (scrolled toward the end)
    float scrollDip = 0.0f; // the scroller's offset after the latest note
    // Rows of the scroller whose look changed without moving (a hover that moved to another row as the content slid under a
    // still pointer): repainted where they are after the scroll.
    uint64_t rowInvalidations = 0u;
    std::array<size_t, 4> rows{};
    uint8_t rowCount         = 0u;
    bool rowsOverflow        = false;
    const Control* rowsOwner = nullptr;
    // Layer (window host) and Band (embedded host) resources.
    Layer layer;
    wil::com_ptr_nothrow<ID3D11Texture2D> scratch;
    UINT scratchW = 0u, scratchH = 0u;
};

inline thread_local std::array<HostState, 8> t_hosts{};

[[nodiscard]] inline HostState* Find(const ControlHost& host, bool create) noexcept
{
    HostState* empty = nullptr;
    for (HostState& state : t_hosts)
    {
        if (state.host == &host)
            return &state;
        if (! empty && ! state.host)
            empty = &state;
    }
    if (! create || ! empty)
        return nullptr;
    empty->host = &host;
    return empty;
}

inline void ResetNotes(HostState& state) noexcept
{
    state.invalidations       = 0u;
    state.scrollInvalidations = 0u;
    state.scroller            = nullptr;
    state.mixedScrollers      = false;
    state.deltaDip            = 0.0f;
    state.rowInvalidations    = 0u;
    state.rowCount            = 0u;
    state.rowsOverflow        = false;
    state.rowsOwner           = nullptr;
}

inline void ReleaseLayer(HostState& state) noexcept
{
    if (state.layer.parent && state.layer.visual)
        static_cast<void>(state.layer.parent->RemoveVisual(state.layer.visual.get()));
    state.layer             = Layer{};
    t_statistics.layerBytes = 0u;
}

// The host's device, size or lifetime ended: everything the prototype holds for it goes.
inline void Forget(const ControlHost& host) noexcept
{
    if (HostState* state = Find(host, false))
    {
        ReleaseLayer(*state);
        state->scratch.reset();
        *state = HostState{};
    }
}

// From ControlHost::InvalidateFor and RequestRegionFrame.
inline void NoteInvalidate(const ControlHost& host) noexcept
{
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return;
    if (HostState* state = Find(host, true))
        ++state->invalidations;
}

// A Grid's vertical scroll: before its Invalidate, BeginScroll returns the host's invalidation count; after it, NoteScroll
// accounts for the invalidations it made and records what moved (DIPs of the host).
[[nodiscard]] inline uint64_t BeginScroll(const ControlHost& host) noexcept
{
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return 0u;
    const HostState* state = Find(host, true);
    return state ? state->invalidations : 0u;
}

inline void NoteScroll(
    const ControlHost& host, const Control& scroller, uint64_t before, D2D1_RECT_F bodyDip, D2D1_RECT_F barDip, float deltaDip, float scrollDip) noexcept
{
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return;
    HostState* state = Find(host, true);
    if (! state)
        return;
    state->scrollInvalidations += state->invalidations - before;
    if (state->scroller && state->scroller != &scroller)
        state->mixedScrollers = true;
    state->scroller = &scroller;
    state->bodyDip  = bodyDip;
    state->barDip   = barDip;
    state->deltaDip += deltaDip;
    state->scrollDip = scrollDip;
}

// A Grid's hover moved from one row to another (nothing else changed): the invalidation it made is accounted for, and both rows
// are repainted by the next scroll frame. `before` is BeginScroll's count, taken before the Grid's Invalidate.
inline void NoteRows(const ControlHost& host, const Control& scroller, uint64_t before, std::optional<uint64_t> first, std::optional<uint64_t> second) noexcept
{
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return;
    HostState* state = Find(host, true);
    if (! state)
        return;
    state->rowInvalidations += state->invalidations - before;
    if (state->rowsOwner && state->rowsOwner != &scroller)
        state->mixedScrollers = true;
    state->rowsOwner = &scroller;
    for (const std::optional<uint64_t>& row : {first, second})
    {
        if (! row)
            continue;
        if (state->rowCount == state->rows.size())
            state->rowsOverflow = true;
        else
            state->rows[state->rowCount++] = static_cast<size_t>(*row);
    }
}

// One frame's use of the notes: the whole-pixel geometry of a pure scroll, or nothing.
struct ScrollFrame
{
    bool use = false;
    RECT bodyPx{};
    RECT barPx{};
    LONG dyPx        = 0; // > 0: content moved up
    int64_t scrollPx = 0; // the scroller's offset after the frame, in pixels
    // The body's first and last pixel rows are never moved: what overlaps the body's edge there (a Grid's border, drawn half a
    // pixel into its last row) is not part of the scrolled content. They are repainted every scroll frame.
    RECT topEdgePx{};
    RECT bottomEdgePx{};
    RECT scrollDestPx{};          // the rows between the edges that the previous frame's pixels move to (Present1's pScrollRect)
    RECT bandPx{};                // Band: the exposed rows and the edge row beside them
    RECT otherEdgePx{};           // Band: the edge row on the other side
    RECT layerBandPx{};           // Layer: the exposed rows only, between the edges
    std::array<RECT, 4> rowsPx{}; // rows to repaint where they are now (NoteRows), clipped to the rows between the edges
    uint8_t rowCount = 0u;
};

[[nodiscard]] inline bool ToWholePixels(float dip, float scale, LONG& px) noexcept
{
    const float value = dip * scale;
    const float whole = std::round(value);
    if (! std::isfinite(value) || std::fabs(value - whole) > 1.0e-3f)
        return false;
    px = static_cast<LONG>(whole);
    return true;
}

// Takes (and clears) the host's notes. `use` is true only when every invalidation since the last frame was one scroller's
// scroll by whole pixels, less than the body's height, inside a target of widthPx x heightPx.
[[nodiscard]] inline ScrollFrame TakeScrollFrame(const ControlHost& host, float dpi, UINT widthPx, UINT heightPx) noexcept
{
    ScrollFrame frame{};
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return frame;
    HostState* state = Find(host, false);
    if (! state)
        return frame;
    const bool pure   = state->scroller && ! state->mixedScrollers && ! state->rowsOverflow && (! state->rowsOwner || state->rowsOwner == state->scroller) &&
                        state->invalidations != 0u && state->invalidations == state->scrollInvalidations + state->rowInvalidations && state->deltaDip != 0.0f;
    const float scale = dpi / 96.0f;
    bool whole        = pure;
    whole             = whole && ToWholePixels(state->bodyDip.left, scale, frame.bodyPx.left) && ToWholePixels(state->bodyDip.top, scale, frame.bodyPx.top);
    whole         = whole && ToWholePixels(state->bodyDip.right, scale, frame.bodyPx.right) && ToWholePixels(state->bodyDip.bottom, scale, frame.bodyPx.bottom);
    whole         = whole && ToWholePixels(state->deltaDip, scale, frame.dyPx);
    LONG scrollPx = 0;
    whole         = whole && ToWholePixels(state->scrollDip, scale, scrollPx);
    frame.scrollPx = scrollPx;
    // The scrollbar column: snapped outward, it is repainted whole.
    frame.barPx           = RECT{static_cast<LONG>(std::floor(state->barDip.left * scale)),
                                 static_cast<LONG>(std::floor(state->barDip.top * scale)),
                                 static_cast<LONG>(std::ceil(state->barDip.right * scale)),
                                 static_cast<LONG>(std::ceil(state->barDip.bottom * scale))};
    const LONG bodyHeight = frame.bodyPx.bottom - frame.bodyPx.top;
    const bool inside     = frame.bodyPx.left >= 0 && frame.bodyPx.top >= 0 && frame.bodyPx.right <= static_cast<LONG>(widthPx) &&
                            frame.bodyPx.bottom <= static_cast<LONG>(heightPx) && frame.bodyPx.right > frame.bodyPx.left && bodyHeight > 0;
    frame.barPx.left      = std::max<LONG>(frame.barPx.left, 0);
    frame.barPx.top       = std::max<LONG>(frame.barPx.top, 0);
    frame.barPx.right     = std::min<LONG>(frame.barPx.right, static_cast<LONG>(widthPx));
    frame.barPx.bottom    = std::min<LONG>(frame.barPx.bottom, static_cast<LONG>(heightPx));
    frame.use             = whole && inside && std::abs(frame.dyPx) < bodyHeight - 2;
    if (frame.use)
    {
        const LONG dy = frame.dyPx;
        const LONG l = frame.bodyPx.left, t = frame.bodyPx.top, r = frame.bodyPx.right, b = frame.bodyPx.bottom;
        frame.topEdgePx    = RECT{l, t, r, t + 1};
        frame.bottomEdgePx = RECT{l, b - 1, r, b};
        if (dy > 0)
        {
            frame.scrollDestPx = RECT{l, t + 1, r, b - 1 - dy};
            frame.bandPx       = RECT{l, b - 1 - dy, r, b};
            frame.otherEdgePx  = frame.topEdgePx;
            frame.layerBandPx  = RECT{l, b - 1 - dy, r, b - 1};
        }
        else
        {
            frame.scrollDestPx = RECT{l, t + 1 - dy, r, b - 1};
            frame.bandPx       = RECT{l, t, r, t + 1 - dy};
            frame.otherEdgePx  = frame.bottomEdgePx;
            frame.layerBandPx  = RECT{l, t + 1, r, t + 1 - dy};
        }
        // Rows whose look changed, where they are now (only a Grid notes rows), snapped outward, between the edges.
        const RECT inner{l, t + 1, r, b - 1};
        for (uint8_t index = 0u; index < state->rowCount; ++index)
        {
            const std::optional<D2D1_RECT_F> rowDip = static_cast<const Grid*>(state->scroller)->GetVisibleRowRect(state->rows[index]);
            if (! rowDip)
                continue;
            const RECT rowPx{static_cast<LONG>(std::floor(rowDip->left * scale)),
                             static_cast<LONG>(std::floor(rowDip->top * scale)),
                             static_cast<LONG>(std::ceil(rowDip->right * scale)),
                             static_cast<LONG>(std::ceil(rowDip->bottom * scale))};
            RECT clipped{};
            if (IntersectRect(&clipped, &rowPx, &inner) != FALSE)
                frame.rowsPx[frame.rowCount++] = clipped;
        }
    }
    else if (state->scroller)
    {
        ++t_statistics.fallbacks;
        if (! pure)
            ++t_statistics.fallbacksNotPure;
    }
    ResetNotes(*state);
    return frame;
}

// The frame painted whole: notes before it are spent.
inline void ClearNotes(const ControlHost& host) noexcept
{
    if (Mode() == ScrollPrototypeForTest::Off) [[likely]]
        return;
    if (HostState* state = Find(host, false))
        ResetNotes(*state);
}

[[nodiscard]] inline D2D1_RECT_F ToDip(const RECT& px, float dpi) noexcept
{
    const float toDip = 96.0f / dpi;
    return D2D1::RectF(
        static_cast<float>(px.left) * toDip, static_cast<float>(px.top) * toDip, static_cast<float>(px.right) * toDip, static_cast<float>(px.bottom) * toDip);
}

[[nodiscard]] inline uint64_t Area(const RECT& r) noexcept
{
    return r.right > r.left && r.bottom > r.top ? static_cast<uint64_t>(r.right - r.left) * static_cast<uint64_t>(r.bottom - r.top) : 0u;
}
} // namespace DxUi::Detail::ScrollPrototype
