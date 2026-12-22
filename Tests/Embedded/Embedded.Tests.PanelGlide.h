#pragma once
// Layout transitions of a panel's children (plan item W5.5, slice B1: the shared block and StackPanel; Specs/UI/
// UI_ControlsAndLayout.md, "Layout transitions") on the embedded host, WARP, the clock driven by the test. Included once from
// Embedded.Tests.Embedded.cpp after the Tree data path tests; uses Check, Hr, StoppedTestClock, AnimationRequested, the
// allocation instrument and the Tree glide tests' allocation stacks from there. The Embedded suite runs it, and alone with --test-panel-glide <name|all>.
//
// The scene: a StackPanel (vertical, gap 8, padding 0) at (20, 20) to (220, 260) DIP in a bare Panel root, holding three
// ColorSwatch children of 40 DIP: red, green, blue. "The change" grows the red child to 80 DIP and lays out again, so the
// green and blue children move down by 40 DIP (the library has no reorder call: a child that grows moves the ones after it).
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Controls/DxUi.PageTransition.h"
#include "Support/WorkCounters.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace PanelGlideTests
{
constexpr uint32_t kRed   = 0xFFE03030u;
constexpr uint32_t kGreen = 0xFF30C040u;
constexpr uint32_t kBlue  = 0xFF3050E0u;

// An embedded WARP view: a Panel root holding one StackPanel of three swatches, laid out once and painted.
struct StackView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::StackPanel* stack = nullptr;
    std::vector<DxUi::Control*> children;
    uint64_t clockMs = 1'000'000u;
    float dpi        = 96.0f;
    UINT width       = 0u;
    UINT height      = 0u;
    // A swatch the root paints under the stack (test 8), at (100, 70) to (140, 100) DIP: inside the green child's place before
    // the change and outside its place after it.
    DxUi::ColorSwatch* backdrop = nullptr;
    // Labels in place of the green and blue swatches (test 9).
    std::vector<DxUi::Label*> labels;

    struct Scene
    {
        bool backdrop   = false;
        bool labels     = false;
        bool horizontal = false;
    };

    explicit StackView(
        GraphicsFixture& device, bool glide, float viewDpi = 96.0f, bool reducedMotion = false, Scene scene = {}, DxUi::EmbeddedCallbacks callbacks = {})
        : gpu(device),
          dpi(viewDpi)
    {
        width  = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
        height = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.5 B1 graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "W5.5 B1 attach");
        SetReducedMotion(reducedMotion);
        auto root = std::make_unique<DxUi::Panel>();
        if (scene.backdrop)
        {
            backdrop = root->AddChild<DxUi::ColorSwatch>(0xFF808080u);
            backdrop->SetBounds(D2D1::RectF(100.0f, 70.0f, 140.0f, 100.0f));
        }
        stack = root->AddChild<DxUi::StackPanel>();
        stack->SetBounds(D2D1::RectF(20.0f, 20.0f, 220.0f, 260.0f));
        stack->SetGap(8.0f);
        if (scene.horizontal)
            stack->SetOrientation(DxUi::StackOrientation::Horizontal);
        stack->SetLayoutTransitionEnabled(glide);
        for (const uint32_t color : {kRed, kGreen, kBlue})
        {
            DxUi::Control* child = nullptr;
            if (scene.labels && color != kRed)
            {
                DxUi::Label* label = stack->AddChild<DxUi::Label>(color == kGreen ? L"Grass glyphs" : L"Bayou glyphs");
                labels.push_back(label);
                child = label;
            }
            else
                child = stack->AddChild<DxUi::ColorSwatch>(color);
            stack->SetChildExtent(child, 40.0f);
            children.push_back(child);
        }
        view.Controls().SetRoot(std::move(root));
        stack->ApplyLayout();
        Frame();
        // The first frame set the view's DPI (a DPI change lands the glide and the next pass is made for the new DPI): this
        // pass is the one a change glides from.
        stack->ApplyLayout();
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
        Settle();
    }
    StackView(const StackView&)            = delete;
    StackView& operator=(const StackView&) = delete;
    StackView(StackView&&)                 = delete;
    StackView& operator=(StackView&&)      = delete;
    ~StackView()
    {
        view.Controls().SetRoot({});
    }

    void SetReducedMotion(bool reduced)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "W5.5 B1 prepare");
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
    [[nodiscard]] uint64_t NowUs()
    {
        return clockMs * 1'000u;
    }
    // The change: the red child grows to 80 DIP and the panel lays out again.
    void Grow(float extentDip = 80.0f)
    {
        stack->SetChildExtent(children[0], extentDip);
        stack->ApplyLayout();
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "W5.5 B1 surface read");
        Check(surface.widthPx == width && surface.heightPx == height, "W5.5 B1: the surface has the view's size");
        return std::move(surface.bgraPixels);
    }
    // The BGRA pixel under (xDip, yDip) of the last frame, as 0xAARRGGBB.
    [[nodiscard]] uint32_t PixelAt(const std::vector<uint8_t>& pixels, float xDip, float yDip) const
    {
        const float scale = dpi / 96.0f;
        const auto x      = static_cast<size_t>(std::floor(xDip * scale));
        const auto y      = static_cast<size_t>(std::floor(yDip * scale));
        const size_t at   = (y * width + x) * 4u;
        return (static_cast<uint32_t>(pixels[at + 3u]) << 24u) | (static_cast<uint32_t>(pixels[at + 2u]) << 16u) |
               (static_cast<uint32_t>(pixels[at + 1u]) << 8u) | pixels[at];
    }
    // The child's drawn offset now (0 when it does not glide).
    [[nodiscard]] float DrawnDy(size_t child) const
    {
        DxUi::RenderEffectsAccess::Sample sample{};
        return DxUi::PaintExtentAccess::LayoutGlideSample(*children[child], sample) ? sample.matrix._32 : 0.0f;
    }
    // The child's drawn offset in X now (0 when it does not glide).
    [[nodiscard]] float DrawnDx(size_t child) const
    {
        DxUi::RenderEffectsAccess::Sample sample{};
        return DxUi::PaintExtentAccess::LayoutGlideSample(*children[child], sample) ? sample.matrix._31 : 0.0f;
    }
    [[nodiscard]] float CenterY(size_t child) const
    {
        const D2D1_RECT_F b = children[child]->GetBounds();
        return (b.top + b.bottom) * 0.5f;
    }
};

// Whether `pixel` is `color` give or take the swatch's edge antialiasing (each channel within 24).
[[nodiscard]] inline bool Near(uint32_t pixel, uint32_t color) noexcept
{
    for (const uint32_t shift : {0u, 8u, 16u})
    {
        const int a = static_cast<int>((pixel >> shift) & 0xFFu);
        const int b = static_cast<int>((color >> shift) & 0xFFu);
        if (std::abs(a - b) > 24)
            return false;
    }
    return true;
}

[[nodiscard]] inline std::string Hex(uint32_t value)
{
    return std::format("{:#010x}", value);
}

// ---- 1. Off by default --------------------------------------------------------------------------------------------------
// With the setter off (its default), the change draws the children at their new places in the next frame, asks for no frame
// and allocates no block.
inline void TestStackGlideOffByDefault(GraphicsFixture& gpu)
{
    StackView view(gpu, false);
    Check(! view.stack->IsLayoutTransitionEnabled(), "W5.5 B1 test 1: the layout transition is off by default");
    view.Grow();
    const bool asked   = view.TickRequested();
    const size_t bytes = DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack);
    view.Frame();
    const std::vector<uint8_t> pixels = view.Pixels();
    const uint32_t atGreen            = view.PixelAt(pixels, 120.0f, view.CenterY(1));
    const uint32_t atBlue             = view.PixelAt(pixels, 120.0f, view.CenterY(2));
    std::cout << "W5.5 B1 test 1 (off): tick asked " << asked << ", block " << bytes << " bytes, green's new centre " << Hex(atGreen) << ", blue's "
              << Hex(atBlue) << "\n";
    Check(! asked && bytes == 0u && Near(atGreen, kGreen) && Near(atBlue, kBlue),
          "W5.5 B1 test 1: with the setter off the change is drawn at once, asks for no frame and allocates no block");
}

// ---- 2. On ----------------------------------------------------------------------------------------------------------------
// With the setter on, after the same change the bounds are final at once; the first frame draws the moved children where they
// were drawn before, a mid-glide frame between, and at the settle instant at their layout, with no further frame asked.
inline void TestStackGlideMovesFromTheDrawnPlace(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    const float greenBefore = view.CenterY(1);
    const float blueBefore  = view.CenterY(2);
    view.Grow();
    const float greenAfter = view.CenterY(1);
    const float blueAfter  = view.CenterY(2);
    Check(greenAfter == greenBefore + 40.0f && blueAfter == blueBefore + 40.0f, "W5.5 B1 test 2: the children's bounds are final at the change");
    view.Frame();
    std::vector<uint8_t> pixels = view.Pixels();
    const uint32_t firstGreen   = view.PixelAt(pixels, 120.0f, greenBefore);
    const uint32_t firstBlue    = view.PixelAt(pixels, 120.0f, blueBefore);
    const bool firstAsked       = view.TickRequested();
    std::cout << "W5.5 B1 test 2 (on): first frame: green's old centre " << Hex(firstGreen) << ", blue's old centre " << Hex(firstBlue) << ", tick asked "
              << firstAsked << "\n";
    Check(firstAsked && Near(firstGreen, kGreen) && Near(firstBlue, kBlue), "W5.5 B1 test 2: the first frame draws the moved children where they were drawn");
    // Mid-glide: the first frame whose drawn offset is between a quarter and three quarters of the way.
    bool between = false;
    for (size_t frame = 0u; frame < 120u && ! between; ++frame)
    {
        view.Advance(16u);
        const float dy = view.DrawnDy(1);
        if (dy < -10.0f && dy > -30.0f)
        {
            pixels                 = view.Pixels();
            const uint32_t drawn   = view.PixelAt(pixels, 120.0f, greenAfter + dy);
            const uint32_t blueMid = view.PixelAt(pixels, 120.0f, blueAfter + view.DrawnDy(2));
            std::cout << "W5.5 B1 test 2: mid-glide frame " << frame << ": green drawn " << dy << " DIP from its layout: " << Hex(drawn) << ", blue "
                      << Hex(blueMid) << "\n";
            Check(Near(drawn, kGreen) && Near(blueMid, kBlue), "W5.5 B1 test 2: a mid-glide frame draws the moved children between their places");
            between = true;
        }
    }
    Check(between, "W5.5 B1 test 2: a frame draws the green child between its two places");
    const size_t frames = view.Settle();
    pixels              = view.Pixels();
    std::cout << "W5.5 B1 test 2: settled after " << frames << " more frames; drawn offset " << view.DrawnDy(1) << "\n";
    Check(! view.TickRequested() && view.DrawnDy(1) == 0.0f && Near(view.PixelAt(pixels, 120.0f, greenAfter), kGreen) &&
              Near(view.PixelAt(pixels, 120.0f, blueAfter), kBlue),
          "W5.5 B1 test 2: at the settle instant the children are at their layout and no further frame is asked");
}

// ---- 3. Final layout for input and accessibility --------------------------------------------------------------------------
// In the first frame of the glide the blue child is drawn over the green child's final place and the green child over the red
// child's: the host's hit test at the green child's final place finds the green child, at its drawn place the red one, and the
// UI Automation element at the green child's final place is the green child with its final rectangle.
inline void TestStackGlideHitsAndUiaUseTheFinalLayout(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    AccessibilityBuildCost::Client client(view.view, 0x5C2B03u, view.width, view.height);
    static_cast<void>(client.Publish());
    const float greenDrawn = view.CenterY(1);
    view.Grow();
    view.Frame();
    const float greenFinal = view.CenterY(1);
    Check(view.DrawnDy(1) == -40.0f, "W5.5 B1 test 3: the green child is drawn at its old place");
    const DxUi::Control* atFinal = view.view.Controls().DebugHitTestControl(D2D1::Point2F(120.0f, greenFinal));
    const DxUi::Control* atDrawn = view.view.Controls().DebugHitTestControl(D2D1::Point2F(120.0f, greenDrawn));
    static_cast<void>(client.Publish());
    wil::com_ptr_nothrow<IRawElementProviderFragment> hit;
    Hr(client.Provider()->ElementProviderFromPoint(120.0, greenFinal, hit.put()), "W5.5 B1 test 3: UIA element from point");
    UiaRect bounds{};
    if (hit)
        Hr(hit->get_BoundingRectangle(&bounds), "W5.5 B1 test 3: UIA bounding rectangle");
    const D2D1_RECT_F final = view.children[1]->GetBounds();
    std::cout << "W5.5 B1 test 3: hit at the green child's final place: " << (atFinal == view.children[1] ? "green" : "other")
              << ", at its drawn place: " << (atDrawn == view.children[0] ? "red" : "other") << "; UIA element there: top " << bounds.top << " height "
              << bounds.height << " (final top " << final.top << " height " << final.bottom - final.top << "); still gliding " << view.TickRequested() << "\n";
    Check(atFinal == view.children[1] && atDrawn == view.children[0], "W5.5 B1 test 3: hit testing uses the final layout during the glide");
    Check(hit && std::fabs(bounds.top - static_cast<double>(final.top)) <= 0.5 &&
              std::fabs(bounds.height - static_cast<double>(final.bottom - final.top)) <= 0.5,
          "W5.5 B1 test 3: the UI Automation rectangle of a gliding child is its final rectangle");
    Check(view.TickRequested(), "W5.5 B1 test 3: the checks leave the glide running");
}

// ---- 4. No layout, no allocation ------------------------------------------------------------------------------------------
// From the change to the settle the layout counters do not move and no child's bounds change; no animated frame (its tick and
// its preparation) allocates; and a second change of the same size allocates nothing more than the same change with the glide
// off (the C++ allocation instrument of the Embedded suite, as the Tree's glide tests count).
inline void TestStackGlideLaysOutNothingAndAllocatesNothing(GraphicsFixture& gpu)
{
    // The allocations of one ApplyLayout; their call stacks printed when there are any (the Tree glide tests' hook).
    const auto applyAllocations = [](StackView& view, float extent)
    {
        view.stack->SetChildExtent(view.children[0], extent);
        TreeDataPathTests::AllocationStacks stacks;
        const bool counting                   = std::exchange(countAllocations, true);
        const bool wasLive                    = std::exchange(countLiveBytes, true);
        const auto wasObserver                = std::exchange(liveBlockObserver, &TreeDataPathTests::CaptureAllocationStack);
        TreeDataPathTests::g_allocationStacks = &stacks;
        const size_t before                   = allocations;
        view.stack->ApplyLayout();
        const size_t made                     = allocations - before;
        TreeDataPathTests::g_allocationStacks = nullptr;
        liveBlockObserver                     = wasObserver;
        countLiveBytes                        = wasLive;
        countAllocations                      = counting;
        if (made != 0u)
            static_cast<void>(TreeDataPathTests::PrintAllocationStacks(stacks));
        return made;
    };
    StackView view(gpu, true);
    StackView plain(gpu, false);
    view.Grow();
    std::vector<D2D1_RECT_F> bounds;
    for (const DxUi::Control* child : view.children)
        bounds.push_back(child->GetBounds());
    DxUi::Detail::LayoutWork layout{};
    size_t frames = 0u, allocatingFrames = 0u, frameAllocations = 0u, boundsChanged = 0u;
    view.Frame();
    while (view.TickRequested() && frames < 300u)
    {
        const DxUi::Detail::WorkCounterScope scope;
        const bool counting = std::exchange(countAllocations, true);
        const size_t before = allocations;
        view.Advance(16u);
        const size_t made                      = allocations - before;
        countAllocations                       = counting;
        const DxUi::Detail::WorkCounters delta = scope.Delta();
        layout.arrangedChildren += delta.layout.arrangedChildren;
        layout.intrinsicArrangements += delta.layout.intrinsicArrangements;
        layout.measureCacheMisses += delta.layout.measureCacheMisses;
        layout.measureInvalidations += delta.layout.measureInvalidations;
        frameAllocations += made;
        allocatingFrames += made != 0u ? 1u : 0u;
        for (size_t child = 0u; child < bounds.size(); ++child)
        {
            const D2D1_RECT_F now = view.children[child]->GetBounds();
            boundsChanged += std::memcmp(&now, &bounds[child], sizeof(now)) != 0 ? 1u : 0u;
        }
        ++frames;
    }
    // A second change of the same size (the red child back to 40 DIP), against the same change with the glide off.
    static_cast<void>(applyAllocations(plain, 80.0f));
    const size_t glideSecond = applyAllocations(view, 40.0f);
    const size_t plainSecond = applyAllocations(plain, 40.0f);
    view.Advance(16u);
    plain.Advance(16u);
    const size_t glideThird = applyAllocations(view, 80.0f); // mid-glide: the panel's frame request is in place
    const size_t plainThird = applyAllocations(plain, 80.0f);
    std::cout << "W5.5 B1 test 4: a third change of the same size, mid-glide: " << glideThird << " allocations gliding, " << plainThird
              << " with the glide off\n";
    std::cout << "W5.5 B1 test 4: " << frames << " animated frames: layout counters arranged " << layout.arrangedChildren << ", intrinsic "
              << layout.intrinsicArrangements << ", measure misses " << layout.measureCacheMisses << ", invalidations " << layout.measureInvalidations
              << "; bounds changed " << boundsChanged << " times; " << frameAllocations << " allocations in " << allocatingFrames
              << " frames; second change: " << glideSecond << " allocations gliding, " << plainSecond << " with the glide off; gliding again "
              << view.TickRequested() << "\n";
    Check(frames > 10u, "W5.5 B1 test 4: the glide takes frames");
    Check(layout.arrangedChildren == 0u && layout.intrinsicArrangements == 0u && layout.measureCacheMisses == 0u && layout.measureInvalidations == 0u &&
              boundsChanged == 0u,
          "W5.5 B1 test 4: between the change and the settle nothing lays out and no child's bounds change");
    Check(frameAllocations == 0u, "W5.5 B1 test 4: an animated frame allocates nothing");
    Check(view.TickRequested() && glideSecond == plainSecond, "W5.5 B1 test 4: a second change of the same size glides and allocates nothing of its own");
    // What the glide costs: the panels' sizes, and the block's bytes with 3, 10 and 100 children gliding.
    std::cout << "W5.5 B1 test 4: sizeof Control " << sizeof(DxUi::Control) << ", Panel " << sizeof(DxUi::Panel) << ", StackPanel " << sizeof(DxUi::StackPanel)
              << "; block with 3 children " << DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack) << " bytes";
    for (const size_t count : {10u, 100u})
    {
        StackView many(gpu, true);
        many.stack->SetGap(0.0f);
        for (size_t child = 3u; child < count; ++child)
            many.stack->SetChildExtent(many.stack->AddChild<DxUi::ColorSwatch>(kBlue), 1.0f);
        many.stack->ApplyLayout();
        many.Frame();
        many.Settle();
        many.Grow();
        std::cout << ", with " << count << " children " << DxUi::PaintExtentAccess::LayoutGlideBytes(*many.stack) << " bytes";
        many.Settle();
    }
    std::cout << "\n";
}

