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
#include <array>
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
template <size_t N> [[nodiscard]] bool IsFiniteTarget(const std::array<float, N>& values) noexcept
{
    return std::ranges::all_of(values, [](float value) noexcept { return std::isfinite(value); });
}

// One animated scalar: one MotionValue and the instant it lands (32 bytes). The landing instant is computed once per retarget
// (a spring's settle solve), as MotionColor keeps its own, so a frame of a moving field (its paint read, its Advance, its wake
// and its fold into StateAnimatedMotion) solves nothing: below that instant a spring is sampled by its closed form
// (MotionValue::SampleUnlanded), at it the field lands on its target. A timed motion's end is arithmetic and is sampled as
// the core samples it.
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
        return Sample(AnimationClockUs(host.GetAnimationTickMs())).value;
    }
    // The value and velocity at nowUs: what MotionValue::SampleAt gives, with no settle solve.
    [[nodiscard]] MotionSample Sample(uint64_t nowUs) const noexcept
    {
        if (_motion.IsAtRest())
            return MotionSample{_motion.Target(), 0.0f};
        if (! IsSpring())
            return _motion.SampleAt(nowUs);
        if (nowUs >= _settleUs)
            return MotionSample{_motion.Target(), 0.0f};
        return _motion.SampleUnlanded(nowUs);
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
        _settleUs = 0u;
    }
    // At rest on its target.
    void Land() noexcept
    {
        Snap(_motion.Target());
    }
    // Toward `target` under `token`, value and velocity continuous; a change of token carries the motion's state across. A
    // field retargeted at or after its landing instant, before an Advance landed it, lands first and starts from rest (unless
    // its motion started at this very instant: the same-instant rule).
    void Retarget(float target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        if (! _motion.IsAtRest() && nowUs >= _settleUs && nowUs > _motion.StartUs())
            LandAtEnd(nowUs, policy);
        // A moving field into a looping, repeating, alternating or steps token restarts that curve from where it is, as a color
        // does (a retarget would carry its velocity into a Hermite segment that glides once and lands). Otherwise, below its
        // landing instant a spring's unlanded state is its sample: RetargetUnlanded continues from it with no solve, and the one
        // settle solve of the retarget is the new landing instant.
        if (! _motion.IsAtRest() && MotionRunsAsWhole(GetMotionSpec(token)))
            _motion.Restart(target, nowUs, policy, token);
        else
            _motion.RetargetUnlanded(target, nowUs, policy, token);
        _settleUs = _motion.IsAtRest() ? 0u : _motion.SettleUs();
    }
    // Lands the field once nowUs reaches its landing instant (or at once under reduced motion); returns whether it still moves.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        if (_motion.IsAtRest())
            return false;
        if (! policy.ShouldAnimate() || nowUs >= _settleUs)
        {
            LandAtEnd(nowUs, policy);
            return false;
        }
        return true;
    }
    // MotionValue::NextWake, with no settle solve. A motion that starts after now belongs to a clock ahead of this one (the
    // control moved to a host whose clock is behind): the next frame, whose tick lands it, never a wake at that start.
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        if (_motion.IsAtRest())
            return MotionWake{};
        if (StartsAfter(nowUs))
            return MotionWake{MotionWake::Kind::Frame, 0u};
        if (! IsSpring())
            return _motion.NextWake(nowUs);
        if (nowUs >= _settleUs)
            return MotionWake{MotionWake::Kind::Deadline, nowUs}; // due now: it lands
        return MotionWake{MotionWake::Kind::Frame, 0u};
    }
    // The instant the field lands (UINT64_MAX for a loop); 0 at rest.
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return _motion.IsAtRest() ? 0u : _settleUs;
    }
    // A field has no delay: a motion that starts after now belongs to a clock that went back.
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept
    {
        return ! _motion.IsAtRest() && _motion.StartUs() > nowUs;
    }

private:
    [[nodiscard]] bool IsSpring() const noexcept
    {
        return GetMotionSpec(_motion.Token()).IsSpring();
    }
    // At rest where the motion ends: a spring on its target (no solve), a timed motion as the core lands it (arithmetic).
    void LandAtEnd(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        if (IsSpring())
            _motion.Snap(_motion.Target());
        else if (_motion.Advance((std::max)(nowUs, _settleUs), policy))
            _motion.Snap(_motion.Target()); // not reached: the landing instant is the core's own
        _settleUs = 0u;
    }

    MotionValue _motion{};
    uint64_t _settleUs = 0u; // the instant the motion lands, while it moves (UINT64_MAX for a loop)
};
static_assert(sizeof(AnimatedFloat) <= 32u, "an animated scalar costs one MotionValue and its landing instant");

