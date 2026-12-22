#include "DxUi.RenderEffects.h"
#include "DxUi.ScrollMotion.h"

#include <DxUi/Failure.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <optional>

// Render effects (W5.3): Control's transform, opacity and clip setters, hit testing through them, and their frames. The paint,
// the painted extent and the sampling are in DxUi.cpp beside the paint region they feed.
namespace DxUi
{
void Control::RenderEffectsDeleter::operator()(RenderEffects* effects) const noexcept
{
    delete effects;
}

namespace
{
using Detail::MotionToken;

[[nodiscard]] constexpr MotionToken TokenOf(PropertyMotion motion) noexcept
{
    switch (motion)
    {
        case PropertyMotion::SpringMicro: return MotionToken::SpringMicro;
        case PropertyMotion::SpringSpatial: return MotionToken::SpringSpatial;
        case PropertyMotion::CurveFade: return MotionToken::CurveFade;
        case PropertyMotion::CurvePage: return MotionToken::CurvePage;
        case PropertyMotion::Immediate:
        case PropertyMotion::SpringControl:
        default: return MotionToken::SpringControl;
    }
}

[[nodiscard]] constexpr std::array<float, 6u> MatrixValues(const D2D1_MATRIX_3X2_F& m) noexcept
{
    return {m._11, m._12, m._21, m._22, m._31, m._32};
}

[[nodiscard]] constexpr std::array<float, 6u> ClipValues(const D2D1_ROUNDED_RECT& clip) noexcept
{
    return {clip.rect.left, clip.rect.top, clip.rect.right, clip.rect.bottom, (std::max)(0.0f, clip.radiusX), (std::max)(0.0f, clip.radiusY)};
}

// Whether `point` (in the coordinates of `clip`) lies inside the rounded rectangle.
[[nodiscard]] bool PointInRoundedRect(const D2D1_ROUNDED_RECT& clip, D2D1_POINT_2F point) noexcept
{
    const D2D1_RECT_F r = clip.rect;
    if (! (point.x >= r.left && point.x < r.right && point.y >= r.top && point.y < r.bottom))
        return false;
    const float rx = (std::min)(clip.radiusX, (r.right - r.left) * 0.5f);
    const float ry = (std::min)(clip.radiusY, (r.bottom - r.top) * 0.5f);
    if (! (rx > 0.0f) || ! (ry > 0.0f))
        return true;
    // Inside a corner's square, the point must lie inside the corner's ellipse.
    const float cx = point.x < r.left + rx ? r.left + rx : (point.x > r.right - rx ? r.right - rx : point.x);
    const float cy = point.y < r.top + ry ? r.top + ry : (point.y > r.bottom - ry ? r.bottom - ry : point.y);
    const float dx = (point.x - cx) / rx;
    const float dy = (point.y - cy) / ry;
    return dx * dx + dy * dy <= 1.0f;
}
} // namespace

// Allocation failure is fatal (Core_FailureHandling.md).
Control::RenderEffects& RenderEffectsAccess::Ensure(Control& control) noexcept
{
    try
    {
        if (! control._sideState)
            control._sideState = std::make_unique<Control::SideState>();
        if (! control._sideState->effects)
            control._sideState->effects.reset(new Control::RenderEffects());
        return *control._sideState->effects;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void RenderEffectsAccess::NoteShownExtent(Control& control, Control::RenderEffects& effects) noexcept
{
    if (ControlHost* const host = control._host)
    {
        PaintExtentAccess::AddEffectExtentAt(*host, control, effects.shownUs);
        effects.shownUs = Detail::AnimationClockUs(host->GetAnimationTickMs());
    }
    if (control._parent)
        PaintExtentAccess::ExtentChanged(*control._parent);
}

// One render-effect assignment (UI_ControlsAndLayout.md, "Render effects"). An equal target is Detail::AssignAnimated's no-op
// (no invalidation; a motion in flight keeps its velocity). Otherwise the pixels the subtree shows now (its extent under the
// effects of the frame on screen) join the region first, then the value moves: at once (PropertyMotion::Immediate, or no
// host) with `affects` routed once, or through AssignAnimated under the token, whose routing adds the new extent. `moved` is
// the class of the effect (MotionClass::Fade for the opacity, Spatial for the transform and the clip).
template <typename Field, typename Target>
void RenderEffectsAccess::Assign(Control& control,
                                 Control::RenderEffects& effects,
                                 Field& field,
                                 const Target& target,
                                 PropertyMotion motion,
                                 MotionClass moved,
                                 Control::Affects affects) noexcept
{
    if (AssignEquality::Same(field.Target(), target))
    {
        static_cast<void>(Detail::AssignAnimated(control, field, target, TokenOf(motion), affects));
        return;
    }
    NoteShownExtent(control, effects);
    // A transform or clip moves content under a resting mouse: the next tick resolves its hover (opacity does not). The mark
    // runs no application code; its wake is asked last, under the lifetime token, since routing and the wake both can.
    ControlHost* const host        = control._host;
    const bool hoverMarked         = host && HasAffects(affects, Control::Affects::Hit) && host->MarkEffectHoverDue();
    const std::weak_ptr<int> alive = control._lifetimeToken;
    if (motion == PropertyMotion::Immediate || ! host)
    {
        field.Snap(target);
        control.RouteAffects(affects);
    }
    else
    {
        // A motion named by the application moves also on a control not painted yet (W5.4 review L3 is for state changes). Judged
        // by what it moves, whatever token the application named: an opacity fades, a transform or a clip moves geometry.
        const MotionPolicy judged = Detail::PolicyOfClass(Detail::HostMotionPolicy(*host), moved);
        static_cast<void>(Detail::AssignAnimated(control, field, target, TokenOf(motion), affects, Detail::BeforeFirstPaint::Moves, &judged));
    }
    if (hoverMarked && ! alive.expired() && control._host == host)
        host->AskEffectHoverWake();
}

void Control::SetRenderTransform(const D2D1_MATRIX_3X2_F& transform, PropertyMotion motion) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto target = MatrixValues(transform);
    if (! Detail::IsFiniteTarget(target))
        return;
    if (! RenderEffectsAccess::Has(*this) && target == MatrixValues(D2D1::Matrix3x2F::Identity()))
        return;
    RenderEffects& effects = RenderEffectsAccess::Ensure(*this);
    RenderEffectsAccess::Assign(*this, effects, effects.transform, target, motion, MotionClass::Spatial, Affects::Paint | Affects::Hit);
}

D2D1_MATRIX_3X2_F Control::GetRenderTransform() const noexcept
{
    if (! RenderEffectsAccess::Has(*this))
        return D2D1::Matrix3x2F::Identity();
    const auto m = _sideState->effects->transform.Target();
    return D2D1::Matrix3x2F(m[0], m[1], m[2], m[3], m[4], m[5]);
}

void Control::SetOpacity(float opacity, PropertyMotion motion) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! std::isfinite(opacity))
        return;
    opacity = std::clamp(opacity, 0.0f, 1.0f);
    if (! RenderEffectsAccess::Has(*this) && opacity == 1.0f)
        return;
    RenderEffects& effects = RenderEffectsAccess::Ensure(*this);
    // Opacity changes pixels only: hit testing ignores it, and no geometry moves.
    RenderEffectsAccess::Assign(*this, effects, effects.opacity, opacity, motion, MotionClass::Fade, Affects::Paint);
}

