#include "DxUi.PanelLayoutGlide.h"

#include "DxUi.AnimatedAssignment.h"
#include "Support/Diagnostics.h"

#include <algorithm>
#include <cmath>
#include <exception>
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

// The host's motion policy, except under the layout glide seam (Detail::SetLayoutGlideFrozenForTest), which glides whatever the
// theme's reduced motion says.
[[nodiscard]] MotionPolicy GlidePolicy(const ControlHost& host) noexcept
{
    return Detail::LayoutGlideFrozenProgress() < 0.0f ? Detail::ThemeMotionPolicy(host.GetTheme()) : MotionPolicy{false};
}

// Where the recorder's item `id` is drawn. Where movements land (MotionMode::Reduce) it is at its layout and size with its fade
// alone, from the first frame after the theme's turn: a glide in flight at the turn is still in the recorder until the next tick
// or pass, and a frame can be painted before either.
[[nodiscard]] Detail::LayoutItemVisual DrawnItemVisual(const Detail::LayoutTransitionRecorder& recorder,
                                                       const ControlHost& host,
                                                       uint64_t id,
                                                       uint64_t nowUs) noexcept
{
    Detail::LayoutItemVisual visual = recorder.ItemVisual(id, nowUs);
    if (! GlidePolicy(host).Allows(MotionClass::Spatial))
        visual = Detail::LayoutItemVisual{.opacity = visual.opacity};
    return visual;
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
    const Detail::LayoutItemVisual visual = DrawnItemVisual(recorder, host, entry->id, nowUs);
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

bool Control::SideState::LayoutGlide::PictureVisual(
    const Picture& picture, const D2D1_RECT_F& panelBounds, uint64_t nowUs, D2D1_RECT_F& dest, float& opacity) const noexcept
{
    if (picture.pending || ! picture.shot.bitmap)
        return false;
    // Where movements land a removed child is gone from the first frame after the theme's turn; the next tick or pass releases it.
    if (! owner._host || ! GlidePolicy(*owner._host).Allows(MotionClass::Spatial))
        return false;
    const auto ghosts = recorder.Ghosts();
    const auto found =
        std::lower_bound(ghosts.begin(), ghosts.end(), picture.id, [](const Detail::LayoutGhost& ghost, uint64_t id) noexcept { return ghost.id < id; });
    if (found == ghosts.end() || found->id != picture.id)
        return false;
    const Detail::LayoutItemVisual visual = recorder.GhostVisual(*found, nowUs);
    if (! (visual.opacity > 0.0f))
        return false;
    const D2D1_RECT_F& r = picture.shot.rectDip;
    const float cx       = panelBounds.left + ((r.left + r.right) * 0.5f);
    const float cy       = panelBounds.top + ((r.top + r.bottom) * 0.5f);
    const float halfW    = (r.right - r.left) * 0.5f * visual.scale;
    const float halfH    = (r.bottom - r.top) * 0.5f * visual.scale;
    dest                 = D2D1::RectF(cx - halfW, cy - halfH, cx + halfW, cy + halfH);
    opacity              = (std::min)(visual.opacity, 1.0f);
    return true;
}

namespace
{
// Part 2: releases the pictures `drop` takes; with none left, their storage and their context too. Returns whether any went.
template <typename Glide, typename Drop> bool DropPictures(Glide& glide, Drop drop) noexcept
{
    const size_t before = glide.pictures.size();
    std::erase_if(glide.pictures, drop);
    if (glide.pictures.empty())
    {
        if (glide.pictures.capacity() != 0u)
            glide.pictures.shrink_to_fit(); // frees the storage; never allocates (a temporary vector allocates in debug builds)
        glide.pictureContext.reset();
    }
    return glide.pictures.size() != before;
}

// Whether `dc` draws on the device the pictures were made on.
[[nodiscard]] bool SameDevice(ID2D1DeviceContext& dc, const wil::com_ptr_nothrow<ID2D1DeviceContext>& context) noexcept
{
    if (! context)
        return false;
    wil::com_ptr_nothrow<ID2D1Device> frameDevice, ownDevice;
    dc.GetDevice(frameDevice.put());
    context->GetDevice(ownDevice.put());
    return frameDevice && frameDevice.get() == ownDevice.get();
}

// The removed child's paint into its picture: as Panel::Paint draws it, its glide sample composed with its own effects.
struct RemovedChildPaint final
{
    const Control* child                      = nullptr;
    const RenderEffectsAccess::Sample* sample = nullptr;
};
void PaintRemovedChild(ControlHost& host, const void* context)
{
    const auto& paint = *static_cast<const RemovedChildPaint*>(context);
    const PaintExtentAccess::PaintingScope painting(host, *paint.child, paint.sample);
    if (! painting.SkipsPaint())
        paint.child->Paint(host);
}
} // namespace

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

// Part 2: adds where each picture of a removed child is drawn at `nowUs` (the panel's bounds `panelBounds`) to the host's region.
template <typename Glide>
void AddPicturePlaces(ControlHost& host, const Panel& panel, const D2D1_RECT_F& panelBounds, const Glide& glide, uint64_t nowUs) noexcept
{
    if (glide.pictures.empty() || ! Detail::PaintRegionsEnabled())
        return;
    for (const auto& picture : glide.pictures)
    {
        D2D1_RECT_F rect{};
        float opacity = 0.0f;
        if (! glide.PictureVisual(picture, panelBounds, nowUs, rect, opacity))
            continue;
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
    if (! glide || glide->recorder.IsAtRest() || ! GlidePolicy(host).Allows(MotionClass::Fade))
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

uint64_t PaintExtentAccess::LayoutGlidePictureBytes(const Panel& panel) noexcept
{
    const LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    return glide ? glide->PictureBytes() : 0u;
}

void PaintExtentAccess::CaptureRemovedChild(Panel& panel, const Control& child) noexcept
{
    LayoutGlide* glide      = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    ControlHost* const host = panel._host;
    // Only a child the last pass showed, of a panel laid out and painted with the glide on, while movements play: otherwise it
    // disappears at once. Under MotionMode::Reduce its picture would fade under the children that are at its place already
    // (Panel::Paint draws the pictures first).
    if (! glide || ! host || ! glide->laidOut || ! glide->painted || ! panel._visible || ! LayoutGlideShows(panel, child) ||
        ! GlidePolicy(*host).Allows(MotionClass::Spatial))
        return;
    const LayoutGlide::Entry* const entry = glide->Find(child);
    ID2D1DeviceContext* const dc          = host->GetDeviceContext();
    D2D1_RECT_F covered{};
    if (! entry || ! dc || ! Extent(*host, child, covered) || ! (covered.right > covered.left && covered.bottom > covered.top))
        return;
    const uint64_t sourceId = entry->id;
    // The pictures share one context, which this picture remakes when the device is another one (lost, recreated or replaced): the
    // pictures of the device before cannot be drawn on it, and go first.
    if (! SameDevice(*dc, glide->pictureContext))
        static_cast<void>(DropPictures(*glide, [](const LayoutGlide::Picture&) noexcept { return true; }));
    // As it is drawn on screen now: its glide sample at the frame on screen.
    RenderEffectsAccess::Sample drawn{};
    const bool glides = PaintedLayoutGlide(*host, panel) && glide->Visual(*host, child, glide->shownUs, drawn);
    if (glides)
        covered = RenderEffectsAccess::BoxOf(covered, drawn.matrix);
    const RemovedChildPaint paint{&child, glides ? &drawn : nullptr};
    const std::weak_ptr<int> panelLifetime = panel._lifetimeToken;
    Detail::PageSnapshot shot;
    bool made = false;
    {
        // Outside a frame its text goes through the host's layout table as a paint's does (the Tree's collapse picture does the
        // same); the picture is drawn on the block's own context, never on the host's.
        const TextLayoutPaintScope textScope(*host, true);
        static_cast<void>(TryControlCallback([&]
        {
            made = PageTransitionAccess::RenderSnapshot(panel,
                                                        *host,
                                                        *dc,
                                                        D2D1::Matrix3x2F::Translation(glide->paintOrigin.x, glide->paintOrigin.y),
                                                        glide->pictureContext,
                                                        covered,
                                                        glide->PictureBytes(),
                                                        Detail::PageSnapshotBudget(),
                                                        &PaintRemovedChild,
                                                        &paint,
                                                        shot,
                                                        false);
        }));
    }
    // The child's paint is application code: it may have retired the panel or released the block.
    glide = ! panelLifetime.expired() && panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide || panel._host != host)
        return;
    if (! made)
    {
        if (glide->pictures.empty())
            glide->pictureContext.reset();
        return;
    }
    shot.rectDip = D2D1::RectF(shot.rectDip.left - panel._bounds.left,
                               shot.rectDip.top - panel._bounds.top,
                               shot.rectDip.right - panel._bounds.left,
                               shot.rectDip.bottom - panel._bounds.top);
    try
    {
        glide->pictures.push_back(LayoutGlide::Picture{.id = glide->nextId++, .sourceId = sourceId, .shot = std::move(shot), .pending = true});
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

void PaintExtentAccess::PaintLayoutGlidePictures(ControlHost& host, const Panel& panel) noexcept
{
    LayoutGlide* const glide     = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! glide || ! dc)
        return;
    // Where a picture made at a removal is placed (its sub-pixel phase). In DIPs: under a translated subtree painted at device
    // scale (W5.13) the context's world holds the pixel scale, which DipWorld takes back out.
    D2D1_MATRIX_3X2_F world{};
    dc->GetTransform(&world);
    world              = DipWorld(host, world);
    glide->painted     = world._11 == 1.0f && world._12 == 0.0f && world._21 == 0.0f && world._22 == 1.0f;
    glide->paintOrigin = D2D1::Point2F(world._31, world._32);
    // The theme's turn moves what a glide in flight draws, with no tick: the extents that hold its places are computed again. The
    // turn repaints the whole view, so the panel is painted before a region is culled by them.
    if (const bool moves = GlidePolicy(host).Allows(MotionClass::Spatial); glide->paintedMoves != moves)
    {
        glide->paintedMoves = moves;
        if (! glide->recorder.IsAtRest())
            ExtentChanged(panel);
    }
    if (glide->pictures.empty() || ! PaintedLayoutGlide(host, panel) || ! SameDevice(*dc, glide->pictureContext))
        return; // a picture of another device is not drawn (the next tick releases it)
    // The pictures are at the host's DPI: drawn at it (W5.13), so a whole-pixel place is not resampled.
    const HostScaleScope hostScale(host);
    for (const LayoutGlide::Picture& picture : glide->pictures)
    {
        D2D1_RECT_F dest{};
        float opacity = 0.0f;
        if (! glide->PictureVisual(picture, panel._bounds, glide->shownUs, dest, opacity))
            continue;
        Detail::NoteMotionOffsetPaint(std::fabs((dest.right - dest.left) - (picture.shot.rectDip.right - picture.shot.rectDip.left)) > 0.001f);
        PageTransitionAccess::DrawSnapshot(
            *dc, *picture.shot.bitmap, dest, opacity, D2D1::RectF(dest.left - 1.0f, dest.top - 1.0f, dest.right + 1.0f, dest.bottom + 1.0f));
    }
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
    const Detail::LayoutItemVisual visual = DrawnItemVisual(glide->recorder, *host, entry->id, glide->shownUs);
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
            panel._sideState->layoutGlide.reset(new LayoutGlide(panel));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    LayoutGlide& glide   = *panel._sideState->layoutGlide;
    const uint64_t nowUs = Detail::AnimationClockUs(host->GetAnimationTickMs());
    // The places on screen are repainted: this pass draws the children elsewhere (from there, or at once).
    if (! glide.recorder.IsAtRest())
    {
        AddDrawnPlaces(
            *host, panel, glide, glide.shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
        AddPicturePlaces(*host, panel, panel._bounds, glide, glide.shownUs);
    }
    const D2D1_RECT_F& bounds = panel._bounds;
    const bool sameSize       = glide.laidOut && bounds.right - bounds.left == glide.bounds.right - glide.bounds.left &&
                                bounds.bottom - bounds.top == glide.bounds.bottom - glide.bounds.top;
    glide.animate = sameSize && glide.pixelScale == PixelScale(*host) && glide.rightToLeft == panel.IsRightToLeft() && glide.density == panel.GetDensity() &&
                    GlidePolicy(*host).Allows(MotionClass::Fade);
    if (! glide.animate)
    {
        glide.recorder.Land(); // a change that does not glide leaves nothing moving at a stale place
        static_cast<void>(DropPictures(glide, [](const LayoutGlide::Picture&) noexcept { return true; })); // nor a removed child's picture
    }
    glide.recorder.BeginChange(nowUs);
    glide.changeUs = nowUs;
    if (glide.animate)
    {
        // Relative to the panel's origin at the last pass: a panel that only moved glides nothing.
        for (const LayoutGlide::Entry& entry : glide.entries)
        {
            if (entry.lifetime.expired() || entry.child->_parent != &panel || ! entry.child->_visible)
                continue; // a removed child is drawn from its picture (below); a hidden one is gone at once
            glide.recorder.RecordBefore(entry.id, RelativeRect(entry.child->_bounds, glide.bounds));
        }
        // Part 2: each removed child's picture made since the last pass leaves as the recorder's ghost of its own id, at the
        // place the picture covers. One whose child this panel still shows (its removal was refused after the picture was made)
        // is dropped: the child is drawn itself.
        for (LayoutGlide::Picture& picture : glide.pictures)
        {
            if (! picture.pending)
                continue;
            picture.pending       = false;
            const bool shownAgain = std::any_of(glide.entries.begin(), glide.entries.end(), [&](const LayoutGlide::Entry& entry) noexcept {
                return entry.id == picture.sourceId && ! entry.lifetime.expired() && entry.child->_parent == &panel && entry.child->_visible;
            });
            if (shownAgain)
            {
                picture.shot = Detail::PageSnapshot{};
                continue;
            }
            const D2D1_RECT_F& r = picture.shot.rectDip;
            glide.recorder.RecordBefore(picture.id, Detail::LayoutRect{r.left, r.top, r.right, r.bottom});
        }
        static_cast<void>(DropPictures(glide, [](const LayoutGlide::Picture& picture) noexcept { return ! picture.shot.bitmap; }));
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
        static_cast<void>(DropPictures(*glide, [](const LayoutGlide::Picture&) noexcept { return true; }));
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
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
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
        glide->recorder.CommitChange(GlidePolicy(*host));
    glide->shownUs = glide->changeUs;
    // A picture whose ghost did not start (or no longer fades) goes.
    const D2D1_RECT_F& panelBounds = panel._bounds;
    static_cast<void>(DropPictures(*glide,
                                   [&](const LayoutGlide::Picture& picture) noexcept
    {
        D2D1_RECT_F dest{};
        float opacity = 0.0f;
        return ! picture.pending && ! glide->PictureVisual(picture, panelBounds, glide->shownUs, dest, opacity);
    }));
    ExtentChanged(panel);
    if (glide->recorder.IsAtRest())
        return;
    AddDrawnPlaces(*host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
    AddPicturePlaces(*host, panel, panel._bounds, *glide, glide->shownUs);
    const uint64_t settleTickMs = (glide->recorder.SettleUs() + 999u) / 1'000u;
    // Last: each request can run the application's code (an embedded host's invalidation callback), which may destroy the panel
    // or move it to another host.
    const std::weak_ptr<int> lifetime = panel._lifetimeToken;
    host->RequestRegionFrame();
    if (lifetime.expired() || panel._host != host)
        return;
    MotionScheduleAccess::Request(*host, panel, (std::max)(settleTickMs, host->GetAnimationTickMs()));
}

void PaintExtentAccess::LandLayoutGlide(Panel& panel, bool release, bool askFrame) noexcept
{
    LayoutGlide* const glide = panel._sideState ? panel._sideState->layoutGlide.get() : nullptr;
    if (! glide)
        return;
    ControlHost* const host = panel._host;
    const bool moving       = ! glide->recorder.IsAtRest();
    if (moving)
    {
        if (host)
        {
            AddDrawnPlaces(
                *host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
            AddPicturePlaces(*host, panel, panel._bounds, *glide, glide->shownUs);
            glide->recorder.Land();
            AddDrawnPlaces(
                *host, panel, *glide, glide->shownUs, [&panel](const LayoutGlide::Entry& entry) noexcept { return LayoutGlideShows(panel, *entry.child); });
        }
        glide->recorder.Land();
        ExtentChanged(panel);
    }
    // Part 2: landing releases every picture of a removed child, one not yet recorded too.
    static_cast<void>(DropPictures(*glide, [](const LayoutGlide::Picture&) noexcept { return true; }));
    if (release)
        panel._sideState->layoutGlide.reset();
    // The callers go on with the panel, and a request can run the application's code, which may destroy it: the landing asks for
    // no frame where its cause asks for one itself afterwards (hidden, resized, another host, another DPI). The setter turned
    // off is the cause that repaints nothing: its request is the last thing done here, and Assign checks the panel after it.
    if (moving && host && askFrame)
        host->RequestRegionFrame();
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
    if (Detail::LayoutGlideFrozenProgress() >= 0.0f)
        return false; // the seam holds the glide where it is: no advance, no landing, no frame asked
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
    // Part 2: the removed children's pictures are repainted where they were drawn; a picture made on another device (lost,
    // recreated or replaced) cannot be drawn and goes now.
    AddPicturePlaces(host, panel, panel._bounds, *glide, glide->shownUs);
    if (! glide->pictures.empty())
        if (ID2D1DeviceContext* const dc = host.GetDeviceContext(); ! dc || ! SameDevice(*dc, glide->pictureContext))
            static_cast<void>(DropPictures(*glide, [](const LayoutGlide::Picture&) noexcept { return true; })); // one not yet recorded too
    bool again     = glide->recorder.Advance(nowUs, GlidePolicy(host));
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
    // Part 2: a picture still fading keeps the glide; one whose fade ended (or whose ghost went) is released.
    const D2D1_RECT_F& panelBounds = panel._bounds;
    const auto notDrawn            = [&](const LayoutGlide::Picture& picture) noexcept
    {
        D2D1_RECT_F dest{};
        float opacity = 0.0f;
        return ! picture.pending && ! glide->PictureVisual(picture, panelBounds, nowUs, dest, opacity);
    };
    static_cast<void>(DropPictures(*glide, notDrawn));
    drawnAtRest = drawnAtRest &&
                  std::all_of(glide->pictures.begin(), glide->pictures.end(), [](const LayoutGlide::Picture& picture) noexcept { return picture.pending; });
    if (again && drawnAtRest)
    {
        glide->recorder.Land();
        again = false;
    }
    if (! again)
        static_cast<void>(DropPictures(*glide, notDrawn));
    AddDrawnPlaces(host, panel, *glide, nowUs, moving);
    AddPicturePlaces(host, panel, panel._bounds, *glide, nowUs);
    ExtentChanged(panel);
    host.RequestRegionFrame();
    return again;
}
} // namespace DxUi
