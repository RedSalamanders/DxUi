#include "Controls.Tests.ScrollMotion.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.ScrollMotion.h"
#include "Support/Motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <iostream>

namespace
{
using DxUi::MotionPolicy;
using DxUi::Detail::ScrollAxisMotion;
using Phase = DxUi::Detail::ScrollAxisMotion::Phase;

constexpr MotionPolicy kAnimate{false};
constexpr MotionPolicy kReduced{true};

[[nodiscard]] constexpr uint64_t Ms(uint64_t milliseconds) noexcept
{
    return milliseconds * 1'000u;
}

// Advances frame by frame at 60 Hz from `fromUs` until the motion rests; returns the instant it did (or untilUs).
uint64_t RunToRest(ScrollAxisMotion& motion, uint64_t fromUs, uint64_t untilUs, const MotionPolicy& policy = kAnimate)
{
    for (uint64_t now = fromUs; now <= untilUs; now += 16'667u)
    {
        if (! motion.Advance(now, policy))
            return now;
    }
    return untilUs;
}

// A pan of `count` samples every 8 ms, each moving the content by `step`, starting at startUs; returns the last sample instant.
uint64_t PanSteady(ScrollAxisMotion& motion, uint64_t startUs, size_t count, double step, bool rubberBand)
{
    motion.BeginPan(startUs);
    uint64_t at = startUs;
    for (size_t index = 0; index < count; ++index)
    {
        at = startUs + (index * Ms(8u));
        motion.PanBy(index == 0u ? 0.0 : step, at, rubberBand);
    }
    return at;
}
} // namespace

void TestScrollWheelNotchesAccumulateAndRetargetWithContinuousVelocity()
{
    ScrollAxisMotion motion;
    motion.SetRange(100'000.0, 600.0);
    motion.Snap(1'000.0);
    const double notch = DxUi::Detail::WheelScrollDip(-static_cast<float>(WHEEL_DELTA), 3u, 28.0);
    Require(notch == 84.0, "one notch toward the end scrolls three lines of 28 DIP");
    Require(motion.Wheel(notch, false, Ms(1'000u), kAnimate) && motion.GetPhase() == Phase::Wheel && motion.Target() == 1'084.0,
            "a notch retargets a spring toward the accumulated target");
    Require(motion.Value(Ms(1'000u)) == 1'000.0, "and starts where the content is");
    for (const uint64_t at : {Ms(1'030u), Ms(1'060u)})
    {
        const double before   = motion.Value(at);
        const double velocity = motion.Velocity(at);
        const double target   = motion.Target();
        Require(motion.Wheel(notch, false, at, kAnimate), "a notch in flight is taken");
        Require(motion.Target() == target + notch, "notches accumulate on the target");
        Require(std::fabs(motion.Value(at) - before) < 1e-6, "the value is continuous through a retarget");
        Require(std::fabs(motion.Velocity(at) - velocity) < 1e-3 && velocity > 0.0, "and so is the velocity");
    }
    double previous = motion.Value(Ms(1'060u));
    for (uint64_t at = Ms(1'060u); at < Ms(1'200u); at += 1'000u)
    {
        const double value = motion.Value(at);
        Require(std::fabs(value - previous) < 3.0, "no frame of the spring jumps");
        previous = value;
    }
    RunToRest(motion, Ms(1'060u), Ms(4'000u));
    Require(! motion.IsMoving() && motion.Value(Ms(4'000u)) == 1'252.0, "the spring lands exactly on three notches");
    std::cout << "PASS scroll wheel notches accumulate and retarget with continuous velocity\n";
}

void TestScrollFractionalWheelDeltasMoveByTheirSum()
{
    // FX3's 60 fractional touchpad deltas, here beyond 2^24 DIP where a float offset would round them away.
    ScrollAxisMotion motion;
    motion.SetRange(50'000'000.0, 600.0);
    const double start = 16'777'216.0 + 1'000.0;
    motion.Snap(start);
    double sum = 0.0;
    for (int index = 0; index < 60; ++index)
    {
        const float delta = -(1.0f + static_cast<float>(index % 7) * 3.5f);
        Require(DxUi::Detail::IsFractionalWheelDelta(delta), "a delta that is not a whole notch is fractional");
        const double distance = DxUi::Detail::WheelScrollDip(delta, 3u, 28.0);
        sum += distance;
        Require(motion.Wheel(distance, true, Ms(1'000u + static_cast<uint64_t>(index)), kAnimate), "a fractional delta moves");
        Require(! motion.IsMoving(), "at once, with no spring");
    }
    Require(std::fabs((motion.Value(Ms(2'000u)) - start) - sum) <= 1e-3, "60 fractional deltas move the offset by their sum within 1e-3 DIP");
    Require(! DxUi::Detail::IsFractionalWheelDelta(-240.0f), "two whole notches are not fractional");
    std::cout << "PASS scroll fractional wheel deltas move by their sum\n";
}

void TestScrollReleaseVelocityIsTheLeastSquaresSlope()
{
    // Samples every 8 ms at 0, 9, 21, 29, 41, 50 DIP: mean t = 20 ms, mean x = 25, sum (t - mt)(x - mx) = 1.416 DIP s,
    // sum (t - mt)^2 = 0.00112 s^2, so the slope is 1264.2857142857 DIP/s (a two-point difference of the last samples says 1125).
    constexpr std::array<uint64_t, 6> times{Ms(500u), Ms(508u), Ms(516u), Ms(524u), Ms(532u), Ms(540u)};
    constexpr std::array<double, 6> positions{0.0, 9.0, 21.0, 29.0, 41.0, 50.0};
    const double expected = 1.416 / 0.00112;
    Require(std::fabs(DxUi::Detail::LeastSquaresVelocity(times.data(), positions.data(), times.size()) - expected) < 1e-6,
            "the core's fit is the least-squares slope");

    ScrollAxisMotion motion;
    motion.SetRange(100'000.0, 600.0);
    motion.Snap(5'000.0);
    motion.BeginPan(Ms(0u));
    double previous = 0.0;
    for (size_t index = 0; index < times.size(); ++index)
    {
        motion.PanBy(positions[index] - previous, times[index], true);
        previous = positions[index];
    }
    Require(motion.Value(Ms(0u)) == 5'050.0, "the content follows the contact exactly");
    motion.EndPan(times.back(), Ms(10'000u), kAnimate, true, true);
    Require(std::fabs(motion.ReleaseVelocity() - expected) < 1e-6, "the release velocity is the fit of the samples");
    Require(motion.GetPhase() == Phase::Fling, "and a release that fast flings");

    // Only the last 100 ms count: an early fast stretch followed by a stop releases with no velocity.
    ScrollAxisMotion stopped;
    stopped.SetRange(100'000.0, 600.0);
    stopped.Snap(5'000.0);
    const uint64_t last = PanSteady(stopped, Ms(0u), 10u, 30.0, true);
    stopped.EndPan(last + Ms(150u), Ms(10'000u), kAnimate, true, true);
    Require(stopped.ReleaseVelocity() == 0.0 && stopped.GetPhase() == Phase::Rest, "a contact that stood still lifts without a fling");

    // W5.7 review L1: a hold of 60 ms (inside the 100 ms window, so the fit still sees the fast stretch) flings nothing.
    ScrollAxisMotion held;
    held.SetRange(100'000.0, 600.0);
    held.Snap(5'000.0);
    const uint64_t heldLast = PanSteady(held, Ms(0u), 10u, 30.0, true);
    held.EndPan(heldLast + Ms(60u), Ms(10'000u), kAnimate, true, true);
    Require(held.ReleaseVelocity() == 0.0 && held.GetPhase() == Phase::Rest,
            std::format("W5.7 review L1: a contact held still 60 ms before it lifts flings nothing (velocity {:.1f})", held.ReleaseVelocity()).c_str());
    // A lift right after the movement still flings.
    ScrollAxisMotion quick;
    quick.SetRange(100'000.0, 600.0);
    quick.Snap(5'000.0);
    const uint64_t quickLast = PanSteady(quick, Ms(0u), 10u, 30.0, true);
    quick.EndPan(quickLast + Ms(8u), Ms(10'000u), kAnimate, true, true);
    Require(quick.GetPhase() == Phase::Fling, "a lift 8 ms after the last move flings");
    std::cout << "PASS scroll release velocity is the least-squares slope (1264.2857 DIP/s)\n";
}

void TestScrollFlingDecaysAndStops()
{
    ScrollAxisMotion motion;
    motion.SetRange(1'000'000.0, 600.0);
    motion.Snap(1'000.0);
    const uint64_t last = PanSteady(motion, Ms(0u), 11u, 16.0, true); // 2000 DIP/s
    const double x0     = motion.Value(Ms(0u));
    motion.EndPan(last, Ms(5'000u), kAnimate, true, true);
    Require(std::fabs(motion.ReleaseVelocity() - 2'000.0) < 1e-6, "a steady pan releases at its speed");
    constexpr double tau = DxUi::Detail::kScrollFlingTimeConstantSeconds;
    for (const double seconds : {0.0, 0.1, 0.5, 1.0})
    {
        const auto expected = DxUi::Detail::EvaluateDecay(x0, 2'000.0, tau, seconds);
        const uint64_t at   = Ms(5'000u) + static_cast<uint64_t>(seconds * 1e6);
        Require(std::fabs(motion.Value(at) - expected.value) < 1e-6 && std::fabs(motion.Velocity(at) - expected.velocity) < 1e-6,
                "the fling decays exponentially");
    }
    const double stopSeconds = tau * std::log(2'000.0 / DxUi::Detail::kScrollFlingStopVelocity);
    Require(std::fabs(DxUi::Detail::DecayStopSeconds(2'000.0, tau, DxUi::Detail::kScrollFlingStopVelocity) - stopSeconds) < 1e-12,
            "it stops where its speed falls to the stop velocity");
    const uint64_t rest = RunToRest(motion, Ms(5'000u), Ms(9'000u));
    Require(! motion.IsMoving() && rest >= Ms(5'000u) + static_cast<uint64_t>(stopSeconds * 1e6), "and asks for nothing once stopped");
    Require(std::fabs(motion.Value(rest) - (x0 + (2'000.0 - DxUi::Detail::kScrollFlingStopVelocity) * tau)) < 1e-6, "having travelled (v0 - v_stop) tau");
    std::cout << "PASS scroll fling decays and stops\n";
}

void TestScrollFlingStopsAtAnEdgeOrBounces()
{
    for (const bool rubberBand : {false, true})
    {
        ScrollAxisMotion motion;
        motion.SetRange(1'200.0, 600.0);
        motion.Snap(1'000.0);
        const uint64_t last = PanSteady(motion, Ms(0u), 11u, 8.0, rubberBand); // 1000 DIP/s toward the end, 80 DIP
        const double x0     = motion.Value(Ms(0u));
        motion.EndPan(last, Ms(1'000u), kAnimate, true, rubberBand);
        Require(motion.GetPhase() == Phase::Fling && motion.Target() == 1'200.0, "a fling that would pass the edge ends there");
        const double reach = DxUi::Detail::DecayReachSeconds(x0, 1'000.0, DxUi::Detail::kScrollFlingTimeConstantSeconds, 1'200.0);
        Require(std::isfinite(reach) && reach > 0.0, "the instant it reaches the edge is known");
        double highest       = 0.0;
        bool bounced         = false;
        const uint64_t until = Ms(6'000u);
        for (uint64_t now = Ms(1'000u); now <= until; now += 16'667u)
        {
            const bool moving = motion.Advance(now, kAnimate);
            highest           = (std::max)(highest, motion.Value(now));
            bounced           = bounced || motion.GetPhase() == Phase::Bounce;
            if (! moving)
                break;
        }
        Require(! motion.IsMoving() && motion.Value(until) == 1'200.0, "it rests on the edge");
        if (rubberBand)
            Require(bounced && highest > 1'200.0, "with the rubber band it bounces past the edge and back");
        else
            Require(! bounced && highest == 1'200.0, "without it the content stops at the edge");
    }
    std::cout << "PASS scroll fling stops at an edge or bounces\n";
}

void TestScrollRubberBandIsInvertibleAndReversalMovesAtOnce()
{
    constexpr double c = DxUi::Detail::kScrollRubberBandCoefficient;
    for (const double dimension : {100.0, 600.0, 2'000.0})
    {
        for (double overscroll = -5'000.0; overscroll <= 5'000.0; overscroll += 37.5)
        {
            const double shown = DxUi::Detail::RubberBand(overscroll, dimension, c);
            Require(std::fabs(shown) < dimension, "the rubber band never shows more than the viewport");
            Require(std::fabs(DxUi::Detail::RubberBandInverse(shown, dimension, c) - overscroll) < 1e-4, "the rubber band round-trips within 1e-4");
        }
    }
    Require(std::fabs(DxUi::Detail::RubberBand(1e-6, 600.0, c) / 1e-6 - c) < 1e-6, "its slope at the edge is the coefficient");

    ScrollAxisMotion motion;
    motion.SetRange(1'000.0, 600.0);
    motion.Snap(0.0);
    motion.BeginPan(Ms(0u));
    motion.PanBy(-200.0, Ms(10u), true);
    const double pulled = motion.Value(Ms(10u));
    Require(pulled < 0.0 && std::fabs(pulled - DxUi::Detail::RubberBand(-200.0, 600.0, c)) < 1e-9, "a pull past the edge is shown through the rubber band");
    motion.PanBy(1.0, Ms(20u), true);
    Require(motion.Value(Ms(20u)) > pulled, "a reversal moves the content at once (no dead travel)");
    motion.PanBy(199.0, Ms(30u), true);
    Require(motion.Value(Ms(30u)) == 0.0, "and pushing back the same distance returns to the edge exactly");

    // A pan that begins during the bounce back continues from the shown overscroll.
    motion.PanBy(-300.0, Ms(40u), true);
    motion.EndPan(Ms(40u), Ms(1'000u), kAnimate, false, true);
    Require(motion.GetPhase() == Phase::Bounce, "a release while overscrolled springs back");
    const double during = motion.Value(Ms(1'080u));
    Require(during < 0.0, "and is still overscrolled 80 ms later");
    motion.BeginPan(Ms(1'080u));
    Require(motion.Value(Ms(1'080u)) == during, "a new pan starts where the content is");
    motion.PanBy(0.0, Ms(1'090u), true);
    Require(std::fabs(motion.Value(Ms(1'090u)) - during) < 1e-9, "its raw position is the rubber band's inverse");
    std::cout << "PASS scroll rubber band is invertible and a reversal moves at once\n";
}

void TestScrollMotionUnderReducedMotion()
{
    ScrollAxisMotion motion;
    motion.SetRange(10'000.0, 600.0);
    motion.Snap(500.0);
    Require(motion.Wheel(84.0, false, Ms(100u), kReduced) && ! motion.IsMoving() && motion.Value(Ms(100u)) == 584.0, "the wheel moves at once");
    const uint64_t last = PanSteady(motion, Ms(200u), 11u, 16.0, false);
    motion.EndPan(last, Ms(400u), kReduced, true, false);
    Require(! motion.IsMoving() && motion.GetPhase() == Phase::Rest, "a fling stops at lift");
    motion.Snap(0.0);
    motion.BeginPan(Ms(500u));
    motion.PanBy(-100.0, Ms(510u), false);
    Require(motion.Value(Ms(510u)) == 0.0, "without the rubber band nothing overshoots");
    motion.PanBy(5.0, Ms(520u), false);
    Require(motion.Value(Ms(520u)) == 5.0, "and a reversal at the edge moves at once");
    motion.EndPan(Ms(520u), Ms(600u), kReduced, true, false);

    // Reduced motion turning on while a notch is in flight lands it at the next Advance.
    motion.Wheel(84.0, false, Ms(700u), kAnimate);
    Require(motion.IsMoving(), "the notch animates");
    Require(! motion.Advance(Ms(716u), kReduced) && motion.Value(Ms(716u)) == motion.Target(), "one Advance under reduced motion lands it");
    std::cout << "PASS scroll motion under reduced motion\n";
}

void TestScrollWheelDuringFlingContinuesFromItsMotion()
{
    ScrollAxisMotion motion;
    motion.SetRange(1'000'000.0, 600.0);
    motion.Snap(1'000.0);
    const uint64_t last = PanSteady(motion, Ms(0u), 11u, 24.0, true); // 3000 DIP/s
    motion.EndPan(last, Ms(2'000u), kAnimate, true, true);
    const uint64_t at = Ms(2'200u);
    Require(motion.Advance(at, kAnimate) && motion.GetPhase() == Phase::Fling, "the fling moves");
    const double value    = motion.Value(at);
    const double velocity = motion.Velocity(at);
    Require(motion.Wheel(84.0, false, at, kAnimate) && motion.GetPhase() == Phase::Wheel, "a notch ends the fling");
    Require(std::fabs(motion.Value(at) - value) < 1e-3, "and continues from its position");
    Require(std::fabs(motion.Velocity(at) - velocity) < 1e-2 && velocity > 500.0, "and its velocity");
    Require(std::fabs(motion.Target() - (value + 84.0)) < 1e-9, "toward the notch from where the content was");
    RunToRest(motion, at, Ms(6'000u));
    Require(! motion.IsMoving(), "then settles");
    std::cout << "PASS scroll wheel during a fling continues from its motion\n";
}

void TestScrollMotionAsksNothingAtRest()
{
    ScrollAxisMotion motion;
    motion.SetRange(10'000.0, 600.0);
    Require(! motion.Advance(Ms(0u), kAnimate) && ! motion.IsMoving(), "at rest it asks for no frame");
    Require(! motion.Wheel(-84.0, false, Ms(0u), kAnimate), "the wheel at the start edge moves nothing");
    motion.Wheel(84.0, false, Ms(10u), kAnimate);
    const uint64_t rest = RunToRest(motion, Ms(10u), Ms(5'000u));
    Require(rest < Ms(5'000u) && ! motion.IsMoving() && ! motion.Advance(rest + Ms(100u), kAnimate), "after it settles it asks for nothing again");
    // A clock that went back (the control moved to another host) lands the motion at once.
    motion.Wheel(84.0, false, Ms(6'000u), kAnimate);
    Require(! motion.Advance(Ms(10u), kAnimate) && ! motion.IsMoving() && motion.Value(Ms(10u)) == 168.0, "a clock that went back lands it");
    motion.Snap(9'999.0);
    motion.SetRange(5'000.0, 600.0);
    Require(motion.Value(0u) == 5'000.0, "a shorter range clamps the offset");
    std::cout << "PASS scroll motion asks nothing at rest\n";
}

void TestScrollWheelNotchesAccumulator()
{
    DxUi::Detail::WheelNotches notches;
    Require(notches.Take(60.0f) == 0 && notches.Take(60.0f) == 1 && notches.Remainder() == 0.0f, "two half notches make one");
    Require(notches.Take(-240.0f) == -2, "whole notches pass at once with their sign");
    Require(notches.Take(30.0f) == 0 && notches.Take(-30.0f) == 0 && notches.Remainder() == -30.0f, "a turn the other way starts over");
    std::cout << "PASS scroll wheel notches accumulator\n";
}

// W5.7 re-review L-c: a wheel notch during a bounce starts its spring where the content is drawn, overscroll included: the
// picture does not jump to the edge. It moves continuously to the target, never further outside the range than where the
// spring started and never past the other side. A fraction of a notch during a bounce lands at the bound and applies from there.
void TestScrollWheelDuringABounceStartsWhereTheContentIsDrawn()
{
    const auto bouncingAt = [](ScrollAxisMotion& motion, double overscroll)
    {
        motion.SetRange(1'000.0, 200.0);
        motion.BeginPan(Ms(1'000u));
        motion.PanBy(DxUi::Detail::RubberBandInverse(overscroll, 200.0, DxUi::Detail::kScrollRubberBandCoefficient), Ms(1'000u), true);
        // Released after a hold: no fling, the overscroll springs back.
        motion.EndPan(Ms(1'200u), Ms(1'200u), kAnimate, true, true);
    };
    ScrollAxisMotion motion;
    bouncingAt(motion, -30.0);
    const double start = motion.Value(Ms(1'200u));
    Require(motion.GetPhase() == Phase::Bounce && std::fabs(start + 30.0) < 1e-6,
            std::format("a bounce from 30 DIP of overscroll (drawn {:.6f})", start).c_str());
    Require(motion.Wheel(40.0, false, Ms(1'200u), kAnimate) && motion.Target() == 40.0, "a notch during the bounce goes to the bound plus its distance");
    double previous = start;
    double first    = 1.0;
    bool sampled    = false;
    bool reached    = false;
    for (uint64_t now = Ms(1'200u) + 16'667u; now <= Ms(3'000u); now += 16'667u)
    {
        static_cast<void>(motion.Advance(now, kAnimate));
        const double value = motion.Value(now);
        if (! sampled)
            first = value;
        sampled = true;
        Require(value >= start - 1e-9 && value <= 1'000.0,
                std::format("W5.7 re-review L-c: the picture stays between where the spring started and the far bound ({:.3f})", value).c_str());
        if (! reached)
            Require(value >= previous - 1e-9,
                    std::format("W5.7 re-review L-c: it moves monotonically toward the target ({:.3f} after {:.3f})", value, previous).c_str());
        reached  = reached || value >= 40.0 - 0.5;
        previous = value;
    }
    Require(first < -20.0,
            std::format("W5.7 re-review L-c: the first frame is within one frame's travel of the overscroll, no jump to the edge (drawn {:.3f})", first)
                .c_str());
    Require(motion.GetPhase() == Phase::Rest && motion.Value(Ms(3'000u)) == 40.0, "and the spring lands on the target");

    ScrollAxisMotion fraction;
    bouncingAt(fraction, -30.0);
    Require(fraction.Wheel(5.0, true, Ms(1'200u), kAnimate) && fraction.Value(Ms(1'200u)) == 5.0 && fraction.GetPhase() == Phase::Rest,
            "a fraction during a bounce lands at the bound and moves exactly its distance from there");
    std::cout << "PASS scroll wheel during a bounce starts where the content is drawn\n";
}

// W5.7 re-review L-d: a clock that goes back in the middle of a fling (the scroller moved to another host) lands the content
// where it was last drawn, inside the range, not at the fling's start.
void TestScrollFlingOnAClockThatWentBackLandsWhereDrawn()
{
    ScrollAxisMotion motion;
    motion.SetRange(10'000.0, 600.0);
    motion.Snap(1'000.0);
    const uint64_t last = PanSteady(motion, Ms(1'000u), 8u, 8.0, true); // 1000 DIP/s
    motion.EndPan(last, Ms(2'000u), kAnimate, true, true);
    Require(motion.GetPhase() == Phase::Fling, "the release flings");
    Require(motion.Advance(Ms(2'100u), kAnimate), "the fling runs");
    const double drawn = motion.Value(Ms(2'100u));
    Require(drawn > 1'056.0 + 10.0, std::format("the fling moved the content on ({:.3f})", drawn).c_str());
    Require(! motion.Advance(Ms(1'500u), kAnimate) && motion.GetPhase() == Phase::Rest, "a clock that went back lands the fling");
    Require(motion.Value(Ms(1'500u)) == drawn,
            std::format("W5.7 re-review L-d: the content lands where it was last drawn ({:.3f}), not at the fling's start (observed {:.3f})",
                        drawn,
                        motion.Value(Ms(1'500u)))
                .c_str());
    std::cout << "PASS scroll fling on a clock that went back lands where drawn\n";
}

// W5.7 re-review L-e: a wheel held for a long time adds no rounding. 200,000 notches, one every millisecond, so the spring
// never lands, on 1e9 DIP of content: the target is the exact sum of the notches, and the drawn value stays continuous.
void TestScrollLongHeldWheelTargetsTheExactSum()
{
    ScrollAxisMotion motion;
    motion.SetRange(1'000'000'000.0, 600.0);
    const double start = 100'000'000.0;
    motion.Snap(start);
    constexpr double kNotch = 83.7; // no float holds it, nor most of its multiples
    double expected         = start;
    uint64_t at             = Ms(1'000u);
    double worstJump        = 0.0;
    for (int notch = 0; notch < 200'000; ++notch)
    {
        at += 1'000u;
        const double before = motion.Value(at);
        Require(motion.Wheel(kNotch, false, at, kAnimate), "each notch is taken");
        worstJump = std::max(worstJump, std::fabs(motion.Value(at) - before));
        expected += kNotch;
    }
    Require(motion.GetPhase() == Phase::Wheel && motion.IsMoving(), "the spring is still in flight after the last notch");
    Require(std::fabs(motion.Target() - expected) <= 1e-3,
            std::format("W5.7 re-review L-e: the target is the exact sum of 200,000 notches within 1e-3 DIP (off by {:.6f})", motion.Target() - expected).c_str());
    Require(worstJump < 0.01, std::format("the drawn value is continuous through every retarget (worst jump {:.6f})", worstJump).c_str());
    RunToRest(motion, at, at + Ms(10'000u));
    Require(! motion.IsMoving() && motion.Value(at + Ms(10'000u)) == motion.Target(), "the spring lands exactly on that target");
    std::cout << "PASS scroll long held wheel targets the exact sum\n";
}
