#pragma once
// Animated assignment (performance and motion plan W5.2; Specs/UI/UI_ControlsAndLayout.md, "Animated assignment"). Library-
// internal: a control declares an animated field (AnimatedFloat for a scalar, AnimatedColor for a color) where it would
// declare the plain value, assigns it with AssignAnimated as it assigns a plain field with Assign, reads it in Paint with
// Value(host), and advances every animated field it has with one AdvanceAnimated call in its Tick. The base Control keeps
// nothing: a control without an animated field pays nothing. A stated class (MotionScheduleAccess::State) folds its fields
// into its StateMotion with StateAnimatedMotion.
#include "DxUi.Internal.h"
#include "DxUi.MotionPolicy.h"
#include "Support/Motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <span>
#include <type_traits>

namespace DxUi::Detail
{
// The motion core's clock: the host's animation clock, in microseconds.
[[nodiscard]] constexpr uint64_t AnimationClockUs(uint64_t tickMs) noexcept
{
    return tickMs * 1'000u;
}
[[nodiscard]] inline MotionPolicy HostMotionPolicy(const ControlHost& host) noexcept
{
    return ThemeMotionPolicy(host.GetTheme());
}
// `policy` for a motion whose class the call names, whatever its token: everything plays where the policy plays that class,
// nothing where it does not. The motion core judges by the token's class (ClassOf); this is for a field whose token says
// otherwise (a transform on a fade token, an opacity on a spatial one).
[[nodiscard]] inline MotionPolicy PolicyOfClass(const MotionPolicy& policy, MotionClass moved) noexcept
{
    return MotionPolicy{! policy.Allows(moved)};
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

class AnimatedFloat;
class AnimatedColor;
template <size_t N> class AnimatedVector;

// ---- The shared motion probe (W5.4; Specs/UI/UI_ControlsAndLayout.md, "Control motion") ------------------------------------

// What a probe record's field is (MotionProbe::Start::kind).
enum class MotionFieldKind : uint8_t
{
    Scalar, // AnimatedFloat
    Color,  // AnimatedColor
    Vector, // AnimatedVector<N>
    Value,  // a raw MotionValue (MoveAnimated's overload)
};
template <typename Field> [[nodiscard]] constexpr MotionFieldKind KindOfField() noexcept
{
    if constexpr (std::is_same_v<Field, AnimatedFloat>)
        return MotionFieldKind::Scalar;
    else if constexpr (std::is_same_v<Field, AnimatedColor>)
        return MotionFieldKind::Color;
    else if constexpr (std::is_same_v<Field, MotionValue>)
        return MotionFieldKind::Value;
    else
        return MotionFieldKind::Vector;
}

#if DXUI_ENABLE_DIAGNOSTICS
// What tests and harness captures observe of every control's motion, in place of the per-control progress probes. A test seam:
// compiled only under DXUI_ENABLE_DIAGNOSTICS (W5.4 review L5), so a build without it reads no thread-local in any Sample or
// assignment. Installed for the calling thread (InstallMotionProbe); nothing is recorded or frozen while none is. Allocates
// nothing.
// - Starts: every AssignAnimated (any field kind) and MoveAnimated (also a raw MotionValue) that leaves its field moving records
//   one start (the control, the field, its kind, the token and the instant), so a test counts the MotionValue starts a state
//   change made per control and reads the field's own samples. A changed target that lands at once instead (reduced motion; a
//   hidden or disabled control; a control not yet painted on its host; MoveAnimated's landing) records a landing. Beyond
//   kCapacity records are counted and not kept (CountFor and FirstFor read the kept ones: a test clears the probe before each
//   change and checks count <= kCapacity).
// - Freezing: with frozenProgress in [0, 1], every moving field sampled on this thread for paint (AnimatedFloat::Sample and
//   Value, AnimatedColor::Value, AnimatedVector::SampleAt and Value, SampleMotionForPaint for a raw MotionValue) reads
//   start + frozenProgress * (target - start) per component (a color per channel in its motion's space), its start the value
//   it had when it last started or was retargeted: 0 shows the state before the change, 1 the state after it, 0.5 half way. A
//   field at rest reads its target. Freezing changes no Advance, landing or tick request.
struct MotionProbe final
{
    struct Start final
    {
        const Control* control      = nullptr;
        const void* field           = nullptr;
        const AnimatedFloat* scalar = nullptr; // the field when it is an animated scalar, else null
        MotionToken token           = MotionToken::SpringMicro;
        uint64_t nowUs              = 0u;
        bool landed                 = false; // a landing: the target taken at once, no motion
        MotionFieldKind kind        = MotionFieldKind::Scalar;
    };
    static constexpr size_t kCapacity = 128u;
    std::array<Start, kCapacity> starts{};
    size_t count         = 0u;
    float frozenProgress = -1.0f; // below 0: not frozen

    // Starts (landed false) or landings (true) recorded for `control`.
    [[nodiscard]] size_t CountFor(const Control& control, bool landed = false) const noexcept
    {
        size_t found = 0u;
        for (size_t index = 0u; index < (std::min)(count, kCapacity); ++index)
            found += starts[index].control == &control && starts[index].landed == landed ? 1u : 0u;
        return found;
    }
    // The first start recorded for `control`, if any.
    [[nodiscard]] const Start* FirstFor(const Control& control) const noexcept
    {
        for (size_t index = 0u; index < (std::min)(count, kCapacity); ++index)
            if (starts[index].control == &control && ! starts[index].landed)
                return &starts[index];
        return nullptr;
    }
    void Note(const Control& control, const void* field, const AnimatedFloat* scalar, MotionToken token, uint64_t nowUs, bool landed) noexcept
    {
        Note(control, field, scalar, token, nowUs, landed, MotionFieldKind::Scalar);
    }
    void Note(
        const Control& control, const void* field, const AnimatedFloat* scalar, MotionToken token, uint64_t nowUs, bool landed, MotionFieldKind kind) noexcept
    {
        if (count < kCapacity)
            starts[count] = Start{&control, field, scalar, token, nowUs, landed, kind};
        ++count;
    }
    void Clear() noexcept
    {
        count = 0u;
    }
    // The control released the motion block that held its fields (W5.4: a block is freed once every field has landed): its
    // kept records no longer name a field, so nothing reads freed memory through them.
    void Forget(const Control& control) noexcept
    {
        for (size_t index = 0u; index < (std::min)(count, kCapacity); ++index)
            if (starts[index].control == &control)
            {
                starts[index].field  = nullptr;
                starts[index].scalar = nullptr;
            }
    }
    // The same for one field that goes before its control's block (a TabControl's travelling tab picture holds its own).
    void ForgetField(const void* field) noexcept
    {
        for (size_t index = 0u; index < (std::min)(count, kCapacity); ++index)
            if (starts[index].field == field)
            {
                starts[index].field  = nullptr;
                starts[index].scalar = nullptr;
            }
    }
};
// The probe installed on this thread, if any.
inline thread_local MotionProbe* t_motionProbe = nullptr;
// Installs `probe` for the calling thread (null removes it) and returns the one it replaces.
inline MotionProbe* InstallMotionProbe(MotionProbe* probe) noexcept
{
    MotionProbe* const previous = t_motionProbe;
    t_motionProbe               = probe;
    return previous;
}
#endif

// The progress the installed probe freezes paint samples at (MotionProbe::frozenProgress); below 0, none (always, without
// DXUI_ENABLE_DIAGNOSTICS).
[[nodiscard]] inline float FrozenMotionProgress() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (const MotionProbe* const probe = t_motionProbe)
        return probe->frozenProgress;
#endif
    return -1.0f;
}
// Records a start (landed false) or a landing on the installed probe, if any (nothing without DXUI_ENABLE_DIAGNOSTICS).
inline void NoteMotion([[maybe_unused]] const Control& control,
                       [[maybe_unused]] const void* field,
                       [[maybe_unused]] const AnimatedFloat* scalar,
                       [[maybe_unused]] MotionToken token,
                       [[maybe_unused]] uint64_t nowUs,
                       [[maybe_unused]] bool landed,
                       [[maybe_unused]] MotionFieldKind kind) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (MotionProbe* const probe = t_motionProbe)
        probe->Note(control, field, scalar, token, nowUs, landed, kind);
#endif
}
// Tells the installed probe, if any, that `control` released the block holding its fields (MotionProbe::Forget).
inline void ForgetMotion([[maybe_unused]] const Control& control) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (MotionProbe* const probe = t_motionProbe)
        probe->Forget(control);
