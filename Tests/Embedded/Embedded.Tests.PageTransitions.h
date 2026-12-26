#pragma once
// Page transitions drawn from content (plan item W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page transitions") on the embedded
// host, WARP. Included once from Embedded.Tests.Embedded.cpp after the incremental-parity scene, the performance fixtures and
// the allocation instrument; uses Check and Hr from there. The Embedded suite runs it, and alone with --test-page-transitions
// (DXUI_PAGE_TRANSITION_TEST=<name> runs one test alone). The gate:
// - TestFirstFrameEqualsLivePaint (rule 2): at progress 0 the frame drawn from the snapshots equals the live frame it replaces
//   within 1 level, on partially covered pixels only, with and without a connected element, at whole and fractional
//   positions, at 96 and 144 DPI.
// - TestFx11SlideCreatesNoLayerAndAllocatesNothing: FX11's PageHost slide at every rate: 0 CreateLayer in every animated frame
//   after the first, 0 allocations in each of them that lays out no new string (the landing frame included; all allocations
//   printed); TestSlideFramesAllocateNothing: the slide's ticks and paints allocate nothing.
// - TestRetargetOverBudgetKeepsEverythingShown (the conductor's decision 3): the retarget composite at a reduced scale.
// - TestRetargetKeepsPositionAndVelocity (rule 6): SetPage mid-flight, twice: the picture shown does not jump (position step at
//   most 0.5 device pixel, the frame after equal to the frame before), the velocity is continuous.
// - TestSourceDestroyedMidFlight, TestOutgoingRemovedAndHostDetachedMidFlight (rule 7).
// - TestReduceCrossFadesAndRemoveLands, TestReduceInterruptKeepsWhatIsShown and TestThemeFormTurnsUnderAPageChange (rule 9,
//   W5.14): the forms of reduced motion, selected by the theme.
// - TestSnapshotBudgetBothSides (rule 5), TestSizeDpiAndDeviceChangesLand (rule 8), TestPageTransitionParity (rule 10).
// - TestFx11SlideKeepsTextRowsOnTheBorderRows (W5.13): in every frame of a slow FX11 slide, at 100, 125, 150 and 175%, the text's first
//   ink row is as far under its box's border row as at rest (the slide is horizontal: its rows cannot move).
// - TestPageChangeIsOneCurvePageMotion (W5.4 slice two): the control motion catalog's gate for the page change.
// Built with DXUI_W56_BEFORE defined, it compiles against the library before W5.6 (only the checks that read W5.6's state are
// left out): how each test was seen failing on the old code.
#if ! defined(DXUI_W56_BEFORE)
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.PageTransition.h"
#endif
#include "Support.Tests.PageTransitions.h"
#include "Support/WorkCounters.h"

#include <d2d1_1.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PageTransitionTests
{
constexpr UINT kWidth  = 320u;
constexpr UINT kHeight = 200u;

// A page of a card, a caption, a button and the connected button ("hero"), placed inside `bounds`; `index` moves the
// connected button. `hero` receives it.
[[nodiscard]] inline std::unique_ptr<DxUi::Panel> MakePage(const D2D1_RECT_F& bounds, size_t index, DxUi::Button** hero = nullptr)
{
    const D2D1_RECT_F b = bounds;
    auto page           = std::make_unique<DxUi::Panel>();
    page->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(b.left + 4.0f, b.top + 4.0f, b.right - 4.0f, b.bottom - 4.0f));
    page->AddChild<DxUi::Label>(L"Page " + std::to_wstring(index))->SetBounds(D2D1::RectF(b.left + 12.0f, b.top + 10.0f, b.right - 12.0f, b.top + 34.0f));
    page->AddChild<DxUi::Button>(L"Continue")->SetBounds(D2D1::RectF(b.left + 12.0f, b.bottom - 44.0f, b.left + 120.0f, b.bottom - 12.0f));
    auto* button     = page->AddChild<DxUi::Button>(L"Open");
    const float left = b.left + 16.0f + static_cast<float>((index * 131u) % 150u);
    const float top  = b.top + 44.0f + static_cast<float>((index * 37u) % 70u);
    button->SetBounds(D2D1::RectF(left, top, left + 100.0f + static_cast<float>(index % 2u) * 30.0f, top + 34.0f));
    button->SetPrimary(true);
    button->SetConnectedAnimationKey(L"hero");
    if (hero)
        *hero = button;
    return page;
}

// An embedded WARP view: a card behind everything (the backdrop the pages compose over) and a PageHost holding page 0.
struct PageView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root       = nullptr;
    DxUi::PageHost* pages   = nullptr;
    DxUi::Panel* firstPage  = nullptr;
    DxUi::Button* firstHero = nullptr;
    D2D1_RECT_F bounds{};
    UINT width       = kWidth;
    UINT height      = kHeight;
    float dpi        = 96.0f;
    uint64_t clockMs = 1'000'000u;

    PageView(GraphicsFixture& device,
             const D2D1_RECT_F& pageBounds,
             UINT widthPx       = kWidth,
             UINT heightPx      = kHeight,
             float dpiValue     = 96.0f,
             bool reducedMotion = false)
        : gpu(device),
          bounds(pageBounds),
          width(widthPx),
          height(heightPx),
          dpi(dpiValue)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.6 graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.6 attach");
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reducedMotion;
        view.Controls().SetTheme(theme);
        auto panel = std::make_unique<DxUi::Panel>();
        root       = panel.get();
        root->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(2.0f, 2.0f, 4000.0f, 4000.0f));
        pages = root->AddChild<DxUi::PageHost>();
        pages->SetBounds(bounds);
        auto page = MakePage(bounds, 0u, &firstHero);
        firstPage = page.get();
        pages->SetPage(std::move(page));
        view.Controls().SetRoot(std::move(panel));
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
    }
    PageView(const PageView&)            = delete;
    PageView& operator=(const PageView&) = delete;
    PageView(PageView&&)                 = delete;
    PageView& operator=(PageView&&)      = delete;
    ~PageView()                          = default;

    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "W5.6 prepare");
    }
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    void Change(size_t index, bool connected)
    {
        pages->SetPage(MakePage(bounds, index), connected ? L"hero" : L"");
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        Frame();
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "W5.6 surface read");
        Check(surface.widthPx == width && surface.heightPx == height, "W5.6 the surface has the view's size");
        return std::move(surface.bgraPixels);
    }
    [[nodiscard]] DxUi::PageHostDebugState State() const noexcept
    {
        return pages->DebugGetTransitionState(0u);
    }
};

struct PixelDifference
{
    size_t pixels      = 0u;
    int largestChannel = 0;
};

// DXUI_PAGE_TRANSITION_DUMP=1 prints the first differing pixels of each comparison (index, then BGRA of both).
[[nodiscard]] inline bool DumpRequested() noexcept
{
    static const bool requested = []() noexcept
    {
        char* value    = nullptr;
        size_t length  = 0u;
        const bool set = _dupenv_s(&value, &length, "DXUI_PAGE_TRANSITION_DUMP") == 0 && value != nullptr;
        std::free(value);
        return set;
    }();
    return requested;
}

[[nodiscard]] inline PixelDifference Compare(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) noexcept
{
    PixelDifference difference;
    if (a.size() != b.size())
        return PixelDifference{(std::max)(a.size(), b.size()) / 4u, 255};
    for (size_t offset = 0u; offset + 4u <= a.size(); offset += 4u)
    {
        int largest = 0;
        for (size_t channel = 0u; channel < 4u; ++channel)
            largest = (std::max)(largest, std::abs(static_cast<int>(a[offset + channel]) - static_cast<int>(b[offset + channel])));
        if (largest != 0)
        {
            if (difference.pixels < 20u && DumpRequested())
                std::cout << "  pixel " << (offset / 4u) << ": " << int(a[offset]) << ',' << int(a[offset + 1]) << ',' << int(a[offset + 2]) << ','
                          << int(a[offset + 3]) << " vs " << int(b[offset]) << ',' << int(b[offset + 1]) << ',' << int(b[offset + 2]) << ','
                          << int(b[offset + 3]) << '\n';
            ++difference.pixels;
        }
        difference.largestChannel = (std::max)(difference.largestChannel, largest);
    }
    return difference;
}

using PageTransitionScript::CoverageDifference;
using PageTransitionScript::WithinRule2;
[[nodiscard]] inline CoverageDifference CompareCoverage(const std::vector<uint8_t>& live, const std::vector<uint8_t>& drawn, UINT width, UINT height)
{
    return PageTransitionScript::CompareCoverage(live, drawn, width, height, DumpRequested());
}

// ---- Rule 2: the first snapshot frame equals the live frame ---------------------------------------------------------------

inline void TestFirstFrameEqualsLivePaint(GraphicsFixture& gpu)
{
    struct Case
    {
        float x;
        float y;
        float dpi;
    };
    // 100, 125, 150 and 175 % (96, 120, 144 and 168 DPI), at a whole and a fractional position.
    for (const Case place : {Case{0.0f, 0.0f, 96.0f},
                             Case{10.5f, 7.25f, 96.0f},
                             Case{0.0f, 0.0f, 120.0f},
                             Case{10.5f, 7.25f, 120.0f},
                             Case{0.0f, 0.0f, 144.0f},
                             Case{10.5f, 7.25f, 144.0f},
                             Case{0.0f, 0.0f, 168.0f},
                             Case{10.5f, 7.25f, 168.0f}})
        for (const bool connected : {false, true})
        {
            const D2D1_RECT_F bounds = D2D1::RectF(place.x, place.y, place.x + 300.0f, place.y + 180.0f);
            const auto widthPx       = static_cast<UINT>(std::ceil(320.0f * place.dpi / 96.0f));
            const auto heightPx      = static_cast<UINT>(std::ceil(200.0f * place.dpi / 96.0f));
            PageView view(gpu, bounds, widthPx, heightPx, place.dpi);
            const std::vector<uint8_t> live = view.Pixels();
            view.Change(1u, connected);
            Check(view.pages->HasActiveTransition(), "W5.6 rule 2: the page change starts a transition");
            view.pages->DebugFreezeTransitionProgress(0.0f);
            const std::vector<uint8_t> first    = view.Pixels();
            const CoverageDifference difference = CompareCoverage(live, first, widthPx, heightPx);
            std::cout << "W5.6 rule 2 at (" << place.x << ", " << place.y << ") " << place.dpi << " DPI, " << (connected ? "connected" : "plain") << ": "
                      << difference.pixels << " pixels differ, largest channel " << difference.largestChannel << ", " << difference.fullyCovered
                      << " of them fully covered";
            if (difference.pixels != 0u)
                std::cout << ", within pixels (" << difference.minX << ", " << difference.minY << ") to (" << difference.maxX << ", " << difference.maxY << ')';
            std::cout << '\n';
#if ! defined(DXUI_W56_BEFORE)
            const DxUi::PageHostDebugState state = view.State();
            Check(state.outgoingFromSnapshot && state.snapshotBytes > 0u, "W5.6 rule 2: the outgoing page is drawn from its snapshot");
            Check(state.hasConnectedAnimation == connected, "W5.6 rule 2: the connected element flies when a key matched");
#endif
            Check(WithinRule2(difference),
                  "W5.6 rule 2: at progress 0 the frame drawn from the snapshots equals the live frame within 1 level, on partially covered pixels only");
        }
    std::cout << "PASS W5.6 rule 2: the first snapshot frame equals the live frame (within 1 level on partially covered pixels)\n";
}

// ---- FX11: no layer and no allocation per animated frame ----------------------------------------------------------------------

inline void TestFx11SlideCreatesNoLayerAndAllocatesNothing()
{
    namespace Fx11  = PerformanceFixtures::Fx11;
    const auto run  = PerformanceFixtures::RunEmbedded(Fx11::kDefinition, Fx11::kVariants[0]);
    uint64_t layers = 0u, allocated = 0u, frames = 0u, firstLayers = 0u, firstBitmaps = 0u;
    uint64_t snapshotBytes = 0u, wholeFrames = 0u;
    // Frames that lay out no string new to the host's text table, the landing frame among them, and what they allocate. A
    // string new to the table is laid out and its glyph runs captured where it is first drawn: FX11 gives each page it slides
    // in a title of its own ("Page N"), first drawn when the incoming page first shows (its opacity is 0 until then).
    uint64_t quietFrames = 0u, quietAllocated = 0u, newTextFrames = 0u, mostNewTextFramesInASlide = 0u;
    for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
    {
        const size_t phase                 = Fx11::PhaseIndex(rate, Fx11::Transition::PageSlide);
        const auto& steps                  = run.phases[phase].steps;
        const uint64_t newTextFramesBefore = newTextFrames;
        const auto noteSlide =
            wil::scope_exit([&]() noexcept { mostNewTextFramesInASlide = (std::max)(mostNewTextFramesInASlide, newTextFrames - newTextFramesBefore); });
        for (size_t step = 0u; step < steps.size(); ++step)
        {
            const uint64_t created = PerformanceFixtures::CounterValue(steps[step], "resources.layer.created").value_or(0u);
            if (step == 0u)
            {
                firstLayers += created;
                firstBitmaps += PerformanceFixtures::CounterValue(steps[step], "resources.bitmap.created").value_or(0u);
#if ! defined(DXUI_W56_BEFORE)
                snapshotBytes += steps[step].work.memory.pageSnapshotBytes;
#endif
                continue;
            }
            ++frames;
            layers += created;
            allocated += steps[step].cppAllocations;
            wholeFrames += steps[step].work.frame.paintRegionFull;
            if (steps[step].work.text.textLayoutCacheMisses == 0u)
            {
                ++quietFrames;
                quietAllocated += steps[step].cppAllocations;
            }
            else
                ++newTextFrames;
            if (created != 0u || steps[step].cppAllocations != 0u)
                std::cerr << "FX11 " << Fx11::kPhases[phase].name << " step " << step << ": " << created << " layers created, " << steps[step].cppAllocations
                          << " allocations, " << steps[step].work.frame.paintRegionFull << " whole-view repaints, " << steps[step].work.frame.paintRegionRects
                          << " region rectangles\n";
        }
    }
    std::cout << "W5.6 FX11 page slide: " << frames << " animated frames after the first, " << layers << " layers created, " << allocated << " allocations ("
              << newTextFrames << " frames laid out a new string, " << quietAllocated << " allocations in the " << quietFrames << " others); " << wholeFrames
              << " whole-view repaints; first frames: " << firstLayers << " layers, " << firstBitmaps << " bitmaps, " << snapshotBytes << " snapshot bytes\n";
    Check(frames > 0u, "W5.6 FX11: the page slide phases ran");
    Check(layers == 0u, "W5.6 FX11: a page slide creates no layer in any frame after its first");
    Check(quietFrames > 0u && quietAllocated == 0u,
          "W5.6 FX11: a page slide allocates nothing in any frame after its first that lays out no new string, its landing frame included");
    // Review 9: the frames left out of the zero check are bounded: the incoming page's one new title is laid out in one frame.
    Check(mostNewTextFramesInASlide <= 1u, "W5.6 FX11: at most one frame of each slide lays out a new string");
#if ! defined(DXUI_W56_BEFORE)
    Check(snapshotBytes > 0u, "W5.6 FX11: each slide's first frame snapshots its outgoing page");
#endif
    std::cout << "PASS W5.6 FX11 page slide: 0 CreateLayer per animated frame after the first, 0 allocations in each that lays out no new string\n";
}

// ---- Rule 6: retarget ---------------------------------------------------------------------------------------------------------

inline void TestRetargetKeepsPositionAndVelocity(GraphicsFixture& gpu)
{
    for (const bool connected : {false, true})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, connected);
        view.Advance(16u);
        for (size_t retarget = 0u; retarget < 2u; ++retarget)
        {
            // The page content's position is sampled at two instants on each side of the retarget, 16 ms apart, from the
            // transition's state at each tick: before, the interrupted incoming page; after, the outgoing picture holding it.
            // Velocities are the finite differences over those 16 ms, so on each side they are the velocity 8 ms away from the
            // retarget: their difference is the motion's own acceleration over 16 ms, which the second difference before the
            // retarget measures. The step in velocity must be within 1.5 times that sampling error (0 within it).
            constexpr float kStepS = 0.016f;
            const float x0         = view.State().incomingOffsetXDip;
            view.Advance(16u);
            const float x1 = view.State().incomingOffsetXDip;
            view.Advance(16u);
            const DxUi::PageHostDebugState before = view.State();
            const float x2                        = before.incomingOffsetXDip;
            const std::vector<uint8_t> shown      = view.Pixels();
            Check(before.active && x2 > 1.0f, "W5.6 rule 6: the incoming page is moving when SetPage interrupts it");
            view.Change(2u + retarget, connected);
            const DxUi::PageHostDebugState after = view.State();
            const float y2                       = after.outgoingOffsetXDip;
            const std::vector<uint8_t> next      = view.Pixels();
            view.Advance(16u);
            const float y3                   = view.State().outgoingOffsetXDip;
            const float step                 = std::fabs(y2 - x2);
            const float velocityBefore       = (x2 - x1) / kStepS;
            const float velocityAfter        = (y3 - y2) / kStepS;
            const float samplingError        = std::fabs(x2 - 2.0f * x1 + x0) / kStepS;
            const float velocityStep         = std::fabs(velocityAfter - velocityBefore);
            const PixelDifference difference = Compare(shown, next);
            std::cout << "W5.6 rule 6 " << (connected ? "connected" : "plain") << " retarget " << retarget + 1u << ": page content at " << x0 << ", " << x1
                      << ", " << x2 << " | " << y2 << ", " << y3 << " DIP (position step " << step << "); velocity " << velocityBefore << " -> "
                      << velocityAfter << " DIP/s (step " << velocityStep << ", sampling error " << samplingError << "); the frame after differs in "
                      << difference.pixels << " pixels, largest channel " << difference.largestChannel << '\n';
            Check(step <= 0.5f, "W5.6 rule 6: the page content does not jump more than 0.5 device pixel at a retarget");
            Check(velocityStep <= 1.5f * samplingError + 1.0e-3f, "W5.6 rule 6: the page content's velocity is continuous at a retarget");
            // The composite holds the faded pages blended over transparent in 8 bits and is blended again: each translucent
            // pixel may round once more than in the live frame, at most 2 levels (invisible).
            Check(difference.largestChannel <= 2, "W5.6 rule 6: the frame after a retarget shows what the frame before showed (within 2 levels)");
            Check(y3 < y2, "W5.6 rule 6: the interrupted page continues toward its place");
        }
        view.Advance(2000u);
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 6: the retargeted transition lands");
    }
    std::cout << "PASS W5.6 rule 6: a retarget keeps position and velocity\n";
}

// Rule 6 over the budget (the conductor's decision 3): the outgoing page did not fit and was painted live; at a retarget the
// composite of what is shown is still made, at the largest scale that fits, so nothing visible disappears.
inline void TestRetargetOverBudgetKeepsEverythingShown(GraphicsFixture& gpu)
{
#if ! defined(DXUI_W56_BEFORE)
    constexpr uint64_t kPageBytes = 300ull * 180ull * 4ull;
    constexpr uint64_t kBudget    = kPageBytes / 4u;
    DxUi::Detail::SetPageSnapshotBudgetForTest(kBudget);
    const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    view.Change(1u, false);
    view.Advance(16u);
    const DxUi::PageHostDebugState before = view.State();
    std::cout << "W5.6 rule 6 over budget: the outgoing page's opacity at the retarget is " << before.outgoingOpacity << '\n';
    Check(! before.outgoingFromSnapshot, "W5.6 rule 6 over budget: the outgoing page that does not fit is painted live");
    Check(before.outgoingOpacity > 0.3f, "W5.6 rule 6 over budget: the outgoing page is still clearly visible when SetPage interrupts");
    const std::vector<uint8_t> shown = view.Pixels();
    view.Change(2u, false);
    const std::vector<uint8_t> next      = view.Pixels();
    const DxUi::PageHostDebugState after = view.State();
    size_t changed                       = 0u;
    for (size_t offset = 0u; offset + 4u <= shown.size(); offset += 4u)
    {
        int largest = 0;
        for (size_t channel = 0u; channel < 4u; ++channel)
            largest = (std::max)(largest, std::abs(static_cast<int>(shown[offset + channel]) - static_cast<int>(next[offset + channel])));
        changed += largest > 64 ? 1u : 0u;
    }
    const double share = static_cast<double>(changed) / static_cast<double>(shown.size() / 4u);
    std::cout << "W5.6 rule 6 over budget: composite from snapshot " << after.outgoingFromSnapshot << ", " << after.snapshotBytes << " bytes held (budget "
              << kBudget << "); " << changed << " pixels (" << share * 100.0 << "%) change by more than 64 levels at the retarget\n";
    Check(after.outgoingFromSnapshot && after.snapshotBytes > 0u && after.snapshotBytes <= kBudget,
          "W5.6 rule 6 over budget: the composite is made at a reduced scale within the budget");
    Check(std::fabs(after.outgoingOffsetXDip - before.incomingOffsetXDip) <= 0.5f, "W5.6 rule 6 over budget: the position does not jump");
    Check(share < 0.02, "W5.6 rule 6 over budget: nothing visible disappears at the retarget (only the reduced resolution's edges change)");
    view.Advance(2000u);
    Check(! view.pages->HasActiveTransition() && view.view.GetStatistics().pageSnapshotBytes == 0u, "W5.6 rule 6 over budget: the transition lands");
    std::cout << "PASS W5.6 rule 6 over budget: the composite is made at a reduced scale\n";
#else
    static_cast<void>(gpu);
#endif
}

// ---- Rule 7: the source destroyed, the outgoing page removed, the host detached ------------------------------------------------

