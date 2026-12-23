#pragma once
// The travel of a dropped or cancelled tab's picture to its slot (plan item W5.9, the tab drag picture's slice 3; Specs/UI/
// UI_ControlsAndLayout.md, the paragraph on the TabControl tab reorder). Included once from Embedded.Tests.Embedded.cpp, after
// Embedded.Tests.TabReorderGlide.h, whose scene, helpers and table of tests it uses (--test-tab-reorder-glide <name|all>).
#include "Embedded.Tests.TabReorderGlide.h"

namespace TabReorderGlideTests
{
// ---- The travel of a dropped or cancelled tab's picture -------------------------------------------------------------------------
// The ends of a drag after which the picture goes to its slot by itself. The drops in place and elsewhere differ by the pointer.
struct TravelEnd
{
    const char* what = "";
    void (*run)(TabView&, float x);
    bool elsewhere = false; // the drag has passed Bravo
    bool commits   = false; // the order changes, with one callback
};
inline const TravelEnd kTravelEnds[]{
    {"a drop elsewhere", [](TabView& v, float x) { static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(x), false, 0u)); }, true, true},
    {"a drop in place", [](TabView& v, float x) { static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(x), false, 0u)); }, false, false},
    {"Escape", [](TabView& v, float) { static_cast<void>(v.tabs->OnKeyDown(v.Host(), VK_ESCAPE, 0u)); }, true, false},
    {"a lost capture", [](TabView& v, float) { v.tabs->OnCaptureLost(v.Host()); }, true, false},
    {"reordering turned off", [](TabView& v, float) { v.tabs->SetTabReorderingEnabled(false); }, true, false},
};
// Drags Alpha 20 DIP past Bravo's midpoint, or 20 DIP within its slot, and lets everything else rest. The pointer's x.
inline float DragAway(TabView& view, bool elsewhere)
{
    view.Start(0u);
    const float x = (elsewhere ? view.Past(1u) : view.Mid(0u)) + (view.RightToLeft() ? -20.0f : 20.0f);
    view.Move(x);
    view.Settle();
    view.Frame(); // idle: the next request wakes the application
    Check(LiftedBytes(view) != 0u && ! view.TickRequested(), "tab travel: a drag at rest with its picture");
    return x;
}
// The same, then `end`: the view whose picture travels.
inline void StartTravel(TabView& view, const TravelEnd& end)
{
    end.run(view, DragAway(view, end.elsewhere));
}