// ---- 5. Retarget ----------------------------------------------------------------------------------------------------------
// A second ApplyLayout mid-glide (the red child grows again, to 120 DIP) continues each moved child from where it is drawn:
// its drawn place (its new layout plus its offset) and its velocity are those it had just before.
inline void TestStackGlideRetargetKeepsPlaceAndVelocity(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    view.Grow();
    view.Frame();
    for (size_t frame = 0u; frame < 6u; ++frame)
        view.Advance(16u);
    std::vector<std::string> failures;
    std::vector<std::pair<float, float>> before;
    for (const size_t child : {size_t{1u}, size_t{2u}})
    {
        float dy = 0.0f, velocity = 0.0f;
        Check(DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[child], dy, velocity), "W5.5 B1 test 5: the child glides mid-way");
        before.emplace_back(view.children[child]->GetBounds().top + dy, velocity);
    }
    view.Grow(120.0f);
    for (size_t index = 0u; index < 2u; ++index)
    {
        const size_t child = index + 1u;
        float dy = 0.0f, velocity = 0.0f;
        const bool glides = DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[child], dy, velocity);
        const float place = view.children[child]->GetBounds().top + dy;
        std::cout << "W5.5 B1 test 5: child " << child << " drawn at " << before[index].first << " DIP moving " << before[index].second
                  << " DIP/s before the second change, at " << place << " moving " << velocity << " after it (layout top "
                  << view.children[child]->GetBounds().top << ")\n";
        if (! glides || std::fabs(place - before[index].first) > 1.0e-3f ||
            std::fabs(velocity - before[index].second) > 1.0e-3f * std::fabs(before[index].second) + 1.0e-3f)
            failures.push_back(std::format("child {} jumped or changed speed", child));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B1 test 5: " << failure << '\n';
    Check(failures.empty(), "W5.5 B1 test 5: a second layout mid-glide continues each child from its drawn place with its velocity");
    const size_t frames = view.Settle();
    Check(! view.TickRequested() && view.DrawnDy(1) == 0.0f, "W5.5 B1 test 5: the retargeted glide settles");
    std::cout << "W5.5 B1 test 5: settled " << frames << " frames after the second change\n";
}

// ---- 6. Appear and remove -------------------------------------------------------------------------------------------------
// A child added before ApplyLayout fades in and grows from 0.92 at its place (the others stay); a child removed is drawn where it
// was in the frame of the change (its picture, test 23) and the others glide from where they were drawn.
inline void TestStackGlideAppearsAndRemoves(GraphicsFixture& gpu)
{
    constexpr uint32_t kYellow = 0xFFE0C020u;
    {
        StackView view(gpu, true);
        DxUi::Control* added = view.stack->AddChild<DxUi::ColorSwatch>(kYellow);
        view.stack->SetChildExtent(added, 40.0f);
        view.children.push_back(added);
        view.stack->ApplyLayout();
        view.Frame();
        DxUi::RenderEffectsAccess::Sample first{};
        const bool appears      = DxUi::PaintExtentAccess::LayoutGlideSample(*added, first);
        std::vector<uint8_t> px = view.Pixels();
        const uint32_t atFirst  = view.PixelAt(px, 120.0f, view.CenterY(3));
        float midOpacity = 0.0f, midScale = 0.0f;
        for (size_t frame = 0u; frame < 60u; ++frame)
        {
            view.Advance(16u);
            DxUi::RenderEffectsAccess::Sample sample{};
            if (DxUi::PaintExtentAccess::LayoutGlideSample(*added, sample) && sample.opacity > 0.3f && sample.opacity < 0.7f)
            {
                midOpacity = sample.opacity;
                midScale   = sample.transformed ? sample.matrix._11 : 1.0f;
                break;
            }
        }
        const bool othersStill = view.DrawnDy(0) == 0.0f && view.DrawnDy(1) == 0.0f && view.DrawnDy(2) == 0.0f;
        view.Settle();
        px                   = view.Pixels();
        const uint32_t atEnd = view.PixelAt(px, 120.0f, view.CenterY(3));
        std::cout << "W5.5 B1 test 6 (appear): first frame opacity " << first.opacity << " scale " << (first.transformed ? first.matrix._11 : 1.0f) << " pixel "
                  << Hex(atFirst) << "; mid-fade opacity " << midOpacity << " scale " << midScale << "; settled pixel " << Hex(atEnd) << "\n";
        Check(appears && first.opacity <= 0.01f && std::fabs(first.matrix._11 - 0.92f) <= 0.005f && ! Near(atFirst, kYellow),
              "W5.5 B1 test 6: an added child starts transparent at 0.92 of its size");
        Check(midOpacity > 0.0f && midScale > 0.92f && midScale < 1.0f && othersStill, "W5.5 B1 test 6: it fades in and grows at its place, the others stay");
        Check(Near(atEnd, kYellow) && ! view.TickRequested(), "W5.5 B1 test 6: it ends opaque at its layout");
    }
    {
        StackView view(gpu, true);
        const float redCenter               = view.CenterY(0);
        const float greenBefore             = view.children[1]->GetBounds().top;
        std::unique_ptr<DxUi::Control> gone = view.stack->TakeChild(0u);
        static_cast<void>(view.stack->CompactChildren());
        view.stack->ApplyLayout();
        view.Frame();
        const std::vector<uint8_t> px = view.Pixels();
        const uint32_t atRed          = view.PixelAt(px, 120.0f, redCenter);
        const float greenDy           = view.DrawnDy(1);
        const float greenAfter        = view.children[1]->GetBounds().top;
        std::cout << "W5.5 B1 test 6 (remove): the removed child's place " << Hex(atRed) << "; green from " << greenBefore << " to " << greenAfter << " drawn "
                  << greenDy << " DIP from its layout\n";
        // W5.5 part 2: the removed child's picture is drawn at its place in the frame of the change and fades out from there
        // (test 23); before, a removed child was gone at once.
        Check(gone && Near(atRed, kRed), "W5.5 B1 test 6: a removed child is drawn where it was in the frame of the change");
        Check(greenAfter == greenBefore - 48.0f && greenDy == 48.0f && view.TickRequested(), "W5.5 B1 test 6: the others glide from where they were drawn");
        view.Settle();
    }
}

// ---- 7. Never animates, and lands at once -------------------------------------------------------------------------------
// No glide at the first layout, with the panel's size changed, at another DPI, with the flow direction changed, under reduced
// motion, while hidden or in no host. Mid-glide, each landing cause draws every child at its layout at once and asks no further
// frame: hidden, out of its host, a DPI change, its own size changed, reduced motion turned on, the setter turned off.
inline void TestStackGlideNeverAnimatesAndLands(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto gliding = [](StackView& view) { return view.DrawnDy(1) != 0.0f || view.DrawnDy(2) != 0.0f; };
    const auto never   = [&](const char* what, auto&& prepare)
    {
        StackView view(gpu, true);
        prepare(view);
        view.Grow();
        const bool moving = gliding(view);
        const bool asked  = view.TickRequested();
        view.Frame();
        std::cout << "W5.5 B1 test 7 (never: " << what << "): gliding " << moving << ", tick asked " << asked << "\n";
        if (moving || asked)
            failures.push_back(std::format("{} glides", what));
    };
    {
        // The first layout: the scene's own first ApplyLayout.
        StackView view(gpu, true);
        auto* stack = view.view.Controls().GetRoot() ? static_cast<DxUi::Panel*>(view.view.Controls().GetRoot())->AddChild<DxUi::StackPanel>() : nullptr;
        Check(stack != nullptr, "W5.5 B1 test 7: a second panel");
        stack->SetBounds(D2D1::RectF(240.0f, 20.0f, 300.0f, 200.0f));
        stack->SetLayoutTransitionEnabled(true);
        DxUi::Control* child = stack->AddChild<DxUi::ColorSwatch>(kRed);
        stack->SetChildExtent(child, 40.0f);
        stack->ApplyLayout();
        DxUi::RenderEffectsAccess::Sample sample{};
        const bool moving = DxUi::PaintExtentAccess::LayoutGlideSample(*child, sample);
        std::cout << "W5.5 B1 test 7 (never: first layout): gliding " << moving << ", tick asked " << view.TickRequested() << "\n";
        if (moving || view.TickRequested())
            failures.push_back("the first layout glides");
    }
    never("size changed", [](StackView& view) { view.stack->SetBounds(D2D1::RectF(20.0f, 20.0f, 240.0f, 280.0f)); });
    never("DPI changed",
          [](StackView& view)
    {
        view.dpi = 120.0f;
        view.Frame();
    });
    never("flow direction changed",
          [](StackView& view)
    {
        view.stack->SetChildExtent(view.children[0], 80.0f); // laid out by the flow change's own pass
        view.stack->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
    });
    never("reduced motion", [](StackView& view) { view.SetReducedMotion(true); });
    never("hidden", [](StackView& view) { view.stack->SetVisible(false); });
    {
        DxUi::StackPanel alone; // in no host
        alone.SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 200.0f));
        alone.SetLayoutTransitionEnabled(true);
        DxUi::Control* first = alone.AddChild<DxUi::ColorSwatch>(kRed);
        alone.SetChildExtent(first, 40.0f);
        static_cast<void>(alone.AddChild<DxUi::ColorSwatch>(kGreen));
        alone.ApplyLayout();
        alone.SetChildExtent(first, 80.0f);
        alone.ApplyLayout();
        const size_t bytes = DxUi::PaintExtentAccess::LayoutGlideBytes(alone);
        std::cout << "W5.5 B1 test 7 (never: in no host): block " << bytes << " bytes\n";
        if (bytes != 0u)
            failures.push_back("a panel in no host holds a glide");
    }
    const auto lands = [&](const char* what, auto&& cause)
    {
        StackView view(gpu, true);
        view.Grow();
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        const bool before = gliding(view);
        cause(view);
        const bool after = gliding(view);
        view.Advance(16u);
        const bool asked = view.TickRequested();
        std::cout << "W5.5 B1 test 7 (lands: " << what << "): gliding before " << before << ", after " << after << ", a frame later tick asked " << asked
                  << ", block " << DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack) << " bytes\n";
        if (! before || after || asked)
            failures.push_back(std::format("{} does not land the glide at once", what));
    };
    lands("hidden",
          [](StackView& view)
    {
        view.stack->SetVisible(false);
        view.stack->SetVisible(true);
    });
    std::unique_ptr<DxUi::Control> taken;
    lands("out of its host",
          [&taken](StackView& view)
    {
        auto* root = static_cast<DxUi::Panel*>(view.view.Controls().GetRoot());
        taken      = root->TakeChild(0u);
        static_cast<void>(root->CompactChildren());
    });
    taken.reset();
    lands("DPI changed",
          [](StackView& view)
    {
        view.dpi = 144.0f;
        view.Frame();
    });
    lands("own size changed", [](StackView& view) { view.stack->SetBounds(D2D1::RectF(20.0f, 20.0f, 240.0f, 280.0f)); });
    lands("reduced motion", [](StackView& view) { view.SetReducedMotion(true); });
    lands("setter off", [](StackView& view) { view.stack->SetLayoutTransitionEnabled(false); });
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B1 test 7: " << failure << '\n';
    Check(failures.empty(), "W5.5 B1 test 7: nothing glides where it must not, and every landing cause lands at once");
}

// ---- 8. Regions -------------------------------------------------------------------------------------------------------------
// Two views in lockstep at 60 Hz, at 96 and 120 DPI: one paints its regions, the other whole frames from a fresh preparation
// (the incremental-versus-fresh oracle's switches). Every frame of the glide and two after it are equal. In every glide frame
// of the region view, the pixels painted are within the moving children's drawn extents before and after the frame (their
// bounds plus the 3 DIP library reach, at the two instants, snapped outward). At the third frame, while the green child is
// still drawn over its old place, only the backdrop under that place changes colour: the frame repaints the green child there,
// although its final bounds lie elsewhere.
inline void TestStackGlideRegionFramesMatchWholeFrames(GraphicsFixture& gpu)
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
    for (const float dpi : {96.0f, 120.0f})
    {
        const StackView::Scene scene{.backdrop = true};
        StackView regions(gpu, true, dpi, false, scene);
        std::optional<StackView> full;
        whole([&] { full.emplace(gpu, true, dpi, false, scene); });
        const float scale = dpi / 96.0f;
        // Each child's drawn rectangle (bounds moved by the drawn offset, grown by the reach) and whether it is away from its
        // layout.
        const auto drawn = [](StackView& view)
        {
            std::vector<std::pair<bool, D2D1_RECT_F>> rects;
            for (size_t child = 0u; child < view.children.size(); ++child)
            {
                const float dy      = view.DrawnDy(child);
                const D2D1_RECT_F b = view.children[child]->GetBounds();
                rects.emplace_back(dy != 0.0f, D2D1::RectF(b.left - 3.0f, b.top + dy - 3.0f, b.right + 3.0f, b.bottom + dy + 3.0f));
            }
            return rects;
        };
        const auto pixelArea = [scale](const D2D1_RECT_F& r)
        {
            const double w = std::ceil(r.right * scale) - std::floor(r.left * scale);
            const double h = std::ceil(r.bottom * scale) - std::floor(r.top * scale);
            return static_cast<uint64_t>(w * h);
        };
        regions.Grow();
        whole([&] { full->Grow(); });
        size_t frames = 0u, differing = 0u, overBound = 0u, wholeFrames = 0u, restFrames = 0u;
        for (size_t step = 0u; step < 80u; ++step)
        {
            const bool moving = regions.TickRequested();
            const auto before = drawn(regions);
            const DxUi::Detail::WorkCounterScope scope;
            if (step == 3u)
            {
                regions.backdrop->SetSwatchValue(0xFF20E0E0u);
                full->backdrop->SetSwatchValue(0xFF20E0E0u);
            }
            if (step == 0u)
                regions.Frame();
            else
                regions.Advance(16u);
            const DxUi::Detail::WorkCounters delta = scope.Delta();
            const auto after                       = drawn(regions);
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
            if (step != 0u && step != 3u && moving)
            {
                // A child away from its layout before the frame or after it: its place before and its place after.
                uint64_t bound = 0u;
                for (size_t child = 0u; child < before.size(); ++child)
                {
                    if (! before[child].first && ! after[child].first)
                        continue;
                    bound += pixelArea(before[child].second) + pixelArea(after[child].second);
                }
                wholeFrames += delta.frame.paintRegionFull != 0u ? 1u : 0u;
                if (delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted > bound)
                {
                    ++overBound;
                    failures.push_back(std::format("{} DPI frame {}: painted {} pixels (whole {}), the drawn extents hold {}",
                                                   dpi,
                                                   step,
                                                   delta.frame.pixelsPainted,
                                                   delta.frame.paintRegionFull,
                                                   bound));
                }
            }
            restFrames = moving || regions.TickRequested() ? 0u : restFrames + 1u;
            if (step > 3u && restFrames >= 2u)
                break; // two frames after the glide
        }
        std::cout << "W5.5 B1 test 8 (" << dpi << " DPI): " << frames << " frames compared, " << differing << " differ; " << overBound
                  << " glide frames painted beyond the drawn extents (" << wholeFrames << " whole)\n";
        if (frames < 8u)
            failures.push_back(std::format("{} DPI: the children did not glide", dpi));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B1 test 8: " << failure << '\n';
    Check(failures.empty(), "W5.5 B1 test 8: glide region frames equal whole frames and repaint only the moving children's drawn extents");
}

// ---- 9. Crisp at 120 and 144 DPI ----------------------------------------------------------------------------------------------
// The red swatch shrinks to 8 DIP, so the two labels under it glide up by 32 DIP. In every frame of the glide, each label's
// drawn offset is a whole number of device pixels, and the pixels of the two labels' final places (the stack's width) equal
// the settled frame's, moved by exactly that many device pixels: a label that only translates is drawn as its unmoved pixels.
inline void TestStackGlideCrispAtFractionalDpi(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const float dpi : {120.0f, 144.0f})
    {
        const float scale = dpi / 96.0f;
        StackView view(gpu, true, dpi, false, StackView::Scene{.labels = true});
        // The settled frame of the change, from a view with the glide off.
        StackView settled(gpu, false, dpi, false, StackView::Scene{.labels = true});
        settled.Grow(8.0f);
        settled.Frame();
        const std::vector<uint8_t> reference = settled.Pixels();
        view.Grow(8.0f);
        const D2D1_RECT_F stack = view.stack->GetBounds();
        const D2D1_RECT_F first = view.children[1]->GetBounds();
        const D2D1_RECT_F last  = view.children[2]->GetBounds();
        const auto left         = static_cast<long>(std::floor(stack.left * scale));
        const auto right        = static_cast<long>(std::ceil(stack.right * scale));
        const auto top          = static_cast<long>(std::floor(first.top * scale));
        const auto bottom       = static_cast<long>(std::ceil(last.bottom * scale));
        size_t frames = 0u, compared = 0u, fractional = 0u, differing = 0u;
        size_t inked = 0u;
        for (long y = top; y < bottom; ++y)
            for (long x = left; x < right; ++x)
                inked += reference[(static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u + 3u] != 0u ? 1u : 0u;
        for (size_t step = 0u; step < 120u; ++step)
        {
            if (step == 0u)
                view.Frame();
            else
                view.Advance(16u);
            const float dy1 = view.DrawnDy(1u);
            const float dy2 = view.DrawnDy(2u);
            if (dy1 == 0.0f && dy2 == 0.0f && ! view.TickRequested())
                break;
            ++frames;
            const float px = dy1 * scale;
            if (std::abs(px - std::round(px)) > 1e-3f || std::abs(dy2 * scale - px) > 1e-3f)
            {
                ++fractional;
                failures.push_back(std::format("{} DPI frame {}: drawn offsets {} and {} px are not one whole number", dpi, step, px, dy2 * scale));
                continue;
            }
            const long shift                 = std::lround(px);
            const std::vector<uint8_t> drawn = view.Pixels();
            size_t bad                       = 0u;
            for (long y = top; y < bottom; ++y)
            {
                const long moved = y + shift;
                if (moved < 0 || moved >= static_cast<long>(view.height))
                    continue;
                for (long x = left; x < right; ++x)
                {
                    const size_t from = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
                    const size_t to   = (static_cast<size_t>(moved) * view.width + static_cast<size_t>(x)) * 4u;
                    bad += std::memcmp(&reference[from], &drawn[to], 4u) != 0 ? 1u : 0u;
                }
            }
            ++compared;
            if (bad != 0u)
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: {} pixels differ from the settled labels moved {} px", dpi, step, bad, shift));
            }
        }
        std::cout << "W5.5 B1 test 9 (" << dpi << " DPI): " << frames << " glide frames, " << compared << " compared (" << inked
                  << " inked pixels in the labels' places), " << fractional << " at a fractional offset, " << differing << " differ\n";
        if (frames < 8u || inked == 0u)
            failures.push_back(std::format("{} DPI: the labels did not glide or drew nothing", dpi));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B1 test 9: " << failure << '\n';
    Check(failures.empty(), "W5.5 B1 test 9: a label that only translates is drawn as its unmoved pixels moved by whole device pixels");
}