inline void TestSourceDestroyedMidFlight(GraphicsFixture& gpu)
{
    // Two views in lockstep: the second destroys the connected source after the transition's first frame. Both draw the
    // same frames, since the source flies from its snapshot.
    PageView kept(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    PageView destroyed(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    kept.Change(1u, true);
    destroyed.Change(1u, true);
    kept.Advance(16u);
    destroyed.Advance(16u);
    // The application destroys the source: it takes the connected button out of the outgoing page and frees it.
    DxUi::Panel& page = *destroyed.firstPage;
    for (size_t index = 0u; index < page.GetChildren().size(); ++index)
        if (page.GetChildren()[index].get() == destroyed.firstHero)
        {
            std::unique_ptr<DxUi::Control> taken = page.TakeChild(index);
            taken.reset();
            break;
        }
    destroyed.firstHero = nullptr;
    size_t frames = 0u, differing = 0u;
    int largest = 0;
    while (kept.pages->HasActiveTransition() && frames < 200u)
    {
        kept.Advance(16u);
        destroyed.Advance(16u);
        const PixelDifference difference = Compare(kept.Pixels(), destroyed.Pixels());
        differing += difference.pixels != 0u ? 1u : 0u;
        largest = (std::max)(largest, difference.largestChannel);
        ++frames;
    }
    std::cout << "W5.6 rule 7 source destroyed mid-flight: " << frames << " frames, " << differing << " differ from the twin that kept it (largest channel "
              << largest << ")\n";
    Check(! destroyed.pages->HasActiveTransition(), "W5.6 rule 7: the transition whose source was destroyed completes");
    Check(differing == 0u, "W5.6 rule 7: the transition completes from the source's snapshot, as if it had not been destroyed");
    std::cout << "PASS W5.6 rule 7: a source destroyed mid-flight completes from its snapshot\n";
}

inline void TestOutgoingRemovedAndHostDetachedMidFlight(GraphicsFixture& gpu)
{
    {
        // SetPage(nullptr) mid-flight: both pages go at once, the PageHost is empty and nothing is drawn of either.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        view.pages->SetPage(nullptr);
        Check(! view.pages->HasActiveTransition() && view.pages->GetPage() == nullptr, "W5.6 rule 7: removing the pages mid-flight ends the transition");
        view.Advance(16u);
        view.Advance(16u);
#if ! defined(DXUI_W56_BEFORE)
        Check(view.view.GetStatistics().pageSnapshotBytes == 0u, "W5.6 rule 7: the snapshots are released with the pages");
#endif
    }
    {
        // The PageHost is taken out of the tree mid-flight and destroyed, then the view draws on.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        for (size_t index = 0u; index < view.root->GetChildren().size(); ++index)
            if (view.root->GetChildren()[index].get() == view.pages)
            {
                std::unique_ptr<DxUi::Control> taken = view.root->TakeChild(index);
                Check(! static_cast<DxUi::PageHost*>(taken.get())->HasActiveTransition(), "W5.6 rule 7: a detached PageHost ends its transition");
                taken.reset();
                break;
            }
        view.pages = nullptr;
        view.Advance(16u);
        view.Advance(16u);
    }
    {
        // The view itself detaches mid-flight (the host goes), with the PageHost still in its tree.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        view.view.Detach();
    }
    std::cout << "PASS W5.6 rule 7: the outgoing page removed or the host detached mid-flight ends cleanly\n";
}

// ---- Rule 9: reduce and remove --------------------------------------------------------------------------------------------------

#if ! defined(DXUI_W56_BEFORE)
// The theme's reduced motion and its form (W5.14): the tests below select the form as an application does.
inline void SetMotionTheme(PageView& view, bool reduced, DxUi::MotionMode form)
{
    DxUi::ThemePalette theme = view.view.Controls().GetTheme();
    theme.reducedMotion      = reduced;
    theme.reducedMotionForm  = form;
    view.view.Controls().SetTheme(theme);
}

// Records the transform its page is painted under: how many paints, and how many under another one than the first.
class TransformProbe final : public DxUi::Control
{
public:
    TransformProbe()                                 = default;
    TransformProbe(const TransformProbe&)            = delete;
    TransformProbe& operator=(const TransformProbe&) = delete;
    TransformProbe(TransformProbe&&)                 = delete;
    TransformProbe& operator=(TransformProbe&&)      = delete;
    ~TransformProbe() override                       = default;

    void Paint(DxUi::ControlHost& host) const override
    {
        D2D1_MATRIX_3X2_F world{};
        host.GetDeviceContext()->GetTransform(&world);
        if (paints++ == 0u)
            first = world;
        else
            moved += std::memcmp(&first, &world, sizeof(world)) != 0 ? 1u : 0u;
        last = world;
    }
    mutable size_t paints = 0u;
    mutable size_t moved  = 0u;
    mutable D2D1_MATRIX_3X2_F first{};
    mutable D2D1_MATRIX_3X2_F last{};
};

[[nodiscard]] inline bool AsksForATick(PageView& view)
{
    return view.view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None;
}

inline void TestReduceCrossFadesAndRemoveLands(GraphicsFixture& gpu)
{
    using DxUi::Detail::MotionToken;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
    {
        // Remove: lands at once, no snapshot, no start, no tick.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(view, true, DxUi::MotionMode::Remove);
        view.Advance(16u);
        view.Advance(16u);
        probe.Clear();
        const DxUi::Detail::WorkCounterScope scope;
        view.Change(1u, true);
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 9: \"remove\" lands at once");
        Check(probe.CountFor(*view.pages) == 0u && probe.CountFor(*view.pages, true) == 1u, "W5.6 rule 9: \"remove\" makes no start and one landing");
        Check(! AsksForATick(view), "W5.6 rule 9: \"remove\" asks for no tick");
        view.Frame();
        view.Advance(16u);
        Check(scope.Delta().memory.pageSnapshotBytes == 0u, "W5.6 rule 9: \"remove\" makes no snapshot");
        Check(scope.Delta().frame.tickCalls == 0u, "W5.6 rule 9: \"remove\" ticks nothing");
    }
    // Reduce: the pages cross-fade in place on curve.fade (140 ms), with no offset, no transform and no flight in any frame.
    for (const unsigned rate : {30u, 60u, 144u, 240u})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        view.Advance(16u);
        probe.Clear();
        const DxUi::Detail::WorkCounterScope scope;
        std::unique_ptr<DxUi::Panel> page = MakePage(view.bounds, 1u);
        auto* const transform             = page->AddChild<TransformProbe>();
        transform->SetBounds(D2D1::RectF(20.0f, 60.0f, 40.0f, 80.0f));
        view.pages->SetPage(std::move(page), L"hero");
        Check(view.pages->HasActiveTransition(), "W5.14: under a Reduce theme a page change animates");
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*view.pages);
        Check(probe.CountFor(*view.pages) == 1u && started && started->token == MotionToken::CurveFade,
              "W5.14: under Reduce a connected page change makes one start, on curve.fade");
        DxUi::Detail::MotionValue reference(0.0f, MotionToken::CurveFade);
        reference.Retarget(1.0f, started->nowUs, DxUi::MotionPolicy{false});

        const uint64_t startMs = view.clockMs;
        const size_t bound     = static_cast<size_t>((140u * rate + 999u) / 1000u);
        size_t frames = 0u, offsets = 0u, faded = 0u;
        uint64_t landedMs = 0u, bytes = 0u;
        float worst = 0.0f;
        view.Frame();
        const auto look = [&]
        {
            const DxUi::PageHostDebugState state = view.State();
            offsets += (state.incomingOffsetXDip != 0.0f || state.outgoingOffsetXDip != 0.0f || state.incomingVelocityXDipPerS != 0.0f ||
                        state.outgoingVelocityXDipPerS != 0.0f || state.hasConnectedAnimation)
                           ? 1u
                           : 0u;
            faded += state.incomingOpacity > 0.0f && state.incomingOpacity < 1.0f ? 1u : 0u;
            bytes = (std::max)(bytes, state.snapshotBytes);
            worst = (std::max)(worst,
                               std::fabs(state.incomingOpacity -
                                         reference.SampleAt(DxUi::Detail::AnimationClockUs(view.view.Controls().GetAnimationTickMs())).value));
        };
        look();
        // The first tick of a view that was idle sets the baseline of its timeline and passes no time
        // (EmbeddedHost::AdvanceAnimation): the ticks below are counted from it. The last one lands the transition.
        static_cast<void>(view.view.AdvanceAnimation(startMs));
        while (AsksForATick(view) && frames < 200u)
        {
            ++frames;
            view.clockMs = startMs + PerformanceFixtures::Fx11::FrameTimeMs(rate, frames);
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            view.Frame();
            if (view.pages->HasActiveTransition())
                look();
            else if (landedMs == 0u)
                landedMs = view.clockMs - startMs;
        }
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
            view.Advance(16u);
        std::cout << "W5.14 PageHost under Reduce @" << rate << " Hz: " << frames << " ticks asked (at most " << bound << "), landed at " << landedMs << " ms, "
                  << faded << " faded frames, " << offsets << " with an offset or a flight, " << transform->paints << " paints of the new page, "
                  << transform->moved << " under another transform, |opacity - curve.fade| <= " << worst << ", " << bytes << " bytes held, "
                  << scope.Delta().memory.pageSnapshotBytes << " made\n";
        Check(offsets == 0u && faded >= 2u, "W5.14: under Reduce a page change is a cross-fade in place: 0 offsets and no flight in any frame");
        Check(transform->paints >= 2u && transform->moved == 0u && transform->last._11 == 1.0f && transform->last._12 == 0.0f && transform->last._21 == 0.0f &&
                  transform->last._22 == 1.0f && transform->last._31 == 0.0f && transform->last._32 == 0.0f,
              "W5.14: under Reduce the new page is painted under the identity transform in every frame");
        Check(worst <= 1e-5f, "W5.14: the new page's opacity follows curve.fade at every rate");
        Check(! view.pages->HasActiveTransition() && landedMs >= 140u && landedMs <= 140u + 1000u / rate + 1u,
              "W5.14: under Reduce a page change is landed at 140 ms plus one tick");
        Check(frames <= bound, "W5.14: under Reduce a page change asks for at most ceil(0.14 * rate) ticks");
        Check(DxUi::Detail::Work().frame.tickCalls == ticks, "W5.14: 0 ticks after the one that lands it");
        Check(probe.CountFor(*view.pages) == 1u, "W5.14: no other motion starts");
        Check(bytes == 300u * 180u * 4u && scope.Delta().memory.pageSnapshotBytes == bytes && view.State().snapshotBytes == 0u,
              "W5.14: one picture of the page that leaves, released at the landing");
    }
    std::cout << "PASS W5.6 rule 9: \"reduce\" cross-fades on curve.fade, \"remove\" lands at once\n";
}

// A page change that interrupts a cross-fade under Reduce: it starts from what is shown (a composite), in place, and lands 140 ms
// after the change; the page that left first is gone at once (it was drawn from its picture).
inline void TestReduceInterruptKeepsWhatIsShown(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
    view.Advance(16u);
    const std::weak_ptr<int> firstPage = DxUi::GetControlLifetimeToken(*view.firstPage);
    view.Change(1u, false);
    Check(view.pages->HasActiveTransition(), "W5.14 interrupt: under a Reduce theme a page change animates");
    view.Advance(16u);
    view.Advance(32u);
    const std::vector<uint8_t> before = view.Pixels();
    // The second change brings an empty page, so every later frame is what the change found, fading over the view's backdrop.
    view.pages->SetPage(std::make_unique<DxUi::Panel>());
    Check(firstPage.expired(), "W5.14 interrupt: the page drawn from its picture is destroyed at once");
    const PixelDifference jump = Compare(before, view.Pixels());
    PageView empty(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    SetMotionTheme(empty, true, DxUi::MotionMode::Remove);
    empty.pages->SetPage(std::make_unique<DxUi::Panel>());
    const std::vector<uint8_t> backdrop = empty.Pixels();
    float worst                         = 0.0f;
    uint64_t elapsed                    = 0u;
    while (view.pages->HasActiveTransition() && elapsed < 1000u)
    {
        const float left                 = 1.0f - view.State().incomingOpacity;
        const std::vector<uint8_t> drawn = view.Pixels();
        for (size_t index = 0u; index < drawn.size(); ++index)
        {
            const float under = static_cast<float>(backdrop[index]);
            worst             = (std::max)(worst, std::fabs(under + (static_cast<float>(before[index]) - under) * left - static_cast<float>(drawn[index])));
        }
        view.Advance(10u);
        elapsed += 10u;
    }
    std::cout << "W5.14 interrupt: the frame after differs in " << jump.pixels << " pixels by at most " << jump.largestChannel << " levels, landed " << elapsed
              << " ms after the second change, every frame is what was shown, fading in place, within " << worst << " levels\n";
    Check(jump.largestChannel <= 2, "W5.14 interrupt: the frame after the change equals the frame before within 2 levels");
    Check(worst <= 3.0f, "W5.14 interrupt: what was shown fades out where it was, in every frame");
    Check(elapsed == 140u, "W5.14 interrupt: the second cross-fade lands 140 ms after the change");
    std::cout << "PASS W5.14 a change under a cross-fade starts from what is shown\n";
}

// The theme that turns in mid-change.
inline void TestThemeFormTurnsUnderAPageChange(GraphicsFixture& gpu)
{
    using DxUi::Detail::MotionToken;
    const auto moves = [](const DxUi::PageHostDebugState& state) noexcept
    { return state.incomingOffsetXDip != 0.0f || state.outgoingOffsetXDip != 0.0f || state.hasConnectedAnimation; };
    {
        // A cross-fade when the theme turns to Remove: it lands at the next tick and its picture goes.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        view.Change(1u, true);
        view.Advance(16u);
        view.Advance(32u);
        Check(view.pages->HasActiveTransition() && view.State().snapshotBytes != 0u, "W5.14 theme: a cross-fade is in flight");
        SetMotionTheme(view, true, DxUi::MotionMode::Remove);
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u, "W5.14 theme: a turn to Remove lands the cross-fade at the next tick");
        view.Advance(16u);
        Check(! AsksForATick(view), "W5.14 theme: and nothing is asked after it");
    }
    {
        // A slide with a connected flight when the theme turns to Reduce: no offset from the next tick on (it lands there).
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Advance(16u);
        view.Change(1u, true);
        view.Advance(16u);
        view.Advance(32u);
        Check(view.pages->HasActiveTransition() && moves(view.State()), "W5.14 theme: a slide is in flight");
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition(), "W5.14 theme: a turn to Reduce lands the slide at the next tick");
        view.Advance(16u);
        Check(! AsksForATick(view), "W5.14 theme: and nothing is asked after it");
    }
    {
        // The same turn, and another page change before that tick: the slide lands and the new change cross-fades in place.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Advance(16u);
        view.Change(1u, false);
        view.Advance(16u);
        view.Advance(32u);
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        const std::weak_ptr<int> firstPage = DxUi::GetControlLifetimeToken(*view.firstPage);
        view.Change(2u, true);
        Check(firstPage.expired() && view.pages->HasActiveTransition(), "W5.14 theme: a change after the turn lets the page that was leaving go and animates");
        view.pages->DebugFreezeTransitionProgress(0.0f);
        const std::vector<uint8_t> first = view.Pixels();
        PageView rest(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(rest, true, DxUi::MotionMode::Remove);
        rest.Change(1u, false);
        const CoverageDifference start = CompareCoverage(rest.Pixels(), first, view.width, view.height);
        Check(WithinRule2(start), "W5.14 theme: the cross-fade starts from the slide's page at rest, not at an offset");
    }
    {
        // A cross-fade when the theme turns to full motion, and another change: the new page slides in; what the cross-fade showed
        // stays where it is.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        view.Change(1u, false);
        view.Advance(16u);
        view.Advance(32u);
        SetMotionTheme(view, false, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        Check(view.pages->HasActiveTransition() && ! moves(view.State()), "W5.14 theme: a cross-fade goes on in place when the theme turns to full motion");
        const std::vector<uint8_t> before = view.Pixels();
        view.Change(2u, false);
        const PixelDifference jump = Compare(before, view.Pixels());
        size_t outgoingOffsets     = 0u;
        bool slides                = false;
        for (size_t frame = 0u; frame < 60u && view.pages->HasActiveTransition(); ++frame)
        {
            const DxUi::PageHostDebugState state = view.State();
            outgoingOffsets += state.outgoingOffsetXDip != 0.0f ? 1u : 0u;
            slides = slides || state.incomingOffsetXDip != 0.0f;
            view.Advance(16u);
        }
        Check(jump.largestChannel <= 2 && outgoingOffsets == 0u && slides,
              "W5.14 theme: a slide that interrupts a cross-fade leaves what it showed in place and moves the new page");
        Check(! view.pages->HasActiveTransition(), "W5.14 theme: and lands");
    }
    std::cout << "PASS W5.14 a theme that turns in mid-change\n";
}

// A page (as MakePage) with a TransformProbe in it.
[[nodiscard]] inline std::unique_ptr<DxUi::Panel> MakeProbedPage(const PageView& view, size_t index, TransformProbe*& probe)
{
    std::unique_ptr<DxUi::Panel> page = MakePage(view.bounds, index);
    probe                             = page->AddChild<TransformProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 60.0f, 40.0f, 80.0f));
    return page;
}

[[nodiscard]] inline bool PaintedInPlace(const TransformProbe& probe) noexcept
{
    return probe.paints != 0u && probe.moved == 0u && probe.last._11 == 1.0f && probe.last._12 == 0.0f && probe.last._21 == 0.0f && probe.last._22 == 1.0f &&
           probe.last._31 == 0.0f && probe.last._32 == 0.0f;
}

// Page `index` of a view of the same size, at rest.
[[nodiscard]] inline std::vector<uint8_t> PixelsAtRest(GraphicsFixture& gpu, size_t index)
{
    PageView rest(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    SetMotionTheme(rest, true, DxUi::MotionMode::Remove);
    if (index != 0u)
        rest.Change(index, false);
    return rest.Pixels();
}

// Ticks a cross-fade that starts now until it lands; the milliseconds it took (0 when it did not land within a second).
[[nodiscard]] inline uint64_t MsToLanding(PageView& view)
{
    // The first tick of a view that was idle sets the baseline of its timeline and passes no time.
    static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
    for (uint64_t elapsed = 10u; elapsed <= 1000u; elapsed += 10u)
    {
        view.Advance(10u);
        if (! view.pages->HasActiveTransition())
            return elapsed;
    }
    return 0u;
}

// A page change between a turn to Reduce and the next tick (PageHost::SetPage's early landing): what the slide has put on screen
// decides which page the cross-fade starts from.
inline void TestPageChangeAfterATurnToReduce(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    {
        // The slide was painted: it lands first, and its page is pictured where it rests.
        PageView view(gpu, bounds);
        view.Advance(16u);
        TransformProbe* slid = nullptr;
        view.pages->SetPage(MakeProbedPage(view, 1u, slid));
        view.Advance(16u);
        view.Advance(32u);
        Check(slid->last._31 != 0.0f, "W5.14 early landing: the slide has painted its page at an offset");
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        slid->paints            = 0u;
        slid->moved             = 0u;
        TransformProbe* arrives = nullptr;
        view.pages->SetPage(MakeProbedPage(view, 2u, arrives));
        view.Frame();
        Check(PaintedInPlace(*slid) && slid->paints == 1u, "W5.14 early landing: the slide's page is pictured once, at rest");
        Check(WithinRule2(CompareCoverage(PixelsAtRest(gpu, 1u), view.Pixels(), view.width, view.height)),
              "W5.14 early landing: the first frame is the slide's page at rest");
        Check(MsToLanding(view) == 140u, "W5.14 early landing: the cross-fade lands 140 ms after the change");
        Check(arrives->paints >= 2u && PaintedInPlace(*arrives), "W5.14 early landing: the new page is painted in place in every frame");
    }
    {
        // The slide painted nothing: it is not landed; its page is replaced without being painted.
        PageView view(gpu, bounds);
        view.Advance(16u);
        const std::weak_ptr<int> firstPage = DxUi::GetControlLifetimeToken(*view.firstPage);
        TransformProbe* unseen             = nullptr;
        size_t unseenPaints                = 0u;
        const auto observe                 = [](const DxUi::Control& control, void* context) noexcept
        { *static_cast<size_t*>(context) += dynamic_cast<const TransformProbe*>(&control) ? 1u : 0u; };
        std::unique_ptr<DxUi::Panel> page       = MakeProbedPage(view, 1u, unseen);
        const std::weak_ptr<int> unseenLifetime = DxUi::GetControlLifetimeToken(*page);
        view.pages->SetPage(std::move(page));
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        DxUi::Detail::SetPaintObserverForTest(observe, &unseenPaints);
        const auto stopObserving = wil::scope_exit([]() noexcept { DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr); });
        view.Change(2u, false);
        view.Frame();
        Check(unseenPaints == 0u, "W5.14 early landing: a page no frame has shown is never painted");
        Check(unseenLifetime.expired() && ! firstPage.expired(),
              "W5.14 early landing: it is replaced, and the page that was leaving stays the one that leaves");
        Check(WithinRule2(CompareCoverage(PixelsAtRest(gpu, 0u), view.Pixels(), view.width, view.height)),
              "W5.14 early landing: the cross-fade starts from the page that was leaving");
        Check(MsToLanding(view) == 140u && firstPage.expired(), "W5.14 early landing: and lands 140 ms after the second change");
    }
    {
        // A painted slide interrupted by a page not painted yet: the landing makes that page the one at rest, and the two pages of
        // the slide leave with it. At its end the view is that of a PageHost whose first change was to the last page.
        PageView view(gpu, bounds);
        view.Advance(16u);
        const std::weak_ptr<int> firstLifetime = DxUi::GetControlLifetimeToken(*view.firstPage);
        TransformProbe* slid                   = nullptr;
        std::unique_ptr<DxUi::Panel> slidPage  = MakeProbedPage(view, 1u, slid);
        const std::weak_ptr<int> slidLifetime  = DxUi::GetControlLifetimeToken(*slidPage);
        view.pages->SetPage(std::move(slidPage));
        view.Advance(16u);
        view.Advance(32u);
        Check(slid->last._31 != 0.0f, "W5.14 early landing: the interrupted slide has painted its page at an offset");
        TransformProbe* waiting = nullptr;
        view.pages->SetPage(MakeProbedPage(view, 2u, waiting));
        SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
        Check(waiting->paints == 0u, "W5.14 early landing: the interrupting page has not been painted");
        const std::weak_ptr<int> waitingLifetime = DxUi::GetControlLifetimeToken(*waiting);
        TransformProbe* arrives                  = nullptr;
        view.pages->SetPage(MakeProbedPage(view, 3u, arrives));
        Check(! waitingLifetime.expired(), "W5.14 early landing: the interrupting page becomes the page at rest");
        Check(firstLifetime.expired() && slidLifetime.expired(), "W5.14 early landing: both pages of the interrupted slide are gone");
        view.Frame();
        Check(waiting->paints == 1u && PaintedInPlace(*waiting), "W5.14 early landing: its first paint is in place");
        Check(WithinRule2(CompareCoverage(PixelsAtRest(gpu, 2u), view.Pixels(), view.width, view.height)),
              "W5.14 early landing: the cross-fade starts from it at full opacity");
        Check(MsToLanding(view) == 140u && waitingLifetime.expired(), "W5.14 early landing: and lands 140 ms after the last change");
        Check(arrives->paints >= 2u && PaintedInPlace(*arrives), "W5.14 early landing: the last page is painted in place in every frame");
        Check(view.Pixels() == PixelsAtRest(gpu, 3u), "W5.14 early landing: its end is the view of a PageHost set straight to the last page");
    }
    std::cout << "PASS W5.14 a page change between a turn to Reduce and the next tick\n";
}