// At each such end the picture is where it was, then goes to the tab's slot in one direction, by whole device pixels, and is
// released there with the motion block. The order and the callback are done at the release and not again. Both flows, four scales.
inline void TestTabTravelGoesToTheSlot(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
        for (const float dpi : {96.0f, 120.0f, 144.0f, 168.0f})
            for (const TravelEnd& end : kTravelEnds)
            {
                const auto check = [&](bool ok, const char* text)
                { Check(ok, std::format("tab travel ({}, {} DPI, {}): {}", end.what, dpi, rtl ? "right to left" : "left to right", text).c_str()); };
                TabView view(gpu, dpi, rtl);
                size_t calls = 0u;
                view.tabs->SetOnTabReordered([&calls](size_t, size_t) { ++calls; });
                const float x                  = DragAway(view, end.elsewhere);
                const float from               = LiftedLeft(view);
                const std::vector<float> slots = {view.rest[0].left, view.rest[1].left};
                end.run(view, x);
                const size_t index       = end.commits ? 1u : 0u;
                const std::wstring order = end.commits ? L"Bravo,Alpha,Charlie,Delta" : L"Alpha,Bravo,Charlie,Delta";
                check(view.Model() == order && calls == (end.commits ? 1u : 0u), "the order and the callback are done at the end");
                check(LiftedBytes(view) != 0u && view.TickRequested(), "the picture is in flight and asks a tick");
                const float scale = dpi / 96.0f;
                const float slot  = view.Rest(index);
                check(std::fabs(LiftedLeft(view) - from) * scale <= 1.01f && std::fabs(slot - from) > 5.0f, "it starts where the drag left it");
                float last       = LiftedLeft(view);
                bool oneWay      = true;
                bool reached     = false;
                bool wholePixels = true;
                size_t between   = 0u;
                size_t frames    = 0u;
                for (; frames < 300u && view.TickRequested(); ++frames)
                {
                    view.Advance(16u);
                    check(view.Rest(index) == slot && view.Model() == order, "the order and the slot are final while it travels");
                    if (LiftedBytes(view) == 0u)
                        continue;
                    const float now    = LiftedLeft(view);
                    const float pixels = (now - from) * scale;
                    wholePixels        = wholePixels && std::fabs(pixels - std::round(pixels)) < 0.01f;
                    // One way to the slot, then within the 2 percent spring.spatial passes its target by, as the gliding tabs do.
                    reached = reached || (slot - now) * (slot - from) <= 0.0f;
                    oneWay  = oneWay &&
                              (reached ? std::fabs(now - slot) <= 0.025f * std::fabs(slot - from) + 1.0f / scale : (now - last) * (slot - from) >= -1.0e-3f);
                    between += std::fabs(now - from) > 1.0f && std::fabs(now - slot) > 1.0f ? 1u : 0u;
                    last = now;
                }
                std::cout << "tab travel (" << end.what << ", " << dpi << " DPI, rtl " << rtl << "): from " << from << " to " << slot << ", " << between
                          << " frames between, last at " << last << ", " << frames << " frames\n";
                check(between >= 3u && oneWay, "it goes to the slot in one direction");
                check(wholePixels, "it is on whole device pixels at every frame");
                check(std::fabs(last - slot) <= 3.0f, "it is at the slot when it is released");
                check(frames < 300u && LiftedBytes(view) == 0u && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "nothing is held at rest");
                check(calls == (end.commits ? 1u : 0u), "the travel makes no callback");
            }
}

// While it travels the slot shows the strip's background, and once it has landed the strip is, pixel for pixel, that of a view
// never dragged. A drop with the picture already at its slot has nothing to travel: released in the call.
inline void TestTabTravelLeavesAGapThenTheTab(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Mid(0u) + 40.0f);
    view.Settle();
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u) + 40.0f), false, 0u));
    Check(LiftedBytes(view) != 0u, "tab travel gap: in flight");
    view.Frame();
    const std::vector<uint8_t> moving = view.Pixels();
    const auto pixel                  = [&](float x, float y)
    {
        const size_t offset = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
        return std::array<uint8_t, 3u>{moving[offset], moving[offset + 1u], moving[offset + 2u]};
    };
    const float slot = view.Rest(0u);
    size_t ink       = 0u;
    for (float x = slot + 1.0f; x < LiftedLeft(view) - 30.0f; x += 1.0f)
        for (float y = view.rest[0].top + 1.0f; y < view.rest[0].bottom - 2.0f; y += 1.0f)
            ink += pixel(x, y) != pixel(395.0f, view.y) ? 1u : 0u;
    Check(LiftedLeft(view) - 30.0f > slot + 5.0f && ink == 0u, "tab travel gap: nothing of the tab is drawn in its slot while it travels");
    view.Settle();
    TabView still(gpu);
    static_cast<void>(still.tabs->OnMouseDown(still.Host(), still.At(still.Mid(0u)), false, 0u));
    static_cast<void>(still.tabs->OnMouseUp(still.Host(), still.At(still.Mid(0u)), false, 0u));
    still.Settle();
    Check(view.Pixels() == still.Pixels(), "tab travel gap: landed, the strip is as if never dragged");

    view.Start(0u);
    view.Move(view.Mid(0u));
    view.Settle();
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u)), false, 0u));
    Check(LiftedBytes(view) == 0u, "tab travel: a drop with the picture at its slot releases it in the call");
}