// ---- 10. A reused address ---------------------------------------------------------------------------------------------------
// A child (an empty panel) whose class allocator keeps the last block it freed and hands it to the next one built: the reuse a general heap
// may or may not make is made certain. The yellow one at the stack's end is removed and destroyed, the red one at its start
// taken out, and a new one added in the same change: it is built at the yellow one's address, at another place. It appears
// (transparent at 0.92 of its size, at its layout), it does not glide from the yellow one's place.
struct ReusedSwatch final : DxUi::Panel
{
    explicit ReusedSwatch(uint32_t)
    {
    }
    ReusedSwatch(const ReusedSwatch&)            = delete;
    ReusedSwatch& operator=(const ReusedSwatch&) = delete;
    ReusedSwatch(ReusedSwatch&&)                 = delete;
    ReusedSwatch& operator=(ReusedSwatch&&)      = delete;
    ~ReusedSwatch() override                     = default;
    static inline void* kept                     = nullptr;
    static inline size_t keptSize                = 0u;
    static void* operator new(size_t size)
    {
        if (kept && keptSize == size)
            return std::exchange(kept, nullptr);
        return ::operator new(size);
    }
    static void operator delete(void* block, size_t size) noexcept
    {
        if (! kept)
        {
            kept     = block;
            keptSize = size;
            return;
        }
        ::operator delete(block);
    }
};

inline void TestStackGlideReusedAddressAppears(GraphicsFixture& gpu)
{
    constexpr uint32_t kYellow = 0xFFE0C020u;
    StackView view(gpu, true);
    DxUi::Control* yellow = view.stack->AddChild<ReusedSwatch>(kYellow);
    view.stack->SetChildExtent(yellow, 40.0f);
    view.stack->ApplyLayout();
    view.Frame();
    view.Settle();
    const float yellowTop = yellow->GetBounds().top;
    const void* address   = yellow;
    {
        std::unique_ptr<DxUi::Control> gone = view.stack->TakeChild(3u);
    }
    std::unique_ptr<DxUi::Control> red = view.stack->TakeChild(0u);
    static_cast<void>(view.stack->CompactChildren());
    DxUi::Control* added = view.stack->AddChild<ReusedSwatch>(kYellow);
    view.stack->SetChildExtent(added, 40.0f);
    view.stack->ApplyLayout();
    view.Frame();
    DxUi::RenderEffectsAccess::Sample first{};
    const bool drawnAway = DxUi::PaintExtentAccess::LayoutGlideSample(*added, first);
    const float dy       = drawnAway && first.transformed ? first.matrix._32 : 0.0f;
    const float top      = added->GetBounds().top;
    // The translation of a child appearing is the scale's about its centre: none moved it from the yellow one's place.
    const float fromScale = (1.0f - (first.transformed ? first.matrix._22 : 1.0f)) * (top + 20.0f);
    std::cout << "W5.5 B1 test 10: the new swatch is " << (static_cast<const void*>(added) == address ? "at" : "NOT at")
              << " the removed one's address; its top " << top << " (the removed one's " << yellowTop << "); first frame opacity " << first.opacity << " scale "
              << (first.transformed ? first.matrix._22 : 1.0f) << " translation " << dy << " DIP\n";
    Check(static_cast<const void*>(added) == address, "W5.5 B1 test 10: the new child is built at the removed child's address");
    Check(top != yellowTop, "W5.5 B1 test 10: the new child's place is not the removed child's");
    Check(drawnAway && first.opacity <= 0.01f && std::fabs(dy - fromScale) <= 3.0f, "W5.5 B1 test 10: a child at a reused address appears, it does not glide");
    view.Settle();
    Check(! view.TickRequested() && view.DrawnDy(2) == 0.0f, "W5.5 B1 test 10: it settles at its layout");
}

// ---- 11. Composition --------------------------------------------------------------------------------------------------------
// The green child has its own translation (120, 0) DIP and opacity 0.5. In every frame of the glide its pixel at (260 DIP, its
// centre plus the drawn offset), outside the stack where nothing else draws, is the one a view with the glide off shows at
// its layout: its translation is kept (the glide's adds to it) and its opacity is applied once.
inline void TestStackGlideKeepsTheChildsOwnEffects(GraphicsFixture& gpu)
{
    const auto effects = [](StackView& view)
    {
        view.children[1]->SetRenderTransform(D2D1::Matrix3x2F::Translation(120.0f, 0.0f));
        view.children[1]->SetOpacity(0.5f);
        view.Frame();
        view.Settle();
    };
    StackView settled(gpu, false);
    effects(settled);
    settled.Grow();
    settled.Frame();
    std::vector<uint8_t> px   = settled.Pixels();
    const uint32_t expected   = settled.PixelAt(px, 260.0f, settled.CenterY(1));
    const uint32_t emptyDrawn = settled.PixelAt(px, 260.0f, settled.CenterY(1) - 40.0f);
    StackView view(gpu, true);
    effects(view);
    view.Grow();
    size_t frames = 0u, kept = 0u;
    std::vector<std::string> failures;
    for (size_t step = 0u; step < 120u; ++step)
    {
        if (step == 0u)
            view.Frame();
        else
            view.Advance(16u);
        const float dy = view.DrawnDy(1);
        if (dy == 0.0f)
            break;
        ++frames;
        px                   = view.Pixels();
        const uint32_t drawn = view.PixelAt(px, 260.0f, view.CenterY(1) + dy);
        if (drawn == expected)
            ++kept;
        else
            failures.push_back(std::format("frame {} (drawn {} DIP): {} where the glide-off view shows {}", step, dy, Hex(drawn), Hex(expected)));
    }
    std::cout << "W5.5 B1 test 11: " << frames << " glide frames, the child's translated half-opaque pixel " << Hex(expected)
              << " (nothing drawn: " << Hex(emptyDrawn) << ") kept in " << kept << "\n";
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B1 test 11: " << failure << '\n';
    Check(frames >= 8u && expected != emptyDrawn, "W5.5 B1 test 11: the child glides and its translated pixel shows");
    Check(failures.empty(), "W5.5 B1 test 11: a gliding child keeps its own translation and opacity");
    view.Settle();
    px = view.Pixels();
    Check(view.PixelAt(px, 260.0f, view.CenterY(1)) == expected, "W5.5 B1 test 11: it settles as the glide-off view draws it");
}

// ---- 12. Crisp on a horizontal move -------------------------------------------------------------------------------------------
// A horizontal StackPanel: the red swatch shrinks to 8 DIP, so the two labels after it move left by 32 DIP (a growing red swatch would be drawn over the
// labels' old places). In every frame of the glide each label's drawn offset is a whole number of device pixels in X, and the pixels of the labels' final
// places equal the settled frame's, moved by exactly that many device pixels.
inline void TestStackGlideCrispOnAHorizontalMove(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const float dpi : {120.0f, 144.0f})
    {
        const float scale = dpi / 96.0f;
        StackView view(gpu, true, dpi, false, StackView::Scene{.labels = true, .horizontal = true});
        StackView settled(gpu, false, dpi, false, StackView::Scene{.labels = true, .horizontal = true});
        settled.Grow(8.0f);
        settled.Frame();
        const std::vector<uint8_t> reference = settled.Pixels();
        view.Grow(8.0f);
        const D2D1_RECT_F stack = view.stack->GetBounds();
        const D2D1_RECT_F first = view.children[1]->GetBounds();
        const D2D1_RECT_F last  = view.children[2]->GetBounds();
        const auto left         = static_cast<long>(std::floor(first.left * scale));
        const auto right        = static_cast<long>(std::ceil(last.right * scale));
        const auto top          = static_cast<long>(std::floor(stack.top * scale));
        const auto bottom       = static_cast<long>(std::ceil(stack.bottom * scale));
        size_t frames = 0u, compared = 0u, fractional = 0u, differing = 0u, inked = 0u;
        for (long y = top; y < bottom; ++y)
            for (long x = left; x < right; ++x)
                inked += reference[(static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u + 3u] != 0u ? 1u : 0u;
        for (size_t step = 0u; step < 120u; ++step)
        {
            if (step == 0u)
                view.Frame();
            else
                view.Advance(16u);
            const float dx1 = view.DrawnDx(1u);
            const float dx2 = view.DrawnDx(2u);
            if (dx1 == 0.0f && dx2 == 0.0f && ! view.TickRequested())
                break;
            ++frames;
            const float px = dx1 * scale;
            if (std::abs(px - std::round(px)) > 1e-3f || std::abs(dx2 * scale - px) > 1e-3f)
            {
                ++fractional;
                failures.push_back(std::format("{} DPI frame {}: drawn offsets {} and {} px are not one whole number", dpi, step, px, dx2 * scale));
                continue;
            }
            const long shift                 = std::lround(px);
            const std::vector<uint8_t> drawn = view.Pixels();
            size_t bad                       = 0u;
            for (long y = top; y < bottom; ++y)
                for (long x = left; x < right; ++x)
                {
                    const long moved = x + shift;
                    if (moved < 0 || moved >= static_cast<long>(view.width))
                        continue;
                    const size_t from = (static_cast<size_t>(y) * view.width + static_cast<size_t>(x)) * 4u;
                    const size_t to   = (static_cast<size_t>(y) * view.width + static_cast<size_t>(moved)) * 4u;
                    bad += std::memcmp(&reference[from], &drawn[to], 4u) != 0 ? 1u : 0u;
                }
            ++compared;
            if (bad != 0u)
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: {} pixels differ from the settled labels moved {} px", dpi, step, bad, shift));
            }
        }
        std::cout << "W5.5 B2 test 12 (" << dpi << " DPI): " << frames << " glide frames, " << compared << " compared (" << inked
                  << " inked pixels in the labels' places), " << fractional << " at a fractional offset, " << differing << " differ\n";
        if (frames < 8u || inked == 0u)
            failures.push_back(std::format("{} DPI: the labels did not glide or drew nothing", dpi));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B2 test 12: " << failure << '\n';
    Check(failures.empty(), "W5.5 B2 test 12: a label that only translates in X is drawn as its unmoved pixels moved by whole device pixels");
}

// ---- Slice B2: FlexPanel and FormPanel ----------------------------------------------------------------------------------------
// The view and clock of a panel under test: a Panel root, one glide panel, WARP, the clock driven by the test.
struct Rig
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    uint64_t clockMs = 1'000'000u;
    float dpi        = 96.0f;
    UINT width       = 0u;
    UINT height      = 0u;
    std::vector<DxUi::Control*> children;

    explicit Rig(GraphicsFixture& device, float viewDpi, bool reducedMotion, DxUi::EmbeddedCallbacks callbacks = {}) : gpu(device), dpi(viewDpi)
    {
        width  = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
        height = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.5 B2 graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "W5.5 B2 attach");
        SetReducedMotion(reducedMotion);
    }
    Rig(const Rig&)            = delete;
    Rig& operator=(const Rig&) = delete;
    Rig(Rig&&)                 = delete;
    Rig& operator=(Rig&&)      = delete;
    ~Rig()
    {
        view.Controls().SetRoot({});
    }
    void SetReducedMotion(bool reduced)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "W5.5 B2 prepare");
    }
    [[nodiscard]] bool TickRequested() const noexcept
    {
        return AnimationRequested(view.GetAnimationRequest());
    }
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        if (TickRequested())
            static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    size_t Settle()
    {
        size_t frames = 0u;
        for (; frames < 300u && TickRequested(); ++frames)
            Advance(16u);
        return frames;
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "W5.5 B2 surface read");
        return std::move(surface.bgraPixels);
    }
    [[nodiscard]] uint32_t PixelAt(const std::vector<uint8_t>& pixels, float xDip, float yDip) const
    {
        const float scale = dpi / 96.0f;
        const auto x      = static_cast<size_t>(std::floor(xDip * scale));
        const auto y      = static_cast<size_t>(std::floor(yDip * scale));
        const size_t at   = (y * width + x) * 4u;
        return (static_cast<uint32_t>(pixels[at + 3u]) << 24u) | (static_cast<uint32_t>(pixels[at + 2u]) << 16u) |
               (static_cast<uint32_t>(pixels[at + 1u]) << 8u) | pixels[at];
    }
    [[nodiscard]] DxUi::Panel* Root() const
    {
        return static_cast<DxUi::Panel*>(const_cast<DxUi::Control*>(view.Controls().GetRoot()));
    }
    // The child's drawn offset now (0 when it does not glide).
    [[nodiscard]] float DrawnDx(size_t child) const
    {
        DxUi::RenderEffectsAccess::Sample sample{};
        return DxUi::PaintExtentAccess::LayoutGlideSample(*children[child], sample) ? sample.matrix._31 : 0.0f;
    }
    [[nodiscard]] float DrawnDy(size_t child) const
    {
        DxUi::RenderEffectsAccess::Sample sample{};
        return DxUi::PaintExtentAccess::LayoutGlideSample(*children[child], sample) ? sample.matrix._32 : 0.0f;
    }
    [[nodiscard]] bool Gliding() const
    {
        for (size_t child = 0u; child < children.size(); ++child)
            if (DrawnDx(child) != 0.0f || DrawnDy(child) != 0.0f)
                return true;
        return false;
    }
    [[nodiscard]] D2D1_POINT_2F Centre(size_t child) const
    {
        const D2D1_RECT_F b = children[child]->GetBounds();
        return D2D1::Point2F((b.left + b.right) * 0.5f, (b.top + b.bottom) * 0.5f);
    }
};

[[nodiscard]] inline DxUi::FlexChildOptions FlexFixed(float width, float height)
{
    return {.explicitSizeDip = D2D1::SizeF(width, height), .alignment = DxUi::LayoutAlignment::Start};
}

// A FlexPanel at (20, 20) to (width, 260) DIP holding three 40 x 40 DIP swatches (red, green, blue), gap 8, laid out twice.
struct FlexRig : Rig
{
    DxUi::FlexPanel* flex = nullptr;

    FlexRig(GraphicsFixture& device,
            bool glide,
            float panelRightDip               = 220.0f,
            float viewDpi                     = 96.0f,
            bool reducedMotion                = false,
            bool wrap                         = false,
            DxUi::EmbeddedCallbacks callbacks = {})
        : Rig(device, viewDpi, reducedMotion, callbacks)
    {
        auto root = std::make_unique<DxUi::Panel>();
        flex      = root->AddChild<DxUi::FlexPanel>();
        flex->SetBounds(D2D1::RectF(20.0f, 20.0f, panelRightDip, 260.0f));
        Hr(flex->SetOrientation(DxUi::StackOrientation::Horizontal), "W5.5 B2 flex orientation");
        Hr(flex->SetGap(8.0f), "W5.5 B2 flex gap");
        Hr(flex->SetWrap(wrap), "W5.5 B2 flex wrap");
        flex->SetLayoutTransitionEnabled(glide);
        for (const uint32_t color : {kRed, kGreen, kBlue})
        {
            DxUi::Control* child = flex->AddChild<DxUi::ColorSwatch>(color);
            Hr(flex->SetChildOptions(child, FlexFixed(40.0f, 40.0f)), "W5.5 B2 flex child options");
            children.push_back(child);
        }
        view.Controls().SetRoot(std::move(root));
        Layout();
        Frame();
        // The first frame set the view's DPI (which lands a glide): this pass is the one a change glides from.
        Layout();
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Settle();
    }
    FlexRig(const FlexRig&)            = delete;
    FlexRig& operator=(const FlexRig&) = delete;
    FlexRig(FlexRig&&)                 = delete;
    FlexRig& operator=(FlexRig&&)      = delete;
    void Layout()
    {
        Hr(flex->ApplyLayout(view.Controls()), "W5.5 B2 flex layout");
    }
    // The change: the red child gets another width and the panel lays out again.
    void Widen(float widthDip)
    {
        Hr(flex->SetChildOptions(children[0], FlexFixed(widthDip, 40.0f)), "W5.5 B2 flex widen");
        Layout();
    }
};

// ---- 13. FlexPanel: off by default --------------------------------------------------------------------------------------------
inline void TestFlexGlideOffByDefault(GraphicsFixture& gpu)
{
    FlexRig rig(gpu, false);
    Check(! rig.flex->IsLayoutTransitionEnabled(), "W5.5 B2 test 13: the FlexPanel's layout transition is off by default");
    std::cout << "W5.5 B2 sizeof(FlexPanel) " << sizeof(DxUi::FlexPanel) << ", sizeof(FormPanel) " << sizeof(DxUi::FormPanel) << "\n";
    const D2D1_POINT_2F greenBefore = rig.Centre(1);
    rig.Widen(80.0f);
    const D2D1_POINT_2F greenAfter = rig.Centre(1);
    const bool asked               = rig.TickRequested();
    const size_t bytes             = DxUi::PaintExtentAccess::LayoutGlideBytes(*rig.flex);
    rig.Frame();
    const std::vector<uint8_t> pixels = rig.Pixels();
    const uint32_t atGreen            = rig.PixelAt(pixels, greenAfter.x, greenAfter.y);
    std::cout << "W5.5 B2 test 13 (off): tick asked " << asked << ", block " << bytes << " bytes, green moved " << greenAfter.x - greenBefore.x
              << " DIP, its new centre " << Hex(atGreen) << "\n";
    Check(greenAfter.x == greenBefore.x + 40.0f && ! asked && bytes == 0u && Near(atGreen, kGreen) && ! rig.Gliding(),
          "W5.5 B2 test 13: with the setter off the change is drawn at once, asks for no frame and allocates no block");
}

// ---- 14. FlexPanel: a row glides in X -----------------------------------------------------------------------------------------
inline void TestFlexGlideRowMovesInX(GraphicsFixture& gpu)
{
    FlexRig rig(gpu, true);
    const D2D1_POINT_2F greenBefore = rig.Centre(1);
    const D2D1_POINT_2F blueBefore  = rig.Centre(2);
    rig.Widen(80.0f);
    const D2D1_POINT_2F greenAfter = rig.Centre(1);
    const D2D1_POINT_2F blueAfter  = rig.Centre(2);
    Check(greenAfter.x == greenBefore.x + 40.0f && blueAfter.x == blueBefore.x + 40.0f && greenAfter.y == greenBefore.y,
          "W5.5 B2 test 14: the children's bounds are final at the change");
    rig.Frame();
    std::vector<uint8_t> pixels = rig.Pixels();
    const uint32_t firstGreen   = rig.PixelAt(pixels, greenBefore.x, greenBefore.y);
    const uint32_t firstBlue    = rig.PixelAt(pixels, blueBefore.x, blueBefore.y);
    const bool firstAsked       = rig.TickRequested();
    std::cout << "W5.5 B2 test 14 (on): first frame: green's old centre " << Hex(firstGreen) << ", blue's " << Hex(firstBlue) << ", tick asked " << firstAsked
              << ", drawn dx " << rig.DrawnDx(1) << ", dy " << rig.DrawnDy(1) << "\n";
    Check(firstAsked && rig.DrawnDx(1) == -40.0f && rig.DrawnDy(1) == 0.0f && Near(firstGreen, kGreen) && Near(firstBlue, kBlue),
          "W5.5 B2 test 14: the first frame draws the moved children where they were drawn");
    const DxUi::Control* atFinal = rig.view.Controls().DebugHitTestControl(greenAfter);
    const DxUi::Control* atDrawn = rig.view.Controls().DebugHitTestControl(greenBefore);
    Check(atFinal == rig.children[1] && atDrawn == rig.children[0], "W5.5 B2 test 14: hit testing uses the final layout during the glide");
    bool between = false;
    for (size_t frame = 0u; frame < 120u && ! between; ++frame)
    {
        rig.Advance(16u);
        const float dx = rig.DrawnDx(1);
        if (dx < -10.0f && dx > -30.0f)
        {
            pixels                 = rig.Pixels();
            const uint32_t drawn   = rig.PixelAt(pixels, greenAfter.x + dx, greenAfter.y);
            const uint32_t blueMid = rig.PixelAt(pixels, blueAfter.x + rig.DrawnDx(2), blueAfter.y);
            Check(Near(drawn, kGreen) && Near(blueMid, kBlue) && rig.DrawnDy(1) == 0.0f,
                  "W5.5 B2 test 14: a mid-glide frame draws the children between their places");
            between = true;
        }
    }
    Check(between, "W5.5 B2 test 14: a frame draws the green child between its two places");
    rig.Settle();
    pixels = rig.Pixels();
    Check(! rig.TickRequested() && ! rig.Gliding() && Near(rig.PixelAt(pixels, greenAfter.x, greenAfter.y), kGreen) &&
              Near(rig.PixelAt(pixels, blueAfter.x, blueAfter.y), kBlue),
          "W5.5 B2 test 14: at the settle instant the children are at their layout and no further frame is asked");
}

