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

// The travel's own spring among the starts a motion probe recorded: a spring.spatial scalar of the TabControl that starts at
// `distance`, the picture's distance from the slot (within a device pixel). A probe names it while the picture is held and forgets
// it at the picture's release. `found` counts the starts that match: one, or the test cannot tell which is the travel's.
[[nodiscard]] inline const DxUi::Detail::MotionProbe::Start* TravelSpring(
    const DxUi::Detail::MotionProbe& probe, TabView& view, float distance, float scale, size_t& found)
{
    const DxUi::Detail::MotionProbe::Start* spring = nullptr;
    found                                          = 0u;
    for (size_t start = 0u; start < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++start)
    {
        const DxUi::Detail::MotionProbe::Start& one = probe.starts[start];
        if (one.control == view.tabs && ! one.landed && one.scalar && one.token == DxUi::Detail::MotionToken::SpringSpatial &&
            std::fabs(one.scalar->Value(view.Host()) - distance) * scale <= 1.01f)
        {
            spring = &one;
            ++found;
        }
    }
    return spring;
}

// At each such end the picture is where it was, then goes to the tab's slot without turning back and stops where it first reaches
// it: no frame draws it past the slot (its spring passes its target and comes back; the picture does not), by whole device pixels,
// and it is released there with the motion block. The order and the callback are done at the release and not again. Both flows,
// four scales.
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
                DxUi::Detail::MotionProbe probe;
                DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
                const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
                end.run(view, x);
                const size_t index       = end.commits ? 1u : 0u;
                const std::wstring order = end.commits ? L"Bravo,Alpha,Charlie,Delta" : L"Alpha,Bravo,Charlie,Delta";
                check(view.Model() == order && calls == (end.commits ? 1u : 0u), "the order and the callback are done at the end");
                check(LiftedBytes(view) != 0u && view.TickRequested(), "the picture is in flight and asks a tick");
                const float scale = dpi / 96.0f;
                const float slot  = view.Rest(index);
                check(std::fabs(LiftedLeft(view) - from) * scale <= 1.01f && std::fabs(slot - from) > 5.0f, "it starts where the drag left it");
                const float way = slot > from ? 1.0f : -1.0f;
                // The travel's own spring, which a motion probe names while the picture is held: its distance from the slot.
                size_t springs                                       = 0u;
                const DxUi::Detail::MotionProbe::Start* const spring = TravelSpring(probe, view, from - slot, scale, springs);
                check(springs == 1u, "a motion probe names the travel's spring, which starts at the picture's distance from the slot");
                float last       = LiftedLeft(view);
                float beyondPx   = 0.0f;                                // the furthest a frame drew it past the slot, in device pixels
                float lastStepPx = 0.0f;                                // its last step while it was held, in device pixels
                float shortPx    = (std::numeric_limits<float>::max)(); // the least the spring was short of the slot in a frame with the picture
                bool oneWay      = true;
                bool wholePixels = true;
                size_t between   = 0u;
                size_t held      = 0u; // the frames that drew the picture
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
                    // One way to the slot, and never past it: on whole device pixels, at most half a pixel beyond.
                    oneWay     = oneWay && (now - last) * way >= -1.0e-3f;
                    beyondPx   = (std::max)(beyondPx, (now - slot) * way * scale);
                    lastStepPx = (now - last) * way * scale;
                    // The spring at this frame's clock, on the side it started from: the spring goes on past the slot and comes
                    // back, so a frame that still draws the picture is one whose tick found the spring short of the slot.
                    if (spring && spring->scalar)
                        shortPx = (std::min)(shortPx, spring->scalar->Value(view.Host()) * -way * scale);
                    between += std::fabs(now - from) > 1.0f && std::fabs(now - slot) > 1.0f ? 1u : 0u;
                    last = now;
                    ++held;
                }
                std::cout << "tab travel (" << end.what << ", " << dpi << " DPI, rtl " << rtl << "): from " << from << " to " << slot << ", " << between
                          << " frames between, last at " << last << ", at most " << beyondPx << " px beyond, the spring at least " << shortPx << " px short, "
                          << held << " of " << frames << " frames with the picture\n";
                check(between >= 3u && oneWay, "it goes to the slot without turning back");
                check(beyondPx <= 0.51f, "no frame draws it past the slot");
                check(wholePixels, "it is on whole device pixels at every frame");
                // Released by the first tick that finds the spring at the slot (less than half a device pixel short of it, or past
                // it): the frame after the picture's last one draws the tab there, no further from the picture's last place than the
                // picture's own last step and a pixel.
                check(shortPx >= 0.49f, "the tick that finds the spring at the slot releases the picture: no frame waits for the spring to rest");
                check((slot - last) * way * scale <= (std::max)(lastStepPx, 0.0f) + 1.01f, "it is at the slot when it is released");
                check(frames < 300u && LiftedBytes(view) == 0u && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "nothing is held at rest");
                check(calls == (end.commits ? 1u : 0u), "the travel makes no callback");
            }
}