float Control::GetOpacity() const noexcept
{
    return RenderEffectsAccess::Has(*this) ? _sideState->effects->opacity.Target() : 1.0f;
}

void Control::SetClip(const D2D1_RECT_F& clip, PropertyMotion motion) noexcept
{
    ApplyClip(D2D1::RoundedRect(clip, 0.0f, 0.0f), motion);
}

void Control::ApplyClip(const D2D1_ROUNDED_RECT& clip, PropertyMotion motion) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto target = ClipValues(clip);
    if (! Detail::IsFiniteTarget(target))
        return;
    RenderEffects& effects = RenderEffectsAccess::Ensure(*this);
    if (! effects.hasClip)
    {
        // Nothing to move from: the first clip is taken at once.
        RenderEffectsAccess::NoteShownExtent(*this, effects);
        effects.hasClip = true;
        effects.clip.Snap(target);
        ControlHost* const host        = _host;
        const bool hoverMarked         = host && host->MarkEffectHoverDue();
        const std::weak_ptr<int> alive = _lifetimeToken;
        RouteAffects(Affects::Paint | Affects::Hit);
        if (hoverMarked && ! alive.expired() && _host == host)
            host->AskEffectHoverWake();
        return;
    }
    RenderEffectsAccess::Assign(*this, effects, effects.clip, target, motion, MotionClass::Spatial, Affects::Paint | Affects::Hit);
}

void Control::ClearClip() noexcept
{
    const Failure::Scope outerFailureScope;
    if (! RenderEffectsAccess::Has(*this) || ! _sideState->effects->hasClip)
        return;
    RenderEffects& effects = *_sideState->effects;
    RenderEffectsAccess::NoteShownExtent(*this, effects);
    effects.hasClip = false;
    effects.clip.Snap({});
    effects.clipGeometry.reset();
    effects.clipGeometryFactory    = nullptr;
    ControlHost* const host        = _host;
    const bool hoverMarked         = host && host->MarkEffectHoverDue();
    const std::weak_ptr<int> alive = _lifetimeToken;
    RouteAffects(Affects::Paint | Affects::Hit);
    if (hoverMarked && ! alive.expired() && _host == host)
        host->AskEffectHoverWake();
}