// ---- 15. FlexPanel: a wrapped child glides in X and in Y ----------------------------------------------------------------------
// The panel is 100 DIP wide and wraps: red and green share the first line. The red child grows to 60 DIP, so green no longer fits
// beside it and moves to the second line (left, down), while blue moves along the second line (right).
inline void TestFlexGlideWrapMovesInXAndY(GraphicsFixture& gpu)
{
    FlexRig rig(gpu, true, 120.0f, 96.0f, false, true);
    const D2D1_POINT_2F greenBefore = rig.Centre(1);
    const D2D1_POINT_2F blueBefore  = rig.Centre(2);
    rig.Widen(60.0f);
    const D2D1_POINT_2F greenAfter = rig.Centre(1);
    const D2D1_POINT_2F blueAfter  = rig.Centre(2);
    rig.Frame();
    const float dx = rig.DrawnDx(1);
    const float dy = rig.DrawnDy(1);
    std::cout << "W5.5 B2 test 15 (wrap): green from (" << greenBefore.x << ", " << greenBefore.y << ") to (" << greenAfter.x << ", " << greenAfter.y
              << "), drawn offset (" << dx << ", " << dy << "); blue from (" << blueBefore.x << ", " << blueBefore.y << ") to (" << blueAfter.x << ", "
              << blueAfter.y << "), drawn offset (" << rig.DrawnDx(2) << ", " << rig.DrawnDy(2) << ")\n";
    Check(greenAfter.x < greenBefore.x && greenAfter.y > greenBefore.y, "W5.5 B2 test 15: the green child moved to the next line (bounds final)");
    Check(dx == greenBefore.x - greenAfter.x && dy == greenBefore.y - greenAfter.y && dx > 0.0f && dy < 0.0f,
          "W5.5 B2 test 15: the first frame draws the wrapped child where it was drawn, offset in X and in Y");
    Check(rig.DrawnDx(2) == blueBefore.x - blueAfter.x && rig.DrawnDy(2) == blueBefore.y - blueAfter.y,
          "W5.5 B2 test 15: the child that moved along the next line glides from its drawn place");
    rig.Settle();
    Check(! rig.TickRequested() && ! rig.Gliding(), "W5.5 B2 test 15: the glide settles at the layout");
}

// ---- 16. FlexPanel: never animates, lands at once -----------------------------------------------------------------------------
inline void TestFlexGlideNeverAnimatesAndLands(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto never = [&](const char* what, auto&& prepare, float panelRight, bool reduced)
    {
        FlexRig rig(gpu, true, panelRight, 96.0f, reduced);
        prepare(rig);
        rig.Widen(80.0f);
        const bool moving = rig.Gliding();
        const bool asked  = rig.TickRequested();
        rig.Frame();
        std::cout << "W5.5 B2 test 16 (never: " << what << "): gliding " << moving << ", tick asked " << asked << "\n";
        if (moving || asked)
            failures.push_back(std::format("{} glides", what));
    };
    {
        FlexRig rig(gpu, true);
        auto* second = rig.Root()->AddChild<DxUi::FlexPanel>();
        second->SetBounds(D2D1::RectF(240.0f, 20.0f, 300.0f, 200.0f));
        second->SetLayoutTransitionEnabled(true);
        DxUi::Control* child = second->AddChild<DxUi::ColorSwatch>(kRed);
        Hr(second->SetChildOptions(child, FlexFixed(40.0f, 40.0f)), "W5.5 B2 test 16 options");
        Hr(second->ApplyLayout(rig.view.Controls()), "W5.5 B2 test 16 first layout");
        DxUi::RenderEffectsAccess::Sample sample{};
        const bool moving = DxUi::PaintExtentAccess::LayoutGlideSample(*child, sample);
        std::cout << "W5.5 B2 test 16 (never: first layout): gliding " << moving << ", tick asked " << rig.TickRequested() << "\n";
        if (moving || rig.TickRequested())
            failures.push_back("the first layout glides");
    }
    never("size changed", [](FlexRig& rig) { rig.flex->SetBounds(D2D1::RectF(20.0f, 20.0f, 240.0f, 280.0f)); }, 220.0f, false);
    never("reduced motion", [](FlexRig& rig) { rig.SetReducedMotion(true); }, 220.0f, false);
    never("reduced motion from the start", [](FlexRig&) {}, 220.0f, true);
    const auto lands = [&](const char* what, auto&& cause)
    {
        FlexRig rig(gpu, true);
        rig.Widen(80.0f);
        rig.Frame();
        rig.Advance(16u);
        rig.Advance(16u);
        const bool before = rig.Gliding();
        cause(rig);
        const bool after = rig.Gliding();
        rig.Advance(16u);
        const bool asked = rig.TickRequested();
        std::cout << "W5.5 B2 test 16 (lands: " << what << "): gliding before " << before << ", after " << after << ", a frame later tick asked " << asked
                  << ", block " << DxUi::PaintExtentAccess::LayoutGlideBytes(*rig.flex) << " bytes\n";
        if (! before || after || asked)
            failures.push_back(std::format("{} does not land the glide at once", what));
    };
    lands("own size changed", [](FlexRig& rig) { rig.flex->SetBounds(D2D1::RectF(20.0f, 20.0f, 240.0f, 280.0f)); });
    lands("reduced motion", [](FlexRig& rig) { rig.SetReducedMotion(true); });
    lands("setter off", [](FlexRig& rig) { rig.flex->SetLayoutTransitionEnabled(false); });
    lands("hidden",
          [](FlexRig& rig)
    {
        rig.flex->SetVisible(false);
        rig.flex->SetVisible(true);
    });
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B2 test 16: " << failure << '\n';
    Check(failures.empty(), "W5.5 B2 test 16: nothing glides where it must not, and every landing cause lands at once");
}

// ---- 17. FlexPanel: a pass that fails leaves no glide in flight ---------------------------------------------------------------
inline void TestFlexGlideFailedPassLeavesNoGlide(GraphicsFixture& gpu)
{
    FlexRig rig(gpu, true);
    Hr(rig.flex->SetChildOptions(rig.children[0], FlexFixed(80.0f, 40.0f)), "W5.5 B2 test 17 options");
    // More children than the panel lays out: the pass is refused.
    for (size_t extra = 0u; extra < DxUi::FlexPanel::kMaxLayoutChildren; ++extra)
        static_cast<void>(rig.flex->AddChild<DxUi::ColorSwatch>(kRed));
    const HRESULT hr = rig.flex->ApplyLayout(rig.view.Controls());
    const bool asked = rig.TickRequested();
    rig.Frame();
    std::cout << "W5.5 B2 test 17: the pass returned " << std::format("{:#x}", static_cast<unsigned long>(hr)) << ", gliding " << rig.Gliding()
              << ", tick asked " << asked << ", block " << DxUi::PaintExtentAccess::LayoutGlideBytes(*rig.flex) << " bytes\n";
    Check(FAILED(hr), "W5.5 B2 test 17: the pass over more children than the panel lays out fails");
    Check(! rig.Gliding() && ! rig.TickRequested(), "W5.5 B2 test 17: the failed pass leaves no glide in flight and asks no frame");
}

// A FormPanel at (20, 20) to (260, 300) DIP holding `fieldCount` fields (each a label above a TextField editor of 32 DIP), laid out
// twice. `children` holds the fields.
struct FormRig : Rig
{
    DxUi::FormPanel* form = nullptr;

    FormRig(GraphicsFixture& device,
            bool glide,
            size_t columns                    = 1u,
            size_t fieldCount                 = 3u,
            float viewDpi                     = 96.0f,
            bool reducedMotion                = false,
            DxUi::EmbeddedCallbacks callbacks = {})
        : Rig(device, viewDpi, reducedMotion, callbacks)
    {
        auto root = std::make_unique<DxUi::Panel>();
        form      = root->AddChild<DxUi::FormPanel>();
        form->SetBounds(D2D1::RectF(20.0f, 20.0f, 260.0f, 300.0f));
        Hr(form->SetColumns(columns), "W5.5 B2 form columns");
        form->SetLayoutTransitionEnabled(glide);
        for (size_t index = 0u; index < fieldCount; ++index)
        {
            DxUi::FormField* field = form->AddField(std::format(L"field{}", index), std::format(L"Field {}", index));
            Check(field != nullptr && field->AddEditor<DxUi::TextField>(L"") != nullptr, "W5.5 B2 form field with an editor");
            Hr(field->SetEditorPreferredSize(D2D1::SizeF(180.0f, 32.0f)), "W5.5 B2 form editor size");
            children.push_back(field);
        }
        view.Controls().SetRoot(std::move(root));
        Layout();
        Frame();
        Layout();
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Settle();
    }
    FormRig(const FormRig&)            = delete;
    FormRig& operator=(const FormRig&) = delete;
    FormRig(FormRig&&)                 = delete;
    FormRig& operator=(FormRig&&)      = delete;
    void Layout()
    {
        Hr(form->ApplyLayout(view.Controls()), "W5.5 B2 form layout");
    }
    // The change: the first field's editor grows to 80 DIP and the panel lays out again.
    void Grow()
    {
        Hr(static_cast<DxUi::FormField*>(children[0])->SetEditorPreferredSize(D2D1::SizeF(180.0f, 80.0f)), "W5.5 B2 form grow");
        Layout();
    }
    [[nodiscard]] bool Within(const DxUi::Control* hit, size_t field) const
    {
        // The hit is the field or one of its parts: its bounds lie inside the field's.
        if (! hit)
            return false;
        const D2D1_RECT_F inner = hit->GetBounds();
        const D2D1_RECT_F outer = children[field]->GetBounds();
        return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right && inner.bottom <= outer.bottom;
    }
};

// ---- 18. FormPanel: off by default --------------------------------------------------------------------------------------------
inline void TestFormGlideOffByDefault(GraphicsFixture& gpu)
{
    FormRig rig(gpu, false);
    Check(! rig.form->IsLayoutTransitionEnabled(), "W5.5 B2 test 18: the FormPanel's layout transition is off by default");
    const float before = rig.children[1]->GetBounds().top;
    rig.Grow();
    const float after  = rig.children[1]->GetBounds().top;
    const bool asked   = rig.TickRequested();
    const size_t bytes = DxUi::PaintExtentAccess::LayoutGlideBytes(*rig.form);
    rig.Frame();
    std::cout << "W5.5 B2 test 18 (off): second field moved " << after - before << " DIP, tick asked " << asked << ", block " << bytes << " bytes\n";
    Check(after > before && ! asked && bytes == 0u && ! rig.Gliding(),
          "W5.5 B2 test 18: with the setter off the change is drawn at once, asks for no frame and allocates no block");
}

// ---- 19. FormPanel: the fields below a field that grows glide ------------------------------------------------------------------
inline void TestFormGlideFieldsBelowMove(GraphicsFixture& gpu)
{
    FormRig rig(gpu, true);
    const float secondBefore       = rig.children[1]->GetBounds().top;
    const float thirdBefore        = rig.children[2]->GetBounds().top;
    const D2D1_POINT_2F hitAtDrawn = D2D1::Point2F(100.0f, secondBefore + 4.0f);
    rig.Grow();
    const float secondAfter = rig.children[1]->GetBounds().top;
    const float thirdAfter  = rig.children[2]->GetBounds().top;
    Check(secondAfter > secondBefore && secondAfter - secondBefore == thirdAfter - thirdBefore, "W5.5 B2 test 19: the fields' bounds are final at the change");
    rig.Frame();
    std::cout << "W5.5 B2 test 19 (on): second field " << secondBefore << " to " << secondAfter << ", drawn dy " << rig.DrawnDy(1) << ", third " << thirdBefore
              << " to " << thirdAfter << ", drawn dy " << rig.DrawnDy(2) << ", dx " << rig.DrawnDx(1) << ", tick asked " << rig.TickRequested() << "\n";
    Check(rig.TickRequested() && rig.DrawnDy(1) == secondBefore - secondAfter && rig.DrawnDy(2) == thirdBefore - thirdAfter && rig.DrawnDx(1) == 0.0f &&
              rig.DrawnDy(0) == 0.0f,
          "W5.5 B2 test 19: the first frame draws the fields below the grown one where they were drawn");
    const DxUi::Control* atFinal = rig.view.Controls().DebugHitTestControl(D2D1::Point2F(100.0f, secondAfter + 4.0f));
    static_cast<void>(hitAtDrawn);
    Check(rig.Within(atFinal, 1), "W5.5 B2 test 19: hit testing at a gliding field's final place finds that field");
    bool between = false;
    for (size_t frame = 0u; frame < 120u && ! between; ++frame)
    {
        rig.Advance(16u);
        const float dy = rig.DrawnDy(1);
        between        = dy < 0.0f && dy > secondBefore - secondAfter;
    }
    Check(between, "W5.5 B2 test 19: a frame draws the second field between its two places");
    rig.Settle();
    Check(! rig.TickRequested() && ! rig.Gliding(), "W5.5 B2 test 19: at the settle instant the fields are at their layout and no further frame is asked");
}

// ---- 20. FormPanel with two columns: what moves ------------------------------------------------------------------------------
inline void TestFormGlideTwoColumns(GraphicsFixture& gpu)
{
    FormRig rig(gpu, true, 2u, 4u);
    std::vector<D2D1_RECT_F> before;
    for (DxUi::Control* field : rig.children)
        before.push_back(field->GetBounds());
    rig.Grow();
    rig.Frame();
    std::string moved;
    for (size_t index = 0u; index < rig.children.size(); ++index)
    {
        const D2D1_RECT_F now = rig.children[index]->GetBounds();
        const bool laid       = now.left != before[index].left || now.top != before[index].top;
        const bool drawn      = rig.DrawnDx(index) != 0.0f || rig.DrawnDy(index) != 0.0f;
        moved += std::format(" field{} layout-moved {} drawn-offset ({}, {});", index, laid, rig.DrawnDx(index), rig.DrawnDy(index));
        Check(laid == drawn, "W5.5 B2 test 20: a field glides exactly when its layout moved");
    }
    std::cout << "W5.5 B2 test 20 (two columns):" << moved << "\n";
    rig.Settle();
    Check(! rig.TickRequested() && ! rig.Gliding(), "W5.5 B2 test 20: the glide settles");
}

// ---- 21. FormPanel: never animates, lands at once ----------------------------------------------------------------------------
inline void TestFormGlideNeverAnimatesAndLands(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto never = [&](const char* what, auto&& prepare, bool reduced)
    {
        FormRig rig(gpu, true, 1u, 3u, 96.0f, reduced);
        prepare(rig);
        rig.Grow();
        const bool moving = rig.Gliding();
        const bool asked  = rig.TickRequested();
        rig.Frame();
        std::cout << "W5.5 B2 test 21 (never: " << what << "): gliding " << moving << ", tick asked " << asked << "\n";
        if (moving || asked)
            failures.push_back(std::format("{} glides", what));
    };
    {
        FormRig rig(gpu, true);
        auto* second = rig.Root()->AddChild<DxUi::FormPanel>();
        second->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 100.0f));
        second->SetLayoutTransitionEnabled(true);
        DxUi::FormField* field = second->AddField(L"x", L"X");
        Check(field != nullptr && field->AddEditor<DxUi::TextField>(L"") != nullptr, "W5.5 B2 test 21 second form");
        Hr(second->ApplyLayout(rig.view.Controls()), "W5.5 B2 test 21 first layout");
        DxUi::RenderEffectsAccess::Sample sample{};
        const bool moving = DxUi::PaintExtentAccess::LayoutGlideSample(*field, sample);
        std::cout << "W5.5 B2 test 21 (never: first layout): gliding " << moving << ", tick asked " << rig.TickRequested() << "\n";
        if (moving || rig.TickRequested())
            failures.push_back("the first layout glides");
    }
    never("size changed", [](FormRig& rig) { rig.form->SetBounds(D2D1::RectF(20.0f, 20.0f, 280.0f, 320.0f)); }, false);
    never("reduced motion", [](FormRig& rig) { rig.SetReducedMotion(true); }, false);
    never("reduced motion from the start", [](FormRig&) {}, true);
    const auto lands = [&](const char* what, auto&& cause)
    {
        FormRig rig(gpu, true);
        rig.Grow();
        rig.Frame();
        rig.Advance(16u);
        rig.Advance(16u);
        const bool before = rig.Gliding();
        cause(rig);
        const bool after = rig.Gliding();
        rig.Advance(16u);
        const bool asked = rig.TickRequested();
        std::cout << "W5.5 B2 test 21 (lands: " << what << "): gliding before " << before << ", after " << after << ", a frame later tick asked " << asked
                  << "\n";
        if (! before || after || asked)
            failures.push_back(std::format("{} does not land the glide at once", what));
    };
    lands("own size changed", [](FormRig& rig) { rig.form->SetBounds(D2D1::RectF(20.0f, 20.0f, 280.0f, 320.0f)); });
    lands("reduced motion", [](FormRig& rig) { rig.SetReducedMotion(true); });
    lands("setter off", [](FormRig& rig) { rig.form->SetLayoutTransitionEnabled(false); });
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 B2 test 21: " << failure << '\n';
    Check(failures.empty(), "W5.5 B2 test 21: nothing glides where it must not, and every landing cause lands at once");
}

// ---- 22. FormPanel: a pass that fails leaves no glide in flight --------------------------------------------------------------
// A pass for another host is refused before it moves anything: the panel at rest stays at rest, with the change's bounds not applied.
inline void TestFormGlideFailedPassLeavesNoGlide(GraphicsFixture& gpu)
{
    FormRig rig(gpu, true);
    FormRig other(gpu, true);
    Hr(static_cast<DxUi::FormField*>(rig.children[0])->SetEditorPreferredSize(D2D1::SizeF(180.0f, 80.0f)), "W5.5 B2 test 22 grow");
    const HRESULT hr   = rig.form->ApplyLayout(other.view.Controls());
    const bool asked   = rig.TickRequested();
    const bool gliding = rig.Gliding(); // before the next frame: its own intrinsic layout pass is a good pass and glides
    std::cout << "W5.5 B2 test 22: the pass returned " << std::format("{:#x}", static_cast<unsigned long>(hr)) << ", gliding " << gliding << ", tick asked "
              << asked << "\n";
    Check(FAILED(hr), "W5.5 B2 test 22: the pass for another host fails");
    Check(! gliding && ! asked, "W5.5 B2 test 22: the failed pass leaves no glide in flight and asks no frame");
}

// ---- 23 to 29. A removed child fades out (W5.5, part 2) -------------------------------------------------------------------------
// With the layout transition on, a child taken out of the panel (TakeChild) leaves a picture of itself as it was drawn, made in
// the removal call, which fades out on curve.fade at its drawn place (the recorder's ghost) while the siblings glide; the
// picture's bytes go back to 0 when the fade ends. Off, or where no picture can be made, the child is gone at once as before.