// What else happens to the control while the picture travels lands it in the same call, and nothing is left after.
inline void TestTabTravelEveryOtherEndReleasesIt(GraphicsFixture& gpu)
{
    std::string kept;
    const auto ends = [&](const char* what, auto&& end)
    {
        TabView view(gpu);
        StartTravel(view, kTravelEnds[1]);
        view.Advance(16u);
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, std::format("tab travel ends ({}): in flight before", what).c_str());
        end(view);
        if (LiftedBytes(view) != 0u)
            kept.append(kept.empty() ? "" : "; ").append(what);
        view.Settle();
        Check(LiftedBytes(view) == 0u && ! view.TickRequested() && view.view.GetStatistics().pageSnapshotBytes == 0u,
              std::format("tab travel ends ({}): nothing is left", what).c_str());
    };
    ends("tab added", [](TabView& v) { static_cast<void>(v.tabs->AddTab<DxUi::Panel>(L"Echo")); });
    ends("tab removed", [](TabView& v) { v.tabs->RemoveTab(3u); });
    ends("its tab removed", [](TabView& v) { v.tabs->RemoveTab(0u); });
    ends("title", [](TabView& v) { v.tabs->SetTabTitle(1u, L"Other"); });
    ends("disabled", [](TabView& v) { v.tabs->SetEnabled(false); });
    ends("hidden", [](TabView& v) { v.tabs->SetVisible(false); });
    ends("bounds", [](TabView& v) { v.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 390.0f, 120.0f)); });
    ends("direction", [](TabView& v) { v.tabs->SetFlowDirection(DxUi::FlowDirection::RightToLeft); });
    ends("density", [](TabView& v) { v.tabs->SetDensity(DxUi::Density::Compact); });
    ends("another tab selected", [](TabView& v) { v.tabs->SetSelectedIndex(2u); });
    ends("a move by key", [](TabView& v) { static_cast<void>(v.tabs->OnKeyDown(v.Host(), VK_RIGHT, kTabMoveKeys)); });
    ends("DPI",
         [](TabView& v)
    {
        v.dpi    = 144.0f;
        v.width  = 600u;
        v.height = 180u;
        v.Frame();
    });
    ends("another theme",
         [](TabView& v)
    {
        v.Host().SetTheme(DxUi::MakeDefaultThemePalette(true));
        v.Frame(); // the frame that finds the picture's colors gone
    });
    ends("a lost device", [](TabView& v) { DxUi::RetainedCacheAccess::Drop(v.view); });
    ends("a hidden window", [](TabView& v) { DxUi::PageTransitionAccess::LandUnseenPictures(v.Host()); });
    ends("view hidden",
         [](TabView& v)
    {
        v.view.SetVisible(false);
        Check(LiftedBytes(v) == 0u && ! v.TickRequested(), "tab travel ends: a hidden view holds no picture and asks no wake");
        v.view.SetVisible(true);
        v.Frame();
    });
    ends("left its host",
         [](TabView& v)
    {
        std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(v.Host().GetRoot())->TakeChild(0u);
        Check(LiftedBytes(v) == 0u, "tab travel ends: released as the control leaves its host");
        v.tabs = nullptr;
    });
    ends("full motion turned off",
         [](TabView& v)
    {
        v.SetReducedMotion(true);
        v.Advance(16u);
    });
    Check(kept.empty(), ("tab travel ends: released in the call that ends it, but not by: " + kept).c_str());
}

// A press while the picture travels lands it, then is a press: it selects, and can start a drag of its own.
inline void TestTabTravelANewPressLandsIt(GraphicsFixture& gpu)
{
    for (const size_t pressed : {0u, 3u})
    {
        TabView view(gpu);
        StartTravel(view, kTravelEnds[1]);
        view.Advance(16u);
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, "tab travel press: in flight before");
        Check(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(pressed)), false, 0u) && LiftedBytes(view) == 0u && view.tabs->GetSelectedIndex() == pressed,
              "tab travel press: the press lands it and selects");
        Check(view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(pressed) - 8.0f), 0u) && LiftedBytes(view) != 0u, "tab travel press: it can start a drag");
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(pressed) - 8.0f), false, 0u));
        view.Settle();
        Check(LiftedBytes(view) == 0u && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs) && view.Model() == L"Alpha,Bravo,Charlie,Delta",
              "tab travel press: nothing is held at rest");
    }
}

