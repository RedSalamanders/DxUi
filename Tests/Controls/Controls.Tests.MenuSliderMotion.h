#pragma once
// W5.4 (performance and motion plan, "Motion in every control"): a menu popup's slider item moves its thumb on spring.control
// through the motion core, driven with no window, no device and no focus through the seam Detail::MenuPopupSliderForTest
// (DxUi.Menu.cpp). Beside the control motion catalog, not among its rows: a row drives a control of an application's tree on a
// host, and the slider item belongs to the popup's own content control. Included once from DxUi.Tests.Animation.cpp.
// - a press on another stop makes one start under spring.control, the thumb leaves its stop, passes the new one by the
//   spring's trace and lands exactly on it, and no tick is asked after the landing frame;
// - G14: at FX11's 30, 60, 144 and 240 Hz every frame is where spring.control puts it at that instant, within the catalog's
//   frames (Support.Tests.ControlMotionRows.h);
// - a stop changed in flight continues from where the thumb is, with its velocity;
// - under reduced motion the thumb lands at once with no start and no tick;
// - at the first and the last stop the spring passes the stop and the painted thumb stays in the track;
// - a move allocates nothing once warm (counted with the Debug CRT's allocation hook).
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.Internal.h"
#include "Embedded.Tests.PerformanceFixtureCatalog.h" // FX11's rates and step clock
#include "Support/Motion.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#if defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace MenuSliderMotionTests
{
using DxUi::Detail::MenuPopupSliderForTest;
using DxUi::Detail::MotionToken;

inline constexpr float kMenuWidthDip  = 260.0f; // the width a menu with a slider item takes at least (kSliderMenuMinWidthDip)
inline constexpr uint64_t kStartMs    = 1'000u;
inline constexpr float kSameInstant   = 1e-6f;
inline constexpr float kG14Tolerance  = 1e-5f; // the catalog's (Support.Tests.ControlMotionRows.h)
inline constexpr size_t kFrameLimit60 = 4u * PerformanceFixtures::Fx11::WindowSteps(60u);

// One slider item with `stopCount` stops (short texts: the accelerator text a move copies stays in the string's own buffer).
[[nodiscard]] inline std::vector<DxUi::MenuFlyoutItem> SliderItems(uint32_t stopCount, uint32_t value)
{
    std::vector<DxUi::MenuFlyoutItem> items(1u);
    DxUi::MenuFlyoutItem& slider = items.front();
    slider.kind                  = DxUi::MenuItemKind::Slider;
    slider.text                  = L"Size";
    for (uint32_t stop = 0u; stop < stopCount; ++stop)
        slider.sliderStops.push_back(DxUi::MenuFlyoutItem::SliderStop{std::to_wstring(stop + 1u), static_cast<int>(100u + stop)});
    slider.sliderValue = value;
    return items;
}

[[nodiscard]] inline DxUi::ThemePalette Theme(bool reducedMotion = false)
{
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = reducedMotion;
    return theme;
}

[[nodiscard]] constexpr uint64_t Us(uint64_t ms) noexcept
{
    return ms * 1'000u;
}

// spring.control from `from` at rest to `to`, started at `startMs`: what the thumb's motion must be.
[[nodiscard]] inline DxUi::Detail::MotionValue Reference(float from, float to, uint64_t startMs)
{
    DxUi::Detail::MotionValue reference(from, MotionToken::SpringControl);
    reference.Retarget(to, Us(startMs), DxUi::MotionPolicy{false});
    return reference;
}

// Presses the slider item at a stop and releases it there (a click on the track).
inline void ClickStop(MenuPopupSliderForTest& popup, uint32_t stop)
{
    popup.Press(0u, popup.StopPointDip(0u, stop));
    popup.Release();
}

// What a move showed at 60 Hz: the first frame at which the thumb is 50%, 90% and 100% of the way, its farthest point and the
// landing frame (the first that asks no further tick).
struct MoveProfile final
{
    size_t frame50  = 0u;
    size_t frame90  = 0u;
    size_t frame100 = 0u;
    size_t landing  = 0u;
    float farthest  = 0.0f; // in stops, along the move
};

inline void PrintProfile(const char* what, const MoveProfile& profile, float distanceStops, float stopWidthDip)
{
    std::printf("Menu slider %s at 60 Hz: 50%% at frame %zu (%llu ms), 90%% at frame %zu (%llu ms), 100%% at frame %zu (%llu ms), landed at "
                "frame %zu (%llu ms); farthest %.4f stops past the stop (%.4f of the distance, %.3f DIP).\n",
                what,
                profile.frame50,
                static_cast<unsigned long long>(PerformanceFixtures::Fx11::FrameTimeMs(60u, profile.frame50)),
                profile.frame90,
                static_cast<unsigned long long>(PerformanceFixtures::Fx11::FrameTimeMs(60u, profile.frame90)),
                profile.frame100,
                static_cast<unsigned long long>(PerformanceFixtures::Fx11::FrameTimeMs(60u, profile.frame100)),
                profile.landing,
                static_cast<unsigned long long>(PerformanceFixtures::Fx11::FrameTimeMs(60u, profile.landing)),
                profile.farthest - distanceStops,
                (profile.farthest - distanceStops) / distanceStops,
                (profile.farthest - distanceStops) * stopWidthDip);
}

// The C++ heap allocations made on this thread while counting (the Debug CRT's hook; not counted elsewhere, nor under the
// address sanitizer, whose allocator the hook does not see).
#if defined(_DEBUG) && ! defined(__SANITIZE_ADDRESS__)
inline constexpr bool kCountsAllocations = true;
#else
inline constexpr bool kCountsAllocations = false;
#endif
inline thread_local uint64_t t_allocations  = 0u;
inline thread_local bool t_countAllocations = false;
#if defined(_DEBUG)
inline int CountAllocation(int type, void*, size_t, int, long, const unsigned char*, int) noexcept
{
    if (t_countAllocations && (type == _HOOK_ALLOC || type == _HOOK_REALLOC))
        ++t_allocations;
    return TRUE;
}
// The hook never throws (it only counts); the CRT's typedef cannot say so.
#pragma warning(push)
#pragma warning(disable : 5039)
inline _CRT_ALLOC_HOOK InstallAllocationHook(_CRT_ALLOC_HOOK hook) noexcept
{
    return _CrtSetAllocHook(hook);
}
#pragma warning(pop)
#endif
} // namespace MenuSliderMotionTests