// A page that runs the application's action when its PageHost lets it go: at its detach, or in its destructor.
class ActingPage final : public DxUi::Panel
{
public:
    ActingPage()                             = default;
    ActingPage(const ActingPage&)            = delete;
    ActingPage& operator=(const ActingPage&) = delete;
    ActingPage(ActingPage&&)                 = delete;
    ActingPage& operator=(ActingPage&&)      = delete;
    ~ActingPage() override
    {
        if (trail)
            trail->push_back(static_cast<char>(mark - 'A' + 'a'));
        if (atDestruction)
            Act();
    }
    std::function<void()> action;
    bool atDestruction = false;
    std::string* trail = nullptr; // takes mark at the page's detach and its small letter at its destruction
    char mark          = 'A';

protected:
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        const bool left = ! host && DxUi::AssignAccess::Host(*this);
        DxUi::Panel::PropagateHost(host);
        if (left && trail)
            trail->push_back(mark);
        if (! host && ! atDestruction)
            Act();
    }

private:
    void Act()
    {
        if (const auto run = std::exchange(action, nullptr))
            run();
    }
};

enum class LandingAction : uint8_t
{
    DestroyPageHost,
    RemovePageHost,
    ChangePageAgain,
};

// Application code inside the early landing of PageHost::SetPage: the page that leaves retires, removes or changes the PageHost.
inline void TestEarlyLandingRunsApplicationCode(GraphicsFixture& gpu, LandingAction what, bool atDestruction)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    auto first             = std::make_unique<ActingPage>();
    first->atDestruction   = atDestruction;
    ActingPage* const acts = first.get();
    first->AddChild<DxUi::Button>(L"First")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    view.pages->SetPage(std::move(first));
    static_cast<void>(MsToLanding(view));
    Check(! view.pages->HasActiveTransition(), "W5.14 early landing, application code: the first page is at rest");
    std::unique_ptr<DxUi::Panel> second = MakePage(view.bounds, 1u);
    DxUi::Control* const secondPage     = second.get();
    view.pages->SetPage(std::move(second));
    view.Advance(16u);
    view.Advance(32u);
    Check(view.pages->HasActiveTransition() && view.State().incomingOffsetXDip != 0.0f, "W5.14 early landing, application code: a painted slide is in flight");
    SetMotionTheme(view, true, DxUi::MotionMode::Reduce);

    const std::weak_ptr<int> hostLifetime   = DxUi::GetControlLifetimeToken(*view.pages);
    const std::weak_ptr<int> firstLifetime  = DxUi::GetControlLifetimeToken(*acts);
    const std::weak_ptr<int> secondLifetime = DxUi::GetControlLifetimeToken(*secondPage);
    std::unique_ptr<DxUi::Control> removed;
    DxUi::Control* nested = nullptr;
    size_t runs           = 0u;
    acts->action          = [&]
    {
        ++runs;
        if (what == LandingAction::ChangePageAgain)
        {
            std::unique_ptr<DxUi::Panel> page = MakePage(view.bounds, 3u);
            nested                            = page.get();
            view.pages->SetPage(std::move(page));
            return;
        }
        for (size_t index = 0u; index < view.root->GetChildren().size(); ++index)
            if (view.root->GetChildren()[index].get() == view.pages)
            {
                removed = view.root->TakeChild(index);
                break;
            }
        if (what == LandingAction::DestroyPageHost)
            removed.reset();
    };
    std::unique_ptr<DxUi::Panel> third     = MakePage(view.bounds, 2u);
    const std::weak_ptr<int> thirdLifetime = DxUi::GetControlLifetimeToken(*third);
    view.pages->SetPage(std::move(third));

    Check(runs == 1u && firstLifetime.expired(), "W5.14 early landing, application code: the page that left ran its action once and is gone");
    Check(thirdLifetime.expired(), "W5.14 early landing, application code: the page the interrupted call brought is destroyed");
    if (what == LandingAction::DestroyPageHost)
    {
        Check(hostLifetime.expired() && secondLifetime.expired(), "W5.14 early landing, application code: the PageHost and its page are gone");
        view.pages = nullptr;
    }
    else if (what == LandingAction::RemovePageHost)
    {
        Check(removed.get() == view.pages && view.pages->GetPage() == secondPage && ! secondLifetime.expired(),
              "W5.14 early landing, application code: a removed PageHost keeps the slide's page");
        Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u && ! DxUi::PageTransitionAccess::HoldsContext(*view.pages),
              "W5.14 early landing, application code: a removed PageHost has no transition and holds no picture");
    }
    else
    {
        Check(view.pages->GetPage() == nested && nested && ! secondLifetime.expired(), "W5.14 early landing, application code: the inner change wins");
        Check(view.pages->HasActiveTransition() && AsksForATick(view), "W5.14 early landing, application code: its cross-fade runs and asks for its ticks");
        view.Frame();
        Check(MsToLanding(view) == 140u && secondLifetime.expired(),
              "W5.14 early landing, application code: it lands 140 ms later and the slide's page is gone");
    }
    view.Advance(16u);
    view.Advance(16u);
    Check(! AsksForATick(view) && view.view.GetStatistics().pageSnapshotBytes == 0u,
          "W5.14 early landing, application code: no tick is asked and no picture is held");
    std::cout << "PASS W5.14 application code inside the early landing (" << static_cast<int>(what) << (atDestruction ? ", destructor" : ", detach") << ")\n";
}

enum class LeavingPage : uint8_t
{
    ReplacedAtOnce, // the page shown, changed under Remove
    LandedAtOnce,   // the page leaving a slide, at a change under Remove
    LandedByATick,  // the page leaving a slide, at the tick that ends it
    Retired,        // the page a retarget kept for its composite, at the tick after that paint
    Hidden,         // the page leaving a slide, its PageHost hidden
};

// A page whose destructor destroys the PageHost it leaves: after it, nothing of the PageHost is read (proven under the address
// sanitizer).
inline void TestLeavingPageDestroysThePageHost(GraphicsFixture& gpu, LeavingPage how)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    if (how == LeavingPage::Retired)
        DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the leaving page is painted live
    const auto budget      = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    auto first             = std::make_unique<ActingPage>();
    first->atDestruction   = true;
    ActingPage* const acts = first.get();
    first->AddChild<DxUi::Button>(L"First")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    view.pages->SetPage(std::move(first));
    static_cast<void>(MsToLanding(view));
    Check(! view.pages->HasActiveTransition(), "leaving page: the first page is at rest");

    const std::weak_ptr<int> hostLifetime  = DxUi::GetControlLifetimeToken(*view.pages);
    const std::weak_ptr<int> firstLifetime = DxUi::GetControlLifetimeToken(*acts);
    size_t runs                            = 0u;
    acts->action                           = [&]
    {
        ++runs;
        for (size_t index = 0u; index < view.root->GetChildren().size(); ++index)
            if (view.root->GetChildren()[index].get() == view.pages)
            {
                static_cast<void>(view.root->TakeChild(index));
                break;
            }
    };
    if (how != LeavingPage::ReplacedAtOnce)
    {
        view.Change(1u, false);
        view.Advance(16u);
        view.Advance(32u);
        Check(view.pages->HasActiveTransition() && view.State().incomingOffsetXDip != 0.0f && runs == 0u, "leaving page: a painted slide is in flight");
    }
    switch (how)
    {
        case LeavingPage::ReplacedAtOnce:
        case LeavingPage::LandedAtOnce:
            SetMotionTheme(view, true, DxUi::MotionMode::Remove);
            view.Change(2u, false);
            break;
        case LeavingPage::LandedByATick:
            for (size_t frame = 0u; frame < 100u && ! hostLifetime.expired(); ++frame)
                view.Advance(16u);
            break;
        case LeavingPage::Retired:
            view.Change(2u, false);
            view.Frame();
            Check(runs == 0u && ! firstLifetime.expired(), "leaving page: the retarget keeps the page for its composite");
            view.Advance(16u);
            break;
        case LeavingPage::Hidden: view.pages->SetVisible(false); break;
    }
    Check(runs == 1u && firstLifetime.expired() && hostLifetime.expired(), "leaving page: its destructor ran once and the PageHost is gone");
    view.pages = nullptr;
    view.Advance(16u);
    view.Advance(16u);
    Check(! AsksForATick(view) && view.view.GetStatistics().pageSnapshotBytes == 0u, "leaving page: no tick is asked and no picture is held");
    std::cout << "PASS W5.6 a page whose destructor destroys its PageHost (" << static_cast<int>(how) << ")\n";
}

// A page whose destructor changes the page of the PageHost it leaves, inside a change that does not animate: the change made there
// wins whole. Its page is the current one, in its host, and the call it interrupted touches nothing more.
inline void TestLeavingPageChangesThePageAgain(GraphicsFixture& gpu, bool toNoPage)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    auto first             = std::make_unique<ActingPage>();
    first->atDestruction   = true;
    ActingPage* const acts = first.get();
    first->AddChild<DxUi::Button>(L"First")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    view.pages->SetPage(std::move(first));
    static_cast<void>(MsToLanding(view));
    view.Change(1u, false);
    view.Advance(16u);
    view.Advance(32u);
    Check(view.pages->HasActiveTransition(), "leaving page changes the page: a painted slide is in flight");
    const std::weak_ptr<int> firstLifetime = DxUi::GetControlLifetimeToken(*acts);
    DxUi::Button* nestedHero               = nullptr;
    DxUi::Control* nested                  = nullptr;
    size_t runs                            = 0u;
    acts->action                           = [&]
    {
        ++runs;
        std::unique_ptr<DxUi::Panel> page = MakePage(view.bounds, 3u, &nestedHero);
        nested                            = page.get();
        view.pages->SetPage(std::move(page));
    };
    std::weak_ptr<int> interrupted;
    if (toNoPage)
        view.pages->SetPage(nullptr);
    else
    {
        SetMotionTheme(view, true, DxUi::MotionMode::Remove);
        std::unique_ptr<DxUi::Panel> page = MakePage(view.bounds, 2u);
        interrupted                       = DxUi::GetControlLifetimeToken(*page);
        view.pages->SetPage(std::move(page));
    }
    Check(runs == 1u && firstLifetime.expired() && interrupted.expired(), "leaving page changes the page: it ran once, and the interrupted page is gone");
    Check(nested && view.pages->GetPage() == nested, "leaving page changes the page: the change made there wins");
    Check(DxUi::AssignAccess::Host(*nested) == &view.view.Controls() && DxUi::AssignAccess::Host(*nestedHero) == &view.view.Controls(),
          "leaving page changes the page: the page it brought is in the PageHost's host");
    for (size_t frame = 0u; frame < 100u; ++frame)
        view.Advance(16u);
    Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u && ! AsksForATick(view),
          "leaving page changes the page: it comes to rest and holds nothing");
    std::cout << "PASS W5.6 a page whose destructor changes the page again (" << (toNoPage ? "to no page" : "under Remove") << ")\n";
}

enum class TickLanding : uint8_t
{
    AtItsEnd,       // the tick that ends the transition
    UnderTheTheme,  // the tick that sees a theme the transition does not fit
    OfARetiredPage, // the tick that releases the page a retarget kept
};

