#pragma once
// W5.1's and W5.2's allocation clauses (performance and motion plan): the motion core, animated colors included, and
// animated assignment on a host allocate nothing over FX11. The core drives no
// library control yet (W5.4 converts them), so the gate plays FX11's own schedule (its phases, rates and step clock,
// Embedded.Tests.PerformanceFixtureFx11.h) on one motion per FX11 transition, a sequence and a staggered group, under the
// Embedded suite's C++ allocation sink. Included once, from Embedded.Tests.Embedded.cpp, after the allocation instrument and
// Check.
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Support/Motion.h"

#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <string_view>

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
    // W5.2: one animated color per transition, between a grey, a blue (a perceptual pair) and transparent.
    const std::array<DxUi::Detail::MotionRgba, 3> palette{
        DxUi::Detail::MotionRgba{0.5f, 0.5f, 0.5f, 1.0f}, DxUi::Detail::MotionRgba{0.0f, 0.0f, 1.0f, 1.0f}, DxUi::Detail::MotionRgba{}};
    std::array<DxUi::Detail::MotionColor, Fx11::kTransitions> colors{};
    for (size_t transition = 0u; transition < colors.size(); ++transition)
        colors[transition] = DxUi::Detail::MotionColor(palette[0], TokenFor(static_cast<Fx11::Transition>(transition)));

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
                if (changed < colors.size())
                    colors[changed].Retarget(
                        palette[colors[changed].Target().b == 1.0f ? 0u : 1u], TokenFor(static_cast<Fx11::Transition>(changed)), nowUs, policy);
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
            {
                values[changed].Retarget(50.0f, nowUs, policy);                                // a retarget while it moves
                colors[changed].Retarget(palette[2], MotionToken::SpringMicro, nowUs, policy); // a color turning to transparent
            }
            float sink = 0.0f;
            for (DxUi::Detail::MotionColor& color : colors)
            {
                moving += color.Advance(nowUs, policy) ? 1u : 0u;
                const DxUi::Detail::MotionRgba sample = color.SampleAt(nowUs);
                sink += sample.r + sample.a + static_cast<float>(color.NextWake(nowUs).dueUs % 2u);
            }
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
// W5.2's allocation clause: animated assignment on a host over FX11's schedule. A control with two animated colors (the
// Toggle track pair of the W5.4 list) and one animated scalar is assigned at each FX11 state change and retargeted in flight
// (crossing between sRGB and OKLab), and the view advances on FX11's step clock: AssignAnimated, its routing and requests,
// and every AdvanceAnimated tick allocate nothing once the view is warm.
class AnimatedFx11Probe final : public DxUi::Control
{
public:
    AnimatedFx11Probe() noexcept                           = default;
    AnimatedFx11Probe(const AnimatedFx11Probe&)            = delete;
    AnimatedFx11Probe& operator=(const AnimatedFx11Probe&) = delete;
    AnimatedFx11Probe(AnimatedFx11Probe&&)                 = delete;
    AnimatedFx11Probe& operator=(AnimatedFx11Probe&&)      = delete;
    ~AnimatedFx11Probe() override                          = default;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        ++ticks;
        return DxUi::Detail::AdvanceAnimated(*this, host, nowTickMs, trackFill, trackBorder, knob);
    }
    DxUi::Detail::AnimatedColor trackFill{D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), MotionToken::SpringControl};
    DxUi::Detail::AnimatedColor trackBorder{D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), MotionToken::SpringControl};
    DxUi::Detail::AnimatedFloat knob{0.0f, MotionToken::SpringControl};
    size_t ticks = 0u;
};

inline void TestAnimatedAssignmentAllocatesNothingOverFx11()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    GraphicsFixture gpu;
    Hr(gpu.Create(true), "W5.2 FX11 WARP device");
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.2 FX11 graphics");
    DxUi::EmbeddedHost view;
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.2 FX11 attach");
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = false;
    view.Controls().SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* probe = root->AddChild<AnimatedFx11Probe>();
    probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 24.0f));
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(120u, 80u), "W5.2 FX11 prepare");

    // The colors each state change assigns: the Toggle track's unchecked and checked fill and border, from the W5.4 list.
    const DxUi::Detail::AnimatedColorPair* fill   = nullptr;
    const DxUi::Detail::AnimatedColorPair* border = nullptr;
    for (const auto& pair : DxUi::Detail::GetAnimatedColorPairs())
    {
        if (std::string_view(pair.control) == "Toggle" && std::string_view(pair.field) == "track fill")
            fill = &pair;
        if (std::string_view(pair.control) == "Toggle" && std::string_view(pair.field) == "track border")
            border = &pair;
    }
    Check(fill != nullptr && border != nullptr, "the Toggle track pair is listed");
    const std::array<D2D1_COLOR_F, 2> fills{fill->resolve(theme, false), fill->resolve(theme, true)};
    const std::array<D2D1_COLOR_F, 2> borders{border->resolve(theme, false), border->resolve(theme, true)};
    const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);

    uint64_t clockMs = PerformanceFixtures::kClockOriginMs;
    static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
    bool on           = false;
    const auto change = [&]
    {
        on = ! on;
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->trackFill, fills[on ? 1u : 0u], MotionToken::SpringControl));
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->trackBorder, borders[on ? 1u : 0u], MotionToken::SpringControl));
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->knob, on ? 20.0f : 0.0f, MotionToken::SpringControl));
    };
    const auto turn = [&]
    {
        // In flight: toward transparent and back toward a color across the space boundary, under another token.
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->trackFill, transparent, MotionToken::SpringMicro));
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->trackBorder, fills[on ? 0u : 1u], MotionToken::SpringSpatial));
        static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->knob, 10.0f, MotionToken::SpringMicro));
    };
    // Warm: every path once (assignments, frames, a turn, landing) before the sink counts.
    for (size_t step = 0u; step < 120u; ++step)
    {
        if (step == 0u || step == 40u)
            change();
        if (step == 10u)
            turn();
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
    }

    const bool wasCounting = countAllocations;
    countAllocations       = true;
    const size_t before    = allocations;
    const size_t ticks     = probe->ticks;
    size_t frames          = 0u;
    for (size_t phase = 1u; phase < Fx11::kPhases.size(); ++phase)
    {
        const bool ratePhase = phase < Fx11::kProgressSlide;
        const unsigned rate  = ratePhase ? Fx11::kRates[((phase - 1u) / Fx11::kTransitions) % Fx11::kRates.size()] : 60u;
        for (size_t step = 0u; step < Fx11::kPhases[phase].steps; ++step)
        {
            clockMs += step == 0u ? 16u : Fx11::FrameTimeMs(rate, step) - Fx11::FrameTimeMs(rate, step - 1u);
            if (step == 0u)
                change();
            else if (step == Fx11::kPhases[phase].steps / 4u)
                turn();
            static_cast<void>(view.AdvanceAnimation(clockMs));
            ++frames;
        }
    }
    const size_t made = allocations - before;
    countAllocations  = wasCounting;
    std::cout << "FX11 animated assignment: " << frames << " frames, " << (probe->ticks - ticks) << " ticks, " << made << " allocations\n";
    Check(probe->ticks - ticks > frames / 2u, "the animated fields ticked through FX11's windows");
    Check(made == 0u, "W5.2: animated assignment allocates nothing over FX11");
    std::cout << "PASS animated assignment allocates nothing over FX11\n";
}
} // namespace MotionValueFx11