inline void TestMenuSliderStopMoveIsOneControlSpringMotion()
{
    using namespace MenuSliderMotionTests;
    for (const bool acrossAll : {false, true})
    {
        // One stop (1 to 2), or every stop of five (0 to 4, the last: the paint holds its trace, so its farthest is read from
        // the motion).
        const uint32_t from = acrossAll ? 0u : 1u;
        const uint32_t to   = acrossAll ? 4u : 2u;
        MenuPopupSliderForTest popup(SliderItems(5u, from), Theme(), kMenuWidthDip);
        popup.SetClockMs(kStartMs);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        ClickStop(popup, to);
        Require(probe.CountFor(*popup.Content()) == 1u, "a press on another stop makes one start on the popup's content control");
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*popup.Content());
        Require(started && started->token == MotionToken::SpringControl, "the start is under spring.control");
        Require(probe.CountFor(*popup.Content(), true) == 0u, "a move that moves records no landing");
        Require(popup.Value(0u) == to && popup.TargetPosition(0u) == static_cast<float>(to), "the value changes at once; the thumb moves to it");
        Require(std::fabs(popup.ShownPosition(0u) - static_cast<float>(from)) <= kSameInstant, "the thumb starts where it showed");
        Require(popup.TickAsked(), "the move asks the popup's content control for a tick");

        const float distance = static_cast<float>(to - from);
        MoveProfile profile;
        size_t landings     = 0u;
        bool left           = false;
        float farthestShown = 0.0f;
        for (size_t step = 1u; step <= kFrameLimit60 && profile.landing == 0u; ++step)
        {
            const bool asked   = popup.Frame(kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, step));
            const float shown  = popup.ShownPosition(0u);
            const float travel = popup.MotionPosition() - static_cast<float>(from);
            left               = left || shown > static_cast<float>(from);
            farthestShown      = (std::max)(farthestShown, shown);
            profile.farthest   = (std::max)(profile.farthest, travel);
            if (profile.frame50 == 0u && travel >= 0.5f * distance)
                profile.frame50 = step;
            if (profile.frame90 == 0u && travel >= 0.9f * distance)
                profile.frame90 = step;
            if (profile.frame100 == 0u && travel >= distance)
                profile.frame100 = step;
            if (! asked)
            {
                profile.landing = step;
                ++landings;
                Require(shown == static_cast<float>(to) && popup.MotionPosition() == static_cast<float>(to), "it lands exactly on the new stop");
            }
        }
        Require(left, "the thumb leaves the old stop");
        Require(profile.landing >= 2u, "the move spans frames");
        Require(landings == 1u, "it lands once, within the catalog's frames");
        Require(profile.farthest > distance, "spring.control passes the stop by its trace");
        if (acrossAll)
            Require(farthestShown <= 4.0f, "at the last stop the drawn thumb holds the trace inside the track");
        else
            Require(farthestShown > static_cast<float>(to), "between stops the drawn thumb shows the trace");
        for (size_t step = 1u; step <= 10u; ++step)
            Require(! popup.Frame(kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, profile.landing + step)) && ! popup.TickAsked(),
                    "0 ticks asked from the frame after the landing");
        const D2D1_RECT_F track = popup.TrackRectDip(0u);
        PrintProfile(acrossAll ? "move across all five stops" : "move of one stop", profile, distance, (track.right - track.left) / 4.0f);
        DxUi::Detail::InstallMotionProbe(previous);
    }
}

