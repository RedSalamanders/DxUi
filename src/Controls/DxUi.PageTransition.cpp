#include "DxUi.PageTransition.h"

#include "DxUi.AnimatedAssignment.h"
#include "DxUi.CompositionLayers.h"
#include "DxUi.Internal.h"
#include "DxUi.LayoutTransition.h"
#include "DxUi.MotionPolicy.h"
#include "DxUi.ScrollMotion.h"
#include "Support/CountedCreation.h"
#include "Support/Diagnostics.h"
#include "Support/Motion.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <utility>
#include <vector>

// PageHost transitions drawn from content (W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page transitions"). At the first painted
// frame of a transition the outgoing page is rendered into one bitmap at device scale and, when a connected key matched, the
// source element into a second; the outgoing page is then drawn from its bitmap with DrawBitmap opacity, the incoming page
// live under PushLayer(parameters, nullptr) while it fades, and the connected element flies from the source rectangle to the
// target rectangle on spring.spatial, its source snapshot cross-faded (curve.fade) with the target's live paint drawn at the
// same moving rectangle. No layer resource is created in any frame.
namespace DxUi
{
namespace Detail
{
using Detail::MotionToken;

// How the outgoing page of a frame is drawn: not decided before the transition's first painted frame, then from its snapshot
// or (it did not fit the budget, its text is ClearType, its transform is not a translation, a bitmap could not be made) live.
enum class OutgoingDraw : uint8_t
{
    Pending,
    Snapshot,
    Live,
};

// One transition's motions and pictures. A retarget keeps the frame it interrupts as `previous` until the next paint renders
// it into the new frame's outgoing snapshot (the composite).
struct PageTransitionFrame
{
    MotionValue page{0.0f, MotionToken::CurvePage};       // the incoming page's progress p: opacity p, offset 24 (1 - p) (0 under Reduce)
    MotionValue carry{0.0f, MotionToken::CurvePage};      // retarget: the interrupted incoming page's progress, which the outgoing keeps
    MotionValue flight{0.0f, MotionToken::SpringSpatial}; // the connected rectangle's progress q, from source to target
    MotionValue fade{0.0f, MotionToken::CurveFade};       // the cross-fade f, from the source snapshot to the target's live paint
    uint64_t pageSettleUs   = 0u;
    uint64_t carrySettleUs  = 0u;
    uint64_t flightSettleUs = 0u;
    uint64_t fadeSettleUs   = 0u;
    uint64_t startUs        = 0u;
    uint64_t endUs          = 0u;
    float carryOriginDip    = 0.0f; // the carried offset at the instant the composite was rendered
    float carryOpacity      = 1.0f; // the interrupted incoming page's opacity then (a live outgoing page keeps it)
    bool carried            = false;
    bool hasFlight          = false;
    OutgoingDraw outgoing   = OutgoingDraw::Pending;
    PageTransitionMode mode = PageTransitionMode::Full;
    D2D1_RECT_F sourceRect{}; // PageHost coordinates
    D2D1_RECT_F targetRect{};
    D2D1_RECT_F sourceClip{};           // review 7: the viewports and clips around the source (PageHost coordinates), its picture's limit
    D2D1_POINT_2F sourceParentOffset{}; // from the element's parent's coordinates to the PageHost's
    D2D1_POINT_2F targetParentOffset{};
    const Control* source = nullptr;
    std::weak_ptr<int> sourceLifetime;
    const Control* target = nullptr;
    std::weak_ptr<int> targetLifetime;
    PageSnapshot outgoingShot;
    PageSnapshot sourceShot;
};

struct PageTransitionState
{
    PageTransitionFrame current;
    PageTransitionFrame previous;
    bool active           = false; // W5.4 slice two: a transition runs (PageHost::HasActiveTransition), from SetPage to its landing
    bool compositePending = false;
    bool landRequested    = false;
    // W5.4 slice two: the diagnostics seam's frozen progress (PageHost::DebugFreezeTransitionProgress), a fraction of the
    // transition's whole duration; a transition that starts unfreezes it.
    bool debugFrozen          = false;
    float debugFrozenProgress = 1.0f;
    uint64_t lastTickUs       = 0u; // the instant of the transition's last tick (its start before any): what the debug state reads
    // W5.9 (round 3, review M3): the time the transition was held at its start while a compositor layer was left under its pages
    // (PageTransitionAccess::HoldForLayers), taken off the animation clock from then on; whether its last tick held it.
    uint64_t heldUs   = 0u;
    bool held         = false;
    float snapshotDpi = 0.0f;
    D2D1_SIZE_F snapshotBoundsSize{};
    // The context snapshots are rendered on: made at a transition's first painted frame from the frame's device, released with
    // the snapshots when the transition ends (F2), on detach, or when the host's device changes.
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
};

void PageTransitionStateDeleter::operator()(PageTransitionState* state) const noexcept
{
    delete state;
}

namespace
{
#if DXUI_ENABLE_DIAGNOSTICS
std::optional<PageTransitionMode> g_modeForTest;
std::optional<uint64_t> g_budgetForTest;
bool g_liveLayerForTest = false;
#endif

[[nodiscard]] bool LiveLayerAlways() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    return g_liveLayerForTest;
#else
    return false;
#endif
}

// W5.13: the HostScaleScope a transition paints under (PageHost::PaintTransition and PaintTransitionOverlay; null outside them),
// so that a page it paints live is painted in its subtree's own state again. Inside a translated subtree at a fractional scale
// that state is the paint at device scale (RenderEffectsAccess::Push), which puts a text's baseline on the same device row as
// its box; the surface's DPI under a world whose Y lies between DIPs (the outer translation, snapped to whole device pixels)
// does not, and the live page's text moved against its card by a row.
thread_local std::optional<PaintExtentAccess::HostScaleScope>* t_transitionHostScale = nullptr;

// Sets `dipWorld` (a world in DIPs, as the transition draws in) and runs `paint`. Where the transition's scope suspended a
// paint at device scale, `paint` runs in it again: at the DPI the subtree had and with `dipWorld` scaled to device pixels by
// the scale it kept (PaintExtentAccess::DipWorld maps it back); the scope is taken up again afterwards. Round 4a: that scale is
// the one the scope suspended (never derived from the world, whose _11 is 0 under a quarter turn), and the composed Y is
// rounded onto whole device pixels as RenderEffectsAccess::Push rounds it (31 / 1.75 * 1.75 is 30.999998 in float).
template <typename Paint> void PaintInSubtreeScale(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& dipWorld, Paint&& paint)
{
    std::optional<PaintExtentAccess::HostScaleScope>* const scope = t_transitionHostScale;
    const float scale                                             = scope && scope->has_value() ? (*scope)->SuspendedScale() : 0.0f;
    if (! (scale > 0.0f))
    {
        dc.SetTransform(dipWorld);
        paint();
        return;
    }
    scope->reset(); // the subtree's state and world as they were before the transition's scope
    D2D1_MATRIX_3X2_F entry{};
    dc.GetTransform(&entry);
    D2D1_MATRIX_3X2_F world = *D2D1::Matrix3x2F::ReinterpretBaseType(&dipWorld) * D2D1::Matrix3x2F::Scale(scale, scale);
    if (const float whole = std::round(world._32); world._12 == 0.0f && world._21 == 0.0f && std::abs(world._32 - whole) <= 1.0f / 1024.0f)
        world._32 = whole;
    dc.SetTransform(world);
    paint();
    dc.SetTransform(entry);
    scope->emplace(host);
}

[[nodiscard]] uint64_t SnapshotBudget() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (g_budgetForTest)
        return *g_budgetForTest;
#endif
    return kPageSnapshotBudgetBytes;
}

// A motion's value and velocity at nowUs with no settle solve: its closed form before its landing instant, its target after.
[[nodiscard]] MotionSample SampleMotion(const MotionValue& motion, uint64_t settleUs, uint64_t nowUs) noexcept
{
    if (motion.IsAtRest() || nowUs >= settleUs)
        return MotionSample{motion.Target(), 0.0f};
    return motion.SampleUnlanded(nowUs);
}

[[nodiscard]] uint64_t SettleOf(const MotionValue& motion) noexcept
{
    return motion.IsAtRest() ? 0u : motion.SettleUs();
}

[[nodiscard]] D2D1_RECT_F LerpRectangle(const D2D1_RECT_F& from, const D2D1_RECT_F& to, float t) noexcept
{
    return D2D1::RectF(from.left + ((to.left - from.left) * t),
                       from.top + ((to.top - from.top) * t),
                       from.right + ((to.right - from.right) * t),
                       from.bottom + ((to.bottom - from.bottom) * t));
}

[[nodiscard]] bool IsTranslation(const D2D1_MATRIX_3X2_F& m) noexcept
{
    return m._11 == 1.0f && m._12 == 0.0f && m._21 == 0.0f && m._22 == 1.0f;
}

[[nodiscard]] bool NearWhole(float value) noexcept
{
    return std::fabs(value - std::round(value)) <= 1.0e-3f;
}

// The values one frame of a transition draws with, at one instant.
struct FrameSample
{
    float progress         = 1.0f;
    float incomingOpacity  = 1.0f;
    float incomingOffset   = 0.0f;
    float incomingVelocity = 0.0f;
    float outgoingOpacity  = 0.0f;
    float outgoingOffset   = 0.0f; // where the outgoing page's content is, relative to its place at rest
    float outgoingVelocity = 0.0f;
    bool flight            = false;
    float flightProgress   = 1.0f;
    float fade             = 1.0f;
    D2D1_RECT_F rect{};
};

[[nodiscard]] FrameSample SampleFrame(const PageTransitionFrame& frame, uint64_t nowUs, float incomingDip, float outgoingDip) noexcept
{
    FrameSample sample{};
    const MotionSample page = SampleMotion(frame.page, frame.pageSettleUs, nowUs);
    const bool moves        = frame.mode == PageTransitionMode::Full;
    sample.progress         = (std::clamp)(page.value, 0.0f, 1.0f);
    sample.incomingOpacity  = sample.progress;
    sample.incomingOffset   = moves ? incomingDip * (1.0f - page.value) : 0.0f;
    sample.incomingVelocity = moves ? -incomingDip * page.velocity : 0.0f;
    sample.outgoingOpacity  = (frame.carried && frame.outgoing == OutgoingDraw::Live ? frame.carryOpacity : 1.0f) * (1.0f - sample.progress);
    if (frame.carried)
    {
        // The outgoing picture holds the interrupted incoming page: it keeps that page's own motion, value and velocity.
        const MotionSample carry = SampleMotion(frame.carry, frame.carrySettleUs, nowUs);
        sample.outgoingOffset    = moves ? incomingDip * (1.0f - carry.value) : 0.0f;
        sample.outgoingVelocity  = moves ? -incomingDip * carry.velocity : 0.0f;
    }
    else
    {
        sample.outgoingOffset   = moves ? outgoingDip * page.value : 0.0f;
        sample.outgoingVelocity = moves ? outgoingDip * page.velocity : 0.0f;
    }
    if (frame.hasFlight)
    {
        sample.flight         = true;
        sample.flightProgress = SampleMotion(frame.flight, frame.flightSettleUs, nowUs).value;
        sample.fade           = (std::clamp)(SampleMotion(frame.fade, frame.fadeSettleUs, nowUs).value, 0.0f, 1.0f);
        sample.rect           = LerpRectangle(frame.sourceRect, frame.targetRect, sample.flightProgress);
    }
    return sample;
}

// The translation from `control`'s parent's coordinates to `page`'s (the PageHost's): the scroll offsets on the way. False when
// the element cannot fly: an ancestor below the page that is not a Panel (its Paint would not leave the element out), a
// transform on the way, or the element is not inside the page.
[[nodiscard]] bool ParentOffsetToPage(const Control& control, const Control& page, D2D1_POINT_2F& offset) noexcept
{
    offset = D2D1::Point2F();
    if (&control == &page)
        return ! RenderEffectsAccess::Has(page) || ! RenderEffectsAccess::Current(page).transformed;
    for (const Control* node = &control; node != &page; node = ControlModelQueryAccess::LogicalParent(*node))
    {
        const Control* const parent = ControlModelQueryAccess::LogicalParent(*node);
        if (! parent || ! dynamic_cast<const Panel*>(parent))
            return false;
        if (const auto* scroll = dynamic_cast<const ScrollPanel*>(parent))
            offset.y -= ScrollFeelAccess::DrawnScrollOffset(*scroll); // F3: where it is drawn, a smooth scroll included
        if (RenderEffectsAccess::Has(*parent) && RenderEffectsAccess::Current(*parent).transformed)
            return false;
    }
    return true;
}

// F3: whether `control` is drawn whole and opaque inside `page`: visible, inside every ScrollPanel viewport and clip effect of
// its ancestors up to and including the page root, none of which is hidden or has an opacity below 1, and under nothing its
// page paints after it. A
// connected element flies only then; anything else
// would draw it unclipped or opaque during the flight and pop at landing. One walk, at the transition's first painted frame.
// `clipArea`, when given, receives the intersection of the viewports and clip rectangles the walk passed, in the coordinates
// of the element's parent (its bounds' space): what the live paint clips the element's reach (a focus ring) to.
[[nodiscard]] bool FullyVisibleInPage(const ControlHost& host, const Control& control, const Control& page, D2D1_RECT_F* clipArea = nullptr) noexcept
{
    constexpr float kUnbounded = 1.0e30f;
    D2D1_RECT_F clip           = D2D1::RectF(-kUnbounded, -kUnbounded, kUnbounded, kUnbounded);
    float shiftY               = 0.0f; // from the coordinates `rect` is in now back to the element parent's
    const auto narrow          = [&clip, &shiftY](const D2D1_RECT_F& area) noexcept
    {
        clip = D2D1::RectF((std::max)(clip.left, area.left),
                           (std::max)(clip.top, area.top + shiftY),
                           (std::min)(clip.right, area.right),
                           (std::min)(clip.bottom, area.bottom + shiftY));
    };
    const auto inside = [](const D2D1_RECT_F& rect, const D2D1_RECT_F& area) noexcept
    { return rect.left >= area.left && rect.top >= area.top && rect.right <= area.right && rect.bottom <= area.bottom; };
    // Review 3, finding 6: inside a rounded clip means inside its rectangle inset by its radii on both axes. The live paint
    // cuts a reach (a focus ring, a declared overhang) round near a corner and the picture cuts it to a rectangle, so an
    // element that reaches into a corner's band does not fly.
    const auto insideRounded = [&inside](const D2D1_RECT_F& rect, const D2D1_ROUNDED_RECT& clip) noexcept
    {
        const float rx = (std::max)(0.0f, clip.radiusX), ry = (std::max)(0.0f, clip.radiusY);
        return inside(rect, D2D1::RectF(clip.rect.left + rx, clip.rect.top + ry, clip.rect.right - rx, clip.rect.bottom - ry));
    };
    if (! control.IsVisible())
        return false;
    D2D1_RECT_F rect = control.GetBounds();
    for (const Control* node = &control; node != &page;)
    {
        const Control* const parent = ControlModelQueryAccess::LogicalParent(*node);
        const auto* const panel     = dynamic_cast<const Panel*>(parent);
        if (! panel)
            return false;
        // Point 11: nothing painted after it in its page covers it (the flying element is drawn above the whole page, so a
        // later sibling over it would drop it under that sibling at landing). Review 2: a sibling covers by its bounds, grown
        // only by an overhang its class declared (not the library's focus reach); one with an unbounded reach covers it.
        bool after = false;
        for (const std::unique_ptr<Control>& sibling : panel->GetChildren())
        {
            if (sibling.get() == node)
            {
                after = true;
                continue;
            }
            if (! after || ! sibling || ! sibling->IsVisible())
                continue;
            D2D1_RECT_F reach{};
            // A sibling moved by a render transform is taken by its painted extent under that transform.
            const bool moved = RenderEffectsAccess::Has(*sibling) && RenderEffectsAccess::Current(*sibling).transformed;
            if (! (moved ? PaintExtentAccess::Extent(host, *sibling, reach) : PaintExtentAccess::CoverOverSibling(host, *sibling, reach)))
                return false;
            if (reach.left < rect.right && rect.left < reach.right && reach.top < rect.bottom && rect.top < reach.bottom)
                return false;
        }
        // Review 6: a hidden ancestor (the page root included) hides it; the page root's own viewport and effects count as
        // every ancestor's do (the walk reads them before it ends at the page).
        if (! parent->IsVisible())
            return false;
        if (const auto* scroll = dynamic_cast<const ScrollPanel*>(parent))
        {
            const float drawn = ScrollFeelAccess::DrawnScrollOffset(*scroll);
            rect.top -= drawn;
            rect.bottom -= drawn;
            shiftY += drawn;
            // Review 3: the panel clips its content to its viewport (its bounds less the scrollbar), not to its bounds.
            const D2D1_RECT_F viewport = scroll->GetViewportRect();
            if (! inside(rect, viewport))
                return false;
            narrow(viewport);
        }
        if (RenderEffectsAccess::Has(*parent))
        {
            const RenderEffectsAccess::Sample sample = RenderEffectsAccess::Current(*parent);
            if (sample.opacity < 1.0f)
                return false;
            if (sample.clip && ! insideRounded(rect, sample.clipRect))
                return false;
            if (sample.clip)
                narrow(sample.clipRect.rect);
        }
        if (parent == &page)
            break;
        node = parent;
    }
    if (clipArea)
        *clipArea = clip;
    return true;
}
} // namespace

