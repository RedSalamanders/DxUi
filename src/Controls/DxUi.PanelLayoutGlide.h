#pragma once
// Layout transitions of a panel's children (performance and motion plan W5.5; Specs/UI/UI_ControlsAndLayout.md, "Layout
// transitions"). Library-internal: the block a panel that glides its children holds in its side state, shared by every panel
// class that adopts the glide (StackPanel first). The adopter brackets its layout pass with PaintExtentAccess::BeginLayoutGlide
// and CommitLayoutGlide (DxUi.Internal.h); Panel paints, culls, extends and ticks from the block without knowing the adopter.
//
// - Identity: a child is known by its address guarded by its lifetime token, mapped to a 64-bit id the recorder keys on. A
//   control created at a destroyed child's address has another token: it gets a new id and appears, never inheriting a glide.
// - The last pass: what it was made for (the panel's bounds, the host's pixel scale, the flow direction, the density). A pass
//   made for another size, scale, direction or density, or the first pass, lands instead of gliding.
// - Memory: the recorder's buffers and two entry buffers proportional to the panel's visible children, reused: a second change
//   of the same size allocates nothing, and nothing after the change allocates.
// - Draw only: the recorder's visual (a translation, an opacity, a scale about the centre) is composed with the child's own
//   render effects where Panel paints it; bounds, hit testing and UI Automation keep the final layout.
#include "DxUi.Internal.h"
#include "DxUi.LayoutTransition.h"

#include <memory>
#include <vector>

namespace DxUi
{
struct Control::SideState::LayoutGlide final
{
    struct Entry final
    {
        const Control* child = nullptr;
        std::weak_ptr<int> lifetime;
        uint64_t id = 0u;
        bool moving = false; // scratch of one tick: moving at the instant on screen
    };

    LayoutGlide() noexcept                     = default;
    LayoutGlide(const LayoutGlide&)            = delete;
    LayoutGlide& operator=(const LayoutGlide&) = delete;
    LayoutGlide(LayoutGlide&&)                 = delete;
    LayoutGlide& operator=(LayoutGlide&&)      = delete;
    ~LayoutGlide()                             = default;

    Detail::LayoutTransitionRecorder recorder;
    std::vector<Entry> entries; // the children the last pass laid out and showed, ordered by address
    std::vector<Entry> next;    // the pass being made (swapped with entries at its end)
    uint64_t nextId   = 1u;
    uint64_t shownUs  = 0u; // the instant the frame on screen shows: paint, extent and region read the glide there
    uint64_t changeUs = 0u;
    // The last pass.
    D2D1_RECT_F bounds{};
    float pixelScale = 0.0f;
    Density density  = Density::Standard;
    bool rightToLeft = false;
    bool laidOut     = false;
    bool animate     = false; // the pass being made glides

    // The entry of a child of the last pass, or null (a destroyed child's entry is never matched: its token expired).
    [[nodiscard]] const Entry* Find(const Control& child) const noexcept;
    [[nodiscard]] Entry* Find(const Control& child) noexcept
    {
        return const_cast<Entry*>(static_cast<const LayoutGlide&>(*this).Find(child));
    }
    // The child's glide at `nowUs` as a render-effects sample in the panel's child coordinates: the recorder's translation
    // (whole device pixels when the child is not scaled), its scale about the centre of the child's bounds and its opacity.
    // False when the child does not move (no entry, or its visual is at rest).
    [[nodiscard]] bool Visual(const ControlHost& host, const Control& child, uint64_t nowUs, RenderEffectsAccess::Sample& sample) const noexcept;
    [[nodiscard]] size_t HeapBytes() const noexcept
    {
        return recorder.HeapBytes() + (entries.capacity() + next.capacity()) * sizeof(Entry);
    }
};
} // namespace DxUi
