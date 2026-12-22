#include "Controls.Tests.MotionValue.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.MotionPolicy.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // the fixture's scenarios are never copied
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#pragma warning(pop)
#include "GraphicsFixture.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support/Motion.h"
#include "Support/WorkCounters.h"

#include <DxUi/Embedded.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

namespace
{
using DxUi::MotionClass;
using DxUi::MotionMode;
using DxUi::MotionPolicy;
using DxUi::Detail::ClassOf;
using DxUi::Detail::MotionColor;
using DxUi::Detail::MotionRgba;
using DxUi::Detail::MotionSample;
using DxUi::Detail::MotionSequence;
using DxUi::Detail::MotionSpec;
using DxUi::Detail::MotionStepJump;
using DxUi::Detail::MotionToken;
using DxUi::Detail::MotionValue;
using DxUi::Detail::MotionWake;

constexpr MotionPolicy kAnimate{false};
constexpr MotionPolicy kReduced{true};
constexpr MotionPolicy kReduce{true, MotionMode::Reduce};

[[nodiscard]] MotionSpec Spring(float responseSeconds, float dampingRatio) noexcept
{
    MotionSpec spec{};
    spec.responseSeconds = responseSeconds;
    spec.dampingRatio    = dampingRatio;
    spec.settleEpsilon   = 0.001f;
    return spec;
}

// The three damping regimes the core distinguishes, beside the design-system tokens (which are under-damped and critical).
const std::array<MotionSpec, 3> kRegimes{Spring(0.3f, 0.5f), Spring(0.3f, 1.0f), Spring(0.3f, 1.8f)};
constexpr std::array<const char*, 3> kRegimeNames{"under-damped", "critical", "over-damped"};

[[nodiscard]] double OmegaOf(const MotionSpec& spec) noexcept
{
    return 2.0 * std::numbers::pi / static_cast<double>(spec.responseSeconds);
}

[[nodiscard]] constexpr uint64_t Ms(uint64_t milliseconds) noexcept
{
    return milliseconds * 1'000u;
}

// The spring's equation of motion, x'' = -2 zeta omega x' - omega^2 x, integrated with RK4 at a step far below the frame.
[[nodiscard]] std::pair<double, double> IntegrateSpring(double omega, double zeta, double x, double v, double seconds) noexcept
{
    constexpr double kStep = 1e-5;
    const auto steps       = static_cast<int>(std::llround(seconds / kStep));
    const auto accel       = [omega, zeta](double position, double velocity) noexcept { return -2.0 * zeta * omega * velocity - omega * omega * position; };
    for (int index = 0; index < steps; ++index)
    {
        const double k1x = v;
        const double k1v = accel(x, v);
        const double k2x = v + 0.5 * kStep * k1v;
        const double k2v = accel(x + 0.5 * kStep * k1x, v + 0.5 * kStep * k1v);
        const double k3x = v + 0.5 * kStep * k2v;
        const double k3v = accel(x + 0.5 * kStep * k2x, v + 0.5 * kStep * k2v);
        const double k4x = v + kStep * k3v;
        const double k4v = accel(x + kStep * k3x, v + kStep * k3v);
        x += kStep / 6.0 * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
        v += kStep / 6.0 * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);
    }
    return {x, v};
}

// The 14-step bisection EvaluateEasing used before W5.1, kept here as the reference its callers were tuned against.
[[nodiscard]] float LegacyBezier1D(float p1, float p2, float t) noexcept
{
    const float invT = 1.0f - t;
    return (3.0f * invT * invT * t * p1) + (3.0f * invT * t * t * p2) + (t * t * t);
}
[[nodiscard]] float LegacyBezier(float x1, float y1, float x2, float y2, float t) noexcept
{
    const float clamped = (std::clamp)(t, 0.0f, 1.0f);
    if (clamped <= 0.0f || clamped >= 1.0f)
        return clamped;
    float low = 0.0f, high = 1.0f, u = clamped;
    for (int iteration = 0; iteration < 14; ++iteration)
    {
        u = (low + high) * 0.5f;
        if (LegacyBezier1D(x1, x2, u) < clamped)
            low = u;
        else
            high = u;
    }
    return LegacyBezier1D(y1, y2, u);
}
// A reference to double precision: 60 bisection steps.
[[nodiscard]] double ReferenceBezier(double x1, double y1, double x2, double y2, double t) noexcept
{
    const auto axis = [](double p1, double p2, double u) noexcept { return 3.0 * (1.0 - u) * (1.0 - u) * u * p1 + 3.0 * (1.0 - u) * u * u * p2 + u * u * u; };
    double low = 0.0, high = 1.0;
    for (int iteration = 0; iteration < 60; ++iteration)
    {
        const double u = (low + high) * 0.5;
        if (axis(x1, x2, u) < t)
            low = u;
        else
            high = u;
    }
    return axis(y1, y2, (low + high) * 0.5);
}

// The last instant, on a 10 us grid from 0 to untilS, at which |x| exceeds epsilon (0 when it never does).
[[nodiscard]] double SweepLastAboveEpsilon(double omega, double zeta, double x0, double v0, double epsilon, double untilS) noexcept
{
    double last      = 0.0;
    const auto steps = static_cast<int>(std::ceil(untilS / 1e-5));
    for (int index = 0; index <= steps; ++index)
    {
        const double tau = static_cast<double>(index) * 1e-5;
        if (std::fabs(static_cast<double>(DxUi::Detail::EvaluateSpring(omega, zeta, x0, v0, tau).value)) > epsilon)
            last = tau;
    }
    return last;
}

// ---- Retarget continuity, read independently ----------------------------------------------------------------------------

// The rules for a carried velocity (Motion.h): into a timed spec |v T| <= 3 |target - x|; from a timed spec into a spring
// |v| <= omega |target - x|; spring to spring, the velocity as it is.
[[nodiscard]] double LimitedVelocity(double velocity, double from, double target, const MotionSpec& current, const MotionSpec& next) noexcept
{
    if (next.IsSpring() && current.IsSpring())
        return velocity;
    const double limit =
        next.IsSpring() ? OmegaOf(next) * std::fabs(target - from) : 3.0 * std::fabs(target - from) / (static_cast<double>(next.durationUs) / 1e6);
    return (std::clamp)(velocity, -limit, limit);
}

// Applies `change` at atUs and reads the motion on both sides of it without the stored start: the old motion at atUs - 1 us
// and the new one at atUs + 1 us, each carried to atUs by its own velocity. The two values agree within 2e-5 of the
// motion's scale, and the new velocity is the old one (limited by the timed retarget rule when `next` is timed) within 0.2%.
// Returns whether the limit bit.
template <class Change>
bool RequireRetargetContinuous(
    MotionValue& value, const MotionSpec& current, const MotionSpec& next, uint64_t atUs, float target, Change change, const char* what)
{
    constexpr uint64_t kDeltaUs = 1u;
    constexpr double kDeltaS    = 1e-6;
    const MotionValue old       = value;
    change(value);
    const MotionSample before  = old.SampleAt(atUs - kDeltaUs, current);
    const MotionSample earlier = old.SampleAt(atUs - 2u * kDeltaUs, current);
    const MotionSample after   = value.SampleAt(atUs + kDeltaUs, next);
    const MotionSample later   = value.SampleAt(atUs + 2u * kDeltaUs, next);
    // Each side carried to atUs: the value by its velocity, the velocity by a one-sided estimate of the acceleration.
    const double fromBefore     = static_cast<double>(before.value) + static_cast<double>(before.velocity) * kDeltaS;
    const double fromAfter      = static_cast<double>(after.value) - static_cast<double>(after.velocity) * kDeltaS;
    const double velocityBefore = 2.0 * static_cast<double>(before.velocity) - static_cast<double>(earlier.velocity);
    const double velocityAfter  = 2.0 * static_cast<double>(after.velocity) - static_cast<double>(later.velocity);
    const double expected       = LimitedVelocity(velocityBefore, fromBefore, static_cast<double>(target), current, next);
    const double scale          = (std::max)({1.0, std::fabs(fromBefore), std::fabs(static_cast<double>(target) - fromBefore)});
    const double valueGap       = std::fabs(fromBefore - fromAfter);
    const double velocityGap    = std::fabs(velocityAfter - expected);
    const double velocityTol    = 2e-3 * (std::max)({std::fabs(expected), 1.0});
    if (valueGap > 2e-5 * scale || velocityGap > velocityTol)
        std::cerr << what << " at " << atUs << " us: before (" << before.value << ", " << before.velocity << ") after (" << after.value << ", "
                  << after.velocity << ") expected velocity " << expected << '\n';
    Require(before.velocity != 0.0f, "the change was taken while moving");
    Require(valueGap <= 2e-5 * scale, "the value is continuous across a retarget, read on both sides of it");
    Require(velocityGap <= velocityTol, "the velocity is continuous across a retarget (limited only by the timed retarget rule)");
    return expected != velocityBefore;
}

// ---- Frame-rate independence -----------------------------------------------------------------------------------------

// One motion scenario: what happens at which instant (input arrives at its own time, whatever the frame rate), and how the
// value is advanced and read at a frame.
struct Scenario
{
    const char* name = "";
    std::function<void()> reset;
    std::function<void(size_t eventIndex, uint64_t atUs)> apply;
    std::vector<uint64_t> eventsMs;
    std::function<bool(uint64_t nowUs)> advance;
    std::function<float(uint64_t nowUs)> sample;
};

// Plays the scenario at `rate` on FX11's frame schedule (whole milliseconds, Fx11::FrameTimeMs) and returns every frame's
// sample by frame time in milliseconds, with the number of frames that still asked for a tick after the last settle.
struct RateRun
{
    std::map<uint64_t, float> samples;
    size_t frames = 0u;
};
[[nodiscard]] RateRun PlayAtRate(const Scenario& scenario, unsigned rate, uint64_t windowMs)
{
    RateRun run;
    scenario.reset();
    size_t nextEvent = 0u;
    for (size_t step = 0u;; ++step)
    {
        const uint64_t atMs = PerformanceFixtures::Fx11::FrameTimeMs(rate, step);
        if (atMs > windowMs)
            break;
        while (nextEvent < scenario.eventsMs.size() && scenario.eventsMs[nextEvent] <= atMs)
        {
            scenario.apply(nextEvent, Ms(scenario.eventsMs[nextEvent]));
            ++nextEvent;
        }
        static_cast<void>(scenario.advance(Ms(atMs)));
        run.samples[atMs] = scenario.sample(Ms(atMs));
        ++run.frames;
    }
    return run;
}

// ---- The host side: a control driven by a MotionValue ------------------------------------------------------------------

// A control whose position is one MotionValue, scheduled the way a library control will be (W5.4): every frame while it
// moves, one deadline for a delay or a steps jump, nothing at rest. Counts its ticks.
class MotionProbe final : public DxUi::Control
{
public:
    MotionProbe() noexcept                     = default;
    MotionProbe(const MotionProbe&)            = delete;
    MotionProbe& operator=(const MotionProbe&) = delete;
    MotionProbe(MotionProbe&&)                 = delete;
    MotionProbe& operator=(MotionProbe&&)      = delete;
    ~MotionProbe() override                    = default;

    void Paint(DxUi::ControlHost&) const override
    {
    }
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        ++ticks;
        if (landed)
            ++ticksAfterLanding;
        lastTickMs = nowTickMs;
        const MotionPolicy policy{host.GetTheme().reducedMotion};
        if (! value.Advance(Ms(nowTickMs), policy))
        {
            landed = true;
            return false;
        }
        return Schedule(host, nowTickMs);
    }
    void Retarget(DxUi::ControlHost& host, float target)
    {
        const uint64_t nowMs = host.GetAnimationTickMs();
        value.Retarget(target, Ms(nowMs), MotionPolicy{host.GetTheme().reducedMotion});
        Begin(host, nowMs);
    }
    void Start(DxUi::ControlHost& host, float from, float target, uint64_t delayUs)
    {
        const uint64_t nowMs = host.GetAnimationTickMs();
        value.Start(from, target, Ms(nowMs), delayUs, MotionPolicy{host.GetTheme().reducedMotion});
        Begin(host, nowMs);
    }

    MotionValue value{0.0f, MotionToken::SpringControl};
    size_t ticks             = 0u;
    size_t ticksAfterLanding = 0u;
    bool landed              = false;
    uint64_t lastTickMs      = 0u;

private:
    void Begin(DxUi::ControlHost& host, uint64_t nowMs)
    {
        landed            = value.IsAtRest();
        ticksAfterLanding = 0u;
        if (! landed && Schedule(host, nowMs))
            host.RequestAnimation(*this);
    }
    // Asks the host for the value's next wake; true when that is the next frame.
    bool Schedule(DxUi::ControlHost& host, uint64_t nowMs)
    {
        const MotionWake wake = value.NextWake(Ms(nowMs));
        switch (wake.kind)
        {
            case MotionWake::Kind::None: return false;
            case MotionWake::Kind::Frame: return true;
            case MotionWake::Kind::Deadline:
                host.RequestAnimationAt(*this, (wake.dueUs + 999u) / 1'000u); // the host's clock is in milliseconds
                return false;
        }
        return false;
    }
};

// An embedded view on WARP with the probe as its only content; the application's clock is the test's.
struct ProbeView
{
    GraphicsFixture gpu;
    DxUi::EmbeddedHost view;
    MotionProbe* probe = nullptr;
    uint64_t nowMs     = 50'000u;

