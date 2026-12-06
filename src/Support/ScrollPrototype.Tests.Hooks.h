#pragma once
// Plan item W0.10 (performance and motion plan): three ways to scroll FX9, measured, never merged. A process-wide test switch,
// Off by default, which the test programs set from DXUI_SCROLL_PROTOTYPE (band | layer). Off, nothing changes: every host paints
// and presents as it does without this switch. Declared only here, never in include/DxUi.
//
//  Band:  a frame whose only change since the previous one is a Grid's vertical scroll by whole device pixels repaints only the
//         exposed band and the scrollbar. The window host presents it through Present1 with the scroll rectangle and offset; the
//         embedded host first moves the retained rows inside its own surface (through a scratch texture: D3D11 refuses a copy
//         within one subresource) and then repaints the band through its paint region.
//  Layer: CompositionSwapChain window hosts only. The scrolled rows live on a DirectComposition virtual surface, a child visual
//         above the swap chain clipped to the Grid's body and offset by the scroll; a scroll frame draws the exposed band into the
//         surface, moves the visual and presents only the scrollbar through the swap chain.
#include <cstdint>

namespace DxUi::Detail
{
enum class ScrollPrototypeForTest : uint8_t
{
    Off,
    Band,
    Layer,
};
// Set on the UI thread before any host attaches; not while a frame paints.
void SetScrollPrototypeForTest(ScrollPrototypeForTest mode) noexcept;
[[nodiscard]] ScrollPrototypeForTest GetScrollPrototypeForTest() noexcept;

// What the prototype did on the calling thread since it started (never reset).
struct ScrollPrototypeStatisticsForTest
{
    uint64_t scrollFrames          = 0u; // Frames presented or prepared through the prototype's scroll path.
    uint64_t wholeFrames           = 0u; // Frames that fell back to a whole repaint while the prototype was on.
    uint64_t fallbacks             = 0u; // Of those, frames that had a scroll note but could not use it (a reason below).
    uint64_t fallbacksNotPure      = 0u; // Of those, frames with an invalidation that was not the scroll's (or rows of another control).
    uint64_t fallbacksRegionWhole  = 0u; // Window host: scroll frames the W4.9 region path made whole (ink escape, a clip-dependent cut).
    uint64_t presentFailures       = 0u;
    uint64_t layerBytes            = 0u; // Layer: bytes of the virtual surface's tiles kept after the latest trim (estimate: drawn area).
    uint64_t scratchBytes          = 0u; // Band, embedded: bytes of the scratch texture.
    uint64_t bandPixels            = 0u; // Pixels repainted by scroll frames.
    uint64_t layerBuilds           = 0u; // Layer: surfaces built (the whole body drawn): the first scroll frame, then near either end.
    uint64_t embeddedNotRegion     = 0u; // Embedded: a pure scroll whose preparation could not paint a region (W4.10's own rule).
    uint64_t embeddedOutsideRegion = 0u; // Embedded: a pure scroll whose paint region reached beyond the scroller.
};
[[nodiscard]] ScrollPrototypeStatisticsForTest GetScrollPrototypeStatisticsForTest() noexcept;
} // namespace DxUi::Detail
