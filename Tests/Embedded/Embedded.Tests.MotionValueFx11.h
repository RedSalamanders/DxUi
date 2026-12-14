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
// (toward transparent and under other tokens), and the view advances and prepares (paints) on FX11's step clock:
// AssignAnimated, its routing and requests, every AdvanceAnimated tick and the Paint that reads the fields' values into a
// brush allocate nothing once the view is warm.
class AnimatedFx11Probe final : public DxUi::Control
{
public:
    AnimatedFx11Probe() noexcept                           = default;
    AnimatedFx11Probe(const AnimatedFx11Probe&)            = delete;
    AnimatedFx11Probe& operator=(const AnimatedFx11Probe&) = delete;
    AnimatedFx11Probe(AnimatedFx11Probe&&)                 = delete;
    AnimatedFx11Probe& operator=(AnimatedFx11Probe&&)      = delete;
    ~AnimatedFx11Probe() override                          = default;
    void Paint(DxUi::ControlHost& host) const override
    {
        ++paints;
        const float radius = 2.0f + 0.1f * knob.Value(host);
        if (keyed)
        {
            // The negative control: in-between colors through the host's keyed brushes.
            DxUi::DrawRoundedRect(host, GetBounds(), trackFill.Value(host), trackBorder.Value(host), radius);
            return;
        }
        // As a control draws animated colors: through AnimatedBrush, which takes a transition brush while a color moves.
        const D2D1_ROUNDED_RECT rounded{GetBounds(), radius, radius};
        ID2D1DeviceContext* const context = host.GetDeviceContext();
        if (! context)
            return;
        if (ID2D1SolidColorBrush* const fill = DxUi::Detail::AnimatedBrush(host, trackFill))
            context->FillRoundedRectangle(rounded, fill);
        if (ID2D1SolidColorBrush* const border = DxUi::Detail::AnimatedBrush(host, trackBorder))
            context->DrawRoundedRectangle(rounded, border, 1.0f);
    }
    mutable size_t paints = 0u;
    bool keyed            = false;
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
    // Both states, each turned in flight and left to land (the keyed brushes of every target, the peak of transition brushes).
    for (size_t step = 0u; step < 240u; ++step)
    {
        if (step % 60u == 0u)
            change();
        if (step % 60u == 10u)
            turn();
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(120u, 80u), "W5.2 FX11 warm frame");
    }

    const bool wasCounting = countAllocations;
    countAllocations       = true;
    const size_t before    = allocations;
    const size_t ticks     = probe->ticks;
    const size_t paints    = probe->paints;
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
            if (FAILED(view.Prepare(120u, 80u)))
                Check(false, "W5.2 FX11 frame");
            ++frames;
        }
    }
    const size_t made = allocations - before;
    std::cout << "FX11 animated assignment: " << frames << " frames, " << (probe->ticks - ticks) << " ticks, " << (probe->paints - paints) << " paints, "
              << made << " allocations\n";
    Check(probe->ticks - ticks > frames / 2u, "the animated fields ticked through FX11's windows");
    Check(probe->paints - paints > frames / 2u, "and the probe painted their values");
    Check(made == 0u, "W5.2: animated assignment allocates nothing over FX11");

    // The negative control: the same transitions drawn through the host's keyed brushes allocate (a cache entry per new
    // in-between color), so the count above sees the paint path.
    probe->keyed            = true;
    const size_t keyedStart = allocations;
    for (size_t step = 0u; step < 60u; ++step)
    {
        if (step == 0u)
            change();
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(120u, 80u), "W5.2 FX11 keyed frame");
    }
    const size_t keyedMade = allocations - keyedStart;
    countAllocations       = wasCounting;
    probe->keyed           = false;
    std::cout << "FX11 negative control: in-between colors through keyed brushes, 60 frames, " << keyedMade << " allocations\n";
    Check(keyedMade > 0u, "the negative control: keyed brushes for in-between colors allocate, and the count sees them");
    std::cout << "PASS animated assignment allocates nothing over FX11\n";
}

// W5.2 (finding 2 of its review): a frame of animated fields repaints its control as the Ticks it replaces do (an attested
// paint invalidation) and adds no accessibility mark to a published view: a color moves no geometry. The assignment itself
// routes Affects::Paint as Assign does, which marks the control's geometry once (the negative control shows the mark).
inline void TestAnimatedFramesMarkNoAccessibilityGeometry()
{
    GraphicsFixture gpu;
    Hr(gpu.Create(true), "W5.2 accessibility WARP device");
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.2 accessibility graphics");
    DxUi::EmbeddedHost view;
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.2 accessibility attach");
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = false;
    view.Controls().SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* probe = root->AddChild<AnimatedFx11Probe>();
    probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 40.0f, 24.0f));
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(120u, 80u), "W5.2 accessibility prepare");
    uint64_t clockMs = PerformanceFixtures::kClockOriginMs;
    static_cast<void>(view.AdvanceAnimation(clockMs));
    AccessibilityBuildCost::Client client(view, 0x5202u, 120u, 80u);
    static_cast<void>(client.Publish()); // Settles the attachment.

    // Negative control: a routed paint on a published view marks the control's geometry.
    uint64_t marked = DxUi::Detail::Work().accessibility.recordsMarked;
    DxUi::AssignAccess::Route(*probe, DxUi::Control::Affects::Paint);
    Check(DxUi::Detail::Work().accessibility.recordsMarked > marked, "a routed paint marks the published control (the check can fail)");
    static_cast<void>(client.Publish());

    static_cast<void>(DxUi::Detail::AssignAnimated(*probe, probe->trackFill, D2D1::ColorF(0.0f, 0.47f, 0.83f, 1.0f), MotionToken::SpringControl));
    marked              = DxUi::Detail::Work().accessibility.recordsMarked;
    const size_t ticks  = probe->ticks;
    const size_t paints = probe->paints;
    for (size_t frame = 0u; frame < 20u && ! probe->trackFill.IsAtRest(); ++frame)
    {
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Hr(view.Prepare(120u, 80u), "W5.2 accessibility frame");
    }
    const uint64_t frameMarks = DxUi::Detail::Work().accessibility.recordsMarked - marked;
    std::cout << "W5.2 animated frames on a published view: " << (probe->ticks - ticks) << " ticks, " << (probe->paints - paints) << " paints, " << frameMarks
              << " accessibility marks\n";
    Check(probe->ticks - ticks >= 10u && probe->paints - paints >= 10u, "the color moved and repainted over the frames");
    Check(frameMarks == 0u, "W5.2: an animated frame adds no accessibility mark");
    view.Controls().CancelAnimation(*probe);
    std::cout << "PASS animated frames repaint without marking accessibility geometry\n";
}
} // namespace MotionValueFx11
