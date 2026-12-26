#pragma once
// The TabControl reorder glide (plan item W5.5, the TabControl's reorder; the tab drag picture's slice 2; Specs/UI/
// UI_ControlsAndLayout.md, the paragraph on the TabControl tab reorder) on the embedded host, WARP, the clock driven by the
// test. Included once from Embedded.Tests.Embedded.cpp after the panel glide tests; uses Check, Hr, StoppedTestClock,
// AnimationRequested and the allocation instrument from there. The Embedded suite runs it, and alone with
// --test-tab-reorder-glide <name|all> (no window). It is here and not with the drag tests of the Control suite because it needs
// the frame clock and the frames of a host that paints: on the detached window host of those tests nothing is painted, so every
// state change lands at once.
//
// The scene: a TabControl of four tabs (Alpha, Bravo, Charlie, Delta) at (0, 0) to (400, 120) DIP in a bare Panel root, with a
// button deep in the first page. A drag starts on Alpha (selected), so the selection does not move.
#include "Controls/DxUi.Internal.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace TabReorderGlideTests
{
// An embedded WARP view holding the scene, painted and settled.
struct TabView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::TabControl* tabs = nullptr;
    DxUi::Button* deep     = nullptr;
    std::vector<D2D1_RECT_F> rest;
    uint64_t clockMs = 1'000'000u;
    float dpi        = 96.0f;
    UINT width       = 0u;
    UINT height      = 0u;
    float y          = 0.0f;

    explicit TabView(GraphicsFixture& device,
                     float viewDpi                     = 96.0f,
                     bool rightToLeft                  = false,
                     bool reducedMotion                = false,
                     size_t hidden                     = SIZE_MAX,
                     DxUi::EmbeddedCallbacks callbacks = {},
                     bool runningClock                 = false)
        : gpu(device),
          dpi(viewDpi)
    {
        width  = static_cast<UINT>(std::lround(400.0f * dpi / 96.0f));
        height = static_cast<UINT>(std::lround(120.0f * dpi / 96.0f));
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "tab reorder glide graphics");
        // The stopped clock keeps every read between two advances at the last advance's time. A running clock is this view's
        // own clockMs: a read between two advances (a stamp, a frame with no tick before it) then takes the time the test has
        // moved the clock to, as in an application whose clock runs on.
        if (runningClock)
        {
            callbacks.context   = this;
            callbacks.nowTickMs = [](void* context) noexcept { return static_cast<TabView*>(context)->clockMs; };
        }
        Hr(view.Attach(std::move(graphics), runningClock ? callbacks : StoppedTestClock(callbacks)), "tab reorder glide attach");
        SetReducedMotion(reducedMotion);
        auto root = std::make_unique<DxUi::Panel>();
        tabs      = root->AddChild<DxUi::TabControl>();
        tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 120.0f));
        DxUi::Panel* first = nullptr;
        for (const wchar_t* title : {L"Alpha", L"Bravo", L"Charlie", L"Delta"})
        {
            auto* const page = tabs->AddTab<DxUi::Panel>(title);
            first            = first ? first : page;
        }
        deep = first->AddChild<DxUi::Button>(L"Deep in the page");
        deep->SetBounds(D2D1::RectF(20.0f, 70.0f, 160.0f, 100.0f));
        if (hidden != SIZE_MAX)
            tabs->SetTabVisible(hidden, false);
        tabs->SetFlowDirection(rightToLeft ? DxUi::FlowDirection::RightToLeft : DxUi::FlowDirection::LeftToRight);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 400.0f, 120.0f));
        view.Controls().SetRoot(std::move(root));
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
        Settle();
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            rest.push_back(tabs->DebugGetTabRect(index));
        y = (rest[0].top + rest[0].bottom) * 0.5f;
    }
    TabView(const TabView&)            = delete;
    TabView& operator=(const TabView&) = delete;
    TabView(TabView&&)                 = delete;
    TabView& operator=(TabView&&)      = delete;
    ~TabView()
    {
        view.Controls().SetRoot({});
    }

    [[nodiscard]] DxUi::ControlHost& Host() noexcept
    {
        return view.Controls();
    }
    void SetReducedMotion(bool reduced)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "tab reorder glide prepare");
    }
    [[nodiscard]] bool TickRequested() const noexcept
    {
        return AnimationRequested(view.GetAnimationRequest());
    }
    // The clock moves on by stepMs; a tick is delivered when one was asked; then a frame.
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        if (TickRequested())
            static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    // Frames at 60 Hz until nothing asks for a tick (at most 5 s).
    size_t Settle()
    {
        size_t frames = 0u;
        for (; frames < 300u && TickRequested(); ++frames)
            Advance(16u);
        return frames;
    }
    [[nodiscard]] bool RightToLeft() const noexcept
    {
        return tabs->GetFlowDirection() == DxUi::FlowDirection::RightToLeft;
    }
    // The midpoint of a tab at rest before the drag.
    [[nodiscard]] float Mid(size_t index) const noexcept
    {
        return (rest[index].left + rest[index].right) * 0.5f;
    }
    [[nodiscard]] D2D1_POINT_2F At(float x) const noexcept
    {
        return D2D1::Point2F(x, y);
    }
    // Presses tab `index` at its middle and moves 8 DIP toward the strip's end, which starts the drag (6 DIP); then the press's
    // focus ring settles.
    void Start(size_t index)
    {
        Check(tabs->OnMouseDown(Host(), At(Mid(index)), false, 0u), "tab reorder glide: a press on a tab body arms the reorder drag");
        Check(tabs->OnMouseMove(Host(), At(Mid(index) + (RightToLeft() ? -8.0f : 8.0f)), 0u), "tab reorder glide: a move of 8 DIP starts the drag");
        Settle();
    }
    // Moves the pointer to `x` (an active drag's move).
    void Move(float x)
    {
        Check(tabs->OnMouseMove(Host(), At(x), 0u), "tab reorder glide: the drag move is handled");
    }
    // Past the midpoint of tab `index` at rest, toward the strip's end (or its start with `back`).
    [[nodiscard]] float Past(size_t index, bool back = false) const noexcept
    {
        return Mid(index) + ((RightToLeft() != back) ? -2.0f : 2.0f);
    }
    // The leading edge Paint draws tab `index` at now (before the paint snaps it), and at rest.
    [[nodiscard]] float Drawn(size_t index) const noexcept
    {
        return tabs->DebugGetDrawnTabRect(index).left;
    }
    [[nodiscard]] float Rest(size_t index) const noexcept
    {
        return tabs->DebugGetTabRect(index).left;
    }
    [[nodiscard]] std::wstring Model() const
    {
        std::wstring order;
        for (size_t index = 0u; index < tabs->GetTabCount(); ++index)
            order.append(index == 0u ? L"" : L",").append(tabs->GetTabTitle(index));
        return order;
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "tab reorder glide surface read");
        Check(surface.widthPx == width && surface.heightPx == height, "tab reorder glide: the surface has the view's size");
        return std::move(surface.bgraPixels);
    }
};

// Counts the paints of one control (the paint observer test hook).
struct PagePaints final
{
    const DxUi::Control* target = nullptr;
    size_t paints               = 0u;
    static void Observe(const DxUi::Control& control, void* context) noexcept
    {
        auto* const count = static_cast<PagePaints*>(context);
        count->paints += &control == count->target ? 1u : 0u;
    }
};

// ---- 1. A passed tab glides and lands --------------------------------------------------------------------------------------
// One slot change (Alpha past Bravo) at 60 Hz: Bravo's drawn edge moves from its place before the change to its new place, half
// way through it is between the two, it lands exactly there, and the frame after the landing asks no tick. One spring.spatial
// start for Bravo, none for Alpha (it is in its slot at once). Left to right and right to left. Prints the frames at 50, 90 and
// 100 % of the way and the overshoot.
inline void TestTabReorderGlidePassedTabGlidesAndLands(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
    {
        const char* const flow = rtl ? "right to left" : "left to right";
        TabView view(gpu, 96.0f, rtl);
        view.Start(0u);
        DxUi::Detail::MotionProbe probe;
        DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
        const float from                          = view.Rest(1u);
        view.Move(view.Past(1u));
        DxUi::Detail::InstallMotionProbe(previous);
        const float to = view.Rest(1u);
        Check(to != from && view.Rest(0u) == view.tabs->DebugGetDrawnTabRect(0u).left,
              std::format("tab reorder glide ({}): the slot changed and the dragged tab is in its slot at once", flow).c_str());
        Check(probe.CountFor(*view.tabs) == 1u && probe.FirstFor(*view.tabs) && probe.FirstFor(*view.tabs)->token == DxUi::Detail::MotionToken::SpringSpatial,
              std::format("tab reorder glide ({}): the slot change makes one spring.spatial start, for the passed tab", flow).c_str());
        Check(std::fabs(view.Drawn(1u) - from) <= 1.0e-3f && view.TickRequested(),
              std::format("tab reorder glide ({}): the passed tab is drawn where it was at the change, and a tick is asked", flow).c_str());
        const float distance = to - from;
        std::optional<size_t> half, ninety;
        float overshoot = 0.0f;
        size_t frame    = 0u;
        bool between    = false;
        for (; frame < 300u && view.TickRequested(); ++frame)
        {
            view.Advance(16u);
            const float drawn = view.Drawn(1u);
            const float share = (drawn - from) / distance;
            between           = between || (share > 0.05f && share < 0.95f);
            overshoot         = (std::max)(overshoot, share - 1.0f);
            if (! half && share >= 0.5f)
                half = frame + 1u;
            if (! ninety && share >= 0.9f)
                ninety = frame + 1u;
        }
        std::cout << "tab reorder glide (" << flow << "): Bravo moves " << std::fabs(distance) << " DIP; 50% at frame " << half.value_or(0u) << " ("
                  << half.value_or(0u) * 16u << " ms), 90% at frame " << ninety.value_or(0u) << " (" << ninety.value_or(0u) * 16u << " ms), landed at frame "
                  << frame << " (" << frame * 16u << " ms); overshoot " << overshoot << " of the distance (" << overshoot * std::fabs(distance) << " DIP)\n";
        Check(between && half && ninety, std::format("tab reorder glide ({}): half way the passed tab is drawn between its two places", flow).c_str());
        Check(frame < 300u && view.Drawn(1u) == to && view.Rest(1u) == to,
              std::format("tab reorder glide ({}): the glide lands exactly on the place at rest", flow).c_str());
        Check(! view.TickRequested(), std::format("tab reorder glide ({}): the frame after the landing asks no tick", flow).c_str());
        view.Advance(16u);
        Check(! view.TickRequested() && view.tabs->DebugHoldsReorderGlide(),
              std::format("tab reorder glide ({}): during the drag the glide's fields stay, at rest", flow).c_str());
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
        view.Settle();
        Check(view.Model() == L"Bravo,Alpha,Charlie,Delta" && ! view.tabs->DebugHoldsReorderGlide(),
              std::format("tab reorder glide ({}): the drop commits the order and no glide state is left", flow).c_str());
    }
}

// ---- 2. A turn round keeps position and velocity ---------------------------------------------------------------------------
// Alpha passes Bravo, and five frames later passes it back: Bravo turns round from where it is drawn, with the velocity it has.
// Measured as the page transitions' TestRetargetKeepsPositionAndVelocity measures it: positions 16 ms apart on each side, the
// step in position at most 0.5 device pixel, the step in velocity within 1.5 times the sampling error.
inline void TestTabReorderGlideTurnsRoundWithoutAStep(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    const float home = view.Rest(1u);
    view.Move(view.Past(1u));
    for (size_t frame = 0u; frame < 3u; ++frame)
        view.Advance(16u);
    constexpr float kStepS = 0.016f;
    const float x0         = view.Drawn(1u);
    view.Advance(16u);
    const float x1 = view.Drawn(1u);
    view.Advance(16u);
    const float x2 = view.Drawn(1u);
    Check(x2 != home && x2 != view.Rest(1u), "tab reorder glide turn round: Bravo is moving when the slot turns back");
    view.Move(view.rest[0].left + (view.RightToLeft() ? -2.0f : 2.0f)); // back past Bravo's shown midpoint
    Check(view.Rest(1u) == home, "tab reorder glide turn round: the slot is back, Bravo's place at rest is its own again");
    const float y2 = view.Drawn(1u);
    view.Advance(16u);
    const float y3             = view.Drawn(1u);
    const float step           = std::fabs(y2 - x2) * view.dpi / 96.0f;
    const float velocityBefore = (x2 - x1) / kStepS;
    const float velocityAfter  = (y3 - y2) / kStepS;
    const float samplingError  = std::fabs(x2 - 2.0f * x1 + x0) / kStepS;
    const float velocityStep   = std::fabs(velocityAfter - velocityBefore);
    std::cout << "tab reorder glide turn round: Bravo at " << x0 << ", " << x1 << ", " << x2 << " | " << y2 << ", " << y3 << " DIP (position step " << step
              << " device pixels); velocity " << velocityBefore << " -> " << velocityAfter << " DIP/s (step " << velocityStep << ", sampling error "
              << samplingError << ")\n";
    Check(step <= 0.5f, "tab reorder glide turn round: the passed tab does not jump more than 0.5 device pixel");
    Check(velocityStep <= 1.5f * samplingError + 1.0e-3f, "tab reorder glide turn round: the passed tab's velocity is continuous");
    view.Settle();
    Check(view.Drawn(1u) == home && ! view.TickRequested(), "tab reorder glide turn round: Bravo lands back at its own place");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.rest[0].left + 2.0f), false, 0u));
}

// ---- 3. Several tabs in one move; a hidden tab skipped ----------------------------------------------------------------------
// Bravo hidden: one fast move of Alpha past Delta passes Charlie and Delta, which both glide (one spring.spatial start each);
// the hidden tab has no place and no start.
inline void TestTabReorderGlideSeveralTabsAndHiddenSkipped(GraphicsFixture& gpu)
{
    TabView view(gpu, 96.0f, false, false, 1u);
    view.Start(0u);
    std::vector<float> before;
    for (size_t index = 0u; index < 4u; ++index)
        before.push_back(view.Rest(index));
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    view.Move(view.Past(3u));
    DxUi::Detail::InstallMotionProbe(previous);
    // Two frames: the first advance after the view rested only sets its clock's baseline.
    view.Advance(16u);
    view.Advance(16u);
    size_t gliding = 0u;
    for (const size_t index : {2u, 3u})
    {
        const float drawn = view.Drawn(index);
        const float at    = view.Rest(index);
        gliding +=
            drawn != at && (drawn - before[index]) * (at - before[index]) > 0.0f && std::fabs(drawn - before[index]) < std::fabs(at - before[index]) ? 1u : 0u;
    }
    std::cout << "tab reorder glide several: " << gliding << " of 2 passed tabs between their places after one frame, " << probe.CountFor(*view.tabs)
              << " starts\n";
    Check(gliding == 2u && probe.CountFor(*view.tabs) == 2u, "tab reorder glide: a fast move passes several tabs and they all glide");
    const D2D1_RECT_F hidden = view.tabs->DebugGetDrawnTabRect(1u);
    Check(hidden.right <= hidden.left, "tab reorder glide: a hidden tab has no place and is not drawn");
    view.Settle();
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(3u)), false, 0u));
    view.Settle();
    Check(view.Model() == L"Bravo,Charlie,Delta,Alpha" && ! view.tabs->DebugHoldsReorderGlide(),
          "tab reorder glide: the drop lands Alpha past the hidden tab and no glide state is left");
}

// ---- 4. Reduced motion ------------------------------------------------------------------------------------------------------
// The slot change lands every tab at once: the passed tab is at its new place in the first frame, nothing asks a tick, and the
// drag holds no glide state (nothing was allocated for it).
inline void TestTabReorderGlideReducedMotionLandsAtOnce(GraphicsFixture& gpu)
{
    TabView view(gpu, 96.0f, false, true);
    view.Start(0u);
    view.Move(view.Past(1u));
    Check(view.Drawn(1u) == view.Rest(1u) && view.Rest(1u) != view.rest[1].left,
          "tab reorder glide reduced motion: the passed tab is at its new place at once");
    Check(! view.TickRequested() && ! view.tabs->DebugHoldsReorderGlide(), "tab reorder glide reduced motion: no tick is asked and no glide state is held");
    view.Advance(16u);
    Check(! view.TickRequested(), "tab reorder glide reduced motion: the first frame asks no tick");
    view.tabs->OnCaptureLost(view.Host());
    Check(view.Drawn(1u) == view.rest[1].left && ! view.TickRequested(), "tab reorder glide reduced motion: a cancel lands at once");
}

// ---- 5. The cost of a glide frame --------------------------------------------------------------------------------------------
// Per glide frame (its tick and its paint): 0 allocations (the allocation instrument of the Embedded suite, exact in every
// configuration: it replaces operator new), 0 header layout builds, 0 Measure and 0 Arrange calls, no geometry built; the frame
// repaints within the header band and never the page (no whole-region frame, no paint of the page's button). The slot changes
// themselves allocate nothing either: the drag's start sized the glide.
inline void TestTabReorderGlideFramesCostNothing(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    const uint64_t builds     = view.tabs->DebugGetHeaderLayoutBuildCount();
    const uint64_t geometries = view.tabs->DebugGetHeaderGeometryBuildCount();
    const bool counting       = std::exchange(countAllocations, true);
    const size_t before       = allocations;
    view.Move(view.Past(1u));
    view.Move(view.Past(2u));
    const size_t moveAllocations = allocations - before;
    countAllocations             = counting;
    const D2D1_RECT_F header     = D2D1::RectF(0.0f, 0.0f, 400.0f, view.rest[0].bottom + 8.0f);
    const auto headerPixels      = static_cast<uint64_t>(std::ceil(header.right * view.dpi / 96.0f) * std::ceil(header.bottom * view.dpi / 96.0f));
    size_t frames = 0u, allocating = 0u, frameAllocations = 0u, layouts = 0u, wholeFrames = 0u, overBand = 0u, pagePaints = 0u;
    size_t firstWhole = 0u, firstPagePaints = 0u;
    PagePaints page{view.deep, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PagePaints::Observe, &page);
    // The first frame is the slot changes' own (on this host it also carries the view's wake from idle, which marks the whole
    // view: reported, not counted as a glide frame); the others are the glide's.
    while ((frames == 0u || view.TickRequested()) && frames < 300u)
    {
        const DxUi::Detail::WorkCounterScope scope;
        const bool count   = std::exchange(countAllocations, true);
        const size_t start = allocations;
        view.Advance(16u);
        const size_t made                      = allocations - start;
        countAllocations                       = count;
        const DxUi::Detail::WorkCounters delta = scope.Delta();
        frameAllocations += made;
        allocating += made != 0u ? 1u : 0u;
        layouts += delta.layout.measureCacheHits + delta.layout.measureCacheMisses + delta.layout.arrangedChildren + delta.layout.intrinsicArrangements;
        if (frames == 0u)
        {
            firstWhole      = delta.frame.paintRegionFull != 0u ? 1u : 0u;
            firstPagePaints = std::exchange(page.paints, 0u);
        }
        else
        {
            wholeFrames += delta.frame.paintRegionFull != 0u ? 1u : 0u;
            overBand += delta.frame.pixelsPainted > headerPixels ? 1u : 0u;
        }
        ++frames;
    }
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    pagePaints = page.paints;
    std::cout << "tab reorder glide cost: two slot changes allocated " << moveAllocations << "; " << frames << " glide frames: " << frameAllocations
              << " allocations in " << allocating << " frames, " << layouts << " Measure or Arrange calls, "
              << view.tabs->DebugGetHeaderLayoutBuildCount() - builds << " header layout builds, " << view.tabs->DebugGetHeaderGeometryBuildCount() - geometries
              << " geometries, " << wholeFrames << " whole-region frames, " << overBand << " frames painting beyond the header band, " << pagePaints
              << " paints of the page's button; the slot changes' own frame: " << firstWhole << " whole-region, " << firstPagePaints << " page paints\n";
    Check(frames >= 4u, "tab reorder glide cost: the passed tabs glided over several frames");
    Check(moveAllocations == 0u && frameAllocations == 0u, "tab reorder glide cost: no slot change and no glide frame allocates");
    Check(layouts == 0u && view.tabs->DebugGetHeaderLayoutBuildCount() == builds, "tab reorder glide cost: no glide frame lays out, measures or arranges");
    Check(view.tabs->DebugGetHeaderGeometryBuildCount() == geometries, "tab reorder glide cost: no glide frame builds the tabs' geometry");
    Check(wholeFrames == 0u && overBand == 0u && pagePaints == 0u, "tab reorder glide cost: a glide frame repaints the header band at most, never the page");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(2u)), false, 0u));
}