// A frame with no tick before it: an application whose clock runs on prepares between two advances, and the paint reads the
// travel at the application's time. Past the instant the spring crosses the slot no tick has released the picture, so it is still
// held, and it is drawn at the slot: the spring is beyond it, the picture never. The next tick releases it. Both flows, after
// Escape: the long way back, on which the spring passes the slot by more than a device pixel.
inline void TestTabTravelAFrameWithNoTickStopsAtTheSlot(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
    {
        const auto check = [&](bool ok, const char* text)
        { Check(ok, std::format("tab travel frame with no tick ({}): {}", rtl ? "right to left" : "left to right", text).c_str()); };
        TabView view(gpu, 96.0f, rtl, false, SIZE_MAX, {}, true);
        const float x    = DragAway(view, true);
        const float from = LiftedLeft(view);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
        kTravelEnds[2].run(view, x);
        const float slot                                     = view.Rest(0u);
        const float way                                      = slot > from ? 1.0f : -1.0f;
        size_t springs                                       = 0u;
        const DxUi::Detail::MotionProbe::Start* const spring = TravelSpring(probe, view, from - slot, 1.0f, springs);
        check(springs == 1u && LiftedBytes(view) != 0u && std::fabs(slot - from) > 90.0f, "the picture travels the long way, on one spring");
        // Ticked frames until the spring is a few pixels short of the slot.
        size_t ticked = 0u;
        for (; ticked < 300u && LiftedBytes(view) != 0u && spring->scalar && spring->scalar->Value(view.Host()) * -way > 6.0f; ++ticked)
            view.Advance(16u);
        check(LiftedBytes(view) != 0u && spring->scalar != nullptr, "it is in flight, a few pixels short of the slot");
        // Then frames alone, the application's clock 4 ms later at each: the spring goes on past the slot, and no tick comes.
        float beyondPx = 0.0f; // the furthest a frame drew the picture past the slot
        float pastPx   = 0.0f; // the furthest the spring itself was past the slot in those frames
        size_t alone   = 0u;
        for (; alone < 40u && LiftedBytes(view) != 0u && spring->scalar; ++alone)
        {
            view.clockMs += 4u;
            view.Host().Invalidate();
            view.Frame();
            if (LiftedBytes(view) == 0u || ! spring->scalar)
                break;
            beyondPx = (std::max)(beyondPx, (LiftedLeft(view) - slot) * way);
            pastPx   = (std::max)(pastPx, spring->scalar->Value(view.Host()) * way);
        }
        std::cout << "tab travel frame with no tick (rtl " << rtl << "): from " << from << " to " << slot << ", " << ticked << " ticked frames, " << alone
                  << " frames alone, the spring up to " << pastPx << " px past the slot, the picture up to " << beyondPx << " px\n";
        check(alone == 40u && LiftedBytes(view) != 0u, "a frame releases nothing: the picture is held until a tick");
        check(pastPx >= 1.0f, "in those frames the spring itself passes the slot by a device pixel or more");
        check(beyondPx <= 0.51f, "no frame draws the picture past the slot");
        view.Advance(16u);
        check(LiftedBytes(view) == 0u, "the next tick releases the picture");
        check(view.Settle() < 300u && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "nothing is held at rest");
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

// Delta, the last tab, is dropped 40 DIP past its place, over the empty end of the strip. Every frame of the travel draws the
// picture where TabLiftedPictureRect puts it: inside the tab's edges its pixels are those the drag showed, moved with it by whole
// device pixels, and the slot it left shows the strip's background. The frame that lands it draws the tab in its slot: the view is
// then, pixel for pixel, one never dragged. In High Contrast the picture's edge is the border, square at its corner, and no shadow
// falls beside it.
inline void TravelIsDrawn(GraphicsFixture& gpu, float dpi, bool rtl, bool highContrast)
{
    const auto check = [&](bool ok, const char* text)
    {
        Check(ok,
              std::format("tab travel drawn ({} DPI, {}{}): {}", dpi, rtl ? "right to left" : "left to right", highContrast ? ", High Contrast" : "", text)
                  .c_str());
    };
    using Color              = std::array<uint8_t, 3u>;
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.highContrast       = highContrast;
    theme.reducedMotion      = false;
    if (highContrast)
        theme.border = D2D1::ColorF(0.0f, 1.0f, 0.0f);
    const auto dress = [&theme](TabView& v)
    {
        v.Host().SetTheme(theme);
        v.Frame();
        v.Settle();
    };
    TabView still(gpu, dpi, rtl);
    dress(still);
    static_cast<void>(still.tabs->OnMouseDown(still.Host(), still.At(still.Mid(3u)), false, 0u));
    static_cast<void>(still.tabs->OnMouseUp(still.Host(), still.At(still.Mid(3u)), false, 0u));
    still.Settle();
    const std::vector<uint8_t> never = still.Pixels();

    TabView view(gpu, dpi, rtl);
    dress(view);
    const float scale = dpi / 96.0f;
    const auto pixel  = [&view](const std::vector<uint8_t>& pixels, long x, long y)
    {
        const size_t offset = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
        return Color{pixels[offset], pixels[offset + 1u], pixels[offset + 2u]};
    };
    const auto device = [scale](float dip) { return std::lround(dip * scale); };
    const float x     = view.Mid(3u) + (rtl ? -40.0f : 40.0f);
    view.Start(3u);
    view.Move(x);
    view.Settle();
    view.Frame();
    const std::vector<uint8_t> held = view.Pixels();
    const D2D1_RECT_F from          = DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs);
    const D2D1_RECT_F slot          = view.rest[3];
    const long middle               = device(view.y);
    const Color strip               = pixel(never, device(rtl ? 4.0f : 396.0f), middle);
    // Inside the tab's edges, its rounded corners left out.
    const long left = device(from.left + 9.0f), right = device(from.right - 9.0f), top = device(from.top + 5.0f), bottom = device(from.bottom - 5.0f);
    size_t colors = 0u;
    for (long px = left; px < right; ++px)
        colors += pixel(held, px, middle) != pixel(held, left, middle) ? 1u : 0u;
    check(right - left > 20 && bottom - top > 8 && colors > 0u && pixel(held, left, middle) != strip, "the drag shows a picture with its title on it");

    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(x), false, 0u));
    size_t between = 0u, gaps = 0u, elsewhere = 0u, inTheGap = 0u, offPixel = 0u, edges = 0u;
    for (size_t frame = 0u; frame < 300u && LiftedBytes(view) != 0u; ++frame)
    {
        view.Advance(16u);
        if (LiftedBytes(view) == 0u)
            break; // the frame that lands it
        const std::vector<uint8_t> now = view.Pixels();
        const D2D1_RECT_F at           = DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs);
        const float moved              = (at.left - from.left) * scale;
        const long shift               = std::lround(moved);
        offPixel += std::fabs(moved - static_cast<float>(shift)) >= 0.01f ? 1u : 0u;
        between += shift != 0 && std::fabs(at.left - slot.left) * scale >= 1.0f ? 1u : 0u;
        for (long py = top; py < bottom; ++py)
            for (long px = left; px < right; ++px)
                elsewhere += pixel(now, px + shift, py) != pixel(held, px, py) ? 1u : 0u;
        // The slot, from its far edge to the picture's shadow.
        const long first = device(rtl ? at.right + 31.0f : slot.left + 1.0f), last = device(rtl ? slot.right - 1.0f : at.left - 31.0f);
        gaps += last > first ? 1u : 0u;
        for (long py = device(slot.top + 1.0f); py < device(slot.bottom - 2.0f); ++py)
            for (long px = first; px < last; ++px)
                inTheGap += pixel(now, px, py) != strip ? 1u : 0u;
        if (highContrast)
        {
            constexpr Color border{0u, 255u, 0u};
            const long edge = device(at.left), above = device(at.top);
            // The two pixels that follow the corner's own: a rounded corner has the strip there.
            const bool square = pixel(now, edge + 1, above) == border && pixel(now, edge, above + 1) == border;
            edges += pixel(now, edge, middle) == border && square && pixel(now, edge - 2, middle) == strip ? 0u : 1u;
        }
    }
    const std::vector<uint8_t> landed = view.Pixels();
    std::cout << "tab travel drawn (" << dpi << " DPI, rtl " << rtl << ", high contrast " << highContrast << "): " << between << " frames between, " << gaps
              << " with a gap to read, " << elsewhere << " pixels of the picture elsewhere, " << inTheGap << " in the gap, " << edges
              << " frames without its edge\n";
    check(between >= 3u && gaps >= 1u, "it is seen between the drop and the slot");
    check(offPixel == 0u, "it is on whole device pixels at every frame");
    check(elsewhere == 0u, "each frame draws the picture where its rectangle is");
    check(inTheGap == 0u, "the slot shows the strip's background");
    check(edges == 0u, "its edge is the border, square, with no shadow beside it");
    check(landed == never, "the frame that lands it draws the tab in its slot, as if never dragged");
    view.Settle();
    check(view.Pixels() == never && ! view.TickRequested(), "and it stays so");
}
inline void TestTabTravelIsDrawnWhereItIs(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
        for (const float dpi : {96.0f, 144.0f})
            TravelIsDrawn(gpu, dpi, rtl, false);
}
inline void TestTabTravelHighContrast(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
        for (const float dpi : {96.0f, 144.0f})
            TravelIsDrawn(gpu, dpi, rtl, true);
}

