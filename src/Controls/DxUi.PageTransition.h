#pragma once
// PageHost transitions drawn from content (performance and motion plan W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page
// transitions"). Library-internal: nothing here is public API.
#include "Support/Motion.h"

#include <DxUi/DxUi.h>

#include <cstdint>
#include <memory>
#include <optional>

namespace DxUi
{
namespace Detail
{
// The three forms of a page transition (the plan's reduced-motion modes): Remove lands at once and makes no snapshot; Reduce
// cross-fades the pages in place (no offset, no connected flight); Full slides them and flies the connected element. The theme
// selects it (ThemeMotionMode, W5.14).
enum class PageTransitionMode : uint8_t
{
    Remove,
    Reduce,
    Full,
};

// Until W9.8 owns the figure (its snapshot cap replaces this constant): the pixel bytes one PageHost's snapshots may hold, the
// outgoing page and the connected source together. An outgoing page that does not fit is painted live for its transition.
inline constexpr uint64_t kPageSnapshotBudgetBytes = 16ull * 1024ull * 1024ull;
// The budget in force: kPageSnapshotBudgetBytes, or the test seam's (SetPageSnapshotBudgetForTest). W5.5: a panel's pictures of
// removed children share it the same way, per panel.
[[nodiscard]] uint64_t PageSnapshotBudget() noexcept;

// The control a PageHost leaves out of the page it paints now: the connected target while the incoming page paints (it is
// drawn at the moving rectangle instead), the connected source while the outgoing page is painted or snapshotted. Panel::Paint
// and Panel::PaintOverlay skip it; set only inside a PageHost's own paint.
inline thread_local const Control* g_pageTransitionExcluded = nullptr;
[[nodiscard]] inline bool IsExcludedByPageTransition(const Control& control) noexcept
{
    return g_pageTransitionExcluded == &control;
}

// A page that is in a PageHost's host while only a running call of that PageHost holds it: the page SetPage was given, from the
// return of its attach until it is the current page or is refused, and the pages the end of a transition or the release of a
// retired page lets go, until their detach is over. Application code run by that call may take the PageHost out of its host and
// destroy the host next, so the PageHost detaches these pages, with every child of them, when it leaves (PageHost::PropagateHost):
// none of them is on that host once the PageHost has left it, also when a child of the page did it in the page's own detach.
struct PageInHand;
inline thread_local PageInHand* g_pagesInHand = nullptr;
struct PageInHand final
{
    PageInHand(const PageHost& pageHost, Control* heldPage) noexcept
        : owner(&pageHost),
          page(heldPage),
          lifetime(heldPage ? GetControlLifetimeToken(*heldPage) : std::weak_ptr<int>{}),
          outer(g_pagesInHand)
    {
        g_pagesInHand = this;
    }
    ~PageInHand()
    {
        g_pagesInHand = outer;
    }
    PageInHand(const PageInHand&)            = delete;
    PageInHand& operator=(const PageInHand&) = delete;
    PageInHand(PageInHand&&)                 = delete;
    PageInHand& operator=(PageInHand&&)      = delete;