PageTransitionMode ResolvePageTransitionMode(const ControlHost& host) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (g_modeForTest)
        return *g_modeForTest;
#endif
    switch (ThemeMotionMode(host.GetTheme()))
    {
        case MotionMode::Full: return PageTransitionMode::Full;
        case MotionMode::Reduce: return PageTransitionMode::Reduce;
        case MotionMode::Remove: return PageTransitionMode::Remove;
    }
    return PageTransitionMode::Remove;
}

uint64_t PageSnapshotBudget() noexcept
{
    return SnapshotBudget();
}

#if DXUI_ENABLE_DIAGNOSTICS
void SetPageTransitionModeForTest(std::optional<PageTransitionMode> mode) noexcept
{
    g_modeForTest = mode;
}

void SetPageSnapshotBudgetForTest(std::optional<uint64_t> bytes) noexcept
{
    g_budgetForTest = bytes;
}

void SetPageLiveLayerForTest(bool always) noexcept
{
    g_liveLayerForTest = always;
}
#endif
} // namespace Detail

using Detail::OutgoingDraw;
using Detail::PageSnapshot;
using Detail::PageTransitionFrame;
using Detail::PageTransitionMode;
using Detail::PageTransitionState;

struct PageTransitionAccess::Impl final
{
    // The control a page paint leaves out, for the length of one paint.
    struct ExcludedScope final
    {
        explicit ExcludedScope(const Control* control) noexcept : previous(Detail::g_pageTransitionExcluded)
        {
            Detail::g_pageTransitionExcluded = control;
        }
        ~ExcludedScope()
        {
            Detail::g_pageTransitionExcluded = previous;
        }
        ExcludedScope(const ExcludedScope&)            = delete;
        ExcludedScope& operator=(const ExcludedScope&) = delete;
        const Control* previous                        = nullptr;
    };

    using PageSnapshotPaint = void (*)(const PageHost& owner, ControlHost& host, const void* context);