#endif
}
// Tells it that one field is destroyed before the block of its control (MotionProbe::ForgetField).
inline void ForgetMotionField([[maybe_unused]] const void* field) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (MotionProbe* const probe = t_motionProbe)
        probe->ForgetField(field);
#endif
}

// A moving MotionValue sampled for paint: SampleAt, or under the probe's frozen progress `start + progress * (target - start)`
// from where it last started or was retargeted (MotionProbe). The sample a control's Paint takes of a raw MotionValue (W5.4).
[[nodiscard]] inline MotionSample SampleMotionForPaint(const MotionValue& motion, uint64_t nowUs) noexcept
{
    if (motion.IsAtRest())
        return MotionSample{motion.Target(), 0.0f};
    if (const float frozen = FrozenMotionProgress(); frozen >= 0.0f)
    {
        const float start = motion.SampleUnlanded(motion.StartUs()).value;
        return MotionSample{start + frozen * (motion.Target() - start), 0.0f};
    }
    return motion.SampleAt(nowUs);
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
        // A harness capture at a chosen progress (MotionProbe): between where the motion started and its target.
        if (FrozenMotionProgress() >= 0.0f)
            return SampleMotionForPaint(_motion, nowUs);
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
        if (! policy.Allows(ClassOf(_motion.Token())) || nowUs >= _settleUs)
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
        // A harness capture at a chosen progress (MotionProbe): each channel between where it started and its target.
        if (const float frozen = FrozenMotionProgress(); frozen >= 0.0f && ! _motion.IsAtRest())
            return ToBrushColor(_motion.SampleAtProgress(frozen));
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
        // Each component as a paint samples it (SampleMotionForPaint: frozen under a harness capture).
        Values values{};
        for (size_t index = 0u; index < N; ++index)
            values[index] = SampleMotionForPaint(_motion[index], nowUs).value;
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

// A field advanced under the class of what it moves instead of its token's (PolicyOfClass): what a control passes to
// AdvanceAnimated and its variants in place of the field. Borrows the field for the call.
template <typename Field> class MovedAs final
{
public:
    MovedAs(Field& field, MotionClass moved) noexcept : _field(&field), _moved(moved)
    {
    }
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _field->IsAtRest();
    }
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept
    {
        return _field->StartsAfter(nowUs);
    }
    void Land() noexcept
    {
        _field->Land();
    }
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
    {
        return _field->Advance(nowUs, PolicyOfClass(policy, _moved));
    }
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept
    {
        return _field->NextWake(nowUs);
    }
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return _field->SettleUs();
    }