// Both forms of reduced motion: every end releases the picture in its call. A cancel and a drop in place ask no tick.
inline void TestTabTravelReducedMotionLandsAtOnce(GraphicsFixture& gpu)
{
    for (const DxUi::MotionMode form : {DxUi::MotionMode::Reduce, DxUi::MotionMode::Remove})
        for (const TravelEnd& end : kTravelEnds)
        {
            TabView view(gpu);
            DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
            theme.reducedMotion      = true;
            theme.reducedMotionForm  = form;
            view.Host().SetTheme(theme);
            view.Frame();
            view.Settle();
            StartTravel(view, end);
            Check(LiftedBytes(view) == 0u && (end.commits || ! view.TickRequested()),
                  std::format("tab travel reduced motion ({}): it lands at once and asks no tick", end.what).c_str());
            view.Settle();
        }
}

// Per travel frame: 0 allocations, layouts, header layout builds, effects, brushes and pictures; the header band alone is painted
// and no pixel of the page changes.
inline void TestTabTravelFramesCostNothing(GraphicsFixture& gpu)
{
    TabView view(gpu);
    StartTravel(view, kTravelEnds[0]);
    view.Advance(16u); // the drop's own frame
    const std::vector<uint8_t> before = view.Pixels();
    const uint64_t builds             = view.tabs->DebugGetHeaderLayoutBuildCount();
    const uint64_t creations          = DxUi::PopupResourceCreations();
    const auto band                   = static_cast<uint64_t>(std::ceil(view.rest[0].bottom + 8.0f)) * view.width;
    PagePaints page{view.deep, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PagePaints::Observe, &page);
    size_t frames = 0u, made = 0u, layouts = 0u, pictures = 0u, beyond = 0u, uncounted = 0u;
    while (LiftedBytes(view) != 0u && frames < 300u)
    {
        const DxUi::Detail::WorkCounterScope scope;
        const bool counting = std::exchange(countAllocations, true);
        const size_t start  = allocations;
        view.Advance(16u);
        const size_t now = allocations - start;
        countAllocations = counting;
        // The frame that lands it is the strip's at rest: it draws the tab's title again, whose layout may be made anew.
        if (LiftedBytes(view) != 0u)
            made += now;
        else
            std::cout << "tab travel cost: the frame that lands it makes " << now << " allocations\n";
        const auto delta = scope.Delta();
        layouts += delta.layout.measureCacheHits + delta.layout.measureCacheMisses + delta.layout.arrangedChildren + delta.layout.intrinsicArrangements;
        pictures += delta.memory.pageSnapshotBytes != 0u ? 1u : 0u;
        beyond += delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted > band ? 1u : 0u;
        uncounted += LiftedBytes(view) != 0u && std::fabs(LiftedLeft(view) - view.Rest(1u)) > 0.5f && delta.frame.motionOffsetPaints == 0u ? 1u : 0u;
        ++frames;
    }
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    const uint64_t resources         = DxUi::PopupResourceCreations() - creations;
    const std::vector<uint8_t> after = view.Pixels();
    const auto pageStart             = static_cast<ptrdiff_t>(band * 4u);
    std::cout << "tab travel cost: " << frames << " frames, " << made << " allocations, " << layouts << " layouts, "
              << view.tabs->DebugGetHeaderLayoutBuildCount() - builds << " header layout builds, " << resources << " resources, " << pictures << " pictures, "
              << beyond << " frames beyond the band, " << page.paints << " page paints, " << uncounted << " frames not counted as moved\n";
    Check(frames >= 4u, "tab travel cost: it travels over several frames");
    Check(made == 0u && layouts == 0u && resources == 0u && pictures == 0u && view.tabs->DebugGetHeaderLayoutBuildCount() == builds,
          "tab travel cost: a frame allocates, lays out and creates nothing");
    Check(beyond == 0u && page.paints == 0u && std::equal(after.begin() + pageStart, after.end(), before.begin() + pageStart),
          "tab travel cost: a frame repaints the header band, never the page");
    Check(uncounted == 0u, "tab travel cost: a frame that draws it away from its slot counts a motion offset paint");
    view.Settle();
}

