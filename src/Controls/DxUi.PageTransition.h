#pragma once
// PageHost transitions drawn from content (performance and motion plan W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page
// transitions"). Library-internal: nothing here is public API.
#include <DxUi/DxUi.h>

#include <cstdint>
#include <optional>

namespace DxUi
{
namespace Detail
{
// The three forms of a page transition (the plan's reduced-motion modes): Remove lands at once and makes no snapshot; Reduce
// cross-fades the pages in place (no offset, no connected flight); Full slides them and flies the connected element. Today
// theme.reducedMotion selects Remove and its absence Full; W5.14 owns the policy that will select Reduce.
enum class PageTransitionMode : uint8_t
{
    Remove,
    Reduce,
    Full,
};

// Until W9.8 owns the figure (its snapshot cap replaces this constant): the pixel bytes one PageHost's snapshots may hold, the
// outgoing page and the connected source together. An outgoing page that does not fit is painted live for its transition.
inline constexpr uint64_t kPageSnapshotBudgetBytes = 16ull * 1024ull * 1024ull;

// The control a PageHost leaves out of the page it paints now: the connected target while the incoming page paints (it is
// drawn at the moving rectangle instead), the connected source while the outgoing page is painted or snapshotted. Panel::Paint
// and Panel::PaintOverlay skip it; set only inside a PageHost's own paint.
inline thread_local const Control* g_pageTransitionExcluded = nullptr;
[[nodiscard]] inline bool IsExcludedByPageTransition(const Control& control) noexcept
{
    return g_pageTransitionExcluded == &control;
}

// The mode a transition that starts now on `host` takes.
[[nodiscard]] PageTransitionMode ResolvePageTransitionMode(const ControlHost& host) noexcept;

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
    // The pixel bytes of the snapshots the PageHost holds now (0 outside a transition).
    [[nodiscard]] static uint64_t SnapshotBytes(const PageHost& pageHost) noexcept;
    [[nodiscard]] static uint32_t SnapshotCount(const PageHost& pageHost) noexcept;
    // Whether the PageHost holds the device context its snapshots are rendered on.
    [[nodiscard]] static bool HoldsContext(const PageHost& pageHost) noexcept;
    // Whether the transition's outgoing page is drawn from its snapshot (it is then neither painted nor ticked).
    [[nodiscard]] static bool OutgoingFromSnapshot(const PageHost& pageHost) noexcept;
    // The implementation (DxUi.PageTransition.cpp): a member of the friend, so it reads the PageHost's pages and state.
    struct Impl;
};
} // namespace DxUi