private:
    Field* _field;
    MotionClass _moved;
};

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
// frame's transition brushes set to its value (TransitionBrushScope::ScratchBrush), never kept beyond the draw. Outside a
// TransitionBrushScope, drawing an in-between color through the keyed brushes (GetSolidBrush, DrawRoundedRect and the like)
// adds a brush-cache entry for each new color, about one allocation a frame (measured over FX11); inside a noted-colors scope
// (W5.4) a color noted in between (MixMotionColor and the like) takes a transition brush and records no key, and any other
// color is keyed. Each request of a frame takes a transition brush no earlier request took; the pool grows once to the
// frame's need, at most ControlHost::kTransitionBrushPoolLimit, past which every request returns the one shared fallback
// brush set to its color (two fetched before drawing would draw in the second color), counted in WorkCounters
// frame.transitionBrushFallbacks.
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

// What the fields asked of the host they had before application code ran (W5.4 review A, M-A1): a frame (or a deadline)
// and, for frames, whether a field loops and the finite fields' settle tick, all read from the fields before that code ran,
// which may land the fields or free the block that holds them.
struct AskedWake final
{
    bool frame            = false; // RequestWake asked for the next frame
    bool loop             = false;
    uint64_t settleTickMs = 0u;
};
template <typename... Fields>
[[nodiscard]] AskedWake RequestWakeBefore(ControlHost& host, const Control& control, uint64_t nowUs, const Fields&... fields) noexcept
{
    AskedWake asked{};
    if (! (! fields.IsAtRest() || ...))
        return asked;
    StateAnimatedMotion(asked.loop, asked.settleTickMs, fields...);
    asked.frame = RequestWake(host, control, nowUs, fields...);
    return asked;
}
// After the application code: a control it moved to another host (whose clock may be behind) asks that host for the next
// frame, whose tick works out the fields' wake on its clock; nothing reads the fields here. Returns whether the control is
// still on `host`.
inline bool FollowWakeToHost(const ControlHost& host, const Control& control, const std::weak_ptr<int>& lifetime, const AskedWake& asked) noexcept
{
    if (lifetime.expired())
        return false;
    ControlHost* const current = AssignAccess::Host(control);
    if (current == &host)
        return true;
    if (current && (asked.frame || asked.loop || asked.settleTickMs != 0u))
        MotionScheduleAccess::RequestMotion(
            *current, control, asked.loop, asked.settleTickMs == 0u ? 0u : (std::max)(asked.settleTickMs, current->GetAnimationTickMs()));
    return false;
}
// The fields' wake, then `route()` (the repaint or routing of the change). Asking the wake can itself run the application's
// code (an embedded host's invalidation callback, when the schedule needs a sooner wake than the application last learned of),
// and so can the routing: either may destroy the control, move it to another host or land its fields. So the control's
// lifetime is taken before both, a control destroyed by the wake returns at once (nothing is routed, nothing is read), the
// fields are never touched after the wake, and `route()` runs on the host the control has then; FollowWakeToHost asks the
// host it has at the end. Returns whether the control is still on `host` and the fields asked it for the next frame.
template <typename Route, typename... Fields>
bool WakeThenRoute(ControlHost& host, Control& control, uint64_t nowUs, const Route& route, const Fields&... fields) noexcept
{
    const std::weak_ptr<int> lifetime = AssignAccess::Lifetime(control);
    const AskedWake asked             = RequestWakeBefore(host, control, nowUs, fields...);
    if (lifetime.expired())
        return false;
    route();
    return FollowWakeToHost(host, control, lifetime, asked) && asked.frame;
}
} // namespace AnimatedAssignmentDetail

