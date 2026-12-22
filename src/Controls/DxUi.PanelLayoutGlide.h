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
// - A removed child (part 2): its picture is rendered in the removal call (Panel::TakeChild), from the child, which is still the
//   panel's and attached there, on the block's own device context made from the host's device (W5.6's snapshot,
//   PageTransitionAccess::RenderSnapshot); after the call nothing here points to the child. The next pass records the picture
//   as the recorder's ghost of a new id, drawn below the children where the child was drawn and faded out on curve.fade. The
//   pictures' pixel bytes together stay within the page snapshot budget (kPageSnapshotBudgetBytes): a picture that would exceed
//   it is not made and the child disappears at once. A picture is released when its fade ends or the glide lands.
// - Reduced motion: under MotionMode::Remove nothing glides. Under MotionMode::Reduce a child added fades in at its final place
//   and size, the others are at theirs at once, and a child removed is gone at once: its picture lies under the children, so
//   the ones that take its place would cover its fade. None is made. When the theme turns to Reduce in mid-glide the frames
//   painted from then on, whether a tick came before them or not, draw every child at its layout and size with its fade alone
//   and no picture; the next tick or pass lands the recorder and releases the pictures.
#include "DxUi.Internal.h"
#include "DxUi.LayoutTransition.h"
#include "DxUi.PageTransition.h"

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

    explicit LayoutGlide(const Control& panel) noexcept : owner(panel)
    {
    }
    LayoutGlide(const LayoutGlide&)            = delete;
    LayoutGlide& operator=(const LayoutGlide&) = delete;
    LayoutGlide(LayoutGlide&&)                 = delete;
    LayoutGlide& operator=(LayoutGlide&&)      = delete;
    ~LayoutGlide()                             = default;

    const Control& owner; // the panel whose side state holds this block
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
    // Part 2: whether the last paint drew the children's coordinates under a translation, and that translation in DIPs (the
    // world a removed child's picture is rendered under: its sub-pixel phase).
    bool painted = false;
    D2D1_POINT_2F paintOrigin{};
    bool paintedMoves = true; // whether the theme let movements play at the last paint

    // A removed child's picture: made in the removal call, recorded by the next pass (until then `pending`), then drawn as the
    // recorder's ghost `id` (a new id, never the child's). `sourceId` is the child's id: a pass that still shows that child (its
    // removal was refused after the picture was made) drops the picture. `shot.rectDip` is relative to the panel's origin.
    struct Picture final
    {
        uint64_t id       = 0u;
        uint64_t sourceId = 0u;
        Detail::PageSnapshot shot;
        bool pending = true;
    };
    std::vector<Picture> pictures;                           // empty (no storage) while no picture is held
    wil::com_ptr_nothrow<ID2D1DeviceContext> pictureContext; // the pictures' own context; released with the last picture

    // The entry of a child of the last pass, or null (a destroyed child's entry is never matched: its token expired).
    [[nodiscard]] const Entry* Find(const Control& child) const noexcept;
    [[nodiscard]] Entry* Find(const Control& child) noexcept
    {
        return const_cast<Entry*>(static_cast<const LayoutGlide&>(*this).Find(child));
    }
    // The child's glide at `nowUs` as a render-effects sample in the panel's child coordinates: the recorder's translation
    // (whole device pixels when the child is not scaled), its scale about the centre of the child's bounds and its opacity; its
    // opacity alone where the theme lands movements.
    // False when the child does not move (no entry, or its visual is at rest).
    [[nodiscard]] bool Visual(const ControlHost& host, const Control& child, uint64_t nowUs, RenderEffectsAccess::Sample& sample) const noexcept;
    [[nodiscard]] size_t HeapBytes() const noexcept
    {
        return recorder.HeapBytes() + (entries.capacity() + next.capacity()) * sizeof(Entry) + pictures.capacity() * sizeof(Picture);
    }
    // Part 2: where a picture is drawn at `nowUs` in the panel's children's coordinates (the panel's bounds `panelBounds`; its
    // ghost's scale about its centre) and its opacity; false when it is not drawn (pending, its ghost gone or faded out, or the
    // theme lands movements).
    [[nodiscard]] bool PictureVisual(const Picture& picture, const D2D1_RECT_F& panelBounds, uint64_t nowUs, D2D1_RECT_F& dest, float& opacity) const noexcept;
    [[nodiscard]] uint64_t PictureBytes() const noexcept
    {
        uint64_t bytes = 0u;
        for (const Picture& picture : pictures)
            bytes += picture.shot.Bytes();
        return bytes;
    }
};
} // namespace DxUi
