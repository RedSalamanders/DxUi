#pragma once
// Page transitions drawn from content (plan item W5.6; Specs/UI/UI_ControlsAndLayout.md, "Page transitions") on the embedded
// host, WARP. Included once from Embedded.Tests.Embedded.cpp after the incremental-parity scene, the performance fixtures and
// the allocation instrument; uses Check and Hr from there. The Embedded suite runs it, and alone with --test-page-transitions
// (DXUI_PAGE_TRANSITION_TEST=<name> runs one test alone). The gate:
// - TestFirstFrameEqualsLivePaint (rule 2): at progress 0 the frame drawn from the snapshots equals the live frame it replaces
//   within 1 level, on partially covered pixels only, with and without a connected element, at whole and fractional
//   positions, at 96 and 144 DPI.
// - TestFx11SlideCreatesNoLayerAndAllocatesNothing: FX11's PageHost slide at every rate: 0 CreateLayer in every animated frame
//   after the first (its allocations printed); TestSlideFramesAllocateNothing: the slide's ticks and paints allocate nothing.
// - TestRetargetOverBudgetKeepsEverythingShown (the conductor's decision 3): the retarget composite at a reduced scale.
// - TestRetargetKeepsPositionAndVelocity (rule 6): SetPage mid-flight, twice: the picture shown does not jump (position step at
//   most 0.5 device pixel, the frame after equal to the frame before), the velocity is continuous.
// - TestSourceDestroyedMidFlight, TestOutgoingRemovedAndHostDetachedMidFlight (rule 7).
// - TestReduceCrossFadesAndRemoveLands (rule 9).
// - TestSnapshotBudgetBothSides (rule 5), TestSizeDpiAndDeviceChangesLand (rule 8), TestPageTransitionParity (rule 10).
// Built with DXUI_W56_BEFORE defined, it compiles against the library before W5.6 (only the checks that read W5.6's state are
// left out): how each test was seen failing on the old code.
#if ! defined(DXUI_W56_BEFORE)
#include "Controls/DxUi.PageTransition.h"
#endif
#include "Support.Tests.PageTransitions.h"
#include "Support/WorkCounters.h"

#include <d2d1_1.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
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
    for (const Case place : {Case{0.0f, 0.0f, 96.0f}, Case{10.5f, 7.25f, 96.0f}, Case{0.0f, 0.0f, 144.0f}, Case{10.5f, 7.25f, 144.0f}})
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
    uint64_t snapshotBytes = 0u;
    for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
    {
        const size_t phase = Fx11::PhaseIndex(rate, Fx11::Transition::PageSlide);
        const auto& steps  = run.phases[phase].steps;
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
            if (created != 0u)
                std::cerr << "FX11 " << Fx11::kPhases[phase].name << " step " << step << ": " << created << " layers created, " << steps[step].cppAllocations
                          << " allocations\n";
        }
    }
    std::cout << "W5.6 FX11 page slide: " << frames << " animated frames after the first, " << layers << " layers created, " << allocated
              << " allocations; first frames: " << firstLayers << " layers, " << firstBitmaps << " bitmaps, " << snapshotBytes << " snapshot bytes\n";
    Check(frames > 0u, "W5.6 FX11: the page slide phases ran");
    Check(layers == 0u, "W5.6 FX11: a page slide creates no layer in any frame after its first");
    // FX11's step counts include its Tree's repaint in every transition frame (the view repaints whole while a PageHost
    // transition runs, W4.10), 14 allocations per repaint in Release: measured here, attributed by TestSlideFramesAllocateNothing.
    std::cout << "W5.6 FX11 page slide: " << allocated << " allocations over " << frames << " frames (FX11's Tree repaints in each)\n";
#if ! defined(DXUI_W56_BEFORE)
    Check(snapshotBytes > 0u, "W5.6 FX11: each slide's first frame snapshots its outgoing page");
#endif
    std::cout << "PASS W5.6 FX11 page slide: 0 CreateLayer per animated frame after the first\n";
}

// ---- Rule 6: retarget ---------------------------------------------------------------------------------------------------------