// One animated color: a MotionColor (four premultiplied channels, the exact target, the color it last started from rest at,
// its landing instant and the space; 144 bytes). Value returns the straight color a brush takes, the channels divided back by
// alpha. The space is chosen when the color starts from rest and kept while it moves (MotionColor): a near pair in flight
// retargeted to a far color finishes in premultiplied sRGB, as BlendColor does.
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
    // MotionColor::NextWake; a motion that starts after now asks for the next frame, whose tick lands it (AnimatedFloat).
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        if (_motion.StartsAfter(nowUs))
            return MotionWake{MotionWake::Kind::Frame, 0u};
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

// N scalars moved as one field (W5.3: a transform's six components, a clip's rectangle and radii): one MotionValue each, all
// retargeted together under one token. The field is at rest when every component is; its target is their targets; it lands
// when its last component lands. Each component keeps its own spring, so a component that moves farther lands later.
template <size_t N> class AnimatedVector final
{
public:
    using Values              = std::array<float, N>;
    AnimatedVector() noexcept = default;
    AnimatedVector(const Values& values, MotionToken token) noexcept
    {
        for (size_t index = 0u; index < N; ++index)
            _motion[index] = MotionValue(values[index], token);
    }

    [[nodiscard]] Values SampleAt(uint64_t nowUs) const noexcept
    {
        Values values{};
        for (size_t index = 0u; index < N; ++index)
            values[index] = _motion[index].SampleAt(nowUs).value;
        return values;
    }
    [[nodiscard]] Values Value(const ControlHost& host) const noexcept
    {
        return SampleAt(AnimationClockUs(host.GetAnimationTickMs()));
    }
    [[nodiscard]] Values Target() const noexcept
    {
        Values values{};
        for (size_t index = 0u; index < N; ++index)
            values[index] = _motion[index].Target();
        return values;
    }
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return std::ranges::all_of(_motion, [](const MotionValue& motion) noexcept { return motion.IsAtRest(); });
    }
    void Snap(const Values& values) noexcept
    {
        for (size_t index = 0u; index < N; ++index)
            _motion[index].Snap(values[index]);
    }
    void Land() noexcept
    {
        for (MotionValue& motion : _motion)
            motion.Snap(motion.Target());
    }
    void Retarget(const Values& target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        for (size_t index = 0u; index < N; ++index)
            _motion[index].Retarget(target[index], nowUs, policy, token);
    }
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        bool moving = false;
        for (MotionValue& motion : _motion)
            moving = motion.Advance(nowUs, policy) || moving;
        return moving;
    }
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        MotionWake earliest{};
        for (const MotionValue& motion : _motion)
        {
            const MotionWake wake = motion.NextWake(nowUs);
            if (earliest.kind == MotionWake::Kind::Frame || wake.kind == MotionWake::Kind::None)
                continue;
            if (wake.kind == MotionWake::Kind::Frame || earliest.kind == MotionWake::Kind::None || wake.dueUs < earliest.dueUs)
                earliest = wake;
        }
        return earliest;
    }
    // The latest landing instant of a moving component (UINT64_MAX when one loops); 0 at rest.
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        uint64_t settle = 0u;
        for (const MotionValue& motion : _motion)
            if (! motion.IsAtRest())
                settle = (std::max)(settle, motion.SettleUs());
        return settle;
    }
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept
    {
        return std::ranges::any_of(_motion, [nowUs](const MotionValue& motion) noexcept { return ! motion.IsAtRest() && motion.StartUs() > nowUs; });
    }

private:
    std::array<MotionValue, N> _motion{};
};
static_assert(sizeof(AnimatedVector<6>) == 6u * sizeof(MotionValue), "an animated vector costs one MotionValue per component");

// ---- The frame schedule (W3.4, "Unseen motion") ------------------------------------------------------------------------