// While the picture travels the strip answers for the final order: the reorder callback has run in the release's call, the pointer
// finds the tabs in their new slots, UI Automation reads them there. A right press leaves the travel going, and a strip that
// scrolls takes the picture along with the slot.
inline void TestTabTravelTheStripIsFinal(GraphicsFixture& gpu)
{
    {
        TabView view(gpu);
        view.tabs->SetTabClosable(1u, true);
        view.Frame();
        view.Settle();
        for (size_t index = 0u; index < view.rest.size(); ++index)
            view.rest[index] = view.tabs->DebugGetTabRect(index);
        size_t calls = 0u, travelling = 0u;
        view.tabs->SetOnTabReordered([&](size_t from, size_t to)
        {
            ++calls;
            travelling += from == 0u && to == 1u && DxUi::PageTransitionAccess::TabLiftedPictureTravels(*view.tabs) ? 1u : 0u;
        });
        StartTravel(view, kTravelEnds[0]);
        Check(calls == 1u && travelling == 1u, "tab travel final: the reorder callback runs in the release's call, while the picture travels");
        view.Advance(16u);
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, "tab travel final: in flight");
        const D2D1_RECT_F bravo = view.tabs->DebugGetTabRect(0u);
        const D2D1_RECT_F uia   = DxUi::ControlModelQueryAccess::TabHeaderVisibleRect(*view.tabs, 1u);
        const D2D1_RECT_F alpha = view.tabs->DebugGetTabRect(1u);
        Check(uia.left == alpha.left && uia.right == alpha.right && std::fabs(LiftedLeft(view) - alpha.left) > 1.0f,
              "tab travel final: UI Automation reads the tab in its new slot, not where the picture is");
        const bool before = view.tabs->DebugIsCloseButtonVisible(0u);
        static_cast<void>(view.tabs->OnMouseMove(view.Host(), view.At((bravo.left + bravo.right) * 0.5f), 0u));
        Check(! before && view.tabs->DebugIsCloseButtonVisible(0u) && LiftedBytes(view) != 0u, "tab travel final: the pointer finds Bravo in its new slot");
        static_cast<void>(view.tabs->OnMouseDown(view.Host(), view.At((bravo.left + bravo.right) * 0.5f), true, 0u));
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At((bravo.left + bravo.right) * 0.5f), true, 0u));
        Check(LiftedBytes(view) != 0u && view.tabs->GetSelectedIndex() == 1u, "tab travel final: a right press does not land it");
        view.Settle();
    }
    TabView view(gpu);
    view.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));
    view.Frame();
    view.Settle();
    for (size_t index = 0u; index < view.rest.size(); ++index)
        view.rest[index] = view.tabs->DebugGetTabRect(index);
    StartTravel(view, kTravelEnds[1]);
    view.Advance(16u);
    view.Advance(16u);
    const float slot   = view.Rest(0u);
    const float away   = LiftedLeft(view) - slot;
    const float offset = view.tabs->DebugGetHeaderScrollOffsetDip();
    Check(LiftedBytes(view) != 0u && view.tabs->OnMouseWheel(view.Host(), view.At(100.0f), -120.0f, 0u) && view.tabs->DebugGetHeaderScrollOffsetDip() > offset,
          "tab travel final: the strip scrolls in mid-travel");
    std::cout << "tab travel final: scrolled from " << offset << " to " << view.tabs->DebugGetHeaderScrollOffsetDip() << ", the slot from " << slot << " to "
              << view.Rest(0u) << ", the picture " << away << " then " << LiftedLeft(view) - view.Rest(0u) << " DIP away\n";
    Check(LiftedBytes(view) != 0u && view.Rest(0u) < slot - 1.0f && std::fabs(LiftedLeft(view) - view.Rest(0u) - away) <= 1.01f,
          "tab travel final: the picture goes with the slot when the strip scrolls");
    view.Settle();
}