// A page whose destructor, at a tick, takes the PageHost out of its tree, keeps it and destroys the host: the tick reads the host no
// more (proven under the address sanitizer). At the release of a retired page it also gives the PageHost to another host and changes
// its page there: the transition active when the tick goes on is not one of the destroyed host.
inline void TestLeavingPageDestroysTheHostAtATick(GraphicsFixture& gpu, TickLanding how)
{
    auto view = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    if (how == TickLanding::OfARetiredPage)
        DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the leaving page is painted live
    const auto budget      = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    auto first             = std::make_unique<ActingPage>();
    first->atDestruction   = true;
    ActingPage* const acts = first.get();
    first->AddChild<DxUi::Button>(L"First")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    view->pages->SetPage(std::move(first));
    static_cast<void>(MsToLanding(*view));
    view->Change(1u, false);
    view->Advance(16u);
    view->Advance(32u);
    if (how == TickLanding::OfARetiredPage)
    {
        view->Change(2u, false);
        view->Frame();
    }
    else if (how == TickLanding::UnderTheTheme)
        SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    DxUi::PageHost* const pages = view->pages;
    Check(pages->HasActiveTransition(), "leaving page destroys the host: a painted slide is in flight");
    std::unique_ptr<DxUi::Control> removed;
    std::unique_ptr<PageView> other;
    if (how == TickLanding::OfARetiredPage)
        other = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    size_t runs  = 0u;
    acts->action = [&]
    {
        ++runs;
        for (size_t index = 0u; index < view->root->GetChildren().size(); ++index)
            if (view->root->GetChildren()[index].get() == pages)
            {
                removed = view->root->TakeChild(index);
                break;
            }
        view.reset();
        if (other)
        {
            other->view.Controls().SetRoot(std::move(removed));
            pages->SetPage(MakePage(other->bounds, 3u));
        }
    };
    // The PageHost's own tick, as an application's control that drives it calls it: no frame of the host is on the stack.
    const uint64_t nowMs = view->view.Controls().GetAnimationTickMs() + (how == TickLanding::AtItsEnd ? 5'000u : 16u);
    const bool again     = pages->Tick(view->view.Controls(), nowMs);
    Check(runs == 1u && ! view && ! again && pages->GetPage(), "leaving page destroys the host: it ran once, the host is gone and the tick asks for no other");
    if (other)
        Check(DxUi::AssignAccess::Host(*pages) == &other->view.Controls() && pages->HasActiveTransition(),
              "leaving page destroys the host: the transition begun in the other host goes on");
    else
        Check(removed.get() == pages && ! DxUi::AssignAccess::Host(*pages) && ! pages->HasActiveTransition(),
              "leaving page destroys the host: the PageHost is kept, its page at rest");
    std::cout << "PASS W5.6 a page whose destructor destroys the host at a tick (" << static_cast<int>(how) << ")\n";
}

// Takes the PageHost out of its view: what an application's code does with it next is the caller's.
[[nodiscard]] inline std::unique_ptr<DxUi::Control> TakeOut(DxUi::Panel& parent, const DxUi::Control* child)
{
    for (size_t index = 0u; index < parent.GetChildren().size(); ++index)
        if (parent.GetChildren()[index].get() == child)
            return parent.TakeChild(index);
    return {};
}
[[nodiscard]] inline std::unique_ptr<DxUi::Control> TakePageHostOut(PageView& view, const DxUi::PageHost* pages)
{
    return TakeOut(*view.root, pages);
}

// The view shows `pages` alone, in place of its root.
inline void ShowPageHost(PageView& view, std::unique_ptr<DxUi::Control> taken, DxUi::PageHost* pages)
{
    view.root  = nullptr;
    view.pages = pages;
    view.view.Controls().SetRoot(std::move(taken));
}

enum class HostLeft : uint8_t
{
    AtTheDetachOfThePageShown, // a change that lands at once: the page at rest
    InADestructor,             // a change that lands at once: the page that leaves a slide, destroyed
    AtTheDetachOfASlide,       // a change that lands at once: the page that leaves a slide, detached
    BeforeAnyPaint,            // a change that animates: it replaces a page never painted
};
enum class HostThen : uint8_t
{
    Destroyed, // the host the PageHost was taken out of is destroyed there
    Kept,      // it stays, and the PageHost is shown by another host after the call
    TakenBack, // the PageHost is back in it before the page's code returns
};

// A page whose detach or destructor takes the PageHost out of its host, inside SetPage: the page that call brought is refused. It is
// detached and destroyed, the PageHost keeps the page it has, at rest and with nothing held, and it works in the host that shows it
// next (a page that kept the destroyed host is a use after free, seen under the address sanitizer).
inline void TestLeavingPageTakesThePageHostOut(GraphicsFixture& gpu, HostLeft when, HostThen then)
{
    const D2D1_RECT_F bounds    = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    auto view                   = std::make_unique<PageView>(gpu, bounds);
    auto other                  = std::make_unique<PageView>(gpu, bounds);
    DxUi::PageHost* const pages = view->pages;
    auto first                  = std::make_unique<ActingPage>();
    first->atDestruction        = when == HostLeft::InADestructor;
    ActingPage* const acts      = first.get();
    first->AddChild<DxUi::Button>(L"First")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    pages->SetPage(std::move(first));
    if (when != HostLeft::BeforeAnyPaint)
    {
        static_cast<void>(MsToLanding(*view));
        if (when != HostLeft::AtTheDetachOfThePageShown)
        {
            view->Change(1u, false);
            view->Advance(16u);
            view->Advance(32u);
        }
        SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    }
    Check(pages->HasActiveTransition() == (when != HostLeft::AtTheDetachOfThePageShown), "page host taken out: the transition the change finds");
    DxUi::Control* const kept             = pages->GetPage();
    const std::weak_ptr<int> keptLifetime = DxUi::GetControlLifetimeToken(*kept);
    std::unique_ptr<DxUi::Control> removed;
    size_t runs  = 0u;
    acts->action = [&]
    {
        ++runs;
        removed = TakePageHostOut(*view, pages);
        if (then == HostThen::Destroyed)
            view.reset();
        else if (then == HostThen::TakenBack)
            ShowPageHost(*view, std::move(removed), pages);
    };
    auto incoming          = std::make_unique<ActingPage>();
    size_t refusedDetaches = 0u;
    incoming->action       = [&] { ++refusedDetaches; };
    incoming->AddChild<DxUi::Button>(L"Incoming")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    const std::weak_ptr<int> incomingLifetime = DxUi::GetControlLifetimeToken(*incoming);
    pages->SetPage(std::move(incoming));

    const bool refused = incomingLifetime.expired();
    const bool atRest =
        ! pages->HasActiveTransition() && DxUi::PageTransitionAccess::SnapshotBytes(*pages) == 0u && ! DxUi::PageTransitionAccess::HoldsContext(*pages);
    if (then != HostThen::TakenBack)
        ShowPageHost(*other, std::move(removed), pages);
    PageView& shown               = then == HostThen::TakenBack ? *view : *other;
    DxUi::ControlHost* const host = &shown.view.Controls();
    Check(runs == 1u && refused && refusedDetaches == 1u, "page host taken out: the page the call brought is detached once and destroyed");
    Check(atRest, "page host taken out: no transition, picture or context is left");
    Check(pages->GetPage() == kept && ! keptLifetime.expired(), "page host taken out: the PageHost keeps its page");
    Check(DxUi::AssignAccess::Host(*pages) == host && DxUi::AssignAccess::Host(*kept) == host, "page host taken out: both are in the host that shows them");
    shown.Frame();
    static_cast<void>(MsToLanding(shown));
    Check(! AsksForATick(shown), "page host taken out: it asks for no tick at rest");
    SetMotionTheme(shown, false, DxUi::MotionMode::Reduce);
    shown.Change(3u, false);
    Check(pages->HasActiveTransition() && AsksForATick(shown), "page host taken out: its next page change animates");
    static_cast<void>(MsToLanding(shown));
    Check(! pages->HasActiveTransition() && shown.view.GetStatistics().pageSnapshotBytes == 0u && (then != HostThen::Kept || ! AsksForATick(*view)),
          "page host taken out: and lands");
    std::cout << "PASS W5.6 a page that takes its PageHost out of its host in SetPage (" << static_cast<int>(when) << ", " << static_cast<int>(then) << ")\n";
}

// A transition that ends with two pages to let go: the page that leaves and the one kept for a composite not made yet. The order an
// application sees, also when the detach of the first takes the PageHost out and destroys the host the second is still in.
inline void TestTwoLeavingPages(GraphicsFixture& gpu, bool hostDestroyed)
{
    auto view = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the pages are painted live, so the interrupted one is kept
    const auto budget           = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    DxUi::PageHost* const pages = view->pages;
    std::string order;
    const auto make = [&order](char mark)
    {
        auto page   = std::make_unique<ActingPage>();
        page->trail = &order;
        page->mark  = mark;
        page->AddChild<DxUi::Button>(L"Leaving")->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
        return page;
    };
    pages->SetPage(make('R'));
    static_cast<void>(MsToLanding(*view));
    std::unique_ptr<ActingPage> leaving = make('L');
    ActingPage* const acts              = leaving.get();
    pages->SetPage(std::move(leaving));
    view->Advance(16u);
    view->Advance(32u);
    view->Change(2u, false); // starts from what is shown, at a paint that does not come
    Check(pages->HasActiveTransition() && order.empty(), "two leaving pages: both are kept");
    SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    std::unique_ptr<DxUi::Control> removed;
    if (hostDestroyed)
        acts->action = [&]
        {
            removed = TakePageHostOut(*view, pages);
            view.reset();
        };
    static_cast<void>(pages->Tick(view->view.Controls(), view->view.Controls().GetAnimationTickMs() + 16u));
    Check(order == "LRrl", "two leaving pages: the page that leaves is detached, then the one kept, which is destroyed first");
    Check(! pages->HasActiveTransition() && pages->GetPage() && (removed.get() == pages) == hostDestroyed && ! view == hostDestroyed,
          "two leaving pages: the PageHost has its page at rest");
    std::cout << "PASS W5.6 a transition that ends with two leaving pages" << (hostDestroyed ? ", the host destroyed by the first" : "") << '\n';
}

// The child of a page that runs the application's action, once: when it leaves a host, or joins one after `atAttach` is set. It
// stands between its siblings, so the walk over the page's children is not at its end when the action runs.
class ActingChild final : public DxUi::Control
{
public:
    ActingChild()                              = default;
    ActingChild(const ActingChild&)            = delete;
    ActingChild& operator=(const ActingChild&) = delete;
    ActingChild(ActingChild&&)                 = delete;
    ActingChild& operator=(ActingChild&&)      = delete;
    ~ActingChild() override                    = default;
    void Paint(DxUi::ControlHost& /*host*/) const override
    {
    }
    std::function<void()> action;
    bool atAttach = false;

protected:
    void PropagateHost(DxUi::ControlHost* host) noexcept override
    {
        const bool changes = GetHost() != host;
        DxUi::Control::PropagateHost(host);
        if (changes && (host != nullptr) == atAttach)
            if (const auto run = std::exchange(action, nullptr))
                run();
    }
};

// A page with a focusable first child, the child that acts, one that acts in the second place, and a label after both.
struct FamilyPage final
{
    explicit FamilyPage(std::unique_ptr<DxUi::Panel> panel = std::make_unique<DxUi::Panel>()) : page(std::move(panel))
    {
        first = page->AddChild<DxUi::Button>(L"First");
        first->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
        acts = page->AddChild<ActingChild>();
        then = page->AddChild<ActingChild>();
        last = page->AddChild<DxUi::Label>(L"Last");
        last->SetBounds(D2D1::RectF(20.0f, 80.0f, 180.0f, 112.0f));
        kept     = page.get();
        lifetime = DxUi::GetControlLifetimeToken(*kept);
    }
    FamilyPage(const FamilyPage&)            = delete;
    FamilyPage& operator=(const FamilyPage&) = delete;
    FamilyPage(FamilyPage&&)                 = delete;
    FamilyPage& operator=(FamilyPage&&)      = delete;
    ~FamilyPage()                            = default;
    [[nodiscard]] bool StandsOn(const DxUi::ControlHost* host) const noexcept
    {
        return DxUi::AssignAccess::Host(*kept) == host &&
               std::all_of(kept->GetChildren().begin(), kept->GetChildren().end(), [host](const std::unique_ptr<DxUi::Control>& child) {
            return DxUi::AssignAccess::Host(*child) == host;
        });
    }
    std::unique_ptr<DxUi::Panel> page;
    DxUi::Panel* kept   = nullptr;
    DxUi::Button* first = nullptr;
    ActingChild* acts   = nullptr;
    ActingChild* then   = nullptr;
    DxUi::Label* last   = nullptr;
    std::weak_ptr<int> lifetime;
};

enum class PartlyDetached : uint8_t
{
    LandedByATick, // the page that leaves a transition, at the tick that lands it
    Retired,       // the page a retarget kept, at the tick that releases it
    Refused,       // the page SetPage was given, refused while the PageHost is still in the host
};

// A child of the page that leaves takes the PageHost out and destroys the host while its siblings are still on it: the PageHost
// takes the whole page out of the host first (a sibling left there reads the destroyed host, seen under the address sanitizer).
inline void TestChildOfALeavingPageDestroysTheHost(GraphicsFixture& gpu, PartlyDetached how)
{
    auto view = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    if (how == PartlyDetached::Retired)
        DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the page that leaves is painted live, so a retarget keeps it
    const auto budget           = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    DxUi::PageHost* const pages = view->pages;
    FamilyPage family;
    std::unique_ptr<DxUi::Control> removed;
    bool whole         = false;
    size_t runs        = 0u;
    const auto destroy = [&]
    {
        ++runs;
        removed = TakePageHostOut(*view, pages);
        whole   = family.StandsOn(nullptr);
        view.reset();
    };
    if (how == PartlyDetached::Refused)
    {
        auto changes            = std::make_unique<ActingPage>();
        ActingPage* const shown = changes.get();
        pages->SetPage(std::move(changes));
        static_cast<void>(MsToLanding(*view));
        SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
        shown->action       = [&] { view->Change(1u, false); }; // the change made there wins: the page of the outer call is refused
        family.acts->action = destroy;
        pages->SetPage(std::move(family.page));
    }
    else
    {
        pages->SetPage(std::move(family.page));
        static_cast<void>(MsToLanding(*view));
        view->Change(1u, false);
        view->Advance(16u);
        view->Advance(32u);
        if (how == PartlyDetached::Retired)
        {
            view->Change(2u, false);
            view->Frame(); // the composite is made: the next tick releases the page it was made from
        }
        else
            SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
        Check(! family.lifetime.expired() && runs == 0u, "child of a leaving page: the page is still in the host");
        family.acts->action = destroy;
        static_cast<void>(pages->Tick(view->view.Controls(), view->view.Controls().GetAnimationTickMs() + 16u));
    }
    Check(runs == 1u && removed.get() == pages && family.lifetime.expired(), "child of a leaving page: it acted once and its page is gone");
    Check(whole, "child of a leaving page: none of the page is on the host when that host is destroyed");
    Check(pages->GetPage() && ! DxUi::AssignAccess::Host(*pages) && ! pages->HasActiveTransition(),
          "child of a leaving page: the PageHost has its page at rest");
    std::cout << "PASS W5.6 a child of a leaving page destroys the host (" << static_cast<int>(how) << ")\n";
}

enum class KeptWhole : uint8_t
{
    InTheSameHost,     // the PageHost is back in the host it was taken out of
    InAnotherHost,     // it is put in another one
    NeverPainted,      // the same as the first, the page being one a second change replaces before any paint
    OutOnceMore,       // back in its host, and taken out again by the same child as that one joins the host again
    DestroyedAtTheEnd, // as before, and destroyed there with its page
    AskedOnceMore,     // back in its host; a child still to be detached would destroy the host if it had to join it again
};

// A child of the page shown takes the PageHost out and puts it in a host while its siblings are still to be detached: the change is
// refused, and the page the PageHost keeps stands whole on the PageHost's host.
inline void TestRefusedChangeKeepsThePageWhole(GraphicsFixture& gpu, KeptWhole how)
{
    const D2D1_RECT_F bounds    = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    auto view                   = std::make_unique<PageView>(gpu, bounds);
    auto other                  = std::make_unique<PageView>(gpu, bounds);
    PageView& shown             = how == KeptWhole::InAnotherHost ? *other : *view;
    DxUi::Panel* const holder   = view->root->AddChild<DxUi::Panel>(); // taken out and put in a host with the PageHost in it
    DxUi::PageHost* const pages = holder->AddChild<DxUi::PageHost>();
    view->pages                 = pages;
    pages->SetBounds(bounds);
    pages->SetPage(MakePage(bounds, 0u));
    static_cast<void>(MsToLanding(*view));
    FamilyPage family;
    pages->SetPage(std::move(family.page));
    if (how != KeptWhole::NeverPainted)
    {
        static_cast<void>(MsToLanding(*view));
        SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    }
    const std::weak_ptr<int> pagesLifetime = DxUi::GetControlLifetimeToken(*pages);
    std::unique_ptr<DxUi::Control> removed;
    size_t runs         = 0u;
    family.acts->action = [&]
    {
        ++runs;
        shown.view.Controls().SetRoot(TakeOut(*view->root, holder));
        shown.root = holder;
    };
    if (how == KeptWhole::OutOnceMore || how == KeptWhole::DestroyedAtTheEnd || how == KeptWhole::AskedOnceMore)
        family.acts->action = [&, putBack = std::exchange(family.acts->action, nullptr)]
        {
            if (how == KeptWhole::AskedOnceMore)
                putBack();
            ActingChild* const again = how == KeptWhole::AskedOnceMore ? family.then : family.acts;
            again->atAttach          = true;
            again->action            = [&]
            {
                ++runs;
                removed = TakeOut(*holder, pages);
                if (how == KeptWhole::DestroyedAtTheEnd)
                    removed.reset();
                else if (how == KeptWhole::AskedOnceMore)
                    view.reset();
            };
            if (how != KeptWhole::AskedOnceMore)
                putBack();
        };
    auto incoming                             = std::make_unique<ActingPage>();
    const std::weak_ptr<int> incomingLifetime = DxUi::GetControlLifetimeToken(*incoming);
    pages->SetPage(std::move(incoming));
    Check(incomingLifetime.expired(), "refused change: the page the call brought is destroyed");
    if (how == KeptWhole::AskedOnceMore)
        Check(runs == 1u && view, "refused change: a child that was not detached yet does not join the host again");
    if (how == KeptWhole::DestroyedAtTheEnd)
    {
        Check(runs == 2u && pagesLifetime.expired() && family.lifetime.expired(), "refused change: the PageHost is destroyed with its page");
        std::cout << "PASS W5.6 a refused page change whose PageHost is destroyed as its page is put together\n";
        return;
    }
    Check(pages->GetPage() == family.kept && ! family.lifetime.expired() && ! pages->HasActiveTransition(),
          "refused change: the PageHost keeps its page at rest");
    if (how == KeptWhole::OutOnceMore)
    {
        Check(runs == 2u && removed.get() == pages, "refused change: the PageHost is out of its host again");
        Check(family.StandsOn(nullptr), "refused change: no child of its page is left on the host it was taken out of");
        ShowPageHost(shown, std::move(removed), pages);
    }
    Check(DxUi::AssignAccess::Host(*pages) == &shown.view.Controls() && family.StandsOn(&shown.view.Controls()),
          "refused change: the page and every child of it are on the PageHost's host");
    const std::vector<uint8_t> before = shown.Pixels();
    family.last->SetText(L"Something else");
    Check(shown.Pixels() != before, "refused change: a child after the one that acted still has its host paint it");
    std::cout << "PASS W5.6 a refused page change keeps its page whole (" << static_cast<int>(how) << ")\n";
}

// A child of the page shown takes the PageHost out and puts it back; as the page joins the host again, the child before it takes the
// PageHost out for good. Neither the children after that one nor those the first detach had still to reach stay on the host, which
// may then be destroyed: the page is shown by another (a child left on the destroyed host reads it there, seen under the sanitizer).
inline void TestRefusedChangeOutByAnEarlierChild(GraphicsFixture& gpu, bool hostDestroyed)
{
    const D2D1_RECT_F bounds    = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    auto view                   = std::make_unique<PageView>(gpu, bounds);
    auto other                  = std::make_unique<PageView>(gpu, bounds);
    DxUi::Panel* const holder   = view->root->AddChild<DxUi::Panel>();
    DxUi::PageHost* const pages = holder->AddChild<DxUi::PageHost>();
    view->pages                 = pages;
    pages->SetBounds(bounds);
    FamilyPage family;
    pages->SetPage(std::move(family.page));
    static_cast<void>(MsToLanding(*view));
    SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    std::unique_ptr<DxUi::Control> removed;
    size_t runs         = 0u;
    family.then->action = [&]
    {
        ++runs;
        family.acts->atAttach = true;
        family.acts->action   = [&]
        {
            ++runs;
            removed = TakeOut(*holder, pages);
        };
        view->view.Controls().SetRoot(TakeOut(*view->root, holder));
        view->root = holder;
    };
    pages->SetPage(std::make_unique<ActingPage>());
    const bool whole = family.StandsOn(nullptr);
    if (hostDestroyed)
        view.reset();
    PageView& shown = hostDestroyed ? *other : *view;
    ShowPageHost(shown, std::move(removed), pages);
    Check(runs == 2u && pages->GetPage() == family.kept, "out by an earlier child: both acted and the PageHost keeps its page");
    Check(whole, "out by an earlier child: no child of the page is on the host the PageHost has left");
    Check(family.StandsOn(&shown.view.Controls()), "out by an earlier child: the page is whole where it is shown next");
    static_cast<void>(shown.Pixels());
    std::cout << "PASS W5.6 a refused page change, out by an earlier child" << (hostDestroyed ? ", the host destroyed\n" : "\n");
}

// A PageHost taken out in the middle of a slide is put in another view by the detach of a child of its page: the slide ends there (its
// snapshots are the first view's), and the page is whole on the second.
inline void TestSlideEndsWhenItsPageMovesThePageHost(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    PageView view(gpu, bounds);
    PageView other(gpu, bounds);
    DxUi::PageHost* const pages              = view.pages;
    const std::weak_ptr<int> leavingLifetime = DxUi::GetControlLifetimeToken(*view.firstPage);
    FamilyPage family;
    pages->SetPage(std::move(family.page));
    view.Advance(16u);
    view.Advance(32u);
    Check(pages->HasActiveTransition() && ! leavingLifetime.expired(), "a slide moved to another view: it has begun");
    family.acts->action = [&] { ShowPageHost(other, TakeOut(*view.root, pages), pages); };
    auto kept           = std::make_unique<DxUi::Panel>();
    view.view.Controls().SetRoot(std::move(kept)); // the whole tree leaves the first view
    Check(DxUi::AssignAccess::Host(*pages) == &other.view.Controls() && family.StandsOn(&other.view.Controls()),
          "a slide moved to another view: the page is whole there");
    Check(! pages->HasActiveTransition() && leavingLifetime.expired() && DxUi::PageTransitionAccess::SnapshotBytes(*pages) == 0u,
          "a slide moved to another view: it has ended");
    static_cast<void>(other.Pixels());
    std::cout << "PASS W5.6 a slide ends when its page moves the PageHost to another view\n";
}

// A child of the page SetPage was given takes the PageHost out as it joins the host, and destroys that host: the page, which is not
// yet the PageHost's and in no tree, leaves with every child before the host goes, and is shown with the PageHost elsewhere.
inline void TestChildOfTheIncomingPageDestroysTheHost(GraphicsFixture& gpu, bool animates)
{
    auto view                   = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    auto other                  = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::PageHost* const pages = view->pages;
    if (! animates)
        SetMotionTheme(*view, true, DxUi::MotionMode::Remove);
    FamilyPage family;
    std::unique_ptr<DxUi::Control> removed;
    family.acts->atAttach = true;
    family.acts->action   = [&]
    {
        removed = TakePageHostOut(*view, pages);
        view.reset();
    };
    pages->SetPage(std::move(family.page));
    Check(! view && removed.get() == pages && pages->GetPage() == family.kept && ! pages->HasActiveTransition(),
          "incoming page: a PageHost taken out as the page joins ends with that page at rest");
    Check(family.StandsOn(nullptr), "incoming page: none of it is on the host that was destroyed");
    ShowPageHost(*other, std::move(removed), pages);
    Check(family.StandsOn(&other->view.Controls()), "incoming page: it is whole on the host that shows it next");
    static_cast<void>(other->Pixels());
    std::cout << "PASS W5.6 a child of the incoming page destroys the host" << (animates ? ", with motion\n" : "\n");
}

// A page class that lets no host reach it is refused before anything of the PageHost's own page is touched. With motion it was so
// before the check that follows the attach: that case is a guard.
inline void TestPageThatRefusesTheHostChangesNothing(GraphicsFixture& gpu, bool animates)
{
    class Unhosted final : public DxUi::Panel
    {
    public:
        Unhosted()                           = default;
        Unhosted(const Unhosted&)            = delete;
        Unhosted& operator=(const Unhosted&) = delete;
        Unhosted(Unhosted&&)                 = delete;
        Unhosted& operator=(Unhosted&&)      = delete;
        ~Unhosted() override                 = default;

    protected:
        void PropagateHost(DxUi::ControlHost* /*host*/) noexcept override
        {
        }
    };
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    if (! animates)
        SetMotionTheme(view, true, DxUi::MotionMode::Remove);
    std::string trail;
    auto first        = std::make_unique<ActingPage>();
    first->trail      = &trail;
    auto* const field = first->AddChild<DxUi::Button>(L"First");
    field->SetBounds(D2D1::RectF(20.0f, 20.0f, 180.0f, 52.0f));
    DxUi::Control* const kept = first.get();
    view.pages->SetPage(std::move(first));
    static_cast<void>(MsToLanding(view));
    DxUi::ControlHost& host = view.view.Controls();
    host.SetFocusControl(field, false);
    auto incoming                             = std::make_unique<Unhosted>();
    const std::weak_ptr<int> incomingLifetime = DxUi::GetControlLifetimeToken(*incoming);
    view.pages->SetPage(std::move(incoming));
    Check(incomingLifetime.expired() && trail.empty() && view.pages->GetPage() == kept && ! view.pages->HasActiveTransition(),
          "page that refuses the host: it is refused, the page shown was not detached");
    Check(DxUi::AssignAccess::Host(*kept) == &host && DxUi::AssignAccess::Host(*field) == &host && host.GetFocusControl() == field,
          "page that refuses the host: the page shown is in the host and keeps the focus");
    std::cout << "PASS W5.6 a page that refuses the host changes nothing" << (animates ? ", with motion" : "") << '\n';
}

enum class ClearedHow : uint8_t
{
    BackInTheHost, // the PageHost is back in its host before the page's code returns
    LeftOut,       // it stays out
};

// SetPage(nullptr) whose page takes the PageHost out of its host as it is detached: the page stays, as it does at a change to
// another page. Back in the host, the page stands on it again with a focus and requests of its own: destroyed there without its
// detach, it would leave the host pointing to it (a use after free, seen under the address sanitizer).
inline void TestClearingAPageHostThatLeftItsHost(GraphicsFixture& gpu, ClearedHow how, bool childActs)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::PageHost* const pages = view.pages;
    DxUi::ControlHost& host     = view.view.Controls();
    auto page                   = std::make_unique<ActingPage>();
    ActingPage* const outer     = page.get();
    FamilyPage family(std::move(page));
    pages->SetPage(std::move(family.page));
    DxUi::Control* const kept = pages->GetPage();
    static_cast<void>(MsToLanding(view));
    std::unique_ptr<DxUi::Control> removed;
    size_t runs       = 0u;
    const auto action = [&]
    {
        ++runs;
        removed = TakePageHostOut(view, pages);
        if (how == ClearedHow::LeftOut)
            return;
        ShowPageHost(view, std::move(removed), pages);
        host.SetFocusControl(family.first, false);
        host.RequestAnimation(*family.first);
    };
    if (childActs)
        family.acts->action = action;
    else
        outer->action = action;
    pages->SetPage(nullptr);
    if (how == ClearedHow::BackInTheHost)
    {
        // What the host, and an application that asks it, do next with what it holds.
        if (childActs)
            host.SetFocusControl(nullptr, false);
        else if (const DxUi::Control* const focused = host.GetFocusControl())
            Check(focused->IsFocusable(), "clearing: the control with the focus can be read");
        view.Advance(16u);
        view.Advance(16u);
    }
    Check(runs == 1u && ! family.lifetime.expired() && pages->GetPage() == kept, "clearing: a PageHost that left its host keeps its page");
    Check(DxUi::AssignAccess::Host(*pages) == (how == ClearedHow::LeftOut ? nullptr : &host) && family.StandsOn(DxUi::AssignAccess::Host(*pages)),
          "clearing: the page stands whole where the PageHost stands");
    if (how == ClearedHow::LeftOut)
        ShowPageHost(view, std::move(removed), pages);
    pages->SetPage(nullptr);
    Check(! pages->GetPage() && family.lifetime.expired(), "clearing: asked again, the page leaves");
    view.Advance(16u);
    Check(! AsksForATick(view), "clearing: nothing asks for a tick");
    std::cout << "PASS W5.6 clearing a PageHost that left its host (" << static_cast<int>(how) << (childActs ? ", by a child)\n" : ", by the page)\n");
}