    [[nodiscard]] static Detail::FrameSample Sample(const PageTransitionFrame& frame, uint64_t nowUs) noexcept
    {
        return Detail::SampleFrame(frame, nowUs, PageHost::kIncomingOffsetXDip, PageHost::kOutgoingOffsetXDip);
    }

    // W5.4 slice two: the share of the transition's whole duration (its start to the instant its last motion lands) elapsed at
    // nowUs, read from its motions (the debug state's linearProgress and the paint's performance value); it drives no picture.
    [[nodiscard]] static float LinearProgress(const PageTransitionFrame& frame, uint64_t nowUs) noexcept
    {
        const uint64_t span    = frame.endUs - frame.startUs;
        const uint64_t elapsed = nowUs > frame.startUs ? nowUs - frame.startUs : 0u;
        return span == 0u ? 1.0f : (std::min)(1.0f, static_cast<float>(static_cast<double>(elapsed) / static_cast<double>(span)));
    }

    // The instant a transition's frame is drawn at: the host's animation clock, or the frozen progress of the diagnostics seam
    // as a fraction of the transition's whole duration (its start to the instant its last motion lands).
    // The animation clock less the time the transition was held at its start (PageTransitionAccess::HoldForLayers).
    [[nodiscard]] static uint64_t TransitionClockUs(const PageTransitionState& state, uint64_t clockUs) noexcept
    {
        return clockUs > state.heldUs ? clockUs - state.heldUs : 0u;
    }

    [[nodiscard]] static uint64_t NowUs(const PageHost& owner, const ControlHost& host) noexcept
    {
        // W5.9 (round 3): held at its start while a compositor layer is left under the pages, whatever the diagnostics seam asks.
        const PageTransitionState* const transition = owner._transitionState.get();
        if (transition && CompositionLayersAccess::HoldsPage(host, owner)) [[unlikely]]
            return transition->current.startUs;
#if DXUI_ENABLE_DIAGNOSTICS
        if (const PageTransitionState* const state = owner._transitionState.get(); state && state->debugFrozen)
        {
            const PageTransitionFrame& frame = state->current;
            const double span                = static_cast<double>(frame.endUs - frame.startUs);
            const double progress            = static_cast<double>((std::clamp)(state->debugFrozenProgress, 0.0f, 1.0f));
            return frame.startUs + static_cast<uint64_t>(std::llround(span * progress));
        }
#endif
        const uint64_t clockUs = Detail::AnimationClockUs(host.GetAnimationTickMs());
        return transition ? TransitionClockUs(*transition, clockUs) : clockUs;
    }

