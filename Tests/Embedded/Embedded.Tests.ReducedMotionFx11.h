#pragma once
// W5.14's gate (performance and motion plan): what the counter frame.motionOffsetPaints and the tick schedule say of FX11's
// transitions. Shared by the embedded suite and the window host's fixture tests, each with its own check function.
// - TestMotionOffsetPaintsCount: under full motion every transition that moves something counts paints drawn away from their
//   place, and the last frame of a popup's fade, when every movement before it has landed, counts none.
#include "Embedded.Tests.PerformanceFixtureFx11.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace ReducedMotionFx11
{
namespace Fx11 = PerformanceFixtures::Fx11;
using PerformanceFixtures::PhaseRecord;
using PerformanceFixtures::RunRecord;

// Whether a transition of FX11 moves something under full motion: the popup only fades.
[[nodiscard]] constexpr bool Moves(size_t phase) noexcept
{
    if (phase >= Fx11::kProgressSlide)
        return true;
    const auto transition = static_cast<Fx11::Transition>((phase - 1u) % Fx11::kTransitions);
    return transition != Fx11::Transition::PopupOpen && transition != Fx11::Transition::PopupClose;
}

[[nodiscard]] inline uint64_t OffsetPaints(const PhaseRecord& phase) noexcept
{
    uint64_t paints = 0u;
    for (const auto& step : phase.steps)
        paints += step.work.frame.motionOffsetPaints;
    return paints;
}

// `check(bool, std::string)`.
template <typename Check> void TestMotionOffsetPaintsCount(const RunRecord& run, Check&& check)
{
    for (size_t phase = 1u; phase < Fx11::kPhases.size(); ++phase)
    {
        const PhaseRecord& record = run.phases[phase];
        const std::string name    = "W5.14: FX11 default " + std::string(Fx11::kPhases[phase].name);
        const uint64_t paints     = OffsetPaints(record);
        std::cout << name << ": " << paints << " paints away from their place\n";
        if (Moves(phase))
            check(paints > 0u, name + " counts the paints its motion draws away from their place");
        else
            // The springs of the transitions before outlast their 400 ms windows; the popup's last frame comes after all landings.
            check(record.steps.back().work.frame.motionOffsetPaints == 0u, name + " counts none once every movement has landed");
    }
}
} // namespace ReducedMotionFx11