// A page never painted is replaced while the page before it still leaves, and its destructor takes the PageHost out: that detach ends
// the transition, which destroys the page that was leaving, and the page of the call is refused. The PageHost ends with no page. Guards what holds.
inline void TestRefusedChangeCanLeaveNoPage(GraphicsFixture& gpu, HostThen then)
{
    auto view                                = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    auto other                               = std::make_unique<PageView>(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::PageHost* const pages              = view->pages;
    auto waiting                             = std::make_unique<ActingPage>();
    waiting->atDestruction                   = true;
    ActingPage* const acts                   = waiting.get();
    const std::weak_ptr<int> leavingLifetime = DxUi::GetControlLifetimeToken(*view->firstPage);
    pages->SetPage(std::move(waiting));
    Check(pages->HasActiveTransition() && ! leavingLifetime.expired(), "no page left: the page before is still leaving");
    std::unique_ptr<DxUi::Control> removed;
    size_t runs  = 0u;
    acts->action = [&]
    {
        ++runs;
        removed = TakePageHostOut(*view, pages);
        if (then == HostThen::Destroyed)
            view.reset();
        else if (then == HostThen::TakenBack)
            ShowPageHost(*view, std::move(removed), pages);
    };
    auto incoming                             = std::make_unique<ActingPage>();
    const std::weak_ptr<int> incomingLifetime = DxUi::GetControlLifetimeToken(*incoming);
    pages->SetPage(std::move(incoming));
    Check(runs == 1u && incomingLifetime.expired() && leavingLifetime.expired(),
          "no page left: the page of the call and the one that was leaving are destroyed");
    Check(! pages->GetPage() && ! pages->HasActiveTransition() && DxUi::PageTransitionAccess::SnapshotBytes(*pages) == 0u,
          "no page left: the PageHost has none");
    PageView& shown = then == HostThen::TakenBack ? *view : *other;
    if (then != HostThen::TakenBack)
        ShowPageHost(shown, std::move(removed), pages);
    shown.Change(3u, false);
    Check(pages->GetPage() && DxUi::AssignAccess::Host(*pages->GetPage()) == &shown.view.Controls() && ! pages->HasActiveTransition(),
          "no page left: the next page is shown at once");
    std::cout << "PASS W5.6 a refused page change that leaves no page (" << static_cast<int>(then) << ")\n";
}

// A focus-lost handler of the page that leaves takes the PageHost out and puts it back: the page of the call is refused as it is when
// a detach does it, with no transition begun.
inline void TestFocusLostTakesThePageHostOutAndBack(GraphicsFixture& gpu)
{
    class Loser final : public DxUi::Control
    {
    public:
        Loser()
        {
            SetFocusable(true);
        }
        Loser(const Loser&)            = delete;
        Loser& operator=(const Loser&) = delete;
        Loser(Loser&&)                 = delete;
        Loser& operator=(Loser&&)      = delete;
        ~Loser() override              = default;
        void Paint(DxUi::ControlHost& /*host*/) const override
        {
        }
        void OnFocusChanged(DxUi::ControlHost& host, bool focused) override
        {
            DxUi::Control::OnFocusChanged(host, focused);
            if (! focused)
                if (const auto run = std::exchange(action, nullptr))
                    run();
        }
        std::function<void()> action;
    };
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::PageHost* const pages = view.pages;
    auto* const field           = view.firstPage->AddChild<Loser>();
    field->SetBounds(D2D1::RectF(200.0f, 130.0f, 290.0f, 170.0f));
    view.Frame();
    view.view.Controls().SetFocusControl(field, false);
    size_t runs   = 0u;
    field->action = [&]
    {
        ++runs;
        ShowPageHost(view, TakePageHostOut(view, pages), pages);
    };
    auto incoming                             = std::make_unique<ActingPage>();
    const std::weak_ptr<int> incomingLifetime = DxUi::GetControlLifetimeToken(*incoming);
    pages->SetPage(std::move(incoming));
    Check(runs == 1u && incomingLifetime.expired(), "focus lost: the page of the call is refused");
    Check(pages->GetPage() == view.firstPage && DxUi::AssignAccess::Host(*field) == &view.view.Controls() && ! pages->HasActiveTransition(),
          "focus lost: the PageHost keeps its page, in its host and at rest");
    std::cout << "PASS W5.6 a focus-lost handler that takes its PageHost out and back refuses the page\n";
}

// A page that runs the application's action in its tick.
class TickingPage final : public DxUi::Panel
{
public:
    TickingPage()                              = default;
    TickingPage(const TickingPage&)            = delete;
    TickingPage& operator=(const TickingPage&) = delete;
    TickingPage(TickingPage&&)                 = delete;
    TickingPage& operator=(TickingPage&&)      = delete;
    ~TickingPage() override                    = default;
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        const bool again = DxUi::Panel::Tick(host, nowTickMs);
        const auto run   = std::exchange(action, nullptr);
        if (! run)
            return again;
        run(); // may destroy this page
        return true;
    }
    std::function<void()> action;
};

// A page whose tick, inside a direct call of its PageHost's, takes the PageHost out of its host and destroys the host: the call reads
// the host no more, also when the PageHost has a transition in the host that shows it next.
inline void TestPageTickTakesThePageHostOut(GraphicsFixture& gpu, bool leavingPageTicks, bool shownByAnother)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    auto view                = std::make_unique<PageView>(gpu, bounds);
    auto other               = std::make_unique<PageView>(gpu, bounds);
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u); // the page that leaves is painted live, so it is ticked too
    const auto budget           = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    DxUi::PageHost* const pages = view->pages;
    auto ticking                = std::make_unique<TickingPage>();
    TickingPage* const acts     = ticking.get();
    pages->SetPage(std::move(ticking));
    if (leavingPageTicks)
    {
        static_cast<void>(MsToLanding(*view));
        view->Change(1u, false);
    }
    view->Advance(16u);
    view->Advance(32u);
    Check(pages->HasActiveTransition(), "page tick: a painted slide is in flight");
    std::unique_ptr<DxUi::Control> removed;
    size_t runs  = 0u;
    acts->action = [&]
    {
        ++runs;
        removed = TakePageHostOut(*view, pages);
        view.reset();
        if (shownByAnother)
        {
            ShowPageHost(*other, std::move(removed), pages);
            other->Change(3u, false);
        }
    };
    const bool again = pages->Tick(view->view.Controls(), view->view.Controls().GetAnimationTickMs() + 16u);
    Check(runs == 1u && ! view && ! again, "page tick: the host is gone and the call asks it for no other tick");
    Check(pages->HasActiveTransition() == shownByAnother && DxUi::AssignAccess::Host(*pages) == (shownByAnother ? &other->view.Controls() : nullptr),
          "page tick: the transition begun in the other host goes on");
    std::cout << "PASS W5.6 a page whose tick destroys the host (" << (leavingPageTicks ? "leaving" : "current")
              << (shownByAnother ? ", shown by another)\n" : ")\n");
}

// The tick that ends a page change asks for what the pages ask, and for no tick of its own: nothing is left to do after it. By the
// motion's end, and under a theme the transition does not fit (Reduce lands a slide, Remove lands any). A page change made by the
// page that leaves, inside that tick, is a transition of its own and keeps its ticks.
enum class LandedBy : uint8_t
{
    ItsMotion,
    Reduce,
    Remove,
};
class AskingPage final : public DxUi::Panel
{
public:
    AskingPage()                             = default;
    AskingPage(const AskingPage&)            = delete;
    AskingPage& operator=(const AskingPage&) = delete;
    AskingPage(AskingPage&&)                 = delete;
    AskingPage& operator=(AskingPage&&)      = delete;
    ~AskingPage() override                   = default;
    bool Tick(DxUi::ControlHost& host, uint64_t nowTickMs) override
    {
        static_cast<void>(DxUi::Panel::Tick(host, nowTickMs));
        ++ticks;
        return true;
    }
    size_t ticks = 0u;
};

inline void TestLandingTickAsksWhatThePagesAsk(GraphicsFixture& gpu, LandedBy by, bool pageAsks)
{
    const std::string name = std::format("landing tick ({}, {} page): ", static_cast<int>(by), pageAsks ? "asking" : "idle");
    for (const bool direct : {true, false})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Advance(16u);
        view.Advance(16u);
        Check(! AsksForATick(view), (name + "the view is at rest before the change").c_str());
        AskingPage* asking = nullptr;
        if (pageAsks)
        {
            auto page = std::make_unique<AskingPage>();
            asking    = page.get();
            page->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(4.0f, 4.0f, 296.0f, 176.0f));
            view.pages->SetPage(std::move(page));
            view.view.Controls().RequestAnimation(*asking);
        }
        else
            view.Change(1u, false);
        view.Advance(16u);
        view.Advance(16u);
        Check(view.pages->HasActiveTransition(), (name + "a painted slide is in flight").c_str());
        if (by != LandedBy::ItsMotion)
            SetMotionTheme(view, true, by == LandedBy::Reduce ? DxUi::MotionMode::Reduce : DxUi::MotionMode::Remove);
        view.Frame();
        const uint64_t stepMs = by == LandedBy::ItsMotion ? 1'000u : 16u;
        if (direct)
        {
            // As a control of the application that drives the PageHost calls it: the answer is the pages' alone.
            const bool again = view.pages->Tick(view.view.Controls(), view.view.Controls().GetAnimationTickMs() + stepMs);
            Check(! view.pages->HasActiveTransition(), (name + "a direct tick lands it").c_str());
            Check(again == pageAsks, (name + "a direct tick answers what the page asks").c_str());
            Check(view.view.NeedsPreparation(), (name + "the landing asks for its frame").c_str());
            continue;
        }
        const size_t pageTicks = asking ? asking->ticks : 0u;
        view.clockMs += stepMs;
        const DxUi::EmbeddedAnimationRequest request = view.view.AdvanceAnimation(view.clockMs);
        Check(! view.pages->HasActiveTransition(), (name + "the host's tick lands it").c_str());
        Check((request.kind != DxUi::EmbeddedAnimationRequest::Kind::None) == pageAsks, (name + "the view asks for a tick only for its page").c_str());
        Check(view.view.NeedsPreparation(), (name + "the landing asks for its frame").c_str());
        const DxUi::Detail::WorkCounterScope after;
        const std::vector<uint8_t> landed = view.Pixels();
        for (size_t step = 0u; step < 10u; ++step)
            view.Advance(16u);
        const uint64_t ticks = after.Delta().frame.tickCalls;
        std::cout << "  " << name << ticks << " ticks in the 10 frames after the landing\n";
        Check(ticks == (pageAsks ? 10u : 0u), (name + "no tick after the landing but the page's own").c_str());
        Check(! asking || asking->ticks == pageTicks + 11u, (name + "the page is ticked at the landing and after it").c_str());
        if (! pageAsks)
            Check(Compare(landed, view.Pixels()).pixels == 0u && Compare(landed, PixelsAtRest(gpu, 1u)).pixels == 0u,
                  (name + "the frame of the landing shows the page at rest").c_str());
    }
    std::cout << "PASS " << name << "no tick of its own\n";
}

inline void TestPageChangedInTheLandingTickGoesOn(GraphicsFixture& gpu)
{
    // Landed by its own end, or by a theme turned to Reduce in mid-change: PageHost::Tick returns from two places. Only the direct
    // call shows what it answers: on the host's schedule the page change made inside the tick asks for its own.
    for (const auto& [themed, direct] : {std::pair{false, true}, std::pair{false, false}, std::pair{true, true}, std::pair{true, false}})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        auto first             = std::make_unique<ActingPage>();
        first->atDestruction   = true;
        ActingPage* const acts = first.get();
        view.pages->SetPage(std::move(first));
        static_cast<void>(MsToLanding(view));
        view.Change(1u, false);
        view.Advance(16u);
        view.Advance(32u);
        Check(view.pages->HasActiveTransition(), "page changed in the landing tick: a painted slide is in flight");
        size_t runs  = 0u;
        acts->action = [&]
        {
            ++runs;
            view.Change(2u, false);
        };
        const uint64_t stepMs = themed ? 16u : 1'000u;
        if (themed)
        {
            SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
            view.Frame();
            Check(runs == 0u && view.pages->HasActiveTransition(), "page changed in the landing tick: the turned theme waits for the tick");
        }
        bool again = false;
        if (direct)
            again = view.pages->Tick(view.view.Controls(), view.view.Controls().GetAnimationTickMs() + stepMs);
        else
        {
            view.clockMs += stepMs;
            again = view.view.AdvanceAnimation(view.clockMs).kind != DxUi::EmbeddedAnimationRequest::Kind::None;
        }
        Check(runs == 1u && view.pages->HasActiveTransition(), "page changed in the landing tick: its transition is in flight");
        Check(again, "page changed in the landing tick: the tick asks for the next one");
        view.Frame();
        Check(MsToLanding(view) != 0u && ! AsksForATick(view), "page changed in the landing tick: it lands, and nothing is asked after it");
    }
    std::cout << "PASS a page changed in the landing tick keeps its ticks\n";
}

// High Contrast under Reduce: the same cross-fade in place.
inline void TestReduceCrossFadesInHighContrast(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    DxUi::ThemePalette theme = view.view.Controls().GetTheme();
    theme.highContrast       = true;
    view.view.Controls().SetTheme(theme);
    SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
    view.Advance(16u);
    view.Advance(16u);
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
    TransformProbe* arrives                   = nullptr;
    view.pages->SetPage(MakeProbedPage(view, 1u, arrives), L"hero");
    const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*view.pages);
    Check(probe.CountFor(*view.pages) == 1u && started && started->token == DxUi::Detail::MotionToken::CurveFade,
          "W5.14 High Contrast: a page change makes one start, on curve.fade");
    view.Frame();
    static_cast<void>(view.view.AdvanceAnimation(view.clockMs)); // the baseline of an idle view's timeline
    size_t faded = 0u;
    uint64_t ms  = 0u;
    for (; ms < 1000u && view.pages->HasActiveTransition(); ms += 10u)
    {
        const float opacity = view.State().incomingOpacity;
        faded += opacity > 0.0f && opacity < 1.0f ? 1u : 0u;
        view.Advance(10u);
    }
    Check(ms == 140u && faded >= 10u, "W5.14 High Contrast: the page fades for 140 ms");
    Check(arrives->paints >= 10u && PaintedInPlace(*arrives), "W5.14 High Contrast: the new page is painted in place in every frame");
    std::cout << "PASS W5.14 High Contrast cross-fades in place under Reduce\n";
}

// A PageHost that is not shown (itself, an ancestor or its view hidden, or its view of no size), under each form: the page changes at once, the page that left
// is gone when SetPage returns, and nothing is started, held or asked. Disabled, or given its second page before any paint, under Reduce: it cross-fades as any
// other.
inline void TestReduceWhileNotSeen(GraphicsFixture& gpu)
{
    using DxUi::Detail::MotionToken;
    using DxUi::Detail::PageTransitionMode;
    enum class How : uint8_t
    {
        Hidden,
        AncestorHidden,
        ViewHidden,
        ViewEmpty,
        Disabled,
        NotPainted,
    };
    struct Case
    {
        How how;
        PageTransitionMode mode;
    };
    bool held          = true;
    const auto require = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  " << what << '\n';
            held = false;
        }
    };
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    const auto restore                        = wil::scope_exit([previous]() noexcept { DxUi::Detail::InstallMotionProbe(previous); });
    for (const auto [how, mode] : {Case{How::Hidden, PageTransitionMode::Remove},
                                   Case{How::Hidden, PageTransitionMode::Reduce},
                                   Case{How::Hidden, PageTransitionMode::Full},
                                   Case{How::AncestorHidden, PageTransitionMode::Remove},
                                   Case{How::AncestorHidden, PageTransitionMode::Reduce},
                                   Case{How::AncestorHidden, PageTransitionMode::Full},
                                   Case{How::ViewHidden, PageTransitionMode::Remove},
                                   Case{How::ViewHidden, PageTransitionMode::Reduce},
                                   Case{How::ViewHidden, PageTransitionMode::Full},
                                   Case{How::ViewEmpty, PageTransitionMode::Remove},
                                   Case{How::ViewEmpty, PageTransitionMode::Reduce},
                                   Case{How::ViewEmpty, PageTransitionMode::Full},
                                   Case{How::Disabled, PageTransitionMode::Reduce},
                                   Case{How::NotPainted, PageTransitionMode::Reduce}})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        SetMotionTheme(view, mode != PageTransitionMode::Full, mode == PageTransitionMode::Remove ? DxUi::MotionMode::Remove : DxUi::MotionMode::Reduce);
        // A PageHost of its own under a panel that can be hidden (a host paints its root whatever its visibility).
        auto* const panel = view.root->AddChild<DxUi::Panel>();
        panel->SetBounds(view.bounds);
        view.pages = panel->AddChild<DxUi::PageHost>();
        view.pages->SetBounds(view.bounds);
        view.pages->SetPage(MakePage(view.bounds, 0u));
        if (how != How::NotPainted)
            for (size_t frame = 0u; frame < 3u; ++frame)
                view.Advance(16u);
        const auto show = [&](bool visible)
        {
            if (how == How::Hidden)
                view.pages->SetVisible(visible);
            else if (how == How::AncestorHidden)
                panel->SetVisible(visible);
            else if (how == How::ViewHidden)
                view.view.SetVisible(visible);
            else
            {
                view.width  = visible ? kWidth : 0u;
                view.height = visible ? kHeight : 0u;
                view.Frame();
            }
        };
        if (how == How::Disabled)
            view.pages->SetEnabled(false);
        const bool unseen = how != How::Disabled && how != How::NotPainted;
        if (unseen)
        {
            const std::vector<uint8_t> before = view.Pixels();
            show(false);
            view.Advance(16u);
            const std::weak_ptr<int> leaving = DxUi::GetControlLifetimeToken(*view.pages->GetPage());
            probe.Clear();
            const DxUi::Detail::WorkCounterScope scope;
            view.Change(1u, true);
            std::cout << "W5.6 not shown " << static_cast<int>(how)
                      << (mode == PageTransitionMode::Remove   ? " Remove"
                          : mode == PageTransitionMode::Reduce ? " Reduce"
                                                               : " full")
                      << ": active " << view.pages->HasActiveTransition() << ", the page that left " << (leaving.expired() ? "gone" : "held") << ", "
                      << probe.CountFor(*view.pages) << " starts, " << probe.CountFor(*view.pages, true) << " landings\n";
            require(! view.pages->HasActiveTransition() && leaving.expired(), "W5.6 not shown: the page changes at once and the page that left is gone");
            require(probe.CountFor(*view.pages) == 0u && probe.CountFor(*view.pages, true) == 1u, "W5.6 not shown: one landing is recorded and no start");
            require(probe.count == 1u && probe.starts[0].token == (mode == PageTransitionMode::Reduce ? MotionToken::CurveFade : MotionToken::CurvePage) &&
                        probe.starts[0].kind == DxUi::Detail::MotionFieldKind::Value,
                    "W5.6 not shown: the landing is recorded under the token of the change's form");
            require(view.State().snapshotBytes == 0u && ! DxUi::PageTransitionAccess::HoldsContext(*view.pages), "W5.6 not shown: nothing is held");
            for (size_t frame = 0u; frame < 20u; ++frame)
            {
                require(! AsksForATick(view), "W5.6 not shown: no tick is asked");
                view.Advance(16u);
            }
            require(scope.Delta().frame.tickCalls == 0u && scope.Delta().memory.pageSnapshotBytes == 0u,
                    "W5.6 not shown: nothing is ticked and no picture is made");
            show(true);
            // A control not shown has no tick whatever it asked for; one it had asked for would come now.
            require(! AsksForATick(view), "W5.6 not shown: shown again, no tick was asked");
            const std::vector<uint8_t> shown = view.Pixels();
            require(! view.pages->HasActiveTransition(), "W5.6 not shown: shown again, no transition plays");
            for (size_t frame = 0u; frame < 100u; ++frame)
                view.Advance(16u);
            require(shown != before && shown == view.Pixels(), "W5.6 not shown: the first frame shown again is the new page at rest");
        }
        else
        {
            view.Change(1u, true);
            view.Frame();
            Check(view.pages->HasActiveTransition() && view.State().snapshotBytes == 300u * 180u * 4u && AsksForATick(view),
                  "W5.14 disabled or not painted: the page change cross-fades");
            Check(MsToLanding(view) == 140u, "W5.14 disabled or not painted: and lands at 140 ms");
        }
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u && ! AsksForATick(view),
              "W5.14 not seen: once shown and landed, no picture is held and no tick is asked");
    }
    Check(held, "W5.6 not shown: a page change lands at once, holds and asks nothing, and shows its page at rest");
    std::cout << "PASS W5.14 a page change that is not shown, or on a disabled or unpainted PageHost\n";
}

// A transition whose ticks nobody asks for any more (the diagnostics freeze that held it is lifted, or its request was cancelled)
// resumes when it is painted, and lands.
inline void TestPaintResumesATransitionNobodyTicks(GraphicsFixture& gpu)
{
    for (const bool frozen : {true, false})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, false);
        view.Advance(16u);
        view.Advance(16u);
        if (frozen)
        {
            view.pages->DebugFreezeTransitionProgress(0.5f);
            for (size_t frame = 0u; frame < 3u; ++frame)
                view.Advance(16u);
            view.pages->DebugUnfreezeTransitionProgress();
        }
        else
            view.view.Controls().CancelAnimation(*view.pages);
        Check(view.pages->HasActiveTransition() && ! AsksForATick(view), "paint resume: a transition is active and nothing asks for its ticks");
        view.view.Controls().Invalidate();
        view.Frame();
        Check(view.pages->HasActiveTransition() && AsksForATick(view), "paint resume: painting it asks for its ticks again");
        for (size_t frame = 0u; frame < 100u && view.pages->HasActiveTransition(); ++frame)
            view.Advance(16u);
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u && ! AsksForATick(view), "paint resume: it lands and rests");
    }
    std::cout << "PASS W5.6 painting a transition nobody ticks resumes it\n";
}