// What else happens to the control while the picture travels lands it, and nothing is left after: in the same call, but at the
// first frame for another scale or another theme, and at the next tick for reduced motion turned on (those ends run it).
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
    ends("the first frame at another scale",
         [](TabView& v)
    {
        v.dpi    = 144.0f;
        v.width  = 600u;
        v.height = 180u;
        v.Frame();
    });
    ends("the first frame in another theme",
         [](TabView& v)
    {
        v.Host().SetTheme(DxUi::MakeDefaultThemePalette(true));
        v.Frame(); // the frame that finds the picture's colors gone
    });
    ends("the cached device resources dropped", [](TabView& v) { DxUi::RetainedCacheAccess::Drop(v.view); });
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
    ends("the next tick under reduced motion",
         [](TabView& v)
    {
        v.SetReducedMotion(true);
        v.Advance(16u);
    });
    Check(kept.empty(), ("tab travel ends: released by the call, frame or tick that ends it, but not by: " + kept).c_str());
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

// An application that answers each wake inside it (a tick, then a preparation), and in the first one after the travel has started
// destroys the TabControl or hands it to another host. That one is the request TravelLiftedTab makes: nothing is asked between.
struct TravelRetirer
{
    TabView* view             = nullptr; // set while it answers
    DxUi::EmbeddedHost* other = nullptr; // the host the control goes to; destroyed without one
    size_t answered           = 0u;
    size_t after              = 0u; // the wakes of the first host once the control has left it
    bool retired              = false;
    bool answering            = false;
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<TravelRetirer*>(context);
        if (! self.view || self.answering)
            return;
        if (self.retired)
        {
            ++self.after;
            return;
        }
        TabView& view  = *self.view;
        self.answering = true;
        if (DxUi::PageTransitionAccess::TabLiftedPictureTravels(*view.tabs))
        {
            self.retired                         = true;
            view.tabs                            = nullptr;
            view.deep                            = nullptr;
            std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(view.Host().GetRoot())->TakeChild(0u);
            if (self.other)
                self.other->Controls().SetRoot(std::move(taken));
            taken.reset();
            // It answers the wake it makes by that change, so that a request of the call that goes on would wake it again.
            static_cast<void>(view.view.Prepare(view.width, view.height, view.dpi));
        }
        else
        {
            ++self.answered;
            view.clockMs += 16u;
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            // A preparation whose scale is refused draws nothing: one that drew the strip between the gesture's end and the travel
            // would release the picture. The first can end by asking for another (a capture still held), which is a wake to answer.
            static_cast<void>(view.view.Prepare(view.width, view.height, 0.0f));
            static_cast<void>(view.view.Prepare(view.width, view.height, 0.0f));
        }
        self.answering = false;
    }
    [[nodiscard]] DxUi::EmbeddedCallbacks Callbacks() noexcept
    {
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &TravelRetirer::Request;
        callbacks.context            = this;
        return callbacks;
    }
};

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
    // In the travel's own request. An idle view wakes the application once, and what the end asks before the travel spends that
    // wake: an application that answers each wake there leaves the next one to the travel. The drags that are cancelled stay in
    // their slot: a passed tab that glides back asks for every frame already, and the travel's request then wakes nobody.
    for (const bool toAnotherHost : {false, true})
        for (const TravelEnd& end : kTravelEnds)
        {
            std::shared_ptr<DxUi::GraphicsDevice> graphics;
            Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "tab travel retired: the other host's graphics");
            DxUi::EmbeddedHost other;
            Hr(other.Attach(std::move(graphics), StoppedTestClock()), "tab travel retired: the other host");
            TravelRetirer retirer;
            TabView view(gpu, 96.0f, false, false, SIZE_MAX, retirer.Callbacks());
            const float x           = DragAway(view, end.commits);
            DxUi::TabControl* moved = view.tabs;
            retirer.view            = &view;
            retirer.other           = toAnotherHost ? &other : nullptr;
            end.run(view, x);
            retirer.view = nullptr;
            std::cout << "tab travel retired (" << end.what << (toAnotherHost ? ", to another host" : ", destroyed") << "): after " << retirer.answered
                      << " answered wakes, in the travel's " << retirer.retired << ", then " << retirer.after << " of the host it left\n";
            Check(retirer.retired, std::format("tab travel retired ({}): the travel's own request reaches the application", end.what).c_str());
            Check(retirer.after == 0u, std::format("tab travel retired ({}): the host it left is asked nothing more", end.what).c_str());
            view.Frame();
            Check(view.Settle() < 300u, "tab travel retired: the view goes on without the strip");
            if (toAnotherHost)
            {
                Check(other.Controls().GetRoot() == moved && ! DxUi::PageTransitionAccess::TabLiftedPictureTravels(*moved) &&
                          DxUi::PageTransitionAccess::TabLiftedPictureBytes(*moved) == 0u,
                      "tab travel retired: the strip is on the other host, with no picture");
                Hr(other.Prepare(view.width, view.height, view.dpi), "tab travel retired: the other host's frame");
                other.Controls().SetRoot({});
            }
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