// What AssignAnimated does with a changed target on a control not yet painted on its host (W5.4 review L3). Lands: a state set
// before the control is seen shows at once. Moves: a motion the application asked for by name (a render effect's
// PropertyMotion, W5.3) moves as on a painted control, since sliding a control in from off the view, where it was never
// painted, is what such a motion is for.
enum class BeforeFirstPaint : uint8_t
{
    Lands,
    Moves,
};

// Control::Assign for an animated field.
// - An equal target (AssignEquality::Same against the field's target) is no change: it returns false and routes nothing, so a
//   motion in flight keeps its velocity; a field in flight asks for its wake again (its request may have been dropped when
//   the control moved to another host). One whose motion started on a clock ahead of the host's lands on that target
//   instead, routes `affects` once and returns true.
// - A target with a non-finite component changes nothing at rest (false); a field in flight lands on its last finite target
//   once (routes `affects`, true).
// - A changed target retargets the field's motion under `token` from its current value and velocity, asks the host for the
//   field's next wake (RequestWake; nothing under reduced motion, where it has landed), then routes `affects` once (Paint by
//   default, never Layout: geometry moves through a transform; W5.3 passes what a transform field moves). A motion that
//   started on a clock ahead of the host's (a control moved to a host whose clock is behind) lands first. Without a host, and
//   on a control not yet painted on its host (W5.4, PaintExtentAccess::kPainted: a state set up before the first frame), the
//   field takes the target at once (the probe records a landing there), unless `beforeFirstPaint` is Moves. Returns true. Asking the wake and routing can
//   each run the application's code, which may destroy the control, move it or land its fields: the lifetime is taken before
//   both, a control destroyed by the wake is not routed, and the field is not touched after the wake (WakeThenRoute).
// - `policy`, when given, judges the motion in place of the host's (HostMotionPolicy): a page change's fade (W5.14),
//   or a render effect judged by what it moves (PolicyOfClass).
template <typename Field, typename Target>
bool AssignAnimated(Control& control,
                    Field& field,
                    const Target& target,
                    MotionToken token,
                    Control::Affects affects          = Control::Affects::Paint,
                    BeforeFirstPaint beforeFirstPaint = BeforeFirstPaint::Lands,
                    const MotionPolicy* policy        = nullptr) noexcept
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
    const AnimatedFloat* scalar = nullptr;
    if constexpr (std::is_same_v<Field, AnimatedFloat>)
        scalar = &field;
    // A control not yet painted on its host (W5.4): a state set before it is seen, such as values bound before the first
    // frame, lands at once with no motion. A loop has no end state to show: it starts as it would once painted (an
    // indeterminate ProgressBar set up before the first frame sweeps).
    if (beforeFirstPaint == BeforeFirstPaint::Lands && ! PaintExtentAccess::HasPainted(control) && token != MotionToken::CurveLoop &&
        token != MotionToken::CurveBlink)
    {
        field.Snap(target);
        NoteMotion(control, &field, scalar, token, 0u, true, KindOfField<Field>());
        AssignAccess::Route(control, affects);
        return true;
    }
    const uint64_t nowUs = AnimationClockUs(host->GetAnimationTickMs());
    if (field.StartsAfter(nowUs))
        field.Land();
    field.Retarget(target, token, nowUs, policy ? *policy : HostMotionPolicy(*host));
    NoteMotion(control, &field, scalar, token, nowUs, field.IsAtRest(), KindOfField<Field>());
    // The wake, then the routing (W5.4 review A, M-A1): both can run the application's code, which may destroy the control,
    // land or free the block that holds `field`, or move the control to another host (WakeThenRoute).
    static_cast<void>(AnimatedAssignmentDetail::WakeThenRoute(*host, control, nowUs, [&]() noexcept { AssignAccess::Route(control, affects); }, field));
    return true;
}