    // A page painted live under the PageHost's bounds: under PushLayer(parameters, nullptr) while it fades (Direct2D's own pooled
    // layer, no CreateLayer), under an axis-aligned clip once opaque; moved by `offsetDip`; `excluded` left out of it.
    static void PaintLive(ControlHost& host,
                          ID2D1DeviceContext& dc,
                          const D2D1_RECT_F& bounds,
                          const Control& page,
                          float offsetDip,
                          float opacity,
                          const Control* excluded,
                          bool overlay)
    {
        if (! page.IsVisible() || opacity <= 0.0f || &page == excluded)
            return;
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        const bool fades = opacity < 1.0f || Detail::LiveLayerAlways();
        if (fades)
            SurfaceBackdropAccess::PushLayer(
                host,
                dc,
                D2D1::LayerParameters1(
                    bounds, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), opacity, nullptr, D2D1_LAYER_OPTIONS1_NONE),
                nullptr);
        else
            dc.PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto restore = wil::scope_exit([&host, &dc, world, fades]() noexcept
        {
            if (fades)
                SurfaceBackdropAccess::PopLayer(host, dc);
            else
                dc.PopAxisAlignedClip();
            dc.SetTransform(world);
        });
        const ExcludedScope excluding(excluded);
        const D2D1_MATRIX_3X2_F moved = D2D1::Matrix3x2F::Translation(offsetDip, 0.0f) * *D2D1::Matrix3x2F::ReinterpretBaseType(&world);
        Detail::PaintInSubtreeScale(host, dc, moved, [&] { PaintAtRest(host, page, overlay); });
    }

    // A landing transition's frame: the incoming page exactly as PageHost::Paint draws it at rest (no clip, no offset).
    static void PaintAtRest(ControlHost& host, const Control& page, bool overlay)
    {
        if (overlay)
        {
            const PaintExtentAccess::OverlayScope scope(host, page);
            page.PaintOverlay(host);
            return;
        }
        Detail::NotePaintDispatch();
        const PaintExtentAccess::PaintingScope painting(host, page);
        if (! painting.SkipsPaint())
            page.Paint(host);
    }

    // A snapshot drawn at `destDip` (PageHost coordinates) under the bounds' clip (PageTransitionAccess::DrawSnapshot).
    static void DrawSnapshot(ID2D1DeviceContext& dc, ID2D1Bitmap1& bitmap, const D2D1_RECT_F& destDip, float opacity, const D2D1_RECT_F& bounds) noexcept
    {
        PageTransitionAccess::DrawSnapshot(dc, bitmap, destDip, opacity, bounds);
    }
    static void DrawSnapshotBody(ID2D1DeviceContext& dc, ID2D1Bitmap1& bitmap, const D2D1_RECT_F& destDip, float opacity, const D2D1_RECT_F& bounds) noexcept
    {
        if (opacity <= 0.0f)
            return;
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        float dpiX = 96.0f;
        float dpiY = 96.0f;
        dc.GetDpi(&dpiX, &dpiY);
        const float sx          = dpiX / 96.0f;
        const float sy          = dpiY / 96.0f;
        const D2D1_SIZE_U pixel = bitmap.GetPixelSize();
        const bool exact        = Detail::IsTranslation(world) && Detail::NearWhole((destDip.left + world._31) * sx) &&
                                  Detail::NearWhole((destDip.top + world._32) * sy) &&
                                  std::fabs(((destDip.right - destDip.left) * sx) - static_cast<float>(pixel.width)) <= 1.0e-3f &&
                                  std::fabs(((destDip.bottom - destDip.top) * sy) - static_cast<float>(pixel.height)) <= 1.0e-3f;
        dc.PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        dc.DrawBitmap(
            &bitmap, &destDip, (std::min)(opacity, 1.0f), exact ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_INTERPOLATION_MODE_LINEAR, nullptr, nullptr);
        dc.PopAxisAlignedClip();
    }

    // `rect` moved vertically onto whole device pixels under the current world transform.
    [[nodiscard]] static D2D1_RECT_F SnapVertical(ID2D1DeviceContext& dc, D2D1_RECT_F rect) noexcept
    {
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        float dpiX = 96.0f;
        float dpiY = 96.0f;
        dc.GetDpi(&dpiX, &dpiY);
        const float sy = dpiY / 96.0f;
        if (sy <= 0.0f)
            return rect;
        const float devicePx = (rect.top + world._32) * sy;
        const float shift    = (std::round(devicePx) - devicePx) / sy;
        rect.top += shift;
        rect.bottom += shift;
        return rect;
    }

    // The map from rectangle `from` to rectangle `to` (scale, then translation).
    [[nodiscard]] static D2D1::Matrix3x2F MapRect(const D2D1_RECT_F& from, const D2D1_RECT_F& to) noexcept
    {
        const float fromWidth  = from.right - from.left;
        const float fromHeight = from.bottom - from.top;
        const float sx         = fromWidth > 0.0f ? (to.right - to.left) / fromWidth : 1.0f;
        const float sy         = fromHeight > 0.0f ? (to.bottom - to.top) / fromHeight : 1.0f;
        return D2D1::Matrix3x2F::Translation(-from.left, -from.top) * D2D1::Matrix3x2F::Scale(sx, sy) * D2D1::Matrix3x2F::Translation(to.left, to.top);
    }

    // A connected element's live paint (the target's; the source's when it has no snapshot) mapped from its laid-out rectangle
    // `from` (PageHost coordinates) to the moving rectangle, at opacity `fade`: a paint-time transform and opacity of the
    // PageHost's own, under which the element's own render effects (pushed by its painting scope) compose unchanged.
    static void PaintElementAt(ControlHost& host,
                               ID2D1DeviceContext& dc,
                               const D2D1_RECT_F& bounds,
                               const Control& target,
                               const D2D1_POINT_2F& parentOffset,
                               const D2D1_RECT_F& from,
                               const D2D1_RECT_F& rect,
                               float fade)
    {
        if (fade <= 0.0f || ! target.IsVisible())
            return;
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        const bool fades = fade < 1.0f;
        if (fades)
            SurfaceBackdropAccess::PushLayer(
                host,
                dc,
                D2D1::LayerParameters1(
                    bounds, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), fade, nullptr, D2D1_LAYER_OPTIONS1_NONE),
                nullptr);
        else
            dc.PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const auto restore            = wil::scope_exit([&host, &dc, world, fades]() noexcept
        {
            if (fades)
                SurfaceBackdropAccess::PopLayer(host, dc);
            else
                dc.PopAxisAlignedClip();
            dc.SetTransform(world);
        });
        const D2D1::Matrix3x2F parent = D2D1::Matrix3x2F::Translation(parentOffset.x, parentOffset.y);
        dc.SetTransform(parent * MapRect(from, rect) * *D2D1::Matrix3x2F::ReinterpretBaseType(&world));
        Detail::NotePaintDispatch();
        const PaintExtentAccess::PaintingScope painting(host, target);
        if (! painting.SkipsPaint())
            target.Paint(host);
    }

    // One frame of `frame` at nowUs: the outgoing page (its snapshot, or live), the incoming page live, then the connected element
    // (the source snapshot fading out, the target's live paint fading in, both at the moving rectangle). False when a paint
    // retired the PageHost or the paint tree.
    [[nodiscard]] static bool PaintFrame(const PageHost& owner,
                                         ControlHost& host,
                                         ID2D1DeviceContext& dc,
                                         const PageTransitionFrame& frame,
                                         uint64_t nowUs,
                                         const Control* outgoingLive,
                                         const Control* incoming,
                                         bool overlay,
                                         const std::weak_ptr<int>& ownerLifetime)
    {
        const Detail::FrameSample sample = Sample(frame, nowUs);
        const D2D1_RECT_F bounds         = owner.GetBounds();
        const bool sourceShown           = sample.flight && frame.sourceShot.bitmap;
        const Control* const target      = sample.flight && ! frame.targetLifetime.expired() ? frame.target : nullptr;
        // The source is left out of a live outgoing page while it flies (from its snapshot, or live without one).
        const Control* const source = sample.flight && ! frame.sourceLifetime.expired() ? frame.source : nullptr;
        const auto alive            = [&]() noexcept { return ! ownerLifetime.expired() && PaintTreeAccess::IsCurrent(host); };

        if (frame.outgoing == OutgoingDraw::Snapshot && frame.outgoingShot.bitmap)
        {
            if (! overlay)
            {
                const float shift = frame.carried ? sample.outgoingOffset - frame.carryOriginDip : sample.outgoingOffset;
                D2D1_RECT_F dest  = frame.outgoingShot.rectDip;
                dest.left += shift;
                dest.right += shift;
                Detail::NoteMotionOffsetPaint(sample.outgoingOffset != 0.0f && sample.outgoingOpacity > 0.0f);
                DrawSnapshot(dc, *frame.outgoingShot.bitmap, dest, sample.outgoingOpacity, bounds);
            }
        }
        else if (outgoingLive)
        {
            Detail::NoteMotionOffsetPaint(! overlay && sample.outgoingOffset != 0.0f && sample.outgoingOpacity > 0.0f);
            PaintLive(host, dc, bounds, *outgoingLive, sample.outgoingOffset, sample.outgoingOpacity, source, overlay);
            if (! alive())
                return false;
        }
        if (incoming)
        {
            Detail::NoteMotionOffsetPaint(! overlay && sample.incomingOffset != 0.0f && sample.incomingOpacity > 0.0f);
            PaintLive(host, dc, bounds, *incoming, sample.incomingOffset, sample.incomingOpacity, target, overlay);
            if (! alive())
                return false;
        }
        if (overlay || ! sample.flight)
            return true;

        Debug::Perf::Scope connectedPaintPerf(L"dxui.animation.connected_overlay.paint");
        connectedPaintPerf.SetValue0(static_cast<uint64_t>((std::clamp)(sample.flightProgress, 0.0f, 2.0f) * 1000.0f));
        const D2D1_RECT_F rect = sample.rect;
        const D2D1_RECT_F& own = frame.targetRect; // where the element rests: away from it only where its two places differ
        Detail::NoteMotionOffsetPaint(sample.flightProgress != 1.0f &&
                                      (rect.left != own.left || rect.top != own.top || rect.right != own.right || rect.bottom != own.bottom));
        if (sourceShown && sample.fade < 1.0f)
        {
            // The snapshot's pixels (whole device pixels around the source) mapped as the source rectangle is, then moved onto
            // whole device pixels vertically: at the start exactly where they were made, the identity of the first frame.
            const D2D1_RECT_F shot          = frame.sourceShot.rectDip;
            const D2D1::Matrix3x2F map      = MapRect(frame.sourceRect, rect);
            const D2D1_POINT_2F topLeft     = map.TransformPoint(D2D1::Point2F(shot.left, shot.top));
            const D2D1_POINT_2F bottomRight = map.TransformPoint(D2D1::Point2F(shot.right, shot.bottom));
            const D2D1_RECT_F dest          = SnapVertical(dc, D2D1::RectF(topLeft.x, topLeft.y, bottomRight.x, bottomRight.y));
            DrawSnapshot(dc, *frame.sourceShot.bitmap, dest, 1.0f - sample.fade, bounds);
        }
        else if (source && outgoingLive && sample.fade < 1.0f)
        {
            // No snapshot of the source (ClearType text, a transform, the budget): its live paint flies instead.
            PaintElementAt(host, dc, bounds, *source, frame.sourceParentOffset, frame.sourceRect, rect, 1.0f - sample.fade);
            if (! alive())
                return false;
        }
        if (target)
        {
            PaintElementAt(host, dc, bounds, *target, frame.targetParentOffset, frame.targetRect, rect, sample.fade);
            if (! alive())
                return false;
        }
        return true;
    }

    // The snapshot's first device pixel, at or before `px`, chosen so that the snapshot's paint sees the same coordinates as the
    // frame's up to a whole DIP: the snapshot is drawn under the frame's world transform followed by a translation of
    // -px / scale DIPs. A fractional DIP translation changes the rounding of every coordinate the paint computes (a text
    // layout's origin, the baseline Direct2D snaps to a whole pixel), which at a fractional scale (144 DPI) moves glyphs by a
    // pixel; a whole one keeps them exact. Pixels that are whole DIPs come every 3 at 150 %, every 5 at 125 %; at a scale
    // without one nearby, the nearest pixel whose quotient at least round-trips.
    [[nodiscard]] static float ExactOrigin(float worldOffsetDip, float scale, float px) noexcept
    {
        for (float candidate = px; candidate > px - 32.0f; candidate -= 1.0f)
        {
            const float dip = candidate / scale;
            if (dip == std::round(dip) && dip * scale == candidate)
                return candidate;
        }
        for (float candidate = px; candidate > px - 32.0f; candidate -= 1.0f)
            if ((worldOffsetDip - (candidate / scale)) * scale == (worldOffsetDip * scale) - candidate)
                return candidate;
        return px;
    }

    // Renders `paint` into a new bitmap that covers `rectDip` (PageHost coordinates) at the frame's device scale and sub-pixel
    // phase, on the PageHost's own context (no clip or layer of the frame applies to it), premultiplied over transparent.
    // ClearType text is drawn grayscale there, as Direct2D draws it inside any layer (and so in the live paint of a fading
    // page, and in every transition frame before W5.6). With `reduceToFit` (the composite of a retarget, which must always be
    // made), a picture over the budget is made at the largest scale that fits instead of not at all. False, and nothing made,
    // when it cannot be drawn: a transform that is not a translation, more bytes than the budget leaves (unless reduced), a
    // context or bitmap that cannot be made, or a paint that retired the PageHost.
    [[nodiscard]] static bool MakeSnapshot(const PageHost& owner,
                                           ControlHost& host,
                                           ID2D1DeviceContext& dc,
                                           PageTransitionState& state,
                                           const D2D1_RECT_F& rectDip,
                                           uint64_t heldBytes,
                                           PageSnapshotPaint paint,
                                           const void* context,
                                           PageSnapshot& out,
                                           bool clipToRect,
                                           bool reduceToFit = false)
    {
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        struct Forward final
        {
            const PageHost* owner   = nullptr;
            PageSnapshotPaint paint = nullptr;
            const void* context     = nullptr;
        };
        const Forward forward{&owner, paint, context};
        return PageTransitionAccess::RenderSnapshot(owner,
                                                    host,
                                                    dc,
                                                    world,
                                                    state.context,
                                                    rectDip,
                                                    heldBytes,
                                                    Detail::SnapshotBudget(),
                                                    [](ControlHost& paintHost, const void* packed)
        {
            const auto& unpacked = *static_cast<const Forward*>(packed);
            unpacked.paint(*unpacked.owner, paintHost, unpacked.context);
        },
                                                    &forward,
                                                    out,
                                                    clipToRect,
                                                    reduceToFit);
    }
    static bool RenderSnapshotBody(const Control& owner,
                                   ControlHost& host,
                                   ID2D1DeviceContext& dc,
                                   const D2D1_MATRIX_3X2_F& world,
                                   wil::com_ptr_nothrow<ID2D1DeviceContext>& snapshotContextSlot,
                                   const D2D1_RECT_F& rectDip,
                                   uint64_t heldBytes,
                                   uint64_t budget,
                                   PageTransitionAccess::SnapshotPaint paint,
                                   const void* context,
                                   PageSnapshot& out,
                                   bool clipToRect,
                                   bool reduceToFit)
    {
        if (! Detail::IsTranslation(world))
            return false;
        float dpiX = 96.0f;
        float dpiY = 96.0f;
        dc.GetDpi(&dpiX, &dpiY);
        if (heldBytes >= budget)
            return false;
        float scale = 1.0f;
        float sx    = dpiX / 96.0f;
        float sy    = dpiY / 96.0f;
        float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
        uint64_t bytes = 0u;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            sx     = scale * dpiX / 96.0f;
            sy     = scale * dpiY / 96.0f;
            left   = ExactOrigin(world._31, sx, std::floor((rectDip.left + world._31) * sx));
            top    = ExactOrigin(world._32, sy, std::floor((rectDip.top + world._32) * sy));
            right  = std::ceil((rectDip.right + world._31) * sx);
            bottom = std::ceil((rectDip.bottom + world._32) * sy);
            if (! std::isfinite(left) || ! std::isfinite(top) || ! std::isfinite(right) || ! std::isfinite(bottom) || right <= left || bottom <= top)
                return false;
            bytes = static_cast<uint64_t>(right - left) * static_cast<uint64_t>(bottom - top) * 4u;
            if (heldBytes + bytes <= budget && right - left <= 16384.0f && bottom - top <= 16384.0f)
                break;
            if (! reduceToFit)
                return false;
            // The largest scale whose picture fits what the budget leaves (the rounding of its edges taken off on the next try).
            const double fit = std::sqrt(static_cast<double>(budget - heldBytes) / static_cast<double>(bytes)) * 0.995;
            scale *= static_cast<float>((std::min)(fit, 16384.0 / static_cast<double>((std::max)(right - left, bottom - top))));
            bytes = 0u;
        }
        if (bytes == 0u)
            return false;
        dpiX *= scale;
        dpiY *= scale;
        const auto widthPx  = static_cast<UINT32>(right - left);
        const auto heightPx = static_cast<UINT32>(bottom - top);

        wil::com_ptr_nothrow<ID2D1Device> device;
        dc.GetDevice(device.put());
        if (! device)
            return false;
        if (snapshotContextSlot)
        {
            wil::com_ptr_nothrow<ID2D1Device> own;
            snapshotContextSlot->GetDevice(own.put());
            if (own.get() != device.get())
                snapshotContextSlot.reset();
        }
        if (! snapshotContextSlot && FAILED(CountedCreateDeviceContext(device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, snapshotContextSlot.put())))
        {
            snapshotContextSlot.reset();
            return false;
        }
        // Held here: a paint below may retire the owner and the slot.
        wil::com_ptr_nothrow<ID2D1DeviceContext> snapshotContext = snapshotContextSlot;
        const D2D1_BITMAP_PROPERTIES1 properties =
            D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
        wil::com_ptr_nothrow<ID2D1Bitmap1> bitmap;
        if (FAILED(CountedCreateBitmap(snapshotContext, D2D1::SizeU(widthPx, heightPx), nullptr, 0u, &properties, bitmap.put())) || ! bitmap)
            return false;

        ID2D1DeviceContext& target = *snapshotContext;
        target.SetTarget(bitmap.get());
        target.SetDpi(dpiX, dpiY);
        target.SetUnitMode(dc.GetUnitMode());
        target.SetAntialiasMode(dc.GetAntialiasMode());
        const D2D1_TEXT_ANTIALIAS_MODE textMode = dc.GetTextAntialiasMode();
        target.SetTextAntialiasMode(textMode == D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : textMode);
        target.SetPrimitiveBlend(dc.GetPrimitiveBlend());
        wil::com_ptr_nothrow<IDWriteRenderingParams> rendering;
        dc.GetTextRenderingParams(rendering.put());
        target.SetTextRenderingParams(rendering.get());
        // Point 6: the draw ends, its clip is popped and the target released on every path, an exception from a paint included
        // (the host's own context is put back first, by the inner guard).
        HRESULT drawn   = E_FAIL;
        bool clipPushed = false;
        target.BeginDraw();
        auto endDraw = wil::scope_exit([&]() noexcept
        {
            if (clipPushed)
                target.PopAxisAlignedClip();
            drawn = target.EndDraw();
            target.SetTarget(nullptr);
            target.SetTextRenderingParams(nullptr);
        });
        target.Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        target.SetTransform(*D2D1::Matrix3x2F::ReinterpretBaseType(&world) * D2D1::Matrix3x2F::Translation(-left / sx, -top / sy));
        // A page is clipped to the PageHost's bounds, as its live paint is; an element is not clipped at its own rectangle (its
        // live paint is not: a clip there would take its antialiased edges' coverage a second time), only by the bitmap.
        if (clipToRect)
        {
            target.PushAxisAlignedClip(rectDip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            clipPushed = true;
        }
        const std::weak_ptr<int> ownerLifetime = AssignAccess::Lifetime(owner);
        {
            wil::com_ptr_nothrow<ID2D1DeviceContext> swapped = snapshotContext;
            bool clipBounded                                 = false;
            PageHost::SwapHostPaintContext(host, swapped, clipBounded);
            const auto swapBack = wil::scope_exit([&]() noexcept { PageHost::SwapHostPaintContext(host, swapped, clipBounded); });
            // W5.13 round 4a: the snapshot's context is at the surface's DPI with a world in DIPs, so a page painted live into it
            // takes Detail::PaintInSubtreeScale's plain path. The transition's scope belongs to the host's own context: taking it
            // up and back here (a reset, then an emplace that finds the snapshot's context and suspends nothing) left that
            // context at device scale while the transition went on as if at the surface's DPI, and the frame that made the
            // snapshots drew its live page that much too large. A PageHost painted inside the snapshot sets its own scope.
            std::optional<PaintExtentAccess::HostScaleScope>* const transitionScope = std::exchange(Detail::t_transitionHostScale, nullptr);
            const auto restoreScope = wil::scope_exit([transitionScope]() noexcept { Detail::t_transitionHostScale = transitionScope; });
            paint(host, context);
        }
        endDraw.reset();
        if (FAILED(drawn) || ownerLifetime.expired() || ! PaintTreeAccess::IsCurrent(host))
            return false;
        out.bitmap  = std::move(bitmap);
        out.rectDip = D2D1::RectF((left / sx) - world._31, (top / sy) - world._32, (right / sx) - world._31, (bottom / sy) - world._32);
        Detail::Work().memory.pageSnapshotBytes += bytes;
        return true;
    }

    struct PagePaint final
    {
        const Control* page     = nullptr;
        const Control* excluded = nullptr;
    };
    static void PaintPageForSnapshot(const PageHost& owner, ControlHost& host, const void* context)
    {
        const auto& paint                      = *static_cast<const PagePaint*>(context);
        const std::weak_ptr<int> ownerLifetime = owner.GetLifetimeToken();
        const D2D1_RECT_F bounds               = owner.GetBounds();
        PaintLive(host, *host.GetDeviceContext(), bounds, *paint.page, 0.0f, 1.0f, paint.excluded, false);
        if (! ownerLifetime.expired() && PaintTreeAccess::IsCurrent(host))
            PaintLive(host, *host.GetDeviceContext(), bounds, *paint.page, 0.0f, 1.0f, paint.excluded, true);
    }

    struct ElementPaint final
    {
        const Control* element = nullptr;
        D2D1_POINT_2F parentOffset{};
    };
    static void PaintElementForSnapshot(const PageHost& /*owner*/, ControlHost& host, const void* context)
    {
        const auto& paint      = *static_cast<const ElementPaint*>(context);
        ID2D1DeviceContext& dc = *host.GetDeviceContext();
        D2D1_MATRIX_3X2_F world{};
        dc.GetTransform(&world);
        const auto restore = wil::scope_exit([&dc, world]() noexcept { dc.SetTransform(world); });
        dc.SetTransform(D2D1::Matrix3x2F::Translation(paint.parentOffset.x, paint.parentOffset.y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&world));
        Detail::NotePaintDispatch();
        const PaintExtentAccess::PaintingScope painting(host, *paint.element);
        if (! painting.SkipsPaint())
            paint.element->Paint(host);
    }

    struct CompositePaint final
    {
        const PageTransitionFrame* frame = nullptr;
        const Control* incoming          = nullptr;
        const Control* outgoingLive      = nullptr; // the interrupted transition's outgoing page when it was painted live
        uint64_t nowUs                   = 0u;
    };
    static void PaintCompositeForSnapshot(const PageHost& owner, ControlHost& host, const void* context)
    {
        const auto& paint                      = *static_cast<const CompositePaint*>(context);
        const std::weak_ptr<int> ownerLifetime = owner.GetLifetimeToken();
        const Control* const outgoingLive      = paint.frame->outgoing == OutgoingDraw::Snapshot ? nullptr : paint.outgoingLive;
        if (PaintFrame(owner, host, *host.GetDeviceContext(), *paint.frame, paint.nowUs, outgoingLive, paint.incoming, false, ownerLifetime))
            static_cast<void>(PaintFrame(owner, host, *host.GetDeviceContext(), *paint.frame, paint.nowUs, outgoingLive, paint.incoming, true, ownerLifetime));
    }

    // The transition's first painted frame decides how its outgoing page is drawn and makes its snapshots: the connected source
    // first (a source that cannot be snapshotted flies from its live paint), then the outgoing page without it, or, after a
    // retarget, the interrupted transition as it shows now (the composite). Never in a verifier's reference paint.
    static void EnsureSnapshots(const PageHost& owner, ControlHost& host, ID2D1DeviceContext& dc, PageTransitionState& state, uint64_t nowUs)
    {
        PageTransitionFrame& frame = state.current;
        if (frame.outgoing != OutgoingDraw::Pending)
            return;
#if DXUI_ENABLE_DIAGNOSTICS
        if (Detail::g_paintVerificationActive)
            return;
#endif
        const std::weak_ptr<int> ownerLifetime = owner.GetLifetimeToken();
        float dpiX                             = 96.0f;
        float dpiY                             = 96.0f;
        dc.GetDpi(&dpiX, &dpiY);
        const D2D1_RECT_F bounds      = owner.GetBounds();
        state.snapshotDpi             = dpiX;
        state.snapshotBoundsSize      = D2D1::SizeF(bounds.right - bounds.left, bounds.bottom - bounds.top);
        const Control* const outgoing = owner._outgoingPage.get();

        if (state.compositePending)
        {
            // Rule 6 (the conductor's decision 3): a composite of what is shown is always made, at a reduced scale when the
            // full-size picture would not fit the budget, so nothing visible disappears. The interrupted transition's outgoing
            // page, when it was painted live, was kept for it (PageHost::_retiredPage). Review 5: the interrupted transition's
            // snapshots, which the composite is drawn from, are not counted against it (counting them would shrink or refuse
            // the composite of any page over half the budget): this paint peaks at up to twice the budget, as the contract says.
            const PageTransitionFrame& previous = state.previous;
            const Detail::FrameSample shown     = Sample(previous, nowUs);
            const CompositePaint paint{&previous, outgoing, owner._retiredPage.get(), nowUs};
            const bool made = MakeSnapshot(owner, host, dc, state, bounds, 0u, &PaintCompositeForSnapshot, &paint, frame.outgoingShot, true, true);
            if (ownerLifetime.expired())
                return;
            frame.carryOriginDip   = shown.incomingOffset;
            frame.carryOpacity     = shown.incomingOpacity;
            frame.outgoing         = made ? OutgoingDraw::Snapshot : OutgoingDraw::Live;
            state.previous         = PageTransitionFrame{};
            state.compositePending = false;
            if (! made)
            {
                // No composite can be drawn (a transform that is not a translation, no bitmap): the transition lands at once
                // rather than show a part of what it showed.
                state.landRequested = true;
                host.RequestAnimation(owner);
            }
            return;
        }

        if (frame.hasFlight && frame.source && ! frame.sourceLifetime.expired())
        {
            // The source's picture covers what its paint reaches beyond its bounds (a shadow, a focus ring), when that is finite.
            const ElementPaint paint{frame.source, frame.sourceParentOffset};
            D2D1_RECT_F covered = frame.sourceRect;
            D2D1_RECT_F extent{};
            if (PaintExtentAccess::OwnExtent(host, *frame.source, extent) &&
                extent.right - extent.left <= frame.sourceRect.right - frame.sourceRect.left + 128.0f &&
                extent.bottom - extent.top <= frame.sourceRect.bottom - frame.sourceRect.top + 128.0f)
                covered = D2D1::RectF(extent.left + frame.sourceParentOffset.x,
                                      extent.top + frame.sourceParentOffset.y,
                                      extent.right + frame.sourceParentOffset.x,
                                      extent.bottom + frame.sourceParentOffset.y);
            // Review 7: what a viewport or clip cuts in the live paint (a focus ring at the viewport's edge) is cut in the picture
            // too, by the same clip; the source's bounds lie inside it (it flies only then).
            const D2D1_RECT_F clip = frame.sourceClip;
            const bool cut         = covered.left < clip.left || covered.top < clip.top || covered.right > clip.right || covered.bottom > clip.bottom;
            if (cut)
                covered = D2D1::RectF((std::max)(covered.left, clip.left),
                                      (std::max)(covered.top, clip.top),
                                      (std::min)(covered.right, clip.right),
                                      (std::min)(covered.bottom, clip.bottom));
            if (! MakeSnapshot(owner, host, dc, state, covered, 0u, &PaintElementForSnapshot, &paint, frame.sourceShot, cut))
                frame.sourceShot = PageSnapshot{};
            if (ownerLifetime.expired())
                return;
        }
        // No picture of the source: it flies from its live paint, so the outgoing page it belongs to is painted live too.
        const bool sourceLive = frame.hasFlight && ! frame.sourceShot.bitmap;
        bool made             = false;
        if (outgoing && outgoing->IsVisible() && ! sourceLive)
        {
            const PagePaint paint{outgoing, frame.hasFlight ? frame.source : nullptr};
            made = MakeSnapshot(owner, host, dc, state, bounds, frame.sourceShot.Bytes(), &PaintPageForSnapshot, &paint, frame.outgoingShot, true);
            if (ownerLifetime.expired())
                return;
        }
        frame.outgoing = made ? OutgoingDraw::Snapshot : OutgoingDraw::Live;
    }

    // The connected rectangles read from the laid-out controls, after the frame's layout has run (SetPage runs before the incoming
    // page's layout: a layout container arranges its children at the next preparation). The source is read at the transition's
    // first painted frame, its picture made then; the target at every frame, so a target that moves during the flight (without a
    // size change of the PageHost) is followed and the flight lands where the target is drawn at rest.
    static void FollowConnectedRectangles(const PageHost& owner, PageTransitionFrame& frame) noexcept
    {
        if (! frame.hasFlight)
            return;
        const auto place =
            [](const Control* element, const std::weak_ptr<int>& lifetime, const Control* page, D2D1_POINT_2F& offset, D2D1_RECT_F& rect) noexcept
        {
            D2D1_POINT_2F parentOffset{};
            if (! element || lifetime.expired() || ! page || ! Detail::ParentOffsetToPage(*element, *page, parentOffset))
                return;
            const D2D1_RECT_F bounds = element->GetBounds();
            offset                   = parentOffset;
            rect = D2D1::RectF(bounds.left + parentOffset.x, bounds.top + parentOffset.y, bounds.right + parentOffset.x, bounds.bottom + parentOffset.y);
        };
        if (frame.outgoing == OutgoingDraw::Pending)
        {
            // F3: the element flies only when both ends are drawn whole and opaque in their pages at the first painted frame;
            // otherwise the page transition runs without it (and ends with the pages' own motion).
            const Control* const outgoing = owner._outgoingPage.get();
            const Control* const incoming = owner._currentPage.get();
            const ControlHost* const host = owner.GetHost();
            D2D1_RECT_F sourceClip{};
            if (! host || ! frame.source || frame.sourceLifetime.expired() || ! outgoing ||
                ! Detail::FullyVisibleInPage(*host, *frame.source, *outgoing, &sourceClip) || ! frame.target || frame.targetLifetime.expired() || ! incoming ||
                ! Detail::FullyVisibleInPage(*host, *frame.target, *incoming))
            {
                frame.hasFlight = false;
                frame.source    = nullptr;
                frame.target    = nullptr;
                frame.endUs     = (std::max)({frame.startUs, frame.pageSettleUs, frame.carrySettleUs});
                return;
            }
            place(frame.source, frame.sourceLifetime, outgoing, frame.sourceParentOffset, frame.sourceRect);
            frame.sourceClip = D2D1::RectF(sourceClip.left + frame.sourceParentOffset.x,
                                           sourceClip.top + frame.sourceParentOffset.y,
                                           sourceClip.right + frame.sourceParentOffset.x,
                                           sourceClip.bottom + frame.sourceParentOffset.y);
        }
        place(frame.target, frame.targetLifetime, owner._currentPage.get(), frame.targetParentOffset, frame.targetRect);
    }

    // Whether the snapshots no longer match what the frame would draw: the PageHost's size or the DPI changed, or the host's
    // device is not the one they were made on.
    [[nodiscard]] static bool SnapshotsStale(const PageTransitionState& state, ID2D1DeviceContext& dc, const D2D1_RECT_F& bounds) noexcept
    {
        const PageTransitionFrame& frame = state.current;
        if (! frame.outgoingShot.bitmap && ! frame.sourceShot.bitmap)
            return false;
        float dpiX = 96.0f;
        float dpiY = 96.0f;
        dc.GetDpi(&dpiX, &dpiY);
        if (dpiX != state.snapshotDpi || bounds.right - bounds.left != state.snapshotBoundsSize.width ||
            bounds.bottom - bounds.top != state.snapshotBoundsSize.height)
            return true;
        wil::com_ptr_nothrow<ID2D1Device> device;
        wil::com_ptr_nothrow<ID2D1Device> own;
        dc.GetDevice(device.put());
        if (state.context)
            state.context->GetDevice(own.put());
        return device.get() != own.get();
    }
};

