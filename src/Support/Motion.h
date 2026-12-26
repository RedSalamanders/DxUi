#pragma once
// The motion core (performance and motion plan W5.1; Specs/UI/UI_ThemeAndTypography.md, "Motion"). Private: nothing here is
// public API. A MotionValue is one animated scalar: a spring in any of its three damping regimes, or a timed curve
// (cubic-bezier or steps, repeated and alternating), started after a delay, retargeted with continuous value and velocity, and
// sampled as a pure function of time. Time is microseconds on the host's animation clock; a test injects it through that
// clock (DebugSetAnimationClockForTest natively, AdvanceAnimation embedded). Every operation that moves a value consults the
// MotionPolicy: a value whose token's class (ClassOf) the policy does not allow lands on its target at once and asks for no
// tick. "Under reduced motion" below means that: every class under MotionMode::Remove, all but the fades under
// MotionMode::Reduce. The design-system tokens (Specs/DesignSystem/tokens.json, "motion") are mirrored by GetMotionSpec. A form
// that takes a MotionSpec is judged by the class of the value's token, not by the spec.
//
// Rules every caller relies on:
// - Time: every nowUs comes from one monotonic host clock, and every call is made on the owning thread. A retarget or a
//   token change at a nowUs earlier than the motion's start (a delay that has not ended) acts at the start instant, so the
//   rest of the delay is kept and a motion never moves back in time.
// - Spec: a value's spec is fixed between two starts. The token forms read it from the token; a form that takes a spec must
//   be given the same spec the value was started or retargeted with. The only ways to change it, SetToken(token, nowUs) and
//   the Retarget forms that take a new token or a second spec, sample the motion with the old spec first and continue with
//   the new one from that value and velocity.
// - Timed retarget: the velocity carried into the Hermite segment is limited to what the segment can absorb, |v0 * T| <=
//   3 |target - x0| for the token's duration T (the Fritsch-Carlson bound with an end tangent of 0). A velocity toward the
//   new target then gives a monotone segment that never passes the target; one pointing away goes beyond the start by at
//   most 7/25 |target - x0| and never passes the target. Velocity stays exactly continuous where the limit does not bite.
//   A timed retarget to the value the motion has at that instant lands at once (the limit leaves it no velocity).
// - Timed to spring: a velocity read from a timed motion and handed to a spring (a token or spec change, a retarget with a
//   spring token) is limited to omega |target - x0|, the largest a critically damped spring absorbs without passing its
//   target: a curve's slope has no bound where its time axis stands still (cubic-bezier(0, 0, ...) at its start). Toward
//   the target an under-damped token then passes it by a few percent of the remaining distance (its own overshoot and the
//   carried velocity); pointing away the value goes beyond its start by about a quarter of the distance at most.
// - A spring's own velocity is never limited: spring to spring keeps it exactly, and its overshoot is the token's damping.
// - Same instant: a change (any Retarget form, RetargetUnlanded, Restart) at the instant the motion started, or at the
//   instant an earlier change landed it, acts on the state before that earlier change, so two changes at one instant give
//   exactly what the last one alone gives from that state, whatever their kinds (spring, timed, a restart, a change that
//   landed). The value keeps for it the start value, the velocity before any limit and whether that velocity came from a
//   timed motion; every limit is applied when the motion is sampled. One exception: a last change whose target and spec are
//   those of the motion before the first would alone have kept that motion as it was, and that motion is gone; it continues
//   from the state at that instant instead (for a spring the same path up to the rounding of its stored start, for a timed
//   token a Hermite segment instead of the rest of its curve). SetToken after a change at the same instant makes that change
//   as if it had been made with the new token (a Restart included: restarted under the new token, with no velocity). A steps curve that jumps at its start
//   (jump-start, jump-both), changed at its start instant, so continues from the value before its jump: no design-system token jumps at its start.
// - Non-finite input: a non-finite target, start or velocity snaps the value to its last finite target (0 when it never had
//   one), and it asks for no tick.
// - Policy: SampleAt and NextWake take no MotionPolicy. A value moving when reduced motion turns on keeps asking for a frame
//   until the next Advance with the new policy, which lands it (one tick) and leaves NextWake at None.
#include <DxUi/FrameRuntime.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace DxUi::Detail
{
enum class MotionToken : uint16_t
{
    SpringMicro,
    SpringControl,
    SpringSpatial,
    CurvePage,
    CurveFade,
    CurveLoop,
    CurveBlink,
    Count,
};

enum class MotionEasing : uint8_t
{
    Linear,
    CubicBezier,
    Steps,
};

// CSS steps(): where the jumps fall within an iteration.
enum class MotionStepJump : uint8_t
{
    Start,
    End,
    None,
    Both,
};

inline constexpr uint16_t kMotionRepeatForever = 0u;

// What a token resolves to. A spring has durationUs 0; a timed curve has a nonzero duration.
struct MotionSpec
{
    float responseSeconds = 0.0f; // spring: the period of the undamped spring, 2*pi / omega
    float dampingRatio    = 1.0f; // spring: zeta; < 1 under-damped, 1 critical, > 1 over-damped
    uint32_t durationUs   = 0u;   // timed: one iteration
    MotionEasing easing   = MotionEasing::Linear;
    MotionStepJump jump   = MotionStepJump::End;
    uint16_t steps        = 1u;                       // timed steps(): the number of intervals
    float x1 = 0.0f, y1 = 0.0f, x2 = 1.0f, y2 = 1.0f; // timed cubic-bezier control points; x1 and x2 within [0, 1]
    uint16_t repeatCount = 1u;                        // timed: iterations; kMotionRepeatForever loops and never settles
    bool alternate       = false;                     // timed: every other iteration runs backwards
    uint32_t staggerUs   = 0u;                        // the delay between consecutive members of a staggered group
    float settleEpsilon  = 0.001f;                    // spring: the distance from the target at which it lands

    [[nodiscard]] constexpr bool IsSpring() const noexcept
    {
        return durationUs == 0u;
    }
    [[nodiscard]] friend constexpr bool operator==(const MotionSpec&, const MotionSpec&) noexcept = default;
};

// The design-system token's specification (tokens.json "motion").
[[nodiscard]] const MotionSpec& GetMotionSpec(MotionToken token) noexcept;
// The class of motion a token moves, which MotionPolicy::Allows judges: spring.micro and curve.fade fade; spring.spatial,
// curve.page and spring.control move in space; curve.loop and curve.blink loop. An unknown token is spatial (it lands
// under MotionMode::Reduce).
[[nodiscard]] constexpr MotionClass ClassOf(MotionToken token) noexcept
{
    switch (token)
    {
        case MotionToken::SpringMicro:
        case MotionToken::CurveFade: return MotionClass::Fade;
        case MotionToken::CurveLoop:
        case MotionToken::CurveBlink: return MotionClass::Loop;
        case MotionToken::SpringControl:
        case MotionToken::SpringSpatial:
        case MotionToken::CurvePage:
        case MotionToken::Count: return MotionClass::Spatial;
    }
    return MotionClass::Spatial;
}
// Whether a token's curve must run as a whole from rest: a loop, a repeat, an alternation or steps (not a spring). A value
// moving into such a token restarts the curve from where it is (MotionValue::Restart): retargeting would carry its velocity
// into a Hermite segment, which ignores easing, steps and repeats, so it would glide once and land instead of looping or
// stepping.
[[nodiscard]] bool MotionRunsAsWhole(const MotionSpec& spec) noexcept;
// index * token.staggerUs: the delay of the member at `index` of a staggered group.
[[nodiscard]] uint64_t MotionStaggerDelayUs(size_t index, MotionToken token) noexcept;

// ---- The curves, exposed for tests ------------------------------------------------------------------------------------

// The CSS cubic-bezier(x1, y1, x2, y2) at input progress t in [0, 1]: Newton's method on x(u) = t with a bisection
// fallback, to within 1e-9 of t. Replaces the 14-step bisection the library's easing used before W5.1.
[[nodiscard]] float SolveCubicBezier(float x1, float y1, float x2, float y2, float t) noexcept;
// dy/dx of the same curve at input progress t (the eased progress per unit of input progress).
[[nodiscard]] float CubicBezierSlope(float x1, float y1, float x2, float y2, float t) noexcept;
// CSS steps(steps, jump) of the input progress `elapsed / duration`, evaluated in integers so a jump falls on an exact
// microsecond.
[[nodiscard]] float EvaluateSteps(uint16_t steps, MotionStepJump jump, uint64_t elapsedUs, uint64_t durationUs) noexcept;

struct MotionSample
{
    float value    = 0.0f;
    float velocity = 0.0f; // value units per second
};

// A damped spring's displacement and velocity tauSeconds after it held displacement x0 and velocity v0.
[[nodiscard]] MotionSample EvaluateSpring(double omega, double zeta, double x0, double v0, double tauSeconds) noexcept;
// The time after which the displacement stays within epsilon of zero: the last instant at which |x| = epsilon, found on
// the one interval where |x| falls through epsilon for the last time (the descending side of the last hump whose peak
// exceeds epsilon) by a bracketed Newton iteration that returns the bracket's upper end, so the result is a true bound
// within a hundredth of a microsecond of the crossing. The closed-form bounds ln((|A|+|B|)/eps)/(zeta*omega) under-damped,
// 2 ln((|A| + 2|B|/(e*omega))/eps)/omega critical and ln((|C1|+|C2|)/eps)/|r1| over-damped only bracket the search.
// 0 when already within epsilon or for a non-finite input; infinity for a damping ratio <= 0.
[[nodiscard]] double SpringSettleSeconds(double omega, double zeta, double x0, double v0, double epsilon) noexcept;

// ---- Scrolling primitives (W5.7; Specs/UI/UI_InputAndAccessibility.md, "Scrolling feel") ------------------------------

struct DecaySample
{
    double value    = 0.0;
    double velocity = 0.0; // value units per second
};
// An exponential decay (a fling): x(t) = x0 + v0 tau (1 - e^(-t / tau)), v(t) = v0 e^(-t / tau). tauSeconds > 0.
[[nodiscard]] DecaySample EvaluateDecay(double x0, double v0, double tauSeconds, double tSeconds) noexcept;
// The instant |v(t)| falls to stopVelocity > 0: tau ln(|v0| / stopVelocity); 0 when |v0| <= stopVelocity or an input is not
// finite.
[[nodiscard]] double DecayStopSeconds(double v0, double tauSeconds, double stopVelocity) noexcept;
// The first instant the decay from x0 reaches `position`: -tau ln(1 - (position - x0) / (v0 tau)); infinity when it never
// does (the position lies behind x0 or beyond x0 + v0 tau, the decay's limit), 0 when it starts there.
[[nodiscard]] double DecayReachSeconds(double x0, double v0, double tauSeconds, double position) noexcept;
// The rubber band: an overscroll o (how far the pointer pulled the content past its edge) is shown as
// b(o) = o c D / (|o| c + D), for the viewport's dimension D > 0 along that axis and a coefficient c > 0. b is odd, strictly
// increasing, b(0) = 0, b'(0) = c and |b| < D, so it is invertible: o(b) = b D / (c (D - |b|)) for |b| < D. A displayed
// overscroll at or beyond D (not reachable through b) maps to the largest finite overscroll.
[[nodiscard]] double RubberBand(double overscroll, double dimension, double coefficient) noexcept;
[[nodiscard]] double RubberBandInverse(double displayed, double dimension, double coefficient) noexcept;
// The slope of the least-squares line through the points (timesUs[i], values[i]), in value units per second; 0 for fewer
// than two points, points that share one instant, or spans of different lengths. Times are taken relative to the first, so
// the absolute clock does not cost precision.
[[nodiscard]] double LeastSquaresVelocity(const uint64_t* timesUs, const double* values, size_t count) noexcept;

// ---- MotionValue ----------------------------------------------------------------------------------------------------

// What a value needs from the frame schedule next: nothing (at rest), the next frame, or one wake at a time (a delay, the
// next jump of a steps curve, the instant it lands). The host's request is in milliseconds; round dueUs up to reach it.
struct MotionWake
{
    enum class Kind : uint8_t
    {
        None,
        Frame,
        Deadline,
    };
    Kind kind      = Kind::None;
    uint64_t dueUs = 0u;
};

class MotionValue final
{
public:
    MotionValue() noexcept = default;
    MotionValue(float value, MotionToken token) noexcept : _target(std::isfinite(value) ? value : 0.0f), _token(static_cast<uint16_t>(token))
    {
    }

    // At rest at `value` (at the last finite target when `value` is not finite).
    void Snap(float value) noexcept;
    // Changes the token at nowUs. A moving value is sampled with the old token and continues toward where it was going with
    // the new one, from that value and velocity (a timed token limits the velocity as a retarget does, and a spring token
    // limits a velocity that comes from a timed one); one in a delay keeps its delay. At rest only the token changes.
    void SetToken(MotionToken token, uint64_t nowUs) noexcept;

    // Moves toward `target` from the value and velocity it has at nowUs, keeping both continuous (C1): a spring continues
    // from them; a timed token that is moving takes a cubic Hermite segment from (value, velocity) to (target, 0) over its
    // duration, with the velocity limited as the rules above say, and one at rest plays its curve. A target equal to where
    // the motion ends (for an even alternating count, where it began) keeps the motion as it is. Two changes at the same
    // instant give the motion the last one alone gives (the rule above). Under reduced motion it lands.
    void Retarget(float target, uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // The same, changing the token at nowUs: the motion is sampled with the old token and continues with `token`.
    void Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept;
    // The same under an explicit spec that the value keeps (it was started or retargeted with `spec`).
    void Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept;
    // The same, changing the spec from `current` (the one the value moves under) to `next`.
    void Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& current, const MotionSpec& next) noexcept;
    // Retarget with a new token, continuing from the unlanded state (SampleUnlanded): a spring past its own settle instant
    // continues from its closed form instead of its target. For a caller that keeps its own landing instant (MotionColor: a
    // channel of small amplitude settles alone before its siblings, and continuing it from its target would break the
    // premultiplied proportion of the four channels).
    void RetargetUnlanded(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept;
    // Starts `token`'s curve toward `target` from the (unlanded) value the motion has at nowUs, carrying no velocity (W5.2: a color
    // moving into a looping or steps token, so its four channels run that curve together). It keeps the velocity it had for a
    // second change at the same instant, which acts as if the restart had not happened. Under reduced motion, or with a
    // non-finite target, it lands.
    void Restart(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept;
    // Starts from rest at `from` delayUs after nowUs, holding `from` until then. Under reduced motion it lands.
    void Start(float from, float target, uint64_t nowUs, uint64_t delayUs, const MotionPolicy& policy) noexcept;
    void Start(float from, float target, uint64_t nowUs, uint64_t delayUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept;
    // Starts `token` at nowUs from `from` moving at `velocity` (per second) toward `target`, whatever the value was doing: a
    // motion handed over from outside the core (W5.7: a fling that reaches an edge bounces with the speed it had there; a
    // wheel notch during a fling continues from the fling's position and velocity). The velocity is not limited for a spring
    // token, as a spring's own never is; a timed token takes it as a timed retarget does. Under reduced motion, or with a
    // non-finite input, it lands on `target` (on its last finite target when `target` is not finite).
    void Launch(float from, float velocity, float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept;

    // The value and velocity at nowUs. Pure: the same instant gives the same sample whatever was sampled before.
    [[nodiscard]] MotionSample SampleAt(uint64_t nowUs) const noexcept;
    [[nodiscard]] MotionSample SampleAt(uint64_t nowUs, const MotionSpec& spec) const noexcept;
    // The same without testing whether a spring has landed (no settle solve): the spring's closed form at nowUs, however
    // close to its target. For a caller that keeps its own landing instant (MotionColor lands its four channels together, at
    // the latest of their settle instants, so no channel lands before the others). A timed motion past its end, and a value
    // at rest, sample as SampleAt does.
    [[nodiscard]] MotionSample SampleUnlanded(uint64_t nowUs) const noexcept;
    // Lands the value once nowUs reaches the instant it settles (or at once under reduced motion) and returns whether it still
    // moves. Landing changes no sample: a settled value samples at its target, which is where it lands.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept;
    bool Advance(uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept;
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept;
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs, const MotionSpec& spec) const noexcept;
    // The instant the value lands (its frame schedule's "settles at"); UINT64_MAX for a loop, the start time at rest.
    [[nodiscard]] uint64_t SettleUs() const noexcept;
    [[nodiscard]] uint64_t SettleUs(const MotionSpec& spec) const noexcept;

    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _mode == Mode::Rest;
    }
    // The target; at rest, the value.
    [[nodiscard]] float Target() const noexcept
    {
        return _target;
    }
    [[nodiscard]] MotionToken Token() const noexcept
    {
        return static_cast<MotionToken>(_token);
    }
    // The instant the motion started (or starts, after a delay); meaningless at rest. A caller that has no delay reads a
    // start after now as a clock that went back (W5.2: a control moved to a host whose animation clock is behind).
    [[nodiscard]] uint64_t StartUs() const noexcept
    {
        return _t0Us;
    }

private:
    enum class Mode : uint8_t
    {
        Rest,
        Spring,  // from the value _x0 at _t0Us toward _target, with the start velocity StartVelocity gives
        Timed,   // the token's curve from _x0 to _target, starting at _t0Us (it carries no velocity)
        Hermite, // a timed retarget: from (_x0, StartVelocity) to (_target, 0) over the token's duration
    };
    // _flags: what the state at _t0Us was before the change that started the motion (the same-instant rule). _x0 and _v0 are
    // always that state's value and velocity before any limit; the limits are applied where the motion is sampled.
    static constexpr uint8_t kFromTimed = 0x01u; // the velocity was read from a timed motion: a spring limits it (hand-off)
    static constexpr uint8_t kRestarted = 0x02u; // a Restart: the motion carries no velocity; _v0 serves a second change only
    static constexpr uint8_t kLandedAt  = 0x04u; // at rest since a change at _t0Us landed it; (_x0, _v0) is the state before
    [[nodiscard]] float FinalValue(const MotionSpec& spec) const noexcept;
    // The velocity the motion carries from _t0Us: _v0 under the timed (Hermite) or hand-off (spring from a timed motion) limit,
    // 0 for a curve or a restart.
    [[nodiscard]] double StartVelocity(const MotionSpec& spec) const noexcept;
    // The value, velocity and instant a change at nowUs continues from, and whether the velocity was read from a timed
    // motion: the stored state before the change at or before _t0Us (or at the instant a change landed it), else a sample
    // (with `unlanded`, a spring's closed form even past its settle instant).
    [[nodiscard]] MotionSample StateAt(uint64_t& nowUs, const MotionSpec& spec, bool unlanded, bool& fromTimed) const noexcept;
    void RetargetFrom(float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& current, const MotionSpec& next, bool unlanded) noexcept;
    // The closed form after the start and before the motion lands.
    [[nodiscard]] MotionSample Evaluate(uint64_t nowUs, const MotionSpec& spec) const noexcept;
    // Continues from `state` at atUs toward `target` under `spec`; fromTimed says the state was read from a timed motion.
    void Continue(float target, uint64_t atUs, MotionSample state, const MotionSpec& spec, bool fromTimed) noexcept;
    // At rest on `target` (state.value), keeping the state before the change for a second change at atUs.
    void LandAt(float target, uint64_t atUs, MotionSample state, bool fromTimed) noexcept;

    uint64_t _t0Us  = 0u;
    float _target   = 0.0f;
    float _x0       = 0.0f;
    float _v0       = 0.0f;
    uint16_t _token = 0u;
    Mode _mode      = Mode::Rest;
    uint8_t _flags  = 0u;
};
static_assert(sizeof(MotionValue) <= 24u, "a MotionValue is a per-field cost: keep it within 24 bytes");

// A fixed-capacity chain of motions: each segment starts from where the previous one landed, at the exact instant it landed,
// so the chain is the same at every frame rate. Holds at most kCapacity segments inline and never allocates.
class MotionSequence final
{
public:
    static constexpr size_t kCapacity = 4u;

    MotionSequence() noexcept = default;
    explicit MotionSequence(float value) noexcept : _value(value, MotionToken::SpringControl)
    {
    }

    void Clear(float value) noexcept;
    // False when the sequence already holds kCapacity segments.
    [[nodiscard]] bool Append(float target, MotionToken token, uint32_t delayUs = 0u) noexcept;
    // Starts the first segment at nowUs. On a value that is moving, a first segment without a delay is a retarget with its
    // token (value and velocity kept, under the retarget rules); a first segment with a delay starts from the value at nowUs
    // at rest, holding it through the delay.
    void Play(uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // Chains every segment that has come due by nowUs and returns whether any motion remains.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept;
    [[nodiscard]] MotionSample SampleAt(uint64_t nowUs) const noexcept
    {
        return _value.SampleAt(nowUs);
    }
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept;
    [[nodiscard]] bool IsAtRest() const noexcept
    {
        return _value.IsAtRest() && _next >= _count;
    }
    [[nodiscard]] const MotionValue& Value() const noexcept
    {
        return _value;
    }

private:
    struct Segment
    {
        float target      = 0.0f;
        uint32_t delayUs  = 0u;
        MotionToken token = MotionToken::SpringControl;
    };
    void StartSegment(uint64_t atUs, const MotionPolicy& policy) noexcept;

    MotionValue _value{};
    std::array<Segment, kCapacity> _segments{};
    uint8_t _count = 0u;
    uint8_t _next  = 0u;
};

// ---- Colors (W5.2; Specs/UI/UI_ThemeAndTypography.md, "Animated colors") ----------------------------------------------

// A straight (not premultiplied) color with gamma-encoded sRGB components, as a Direct2D brush takes it.
struct MotionRgba
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

struct OkLab
{
    float l = 0.0f;
    float a = 0.0f;
    float b = 0.0f;
};

// The space a color's four channels move in; both premultiplied by alpha, so a transparent end is all zeros and takes the
// other end's hue: (r*a, g*a, b*a, a) in gamma-encoded sRGB, or (L*a, A*a, B*a, a) in OKLab for a perceptual pair.
enum class MotionColorSpace : uint8_t
{
    PremultipliedSrgb,
    PremultipliedOkLab,
};

// tokens.json motion.color.perceptualThreshold: the deltaE_OK above which the sRGB midpoint of a pair is visibly off its
// perceptual midpoint (0.02, the just-noticeable difference CSS Color 4 uses in deltaE_OK), so the pair moves in OKLab.
inline constexpr float kMotionColorPerceptualThreshold = 0.02f;

// Ottosson's OKLab of a gamma-encoded sRGB color; components outside [0, 1] extend the transfer function by symmetry.
[[nodiscard]] OkLab SrgbToOkLab(float r, float g, float b) noexcept;
// The gamma-encoded sRGB color of an OKLab color, each component clamped to [0, 1], with the given alpha.
[[nodiscard]] MotionRgba OkLabToSrgb(const OkLab& lab, float alpha) noexcept;
[[nodiscard]] float OkLabDistance(const OkLab& left, const OkLab& right) noexcept;
// The four premultiplied channels of a straight color in `space`, and back (alpha at or below zero: transparent black;
// components clamped to [0, 1]).
[[nodiscard]] MotionRgba ToMotionChannels(const MotionRgba& straight, MotionColorSpace space) noexcept;
[[nodiscard]] MotionRgba FromMotionChannels(const MotionRgba& channels, MotionColorSpace space) noexcept;
// The straight color at `t` of a linear interpolation of the channels from `from` to `to` in `space`.
[[nodiscard]] MotionRgba InterpolateMotionColor(const MotionRgba& from, const MotionRgba& to, float t, MotionColorSpace space) noexcept;
// deltaE_OK between the premultiplied-sRGB midpoint of the pair and its premultiplied-OKLab midpoint.
[[nodiscard]] float MotionColorMidpointDifference(const MotionRgba& from, const MotionRgba& to) noexcept;
// OKLab when MotionColorMidpointDifference exceeds kMotionColorPerceptualThreshold, else premultiplied sRGB.
[[nodiscard]] MotionColorSpace ChooseMotionColorSpace(const MotionRgba& from, const MotionRgba& to) noexcept;

// Whether every component of a color is finite.
[[nodiscard]] bool IsFiniteColor(const MotionRgba& color) noexcept;

// One animated color: four MotionValues, one per premultiplied channel of its space, the exact straight target (what it
// samples at rest), the instant it lands, the color it last started from rest at and the space. Allocates nothing.
// - Space: chosen only when the color starts from rest, from the pair (rest color, new target). While it moves it keeps the
//   space it has, whatever the new target, so no moving state is ever converted between spaces; each channel retargets
//   through MotionValue::RetargetUnlanded (a spring or curve token) or MotionValue::Restart (below), which keep its value
//   and velocity continuous (from its unlanded state, so a channel of small amplitude past its own settle instant does not
//   continue from its target). Consequence: a near pair in flight retargeted to a far color finishes in premultiplied sRGB,
//   as BlendColor does today; the next start from rest takes the perceptual path again. A color retargeted at or after its
//   landing instant, before an Advance landed it, lands first and starts from rest.
// - Same instant: a retarget at the instant the color started from rest is a start from that rest color (the space chosen
//   again for (rest color, new target)); any other retarget at the instant of an earlier one acts, channel by channel, on the
//   state before that one (MotionValue's same-instant rule). Two retargets at one instant so give what the last one alone
//   gives, with MotionValue's one exception.
// - Tokens: a looping, repeating, alternating or steps token restarts every channel from its current value with no carried
//   velocity (MotionValue::Restart), so the four channels run the same curve and the color loops or steps as a whole.
// - Landing: the color lands as a whole at SettleUs, the latest instant any of its channels would land alone (computed when
//   it is retargeted); until then each channel is sampled by its closed form with no settle solve (SampleUnlanded), so no
//   channel lands before the others and a frame costs no solve. The premultiplied channels keep their exact proportion (the
//   straight color constant while only alpha moves) for a fade of one color from rest. More generally, while every channel
//   moves under one spring, or one curve from rest, with no velocity limit biting, the straight color is a mix in the space
//   of the colors the motion started from and was sent to, weighted by the alpha each contributes (never darker for lack of
//   alpha); from rest a critically damped spring or a curve keeps both weights non-negative. A Hermite or hand-off limit
//   that bites on some channels only moves them independently.
// - Non-finite: the target is always finite. A target with a non-finite component lands a moving color on its last finite
//   target and changes nothing at rest.
class MotionColor final
{
public:
    MotionColor() noexcept = default;
    MotionColor(const MotionRgba& value, MotionToken token) noexcept;

    // At rest at `value` in the space it has (on its last finite target when `value` is not finite).
    void Snap(const MotionRgba& value) noexcept;
    // An equal target keeps the motion as it is in flight (with the same token) and changes nothing at rest. Under reduced
    // motion it lands.
    void Retarget(const MotionRgba& target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept;
    // The straight color at nowUs; at rest exactly the target.
    [[nodiscard]] MotionRgba SampleAt(uint64_t nowUs) const noexcept;
    // The straight color `progress` (0 to 1) of the way, in Space(), from where each moving channel last started or was
    // retargeted to its target: a harness capture at a chosen progress (W5.4, Detail::MotionProbe). At rest the target.
    [[nodiscard]] MotionRgba SampleAtProgress(float progress) const noexcept;
    // The premultiplied channels and their velocities (per second) in Space() at nowUs.
    void SampleChannels(uint64_t nowUs, MotionRgba& value, MotionRgba& velocity) const noexcept;
    // Lands the whole color once nowUs reaches SettleUs (or at once under reduced motion); returns whether it still moves.
    bool Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept;
    [[nodiscard]] MotionWake NextWake(uint64_t nowUs) const noexcept;
    // The instant the color lands (UINT64_MAX for a loop; 0 at rest).
    [[nodiscard]] uint64_t SettleUs() const noexcept
    {
        return _settleUs;
    }
    [[nodiscard]] bool IsAtRest() const noexcept;
    // Whether a moving color started after nowUs: a color has no delay, so its clock went back.
    [[nodiscard]] bool StartsAfter(uint64_t nowUs) const noexcept;
    [[nodiscard]] const MotionRgba& Target() const noexcept
    {
        return _target;
    }
    [[nodiscard]] MotionColorSpace Space() const noexcept
    {
        return _space;
    }

private:
    void Land() noexcept;
    // Whether every moving channel starts at or after nowUs (all of them were changed at that instant).
    [[nodiscard]] bool StartsAtOrAfter(uint64_t nowUs) const noexcept;

    std::array<MotionValue, 4> _channels{};
    MotionRgba _target{};
    // The color the motion started from rest at, while _startedFromRest: a second retarget at the start instant starts from it.
    MotionRgba _from{};
    uint64_t _settleUs      = 0u;
    MotionColorSpace _space = MotionColorSpace::PremultipliedSrgb;
    bool _startedFromRest   = false;
};
static_assert(sizeof(MotionColor) <= 144u,
              "an animated color is four MotionValues, its target, the color it started from rest at, its landing instant and its space");
} // namespace DxUi::Detail