inline void TestMenuSliderThumbIsTheSameAtEveryFrameRate()
{
    using namespace MenuSliderMotionTests;
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (const unsigned rate : Fx11::kRates)
    {
        MenuPopupSliderForTest popup(SliderItems(5u, 1u), Theme(), kMenuWidthDip);
        popup.SetClockMs(kStartMs);
        ClickStop(popup, 3u);
        DxUi::Detail::MotionValue reference = Reference(1.0f, 3.0f, kStartMs);
        float worst                         = 0.0f;
        size_t frames                       = 0u;
        bool asked                          = true;
        for (size_t step = 1u; asked && step < 4u * Fx11::WindowSteps(rate); ++step)
        {
            const uint64_t nowMs = kStartMs + Fx11::FrameTimeMs(rate, step);
            asked                = popup.Frame(nowMs);
            const float expected = std::clamp(reference.SampleAt(Us(nowMs)).value, 0.0f, 4.0f);
            worst                = (std::max)(worst, std::fabs(popup.ShownPosition(0u) - expected));
            ++frames;
        }
        std::printf("Menu slider @%u Hz: %zu frames, |thumb - spring.control| <= %g\n", rate, frames, static_cast<double>(worst));
        Require(! asked && popup.ShownPosition(0u) == 3.0f, "the thumb lands within the catalog's frames");
        Require(frames >= 2u, "the move spans frames");
        Require(worst <= kG14Tolerance, "G14: every frame is where spring.control puts the thumb, whatever the rate");
    }
}

