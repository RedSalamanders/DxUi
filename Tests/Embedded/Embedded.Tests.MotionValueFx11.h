#pragma once
// W5.1's allocation clause (performance and motion plan): the motion core allocates nothing over FX11. The core drives no
// library control yet (W5.4 converts them), so the gate plays FX11's own schedule (its phases, rates and step clock,
// Embedded.Tests.PerformanceFixtureFx11.h) on one motion per FX11 transition, a sequence and a staggered group, under the
// Embedded suite's C++ allocation sink. Included once, from Embedded.Tests.Embedded.cpp, after the allocation instrument and
// Check.
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Support/Motion.h"

#include <array>
#include <cmath>
#include <iostream>
#include <memory>

namespace MotionValueFx11
{
using DxUi::Detail::MotionToken;

// The token each FX11 transition will take in W5.4: page slide and popup on curves, the tree on the spatial spring, toggles,
// checkboxes and the slider on the control spring.
[[nodiscard]] constexpr MotionToken TokenFor(PerformanceFixtures::Fx11::Transition transition) noexcept
{
    using PerformanceFixtures::Fx11::Transition;
    switch (transition)
    {
        case Transition::PageSlide: return MotionToken::CurvePage;
        case Transition::TreeExpand:
        case Transition::TreeCollapse: return MotionToken::SpringSpatial;
        case Transition::PopupOpen:
        case Transition::PopupClose: return MotionToken::CurveFade;
        case Transition::ToggleOn:
        case Transition::ToggleOff:
        case Transition::CheckboxOn:
        case Transition::CheckboxOff:
        case Transition::SliderUp:
        case Transition::SliderDown:
        case Transition::Count: break;
    }
    return MotionToken::SpringControl;
}

inline void TestMotionCoreAllocatesNothingOverFx11()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    const DxUi::MotionPolicy policy{false};
    std::array<DxUi::Detail::MotionValue, Fx11::kTransitions> values{};
    for (size_t transition = 0u; transition < values.size(); ++transition)
        values[transition] = DxUi::Detail::MotionValue(0.0f, TokenFor(static_cast<Fx11::Transition>(transition)));
    DxUi::Detail::MotionSequence sequence(0.0f);
    std::array<DxUi::Detail::MotionValue, 6> staggered{};
    DxUi::Detail::MotionValue blink(0.0f, MotionToken::CurveBlink);
    DxUi::Detail::MotionValue loop(0.0f, MotionToken::CurveLoop);

    const bool wasCounting = countAllocations;
    countAllocations       = true;
    {
        // The sink is live: one allocation made here is counted.
        const size_t probeBefore = allocations;
        const auto probe         = std::make_unique<int>(1);
        Check(allocations == probeBefore + 1u && *probe == 1, "the allocation sink counts while the gate runs");
    }
    const size_t before = allocations;
    uint64_t clockMs    = PerformanceFixtures::kClockOriginMs;
    size_t frames       = 0u;
    size_t moving       = 0u;
    for (size_t phase = 0u; phase < Fx11::kPhases.size(); ++phase)
    {
        const bool ratePhase = phase != Fx11::kWarm && phase < Fx11::kProgressSlide;
        const unsigned rate  = ratePhase ? Fx11::kRates[((phase - 1u) / Fx11::kTransitions) % Fx11::kRates.size()] : 60u;
        const auto changed   = ratePhase ? static_cast<size_t>((phase - 1u) % Fx11::kTransitions) : Fx11::kTransitions;
        for (size_t step = 0u; step < Fx11::kPhases[phase].steps; ++step)
        {
            // The fixture's clock: 16 ms per warm-up step, FX11's frame times within every other phase.
            clockMs += phase == Fx11::kWarm ? 16u : (step == 0u ? 0u : Fx11::FrameTimeMs(rate, step) - Fx11::FrameTimeMs(rate, step - 1u));
            const uint64_t nowUs = clockMs * 1'000u;
            if (step == 0u)
            {
                // The phase's state change: its transition's motion starts (or turns back), and every other kind of motion
                // the core offers starts beside it.
                if (changed < values.size())
                    values[changed].Retarget(values[changed].Target() == 0.0f ? 100.0f : 0.0f, nowUs, policy);
                sequence.Clear(0.0f);
                static_cast<void>(sequence.Append(1.0f, MotionToken::CurveFade));
                static_cast<void>(sequence.Append(40.0f, MotionToken::SpringControl, 20'000u));
                static_cast<void>(sequence.Append(0.0f, MotionToken::CurvePage));
                sequence.Play(nowUs, policy);
                for (size_t index = 0u; index < staggered.size(); ++index)
                    staggered[index].Start(0.0f, 1.0f, nowUs, DxUi::Detail::MotionStaggerDelayUs(index, MotionToken::CurveFade), policy);
                blink.Start(0.0f, 1.0f, nowUs, 0u, policy);
                loop.Start(0.0f, 1.0f, nowUs, 0u, policy);
            }
            else if (step == Fx11::kPhases[phase].steps / 4u && changed < values.size())
                values[changed].Retarget(50.0f, nowUs, policy); // a retarget while it moves
            float sink = 0.0f;
            for (DxUi::Detail::MotionValue& value : values)
            {
                moving += value.Advance(nowUs, policy) ? 1u : 0u;
                sink += value.SampleAt(nowUs).value + static_cast<float>(value.NextWake(nowUs).dueUs % 2u);
            }
            moving += sequence.Advance(nowUs, policy) ? 1u : 0u;
            sink += sequence.SampleAt(nowUs).value;
            for (DxUi::Detail::MotionValue& value : staggered)
            {
                static_cast<void>(value.Advance(nowUs, policy));
                sink += value.SampleAt(nowUs).value;
            }
            static_cast<void>(blink.Advance(nowUs, policy));
            static_cast<void>(loop.Advance(nowUs, policy));
            sink += blink.SampleAt(nowUs).value + loop.SampleAt(nowUs).value + static_cast<float>(blink.NextWake(nowUs).dueUs % 2u);
            Check(std::isfinite(sink), "motion samples are finite");
            ++frames;
        }
    }
    const size_t made = allocations - before;
    countAllocations  = wasCounting;
    std::cout << "FX11 motion core: " << frames << " frames, " << moving << " moving samples, " << made << " allocations\n";
    Check(frames == PerformanceFixtures::TotalSteps(Fx11::kDefinition) && moving > 0u, "the gate played every FX11 step with motion running");
    Check(made == 0u, "W5.1: the motion core allocates nothing over FX11");
    std::cout << "PASS the motion core allocates nothing over FX11\n";
}
} // namespace MotionValueFx11