// A view hidden or emptied, then detached and attached again, is a new view that is shown: its page changes animate.
inline void TestPageChangeAfterAReattach(GraphicsFixture& gpu)
{
    for (const bool hidden : {true, false})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        if (hidden)
            view.view.SetVisible(false);
        else
            Hr(view.view.Prepare(0u, 0u, view.dpi), "reattach: a view of no size");
        view.Change(1u, false);
        Check(! view.pages->HasActiveTransition(), "reattach: a page change in a hidden or empty view lands at once");
        view.view.Detach();
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "reattach: graphics");
        Hr(view.view.Attach(std::move(graphics), StoppedTestClock()), "reattach: attach");
        auto panel = std::make_unique<DxUi::Panel>();
        view.root  = panel.get();
        view.pages = view.root->AddChild<DxUi::PageHost>();
        view.pages->SetBounds(view.bounds);
        view.pages->SetPage(MakePage(view.bounds, 0u));
        view.view.Controls().SetRoot(std::move(panel));
        view.Change(1u, false); // before any Prepare of the new attachment, which would say itself that the view is shown
        Check(view.pages->HasActiveTransition(), "reattach: a page change in the view attached again animates");
        view.Frame();
        Check(view.pages->HasActiveTransition() && AsksForATick(view), "reattach: and its first frame asks for the ticks");
        static_cast<void>(MsToLanding(view));
    }
    std::cout << "PASS W5.6 a page change in a view attached again after it was hidden or empty\n";
}

// A page over the snapshot budget under Reduce: both pages are painted live, no picture is made.
inline void TestReduceOverTheSnapshotBudget(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    SetMotionTheme(view, true, DxUi::MotionMode::Remove);
    TransformProbe* leaves = nullptr;
    view.pages->SetPage(MakeProbedPage(view, 1u, leaves));
    SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
    view.Advance(16u);
    view.Advance(16u);
    DxUi::Detail::SetPageSnapshotBudgetForTest(1000u);
    const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
    const DxUi::Detail::WorkCounterScope scope;
    TransformProbe* arrives = nullptr;
    view.pages->SetPage(MakeProbedPage(view, 2u, arrives));
    const std::weak_ptr<int> leavesLifetime = DxUi::GetControlLifetimeToken(*leaves);
    leaves->paints                          = 0u;
    leaves->moved                           = 0u;
    view.Frame();
    static_cast<void>(view.view.AdvanceAnimation(view.clockMs)); // the baseline of an idle view's timeline
    for (size_t frame = 0u; frame < 5u; ++frame)
        view.Advance(10u);
    const DxUi::PageHostDebugState state = view.State();
    Check(view.pages->HasActiveTransition() && state.incomingOpacity > 0.0f && state.incomingOpacity < 1.0f,
          "W5.14 over the budget: the pages still cross-fade");
    Check(! state.outgoingFromSnapshot && state.snapshotBytes == 0u && scope.Delta().memory.pageSnapshotBytes == 0u,
          "W5.14 over the budget: no picture is made or held");
    Check(leaves->paints >= 5u && PaintedInPlace(*leaves) && arrives->paints >= 4u && PaintedInPlace(*arrives),
          "W5.14 over the budget: both pages are painted live, in place, in each frame");
    Check(MsToLanding(view) == 90u && leavesLifetime.expired(), "W5.14 over the budget: it lands at 140 ms and the page that left is gone");
    std::cout << "PASS W5.14 over the snapshot budget both pages are painted live under Reduce\n";
}

// A slide held by the diagnostics seam when the theme turns to Reduce: the next tick lands it.
inline void TestTurnToReduceLandsAFrozenSlide(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    view.Advance(16u);
    view.Change(1u, true);
    view.Advance(16u);
    view.pages->DebugFreezeTransitionProgress(0.5f);
    static_cast<void>(view.pages->Tick(view.view.Controls(), view.clockMs + 1000u));
    Check(view.pages->HasActiveTransition() && view.State().snapshotBytes != 0u, "W5.14 frozen: a frozen slide does not land by itself");
    SetMotionTheme(view, true, DxUi::MotionMode::Reduce);
    static_cast<void>(view.pages->Tick(view.view.Controls(), view.clockMs + 1010u));
    Check(! view.pages->HasActiveTransition() && view.State().snapshotBytes == 0u, "W5.14 frozen: the tick after a turn to Reduce lands it");
    std::cout << "PASS W5.14 a turn to Reduce lands a frozen slide\n";
}
#endif

// W5.6 gate, "remove": a page change lands in one frame, with no flight and no tick requested after it. A connected change
// (a source and a target for the element) and a plain one, each on a view that has settled.
inline void TestRemoveLandsInOneFrameWithNoTickAfter(GraphicsFixture& gpu)
{
    for (const bool connected : {false, true})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f), kWidth, kHeight, 96.0f, true);
        view.Advance(16u);
        Check(view.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None, "W5.6 remove: the settled view asks for no tick");
        const std::vector<uint8_t> before = view.Pixels(); // the old page
        view.Change(1u, connected);
        const DxUi::PageHostDebugState state = view.State();
        Check(! view.pages->HasActiveTransition() && ! state.active && ! state.hasConnectedAnimation,
              "W5.6 remove: the page change lands at once with no flight");
        Check(state.incomingOffsetXDip == 0.0f && state.outgoingOffsetXDip == 0.0f, "W5.6 remove: no page is offset");
        Check(view.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None, "W5.6 remove: no tick is requested after the change");
        const std::vector<uint8_t> landed = view.Pixels(); // the first frame after SetPage
        Check(Compare(before, landed).pixels != 0u, "W5.6 remove: the first frame is no longer the old page");
        // The new page at rest, from a view with motion whose transition ran to its end: the frame that landed is that page.
        {
            PageView moving(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
            moving.Advance(16u);
            moving.Change(1u, connected);
            for (size_t frame = 0u; frame < 400u && (frame == 0u || moving.pages->HasActiveTransition()); ++frame)
                moving.Advance(16u);
            Check(! moving.pages->HasActiveTransition(), "W5.6 remove: the view with motion ends its transition");
            moving.Advance(16u);
            const PixelDifference atRest = Compare(landed, moving.Pixels());
            std::cout << "W5.6 remove " << (connected ? "connected" : "plain") << ": the first frame differs from the new page at rest in " << atRest.pixels
                      << " pixels\n";
            Check(atRest.pixels == 0u, "W5.6 remove: the first frame is the new page at rest");
        }
        view.Advance(16u);
        view.Advance(500u);
        Check(view.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::None, "W5.6 remove: still no tick later");
        const PixelDifference difference = Compare(landed, view.Pixels());
        std::cout << "W5.6 remove " << (connected ? "connected" : "plain") << ": the frame after later ticks differs from the first frame in "
                  << difference.pixels << " pixels\n";
        Check(difference.pixels == 0u, "W5.6 remove: the first frame is already the final one");
    }
    std::cout << "PASS W5.6 remove: lands in one frame, no flight, no tick after\n";
}

// ---- Rule 5: the snapshot budget, both sides ------------------------------------------------------------------------------------

inline void TestSnapshotBudgetBothSides(GraphicsFixture& gpu)
{
#if ! defined(DXUI_W56_BEFORE)
    // The page's own bytes: 300 x 180 DIP at 96 DPI, 216,000 bytes. A budget of exactly that fits; one byte less does not.
    constexpr uint64_t kPageBytes = 300ull * 180ull * 4ull;
    for (const bool fits : {true, false})
    {
        DxUi::Detail::SetPageSnapshotBudgetForTest(fits ? kPageBytes : kPageBytes - 1u);
        const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        const std::vector<uint8_t> live = view.Pixels();
        view.Change(1u, false);
        view.pages->DebugFreezeTransitionProgress(0.0f);
        const std::vector<uint8_t> first     = view.Pixels();
        const DxUi::PageHostDebugState state = view.State();
        const DxUi::EmbeddedStatistics stats = view.view.GetStatistics();
        std::cout << "W5.6 rule 5 budget " << (fits ? kPageBytes : kPageBytes - 1u) << " bytes: snapshot " << state.outgoingFromSnapshot << ", "
                  << stats.pageSnapshotBytes << " bytes held\n";
        Check(state.outgoingFromSnapshot == fits, "W5.6 rule 5: the outgoing page is snapshotted exactly when it fits the budget");
        Check(stats.pageSnapshotBytes == (fits ? kPageBytes : 0u) && state.snapshotBytes == stats.pageSnapshotBytes,
              "W5.6 rule 5: the view's statistics report the snapshot bytes the PageHost holds");
        Check(WithinRule2(CompareCoverage(live, first, view.width, view.height)), "W5.6 rule 5: either way the first frame equals the live frame (rule 2)");
        view.pages->DebugUnfreezeTransitionProgress();
        view.Advance(16u); // the frame that registers the resumed transition's wake
        view.Advance(1000u);
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 5: the transition lands");
        Check(view.view.GetStatistics().pageSnapshotBytes == 0u, "W5.6 rule 5: the snapshots are released at settle");
    }
#endif
    {
        // A 4K page (3840 x 2160 pixels, 33 MiB) does not fit the 16 MiB budget: it is painted live, at full quality, and its
        // frames still create no layer.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 3840.0f, 2160.0f), 3840u, 2160u);
        view.Change(1u, true);
        view.Advance(16u);
        const DxUi::Detail::WorkCounterScope scope;
        view.Advance(16u);
        view.Advance(16u);
        const uint64_t layers = scope.Delta().resources.layer.created;
#if ! defined(DXUI_W56_BEFORE)
        const DxUi::PageHostDebugState state = view.State();
        std::cout << "W5.6 rule 5 4K page: snapshot " << state.outgoingFromSnapshot << ", " << state.snapshotBytes << " bytes held, " << layers
                  << " layers created in 2 frames\n";
        Check(! state.outgoingFromSnapshot, "W5.6 rule 5: a 4K page does not fit the 16 MiB budget and is painted live");
        Check(state.snapshotBytes <= DxUi::Detail::kPageSnapshotBudgetBytes, "W5.6 rule 5: what is held stays within the budget");
#endif
        Check(layers == 0u, "W5.6 rule 5: a page painted live for its transition creates no layer per frame");
    }
    std::cout << "PASS W5.6 rule 5: the budget's two sides\n";
}

// ---- Rule 8: size, DPI and device changes land at once ------------------------------------------------------------------------

inline void TestSizeDpiAndDeviceChangesLand(GraphicsFixture& gpu)
{
    enum class Change
    {
        Size,
        Dpi,
        Device,
    };
    for (const Change change : {Change::Size, Change::Dpi, Change::Device})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        view.Advance(16u);
        Check(view.pages->HasActiveTransition(), "W5.6 rule 8: the transition is in flight");
        const char* name = "size";
        switch (change)
        {
            case Change::Size:
                view.bounds = D2D1::RectF(0.0f, 0.0f, 280.0f, 170.0f);
                view.pages->SetBounds(view.bounds);
                break;
            case Change::Dpi:
                name     = "DPI";
                view.dpi = 120.0f;
                break;
            case Change::Device:
            {
                name = "device";
                std::shared_ptr<DxUi::GraphicsDevice> graphics;
                Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.6 replacement graphics");
                Hr(view.view.ReplaceDevice(std::move(graphics)), "W5.6 replace the device");
                break;
            }
        }
        // The frame after the change shows the incoming page alone, at rest (no stretched or stale picture), and the next tick
        // ends the transition.
        const std::vector<uint8_t> landed = view.Pixels();
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 8: the transition lands at once");
        const std::vector<uint8_t> rest  = view.Pixels();
        const PixelDifference difference = Compare(landed, rest);
        std::cout << "W5.6 rule 8 " << name << " change mid-flight: the landing frame differs from the page at rest in " << difference.pixels << " pixels\n";
        Check(difference.pixels == 0u, "W5.6 rule 8: the frame after the change is the incoming page at rest");
#if ! defined(DXUI_W56_BEFORE)
        Check(view.view.GetStatistics().pageSnapshotBytes == 0u, "W5.6 rule 8: the snapshots are released");
#endif
    }
    std::cout << "PASS W5.6 rule 8: size, DPI and device changes land the transition at once\n";
}

// ---- Rule 10: the incremental-versus-fresh oracle ------------------------------------------------------------------------------

inline void TestPageTransitionParity(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    IncrementalParity::RunParityScript(
        PageTransitionScript::Script<EmbeddedParity::EmbeddedParityScene>(), make, "embedded", "DxUi.EmbeddedTests.exe --test-page-transitions");
    // The oracle above holds only if transition frames really take the region path: a transition frame repaints the
    // PageHost's bounds alone, not the whole view.
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f), 640u, 400u);
        view.Change(1u, true);
        view.Advance(16u);
        const DxUi::Detail::WorkCounterScope scope;
        view.Advance(16u);
        view.Advance(16u);
        const auto delta = scope.Delta();
        std::cout << "W5.6 rule 10: 2 transition frames: " << delta.frame.paintRegionFull << " whole-view repaints, " << delta.frame.paintRegionRects
                  << " region rectangles\n";
        Check(view.pages->HasActiveTransition() && delta.frame.paintRegionFull == 0u && delta.frame.paintRegionRects > 0u,
              "W5.6 rule 10: a transition frame is drawn as a region frame (the PageHost's bounds), not a whole-view repaint");
    }
    std::cout << "PASS W5.6 rule 10: page transitions in the incremental-versus-fresh oracle\n";
}

// The FX11 gate's allocation clause, attributed: a slide of FX11's page beside FX11's other controls, without and with its Tree.
// A transition frame repaints the PageHost's bounds alone (rule 10), so the controls beside it are not repainted; whatever
// they are, every tick and paint after the first frame allocates nothing, in both cases.
inline void TestSlideFramesAllocateNothing(GraphicsFixture& gpu)
{
    static PerformanceFixtures::Fx11::MotionTreeModel model;
    for (const bool withTree : {false, true})
    {
        PageView view(gpu, D2D1::RectF(8.0f, 8.0f, 232.0f, 168.0f), 480u, 360u);
        const auto fxPage = []()
        {
            auto page = std::make_unique<DxUi::Panel>();
            page->AddChild<DxUi::Label>(L"Page 7")->SetBounds(D2D1::RectF(8.0f, 8.0f, 216.0f, 32.0f));
            page->AddChild<DxUi::Label>(L"Slides in from the trailing side")->SetBounds(D2D1::RectF(8.0f, 40.0f, 216.0f, 64.0f));
            page->AddChild<DxUi::Button>(L"Continue")->SetBounds(D2D1::RectF(8.0f, 72.0f, 120.0f, 104.0f));
            return page;
        };
        if (withTree)
        {
            auto* tree = view.root->AddChild<DxUi::Tree>();
            tree->SetBounds(D2D1::RectF(240.0f, 8.0f, 472.0f, 352.0f));
            tree->SetModel(&model);
            tree->SetDelegate(&model);
            model.Bind(tree);
        }
        view.root->AddChild<DxUi::Toggle>(L"Wi-Fi")->SetBounds(D2D1::RectF(8.0f, 176.0f, 232.0f, 204.0f));
        view.root->AddChild<DxUi::Checkbox>(L"Remember")->SetBounds(D2D1::RectF(8.0f, 208.0f, 232.0f, 236.0f));
        view.root->AddChild<DxUi::Slider>()->SetBounds(D2D1::RectF(8.0f, 240.0f, 232.0f, 268.0f));
        auto* combo = view.root->AddChild<DxUi::ComboBox>();
        combo->SetBounds(D2D1::RectF(8.0f, 272.0f, 232.0f, 300.0f));
        std::vector<DxUi::ComboBox::Item> items;
        for (size_t index = 0u; index < 6u; ++index)
            items.push_back({L"v" + std::to_wstring(index), L"Choice " + std::to_wstring(index + 1u)});
        combo->SetItems(std::move(items));
        combo->SetSelectedIndex(0u);
        view.pages->SetPage(fxPage());
        view.Advance(1000u);
        view.Advance(16u);
        view.pages->SetPage(fxPage());
        view.Advance(16u); // the first frame: the snapshot is made
        const bool wasCounting = countAllocations;
        countAllocations       = true;
        const size_t before    = allocations;
        size_t frames          = 0u;
        while (view.pages->HasActiveTransition() && frames < 100u)
        {
            view.Advance(16u);
            ++frames;
        }
        const size_t made = allocations - before;
        countAllocations  = wasCounting;
        std::cout << "W5.6 FX11 slide " << (withTree ? "with" : "without") << " FX11's Tree: " << frames << " frames after the first, " << made
                  << " allocations\n";
        Check(frames > 5u && ! view.pages->HasActiveTransition(), "W5.6 FX11 slide: the slide runs and lands");
        Check(made == 0u, "W5.6 FX11: a page slide's ticks and paints allocate nothing after its first frame, with or without the Tree");
    }
    std::cout << "PASS W5.6 FX11 slide: the transition's frames allocate nothing, with and without the Tree beside it\n";
}

// ---- W5.13: a page slide keeps the text's rows on its border's rows ------------------------------------------------------

// The plan's gate on the embedded host at 100, 125, 150 and 175% (CrispMotion::RunPageSlideKeepsTextRows, shared with the
// window host's twin TestNativePageSlideKeepsTextRows): in every frame of a slow FX11 PageHost slide the text's first ink row is
// as far under its box's border row as at rest.
inline void TestFx11SlideKeepsTextRowsOnTheBorderRows(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispMotion::RunPageSlideKeepsTextRows<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

#if ! defined(DXUI_W56_BEFORE)
[[nodiscard]] inline float LargestEdgeDifference(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return (std::max)({std::fabs(a.left - b.left), std::fabs(a.top - b.top), std::fabs(a.right - b.right), std::fabs(a.bottom - b.bottom)});
}

// F1: an incoming page whose layout runs after SetPage (a FlexPanel, never laid out before): the flight ends at the target's
// laid-out rectangle, and the last flight frame equals the frame at rest.
inline void TestFlightEndsAtLaidOutTarget(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    auto page = std::make_unique<DxUi::FlexPanel>();
    Hr(page->SetPadding(40.0f, 60.0f, 40.0f, 20.0f), "W5.6 F1 padding");
    Hr(page->SetGap(8.0f), "W5.6 F1 gap");
    page->AddChild<DxUi::Label>(L"Details");
    auto* target = page->AddChild<DxUi::Button>(L"Open");
    target->SetPrimary(true);
    target->SetConnectedAnimationKey(L"hero");
    const D2D1_RECT_F unlaid = target->GetBounds();
    view.pages->SetPage(std::move(page), L"hero");
    view.pages->DebugFreezeTransitionProgress(1.0f);
    const std::vector<uint8_t> last      = view.Pixels();
    const DxUi::PageHostDebugState state = view.State();
    const D2D1_RECT_F laid               = target->GetBounds();
    const float off                      = LargestEdgeDifference(state.currentConnectedRectDip, laid);
    std::cout << "W5.6 F1: target before layout (" << unlaid.left << ", " << unlaid.top << ", " << unlaid.right << ", " << unlaid.bottom << "), laid out ("
              << laid.left << ", " << laid.top << ", " << laid.right << ", " << laid.bottom << "); the flight ends at (" << state.currentConnectedRectDip.left
              << ", " << state.currentConnectedRectDip.top << ", " << state.currentConnectedRectDip.right << ", " << state.currentConnectedRectDip.bottom
              << "), " << off << " DIP away\n";
    Check(state.hasConnectedAnimation, "W5.6 F1: the element flies");
    Check(LargestEdgeDifference(unlaid, laid) > 1.0f, "W5.6 F1: the target is laid out after SetPage (the case under test)");
    Check(off <= 0.5f, "W5.6 F1: the flight ends at the target's laid-out rectangle");
    view.pages->DebugUnfreezeTransitionProgress();
    view.Advance(16u);
    view.Advance(2000u);
    Check(! view.pages->HasActiveTransition(), "W5.6 F1: the transition lands");
    const std::vector<uint8_t> rest     = view.Pixels();
    const CoverageDifference difference = CompareCoverage(rest, last, view.width, view.height);
    std::cout << "W5.6 F1: the last flight frame differs from the frame at rest in " << difference.pixels << " pixels, largest channel "
              << difference.largestChannel << '\n';
    Check(WithinRule2(difference), "W5.6 F1: the last flight frame shows the element where the frame at rest does (no jump at landing)");
    std::cout << "PASS W5.6 F1: the flight ends at the target's laid-out rectangle\n";
}

// F2: after a transition nothing of it is retained, and a device replacement right after one leaves the PageHost no
// reference to the old device.
inline void TestNothingRetainedAtRest(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    view.Change(1u, true);
    view.Advance(16u);
    Check(DxUi::PageTransitionAccess::HoldsContext(*view.pages) && DxUi::PageTransitionAccess::SnapshotCount(*view.pages) > 0u,
          "W5.6 F2: in flight the PageHost holds its context and snapshots");
    view.Advance(2000u);
    Check(! view.pages->HasActiveTransition(), "W5.6 F2: the transition lands");
    Check(DxUi::PageTransitionAccess::SnapshotCount(*view.pages) == 0u && ! DxUi::PageTransitionAccess::HoldsContext(*view.pages),
          "W5.6 F2: after a landed transition the PageHost holds no context and no bitmap");
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.6 F2 replacement graphics");
    Hr(view.view.ReplaceDevice(std::move(graphics)), "W5.6 F2 replace the device");
    view.Frame();
    Check(! DxUi::PageTransitionAccess::HoldsContext(*view.pages), "W5.6 F2: after a device replacement the PageHost references no device");
    std::cout << "PASS W5.6 F2: nothing of a transition is retained at rest\n";
}

// F6, F7: hidden mid-flight, and a retarget followed by a resize before a paint, both land.
inline void TestHiddenAndRetargetResizeLand(GraphicsFixture& gpu)
{
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        view.pages->SetVisible(false);
        Check(! view.pages->HasActiveTransition() && DxUi::PageTransitionAccess::SnapshotCount(*view.pages) == 0u &&
                  ! DxUi::PageTransitionAccess::HoldsContext(*view.pages) && view.view.GetStatistics().pageSnapshotBytes == 0u,
              "W5.6 F6: hiding the PageHost mid-flight lands the transition and releases everything");
        view.pages->SetVisible(true);
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition(), "W5.6 F6: shown again, the PageHost shows its page at rest");
    }
    {
        // W10.1, a guard: a hidden embedded VIEW (not the PageHost) lands it too (EmbeddedHost::SetVisible tells the controls).
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        Check(DxUi::PageTransitionAccess::SnapshotBytes(*view.pages) > 0u, "W10.1: the transition holds its snapshots before the view is hidden");
        view.view.SetVisible(false);
        Check(! view.pages->HasActiveTransition() && DxUi::PageTransitionAccess::SnapshotBytes(*view.pages) == 0u &&
                  ! DxUi::PageTransitionAccess::HoldsContext(*view.pages) && view.view.GetStatistics().pageSnapshotBytes == 0u,
              "W10.1: a hidden embedded view lands the PageHost's transition and holds 0 snapshot bytes");
        view.view.SetVisible(true);
    }
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        view.Change(2u, true); // a retarget: its composite is pending until the next paint
        view.bounds = D2D1::RectF(0.0f, 0.0f, 280.0f, 170.0f);
        view.pages->SetBounds(view.bounds);
        const std::vector<uint8_t> landed = view.Pixels();
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition(), "W5.6 F7: a retarget followed by a resize before a paint lands the transition");
        const PixelDifference difference = Compare(landed, view.Pixels());
        std::cout << "W5.6 F7: the frame after the resize differs from the page at rest in " << difference.pixels << " pixels\n";
        Check(difference.pixels == 0u, "W5.6 F7: the frame after the resize is the incoming page at rest");
    }
    // Review 9: a flow direction change mid-flight, and a DPI change between a retarget and its composite, land it too.
    for (const bool flow : {true, false})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        view.Advance(16u);
        if (flow)
            view.root->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
        else
        {
            view.Change(2u, true); // a retarget: its composite is pending until the next paint
            view.dpi = 120.0f;
        }
        const char* const name            = flow ? "a flow direction change" : "a retarget then a DPI change";
        const std::vector<uint8_t> landed = view.Pixels();
        view.Advance(16u);
        Check(! view.pages->HasActiveTransition(), "W5.6 F7: a flow direction change, or a retarget then a DPI change, lands the transition");
        const PixelDifference difference = Compare(landed, view.Pixels());
        std::cout << "W5.6 F7: the frame after " << name << " differs from the page at rest in " << difference.pixels << " pixels\n";
        Check(difference.pixels == 0u, "W5.6 F7: the frame after the change is the incoming page at rest");
        Check(view.view.GetStatistics().pageSnapshotBytes == 0u, "W5.6 F7: nothing of the transition is held after it lands");
    }
    std::cout << "PASS W5.6 F6, F7: hidden, a retarget then a resize or a DPI change, and a flow direction change land the transition\n";
}