// ---- 6. Region frames equal whole frames; the page does not change -----------------------------------------------------------
// At 96 and 144 DPI the same drag on two views, one painted by regions and one whole (fresh preparation, regions off): every
// frame of the glide is the same in both. The page under the strip (below the header band) keeps every pixel it had before the
// drag.
inline void TestTabReorderGlideRegionFramesMatchWholeFrames(GraphicsFixture& gpu)
{
    const auto whole = [](auto&& operation)
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        operation();
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
    };
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 144.0f})
    {
        TabView regions(gpu, dpi);
        std::optional<TabView> full;
        whole([&] { full.emplace(gpu, dpi); });
        regions.Start(0u);
        whole([&] { full->Start(0u); });
        const std::vector<uint8_t> pageBefore = regions.Pixels();
        // The page: every row below the header band (the selected tab's attach fill and the focus ring's reach included).
        const auto pageRow = static_cast<size_t>(std::ceil((regions.rest[0].bottom + 8.0f) * dpi / 96.0f));
        regions.Move(regions.Past(1u));
        whole([&] { full->Move(full->Past(1u)); });
        size_t frames = 0u, differing = 0u, pageChanged = 0u;
        bool moving = true;
        for (size_t step = 0u; step < 120u && (moving || step < 2u); ++step)
        {
            moving = regions.TickRequested();
            if (step == 0u)
                regions.Frame();
            else
                regions.Advance(16u);
            whole([&]
            {
                if (step == 0u)
                    full->Frame();
                else
                    full->Advance(16u);
            });
            const std::vector<uint8_t> a = regions.Pixels();
            const std::vector<uint8_t> b = full->Pixels();
            ++frames;
            if (a != b)
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: the region frame differs from the whole frame", dpi, step));
            }
            const size_t pageStart = pageRow * regions.width * 4u;
            if (pageStart < a.size() &&
                ! std::equal(a.begin() + static_cast<ptrdiff_t>(pageStart), a.end(), pageBefore.begin() + static_cast<ptrdiff_t>(pageStart)))
            {
                ++pageChanged;
                failures.push_back(std::format("{} DPI frame {}: a pixel of the page changed", dpi, step));
            }
        }
        std::cout << "tab reorder glide region frames (" << dpi << " DPI): " << frames << " frames compared, " << differing << " differ, " << pageChanged
                  << " change the page\n";
        if (frames < 6u)
            failures.push_back(std::format("{} DPI: the passed tab did not glide", dpi));
        static_cast<void>(regions.tabs->OnMouseUp(regions.Host(), regions.At(regions.Past(1u)), false, 0u));
        whole([&] { static_cast<void>(full->tabs->OnMouseUp(full->Host(), full->At(full->Past(1u)), false, 0u)); });
    }
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide region frames: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: region frames equal whole frames at 96 and 144 DPI, and no pixel of the page changes");
}

// ---- 7. Every end of the drag in the middle of a glide -------------------------------------------------------------------------
// Alpha passes Bravo and Charlie, and three frames later the drag ends:
// - the drop: the order commits (Bravo, Charlie, Alpha, Delta); the tabs still gliding go on from where they are drawn and land;
// - Escape and the capture lost: the order is unchanged and the passed tabs glide back from where they are drawn;
// - a tab removed, a DPI change, the control hidden: every tab is at its place at rest at once, no glide state;
// - the control destroyed: the frames that follow are safe and ask nothing.
// After each, once the glide (if any) has landed: no glide state, no tick asked, every tab drawn at its place at rest.
inline void TestTabReorderGlideEveryEndLeavesNothing(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    enum class After : uint8_t
    {
        Glides,
        GlidesBack,
        AtOnce,
        Destroyed,
    };
    const auto ends = [&](const char* what, After after, const wchar_t* order, auto&& end)
    {
        TabView view(gpu);
        view.Start(0u);
        view.Move(view.Past(2u));
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
        const bool gliding = view.Drawn(1u) != view.Rest(1u) && view.Drawn(2u) != view.Rest(2u);
        end(view);
        if (after == After::Destroyed)
        {
            for (size_t frame = 0u; frame < 3u; ++frame)
                view.Advance(16u);
            if (! gliding || view.TickRequested())
                failures.push_back(std::format("{}: {}", what, gliding ? "a tick is still asked after the control was destroyed" : "nothing glided before"));
            return;
        }
        // Right after the end: moving (a glide on or back) or at rest at once.
        bool movingAfter = false;
        for (size_t index = 0u; index < view.tabs->GetTabCount(); ++index)
            movingAfter = movingAfter || view.Drawn(index) != view.Rest(index);
        const bool heldAfter = view.tabs->DebugHoldsReorderGlide();
        const size_t frames  = view.Settle();
        bool atRest          = true;
        for (size_t index = 0u; index < view.tabs->GetTabCount(); ++index)
            atRest = atRest && view.Drawn(index) == view.Rest(index);
        const bool expectMoving = after == After::Glides || after == After::GlidesBack;
        if (! gliding)
            failures.push_back(std::format("{}: nothing glided before the end", what));
        if (movingAfter != expectMoving)
            failures.push_back(std::format("{}: the tabs {} right after the end", what, movingAfter ? "still glide" : "are at rest"));
        if (after == After::AtOnce && heldAfter)
            failures.push_back(std::format("{}: glide state is held right after the end", what));
        if (view.tabs->DebugHoldsReorderGlide() || view.TickRequested() || ! atRest || frames >= 300u)
            failures.push_back(std::format(
                "{}: after {} frames glide state {}, tick {}, at rest {}", what, frames, view.tabs->DebugHoldsReorderGlide(), view.TickRequested(), atRest));
        if (view.Model() != order)
            failures.push_back(std::format("{}: the order is not the one the specification gives", what));
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(2u)), false, 0u));
    };
    ends("the drop", After::Glides, L"Bravo,Charlie,Alpha,Delta", [](TabView& v) {
        static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(v.Past(2u)), false, 0u));
    });
    ends("Escape", After::GlidesBack, L"Alpha,Bravo,Charlie,Delta", [](TabView& v) { Check(v.tabs->OnKeyDown(v.Host(), VK_ESCAPE, 0u), "Escape is handled"); });
    ends("the capture lost", After::GlidesBack, L"Alpha,Bravo,Charlie,Delta", [](TabView& v) { v.tabs->OnCaptureLost(v.Host()); });
    ends("a tab removed", After::AtOnce, L"Alpha,Bravo,Charlie", [](TabView& v) { v.tabs->RemoveTab(3u); });
    ends("a DPI change",
         After::AtOnce,
         L"Alpha,Bravo,Charlie,Delta",
         [](TabView& v)
    {
        v.dpi    = 144.0f;
        v.width  = 600u;
        v.height = 180u;
        v.Frame();
    });
    ends("the control hidden", After::AtOnce, L"Alpha,Bravo,Charlie,Delta", [](TabView& v) { v.tabs->SetVisible(false); });
    ends("the control destroyed",
         After::Destroyed,
         L"",
         [](TabView& v)
    {
        auto* const root                     = static_cast<DxUi::Panel*>(v.Host().GetRoot());
        std::unique_ptr<DxUi::Control> taken = root->TakeChild(0u);
        v.tabs                               = nullptr;
        taken.reset();
    });
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide ends: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: every end of the drag in the middle of a glide leaves no state, no tick and the order the specification gives");
}

// ---- 8. Hit testing and UI Automation read the places at rest --------------------------------------------------------------------
// In the middle of a glide, UI Automation's tab rectangle is the tab's place at rest, not where it is drawn, and a pointer
// resting over the passed tab's drawn place does not flip the slot back.
inline void TestTabReorderGlideHitTestingReadsRest(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Advance(16u);
    view.Advance(16u);
    const D2D1_RECT_F rest  = view.tabs->DebugGetTabRect(1u);
    const D2D1_RECT_F drawn = view.tabs->DebugGetDrawnTabRect(1u);
    const D2D1_RECT_F uia   = DxUi::ControlModelQueryAccess::TabHeaderVisibleRect(*view.tabs, 1u);
    Check(drawn.left != rest.left, "tab reorder glide hit testing: Bravo is drawn away from its place at rest");
    Check(uia.left == rest.left && uia.right == rest.right, "tab reorder glide: UI Automation reads the passed tab at its place at rest");
    // The pointer over Bravo's drawn middle (still near its old place, under the dragged tab's old slot).
    view.Move((drawn.left + drawn.right) * 0.5f);
    Check(view.Rest(1u) == rest.left, "tab reorder glide: a pointer over a gliding tab's drawn place does not flip the slot back");
    view.Settle();
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
}

// ---- 9. The application acts inside a repaint or tick request -----------------------------------------------------------------
// An embedded host calls the application's requestPreparation at once from a direct call or a tick, and the application may
// destroy the TabControl there. Each cause that ends a reorder drag or lands its glide runs with a requestPreparation that does
// so; the view then goes on to rest. What it proves is seen under the sanitizer: no use after free.
struct TabDropper
{
    TabView* view = nullptr;
    bool armed    = false;
    bool dropped  = false;
    size_t skip   = 0u; // the requests to let pass first
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<TabDropper*>(context);
        if (! self.armed || ! self.view || ! self.view->tabs)
            return;
        if (self.skip > 0u)
        {
            --self.skip;
            return;
        }
        self.armed                           = false;
        self.view->tabs                      = nullptr;
        self.view->deep                      = nullptr;
        std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(self.view->Host().GetRoot())->TakeChild(0u);
        self.dropped                         = taken != nullptr;
    }
    [[nodiscard]] DxUi::EmbeddedCallbacks Callbacks() noexcept
    {
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &TabDropper::Request;
        callbacks.context            = this;
        return callbacks;
    }
};

// What the strip does when a cause arrives.
enum class StripState : uint8_t
{
    Gliding,       // a drag, its preview shown, the passed tabs moving
    Previewed,     // the same drag at rest: the view is idle, so the request for one tick alone wakes the application
    GlidingBack,   // no drag: the passed tabs glide back after Escape
    SelectionMove, // as GlidingBack, the selection indicator moving too
};
struct StripCause
{
    const char* what = "";
    void (*run)(TabView&);
    bool endsDragOnly = false; // does nothing without a drag
    bool glidesBack   = false; // the passed tabs glide back, or on to their places (the drop), instead of landing
};
inline constexpr std::pair<StripState, const char*> kStripStates[]{
    {StripState::Gliding, "gliding"},
    {StripState::Previewed, "a preview at rest"},
    {StripState::GlidingBack, "gliding back"},
    {StripState::SelectionMove, "gliding back, the selection moving"},
};
inline const StripCause kStripCauses[]{
    {"disabled", [](TabView& v) { v.tabs->SetEnabled(false); }},
    {"hidden", [](TabView& v) { v.tabs->SetVisible(false); }},
    {"a tab retitled", [](TabView& v) { v.tabs->SetTabTitle(1u, L"A longer title"); }},
    {"a tab made closable", [](TabView& v) { v.tabs->SetTabClosable(1u, true); }},
    {"a tab hidden", [](TabView& v) { v.tabs->SetTabVisible(2u, false); }},
    {"new bounds", [](TabView& v) { v.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 399.0f, 120.0f)); }},
    {"a tab added", [](TabView& v) { static_cast<void>(v.tabs->AddTab<DxUi::Panel>(L"Echo")); }},
    {"a tab removed", [](TabView& v) { v.tabs->RemoveTab(3u); }},
    {"the children cleared", [](TabView& v) { v.tabs->ClearChildren(); }},
    {"right to left", [](TabView& v) { v.tabs->SetFlowDirection(DxUi::FlowDirection::RightToLeft); }},
    {"compact", [](TabView& v) { v.tabs->SetDensity(DxUi::Density::Compact); }},
    {"reordering turned off", [](TabView& v) { v.tabs->SetTabReorderingEnabled(false); }, true, true},
    {"the capture lost", [](TabView& v) { v.tabs->OnCaptureLost(v.Host()); }, true, true},
    {"a right release, the left button up", [](TabView& v) { static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(v.Past(2u)), true, 0u)); }, true, true},
    {"a move after the application released the capture",
     [](TabView& v)
{
    v.Host().ReleaseMouseCapture();
    static_cast<void>(v.tabs->OnMouseMove(v.Host(), v.At(v.Past(2u)), 0u));
},
     true,
     true},
    {"the drop", [](TabView& v) { static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(v.Past(2u)), false, 0u)); }, true, true},
};

// Brings the strip to `state`, its last frame prepared: the next request is the cause's. Returns whether it is there.
inline bool BringStripTo(TabView& view, StripState state)
{
    view.Start(0u);
    view.Move(view.Past(2u));
    if (state == StripState::Previewed)
    {
        view.Settle();
        return ! view.TickRequested() && view.Rest(1u) != view.rest[1].left;
    }
    for (size_t frame = 0u; frame < 3u; ++frame)
        view.Advance(16u);
    if (state != StripState::Gliding)
        Check(view.tabs->OnKeyDown(view.Host(), VK_ESCAPE, 0u), "tab reorder glide causes: Escape is handled");
    if (state == StripState::SelectionMove)
        view.tabs->SetSelectedIndex(1u);
    view.Advance(16u);
    return view.Drawn(1u) != view.Rest(1u);
}

inline void TestTabReorderGlideCausesLetTheApplicationRetireTheTabs(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const auto& [state, stateName] : kStripStates)
    {
        const bool dragging = state == StripState::Gliding || state == StripState::Previewed;
        for (const StripCause& cause : kStripCauses)
        {
            if (cause.endsDragOnly && ! dragging)
                continue;
            std::cout << "tab reorder glide causes (" << stateName << "; " << cause.what << "): " << std::flush;
            TabDropper dropper;
            TabView view(gpu, 96.0f, false, false, SIZE_MAX, dropper.Callbacks());
            dropper.view     = &view;
            const bool there = BringStripTo(view, state);
            dropper.armed    = true;
            cause.run(view);
            dropper.armed = false;
            view.Frame();
            const size_t frames = view.Settle();
            std::cout << "retired " << dropper.dropped << ", the view settled after " << frames << " frames\n";
            if (! there || ! dropper.dropped || frames >= 300u)
                failures.push_back(std::format("{}; {}: the application did not retire the TabControl", stateName, cause.what));
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide causes: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: the application retires the TabControl inside the request of any cause and the view goes on");
}

// ---- 9b. The application changes the tabs in a request of a drop or of a move by key --------------------------------------------
// An embedded host calls the application's requestPreparation at once, inside the release that drops a dragged tab: a change of
// the tabs there ends the drag as it does at any other time, and nothing is dropped.
struct TabChanger
{
    TabView* view               = nullptr;
    void (*change)(TabChanger&) = nullptr; // run once, in the request after `skip` others
    size_t skip                 = 0u;
    size_t requests             = 0u; // every request while armed, those of the change included
    bool armed                  = false;
    bool changed                = false;
    std::unique_ptr<DxUi::Control> taken;
    std::vector<std::pair<size_t, size_t>> moves;
    std::wstring namedByCallback;        // the title at the final index the callback got
    DxUi::Detail::WorkCounterScope left; // the work since a change that took the control out of its host

    TabChanger()                             = default;
    TabChanger(const TabChanger&)            = delete;
    TabChanger& operator=(const TabChanger&) = delete;
    TabChanger(TabChanger&&)                 = delete;
    TabChanger& operator=(TabChanger&&)      = delete;
    ~TabChanger()                            = default;

    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<TabChanger*>(context);
        if (! self.armed)
            return;
        ++self.requests;
        if (self.changed || self.requests <= self.skip)
            return;
        self.changed = true;
        self.change(self);
    }
    [[nodiscard]] DxUi::EmbeddedCallbacks Callbacks() noexcept
    {
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.requestPreparation = &TabChanger::Request;
        callbacks.context            = this;
        return callbacks;
    }
    void Watch(TabView& scene)
    {
        view = &scene;
        scene.tabs->SetOnTabReordered([this](size_t from, size_t to)
        {
            moves.emplace_back(from, to);
            namedByCallback = view->tabs->GetTabTitle(to);
        });
    }
};

inline void TestTabReorderGlideDropActsOnTheDraggedTabOrOnNothing(GraphicsFixture& gpu)
{
    struct Case
    {
        const char* what = "";
        void (*change)(TabChanger&);
        std::wstring_view model;
    };
    static constexpr Case kCases[]{
        {"the dragged tab removed", [](TabChanger& c) { c.view->tabs->RemoveTab(0u); }, L"Bravo,Charlie,Delta"},
        {"another tab removed", [](TabChanger& c) { c.view->tabs->RemoveTab(3u); }, L"Alpha,Bravo,Charlie"},
        {"reordering turned off", [](TabChanger& c) { c.view->tabs->SetTabReorderingEnabled(false); }, L"Alpha,Bravo,Charlie,Delta"},
        {"the control taken out of its host",
         [](TabChanger& c) { c.taken = static_cast<DxUi::Panel*>(c.view->Host().GetRoot())->TakeChild(0u); },
         L"Alpha,Bravo,Charlie,Delta"},
    };
    std::string failed;
    for (const Case& at : kCases)
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        changer.change   = at.change;
        const bool there = BringStripTo(view, StripState::Previewed);
        changer.armed    = true;
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(2u)), false, 0u));
        changer.armed = false;
        std::wcout << L"tab reorder drop (" << at.what << L"): changed " << changer.changed << L", tabs " << view.Model() << L", callbacks "
                   << changer.moves.size() << L'\n';
        if (! there || ! changer.changed || ! changer.moves.empty() || view.Model() != at.model)
            failed.append(failed.empty() ? "" : "; ").append(at.what);
        view.Frame();
        if (view.Settle() >= 300u || (! changer.taken && view.tabs->DebugHoldsReorderGlide()))
            failed.append(failed.empty() ? "" : "; ").append(at.what).append(" (not at rest)");
        // The strip shows the model's order again.
        for (size_t index = 1u; index < view.tabs->GetTabCount(); ++index)
            if (view.Rest(index) <= view.Rest(index - 1u))
                failed.append(failed.empty() ? "" : "; ").append(at.what).append(" (the preview stays)");
    }
    if (! failed.empty())
        std::cerr << "  tab reorder drop: " << failed << '\n';
    Check(failed.empty(), "tab reorder glide: a drop acts on the dragged tab or on nothing");
}