using Impl = PageTransitionAccess::Impl;

bool PageTransitionAccess::RenderSnapshot(const Control& owner,
                                          ControlHost& host,
                                          ID2D1DeviceContext& dc,
                                          const D2D1_MATRIX_3X2_F& world,
                                          wil::com_ptr_nothrow<ID2D1DeviceContext>& context,
                                          const D2D1_RECT_F& rectDip,
                                          uint64_t heldBytes,
                                          uint64_t budget,
                                          SnapshotPaint paint,
                                          const void* paintContext,
                                          PageSnapshot& out,
                                          bool clipToRect,
                                          bool reduceToFit)
{
    return Impl::RenderSnapshotBody(owner, host, dc, world, context, rectDip, heldBytes, budget, paint, paintContext, out, clipToRect, reduceToFit);
}

void PageTransitionAccess::DrawSnapshot(
    ID2D1DeviceContext& dc, ID2D1Bitmap1& bitmap, const D2D1_RECT_F& destDip, float opacity, const D2D1_RECT_F& clip) noexcept
{
    Impl::DrawSnapshotBody(dc, bitmap, destDip, opacity, clip);
}

bool PageTransitionAccess::IsNotShown(const ControlHost& host, const Control& control) noexcept
{
    // The control's own visibility is read apart: the walk of its ancestors leaves a root out.
    return ! control.IsVisible() || ! host.IsControlTickable(control) || host._embeddedViewHiddenOrEmpty || host.IsNativeWindowNotShown();
}