// F3: a page whose connected button sits in a ScrollPanel scrolled by `offset`, inside a panel at `opacity`; `fullWidth`
// lays the button out across the ScrollPanel's whole width (under its scrollbar).
[[nodiscard]] inline std::unique_ptr<DxUi::Panel> MakeScrolledPage(
    const D2D1_RECT_F& b, float offset, float opacity, DxUi::Button** hero, bool fullWidth = false)
{
    auto page = std::make_unique<DxUi::Panel>();
    page->AddChild<DxUi::CardPanel>()->SetBounds(D2D1::RectF(b.left + 4.0f, b.top + 4.0f, b.right - 4.0f, b.bottom - 4.0f));
    auto* scroll = page->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(b.left + 10.0f, b.top + 10.0f, b.right - 10.0f, b.top + 110.0f));
    scroll->SetContentHeight(400.0f);
    auto* holder = scroll->AddChild<DxUi::Panel>();
    holder->SetBounds(D2D1::RectF(b.left + 10.0f, b.top + 10.0f, b.right - 10.0f, b.top + 410.0f));
    holder->SetOpacity(opacity);
    auto* button = holder->AddChild<DxUi::Button>(L"Open");
    button->SetBounds(D2D1::RectF(fullWidth ? b.left + 10.0f : b.left + 30.0f, b.top + 70.0f, fullWidth ? b.right - 10.0f : b.left + 150.0f, b.top + 104.0f));
    button->SetPrimary(true);
    button->SetConnectedAnimationKey(L"hero");
    *hero = button;
    scroll->SetScrollOffset(offset);
    return page;
}

// F3: the element flies only when its source and target are fully visible through every clip between them and their page,
// under no faded ancestor; the flight starts where the source was drawn.
inline void TestFlightNeedsFullVisibility(GraphicsFixture& gpu)
{
    struct Case
    {
        const char* name;
        float offset;
        float opacity;
        bool flies;
        bool fullWidth = false;
        bool focused   = false;
    };
    // Review 3: a button as wide as the ScrollPanel lies partly under its scrollbar, outside the viewport the panel clips to.
    // Review 7: a focused source flush with the viewport's top has its focus ring cut there in the live paint. Since review 4
    // the focus leaves the outgoing page at SetPage, before the picture is made, so this case passed without the source
    // picture's clip too (seen): it guards rule 2 for that place, not the clip alone.
    for (const Case place : {Case{"fully in view in a scrolled ScrollPanel", 20.0f, 1.0f, true},
                             Case{"partly scrolled out", 70.0f, 1.0f, false},
                             Case{"under a faded panel", 20.0f, 0.5f, false},
                             Case{"as wide as the ScrollPanel, under its scrollbar", 20.0f, 1.0f, false, true},
                             Case{"focused, flush with the viewport's top", 60.0f, 1.0f, true, false, true}})
    {
        const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
        PageView view(gpu, bounds);
        DxUi::Button* source = nullptr;
        view.pages->SetPage(MakeScrolledPage(bounds, place.offset, place.opacity, &source, place.fullWidth));
        view.Advance(16u);
        view.Advance(2000u);
        Check(! view.pages->HasActiveTransition(), "W5.6 F3: the scrolled page is shown at rest");
        if (place.focused)
        {
            // Focused, then a key: the keyboard focus ring shows (the live paint cuts it at the viewport's top).
            view.view.Controls().SetFocusControl(source, false);
            static_cast<void>(view.view.DispatchKey(VK_SHIFT, true));
            static_cast<void>(view.view.DispatchKey(VK_SHIFT, false));
            view.Advance(2000u);
            Check(view.view.Controls().GetFocusControl() == source, "W5.6 F3: the source has the focus");
        }
        const std::vector<uint8_t> live = view.Pixels();
        view.Change(1u, true);
        view.pages->DebugFreezeTransitionProgress(0.0f);
        const std::vector<uint8_t> first     = view.Pixels();
        const DxUi::PageHostDebugState state = view.State();
        const D2D1_RECT_F laid               = source->GetBounds();
        const D2D1_RECT_F drawn              = D2D1::RectF(laid.left, laid.top - place.offset, laid.right, laid.bottom - place.offset);
        const CoverageDifference difference  = CompareCoverage(live, first, view.width, view.height);
        std::cout << "W5.6 F3 " << place.name << ": flies " << state.hasConnectedAnimation << ", starts "
                  << (state.hasConnectedAnimation ? LargestEdgeDifference(state.currentConnectedRectDip, drawn) : 0.0f)
                  << " DIP from where it was drawn; first frame " << difference.pixels << " pixels differ, largest channel " << difference.largestChannel
                  << '\n';
        Check(state.hasConnectedAnimation == place.flies, "W5.6 F3: the element flies exactly when it is fully visible under no faded ancestor");
        if (place.flies)
            Check(LargestEdgeDifference(state.currentConnectedRectDip, drawn) <= 0.5f, "W5.6 F3: the flight starts where the source was drawn");
        Check(WithinRule2(difference), "W5.6 F3: the first frame equals the live frame (rule 2)");
    }
    std::cout << "PASS W5.6 F3: the element flies only when fully visible\n";
}

// Input during a transition: a pointer inside the PageHost hits the PageHost itself, which ignores it.
inline void TestTransitionHitsThePageHost(GraphicsFixture& gpu)
{
    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    view.Change(1u, true);
    view.Advance(16u);
    Check(view.pages->HasActiveTransition(), "W5.6 input: the transition is in flight");
    Check(DxUi::RenderEffectsAccess::HitTest(*view.pages, D2D1::Point2F(150.0f, 90.0f)) == view.pages,
          "W5.6 input: a pointer inside a PageHost in transition hits the PageHost itself");
    std::cout << "PASS W5.6 input: a PageHost in transition is its own hit result\n";
}

// 0 allocations per frame after the first for a slide with a connected flight, and for the live (over-budget) path. The
// incoming page's strings were shown once before: a string new to the host's text table is laid out (and its glyph runs
// captured) where it is first drawn, the incoming page's first visible frame, which is the content's cost, not the
// transition's (seen: 8 allocations, the page's caption and its connected button's text; Core_PerformanceAndResources.md,
// "Page transition snapshots").
inline void TestConnectedAndLiveSlidesAllocateNothing(GraphicsFixture& gpu)
{
    for (const bool live : {false, true})
    {
        if (live)
            DxUi::Detail::SetPageSnapshotBudgetForTest(1u);
        const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt); });
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        for (const size_t shown : {1u, 0u})
        {
            view.Change(shown, true);
            view.Advance(16u);
            view.Advance(2000u);
            view.Advance(16u);
            Check(! view.pages->HasActiveTransition(), "W5.6 allocations: the warm-up transition landed");
        }
        view.Change(1u, true);
        view.Advance(16u); // the first frame
        Check(view.State().outgoingFromSnapshot != live, "W5.6 allocations: the outgoing page is drawn the way under test");
        const bool wasCounting = countAllocations;
        countAllocations       = true;
        const size_t before    = allocations;
        size_t frames          = 0u;
        while (view.pages->HasActiveTransition() && frames < 100u)
        {
            view.Advance(16u);
            ++frames;
        }
        const size_t made = allocations - before;
        countAllocations  = wasCounting;
        std::cout << "W5.6 allocations, connected slide " << (live ? "painted live (over the budget)" : "from snapshots") << ": " << frames
                  << " frames after the first, " << made << " allocations\n";
        Check(frames > 5u && ! view.pages->HasActiveTransition(), "W5.6 allocations: the slide runs and lands");
        Check(made == 0u, "W5.6 allocations: a connected slide allocates nothing after its first frame");
    }
    std::cout << "PASS W5.6 allocations: connected and live slides allocate nothing after their first frame\n";
}

// A sibling drawn after the target overlaps it: a flight would draw the target over its siblings and the page at rest under
// the later ones (a pop at landing), so the element does not fly and the last transition frame equals the frame at rest.
inline void TestSiblingOverlapAtLanding(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    PageView view(gpu, bounds);
    DxUi::Button* target      = nullptr;
    auto page                 = MakePage(bounds, 1u, &target);
    const D2D1_RECT_F t       = target->GetBounds();
    const D2D1_RECT_F overlap = D2D1::RectF(t.left + 20.0f, t.top + 10.0f, t.left + 70.0f, t.bottom + 20.0f);
    page->AddChild<DxUi::CardPanel>()->SetBounds(overlap);
    view.pages->SetPage(std::move(page), L"hero");
    view.pages->DebugFreezeTransitionProgress(1.0f);
    const std::vector<uint8_t> last = view.Pixels();
    const bool flew                 = view.State().hasConnectedAnimation;
    view.pages->DebugUnfreezeTransitionProgress();
    view.Advance(16u);
    view.Advance(2000u);
    const std::vector<uint8_t> rest     = view.Pixels();
    const CoverageDifference difference = CompareCoverage(rest, last, view.width, view.height);
    std::cout << "W5.6 sibling overlap: flies " << flew << "; the last transition frame differs from the frame at rest in " << difference.pixels
              << " pixels, largest channel " << difference.largestChannel;
    if (difference.pixels != 0u)
        std::cout << ", within (" << difference.minX << ", " << difference.minY << ") to (" << difference.maxX << ", " << difference.maxY << "); overlap ("
                  << overlap.left << ", " << overlap.top << ") to (" << overlap.right << ", " << overlap.bottom << ')';
    std::cout << '\n';
    // Point 11: a target that a later sibling overlaps does not fly (it would be drawn above that sibling and drop under it at
    // landing: 1290 pixels differed, largest channel 230, before this rule).
    Check(! flew, "W5.6 sibling overlap: a target that a later sibling overlaps does not fly");
    Check(difference.pixels == 0u, "W5.6 sibling overlap: the last transition frame equals the frame at rest");
    std::cout << "PASS W5.6 sibling overlap: no flight, no pop at landing\n";
}

// Review 2: a list of buttons stacked with no gap, the source the second; the target a detail page's header. The later rows
// touch the source but do not cover it (their focus reach is not their paint over it), so the element flies.
inline void TestFlightFromAStackWithNoGap(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    PageView view(gpu, bounds);
    auto list   = std::make_unique<DxUi::Panel>();
    auto* stack = list->AddChild<DxUi::StackPanel>();
    stack->SetBounds(D2D1::RectF(10.0f, 10.0f, 200.0f, 170.0f));
    stack->SetGap(0.0f);
    DxUi::Button* source = nullptr;
    for (size_t row = 0u; row < 5u; ++row)
    {
        auto* button = stack->AddChild<DxUi::Button>(L"Row " + std::to_wstring(row));
        stack->SetChildExtent(button, 30.0f);
        if (row == 1u)
        {
            button->SetConnectedAnimationKey(L"hero");
            source = button;
        }
    }
    stack->ApplyLayout();
    view.pages->SetPage(std::move(list));
    view.Advance(16u);
    view.Advance(2000u);
    Check(! view.pages->HasActiveTransition(), "W5.6 stacked rows: the list is shown at rest");
    const D2D1_RECT_F row = source->GetBounds();
    Check(row.bottom - row.top == 30.0f, "W5.6 stacked rows: the rows are laid out");
    auto detail  = std::make_unique<DxUi::Panel>();
    auto* header = detail->AddChild<DxUi::Button>(L"Row 1");
    header->SetBounds(D2D1::RectF(10.0f, 10.0f, 290.0f, 50.0f));
    header->SetConnectedAnimationKey(L"hero");
    detail->AddChild<DxUi::Label>(L"Details")->SetBounds(D2D1::RectF(10.0f, 56.0f, 290.0f, 80.0f));
    view.pages->SetPage(std::move(detail), L"hero");
    view.Advance(16u);
    Check(view.State().hasConnectedAnimation, "W5.6 stacked rows: the second of five rows with no gap flies to the detail header");
    std::cout << "PASS W5.6 stacked rows: a row among touching rows flies\n";
}

// Review 3, finding 1: a later sibling that is a panel covers the element by its descendants too. After the list comes a Panel
// with empty bounds whose child Button lies over the second row: that row neither flies from nor lands under that button.
inline void TestPanelChildOverElementDoesNotFly(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    const auto makeList      = []
    {
        auto list   = std::make_unique<DxUi::Panel>();
        auto* stack = list->AddChild<DxUi::StackPanel>();
        stack->SetBounds(D2D1::RectF(10.0f, 10.0f, 200.0f, 170.0f));
        stack->SetGap(0.0f);
        for (size_t row = 0u; row < 5u; ++row)
        {
            auto* button = stack->AddChild<DxUi::Button>(L"Row " + std::to_wstring(row));
            stack->SetChildExtent(button, 30.0f);
            if (row == 1u)
                button->SetConnectedAnimationKey(L"hero");
        }
        stack->ApplyLayout();
        // A group panel left at its default (empty) bounds; its floating button covers the middle of row 1 (y 40 to 70).
        auto* group = list->AddChild<DxUi::Panel>();
        group->AddChild<DxUi::Button>(L"Float")->SetBounds(D2D1::RectF(120.0f, 44.0f, 190.0f, 66.0f));
        return list;
    };
    const auto makeDetail = []
    {
        auto detail  = std::make_unique<DxUi::Panel>();
        auto* header = detail->AddChild<DxUi::Button>(L"Row 1");
        header->SetBounds(D2D1::RectF(10.0f, 10.0f, 290.0f, 50.0f));
        header->SetConnectedAnimationKey(L"hero");
        return detail;
    };
    {
        // The covered row is the source.
        PageView view(gpu, bounds);
        view.pages->SetPage(makeList());
        view.Advance(16u);
        view.Advance(2000u);
        view.pages->SetPage(makeDetail(), L"hero");
        view.Advance(16u);
        Check(! view.State().hasConnectedAnimation, "W5.6 panel child over the source: a row a later panel's child covers does not fly");
    }
    {
        // The covered row is the target: a flight would end above the floating button and drop under it at landing.
        PageView view(gpu, bounds);
        view.pages->SetPage(makeDetail());
        view.Advance(16u);
        view.Advance(2000u);
        view.pages->SetPage(makeList(), L"hero");
        view.pages->DebugFreezeTransitionProgress(1.0f);
        const std::vector<uint8_t> last = view.Pixels();
        const bool flew                 = view.State().hasConnectedAnimation;
        view.pages->DebugUnfreezeTransitionProgress();
        view.Advance(16u);
        view.Advance(2000u);
        const std::vector<uint8_t> rest     = view.Pixels();
        const CoverageDifference difference = CompareCoverage(rest, last, view.width, view.height);
        std::cout << "W5.6 panel child over the target: flies " << flew << "; the last transition frame differs from the frame at rest in " << difference.pixels
                  << " pixels, largest channel " << difference.largestChannel << '\n';
        Check(! flew, "W5.6 panel child over the target: a row a later panel's child covers does not fly");
        Check(difference.pixels == 0u, "W5.6 panel child over the target: the last transition frame equals the frame at rest");
    }
    std::cout << "PASS W5.6 panel child over the element: no flight, no pop at landing\n";
}

// Review 3, finding 2: a control of the outgoing page whose focus-lost handler focuses it again (a validator) does not keep
// the focus through SetPage: SetPage clears it once more. The second clear notifies too, so the control, told it had the
// focus again, is told it lost it again (two focus-lost, balanced with its two focus-gained).
inline void TestRefocusAtSetPageIsClearedAgain(GraphicsFixture& gpu)
{
    class Refocuser final : public DxUi::Control
    {
    public:
        Refocuser()
        {
            SetFocusable(true);
        }
        Refocuser(const Refocuser&)            = delete;
        Refocuser& operator=(const Refocuser&) = delete;
        Refocuser(Refocuser&&)                 = delete;
        Refocuser& operator=(Refocuser&&)      = delete;
        ~Refocuser() override                  = default;
        void Paint(DxUi::ControlHost& /*host*/) const override
        {
        }
        void OnFocusChanged(DxUi::ControlHost& host, bool focused) override
        {
            DxUi::Control::OnFocusChanged(host, focused);
            if (focused)
            {
                ++gained;
                return;
            }
            ++lost;
            if (refocus)
            {
                refocus = false;
                host.SetFocusControl(this, false);
            }
        }
        bool refocus  = true;
        size_t gained = 0u;
        size_t lost   = 0u;
    };
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    PageView view(gpu, bounds);
    auto* const field = view.firstPage->AddChild<Refocuser>();
    field->SetBounds(D2D1::RectF(200.0f, 130.0f, 290.0f, 170.0f));
    view.Frame();
    view.view.Controls().SetFocusControl(field, false);
    Check(view.view.Controls().GetFocusControl() == field && field->gained == 1u, "W5.6 refocus: the control of page 0 has the focus");
    view.Change(1u, true);
    Check(view.pages->HasActiveTransition(), "W5.6 refocus: the transition runs");
    Check(! field->refocus, "W5.6 refocus: the focus-lost handler focused its control again");
    Check(view.view.Controls().GetFocusControl() == nullptr, "W5.6 refocus: SetPage clears a focus its callback put back in the outgoing page");
    Check(field->lost == 2u && field->gained == 2u, "W5.6 refocus: the control is told of each loss (two focus-lost for two focus-gained)");
    std::cout << "PASS W5.6 refocus: a focus restored by a focus-lost handler is cleared again at SetPage\n";
}

// Review 3, finding 6: the picture cuts the element to the rectangle of a rounded clip above it, the live paint to its rounded
// shape. An element that reaches into the band a corner's radius takes (here its top left corner, inside the corner's ellipse)
// does not fly; the same element under a square clip does.
inline void TestRoundedClipCornerZoneDoesNotFly(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    for (const bool rounded : {false, true})
    {
        PageView view(gpu, bounds);
        auto page   = std::make_unique<DxUi::Panel>();
        auto* group = page->AddChild<DxUi::Panel>();
        group->SetBounds(D2D1::RectF(10.0f, 10.0f, 210.0f, 170.0f));
        const D2D1_RECT_F clip = D2D1::RectF(0.0f, 0.0f, 200.0f, 160.0f); // the group's own coordinates: (10, 10) to (210, 170)
        if (rounded)
            group->SetClip(D2D1::RoundedRect(clip, 20.0f, 20.0f));
        else
            group->SetClip(clip);
        // Its top left corner (18, 22) lies inside the ellipse of the clip's top left corner (centre (30, 30), radius 20).
        auto* source = group->AddChild<DxUi::Button>(L"Row");
        source->SetBounds(D2D1::RectF(18.0f, 22.0f, 150.0f, 60.0f));
        source->SetConnectedAnimationKey(L"hero");
        view.pages->SetPage(std::move(page));
        view.Advance(16u);
        view.Advance(2000u);
        auto detail  = std::make_unique<DxUi::Panel>();
        auto* header = detail->AddChild<DxUi::Button>(L"Row");
        header->SetBounds(D2D1::RectF(10.0f, 10.0f, 290.0f, 50.0f));
        header->SetConnectedAnimationKey(L"hero");
        view.pages->SetPage(std::move(detail), L"hero");
        view.Advance(16u);
        if (rounded)
            Check(! view.State().hasConnectedAnimation, "W5.6 rounded clip: an element that reaches into a rounded clip's corner band does not fly");
        else
            Check(view.State().hasConnectedAnimation, "W5.6 rounded clip: the same element under a square clip flies");
    }
    std::cout << "PASS W5.6 rounded clip: an element in a rounded clip's corner band does not fly\n";
}