// The close button's press on an embedded host: the tab held goes, and the release over the tab that took its place closes nothing.
inline void TestTabReorderGlideReleaseClosesOnlyThePressedTab(GraphicsFixture& gpu)
{
    for (const bool closeButton : {true, false})
    {
        TabView view(gpu);
        std::wstring closed;
        for (size_t index = 0u; index < 4u; ++index)
        {
            view.tabs->SetTabTitle(index, std::format(L"Tab {}", index + 1u)); // one width
            view.tabs->SetTabClosable(index, true);
        }
        view.tabs->SetTabReorderingEnabled(false);
        view.tabs->SetSelectedIndex(2u);
        view.tabs->SetOnTabCloseRequested([&](size_t index)
        {
            closed = view.tabs->GetTabTitle(index);
            return false;
        });
        view.Frame();
        view.Settle();
        const D2D1_RECT_F at     = closeButton ? view.tabs->DebugGetCloseButtonRect(2u) : view.tabs->DebugGetTabRect(2u);
        const D2D1_POINT_2F over = D2D1::Point2F((at.left + at.right) * 0.5f, (at.top + at.bottom) * 0.5f);
        Check(view.tabs->OnMouseDown(view.Host(), over, false, 0u), "tab release: a press");
        view.tabs->RemoveTab(2u);
        if (! closeButton)
            view.tabs->SetSelectedIndex(0u);
        view.Advance(16u);
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), over, false, 0u));
        Check(closed.empty() && view.Model() == L"Tab 1,Tab 2,Tab 4" && view.tabs->GetSelectedIndex() == (closeButton ? 2u : 0u),
              "tab reorder glide: a release closes or selects only the tab that was pressed");
    }
}

// The index SetOnTabReordered gets is the moved tab's when it is called: the application removes a tab before it in each of the
// requests of a drop and of a move by key, one after the other.
inline void TestTabReorderGlideCallbackNamesTheMovedTab(GraphicsFixture& gpu)
{
    std::string failed;
    for (const bool byKey : {false, true})
    {
        size_t reached = 0u;
        for (size_t skip = 0u; skip < 12u; ++skip)
        {
            TabChanger changer;
            TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
            changer.Watch(view);
            changer.skip   = skip;
            changer.change = [](TabChanger& c) { c.view->tabs->RemoveTab(0u); };
            // Bravo moves to the end, or one place on.
            view.tabs->SetSelectedIndex(1u);
            view.Frame();
            view.Settle();
            if (! byKey)
            {
                view.Start(1u);
                view.Move(view.Past(3u));
                view.Settle();
            }
            changer.armed = true;
            if (byKey)
                static_cast<void>(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, MK_CONTROL | MK_SHIFT));
            else
                static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(3u)), false, 0u));
            changer.armed = false;
            if (! changer.changed)
                break;
            ++reached;
            std::wcout << L"tab reorder callback (" << (byKey ? L"key" : L"drop") << L", request " << skip + 1u << L"): tabs " << view.Model()
                       << L", callbacks " << changer.moves.size() << L", names '" << changer.namedByCallback << L"'\n";
            // A drop's requests come before the order changes: the removal ends the drag, and nothing is dropped. A move by key
            // goes on, and is told once.
            if (byKey ? changer.moves.size() != 1u || changer.namedByCallback != L"Bravo" : ! changer.moves.empty())
                failed.append(failed.empty() ? "" : "; ").append(std::format("{} request {}", byKey ? "key" : "drop", skip + 1u));
            view.Frame();
            view.Settle();
        }
        if (reached == 0u)
            failed.append(failed.empty() ? "" : "; ").append(byKey ? "no request of a key move" : "no request of a drop");
    }
    if (! failed.empty())
        std::cerr << "  tab reorder callback: " << failed << '\n';
    Check(failed.empty(), "tab reorder glide: the callback's final index is the moved tab's");
}

// The application takes the control out of its host in the first request of a lost capture's glide back, or in the focus callback
// of a press on a close button: that host is asked nothing more (the second a guard).
inline void TestTabReorderGlideAsksNothingOfAHostTheControlLeft(GraphicsFixture& gpu)
{
    const auto leave = [](TabChanger& c)
    {
        c.taken = static_cast<DxUi::Panel*>(c.view->Host().GetRoot())->TakeChild(0u);
        c.left.Restart(); // the repaints asked once the control left
    };
    std::string failed;
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        changer.change   = leave;
        const bool there = BringStripTo(view, StripState::Previewed);
        changer.armed    = true;
        view.tabs->OnCaptureLost(view.Host());
        const uint64_t repaints = changer.left.Delta().frame.invalidations;
        changer.armed           = false;
        std::cout << "tab reorder host left (a lost capture): left " << changer.changed << ", then " << repaints << " repaints\n";
        if (! there || ! changer.changed || repaints != 0u)
            failed = "a lost capture";
    }
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        view.tabs->SetTabClosable(0u, true);
        view.tabs->SetSelectedIndex(0u);
        view.Frame();
        view.Settle();
        view.Host().SetOnFocusChanged([&](DxUi::Control*)
        {
            changer.armed   = true;
            changer.changed = true;
            leave(changer);
        });
        const D2D1_RECT_F at = view.tabs->DebugGetCloseButtonRect(0u);
        static_cast<void>(view.tabs->OnMouseDown(view.Host(), D2D1::Point2F((at.left + at.right) * 0.5f, (at.top + at.bottom) * 0.5f), false, 0u));
        const uint64_t repaints = changer.left.Delta().frame.invalidations;
        changer.armed           = false;
        view.Host().SetOnFocusChanged({});
        std::cout << "tab reorder host left (a close button's focus): left " << changer.changed << ", then " << repaints << " repaints\n";
        if (! changer.changed || repaints != 0u)
            failed.append(failed.empty() ? "" : "; ").append("a close button's focus");
    }
    if (! failed.empty())
        std::cerr << "  tab reorder host left: " << failed << '\n';
    Check(failed.empty(), "tab reorder glide: a host the control left is asked nothing more");
}

// The application makes the pressed tab unreachable in the focus callback of a press on its close button, and reachable again before
// the release. An embedded host drops the capture of such a control without a word to it: the press ends there all the same, and the
// release over the close button closes nothing.
inline void TestTabReorderGlideClosePressEndsWhenItsFocusCallbackHidesTheTab(GraphicsFixture& gpu)
{
    struct Case
    {
        const char* what = "";
        void (*change)(TabView&, DxUi::WindowHost&);
        void (*undo)(TabView&);
    };
    static constexpr Case kCases[]{
        {"the control disabled", [](TabView& v, DxUi::WindowHost&) { v.tabs->SetEnabled(false); }, [](TabView& v) { v.tabs->SetEnabled(true); }},
        {"the control hidden", [](TabView& v, DxUi::WindowHost&) { v.tabs->SetVisible(false); }, [](TabView& v) { v.tabs->SetVisible(true); }},
        {"its parent disabled",
         [](TabView& v, DxUi::WindowHost&) { v.Host().GetRoot()->SetEnabled(false); },
         [](TabView& v) { v.Host().GetRoot()->SetEnabled(true); }},
        {"the pressed tab hidden",
         [](TabView& v, DxUi::WindowHost&) { v.tabs->SetTabVisible(0u, false); },
         [](TabView& v)
    {
        v.tabs->SetTabVisible(0u, true);
        v.tabs->SetSelectedIndex(0u);
    }},
        {"the control moved to another host",
         [](TabView& v, DxUi::WindowHost& other) { other.SetRoot(static_cast<DxUi::Panel*>(v.Host().GetRoot())->TakeChild(0u)); },
         nullptr},
    };
    std::string failed;
    for (const Case& at : kCases)
    {
        TabView view(gpu);
        DxUi::WindowHost other;
        view.tabs->SetTabClosable(0u, true);
        view.tabs->SetSelectedIndex(0u);
        view.Frame();
        view.Settle();
        size_t closed = 0u;
        bool changed  = false;
        view.tabs->SetOnTabClosed([&](size_t) { ++closed; });
        view.Host().SetOnFocusChanged([&](DxUi::Control*)
        {
            if (! std::exchange(changed, true))
                at.change(view, other);
        });
        const auto button = [&]
        {
            const D2D1_RECT_F rect = view.tabs->DebugGetCloseButtonRect(0u);
            return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
        };
        const D2D1_POINT_2F down = button();
        static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Down, down.x, down.y}));
        view.Host().SetOnFocusChanged({});
        if (at.undo)
        {
            at.undo(view);
            view.Frame();
            const D2D1_POINT_2F up = button();
            static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Up, up.x, up.y}));
        }
        else
        {
            static_cast<void>(view.tabs->OnMouseUp(other, button(), false, 0u));
        }
        if (! changed || closed != 0u)
            failed.append(failed.empty() ? "" : "; ").append(at.what);
        other.SetRoot({});
    }
    if (! failed.empty())
        std::cerr << "  tab close press, its focus callback: " << failed << '\n';
    Check(failed.empty(), "tab reorder glide: a close-button press ends when its focus callback makes the tab unreachable");
}

// The first request a drop, a drag's move or a press's selection makes of the host runs the application, which disables the parent,
// destroys the TabControl or moves it to another host: nothing drops, and a control that is gone or a host it left is left alone. The move is seen
// under the sanitizer; the selection is a guard (a host refuses its focus to a control that left it).
inline void TestTabReorderGlideReadsTheControlAgainAfterEachRequest(GraphicsFixture& gpu)
{
    std::string failed;
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        const bool there = BringStripTo(view, StripState::Previewed);
        changer.change   = [](TabChanger& c) { c.view->Host().GetRoot()->SetEnabled(false); };
        changer.armed    = true;
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
        changer.armed = false;
        std::cout << "tab reorder requests (a drop): there " << there << ", changed " << changer.changed << ", moves " << changer.moves.size() << '\n';
        if (! there || ! changer.changed || ! changer.moves.empty() || view.tabs->GetTabTitle(0u) != L"Alpha")
            failed = "a drop";
    }
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        const bool there         = BringStripTo(view, StripState::Previewed);
        const D2D1_POINT_2F back = view.At(view.rest[0].left + 4.0f); // the slot goes back to the first place
        changer.change           = [](TabChanger& c) { static_cast<DxUi::Panel*>(c.view->Host().GetRoot())->TakeChild(0u).reset(); };
        changer.armed            = true;
        static_cast<void>(view.tabs->OnMouseMove(view.Host(), back, MK_LBUTTON));
        changer.armed = false;
        std::cout << "tab reorder requests (a move): there " << there << ", retired " << changer.changed << '\n';
        if (! there || ! changer.changed)
            failed.append(failed.empty() ? "" : "; ").append("a move");
    }
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        view.Frame();
        view.Settle();
        size_t focusChanges = 0u;
        view.Host().SetOnFocusChanged([&](DxUi::Control*) { ++focusChanges; });
        const D2D1_RECT_F at = view.tabs->DebugGetTabRect(2u);
        changer.change       = [](TabChanger& c) { c.taken = static_cast<DxUi::Panel*>(c.view->Host().GetRoot())->TakeChild(0u); };
        changer.armed        = true;
        static_cast<void>(view.tabs->OnMouseDown(view.Host(), D2D1::Point2F(at.left + 12.0f, (at.top + at.bottom) * 0.5f), false, 0u));
        changer.armed = false;
        view.Host().SetOnFocusChanged({});
        std::cout << "tab reorder requests (a selection): left " << changer.changed << ", focus changes " << focusChanges << '\n';
        if (! changer.changed || focusChanges != 0u)
            failed.append(failed.empty() ? "" : "; ").append("a selection");
    }
    if (! failed.empty())
        std::cerr << "  tab reorder requests: " << failed << '\n';
    Check(failed.empty(), "tab reorder glide: the control and its host are read again after each request");
}

// A right button's release in mid-glide leaves the drag's picture and its glide as they are: the frame after it is the frame of a
// twin that never saw it, and the left release drops once.
inline void TestTabReorderGlideRightReleaseLeavesTheGlide(GraphicsFixture& gpu)
{
    const auto run = [&](bool rightClick)
    {
        TabView view(gpu);
        size_t moves = 0u;
        view.tabs->SetOnTabReordered([&](size_t, size_t) { ++moves; });
        Check(BringStripTo(view, StripState::Gliding), "tab reorder glide: a tab glides in the drag");
        const float drawn = view.Drawn(1u);
        if (rightClick)
        {
            Check(! view.tabs->OnMouseDown(view.Host(), view.At(view.Past(2u)), true, MK_LBUTTON | MK_RBUTTON) &&
                      ! view.tabs->OnMouseUp(view.Host(), view.At(view.Past(2u)), true, MK_LBUTTON),
                  "tab reorder glide: a right click during a drag is not the TabControl's");
        }
        Check(view.Drawn(1u) == drawn && view.Rest(1u) < view.rest[1].left && moves == 0u, "tab reorder glide: a right release leaves the glide where it was");
        view.Advance(16u);
        std::vector<std::vector<uint8_t>> frames;
        frames.push_back(view.Pixels());
        view.Settle();
        frames.push_back(view.Pixels());
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(2u)), false, 0u));
        Check(moves == 1u && view.Model() == L"Bravo,Charlie,Alpha,Delta", "tab reorder glide: the left release drops once");
        view.Frame();
        view.Settle();
        frames.push_back(view.Pixels());
        return frames;
    };
    Check(run(true) == run(false), "tab reorder glide: a right click during a drag changes no pixel");
}

// The same causes with an application that keeps the TabControl: a landing asks no repaint itself, so the cause's own must cover
// the whole control. The last case has no cause that repaints: reordering turned off under reduced motion with the slot back
// home, where nothing but the landing changes the picture.
inline void TestTabReorderGlideCausesRepaintTheWholeControl(GraphicsFixture& gpu)
{
    constexpr uint64_t kControlPixels = 399u * 120u;
    std::vector<std::string> failures;
    const auto judge = [&](TabView& view, const char* stateName, const char* what, bool there, bool landed)
    {
        const DxUi::Detail::WorkCounterScope scope;
        view.Frame();
        const DxUi::Detail::WorkCounters delta = scope.Delta();
        const bool whole                       = delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted >= kControlPixels;
        std::cout << "tab reorder glide causes (" << stateName << "; " << what << ", the TabControl kept): landed " << landed << ", the next frame paints "
                  << delta.frame.pixelsPainted << " pixels (the control " << kControlPixels << "), whole view " << delta.frame.paintRegionFull << '\n';
        const size_t frames = view.Settle();
        if (! there || ! landed || ! whole || frames >= 300u || view.tabs->DebugHoldsReorderGlide())
            failures.push_back(std::format("{}; {}: the cause did not land the glide and repaint the whole control", stateName, what));
    };
    for (const auto& [state, stateName] : kStripStates)
    {
        const bool dragging = state == StripState::Gliding || state == StripState::Previewed;
        for (const StripCause& cause : kStripCauses)
        {
            if (cause.endsDragOnly && ! dragging)
                continue;
            TabView view(gpu);
            const bool there = BringStripTo(view, state);
            cause.run(view);
            judge(view, stateName, cause.what, there, cause.glidesBack || ! view.tabs->DebugHoldsReorderGlide());
        }
    }
    {
        TabView view(gpu);
        view.Start(0u);
        view.Move(view.Past(1u));
        for (size_t frame = 0u; frame < 4u; ++frame)
            view.Advance(16u);
        view.Move(view.rest[0].left + 2.0f);
        view.SetReducedMotion(true);
        view.Frame();
        const bool there = view.Drawn(1u) != view.Rest(1u) && view.Rest(1u) == view.rest[1].left;
        view.tabs->SetTabReorderingEnabled(false);
        judge(view, "the slot back home", "reordering turned off under reduced motion", there, ! view.tabs->DebugHoldsReorderGlide());
    }
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide causes: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: every cause that lands the glide repaints the whole control");
}

// ---- 10. The application destroys the TabControl in a frame of a drag's auto-scroll ---------------------------------------------
// Fourteen tabs, a drag held at the strip's end: each tick scrolls the strip and repaints it, and now and then moves the slot.
// The application destroys the TabControl in the request of the first, second, ... tick that scrolls (the tick before them only
// starts the scroll's clock).
inline void TestTabReorderAutoScrollLetsTheApplicationRetireTheTabs(GraphicsFixture& gpu)
{
    size_t retired = 0u, scrolled = 0u;
    constexpr size_t kTicks = 6u;
    for (size_t tick = 0u; tick < kTicks; ++tick)
    {
        TabDropper dropper;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, dropper.Callbacks());
        dropper.view = &view;
        for (size_t index = 0u; index < 10u; ++index)
            static_cast<void>(view.tabs->AddTab<DxUi::Panel>(L"Another tab"));
        view.Frame();
        view.Settle();
        view.Start(0u);
        view.Move(395.0f);
        view.Frame();
        // Two ticks: the view's clock baseline after its rest, and the scroll's.
        for (size_t before = 0u; before < 2u + tick; ++before)
            view.Advance(16u);
        scrolled += view.tabs->DebugGetHeaderScrollOffsetDip() > 0.0f ? 1u : 0u;
        dropper.armed = true;
        static_cast<void>(view.view.AdvanceAnimation(view.clockMs += 16u));
        dropper.armed = false;
        retired += dropper.dropped ? 1u : 0u;
        view.Frame();
        view.Settle();
    }
    std::cout << "tab reorder auto-scroll: the TabControl retired in " << retired << " of " << kTicks << " ticks; " << scrolled
              << " began with the strip scrolled\n";
    Check(retired == kTicks && scrolled >= kTicks - 1u, "tab reorder auto-scroll: the application retires the TabControl inside a scrolling tick");
}

