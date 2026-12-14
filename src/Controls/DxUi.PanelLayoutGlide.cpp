#include "DxUi.PanelLayoutGlide.h"

#include "DxUi.AnimatedAssignment.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <new>

// Layout transitions of a panel's children (W5.5): the shared block (DxUi.PanelLayoutGlide.h) and the PaintExtentAccess functions
// an adopter and Panel call (DxUi.Internal.h).
namespace DxUi
{
void Control::SideState::LayoutGlideDeleter::operator()(LayoutGlide* glide) const noexcept
{
    delete glide;
}

namespace
{
// The block's type is a private member of Control: the helpers here are templates on it, so they name no private type.
[[nodiscard]] Detail::LayoutRect RelativeRect(const D2D1_RECT_F& rect, const D2D1_RECT_F& panel) noexcept
{
    return Detail::LayoutRect{rect.left - panel.left, rect.top - panel.top, rect.right - panel.left, rect.bottom - panel.top};
}

[[nodiscard]] bool IsAtRest(const Detail::LayoutItemVisual& visual) noexcept
{
    return visual.dx == 0.0f && visual.dy == 0.0f && visual.opacity == 1.0f && visual.scale == 1.0f;
}
} // namespace

auto Control::SideState::LayoutGlide::Find(const Control& child) const noexcept -> const Entry*
{
    const auto found = std::lower_bound(
        entries.begin(), entries.end(), &child, [](const Entry& entry, const Control* key) noexcept { return std::less<const Control*>{}(entry.child, key); });
    if (found == entries.end() || found->child != &child || found->lifetime.expired())
        return nullptr;
    return &*found;
}

bool Control::SideState::LayoutGlide::Visual(const ControlHost& host, const Control& child, uint64_t nowUs, RenderEffectsAccess::Sample& sample) const noexcept
{
    const Entry* const entry = Find(child);
    if (! entry)
        return false;
    const Detail::LayoutItemVisual visual = recorder.ItemVisual(entry->id, nowUs);
    if (IsAtRest(visual))
        return false;
    float dx      = visual.dx;
    float dy      = visual.dy;
    const float s = visual.scale;
    if (s == 1.0f)
    {
        // A translation alone moves the child by whole device pixels: the push paints its subtree at device scale (W5.13), so its
        // text keeps its rows while it moves.
        const float scale = PaintExtentAccess::PixelScale(host);
        if (scale > 0.0f && std::isfinite(scale))
        {
            dx = std::round(dx * scale) / scale;
            dy = std::round(dy * scale) / scale;
        }
    }
    const D2D1_RECT_F& b = child._bounds;
    const float cx       = (b.left + b.right) * 0.5f;
    const float cy       = (b.top + b.bottom) * 0.5f;
    sample               = RenderEffectsAccess::Sample{};
    sample.matrix        = s == 1.0f ? D2D1::Matrix3x2F::Translation(dx, dy) : D2D1::Matrix3x2F(s, 0.0f, 0.0f, s, cx - cx * s + dx, cy - cy * s + dy);
    sample.transformed   = ! (s == 1.0f && dx == 0.0f && dy == 0.0f);
    sample.invertible    = s > 0.0f && std::isfinite(s);
    sample.opacity       = std::clamp(visual.opacity, 0.0f, 1.0f);
    return true;
}

namespace
{
// Adds where each child of `entries` that `pick` takes (a live, visible child of `panel` on `host`: the caller tests that, it has
// the access) is drawn at `nowUs` to the host's region.
template <typename Glide, typename Pick> void AddDrawnPlaces(ControlHost& host, const Panel& panel, Glide& glide, uint64_t nowUs, Pick pick) noexcept
{
    if (! Detail::PaintRegionsEnabled())
        return;
    for (auto& entry : glide.entries)
    {
        if (entry.lifetime.expired() || ! pick(entry))
            continue;
        D2D1_RECT_F rect{};
        if (! PaintExtentAccess::Extent(host, *entry.child, rect))
        {
            PaintExtentAccess::MarkFull(host);
            return;
        }
        RenderEffectsAccess::Sample drawn{};
        if (glide.Visual(host, *entry.child, nowUs, drawn) && drawn.opacity > 0.0f)
            rect = RenderEffectsAccess::BoxOf(rect, drawn.matrix);
        if (! PaintExtentAccess::MapToView(host, &panel, false, rect))
        {
            PaintExtentAccess::MarkFull(host);
            return;
        }
        if (rect.right > rect.left && rect.bottom > rect.top)
            PaintExtentAccess::AddDip(host, rect);
    }
}
} // namespace

bool PaintExtentAccess::LayoutGlideShows(const Panel& panel, const Control& child) noexcept
{
    return child._parent == &panel && child._visible && child._host == panel._host && panel._host;
}

const PaintExtentAccess::LayoutGlide* PaintExtentAccess::PaintedLayoutGlide(const ControlHost& host, const Panel& panel) noexcept
{
    const LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide || glide->recorder.IsAtRest() || host.GetTheme().reducedMotion)
        return nullptr;
    return glide;
}