// Folds the fields' motion into what a stated class's StateMotion reports (MotionScheduleAccess::State): `loop` becomes true
// if any field loops, `settleTickMs` the latest of its value and the fields' landing instants (host milliseconds, rounded
// up). A field at rest adds nothing. A stated class (the Button family, Slider, ProgressBar, ThroughputGraph, Tree, Grid) that
// declares animated fields calls it at the end of its StateMotion, after its own transitions, so a Tick that asks for more
// is put back with the fields' settle time and a held request is woken when they land.
template <typename... Fields> void StateAnimatedMotion(bool& loop, uint64_t& settleTickMs, const Fields&... fields) noexcept
{
    // A moving field is told from one at rest by the field itself, not by its landing instant: one that lands at 0 us (a host
    // clock at 0) still states a settle tick, at least 1, since a settle tick of 0 means none.
    const auto fold = [&](bool moving, uint64_t settleUs) noexcept
    {
        if (! moving)
            return;
        if (settleUs == UINT64_MAX)
            loop = true;
        else
            settleTickMs = (std::max)(settleTickMs, (std::max)(uint64_t{1u}, (settleUs + 999u) / 1'000u));
    };
    (fold(! fields.IsAtRest(), fields.IsAtRest() ? 0u : fields.SettleUs()), ...);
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
// Fetch, then draw at once: a frame has 64 transition brushes (ControlHost::kTransitionBrushLimit), each request of the frame
// taking one no earlier request took; past them every request returns the one shared fallback brush set to its color, so a
// Paint that fetched two moving colors' brushes before drawing with either would draw both in the second color. Each such
// request is counted (WorkCounters frame.transitionBrushFallbacks).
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
// schedule (MotionScheduleAccess::RequestMotion with whether a field loops and the finite fields' settle tick), so the host
// holds them while the control cannot be seen and wakes a held control once at that settle tick, loop or not, so a finite
// field still lands beside a looping one. A field that only waits for a deadline (a steps curve between jumps, or due now
// to land) asks for one tick then, the due time rounded up to the host's millisecond (MotionScheduleAccess::RequestAt): a
// tagged deadline on a class that states its motion, held while unseen like its frames (a loop alone then wakes nothing),
// and a plain RequestAnimationAt on any other class; either way the earlier of the control's deadlines is kept, so a field
// assigned alone never delays another field's jump. So a steps field is ticked, and its control repainted, only at its
// jumps, whatever the class and whatever token it moved from. A motion that started on a clock ahead of the host's asks for
// the next frame (NextWake), whose tick lands it.
template <typename... Fields> bool RequestWake(ControlHost& host, const Control& control, uint64_t nowUs, const Fields&... fields) noexcept
{
    MotionWake wake{};
    ((wake = Earlier(wake, fields.NextWake(nowUs))), ...);
    if (wake.kind == MotionWake::Kind::None)
        return false;
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateAnimatedMotion(loop, settleTickMs, fields...);
    // 0: no finite field moves (a loop alone).
    const uint64_t settle = settleTickMs == 0u ? 0u : (std::max)(settleTickMs, host.GetAnimationTickMs());
    if (wake.kind == MotionWake::Kind::Deadline)
    {
        MotionScheduleAccess::RequestAt(host, control, (wake.dueUs + 999u) / 1'000u, loop, settle);
        return false;
    }
    MotionScheduleAccess::RequestMotion(host, control, loop, settle);
    return true;
}
} // namespace AnimatedAssignmentDetail

// Control::Assign for an animated field.
// - An equal target (AssignEquality::Same against the field's target) is no change: it returns false and routes nothing, so a
//   motion in flight keeps its velocity; a field in flight asks for its wake again (its request may have been dropped when
//   the control moved to another host). One whose motion started on a clock ahead of the host's lands on that target
//   instead, routes `affects` once and returns true.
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
        if (! host || field.IsAtRest())
            return false;
        const uint64_t nowUs = AnimationClockUs(host->GetAnimationTickMs());
        if (! field.StartsAfter(nowUs))
        {
            static_cast<void>(AnimatedAssignmentDetail::RequestWake(*host, control, nowUs, field));
            return false;
        }
        // Its motion started on a clock ahead of this host's: it lands on that target now (it showed its start meanwhile).
        field.Land();
        AssignAccess::Route(control, affects);
        return true;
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

// AdvanceAnimated whose moving frames route `frame` (W5.3): Affects::Paint is AdvanceAnimated itself; with Affects::Hit (a
// render transform or clip) a frame in which a field moves first moves the hit revision and marks UI Automation's geometry
// of the control (AssignAccess::InvalidateFrameGeometry), so AdvanceAnimated's repaint is the attested part of that move.
template <typename... Fields>
bool AdvanceAnimatedRouting(Control& control, ControlHost& host, uint64_t nowTickMs, Control::Affects frame, Fields&... fields) noexcept
{
    if (HasAffects(frame, Control::Affects::Hit) && (! fields.IsAtRest() || ...))
    {
        const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
        AssignAccess::InvalidateFrameGeometry(control);
        if (lifetime.expired())
            return false;
    }
    return AdvanceAnimated(control, host, nowTickMs, fields...);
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