inline void TestMenuSliderStopChangedInFlightKeepsItsVelocity()
{
    using namespace MenuSliderMotionTests;
    // A drag across stops: from 1 toward 3, then on to 5 while the thumb still moves.
    MenuPopupSliderForTest popup(SliderItems(7u, 1u), Theme(), kMenuWidthDip);
    popup.SetClockMs(kStartMs);
    popup.Press(0u, popup.StopPointDip(0u, 3u));
    const uint64_t changeMs = kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, 5u);
    for (size_t step = 1u; step <= 5u; ++step)
        Require(popup.Frame(kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, step)), "the thumb still moves at the change");
    const float before = popup.ShownPosition(0u);
    Require(before > 1.0f && before < 3.0f, "the change comes while the thumb is between its stops");
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    popup.Move(popup.StopPointDip(0u, 5u));
    popup.Release();
    DxUi::Detail::InstallMotionProbe(previous);
    Require(popup.Value(0u) == 5u && popup.TargetPosition(0u) == 5.0f, "the value follows the drag at once");
    Require(probe.CountFor(*popup.Content()) == 1u, "the change in flight is one start (a retarget) under spring.control");
    Require(std::fabs(popup.ShownPosition(0u) - before) <= kSameInstant, "no jump at the change");

    // The motion core's retarget keeps value and velocity; a restart from rest would not.
    DxUi::Detail::MotionValue reference = Reference(1.0f, 3.0f, kStartMs);
    reference.Retarget(5.0f, Us(changeMs), DxUi::MotionPolicy{false});
    const DxUi::Detail::MotionValue fromRest = Reference(before, 5.0f, changeMs);
    const uint64_t nextMs                    = kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, 6u);
    Require(popup.Frame(nextMs), "the thumb moves on after the change");
    const float firstStep = popup.ShownPosition(0u) - before;
    std::printf("Menu slider change in flight: first step %.4f stops, with the velocity kept %.4f, from rest %.4f\n",
                static_cast<double>(firstStep),
                static_cast<double>(reference.SampleAt(Us(nextMs)).value - before),
                static_cast<double>(fromRest.SampleAt(Us(nextMs)).value - before));
    Require(std::fabs(popup.ShownPosition(0u) - reference.SampleAt(Us(nextMs)).value) <= kG14Tolerance,
            "the first step after the change continues from the velocity the thumb had");
    Require(firstStep > fromRest.SampleAt(Us(nextMs)).value - before + 0.01f, "and is longer than a restart from rest would make it");
    float worst  = 0.0f;
    bool asked   = true;
    size_t steps = 0u;
    for (size_t step = 7u; asked && step <= 6u + kFrameLimit60; ++step)
    {
        const uint64_t nowMs = kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, step);
        asked                = popup.Frame(nowMs);
        worst                = (std::max)(worst, std::fabs(popup.ShownPosition(0u) - std::clamp(reference.SampleAt(Us(nowMs)).value, 0.0f, 6.0f)));
        ++steps;
    }
    Require(! asked && popup.ShownPosition(0u) == 5.0f, "the thumb lands on the stop the drag ended on");
    Require(worst <= kG14Tolerance, "every frame after the change is where the retargeted spring puts the thumb");
}

inline void TestMenuSliderReducedMotionLandsAtOnce()
{
    using namespace MenuSliderMotionTests;
    MenuPopupSliderForTest popup(SliderItems(5u, 1u), Theme(true), kMenuWidthDip);
    popup.SetClockMs(kStartMs);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    ClickStop(popup, 3u);
    DxUi::Detail::InstallMotionProbe(previous);
    Require(probe.CountFor(*popup.Content()) == 0u, "reduced motion: no start");
    Require(probe.CountFor(*popup.Content(), true) == 1u, "reduced motion: one landing");
    Require(popup.ShownPosition(0u) == 3.0f && popup.MotionPosition() == 3.0f, "reduced motion: the thumb is on its stop at once");
    Require(! popup.TickAsked(), "reduced motion: no tick asked");
    for (size_t step = 1u; step <= 10u; ++step)
        Require(! popup.Frame(kStartMs + 16u * step) && popup.ShownPosition(0u) == 3.0f, "reduced motion: 0 ticks");
}