size_t PaintExtentAccess::LayoutGlideBytes(const Panel& panel) noexcept
{
    const LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    return glide ? sizeof(LayoutGlide) + glide->HeapBytes() : 0u;
}

bool PaintExtentAccess::LayoutGlideSample(const Control& child, RenderEffectsAccess::Sample& sample) noexcept
{
    const Control* const parent   = child._parent;
    const ControlHost* const host = child._host;
    if (! parent || ! host)
        return false;
    const PaintKind kind = Kind(*parent);
    if (kind != PaintKind::Panel && kind != PaintKind::ScrollPanel)
        return false;
    const LayoutGlide* const glide = PaintedLayoutGlide(*host, static_cast<const Panel&>(*parent));
    return glide && glide->Visual(*host, child, glide->shownUs, sample);
}

bool PaintExtentAccess::LayoutGlideMotion(const Control& child, float& dy, float& velocityY) noexcept
{
    const Control* const parent   = child._parent;
    const ControlHost* const host = child._host;
    const PaintKind kind          = parent ? Kind(*parent) : PaintKind::Unresolved;
    if (! host || (kind != PaintKind::Panel && kind != PaintKind::ScrollPanel))
        return false;
    const LayoutGlide* const glide        = PaintedLayoutGlide(*host, static_cast<const Panel&>(*parent));
    const LayoutGlide::Entry* const entry = glide ? glide->Find(child) : nullptr;
    if (! entry)
        return false;
    const Detail::LayoutItemVisual visual = glide->recorder.ItemVisual(entry->id, glide->shownUs);
    dy                                    = visual.dy;
    velocityY                             = visual.velocityY;
    return true;
}