    const PageHost* owner; // compared, never read
    Control* page;         // null while the record names no page
    std::weak_ptr<int> lifetime;
    bool left = false; // the PageHost left its host, or joined one, since the record was made (it may be back)
    PageInHand* outer;
};

// A bitmap and the rectangle of its owner's coordinates its pixels cover (at the screen's sub-pixel phase when it was made).
// W5.5: the Tree's collapse ghost is the same picture (PageTransitionAccess::RenderSnapshot).
struct PageSnapshot
{
    wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
    D2D1_RECT_F rectDip{};
    [[nodiscard]] uint64_t Bytes() const noexcept
    {
        if (! bitmap)
            return 0u;
        const D2D1_SIZE_U size = bitmap->GetPixelSize();
        return static_cast<uint64_t>(size.width) * size.height * 4u;
    }
};

// The mode a transition that starts now on `host` takes.
[[nodiscard]] PageTransitionMode ResolvePageTransitionMode(const ControlHost& host) noexcept;
// The token a page change's progress runs on: curve.fade for a cross-fade in place, curve.page otherwise (also the token the
// landing of a change under Remove is recorded with).
[[nodiscard]] constexpr MotionToken PageChangeToken(PageTransitionMode mode) noexcept
{
    return mode == PageTransitionMode::Reduce ? MotionToken::CurveFade : MotionToken::CurvePage;
}
// The policy a page change's motion is judged by: that of the mode the change resolved to (ResolvePageTransitionMode), which a
// test seam may set apart from the theme's own (ThemeMotionPolicy).
[[nodiscard]] constexpr MotionPolicy PageChangePolicy(PageTransitionMode mode) noexcept
{
    return MotionPolicy{mode != PageTransitionMode::Full, mode == PageTransitionMode::Reduce ? MotionMode::Reduce : MotionMode::Remove};
}

#if DXUI_ENABLE_DIAGNOSTICS
// Test seam (no public API): the mode the next transitions take whatever the theme says; nullopt restores the theme's.
void SetPageTransitionModeForTest(std::optional<PageTransitionMode> mode) noexcept;
// Test seam: the snapshot budget in bytes; nullopt restores kPageSnapshotBudgetBytes.
void SetPageSnapshotBudgetForTest(std::optional<uint64_t> bytes) noexcept;
// Test seam: a page painted live during a transition is painted under PushLayer(parameters, nullptr) even when opaque, as the
// fading incoming page is (rule 2's reference on a ClearType host, where text inside a layer is grayscale).
void SetPageLiveLayerForTest(bool always) noexcept;
#endif
} // namespace Detail

struct PageTransitionAccess final
{
    // Whether a page change made now on `control` (a PageHost or a TabControl) is made while it is not shown: itself or an ancestor
    // hidden, its embedded view hidden or of no size, or its native window not visible (hidden, never shown, a minimized top-level
    // window, or hidden through an ancestor window: hidden, minimized at the top level or in a redraw block) or with its presentation
    // or its redraw off. The window is asked itself, at the call. One that is only occluded is shown, and so are a host with no window
    // yet and an embedded view before its first Prepare. Such a change lands at once and holds nothing, under every form of motion.
    [[nodiscard]] static bool IsNotShown(const ControlHost& host, const Control& control) noexcept;
    // The pixel bytes of the snapshots the PageHost holds now (0 outside a transition).
    [[nodiscard]] static uint64_t SnapshotBytes(const PageHost& pageHost) noexcept;
    [[nodiscard]] static uint32_t SnapshotCount(const PageHost& pageHost) noexcept;
    // Whether the PageHost holds the device context its snapshots are rendered on.
    [[nodiscard]] static bool HoldsContext(const PageHost& pageHost) noexcept;
    // Whether the transition's outgoing page is drawn from its snapshot (it is then neither painted nor ticked).
    [[nodiscard]] static bool OutgoingFromSnapshot(const PageHost& pageHost) noexcept;
    // Whether the running transition is held at the diagnostics seam's frozen progress (PageHost::DebugFreezeTransitionProgress):
    // it then neither advances nor asks for frames.
    [[nodiscard]] static bool ProgressFrozen(const PageHost& pageHost) noexcept;
    // Whether the running transition no longer fits the theme (W5.14): any under Remove, and a slide (its pages at an offset, or
    // an element in flight) under Reduce. It lands at the tick that sees it.
    [[nodiscard]] static bool EndsUnderTheme(const PageHost& pageHost, const ControlHost& host) noexcept;
    // The same for a page change before that tick: only of a transition that has put something on screen at an offset (painted, or
    // the retarget of a painted one). A retarget's own incoming page may not have been painted yet: the landing makes it the page
    // at rest, shown whole for the first time by the cross-fade that starts from it. A transition that painted nothing showed
    // nothing at an offset: it is not landed, and its incoming page is replaced without being shown.
    [[nodiscard]] static bool EndsAtPageChange(const PageHost& pageHost, const ControlHost& host) noexcept;
    // W5.9 (round 3, review M3), at each tick of a running transition: while a compositor layer is left under the pages (its visual
    // shows the outgoing page at rest) the transition is held at its start, where its picture is that one, so no frame shows the
    // card twice; the time held is taken off its clock (`clockUs`, the tick's animation clock). Held: the PageHost repaints and
    // asks the next tick; Released: the tick the last layer went, the transition moves on from its start; None otherwise.
    enum class LayerHold : uint8_t
    {
        None,
        Held,
        Released,
    };
    [[nodiscard]] static LayerHold HoldForLayers(PageHost& pageHost, const ControlHost& host, uint64_t clockUs) noexcept;
    // The one snapshot mechanism (W5.6; W5.5 shares it): renders `paint` into a new bitmap that covers `rectDip` (the owner's
    // coordinates under `world`, which must be a translation) at `dc`'s device scale and sub-pixel phase, on `context` (made
    // from `dc`'s device when absent or of another device), premultiplied over transparent, with `dc`'s render modes (ClearType
    // drawn grayscale). False, and nothing made, when it cannot be drawn: a transform that is not a translation, more bytes than
    // `budget` leaves beside `heldBytes` (unless `reduceToFit`), a context or bitmap that cannot be made, or a paint that retired
    // the owner. The bytes made are counted in WorkCounters memory.pageSnapshotBytes. `dc` need not be drawing: its device,
    // DPI and modes are read, never its transform.
    using SnapshotPaint = void (*)(ControlHost& host, const void* context);
    [[nodiscard]] static bool RenderSnapshot(const Control& owner,
                                             ControlHost& host,
                                             ID2D1DeviceContext& dc,
                                             const D2D1_MATRIX_3X2_F& world,
                                             wil::com_ptr_nothrow<ID2D1DeviceContext>& context,
                                             const D2D1_RECT_F& rectDip,
                                             uint64_t heldBytes,
                                             uint64_t budget,
                                             SnapshotPaint paint,
                                             const void* paintContext,
                                             Detail::PageSnapshot& out,
                                             bool clipToRect,
                                             bool reduceToFit = false);
    // A snapshot drawn at `destDip` with DrawBitmap opacity under `clip`: nearest neighbour while its pixels fall on whole device
    // pixels one to one (the exact picture), linear while it is between pixels or scaled.
    static void DrawSnapshot(ID2D1DeviceContext& dc, ID2D1Bitmap1& bitmap, const D2D1_RECT_F& destDip, float opacity, const D2D1_RECT_F& clip) noexcept;
    // W10.1 (Rendering_Win32Host.md, "Video memory"): a native window hidden or minimized lands every motion of `host`'s tree
    // that holds a picture made by RenderSnapshot (a PageHost transition, a TabControl page change, a panel's layout glide, a
    // Tree collapse), each through the landing its control's own OnHidden makes, and nothing else; a TabControl's dragged tab
    // loses its picture only, and the drag goes on. The holders are found first
    // by one walk that calls nothing; a landing can run application code (FinishTransition detaches the page that left), so
    // each holder is landed only while it lives and is still on `host`. Called by the native host's unseen release.
    static void LandUnseenPictures(ControlHost& host);
    // A TabControl page change's picture: its pixel bytes (0 at rest), and the landing TabControl::OnHidden makes of its fade
    // (DxUi.Controls.cpp, beside the fade).
    [[nodiscard]] static uint64_t TabPagePictureBytes(const TabControl& tabs) noexcept;
    static void LandTabPageFade(TabControl& tabs) noexcept;
    // The picture of a TabControl's dragged tab: its pixel bytes (0 without one), and the place the strip draws the tab at in it.
    [[nodiscard]] static uint64_t TabLiftedPictureBytes(const TabControl& tabs) noexcept;
    [[nodiscard]] static D2D1_RECT_F TabLiftedPictureRect(const TabControl& tabs) noexcept;
    // Whether that picture travels to its slot: its drag is over.
    [[nodiscard]] static bool TabLiftedPictureTravels(const TabControl& tabs) noexcept;
    // Whether the TabControl holds its motion block (the picture's state is in it).
    [[nodiscard]] static bool TabMotionHeld(const TabControl& tabs) noexcept;
    // The implementation (DxUi.PageTransition.cpp): a member of the friend, so it reads the PageHost's pages and state.
    struct Impl;
};
} // namespace DxUi