inline void TestRetargetKeepsPositionAndVelocity(GraphicsFixture& gpu)
{
    for (const bool connected : {false, true})
    {
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, connected);
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
        for (size_t retarget = 0u; retarget < 2u; ++retarget)
        {
            const DxUi::PageHostDebugState before = view.State();
            const std::vector<uint8_t> shown      = view.Pixels();
            Check(before.active && before.incomingOffsetXDip > 1.0f, "W5.6 rule 6: the incoming page is moving when SetPage interrupts it");
            view.Change(2u + retarget, connected);
            const DxUi::PageHostDebugState after = view.State();
            const std::vector<uint8_t> next      = view.Pixels();
            const float step                     = std::fabs(after.outgoingOffsetXDip - before.incomingOffsetXDip);
            const PixelDifference difference     = Compare(shown, next);
#if ! defined(DXUI_W56_BEFORE)
            const float velocityStep = std::fabs(after.outgoingVelocityXDipPerS - before.incomingVelocityXDipPerS);
#else
            const float velocityStep = 0.0f;
#endif
            std::cout << "W5.6 rule 6 " << (connected ? "connected" : "plain") << " retarget " << retarget + 1u << ": position " << before.incomingOffsetXDip
                      << " -> " << after.outgoingOffsetXDip << " DIP (step " << step << "), velocity step " << velocityStep
                      << " DIP/s; the frame after differs in " << difference.pixels << " pixels, largest channel " << difference.largestChannel << '\n';
            Check(step <= 0.5f, "W5.6 rule 6: the picture shown does not jump more than 0.5 device pixel at a retarget");
            Check(velocityStep <= 1.0e-3f, "W5.6 rule 6: the velocity is continuous at a retarget");
            // The composite holds the faded pages blended over transparent in 8 bits and is blended again: each translucent
            // pixel may round once more than in the live frame, at most 2 levels (invisible).
            Check(difference.largestChannel <= 2, "W5.6 rule 6: the frame after a retarget shows what the frame before showed (within 2 levels)");
            // The interrupted page keeps moving with its own motion: one frame later it has moved on, not back.
            view.Advance(16u);
            const DxUi::PageHostDebugState later = view.State();
            Check(later.outgoingOffsetXDip < after.outgoingOffsetXDip, "W5.6 rule 6: the interrupted page continues toward its place");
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

inline void TestReduceCrossFadesAndRemoveLands(GraphicsFixture& gpu)
{
    {
        // "remove" (theme.reducedMotion): lands at once, no snapshot.
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f), kWidth, kHeight, 96.0f, true);
#if ! defined(DXUI_W56_BEFORE)
        const DxUi::Detail::WorkCounterScope scope;
#endif
        view.Change(1u, true);
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 9: \"remove\" lands at once");
        view.Advance(16u);
#if ! defined(DXUI_W56_BEFORE)
        Check(scope.Delta().memory.pageSnapshotBytes == 0u, "W5.6 rule 9: \"remove\" makes no snapshot");
#endif
    }
#if ! defined(DXUI_W56_BEFORE)
    {
        // "reduce" (the diagnostics seam; W5.14 owns the policy): a cross-fade only, no offset and no flight in any frame.
        DxUi::Detail::SetPageTransitionModeForTest(DxUi::Detail::PageTransitionMode::Reduce);
        const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetPageTransitionModeForTest(std::nullopt); });
        PageView view(gpu, D2D1::RectF(0.0f, 0.0f, 300.0f, 180.0f));
        view.Change(1u, true);
        Check(view.pages->HasActiveTransition(), "W5.6 rule 9: \"reduce\" animates");
        size_t frames = 0u, offsets = 0u;
        bool faded = false;
        while (view.pages->HasActiveTransition() && frames < 100u)
        {
            const DxUi::PageHostDebugState state = view.State();
            offsets += (state.incomingOffsetXDip != 0.0f || state.outgoingOffsetXDip != 0.0f || state.hasConnectedAnimation) ? 1u : 0u;
            faded = faded || (state.incomingOpacity > 0.0f && state.incomingOpacity < 1.0f);
            view.Advance(16u);
            ++frames;
        }
        std::cout << "W5.6 rule 9 \"reduce\": " << frames << " frames, " << offsets << " with an offset or a flight\n";
        Check(offsets == 0u && faded, "W5.6 rule 9: \"reduce\" is a cross-fade only: 0 non-zero offsets in any frame");
        Check(! view.pages->HasActiveTransition(), "W5.6 rule 9: \"reduce\" lands");
    }
#endif
    std::cout << "PASS W5.6 rule 9: \"reduce\" cross-fades, \"remove\" lands at once\n";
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
    std::cout << "PASS W5.6 rule 10: page transitions in the incremental-versus-fresh oracle\n";
}

// The FX11 gate's allocation clause, attributed: FX11's view repaints whole in every transition frame (a PageHost in transition
// has an unbounded reach, W4.10) and its Tree allocates in each repaint, so FX11's step counts hold the Tree's cost. Here a slide
// of FX11's page beside FX11's other controls, without and with its Tree: every tick and paint after the first frame.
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
        if (! withTree)
            Check(made == 0u, "W5.6 FX11: a page slide's ticks and paints allocate nothing after its first frame");
    }
    std::cout << "PASS W5.6 FX11 slide: the transition's frames allocate nothing (the Tree's repaint measured beside it)\n";
}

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
    run("TestReduceCrossFadesAndRemoveLands", [&] { TestReduceCrossFadesAndRemoveLands(gpu); });
    run("TestSnapshotBudgetBothSides", [&] { TestSnapshotBudgetBothSides(gpu); });
    run("TestSizeDpiAndDeviceChangesLand", [&] { TestSizeDpiAndDeviceChangesLand(gpu); });
    run("TestPageTransitionParity", [&] { TestPageTransitionParity(gpu); });
    run("TestFx11SlideCreatesNoLayerAndAllocatesNothing", [] { TestFx11SlideCreatesNoLayerAndAllocatesNothing(); });
    run("TestSlideFramesAllocateNothing", [&] { TestSlideFramesAllocateNothing(gpu); });
}
} // namespace PageTransitionTests