// ---- 11. A move by key (Ctrl+Shift+Left and Right) ------------------------------------------------------------------------------
// Alpha, selected, moves past Bravo by key: both glide from where they stood, the selected chrome with its tab; under either
// form of reduced motion both are at their places at once and no tick is asked.
inline void TestTabReorderGlideKeyMoveGlidesAndLands(GraphicsFixture& gpu)
{
    constexpr UINT kKeys = MK_CONTROL | MK_SHIFT;
    TabView view(gpu);
    Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kKeys), "tab reorder glide key move: the chord is handled");
    const float bravoEnd = view.Rest(0u);
    const float alphaEnd = view.Rest(1u);
    Check(view.tabs->GetTabTitle(0u) == L"Bravo" && view.Drawn(0u) == view.rest[1].left && view.Drawn(1u) == view.rest[0].left && alphaEnd != view.rest[0].left,
          "tab reorder glide key move: both tabs are drawn where they stood");
    Check(view.tabs->DebugGetSelectionIndicatorRect().left == view.Drawn(1u), "tab reorder glide key move: the selected chrome is with its tab");
    view.Advance(16u);
    view.Advance(32u);
    Check(view.Drawn(1u) > view.rest[0].left && view.Drawn(1u) < alphaEnd && view.Drawn(0u) > bravoEnd && view.Drawn(0u) < view.rest[1].left,
          "tab reorder glide key move: both glide");
    Check(std::abs(view.tabs->DebugGetSelectionIndicatorRect().left - view.Drawn(1u)) <= 0.5f, "tab reorder glide key move: the chrome glides with its tab");
    // A second press in flight goes on from where the tabs are drawn.
    const float passed = view.Drawn(0u);
    Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kKeys) && view.tabs->GetTabTitle(2u) == L"Alpha" && std::abs(view.Drawn(0u) - passed) <= 0.01f,
          "tab reorder glide key move: a press during the glide steps no tab");
    Check(view.Settle() < 300u && view.Drawn(0u) == view.Rest(0u) && view.Drawn(2u) == view.Rest(2u) && ! view.tabs->DebugHoldsReorderGlide(),
          "tab reorder glide key move: every tab lands and the glide state goes");

    for (const DxUi::MotionMode form : {DxUi::MotionMode::Remove, DxUi::MotionMode::Reduce})
    {
        TabView reduced(gpu);
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = true;
        theme.reducedMotionForm  = form;
        reduced.Host().SetTheme(theme);
        reduced.Frame();
        reduced.Settle();
        Check(reduced.tabs->OnKeyDown(reduced.Host(), VK_RIGHT, kKeys) && reduced.Drawn(0u) == reduced.Rest(0u) && reduced.Drawn(1u) == reduced.Rest(1u) &&
                  reduced.tabs->GetTabTitle(1u) == L"Alpha" && ! reduced.tabs->DebugHoldsReorderGlide() && ! reduced.TickRequested(),
              "tab reorder glide key move reduced motion: at once, no tick asked");
    }
}

// The application destroys the TabControl inside a request a move by key makes. A move makes several (the repaint the selection's
// landing asks inside ReorderTab, the layout's, the glide's first frame, the drop's own repaint), but the embedded host calls the
// application at the first one only, until a frame is prepared: the TabControl goes inside the landing's request. The second case
// lets that one pass and shows that no other reaches the application, so the lifetime check after the glide's request is a guard no
// test here reaches.
inline void TestTabReorderGlideKeyMoveLetsTheApplicationRetireTheTabs(GraphicsFixture& gpu)
{
    size_t retired = 0u;
    for (size_t skip = 0u; skip < 2u; ++skip)
    {
        TabDropper dropper;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, dropper.Callbacks());
        dropper.view = &view;
        dropper.skip = skip;
        size_t calls = 0u;
        view.tabs->SetOnTabReordered([&](size_t, size_t) { ++calls; });
        DxUi::TabControl* const tabs = view.tabs;
        dropper.armed                = true;
        const bool handled           = tabs->OnKeyDown(view.Host(), VK_RIGHT, MK_CONTROL | MK_SHIFT);
        dropper.armed                = false;
        view.Frame();
        std::cout << "tab reorder glide key move: request " << skip + 1u << (dropper.dropped ? " retired the TabControl" : " is not made") << '\n';
        Check(handled && calls == (dropper.dropped ? 0u : 1u) && view.Settle() < 300u,
              "tab reorder glide key move: the application retires the TabControl inside a request of the move and the view goes on");
        retired += dropper.dropped ? 1u : 0u;
    }
    Check(retired == 1u, "tab reorder glide key move: the first request of the move alone reaches the application");
}

// ---- 12. The selected chrome goes with its tab ---------------------------------------------------------------------------------
inline constexpr UINT kTabMoveKeys = MK_CONTROL | MK_SHIFT;

// Runs `operation` with fresh preparation and paint regions off: whole frames, to compare region frames with.
template <typename Operation> void PaintedWhole(Operation&& operation)
{
    const bool regions = DxUi::Detail::PaintRegionsEnabled();
    DxUi::Detail::SetFreshPreparationForTest(true);
    DxUi::Detail::SetPaintRegionsEnabledForTest(false);
    operation();
    DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
    DxUi::Detail::SetFreshPreparationForTest(false);
}

// A plain arrow during a key move's glide: the chrome starts for the other tab from where it is drawn (between the two tabs' drawn
// places, not their places at rest), and lands on the tab selected.
inline void TestTabReorderGlideChromeKeepsItsPlaceWhenTheSelectionMoves(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
    {
        TabView view(gpu, 96.0f, rtl);
        const UINT later = rtl ? VK_LEFT : VK_RIGHT;
        const UINT back  = rtl ? VK_RIGHT : VK_LEFT;
        Check(view.tabs->OnKeyDown(view.Host(), later, kTabMoveKeys), "tab reorder glide chrome: the chord moves Alpha");
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
        const float left   = view.Rest(1u) - view.Drawn(1u);
        const float before = view.tabs->DebugGetSelectionIndicatorRect().left;
        Check(std::fabs(left) > 5.0f && std::fabs(before - view.Drawn(1u)) <= 0.01f, "tab reorder glide chrome: in mid-glide the chrome is with its tab");
        Check(view.tabs->OnKeyDown(view.Host(), back, 0u) && view.tabs->GetSelectedIndex() == 0u, "tab reorder glide chrome: a plain arrow selects Bravo");
        const float after = view.tabs->DebugGetSelectionIndicatorRect().left;
        std::cout << "tab reorder glide chrome (" << (rtl ? "right to left" : "left to right") << "): drawn at " << before << " before the selection changes, "
                  << after << " after; " << std::fabs(left) << " DIP of the glide were left\n";
        Check(std::fabs(after - before) <= 0.01f, "tab reorder glide chrome: a selection change in mid-glide does not move the chrome");
        Check(view.Settle() < 300u && view.tabs->DebugGetSelectionIndicatorRect().left == view.Rest(0u) && ! view.tabs->DebugHoldsReorderGlide(),
              "tab reorder glide chrome: it lands on the tab selected");
    }
}

// The pixels of the rectangle (DIPs; whole device pixels at the view's DPI).
[[nodiscard]] inline std::vector<uint8_t> Crop(
    const TabView& view, const std::vector<uint8_t>& pixels, float leftDip, float topDip, float rightDip, float bottomDip)
{
    const float scale = view.dpi / 96.0f;
    const auto px     = [scale](float dip, UINT limit) { return static_cast<size_t>(std::clamp(std::lround(dip * scale), 0l, static_cast<long>(limit))); };
    const size_t left = px(leftDip, view.width), right = px(rightDip, view.width);
    std::vector<uint8_t> crop;
    for (size_t row = px(topDip, view.height); row < px(bottomDip, view.height); ++row)
        crop.insert(crop.end(),
                    pixels.begin() + static_cast<ptrdiff_t>((row * view.width + left) * 4u),
                    pixels.begin() + static_cast<ptrdiff_t>((row * view.width + right) * 4u));
    return crop;
}

// In either direction the moved tab passes over its neighbour: in every frame of the glide its card holds its own title alone, the
// same pixels as once it has landed.
inline void TestTabReorderGlideKeyMovePaintsTheSelectedTabLast(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 144.0f})
        for (const bool later : {true, false})
        {
            TabView view(gpu, dpi);
            view.tabs->SetSelectedIndex(1u);
            view.Settle();
            const size_t to = later ? 2u : 0u;
            Check(view.tabs->OnKeyDown(view.Host(), later ? VK_RIGHT : VK_LEFT, kTabMoveKeys) && view.tabs->GetSelectedIndex() == to,
                  "tab reorder glide paint order: the chord moves Bravo");
            // The card without its rounded corners and its border.
            const auto card = [&]
            {
                const float scale    = dpi / 96.0f;
                const D2D1_RECT_F at = view.tabs->DebugGetTabRect(to);
                const float offset   = std::round((view.Drawn(to) - view.Rest(to)) * scale) / scale;
                return Crop(view, view.Pixels(), at.left + offset + 10.0f, at.top + 2.0f, at.right + offset - 10.0f, at.bottom - 2.0f);
            };
            std::vector<std::vector<uint8_t>> frames;
            view.Frame();
            for (size_t frame = 0u; frame < 300u && view.TickRequested(); ++frame)
            {
                frames.push_back(card());
                view.Advance(16u);
            }
            const std::vector<uint8_t> landed = card();
            const auto differing              = std::count_if(frames.begin(), frames.end(), [&](const std::vector<uint8_t>& frame) { return frame != landed; });
            std::cout << "tab reorder glide paint order (" << dpi << " DPI, toward the " << (later ? "end" : "start") << "): " << frames.size() << " frames, "
                      << differing << " with something else over the moved tab\n";
            if (frames.size() < 6u || differing != 0)
                failures.push_back(std::format("{} DPI toward the {}: {} of {} frames", dpi, later ? "end" : "start", differing, frames.size()));
        }
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide paint order: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: a tab moved by key passes over its neighbour, whatever the direction");
}

// A move by key in two views, one painted by regions and one whole, at 96 and 144 DPI: the same pixels at each tick, a plain arrow
// in mid-glide included. In mid-glide the card and the focus ring are painted where the tab glides: a point only the gliding card
// covers has the card's colour and one only the card at rest would cover has not; the strip's background shows beside the place at
// rest, where a ring left there would be, and not beside the gliding card.
inline void TestTabReorderGlideKeyMoveRegionFramesMatchWholeFrames(GraphicsFixture& gpu)
{
    struct Scenario
    {
        const char* what = "";
        size_t selected  = 0u;
        bool later       = true;
        bool rtl         = false;
        bool arrow       = false; // a plain arrow back at the fourth frame
    };
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 144.0f})
        for (const Scenario& scenario : {Scenario{"toward the end", 0u, true},
                                         Scenario{"toward the start", 1u, false},
                                         Scenario{"right to left", 0u, true, true},
                                         Scenario{"a plain arrow in mid-glide", 0u, true, false, true}})
        {
            TabView regions(gpu, dpi, scenario.rtl);
            std::optional<TabView> full;
            PaintedWhole([&] { full.emplace(gpu, dpi, scenario.rtl); });
            const auto key = [&](TabView& view, bool later, UINT modifiers)
            {
                // Through the view: the keyboard cue shows, so the focus ring is in the frames.
                static_cast<void>(view.view.DispatchKey((later != scenario.rtl) ? VK_RIGHT : VK_LEFT, true, modifiers));
            };
            const auto both = [&](auto&& operation)
            {
                operation(regions);
                PaintedWhole([&] { operation(*full); });
            };
            both([&](TabView& view)
            {
                view.Host().SetFocusControl(view.tabs);
                view.tabs->SetSelectedIndex(scenario.selected);
                view.Settle();
                key(view, scenario.later, kTabMoveKeys);
            });
            const size_t to        = scenario.later ? scenario.selected + 1u : scenario.selected - 1u;
            const float scale      = dpi / 96.0f;
            const std::string name = std::format("{} DPI, {}", dpi, scenario.what);
            size_t frames = 0u, differing = 0u, sampled = 0u;
            bool moving = true;
            for (size_t step = 0u; step < 200u && (moving || step < 2u); ++step)
            {
                moving = regions.TickRequested();
                if (scenario.arrow && step == 4u)
                    both([&](TabView& view) { key(view, ! scenario.later, 0u); });
                both([&](TabView& view)
                {
                    if (step == 0u)
                        view.Frame();
                    else
                        view.Advance(16u);
                });
                const std::vector<uint8_t> pixels = regions.Pixels();
                ++frames;
                if (pixels != full->Pixels())
                {
                    ++differing;
                    failures.push_back(std::format("{}: frame {} painted by regions differs from the whole frame", name, step));
                }
                // The place the card is painted at, read 3 DIP under the tab's top, above the titles.
                const D2D1_RECT_F rest = regions.tabs->DebugGetTabRect(to);
                const float offset     = regions.Drawn(to) - rest.left;
                if (scenario.arrow || std::fabs(offset) < 24.0f)
                    continue;
                const auto at = [&](float x, float y)
                {
                    const auto column = static_cast<size_t>(std::lround(x * scale));
                    const auto row    = static_cast<size_t>(std::lround(y * scale));
                    const size_t byte = (row * regions.width + column) * 4u;
                    return std::array<uint8_t, 3u>{pixels[byte], pixels[byte + 1u], pixels[byte + 2u]};
                };
                const auto color = [](const D2D1_COLOR_F& value)
                {
                    const auto channel = [](float part) { return static_cast<uint8_t>(std::lround(part * 255.0f)); };
                    return std::array<uint8_t, 3u>{channel(value.b), channel(value.g), channel(value.r)};
                };
                const auto cardColor  = color(regions.Host().GetTheme().cardBackground);
                const auto background = color(regions.Host().GetTheme().windowBackground);
                const float top       = rest.top + 3.0f;
                const float middle    = (rest.top + rest.bottom) * 0.5f;
                const bool lefter     = offset < 0.0f;
                const float onlyGlide = lefter ? rest.left + offset + 12.0f : rest.right + offset - 12.0f;
                const float onlyRest  = lefter ? rest.right - 10.0f : rest.left + 10.0f;
                // The ring lies 1 to 3 DIP outside the tab: on the side the tab comes from, and on the side it goes to.
                const float ringGlide = lefter ? rest.left + offset - 2.0f : rest.right + offset + 2.0f;
                const float ringRest  = lefter ? rest.right + 2.0f : rest.left - 2.0f;
                ++sampled;
                if (at(ringGlide, middle) == background || at(ringRest, middle) != background)
                    failures.push_back(std::format("{}: frame {}: the ring is not painted {} DIP from its place at rest", name, step, offset));
                if (at(onlyGlide, top) != cardColor || at(onlyRest, top) == cardColor)
                    failures.push_back(std::format("{}: frame {}: the card is not painted {} DIP from its place at rest", name, step, offset));
            }
            std::cout << "tab reorder glide key move frames (" << name << "): " << frames << " compared, " << differing << " differ; the card's place read in "
                      << sampled << '\n';
            if (frames < 6u || (! scenario.arrow && sampled < 2u))
                failures.push_back(std::format("{}: too few frames of a glide", name));
        }
    for (const std::string& failure : failures)
        std::cerr << "  tab reorder glide key move frames: " << failure << '\n';
    Check(failures.empty(), "tab reorder glide: a key move's region frames equal whole frames, and the card is painted where its tab glides");
}

// A selected tab the wheel left partly outside an overflowing strip glides back in by a move by key: its focus ring is cut at the
// strip's viewport and never drawn over the scroll button.
inline void TestTabReorderGlideKeyMoveRingStaysInTheStrip(GraphicsFixture& gpu)
{
    TabView view(gpu);
    for (size_t index = 0u; index < 10u; ++index)
        static_cast<void>(view.tabs->AddTab<DxUi::Panel>(L"Another tab"));
    view.Host().SetFocusControl(view.tabs);
    // A key through the view shows the keyboard cue.
    static_cast<void>(view.view.DispatchKey(VK_HOME, true));
    view.tabs->SetSelectedIndex(8u);
    view.Frame();
    view.Settle();
    const D2D1_RECT_F button = view.tabs->DebugGetForwardButtonRect();
    Check(view.tabs->OnMouseWheel(view.Host(), view.At(200.0f), 120.0f, 0u), "tab reorder glide ring: the wheel scrolls the strip");
    view.Frame();
    view.Settle();
    const D2D1_RECT_F cut = view.tabs->DebugGetTabRect(8u);
    Check(view.Host().IsKeyboardFocusVisible() && cut.left < button.left && cut.right > button.left,
          "tab reorder glide ring: the selected tab is cut by the strip's edge");
    // The move by key scrolls nothing and takes the tab one place in: once it has landed there its ring is away from the button,
    // and that last frame is what the button looks like with no ring over it.
    const float offset = view.tabs->DebugGetHeaderScrollOffsetDip();
    Check(view.tabs->OnKeyDown(view.Host(), VK_LEFT, kTabMoveKeys) && view.tabs->DebugGetHeaderScrollOffsetDip() == offset && view.Drawn(7u) != view.Rest(7u),
          "tab reorder glide ring: the tab glides back into the strip, which does not scroll");
    std::vector<std::vector<uint8_t>> frames;
    const auto overButton = [&] { return Crop(view, view.Pixels(), button.left, 0.0f, button.right, button.bottom + 3.0f); };
    view.Frame();
    for (size_t frame = 0u; frame < 300u && view.TickRequested(); ++frame)
    {
        frames.push_back(overButton());
        view.Advance(16u);
    }
    const std::vector<uint8_t> landed = overButton();
    const auto differing              = std::count_if(frames.begin(), frames.end(), [&](const std::vector<uint8_t>& frame) { return frame != landed; });
    std::cout << "tab reorder glide ring: " << differing << " of " << frames.size() << " frames draw over the forward button\n";
    Check(frames.size() >= 6u && differing == 0, "tab reorder glide: the ring of a tab gliding in from the strip's edge is not drawn over the scroll button");
}