// A motion probe names the travel's field while the picture is held, and no longer once the picture is released, though the
// motion block lives on to the control's next tick: at rest, by a press, with the hidden window's pictures and with the control.
inline void TestTabTravelProbeForgetsTheField(GraphicsFixture& gpu)
{
    const std::pair<const char*, void (*)(TabView&)> releases[]{
        {"at rest", [](TabView& v) { v.Settle(); }},
        {"a press", [](TabView& v) { static_cast<void>(v.tabs->OnMouseDown(v.Host(), v.At(v.Mid(0u)), false, 0u)); }},
        {"a hidden window", [](TabView& v) { DxUi::PageTransitionAccess::LandUnseenPictures(v.Host()); }},
        {"the control destroyed",
         [](TabView& v)
    {
        v.tabs = nullptr;
        static_cast<DxUi::Panel*>(v.Host().GetRoot())->ClearChildren();
    }},
    };
    size_t namedInFlight = 0u;
    for (const auto& [what, release] : releases)
    {
        TabView view(gpu);
        const float x = DragAway(view, false);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
        kTravelEnds[1].run(view, x);
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*view.tabs);
        const bool one = probe.CountFor(*view.tabs) == 1u && started && started->token == DxUi::Detail::MotionToken::SpringSpatial;
        Check(one, std::format("tab travel probe ({}): the travel is one spring.spatial start", what).c_str());
        view.Advance(16u);
        view.Advance(16u);
        const bool named = started->scalar && started->field == started->scalar && ! started->scalar->IsAtRest() && started->scalar->Target() == 0.0f;
        Check(LiftedBytes(view) != 0u, std::format("tab travel probe ({}): in flight before", what).c_str());
        release(view);
        Check(LiftedBytes(view) == 0u && ! started->field && ! started->scalar,
              std::format("tab travel probe ({}): no pointer into the picture is kept after its release", what).c_str());
        namedInFlight += named ? 1u : 0u;
        view.Settle();
    }
    Check(namedInFlight == std::size(releases), "tab travel probe: in flight it names the travel's field");
}

// The application destroys the control in each request its end or a tick of the travel makes, or it goes with its parent or its
// view in mid-travel (what that proves is seen under the sanitizer).
inline void TestTabTravelLetsTheApplicationRetireTheTabs(GraphicsFixture& gpu)
{
    for (const bool inTick : {false, true})
        for (const TravelEnd& end : kTravelEnds)
        {
            size_t dropped = 0u;
            for (size_t skip = 0u; skip < 6u; ++skip)
            {
                TabDropper dropper;
                TabView view(gpu, 96.0f, false, false, SIZE_MAX, dropper.Callbacks());
                dropper.view  = &view;
                dropper.skip  = skip;
                const float x = DragAway(view, end.elsewhere);
                dropper.armed = ! inTick;
                end.run(view, x);
                if (inTick)
                {
                    view.Advance(16u);
                    view.Advance(16u);
                    Check(LiftedBytes(view) != 0u, "tab travel retired: in flight before the tick");
                    dropper.armed = true;
                    view.clockMs += 16u;
                    static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
                }
                dropper.armed = false;
                dropped += dropper.dropped ? 1u : 0u;
                view.Frame();
                Check(view.Settle() < 300u, "tab travel retired: the view goes on");
            }
            std::cout << "tab travel retired (" << end.what << (inTick ? ", in a tick" : "") << "): in " << dropped << " requests\n";
            Check(dropped != 0u, "tab travel retired: the application retires the TabControl");
        }
    for (const bool removed : {false, true})
    {
        TabView view(gpu);
        StartTravel(view, kTravelEnds[0]);
        view.Advance(16u);
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, "tab travel retired: in flight");
        if (! removed)
            continue; // the view goes with the travel
        view.tabs = nullptr;
        static_cast<DxUi::Panel*>(view.Host().GetRoot())->ClearChildren();
        view.Frame();
        Check(view.Settle() < 300u, "tab travel retired: the view goes on without the strip");
    }
}
} // namespace TabReorderGlideTests