// Review 6: the page root's own effects count: a target in a page root at opacity 0.5 would fly opaque and pop at landing.
inline void TestFadedPageRootDoesNotFly(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    PageView view(gpu, bounds);
    auto page = MakePage(bounds, 1u);
    page->SetOpacity(0.5f);
    view.pages->SetPage(std::move(page), L"hero");
    view.Advance(16u);
    Check(view.pages->HasActiveTransition(), "W5.6 faded page root: the transition runs");
    Check(! view.State().hasConnectedAnimation, "W5.6 faded page root: a target in a page root at opacity 0.5 does not fly");
    std::cout << "PASS W5.6 faded page root: no flight\n";
}

// Review 4: at SetPage the outgoing page's input ends as a removed page's does; only its pixels stay until landing. A button of
// page 0 that has the focus is not activated by keys sent before landing; a control of page 0 that holds the capture receives
// its cancel once, at SetPage, and no move, release or wheel after it.
inline void TestOutgoingInputEndsAtSetPage(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f);
    {
        PageView view(gpu, bounds);
        auto* const next = dynamic_cast<DxUi::Button*>(view.firstPage->GetChildren()[2].get());
        Check(next != nullptr, "W5.6 input end: page 0 has its Continue button");
        size_t clicks = 0u;
        next->SetOnClick([&clicks] { ++clicks; });
        view.view.Controls().SetFocusControl(next, false);
        Check(view.view.Controls().GetFocusControl() == next, "W5.6 input end: the Continue button has the focus");
        view.Change(1u, true);
        Check(view.pages->HasActiveTransition(), "W5.6 input end: the transition runs");
        Check(view.view.Controls().GetFocusControl() == nullptr, "W5.6 input end: SetPage clears a focus inside the outgoing page");
        for (const UINT key : {static_cast<UINT>(VK_RETURN), static_cast<UINT>(VK_SPACE)})
        {
            static_cast<void>(view.view.DispatchKey(key, true));
            static_cast<void>(view.view.DispatchKey(key, false));
            view.Advance(16u);
        }
        Check(view.pages->HasActiveTransition(), "W5.6 input end: the keys came before landing");
        Check(clicks == 0u, "W5.6 input end: a key sent before landing does not activate a button of the outgoing page");
        Check(view.view.Controls().GetFocusControl() != next, "W5.6 input end: the focus left the outgoing page at SetPage");
    }
    {
        class Grabber final : public DxUi::Control
        {
        public:
            Grabber()                          = default;
            Grabber(const Grabber&)            = delete;
            Grabber& operator=(const Grabber&) = delete;
            Grabber(Grabber&&)                 = delete;
            Grabber& operator=(Grabber&&)      = delete;
            ~Grabber() override                = default;
            void Paint(DxUi::ControlHost& /*host*/) const override
            {
            }
            bool OnMouseDown(DxUi::ControlHost& host, D2D1_POINT_2F /*point*/, bool /*rightButton*/, UINT /*modifiers*/) override
            {
                host.CaptureMouse(this);
                return true;
            }
            bool OnMouseMove(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, UINT /*modifiers*/) override
            {
                afterCancel += cancels > 0u ? 1u : 0u;
                return true;
            }
            bool OnMouseUp(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, bool /*rightButton*/, UINT /*modifiers*/) override
            {
                afterCancel += cancels > 0u ? 1u : 0u;
                return true;
            }
            bool OnMouseWheel(DxUi::ControlHost& /*host*/, D2D1_POINT_2F /*point*/, float /*wheelDelta*/, UINT /*modifiers*/) override
            {
                afterCancel += cancels > 0u ? 1u : 0u;
                return true;
            }
            void OnCaptureLost(DxUi::ControlHost& /*host*/) override
            {
                ++cancels;
            }
            size_t cancels     = 0u;
            size_t afterCancel = 0u;
        };
        PageView view(gpu, bounds);
        auto* const grabber = view.firstPage->AddChild<Grabber>();
        grabber->SetBounds(D2D1::RectF(200.0f, 130.0f, 290.0f, 170.0f));
        view.Frame();
        const auto pointer = [&view](DxUi::PointerAction action, float x, float y)
        {
            DxUi::PointerEvent event{};
            event.action     = action;
            event.xPixels    = x;
            event.yPixels    = y;
            event.wheelDelta = action == DxUi::PointerAction::Wheel ? -120.0f : 0.0f;
            static_cast<void>(view.view.DispatchPointer(event));
        };
        pointer(DxUi::PointerAction::Move, 240.0f, 150.0f);
        pointer(DxUi::PointerAction::Down, 240.0f, 150.0f);
        Check(view.view.Controls().GetCapturedControl() == grabber, "W5.6 input end: the control of page 0 holds the capture");
        view.Change(1u, true);
        Check(grabber->cancels == 1u, "W5.6 input end: the capture holder of the outgoing page receives its cancel at SetPage");
        pointer(DxUi::PointerAction::Move, 250.0f, 140.0f);
        pointer(DxUi::PointerAction::Wheel, 250.0f, 140.0f);
        pointer(DxUi::PointerAction::Up, 250.0f, 140.0f);
        view.Advance(16u);
        Check(view.pages->HasActiveTransition(), "W5.6 input end: the pointer came before landing");
        Check(grabber->cancels == 1u, "W5.6 input end: the cancel comes once");
        Check(grabber->afterCancel == 0u, "W5.6 input end: no move, wheel or release reaches the outgoing page after its cancel");
    }
    std::cout << "PASS W5.6 input end: the outgoing page's focus and capture end at SetPage\n";
}

// ---- W5.4 slice two: the page change is one curve.page motion of the motion core ---------------------------------------------

// The control motion catalog's gate for the PageHost's page change (its motion is a raw MotionValue of the motion core, which the
// catalog's rows, built on animated scalars, do not read; Support.Tests.ControlMotionRows.h): SetPage makes exactly one start on
// the PageHost, under curve.page; at every frame of FX11's 30, 60, 144 and 240 Hz the page's progress is where curve.page puts
// it at that instant (a reference started at the same instant), so it does not depend on the frame rate; once the transition has
// ended (the frame that lands it, and the one after, which sees it landed), nothing ticks; under reduced motion ("remove") the
// change makes no start and one landing and asks for no tick. TestSlideFramesAllocateNothing proves the frames allocate nothing.
inline void TestPageChangeIsOneCurvePageMotion(GraphicsFixture& gpu)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    using DxUi::Detail::MotionToken;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    const auto require                        = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  page change: " << what << '\n';
            held = false;
        }
    };

    PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
    view.Advance(16u);
    size_t index = 1u;
    for (const unsigned rate : Fx11::kRates)
    {
        probe.Clear();
        view.Change(index++, false);
        const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*view.pages);
        require(probe.CountFor(*view.pages) == 1u, "SetPage makes exactly one start on the PageHost");
        require(started && started->token == MotionToken::CurvePage && started->kind == DxUi::Detail::MotionFieldKind::Value,
                "under curve.page, of the motion core's MotionValue");
        if (! started)
            break;
        DxUi::Detail::MotionValue reference(0.0f, MotionToken::CurvePage);
        reference.Retarget(1.0f, started->nowUs, DxUi::MotionPolicy{false});

        const uint64_t startMs = view.clockMs;
        float worst            = 0.0f;
        size_t frames          = 0u;
        for (size_t step = 1u; view.pages->HasActiveTransition() && Fx11::FrameTimeMs(rate, step) <= 3'000u; ++step)
        {
            view.clockMs = startMs + Fx11::FrameTimeMs(rate, step);
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            view.Frame();
            if (! view.pages->HasActiveTransition())
                break;
            const uint64_t nowUs                 = DxUi::Detail::AnimationClockUs(view.view.Controls().GetAnimationTickMs());
            const DxUi::PageHostDebugState state = view.State();
            worst                                = (std::max)(worst, std::fabs(state.easedPageProgress - reference.SampleAt(nowUs).value));
            ++frames;
        }
        require(! view.pages->HasActiveTransition(), "the transition lands");
        require(frames >= 2u, "the motion spans frames");
        require(worst <= 1e-5f, "G14: every frame's page progress is where curve.page puts it, whatever the rate");
        view.Advance(16u); // the frame after the landing one sees it landed
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
            view.Advance(16u);
        require(DxUi::Detail::Work().frame.tickCalls == ticks, "0 ticks once the transition has landed");
        std::cout << "  PageHost page change @" << rate << " Hz: " << frames << " frames, |progress - curve.page| <= " << worst << '\n';
    }

    // Reduced motion ("remove"): the change lands at once, with no start and no tick.
    {
        PageView reduced(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f), kWidth, kHeight, 96.0f, true);
        reduced.Advance(16u);
        probe.Clear();
        reduced.Change(1u, false);
        require(probe.CountFor(*reduced.pages) == 0u, "reduced motion: no start");
        require(probe.CountFor(*reduced.pages, true) == 1u, "reduced motion: one landing");
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
            reduced.Advance(16u);
        require(DxUi::Detail::Work().frame.tickCalls == ticks, "reduced motion: 0 ticks");
    }

    DxUi::Detail::InstallMotionProbe(previous);
    Check(held,
          "W5.4: a page change makes one curve.page start on the PageHost, follows curve.page at every rate, rests untouched once "
          "landed and lands at once under reduced motion");
    std::cout << "PASS W5.4 page change: one curve.page motion of the motion core\n";
}
#endif

inline void RunAll(GraphicsFixture& gpu)
{
    char* only    = nullptr;
    size_t length = 0u;
    std::string selected;
    if (_dupenv_s(&only, &length, "DXUI_PAGE_TRANSITION_TEST") == 0 && only)
    {
        selected = only;
        std::free(only);
    }
    const auto run = [&](std::string_view name, auto&& test)
    {
        if (selected.empty() || selected == name)
            test();
    };
    run("TestFirstFrameEqualsLivePaint", [&] { TestFirstFrameEqualsLivePaint(gpu); });
    run("TestRetargetKeepsPositionAndVelocity", [&] { TestRetargetKeepsPositionAndVelocity(gpu); });
    run("TestRetargetOverBudgetKeepsEverythingShown", [&] { TestRetargetOverBudgetKeepsEverythingShown(gpu); });
    run("TestSourceDestroyedMidFlight", [&] { TestSourceDestroyedMidFlight(gpu); });
    run("TestOutgoingRemovedAndHostDetachedMidFlight", [&] { TestOutgoingRemovedAndHostDetachedMidFlight(gpu); });
    run("TestRemoveLandsInOneFrameWithNoTickAfter", [&] { TestRemoveLandsInOneFrameWithNoTickAfter(gpu); });
    run("TestSnapshotBudgetBothSides", [&] { TestSnapshotBudgetBothSides(gpu); });
    run("TestSizeDpiAndDeviceChangesLand", [&] { TestSizeDpiAndDeviceChangesLand(gpu); });
    run("TestPageTransitionParity", [&] { TestPageTransitionParity(gpu); });
    run("TestFx11SlideCreatesNoLayerAndAllocatesNothing", [] { TestFx11SlideCreatesNoLayerAndAllocatesNothing(); });
    run("TestSlideFramesAllocateNothing", [&] { TestSlideFramesAllocateNothing(gpu); });
    run("TestFx11SlideKeepsTextRowsOnTheBorderRows", [&] { TestFx11SlideKeepsTextRowsOnTheBorderRows(gpu); });
#if ! defined(DXUI_W56_BEFORE)
    run("TestReduceCrossFadesAndRemoveLands", [&] { TestReduceCrossFadesAndRemoveLands(gpu); });
    run("TestReduceInterruptKeepsWhatIsShown", [&] { TestReduceInterruptKeepsWhatIsShown(gpu); });
    run("TestThemeFormTurnsUnderAPageChange", [&] { TestThemeFormTurnsUnderAPageChange(gpu); });
    run("TestPageChangeAfterATurnToReduce", [&] { TestPageChangeAfterATurnToReduce(gpu); });
    run("TestEarlyLandingDestroysAtDetach", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::DestroyPageHost, false); });
    run("TestEarlyLandingDestroysAtDestruction", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::DestroyPageHost, true); });
    run("TestLeavingPageReplacedAtOnce", [&] { TestLeavingPageDestroysThePageHost(gpu, LeavingPage::ReplacedAtOnce); });
    run("TestLeavingPageLandedAtOnce", [&] { TestLeavingPageDestroysThePageHost(gpu, LeavingPage::LandedAtOnce); });
    run("TestLeavingPageLandedByATick", [&] { TestLeavingPageDestroysThePageHost(gpu, LeavingPage::LandedByATick); });
    run("TestLeavingPageRetired", [&] { TestLeavingPageDestroysThePageHost(gpu, LeavingPage::Retired); });
    run("TestLeavingPageHidden", [&] { TestLeavingPageDestroysThePageHost(gpu, LeavingPage::Hidden); });
    run("TestLeavingPageChangesToNoPage", [&] { TestLeavingPageChangesThePageAgain(gpu, true); });
    run("TestLeavingPageChangesUnderRemove", [&] { TestLeavingPageChangesThePageAgain(gpu, false); });
    run("TestLeavingPageDestroysTheHostAtItsEnd", [&] { TestLeavingPageDestroysTheHostAtATick(gpu, TickLanding::AtItsEnd); });
    run("TestLeavingPageDestroysTheHostUnderTheTheme", [&] { TestLeavingPageDestroysTheHostAtATick(gpu, TickLanding::UnderTheTheme); });
    run("TestLeavingPageDestroysTheHostRetired", [&] { TestLeavingPageDestroysTheHostAtATick(gpu, TickLanding::OfARetiredPage); });
    for (const HostLeft when : {HostLeft::AtTheDetachOfThePageShown, HostLeft::InADestructor, HostLeft::AtTheDetachOfASlide, HostLeft::BeforeAnyPaint})
        for (const HostThen then : {HostThen::Destroyed, HostThen::Kept, HostThen::TakenBack})
            run(std::format("TestLeavingPageTakesThePageHostOut{}{}", static_cast<int>(when), static_cast<int>(then)),
                [&] { TestLeavingPageTakesThePageHostOut(gpu, when, then); });
    run("TestTwoLeavingPages", [&] { TestTwoLeavingPages(gpu, false); });
    run("TestTwoLeavingPagesHostDestroyed", [&] { TestTwoLeavingPages(gpu, true); });
    run("TestChildOfALeavingPageLandedByATick", [&] { TestChildOfALeavingPageDestroysTheHost(gpu, PartlyDetached::LandedByATick); });
    run("TestChildOfALeavingPageRetired", [&] { TestChildOfALeavingPageDestroysTheHost(gpu, PartlyDetached::Retired); });
    run("TestChildOfALeavingPageRefused", [&] { TestChildOfALeavingPageDestroysTheHost(gpu, PartlyDetached::Refused); });
    run("TestRefusedChangeInTheSameHost", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::InTheSameHost); });
    run("TestRefusedChangeInAnotherHost", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::InAnotherHost); });
    run("TestRefusedChangeNeverPainted", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::NeverPainted); });
    run("TestRefusedChangeOutOnceMore", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::OutOnceMore); });
    run("TestRefusedChangeDestroyedAtTheEnd", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::DestroyedAtTheEnd); });
    run("TestRefusedChangeOutByAnEarlierChild", [&] { TestRefusedChangeOutByAnEarlierChild(gpu, false); });
    run("TestRefusedChangeOutByAnEarlierChildHostDestroyed", [&] { TestRefusedChangeOutByAnEarlierChild(gpu, true); });
    run("TestRefusedChangeAskedOnceMore", [&] { TestRefusedChangeKeepsThePageWhole(gpu, KeptWhole::AskedOnceMore); });
    run("TestSlideEndsWhenItsPageMovesThePageHost", [&] { TestSlideEndsWhenItsPageMovesThePageHost(gpu); });
    run("TestChildOfTheIncomingPageDestroysTheHost", [&] { TestChildOfTheIncomingPageDestroysTheHost(gpu, false); });
    run("TestChildOfTheIncomingPageDestroysTheHostWithMotion", [&] { TestChildOfTheIncomingPageDestroysTheHost(gpu, true); });
    run("TestPageThatRefusesTheHost", [&] { TestPageThatRefusesTheHostChangesNothing(gpu, false); });
    run("TestPageThatRefusesTheHostWithMotion", [&] { TestPageThatRefusesTheHostChangesNothing(gpu, true); });
    run("TestClearingBackInTheHostByAChild", [&] { TestClearingAPageHostThatLeftItsHost(gpu, ClearedHow::BackInTheHost, true); });
    run("TestClearingBackInTheHostByThePage", [&] { TestClearingAPageHostThatLeftItsHost(gpu, ClearedHow::BackInTheHost, false); });
    run("TestClearingLeftOutByAChild", [&] { TestClearingAPageHostThatLeftItsHost(gpu, ClearedHow::LeftOut, true); });
    run("TestClearingLeftOutByThePage", [&] { TestClearingAPageHostThatLeftItsHost(gpu, ClearedHow::LeftOut, false); });
    for (const HostThen then : {HostThen::Destroyed, HostThen::Kept, HostThen::TakenBack})
        run(std::format("TestRefusedChangeCanLeaveNoPage{}", static_cast<int>(then)), [&] { TestRefusedChangeCanLeaveNoPage(gpu, then); });
    run("TestFocusLostTakesThePageHostOutAndBack", [&] { TestFocusLostTakesThePageHostOutAndBack(gpu); });
    run("TestPageTickTakesThePageHostOutCurrent", [&] { TestPageTickTakesThePageHostOut(gpu, false, false); });
    run("TestPageTickTakesThePageHostOutCurrentShown", [&] { TestPageTickTakesThePageHostOut(gpu, false, true); });
    run("TestPageTickTakesThePageHostOutLeaving", [&] { TestPageTickTakesThePageHostOut(gpu, true, false); });
    run("TestPageTickTakesThePageHostOutLeavingShown", [&] { TestPageTickTakesThePageHostOut(gpu, true, true); });
    run("TestEarlyLandingRemovesAtDetach", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::RemovePageHost, false); });
    run("TestEarlyLandingRemovesAtDestruction", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::RemovePageHost, true); });
    run("TestEarlyLandingChangesPageAtDetach", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::ChangePageAgain, false); });
    run("TestEarlyLandingChangesPageAtDestruction", [&] { TestEarlyLandingRunsApplicationCode(gpu, LandingAction::ChangePageAgain, true); });
    for (const LandedBy by : {LandedBy::ItsMotion, LandedBy::Reduce, LandedBy::Remove})
        for (const bool pageAsks : {false, true})
            run(std::format("TestLandingTickAsksWhatThePagesAsk{}{}", static_cast<int>(by), static_cast<int>(pageAsks)),
                [&] { TestLandingTickAsksWhatThePagesAsk(gpu, by, pageAsks); });
    run("TestPageChangedInTheLandingTickGoesOn", [&] { TestPageChangedInTheLandingTickGoesOn(gpu); });
    run("TestReduceCrossFadesInHighContrast", [&] { TestReduceCrossFadesInHighContrast(gpu); });
    run("TestReduceWhileNotSeen", [&] { TestReduceWhileNotSeen(gpu); });
    run("TestPaintResumesATransitionNobodyTicks", [&] { TestPaintResumesATransitionNobodyTicks(gpu); });
    run("TestPageChangeAfterAReattach", [&] { TestPageChangeAfterAReattach(gpu); });
    run("TestReduceOverTheSnapshotBudget", [&] { TestReduceOverTheSnapshotBudget(gpu); });
    run("TestTurnToReduceLandsAFrozenSlide", [&] { TestTurnToReduceLandsAFrozenSlide(gpu); });
    run("TestFlightEndsAtLaidOutTarget", [&] { TestFlightEndsAtLaidOutTarget(gpu); });
    run("TestNothingRetainedAtRest", [&] { TestNothingRetainedAtRest(gpu); });
    run("TestHiddenAndRetargetResizeLand", [&] { TestHiddenAndRetargetResizeLand(gpu); });
    run("TestFlightNeedsFullVisibility", [&] { TestFlightNeedsFullVisibility(gpu); });
    run("TestTransitionHitsThePageHost", [&] { TestTransitionHitsThePageHost(gpu); });
    run("TestConnectedAndLiveSlidesAllocateNothing", [&] { TestConnectedAndLiveSlidesAllocateNothing(gpu); });
    run("TestSiblingOverlapAtLanding", [&] { TestSiblingOverlapAtLanding(gpu); });
    run("TestOutgoingInputEndsAtSetPage", [&] { TestOutgoingInputEndsAtSetPage(gpu); });
    run("TestFlightFromAStackWithNoGap", [&] { TestFlightFromAStackWithNoGap(gpu); });
    run("TestFadedPageRootDoesNotFly", [&] { TestFadedPageRootDoesNotFly(gpu); });
    run("TestPanelChildOverElementDoesNotFly", [&] { TestPanelChildOverElementDoesNotFly(gpu); });
    run("TestRefocusAtSetPageIsClearedAgain", [&] { TestRefocusAtSetPageIsClearedAgain(gpu); });
    run("TestRoundedClipCornerZoneDoesNotFly", [&] { TestRoundedClipCornerZoneDoesNotFly(gpu); });
    run("TestPageChangeIsOneCurvePageMotion", [&] { TestPageChangeIsOneCurvePageMotion(gpu); });
#endif
}
} // namespace PageTransitionTests
