#pragma once
// W5.14's gate (performance and motion plan): what the counter frame.motionOffsetPaints and the tick schedule say of FX11's
// transitions. Shared by the embedded suite and the window host's fixture tests, each with its own check function.
// - TestMotionOffsetPaintsCount: under full motion every transition that moves something counts paints drawn away from their
//   place, and the last frame of a popup's fade, when every movement before it has landed, counts none.
// - TestReducedFormsOverFx11: under the variants "remove" and "reduce" nothing is drawn away from its place in any frame and no
//   movement or loop starts; "remove" never ticks and asks for no frame after the change's own; "reduce" runs the fades each
//   phase owes (FadeMs), ticks once at every sample of them, the landing included, and asks for frames only while one runs. Under
//   both, every change asks for a frame, paints in its own step and reaches the state it asks for.
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.PageTransition.h"
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Support/Motion.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#pragma warning(push, 0)
#include <wil/resource.h>
#pragma warning(pop)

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

// ---- The Reduce and Remove forms -----------------------------------------------------------------------------------

using DxUi::Detail::MotionToken;

// The motions the probe recorded, each with the step of the fixture it was made in.
struct MotionLog final
{
    struct Entry final
    {
        size_t phase      = 0u;
        size_t step       = 0u;
        MotionToken token = MotionToken::SpringMicro;
        bool landed       = false;
    };
    DxUi::Detail::MotionProbe probe;
    std::vector<Entry> entries;
    // The scene's state, read before each change and at each phase's last step: whether the changes up to `step` were made.
    struct State final
    {
        size_t phase = 0u;
        size_t step  = 0u;
        bool reached = false;
    };
    std::vector<State> states;
    bool overflowed = false;
    size_t phase    = 0u;
    size_t step     = 0u;

    // What was recorded since the last call belongs to the step that begins to be left here.
    void Enter(size_t nextPhase, size_t nextStep)
    {
        overflowed = overflowed || probe.count > DxUi::Detail::MotionProbe::kCapacity;
        for (size_t index = 0u; index < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++index)
            entries.push_back(Entry{phase, step, probe.starts[index].token, probe.starts[index].landed});
        probe.Clear();
        phase = nextPhase;
        step  = nextStep;
    }
};
inline thread_local MotionLog* t_motionLog = nullptr;

// The steps at which the scene changes something, whose own frame is asked for by the change.
[[nodiscard]] constexpr bool ChangesAt(size_t phase, size_t step) noexcept
{
    return step == 0u || (phase == Fx11::kProgressSlide && step == (Fx11::kProgressSteps - 1u) / 2u) ||
           (phase == Fx11::kUnseen && (step == Fx11::kUnseenStartStep || step == Fx11::kUnseenOutStep || step == Fx11::kUnseenBackStep));
}

// FX11's own scene; each step first files what the step before it recorded.
class LoggedScene final : public PerformanceFixtures::Scenario
{
public:
    LoggedScene()                              = default;
    LoggedScene(const LoggedScene&)            = delete;
    LoggedScene& operator=(const LoggedScene&) = delete;
    LoggedScene(LoggedScene&&)                 = delete;
    LoggedScene& operator=(LoggedScene&&)      = delete;
    ~LoggedScene() override                    = default;
    HRESULT Build(PerformanceFixtures::Context& context) override
    {
        return _scene.Build(context);
    }
    void Step(PerformanceFixtures::Context& context, size_t phase, size_t step) override
    {
        if (t_motionLog)
        {
            t_motionLog->Enter(phase, step);
            if (phase != Fx11::kWarm && step > 0u && (ChangesAt(phase, step) || step + 1u == Fx11::kPhases[phase].steps))
                t_motionLog->states.push_back(MotionLog::State{phase, step - 1u, _scene.Reached(phase, step - 1u)});
        }
        _scene.Step(context, phase, step);
    }

private:
    Fx11::Scene _scene;
};

struct FormRun final
{
    MotionLog log;
    RunRecord run;
};
// `run(const Definition&, const Variant&)` plays the fixture on the suite's host, on the calling thread.
template <typename Run> void Play(std::string_view variant, FormRun& form, Run&& run)
{
    DxUi::Detail::MotionProbe* const outer = DxUi::Detail::InstallMotionProbe(&form.log.probe);
    t_motionLog                            = &form.log;
    const auto restore                     = wil::scope_exit([outer]() noexcept
    {
        t_motionLog = nullptr;
        static_cast<void>(DxUi::Detail::InstallMotionProbe(outer));
    });
    PerformanceFixtures::Definition logged = Fx11::kDefinition;
    logged.create                          = []() -> std::unique_ptr<PerformanceFixtures::Scenario> { return std::make_unique<LoggedScene>(); };
    form.run                               = run(logged, *Fx11::kDefinition.FindVariant(variant));
    form.log.Enter(Fx11::kPhases.size(), 0u);
}

