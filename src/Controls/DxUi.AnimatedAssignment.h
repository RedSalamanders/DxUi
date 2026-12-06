#pragma once
// Animated assignment (performance and motion plan W5.2; Specs/UI/UI_ControlsAndLayout.md, "Animated assignment"). Library-
// internal: a control declares an animated field (AnimatedFloat for a scalar, AnimatedColor for a color) where it would
// declare the plain value, assigns it with AssignAnimated as it assigns a plain field with Assign, reads it in Paint with
// Value(host), and advances every animated field it has with one AdvanceAnimated call in its Tick. The base Control keeps
// nothing: a control without an animated field pays nothing. A stated class (MotionScheduleAccess::State) folds its fields
// into its StateMotion with StateAnimatedMotion.
#include "DxUi.Internal.h"
#include "Support/Motion.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>

namespace DxUi::Detail
{
// The motion core's clock: the host's animation clock, in microseconds.
[[nodiscard]] constexpr uint64_t AnimationClockUs(uint64_t tickMs) noexcept
{
    return tickMs * 1'000u;
}
[[nodiscard]] inline MotionPolicy HostMotionPolicy(const ControlHost& host) noexcept
{
    return MotionPolicy{host.GetTheme().reducedMotion};
}
[[nodiscard]] constexpr MotionRgba ToMotionRgba(const D2D1_COLOR_F& color) noexcept
{
    return MotionRgba{color.r, color.g, color.b, color.a};
}
[[nodiscard]] inline D2D1_COLOR_F ToBrushColor(const MotionRgba& color) noexcept
{
    return D2D1::ColorF(color.r, color.g, color.b, color.a);
}

[[nodiscard]] inline bool IsFiniteTarget(float value) noexcept
{
    return std::isfinite(value);
}
[[nodiscard]] inline bool IsFiniteTarget(const D2D1_COLOR_F& color) noexcept
{
    return IsFiniteColor(ToMotionRgba(color));
}

// One animated scalar: exactly one MotionValue (24 bytes).
class AnimatedFloat final
{
public:
    AnimatedFloat() noexcept = default;
    AnimatedFloat(float value, MotionToken token) noexcept : _motion(value, token)
    {
    }

    // The value at the host's animation clock; at rest exactly the target.
    [[nodiscard]] float Value(const ControlHost& host) const noexcept
    {
        return _motion.SampleAt(AnimationClockUs(host.GetAnimationTickMs())).value;
    }
    [[nodiscard]] float Target() const noexcept
    {
        return _motion.Target();
    }
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _motion.IsAtRest();
    }
    [[nodiscard]] const MotionValue& Motion() const noexcept
    {
        return _motion;
    }
    void Snap(float value) noexcept
    {
        _motion.Snap(value);
    }
    // At rest on its target.
    void Land() noexcept
    {
        _motion.Snap(_motion.Target());
    }
    // Toward `target` under `token`, value and velocity continuous; a change of token carries the motion's state across.
    void Retarget(float target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        _motion.Retarget(target, nowUs, policy, token);
    }
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        return _motion.Advance(nowUs, policy);
    }
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        return _motion.NextWake(nowUs);
    }
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return _motion.IsAtRest() ? 0u : _motion.SettleUs();
    }
    // A field has no delay: a motion that starts after now belongs to a clock that went back.
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept
    {
        return ! _motion.IsAtRest() && _motion.StartUs() > nowUs;
    }

private:
    MotionValue _motion{};
};
static_assert(sizeof(AnimatedFloat) == sizeof(MotionValue), "an animated scalar costs one MotionValue");

// One animated color: a MotionColor (four premultiplied channels, the exact target, its landing instant and the space; 128
// bytes). Value returns the straight color a brush takes, the channels divided back by alpha. The space is chosen when the
// color starts from rest and kept while it moves (MotionColor): a near pair in flight retargeted to a far color finishes in
// premultiplied sRGB, as BlendColor does.
class AnimatedColor final
{
public:
    AnimatedColor() noexcept = default;
    AnimatedColor(const D2D1_COLOR_F& value, MotionToken token) noexcept : _motion(ToMotionRgba(value), token)
    {
    }

    [[nodiscard]] D2D1_COLOR_F Value(const ControlHost& host) const noexcept
    {
        return ToBrushColor(_motion.SampleAt(AnimationClockUs(host.GetAnimationTickMs())));
    }
    [[nodiscard]] D2D1_COLOR_F Target() const noexcept
    {
        return ToBrushColor(_motion.Target());
    }
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _motion.IsAtRest();
    }
    [[nodiscard]] const MotionColor& Motion() const noexcept
    {
        return _motion;
    }
    void Snap(const D2D1_COLOR_F& value) noexcept
    {
        _motion.Snap(ToMotionRgba(value));
    }
    void Land() noexcept
    {
        _motion.Snap(_motion.Target());
    }
    void Retarget(const D2D1_COLOR_F& target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        _motion.Retarget(ToMotionRgba(target), token, nowUs, policy);
    }
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        return _motion.Advance(nowUs, policy);
    }
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        return _motion.NextWake(nowUs);
    }
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return _motion.SettleUs();
    }
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept
    {
        return _motion.StartsAfter(nowUs);
    }