std::optional<D2D1_ROUNDED_RECT> Control::GetClip() const noexcept
{
    if (! RenderEffectsAccess::Has(*this) || ! _sideState->effects->hasClip)
        return std::nullopt;
    const auto c = _sideState->effects->clip.Target();
    return D2D1::RoundedRect(D2D1::RectF(c[0], c[1], c[2], c[3]), c[4], c[5]);
}

namespace
{
// `point` in the parent's coordinates to the control's own, through the inverse of its transform; false when it misses (a
// non-invertible transform, or outside the clip unless `overlay`).
[[nodiscard]] bool MapPointIntoEffects(const Control& control, bool overlay, D2D1_POINT_2F& point) noexcept
{
    const RenderEffectsAccess::Sample sample = RenderEffectsAccess::Current(control);
    if (! sample.invertible)
        return false;
    if (sample.transformed)
    {
        const D2D1_MATRIX_3X2_F& m = sample.matrix;
        const float det            = m._11 * m._22 - m._12 * m._21;
        const float x              = point.x - m._31;
        const float y              = point.y - m._32;
        point                      = D2D1::Point2F((x * m._22 - y * m._21) / det, (y * m._11 - x * m._12) / det);
    }
    return overlay || ! sample.clip || PointInRoundedRect(sample.clipRect, point);
}
} // namespace

Control* RenderEffectsAccess::HitTest(Control& control, D2D1_POINT_2F point)
{
    if (Has(control) && ! MapPointIntoEffects(control, false, point))
        return nullptr;
    return control.HitTest(point);
}

Control* RenderEffectsAccess::HitTestOverlay(Control& control, D2D1_POINT_2F point)
{
    if (Has(control) && ! MapPointIntoEffects(control, true, point))
        return nullptr;
    return control.HitTestOverlay(point);
}

bool RenderEffectsAccess::AnyAlive() noexcept
{
    return Detail::g_renderEffectsAlive.load(std::memory_order_relaxed) != 0u;
}

// Outermost first: the ancestors' inverse transforms, then the control's own (recursion: no allocation).
bool RenderEffectsAccess::MapPointDown(const Control& control, const Control* above, D2D1_POINT_2F& point) noexcept
{
    if (const Control* const parent = control._parent; parent && parent != above && ! MapPointDown(*parent, above, point))
        return false;
    return ! Has(control) || MapPointIntoEffects(control, true, point);
}

bool RenderEffectsAccess::MapPointInto(const Control& target, D2D1_POINT_2F& point, const Control* above) noexcept
{
    if (! AnyAlive() || &target == above)
        return true;
    return MapPointDown(target, above, point) && std::isfinite(point.x) && std::isfinite(point.y);
}

D2D1_MATRIX_3X2_F RenderEffectsAccess::ToHost(const Control& control) noexcept
{
    D2D1::Matrix3x2F toHost = D2D1::Matrix3x2F::Identity();
    for (const Control* node = &control; node; node = node->_parent)
    {
        if (Has(*node))
            if (const Sample sample = Current(*node); sample.transformed)
                toHost = toHost * *D2D1::Matrix3x2F::ReinterpretBaseType(&sample.matrix);
        // A ScrollPanel draws its content moved up by its offset, inside its own effects: the drawn offset, a rubber band's
        // overscroll included (W5.7; GetScrollOffset reports the offset inside the range).
        if (const auto* scroll = dynamic_cast<const ScrollPanel*>(node->_parent))
            toHost = toHost * D2D1::Matrix3x2F::Translation(0.0f, -Detail::ScrollFeelAccess::DrawnScrollOffset(*scroll));
    }
    return toHost;
}

namespace
{
[[nodiscard]] D2D1_POINT_2F TransformPoint(const D2D1_MATRIX_3X2_F& m, D2D1_POINT_2F p) noexcept
{
    return D2D1::Point2F(p.x * m._11 + p.y * m._21 + m._31, p.x * m._12 + p.y * m._22 + m._32);
}

// The inverse of the control's ToHost, or none when it is singular.
[[nodiscard]] std::optional<D2D1_MATRIX_3X2_F> FromHost(const Control& control) noexcept
{
    const D2D1_MATRIX_3X2_F m = RenderEffectsAccess::ToHost(control);
    const float det           = m._11 * m._22 - m._12 * m._21;
    if (! std::isfinite(det) || std::abs(det) <= 1.0e-9f)
        return std::nullopt;
    const float i11 = m._22 / det;
    const float i12 = -m._12 / det;
    const float i21 = -m._21 / det;
    const float i22 = m._11 / det;
    return D2D1::Matrix3x2F(i11, i12, i21, i22, -(m._31 * i11 + m._32 * i21), -(m._31 * i12 + m._32 * i22));
}
} // namespace