// How strongly `pixel` shows `color` over `background`: 0 the background, 1 the colour, along the channel they differ most in.
[[nodiscard]] inline float Strength(uint32_t pixel, uint32_t background, uint32_t color) noexcept
{
    uint32_t channel = 0u;
    int widest       = 0;
    for (const uint32_t shift : {0u, 8u, 16u})
    {
        const int spread = std::abs(static_cast<int>((color >> shift) & 0xFFu) - static_cast<int>((background >> shift) & 0xFFu));
        if (spread > widest)
        {
            widest  = spread;
            channel = shift;
        }
    }
    if (widest == 0)
        return 0.0f;
    const float from = static_cast<float>((background >> channel) & 0xFFu);
    const float to   = static_cast<float>((color >> channel) & 0xFFu);
    return (static_cast<float>((pixel >> channel) & 0xFFu) - from) / (to - from);
}

// Takes `child` out of `panel` (TakeChild at its slot, then CompactChildren) and returns it (the caller may destroy it at once).
[[nodiscard]] inline std::unique_ptr<DxUi::Control> TakeOut(DxUi::Panel& panel, const DxUi::Control* child)
{
    const auto slots = panel.GetChildren();
    for (size_t index = 0u; index < slots.size(); ++index)
    {
        if (slots[index].get() != child)
            continue;
        std::unique_ptr<DxUi::Control> taken = panel.TakeChild(index);
        static_cast<void>(panel.CompactChildren());
        return taken;
    }
    return {};
}

[[nodiscard]] inline uint64_t PictureBytes(const DxUi::Panel& panel) noexcept
{
    return DxUi::PaintExtentAccess::LayoutGlidePictureBytes(panel);
}

// ---- 23. StackPanel: the removed child fades out where it was drawn while the others glide; off: gone at once ----------------
inline void TestStackRemovedChildFadesOut(GraphicsFixture& gpu)
{
    {
        StackView view(gpu, true);
        const float redCenter               = view.CenterY(0);
        const DxUi::Control* const red      = view.children[0];
        std::unique_ptr<DxUi::Control> gone = TakeOut(*view.stack, red);
        view.children.erase(view.children.begin());
        const uint64_t made = PictureBytes(*view.stack);
        view.stack->ApplyLayout();
        view.Frame();
        std::vector<uint8_t> px   = view.Pixels();
        const uint32_t background = view.PixelAt(px, 300.0f, 300.0f);
        const float atChange      = Strength(view.PixelAt(px, 120.0f, redCenter), background, kRed);
        // The first frame whose instant moved on from the change's: the siblings have begun to glide there (the first tick
        // after a change is delivered at the change's own instant on this host, so that frame draws the change's instant again).
        size_t advanced = 0u;
        do
        {
            view.Advance(16u);
            ++advanced;
        } while (advanced < 4u && view.DrawnDy(0) == 48.0f);
        px                            = view.Pixels();
        const float oneFrameLater     = Strength(view.PixelAt(px, 120.0f, redCenter), background, kRed);
        const float greenDy           = view.DrawnDy(0);
        const uint64_t held           = PictureBytes(*view.stack);
        const DxUi::Control* const at = view.view.Controls().DebugHitTestControl(D2D1::Point2F(120.0f, redCenter));
        float strength                = oneFrameLater;
        bool steppedUp                = false;
        size_t frames                 = 0u;
        for (; frames < 300u && view.TickRequested(); ++frames)
        {
            view.Advance(16u);
            px = view.Pixels();
            // Above the green child's drawn top: the picture alone.
            const float greenTop = view.children[0]->GetBounds().top + view.DrawnDy(0);
            if (greenTop > 24.0f)
            {
                const float now = Strength(view.PixelAt(px, 120.0f, 22.0f), background, kRed);
                steppedUp       = steppedUp || now > strength + 0.02f;
                strength        = now;
            }
        }
        px                     = view.Pixels();
        const uint32_t settled = view.PixelAt(px, 120.0f, redCenter);
        std::cout << "W5.5 test 23 (on): picture made in the call " << made << " bytes; red's strength at the change " << atChange << ", " << advanced
                  << " frame(s) later " << oneFrameLater << " (" << held << " bytes held), green drawn " << greenDy << " DIP from its layout; hit there "
                  << (at == view.children[0] ? "green" : "other") << "; settled after " << frames << " frames: " << Hex(settled) << ", "
                  << PictureBytes(*view.stack) << " bytes, tick asked " << view.TickRequested() << "\n";
        Check(made > 0u && atChange > 0.9f, "W5.5 test 23: the removal call makes the picture and the frame of the change shows the child as it was drawn");
        Check(oneFrameLater > 0.05f && oneFrameLater < atChange - 0.01f && greenDy > 0.0f && greenDy < 48.0f && held == made,
              "W5.5 test 23: one frame later the removed child shows at reduced strength while the others have begun to glide");
        Check(at == view.children[0], "W5.5 test 23: the picture takes no input (the hit test finds the final layout)");
        Check(! steppedUp, "W5.5 test 23: the fade never steps up");
        Check(Near(settled, kGreen) && PictureBytes(*view.stack) == 0u && ! view.TickRequested(),
              "W5.5 test 23: at the fade's end nothing of the child is left, the picture is released and no frame is asked");
    }
    {
        StackView view(gpu, false);
        const float redCenter               = view.CenterY(0);
        std::unique_ptr<DxUi::Control> gone = TakeOut(*view.stack, view.children[0]);
        view.stack->ApplyLayout();
        view.Frame();
        const std::vector<uint8_t> px = view.Pixels();
        const uint32_t atRed          = view.PixelAt(px, 120.0f, redCenter);
        std::cout << "W5.5 test 23 (off): the removed child's place " << Hex(atRed) << ", tick asked " << view.TickRequested() << ", block "
                  << DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack) << " bytes\n";
        Check(Near(atRed, kGreen) && ! view.TickRequested() && DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack) == 0u,
              "W5.5 test 23: off, the removed child is gone in the frame of the change, as before");
    }
}

// ---- 24. No picture: reduced motion, the budget, the first layout ----------------------------------------------------------------
inline void TestStackRemovedChildWithoutPicture(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto gone = [&](const char* what, StackView& view)
    {
        const float redCenter               = view.CenterY(0);
        std::unique_ptr<DxUi::Control> away = TakeOut(*view.stack, view.children[0]);
        const uint64_t bytes                = PictureBytes(*view.stack);
        view.stack->ApplyLayout();
        view.Frame();
        const std::vector<uint8_t> px = view.Pixels();
        const uint32_t atRed          = view.PixelAt(px, 120.0f, redCenter);
        std::cout << "W5.5 test 24 (" << what << "): picture " << bytes << " bytes; the removed child's place " << Hex(atRed) << "\n";
        if (bytes != 0u || Near(atRed, kRed))
            failures.push_back(std::format("{}: a picture was made or the child is still drawn", what));
    };
    {
        StackView view(gpu, true, 96.0f, true);
        gone("reduced motion", view);
        if (view.TickRequested())
            failures.push_back("reduced motion asks for a frame");
    }
    {
        StackView view(gpu, true);
        DxUi::Detail::SetPageSnapshotBudgetForTest(1024u); // the picture of a 200 x 40 DIP child needs 32,000 bytes
        gone("over the budget", view);
        DxUi::Detail::SetPageSnapshotBudgetForTest(std::nullopt);
    }
    {
        // A panel that has not been laid out with the transition on (its first pass lands): nothing to fade from.
        StackView view(gpu, false);
        view.stack->SetLayoutTransitionEnabled(true);
        gone("before the first glide pass", view);
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 24: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 24: under reduced motion, over the budget or before the first pass no picture is made and the child goes at once");
}

// ---- 25. The picture is released: hidden, out of the host, the device replaced, the setter off, the panel resized --------------
inline void TestStackRemovedChildPictureReleased(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto released = [&](const char* what, auto&& cause)
    {
        StackView view(gpu, true);
        const float redCenter               = view.CenterY(0);
        std::unique_ptr<DxUi::Control> away = TakeOut(*view.stack, view.children[0]);
        view.stack->ApplyLayout();
        view.Frame();
        view.Advance(16u);
        const uint64_t before = PictureBytes(*view.stack);
        cause(view);
        view.Advance(16u);
        const uint64_t after = PictureBytes(*view.stack);
        bool drawn           = false;
        if (std::string_view(what) != "out of its host")
        {
            const std::vector<uint8_t> px = view.Pixels();
            drawn                         = Near(view.PixelAt(px, 120.0f, redCenter), kRed);
        }
        view.Settle();
        std::cout << "W5.5 test 25 (" << what << "): picture " << before << " bytes before, " << after << " a frame after; still drawn " << drawn << "\n";
        if (before == 0u || after != 0u || drawn)
            failures.push_back(std::format("{} does not release the picture", what));
    };
    released("hidden",
             [](StackView& view)
    {
        view.stack->SetVisible(false);
        view.stack->SetVisible(true);
    });
    std::unique_ptr<DxUi::Control> taken;
    released("out of its host", [&taken](StackView& view) { taken = TakeOut(*static_cast<DxUi::Panel*>(view.view.Controls().GetRoot()), view.stack); });
    taken.reset();
    released("device replaced",
             [](StackView& view)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(view.gpu.device.get(), graphics), "W5.5 test 25 graphics");
        Hr(view.view.ReplaceDevice(std::move(graphics)), "W5.5 test 25 replace device");
    });
    released("setter off", [](StackView& view) { view.stack->SetLayoutTransitionEnabled(false); });
    released("own size changed", [](StackView& view) { view.stack->SetBounds(D2D1::RectF(20.0f, 20.0f, 240.0f, 280.0f)); });
    released("reduced motion", [](StackView& view) { view.SetReducedMotion(true); });
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 25: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 25: every landing cause releases the picture at once");
}

// ---- 26. A second removal during the fade; the removed child destroyed right after the call --------------------------------
// The red child is removed and destroyed by its owner in the same statement; three frames later the green child (gliding up) is
// removed too. The red picture's fade goes on from where it was (it never steps up), the green child's picture starts where
// green was drawn, the blue child continues from its drawn place and velocity, and both pictures are released at the end.
inline void TestStackRemovedChildDuringFade(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    TakeOut(*view.stack, view.children[0]).reset(); // destroyed by its owner right after the call
    view.children.erase(view.children.begin());
    view.stack->ApplyLayout();
    view.Frame();
    for (size_t frame = 0u; frame < 3u; ++frame)
        view.Advance(16u);
    std::vector<uint8_t> px   = view.Pixels();
    const uint32_t background = view.PixelAt(px, 300.0f, 300.0f);
    const float redBefore     = Strength(view.PixelAt(px, 120.0f, 22.0f), background, kRed);
    const uint64_t oneHeld    = PictureBytes(*view.stack);
    const float greenDrawnTop = view.children[0]->GetBounds().top + view.DrawnDy(0);
    float blueDy = 0.0f, blueVelocity = 0.0f;
    Check(DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[1], blueDy, blueVelocity), "W5.5 test 26: the blue child glides");
    const float blueBefore               = view.children[1]->GetBounds().top + blueDy;
    std::unique_ptr<DxUi::Control> green = TakeOut(*view.stack, view.children[0]);
    view.children.erase(view.children.begin());
    green.reset();
    view.stack->ApplyLayout();
    float blueDyAfter = 0.0f, blueVelocityAfter = 0.0f;
    const bool blueGlides = DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[0], blueDyAfter, blueVelocityAfter);
    const float blueAfter = view.children[0]->GetBounds().top + blueDyAfter;
    view.Frame();
    px                     = view.Pixels();
    const float redAfter   = Strength(view.PixelAt(px, 120.0f, 22.0f), background, kRed);
    const float greenShown = Strength(view.PixelAt(px, 120.0f, greenDrawnTop + 20.0f), background, kGreen);
    const uint64_t twoHeld = PictureBytes(*view.stack);
    const size_t frames    = view.Settle();
    std::cout << "W5.5 test 26: red picture's strength " << redBefore << " before the second removal, " << redAfter << " after; green's picture " << greenShown
              << " at its drawn place (top " << greenDrawnTop << "); blue drawn at " << blueBefore << " moving " << blueVelocity << ", then at " << blueAfter
              << " moving " << blueVelocityAfter << "; held " << oneHeld << " then " << twoHeld << " bytes; settled after " << frames << " frames, "
              << PictureBytes(*view.stack) << " bytes, tick asked " << view.TickRequested() << "\n";
    Check(oneHeld > 0u && twoHeld > oneHeld, "W5.5 test 26: one picture per removed child");
    Check(redAfter <= redBefore + 0.02f && redAfter > 0.05f, "W5.5 test 26: the first picture's fade goes on without stepping up");
    Check(greenShown > 0.9f, "W5.5 test 26: the second picture starts where the child was drawn, at its strength");
    Check(blueGlides && std::fabs(blueAfter - blueBefore) <= 1.0e-3f &&
              std::fabs(blueVelocityAfter - blueVelocity) <= 1.0e-3f * std::fabs(blueVelocity) + 1.0e-3f,
          "W5.5 test 26: the sibling continues from its drawn place and velocity");
    Check(PictureBytes(*view.stack) == 0u && ! view.TickRequested(), "W5.5 test 26: both pictures are released when their fades end");
}

// ---- 27. No allocation per frame of the fade; no tick after it --------------------------------------------------------------
inline void TestStackRemovedChildAllocatesNothingPerFrame(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    std::unique_ptr<DxUi::Control> away = TakeOut(*view.stack, view.children[0]);
    view.stack->ApplyLayout();
    view.Frame();
    size_t frames = 0u, frameAllocations = 0u, allocatingFrames = 0u;
    while (view.TickRequested() && frames < 300u)
    {
        TreeDataPathTests::AllocationStacks stacks;
        const bool counting                   = std::exchange(countAllocations, true);
        const bool wasLive                    = std::exchange(countLiveBytes, true);
        const auto wasObserver                = std::exchange(liveBlockObserver, &TreeDataPathTests::CaptureAllocationStack);
        TreeDataPathTests::g_allocationStacks = &stacks;
        const size_t before                   = allocations;
        view.Advance(16u);
        const size_t made                     = allocations - before;
        TreeDataPathTests::g_allocationStacks = nullptr;
        liveBlockObserver                     = wasObserver;
        countLiveBytes                        = wasLive;
        countAllocations                      = counting;
        if (made != 0u)
            static_cast<void>(TreeDataPathTests::PrintAllocationStacks(stacks));
        frameAllocations += made;
        allocatingFrames += made != 0u ? 1u : 0u;
        ++frames;
    }
    size_t ticksAfter = 0u;
    for (size_t frame = 0u; frame < 5u; ++frame)
    {
        ticksAfter += view.TickRequested() ? 1u : 0u;
        view.Advance(16u);
    }
    std::cout << "W5.5 test 27: " << frames << " frames of the fade, " << frameAllocations << " allocations in " << allocatingFrames << " frames; "
              << ticksAfter << " ticks asked after it\n";
    Check(frames > 5u && frameAllocations == 0u, "W5.5 test 27: no frame of the fade allocates");
    Check(ticksAfter == 0u && PictureBytes(*view.stack) == 0u, "W5.5 test 27: nothing is asked after the fade ends");
}

// ---- 28. FlexPanel and FormPanel: a removed child fades out ---------------------------------------------------------------------
inline void TestFlexAndFormRemovedChildFadesOut(GraphicsFixture& gpu)
{
    {
        FlexRig rig(gpu, true);
        const D2D1_POINT_2F red             = rig.Centre(0);
        std::unique_ptr<DxUi::Control> away = TakeOut(*rig.flex, rig.children[0]);
        rig.children.erase(rig.children.begin());
        rig.Layout();
        rig.Frame();
        const float startDx = rig.DrawnDx(0);
        for (size_t frame = 0u; frame < 4u && rig.DrawnDx(0) == startDx; ++frame)
            rig.Advance(16u); // the first frame whose instant moved on from the change's (test 23)
        std::vector<uint8_t> px = rig.Pixels();
        const float strength    = Strength(rig.PixelAt(px, red.x, red.y), rig.PixelAt(px, 300.0f, 300.0f), kRed);
        const uint64_t held     = PictureBytes(*rig.flex);
        const bool othersMove   = rig.DrawnDx(0) > 0.0f;
        rig.Settle();
        std::cout << "W5.5 test 28 (FlexPanel): red's strength one frame after " << strength << ", " << held << " bytes held, green moving " << othersMove
                  << "; settled: " << PictureBytes(*rig.flex) << " bytes\n";
        Check(strength > 0.05f && strength < 0.99f && held > 0u && othersMove && PictureBytes(*rig.flex) == 0u && ! rig.TickRequested(),
              "W5.5 test 28: a FlexPanel's removed child fades out while the others glide, and its picture is released");
    }
    {
        FormRig rig(gpu, true);
        const D2D1_RECT_F first = rig.children[0]->GetBounds();
        std::vector<uint8_t> px = rig.Pixels();
        // The first field's pixels as drawn (its label and editor), at rest, before the change.
        const std::vector<uint8_t> before = px;
        const uint32_t background         = rig.PixelAt(px, 300.0f, 310.0f);
        const auto fieldPixels            = [&](const std::vector<uint8_t>& frame)
        {
            size_t shown = 0u, same = 0u;
            for (float y = first.top + 1.0f; y < first.bottom - 1.0f; y += 2.0f)
                for (float x = first.left + 1.0f; x < first.right - 1.0f; x += 2.0f)
                {
                    const uint32_t was = rig.PixelAt(before, x, y);
                    if (was == background)
                        continue;
                    ++shown;
                    const uint32_t now = rig.PixelAt(frame, x, y);
                    bool close         = true;
                    for (const uint32_t shift : {0u, 8u, 16u})
                        close = close && std::abs(static_cast<int>((was >> shift) & 0xFFu) - static_cast<int>((now >> shift) & 0xFFu)) <= 2;
                    same += close ? 1u : 0u;
                }
            return std::pair{shown, same};
        };
        std::unique_ptr<DxUi::Control> away = TakeOut(*rig.form, rig.children[0]);
        rig.children.erase(rig.children.begin());
        rig.Layout();
        rig.Frame();
        px                       = rig.Pixels();
        const auto [shown, same] = fieldPixels(px);
        const uint64_t held      = PictureBytes(*rig.form);
        const bool othersMove    = rig.DrawnDy(0) > 0.0f;
        rig.Settle();
        std::cout << "W5.5 test 28 (FormPanel): of the removed field's " << shown << " drawn sample pixels, " << same
                  << " unchanged in the frame of the change; " << held << " bytes held, the next field moving " << othersMove
                  << "; settled: " << PictureBytes(*rig.form) << " bytes\n";
        Check(shown > 20u && same == shown && held > 0u && othersMove && PictureBytes(*rig.form) == 0u && ! rig.TickRequested(),
              "W5.5 test 28: a FormPanel's removed field is drawn as it was at the change, fades out, and its picture is released");
    }
}