uint64_t PageTransitionAccess::SnapshotBytes(const PageHost& pageHost) noexcept
{
    const PageTransitionState* const state = pageHost._transitionState.get();
    if (! state)
        return 0u;
    return state->current.outgoingShot.Bytes() + state->current.sourceShot.Bytes() + state->previous.outgoingShot.Bytes() + state->previous.sourceShot.Bytes();
}

uint32_t PageTransitionAccess::SnapshotCount(const PageHost& pageHost) noexcept
{
    const PageTransitionState* const state = pageHost._transitionState.get();
    if (! state)
        return 0u;
    const auto held = [](const PageSnapshot& shot) noexcept { return shot.bitmap ? 1u : 0u; };
    return held(state->current.outgoingShot) + held(state->current.sourceShot) + held(state->previous.outgoingShot) + held(state->previous.sourceShot);
}

bool PageTransitionAccess::HoldsContext(const PageHost& pageHost) noexcept
{
    return pageHost._transitionState && pageHost._transitionState->context;
}

bool PageTransitionAccess::OutgoingFromSnapshot(const PageHost& pageHost) noexcept
{
    return pageHost._transitionState && pageHost._transitionState->active && pageHost._transitionState->current.outgoing == OutgoingDraw::Snapshot;
}

bool PageTransitionAccess::ProgressFrozen(const PageHost& pageHost) noexcept
{
    return pageHost._transitionState && pageHost._transitionState->active && pageHost._transitionState->debugFrozen;
}

