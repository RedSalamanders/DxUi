#include "Support/Motion.h"

#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace DxUi::Detail
{
namespace
{
constexpr double kMicrosecondsPerSecond = 1'000'000.0;
constexpr uint64_t kNever               = (std::numeric_limits<uint64_t>::max)();
// The design system's motion tokens (Specs/DesignSystem/tokens.json, "motion"); keep the two in step.
constexpr uint32_t kStaggerUs  = 30'000u;
constexpr float kSettleEpsilon = 0.001f;
constexpr MotionSpec MakeSpring(float responseSeconds, float dampingRatio) noexcept
{
    MotionSpec spec{};
    spec.responseSeconds = responseSeconds;
    spec.dampingRatio    = dampingRatio;
    spec.staggerUs       = kStaggerUs;
    spec.settleEpsilon   = kSettleEpsilon;
    return spec;
}
constexpr MotionSpec MakeBezier(uint32_t durationUs, float x1, float y1, float x2, float y2) noexcept
{
    MotionSpec spec{};
    spec.durationUs    = durationUs;
    spec.easing        = MotionEasing::CubicBezier;
    spec.x1            = x1;
    spec.y1            = y1;
    spec.x2            = x2;
    spec.y2            = y2;
    spec.staggerUs     = kStaggerUs;
    spec.settleEpsilon = kSettleEpsilon;
    return spec;
}
constexpr MotionSpec MakeLoop(uint32_t durationUs) noexcept
{
    MotionSpec spec{};
    spec.durationUs    = durationUs;
    spec.easing        = MotionEasing::Linear;
    spec.repeatCount   = kMotionRepeatForever;
    spec.staggerUs     = kStaggerUs;
    spec.settleEpsilon = kSettleEpsilon;
    return spec;
}
constexpr MotionSpec MakeSteps(uint32_t durationUs, uint16_t steps, MotionStepJump jump) noexcept
{
    MotionSpec spec{};
    spec.durationUs    = durationUs;
    spec.easing        = MotionEasing::Steps;
    spec.steps         = steps;
    spec.jump          = jump;
    spec.repeatCount   = kMotionRepeatForever;
    spec.staggerUs     = kStaggerUs;
    spec.settleEpsilon = kSettleEpsilon;
    return spec;
}

constexpr std::array<MotionSpec, static_cast<size_t>(MotionToken::Count)> kMotionSpecs{
    MakeSpring(0.15f, 1.0f),                         // spring.micro: hover, press, focus washes; critically damped
    MakeSpring(0.30f, 0.86f),                        // spring.control: thumbs, knobs, indicators; a trace of overshoot
    MakeSpring(0.45f, 0.78f),                        // spring.spatial: panels, rows and pages that travel
    MakeBezier(250'000u, 0.0f, 0.0f, 0.0f, 1.0f),    // curve.page: 250 ms FastDecelerate
    MakeBezier(140'000u, 0.55f, 0.55f, 0.0f, 1.0f),  // curve.fade: 140 ms PointToPoint
    MakeLoop(2'000'000u),                            // curve.loop: 2 s linear, forever
    MakeSteps(1'060'000u, 2u, MotionStepJump::None), // curve.blink: 530 ms off, 530 ms on, forever
};

[[nodiscard]] constexpr uint64_t SaturatingAdd(uint64_t value, uint64_t delta) noexcept
{
    return value + (std::min)(delta, kNever - value);
}

[[nodiscard]] double Omega(const MotionSpec& spec) noexcept
{
    return spec.responseSeconds > 0.0f ? 2.0 * std::numbers::pi / static_cast<double>(spec.responseSeconds) : 0.0;
}

[[nodiscard]] bool IsCritical(double zeta) noexcept
{
    return std::fabs(zeta - 1.0) <= 1e-6;
}

// The bezier's polynomial coefficients: P(u) = ((a u + b) u + c) u for one coordinate with control points p1 and p2.
struct BezierAxis
{
    double a = 0.0, b = 0.0, c = 0.0;
    BezierAxis(double p1, double p2) noexcept : c(3.0 * p1)
    {
        b = 3.0 * (p2 - p1) - c;
        a = 1.0 - c - b;
    }
    [[nodiscard]] double At(double u) const noexcept
    {
        return ((a * u + b) * u + c) * u;
    }
    [[nodiscard]] double Slope(double u) const noexcept
    {
        return (3.0 * a * u + 2.0 * b) * u + c;
    }
};

// The parameter u at which the bezier's x reaches t.
[[nodiscard]] double SolveBezierParameter(const BezierAxis& x, double t) noexcept
{
    constexpr double kTolerance = 1e-9;
    double u                    = t;
    for (int iteration = 0; iteration < 8; ++iteration)
    {
        const double error = x.At(u) - t;
        if (std::fabs(error) < kTolerance)
            return u;
        const double slope = x.Slope(u);
        if (std::fabs(slope) < 1e-6)
            break;
        u -= error / slope;
        if (u < 0.0 || u > 1.0)
            break;
    }
    // Bisection: x(u) rises monotonically on [0, 1] when x1 and x2 are within [0, 1].
    double low  = 0.0;
    double high = 1.0;
    u           = t;
    for (int iteration = 0; iteration < 64; ++iteration)
    {
        const double value = x.At(u);
        if (std::fabs(value - t) < kTolerance)
            break;
        if (value < t)
            low = u;
        else
            high = u;
        u = (low + high) * 0.5;
    }
    return u;
}

[[nodiscard]] uint64_t SecondsToMicrosecondsCeil(double seconds) noexcept
{
    if (! (seconds > 0.0))
        return 0u;
    const double microseconds = std::ceil(seconds * kMicrosecondsPerSecond);
    return microseconds >= 1.8e19 ? kNever : static_cast<uint64_t>(microseconds);
}

[[nodiscard]] uint64_t Iterations(const MotionSpec& spec) noexcept
{
    return spec.repeatCount == kMotionRepeatForever ? 0u : spec.repeatCount;
}

// The start velocity of a timed retarget's Hermite segment: the carried velocity, limited to |v T| <= 3 |target - from| (the
// Fritsch-Carlson bound with an end tangent of 0), so the segment never passes the target and goes back past its start by at
// most 7/25 of the distance.
[[nodiscard]] double HermiteStartVelocity(float from, float velocity, float target, uint32_t durationUs) noexcept
{
    if (durationUs == 0u)
        return 0.0;
    const double seconds = static_cast<double>(durationUs) / kMicrosecondsPerSecond;
    const double limit   = 3.0 * std::fabs(static_cast<double>(target) - static_cast<double>(from)) / seconds;
    return (std::clamp)(static_cast<double>(velocity), -limit, limit);
}

// The velocity a spring takes over from a timed motion: the carried velocity, limited to omega |target - from|, the largest
// a critically damped spring absorbs without passing its target. A curve's slope has no bound where its time axis stands
// still (cubic-bezier(0, 0, ...) at its start), and a spring given that velocity would fly far past the target.
[[nodiscard]] double SpringHandOffVelocity(float from, float velocity, float target, double omega) noexcept
{
    const double limit = omega * std::fabs(static_cast<double>(target) - static_cast<double>(from));
    return (std::clamp)(static_cast<double>(velocity), -limit, limit);
}
} // namespace

const MotionSpec& GetMotionSpec(MotionToken token) noexcept
{
    const auto index = static_cast<size_t>(token);
    return kMotionSpecs[index < kMotionSpecs.size() ? index : static_cast<size_t>(MotionToken::SpringControl)];
}

uint64_t MotionStaggerDelayUs(size_t index, MotionToken token) noexcept
{
    const uint64_t stagger = GetMotionSpec(token).staggerUs;
    if (stagger != 0u && index > kNever / stagger)
        return kNever;
    return static_cast<uint64_t>(index) * stagger;
}

float SolveCubicBezier(float x1, float y1, float x2, float y2, float t) noexcept
{
    const float clamped = (std::clamp)(t, 0.0f, 1.0f);
    if (clamped <= 0.0f || clamped >= 1.0f)
        return clamped;
    const BezierAxis x(x1, x2);
    const BezierAxis y(y1, y2);
    return static_cast<float>(y.At(SolveBezierParameter(x, clamped)));
}

float CubicBezierSlope(float x1, float y1, float x2, float y2, float t) noexcept
{
    const BezierAxis x(x1, x2);
    const BezierAxis y(y1, y2);
    const double u = SolveBezierParameter(x, static_cast<double>((std::clamp)(t, 0.0f, 1.0f)));
    // At an end where x stands still (cubic-bezier(0, 0, ...) at 0) the slope is unbounded; keep it finite.
    return static_cast<float>(y.Slope(u) / (std::max)(x.Slope(u), 1e-6));
}

float EvaluateSteps(uint16_t steps, MotionStepJump jump, uint64_t elapsedUs, uint64_t durationUs) noexcept
{
    const uint64_t n = (std::max)(static_cast<uint64_t>(steps), uint64_t{1u});
    if (durationUs == 0u)
        return 1.0f;
    // CSS: the current step is floor(progress * steps), one more for a jump at the start; there are steps jumps (start, end),
    // steps + 1 (both) or steps - 1 (none); the step is clamped to them.
    uint64_t step = elapsedUs >= durationUs ? n : (elapsedUs * n) / durationUs;
    if (jump == MotionStepJump::Start || jump == MotionStepJump::Both)
        ++step;
    uint64_t jumps = n;
    if (jump == MotionStepJump::Both)
        jumps = n + 1u;
    else if (jump == MotionStepJump::None)
        jumps = n > 1u ? n - 1u : 1u;
    return static_cast<float>(static_cast<double>((std::min)(step, jumps)) / static_cast<double>(jumps));
}

namespace
{
// One spring motion's closed form in double precision: the displacement and velocity tau seconds after (x0, v0).
struct SpringTerms
{
    enum class Regime : uint8_t
    {
        Under,
        Critical,
        Over,
    };
    Regime regime = Regime::Critical;
    double omega  = 0.0;
    double a      = 0.0; // under: A; critical: A; over: C1
    double b      = 0.0; // under: B; critical: B; over: C2
    double rate   = 0.0; // under: zeta omega; critical: omega; over: r1
    double other  = 0.0; // under: omega_d; over: r2

    SpringTerms(double omegaIn, double zeta, double x0, double v0) noexcept : omega(omegaIn)
    {
        if (IsCritical(zeta))
        {
            regime = Regime::Critical;
            a      = x0;
            b      = v0 + omega * x0;
            rate   = omega;
        }
        else if (zeta < 1.0)
        {
            regime = Regime::Under;
            rate   = zeta * omega;
            other  = omega * std::sqrt(1.0 - zeta * zeta);
            a      = x0;
            b      = (v0 + rate * x0) / other;
        }
        else
        {
            regime            = Regime::Over;
            const double root = std::sqrt(zeta * zeta - 1.0);
            rate              = -omega * (zeta - root);
            other             = -omega * (zeta + root);
            a                 = (v0 - other * x0) / (rate - other);
            b                 = x0 - a;
        }
    }

    [[nodiscard]] std::pair<double, double> At(double tau) const noexcept
    {
        switch (regime)
        {
            case Regime::Critical:
            {
                const double decay = std::exp(-omega * tau);
                const double x     = (a + b * tau) * decay;
                return {x, b * decay - omega * x};
            }
            case Regime::Under:
            {
                const double decay  = std::exp(-rate * tau);
                const double cosine = std::cos(other * tau);
                const double sine   = std::sin(other * tau);
                const double wave   = a * cosine + b * sine;
                return {decay * wave, decay * (-rate * wave + other * (b * cosine - a * sine))};
            }
            case Regime::Over:
            {
                const double e1 = std::exp(rate * tau);
                const double e2 = std::exp(other * tau);
                return {a * e1 + b * e2, rate * a * e1 + other * b * e2};
            }
        }
        return {0.0, 0.0};
    }
};

// The last instant in [low, high] at which |x| falls to epsilon, where |x| decreases on [low, high], exceeds epsilon at low and
// is within it at high: Newton's method kept inside the bracket (bisection where it would leave it). Returns the bracket's
// upper end, at which |x| is within epsilon, so the result never comes before the crossing.
[[nodiscard]] double LastCrossing(const SpringTerms& spring, double low, double high, double epsilon) noexcept
{
    constexpr double kTolerance = 1e-8; // seconds: a hundredth of a microsecond
    double at                   = high;
    for (int iteration = 0; iteration < 80 && high - low > kTolerance; ++iteration)
    {
        const auto [x, v]   = spring.At(at);
        const double excess = std::fabs(x) - epsilon;
        if (excess > 0.0)
            low = at;
        else
            high = at;
        const double slope = x >= 0.0 ? v : -v; // d|x|/dt
        double next        = slope < 0.0 ? at - excess / slope : 0.5 * (low + high);
        if (! (next > low && next < high))
            next = 0.5 * (low + high);
        // Newton approaches from one side; step just across the crossing so the other end of the bracket closes too.
        next = (std::clamp)(next, low + 0.5 * kTolerance, (std::max)(high - 0.5 * kTolerance, low + 0.5 * kTolerance));
        at   = next;
    }
    return high;
}
} // namespace

MotionSample EvaluateSpring(double omega, double zeta, double x0, double v0, double tauSeconds) noexcept
{
    if (! (omega > 0.0))
        return MotionSample{};
    const auto [x, v] = SpringTerms(omega, zeta, x0, v0).At(tauSeconds);
    return MotionSample{static_cast<float>(x), static_cast<float>(v)};
}

double SpringSettleSeconds(double omega, double zeta, double x0, double v0, double epsilon) noexcept
{
    ++Work().frame.motionSpringSettleSolves;
    if (! (omega > 0.0) || ! (epsilon > 0.0) || ! std::isfinite(x0) || ! std::isfinite(v0) || ! std::isfinite(zeta))
        return 0.0;
    if (! (zeta > 0.0))
        return std::numeric_limits<double>::infinity();
    const SpringTerms spring(omega, zeta, x0, v0);
    const double start = std::fabs(x0);
    if (spring.regime == SpringTerms::Regime::Under)
    {
        // x = R e^{-at} cos(bt - phi): one hump per half period, the k-th peaking at bt - phi = k pi - delta (delta =
        // atan(a/b)) with |x| = R e^{-a t_k} cos(delta), then falling to the zero at bt - phi = k pi + pi/2. Find the last hump
        // whose peak exceeds epsilon; |x| falls through epsilon for the last time on its descending side.
        const double a         = spring.rate;
        const double b         = spring.other;
        const double amplitude = std::hypot(spring.a, spring.b);
        if (amplitude <= epsilon)
            return 0.0;
        const double envelopeS = std::log(amplitude / epsilon) / a; // R e^{-at} <= epsilon from here on
        const double phi       = std::atan2(spring.b, spring.a);
        const double delta     = std::atan(a / b);
        const double peakLimit = std::log(amplitude * (b / omega) / epsilon); // a t_k must stay below it for the peak to count
        const double last      = std::ceil((b * peakLimit / a + delta - phi) / std::numbers::pi) - 1.0;
        const double peakS     = (last * std::numbers::pi - delta + phi) / b;
        const double zeroS     = (last * std::numbers::pi + 0.5 * std::numbers::pi + phi) / b;
        if (! (zeroS > 0.0))
            return 0.0;
        const double low = (std::max)(peakS, 0.0);
        if (low == 0.0 && start <= epsilon)
            return 0.0;
        return LastCrossing(spring, low, (std::min)(zeroS, envelopeS), epsilon);
    }
    // Critical and over-damped: at most one zero and one extremum, the extremum after the zero; |x| decreases after it.
    double upper    = 0.0; // a closed-form bound past the crossing
    double zeroS    = -std::numeric_limits<double>::infinity();
    double extremeS = -std::numeric_limits<double>::infinity();
    if (spring.regime == SpringTerms::Regime::Critical)
    {
        // |x| <= (|A| + |B| t) e^{-w t} <= (|A| + 2|B|/(e w)) e^{-w t / 2}, since t e^{-w t / 2} <= 2 / (e w).
        const double amplitude = start + 2.0 * std::fabs(spring.b) / (std::numbers::e * omega);
        upper                  = amplitude > epsilon ? 2.0 * std::log(amplitude / epsilon) / omega : 0.0;
        if (spring.b != 0.0)
        {
            zeroS    = -spring.a / spring.b;
            extremeS = zeroS + 1.0 / omega;
        }
    }
    else
    {
        const double amplitude = std::fabs(spring.a) + std::fabs(spring.b);
        upper                  = amplitude > epsilon ? std::log(amplitude / epsilon) / std::fabs(spring.rate) : 0.0;
        const double ratio     = spring.a != 0.0 ? -spring.b / spring.a : 0.0;
        if (ratio > 0.0)
        {
            const double gap = spring.rate - spring.other;
            zeroS            = std::log(ratio) / gap;
            extremeS         = zeroS + std::log(spring.other / spring.rate) / gap;
        }
    }
    if (extremeS > 0.0)
    {
        if (std::fabs(spring.At(extremeS).first) > epsilon)
            return LastCrossing(spring, extremeS, (std::max)(upper, extremeS), epsilon);
        return zeroS > 0.0 && start > epsilon ? LastCrossing(spring, 0.0, zeroS, epsilon) : 0.0;
    }
    return start > epsilon ? LastCrossing(spring, 0.0, upper, epsilon) : 0.0;
}

// ---- Scrolling primitives (W5.7) -----------------------------------------------------------------------------------

DecaySample EvaluateDecay(double x0, double v0, double tauSeconds, double tSeconds) noexcept
{
    if (! (tauSeconds > 0.0) || ! (tSeconds > 0.0))
        return DecaySample{x0, tauSeconds > 0.0 ? v0 : 0.0};
    const double fade = std::exp(-tSeconds / tauSeconds);
    // -expm1 keeps 1 - e^(-t/tau) exact for a short time, where a subtraction would lose its digits.
    return DecaySample{x0 + (v0 * tauSeconds * -std::expm1(-tSeconds / tauSeconds)), v0 * fade};
}

double DecayStopSeconds(double v0, double tauSeconds, double stopVelocity) noexcept
{
    const double speed = std::fabs(v0);
    if (! std::isfinite(speed) || ! std::isfinite(tauSeconds) || ! (tauSeconds > 0.0) || ! (stopVelocity > 0.0) || speed <= stopVelocity)
        return 0.0;
    return tauSeconds * std::log(speed / stopVelocity);
}

double DecayReachSeconds(double x0, double v0, double tauSeconds, double position) noexcept
{
    const double distance = position - x0;
    if (distance == 0.0)
        return 0.0;
    const double reach = v0 * tauSeconds; // the decay's whole travel
    if (! std::isfinite(distance) || ! std::isfinite(reach) || ! (tauSeconds > 0.0) || reach == 0.0)
        return std::numeric_limits<double>::infinity();
    const double fraction = distance / reach; // in (0, 1) when it is reached
    if (! (fraction > 0.0) || fraction >= 1.0)
        return std::numeric_limits<double>::infinity();
    return -tauSeconds * std::log1p(-fraction);
}

double RubberBand(double overscroll, double dimension, double coefficient) noexcept
{
    if (! (dimension > 0.0) || ! (coefficient > 0.0) || ! std::isfinite(overscroll))
        return 0.0;
    return overscroll * coefficient * dimension / ((std::fabs(overscroll) * coefficient) + dimension);
}

double RubberBandInverse(double displayed, double dimension, double coefficient) noexcept
{
    if (! (dimension > 0.0) || ! (coefficient > 0.0) || ! std::isfinite(displayed))
        return 0.0;
    // |b| < D: a displayed overscroll at or past the asymptote is taken just inside it.
    const double magnitude  = (std::min)(std::fabs(displayed), dimension * (1.0 - 1e-9));
    const double overscroll = magnitude * dimension / (coefficient * (dimension - magnitude));
    return displayed < 0.0 ? -overscroll : overscroll;
}

double LeastSquaresVelocity(const uint64_t* timesUs, const double* values, size_t count) noexcept
{
    if (! timesUs || ! values || count < 2u)
        return 0.0;
    double meanT = 0.0;
    double meanX = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        meanT += static_cast<double>(timesUs[i] - timesUs[0]) * 1e-6;
        meanX += values[i] - values[0];
    }
    meanT /= static_cast<double>(count);
    meanX /= static_cast<double>(count);
    double covariance = 0.0;
    double variance   = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        const double t = (static_cast<double>(timesUs[i] - timesUs[0]) * 1e-6) - meanT;
        covariance += t * ((values[i] - values[0]) - meanX);
        variance += t * t;
    }
    if (! (variance > 0.0))
        return 0.0;
    const double slope = covariance / variance;
    return std::isfinite(slope) ? slope : 0.0;
}

// ---- MotionValue ----------------------------------------------------------------------------------------------------

void MotionValue::Snap(float value) noexcept
{
    // _target is always finite: it starts finite and only a finite value is ever stored in it.
    _target = std::isfinite(value) ? value : _target;
    _x0     = _target;
    _v0     = 0.0f;
    _mode   = Mode::Rest;
    _flags  = 0u;
}

void MotionValue::LandAt(float target, uint64_t atUs, MotionSample state, bool fromTimed) noexcept
{
    Snap(target);
    _t0Us  = atUs;
    _v0    = state.velocity;
    _flags = static_cast<uint8_t>(kLandedAt | (fromTimed ? kFromTimed : uint8_t{0u}));
}

void MotionValue::SetToken(MotionToken token, uint64_t nowUs) noexcept
{
    const MotionSpec& current = GetMotionSpec(Token());
    const MotionSpec& next    = GetMotionSpec(token);
    // A change at this instant landed the value: the token change applies to that change, as if made with the new token.
    const bool landedNow = _mode == Mode::Rest && (_flags & kLandedAt) != 0u && nowUs == _t0Us;
    if ((_mode == Mode::Rest && ! landedNow) || current == next)
    {
        _token = static_cast<uint16_t>(token);
        return;
    }
    // A restart at this instant: the same restart under the new token (from the state before it, with no velocity).
    if ((_flags & kRestarted) != 0u && nowUs <= _t0Us)
    {
        Restart(_target, nowUs, MotionPolicy{false}, token);
        return;
    }
    const float finalValue   = landedNow ? _target : FinalValue(current);
    bool fromTimed           = false;
    const MotionSample state = StateAt(nowUs, current, false, fromTimed);
    _token                   = static_cast<uint16_t>(token);
    Continue(finalValue, nowUs, state, next, fromTimed);
}

double MotionValue::StartVelocity(const MotionSpec& spec) const noexcept
{
    switch (_mode)
    {
        case Mode::Hermite: return HermiteStartVelocity(_x0, _v0, _target, spec.durationUs);
        case Mode::Spring:
            if ((_flags & kRestarted) != 0u)
                return 0.0;
            // Rounded to a float as the stored start velocity always was, so a sample is the same whichever way it is reached.
            if ((_flags & kFromTimed) != 0u)
                return static_cast<double>(static_cast<float>(SpringHandOffVelocity(_x0, _v0, _target, Omega(spec))));
            return static_cast<double>(_v0);
        case Mode::Rest:
        case Mode::Timed: break;
    }
    return 0.0;
}

MotionSample MotionValue::StateAt(uint64_t& nowUs, const MotionSpec& spec, bool unlanded, bool& fromTimed) const noexcept
{
    // At or before the start (a delay, or a second change at the instant of the first), or at the instant a change landed the
    // value: the state before that change, its velocity unlimited, so the change acts as if the earlier one had not happened.
    if (_mode != Mode::Rest ? nowUs <= _t0Us : ((_flags & kLandedAt) != 0u && nowUs == _t0Us))
    {
        nowUs     = _t0Us;
        fromTimed = (_flags & kFromTimed) != 0u;
        return MotionSample{_x0, _v0};
    }
    fromTimed = _mode == Mode::Timed || _mode == Mode::Hermite;
    if (unlanded && _mode == Mode::Spring)
        return Evaluate(nowUs, spec);
    return SampleAt(nowUs, spec);
}

void MotionValue::Continue(float target, uint64_t atUs, MotionSample state, const MotionSpec& spec, bool fromTimed) noexcept
{
    if (! std::isfinite(target) || ! std::isfinite(state.value) || ! std::isfinite(state.velocity))
    {
        Snap(target);
        return;
    }
    // Only a velocity that comes from a timed motion is limited on its way into a spring; a spring's own velocity never is.
    // The raw velocity is stored and the limit applied where the spring is sampled (StartVelocity).
    const double carried =
        spec.IsSpring() && fromTimed ? SpringHandOffVelocity(state.value, state.velocity, target, Omega(spec)) : static_cast<double>(state.velocity);
    // Already there: at rest, or under a timed spec, whose limit of 3 |target - value| / T leaves no velocity to carry (a
    // segment of no length would only hold the value and ask for frames through its duration).
    if (state.value == target && (static_cast<float>(carried) == 0.0f || ! spec.IsSpring()))
    {
        LandAt(target, atUs, state, fromTimed);
        return;
    }
    _target = target;
    _t0Us   = atUs;
    _x0     = state.value;
    _v0     = state.velocity;
    _flags  = fromTimed ? kFromTimed : uint8_t{0u};
    if (spec.IsSpring())
        _mode = Mode::Spring;
    else
        _mode = state.velocity == 0.0f ? Mode::Timed : Mode::Hermite;
}

void MotionValue::Retarget(float target, uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    const MotionSpec& spec = GetMotionSpec(Token());
    Retarget(target, nowUs, policy, spec, spec);
}

void MotionValue::Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept
{
    const MotionSpec& current = GetMotionSpec(Token());
    _token                    = static_cast<uint16_t>(token);
    Retarget(target, nowUs, policy, current, GetMotionSpec(token));
}

void MotionValue::Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept
{
    Retarget(target, nowUs, policy, spec, spec);
}

void MotionValue::Retarget(float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& current, const MotionSpec& next) noexcept
{
    RetargetFrom(target, nowUs, policy, current, next, false);
}

void MotionValue::RetargetUnlanded(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept
{
    const MotionSpec& current = GetMotionSpec(Token());
    _token                    = static_cast<uint16_t>(token);
    RetargetFrom(target, nowUs, policy, current, GetMotionSpec(token), true);
}

void MotionValue::RetargetFrom(
    float target, uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& current, const MotionSpec& next, bool unlanded) noexcept
{
    if (! policy.Allows(ClassOf(Token())) || ! std::isfinite(target)) // Token() is the token moved to
    {
        Snap(target);
        return;
    }
    // Exact comparisons on purpose: a target equal to where the motion ends keeps the motion, a value already there stays
    // at rest. A restart at this instant is not kept: the change acts on the state before it (the same-instant rule).
    const bool restartedNow = (_flags & kRestarted) != 0u && nowUs <= _t0Us;
    if (_mode != Mode::Rest && target == FinalValue(current) && current == next && ! restartedNow)
        return;
    const bool landedNow = _mode == Mode::Rest && (_flags & kLandedAt) != 0u && nowUs == _t0Us;
    if (_mode == Mode::Rest && ! landedNow && _target == target)
    {
        Snap(target);
        return;
    }
    bool fromTimed           = false;
    const MotionSample state = StateAt(nowUs, current, unlanded, fromTimed);
    Continue(target, nowUs, state, next, fromTimed);
}

void MotionValue::Restart(float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept
{
    // The state before a change at or before _t0Us, so a second change in the same instant acts as if this one had not
    // happened. Unlanded, as RetargetUnlanded: the color's channels land together, never one alone.
    bool fromTimed           = false;
    const MotionSample state = StateAt(nowUs, GetMotionSpec(Token()), true, fromTimed);
    _token                   = static_cast<uint16_t>(token);
    const MotionSpec& spec   = GetMotionSpec(token);
    if (! std::isfinite(state.value) || ! std::isfinite(target) || ! policy.Allows(ClassOf(token)))
    {
        Snap(target);
        return;
    }
    if (state.value == target && spec.IsSpring())
    {
        LandAt(target, nowUs, state, fromTimed);
        return;
    }
    // The curve starts with no velocity; the velocity it had is kept for a second change at this instant only.
    _target = target;
    _t0Us   = nowUs;
    _x0     = state.value;
    _v0     = state.velocity;
    _flags  = static_cast<uint8_t>(kRestarted | (fromTimed ? kFromTimed : uint8_t{0u}));
    _mode   = spec.IsSpring() ? Mode::Spring : Mode::Timed;
}

void MotionValue::Launch(float from, float velocity, float target, uint64_t nowUs, const MotionPolicy& policy, MotionToken token) noexcept
{
    _token = static_cast<uint16_t>(token);
    if (! policy.Allows(ClassOf(token)) || ! std::isfinite(from) || ! std::isfinite(velocity) || ! std::isfinite(target))
    {
        Snap(target);
        return;
    }
    // A fresh motion: no earlier change at this instant is kept (the caller hands over a state of its own).
    _mode  = Mode::Rest;
    _flags = 0u;
    Continue(target, nowUs, MotionSample{from, velocity}, GetMotionSpec(token), false);
}

void MotionValue::Start(float from, float target, uint64_t nowUs, uint64_t delayUs, const MotionPolicy& policy) noexcept
{
    Start(from, target, nowUs, delayUs, policy, GetMotionSpec(Token()));
}

void MotionValue::Start(float from, float target, uint64_t nowUs, uint64_t delayUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept
{
    if (! std::isfinite(from) || ! std::isfinite(target) || ! policy.Allows(ClassOf(Token())) || (from == target && spec.IsSpring()))
    {
        Snap(target);
        return;
    }
    _target = target;
    _t0Us   = SaturatingAdd(nowUs, delayUs);
    _x0     = from;
    _v0     = 0.0f;
    _flags  = 0u;
    _mode   = spec.IsSpring() ? Mode::Spring : Mode::Timed;
}

float MotionValue::FinalValue(const MotionSpec& spec) const noexcept
{
    // An alternating curve with an even number of iterations ends where it started.
    if (_mode == Mode::Timed && spec.alternate && Iterations(spec) != 0u && Iterations(spec) % 2u == 0u)
        return _x0;
    return _target;
}

uint64_t MotionValue::SettleUs() const noexcept
{
    return SettleUs(GetMotionSpec(Token()));
}

uint64_t MotionValue::SettleUs(const MotionSpec& spec) const noexcept
{
    switch (_mode)
    {
        case Mode::Rest: return _t0Us;
        case Mode::Spring:
        {
            const double seconds = SpringSettleSeconds(Omega(spec),
                                                       static_cast<double>(spec.dampingRatio),
                                                       static_cast<double>(_x0) - static_cast<double>(_target),
                                                       StartVelocity(spec),
                                                       static_cast<double>(spec.settleEpsilon));
            return std::isinf(seconds) ? kNever : SaturatingAdd(_t0Us, SecondsToMicrosecondsCeil(seconds));
        }
        case Mode::Timed:
        {
            const uint64_t iterations = Iterations(spec);
            if (iterations == 0u)
                return kNever;
            const uint64_t duration = spec.durationUs;
            return SaturatingAdd(_t0Us, duration * iterations);
        }
        case Mode::Hermite: return SaturatingAdd(_t0Us, spec.durationUs);
    }
    return _t0Us;
}

MotionSample MotionValue::SampleAt(uint64_t nowUs) const noexcept
{
    return SampleAt(nowUs, GetMotionSpec(Token()));
}

MotionSample MotionValue::SampleAt(uint64_t nowUs, const MotionSpec& spec) const noexcept
{
    if (_mode == Mode::Rest)
        return MotionSample{_target, 0.0f};
    // The start, held through a delay and read exactly at the start instant (a retarget's |dx'| = 0), except where a steps
    // curve jumps at its start.
    if (nowUs < _t0Us || (nowUs == _t0Us && (_mode != Mode::Timed || spec.easing != MotionEasing::Steps)))
        return MotionSample{_x0, static_cast<float>(StartVelocity(spec))};
    if (nowUs >= SettleUs(spec))
        return MotionSample{FinalValue(spec), 0.0f};
    return Evaluate(nowUs, spec);
}

MotionSample MotionValue::SampleUnlanded(uint64_t nowUs) const noexcept
{
    const MotionSpec& spec = GetMotionSpec(Token());
    if (_mode != Mode::Spring)
        return SampleAt(nowUs, spec); // a timed motion's end is arithmetic: no solve
    if (nowUs <= _t0Us)
        return MotionSample{_x0, static_cast<float>(StartVelocity(spec))};
    return Evaluate(nowUs, spec);
}

MotionSample MotionValue::Evaluate(uint64_t nowUs, const MotionSpec& spec) const noexcept
{
    const uint64_t elapsedUs = nowUs - _t0Us;
    switch (_mode)
    {
        case Mode::Rest: break;
        case Mode::Spring:
        {
            const double omega = Omega(spec);
            if (! (omega > 0.0))
                break;
            // The displacement is added to the target in double, then rounded once: between two very large finite values
            // (3e38 to -3e38) the displacement itself is beyond a float, the value never is.
            const auto [x, v] =
                SpringTerms(omega, static_cast<double>(spec.dampingRatio), static_cast<double>(_x0) - static_cast<double>(_target), StartVelocity(spec))
                    .At(static_cast<double>(elapsedUs) / kMicrosecondsPerSecond);
            return MotionSample{static_cast<float>(static_cast<double>(_target) + x), static_cast<float>(v)};
        }
        case Mode::Timed:
        {
            const uint64_t duration  = spec.durationUs;
            const uint64_t iteration = elapsedUs / duration;
            const uint64_t within    = elapsedUs % duration;
            const bool reversed      = spec.alternate && (iteration % 2u) == 1u;
            const double forward     = static_cast<double>(within) / static_cast<double>(duration);
            const auto progress      = static_cast<float>(reversed ? 1.0 - forward : forward);
            float eased              = progress;
            float slope              = 1.0f;
            switch (spec.easing)
            {
                case MotionEasing::Linear: break;
                case MotionEasing::CubicBezier:
                    eased = SolveCubicBezier(spec.x1, spec.y1, spec.x2, spec.y2, progress);
                    slope = CubicBezierSlope(spec.x1, spec.y1, spec.x2, spec.y2, progress);
                    break;
                case MotionEasing::Steps:
                    eased = EvaluateSteps(spec.steps, spec.jump, reversed ? duration - within : within, duration);
                    slope = 0.0f;
                    break;
            }
            const double span     = static_cast<double>(_target) - static_cast<double>(_x0);
            const double seconds  = static_cast<double>(duration) / kMicrosecondsPerSecond;
            const double velocity = span * static_cast<double>(slope) / seconds * (reversed ? -1.0 : 1.0);
            return MotionSample{static_cast<float>(static_cast<double>(_x0) + span * static_cast<double>(eased)), static_cast<float>(velocity)};
        }
        case Mode::Hermite:
        {
            const double seconds = static_cast<double>(spec.durationUs) / kMicrosecondsPerSecond;
            const double s       = static_cast<double>(elapsedUs) / static_cast<double>(spec.durationUs);
            const double s2      = s * s;
            const double s3      = s2 * s;
            const double from    = static_cast<double>(_x0);
            const double tangent = HermiteStartVelocity(_x0, _v0, _target, spec.durationUs) * seconds; // per unit of s
            const double to      = static_cast<double>(_target);
            const double value   = (2.0 * s3 - 3.0 * s2 + 1.0) * from + (s3 - 2.0 * s2 + s) * tangent + (-2.0 * s3 + 3.0 * s2) * to;
            const double perS    = (6.0 * s2 - 6.0 * s) * from + (3.0 * s2 - 4.0 * s + 1.0) * tangent + (-6.0 * s2 + 6.0 * s) * to;
            return MotionSample{static_cast<float>(value), static_cast<float>(perS / seconds)};
        }
    }
    return MotionSample{_target, 0.0f};
}

bool MotionValue::Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    return Advance(nowUs, policy, GetMotionSpec(Token()));
}

bool MotionValue::Advance(uint64_t nowUs, const MotionPolicy& policy, const MotionSpec& spec) noexcept
{
    if (_mode == Mode::Rest)
        return false;
    if (! policy.Allows(ClassOf(Token())) || nowUs >= SettleUs(spec))
    {
        Snap(FinalValue(spec));
        return false;
    }
    return true;
}

MotionWake MotionValue::NextWake(uint64_t nowUs) const noexcept
{
    return NextWake(nowUs, GetMotionSpec(Token()));
}

MotionWake MotionValue::NextWake(uint64_t nowUs, const MotionSpec& spec) const noexcept
{
    if (_mode == Mode::Rest)
        return MotionWake{};
    if (nowUs < _t0Us)
        return MotionWake{MotionWake::Kind::Deadline, _t0Us}; // nothing moves during a delay
    const uint64_t settleUs = SettleUs(spec);
    if (nowUs >= settleUs)
        return MotionWake{MotionWake::Kind::Deadline, nowUs}; // due now: it lands
    if (_mode != Mode::Timed || spec.easing != MotionEasing::Steps)
        return MotionWake{MotionWake::Kind::Frame, 0u};
    // A steps curve holds between jumps: wake at the next instant its step can change. Jumps fall at multiples of
    // duration / steps from either end of an iteration, so one set of instants serves both directions.
    const uint64_t duration       = spec.durationUs;
    const uint64_t n              = (std::max)(static_cast<uint64_t>(spec.steps), uint64_t{1u});
    const uint64_t elapsedUs      = nowUs - _t0Us;
    const uint64_t iterationStart = elapsedUs - elapsedUs % duration;
    const uint64_t within         = elapsedUs % duration;
    const bool reversed           = spec.alternate && ((elapsedUs / duration) % 2u) == 1u;
    uint64_t next                 = duration;
    if (! reversed)
    {
        const uint64_t step = (within * n) / duration;
        next                = ((step + 1u) * duration + n - 1u) / n; // the first microsecond at which the step is step + 1
    }
    else
    {
        const uint64_t step = ((duration - within) * n) / duration;
        if (step != 0u)
            next = duration - (step * duration + n - 1u) / n + 1u; // the first microsecond at which it is below step
    }
    next = (std::min)(next, duration);
    return MotionWake{MotionWake::Kind::Deadline, (std::min)(SaturatingAdd(_t0Us, iterationStart + next), settleUs)};
}

// ---- MotionSequence -------------------------------------------------------------------------------------------------

void MotionSequence::Clear(float value) noexcept
{
    _value.Snap(value);
    _count = 0u;
    _next  = 0u;
}

bool MotionSequence::Append(float target, MotionToken token, uint32_t delayUs) noexcept
{
    if (_count >= kCapacity)
        return false;
    _segments[_count] = Segment{target, delayUs, token};
    ++_count;
    return true;
}

void MotionSequence::StartSegment(uint64_t atUs, const MotionPolicy& policy) noexcept
{
    // A segment that lands at once (already at its target, or reduced motion) hands over at the same instant.
    while (_next < _count)
    {
        const Segment& segment = _segments[_next];
        ++_next;
        const float from = _value.SampleAt(atUs).value;
        _value.Snap(from);
        _value.SetToken(segment.token, atUs);
        _value.Start(from, segment.target, atUs, segment.delayUs, policy);
        if (! _value.IsAtRest())
            return;
    }
}

void MotionSequence::Play(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    _next = 0u;
    if (_count != 0u && _segments[0].delayUs == 0u && _value.SampleAt(nowUs).velocity != 0.0f)
    {
        // Moving and no delay: the first segment is a retarget, keeping value and velocity.
        _next = 1u;
        _value.Retarget(_segments[0].target, nowUs, policy, _segments[0].token);
        if (! _value.IsAtRest())
            return;
    }
    StartSegment(nowUs, policy);
}

bool MotionSequence::Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (policy.Mode() == MotionMode::Remove)
    {
        StartSegment(nowUs, policy); // each remaining segment lands at once
        return _value.Advance(nowUs, policy);
    }
    for (;;)
    {
        if (_value.IsAtRest())
            return false;
        // A moving segment whose class the policy no longer allows (reduced motion turned on in flight) lands now.
        const bool plays        = policy.Allows(ClassOf(_value.Token()));
        const uint64_t settleUs = plays ? _value.SettleUs() : (std::min)(nowUs, _value.SettleUs());
        if (nowUs < settleUs)
            return _value.Advance(nowUs, policy);
        static_cast<void>(_value.Advance(settleUs, policy));
        if (_next >= _count)
            return false;
        StartSegment(settleUs, policy); // the next segment starts the instant this one landed, whatever the frame rate
    }
}

MotionWake MotionSequence::NextWake(uint64_t nowUs) const noexcept
{
    return _value.NextWake(nowUs);
}

// ---- Colors ---------------------------------------------------------------------------------------------------------

namespace
{
// The sRGB transfer function and its inverse, extended to negative values by symmetry (an out-of-gamut channel in flight).
[[nodiscard]] float SrgbToLinear(float encoded) noexcept
{
    const float magnitude = std::fabs(encoded);
    const float linear    = magnitude <= 0.04045f ? magnitude / 12.92f : std::pow((magnitude + 0.055f) / 1.055f, 2.4f);
    return std::copysign(linear, encoded);
}

[[nodiscard]] float LinearToSrgb(float linear) noexcept
{
    const float magnitude = std::fabs(linear);
    const float encoded   = magnitude <= 0.0031308f ? magnitude * 12.92f : 1.055f * std::pow(magnitude, 1.0f / 2.4f) - 0.055f;
    return std::copysign(encoded, linear);
}

[[nodiscard]] float ClampUnitChannel(float value) noexcept
{
    return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
}

// OKLab to gamma-encoded sRGB without clamping.
[[nodiscard]] MotionRgba OkLabToSrgbUnclamped(const OkLab& lab, float alpha) noexcept
{
    const float lPrime = lab.l + 0.3963377774f * lab.a + 0.2158037573f * lab.b;
    const float mPrime = lab.l - 0.1055613458f * lab.a - 0.0638541728f * lab.b;
    const float sPrime = lab.l - 0.0894841775f * lab.a - 1.2914855480f * lab.b;
    const float l      = lPrime * lPrime * lPrime;
    const float m      = mPrime * mPrime * mPrime;
    const float s      = sPrime * sPrime * sPrime;
    return MotionRgba{LinearToSrgb(4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s),
                      LinearToSrgb(-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
                      LinearToSrgb(-0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s),
                      alpha};
}

// Premultiplied channels back to a straight color without clamping (alpha at or below zero: all zeros).
[[nodiscard]] MotionRgba FromChannelsUnclamped(const MotionRgba& channels, MotionColorSpace space) noexcept
{
    if (! (channels.a > 0.0f))
        return MotionRgba{};
    if (space == MotionColorSpace::PremultipliedSrgb)
        return MotionRgba{channels.r / channels.a, channels.g / channels.a, channels.b / channels.a, channels.a};
    return OkLabToSrgbUnclamped(OkLab{channels.r / channels.a, channels.g / channels.a, channels.b / channels.a}, channels.a);
}

[[nodiscard]] MotionRgba ToChannelsUnclamped(const MotionRgba& straight, MotionColorSpace space) noexcept
{
    if (! (straight.a > 0.0f))
        return MotionRgba{};
    if (space == MotionColorSpace::PremultipliedSrgb)
        return MotionRgba{straight.r * straight.a, straight.g * straight.a, straight.b * straight.a, straight.a};
    const OkLab lab = SrgbToOkLab(straight.r, straight.g, straight.b);
    return MotionRgba{lab.l * straight.a, lab.a * straight.a, lab.b * straight.a, straight.a};
}

[[nodiscard]] float& Channel(MotionRgba& color, size_t index) noexcept
{
    switch (index)
    {
        case 0u: return color.r;
        case 1u: return color.g;
        case 2u: return color.b;
        default: break;
    }
    return color.a;
}

[[nodiscard]] float ChannelOf(const MotionRgba& color, size_t index) noexcept
{
    switch (index)
    {
        case 0u: return color.r;
        case 1u: return color.g;
        case 2u: return color.b;
        default: break;
    }
    return color.a;
}

[[nodiscard]] bool SameColor(const MotionRgba& left, const MotionRgba& right) noexcept
{
    return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
}
} // namespace

OkLab SrgbToOkLab(float r, float g, float b) noexcept
{
    const float red   = SrgbToLinear(r);
    const float green = SrgbToLinear(g);
    const float blue  = SrgbToLinear(b);
    const float l     = std::cbrt(0.4122214708f * red + 0.5363325363f * green + 0.0514459929f * blue);
    const float m     = std::cbrt(0.2119034982f * red + 0.6806995451f * green + 0.1073969566f * blue);
    const float s     = std::cbrt(0.0883024619f * red + 0.2817188376f * green + 0.6299787005f * blue);
    return OkLab{0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
                 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
                 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

MotionRgba OkLabToSrgb(const OkLab& lab, float alpha) noexcept
{
    const MotionRgba color = OkLabToSrgbUnclamped(lab, alpha);
    return MotionRgba{ClampUnitChannel(color.r), ClampUnitChannel(color.g), ClampUnitChannel(color.b), ClampUnitChannel(alpha)};
}

float OkLabDistance(const OkLab& left, const OkLab& right) noexcept
{
    const float dl = left.l - right.l;
    const float da = left.a - right.a;
    const float db = left.b - right.b;
    return std::sqrt(dl * dl + da * da + db * db);
}

MotionRgba ToMotionChannels(const MotionRgba& straight, MotionColorSpace space) noexcept
{
    return ToChannelsUnclamped(straight, space);
}

MotionRgba FromMotionChannels(const MotionRgba& channels, MotionColorSpace space) noexcept
{
    const MotionRgba color = FromChannelsUnclamped(channels, space);
    return MotionRgba{ClampUnitChannel(color.r), ClampUnitChannel(color.g), ClampUnitChannel(color.b), ClampUnitChannel(color.a)};
}

MotionRgba InterpolateMotionColor(const MotionRgba& from, const MotionRgba& to, float t, MotionColorSpace space) noexcept
{
    const MotionRgba a = ToChannelsUnclamped(from, space);
    const MotionRgba b = ToChannelsUnclamped(to, space);
    return FromMotionChannels(MotionRgba{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}, space);
}

float MotionColorMidpointDifference(const MotionRgba& from, const MotionRgba& to) noexcept
{
    const MotionRgba srgbMid = InterpolateMotionColor(from, to, 0.5f, MotionColorSpace::PremultipliedSrgb);
    const MotionRgba a       = ToChannelsUnclamped(from, MotionColorSpace::PremultipliedOkLab);
    const MotionRgba b       = ToChannelsUnclamped(to, MotionColorSpace::PremultipliedOkLab);
    const float alpha        = 0.5f * (a.a + b.a);
    if (! (alpha > 0.0f))
        return 0.0f;
    const OkLab perceptualMid{0.5f * (a.r + b.r) / alpha, 0.5f * (a.g + b.g) / alpha, 0.5f * (a.b + b.b) / alpha};
    return OkLabDistance(SrgbToOkLab(srgbMid.r, srgbMid.g, srgbMid.b), perceptualMid);
}

MotionColorSpace ChooseMotionColorSpace(const MotionRgba& from, const MotionRgba& to) noexcept
{
    return MotionColorMidpointDifference(from, to) > kMotionColorPerceptualThreshold ? MotionColorSpace::PremultipliedOkLab
                                                                                     : MotionColorSpace::PremultipliedSrgb;
}

bool IsFiniteColor(const MotionRgba& color) noexcept
{
    return std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::isfinite(color.a);
}

bool MotionRunsAsWhole(const MotionSpec& spec) noexcept
{
    return ! spec.IsSpring() && (spec.easing == MotionEasing::Steps || spec.repeatCount != 1u || spec.alternate);
}

MotionColor::MotionColor(const MotionRgba& value, MotionToken token) noexcept
{
    for (MotionValue& channel : _channels)
        channel = MotionValue(0.0f, token);
    _target = IsFiniteColor(value) ? value : MotionRgba{};
    Land();
}

void MotionColor::Land() noexcept
{
    const MotionRgba channels = ToChannelsUnclamped(_target, _space);
    for (size_t index = 0u; index < _channels.size(); ++index)
        _channels[index].Snap(ChannelOf(channels, index));
    _settleUs        = 0u;
    _startedFromRest = false;
}

bool MotionColor::StartsAtOrAfter(uint64_t nowUs) const noexcept
{
    return std::ranges::all_of(_channels, [nowUs](const MotionValue& channel) noexcept { return channel.IsAtRest() || channel.StartUs() >= nowUs; });
}

void MotionColor::Snap(const MotionRgba& value) noexcept
{
    // _target is always finite: it starts finite and only a finite color is ever stored in it.
    if (IsFiniteColor(value))
        _target = value;
    Land();
}

void MotionColor::Retarget(const MotionRgba& target, MotionToken token, uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    bool moving = ! IsAtRest();
    if (! IsFiniteColor(target))
    {
        // The core's rule: a non-finite target lands the motion on its last finite target; at rest nothing changes.
        if (moving)
            Land();
        return;
    }
    if (! policy.Allows(ClassOf(token)))
    {
        _target = target;
        Land();
        for (MotionValue& channel : _channels)
            channel.SetToken(token, nowUs); // at rest: only the token changes
        return;
    }
    // Every moving channel was changed at this very instant: a second retarget in the same instant.
    const bool sameInstant = moving && StartsAtOrAfter(nowUs);
    // At or after its landing instant, not yet advanced: it paints its target already, so it lands, then starts from rest.
    if (moving && ! sameInstant && nowUs >= _settleUs)
    {
        Land();
        moving = false;
    }
    if (moving && SameColor(target, _target) && token == _channels[0].Token())
        return; // where it is going already, as it is going
    if (! moving || (sameInstant && _startedFromRest))
    {
        // From rest (or a second retarget at the instant it started from rest: from that rest color, as the last one alone):
        // the space is chosen for the pair (rest color, target), and the channels start from the rest color in it.
        const MotionRgba rest = moving ? _from : _target;
        if (SameColor(target, rest))
        {
            // At rest on its own target: nothing to do (no spring of rounding size, no change of space).
            if (moving)
            {
                _target = rest;
                Land();
            }
            return;
        }
        _space  = ChooseMotionColorSpace(rest, target);
        _target = rest;
        Land();
        _from            = rest;
        _startedFromRest = true;
    }
    else if (! sameInstant)
        _startedFromRest = false;
    // In flight the color keeps its space: each channel retargets from its own value and velocity (continuous; a second
    // retarget at the same instant acts on the state before the first, MotionValue's same-instant rule).
    const MotionRgba goal = ToChannelsUnclamped(target, _space);
    const bool whole      = MotionRunsAsWhole(GetMotionSpec(token));
    for (size_t index = 0u; index < _channels.size(); ++index)
    {
        if (whole)
            _channels[index].Restart(ChannelOf(goal, index), nowUs, policy, token);
        else
            _channels[index].RetargetUnlanded(ChannelOf(goal, index), nowUs, policy, token);
    }
    _target = target;
    // The color lands as a whole, at the latest instant any of its channels would land alone: a spring channel's own settle
    // bound depends on its amplitude, and landing channels one by one would break the premultiplied proportion (a channel on
    // its target while alpha is still moving). Computed once here, so a frame solves nothing.
    _settleUs = 0u;
    for (const MotionValue& channel : _channels)
        if (! channel.IsAtRest())
            _settleUs = (std::max)(_settleUs, channel.SettleUs());
    if (IsAtRest())
        Land(); // every channel was already on its goal
}

MotionRgba MotionColor::SampleAt(uint64_t nowUs) const noexcept
{
    if (IsAtRest() || nowUs >= _settleUs)
        return _target;
    MotionRgba value{};
    MotionRgba velocity{};
    SampleChannels(nowUs, value, velocity);
    return FromMotionChannels(value, _space);
}

MotionRgba MotionColor::SampleAtProgress(float progress) const noexcept
{
    if (IsAtRest())
        return _target;
    MotionRgba value{};
    for (size_t index = 0u; index < _channels.size(); ++index)
    {
        const MotionValue& channel = _channels[index];
        const float start          = channel.IsAtRest() ? channel.Target() : channel.SampleUnlanded(channel.StartUs()).value;
        Channel(value, index)      = start + progress * (channel.Target() - start);
    }
    return FromMotionChannels(value, _space);
}

void MotionColor::SampleChannels(uint64_t nowUs, MotionRgba& value, MotionRgba& velocity) const noexcept
{
    const bool landed = IsAtRest() || nowUs >= _settleUs;
    for (size_t index = 0u; index < _channels.size(); ++index)
    {
        const MotionSample sample = landed ? MotionSample{_channels[index].Target(), 0.0f} : _channels[index].SampleUnlanded(nowUs);
        Channel(value, index)     = sample.value;
        Channel(velocity, index)  = sample.velocity;
    }
}

bool MotionColor::Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (IsAtRest())
        return false;
    if (! policy.Allows(ClassOf(_channels[0].Token())) || nowUs >= _settleUs) // the channels share one token
    {
        Land();
        return false;
    }
    return true;
}

MotionWake MotionColor::NextWake(uint64_t nowUs) const noexcept
{
    if (IsAtRest())
        return MotionWake{};
    if (nowUs >= _settleUs)
        return MotionWake{MotionWake::Kind::Deadline, nowUs}; // due now: it lands
    // Every channel moves under the same token. Only a steps curve waits between frames; its channels run together (they were
    // restarted at one instant), so any moving channel's next jump is the color's, and a timed end is arithmetic.
    const MotionSpec& spec = GetMotionSpec(_channels[0].Token());
    if (spec.IsSpring() || spec.easing != MotionEasing::Steps)
        return MotionWake{MotionWake::Kind::Frame, 0u};
    MotionWake wake{};
    for (const MotionValue& channel : _channels)
    {
        const MotionWake next = channel.NextWake(nowUs);
        if (next.kind == MotionWake::Kind::Frame)
            return next;
        if (next.kind == MotionWake::Kind::Deadline && (wake.kind == MotionWake::Kind::None || next.dueUs < wake.dueUs))
            wake = next;
    }
    return wake;
}

bool MotionColor::IsAtRest() const noexcept
{
    return std::ranges::all_of(_channels, [](const MotionValue& channel) noexcept { return channel.IsAtRest(); });
}

bool MotionColor::StartsAfter(uint64_t nowUs) const noexcept
{
    return std::ranges::any_of(_channels, [nowUs](const MotionValue& channel) noexcept { return ! channel.IsAtRest() && channel.StartUs() > nowUs; });
}
} // namespace DxUi::Detail