// The fixture clock at a step, from its phase's first.
[[nodiscard]] constexpr uint64_t StepTimeUs(size_t phase, size_t step) noexcept
{
    return Fx11::FrameTimeMs(phase >= Fx11::kProgressSlide ? 60u : Fx11::kRates[(phase - 1u) / Fx11::kTransitions], step) * 1'000u;
}
[[nodiscard]] constexpr bool ChangesPageAt(size_t phase, size_t step) noexcept
{
    return phase == Fx11::kProgressSlide
               ? ChangesAt(phase, step)
               : phase < Fx11::kProgressSlide && step == 0u && static_cast<Fx11::Transition>((phase - 1u) % Fx11::kTransitions) == Fx11::Transition::PageSlide;
}
// How long a motion of `token` takes from rest, from the token's own specification.
[[nodiscard]] inline uint64_t SettleUsOf(MotionToken token) noexcept
{
    DxUi::Detail::MotionValue value(0.0f, token);
    value.Retarget(1.0f, 0u, DxUi::MotionPolicy{false}, token);
    return value.SettleUs();
}

// The longest fade each phase owes under Reduce, in whole milliseconds: 140 for the cross-fade of two pages, 220 for the colors of
// a toggle and a checkbox and the opacity of a popup, none for a tree, a slider and a scroll, whose changes only move. Stated here,
// not read from the run: a control that landed at once would otherwise lower its own bound to the 0 ticks it makes.
[[nodiscard]] constexpr uint64_t FadeMs(size_t phase) noexcept
{
    if (phase >= Fx11::kProgressSlide)
        return phase == Fx11::kProgressSlide ? 140u : 0u;
    switch (static_cast<Fx11::Transition>((phase - 1u) % Fx11::kTransitions))
    {
        case Fx11::Transition::PageSlide: return 140u;
        case Fx11::Transition::ToggleOn:
        case Fx11::Transition::ToggleOff:
        case Fx11::Transition::CheckboxOn:
        case Fx11::Transition::CheckboxOff:
        case Fx11::Transition::PopupOpen:
        case Fx11::Transition::PopupClose: return 220u;
        case Fx11::Transition::TreeExpand:
        case Fx11::Transition::TreeCollapse:
        case Fx11::Transition::SliderUp:
        case Fx11::Transition::SliderDown:
        case Fx11::Transition::Count:
        default: return 0u;
    }
}