bool PageTransitionAccess::EndsUnderTheme(const PageHost& pageHost, const ControlHost& host) noexcept
{
    const PageTransitionState* const state = pageHost._transitionState.get();
    if (! state || ! state->active)
        return false;
    const PageTransitionMode mode = Detail::ResolvePageTransitionMode(host);
    return mode == PageTransitionMode::Remove || (mode == PageTransitionMode::Reduce && state->current.mode == PageTransitionMode::Full);
}

bool PageTransitionAccess::EndsAtPageChange(const PageHost& pageHost, const ControlHost& host) noexcept
{
    return EndsUnderTheme(pageHost, host) && (pageHost.TransitionPainted() || pageHost._transitionState->compositePending);
}

PageTransitionAccess::LayerHold PageTransitionAccess::HoldForLayers(PageHost& pageHost, const ControlHost& host, uint64_t clockUs) noexcept
{
    PageTransitionState* const state = pageHost._transitionState.get();
    if (! state || ! state->active)
        return LayerHold::None;
    const bool hold = CompositionLayersAccess::HoldsPage(host, pageHost);
    if (! hold && ! state->held)
        return LayerHold::None;
    // Held, or released at this tick: the transition's clock is its start now, and moves on from here.
    const uint64_t startUs = state->current.startUs;
    state->heldUs          = clockUs > startUs ? clockUs - startUs : 0u;
    state->lastTickUs      = startUs;
    state->held            = hold;
    return hold ? LayerHold::Held : LayerHold::Released;
}

namespace
{
enum class UnseenPictureHolder : uint8_t
{
    PageHost,
    TabControl,
    PanelGlide,
    Tree,
};
struct UnseenPicture final
{
    Control* control = nullptr;
    std::weak_ptr<int> lifetime;
    UnseenPictureHolder holder = UnseenPictureHolder::PageHost;
};
// The walk calls nothing but the tree's own accessors: it reads which controls hold a picture.
void FindUnseenPictures(Control& control, std::vector<UnseenPicture>& found)
{
    const auto add = [&](UnseenPictureHolder holder) { found.push_back(UnseenPicture{&control, GetControlLifetimeToken(control), holder}); };
    if (const auto* const pageHost = dynamic_cast<const PageHost*>(&control))
    {
        if (PageTransitionAccess::SnapshotBytes(*pageHost) != 0u || PageTransitionAccess::HoldsContext(*pageHost))
            add(UnseenPictureHolder::PageHost);
    }
    else if (const auto* const tree = dynamic_cast<const Tree*>(&control))
    {
        if (TreeTransitionAccess::GhostBytes(*tree) != 0u)
            add(UnseenPictureHolder::Tree);
    }
    else if (const auto* const panel = dynamic_cast<const Panel*>(&control))
    {
        if (const auto* const tabs = dynamic_cast<const TabControl*>(panel);
            tabs && (PageTransitionAccess::TabPagePictureBytes(*tabs) != 0u || PageTransitionAccess::TabLiftedPictureBytes(*tabs) != 0u))
            add(UnseenPictureHolder::TabControl);
        if (PaintExtentAccess::LayoutGlidePictureBytes(*panel) != 0u)
            add(UnseenPictureHolder::PanelGlide);
    }
    for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count; ++index)
        if (Control* const child = control.GetLogicalChild(index))
            FindUnseenPictures(*child, found);
    // The content of a collapsed Expander is no logical child, and it is painted until the collapse lands.
    if (auto* const expander = dynamic_cast<Expander*>(&control); expander && ! expander->IsExpanded())
        if (Control* const content = expander->GetContent(); content && content->IsVisible())
            FindUnseenPictures(*content, found);
}
} // namespace

void PageTransitionAccess::LandUnseenPictures(ControlHost& host)
{
    Control* const root = host.GetRoot();
    if (! root)
        return;
    // The list allocates only when a motion holds a picture; the callers do not throw, so a failed allocation is fatal here,
    // at its site (Core_FailureHandling.md).
    std::vector<UnseenPicture> found;
    try
    {
        FindUnseenPictures(*root, found);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    for (const UnseenPicture& picture : found)
    {
        // A landing before this one may have run application code: a control it destroyed or moved to another host (or a host
        // it destroyed, which detached its tree first) is not landed, and a host that lost its root lands nothing more.
        if (picture.lifetime.expired() || AssignAccess::Host(*picture.control) != &host)
            continue;
        if (! host.GetRoot())
            return;
        switch (picture.holder)
        {
            case UnseenPictureHolder::PageHost:
            {
                auto& pageHost = static_cast<PageHost&>(*picture.control);
                if (pageHost.HasActiveTransition())
                    static_cast<void>(pageHost.FinishTransition()); // detaches the page that left: application code
                else
                    pageHost.ReleaseTransitionSnapshots();
                break;
            }
            case UnseenPictureHolder::TabControl: LandTabPageFade(static_cast<TabControl&>(*picture.control)); break;
            case UnseenPictureHolder::PanelGlide: PaintExtentAccess::LandLayoutGlide(static_cast<Panel&>(*picture.control), true); break;
            case UnseenPictureHolder::Tree: static_cast<Tree&>(*picture.control).ClearTreeExpansionAnimation(); break;
        }
    }
}

void PageHost::SwapHostPaintContext(ControlHost& host, wil::com_ptr_nothrow<ID2D1DeviceContext>& context, bool& clipBounded) noexcept
{
    std::swap(host._d2dContext, context);
    std::swap(host._paintClipBounded, clipBounded);
}

bool PageHost::TransitionPainted() const noexcept
{
    return _transitionState && _transitionState->current.outgoing != OutgoingDraw::Pending;
}

bool PageHost::RetiredPageReleasable() const noexcept
{
    return _retiredPage && (! _transitionState || ! _transitionState->compositePending || _transitionState->landRequested);
}

bool PageHost::ReleaseRetiredPage() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    auto retired                           = std::move(_retiredPage);
    if (retired)
    {
        retired->_parent = nullptr; // the page outlives a PageHost its leaving destroys
        {
            Detail::PageInHand retiredInHand(*this, retired.get()); // a child's detach may take the PageHost out
            retired->PropagateHost(nullptr);
        }
        retired.reset(); // its destructor is application code: before the answer is read
    }
    return ! ownerLifetime.expired();
}

void PageHost::StartTransitionMotion(ControlHost& host, const Control* source, const Control* target, bool retarget, bool replaceIncoming)
{
    if (! _transitionState)
        _transitionState.reset(new PageTransitionState{});
    PageTransitionState& state = *_transitionState;
    state.active               = true;
    state.debugFrozen          = false;
    state.debugFrozenProgress  = 1.0f;
    state.heldUs               = 0u; // W5.9 (round 3): a new start, on the animation clock as it is
    state.held                 = false;
    const uint64_t nowUs       = Detail::AnimationClockUs(host.GetAnimationTickMs());
    const MotionPolicy policy{false};
    PageTransitionFrame next{};
    next.mode = Detail::ResolvePageTransitionMode(host);
    if (replaceIncoming)
    {
        // Nothing of the replaced incoming page was drawn: the outgoing picture stays what it was.
        next.carried        = state.current.carried;
        next.carry          = state.current.carry;
        next.carrySettleUs  = state.current.carrySettleUs;
        next.carryOriginDip = state.current.carryOriginDip;
        next.carryOpacity   = state.current.carryOpacity;
    }
    else if (retarget)
    {
        // What the interrupted transition shows becomes the outgoing picture at the next paint; it keeps the interrupted incoming
        // page's own motion, so its position and velocity carry on unchanged.
        state.previous         = std::move(state.current);
        state.compositePending = true;
        next.carried           = true;
        // A cross-fade in place (Reduce) moves nothing: its picture rests where it is, also under a slide that interrupts it.
        const bool moved   = state.previous.mode == PageTransitionMode::Full;
        next.carry         = moved ? state.previous.page : Detail::MotionValue{1.0f, Detail::MotionToken::CurveFade};
        next.carrySettleUs = moved ? state.previous.pageSettleUs : 0u;
    }
    else
    {
        state.previous         = PageTransitionFrame{};
        state.compositePending = false;
    }
    const Detail::MotionToken pageToken = Detail::PageChangeToken(next.mode);
    next.page                           = Detail::MotionValue{0.0f, pageToken};
    next.page.Start(0.0f, 1.0f, nowUs, 0u, policy);
    next.pageSettleUs = Detail::SettleOf(next.page);

    D2D1_POINT_2F sourceOffset{};
    D2D1_POINT_2F targetOffset{};
    if (next.mode == PageTransitionMode::Full && source && target && ! retarget && ! next.carried && _outgoingPage && _currentPage &&
        Detail::ParentOffsetToPage(*source, *_outgoingPage, sourceOffset) && Detail::ParentOffsetToPage(*target, *_currentPage, targetOffset))
    {
        const D2D1_RECT_F sourceBounds = source->GetBounds();
        const D2D1_RECT_F targetBounds = target->GetBounds();
        next.hasFlight                 = true;
        next.source                    = source;
        next.sourceLifetime            = GetControlLifetimeToken(*source);
        next.target                    = target;
        next.targetLifetime            = GetControlLifetimeToken(*target);
        next.sourceParentOffset        = sourceOffset;
        next.targetParentOffset        = targetOffset;
        next.sourceRect                = D2D1::RectF(
            sourceBounds.left + sourceOffset.x, sourceBounds.top + sourceOffset.y, sourceBounds.right + sourceOffset.x, sourceBounds.bottom + sourceOffset.y);
        next.targetRect = D2D1::RectF(
            targetBounds.left + targetOffset.x, targetBounds.top + targetOffset.y, targetBounds.right + targetOffset.x, targetBounds.bottom + targetOffset.y);
        next.flight.Start(0.0f, 1.0f, nowUs, 0u, policy);
        next.fade.Start(0.0f, 1.0f, nowUs, 0u, policy);
        next.flightSettleUs = Detail::SettleOf(next.flight);
        next.fadeSettleUs   = Detail::SettleOf(next.fade);
    }
    next.startUs        = nowUs;
    next.endUs          = (std::max)({nowUs, next.pageSettleUs, next.carrySettleUs, next.flightSettleUs, next.fadeSettleUs});
    state.current       = std::move(next);
    state.landRequested = false;
    state.lastTickUs    = nowUs;
    // W5.4 slice two: the page change's starts, as every control's (Detail::MotionProbe): the page under its token, and the
    // connected element's flight and cross-fade when it flies. A retarget's carried motion continues; it is no start.
    Detail::NoteMotion(*this, &state.current.page, nullptr, pageToken, nowUs, false, Detail::MotionFieldKind::Value);
    if (state.current.hasFlight)
    {
        Detail::NoteMotion(*this, &state.current.flight, nullptr, Detail::MotionToken::SpringSpatial, nowUs, false, Detail::MotionFieldKind::Value);
        Detail::NoteMotion(*this, &state.current.fade, nullptr, Detail::MotionToken::CurveFade, nowUs, false, Detail::MotionFieldKind::Value);
    }
}