// At rest too: a selected tab the wheel cut at either edge of an overflowing strip has its focus ring cut there, so the scroll
// button shows the same pixels with the ring and without it. A selected tab wholly in the strip, against its edge, keeps the ring
// in the gap before the button.
inline void TestTabReorderGlideRestingRingStaysInTheStrip(GraphicsFixture& gpu)
{
    for (const float dpi : {96.0f, 144.0f, 168.0f})
    {
        for (const bool cutAtEnd : {true, false})
        {
            TabView view(gpu, dpi);
            for (size_t index = 0u; index < 10u; ++index)
                static_cast<void>(view.tabs->AddTab<DxUi::Panel>(L"Another tab"));
            const auto showRing = [&](bool shown)
            {
                view.Host().SetFocusControl(shown ? view.tabs : nullptr);
                view.Frame();
                view.Settle();
            };
            showRing(true);
            static_cast<void>(view.view.DispatchKey(VK_HOME, true)); // a key through the view shows the keyboard cue
            view.tabs->SetSelectedIndex(cutAtEnd ? 8u : 12u);
            view.tabs->SetSelectedIndex(cutAtEnd ? 8u : 4u);
            showRing(true);
            const D2D1_RECT_F button = cutAtEnd ? view.tabs->DebugGetForwardButtonRect() : view.tabs->DebugGetBackButtonRect();
            const auto overButton    = [&] { return Crop(view, view.Pixels(), button.left, 0.0f, button.right, button.bottom + 3.0f); };
            const auto inGap         = [&]
            {
                const D2D1_RECT_F tab = view.tabs->DebugGetTabRect(cutAtEnd ? 8u : 4u);
                const float middle    = (tab.top + tab.bottom) * 0.5f;
                return cutAtEnd ? Crop(view, view.Pixels(), tab.right, middle, button.left, middle + 2.0f)
                                : Crop(view, view.Pixels(), button.right, middle, tab.left, middle + 2.0f);
            };
            const auto wholeGap    = inGap();
            const auto wholeButton = overButton();
            Check(view.Host().IsKeyboardFocusVisible() && ! wholeGap.empty(), "tab ring at rest: the keyboard cue shows");
            Check(view.tabs->OnMouseWheel(view.Host(), view.At(200.0f), cutAtEnd ? 120.0f : -120.0f, 0u), "tab ring at rest: the wheel scrolls the strip");
            showRing(true);
            const D2D1_RECT_F cut = view.tabs->DebugGetTabRect(cutAtEnd ? 8u : 4u);
            Check(cutAtEnd ? cut.left < button.left && cut.right > button.left : cut.left < button.right && cut.right > button.right,
                  "tab ring at rest: the selected tab is cut by the strip's edge");
            const auto cutButton = overButton();
            showRing(false);
            const auto bareButton = overButton();
            // Back where the tab was whole, without the ring.
            view.tabs->SetSelectedIndex(cutAtEnd ? 7u : 5u);
            view.tabs->SetSelectedIndex(cutAtEnd ? 8u : 4u);
            showRing(false);
            const bool gapHasRing = inGap() != wholeGap;
            std::cout << "tab ring at rest (" << dpi << " dpi, cut at the " << (cutAtEnd ? "end" : "start") << "): over the button "
                      << (cutButton != bareButton) << ", whole in the gap " << gapHasRing << '\n';
            Check(cutButton == bareButton && wholeButton == bareButton && gapHasRing,
                  "tab reorder glide: a resting selected tab's ring is cut at the strip's edge and whole inside it");
        }
    }
}

// ---- 13. What a move by key does besides its glide --------------------------------------------------------------------------------
// A strip that overflows: a move whose tab must be scrolled into view lands at once, a glide already in flight included; the tab is
// whole inside the strip's viewport and no tick is asked. A move inside the viewport glides.
inline void TestTabReorderGlideKeyMoveThatScrollsLandsAtOnce(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
    {
        TabView view(gpu, 96.0f, rtl);
        const UINT later = rtl ? VK_LEFT : VK_RIGHT;
        const UINT back  = rtl ? VK_RIGHT : VK_LEFT;
        for (size_t index = 0u; index < 10u; ++index)
            static_cast<void>(view.tabs->AddTab<DxUi::Panel>(L"Another tab"));
        view.tabs->SetSelectedIndex(6u); // scrolled into view: it stands at the viewport's far edge
        view.Frame();
        view.Settle();
        constexpr float kEdge = 0.01f;
        const auto inView     = [&](size_t index)
        {
            // The viewport ends one gap (4 DIP) before each scroll button.
            const D2D1_RECT_F tab     = view.tabs->DebugGetTabRect(index);
            const D2D1_RECT_F back_   = view.tabs->DebugGetBackButtonRect();
            const D2D1_RECT_F forward = view.tabs->DebugGetForwardButtonRect();
            return tab.left >= (std::min)(back_.right, forward.right) + 4.0f - kEdge && tab.right <= (std::max)(back_.left, forward.left) - 4.0f + kEdge;
        };
        const auto atRest = [&]
        {
            for (size_t index = 0u; index < view.tabs->GetTabCount(); ++index)
                if (view.Drawn(index) != view.Rest(index))
                    return false;
            return ! view.tabs->DebugHoldsReorderGlide();
        };
        Check(inView(6u) && ! view.TickRequested(), "tab reorder glide key move scroll: the selected tab is in view");
        for (size_t press = 0u; press < 3u; ++press)
        {
            const float before = view.tabs->DebugGetHeaderScrollOffsetDip();
            Check(view.tabs->OnKeyDown(view.Host(), later, kTabMoveKeys) && view.tabs->GetSelectedIndex() == 7u + press &&
                      view.tabs->DebugGetHeaderScrollOffsetDip() > before + 1.0f,
                  "tab reorder glide key move scroll: the press moves the tab and scrolls the strip");
            Check(atRest(), "tab reorder glide key move scroll: a move that scrolls the strip lands at once");
            Check(inView(7u + press), "tab reorder glide key move scroll: the moved tab is whole inside the viewport");
            Check(! view.TickRequested(), "tab reorder glide key move scroll: no tick is asked");
            view.Frame();
        }
        // Back: inside the viewport it glides; then forward twice in mid-glide: the second press scrolls, and all of it lands.
        const float offset = view.tabs->DebugGetHeaderScrollOffsetDip();
        Check(view.tabs->OnKeyDown(view.Host(), back, kTabMoveKeys) && view.tabs->DebugGetHeaderScrollOffsetDip() == offset && ! atRest(),
              "tab reorder glide key move scroll: a move inside the viewport glides");
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
        Check(view.tabs->OnKeyDown(view.Host(), later, kTabMoveKeys) && ! atRest(), "tab reorder glide key move scroll: it turns round to the viewport's edge");
        view.Advance(16u);
        Check(view.tabs->OnKeyDown(view.Host(), later, kTabMoveKeys) && view.tabs->DebugGetHeaderScrollOffsetDip() > offset + 1.0f && atRest() && inView(10u),
              "tab reorder glide key move scroll: a glide in flight lands with the move that scrolls");
        Check(view.Settle() < 300u && atRest(), "tab reorder glide key move scroll: the view settles");
    }
}

// Only the two tabs that change places start a spring, wherever the strip is scrolled and whatever its tabs' widths: a tab whose
// place comes out of the new order's sums a rounding away from the old one does not move.
inline void TestTabReorderGlideKeyMoveStartsTwoSprings(GraphicsFixture& gpu)
{
    size_t moves = 0u, wrong = 0u;
    for (const auto& [dpi, rtl, origin] : {std::tuple{96.0f, false, 0.1f},
                                           std::tuple{96.0f, false, 0.3f},
                                           std::tuple{96.0f, false, 0.7f},
                                           std::tuple{96.0f, true, 0.3f},
                                           std::tuple{144.0f, false, 0.6f},
                                           std::tuple{144.0f, true, 0.9f}})
    {
        TabView view(gpu, dpi, rtl);
        for (const wchar_t* title : {L"First quarter", L"Second quarter", L"Annual report", L"Minutes, May", L"Budget 2026", L"Our suppliers"})
            static_cast<void>(view.tabs->AddTab<DxUi::Panel>(title));
        // An origin between two DIPs, so that the places are sums that round.
        view.tabs->SetBounds(D2D1::RectF(origin, 0.0f, 400.0f, 120.0f));
        view.Frame();
        view.Settle();
        for (const bool later : {true, false})
            for (size_t press = 0u; press + 1u < view.tabs->GetTabCount(); ++press)
            {
                DxUi::Detail::MotionProbe probe;
                DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
                const float offset                        = view.tabs->DebugGetHeaderScrollOffsetDip();
                Check(view.tabs->OnKeyDown(view.Host(), later != rtl ? VK_RIGHT : VK_LEFT, kTabMoveKeys), "tab reorder glide springs: the chord is handled");
                DxUi::Detail::InstallMotionProbe(previous);
                const bool scrolled = std::fabs(view.tabs->DebugGetHeaderScrollOffsetDip() - offset) * dpi / 96.0f >= 0.5f;
                ++moves;
                if (probe.CountFor(*view.tabs) != (scrolled ? 0u : 2u))
                {
                    ++wrong;
                    std::cerr << "  tab reorder glide springs (" << dpi << " DPI, rtl " << rtl << ", later " << later << ", press " << press << ", scrolled "
                              << scrolled << "): " << probe.CountFor(*view.tabs) << " starts\n";
                }
                view.Settle();
            }
    }
    std::cout << "tab reorder glide springs: " << moves << " moves, " << wrong << " with springs for other tabs than the two that move\n";
    Check(wrong == 0u, "tab reorder glide: a move by key starts springs for the two tabs that change places only");
}

// The same glide in either flow direction, with a hidden tab between the two places, at 96 and 144 DPI (a guard).
inline void TestTabReorderGlideKeyMoveEveryStrip(GraphicsFixture& gpu)
{
    for (const float dpi : {96.0f, 144.0f})
        for (const bool rtl : {false, true})
            for (const size_t hidden : {SIZE_MAX, size_t{1u}})
            {
                const std::string name = std::format("tab reorder glide key move ({} DPI, {}, {}): ",
                                                     dpi,
                                                     rtl ? "right to left" : "left to right",
                                                     hidden == SIZE_MAX ? "every tab shown" : "a hidden tab between");
                TabView view(gpu, dpi, rtl, false, hidden);
                const size_t to     = hidden == SIZE_MAX ? 1u : 2u; // Alpha's new index, the passed tab's old one
                const size_t passed = to - 1u;                      // the passed tab's new index
                Check(view.tabs->OnKeyDown(view.Host(), rtl ? VK_LEFT : VK_RIGHT, kTabMoveKeys) && view.tabs->GetTabTitle(to) == L"Alpha",
                      (name + "Alpha moves past the next visible tab").c_str());
                // The places along the strip are sums of the tabs' widths: compared within a hundredth of a DIP.
                Check(std::fabs(view.Drawn(to) - view.rest[0].left) <= 0.01f && std::fabs(view.Drawn(passed) - view.rest[to].left) <= 0.01f,
                      (name + "both are drawn where they stood").c_str());
                for (size_t frame = 0u; frame < 3u; ++frame)
                    view.Advance(16u);
                const auto between = [&](size_t index, float from)
                {
                    const float share = (view.Drawn(index) - from) / (view.Rest(index) - from);
                    return share > 0.05f && share < 0.95f;
                };
                Check(between(to, view.rest[0].left) && between(passed, view.rest[to].left), (name + "both glide").c_str());
                if (hidden != SIZE_MAX)
                    Check(! view.tabs->IsTabVisible(0u) && view.tabs->DebugGetDrawnTabRect(0u).right <= view.tabs->DebugGetDrawnTabRect(0u).left,
                          (name + "the hidden tab has no place").c_str());
                Check(view.Settle() < 300u && view.Drawn(to) == view.Rest(to) && view.Drawn(passed) == view.Rest(passed) &&
                          ! view.tabs->DebugHoldsReorderGlide(),
                      (name + "both land").c_str());
            }
}

// A move by key while the tabs a drop passed still glide: no tab steps, and all of them land (a guard).
inline void TestTabReorderGlideKeyMoveDuringADropsGlide(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Past(1u));
    for (size_t frame = 0u; frame < 3u; ++frame)
        view.Advance(16u);
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
    Check(view.Model() == L"Bravo,Alpha,Charlie,Delta" && view.Drawn(0u) != view.Rest(0u), "tab reorder glide key after a drop: Bravo still glides");
    const float bravo = view.Drawn(0u), alpha = view.Drawn(1u), charlie = view.Drawn(2u);
    Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kTabMoveKeys) && view.Model() == L"Bravo,Charlie,Alpha,Delta",
          "tab reorder glide key after a drop: the chord moves the dropped tab on");
    Check(std::fabs(view.Drawn(0u) - bravo) <= 0.01f && std::fabs(view.Drawn(2u) - alpha) <= 0.01f && std::fabs(view.Drawn(1u) - charlie) <= 0.01f,
          "tab reorder glide key after a drop: every tab goes on from where it is drawn");
    bool landed = view.Settle() < 300u && ! view.tabs->DebugHoldsReorderGlide();
    for (size_t index = 0u; index < 4u; ++index)
        landed = landed && view.Drawn(index) == view.Rest(index);
    Check(landed, "tab reorder glide key after a drop: every tab lands");
}

// The hover names a place. The mouse rests on the strip while a key moves a tab under it: the tab now under the mouse is hovered, its
// close button shows, and a click there without a move closes that tab. A tooltip pending for a tab ends. Without a position kept by
// the host (events given to the control alone) the hovered index stays.
inline void TestTabReorderGlideKeyMoveKeepsTheHover(GraphicsFixture& gpu)
{
    const auto scene = [](TabView& view)
    {
        view.tabs->SetTabTitle(1u, L"Bravo, longer");
        view.tabs->RemoveTab(2u);
        for (size_t index = 0u; index < 3u; ++index)
        {
            view.tabs->SetTabClosable(index, true);
            view.tabs->SetTabTooltip(index, L"A tab's help");
        }
        view.Frame();
        view.Settle();
    };
    const auto shown = [](const TabView& view)
    {
        std::string closes;
        for (size_t index = 0u; index < view.tabs->GetTabCount(); ++index)
            closes += view.tabs->DebugIsCloseButtonVisible(index) ? 'x' : '-';
        return closes;
    };
    {
        // The mouse on Delta's close button, away from the two tabs that move.
        TabView view(gpu);
        scene(view);
        std::vector<size_t> closed;
        view.tabs->SetOnTabClosed([&](size_t index) { closed.push_back(index); });
        const D2D1_RECT_F close = view.tabs->DebugGetCloseButtonRect(2u);
        const float x = (close.left + close.right) * 0.5f, y = (close.top + close.bottom) * 0.5f;
        static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Move, x, y}));
        Check(shown(view) == "x-x" && ! view.Host().DebugGetPendingTooltipText().empty(), "tab reorder key hover: Delta is hovered, its tooltip pending");
        Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kTabMoveKeys), "tab reorder key hover: the chord moves Alpha");
        std::cout << "tab reorder key hover: close buttons after the move " << shown(view) << '\n';
        Check(shown(view) == "-xx", "tab reorder key hover: the tab under the resting mouse keeps its hover and its close button");
        Check(view.Host().DebugGetPendingTooltipText().empty(), "tab reorder key hover: a tooltip pending for a tab ends");
        view.Frame(); // the user clicks what a frame shows
        static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Down, x, y}));
        static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Up, x, y}));
        Check(closed == std::vector<size_t>{2u} && view.Model() == L"Bravo, longer,Alpha",
              "tab reorder key hover: a click without a move closes the tab under the mouse");
        view.Settle();
    }
    {
        // The mouse near Bravo's leading edge: the longer Bravo goes to the first place and still is under the mouse, at index 0.
        TabView view(gpu);
        scene(view);
        const D2D1_RECT_F bravo = view.tabs->DebugGetTabRect(1u);
        static_cast<void>(view.view.DispatchPointer({DxUi::PointerAction::Move, bravo.left + 4.0f, view.y}));
        Check(shown(view) == "xx-", "tab reorder key hover: Bravo is hovered");
        Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kTabMoveKeys) && view.tabs->DebugGetTabRect(0u).right > bravo.left + 4.0f && shown(view) == "xx-",
              "tab reorder key hover: the hover is the tab now under the mouse");
        view.Settle();
    }
    {
        // No position kept by the host: the index stays.
        TabView view(gpu);
        scene(view);
        const D2D1_RECT_F delta = view.tabs->DebugGetTabRect(2u);
        static_cast<void>(view.tabs->OnMouseMove(view.Host(), view.At((delta.left + delta.right) * 0.5f), 0u));
        Check(view.tabs->OnKeyDown(view.Host(), VK_RIGHT, kTabMoveKeys) && shown(view) == "-xx", "tab reorder key hover: the hovered index stays");
        view.Settle();
    }
}

// ---- The dragged tab's picture -------------------------------------------------------------------------------------------------
[[nodiscard]] inline uint64_t LiftedBytes(const TabView& view)
{
    return view.tabs ? DxUi::PageTransitionAccess::TabLiftedPictureBytes(*view.tabs) : 0u;
}
[[nodiscard]] inline float LiftedLeft(const TabView& view)
{
    return DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs).left;
}

// The picture keeps the grab point (whole device pixels) at four scales and in both flows, is held inside the strip, and never
// leaves its row; the strip draws a gap at the tab's slot, and the picture over the tabs.
inline void TestTabLiftedPictureFollowsThePointer(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
        for (const float dpi : {96.0f, 120.0f, 144.0f, 168.0f})
        {
            const std::string at = std::format("tab lifted picture ({} DPI, {})", dpi, rtl ? "right to left" : "left to right");
            TabView view(gpu, dpi, rtl);
            view.Start(0u);
            const float grab = view.Mid(0u) - view.rest[0].left;
            Check(LiftedBytes(view) != 0u, (at + ": the drag holds a picture").c_str());
            const float middle = (view.rest[1].left + view.rest[2].right) * 0.5f;
            for (const float x : {middle, middle + 1.0f, middle + 7.3f, middle - 4.6f})
            {
                view.Move(x);
                view.Frame();
                Check(std::fabs((x - LiftedLeft(view) - grab) * dpi / 96.0f) <= 0.501f, (at + ": the grab point is kept to half a device pixel").c_str());
                const float pixels = (LiftedLeft(view) - view.rest[0].left) * dpi / 96.0f;
                Check(std::fabs(pixels - std::round(pixels)) < 0.01f, (at + ": the picture moves by whole device pixels").c_str());
            }
            Check(std::fabs(LiftedLeft(view) - view.Rest(0u)) > 2.0f, (at + ": the picture is away from the slot").c_str());
            view.Move(-500.0f);
            // The strip's viewport is inset alike on both sides, as the first tab at rest shows.
            const float inset = rtl ? 400.0f - view.rest[0].right : view.rest[0].left;
            Check(std::fabs(LiftedLeft(view) - inset) <= 1.0f, (at + ": far before the strip the picture is at its edge").c_str());
            view.Move(900.0f);
            Check(std::fabs(DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs).right - (400.0f - inset)) <= 1.0f,
                  (at + ": far after the strip the picture is at its edge").c_str());
            static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(900.0f), false, 0u));
            view.Settle();
            Check(LiftedBytes(view) == 0u && ! view.TickRequested(), (at + ": nothing is held after the drop").c_str());
        }
}

// The frame of a drag held away from the slot: the slot shows the strip's own background, the picture's middle the card, and a
// pointer that moves up or down changes no pixel. No pixel of the page changes in any move.
inline void TestTabLiftedPictureLeavesAGap(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Frame();
    const std::vector<uint8_t> before = view.Pixels();
    view.Move(view.Mid(0u) + 40.0f);
    view.Settle();
    view.Frame();
    const std::vector<uint8_t> held = view.Pixels();
    const auto pixel                = [&](const std::vector<uint8_t>& from, float x, float y)
    {
        const size_t offset = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
        return std::array<uint8_t, 3u>{from[offset], from[offset + 1u], from[offset + 2u]};
    };
    // An empty part of the strip, near its end.
    const auto strip = pixel(held, 395.0f, view.y);
    const float slot = view.Rest(0u);
    const float left = LiftedLeft(view);
    std::cout << "tab lifted picture: slot at " << slot << ", picture at " << left << ", " << LiftedBytes(view) << " bytes\n";
    Check(left > slot + 30.0f, "tab lifted picture: the picture is past the slot's start");
    size_t ink = 0u;
    for (float x = slot + 1.0f; x < (std::min)(left - 30.0f, slot + 60.0f); x += 1.0f)
        for (float y = view.rest[0].top + 1.0f; y < view.rest[0].bottom - 2.0f; y += 1.0f)
            ink += pixel(held, x, y) != strip ? 1u : 0u;
    Check(ink == 0u, "tab lifted picture: nothing of the tab is drawn in its slot");
    const size_t pageStart = static_cast<size_t>(std::ceil(view.rest[0].bottom + 8.0f)) * view.width * 4u;
    Check(std::equal(held.begin() + static_cast<ptrdiff_t>(pageStart), held.end(), before.begin() + static_cast<ptrdiff_t>(pageStart)),
          "tab lifted picture: no pixel of the page changes");
    Check(view.tabs->OnMouseMove(view.Host(), D2D1::Point2F(view.Mid(0u) + 40.0f, 300.0f), 0u), "the drag move is handled");
    view.Frame();
    Check(view.Pixels() == held, "tab lifted picture: a pointer that leaves the row leaves the picture in it");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u)), false, 0u));
}