D2D1_POINT_2F RenderEffectsAccess::MapPointOut(const Control& control, D2D1_POINT_2F point) noexcept
{
    return TransformPoint(ToHost(control), point);
}

D2D1_RECT_F RenderEffectsAccess::MapRectOut(const Control& control, const D2D1_RECT_F& rect) noexcept
{
    return BoxOf(rect, ToHost(control));
}

D2D1_POINT_2F RenderEffectsAccess::MapPointIn(const Control& control, D2D1_POINT_2F point) noexcept
{
    const std::optional<D2D1_MATRIX_3X2_F> fromHost = FromHost(control);
    return fromHost ? TransformPoint(*fromHost, point) : point;
}

std::optional<D2D1_POINT_2F> RenderEffectsAccess::TryMapPointIn(const Control& control, D2D1_POINT_2F point) noexcept
{
    const std::optional<D2D1_MATRIX_3X2_F> fromHost = FromHost(control);
    if (! fromHost)
        return std::nullopt;
    return TransformPoint(*fromHost, point);
}

D2D1_RECT_F RenderEffectsAccess::MapRectIn(const Control& control, const D2D1_RECT_F& rect) noexcept
{
    const std::optional<D2D1_MATRIX_3X2_F> fromHost = FromHost(control);
    return fromHost ? BoxOf(rect, *fromHost) : rect;
}

D2D1_RECT_F RenderEffectsAccess::BoxOf(const D2D1_RECT_F& rect, const D2D1_MATRIX_3X2_F& transform) noexcept
{
    if (transform._11 == 1.0f && transform._12 == 0.0f && transform._21 == 0.0f && transform._22 == 1.0f)
        return D2D1::RectF(rect.left + transform._31, rect.top + transform._32, rect.right + transform._31, rect.bottom + transform._32);
    const auto map = [&](float x, float y) noexcept
    { return D2D1::Point2F(x * transform._11 + y * transform._21 + transform._31, x * transform._12 + y * transform._22 + transform._32); };
    const D2D1_POINT_2F corners[] = {map(rect.left, rect.top), map(rect.right, rect.top), map(rect.left, rect.bottom), map(rect.right, rect.bottom)};
    D2D1_RECT_F box               = D2D1::RectF(corners[0].x, corners[0].y, corners[0].x, corners[0].y);
    for (const D2D1_POINT_2F& corner : corners)
    {
        box.left   = (std::min)(box.left, corner.x);
        box.top    = (std::min)(box.top, corner.y);
        box.right  = (std::max)(box.right, corner.x);
        box.bottom = (std::max)(box.bottom, corner.y);
    }
    return box;
}

bool RenderEffectsAccess::Tick(Control& control, ControlHost& host, uint64_t nowTickMs)
{
    if (! Has(control))
        return control.Tick(host, nowTickMs);
    const std::weak_ptr<int> lifetime = control._lifetimeToken;
    const bool again                  = control.Tick(host, nowTickMs);
    if (lifetime.expired() || control._host != &host || ! Has(control))
        return again;
    Control::RenderEffects& effects = *control._sideState->effects;
    if (! Detail::AnyAnimated(effects.transform, effects.opacity, effects.clip))
        return again;
    // The frame on screen shows the effects sampled at shownUs: their extent joins the region before they move on.
    PaintExtentAccess::AddEffectExtentAt(host, control, effects.shownUs);
    effects.shownUs = Detail::AnimationClockUs(nowTickMs);
    if (control._parent)
        PaintExtentAccess::ExtentChanged(*control._parent);
    const bool geometry = ! effects.transform.IsAtRest() || (effects.hasClip && ! effects.clip.IsAtRest());
    if (geometry)
        static_cast<void>(host.MarkEffectHoverDue()); // read after the due ticks of this wake (RunScheduledTicks); no wake asked
    Detail::MovedAs transform(effects.transform, MotionClass::Spatial);
    Detail::MovedAs opacity(effects.opacity, MotionClass::Fade);
    Detail::MovedAs clip(effects.clip, MotionClass::Spatial);
    const bool moving = Detail::AdvanceAnimatedRouting(
        control, host, nowTickMs, geometry ? Control::Affects::Paint | Control::Affects::Hit : Control::Affects::Paint, transform, opacity, clip);
    return moving || again;
}
} // namespace DxUi
