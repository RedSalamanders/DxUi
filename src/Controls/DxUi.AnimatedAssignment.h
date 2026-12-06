#pragma once
// Animated assignment (performance and motion plan W5.2; Specs/UI/UI_ControlsAndLayout.md, "Animated assignment"). Library-
// internal: a control declares an animated field (AnimatedFloat for a scalar, AnimatedColor for a color) where it would
// declare the plain value, assigns it with AssignAnimated as it assigns a plain field with Assign, reads it in Paint with
// Value(host), and advances every animated field it has with one AdvanceAnimated call in its Tick. The base Control keeps
// nothing: a control without an animated field pays nothing.
#include "DxUi.Internal.h"
#include "Support/Motion.h"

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

private:
    MotionValue _motion{};
};
static_assert(sizeof(AnimatedFloat) == sizeof(MotionValue), "an animated scalar costs one MotionValue");

// One animated color: a MotionColor (four premultiplied channels, the exact target and the space; 120 bytes). Value returns
// the straight color a brush takes, the channels divided back by alpha.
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

private:
    MotionColor _motion{};
};
static_assert(sizeof(AnimatedColor) == sizeof(MotionColor), "an animated color costs one MotionColor");

namespace AnimatedAssignmentDetail
{
// Asks `host` for what a field needs next: the next frame, one tick at a deadline (the host's clock is in milliseconds, so
// the due time rounds up), or nothing.
inline void RequestWake(ControlHost& host, const Control& control, const MotionWake& wake) noexcept
{
    if (wake.kind == MotionWake::Kind::Frame)
        host.RequestAnimation(control);
    else if (wake.kind == MotionWake::Kind::Deadline)
        host.RequestAnimationAt(control, (wake.dueUs + 999u) / 1'000u);
}

[[nodiscard]] inline MotionWake Earlier(const MotionWake& left, const MotionWake& right) noexcept
{
    if (left.kind == MotionWake::Kind::Frame || right.kind == MotionWake::Kind::None)
        return left;
    if (right.kind == MotionWake::Kind::Frame || left.kind == MotionWake::Kind::None)
        return right;
    return left.dueUs <= right.dueUs ? left : right;
}
} // namespace AnimatedAssignmentDetail

// Control::Assign for an animated field. An equal target (AssignEquality::Same against the field's target) is no change:
// it returns false and touches nothing, so a motion in flight keeps its velocity. A changed target retargets the field's
// motion under `token` from its current value and velocity, routes Affects::Paint once (never Layout: geometry moves
// through a transform, W5.3), then asks the host for the field's next wake (a frame while it moves; nothing under reduced
// motion, where it has landed). Without a host the field takes the target at once. Returns true. Routing can run the
// application's code, which may destroy the control: the wake is asked only while it lives.
template <typename Field, typename Target> bool AssignAnimated(Control& control, Field& field, const Target& target, MotionToken token) noexcept
{
    if (AssignEquality::Same(field.Target(), target))
        return false;
    ControlHost* const host = AssignAccess::Host(control);
    if (! host)
    {
        field.Snap(target);
        AssignAccess::Route(control, Control::Affects::Paint);
        return true;
    }
    const uint64_t nowUs = AnimationClockUs(host->GetAnimationTickMs());
    field.Retarget(target, token, nowUs, HostMotionPolicy(*host));
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
    AssignAccess::Route(control, Control::Affects::Paint);
    if (lifetime.expired())
        return true;
    if (ControlHost* const current = AssignAccess::Host(control))
        AnimatedAssignmentDetail::RequestWake(*current, control, field.NextWake(nowUs));
    return true;
}

// The one call a control's Tick makes for all its animated fields: advances each to nowTickMs (a field lands at its settle
// instant, or at once under reduced motion), routes Affects::Paint once if any of them moved into this frame, asks the host
// for the earliest deadline among those that wait, and returns true while any needs the next frame (Tick's own return).
// Nothing moving: no routing, no request, false.
template <typename... Fields> bool AdvanceAnimated(Control& control, ControlHost& host, uint64_t nowTickMs, Fields&... fields) noexcept
{
    const bool moved = (! fields.IsAtRest() || ...);
    if (! moved)
        return false;
    const uint64_t nowUs      = AnimationClockUs(nowTickMs);
    const MotionPolicy policy = HostMotionPolicy(host);
    (static_cast<void>(fields.Advance(nowUs, policy)), ...);
    MotionWake wake{};
    ((wake = AnimatedAssignmentDetail::Earlier(wake, fields.NextWake(nowUs))), ...);
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
    AssignAccess::Route(control, Control::Affects::Paint);
    if (lifetime.expired())
        return false;
    if (wake.kind == MotionWake::Kind::Deadline)
        AnimatedAssignmentDetail::RequestWake(host, control, wake);
    return wake.kind == MotionWake::Kind::Frame;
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
} // namespace DxUi::Detail