// Moves inside a slot: 0 allocations, layouts, effects, brushes and command lists, and never a whole frame or a page paint.
inline void TestTabLiftedPictureMovesCostNothing(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Advance(16u);
    const uint64_t builds = view.tabs->DebugGetHeaderLayoutBuildCount();
    PagePaints page{view.deep, 0u};
    DxUi::Detail::SetPaintObserverForTest(&PagePaints::Observe, &page);
    size_t made = 0u, layouts = 0u, whole = 0u, pictures = 0u;
    const uint64_t creations = DxUi::PopupResourceCreations();
    for (size_t step = 0u; step < 40u; ++step)
    {
        const DxUi::Detail::WorkCounterScope scope;
        const bool counting = std::exchange(countAllocations, true);
        const size_t start  = allocations;
        view.Move(view.Mid(0u) + 8.0f + static_cast<float>(step) * 4.0f); // slot changes among them
        view.Advance(16u);
        made += allocations - start;
        countAllocations = counting;
        const auto delta = scope.Delta();
        layouts += delta.layout.measureCacheHits + delta.layout.measureCacheMisses + delta.layout.arrangedChildren + delta.layout.intrinsicArrangements;
        whole += step != 0u && delta.frame.paintRegionFull != 0u ? 1u : 0u;
        pictures += delta.memory.pageSnapshotBytes != 0u ? 1u : 0u;
        page.paints = step == 0u ? 0u : page.paints;
    }
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    const uint64_t resources = DxUi::PopupResourceCreations() - creations;
    std::cout << "tab lifted picture cost: 40 drag frames, " << made << " allocations, " << layouts << " layouts, " << resources << " resources, " << pictures
              << " pictures, " << whole << " whole frames, " << page.paints << " page paints\n";
    Check(LiftedBytes(view) != 0u, "tab lifted picture cost: the drag holds its picture");
    Check(made == 0u && layouts == 0u && resources == 0u && pictures == 0u && view.tabs->DebugGetHeaderLayoutBuildCount() == builds,
          "tab lifted picture cost: a drag frame allocates, lays out and creates nothing");
    Check(whole == 0u && page.paints == 0u, "tab lifted picture cost: a drag frame repaints the header band, never the page");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u)), false, 0u));
}

// The view's statistics count the picture of a page that fades as they count a dragged tab's: 0 before the change and once the
// fade has landed, and two bitmaps while the control holds both.
inline void TestTabPicturesAreCountedInTheStatistics(GraphicsFixture& gpu)
{
    TabView view(gpu);
    const auto counted = [&view](uint32_t bitmaps, const char* what)
    {
        const DxUi::EmbeddedStatistics stats = view.view.GetStatistics();
        const uint64_t page                  = DxUi::PageTransitionAccess::TabPagePictureBytes(*view.tabs);
        const uint64_t tab                   = LiftedBytes(view);
        std::cout << "tab pictures counted (" << what << "): page " << page << ", tab " << tab << ", statistics " << stats.pageSnapshotBytes << " bytes, "
                  << stats.retainedBitmaps << " bitmaps of " << stats.retainedBitmapBytes << " bytes\n";
        Check((page != 0u ? 1u : 0u) + (tab != 0u ? 1u : 0u) == bitmaps, std::format("tab pictures counted ({}): the pictures held", what).c_str());
        Check(stats.pageSnapshotBytes == page + tab && stats.retainedBitmaps == bitmaps && stats.retainedBitmapBytes == page + tab,
              std::format("tab pictures counted ({}): the view's statistics count each of them", what).c_str());
    };
    counted(0u, "at rest");
    view.tabs->SetSelectedIndex(1u);
    view.Advance(16u);
    counted(1u, "a page fades");
    view.Settle();
    counted(0u, "the fade landed");
    Check(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(0u)), false, 0u) && view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(0u) + 8.0f), 0u),
          "tab pictures counted: a drag starts under the fade its press made");
    view.Advance(16u);
    counted(2u, "a page fades under a dragged tab");
    view.Settle();
    counted(1u, "the fade landed, the tab still dragged");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u) + 8.0f), false, 0u));
    view.Settle();
    counted(0u, "dropped");
}

// Each end of a drag releases the picture, in the call that ends it: no frame and no tick is needed. After four of them, the
// drop, Escape, a lost capture and reordering turned off, it is still held: it travels to the tab's slot (Embedded.Tests.TabTravel.h)
// and goes there. A theme change in mid-drag makes it again.
inline void TestTabLiftedPictureEveryEndReleasesIt(GraphicsFixture& gpu)
{
    std::string kept; // the ends whose call returned with the picture still held
    const auto ends = [&](const char* what, auto&& end, bool travels = false)
    {
        TabView view(gpu);
        view.Start(0u);
        view.Move(view.Past(2u));
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, std::format("tab lifted picture ends ({}): a picture before", what).c_str());
        const DxUi::EmbeddedStatistics held = view.view.GetStatistics();
        Check(held.pageSnapshotBytes == LiftedBytes(view) && held.retainedBitmaps == 1u && held.retainedBitmapBytes == held.pageSnapshotBytes,
              std::format("tab lifted picture ends ({}): the view's statistics count it", what).c_str());
        end(view);
        if (travels)
            Check(LiftedBytes(view) != 0u, std::format("tab lifted picture ends ({}): the picture travels to the slot", what).c_str());
        else if (LiftedBytes(view) != 0u)
            kept.append(kept.empty() ? "" : "; ").append(what);
        view.Settle();
        Check(LiftedBytes(view) == 0u && ! view.TickRequested() && view.view.GetStatistics().pageSnapshotBytes == 0u,
              std::format("tab lifted picture ends ({}): nothing is left", what).c_str());
    };
    ends("drop", [](TabView& v) { static_cast<void>(v.tabs->OnMouseUp(v.Host(), v.At(v.Past(2u)), false, 0u)); }, true);
    ends("Escape", [](TabView& v) { static_cast<void>(v.tabs->OnKeyDown(v.Host(), VK_ESCAPE, 0u)); }, true);
    ends("capture lost", [](TabView& v) { v.tabs->OnCaptureLost(v.Host()); }, true);
    ends("reordering off", [](TabView& v) { v.tabs->SetTabReorderingEnabled(false); }, true);
    ends("tab removed", [](TabView& v) { v.tabs->RemoveTab(3u); });
    ends("dragged tab removed", [](TabView& v) { v.tabs->RemoveTab(0u); });
    ends("title", [](TabView& v) { v.tabs->SetTabTitle(1u, L"Other"); });
    ends("disabled", [](TabView& v) { v.tabs->SetEnabled(false); });
    ends("hidden", [](TabView& v) { v.tabs->SetVisible(false); });
    ends("bounds", [](TabView& v) { v.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 390.0f, 120.0f)); });
    ends("direction", [](TabView& v) { v.tabs->SetFlowDirection(DxUi::FlowDirection::RightToLeft); });
    ends("density", [](TabView& v) { v.tabs->SetDensity(DxUi::Density::Compact); });
    ends("view hidden",
         [](TabView& v)
    {
        v.view.SetVisible(false);
        Check(LiftedBytes(v) == 0u && ! v.TickRequested(), "tab lifted picture ends: a hidden view holds no picture and asks no wake");
        v.view.SetVisible(true);
        v.Frame();
    });
    ends("left its host",
         [](TabView& v)
    {
        std::unique_ptr<DxUi::Control> taken = static_cast<DxUi::Panel*>(v.Host().GetRoot())->TakeChild(0u);
        Check(LiftedBytes(v) == 0u, "tab lifted picture ends: released as the control leaves its host");
        v.tabs = nullptr;
    });
    Check(kept.empty(), ("tab lifted picture ends: released in the call that ends the drag, but not by: " + kept).c_str());

    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Advance(16u);
    const float left        = LiftedLeft(view);
    DxUi::ThemePalette dark = DxUi::MakeDefaultThemePalette(true);
    const DxUi::Detail::WorkCounterScope scope;
    view.Host().SetTheme(dark);
    for (size_t frame = 0u; frame < 4u; ++frame)
        view.Advance(16u);
    Check(LiftedBytes(view) != 0u && scope.Delta().memory.pageSnapshotBytes != 0u && std::fabs(LiftedLeft(view) - left) <= 1.0f,
          "tab lifted picture: a theme change in mid-drag makes the picture again, where it was");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
}

// The application ends the drag, and keeps the control, inside the request a tick of the strip makes: at every tick from the
// drag's start to rest, the one the press's focus ring lands at among them. The tick goes on with the control afterwards, and
// the next one leaves nothing of the motion.
inline void TestTabLiftedPictureDragEndsInsideATick(GraphicsFixture& gpu)
{
    using Change = void (*)(TabChanger&);
    static constexpr std::pair<const char*, Change> kEnds[]{
        {"disabled", [](TabChanger& c) { c.view->tabs->SetEnabled(false); }},
        {"hidden", [](TabChanger& c) { c.view->tabs->SetVisible(false); }},
        {"a tab retitled", [](TabChanger& c) { c.view->tabs->SetTabTitle(1u, L"Other"); }},
        {"a tab removed", [](TabChanger& c) { c.view->tabs->RemoveTab(3u); }},
        {"reordering turned off", [](TabChanger& c) { c.view->tabs->SetTabReorderingEnabled(false); }},
    };
    for (const auto& [what, change] : kEnds)
    {
        size_t ended = 0u;
        for (size_t tick = 0u; tick < 300u; ++tick)
        {
            TabChanger changer;
            TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
            changer.Watch(view);
            changer.change = change;
            Check(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(0u)), false, 0u) &&
                      view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(0u) + 8.0f), 0u),
                  "tab lifted picture in a tick: a drag starts");
            view.Frame();
            for (size_t before = 0u; before < tick; ++before)
                view.Advance(16u);
            Check(LiftedBytes(view) != 0u, "tab lifted picture in a tick: a picture before");
            if (! view.TickRequested())
                break;
            changer.armed = true;
            view.clockMs += 16u;
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            changer.armed = false;
            ended += changer.changed ? 1u : 0u;
            std::cout << "tab lifted picture in a tick (" << what << "), tick " << tick << ": ended " << changer.changed << std::endl;
            view.Frame();
            if (! view.tabs->IsVisible())
                view.tabs->SetVisible(true);
            view.Settle();
            Check(! changer.changed || (LiftedBytes(view) == 0u && ! view.TickRequested() && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs)),
                  std::format("tab lifted picture in a tick ({}, tick {}): nothing is left", what, tick).c_str());
        }
        Check(ended >= 2u, std::format("tab lifted picture in a tick ({}): the drag ended inside ticks", what).c_str());
    }
}

// A DPI change that leaves the control's bounds in DIPs as they are ends the drag all the same: a window host asks only this of
// its controls, and keeps the capture. The strip shows the model's order, and the release drops nothing.
inline void TestTabLiftedPictureDpiChangeEndsTheDrag(GraphicsFixture& gpu)
{
    TabView view(gpu);
    TabChanger watcher;
    watcher.Watch(view);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Settle();
    Check(LiftedBytes(view) != 0u && view.Rest(1u) != view.rest[1].left, "tab lifted picture DPI: a drag with its picture");
    struct Opened : DxUi::Control
    {
        Opened()                         = delete;
        Opened(const Opened&)            = delete;
        Opened& operator=(const Opened&) = delete;
        Opened(Opened&&)                 = delete;
        Opened& operator=(Opened&&)      = delete;
        ~Opened() override               = default;
        [[nodiscard]] static auto DpiChanged() noexcept
        {
            return &Opened::OnHostDpiChanged; // protected: a host calls it
        }
    };
    (view.Host().GetRoot()->*Opened::DpiChanged())(view.Host());
    Check(LiftedBytes(view) == 0u && view.Host().GetCapturedControl() == nullptr, "tab lifted picture DPI: the change ends the drag and its picture");
    view.Frame();
    view.Settle();
    Check(std::fabs(view.Rest(1u) - view.rest[1].left) < 0.01f, "tab lifted picture DPI: the strip shows the model's order");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
    Check(watcher.moves.empty() && view.Model() == L"Alpha,Bravo,Charlie,Delta" && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs),
          "tab lifted picture DPI: the release drops nothing and nothing is held");
}

// A picture that goes during the drag (a lost device, a window hidden) comes back while the pointer stands still: the frame that
// shows the tab in its slot asks one tick, once the view can be seen, and none where no picture can be made.
inline void TestTabLiftedPictureComesBackWithAStillPointer(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Settle();
    const float left = LiftedLeft(view);
    Check(LiftedBytes(view) != 0u && ! view.TickRequested(), "tab lifted picture comes back: a drag at rest with its picture");
    // What a lost device does to every control.
    DxUi::RetainedCacheAccess::Drop(view.view);
    Check(LiftedBytes(view) == 0u, "tab lifted picture comes back: a lost device takes it");
    view.Frame();
    Check(view.TickRequested(), "tab lifted picture comes back: the frame without it asks a tick");
    Check(view.Settle() <= 2u && LiftedBytes(view) != 0u && std::fabs(LiftedLeft(view) - left) < 0.01f,
          "tab lifted picture comes back: made again where it was, in one tick");
    // What a window hidden around a shown strip does; while it is hidden no frame is drawn, and no tick is asked.
    DxUi::PageTransitionAccess::LandUnseenPictures(view.Host());
    Check(LiftedBytes(view) == 0u && ! view.TickRequested(), "tab lifted picture comes back: a hidden window takes it and asks nothing");
    view.view.MarkDirty();
    view.Frame();
    Check(view.Settle() <= 2u && LiftedBytes(view) != 0u, "tab lifted picture comes back: made again once the window is shown");
    // Over the budget none can be made: tried once, then never asked again.
    DxUi::Detail::SetPageSnapshotBudgetForTest(uint64_t{1u});
    DxUi::RetainedCacheAccess::Drop(view.view);
    view.Frame();
    const size_t frames = view.Settle();
    view.view.MarkDirty();
    view.Frame();
    const bool asks = view.TickRequested();
    DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt);
    Check(frames <= 2u && ! asks && LiftedBytes(view) == 0u, "tab lifted picture comes back: over the budget it is tried once");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
}

// Each color the picture draws with, changed alone in mid-drag, makes the picture again.
inline void TestTabLiftedPictureEveryThemeColorMakesItAgain(GraphicsFixture& gpu)
{
    using Color = D2D1_COLOR_F& (*)(DxUi::ThemePalette&);
    static constexpr std::pair<const char*, Color> kColors[]{
        {"cardBackground", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.cardBackground; }},
        {"windowBackground", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.windowBackground; }},
        {"text", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.text; }},
        {"subduedText", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.subduedText; }},
        {"borderDefault", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.borderDefault; }},
        {"border", [](DxUi::ThemePalette& t) -> D2D1_COLOR_F& { return t.border; }},
    };
    TabView view(gpu);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Settle();
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    std::string kept;
    for (const auto& [name, color] : kColors)
    {
        color(theme).g = color(theme).g > 0.5f ? 0.25f : 0.75f;
        const DxUi::Detail::WorkCounterScope scope;
        view.Host().SetTheme(theme);
        view.Frame();
        view.Settle();
        Check(LiftedBytes(view) != 0u, "tab lifted picture colors: a picture is held");
        if (scope.Delta().memory.pageSnapshotBytes == 0u)
            kept.append(kept.empty() ? "" : ", ").append(name);
    }
    if (! kept.empty())
        std::cout << "tab lifted picture colors: the old picture was kept after a change of " << kept << '\n';
    Check(kept.empty(), "tab lifted picture colors: a change of each color it draws with makes it again");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
}

// Another tab selected in mid-drag: the next frame releases the picture, which has the selected look, and the drag goes on in the
// slots; the dragged tab selected again is lifted again.
inline void TestTabLiftedPictureAnotherTabSelected(GraphicsFixture& gpu)
{
    TabView view(gpu);
    TabChanger watcher;
    watcher.Watch(view);
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Settle();
    view.tabs->SetSelectedIndex(2u);
    view.Frame();
    Check(LiftedBytes(view) == 0u, "tab lifted picture selection: another tab selected releases it");
    view.Settle();
    Check(LiftedBytes(view) == 0u && ! view.TickRequested() && view.Rest(1u) != view.rest[1].left,
          "tab lifted picture selection: the drag goes on without it and asks nothing");
    view.tabs->SetSelectedIndex(0u);
    view.Frame();
    view.Settle();
    Check(LiftedBytes(view) != 0u && ! view.TickRequested(), "tab lifted picture selection: the dragged tab selected again is lifted again");
    view.tabs->SetSelectedIndex(3u);
    view.Frame();
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
    Check(watcher.moves.size() == 1u && view.Model() == L"Bravo,Alpha,Charlie,Delta", "tab lifted picture selection: the drop moves the dragged tab once");
}