inline void TestMenuSliderThumbStaysInTheTrackAtTheEnds()
{
    using namespace MenuSliderMotionTests;
    // To the last stop and to the first: the spring passes the stop, the drawn thumb stays in the track.
    for (const auto& [from, to] : {std::pair{1u, 4u}, std::pair{3u, 0u}})
    {
        MenuPopupSliderForTest popup(SliderItems(5u, from), Theme(), kMenuWidthDip);
        popup.SetClockMs(kStartMs);
        ClickStop(popup, to);
        const D2D1_RECT_F track = popup.TrackRectDip(0u);
        float passed            = 0.0f; // the farthest the motion went past the end stop, in stops
        bool asked              = true;
        for (size_t step = 1u; asked && step <= kFrameLimit60; ++step)
        {
            asked                   = popup.Frame(kStartMs + PerformanceFixtures::Fx11::FrameTimeMs(60u, step));
            const float motion      = popup.MotionPosition();
            passed                  = (std::max)(passed, to == 0u ? -motion : motion - 4.0f);
            const float shown       = popup.ShownPosition(0u);
            const D2D1_RECT_F thumb = popup.ThumbRectDip(0u);
            const float thumbX      = (thumb.left + thumb.right) * 0.5f;
            Require(shown >= 0.0f && shown <= 4.0f, "the drawn position stays between the first and the last stop");
            Require(thumbX >= track.left - kSameInstant && thumbX <= track.right + kSameInstant, "the drawn thumb's centre stays on the track");
        }
        Require(! asked && popup.ShownPosition(0u) == static_cast<float>(to), "the thumb lands on the end stop");
        Require(passed > 0.001f, "the spring passes the end stop by its trace, which the paint holds inside the track");
    }
}

inline void TestMenuSliderMoveAllocatesNothing()
{
    using namespace MenuSliderMotionTests;
    if constexpr (! kCountsAllocations)
    {
        std::printf("Menu slider allocations: not counted in this configuration (the Debug CRT's hook, without the sanitizer).\n");
        return;
    }
#if defined(_DEBUG)
    MenuPopupSliderForTest popup(SliderItems(5u, 1u), Theme(), kMenuWidthDip);
    uint64_t nowMs = kStartMs;
    popup.SetClockMs(nowMs);
    // Warm: one move there and back, each landed (the schedule's request list grows once).
    const auto moveAndLand = [&](uint32_t stop)
    {
        popup.Press(0u, popup.StopPointDip(0u, stop));
        popup.Move(popup.StopPointDip(0u, stop == 3u ? 4u : 0u)); // a drag on to the next stop while it moves
        popup.Release();
        size_t frames = 0u;
        while (popup.Frame(nowMs += 16u) && ++frames < kFrameLimit60)
        {
        }
    };
    moveAndLand(3u);
    moveAndLand(1u);
    const _CRT_ALLOC_HOOK previousHook = InstallAllocationHook(CountAllocation);
    t_allocations                      = 0u;
    t_countAllocations                 = true;
    moveAndLand(3u);
    t_countAllocations = false;
    static_cast<void>(InstallAllocationHook(previousHook));
    std::printf("Menu slider allocations over a press, a drag and the frames to the landing: %llu\n", static_cast<unsigned long long>(t_allocations));
    Require(popup.MotionPosition() == 4.0f, "the counted move landed");
    Require(t_allocations == 0u, "a move and its frames allocate nothing");
#endif
}

inline void RunMenuSliderMotionTests()
{
    DXUI_RUN_TEST(TestMenuSliderStopMoveIsOneControlSpringMotion);
    DXUI_RUN_TEST(TestMenuSliderThumbIsTheSameAtEveryFrameRate);
    DXUI_RUN_TEST(TestMenuSliderStopChangedInFlightKeepsItsVelocity);
    DXUI_RUN_TEST(TestMenuSliderReducedMotionLandsAtOnce);
    DXUI_RUN_TEST(TestMenuSliderThumbStaysInTheTrackAtTheEnds);
    DXUI_RUN_TEST(TestMenuSliderMoveAllocatesNothing);
}