bool PaintExtentAccess::BeginLayoutGlide(Panel& panel, bool enabled) noexcept
{
    ControlHost* const host = panel._host;
    if (! enabled || ! host || ! panel._visible)
    {
        if (panel._sideState && panel._sideState->layoutGlide)
            LandLayoutGlide(panel, true);
        return false;
    }
    try
    {
        if (! panel._sideState)
            panel._sideState = std::make_unique<Control::SideState>();
        if (! panel._sideState->layoutGlide)
            panel._sideState->layoutGlide.reset(new LayoutGlide());
    }
    catch (const std::bad_alloc&)
    {
        return false; // the layout is drawn at once
    }
    LayoutGlide& glide   = *panel._sideState->layoutGlide;
    const uint64_t nowUs = Detail::AnimationClockUs(host->GetAnimationTickMs());
    // The places on screen are repainted: this pass draws the children elsewhere (from there, or at once).
    if (! glide.recorder.IsAtRest())
        AddDrawnPlaces(
            *host, panel, glide, glide.shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
    const D2D1_RECT_F& bounds = panel._bounds;
    const bool sameSize       = glide.laidOut && bounds.right - bounds.left == glide.bounds.right - glide.bounds.left &&
                                bounds.bottom - bounds.top == glide.bounds.bottom - glide.bounds.top;
    glide.animate = sameSize && glide.pixelScale == PixelScale(*host) && glide.rightToLeft == panel.IsRightToLeft() && glide.density == panel.GetDensity() &&
                    Detail::HostMotionPolicy(*host).ShouldAnimate();
    if (! glide.animate)
        glide.recorder.Land(); // a change that does not glide leaves nothing moving at a stale place
    glide.recorder.BeginChange(nowUs);
    glide.changeUs = nowUs;
    if (glide.animate)
    {
        // Relative to the panel's origin at the last pass: a panel that only moved glides nothing.
        for (const LayoutGlide::Entry& entry : glide.entries)
        {
            if (entry.lifetime.expired() || entry.child->_parent != &panel || ! entry.child->_visible)
                continue; // a removed or hidden child is gone at once (no ghost in this slice)
            glide.recorder.RecordBefore(entry.id, RelativeRect(entry.child->_bounds, glide.bounds));
        }
    }
    return true;
}

void PaintExtentAccess::CommitLayoutGlide(Panel& panel, bool completed) noexcept
{
    LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide)
        return;
    ControlHost* const host = panel._host;
    if (! completed || ! host)
    {
        glide->recorder.Land();
        glide->laidOut = false;
        ExtentChanged(panel);
        return;
    }
    try
    {
        glide->next.clear();
        for (const std::unique_ptr<Control>& child : panel._children)
        {
            if (! child || ! child->_visible)
                continue;
            const LayoutGlide::Entry* const known = glide->Find(*child);
            const uint64_t id                     = known ? known->id : glide->nextId++;
            glide->next.push_back(LayoutGlide::Entry{.child = child.get(), .lifetime = child->_lifetimeToken, .id = id});
            if (glide->animate)
                glide->recorder.RecordAfter(id, RelativeRect(child->_bounds, panel._bounds));
        }
    }
    catch (const std::bad_alloc&)
    {
        glide->recorder.Land();
        glide->entries.clear();
        glide->next.clear();
        glide->laidOut = false;
        ExtentChanged(panel);
        return;
    }
    std::sort(glide->next.begin(), glide->next.end(), [](const LayoutGlide::Entry& a, const LayoutGlide::Entry& b) noexcept {
        return std::less<const Control*>{}(a.child, b.child);
    });
    glide->entries.swap(glide->next);
    glide->next.clear();
    glide->bounds      = panel._bounds;
    glide->pixelScale  = PixelScale(*host);
    glide->rightToLeft = panel.IsRightToLeft();
    glide->density     = panel.GetDensity();
    glide->laidOut     = true;
    if (glide->animate)
        glide->recorder.CommitChange(Detail::HostMotionPolicy(*host));
    glide->shownUs = glide->changeUs;
    ExtentChanged(panel);
    if (glide->recorder.IsAtRest())
        return;
    AddDrawnPlaces(*host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
    host->RequestRegionFrame();
    // Last: the request can run the application's code (an embedded host's invalidation callback).
    const uint64_t settleTickMs = (glide->recorder.SettleUs() + 999u) / 1'000u;
    MotionScheduleAccess::Request(*host, panel, (std::max)(settleTickMs, host->GetAnimationTickMs()));
}

void PaintExtentAccess::LandLayoutGlide(Panel& panel, bool release) noexcept
{
    LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide)
        return;
    if (! glide->recorder.IsAtRest())
    {
        if (ControlHost* const host = panel._host)
        {
            AddDrawnPlaces(
                *host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
            glide->recorder.Land();
            AddDrawnPlaces(
                *host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
            host->RequestRegionFrame();
        }
        glide->recorder.Land();
        ExtentChanged(panel);
    }
    if (release)
        panel._sideState->layoutGlide.reset();
}

void PaintExtentAccess::LandLayoutGlideIfResized(Panel& panel) noexcept
{
    const LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide || glide->recorder.IsAtRest())
        return;
    const D2D1_RECT_F& bounds = panel._bounds;
    if (bounds.right - bounds.left != glide->bounds.right - glide->bounds.left || bounds.bottom - bounds.top != glide->bounds.bottom - glide->bounds.top)
        LandLayoutGlide(panel, false);
}

bool PaintExtentAccess::TickLayoutGlide(Panel& panel, ControlHost& host, uint64_t nowTickMs) noexcept
{
    LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide || glide->recorder.IsAtRest())
        return false;
    // The frame on screen shows the glide at shownUs: where the moving children are drawn there and where they are drawn now
    // join the region (a child that lands is drawn at its layout).
    // A child is drawn away from its layout when its sample (whole device pixels for a translation) is not the identity: one
    // whose translation rounds to no pixel at full opacity draws the pixels of its layout, so it needs no repaint.
    const auto drawnAway = [&](const LayoutGlide::Entry& entry, uint64_t atUs) noexcept
    {
        RenderEffectsAccess::Sample drawn{};
        return ! entry.lifetime.expired() && LayoutGlideShows(panel, *entry.child) && glide->Visual(host, *entry.child, atUs, drawn) &&
               (drawn.transformed || drawn.opacity < 1.0f);
    };
    const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
    for (LayoutGlide::Entry& entry : glide->entries)
        entry.moving = drawnAway(entry, glide->shownUs);
    const auto moving = [](const LayoutGlide::Entry& entry) noexcept { return entry.moving; };
    AddDrawnPlaces(host, panel, *glide, glide->shownUs, moving);
    bool again     = glide->recorder.Advance(nowUs, Detail::HostMotionPolicy(host));
    glide->shownUs = nowUs;
    // Lands once every child is drawn at its layout and none moves fast enough to leave it within a frame (as the Tree lands
    // its bands within half a device pixel): the spring's tail below half a pixel would only repaint the same pixels.
    const float scale = PixelScale(host);
    bool drawnAtRest  = true;
    for (LayoutGlide::Entry& entry : glide->entries)
    {
        const bool away = drawnAway(entry, nowUs);
        entry.moving    = entry.moving || away;
        if (away)
            drawnAtRest = false;
        else if (drawnAtRest && ! entry.lifetime.expired())
        {
            const Detail::LayoutItemVisual visual = glide->recorder.ItemVisual(entry.id, nowUs);
            constexpr float kFrameSeconds         = 1.0f / 60.0f;
            drawnAtRest = std::abs(visual.velocityX) * scale * kFrameSeconds < 0.5f && std::abs(visual.velocityY) * scale * kFrameSeconds < 0.5f;
        }
    }
    if (again && drawnAtRest)
    {
        glide->recorder.Land();
        again = false;
    }
    AddDrawnPlaces(host, panel, *glide, nowUs, moving);
    ExtentChanged(panel);
    host.RequestRegionFrame();
    return again;
}
} // namespace DxUi