void PageHost::PaintTransition(ControlHost& host) const
{
    PageTransitionState* const state = _transitionState.get();
    ID2D1DeviceContext* const dc     = host.GetDeviceContext();
    const Control* const current     = _currentPage.get();
    // The paint's performance values: the share of the transition at its last tick (the frozen progress of the diagnostics
    // seam while frozen) and whether the connected element flies.
    Debug::Perf::Scope transitionPaintPerf(L"dxui.animation.page_transition.paint");
    if (state)
    {
        const float linear =
            state->debugFrozen ? (std::clamp)(state->debugFrozenProgress, 0.0f, 1.0f) : Impl::LinearProgress(state->current, state->lastTickUs);
        transitionPaintPerf.SetValue0(static_cast<uint64_t>(linear * 1000.0f));
        transitionPaintPerf.SetValue1(state->current.hasFlight ? 1u : 0u);
    }
    if (! state || ! dc || ! current)
        return;
    // W5.13: the snapshots, their exact placement and the slide's snapping read the context's DPI: at the surface's. A page
    // painted live is painted in the subtree's own state (Detail::PaintInSubtreeScale).
    std::optional<PaintExtentAccess::HostScaleScope> hostScale;
    hostScale.emplace(host);
    std::optional<PaintExtentAccess::HostScaleScope>* const outerScope = std::exchange(Detail::t_transitionHostScale, &hostScale);
    const auto restoreScope                = wil::scope_exit([outerScope]() noexcept { Detail::t_transitionHostScale = outerScope; });
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (! state->landRequested && Impl::SnapshotsStale(*state, *dc, GetBounds()))
    {
        // The snapshots no longer match (size, DPI, or a device lost, recreated or replaced): they and the context go now.
        state->landRequested        = true;
        state->current.outgoingShot = PageSnapshot{};
        state->current.sourceShot   = PageSnapshot{};
        state->previous             = PageTransitionFrame{};
        state->context.reset();
        host.RequestAnimation(*this);
    }
    if (state->landRequested)
    {
        // The snapshots no longer match: the transition lands at once on the incoming page (the next tick ends it).
        hostScale.reset(); // at rest: in the subtree's own state, as PageHost::Paint
        Impl::PaintAtRest(host, *current, false);
        return;
    }
    const uint64_t nowUs = Impl::NowUs(*this, host);
    Impl::FollowConnectedRectangles(*this, state->current);
    Impl::EnsureSnapshots(*this, host, *dc, *state, nowUs);
    if (ownerLifetime.expired() || ! PaintTreeAccess::IsCurrent(host) || _currentPage.get() != current || _transitionState.get() != state)
        return;
    if (state->landRequested)
    {
        hostScale.reset(); // at rest: in the subtree's own state, as PageHost::Paint
        Impl::PaintAtRest(host, *current, false);
        return;
    }
    const Control* const outgoingLive = state->current.outgoing == OutgoingDraw::Snapshot ? nullptr : _outgoingPage.get();
    static_cast<void>(Impl::PaintFrame(*this, host, *dc, state->current, nowUs, outgoingLive, current, false, ownerLifetime));
}

void PageHost::PaintTransitionOverlay(ControlHost& host) const
{
    const PageTransitionState* const state = _transitionState.get();
    ID2D1DeviceContext* const dc           = host.GetDeviceContext();
    const Control* const current           = _currentPage.get();
    if (! state || ! dc || ! current)
        return;
    // W5.13: as PaintTransition
    std::optional<PaintExtentAccess::HostScaleScope> hostScale;
    hostScale.emplace(host);
    std::optional<PaintExtentAccess::HostScaleScope>* const outerScope = std::exchange(Detail::t_transitionHostScale, &hostScale);
    const auto restoreScope = wil::scope_exit([outerScope]() noexcept { Detail::t_transitionHostScale = outerScope; });

    if (state->landRequested)
    {
        hostScale.reset(); // at rest: in the subtree's own state, as PageHost::Paint
        Impl::PaintAtRest(host, *current, true);
        return;
    }
    const Control* const outgoingLive = state->current.outgoing == OutgoingDraw::Snapshot ? nullptr : _outgoingPage.get();
    static_cast<void>(Impl::PaintFrame(*this, host, *dc, state->current, Impl::NowUs(*this, host), outgoingLive, current, true, GetLifetimeToken()));
}

bool PageHost::AdvanceTransitionMotion(ControlHost& host, uint64_t nowTickMs) noexcept
{
    PageTransitionState* const state = _transitionState.get();
    if (! state || state->landRequested || Detail::ResolvePageTransitionMode(host) == PageTransitionMode::Remove)
        return false;
    const PageTransitionFrame& frame = state->current;
    const uint64_t nowUs             = Impl::TransitionClockUs(*state, Detail::AnimationClockUs(nowTickMs));
    state->lastTickUs                = nowUs;
    return nowUs < frame.endUs;
}

bool PageHost::HasActiveTransition() const noexcept
{
    return _transitionState && _transitionState->active;
}

void PageHost::DeactivateTransition() noexcept
{
    if (! _transitionState)
        return;
    _transitionState->active              = false;
    _transitionState->debugFrozen         = false;
    _transitionState->debugFrozenProgress = 1.0f;
}

#if DXUI_ENABLE_DIAGNOSTICS
void PageHost::DebugFreezeTransitionProgress(float linearProgress) noexcept
{
    if (! HasActiveTransition())
        return;
    _transitionState->debugFrozen         = true;
    _transitionState->debugFrozenProgress = (std::clamp)(linearProgress, 0.0f, 1.0f);
}

void PageHost::DebugUnfreezeTransitionProgress() noexcept
{
    if (_transitionState)
        _transitionState->debugFrozen = false;
}
#endif

void PageHost::ReleaseTransitionSnapshots() noexcept
{
    if (! _transitionState)
        return;
    _transitionState->current          = PageTransitionFrame{};
    _transitionState->previous         = PageTransitionFrame{};
    _transitionState->compositePending = false;
    _transitionState->landRequested    = false;
    // F2: nothing of a transition outlives it, its device context included (it holds the device it was made on).
    _transitionState->context.reset();
}

void PageHost::RequestTransitionLanding() noexcept
{
    // F7: a retarget's composite still pending (the next paint makes it) lands too: the retired page it would draw keeps its
    // old bounds, DPI and flow direction.
    if (! HasActiveTransition() || (! TransitionPainted() && ! _transitionState->compositePending))
        return;
    _transitionState->landRequested = true;
    if (ControlHost* const host = GetHost())
        host->RequestAnimation(*this);
    RequestInvalidate();
}

// The state at the transition's last tick (its start before any), as before W5.6 (nowTickMs is the caller's clock, which may
// not be the host's animation timeline); the frozen progress of the diagnostics seam wins.
PageHostDebugState PageHost::ResolveDebugState(const ThemePalette& /*theme*/, uint64_t /*nowTickMs*/) const noexcept
{
    PageHostDebugState state{};
    const PageTransitionState* const transition = _transitionState.get();
    if (! transition || ! transition->active)
        return state;
    // W5.4 slice two: the start and the connected element's flight are the motion core's (the start tick is the animation tick
    // SetPage started the motions at; F3: the flight is decided at the first painted frame).
    const PageTransitionFrame& frame = transition->current;
    state.active                     = true;
    state.hasConnectedAnimation      = frame.hasFlight;
    state.startTickMs                = frame.startUs / 1'000u;
    const ControlHost* const host    = GetHost();
    if (! host)
        return state;
    const uint64_t nowUs             = transition->debugFrozen ? Impl::NowUs(*this, *host) : transition->lastTickUs;
    const Detail::FrameSample sample = Impl::Sample(frame, nowUs);
    state.linearProgress             = Impl::LinearProgress(frame, nowUs);
    state.easedPageProgress          = sample.progress;
    state.easedConnectedProgress     = sample.flight ? sample.flightProgress : 1.0f;
    state.connectedFadeProgress      = sample.flight ? sample.fade : 1.0f;
    state.incomingOpacity            = sample.incomingOpacity;
    state.outgoingOpacity            = sample.outgoingOpacity;
    state.incomingOffsetXDip         = sample.incomingOffset;
    state.outgoingOffsetXDip         = sample.outgoingOffset;
    state.incomingVelocityXDipPerS   = sample.incomingVelocity;
    state.outgoingVelocityXDipPerS   = sample.outgoingVelocity;
    state.currentConnectedRectDip    = sample.flight ? sample.rect : D2D1::RectF();
    state.outgoingFromSnapshot       = frame.outgoing == OutgoingDraw::Snapshot;
    state.snapshotBytes              = PageTransitionAccess::SnapshotBytes(*this);
    return state;
}
} // namespace DxUi