    ProbeView(const ProbeView&)            = delete;
    ProbeView& operator=(const ProbeView&) = delete;
    ProbeView(ProbeView&&)                 = delete;
    ProbeView& operator=(ProbeView&&)      = delete;
    ~ProbeView()                           = default;
    explicit ProbeView(bool reducedMotion)
    {
        RequireSucceeded(gpu.Create(), "create the motion probe WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        RequireSucceeded(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "share the motion probe graphics");
        RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach the motion probe view");
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = reducedMotion;
        view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        probe     = root->AddChild<MotionProbe>();
        probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 40.0f));
        view.Controls().SetRoot(std::move(root));
        RequireSucceeded(view.Prepare(120u, 80u), "prepare the motion probe view");
        static_cast<void>(view.AdvanceAnimation(nowMs)); // the new root's discovery tick
        Require(! AnimationRequested(view.GetAnimationRequest()), "the resting probe asks for nothing");
        probe->ticks = 0u;
    }
    DxUi::ControlHost& Host() noexcept
    {
        return view.Controls();
    }
    // Advances the application's clock by `stepMs`, as a loop at that frame interval does.
    void Frame(uint64_t stepMs)
    {
        nowMs += stepMs;
        static_cast<void>(view.AdvanceAnimation(nowMs));
    }
};
} // namespace

// The closed forms of the three regimes match the spring's equation integrated numerically, and start at (x0, v0).
void TestMotionSpringRegimesFollowTheirClosedForms()
{
    for (size_t regime = 0u; regime < kRegimes.size(); ++regime)
    {
        const MotionSpec& spec = kRegimes[regime];
        const double omega     = OmegaOf(spec);
        const double zeta      = static_cast<double>(spec.dampingRatio);
        for (const auto& [x0, v0] : std::array<std::pair<double, double>, 3>{{{1.0, 0.0}, {-40.0, 120.0}, {0.0, -300.0}}})
        {
            const MotionSample start = DxUi::Detail::EvaluateSpring(omega, zeta, x0, v0, 0.0);
            Require(std::fabs(static_cast<double>(start.value) - x0) <= 1e-4 && std::fabs(static_cast<double>(start.velocity) - v0) <= 1e-3,
                    "a spring starts at its displacement and velocity");
            for (const double seconds : {0.01, 0.05, 0.12, 0.25, 0.5})
            {
                const MotionSample closed  = DxUi::Detail::EvaluateSpring(omega, zeta, x0, v0, seconds);
                const auto [x, v]          = IntegrateSpring(omega, zeta, x0, v0, seconds);
                const double scale         = (std::max)({std::fabs(x0), std::fabs(v0) / omega, 1.0});
                const bool positionMatches = std::fabs(static_cast<double>(closed.value) - x) <= 1e-5 * scale;
                const bool velocityMatches = std::fabs(static_cast<double>(closed.velocity) - v) <= 1e-5 * scale * omega;
                if (! positionMatches || ! velocityMatches)
                    std::cerr << kRegimeNames[regime] << " x0=" << x0 << " v0=" << v0 << " t=" << seconds << ": closed (" << closed.value << ", "
                              << closed.velocity << ") integrated (" << x << ", " << v << ")\n";
                Require(positionMatches && velocityMatches, "each damping regime's closed form and derivative follow the spring's equation");
            }
        }
    }
    std::cout << "PASS motion springs follow their closed forms in all three damping regimes\n";
}