// A second left press during a drag, whose release never came: the view's routing gives it to the strip, which ends the drag as a
// lost capture does and then takes the press. A touch pressed meanwhile is refused, and the drag goes on.
inline void TestTabLiftedPictureSecondPressEndsTheDrag(GraphicsFixture& gpu, size_t again)
{
    TabView view(gpu);
    TabChanger watcher;
    watcher.Watch(view);
    const auto send = [&view](DxUi::PointerAction action, float x, uint32_t touch = 0u)
    {
        DxUi::PointerEvent event{action, x, view.y};
        if (touch != 0u)
        {
            event.pointer.device = DxUi::PointerDevice::Touch;
            event.pointer.id     = touch;
        }
        return view.view.DispatchPointer(event);
    };
    Check(send(DxUi::PointerAction::Down, view.Mid(0u)) && send(DxUi::PointerAction::Move, view.Mid(0u) + 8.0f), "tab second press: a drag starts");
    view.Settle();
    static_cast<void>(send(DxUi::PointerAction::Move, view.Past(1u)));
    view.Settle();
    Check(LiftedBytes(view) != 0u && view.Rest(1u) != view.rest[1].left, "tab second press: a drag with its picture");
    const bool touched = send(DxUi::PointerAction::Down, view.Mid(3u), 7u);
    const bool held    = LiftedBytes(view) != 0u && view.Rest(1u) != view.rest[1].left && view.tabs->GetSelectedIndex() == 0u;
    static_cast<void>(send(DxUi::PointerAction::Up, view.Mid(3u), 7u));
    std::cout << "tab second press: a touch pressed meanwhile handled " << touched << ", the drag went on " << held << '\n';
    Check(held && LiftedBytes(view) != 0u, "tab second press: a touch pressed meanwhile leaves the drag");
    view.Settle();
    const D2D1_RECT_F shown = view.tabs->DebugGetTabRect(again);
    const float x           = (shown.left + shown.right) * 0.5f;
    const bool pressed      = send(DxUi::PointerAction::Down, x);
    std::cout << "tab second press: a second left press handled " << pressed << ", selected " << view.tabs->GetSelectedIndex().value_or(99u) << '\n';
    Check(pressed && LiftedBytes(view) == 0u, "tab second press: the strip takes it and holds no picture");
    // The drag ends first, so the press is on the tab that the unchanged order has there: Bravo where Alpha was previewed.
    Check(view.tabs->GetSelectedIndex() == (again == 0u ? 1u : again), "tab second press: it selects the tab the order at rest has under the pointer");
    view.Frame();
    view.Settle();
    Check(! view.tabs->DebugHoldsReorderGlide() && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs),
          "tab second press: nothing of the drag it ended is held");
    static_cast<void>(send(DxUi::PointerAction::Up, x));
    view.Settle();
    Check(watcher.moves.empty() && view.Model() == L"Alpha,Bravo,Charlie,Delta", "tab second press: nothing is dropped");
}
inline void TestTabLiftedPictureSecondPressEndsTheDrag(GraphicsFixture& gpu)
{
    TestTabLiftedPictureSecondPressEndsTheDrag(gpu, 3u); // another tab
    TestTabLiftedPictureSecondPressEndsTheDrag(gpu, 0u); // the dragged tab, at the slot the strip shows it in
}

// The application disables or hides the strip, or disables what contains it, in the request that the drag's end makes inside a
// second press: the press ends there, and selects nothing.
inline void TestTabLiftedPictureSecondPressReadsTheControlAgain(GraphicsFixture& gpu)
{
    using Change = void (*)(TabChanger&);
    static constexpr std::pair<const char*, Change> kChanges[]{
        {"disabled", [](TabChanger& c) { c.view->tabs->SetEnabled(false); }},
        {"hidden", [](TabChanger& c) { c.view->tabs->SetVisible(false); }},
        {"its container disabled", [](TabChanger& c) { c.view->Host().GetRoot()->SetEnabled(false); }},
    };
    std::string failed;
    for (const auto& [what, change] : kChanges)
    {
        TabChanger changer;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, changer.Callbacks());
        changer.Watch(view);
        size_t selections = 0u;
        view.tabs->SetOnSelectionChanged([&selections](size_t) { ++selections; });
        const bool there = BringStripTo(view, StripState::Previewed);
        changer.change   = change;
        changer.armed    = true;
        const bool taken = view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(3u)), false, 0u);
        changer.armed    = false;
        std::cout << "tab second press (" << what << "): there " << there << ", changed " << changer.changed << ", taken " << taken << ", selected "
                  << view.tabs->GetSelectedIndex().value_or(99u) << ", callbacks " << selections << '\n';
        if (! there || ! changer.changed || ! taken || view.tabs->GetSelectedIndex() != 0u || selections != 0u || ! changer.moves.empty())
            failed.append(failed.empty() ? "" : "; ").append(what);
    }
    Check(failed.empty(), ("tab second press: it selects nothing in a strip the application took from it: " + failed).c_str());
}

// The application destroys the strip in a request that a drag's start makes: the hide delay of a shown tooltip, or the repaint of
// the hover that ends (what that proves is seen under the sanitizer).
inline void TestTabReorderDragStartLetsTheApplicationRetireTheTabs(GraphicsFixture& gpu)
{
    for (const bool tooltip : {true, false})
    {
        TabDropper dropper;
        TabView view(gpu, 96.0f, false, false, SIZE_MAX, dropper.Callbacks());
        dropper.view = &view;
        if (tooltip)
            view.tabs->SetTabTooltip(0u, L"A tip");
        static_cast<void>(view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(0u)), 0u));
        for (size_t frame = 0u; frame < 200u; ++frame)
            view.Advance(16u);
        Check(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(0u)), false, 0u), "tab reorder drag start: a press");
        for (size_t frame = 0u; frame < 60u; ++frame)
            view.Advance(16u);
        dropper.armed = true;
        static_cast<void>(view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(0u) + 8.0f), 0u));
        dropper.armed = false;
        std::cout << "tab reorder drag start (" << (tooltip ? "a tooltip shown" : "a hover") << "): retired " << dropper.dropped << std::endl;
        Check(dropper.dropped, "tab reorder drag start: the application retires the TabControl in its request");
        view.Frame();
        view.Settle();
    }
}

// ---- The page's paint ends the drag or drops its picture ------------------------------------------------------------------------
// A control of the dragged tab's page whose Paint runs the application's code once.
class PagePaintAction final : public DxUi::Panel
{
public:
    using Action = void (*)(TabView&);

    PagePaintAction()                                  = default;
    PagePaintAction(const PagePaintAction&)            = delete;
    PagePaintAction& operator=(const PagePaintAction&) = delete;
    PagePaintAction(PagePaintAction&&)                 = delete;
    PagePaintAction& operator=(PagePaintAction&&)      = delete;
    ~PagePaintAction() override                        = default;

    void Arm(TabView& view, Action action) noexcept
    {
        _view   = &view;
        _action = action;
    }
    void Paint(DxUi::ControlHost&) const override
    {
        // Nothing of this control is read after the action, which may destroy it.
        if (const Action action = std::exchange(_action, nullptr))
            action(*_view);
    }

private:
    TabView* _view         = nullptr;
    mutable Action _action = nullptr;
};

enum class PagePaintLeaves : uint8_t
{
    NoDrag,     // the drag ended with its picture
    ItsTravel,  // the drag ended, and its picture goes to the slot
    ItsPicture, // the drag goes on and its picture is made again
};

// `action` runs while the page is painted, in a whole frame of a drag that shows its picture: after the strip is painted and before
// the picture is drawn. The frame ends, draws nothing that was freed and holds no picture; it asks another frame, which shows,
// pixel for pixel, what a view shows where the same is done between two frames (without a drag, where the drag ended).
inline void TestTabLiftedPicturePagePaint(GraphicsFixture& gpu, const char* what, PagePaintAction::Action action, PagePaintLeaves leaves)
{
    const auto check = [what](bool ok, const char* text) { Check(ok, std::format("tab lifted picture page paint ({}): {}", what, text).c_str()); };
    TabView view(gpu);
    auto* const hook = static_cast<DxUi::Panel*>(view.tabs->GetSelectedPage())->AddChild<PagePaintAction>();
    hook->SetBounds(D2D1::RectF(200.0f, 70.0f, 220.0f, 90.0f));
    view.Frame();
    view.Settle();
    view.Start(0u);
    view.Move(view.Past(1u));
    view.Settle();
    const uint64_t held = LiftedBytes(view);
    check(held != 0u && ! view.TickRequested(), "a drag at rest with its picture");

    hook->Arm(view, action);
    view.view.MarkDirty();
    // The frame verifier paints a frame's scene again, which this frame's own paint has changed: off for this frame alone.
    const bool verifies = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const HRESULT frame = view.view.Prepare(view.width, view.height, view.dpi);
    DxUi::Detail::SetPaintRegionVerificationForTest(verifies);
    view.view.SetVisible(true); // nothing for a view that is not hidden
    const bool asksAnother = view.view.NeedsPreparation() || view.TickRequested();
    std::cout << "tab lifted picture page paint (" << what << "): the frame returned " << std::hex << static_cast<uint32_t>(frame) << std::dec << ", "
              << LiftedBytes(view) << " bytes held, asks another " << asksAnother << std::endl;
    check(frame == S_OK || frame == E_ABORT, "the frame ends");
    check((LiftedBytes(view) != 0u) == (leaves == PagePaintLeaves::ItsTravel), "the picture is released in the frame, or travels after it");
    check(asksAnother, "a frame without the tab is not the last one");
    view.Frame();
    view.Settle();
    if (leaves == PagePaintLeaves::ItsPicture)
    {
        // The same change between two frames of the same drag.
        TabView twin(gpu);
        twin.Start(0u);
        twin.Move(twin.Past(1u));
        twin.Settle();
        action(twin);
        twin.view.MarkDirty();
        twin.Frame();
        twin.Settle();
        check(LiftedBytes(view) == held && view.Pixels() == twin.Pixels(), "the next frames show the drag, its picture made again");
        static_cast<void>(twin.tabs->OnMouseUp(twin.Host(), twin.At(twin.Past(1u)), false, 0u));
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
        view.Settle();
        check(view.Model() == L"Bravo,Alpha,Charlie,Delta", "the drop moves the tab");
        return;
    }
    check(LiftedBytes(view) == 0u && ! view.TickRequested() && ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "nothing of the drag is left");
    // The same change in a view whose tab was pressed and let go.
    TabView still(gpu);
    static_cast<void>(still.tabs->OnMouseDown(still.Host(), still.At(still.Mid(0u)), false, 0u));
    static_cast<void>(still.tabs->OnMouseUp(still.Host(), still.At(still.Mid(0u)), false, 0u));
    still.Settle();
    action(still);
    still.view.SetVisible(true);
    still.Frame();
    still.Settle();
    check(view.Pixels() == still.Pixels(), "the next frame shows the strip at rest");
}
inline void TestTabLiftedPicturePagePaintRetitles(GraphicsFixture& gpu)
{
    TestTabLiftedPicturePagePaint(gpu, "a tab retitled", [](TabView& v) { v.tabs->SetTabTitle(1u, L"Other"); }, PagePaintLeaves::NoDrag);
}
inline void TestTabLiftedPicturePagePaintTurnsReorderingOff(GraphicsFixture& gpu)
{
    TestTabLiftedPicturePagePaint(gpu, "reordering turned off", [](TabView& v) { v.tabs->SetTabReorderingEnabled(false); }, PagePaintLeaves::ItsTravel);
}
inline void TestTabLiftedPicturePagePaintHidesTheView(GraphicsFixture& gpu)
{
    TestTabLiftedPicturePagePaint(gpu, "the view hidden", [](TabView& v) { v.view.SetVisible(false); }, PagePaintLeaves::NoDrag);
}
// The picture alone goes, as where a window is hidden: nothing else asks for a repaint.
inline void TestTabLiftedPicturePagePaintDropsThePictures(GraphicsFixture& gpu)
{
    TestTabLiftedPicturePagePaint(
        gpu, "the pictures dropped", [](TabView& v) { DxUi::PageTransitionAccess::LandUnseenPictures(v.Host()); }, PagePaintLeaves::ItsPicture);
}

// The tab a pointer drag passes glides back under the picture: in each of those frames the picture's pixels where the two overlap
// are those it has once the tab has landed away from it, and never the tab's, which are others there. Both flows, 100 and 150%.
inline void TestTabLiftedPictureCoversTheTabsGlidingPast(GraphicsFixture& gpu)
{
    for (const bool rtl : {false, true})
        for (const float dpi : {96.0f, 144.0f})
        {
            const auto check = [&](bool ok, const char* text)
            { Check(ok, std::format("tab lifted picture over a gliding tab ({} DPI, {}): {}", dpi, rtl ? "right to left" : "left to right", text).c_str()); };
            TabView view(gpu, dpi, rtl);
            const float scale = dpi / 96.0f;
            const auto device = [scale](float dip) { return std::lround(dip * scale); };
            const auto pixel  = [&view](const std::vector<uint8_t>& pixels, long x, long y)
            {
                const size_t offset = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
                return std::array<uint8_t, 3u>{pixels[offset], pixels[offset + 1u], pixels[offset + 2u]};
            };
            const std::vector<uint8_t> before = view.Pixels(); // Bravo at rest, nothing over it
            view.Start(0u);
            view.Move(view.Past(1u));
            const D2D1_RECT_F at = DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs);
            struct Sample
            {
                std::vector<uint8_t> pixels;
                D2D1_RECT_F bravo;
            };
            std::vector<Sample> frames;
            view.Frame();
            for (size_t frame = 0u; frame < 300u && view.TickRequested(); ++frame)
            {
                if (std::fabs(view.Drawn(1u) - view.Rest(1u)) >= 1.0f)
                    frames.push_back(Sample{view.Pixels(), view.tabs->DebugGetDrawnTabRect(1u)});
                view.Advance(16u);
            }
            const std::vector<uint8_t> landed = view.Pixels();
            check(LiftedBytes(view) != 0u && DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs).left == at.left, "the picture is held in one place");
            // Inside the picture's edges, its rounded corners left out.
            const long top = device(at.top + 5.0f), bottom = device(at.bottom - 5.0f);
            size_t under = 0u, told = 0u, showing = 0u;
            for (const Sample& sample : frames)
            {
                const long left  = device((std::max)(at.left + 9.0f, sample.bravo.left + 1.0f));
                const long right = device((std::min)(at.right - 9.0f, sample.bravo.right - 1.0f));
                const long shift = device(sample.bravo.left - view.rest[1].left);
                under += right > left ? 1u : 0u;
                for (long y = top; y < bottom; ++y)
                    for (long x = left; x < right; ++x)
                    {
                        const auto picture = pixel(landed, x, y);
                        told += pixel(before, x - shift, y) != picture ? 1u : 0u;
                        showing += pixel(sample.pixels, x, y) != picture ? 1u : 0u;
                    }
            }
            std::cout << "tab lifted picture over a gliding tab (" << dpi << " DPI, rtl " << rtl << "): " << frames.size() << " frames, " << under
                      << " with the tab under the picture, " << told << " pixels tell the two apart, " << showing << " are not the picture's\n";
            check(under >= 2u && told > 0u, "the tab passes under the picture and looks different there");
            check(showing == 0u, "the picture is drawn above it");
            static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
            view.Settle();
        }
}

// Lifted and over its slot, the dragged tab's picture is the tab at rest there, pixel for pixel but for its rounded corners over
// its shadow and its sides in the strip's last row: nothing of the tab shifts at the lift or at the landing. The pictures of one tab
// in two slots may differ: the card is on whole device pixels, but a slot starts where the widths of the titles before it put it,
// between two pixels, and the title is drawn at that place, so its edges are shaded otherwise. The tab at rest differs the same way.
inline void TestTabLiftedPictureEqualsTheTabInItsSlot(GraphicsFixture& gpu)
{
    for (const float dpi : {96.0f, 144.0f})
    {
        TabView view(gpu, dpi);
        const float scale = dpi / 96.0f;
        const auto device = [scale](float dip) { return std::lround(dip * scale); };
        const auto pixel  = [&view](const std::vector<uint8_t>& pixels, long x, long y)
        {
            const size_t offset = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
            return std::array<uint8_t, 3u>{pixels[offset], pixels[offset + 1u], pixels[offset + 2u]};
        };
        // A second tab wider than the narrowest: its title's width, seldom whole, puts the slot after it between two pixels.
        view.tabs->SetTabTitle(1u, L"Bravo with a longer title");
        view.Frame();
        view.Settle();
        for (size_t index = 0u; index < view.rest.size(); ++index)
            view.rest[index] = view.tabs->DebugGetTabRect(index);
        std::vector<uint8_t> firstPicture;
        long firstLeft = 0;
        for (const size_t slot : {0u, 1u})
        {
            if (slot == 1u)
            {
                view.Start(0u);
                view.Move(view.Past(1u));
                static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
                view.Settle();
                Check(view.Model() == L"Bravo with a longer title,Alpha,Charlie,Delta", "tab lifted picture in its slot: Alpha is in the second slot");
                for (size_t index = 0u; index < view.rest.size(); ++index)
                    view.rest[index] = view.tabs->DebugGetTabRect(index);
            }
            // The tab at rest, pressed and released where the drag will press it; then its picture, back over its slot.
            static_cast<void>(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(slot)), false, 0u));
            static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(slot)), false, 0u));
            view.Settle();
            view.Frame();
            const std::vector<uint8_t> rest = view.Pixels();
            view.Start(slot);
            view.Move(view.Mid(slot));
            view.Settle();
            view.Frame();
            const std::vector<uint8_t> held = view.Pixels();
            const D2D1_RECT_F tab           = view.rest[slot];
            Check(LiftedBytes(view) != 0u && std::fabs(LiftedLeft(view) - tab.left) * scale < 0.01f, "tab lifted picture in its slot: it is over its slot");
            const long left = device(tab.left), right = device(tab.right), top = device(tab.top), bottom = device(tab.bottom);
            const long corner = device(9.0f);
            size_t inside = 0u, corners = 0u, other = 0u;
            for (long y = top; y < bottom; ++y)
                for (long x = left; x < right; ++x)
                {
                    const bool inner = x >= left + corner && x < right - corner;
                    // Its rounded corners are over its shadow, and its sides run down to the strip's last row.
                    const bool chrome = ! inner && (y < top + device(5.0f) || y >= bottom - device(1.0f));
                    (chrome ? corners : inside) += pixel(rest, x, y) != pixel(held, x, y) ? 1u : 0u;
                    if (slot == 1u && inner && y >= top + device(2.0f))
                        other += pixel(held, x, y) != pixel(firstPicture, firstLeft + (x - left), y) ? 1u : 0u;
                }
            std::cout << "tab lifted picture in slot " << slot << " (" << dpi << " DPI): the tab from " << tab.left * scale << " to " << tab.right * scale
                      << " px; picture and tab at rest differ by " << inside << " pixels, and " << corners << " at the corners; " << other
                      << " pixels from the first slot's picture\n";
            Check(inside == 0u, "tab lifted picture in its slot: it is the tab at rest there");
            firstPicture = held;
            firstLeft    = left;
            static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(slot)), false, 0u));
            view.Settle();
        }
    }
}