// The one call a control's Tick makes for all its animated fields: advances each to nowTickMs (a field lands at its settle
// instant, at once under reduced motion, and at once when its motion started on a clock ahead of this one), repaints the
// control once if any of them was moving (Control::RequestInvalidate, as the Ticks it replaces do: an attested paint
// invalidation with no accessibility geometry mark), asks the host for the fields' next wake (RequestWake) and returns
// whether that is the next frame (Tick's own return). Nothing moving: no paint, no request, false. Each frame repaints only:
// a field that moves geometry or hit testing (W5.3) needs a frame variant that routes what it moves.
namespace AnimatedAssignmentDetail
{
// AdvanceAnimated's steps under `policy`, with the frame's repaint `repaint()`.
template <typename Repaint, typename... Fields>
bool AdvanceAndRepaintUnder(
    const MotionPolicy& policy, Control& control, ControlHost& host, uint64_t nowTickMs, const Repaint& repaint, Fields&... fields) noexcept
{
    const bool moved = (! fields.IsAtRest() || ...);
    if (! moved)
        return false;
    const uint64_t nowUs = AnimationClockUs(nowTickMs);
    const auto advance   = [&](auto& field) noexcept
    {
        if (field.StartsAfter(nowUs))
            field.Land();
        else
            static_cast<void>(field.Advance(nowUs, policy));
    };
    (advance(fields), ...);
    // The wake, then the repaint (W5.4 review A, M-A1; WakeThenRoute). Inside a host's wake the wake asks no application code
    // (it hands its request over when the wake returns); a direct Tick call outside one (PageHost::Tick walking its pages, or an
    // application calling Tick) can.
    return WakeThenRoute(host, control, nowUs, repaint, fields...);
}
// Under the host's policy, which is read only when a field moves.
template <typename Repaint, typename... Fields>
bool AdvanceAndRepaint(Control& control, ControlHost& host, uint64_t nowTickMs, const Repaint& repaint, Fields&... fields) noexcept
{
    if (! (! fields.IsAtRest() || ...))
        return false;
    return AdvanceAndRepaintUnder(HostMotionPolicy(host), control, host, nowTickMs, repaint, fields...);
}
} // namespace AnimatedAssignmentDetail

template <typename... Fields> bool AdvanceAnimated(Control& control, ControlHost& host, uint64_t nowTickMs, Fields&... fields) noexcept
{
    return AnimatedAssignmentDetail::AdvanceAndRepaint(control, host, nowTickMs, [&control]() noexcept { AssignAccess::InvalidateFrame(control); }, fields...);
}

// AdvanceAnimated whose moving frames repaint only part of the control (W5.4: the TabControl's selection indicator repaints
// the strip of its header it crosses, never the page under it): `ink()`, called after the advance and before the repaint,
// returns the rectangle in DIPs that the frame changes (from where the last frame drew to where this one draws), and the frame
// is an attested ink invalidation of it. The same steps and answer as AdvanceAnimated otherwise. The Under form judges the
// fields by `policy` in place of the host's (a page change's fade, W5.14).
template <typename Ink, typename... Fields>
bool AdvanceAnimatedInkUnder(const MotionPolicy& policy, Control& control, ControlHost& host, uint64_t nowTickMs, const Ink& ink, Fields&... fields) noexcept
{
    const auto repaint = [&]() noexcept
    {
        // Moved to another host by the wake's application code: a whole repaint there (the ink is in `host`'s terms).
        if (AssignAccess::Host(control) != &host)
        {
            AssignAccess::InvalidateFrame(control);
            return;
        }
        const D2D1_RECT_F changed = ink();
        const AttestedInvalidation reported(&host);
        PaintExtentAccess::InvalidateInk(host, control, changed);
    };
    return AnimatedAssignmentDetail::AdvanceAndRepaintUnder(policy, control, host, nowTickMs, repaint, fields...);
}
// Under the host's policy, which is read only when a field moves.
template <typename Ink, typename... Fields>
bool AdvanceAnimatedInk(Control& control, ControlHost& host, uint64_t nowTickMs, const Ink& ink, Fields&... fields) noexcept
{
    if (! (! fields.IsAtRest() || ...))
        return false;
    return AdvanceAnimatedInkUnder(HostMotionPolicy(host), control, host, nowTickMs, ink, fields...);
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