// The gates of one form. A sample ticks, and a frame may be asked for, only while a fade runs: a fade allows every sample
// up to the first one at or after its end (the landing), also in the next phase's window when it outlasts its own. Without
// fades (`fades` false) no sample may. A page's cross-fade is kept by the PageHost itself and no probe sees it: its token is
// the one the policy selects (PageChangeToken). The embedded view's count is one above the window's for each fade: it starts from idle.
template <typename Check> void CheckForm(const FormRun& form, std::string_view variant, bool fades, Check&& check)
{
    uint64_t startUs   = 0u; // the phase's first step on one clock over the whole run
    uint64_t fadeEndUs = 0u;
    size_t entry       = 0u;
    // Every phase is judged after the last one is printed, so a failing run shows all its figures.
    std::vector<std::pair<bool, std::string>> verdicts;
    const auto judge = [&verdicts](bool passed, std::string what) { verdicts.emplace_back(passed, std::move(what)); };
    while (entry < form.log.entries.size() && form.log.entries[entry].phase == Fx11::kWarm)
        ++entry;
    for (size_t phase = 1u; phase < Fx11::kPhases.size(); ++phase)
    {
        const PhaseRecord& record = form.run.phases[phase];
        const std::string name    = "W5.14: FX11 " + std::string(variant) + " " + std::string(Fx11::kPhases[phase].name);
        uint64_t ticks = 0u, bound = 0u, lateTicks = 0u, asked = 0u, lateAsked = 0u, longestUs = 0u;
        size_t moving = 0u, changes = 0u, answered = 0u; // the changes of the phase, and those that asked for a frame and painted
        std::string late;                                // the steps that ticked or asked with no fade in flight: "step:ticks/frames"
        for (size_t step = 0u; step < record.steps.size(); ++step)
        {
            const auto& frame    = record.steps[step].work.frame;
            const uint64_t nowUs = startUs + StepTimeUs(phase, step);
            const bool allowed   = step > 0u && startUs + StepTimeUs(phase, step - 1u) < fadeEndUs;
            bound += allowed ? 1u : 0u;
            ticks += frame.tickCalls;
            lateTicks += allowed ? 0u : frame.tickCalls;
            if (ChangesAt(phase, step))
            {
                ++changes;
                answered += frame.invalidations != 0u && frame.paintExecutions != 0u ? 1u : 0u;
            }
            if (! ChangesAt(phase, step))
            {
                asked += frame.invalidations;
                lateAsked += allowed ? 0u : frame.invalidations;
            }
            if (! allowed && (frame.tickCalls != 0u || (! ChangesAt(phase, step) && frame.invalidations != 0u)))
                late += " " + std::to_string(step) + ":" + std::to_string(frame.tickCalls) + "/" + std::to_string(frame.invalidations);
            const auto fade = [&](MotionToken token)
            {
                longestUs = (std::max)(longestUs, SettleUsOf(token));
                // An embedded view with nothing requested keeps its timeline still, and the next advance takes it up again from there
                // (Specs/Rendering/Rendering_EmbeddedD3D11.md, the view's clock): a fade that starts from idle runs from the next sample.
                const bool fromIdle    = form.run.host == PerformanceFixtures::Host::Embedded && nowUs >= fadeEndUs;
                const uint64_t beginUs = fromIdle ? startUs + StepTimeUs(phase, step + 1u) : nowUs;
                fadeEndUs              = (std::max)(fadeEndUs, beginUs + SettleUsOf(token));
            };
            for (; entry < form.log.entries.size() && form.log.entries[entry].phase == phase && form.log.entries[entry].step == step; ++entry)
            {
                if (form.log.entries[entry].landed)
                    continue;
                const MotionToken token = form.log.entries[entry].token;
                // No exception: a checked change under Reduce runs on spring.micro (Button::MoveMotion), itself a fade's token.
                if (DxUi::Detail::ClassOf(token) == DxUi::MotionClass::Fade && fades)
                    fade(token);
                else
                    ++moving;
            }
            if (fades && ChangesPageAt(phase, step))
                fade(DxUi::Detail::PageChangeToken(DxUi::Detail::PageTransitionMode::Reduce));
        }
        startUs += StepTimeUs(phase, record.steps.size() - 1u);
        const uint64_t paints = OffsetPaints(record);
        std::cout << name << ": ticks " << ticks << " of " << bound << ", frames asked " << asked << ", paints away from their place " << paints
                  << ", starts refused by the form " << moving << ", longest fade " << longestUs / 1'000u << " ms, changes painted " << answered << " of "
                  << changes << "; late ticks " << lateTicks << ", late frames " << lateAsked << (late.empty() ? "" : ", at steps") << late << std::endl;
        judge(paints == 0u, name + " draws nothing away from its place");
        judge(moving == 0u, name + (fades ? " starts no movement and no loop" : " starts no motion"));
        judge(lateTicks == 0u, name + (fades ? " ticks only while a fade runs" : " never ticks"));
        judge(ticks == bound, name + (fades ? " ticks once at every sample of its fades, landing included" : " never ticks"));
        judge(longestUs / 1'000u == (fades ? FadeMs(phase) : 0u), name + (fades ? " runs the fade it owes" : " runs no fade"));
        judge(answered == changes, name + " asks for a frame and paints in the step of each change");
        judge(lateAsked == 0u, name + (fades ? " asks for frames only while a fade runs" : " asks for no frame after its change's own"));
    }
    size_t changes = 0u;
    for (size_t phase = 1u; phase < Fx11::kPhases.size(); ++phase)
        for (size_t step = 0u; step < Fx11::kPhases[phase].steps; ++step)
            changes += ChangesAt(phase, step) ? 1u : 0u;
    for (const auto& state : form.log.states)
        judge(state.reached,
              "W5.14: FX11 " + std::string(variant) + " " + std::string(Fx11::kPhases[state.phase].name) + " is in the state it asks for after step " +
                  std::to_string(state.step));
    for (const auto& [passed, what] : verdicts)
        check(passed, what);
    check(form.log.states.size() == changes, "W5.14: the state after every change was read");
    check(form.run.motion == (fades ? DxUi::MotionMode::Reduce : DxUi::MotionMode::Remove), "W5.14: the run records the form it ran under");
    check(entry == form.log.entries.size(), "W5.14: every recorded motion belongs to a step");
    check(! form.log.overflowed, "W5.14: the motion probe kept every record");
}

// `run(const Definition&, const Variant&)` as for Play.
template <typename Run, typename Check> void TestReducedFormsOverFx11(Run&& run, Check&& check)
{
    const auto reduce = std::make_unique<FormRun>();
    Play("reduce", *reduce, run);
    std::cout << "W5.14: FX11 on " << PerformanceFixtures::HostName(reduce->run.host) << ", adapter " << reduce->run.adapter.description << std::endl;
    CheckForm(*reduce, "reduce", true, check);
    const auto remove = std::make_unique<FormRun>();
    Play("remove", *remove, run);
    CheckForm(*remove, "remove", false, check);
    // The gates observe what they judge: the probe sees this run's controls (a landing under Remove, a fade under Reduce), and a
    // toggle's colors tick under Reduce at every rate.
    check(! remove->log.entries.empty(), "W5.14: the motion probe sees the landings of the remove form");
    check(std::ranges::any_of(reduce->log.entries, [](const MotionLog::Entry& entry) { return ! entry.landed; }),
          "W5.14: the motion probe sees the fades of the reduce form");
    for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
    {
        uint64_t ticks = 0u;
        for (const auto& step : reduce->run.phases[Fx11::PhaseIndex(rate, Fx11::Transition::ToggleOn)].steps)
            ticks += step.work.frame.tickCalls;
        check(ticks > 0u, "W5.14: FX11 reduce still fades the toggle's colors");
    }
}
} // namespace ReducedMotionFx11