// What a move repaints: nothing where the picture stays at the same device pixel, or at the strip's edge that already holds it;
// without a picture (over the snapshot budget) nothing within the slot, and the drag previews and drops as before pictures.
inline void TestTabLiftedPictureRepaintsOnlyWhatMoves(GraphicsFixture& gpu)
{
    const auto paints = [](TabView& view, float x)
    {
        PagePaints count{view.tabs, 0u};
        DxUi::Detail::SetPaintObserverForTest(&PagePaints::Observe, &count);
        view.Move(x);
        view.Frame();
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        return count.paints;
    };
    {
        TabView view(gpu);
        view.Start(0u);
        const size_t moved     = paints(view, view.Mid(0u) + 20.0f);
        const size_t samePixel = paints(view, view.Mid(0u) + 20.2f);
        const size_t toEdge    = paints(view, -500.0f);
        const size_t pastEdge  = paints(view, -600.0f);
        std::cout << "tab lifted picture repaints: a move " << moved << ", within a pixel " << samePixel << ", to the edge " << toEdge << ", past it "
                  << pastEdge << '\n';
        Check(LiftedBytes(view) != 0u && moved == 1u && toEdge == 1u, "tab lifted picture repaints: a move that shifts it repaints the strip once");
        Check(samePixel == 0u, "tab lifted picture repaints: a move smaller than a device pixel repaints nothing");
        Check(pastEdge == 0u, "tab lifted picture repaints: a move the strip's edge clamps repaints nothing");
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(-600.0f), false, 0u));
    }
    DxUi::Detail::SetPageSnapshotBudgetForTest(uint64_t{1u});
    {
        TabView view(gpu);
        TabChanger watcher;
        watcher.Watch(view);
        view.Start(0u);
        const size_t within = paints(view, view.Mid(0u) + 12.0f);
        const size_t slot   = paints(view, view.Past(1u));
        std::cout << "tab lifted picture repaints: without a picture, within the slot " << within << ", to another slot " << slot << '\n';
        const uint64_t bytes = LiftedBytes(view);
        view.Settle();
        const bool previewed = view.Rest(0u) > view.Rest(1u);
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Past(1u)), false, 0u));
        view.Settle();
        DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt);
        Check(bytes == 0u, "tab lifted picture repaints: over the budget there is no picture");
        Check(within == 0u && slot == 1u, "tab lifted picture repaints: without a picture only a slot change repaints");
        Check(previewed && watcher.moves.size() == 1u && view.Model() == L"Bravo,Alpha,Charlie,Delta" &&
                  ! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs),
              "tab lifted picture repaints: without a picture the drag previews and drops once");
    }
}

// A TabControl that is pressed but never dragged holds nothing of a drag; one destroyed in mid-drag, with its view or taken by
// its parent, leaves nothing behind (what that proves is seen under the sanitizer).
inline void TestTabLiftedPictureNeverDraggedAndDestroyed(GraphicsFixture& gpu)
{
    {
        TabView view(gpu);
        Check(! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs) && LiftedBytes(view) == 0u, "tab lifted picture: a new strip holds no motion block");
        Check(view.tabs->OnMouseDown(view.Host(), view.At(view.Mid(0u)), false, 0u), "tab lifted picture: a press");
        Check(view.tabs->OnMouseMove(view.Host(), view.At(view.Mid(0u) + 3.0f), 0u) && LiftedBytes(view) == 0u,
              "tab lifted picture: a move under the threshold makes no picture");
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(0u) + 3.0f), false, 0u));
        view.Settle();
        Check(! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "tab lifted picture: a strip never dragged holds no motion block at rest");
    }
    for (const bool removed : {false, true})
    {
        TabView view(gpu);
        view.Start(0u);
        view.Move(view.Past(1u));
        view.Advance(16u);
        Check(LiftedBytes(view) != 0u, "tab lifted picture: destroyed in mid-drag, a picture before");
        if (removed)
        {
            auto* const root = static_cast<DxUi::Panel*>(view.Host().GetRoot());
            view.tabs        = nullptr;
            root->ClearChildren();
            view.Frame();
            Check(view.Settle() < 300u, "tab lifted picture: the view goes on without the strip");
        } // else the view goes with the drag in progress
    }
}

// High Contrast: a border around the picture and no shadow beside it; elsewhere the shadow falls beside it.
inline void TestTabLiftedPictureHighContrast(GraphicsFixture& gpu)
{
    for (const bool highContrast : {false, true})
    {
        TabView view(gpu);
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.highContrast       = highContrast;
        theme.border             = D2D1::ColorF(0.0f, 1.0f, 0.0f);
        view.Host().SetTheme(theme);
        view.Frame();
        view.Settle();
        view.Start(3u);
        view.Move(view.Mid(3u) + 40.0f);
        view.Settle();
        view.Frame();
        const std::vector<uint8_t> pixels = view.Pixels();
        const auto pixel                  = [&](float x)
        {
            const size_t offset = (static_cast<size_t>(view.y) * view.width + static_cast<size_t>(x)) * 4u;
            return std::array<int, 3u>{pixels[offset + 2u], pixels[offset + 1u], pixels[offset]};
        };
        const float left  = LiftedLeft(view);
        const auto strip  = pixel(396.0f);
        const auto beside = pixel(left - 2.0f);
        const auto edge   = pixel(left);
        std::cout << "tab lifted picture (high contrast " << highContrast << "): strip " << strip[1] << ", beside " << beside[1] << ", edge " << edge[0] << ' '
                  << edge[1] << ' ' << edge[2] << '\n';
        Check(LiftedBytes(view) != 0u && left > view.rest[3].left + 30.0f, "tab lifted picture high contrast: a picture away from the slot");
        Check((beside == strip) == highContrast, "tab lifted picture high contrast: no shadow falls beside it there, one does elsewhere");
        Check(! highContrast || edge == std::array<int, 3u>{0, 255, 0}, "tab lifted picture high contrast: its edge is the border");
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(3u)), false, 0u));
    }
}

// Under both forms of reduced motion the picture follows the pointer, asks no tick for it, and goes at the drop.
inline void TestTabLiftedPictureReducedMotionFollowsThePointer(GraphicsFixture& gpu)
{
    for (const DxUi::MotionMode form : {DxUi::MotionMode::Reduce, DxUi::MotionMode::Remove})
    {
        TabView view(gpu);
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = true;
        theme.reducedMotionForm  = form;
        view.Host().SetTheme(theme);
        view.Frame();
        view.Settle();
        view.Start(0u);
        const float grab = view.Mid(0u) - view.rest[0].left;
        for (const float x : {view.Mid(0u) + 20.0f, view.Past(1u), view.Past(2u), view.Mid(1u)})
        {
            view.Move(x);
            Check(LiftedBytes(view) != 0u && std::fabs(x - LiftedLeft(view) - grab) <= 0.501f && ! view.TickRequested(),
                  "tab lifted picture reduced motion: it follows the pointer at once and asks no tick");
            view.Frame();
        }
        static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(view.Mid(1u)), false, 0u));
        Check(LiftedBytes(view) == 0u, "tab lifted picture reduced motion: the drop releases it at once");
        view.Settle();
        Check(! DxUi::PageTransitionAccess::TabMotionHeld(*view.tabs), "tab lifted picture reduced motion: nothing is held");
    }
}

// An overflowing strip that scrolls under a pointer resting at its edge: the tabs move, the picture stays inside the viewport
// where the pointer holds it, on whole device pixels, and covers no overflow button.
inline void TestTabLiftedPictureStaysWhileTheStripScrolls(GraphicsFixture& gpu)
{
    TabView view(gpu);
    view.tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 260.0f, 120.0f));
    view.Frame();
    view.Settle();
    for (size_t index = 0u; index < view.rest.size(); ++index)
        view.rest[index] = view.tabs->DebugGetTabRect(index);
    view.Start(0u);
    const auto picture = [&] { return DxUi::PageTransitionAccess::TabLiftedPictureRect(*view.tabs); };
    const auto buttons = [&]
    {
        const std::vector<uint8_t> pixels = view.Pixels();
        std::vector<uint8_t> columns; // the 20 DIP at the strip's end, over the forward button
        for (float y = view.rest[0].top; y < view.rest[0].bottom - 1.0f; y += 1.0f)
        {
            const auto from = pixels.begin() + static_cast<ptrdiff_t>((static_cast<size_t>(y) * view.width + 238u) * 4u);
            columns.insert(columns.end(), from, from + 80);
        }
        return columns;
    };
    const std::vector<uint8_t> buttonBefore = buttons();
    view.Move(258.0f);
    view.Frame();
    const float held   = picture().left;
    const float before = view.Rest(3u);
    size_t moved       = 0u;
    for (size_t frame = 0u; frame < 200u && view.TickRequested(); ++frame)
    {
        const float was = view.Rest(3u);
        view.Advance(16u);
        moved += view.Rest(3u) != was ? 1u : 0u;
        Check(LiftedBytes(view) != 0u && std::fabs(picture().left - held) < 0.01f, "tab lifted picture scroll: it stays where the pointer holds it");
    }
    std::cout << "tab lifted picture scroll: " << moved << " frames scrolled, the last tab from " << before << " to " << view.Rest(3u) << ", picture " << held
              << " to " << picture().right << '\n';
    Check(moved >= 3u && ! view.TickRequested(), "tab lifted picture scroll: the strip scrolled to its end and stopped");
    Check(picture().right < 240.0f && buttons() == buttonBefore, "tab lifted picture scroll: it covers no overflow button");
    static_cast<void>(view.tabs->OnMouseUp(view.Host(), view.At(258.0f), false, 0u));
}

// The travel of a dropped or cancelled tab's picture: defined in Embedded.Tests.TabTravel.h.
inline void TestTabTravelGoesToTheSlot(GraphicsFixture& gpu);
inline void TestTabTravelAFrameWithNoTickStopsAtTheSlot(GraphicsFixture& gpu);
inline void TestTabTravelLeavesAGapThenTheTab(GraphicsFixture& gpu);
inline void TestTabTravelIsDrawnWhereItIs(GraphicsFixture& gpu);
inline void TestTabTravelHighContrast(GraphicsFixture& gpu);
inline void TestTabTravelTheStripIsFinal(GraphicsFixture& gpu);
inline void TestTabTravelEveryOtherEndReleasesIt(GraphicsFixture& gpu);
inline void TestTabTravelANewPressLandsIt(GraphicsFixture& gpu);
inline void TestTabTravelReducedMotionLandsAtOnce(GraphicsFixture& gpu);
inline void TestTabTravelFramesCostNothing(GraphicsFixture& gpu);
inline void TestTabTravelProbeForgetsTheField(GraphicsFixture& gpu);
inline void TestTabTravelLetsTheApplicationRetireTheTabs(GraphicsFixture& gpu);

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestTabReorderGlidePassedTabGlidesAndLands", &TestTabReorderGlidePassedTabGlidesAndLands},
    {L"TestTabReorderGlideTurnsRoundWithoutAStep", &TestTabReorderGlideTurnsRoundWithoutAStep},
    {L"TestTabReorderGlideSeveralTabsAndHiddenSkipped", &TestTabReorderGlideSeveralTabsAndHiddenSkipped},
    {L"TestTabReorderGlideReducedMotionLandsAtOnce", &TestTabReorderGlideReducedMotionLandsAtOnce},
    {L"TestTabReorderGlideFramesCostNothing", &TestTabReorderGlideFramesCostNothing},
    {L"TestTabReorderGlideRegionFramesMatchWholeFrames", &TestTabReorderGlideRegionFramesMatchWholeFrames},
    {L"TestTabReorderGlideEveryEndLeavesNothing", &TestTabReorderGlideEveryEndLeavesNothing},
    {L"TestTabReorderGlideHitTestingReadsRest", &TestTabReorderGlideHitTestingReadsRest},
    {L"TestTabReorderGlideCausesLetTheApplicationRetireTheTabs", &TestTabReorderGlideCausesLetTheApplicationRetireTheTabs},
    {L"TestTabReorderGlideRestingRingStaysInTheStrip", &TestTabReorderGlideRestingRingStaysInTheStrip},
    {L"TestTabReorderGlideAsksNothingOfAHostTheControlLeft", &TestTabReorderGlideAsksNothingOfAHostTheControlLeft},
    {L"TestTabReorderGlideClosePressEndsWhenItsFocusCallbackHidesTheTab", &TestTabReorderGlideClosePressEndsWhenItsFocusCallbackHidesTheTab},
    {L"TestTabReorderGlideReadsTheControlAgainAfterEachRequest", &TestTabReorderGlideReadsTheControlAgainAfterEachRequest},
    {L"TestTabReorderGlideRightReleaseLeavesTheGlide", &TestTabReorderGlideRightReleaseLeavesTheGlide},
    {L"TestTabReorderGlideDropActsOnTheDraggedTabOrOnNothing", &TestTabReorderGlideDropActsOnTheDraggedTabOrOnNothing},
    {L"TestTabReorderGlideReleaseClosesOnlyThePressedTab", &TestTabReorderGlideReleaseClosesOnlyThePressedTab},
    {L"TestTabReorderGlideCallbackNamesTheMovedTab", &TestTabReorderGlideCallbackNamesTheMovedTab},
    {L"TestTabReorderGlideCausesRepaintTheWholeControl", &TestTabReorderGlideCausesRepaintTheWholeControl},
    {L"TestTabReorderAutoScrollLetsTheApplicationRetireTheTabs", &TestTabReorderAutoScrollLetsTheApplicationRetireTheTabs},
    {L"TestTabReorderGlideKeyMoveGlidesAndLands", &TestTabReorderGlideKeyMoveGlidesAndLands},
    {L"TestTabReorderGlideKeyMoveLetsTheApplicationRetireTheTabs", &TestTabReorderGlideKeyMoveLetsTheApplicationRetireTheTabs},
    {L"TestTabReorderGlideChromeKeepsItsPlaceWhenTheSelectionMoves", &TestTabReorderGlideChromeKeepsItsPlaceWhenTheSelectionMoves},
    {L"TestTabReorderGlideKeyMovePaintsTheSelectedTabLast", &TestTabReorderGlideKeyMovePaintsTheSelectedTabLast},
    {L"TestTabReorderGlideKeyMoveRegionFramesMatchWholeFrames", &TestTabReorderGlideKeyMoveRegionFramesMatchWholeFrames},
    {L"TestTabReorderGlideKeyMoveRingStaysInTheStrip", &TestTabReorderGlideKeyMoveRingStaysInTheStrip},
    {L"TestTabReorderGlideKeyMoveThatScrollsLandsAtOnce", &TestTabReorderGlideKeyMoveThatScrollsLandsAtOnce},
    {L"TestTabReorderGlideKeyMoveStartsTwoSprings", &TestTabReorderGlideKeyMoveStartsTwoSprings},
    {L"TestTabReorderGlideKeyMoveEveryStrip", &TestTabReorderGlideKeyMoveEveryStrip},
    {L"TestTabReorderGlideKeyMoveDuringADropsGlide", &TestTabReorderGlideKeyMoveDuringADropsGlide},
    {L"TestTabReorderGlideKeyMoveKeepsTheHover", &TestTabReorderGlideKeyMoveKeepsTheHover},
    {L"TestTabLiftedPictureFollowsThePointer", &TestTabLiftedPictureFollowsThePointer},
    {L"TestTabLiftedPictureLeavesAGap", &TestTabLiftedPictureLeavesAGap},
    {L"TestTabLiftedPictureCoversTheTabsGlidingPast", &TestTabLiftedPictureCoversTheTabsGlidingPast},
    {L"TestTabLiftedPictureEqualsTheTabInItsSlot", &TestTabLiftedPictureEqualsTheTabInItsSlot},
    {L"TestTabLiftedPictureMovesCostNothing", &TestTabLiftedPictureMovesCostNothing},
    {L"TestTabPicturesAreCountedInTheStatistics", &TestTabPicturesAreCountedInTheStatistics},
    {L"TestTabLiftedPictureEveryEndReleasesIt", &TestTabLiftedPictureEveryEndReleasesIt},
    {L"TestTabLiftedPictureDragEndsInsideATick", &TestTabLiftedPictureDragEndsInsideATick},
    {L"TestTabLiftedPictureDpiChangeEndsTheDrag", &TestTabLiftedPictureDpiChangeEndsTheDrag},
    {L"TestTabLiftedPictureComesBackWithAStillPointer", &TestTabLiftedPictureComesBackWithAStillPointer},
    {L"TestTabLiftedPictureEveryThemeColorMakesItAgain", &TestTabLiftedPictureEveryThemeColorMakesItAgain},
    {L"TestTabLiftedPictureAnotherTabSelected", &TestTabLiftedPictureAnotherTabSelected},
    {L"TestTabLiftedPictureSecondPressEndsTheDrag", &TestTabLiftedPictureSecondPressEndsTheDrag},
    {L"TestTabLiftedPictureSecondPressReadsTheControlAgain", &TestTabLiftedPictureSecondPressReadsTheControlAgain},
    {L"TestTabReorderDragStartLetsTheApplicationRetireTheTabs", &TestTabReorderDragStartLetsTheApplicationRetireTheTabs},
    {L"TestTabLiftedPicturePagePaintRetitles", &TestTabLiftedPicturePagePaintRetitles},
    {L"TestTabLiftedPicturePagePaintTurnsReorderingOff", &TestTabLiftedPicturePagePaintTurnsReorderingOff},
    {L"TestTabLiftedPicturePagePaintHidesTheView", &TestTabLiftedPicturePagePaintHidesTheView},
    {L"TestTabLiftedPicturePagePaintDropsThePictures", &TestTabLiftedPicturePagePaintDropsThePictures},
    {L"TestTabLiftedPictureRepaintsOnlyWhatMoves", &TestTabLiftedPictureRepaintsOnlyWhatMoves},
    {L"TestTabLiftedPictureNeverDraggedAndDestroyed", &TestTabLiftedPictureNeverDraggedAndDestroyed},
    {L"TestTabLiftedPictureHighContrast", &TestTabLiftedPictureHighContrast},
    {L"TestTabLiftedPictureReducedMotionFollowsThePointer", &TestTabLiftedPictureReducedMotionFollowsThePointer},
    {L"TestTabLiftedPictureStaysWhileTheStripScrolls", &TestTabLiftedPictureStaysWhileTheStripScrolls},
    {L"TestTabTravelGoesToTheSlot", &TestTabTravelGoesToTheSlot},
    {L"TestTabTravelAFrameWithNoTickStopsAtTheSlot", &TestTabTravelAFrameWithNoTickStopsAtTheSlot},
    {L"TestTabTravelLeavesAGapThenTheTab", &TestTabTravelLeavesAGapThenTheTab},
    {L"TestTabTravelIsDrawnWhereItIs", &TestTabTravelIsDrawnWhereItIs},
    {L"TestTabTravelHighContrast", &TestTabTravelHighContrast},
    {L"TestTabTravelTheStripIsFinal", &TestTabTravelTheStripIsFinal},
    {L"TestTabTravelEveryOtherEndReleasesIt", &TestTabTravelEveryOtherEndReleasesIt},
    {L"TestTabTravelANewPressLandsIt", &TestTabTravelANewPressLandsIt},
    {L"TestTabTravelReducedMotionLandsAtOnce", &TestTabTravelReducedMotionLandsAtOnce},
    {L"TestTabTravelFramesCostNothing", &TestTabTravelFramesCostNothing},
    {L"TestTabTravelProbeForgetsTheField", &TestTabTravelProbeForgetsTheField},
    {L"TestTabTravelLetsTheApplicationRetireTheTabs", &TestTabTravelLetsTheApplicationRetireTheTabs},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-tab-reorder-glide <name|all>: returns 1 for an unknown name.
inline int Run(GraphicsFixture& gpu, std::wstring_view name)
{
    bool ran = false;
    for (const auto& [testName, test] : kTests)
    {
        if (name == L"all" || name == testName)
        {
            test(gpu);
            ran = true;
        }
    }
    if (! ran)
        std::wcerr << L"unknown tab reorder glide test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace TabReorderGlideTests