// ---- 29. Region frames equal whole frames during the fade -----------------------------------------------------------------------
inline void TestStackRemovedChildRegionFramesMatchWholeFrames(GraphicsFixture& gpu)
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
    for (const float dpi : {96.0f, 120.0f})
    {
        StackView regions(gpu, true, dpi);
        std::optional<StackView> full;
        whole([&] { full.emplace(gpu, true, dpi); });
        std::unique_ptr<DxUi::Control> a = TakeOut(*regions.stack, regions.children[0]);
        std::unique_ptr<DxUi::Control> b;
        whole([&] { b = TakeOut(*full->stack, full->children[0]); });
        regions.stack->ApplyLayout();
        whole([&] { full->stack->ApplyLayout(); });
        size_t frames = 0u, differing = 0u;
        for (size_t step = 0u; step < 200u; ++step)
        {
            const bool moving = regions.TickRequested();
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
            ++frames;
            if (regions.Pixels() != full->Pixels())
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: the region frame differs from the whole frame", dpi, step));
            }
            if (step > 0u && ! moving && ! regions.TickRequested())
                break;
        }
        std::cout << "W5.5 test 29 (" << dpi << " DPI): " << frames << " frames compared, " << differing << " differ\n";
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 29: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 29: during the fade region frames equal whole frames");
}

// ---- 30. The gallery's seam: a glide frozen half way under reduced motion ---------------------------------------------------
// Detail::SetLayoutGlideFrozenForTest(0.5) (diagnostics builds; the gallery tile "StackPanel / Mid glide"): under reduced motion
// the removal glides anyway, the moved children are drawn half way (24 of 48 DIP), the removed child's picture at half its
// opacity, and frames later nothing has moved and no frame is asked.
inline void TestStackGlideFrozenSeam(GraphicsFixture& gpu)
{
    StackView view(gpu, true, 96.0f, true);
    DxUi::Detail::SetLayoutGlideFrozenForTest(0.5f);
    const float redCenter = view.CenterY(0);
    TakeOut(*view.stack, view.children[0]).reset();
    view.children.erase(view.children.begin());
    view.stack->ApplyLayout();
    view.Frame();
    std::vector<uint8_t> px = view.Pixels();
    const float strength    = Strength(view.PixelAt(px, 120.0f, redCenter), view.PixelAt(px, 300.0f, 300.0f), kRed);
    const float greenDy     = view.DrawnDy(0);
    const float blueDy      = view.DrawnDy(1);
    for (size_t frame = 0u; frame < 5u; ++frame)
        view.Advance(16u);
    px                       = view.Pixels();
    const float laterGreenDy = view.DrawnDy(0);
    const float laterRed     = Strength(view.PixelAt(px, 120.0f, redCenter), view.PixelAt(px, 300.0f, 300.0f), kRed);
    const bool asked         = view.TickRequested();
    DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt);
    std::cout << "W5.5 test 30 (seam): green drawn " << greenDy << " DIP from its layout, blue " << blueDy << "; the picture's strength " << strength
              << "; five frames later green " << laterGreenDy << ", picture " << laterRed << ", tick asked " << asked << "\n";
    Check(greenDy == 24.0f && blueDy == 24.0f && std::fabs(strength - 0.5f) <= 0.02f, "W5.5 test 30: the seam draws the glide half way under reduced motion");
    Check(laterGreenDy == greenDy && laterRed == strength && ! asked, "W5.5 test 30: the frozen glide neither advances nor asks for frames");
    view.stack->SetLayoutTransitionEnabled(false);
}

// ---- 31. A child whose paint takes the focus while its picture is made is not taken out -------------------------------------
// A paint is application code. The picture of a removed child is made inside Panel::TakeChild, so a paint that puts the focus on
// the child must meet the same guard as a focus or capture callback that does: the removal is refused and the child keeps the
// focus (the host never holds the focus on a control outside its tree). The block declares where it paints: a control outside
// the library that does not has no bounded extent, gets no picture and is therefore never painted by its removal.
class FocusTakingBlock final : public DxUi::Control
{
public:
    FocusTakingBlock() noexcept
    {
        DeclarePaintOverhang();
    }
    FocusTakingBlock(const FocusTakingBlock&)            = delete;
    FocusTakingBlock& operator=(const FocusTakingBlock&) = delete;
    FocusTakingBlock(FocusTakingBlock&&)                 = delete;
    FocusTakingBlock& operator=(FocusTakingBlock&&)      = delete;
    ~FocusTakingBlock() override                         = default;
    void Paint(DxUi::ControlHost& host) const override
    {
        if (armed)
            host.SetFocusControl(const_cast<FocusTakingBlock*>(this));
    }
    bool armed = false;
};

inline void TestStackRemovedChildPaintTakingFocusIsKept(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    FocusTakingBlock* const taker = view.stack->AddChild<FocusTakingBlock>();
    taker->SetFocusable(true);
    view.stack->SetChildExtent(taker, 40.0f);
    view.stack->ApplyLayout();
    view.Frame();
    static_cast<void>(view.Settle());
    view.stack->ApplyLayout();
    view.Frame();
    DxUi::ControlHost& host              = view.view.Controls();
    const bool focusBefore               = host.GetFocusControl() != nullptr;
    taker->armed                         = true;
    std::unique_ptr<DxUi::Control> taken = TakeOut(*view.stack, taker);
    taker->armed                         = false;
    bool stillChild                      = false;
    for (const std::unique_ptr<DxUi::Control>& slot : view.stack->GetChildren())
        stillChild = stillChild || slot.get() == taker;
    const DxUi::Control* const focused = host.GetFocusControl();
    const uint64_t made                = PictureBytes(*view.stack);
    std::cout << "W5.5 test 31: focus before the removal " << focusBefore << "; the removal returned " << (taken ? "the child" : "nothing") << ", the child is "
              << (stillChild ? "still" : "no longer") << " in its panel, the focus is "
              << (focused == taker ? "on the child"
                  : focused        ? "elsewhere"
                                   : "nowhere")
              << ", picture " << made << " bytes\n";
    Check(! focusBefore && focused == taker, "W5.5 test 31: the child's paint took the focus while its picture was made");
    Check(! taken && stillChild, "W5.5 test 31: a child whose paint took the focus during its removal stays in its panel, with the focus");
    view.stack->ApplyLayout();
    view.Frame();
    Check(PictureBytes(*view.stack) == 0u, "W5.5 test 31: the picture made for a removal that was refused is released by the next pass");
    host.SetFocusControl(nullptr); // before `taken` goes, so that the focus never names a destroyed control when the guard is missing
}

// ---- 32. Two removals around a device change --------------------------------------------------------------------------------
// The panel's pictures share one device context. The red child is removed, the view's device is replaced (the pictures of the old
// device cannot be drawn on the new one), and the green child is removed before the red one's picture was dropped: with no tick
// between, or with a tick while the red picture waits for its layout pass. Every frame succeeds, and only the green picture is held.
inline void TestStackRemovedChildrenAcrossADeviceChange(GraphicsFixture& gpu)
{
    enum class Order : uint8_t
    {
        Recorded,          // the red picture fades when the device is replaced
        Waiting,           // it was made, and no layout pass recorded it yet
        WaitingWithAGlide, // the same while the other children glide, and a tick comes after the device change
    };
    std::vector<std::string> failures;
    uint64_t green = 0u; // the green picture alone
    {
        StackView view(gpu, true);
        TakeOut(*view.stack, view.children[1]).reset();
        green = PictureBytes(*view.stack);
    }
    for (const Order order : {Order::Recorded, Order::Waiting, Order::WaitingWithAGlide})
    {
        const char* const what = order == Order::Recorded ? "recorded" : order == Order::Waiting ? "waiting" : "waiting, a tick between";
        StackView view(gpu, true);
        if (order == Order::WaitingWithAGlide)
        {
            view.Grow(60.0f);
            view.Frame();
            view.Advance(16u);
        }
        TakeOut(*view.stack, view.children[0]).reset();
        const uint64_t red = PictureBytes(*view.stack);
        if (order == Order::Recorded)
        {
            view.stack->ApplyLayout();
            view.Frame();
            view.Advance(16u);
        }
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(view.gpu.device.get(), graphics), "W5.5 test 32 graphics");
        Hr(view.view.ReplaceDevice(std::move(graphics)), "W5.5 test 32 replace device");
        const auto prepare = [&view]() { return view.view.Prepare(view.width, view.height, view.dpi); };
        size_t frames      = 1u;
        size_t failed      = 0u;
        HRESULT first      = S_OK;
        const auto note    = [&](HRESULT hr)
        {
            ++frames;
            if (hr == S_OK)
                return;
            ++failed;
            if (first == S_OK)
                first = hr;
        };
        uint64_t afterTick = red;
        if (order == Order::WaitingWithAGlide)
        {
            view.clockMs += 16u;
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            afterTick = PictureBytes(*view.stack);
        }
        note(prepare());
        TakeOut(*view.stack, view.children[1]).reset();
        const uint64_t both = PictureBytes(*view.stack);
        view.stack->ApplyLayout();
        note(prepare());
        const uint64_t held = PictureBytes(*view.stack);
        for (int step = 0; step < 60 && (view.TickRequested() || PictureBytes(*view.stack) != 0u); ++step)
        {
            view.clockMs += 16u;
            if (view.TickRequested())
                static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            note(prepare());
        }
        const uint64_t rest = PictureBytes(*view.stack);
        std::cout << "W5.5 test 32 (" << what << "): the red picture " << red << " bytes, " << afterTick
                  << " before the frame on the new device; the green child "
                  << "removed: " << both << " bytes held, " << held << " after its frame, " << rest << " at rest; " << failed << " of " << frames
                  << " frames failed, the first with " << std::format("{:#x}", static_cast<unsigned long>(first)) << "\n";
        if (red == 0u || green == 0u || failed != 0u || both != green || held != green || rest != 0u)
            failures.push_back(std::format("{}: the pictures of two devices are held together, or a frame failed", what));
        if (order == Order::WaitingWithAGlide && afterTick != 0u)
            failures.push_back(std::format("{}: the tick keeps the old device's picture", what));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 32: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 32: a picture of the device before is dropped before one of the new device is made");
}

// ---- 33. The application retires the panel inside a repaint request of its glide -----------------------------------------------
// An embedded host calls the application's requestPreparation at once from a direct call, and the application may destroy the
// panel there. Each cause that lands a glide (and the pass that starts one, and a glide frame) runs with such an application,
// for every panel that glides; the view then goes on. What it proves is seen under the sanitizer: no use after free.
struct PanelDropper
{
    DxUi::Panel* parent = nullptr;
    size_t slot         = 0u;
    bool armed          = false;
    bool called         = false;
    bool dropped        = false;
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<PanelDropper*>(context);
        if (! self.armed || ! self.parent)
            return;
        self.armed   = false;
        self.called  = true;
        self.dropped = self.parent->TakeChild(self.slot) != nullptr;
    }
};

[[nodiscard]] inline bool AnyChildGlides(const DxUi::Panel& panel)
{
    for (const auto& child : panel.GetChildren())
    {
        DxUi::RenderEffectsAccess::Sample sample{};
        if (child && DxUi::PaintExtentAccess::LayoutGlideSample(*child, sample))
            return true;
    }
    return false;
}

// One cause of a landing (or of a glide's own request), on a view whose panel glides.
struct GlideCause
{
    const char* what = "";
    std::function<void(DxUi::EmbeddedHost&, DxUi::Panel&, uint64_t&)> run;
    bool lands = true;
};