private:
    MotionColor _motion{};
};
static_assert(sizeof(AnimatedColor) == sizeof(MotionColor), "an animated color costs one MotionColor");

// ---- The frame schedule (W3.4, "Unseen motion") ------------------------------------------------------------------------

// Folds the fields' motion into what a stated class's StateMotion reports (MotionScheduleAccess::State): `loop` becomes true
// if any field loops, `settleTickMs` the latest of its value and the fields' landing instants (host milliseconds, rounded
// up). A field at rest adds nothing. A stated class (the Button family, Slider, ProgressBar, ThroughputGraph, Tree, Grid) that
// declares animated fields calls it at the end of its StateMotion, after its own transitions, so a Tick that asks for more
// is put back with the fields' settle time and a held request is woken when they land.
template <typename... Fields> void StateAnimatedMotion(bool& loop, uint64_t& settleTickMs, const Fields&... fields) noexcept
{
    const auto fold = [&](uint64_t settleUs) noexcept
    {
        if (settleUs == UINT64_MAX)
            loop = true;
        else if (settleUs != 0u)
            settleTickMs = (std::max)(settleTickMs, (settleUs + 999u) / 1'000u);
    };
    (fold(fields.IsAtRest() ? 0u : fields.SettleUs()), ...);
}

// Whether any field moves.
template <typename... Fields> [[nodiscard]] bool AnyAnimated(const Fields&... fields) noexcept
{
    return (! fields.IsAtRest() || ...);
}

// The brush a Paint draws an animated color with: at rest the host's keyed brush for its target; while it moves one of the
// frame's transition brushes set to its value (TransitionBrushScope::ScratchBrush), never kept beyond the draw. Drawing an
// in-between color through the keyed brushes (GetSolidBrush, DrawRoundedRect and the like) adds a brush-cache entry for each
// new color, about one allocation a frame, even inside a TransitionBrushScope (measured over FX11).
[[nodiscard]] inline ID2D1SolidColorBrush* AnimatedBrush(const ControlHost& host, const AnimatedColor& field)
{
    if (field.IsAtRest())
        return host.GetSolidBrush(field.Target());
    return TransitionBrushScope::ScratchBrush(host, field.Value(host));
}

// Lands every field on its target at once. A control calls it where its motion must not survive (it leaves its host, it is
// disabled or hidden for good); the host drops the control's frame requests when it leaves, so a field left in flight would
// otherwise wait for the next host's first tick.
template <typename... Fields> void LandAnimated(Fields&... fields) noexcept
{
    (fields.Land(), ...);
}

namespace AnimatedAssignmentDetail
{
[[nodiscard]] inline MotionWake Earlier(const MotionWake& left, const MotionWake& right) noexcept
{
    if (left.kind == MotionWake::Kind::Frame || right.kind == MotionWake::Kind::None)
        return left;
    if (right.kind == MotionWake::Kind::Frame || left.kind == MotionWake::Kind::None)
        return right;
    return left.dueUs <= right.dueUs ? left : right;
}

// Asks `host` for what the fields need next and returns whether that is the next frame. Frames go through the motion
// schedule (MotionScheduleAccess::Request with the fields' settle tick, kMotionLoop for a loop), so the host holds them
// while the control cannot be seen. A field that only waits for a deadline (a steps curve between jumps, or due now to land)
// asks for one tick then (RequestAnimationAt, the due time rounded up to the host's millisecond), unless its class states its
// motion: a plain request would untag that class's motion request (W3.4: unknown work is never held), so a stated class asks
// for tagged frames instead.
template <typename... Fields> bool RequestWake(ControlHost& host, const Control& control, uint64_t nowUs, const Fields&... fields) noexcept
{
    MotionWake wake{};
    ((wake = Earlier(wake, fields.NextWake(nowUs))), ...);
    if (wake.kind == MotionWake::Kind::None)
        return false;
    if (MotionScheduleAccess::Facts stated; wake.kind == MotionWake::Kind::Deadline && ! MotionScheduleAccess::State(host, control, stated))
    {
        host.RequestAnimationAt(control, (wake.dueUs + 999u) / 1'000u);
        return false;
    }
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateAnimatedMotion(loop, settleTickMs, fields...);
    MotionScheduleAccess::Request(host, control, loop ? kMotionLoop : (std::max)(settleTickMs, host.GetAnimationTickMs()));
    return true;
}
} // namespace AnimatedAssignmentDetail

// Control::Assign for an animated field.
// - An equal target (AssignEquality::Same against the field's target) is no change: it returns false and routes nothing, so a
//   motion in flight keeps its velocity; a field in flight asks for its wake again (its request may have been dropped when
//   the control moved to another host).
// - A target with a non-finite component changes nothing at rest (false); a field in flight lands on its last finite target
//   once (routes `affects`, true).
// - A changed target retargets the field's motion under `token` from its current value and velocity, routes `affects` once
//   (Paint by default, never Layout: geometry moves through a transform; W5.3 passes what a transform field moves), then asks
//   the host for the field's next wake (RequestWake; nothing under reduced motion, where it has landed). A motion that
//   started on a clock ahead of the host's (a control moved to a host whose clock is behind) lands first. Without a host the
//   field takes the target at once. Returns true. Routing can run the application's code, which may destroy the control:
//   the wake is asked only while it lives.
template <typename Field, typename Target>
bool AssignAnimated(Control& control, Field& field, const Target& target, MotionToken token, Control::Affects affects = Control::Affects::Paint) noexcept
{
    ControlHost* const host = AssignAccess::Host(control);
    if (! IsFiniteTarget(target))
    {
        if (field.IsAtRest())
            return false;
        field.Land();
        AssignAccess::Route(control, affects);
        return true;
    }
    if (AssignEquality::Same(field.Target(), target))
    {
        if (host && ! field.IsAtRest())
            static_cast<void>(AnimatedAssignmentDetail::RequestWake(*host, control, AnimationClockUs(host->GetAnimationTickMs()), field));
        return false;
    }
    if (! host)
    {
        field.Snap(target);
        AssignAccess::Route(control, affects);
        return true;
    }
    const uint64_t nowUs = AnimationClockUs(host->GetAnimationTickMs());
    if (field.StartsAfter(nowUs))
        field.Land();
    field.Retarget(target, token, nowUs, HostMotionPolicy(*host));
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
    AssignAccess::Route(control, affects);
    if (lifetime.expired())
        return true;
    if (ControlHost* const current = AssignAccess::Host(control); current && ! field.IsAtRest())
        static_cast<void>(AnimatedAssignmentDetail::RequestWake(*current, control, AnimationClockUs(current->GetAnimationTickMs()), field));
    return true;
}

// The one call a control's Tick makes for all its animated fields: advances each to nowTickMs (a field lands at its settle
// instant, at once under reduced motion, and at once when its motion started on a clock ahead of this one), repaints the
// control once if any of them was moving (Control::RequestInvalidate, as the Ticks it replaces do: an attested paint
// invalidation with no accessibility geometry mark), asks the host for the fields' next wake (RequestWake) and returns
// whether that is the next frame (Tick's own return). Nothing moving: no paint, no request, false. Each frame repaints only:
// a field that moves geometry or hit testing (W5.3) needs a frame variant that routes what it moves.
template <typename... Fields> bool AdvanceAnimated(Control& control, ControlHost& host, uint64_t nowTickMs, Fields&... fields) noexcept
{
    const bool moved = (! fields.IsAtRest() || ...);
    if (! moved)
        return false;
    const uint64_t nowUs      = AnimationClockUs(nowTickMs);
    const MotionPolicy policy = HostMotionPolicy(host);
    const auto advance        = [&](auto& field) noexcept
    {
        if (field.StartsAfter(nowUs))
            field.Land();
        else
            static_cast<void>(field.Advance(nowUs, policy));
    };
    (advance(fields), ...);
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
    AssignAccess::InvalidateFrame(control);
    if (lifetime.expired())
        return false;
    return AnimatedAssignmentDetail::RequestWake(host, control, nowUs, fields...);
}

// ---- The animated color pairs of the W5.4 table ----------------------------------------------------------------------

// One color that a state change of a W5.4 row moves: the row (its Control and State change columns, verbatim), the painted
// field, the row's token, and the field's color before (false) and after (true) the change, from the control's own style
// resolver (or, where the resolver is private to its control's file, the palette fields its paint code reads). The one list
// of them: the perceptual-path gate enumerates it and W5.4 adds a row's colors here when it converts the row.
struct AnimatedColorPair final
{
    const char* control                                                     = "";
    const char* change                                                      = "";
    const char* field                                                       = "";
    MotionToken token                                                       = MotionToken::SpringMicro;
    D2D1_COLOR_F (*resolve)(const ThemePalette& theme, bool after) noexcept = nullptr;
};
[[nodiscard]] std::span<const AnimatedColorPair> GetAnimatedColorPairs() noexcept;
// The fill a popup menu paints behind a hovered, enabled item outside rainbow mode (DxUi.Menu.cpp, from the menu's own
// resolvers, which are private to that file).
[[nodiscard]] D2D1_COLOR_F ResolveMenuRowHighlightColor(const ThemePalette& theme) noexcept;
} // namespace DxUi::Detail