// |dx'| = 0 at a retarget, read independently of the stored start: the old motion just before the instant and the new one
// just after it agree in value and velocity, in each spring regime and for a timed token (a curve that becomes a Hermite
// segment, and a Hermite segment retargeted again), including retargets in the first milliseconds of curve.page and
// curve.fade, where the timed rule limits the carried velocity. Where the limit does not bite, the velocity is continuous
// as it is. An equal target keeps the motion as it is.
void TestMotionRetargetKeepsValueAndVelocityContinuous()
{
    const auto check = [](MotionValue& value, const MotionSpec& spec, uint64_t atUs, float target, const char* what)
    { return RequireRetargetContinuous(value, spec, spec, atUs, target, [&](MotionValue& moving) { moving.Retarget(target, atUs, kAnimate, spec); }, what); };
    for (size_t regime = 0u; regime < kRegimes.size(); ++regime)
    {
        const MotionSpec& spec = kRegimes[regime];
        MotionValue value(0.0f, MotionToken::SpringControl);
        value.Start(0.0f, 100.0f, Ms(1'000u), 0u, kAnimate, spec);
        Require(! check(value, spec, Ms(1'000u) + 47'123u, 30.0f, kRegimeNames[regime]), "a spring carries its velocity unlimited");
        Require(! check(value, spec, Ms(1'000u) + 91'007u, 250.0f, kRegimeNames[regime]), "a spring carries its velocity unlimited"); // mid-retarget
        Require(value.Target() == 250.0f && ! value.IsAtRest(), "the spring now heads for the new target");
    }
    for (const MotionToken token :
         {MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::SpringSpatial, MotionToken::CurvePage, MotionToken::CurveFade})
    {
        const MotionSpec& spec = DxUi::Detail::GetMotionSpec(token);
        MotionValue value(0.0f, token);
        value.Retarget(100.0f, Ms(2'000u), kAnimate);
        static_cast<void>(check(value, spec, Ms(2'000u) + 60'000u, 20.0f, "token"));
        static_cast<void>(check(value, spec, Ms(2'000u) + 95'500u, 70.0f, "token, retargeted again"));
    }
    // The first milliseconds of the timed tokens, where cubic-bezier(0, 0, 0, 1) and the fade are steepest.
    size_t limited   = 0u;
    size_t unlimited = 0u;
    for (const MotionToken token : {MotionToken::CurvePage, MotionToken::CurveFade})
    {
        const MotionSpec& spec = DxUi::Detail::GetMotionSpec(token);
        for (const uint64_t afterUs : {1'000u, 4'000u, 16'000u, 33'000u})
            for (const float target : {0.0f, 50.0f, 400.0f})
            {
                MotionValue value(0.0f, token);
                value.Retarget(100.0f, Ms(3'000u), kAnimate);
                const bool bit = check(value, spec, Ms(3'000u) + afterUs, target, "early timed retarget");
                (bit ? limited : unlimited) += 1u;
            }
    }
    Require(limited > 0u && unlimited > 0u, "the early retargets include both a limited and an unlimited carried velocity");
    // An equal target keeps the motion: no restart, the same samples.
    MotionValue value(0.0f, MotionToken::SpringControl);
    value.Retarget(100.0f, Ms(5'000u), kAnimate);
    const MotionSample before = value.SampleAt(Ms(5'080u));
    value.Retarget(100.0f, Ms(5'040u), kAnimate);
    const MotionSample after = value.SampleAt(Ms(5'080u));
    Require(before.value == after.value && before.velocity == after.velocity, "an equal target keeps the motion and its velocity");
    std::cout << "PASS motion retargets keep value and velocity continuous in every mode\n";
}

// Samples at 30, 60, 144 and 240 Hz on FX11's frame schedule are identical within 1e-5 at the instants the rates share
// (every 167 ms), with retargets at their own instants: springs, a timed curve and its Hermite retarget, an over-damped
// spring, a sequence with a delayed segment and a staggered group. A sample depends only on the time, never on the frames
// before it.
void TestMotionSamplesMatchAtEveryFrameRate()
{
    using PerformanceFixtures::Fx11::kRates;
    constexpr uint64_t kWindowMs = 1'200u;
    MotionValue single(0.0f, MotionToken::SpringControl);
    const MotionSpec overDamped = kRegimes[2];
    MotionSequence sequence(0.0f);
    std::array<MotionValue, 5> group{};

    std::vector<Scenario> scenarios;
    const auto singleValue = [&](const char* name, MotionToken token, std::vector<uint64_t> eventsMs, std::vector<float> targets)
    {
        Scenario scenario;
        scenario.name     = name;
        scenario.reset    = [&single, token] { single = MotionValue(0.0f, token); };
        scenario.eventsMs = std::move(eventsMs);
        scenario.apply    = [&single, targets](size_t index, uint64_t atUs) { single.Retarget(targets.at(index), atUs, kAnimate); };
        scenario.advance  = [&single](uint64_t nowUs) { return single.Advance(nowUs, kAnimate); };
        scenario.sample   = [&single](uint64_t nowUs) { return single.SampleAt(nowUs).value; };
        scenarios.push_back(std::move(scenario));
    };
    singleValue("spring.micro", MotionToken::SpringMicro, {0u, 70u, 333u}, {100.0f, 30.0f, 80.0f});
    singleValue("spring.control", MotionToken::SpringControl, {0u, 90u, 200u}, {100.0f, 30.0f, 80.0f});
    singleValue("spring.spatial", MotionToken::SpringSpatial, {0u, 125u, 401u}, {-24.0f, 12.0f, 0.0f});
    singleValue("curve.page", MotionToken::CurvePage, {0u, 120u, 500u}, {100.0f, 20.0f, 60.0f});
    singleValue("curve.fade", MotionToken::CurveFade, {0u, 50u, 77u}, {1.0f, 0.0f, 1.0f});
    {
        Scenario scenario;
        scenario.name     = "over-damped spring";
        scenario.reset    = [&single] { single = MotionValue(0.0f, MotionToken::SpringControl); };
        scenario.eventsMs = {0u, 150u};
        scenario.apply    = [&single, &overDamped](size_t index, uint64_t atUs) { single.Retarget(index == 0u ? 50.0f : -10.0f, atUs, kAnimate, overDamped); };
        scenario.advance  = [&single, &overDamped](uint64_t nowUs) { return single.Advance(nowUs, kAnimate, overDamped); };
        scenario.sample   = [&single, &overDamped](uint64_t nowUs) { return single.SampleAt(nowUs, overDamped).value; };
        scenarios.push_back(std::move(scenario));
    }
    {
        Scenario scenario;
        scenario.name  = "sequence";
        scenario.reset = [&sequence]
        {
            sequence.Clear(0.0f);
            Require(sequence.Append(1.0f, MotionToken::CurveFade) && sequence.Append(40.0f, MotionToken::SpringControl) &&
                        sequence.Append(70.0f, MotionToken::CurvePage, 50'000u),
                    "the sequence takes three segments");
        };
        scenario.eventsMs = {0u};
        scenario.apply    = [&sequence](size_t, uint64_t atUs) { sequence.Play(atUs, kAnimate); };
        scenario.advance  = [&sequence](uint64_t nowUs) { return sequence.Advance(nowUs, kAnimate); };
        scenario.sample   = [&sequence](uint64_t nowUs) { return sequence.SampleAt(nowUs).value; };
        scenarios.push_back(std::move(scenario));
    }
    {
        Scenario scenario;
        scenario.name     = "stagger";
        scenario.reset    = [&group] { group.fill(MotionValue(0.0f, MotionToken::CurveFade)); };
        scenario.eventsMs = {0u};
        scenario.apply    = [&group](size_t, uint64_t atUs)
        {
            for (size_t index = 0u; index < group.size(); ++index)
                group[index].Start(0.0f, 1.0f, atUs, DxUi::Detail::MotionStaggerDelayUs(index, MotionToken::CurveFade), kAnimate);
        };
        scenario.advance = [&group](uint64_t nowUs)
        {
            bool moving = false;
            for (MotionValue& value : group)
                moving = value.Advance(nowUs, kAnimate) || moving;
            return moving;
        };
        scenario.sample = [&group](uint64_t nowUs)
        {
            float sum = 0.0f;
            for (const MotionValue& value : group)
                sum += value.SampleAt(nowUs).value;
            return sum;
        };
        scenarios.push_back(std::move(scenario));
    }

    for (const Scenario& scenario : scenarios)
    {
        std::array<RateRun, kRates.size()> runs{};
        for (size_t rate = 0u; rate < kRates.size(); ++rate)
            runs[rate] = PlayAtRate(scenario, kRates[rate], kWindowMs);
        size_t shared  = 0u;
        float worst    = 0.0f;
        bool anyMotion = false;
        for (const auto& [atMs, reference] : runs[0].samples)
        {
            bool inEvery = true;
            for (size_t rate = 1u; rate < runs.size(); ++rate)
                inEvery = inEvery && runs[rate].samples.contains(atMs);
            if (! inEvery)
                continue;
            ++shared;
            for (size_t rate = 1u; rate < runs.size(); ++rate)
                worst = (std::max)(worst, std::fabs(runs[rate].samples.at(atMs) - reference));
            anyMotion = anyMotion || (atMs > 0u && atMs < 600u && reference != runs[0].samples.begin()->second);
        }
        std::cout << "motion " << scenario.name << ": " << shared << " shared instants, largest difference " << worst << '\n';
        Require(shared >= 7u, "the four rates share an instant every 167 ms");
        Require(anyMotion, "the scenario moves within the shared instants");
        Require(worst <= 1e-5f, "samples at 30, 60, 144 and 240 Hz agree within 1e-5 at shared instants");
    }
    std::cout << "PASS motion samples are identical at 30, 60, 144 and 240 Hz\n";
}

// A spring lands at its bound t_s (or at the first frame after it, so within one frame), the displacement it drops when it
// lands is within the settle tolerance, the bound holds (|x| <= epsilon for every t >= t_s), and after landing Advance asks
// for nothing more: in each regime, from rest and from a retarget that carries velocity, at 30 to 240 Hz.
void TestMotionSpringSettlesWithinItsBound()
{
    using PerformanceFixtures::Fx11::kRates;
    std::vector<std::pair<const char*, MotionSpec>> specs{{kRegimeNames[0], kRegimes[0]}, {kRegimeNames[1], kRegimes[1]}, {kRegimeNames[2], kRegimes[2]}};
    for (const MotionToken token : {MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::SpringSpatial})
        specs.emplace_back("token", DxUi::Detail::GetMotionSpec(token));
    for (const auto& [name, spec] : specs)
    {
        const double omega   = OmegaOf(spec);
        const double zeta    = static_cast<double>(spec.dampingRatio);
        const double epsilon = static_cast<double>(spec.settleEpsilon);
        for (const bool carryVelocity : {false, true})
        {
            for (const unsigned rate : kRates)
            {
                MotionValue value(0.0f, MotionToken::SpringControl);
                constexpr uint64_t kStartUs = 3'000'000u;
                value.Start(0.0f, 100.0f, kStartUs, 0u, kAnimate, spec);
                uint64_t fromUs = kStartUs;
                if (carryVelocity)
                {
                    fromUs = kStartUs + 40'000u;
                    value.Retarget(-60.0f, fromUs, kAnimate, spec);
                }
                const MotionSample origin = value.SampleAt(fromUs, spec);
                const double x0           = static_cast<double>(origin.value) - static_cast<double>(value.Target());
                const double v0           = static_cast<double>(origin.velocity);
                const uint64_t settleUs   = value.SettleUs(spec);
                const double settleS      = static_cast<double>(settleUs - fromUs) / 1e6;
                // t_s against the last instant a dense sweep finds |x| above epsilon, without the core's settle formula.
                if (rate == kRates[0]) // the same motion at every rate
                {
                    const double lastS = SweepLastAboveEpsilon(omega, zeta, x0, v0, epsilon, settleS + 0.5);
                    Require(settleS >= lastS && settleS <= lastS * 1.1 + 1e-3, "the value lands at its settle bound t_s, just after the last crossing");
                }
                // The bound holds from t_s on, and the value drops at most epsilon when it lands.
                for (double tau = settleS; tau <= 3.0 * settleS + 0.01; tau += 0.0005)
                    Require(std::fabs(static_cast<double>(DxUi::Detail::EvaluateSpring(omega, zeta, x0, v0, tau).value)) <= epsilon + 1e-6,
                            "|x| stays within epsilon from t_s on");
                Require(std::fabs(value.SampleAt(settleUs - 1u, spec).value - value.Target()) <= static_cast<float>(epsilon) + 1e-4f,
                        "landing drops at most epsilon");
                // Frames at the rate from the start: the first frame that finds it settled is within one frame of t_s. FX11's
                // schedule is in whole milliseconds, so one frame is up to the period rounded up (7 ms at 144 Hz).
                const uint64_t periodUs = Ms((1'000u + rate - 1u) / rate);
                uint64_t landedUs       = 0u;
                size_t ticksAfter       = 0u;
                for (size_t step = 1u; step < 2'000u; ++step)
                {
                    const uint64_t atUs = fromUs + Ms(PerformanceFixtures::Fx11::FrameTimeMs(rate, step));
                    const bool moving   = value.Advance(atUs, kAnimate, spec);
                    if (landedUs != 0u)
                    {
                        ticksAfter += moving ? 1u : 0u;
                        ticksAfter += value.NextWake(atUs, spec).kind == MotionWake::Kind::None ? 0u : 1u;
                        if (atUs > landedUs + Ms(500u))
                            break;
                    }
                    else if (! moving)
                    {
                        landedUs = atUs;
                        Require(value.IsAtRest() && value.SampleAt(atUs, spec).value == value.Target(), "a landed value rests on its target");
                    }
                }
                if (landedUs == 0u || landedUs > settleUs + periodUs || landedUs < settleUs)
                    std::cerr << name << " at " << rate << " Hz: t_s " << settleUs - fromUs << " us, landed at " << landedUs - fromUs << " us\n";
                Require(landedUs >= settleUs && landedUs <= settleUs + periodUs, "the value lands no later than t_s plus one frame");
                Require(ticksAfter == 0u, "after landing a value asks for no tick");
            }
        }
    }
    std::cout << "PASS motion springs land within t_s plus one frame and then ask for nothing\n";
}

// Timed curves: a cubic-bezier from rest, steps() in each jump mode (CSS values), a finite repeat and an alternating one,
// and a steps curve that wakes only at its jumps: between one wake and the next its value never changes.
void TestMotionTimedCurvesStepsRepeatAndReverse()
{
    using DxUi::Detail::EvaluateSteps;
    // steps(4, ...) at 0, 0.1, 0.25, 0.6, 0.99 and 1 of the interval (CSS Easing Functions, "step easing functions").
    constexpr std::array<uint64_t, 6> kAt{0u, 100u, 250u, 600u, 990u, 1'000u};
    constexpr std::array<std::array<float, 6>, 4> kExpected{{
        {0.25f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f},            // jump-start
        {0.0f, 0.0f, 0.25f, 0.5f, 0.75f, 1.0f},             // jump-end
        {0.0f, 0.0f, 1.0f / 3.0f, 2.0f / 3.0f, 1.0f, 1.0f}, // jump-none
        {0.2f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f},               // jump-both
    }};
    constexpr std::array<MotionStepJump, 4> kJumps{MotionStepJump::Start, MotionStepJump::End, MotionStepJump::None, MotionStepJump::Both};
    for (size_t jump = 0u; jump < kJumps.size(); ++jump)
        for (size_t index = 0u; index < kAt.size(); ++index)
            RequireFloatNear(EvaluateSteps(4u, kJumps[jump], kAt[index], 1'000u), kExpected[jump][index], 1e-6f, "steps() follows the CSS jump rules");

    // curve.page from rest: x0 + (target - x0) * cubic-bezier(0, 0, 0, 1)(progress), landing at its duration.
    {
        const MotionSpec& page = DxUi::Detail::GetMotionSpec(MotionToken::CurvePage);
        MotionValue value(10.0f, MotionToken::CurvePage);
        value.Retarget(110.0f, Ms(100u), kAnimate);
        for (const uint64_t atUs : {25'000u, 125'000u, 200'000u})
            RequireFloatNear(value.SampleAt(Ms(100u) + atUs).value,
                             10.0f + 100.0f *
                                         DxUi::Detail::SolveCubicBezier(0.0f, 0.0f, 0.0f, 1.0f, static_cast<float>(atUs) / static_cast<float>(page.durationUs)),
                             1e-4f,
                             "a timed token from rest plays its curve");
        Require(value.SettleUs() == Ms(100u) + page.durationUs, "a timed curve settles at its duration");
        Require(value.Advance(Ms(100u) + page.durationUs - 1u, kAnimate) && ! value.Advance(Ms(100u) + page.durationUs, kAnimate) && value.Target() == 110.0f,
                "and lands on its target there");
    }
    // A finite repeat that alternates: three iterations forward, back, forward; an even count ends where it began.
    {
        MotionSpec spec{};
        spec.durationUs  = 100'000u;
        spec.easing      = DxUi::Detail::MotionEasing::Linear;
        spec.repeatCount = 3u;
        spec.alternate   = true;
        MotionValue value(0.0f, MotionToken::CurveLoop);
        value.Start(0.0f, 10.0f, 0u, 0u, kAnimate, spec);
        RequireFloatNear(value.SampleAt(50'000u, spec).value, 5.0f, 1e-5f, "iteration 1 runs forward");
        RequireFloatNear(value.SampleAt(125'000u, spec).value, 7.5f, 1e-5f, "iteration 2 runs back");
        Require(value.SampleAt(125'000u, spec).velocity < 0.0f, "and its velocity is negative");
        RequireFloatNear(value.SampleAt(225'000u, spec).value, 2.5f, 1e-5f, "iteration 3 runs forward again");
        Require(value.SettleUs(spec) == 300'000u && ! value.Advance(300'000u, kAnimate, spec) && value.Target() == 10.0f,
                "three iterations land on the target");
        spec.repeatCount = 2u;
        value.Start(0.0f, 10.0f, 0u, 0u, kAnimate, spec);
        Require(! value.Advance(200'000u, kAnimate, spec) && value.Target() == 0.0f, "an even alternating count ends where it began");
    }
    // A loop never settles; under reduced motion it lands.
    {
        MotionValue loop(0.0f, MotionToken::CurveLoop);
        loop.Start(0.0f, 1.0f, 0u, 0u, kAnimate);
        Require(loop.SettleUs() == (std::numeric_limits<uint64_t>::max)() && loop.Advance(Ms(60'000u), kAnimate), "a loop never settles");
        RequireFloatNear(loop.SampleAt(Ms(60'500u)).value, 0.25f, 1e-5f, "a loop's phase comes from the clock");
        Require(! loop.Advance(Ms(60'500u), kReduced) && loop.IsAtRest(), "reduced motion stops a loop");
    }
    // Steps wake only at their jumps, forward and alternating, in every jump mode: between a wake and the next deadline the
    // value never changes, and the first sample at each deadline is the value from there on.
    for (const MotionStepJump jump : kJumps)
        for (const bool alternate : {false, true})
        {
            MotionSpec spec{};
            spec.durationUs  = 1'000u;
            spec.easing      = DxUi::Detail::MotionEasing::Steps;
            spec.steps       = 3u;
            spec.jump        = jump;
            spec.repeatCount = 4u;
            spec.alternate   = alternate;
            MotionValue value(0.0f, MotionToken::CurveBlink);
            value.Start(0.0f, 1.0f, 500u, 0u, kAnimate, spec);
            uint64_t now = 500u;
            size_t wakes = 0u;
            while (value.Advance(now, kAnimate, spec))
            {
                const MotionWake wake = value.NextWake(now, spec);
                Require(wake.kind == MotionWake::Kind::Deadline && wake.dueUs > now, "a steps curve asks for its next jump, not every frame");
                const float held = value.SampleAt(now, spec).value;
                for (uint64_t at = now + 1u; at < wake.dueUs; ++at)
                    Require(value.SampleAt(at, spec).value == held, "a steps curve holds between its wakes");
                now = wake.dueUs;
                Require(++wakes < 64u, "a steps curve settles");
            }
            Require(wakes >= 4u && value.IsAtRest(), "the steps curve woke at its jumps and landed");
        }
    // The blink token: two phases of 530 ms, forever, waking at each flip only.
    {
        MotionValue blink(0.0f, MotionToken::CurveBlink);
        blink.Start(0.0f, 1.0f, 0u, 0u, kAnimate);
        Require(blink.SampleAt(Ms(100u)).value == 0.0f && blink.SampleAt(Ms(600u)).value == 1.0f && blink.SampleAt(Ms(1'100u)).value == 0.0f,
                "curve.blink flips every 530 ms");
        Require(blink.NextWake(Ms(100u)).dueUs == Ms(530u) && blink.NextWake(Ms(530u)).dueUs == Ms(1'060u), "and wakes at each flip");
    }
    std::cout << "PASS motion timed curves, steps, repeat and reverse\n";
}

// The Newton solver that replaced the 14-step bisection is accurate to 1e-6 against a double-precision reference, and every
// EvaluateEasing caller sees its old value within 2e-4 (well under a hundredth of a DIP over the longest animated distance).
void TestMotionBezierSolverKeepsEasingCallers()
{
    constexpr std::array<std::array<float, 4>, 5> kCurves{{
        {0.0f, 0.0f, 0.0f, 1.0f},
        {0.55f, 0.55f, 0.0f, 1.0f},
        {0.25f, 0.1f, 0.25f, 1.0f},
        {0.42f, 0.0f, 0.58f, 1.0f},
        {1.0f, 0.0f, 1.0f, 1.0f},
    }};
    double worstReference = 0.0;
    for (const auto& curve : kCurves)
        for (int index = 0; index <= 2'000; ++index)
        {
            const float t        = static_cast<float>(index) / 2'000.0f;
            const double solved  = static_cast<double>(DxUi::Detail::SolveCubicBezier(curve[0], curve[1], curve[2], curve[3], t));
            const double precise = ReferenceBezier(curve[0], curve[1], curve[2], curve[3], static_cast<double>(t));
            worstReference       = (std::max)(worstReference, std::fabs(solved - precise));
        }
    float worstLegacy = 0.0f;
    for (int index = 0; index <= 2'000; ++index)
    {
        const float t = static_cast<float>(index) / 2'000.0f;
        worstLegacy = (std::max)(worstLegacy, std::fabs(DxUi::EvaluateEasing(DxUi::EasingCurve::FastDecelerate, t) - LegacyBezier(0.0f, 0.0f, 0.0f, 1.0f, t)));
        worstLegacy = (std::max)(worstLegacy, std::fabs(DxUi::EvaluateEasing(DxUi::EasingCurve::PointToPoint, t) - LegacyBezier(0.55f, 0.55f, 0.0f, 1.0f, t)));
    }
    std::cout << "motion bezier: largest error against the reference " << worstReference << ", largest change for EvaluateEasing callers " << worstLegacy
              << '\n';
    Require(worstReference <= 1e-6, "the cubic-bezier solver is accurate to 1e-6");
    Require(worstLegacy <= 2e-4f, "EvaluateEasing callers keep their curve within 2e-4");
    std::cout << "PASS motion bezier solver keeps the easing callers\n";
}

// A sequence chains its segments at the exact instant each lands (a delayed segment waits its delay), holds at most four
// inline, and a staggered group starts each member index * stagger later on the same curve.
void TestMotionSequenceAndStagger()
{
    MotionSequence sequence(0.0f);
    Require(sequence.Append(1.0f, MotionToken::CurveFade) && sequence.Append(2.0f, MotionToken::CurvePage, 40'000u) &&
                sequence.Append(3.0f, MotionToken::CurveFade) && sequence.Append(4.0f, MotionToken::SpringMicro),
            "a sequence holds four segments");
    Require(! sequence.Append(5.0f, MotionToken::CurveFade), "a fifth segment is refused: the capacity is fixed");
    const uint64_t fadeUs = DxUi::Detail::GetMotionSpec(MotionToken::CurveFade).durationUs;
    const uint64_t pageUs = DxUi::Detail::GetMotionSpec(MotionToken::CurvePage).durationUs;
    sequence.Play(0u, kAnimate);
    // One late frame jumps past the first segment and into the second's delay.
    Require(sequence.Advance(fadeUs + 10'000u, kAnimate), "the sequence still moves");
    Require(sequence.Value().Token() == MotionToken::CurvePage && sequence.SampleAt(fadeUs + 10'000u).value == 1.0f,
            "the second segment waits its delay at the first's target");
    const MotionWake delay = sequence.NextWake(fadeUs + 10'000u);
    Require(delay.kind == MotionWake::Kind::Deadline && delay.dueUs == fadeUs + 40'000u,
            "the delay is one deadline, from the instant the first segment landed");
    // A frame long after: the third segment started the instant the second landed.
    const uint64_t thirdStartUs = fadeUs + 40'000u + pageUs;
    Require(sequence.Advance(thirdStartUs + fadeUs / 2u, kAnimate), "the third segment runs");
    RequireFloatNear(sequence.SampleAt(thirdStartUs + fadeUs / 2u).value,
                     2.0f + DxUi::Detail::SolveCubicBezier(0.55f, 0.55f, 0.0f, 1.0f, 0.5f),
                     1e-5f,
                     "the third segment started exactly when the second landed");
    for (uint64_t at = thirdStartUs; sequence.Advance(at, kAnimate); at += 16'667u)
        Require(at < thirdStartUs + Ms(5'000u), "the sequence ends");
    Require(sequence.IsAtRest() && sequence.Value().Target() == 4.0f, "the sequence rests on its last target");
    sequence.Clear(0.0f);
    Require(sequence.Append(9.0f, MotionToken::CurvePage) && sequence.Append(-3.0f, MotionToken::SpringSpatial), "a cleared sequence takes new segments");
    sequence.Play(Ms(1u), kAnimate);
    Require(! sequence.Advance(Ms(2u), kReduced) && sequence.Value().Target() == -3.0f, "under reduced motion a sequence lands on its last target at once");

    std::array<MotionValue, 4> group{};
    const uint64_t staggerUs = DxUi::Detail::MotionStaggerDelayUs(1u, MotionToken::CurveFade);
    Require(staggerUs == 30'000u && DxUi::Detail::MotionStaggerDelayUs(3u, MotionToken::CurveFade) == 90'000u, "stagger is index times the token's stagger");
    for (size_t index = 0u; index < group.size(); ++index)
    {
        group[index] = MotionValue(0.0f, MotionToken::CurveFade);
        group[index].Start(0.0f, 1.0f, Ms(10u), DxUi::Detail::MotionStaggerDelayUs(index, MotionToken::CurveFade), kAnimate);
    }
    for (uint64_t at = Ms(10u); at < Ms(400u); at += 7'000u)
        for (size_t index = 1u; index < group.size(); ++index)
        {
            const uint64_t shifted = at + index * staggerUs;
            Require(group[index].SampleAt(shifted).value == group[0].SampleAt(at).value, "each staggered member is the first one shifted by index * stagger");
        }
    std::cout << "PASS motion sequences chain at landing instants and stagger shifts members\n";
}

// On a host: a value moves on the frames it asks for, lands, and asks for no tick after landing; a delay and a steps curve
// are deadlines, so nothing ticks before them; a retarget while moving keeps going without a second request.
void TestMotionValueAsksNoTickAfterSettle()
{
    ProbeView scene(false);
    DxUi::ControlHost& host = scene.Host();
    MotionProbe& probe      = *scene.probe;
    probe.Retarget(host, 100.0f);
    Require(scene.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous, "a moving value asks for every frame");
    for (size_t frame = 0u; frame < 12u; ++frame)
        scene.Frame(16u);
    Require(! probe.landed && probe.ticks > 0u, "the value moves on its frames");
    probe.Retarget(host, 40.0f);
    const uint64_t settleUs = probe.value.SettleUs();
    for (size_t frame = 0u; frame < 200u && ! probe.landed; ++frame)
        scene.Frame(16u);
    Require(probe.landed && probe.value.Target() == 40.0f, "the retargeted value lands");
    Require(Ms(probe.lastTickMs) >= settleUs && Ms(probe.lastTickMs) <= settleUs + Ms(16u), "it lands at the first frame of its settle instant");
    for (size_t frame = 0u; frame < 60u; ++frame)
        scene.Frame(16u);
    Require(probe.ticksAfterLanding == 0u, "after landing the host ticks it 0 times");
    Require(! AnimationRequested(scene.view.GetAnimationRequest()), "and nothing is requested");

    // A delayed start is one deadline: no tick before it.
    probe.value.SetToken(MotionToken::CurveFade, Ms(host.GetAnimationTickMs()));
    probe.ticks = 0u;
    probe.Start(host, 0.0f, 1.0f, Ms(300u));
    for (size_t frame = 0u; frame < 15u; ++frame) // 240 ms
        scene.Frame(16u);
    Require(probe.ticks == 0u, "nothing ticks during a delay");
    for (size_t frame = 0u; frame < 40u && ! probe.landed; ++frame)
        scene.Frame(16u);
    Require(probe.landed && probe.ticks > 1u, "after the delay the value moves and lands");

    // A steps curve (curve.blink) wakes at its flips only: 4 flips in 2.2 s of 16 ms frames.
    probe.value.SetToken(MotionToken::CurveBlink, Ms(host.GetAnimationTickMs()));
    probe.ticks = 0u;
    probe.Start(host, 0.0f, 1.0f, 0u);
    const uint64_t startMs = host.GetAnimationTickMs();
    std::vector<float> seen;
    size_t ticksBefore = 0u;
    for (size_t frame = 0u; frame < 138u; ++frame)
    {
        scene.Frame(16u);
        if (probe.ticks != ticksBefore)
        {
            ticksBefore = probe.ticks;
            seen.push_back(probe.value.SampleAt(Ms(probe.lastTickMs)).value);
        }
    }
    const uint64_t elapsedMs = host.GetAnimationTickMs() - startMs;
    if (seen.size() != elapsedMs / 530u)
        std::cerr << "blink ticks " << seen.size() << " over " << elapsedMs << " ms\n";
    Require(seen.size() == elapsedMs / 530u, "a steps loop ticks once per flip, never every frame");
    for (size_t flip = 0u; flip < seen.size(); ++flip)
        Require(seen[flip] == (flip % 2u == 0u ? 1.0f : 0.0f), "each flip shows the next phase");
    host.CancelAnimation(probe);
    std::cout << "PASS a motion value asks for no tick after it settles\n";
}

// Under reduced motion a retarget, a start, a delayed start and a sequence land at once and ask for no tick; a value moving
// when reduced motion turns on lands at its next tick and asks for none after it.
void TestMotionValueAsksNoTickUnderReducedMotion()
{
    {
        ProbeView scene(true);
        DxUi::ControlHost& host = scene.Host();
        MotionProbe& probe      = *scene.probe;
        probe.Retarget(host, 100.0f);
        Require(probe.value.IsAtRest() && probe.value.Target() == 100.0f, "a retarget under reduced motion lands at once");
        probe.value.SetToken(MotionToken::CurvePage, Ms(host.GetAnimationTickMs()));
        probe.Start(host, 0.0f, 50.0f, Ms(200u));
        Require(probe.value.IsAtRest() && probe.value.Target() == 50.0f, "a delayed start under reduced motion lands at once");
        probe.value.SetToken(MotionToken::CurveLoop, Ms(host.GetAnimationTickMs()));
        probe.Start(host, 0.0f, 1.0f, 0u);
        Require(probe.value.IsAtRest(), "a loop under reduced motion rests");
        Require(! AnimationRequested(scene.view.GetAnimationRequest()), "nothing is requested");
        for (size_t frame = 0u; frame < 40u; ++frame)
            scene.Frame(16u);
        Require(probe.ticks == 0u, "0 ticks under reduced motion");
    }
    {
        ProbeView scene(false);
        DxUi::ControlHost& host = scene.Host();
        MotionProbe& probe      = *scene.probe;
        probe.Retarget(host, 100.0f);
        scene.Frame(16u);
        scene.Frame(16u);
        Require(! probe.value.IsAtRest(), "the value moves with motion on");
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = true;
        host.SetTheme(theme);
        const size_t before = probe.ticks;
        for (size_t frame = 0u; frame < 40u; ++frame)
            scene.Frame(16u);
        Require(probe.value.IsAtRest() && probe.value.Target() == 100.0f, "turning reduced motion on lands a moving value");
        Require(probe.ticks <= before + 1u && probe.ticksAfterLanding == 0u, "at its next tick, after which it asks for none");
    }
    std::cout << "PASS a motion value asks for no tick under reduced motion\n";
}

// The policy's three modes and what each allows, the class of every token, and the policy a theme gives (MotionMode::Remove
// whatever the theme's form, until the controls follow it).
void TestMotionPolicyModesAndClasses()
{
    struct Row
    {
        bool reducedMotion;
        MotionMode form;
        MotionMode mode;
        bool fade;
        bool spatial;
        bool loop;
    };
    constexpr std::array<Row, 6> kRows{{
        {false, MotionMode::Full, MotionMode::Full, true, true, true},
        {false, MotionMode::Reduce, MotionMode::Full, true, true, true},
        {false, MotionMode::Remove, MotionMode::Full, true, true, true},
        {true, MotionMode::Full, MotionMode::Remove, false, false, false},
        {true, MotionMode::Reduce, MotionMode::Reduce, true, false, false},
        {true, MotionMode::Remove, MotionMode::Remove, false, false, false},
    }};
    const auto follows = [](const MotionPolicy& policy, const Row& row, const char* what)
    {
        Require(policy.Mode() == row.mode, what);
        Require(policy.Allows(MotionClass::Fade) == row.fade && policy.Allows(MotionClass::Spatial) == row.spatial &&
                    policy.Allows(MotionClass::Loop) == row.loop,
                what);
        Require(policy.ShouldAnimate() == (row.mode == MotionMode::Full), what);
        Require(policy.ResolveProgress(0.25f, 1.0f) == (row.reducedMotion ? 1.0f : 0.25f), what);
    };
    for (const Row& row : kRows)
    {
        follows(MotionPolicy{row.reducedMotion, row.form}, row, "the mode of a policy and the classes it allows");
        DxUi::ThemePalette theme = MakeAnimatedTestThemePalette(false);
        theme.reducedMotion      = row.reducedMotion;
        theme.reducedMotionForm  = row.form;
        follows(DxUi::Detail::ThemeMotionPolicy(theme), row.reducedMotion ? kRows.back() : kRows.front(), "the policy a theme gives");
    }
    Require(MotionPolicy{true}.Mode() == MotionMode::Remove && MotionPolicy{false}.Mode() == MotionMode::Full && MotionPolicy{}.Mode() == MotionMode::Full,
            "a policy built from one flag removes every motion or none");
    Require(DxUi::ThemePalette{}.reducedMotionForm == MotionMode::Remove && DxUi::MakeDefaultThemePalette(false).reducedMotionForm == MotionMode::Remove,
            "a theme removes motion unless the application selects another form");

    constexpr std::array<std::pair<MotionToken, MotionClass>, 7> kClasses{{
        {MotionToken::SpringMicro, MotionClass::Fade},
        {MotionToken::SpringControl, MotionClass::Spatial},
        {MotionToken::SpringSpatial, MotionClass::Spatial},
        {MotionToken::CurvePage, MotionClass::Spatial},
        {MotionToken::CurveFade, MotionClass::Fade},
        {MotionToken::CurveLoop, MotionClass::Loop},
        {MotionToken::CurveBlink, MotionClass::Loop},
    }};
    static_assert(kClasses.size() == static_cast<size_t>(MotionToken::Count));
    for (size_t index = 0u; index < kClasses.size(); ++index)
    {
        Require(static_cast<size_t>(kClasses[index].first) == index, "every token is named once");
        Require(ClassOf(kClasses[index].first) == kClasses[index].second, "the class of a token");
    }
    std::cout << "PASS motion policy modes and classes\n";
}

// Under MotionMode::Reduce a value, a color and a sequence follow the class of the token they move under: a fade plays and
// settles as with full motion, a spatial motion and a loop land at once and ask for no frame.
void TestMotionValuesUnderReduceFollowTheirClass()
{
    constexpr uint64_t start = Ms(1'000u);
    for (const MotionToken token : {MotionToken::SpringMicro, MotionToken::CurveFade})
    {
        MotionValue value(0.0f, token);
        MotionValue full(0.0f, token);
        value.Retarget(1.0f, start, kReduce);
        full.Retarget(1.0f, start, kAnimate);
        Require(! value.IsAtRest() && value.NextWake(start).kind == MotionWake::Kind::Frame, "a fade under reduce moves and asks for a frame");
        Require(value.SettleUs() == full.SettleUs(), "and settles when it does with full motion");
        const uint64_t half = start + (value.SettleUs() - start) / 2u;
        Require(value.Advance(half, kReduce) && value.SampleAt(half).value == full.SampleAt(half).value && value.SampleAt(half).value > 0.0f,
                "half way it is where full motion has it");
        Require(! value.Advance(value.SettleUs(), kReduce) && value.IsAtRest() && value.SampleAt(full.SettleUs()).value == 1.0f &&
                    value.NextWake(full.SettleUs()).kind == MotionWake::Kind::None,
                "it lands on its target and asks for nothing");
        value.Start(0.0f, 1.0f, start, 0u, kReduce);
        Require(! value.IsAtRest(), "a fade started under reduce moves");
        Require(! value.Advance(start + 1'000u, kReduced) && value.IsAtRest(), "and lands when the policy becomes remove");
    }
    for (const MotionToken token :
         {MotionToken::SpringControl, MotionToken::SpringSpatial, MotionToken::CurvePage, MotionToken::CurveLoop, MotionToken::CurveBlink})
    {
        const auto landed = [](const MotionValue& value) noexcept
        { return value.IsAtRest() && value.Target() == 1.0f && value.NextWake(start).kind == MotionWake::Kind::None; };
        MotionValue value(0.0f, token);
        value.Retarget(1.0f, start, kReduce);
        Require(landed(value), "a retarget outside the fades lands at once and asks for no frame");
        value.Start(0.0f, 1.0f, start, Ms(50u), kReduce);
        Require(landed(value), "a delayed start too");
        value.Snap(0.0f);
        value.Restart(1.0f, start, kReduce, token);
        Require(landed(value), "a restart too");
        value.Launch(0.0f, 2.0f, 1.0f, start, kReduce, token);
        Require(landed(value), "a launch with a velocity too");
        MotionValue changed(0.0f, MotionToken::SpringMicro);
        changed.Retarget(1.0f, start, kReduce, token);
        Require(landed(changed), "the token a retarget moves to decides, not the one it had");
        MotionValue moving(0.0f, token);
        moving.Retarget(1.0f, start, kAnimate);
        Require(! moving.IsAtRest() && ! moving.Advance(start + 1'000u, kReduce) && moving.IsAtRest(), "a value in flight lands at its next advance");
    }

    const MotionRgba white{1.0f, 1.0f, 1.0f, 1.0f};
    const MotionRgba black{0.0f, 0.0f, 0.0f, 1.0f};
    MotionColor fade(black, MotionToken::SpringMicro);
    fade.Retarget(white, MotionToken::SpringMicro, start, kReduce);
    Require(! fade.IsAtRest() && fade.Advance(start + 1'000u, kReduce), "a color fade under reduce moves");
    Require(! fade.Advance(fade.SettleUs(), kReduce) && fade.IsAtRest(), "and settles");
    MotionColor turn(black, MotionToken::SpringMicro);
    turn.Retarget(white, MotionToken::SpringControl, start, kReduce);
    Require(turn.IsAtRest() && turn.SampleAt(start).r == 1.0f, "a color moved by a spatial token lands at once");
    MotionColor flying(black, MotionToken::SpringControl);
    flying.Retarget(white, MotionToken::SpringControl, start, kAnimate);
    Require(! flying.IsAtRest() && ! flying.Advance(start + 1'000u, kReduce) && flying.IsAtRest(), "or at its next advance");

    // A sequence plays its fades and lands the rest in between, each at the instant the segment before it ended.
    MotionSequence sequence(0.0f);
    Require(sequence.Append(10.0f, MotionToken::SpringSpatial) && sequence.Append(11.0f, MotionToken::CurveFade) &&
                sequence.Append(20.0f, MotionToken::CurvePage) && sequence.Append(21.0f, MotionToken::CurveFade),
            "four segments");
    sequence.Play(start, kReduce);
    const uint64_t fadeUs = DxUi::Detail::GetMotionSpec(MotionToken::CurveFade).durationUs;
    Require(sequence.SampleAt(start).value == 10.0f && sequence.Advance(start, kReduce), "the spatial segment lands and the fade after it moves");
    Require(sequence.Advance(start + fadeUs, kReduce) && sequence.SampleAt(start + fadeUs).value == 20.0f,
            "the page segment lands the instant the first fade ends and the last fade starts there");
    Require(! sequence.Advance(start + 2u * fadeUs, kReduce) && sequence.SampleAt(start + 2u * fadeUs).value == 21.0f, "the last fade settles");
    // Reduce turned on while a spatial segment moves: it lands and the fade after it starts at that instant.
    MotionSequence switched(0.0f);
    Require(switched.Append(10.0f, MotionToken::SpringSpatial) && switched.Append(11.0f, MotionToken::CurveFade), "two segments");
    switched.Play(start, kAnimate);
    const uint64_t later = start + Ms(16u);
    Require(switched.Advance(later, kReduce) && switched.SampleAt(later).value == 10.0f, "the moving spatial segment lands, the fade starts");
    Require(! switched.Advance(later + fadeUs, kReduce) && switched.SampleAt(later + fadeUs).value == 11.0f, "and settles");
    std::cout << "PASS motion values under reduce follow their class\n";
}

// The timed retarget rule: the carried velocity is limited to |v T| <= 3 |target - x|. Toward the new target the segment is
// monotone and never passes it; away from it, it goes back past its start by at most 7/25 of the distance and never passes
// the target either. Retargets in the first milliseconds of curve.page and curve.fade, where the curves are steepest.
void TestMotionTimedRetargetLimitsCarriedVelocity()
{
    struct Case
    {
        MotionToken token;
        float distance;
        uint64_t afterUs;
        float target;
    };
    constexpr std::array<Case, 7> kCases{{
        {MotionToken::CurvePage, 100.0f, 1'000u, 0.0f},
        {MotionToken::CurvePage, 100.0f, 1'000u, 50.0f},
        {MotionToken::CurvePage, 100.0f, 16'000u, 50.0f},
        {MotionToken::CurvePage, 100.0f, 16'000u, 0.0f},
        {MotionToken::CurvePage, 100.0f, 33'000u, 400.0f},
        {MotionToken::CurveFade, 1.0f, 16'000u, 0.0f},
        {MotionToken::CurveFade, 1.0f, 1'000u, 0.0f},
    }};
    for (const Case& test : kCases)
    {
        const MotionSpec& spec = DxUi::Detail::GetMotionSpec(test.token);
        MotionValue value(0.0f, test.token);
        constexpr uint64_t kStartUs = Ms(4'000u);
        value.Retarget(test.distance, kStartUs, kAnimate);
        const uint64_t atUs        = kStartUs + test.afterUs;
        const MotionSample carried = value.SampleAt(atUs);
        value.Retarget(test.target, atUs, kAnimate);
        const double from          = static_cast<double>(carried.value);
        const double delta         = static_cast<double>(test.target) - from;
        const double seconds       = static_cast<double>(spec.durationUs) / 1e6;
        const double startVelocity = static_cast<double>(value.SampleAt(atUs).velocity);
        const double expected      = LimitedVelocity(static_cast<double>(carried.velocity), from, static_cast<double>(test.target), spec, spec);
        Require(std::fabs(startVelocity - expected) <= 1e-4 * (std::max)(1.0, std::fabs(expected)), "the segment starts at the carried velocity, limited");
        Require(std::fabs(startVelocity * seconds) <= 3.0 * std::fabs(delta) * (1.0 + 1e-6), "|v T| <= 3 |target - x|");
        double low      = from;
        double high     = from;
        double previous = from;
        bool monotone   = true;
        for (uint64_t us = atUs; us <= atUs + spec.durationUs; us += 25u)
        {
            const double sample = static_cast<double>(value.SampleAt(us).value);
            low                 = (std::min)(low, sample);
            high                = (std::max)(high, sample);
            monotone            = monotone && (sample - previous) * delta >= -1e-6 * (std::max)(1.0, std::fabs(delta));
            previous            = sample;
        }
        const double tolerance = 1e-5 * (std::max)(1.0, std::fabs(from) + std::fabs(delta));
        const bool toward      = static_cast<double>(carried.velocity) * delta > 0.0;
        const double beyond    = delta > 0.0 ? high - static_cast<double>(test.target) : static_cast<double>(test.target) - low;
        const double back      = delta > 0.0 ? from - low : high - from;
        std::cout << "motion " << (test.token == MotionToken::CurvePage ? "curve.page" : "curve.fade") << " 0 -> " << test.distance << " retargeted after "
                  << static_cast<double>(test.afterUs) / 1'000.0 << " ms to " << test.target << ": from " << from << ", carried velocity " << carried.velocity
                  << " limited to " << startVelocity << ", range [" << low << ", " << high << "]\n";
        Require(beyond <= tolerance, "a limited timed retarget never passes its target");
        if (toward)
            Require(monotone, "toward the target the segment is monotone");
        else
            Require(back <= 7.0 / 25.0 * std::fabs(delta) + tolerance, "away from the target it goes back past its start by at most 7/25 of the distance");
    }
    std::cout << "PASS a timed retarget limits the velocity it carries\n";
}

// A velocity read from a timed motion and handed to a spring is limited to omega |target - x|: a critically damped token
// does not pass its target, an under-damped one passes it by a few percent of the remaining distance, and a velocity
// pointing away takes the value beyond its start by at most a quarter of the distance. Switches from the first microsecond
// of curve.page, where its slope has no bound. A timed retarget to the value the motion has lands at once; a spring
// retargeted to its own value keeps its velocity.
void TestMotionTimedToSpringLimitsCarriedVelocity()
{
    constexpr uint64_t kStartUs = Ms(4'000u);
    constexpr std::array<uint64_t, 6> kAfterUs{1u, 100u, 1'000u, 4'000u, 16'000u, 60'000u};
    for (const MotionToken token : {MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::SpringSpatial})
    {
        const MotionSpec& spring = DxUi::Detail::GetMotionSpec(token);
        const bool critical      = spring.dampingRatio >= 1.0f;
        for (const uint64_t afterUs : kAfterUs)
            for (const bool away : {false, true})
            {
                MotionValue value(0.0f, MotionToken::CurvePage);
                value.Retarget(100.0f, kStartUs, kAnimate);
                const uint64_t atUs        = kStartUs + afterUs;
                const MotionSample carried = value.SampleAt(atUs);
                const float target         = away ? -100.0f : 100.0f;
                value.Retarget(target, atUs, kAnimate, token);
                const double from     = static_cast<double>(carried.value);
                const double distance = std::fabs(static_cast<double>(target) - from);
                const double started  = static_cast<double>(value.SampleAt(atUs).velocity);
                Require(carried.velocity > 0.0f && value.Token() == token && ! value.IsAtRest(), "the curve was moving and the spring took over");
                Require(std::fabs(started) <= OmegaOf(spring) * distance * (1.0 + 1e-5), "|v| <= omega |target - x| from a timed motion");
                const uint64_t settleUs = value.SettleUs();
                Require(settleUs > atUs && settleUs - atUs < Ms(5'000u), "the spring settles");
                double low  = from;
                double high = from;
                for (uint64_t us = atUs; us <= settleUs; us += 250u)
                {
                    const double sample = static_cast<double>(value.SampleAt(us).value);
                    low                 = (std::min)(low, sample);
                    high                = (std::max)(high, sample);
                }
                const double tolerance = static_cast<double>(spring.settleEpsilon) + 1e-5 * distance;
                const double beyond    = away ? static_cast<double>(target) - low : high - static_cast<double>(target);
                if (afterUs <= 1'000u)
                    std::cout << "motion curve.page 0 -> 100 handed to spring token " << static_cast<int>(token) << " after " << afterUs << " us toward "
                              << target << ": from " << from << ", carried velocity " << carried.velocity << " limited to " << started << ", range [" << low
                              << ", " << high << "]\n";
                if (away)
                {
                    Require(beyond <= (critical ? tolerance : 0.08 * distance), "turned around, the spring passes its target by its damping at most");
                    Require(high - from <= 0.25 * distance + tolerance, "away from the target it goes beyond its start by at most a quarter of the distance");
                }
                else
                    Require(beyond <= (critical ? tolerance : 0.08 * distance),
                            "toward the target a critical spring does not pass it and an under-damped one passes it by a few percent");
                Require(! value.Advance(settleUs, kAnimate) && value.SampleAt(settleUs).value == target, "and it lands on its target");
            }
    }
    // At the value the motion has: a timed retarget lands at once and asks for nothing (its limit leaves no velocity), and so
    // does a spring taking over from the curve; a spring retargeted to its own value keeps its velocity and goes on.
    {
        constexpr uint64_t kAtUs = kStartUs + 20'000u;
        MotionValue timed(0.0f, MotionToken::CurvePage);
        timed.Retarget(100.0f, kStartUs, kAnimate);
        const MotionSample moving = timed.SampleAt(kAtUs);
        MotionValue handed        = timed;
        timed.Retarget(moving.value, kAtUs, kAnimate);
        Require(moving.velocity != 0.0f && timed.IsAtRest() && timed.Target() == moving.value && timed.NextWake(kAtUs).kind == MotionWake::Kind::None,
                "a timed retarget to the value the motion has lands at once and asks for no frame");
        handed.Retarget(moving.value, kAtUs, kAnimate, MotionToken::SpringSpatial);
        Require(handed.IsAtRest() && handed.Target() == moving.value && handed.Token() == MotionToken::SpringSpatial,
                "a spring taking over from a curve at its own value lands at once");
        MotionValue spring(0.0f, MotionToken::SpringSpatial);
        spring.Retarget(100.0f, kStartUs, kAnimate);
        const MotionSample springing = spring.SampleAt(kAtUs);
        spring.Retarget(springing.value, kAtUs, kAnimate);
        Require(springing.velocity != 0.0f && ! spring.IsAtRest() && spring.SampleAt(kAtUs).velocity == springing.velocity,
                "a spring retargeted to its own value keeps its velocity");
    }
    std::cout << "PASS a spring limits the velocity it takes over from a timed motion\n";
}

// A value's spec is fixed between two starts: changing the token or the spec while it moves samples the motion with the old
// spec and continues with the new one from that value and velocity (limited by the timed rule when the new spec is timed),
// spring to spring, spring to timed and timed to spring, through SetToken, a Retarget with a token and the two-spec Retarget.
// A token change during a delay keeps the delay; the same token changes nothing.
void TestMotionSpecChangeInFlightKeepsValueAndVelocity()
{
    const MotionSpec& micro   = DxUi::Detail::GetMotionSpec(MotionToken::SpringMicro);
    const MotionSpec& control = DxUi::Detail::GetMotionSpec(MotionToken::SpringControl);
    const MotionSpec& page    = DxUi::Detail::GetMotionSpec(MotionToken::CurvePage);
    const MotionSpec& fade    = DxUi::Detail::GetMotionSpec(MotionToken::CurveFade);
    {
        MotionValue value(0.0f, MotionToken::SpringMicro);
        value.Retarget(100.0f, Ms(1'000u), kAnimate);
        const auto change = [](MotionValue& moving) { moving.SetToken(MotionToken::SpringControl, Ms(1'050u)); };
        static_cast<void>(RequireRetargetContinuous(value, micro, control, Ms(1'050u), 100.0f, change, "spring.micro to spring.control"));
        Require(value.Token() == MotionToken::SpringControl && value.Target() == 100.0f && ! value.IsAtRest(), "the value goes on with the new token");
    }
    {
        MotionValue value(0.0f, MotionToken::SpringControl);
        value.Retarget(100.0f, Ms(1'000u), kAnimate);
        const auto change = [](MotionValue& moving) { moving.Retarget(30.0f, Ms(1'040u), kAnimate, MotionToken::CurvePage); };
        static_cast<void>(RequireRetargetContinuous(value, control, page, Ms(1'040u), 30.0f, change, "spring.control to curve.page, retargeted"));
    }
    {
        MotionValue value(0.0f, MotionToken::SpringControl);
        value.Retarget(100.0f, Ms(1'000u), kAnimate);
        const auto change = [](MotionValue& moving) { moving.SetToken(MotionToken::CurveFade, Ms(1'120u)); };
        static_cast<void>(RequireRetargetContinuous(value, control, fade, Ms(1'120u), 100.0f, change, "spring.control to curve.fade"));
    }
    {
        MotionValue value(0.0f, MotionToken::CurvePage);
        value.Retarget(100.0f, Ms(1'000u), kAnimate);
        const auto change = [](MotionValue& moving) { moving.SetToken(MotionToken::SpringControl, Ms(1'060u)); };
        static_cast<void>(RequireRetargetContinuous(value, page, control, Ms(1'060u), 100.0f, change, "curve.page to spring.control"));
        Require(! value.Advance(value.SettleUs(), kAnimate) && value.Target() == 100.0f, "and lands where it was going");
    }
    {
        MotionValue value(0.0f, MotionToken::CurveFade);
        value.Retarget(1.0f, Ms(1'000u), kAnimate);
        const auto change = [](MotionValue& moving) { moving.Retarget(-1.0f, Ms(1'030u), kAnimate, MotionToken::SpringMicro); };
        static_cast<void>(RequireRetargetContinuous(value, fade, micro, Ms(1'030u), -1.0f, change, "curve.fade to spring.micro, retargeted"));
    }
    // Explicit specs: under-damped to over-damped, and under-damped to a timed spec.
    {
        MotionSpec timed = page;
        timed.durationUs = 400'000u;
        MotionValue value(0.0f, MotionToken::SpringControl);
        value.Start(0.0f, 100.0f, Ms(1'000u), 0u, kAnimate, kRegimes[0]);
        MotionValue other = value;
        const auto toOver = [](MotionValue& moving) { moving.Retarget(60.0f, Ms(1'070u), kAnimate, kRegimes[0], kRegimes[2]); };
        static_cast<void>(RequireRetargetContinuous(value, kRegimes[0], kRegimes[2], Ms(1'070u), 60.0f, toOver, "under-damped to over-damped"));
        const auto toTimed = [&timed](MotionValue& moving) { moving.Retarget(60.0f, Ms(1'070u), kAnimate, kRegimes[0], timed); };
        static_cast<void>(RequireRetargetContinuous(other, kRegimes[0], timed, Ms(1'070u), 60.0f, toTimed, "under-damped to timed"));
    }
    // During a delay a token change keeps the delay; at rest, and with the same token, it changes nothing else.
    {
        MotionValue value(0.0f, MotionToken::CurveFade);
        value.Start(0.0f, 1.0f, Ms(1'000u), Ms(100u), kAnimate);
        value.SetToken(MotionToken::SpringControl, Ms(1'020u));
        const MotionWake wake = value.NextWake(Ms(1'020u));
        Require(value.Token() == MotionToken::SpringControl && value.SampleAt(Ms(1'090u)).value == 0.0f && wake.kind == MotionWake::Kind::Deadline &&
                    wake.dueUs == Ms(1'100u),
                "a token change during a delay keeps the delay");
        Require(value.SampleAt(Ms(1'150u)).value > 0.0f && value.Target() == 1.0f, "and the value then moves with the new token");
        MotionValue same(0.0f, MotionToken::SpringControl);
        same.Retarget(100.0f, Ms(1'000u), kAnimate);
        const MotionSample before = same.SampleAt(Ms(1'080u));
        same.SetToken(MotionToken::SpringControl, Ms(1'040u));
        const MotionSample after = same.SampleAt(Ms(1'080u));
        Require(before.value == after.value && before.velocity == after.velocity, "the same token changes nothing");
        MotionValue resting(5.0f, MotionToken::SpringControl);
        resting.SetToken(MotionToken::CurvePage, Ms(1'000u));
        Require(resting.IsAtRest() && resting.Token() == MotionToken::CurvePage && resting.Target() == 5.0f, "at rest only the token changes");
    }
    std::cout << "PASS changing a value's spec in flight keeps value and velocity\n";
}

// The settle bound is true and tight: for every t >= t_s a dense sweep (10 us) finds |x| within epsilon, in each damping
// regime and for damping ratios within 1e-5 of critical, from rest and with velocities toward and away from the target;
// across zeta = 1 it does not jump; and for the three spring tokens at distances 1, 100 and 10,000 it is within 20 us of
// the last instant the sweep finds |x| above epsilon.
void TestMotionSpringSettleBoundIsTrueAndTight()
{
    constexpr double kEpsilon = 0.001;
    const double omega        = 2.0 * std::numbers::pi / 0.3;
    constexpr std::array<double, 9> kZetas{0.5, 0.86, 1.0 - 1e-5, 1.0 - 1e-6, 1.0, 1.0 + 1e-6, 1.0 + 2e-6, 1.0 + 1e-5, 1.8};
    constexpr std::array<std::pair<double, double>, 8> kStarts{
        {{-100.0, 0.0}, {1.0, 0.0}, {-40.0, 120.0}, {0.0, -300.0}, {-100.0, 5'000.0}, {100.0, -5'000.0}, {0.0005, 1.0}, {50.0, -2'000.0}}};
    std::vector<double> nearCritical;
    for (const double zeta : kZetas)
        for (const auto& [x0, v0] : kStarts)
        {
            const double settleS = DxUi::Detail::SpringSettleSeconds(omega, zeta, x0, v0, kEpsilon);
            Require(std::isfinite(settleS) && settleS >= 0.0, "the settle bound is finite");
            const double lastS = SweepLastAboveEpsilon(omega, zeta, x0, v0, kEpsilon, settleS + (std::max)(settleS, 0.3));
            if (lastS > settleS)
                std::cerr << "zeta " << zeta << " x0 " << x0 << " v0 " << v0 << ": bound " << settleS << " s, |x| above epsilon at " << lastS << " s\n";
            Require(lastS <= settleS, "for every t >= t_s the value is within epsilon");
            if (x0 == -100.0 && v0 == 0.0 && std::fabs(zeta - 1.0) <= 1e-5)
                nearCritical.push_back(settleS);
        }
    const auto [fewest, most] = std::minmax_element(nearCritical.begin(), nearCritical.end());
    std::cout << "motion settle bound within 1e-5 of critical damping: " << *fewest << " s to " << *most << " s\n";
    Require(*most <= *fewest * 1.01, "the bound does not jump across zeta = 1");
    for (const MotionToken token : {MotionToken::SpringMicro, MotionToken::SpringControl, MotionToken::SpringSpatial})
    {
        const MotionSpec& spec = DxUi::Detail::GetMotionSpec(token);
        for (const double distance : {1.0, 100.0, 10'000.0})
        {
            const double tokenOmega = OmegaOf(spec);
            const double zeta       = static_cast<double>(spec.dampingRatio);
            const double epsilon    = static_cast<double>(spec.settleEpsilon);
            const double settleS    = DxUi::Detail::SpringSettleSeconds(tokenOmega, zeta, -distance, 0.0, epsilon);
            const double lastS      = SweepLastAboveEpsilon(tokenOmega, zeta, -distance, 0.0, epsilon, settleS + 0.5);
            std::cout << "motion token " << static_cast<int>(token) << " over " << distance << ": t_s " << settleS << " s, last crossing " << lastS << " s\n";
            // The sweep's grid is 10 us and the bound is the crossing itself: it lies within two grid steps of the last
            // instant the sweep finds |x| above epsilon.
            Require(lastS <= settleS && settleS <= lastS + 2e-5, "a token's settle bound is within 20 us of the last crossing");
        }
    }
    std::cout << "PASS the spring settle bound is true and tight\n";
}

// A non-finite target, start or velocity snaps the value to its last finite target (0 when it never had one) and it asks for
// no tick.
void TestMotionNonFiniteInputSnaps()
{
    const float infinity   = std::numeric_limits<float>::infinity();
    const float notANumber = std::numeric_limits<float>::quiet_NaN();
    for (const float bad : {infinity, -infinity, notANumber})
    {
        MotionValue value(0.0f, MotionToken::SpringControl);
        value.Retarget(100.0f, Ms(1'000u), kAnimate);
        value.Retarget(bad, Ms(1'020u), kAnimate);
        Require(value.IsAtRest() && value.Target() == 100.0f && value.SampleAt(Ms(1'020u)).value == 100.0f, "a non-finite target lands on the last finite one");
        Require(value.NextWake(Ms(1'020u)).kind == MotionWake::Kind::None, "and asks for no tick");
        MotionValue started(5.0f, MotionToken::CurvePage);
        started.Start(bad, 20.0f, Ms(1'000u), 0u, kAnimate);
        Require(started.IsAtRest() && started.Target() == 20.0f && started.NextWake(Ms(1'000u)).kind == MotionWake::Kind::None,
                "a non-finite start lands on the target");
        started.Start(0.0f, bad, Ms(1'000u), Ms(50u), kAnimate);
        Require(started.IsAtRest() && started.Target() == 20.0f, "a non-finite target in a start keeps the last finite target");
        started.Snap(bad);
        Require(started.IsAtRest() && started.Target() == 20.0f, "a non-finite snap keeps the last finite target");
        MotionValue fresh(bad, MotionToken::SpringMicro);
        Require(fresh.IsAtRest() && fresh.Target() == 0.0f, "a value made non-finite rests at 0");
        fresh.Retarget(bad, Ms(1u), kAnimate);
        Require(fresh.IsAtRest() && fresh.Target() == 0.0f && fresh.NextWake(Ms(1u)).kind == MotionWake::Kind::None, "and stays there");
    }
    // A velocity that is not finite: a spring across the whole float range.
    MotionValue huge(0.0f, MotionToken::SpringControl);
    huge.Start(-3e38f, 3e38f, Ms(1'000u), 0u, kAnimate);
    Require(! std::isfinite(huge.SampleAt(Ms(1'010u)).velocity), "the spring's velocity overflows a float");
    huge.Retarget(7.0f, Ms(1'010u), kAnimate);
    Require(huge.IsAtRest() && huge.Target() == 7.0f && huge.NextWake(Ms(1'010u)).kind == MotionWake::Kind::None,
            "a non-finite velocity snaps to the target and asks for no tick");
    // Its value stays finite all along: the displacement is added to the target in double before the cast (a float sum of
    // 3e38 and -6e38 overflows to -infinity).
    MotionValue wide(0.0f, MotionToken::SpringControl);
    wide.Start(-3e38f, 3e38f, Ms(1'000u), 0u, kAnimate);
    for (uint64_t at = Ms(1'000u); at <= Ms(1'400u); at += 3'000u)
        Require(std::isfinite(wide.SampleAt(at).value) && std::isfinite(wide.SampleUnlanded(at).value),
                "a spring between huge finite values samples finite values");
    std::cout << "PASS non-finite motion input snaps to the last finite target\n";
}

// Two retargets at the same instant give the motion the last one alone gives: for a steps curve in each jump mode (a jump at
// the start must not move the second retarget's start), for a moving timed value (the limited velocity must not be carried
// twice) and for a spring. An alternating curve with an even count ends where it began, so a retarget to its original target
// is a change, and one to its start keeps the motion.
void TestMotionSameInstantRetargetsAndAlternatingTarget()
{
    for (const MotionStepJump jump : {MotionStepJump::Start, MotionStepJump::End, MotionStepJump::None, MotionStepJump::Both})
    {
        MotionSpec spec{};
        spec.durationUs  = 1'000u;
        spec.easing      = DxUi::Detail::MotionEasing::Steps;
        spec.steps       = 4u;
        spec.jump        = jump;
        spec.repeatCount = 1u;
        MotionValue twice(0.0f, MotionToken::CurveBlink);
        MotionValue once(0.0f, MotionToken::CurveBlink);
        twice.Retarget(10.0f, 5'000u, kAnimate, spec);
        twice.Retarget(-10.0f, 5'000u, kAnimate, spec);
        once.Retarget(-10.0f, 5'000u, kAnimate, spec);
        for (uint64_t at = 5'000u; at <= 6'100u; at += 50u)
            Require(twice.SampleAt(at, spec).value == once.SampleAt(at, spec).value, "two retargets of a steps curve in one instant equal the last alone");
        Require(twice.SettleUs(spec) == once.SettleUs(spec), "and settle together");
    }
    for (const MotionToken token : {MotionToken::CurvePage, MotionToken::SpringControl})
    {
        MotionValue twice(0.0f, token);
        twice.Retarget(100.0f, Ms(1'000u), kAnimate);
        twice.Retarget(0.0f, Ms(1'002u), kAnimate); // a timed value carries a velocity the rule limits
        MotionValue once = twice;
        twice.Retarget(-50.0f, Ms(1'040u), kAnimate);
        twice.Retarget(300.0f, Ms(1'040u), kAnimate);
        once.Retarget(300.0f, Ms(1'040u), kAnimate);
        for (uint64_t at = Ms(1'040u); at <= Ms(1'400u); at += 7'000u)
        {
            const MotionSample a = twice.SampleAt(at);
            const MotionSample b = once.SampleAt(at);
            Require(a.value == b.value && a.velocity == b.velocity, "two retargets of a moving value in one instant equal the last alone");
        }
    }
    MotionSpec alternating{};
    alternating.durationUs  = 100'000u;
    alternating.easing      = DxUi::Detail::MotionEasing::Linear;
    alternating.repeatCount = 2u;
    alternating.alternate   = true;
    MotionValue value(0.0f, MotionToken::CurveLoop);
    value.Start(0.0f, 10.0f, 0u, 0u, kAnimate, alternating);
    MotionValue kept = value;
    kept.Retarget(0.0f, 50'000u, kAnimate, alternating);
    for (uint64_t at = 50'000u; at <= 200'000u; at += 10'000u)
        Require(kept.SampleAt(at, alternating).value == value.SampleAt(at, alternating).value, "a retarget to where the alternation ends keeps the motion");
    value.Retarget(10.0f, 50'000u, kAnimate, alternating);
    Require(! value.IsAtRest(), "a retarget to the original target of an even alternation is a change");
    Require(! value.Advance(value.SettleUs(alternating), kAnimate, alternating) && value.Target() == 10.0f &&
                value.SampleAt(Ms(1'000u), alternating).value == 10.0f,
            "and the value ends on that target");
    std::cout << "PASS same-instant retargets and alternating targets\n";
}

// The same-instant rule for every pair of change kinds: a first change of any kind (a retarget under each token, one that
// lands at the current value, RetargetUnlanded, Restart, SetToken), then a last change at the same instant, gives exactly
// (bit for bit, value and velocity) what the last change alone gives, from a moving spring and from a moving timed curve,
// where the velocity limits bite. The review's case: a SpringMicro value 0 to 100 at +20 ms (x = 20.484, v = 1518.4/s)
// retargeted to x + 1 under CurveFade then under SpringMicro keeps 1518.4/s and peaks at 34.088 (the first change's
// Hermite limit, 3/T = 21.4/s, carried into the spring, peaked at 21.484). The one exception: a last change back to the
// motion before the first continues from that instant's state, the same path up to rounding.
void TestMotionSameInstantChangesOfEveryKind()
{
    const uint64_t startUs = Ms(1'000u);
    const uint64_t turnUs  = startUs + Ms(20u);
    // The review's numbers.
    {
        MotionValue base(0.0f, MotionToken::SpringMicro);
        base.Retarget(100.0f, startUs, kAnimate);
        const MotionSample here = base.SampleAt(turnUs);
        std::cout << "  SpringMicro 0 to 100 at +20 ms: x " << here.value << ", v " << here.velocity << "/s\n";
        Require(std::fabs(here.value - 20.484f) <= 2e-3f && std::fabs(here.velocity - 1518.4f) <= 0.1f, "the review's state at +20 ms");
        MotionValue once  = base;
        MotionValue twice = base;
        once.Retarget(here.value + 1.0f, turnUs, kAnimate, MotionToken::SpringMicro);
        twice.Retarget(here.value + 1.0f, turnUs, kAnimate, MotionToken::CurveFade);
        twice.Retarget(here.value + 1.0f, turnUs, kAnimate, MotionToken::SpringMicro);
        float peak = 0.0f;
        for (uint64_t at = turnUs; at <= turnUs + Ms(600u); at += 100u)
        {
            const MotionSample a = once.SampleAt(at);
            const MotionSample b = twice.SampleAt(at);
            Require(a.value == b.value && a.velocity == b.velocity, "CurveFade then SpringMicro equals SpringMicro alone");
            peak = (std::max)(peak, b.value);
        }
        std::cout << "  same instant: v at the turn " << twice.SampleAt(turnUs).velocity << "/s, peak " << peak << '\n';
        Require(twice.SampleAt(turnUs).velocity == here.velocity && std::fabs(peak - 34.088f) <= 5e-3f, "it keeps 1518.4/s and peaks at 34.088");
        Require(once.SettleUs() == twice.SettleUs(), "and lands at the same instant");
    }
    // Every pair of kinds, from a moving spring and from a moving timed curve.
    using Change = std::function<void(MotionValue&, float)>;
    struct Named
    {
        const char* name;
        Change change;
    };
    const auto retarget = [&](MotionToken token, float offset)
    { return Change([=](MotionValue& value, float x) { value.Retarget(x + offset, turnUs, kAnimate, token); }); };
    const std::vector<Named> firsts{
        Named{"retarget under CurveFade", retarget(MotionToken::CurveFade, 37.0f)},
        Named{"retarget under CurvePage", retarget(MotionToken::CurvePage, -12.0f)},
        Named{"retarget under SpringSpatial", retarget(MotionToken::SpringSpatial, 37.0f)},
        Named{"retarget under SpringMicro", retarget(MotionToken::SpringMicro, 5.0f)},
        Named{"retarget under CurveFade to the current value (lands)", retarget(MotionToken::CurveFade, 0.0f)},
        Named{"retarget under SpringControl to the current value", retarget(MotionToken::SpringControl, 0.0f)},
        Named{"RetargetUnlanded", Change([&](MotionValue& value, float x) { value.RetargetUnlanded(x + 9.0f, turnUs, kAnimate, MotionToken::SpringControl); })},
        Named{"Restart under CurveLoop", Change([&](MotionValue& value, float x) { value.Restart(x + 30.0f, turnUs, kAnimate, MotionToken::CurveLoop); })},
        Named{"Restart under SpringControl",
              Change([&](MotionValue& value, float x) { value.Restart(x - 30.0f, turnUs, kAnimate, MotionToken::SpringControl); })},
        Named{"SetToken CurveFade", Change([&](MotionValue& value, float) { value.SetToken(MotionToken::CurveFade, turnUs); })},
        Named{"SetToken SpringSpatial", Change([&](MotionValue& value, float) { value.SetToken(MotionToken::SpringSpatial, turnUs); })},
    };
    const std::vector<Named> lasts{
        Named{"retarget to x + 1 under SpringMicro", retarget(MotionToken::SpringMicro, 1.0f)},
        Named{"retarget to x + 1 under CurveFade", retarget(MotionToken::CurveFade, 1.0f)},
        Named{"retarget to x + 1 under SpringSpatial", retarget(MotionToken::SpringSpatial, 1.0f)},
        Named{"retarget to x - 40 under CurvePage", retarget(MotionToken::CurvePage, -40.0f)},
        Named{"RetargetUnlanded to x + 2",
              Change([&](MotionValue& value, float x) { value.RetargetUnlanded(x + 2.0f, turnUs, kAnimate, MotionToken::SpringMicro); })},
        Named{"Restart under CurveBlink", Change([&](MotionValue& value, float x) { value.Restart(x + 3.0f, turnUs, kAnimate, MotionToken::CurveBlink); })},
    };
    size_t pairs = 0u;
    for (const MotionToken baseToken : {MotionToken::SpringMicro, MotionToken::CurvePage})
    {
        MotionValue base(0.0f, baseToken);
        base.Retarget(100.0f, startUs, kAnimate);
        const float x = base.SampleAt(turnUs).value;
        for (const Named& first : firsts)
        {
            for (const Named& last : lasts)
            {
                MotionValue once  = base;
                MotionValue twice = base;
                last.change(once, x);
                first.change(twice, x);
                last.change(twice, x);
                Require(once.IsAtRest() == twice.IsAtRest() && once.Target() == twice.Target() && once.Token() == twice.Token(), "the same motion");
                for (uint64_t at = turnUs; at <= turnUs + Ms(800u); at += 1'300u)
                {
                    const MotionSample a = once.SampleAt(at);
                    const MotionSample b = twice.SampleAt(at);
                    if (a.value != b.value || a.velocity != b.velocity)
                        std::cerr << "  from " << (baseToken == MotionToken::SpringMicro ? "a spring" : "a timed curve") << ", " << first.name << " then "
                                  << last.name << ": at +" << (at - turnUs) << " us " << b.value << ", " << b.velocity << " against " << a.value << ", "
                                  << a.velocity << '\n';
                    Require(a.value == b.value && a.velocity == b.velocity, "two changes in one instant give what the last alone gives");
                }
                Require(once.SettleUs() == twice.SettleUs(), "and land at the same instant");
                ++pairs;
            }
        }
        // A token change after a same-instant change acts as if that change had been made with the new token.
        MotionValue once  = base;
        MotionValue twice = base;
        once.Retarget(x + 1.0f, turnUs, kAnimate, MotionToken::CurveFade);
        twice.Retarget(x + 1.0f, turnUs, kAnimate, MotionToken::SpringMicro);
        twice.SetToken(MotionToken::CurveFade, turnUs);
        for (uint64_t at = turnUs; at <= turnUs + Ms(300u); at += 1'300u)
            Require(once.SampleAt(at).value == twice.SampleAt(at).value && once.SampleAt(at).velocity == twice.SampleAt(at).velocity,
                    "SetToken after a change in the same instant equals that change under the new token");
        // The same after a Restart: restarted under the new token, from rest (not a Hermite segment carrying the velocity the
        // restart kept for a second change).
        MotionValue restartedOnce  = base;
        MotionValue restartedTwice = base;
        restartedOnce.Restart(x + 30.0f, turnUs, kAnimate, MotionToken::CurveFade);
        restartedTwice.Restart(x + 30.0f, turnUs, kAnimate, MotionToken::CurveLoop);
        restartedTwice.SetToken(MotionToken::CurveFade, turnUs);
        Require(restartedTwice.Token() == MotionToken::CurveFade && restartedTwice.SampleAt(turnUs).velocity == 0.0f,
                "SetToken after a Restart in the same instant starts from rest");
        for (uint64_t at = turnUs; at <= turnUs + Ms(300u); at += 1'300u)
            Require(restartedOnce.SampleAt(at).value == restartedTwice.SampleAt(at).value &&
                        restartedOnce.SampleAt(at).velocity == restartedTwice.SampleAt(at).velocity,
                    "SetToken after a Restart in the same instant equals that Restart under the new token");
        Require(restartedOnce.SettleUs() == restartedTwice.SettleUs(), "and lands with it");
        // The exception: a last change back to the motion before the first continues from the state at that instant, the same
        // path up to rounding.
        MotionValue back = base;
        back.Retarget(x + 37.0f, turnUs, kAnimate, MotionToken::CurveFade);
        back.Retarget(100.0f, turnUs, kAnimate, baseToken);
        float worst = 0.0f;
        for (uint64_t at = turnUs; at <= turnUs + Ms(800u); at += 1'300u)
            worst = (std::max)(worst, std::fabs(back.SampleAt(at).value - base.SampleAt(at).value));
        std::cout << "  back to the motion before the first change, from " << (baseToken == MotionToken::SpringMicro ? "a spring" : "a timed curve")
                  << ": largest difference " << worst << '\n';
        if (baseToken == MotionToken::SpringMicro)
            Require(worst <= 1e-3f, "a spring back to its own motion takes the same path up to rounding");
        else
        {
            // A Hermite segment from (x, v) at the turn to (100, 0) over the token's duration, v limited to 3 |100 - x| / T,
            // computed here independently and compared sample by sample.
            const MotionSpec& page = DxUi::Detail::GetMotionSpec(MotionToken::CurvePage);
            const MotionSample at  = base.SampleAt(turnUs);
            const double seconds   = static_cast<double>(page.durationUs) / 1e6;
            const double v         = LimitedVelocity(at.velocity, at.value, 100.0, page, page);
            Require(back.Target() == 100.0f && ! back.IsAtRest() && back.SettleUs() == turnUs + page.durationUs,
                    "a timed curve back to its target continues as a Hermite segment over its duration");
            for (uint64_t atUs = turnUs; atUs <= turnUs + page.durationUs; atUs += 1'300u)
            {
                const double s = static_cast<double>(atUs - turnUs) / static_cast<double>(page.durationUs);
                const double expected =
                    (2.0 * s * s * s - 3.0 * s * s + 1.0) * at.value + (s * s * s - 2.0 * s * s + s) * v * seconds + (-2.0 * s * s * s + 3.0 * s * s) * 100.0;
                Require(std::fabs(back.SampleAt(atUs).value - expected) <= 1e-3, "the Hermite segment's samples");
            }
            Require(back.SampleAt(turnUs + page.durationUs).value == 100.0f, "it ends on its target");
        }
    }
    std::cout << "PASS " << pairs << " same-instant pairs of change kinds give what the last change alone gives\n";
}

// Restart starts the token's curve from the unlanded value with no velocity (what Start from that value gives); it lands
// under reduced motion and on a non-finite target. RetargetUnlanded continues a spring past its own settle instant from its
// closed form, where Retarget continues from its target. SampleUnlanded is SampleAt before the settle instant, the closed
// form after it, and solves no settle bound.
void TestMotionRestartRetargetUnlandedAndSampleUnlanded()
{
    const uint64_t startUs = Ms(1'000u);
    MotionValue base(0.0f, MotionToken::SpringMicro);
    base.Retarget(100.0f, startUs, kAnimate);
    const uint64_t turnUs   = startUs + Ms(20u);
    const MotionSample here = base.SampleAt(turnUs);
    for (const MotionToken token : {MotionToken::CurvePage, MotionToken::CurveLoop, MotionToken::CurveBlink, MotionToken::SpringControl})
    {
        MotionValue restarted = base;
        restarted.Restart(200.0f, turnUs, kAnimate, token);
        MotionValue started(here.value, token);
        started.Start(here.value, 200.0f, turnUs, 0u, kAnimate);
        Require(restarted.Token() == token && restarted.Target() == 200.0f && ! restarted.IsAtRest(), "a restart moves under the new token");
        for (uint64_t at = turnUs; at <= turnUs + Ms(900u); at += 2'300u)
            Require(restarted.SampleAt(at).value == started.SampleAt(at).value && restarted.SampleAt(at).velocity == started.SampleAt(at).velocity,
                    "a restart is the curve from the current value with no velocity");
    }
    {
        MotionValue reduced = base;
        reduced.Restart(200.0f, turnUs, MotionPolicy{true}, MotionToken::CurvePage);
        Require(reduced.IsAtRest() && reduced.Target() == 200.0f, "a restart under reduced motion lands");
        MotionValue bad = base;
        bad.Restart(std::numeric_limits<float>::quiet_NaN(), turnUs, kAnimate, MotionToken::CurvePage);
        Require(bad.IsAtRest() && bad.Target() == 100.0f, "a restart to a non-finite target lands on the last finite one");
        MotionValue same = base;
        same.Restart(here.value, turnUs, kAnimate, MotionToken::SpringControl);
        Require(same.IsAtRest() && same.Target() == here.value, "a spring restart at its own value lands");
    }
    // Past the spring's own settle instant.
    const uint64_t settleUs     = base.SettleUs();
    const uint64_t pastUs       = settleUs + Ms(1u);
    const MotionSample unlanded = base.SampleUnlanded(pastUs);
    Require(base.SampleAt(pastUs).value == 100.0f && base.SampleAt(pastUs).velocity == 0.0f, "SampleAt lands the spring past its settle instant");
    Require(unlanded.value != 100.0f && std::fabs(unlanded.value - 100.0f) <= DxUi::Detail::GetMotionSpec(MotionToken::SpringMicro).settleEpsilon,
            "SampleUnlanded is the closed form there, within the settle tolerance");
    for (uint64_t at = startUs; at < settleUs; at += 3'100u)
        Require(base.SampleUnlanded(at).value == base.SampleAt(at).value && base.SampleUnlanded(at).velocity == base.SampleAt(at).velocity,
                "before the settle instant SampleUnlanded is SampleAt");
    {
        MotionValue fromClosedForm = base;
        MotionValue fromTarget     = base;
        fromClosedForm.RetargetUnlanded(50.0f, pastUs, kAnimate, MotionToken::SpringControl);
        fromTarget.Retarget(50.0f, pastUs, kAnimate, MotionToken::SpringControl);
        Require(fromClosedForm.SampleAt(pastUs).value == unlanded.value && fromClosedForm.SampleAt(pastUs).velocity == unlanded.velocity,
                "RetargetUnlanded continues from the closed form");
        Require(fromTarget.SampleAt(pastUs).value == 100.0f && fromTarget.SampleAt(pastUs).velocity == 0.0f, "Retarget continues from the target");
    }
    // A timed motion and a value at rest sample as SampleAt does.
    MotionValue timed(0.0f, MotionToken::CurveFade);
    timed.Retarget(10.0f, startUs, kAnimate);
    for (uint64_t at = startUs; at <= startUs + Ms(300u); at += 9'000u)
        Require(timed.SampleUnlanded(at).value == timed.SampleAt(at).value, "a timed motion samples unlanded as SampleAt");
    const MotionValue rest(4.0f, MotionToken::SpringMicro);
    Require(rest.SampleUnlanded(startUs).value == 4.0f && rest.SampleUnlanded(startUs).velocity == 0.0f, "a value at rest samples its target");
    // The settle solves: none for SampleUnlanded, one for each SampleAt and SettleUs of a moving spring.
    uint64_t unlandedSolves = 0u;
    uint64_t sampleSolves   = 0u;
    {
        const DxUi::Detail::WorkCounterScope work;
        for (uint64_t at = startUs; at <= startUs + Ms(300u); at += 1'000u)
            static_cast<void>(base.SampleUnlanded(at));
        unlandedSolves = work.Delta().frame.motionSpringSettleSolves;
    }
    {
        const DxUi::Detail::WorkCounterScope work;
        static_cast<void>(base.SampleAt(turnUs));
        sampleSolves = work.Delta().frame.motionSpringSettleSolves;
    }
    std::cout << "  settle solves: " << unlandedSolves << " for 301 unlanded samples, " << sampleSolves << " for one SampleAt of a moving spring\n";
    Require(unlandedSolves == 0u && sampleSolves == 1u, "SampleUnlanded solves no settle bound");
    std::cout << "PASS Restart, RetargetUnlanded and SampleUnlanded\n";
}

// MotionSequence::Play on a moving value: a first segment without a delay is a retarget that keeps value and velocity; one
// with a delay starts at rest from the value at the instant of the play and holds it through the delay.
void TestMotionSequencePlayOnMovingValue()
{
    const MotionSpec& fade = DxUi::Detail::GetMotionSpec(MotionToken::CurveFade);
    {
        MotionSequence sequence(0.0f);
        Require(sequence.Append(100.0f, MotionToken::SpringControl) && sequence.Append(0.0f, MotionToken::CurveFade), "the sequence takes two segments");
        sequence.Play(0u, kAnimate);
        uint64_t at = 0u;
        while (sequence.Value().Token() != MotionToken::CurveFade)
        {
            at += 16'000u;
            Require(sequence.Advance(at, kAnimate) && at < Ms(5'000u), "the first segment hands over to the fade");
        }
        at += 40'000u;
        Require(sequence.Advance(at, kAnimate), "the fade runs");
        const MotionValue old = sequence.Value();
        sequence.Play(at, kAnimate);
        const MotionSample before = old.SampleAt(at - 1u, fade);
        const MotionSample after  = sequence.SampleAt(at + 1u);
        Require(before.velocity < 0.0f, "the value was moving when the sequence played again");
        Require(std::fabs((static_cast<double>(before.value) + static_cast<double>(before.velocity) * 1e-6) -
                          (static_cast<double>(after.value) - static_cast<double>(after.velocity) * 1e-6)) <= 2e-3,
                "play keeps the value");
        const double velocityBefore = 2.0 * static_cast<double>(before.velocity) - static_cast<double>(old.SampleAt(at - 2u, fade).velocity);
        const double velocityAfter  = 2.0 * static_cast<double>(after.velocity) - static_cast<double>(sequence.SampleAt(at + 2u).velocity);
        Require(std::fabs(velocityAfter - velocityBefore) <= 2e-3 * std::fabs(velocityBefore), "play keeps the velocity when the first segment has no delay");
        Require(sequence.Value().Token() == MotionToken::SpringControl && sequence.Value().Target() == 100.0f, "the first segment runs with its token");
        uint64_t end = at;
        while (sequence.Advance(end, kAnimate))
        {
            end += 16'000u;
            Require(end < at + Ms(5'000u), "the sequence ends");
        }
        Require(sequence.IsAtRest() && sequence.Value().Target() == 0.0f, "and ends on its last target");
    }
    {
        MotionSequence sequence(0.0f);
        Require(sequence.Append(100.0f, MotionToken::CurvePage, 30'000u) && sequence.Append(0.0f, MotionToken::CurveFade), "the sequence takes two segments");
        sequence.Play(0u, kAnimate);
        const uint64_t at = 30'000u + 100'000u;
        Require(sequence.Advance(at, kAnimate) && sequence.SampleAt(at).velocity != 0.0f, "the delayed first segment moves");
        const float held = sequence.SampleAt(at).value;
        sequence.Play(at, kAnimate);
        const MotionWake wake = sequence.NextWake(at);
        Require(sequence.SampleAt(at + 10'000u).value == held && sequence.SampleAt(at + 10'000u).velocity == 0.0f,
                "a delayed first segment starts at rest from the value at the play");
        Require(wake.kind == MotionWake::Kind::Deadline && wake.dueUs == at + 30'000u, "and holds it through its delay");
    }
    std::cout << "PASS a sequence played on a moving value keeps its velocity without a delay\n";
}

// The time rule: a retarget at an instant earlier than the motion's start acts at the start (in a delay, the rest of the
// delay is kept), so a motion never moves back in time. The policy rule: a moving value keeps asking for a frame, and
// exactly one Advance with reduced motion lands it, after which NextWake is None.
void TestMotionTimeAndPolicyRules()
{
    MotionValue value(0.0f, MotionToken::SpringControl);
    value.Retarget(100.0f, Ms(1'000u), kAnimate);
    MotionValue reference = value;
    value.Retarget(50.0f, Ms(990u), kAnimate);
    reference.Retarget(50.0f, Ms(1'000u), kAnimate);
    for (const uint64_t at : {Ms(1'000u), Ms(1'016u), Ms(1'100u), Ms(1'500u)})
    {
        const MotionSample a = value.SampleAt(at);
        const MotionSample b = reference.SampleAt(at);
        Require(a.value == b.value && a.velocity == b.velocity, "a retarget earlier than the start acts at the start");
    }
    Require(value.SettleUs() == reference.SettleUs(), "and settles where a retarget at the start does");

    MotionValue delayed(0.0f, MotionToken::CurveFade);
    delayed.Start(0.0f, 1.0f, Ms(2'000u), Ms(100u), kAnimate);
    delayed.Retarget(2.0f, Ms(2'040u), kAnimate);
    const MotionWake wake = delayed.NextWake(Ms(2'040u));
    Require(delayed.SampleAt(Ms(2'090u)).value == 0.0f && wake.kind == MotionWake::Kind::Deadline && wake.dueUs == Ms(2'100u),
            "a retarget during a delay keeps the rest of the delay");
    Require(delayed.Target() == 2.0f && delayed.SampleAt(Ms(2'170u)).value > 0.0f, "and then moves to the new target");

    MotionValue moving(0.0f, MotionToken::SpringSpatial);
    moving.Retarget(100.0f, Ms(3'000u), kAnimate);
    Require(moving.NextWake(Ms(3'016u)).kind == MotionWake::Kind::Frame, "a moving value asks for a frame whatever the policy");
    Require(! moving.Advance(Ms(3'016u), kReduced), "one Advance with reduced motion lands it");
    Require(moving.IsAtRest() && moving.Target() == 100.0f && moving.SampleAt(Ms(3'016u)).value == 100.0f &&
                moving.NextWake(Ms(3'016u)).kind == MotionWake::Kind::None,
            "after which it rests on its target and asks for nothing");
    std::cout << "PASS motion time and policy rules\n";
}