template <typename PanelType> [[nodiscard]] std::vector<GlideCause> GlideCauses()
{
    return {
        {"hidden", [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { panel.SetVisible(false); }},
        {"an ancestor hidden", [](DxUi::EmbeddedHost& view, DxUi::Panel&, uint64_t&) { view.Controls().GetRoot()->SetVisible(false); }},
        {"own size changed", [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { panel.SetBounds(D2D1::RectF(20.0f, 20.0f, 280.0f, 290.0f)); }},
        {"setter off", [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { static_cast<PanelType&>(panel).SetLayoutTransitionEnabled(false); }},
        {"the root replaced", [](DxUi::EmbeddedHost& view, DxUi::Panel&, uint64_t&) { view.Controls().SetRoot(std::make_unique<DxUi::Panel>()); }},
        {"a glide frame",
         [](DxUi::EmbeddedHost& view, DxUi::Panel&, uint64_t& clockMs)
    {
        clockMs += 16u;
        static_cast<void>(view.AdvanceAnimation(clockMs));
    },
         false},
    };
}

template <typename Make, typename Start>
void RetirePanelAt(const char* kind, const GlideCause& cause, Make make, Start start, std::vector<std::string>& failures)
{
    PanelDropper dropper;
    DxUi::EmbeddedCallbacks callbacks{};
    callbacks.requestPreparation           = &PanelDropper::Request;
    callbacks.context                      = &dropper;
    auto view                              = make(callbacks);
    auto* const root                       = static_cast<DxUi::Panel*>(view->view.Controls().GetRoot());
    auto* const panel                      = static_cast<DxUi::Panel*>(root->GetChildren()[0].get());
    const std::weak_ptr<int> panelLifetime = DxUi::GetControlLifetimeToken(*panel);
    const std::weak_ptr<int> rootLifetime  = DxUi::GetControlLifetimeToken(*root);
    start(*view);
    view->Frame(); // the request asked before is served: the next one is the cause's
    const bool gliding = AnyChildGlides(*panel);
    dropper.parent     = root;
    dropper.armed      = true;
    cause.run(view->view, *panel, view->clockMs);
    dropper.armed   = false;
    const bool gone = panelLifetime.expired();
    if (! rootLifetime.expired())
    {
        static_cast<void>(root->CompactChildren());
        root->SetVisible(true);
    }
    view->Frame();
    const size_t frames = view->Settle();
    std::cout << "W5.5 test 33 (" << kind << ", " << cause.what << "): gliding at the cause " << gliding << ", the application asked " << dropper.called
              << ", the panel destroyed there " << dropper.dropped << ", settled after " << frames << " frames\n";
    if (! gliding || ! dropper.dropped || ! gone)
        failures.push_back(std::format("{}, {}: the application did not retire the gliding panel", kind, cause.what));
}

inline void TestPanelGlideLandingsLetTheApplicationRetireThePanel(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto stack = [&gpu](DxUi::EmbeddedCallbacks callbacks)
    { return std::make_unique<StackView>(gpu, true, 96.0f, false, StackView::Scene{}, callbacks); };
    const auto flex = [&gpu](DxUi::EmbeddedCallbacks callbacks) { return std::make_unique<FlexRig>(gpu, true, 220.0f, 96.0f, false, false, callbacks); };
    const auto form = [&gpu](DxUi::EmbeddedCallbacks callbacks) { return std::make_unique<FormRig>(gpu, true, 1u, 3u, 96.0f, false, callbacks); };
    // A glide with a removed child's picture in it, two frames in.
    const auto stackStart = [](StackView& view)
    {
        view.Grow();
        TakeOut(*view.stack, view.children[2]).reset();
        view.stack->ApplyLayout();
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
    };
    const auto flexStart = [](FlexRig& rig)
    {
        rig.Widen(80.0f);
        rig.Frame();
        rig.Advance(16u);
        rig.Advance(16u);
    };
    const auto formStart = [](FormRig& rig)
    {
        rig.Grow();
        rig.Frame();
        rig.Advance(16u);
        rig.Advance(16u);
    };
    for (const GlideCause& cause : GlideCauses<DxUi::StackPanel>())
        RetirePanelAt("StackPanel", cause, stack, stackStart, failures);
    // Below an ancestor hidden, a FlexPanel asks for its layout itself (FlexPanel::OnHidden), before its glide lands.
    for (const GlideCause& cause : GlideCauses<DxUi::FlexPanel>())
        RetirePanelAt("FlexPanel", cause, flex, flexStart, failures);
    for (const GlideCause& cause : GlideCauses<DxUi::FormPanel>())
        RetirePanelAt("FormPanel", cause, form, formStart, failures);
    // A pass made during the glide asks for its next frame itself when it moves no child (a child's new bounds ask first).
    const auto stackPass = [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { static_cast<DxUi::StackPanel&>(panel).ApplyLayout(); };
    const auto flexPass  = [](DxUi::EmbeddedHost& view, DxUi::Panel& panel, uint64_t&)
    { static_cast<void>(static_cast<DxUi::FlexPanel&>(panel).ApplyLayout(view.Controls())); };
    const auto formPass = [](DxUi::EmbeddedHost& view, DxUi::Panel& panel, uint64_t&)
    { static_cast<void>(static_cast<DxUi::FormPanel&>(panel).ApplyLayout(view.Controls())); };
    RetirePanelAt("StackPanel", GlideCause{"a pass during the glide", stackPass, false}, stack, stackStart, failures);
    RetirePanelAt("FlexPanel", GlideCause{"a pass during the glide", flexPass, false}, flex, flexStart, failures);
    RetirePanelAt("FormPanel", GlideCause{"a pass during the glide", formPass, false}, form, formStart, failures);
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 33: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 33: the application retires the panel inside any request of its glide and the view goes on");
}

// ---- 34. The same causes with an application that keeps the panel ----------------------------------------------------------------
// Each landing is followed by a frame that was asked, and that frame draws every pixel a whole frame draws: the places the
// children and the pictures left are repainted.
inline void TestPanelGlideLandingsRepaintTheirPlaces(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const GlideCause& cause : GlideCauses<DxUi::StackPanel>())
    {
        if (! cause.lands)
            continue;
        StackView view(gpu, true);
        view.Grow();
        TakeOut(*view.stack, view.children[2]).reset();
        view.stack->ApplyLayout();
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        view.Frame();
        const bool gliding = AnyChildGlides(*view.stack) && PictureBytes(*view.stack) != 0u;
        cause.run(view.view, *view.stack, view.clockMs);
        const bool asked = view.view.NeedsPreparation();
        view.Frame();
        const std::vector<uint8_t> next = view.Pixels();
        view.view.MarkDirty();
        view.Frame();
        const bool same = next == view.Pixels();
        std::cout << "W5.5 test 34 (" << cause.what << "): gliding at the cause " << gliding << ", a frame asked " << asked << ", it "
                  << (same ? "is" : "is NOT") << " the whole frame\n";
        if (! gliding || ! asked || ! same)
            failures.push_back(std::format("{}: the landing leaves stale pixels or asks no frame", cause.what));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 test 34: " << failure << '\n';
    Check(failures.empty(), "W5.5 test 34: a landing's next frame is asked and repaints every place the glide drew");
}

// ---- 35 to 44. The Reduce form of reduced motion (W5.14) ------------------------------------------------------------------------
// ThemePalette::reducedMotionForm set to Reduce keeps what fades in place and lands what moves: a child added to a panel that
// glides fades in at its final place and size, the others are at their places in the frame of the change, and a child taken out
// is gone at once: its picture lies under the children, so the ones that take its place would hide its fade.
template <typename View> void SetMotionForm(View& view, DxUi::MotionMode mode)
{
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = mode != DxUi::MotionMode::Full;
    theme.reducedMotionForm  = mode == DxUi::MotionMode::Reduce ? DxUi::MotionMode::Reduce : DxUi::MotionMode::Remove;
    view.view.Controls().SetTheme(theme);
}

// How the glide draws a child now: at its layout, opaque and at its size when it does not glide.
struct DrawnChild
{
    bool glides   = false;
    float opacity = 1.0f;
    float dx      = 0.0f;
    float dy      = 0.0f;
    float scale   = 1.0f;
    [[nodiscard]] bool InPlace() const noexcept
    {
        return dx == 0.0f && dy == 0.0f && scale == 1.0f;
    }
};
[[nodiscard]] inline DrawnChild DrawnNow(const DxUi::Control& child)
{
    DxUi::RenderEffectsAccess::Sample sample{};
    if (! DxUi::PaintExtentAccess::LayoutGlideSample(child, sample))
        return {};
    return DrawnChild{true, sample.opacity, sample.matrix._31, sample.matrix._32, sample.matrix._11};
}
// Whether every child but the last (the one a test added) is drawn at its layout.
template <typename View> [[nodiscard]] bool OthersInPlace(const View& view)
{
    for (size_t child = 0u; child + 1u < view.children.size(); ++child)
        if (DrawnNow(*view.children[child]).glides)
            return false;
    return true;
}

constexpr uint32_t kAmber = 0xFFE0C020u;

// The change of these tests: a child is added at the panel's end and the first one grows, so the ones between move.
inline void AddAndGrow(StackView& view)
{
    DxUi::Control* const added = view.stack->AddChild<DxUi::ColorSwatch>(kAmber);
    view.stack->SetChildExtent(added, 40.0f);
    view.children.push_back(added);
    view.Grow();
}
inline void AddAndGrow(FlexRig& rig)
{
    DxUi::Control* const added = rig.flex->AddChild<DxUi::ColorSwatch>(kAmber);
    Hr(rig.flex->SetChildOptions(added, FlexFixed(40.0f, 40.0f)), "W5.14 flex child options");
    rig.children.push_back(added);
    rig.Widen(60.0f);
}
inline void AddAndGrow(FormRig& rig)
{
    DxUi::FormField* const added = rig.form->AddField(L"added", L"Added");
    Check(added != nullptr && added->AddEditor<DxUi::TextField>(L"") != nullptr, "W5.14 form field with an editor");
    Hr(added->SetEditorPreferredSize(D2D1::SizeF(180.0f, 32.0f)), "W5.14 form editor size");
    rig.children.push_back(added);
    rig.Grow();
}

// ---- 35. A child added fades in at its place; the others are at theirs from the first frame --------------------------------------
// "The others in place" is a guard: they were already before the fade was kept.
template <typename View> void AddUnderReduce(const char* kind, View& view, std::vector<std::string>& failures)
{
    SetMotionForm(view, DxUi::MotionMode::Reduce);
    view.Frame();
    view.Settle();
    AddAndGrow(view);
    view.Frame();
    const DxUi::Control& added = *view.children.back();
    const DrawnChild first     = DrawnNow(added);
    const bool asked           = view.TickRequested();
    bool others                = OthersInPlace(view);
    bool inPlace               = first.InPlace();
    bool steppedDown           = false;
    float last                 = first.opacity;
    float middle               = 0.0f;
    size_t frames              = 0u;
    for (; frames < 300u && view.TickRequested(); ++frames)
    {
        view.Advance(16u);
        const DrawnChild now = DrawnNow(added);
        others               = others && OthersInPlace(view);
        inPlace              = inPlace && now.InPlace();
        steppedDown          = steppedDown || now.opacity < last;
        last                 = now.opacity;
        if (now.opacity > 0.2f && now.opacity < 0.8f)
            middle = now.opacity;
    }
    const DrawnChild settled = DrawnNow(added);
    size_t askedAfter        = 0u;
    for (size_t frame = 0u; frame < 5u; ++frame)
    {
        view.Advance(16u);
        askedAfter += view.TickRequested() ? 1u : 0u;
    }
    std::cout << "W5.14 test 35 (" << kind << "): first frame opacity " << first.opacity << ", tick asked " << asked << "; opacity " << middle
              << " on the way; in place and at its size " << inPlace << ", the others in place " << others << "; settled after " << frames
              << " frames, ticks asked after it " << askedAfter << "\n";
    if (! first.glides || first.opacity > 0.01f || ! asked)
        failures.push_back(std::format("{}: the added child does not start transparent", kind));
    if (middle == 0.0f || steppedDown)
        failures.push_back(std::format("{}: the added child does not fade in", kind));
    if (! inPlace || ! others)
        failures.push_back(std::format("{}: a place or a size moves", kind));
    // curve.fade lasts 140 ms: nine frames of 16 ms, and one more where the first tick comes at the change's own instant.
    if (settled.glides || frames > 11u || askedAfter != 0u)
        failures.push_back(std::format("{}: frames are asked after the fade landed", kind));
}
inline void TestReduceAddedChildFadesInPlace(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    {
        StackView view(gpu, true);
        AddUnderReduce("StackPanel", view, failures);
    }
    {
        FlexRig rig(gpu, true, 280.0f);
        AddUnderReduce("FlexPanel", rig, failures);
    }
    {
        FormRig rig(gpu, true, 1u, 2u);
        AddUnderReduce("FormPanel", rig, failures);
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 35: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 35: under Reduce an added child fades in at its place and size, and nothing else moves");
}

// ---- 36. The picture, the hit test and UI Automation half way through the fade ---------------------------------------------------
// Half way, every sample pixel of the added child's settled look, its edges included, is mixed with the background by the fade's
// opacity: a child drawn at another size or place would leave its edges bare. It is found at its final place from the change on.
inline void TestReduceAddedChildIsDrawnAndFoundInPlace(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    SetMotionForm(view, DxUi::MotionMode::Reduce);
    view.Frame();
    AccessibilityBuildCost::Client client(view.view, 0x5C2B04u, view.width, view.height);
    static_cast<void>(client.Publish());
    AddAndGrow(view);
    view.Frame();
    DxUi::Control& added    = *view.children.back();
    const D2D1_RECT_F place = added.GetBounds();
    const float centre      = (place.top + place.bottom) * 0.5f;
    size_t found            = 0u;
    const auto find         = [&]
    {
        static_cast<void>(client.Publish());
        wil::com_ptr_nothrow<IRawElementProviderFragment> hit;
        Hr(client.Provider()->ElementProviderFromPoint(120.0, centre, hit.put()), "W5.14 test 36: UIA element from point");
        UiaRect bounds{};
        if (hit)
            Hr(hit->get_BoundingRectangle(&bounds), "W5.14 test 36: UIA bounding rectangle");
        const bool uia = hit && std::fabs(bounds.left - static_cast<double>(place.left)) <= 0.5 &&
                         std::fabs(bounds.width - static_cast<double>(place.right - place.left)) <= 0.5 &&
                         std::fabs(bounds.top - static_cast<double>(place.top)) <= 0.5 &&
                         std::fabs(bounds.height - static_cast<double>(place.bottom - place.top)) <= 0.5;
        found += uia && view.view.Controls().DebugHitTestControl(D2D1::Point2F(120.0f, centre)) == &added ? 1u : 0u;
    };
    find();
    for (size_t frame = 0u; frame < 11u && DrawnNow(added).opacity < 0.3f; ++frame)
        view.Advance(16u);
    find();
    const float opacity                = DrawnNow(added).opacity;
    const std::vector<uint8_t> halfWay = view.Pixels();
    view.Settle();
    const std::vector<uint8_t> settled = view.Pixels();
    const uint32_t background          = view.PixelAt(settled, 300.0f, 300.0f);
    size_t samples = 0u, mixed = 0u;
    for (float y = place.top + 0.5f; y < place.bottom; y += 1.0f)
        for (float x = place.left + 0.5f; x < place.right; x += 1.0f)
        {
            const uint32_t end = view.PixelAt(settled, x, y);
            if (Near(end, background))
                continue;
            ++samples;
            const uint32_t now = view.PixelAt(halfWay, x, y);
            bool close         = true;
            for (const uint32_t shift : {0u, 8u, 16u})
            {
                const auto from     = static_cast<float>((background >> shift) & 0xFFu);
                const auto to       = static_cast<float>((end >> shift) & 0xFFu);
                const auto measured = static_cast<float>((now >> shift) & 0xFFu);
                close               = close && std::fabs(measured - (from + (to - from) * opacity)) <= 3.0f;
            }
            mixed += close ? 1u : 0u;
        }
    std::cout << "W5.14 test 36: at opacity " << opacity << ", " << mixed << " of " << samples
              << " sample pixels are the settled ones at that opacity; found at its place " << found << " of 2 times\n";
    Check(opacity >= 0.3f && opacity < 0.95f && samples > 1000u && mixed == samples, "W5.14 test 36: half way the added child is drawn at its place and size");
    Check(found == 2u, "W5.14 test 36: the added child is hit and found by UI Automation at its final place during the fade");
}

// ---- 37. A child taken out is gone at once ---------------------------------------------------------------------------------------
// The whole test is a guard: a removal landed at once already before the fade was kept.
template <typename View> void RemoveUnderReduce(const char* kind, View& view, DxUi::Panel& panel, std::vector<std::string>& failures)
{
    SetMotionForm(view, DxUi::MotionMode::Reduce);
    view.Frame();
    view.Settle();
    TakeOut(panel, view.children[0]).reset();
    const uint64_t bytes = PictureBytes(panel);
    view.children.erase(view.children.begin());
    if constexpr (requires { view.Layout(); })
        view.Layout();
    else
        view.stack->ApplyLayout();
    const bool asked  = view.TickRequested();
    const bool glides = AnyChildGlides(panel);
    view.Frame();
    const std::vector<uint8_t> next = view.Pixels();
    for (size_t frame = 0u; frame < 12u; ++frame)
        view.Advance(16u);
    const bool same = next == view.Pixels();
    std::cout << "W5.14 test 37 (" << kind << "): picture " << bytes << " bytes, tick asked " << asked << ", a child glides " << glides
              << "; the frame of the change " << (same ? "is" : "is NOT") << " the settled frame\n";
    if (bytes != 0u || asked || glides || ! same)
        failures.push_back(std::format("{}: a removal does not land at once", kind));
}
inline void TestReduceRemovedChildIsGoneAtOnce(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    {
        StackView view(gpu, true);
        RemoveUnderReduce("StackPanel", view, *view.stack, failures);
    }
    {
        FlexRig rig(gpu, true);
        RemoveUnderReduce("FlexPanel", rig, *rig.flex, failures);
    }
    {
        FormRig rig(gpu, true);
        RemoveUnderReduce("FormPanel", rig, *rig.form, failures);
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 37: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 37: under Reduce a child taken out is gone in the frame of the change, with no picture and no frame asked");
}

// ---- 38. The theme turns in mid-motion --------------------------------------------------------------------------------------------
inline void TestReduceThemeTurnsInMidMotion(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto require = [&failures](bool ok, const char* what)
    {
        if (! ok)
            failures.emplace_back(what);
    };
    // A child added, one grown and one taken out under `from`, three frames in.
    const auto start = [](StackView& view, DxUi::MotionMode from)
    {
        SetMotionForm(view, from);
        view.Frame();
        view.Settle();
        TakeOut(*view.stack, view.children[2]).reset();
        view.children.pop_back();
        AddAndGrow(view);
        view.Frame();
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
    };
    const auto report = [](const char* what, const DrawnChild& before, const DrawnChild& after, const StackView& view)
    {
        std::cout << "W5.14 test 38 (" << what << "): the added child's opacity " << before.opacity << " then " << after.opacity << ", scale " << before.scale
                  << " then " << after.scale << "; the others in place " << OthersInPlace(view) << ", pictures " << PictureBytes(*view.stack)
                  << " bytes, tick asked " << view.TickRequested() << "\n";
    };
    {
        StackView view(gpu, true);
        start(view, DxUi::MotionMode::Full);
        const DxUi::Control& added = *view.children.back();
        const DrawnChild before    = DrawnNow(added);
        require(before.scale < 1.0f && ! OthersInPlace(view) && PictureBytes(*view.stack) != 0u, "Full to Reduce: nothing was in motion before the turn");
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        const DrawnChild after = DrawnNow(added);
        report("Full to Reduce", before, after, view);
        require(OthersInPlace(view) && after.InPlace(), "Full to Reduce: a place or a size still moves a tick after the turn");
        require(PictureBytes(*view.stack) == 0u, "Full to Reduce: the removed child's picture stays");
        require(after.glides && after.opacity > before.opacity && after.opacity < 1.0f, "Full to Reduce: the fade in flight does not go on");
        bool inPlace        = true;
        const size_t frames = [&]
        {
            size_t count = 0u;
            for (; count < 300u && view.TickRequested(); ++count)
            {
                view.Advance(16u);
                inPlace = inPlace && DrawnNow(added).InPlace() && OthersInPlace(view);
            }
            return count;
        }();
        require(inPlace && frames <= 8u, "Full to Reduce: the glide goes on after the fade's end");
    }
    {
        // The picture made under Full, the turn before the pass that would fade it out. A guard: it landed before the fade was kept.
        StackView view(gpu, true);
        TakeOut(*view.stack, view.children[0]).reset();
        const uint64_t made = PictureBytes(*view.stack);
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.stack->ApplyLayout();
        const uint64_t held = PictureBytes(*view.stack);
        std::cout << "W5.14 test 38 (Full to Reduce between a removal and its pass): picture " << made << " then " << held << " bytes, tick asked "
                  << view.TickRequested() << "\n";
        require(made != 0u && held == 0u && ! AnyChildGlides(*view.stack), "Full to Reduce between a removal and its pass: the removal does not land");
    }
    {
        StackView view(gpu, true);
        start(view, DxUi::MotionMode::Reduce);
        const DxUi::Control& added = *view.children.back();
        const DrawnChild before    = DrawnNow(added);
        SetMotionForm(view, DxUi::MotionMode::Remove);
        view.Advance(16u);
        const DrawnChild after = DrawnNow(added);
        report("Reduce to Remove", before, after, view);
        require(before.glides && ! after.glides && OthersInPlace(view) && ! view.TickRequested(), "Reduce to Remove: the fade does not land at the next tick");
    }
    {
        StackView view(gpu, true);
        start(view, DxUi::MotionMode::Reduce);
        const DxUi::Control& added = *view.children.back();
        const DrawnChild before    = DrawnNow(added);
        SetMotionForm(view, DxUi::MotionMode::Full);
        view.Advance(16u);
        const DrawnChild after = DrawnNow(added);
        report("Reduce to Full", before, after, view);
        require(before.glides && after.glides && after.opacity > before.opacity && after.InPlace() && OthersInPlace(view),
                "Reduce to Full: the fade in flight changes or something starts to move");
        // A change under Full while that fade is in flight: the child goes on fading at its size, and the others glide.
        view.Grow(100.0f);
        const DrawnChild second = DrawnNow(added);
        std::cout << "W5.14 test 38 (Reduce to Full, a second change): the added child's opacity " << second.opacity << ", scale " << second.scale
                  << "; the others in place " << OthersInPlace(view) << "\n";
        require(second.scale == 1.0f && second.opacity == after.opacity && ! OthersInPlace(view), "Reduce to Full: a size jumps at the next change");
        view.Settle();
    }
    {
        // A guard: nothing started before the fade was kept.
        StackView view(gpu, true);
        start(view, DxUi::MotionMode::Remove);
        const DrawnChild before = DrawnNow(*view.children.back());
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Advance(16u);
        const DrawnChild after = DrawnNow(*view.children.back());
        report("Remove to Reduce", before, after, view);
        require(! before.glides && ! after.glides && OthersInPlace(view) && ! view.TickRequested(), "Remove to Reduce: something starts");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 38: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 38: a turn of the theme lands what the new form lands at the next tick and lets the rest go on");
}

// ---- 39. Everything that lands a glide lands the fade ------------------------------------------------------------------------------
// Where the cause takes the panel off the screen its next frame shows nothing of a fade that would go on: there the glide's block is
// read (released with the fade), and a panel hidden is shown again before the fade's end. A replaced root destroys the panel.
inline void TestReduceFadeLandsWithItsPanel(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    std::vector<GlideCause> causes = GlideCauses<DxUi::StackPanel>();
    std::erase_if(causes, [](const GlideCause& cause) { return ! cause.lands; });
    std::unique_ptr<DxUi::Control> taken;
    causes.push_back({"out of its host",
                      [&taken](DxUi::EmbeddedHost& view, DxUi::Panel& panel, uint64_t&)
    { taken = TakeOut(*static_cast<DxUi::Panel*>(view.Controls().GetRoot()), &panel); }});
    causes.push_back(
        {"flow direction changed", [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { panel.SetFlowDirection(DxUi::FlowDirection::RightToLeft); }});
    causes.push_back({"DPI changed", [](DxUi::EmbeddedHost&, DxUi::Panel&, uint64_t&) {}});
    for (const GlideCause& cause : causes)
    {
        StackView view(gpu, true);
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Frame();
        view.Settle();
        AddAndGrow(view);
        view.Frame();
        for (size_t frame = 0u; frame < 3u; ++frame)
            view.Advance(16u);
        const DrawnChild before           = DrawnNow(*view.children.back());
        const std::weak_ptr<int> lifetime = DxUi::GetControlLifetimeToken(*view.stack);
        cause.run(view.view, *view.stack, view.clockMs);
        const std::string_view what = cause.what;
        const bool hidden           = what == "hidden" || what == "an ancestor hidden";
        const bool destroyed        = what == "the root replaced";
        bool landed                 = lifetime.expired() == destroyed;
        if (hidden || what == "out of its host")
            landed = landed && DxUi::PaintExtentAccess::LayoutGlideBytes(*view.stack) == 0u;
        const bool scale = what == "DPI changed";
        if (scale)
        {
            view.dpi    = 120.0f;
            view.width  = 400u;
            view.height = 400u;
        }
        // The new DPI comes with the frame itself (Prepare), so nothing has to ask for that frame.
        const bool asked  = view.view.NeedsPreparation();
        const bool served = asked || scale;
        view.Frame();
        if (! hidden && ! destroyed && what != "out of its host")
            landed = landed && ! AnyChildGlides(*view.stack);
        const std::vector<uint8_t> next = view.Pixels();
        view.Advance(16u);
        const bool again = view.TickRequested();
        view.view.MarkDirty();
        view.Frame();
        const bool same = next == view.Pixels();
        if (hidden)
        {
            view.stack->SetVisible(true);
            view.view.Controls().GetRoot()->SetVisible(true);
            landed = landed && ! AnyChildGlides(*view.stack);
            view.Frame();
            const std::vector<uint8_t> shown = view.Pixels();
            view.clockMs += 500u;
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            view.view.MarkDirty();
            view.Frame();
            landed = landed && shown == view.Pixels();
        }
        std::cout << "W5.14 test 39 (" << cause.what << "): opacity at the cause " << before.opacity << ", the fade landed " << landed << ", a frame asked "
                  << asked << ", it " << (same ? "is" : "is NOT") << " the settled whole frame; a tick asked a frame later " << again << "\n";
        if (! before.glides || ! (before.opacity < 1.0f) || ! landed || ! served || ! same || again)
            failures.push_back(std::format("{}: the fade does not land at once", cause.what));
        taken.reset();
    }
    {
        // A view that is hidden holds no picture to land here: the fade follows the clock and is over when the view shows again.
        StackView view(gpu, true);
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Frame();
        view.Settle();
        AddAndGrow(view);
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        const bool fading = DrawnNow(*view.children.back()).glides;
        view.view.SetVisible(false);
        view.clockMs += 500u;
        view.view.SetVisible(true);
        view.Advance(16u);
        const DrawnChild shown = DrawnNow(*view.children.back());
        std::cout << "W5.14 test 39 (the view hidden for 500 ms): fading before " << fading << ", after " << shown.glides << ", a tick asked "
                  << view.TickRequested() << "\n";
        if (! fading || shown.glides || view.TickRequested())
            failures.push_back("the view hidden: the fade is not over when it shows again");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 39: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 39: what lands a glide lands an added child's fade under Reduce, and its next frame shows it");
}

// ---- 40. Region frames equal whole frames -------------------------------------------------------------------------------------------
// The fade under Reduce, and a glide with a picture under Full that turns to Reduce at its fifth frame.
inline void TestReduceRegionFramesMatchWholeFrames(GraphicsFixture& gpu)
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
    for (const float dpi : {96.0f, 120.0f})
        for (const bool turns : {false, true})
        {
            StackView regions(gpu, true, dpi);
            std::optional<StackView> full;
            whole([&] { full.emplace(gpu, true, dpi); });
            const auto change = [turns](StackView& view)
            {
                if (turns)
                {
                    TakeOut(*view.stack, view.children[2]).reset();
                    view.children.pop_back();
                }
                else
                {
                    SetMotionForm(view, DxUi::MotionMode::Reduce);
                    view.Frame();
                }
                AddAndGrow(view);
                view.Frame();
            };
            change(regions);
            whole([&] { change(*full); });
            size_t frames = 0u, differing = 0u, fading = 0u;
            for (; frames < 200u; ++frames)
            {
                const bool moving = regions.TickRequested();
                if (turns && frames == 4u)
                {
                    SetMotionForm(regions, DxUi::MotionMode::Reduce);
                    whole([&] { SetMotionForm(*full, DxUi::MotionMode::Reduce); });
                }
                regions.Advance(16u);
                whole([&] { full->Advance(16u); });
                fading += DrawnNow(*regions.children.back()).glides ? 1u : 0u;
                if (regions.Pixels() != full->Pixels())
                {
                    ++differing;
                    failures.push_back(std::format("{} DPI, turn {}, frame {}: the region frame differs from the whole frame", dpi, turns, frames));
                }
                if (! moving && ! regions.TickRequested())
                    break;
            }
            std::cout << "W5.14 test 40 (" << dpi << " DPI, turn " << turns << "): " << frames << " frames compared, " << fading << " of the fade, "
                      << differing << " differ\n";
            if (fading < 5u)
                failures.push_back(std::format("{} DPI, turn {}: no fade was compared", dpi, turns));
        }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 40: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 40: under Reduce region frames equal whole frames, during the fade and across a turn");
}

// ---- 41. No frame of the fade allocates -----------------------------------------------------------------------------------------------
// The added child has a colour the view already drew: a new one makes the host's two brushes for it at the child's first paint, the
// second frame (a transparent child is not painted), whatever fades it.
inline void TestReduceFadeAllocatesNothingPerFrame(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    SetMotionForm(view, DxUi::MotionMode::Reduce);
    view.Frame();
    view.Settle();
    DxUi::Control* const added = view.stack->AddChild<DxUi::ColorSwatch>(kBlue);
    view.stack->SetChildExtent(added, 40.0f);
    view.children.push_back(added);
    view.Grow();
    view.Frame();
    size_t frames = 0u, frameAllocations = 0u;
    while (view.TickRequested() && frames < 300u)
    {
        TreeDataPathTests::AllocationStacks stacks;
        const bool counting                   = std::exchange(countAllocations, true);
        const bool wasLive                    = std::exchange(countLiveBytes, true);
        const auto wasObserver                = std::exchange(liveBlockObserver, &TreeDataPathTests::CaptureAllocationStack);
        TreeDataPathTests::g_allocationStacks = &stacks;
        const size_t before                   = allocations;
        view.Advance(16u);
        const size_t made                     = allocations - before;
        TreeDataPathTests::g_allocationStacks = nullptr;
        liveBlockObserver                     = wasObserver;
        countLiveBytes                        = wasLive;
        countAllocations                      = counting;
        if (made != 0u)
            static_cast<void>(TreeDataPathTests::PrintAllocationStacks(stacks));
        frameAllocations += made;
        ++frames;
    }
    std::cout << "W5.14 test 41: " << frames << " frames of the fade, " << frameAllocations << " allocations\n";
    Check(frames > 5u && frameAllocations == 0u, "W5.14 test 41: no frame of the fade under Reduce allocates");
}

// ---- 42. The application retires the panel inside a repaint request of the fade ---------------------------------------------------
// Test 33 under Reduce: what it proves is seen under the sanitizer.
inline void TestReduceFadeLetsTheApplicationRetireThePanel(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    const auto make = [&gpu](DxUi::EmbeddedCallbacks callbacks) { return std::make_unique<StackView>(gpu, true, 96.0f, false, StackView::Scene{}, callbacks); };
    const auto start = [](StackView& view)
    {
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Frame();
        view.Settle();
        AddAndGrow(view);
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
    };
    for (const GlideCause& cause : GlideCauses<DxUi::StackPanel>())
        RetirePanelAt("StackPanel under Reduce", cause, make, start, failures);
    const auto pass = [](DxUi::EmbeddedHost&, DxUi::Panel& panel, uint64_t&) { static_cast<DxUi::StackPanel&>(panel).ApplyLayout(); };
    RetirePanelAt("StackPanel under Reduce", GlideCause{"a pass during the fade", pass, false}, make, start, failures);
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 42: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 42: the application retires the panel inside any request of the fade and the view goes on");
}

// ---- 43. The frames painted after the turn to Reduce and before any tick ------------------------------------------------------------
// An application that calls SetTheme and prepares before its next AdvanceAnimation. Three frames into a glide with a child taken out,
// one moved and one added, the first frame after the turn and every one until the next tick draw the settled frame, with the added
// child at its fade's opacity over the background; the panel's extent is the settled one, and a frame of a region equals a whole frame.
inline void StartMixedGlide(StackView& view)
{
    TakeOut(*view.stack, view.children[2]).reset();
    view.children.pop_back();
    AddAndGrow(view);
    view.Frame();
    for (size_t frame = 0u; frame < 3u; ++frame)
        view.Advance(16u);
}
// How many pixels of `now` are not those of `settled`, the ones of `fading` (DIP) mixed with `background` at `opacity`.
[[nodiscard]] inline size_t PixelsOffTheSettledLook(
    const StackView& view, const std::vector<uint8_t>& now, const std::vector<uint8_t>& settled, const D2D1_RECT_F& fading, uint32_t background, float opacity)
{
    const float scale = view.dpi / 96.0f;
    size_t off        = 0u;
    for (UINT y = 0u; y < view.height; ++y)
        for (UINT x = 0u; x < view.width; ++x)
        {
            const float xDip        = (static_cast<float>(x) + 0.5f) / scale;
            const float yDip        = (static_cast<float>(y) + 0.5f) / scale;
            const bool mixed        = xDip > fading.left - 1.0f && xDip < fading.right + 1.0f && yDip > fading.top - 1.0f && yDip < fading.bottom + 1.0f;
            const uint32_t end      = view.PixelAt(settled, xDip, yDip);
            const uint32_t measured = view.PixelAt(now, xDip, yDip);
            bool close              = mixed || measured == end;
            for (const uint32_t shift : {0u, 8u, 16u})
            {
                const auto from = static_cast<float>((background >> shift) & 0xFFu);
                const auto to   = static_cast<float>((end >> shift) & 0xFFu);
                const auto is   = static_cast<float>((measured >> shift) & 0xFFu);
                close           = close && (! mixed || std::fabs(is - (from + (to - from) * opacity)) <= 3.0f);
            }
            off += close ? 0u : 1u;
        }
    return off;
}
inline void TestReduceTurnPaintsTheLayoutBeforeAnyTick(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 120.0f})
    {
        StackView view(gpu, true, dpi, false, StackView::Scene{.backdrop = true});
        // Beside the added child's place, under the gap the moved child is drawn over in mid-glide.
        view.backdrop->SetBounds(D2D1::RectF(100.0f, 90.0f, 140.0f, 130.0f));
        StartMixedGlide(view);
        const DxUi::Control& added = *view.children.back();
        const D2D1_RECT_F place    = added.GetBounds();
        const DrawnChild before    = DrawnNow(added);
        const bool gliding         = before.scale < 1.0f && before.opacity < 1.0f && ! OthersInPlace(view) && PictureBytes(*view.stack) != 0u;
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Frame();
        const std::vector<uint8_t> first = view.Pixels();
        const DrawnChild after           = DrawnNow(added);
        const bool inPlace               = after.InPlace() && OthersInPlace(view);
        D2D1_RECT_F extent{};
        const bool bounded = DxUi::PaintExtentAccess::Extent(view.view.Controls(), *view.stack, extent);
        view.view.MarkDirty();
        view.Frame();
        const std::vector<uint8_t> second = view.Pixels();
        // Only the backdrop's place is invalid, still with no tick.
        view.backdrop->SetSwatchValue(0xFF20E0E0u);
        view.Frame();
        const std::vector<uint8_t> region = view.Pixels();
        view.view.MarkDirty();
        view.Frame();
        const bool regionIsWhole = region == view.Pixels() && region != second;
        view.backdrop->SetSwatchValue(0xFF808080u);
        view.Settle();
        view.view.MarkDirty();
        view.Frame();
        const std::vector<uint8_t> settled = view.Pixels();
        D2D1_RECT_F settledExtent{};
        const bool settledBounded = DxUi::PaintExtentAccess::Extent(view.view.Controls(), *view.stack, settledExtent);
        const bool extentAgrees   = bounded && settledBounded && extent.left == settledExtent.left && extent.top == settledExtent.top &&
                                    extent.right == settledExtent.right && extent.bottom == settledExtent.bottom;
        const uint32_t background = view.PixelAt(settled, 300.0f, 300.0f);
        const size_t firstOff     = PixelsOffTheSettledLook(view, first, settled, place, background, before.opacity);
        const size_t secondOff    = PixelsOffTheSettledLook(view, second, settled, place, background, before.opacity);
        std::cout << "W5.14 test 43 (" << dpi << " DPI): gliding before the turn " << gliding << ", opacity " << before.opacity << " then " << after.opacity
                  << "; pixels off the settled look " << firstOff << " in the first frame, " << secondOff << " in the second; every child in place " << inPlace
                  << ", the extent is the settled one " << extentAgrees << " (bottom " << extent.bottom << ", " << settledExtent.bottom
                  << "); a region frame is the whole frame " << regionIsWhole << "\n";
        if (! gliding)
            failures.push_back(std::format("{} DPI: nothing was in motion before the turn", dpi));
        if (firstOff != 0u || secondOff != 0u)
            failures.push_back(std::format("{} DPI: a frame before the next tick draws the old glide", dpi));
        if (! inPlace || ! after.glides || after.opacity != before.opacity)
            failures.push_back(std::format("{} DPI: a child is off its place or size, or its fade changed", dpi));
        if (! extentAgrees)
            failures.push_back(std::format("{} DPI: the panel's extent is not what is drawn", dpi));
        // A guard: the library drew the old glide in both frames before.
        if (! regionIsWhole)
            failures.push_back(std::format("{} DPI: the region frame differs from the whole frame", dpi));
    }
    {
        // The extent where the glide draws outside the panel: the red child shrinks from 240 DIP, so the two after it come up from below
        // the panel's bottom, where its extent reaches until the turn.
        StackView view(gpu, true);
        view.Grow(240.0f);
        view.Frame();
        view.Settle();
        view.Grow(80.0f);
        view.Frame();
        view.Advance(16u);
        const auto bottom = [&view]
        {
            D2D1_RECT_F extent{};
            Check(DxUi::PaintExtentAccess::Extent(view.view.Controls(), *view.stack, extent), "W5.14 test 43: the panel's extent is bounded");
            return extent.bottom;
        };
        const float before = bottom();
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Frame();
        const float after = bottom();
        SetMotionForm(view, DxUi::MotionMode::Full);
        view.Frame();
        const float back = bottom();
        SetMotionForm(view, DxUi::MotionMode::Reduce);
        view.Settle();
        const float settled = bottom();
        std::cout << "W5.14 test 43 (a glide from outside the panel): the extent's bottom " << before << " in the glide, " << after
                  << " in the frame after the turn, " << back << " turned back to full motion, " << settled << " settled\n";
        if (! (before > settled) || after != settled || back != before)
            failures.push_back("the panel's extent does not follow what the frame after a turn draws");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.14 test 43: " << failure << '\n';
    Check(failures.empty(), "W5.14 test 43: from the first frame after the turn to Reduce every child is drawn at its layout, with only its fade");
}

// ---- 44. A second change in mid-glide after the turn, with no tick between --------------------------------------------------------
// The moved child has a velocity and the added one a fade: the change under Reduce puts both at their new layout, the fade goes on from
// its opacity, and frames are asked until it lands. A guard: a change landed what moves before the frames of test 43 did.
inline void TestReduceChangeAfterTheTurnLandsWithNoTickBetween(GraphicsFixture& gpu)
{
    StackView view(gpu, true);
    StartMixedGlide(view);
    const DxUi::Control& added = *view.children.back();
    const DrawnChild before    = DrawnNow(added);
    float dy = 0.0f, velocity = 0.0f;
    const bool moving = DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[1], dy, velocity) && dy != 0.0f && velocity != 0.0f;
    SetMotionForm(view, DxUi::MotionMode::Reduce);
    view.Grow(100.0f);
    const DrawnChild after = DrawnNow(added);
    float dyAfter = 0.0f, velocityAfter = 0.0f;
    static_cast<void>(DxUi::PaintExtentAccess::LayoutGlideMotion(*view.children[1], dyAfter, velocityAfter));
    bool inPlace         = OthersInPlace(view) && after.InPlace();
    const uint64_t bytes = PictureBytes(*view.stack);
    view.Frame();
    size_t frames = 0u;
    for (; frames < 300u && view.TickRequested(); ++frames)
    {
        view.Advance(16u);
        inPlace = inPlace && OthersInPlace(view) && DrawnNow(added).InPlace();
    }
    std::cout << "W5.14 test 44: the moved child " << dy << " DIP off at " << velocity << " DIP/s, then " << dyAfter << " at " << velocityAfter
              << "; the added child's opacity " << before.opacity << " then " << after.opacity << "; in place " << inPlace << ", pictures " << bytes
              << " bytes, settled after " << frames << " frames\n";
    Check(moving && before.scale < 1.0f, "W5.14 test 44: a child moves and one grows before the turn");
    Check(inPlace && dyAfter == 0.0f && velocityAfter == 0.0f && bytes == 0u, "W5.14 test 44: the change puts every child at its layout");
    Check(after.glides && after.opacity == before.opacity && frames != 0u && frames <= 8u, "W5.14 test 44: the fade goes on and lands at its own end");
}

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestStackGlideOffByDefault", &TestStackGlideOffByDefault},
    {L"TestStackGlideMovesFromTheDrawnPlace", &TestStackGlideMovesFromTheDrawnPlace},
    {L"TestStackGlideHitsAndUiaUseTheFinalLayout", &TestStackGlideHitsAndUiaUseTheFinalLayout},
    {L"TestStackGlideLaysOutNothingAndAllocatesNothing", &TestStackGlideLaysOutNothingAndAllocatesNothing},
    {L"TestStackGlideRetargetKeepsPlaceAndVelocity", &TestStackGlideRetargetKeepsPlaceAndVelocity},
    {L"TestStackGlideAppearsAndRemoves", &TestStackGlideAppearsAndRemoves},
    {L"TestStackGlideNeverAnimatesAndLands", &TestStackGlideNeverAnimatesAndLands},
    {L"TestStackGlideRegionFramesMatchWholeFrames", &TestStackGlideRegionFramesMatchWholeFrames},
    {L"TestStackGlideCrispAtFractionalDpi", &TestStackGlideCrispAtFractionalDpi},
    {L"TestStackGlideReusedAddressAppears", &TestStackGlideReusedAddressAppears},
    {L"TestStackGlideKeepsTheChildsOwnEffects", &TestStackGlideKeepsTheChildsOwnEffects},
    {L"TestStackGlideCrispOnAHorizontalMove", &TestStackGlideCrispOnAHorizontalMove},
    {L"TestFlexGlideOffByDefault", &TestFlexGlideOffByDefault},
    {L"TestFlexGlideRowMovesInX", &TestFlexGlideRowMovesInX},
    {L"TestFlexGlideWrapMovesInXAndY", &TestFlexGlideWrapMovesInXAndY},
    {L"TestFlexGlideNeverAnimatesAndLands", &TestFlexGlideNeverAnimatesAndLands},
    {L"TestFlexGlideFailedPassLeavesNoGlide", &TestFlexGlideFailedPassLeavesNoGlide},
    {L"TestFormGlideOffByDefault", &TestFormGlideOffByDefault},
    {L"TestFormGlideFieldsBelowMove", &TestFormGlideFieldsBelowMove},
    {L"TestFormGlideTwoColumns", &TestFormGlideTwoColumns},
    {L"TestFormGlideNeverAnimatesAndLands", &TestFormGlideNeverAnimatesAndLands},
    {L"TestFormGlideFailedPassLeavesNoGlide", &TestFormGlideFailedPassLeavesNoGlide},
    {L"TestStackRemovedChildFadesOut", &TestStackRemovedChildFadesOut},
    {L"TestStackRemovedChildWithoutPicture", &TestStackRemovedChildWithoutPicture},
    {L"TestStackRemovedChildPictureReleased", &TestStackRemovedChildPictureReleased},
    {L"TestStackRemovedChildDuringFade", &TestStackRemovedChildDuringFade},
    {L"TestStackRemovedChildAllocatesNothingPerFrame", &TestStackRemovedChildAllocatesNothingPerFrame},
    {L"TestFlexAndFormRemovedChildFadesOut", &TestFlexAndFormRemovedChildFadesOut},
    {L"TestStackRemovedChildRegionFramesMatchWholeFrames", &TestStackRemovedChildRegionFramesMatchWholeFrames},
    {L"TestStackGlideFrozenSeam", &TestStackGlideFrozenSeam},
    {L"TestStackRemovedChildPaintTakingFocusIsKept", &TestStackRemovedChildPaintTakingFocusIsKept},
    {L"TestStackRemovedChildrenAcrossADeviceChange", &TestStackRemovedChildrenAcrossADeviceChange},
    {L"TestPanelGlideLandingsLetTheApplicationRetireThePanel", &TestPanelGlideLandingsLetTheApplicationRetireThePanel},
    {L"TestPanelGlideLandingsRepaintTheirPlaces", &TestPanelGlideLandingsRepaintTheirPlaces},
    {L"TestReduceAddedChildFadesInPlace", &TestReduceAddedChildFadesInPlace},
    {L"TestReduceAddedChildIsDrawnAndFoundInPlace", &TestReduceAddedChildIsDrawnAndFoundInPlace},
    {L"TestReduceRemovedChildIsGoneAtOnce", &TestReduceRemovedChildIsGoneAtOnce},
    {L"TestReduceThemeTurnsInMidMotion", &TestReduceThemeTurnsInMidMotion},
    {L"TestReduceFadeLandsWithItsPanel", &TestReduceFadeLandsWithItsPanel},
    {L"TestReduceRegionFramesMatchWholeFrames", &TestReduceRegionFramesMatchWholeFrames},
    {L"TestReduceFadeAllocatesNothingPerFrame", &TestReduceFadeAllocatesNothingPerFrame},
    {L"TestReduceFadeLetsTheApplicationRetireThePanel", &TestReduceFadeLetsTheApplicationRetireThePanel},
    {L"TestReduceTurnPaintsTheLayoutBeforeAnyTick", &TestReduceTurnPaintsTheLayoutBeforeAnyTick},
    {L"TestReduceChangeAfterTheTurnLandsWithNoTickBetween", &TestReduceChangeAfterTheTurnLandsWithNoTickBetween},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-panel-glide <name|all>: returns 1 for an unknown name.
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
        std::wcerr << L"unknown panel glide test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace PanelGlideTests
