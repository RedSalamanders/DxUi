#pragma once
// The Expander control (plan item W5.15; Specs/UI/UI_ControlsAndLayout.md, "Expander") on the embedded host, WARP, the clock
// driven by the test. Included once from Embedded.Tests.Embedded.cpp after the panel glide tests; uses Check, Hr,
// StoppedTestClock, AnimationRequested, the allocation instrument and AccessibilityBuildCost::Client from there. The Embedded
// suite runs it, and alone with --test-expander <name|all>.
//
// The scene: a StackPanel (vertical, padding 0, gap 0) at (0, 0) to (320, 640) DIP, its layout transition on, holding an
// Expander (content 120 DIP: a Panel with a focusable swatch and an indeterminate progress bar) above ten swatches of 20 DIP.
// The application's changed callback gives the stack the Expander's new height and lays it out again (the StackPanel is laid
// out by its application). The toggles are driven by FX11's schedule (its four rates and step clock).
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace ExpanderTests
{
constexpr float kContentHeight = 120.0f;
constexpr size_t kSiblings     = 10u;
// The allocations of the one frame of a toggle that re-creates the chevron's end glyph's text layout (the gate, test 1).
constexpr size_t kGlyphFrameAllocations = 4u;

struct ExpanderView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::StackPanel* stack     = nullptr;
    DxUi::Expander* expander    = nullptr;
    DxUi::Panel* content        = nullptr;
    DxUi::ColorSwatch* swatch   = nullptr;
    DxUi::ProgressBar* progress = nullptr;
    std::vector<DxUi::Control*> siblings;
    uint64_t clockMs = 1'000'000u;
    UINT width       = 320u;
    UINT height      = 640u;
    size_t relayouts = 0u;

    explicit ExpanderView(GraphicsFixture& device, bool glide = true, bool reducedMotion = false, bool expanded = false) : gpu(device)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.15 graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.15 attach");
        SetReducedMotion(reducedMotion);
        auto root = std::make_unique<DxUi::StackPanel>();
        stack     = root.get();
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 640.0f));
        stack->SetLayoutTransitionEnabled(glide);
        expander = stack->AddChild<DxUi::Expander>(L"Advanced settings");
        expander->SetSummary(L"3 options");
        Hr(expander->SetContentHeight(kContentHeight), "W5.15 content height");
        content  = expander->SetContent<DxUi::Panel>();
        swatch   = content->AddChild<DxUi::ColorSwatch>(0xFF3080C0u);
        progress = content->AddChild<DxUi::ProgressBar>();
        swatch->SetFocusable(true);
        progress->SetIndeterminate(true);
        expander->SetExpanded(expanded);
        stack->SetChildExtent(expander, expander->GetLayoutHeight());
        for (size_t index = 0u; index < kSiblings; ++index)
        {
            auto* const sibling = stack->AddChild<DxUi::ColorSwatch>(0xFF30C040u);
            stack->SetChildExtent(sibling, 20.0f);
            siblings.push_back(sibling);
        }
        expander->SetOnExpandedChanged([this](bool)
        {
            ++relayouts;
            stack->SetChildExtent(expander, expander->GetLayoutHeight());
            stack->ApplyLayout();
        });
        view.Controls().SetRoot(std::move(root));
        stack->ApplyLayout();
        PlaceContentChildren();
        Frame();
        stack->ApplyLayout();
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs)); // the new root's discovery tick
        Settle();
    }
    ExpanderView(const ExpanderView&)            = delete;
    ExpanderView& operator=(const ExpanderView&) = delete;
    ExpanderView(ExpanderView&&)                 = delete;
    ExpanderView& operator=(ExpanderView&&)      = delete;
    ~ExpanderView()
    {
        view.Controls().SetRoot({});
    }

    // The content's children sit in the content's place (a Panel does not arrange its children).
    void PlaceContentChildren()
    {
        const D2D1_RECT_F place = content->GetBounds();
        swatch->SetBounds(D2D1::RectF(place.left + 12.0f, place.top + 8.0f, place.left + 112.0f, place.top + 48.0f));
        progress->SetBounds(D2D1::RectF(place.left + 12.0f, place.top + 64.0f, place.right - 12.0f, place.top + 72.0f));
    }
    void SetReducedMotion(bool reduced)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, 96.0f), "W5.15 prepare");
    }
    [[nodiscard]] bool TickRequested() const noexcept
    {
        return AnimationRequested(view.GetAnimationRequest());
    }
    // The clock moves to `nowMs`; a tick is delivered when one was asked; then a frame.
    void AdvanceTo(uint64_t nowMs)
    {
        clockMs = nowMs;
        if (TickRequested())
            static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    void Advance(uint64_t stepMs)
    {
        AdvanceTo(clockMs + stepMs);
    }
    size_t Settle()
    {
        size_t frames = 0u;
        for (; frames < 300u && TickRequested(); ++frames)
            Advance(16u);
        return frames;
    }
    [[nodiscard]] size_t GlidingSiblings() const
    {
        size_t gliding = 0u;
        for (const DxUi::Control* sibling : siblings)
        {
            DxUi::RenderEffectsAccess::Sample sample{};
            gliding += DxUi::PaintExtentAccess::LayoutGlideSample(*sibling, sample) ? 1u : 0u;
        }
        return gliding;
    }
};

// A motion probe installed for the test's scope.
struct ProbeScope
{
    DxUi::Detail::MotionProbe probe{};
    DxUi::Detail::MotionProbe* previous = nullptr;
    ProbeScope() : previous(DxUi::Detail::InstallMotionProbe(&probe))
    {
    }
    ProbeScope(const ProbeScope&)            = delete;
    ProbeScope& operator=(const ProbeScope&) = delete;
    ProbeScope(ProbeScope&&)                 = delete;
    ProbeScope& operator=(ProbeScope&&)      = delete;
    ~ProbeScope()
    {
        static_cast<void>(DxUi::Detail::InstallMotionProbe(previous));
    }
};

// Counts the paints of the content and everything in it.
struct ContentPaints
{
    const DxUi::Control* content = nullptr;
    size_t paints                = 0u;
    const DxUi::Control* header  = nullptr;
    size_t headerPaints          = 0u;
    static void Observe(const DxUi::Control& control, void* context) noexcept
    {
        auto& self = *static_cast<ContentPaints*>(context);
        self.headerPaints += &control == self.header ? 1u : 0u;
        for (const DxUi::Control* walk = &control; walk; walk = DxUi::ControlModelQueryAccess::LogicalParent(*walk))
        {
            if (walk == self.content)
            {
                ++self.paints;
                return;
            }
        }
    }
};

// ---- 1. The toggle gate over FX11's rates -----------------------------------------------------------------------------
// One toggle (expand, then collapse) at each of FX11's rates: the Expander starts one motion (the reveal), each of the ten
// siblings below glides; from the toggle to the landing no measure or arrange runs, no child's bounds change and no frame
// allocates; after the landing nothing ticks; a collapse that landed leaves the content hidden.
inline void TestExpanderToggleGateOnFx11(GraphicsFixture& gpu)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (const unsigned rate : Fx11::kRates)
    {
        ExpanderView view(gpu);
        // Warm: one expand and collapse first, so the content has painted once (its first paint builds its own resources).
        for (const bool warm : {true, false})
        {
            view.expander->SetExpanded(warm);
            view.Frame();
            view.Settle();
        }
        for (const bool expand : {true, false})
        {
            ProbeScope probe;
            const uint64_t toggleMs = view.clockMs;
            Check(view.expander->RequestExpanded(view.view.Controls(), expand), "W5.15 gate: the toggle is accepted");
            const size_t starts = probe.probe.CountFor(*view.expander);
            std::vector<D2D1_RECT_F> bounds;
            for (const DxUi::Control* sibling : view.siblings)
                bounds.push_back(sibling->GetBounds());
            bounds.push_back(view.content->GetBounds());
            view.Frame();
            const size_t gliding = view.GlidingSiblings();
            DxUi::Detail::LayoutWork layout{};
            size_t frames = 0u, frameAllocations = 0u, glyphAllocations = 0u, glyphFrames = 0u, boundsChanged = 0u, ticksAfter = 0u, frameTicksAfter = 0u;
            uint64_t landingInvalidations = 0u;
            bool landed                   = false;
            for (size_t step = 1u; step < 2'000u; ++step)
            {
                const DxUi::Detail::WorkCounterScope scope;
                const bool counting = std::exchange(countAllocations, true);
                const size_t before = allocations;
                const bool asked    = view.TickRequested();
                view.AdvanceTo(toggleMs + Fx11::FrameTimeMs(rate, step));
                const size_t made                      = allocations - before;
                countAllocations                       = counting;
                const DxUi::Detail::WorkCounters delta = scope.Delta();
                if (! landed)
                {
                    layout.arrangedChildren += delta.layout.arrangedChildren;
                    layout.intrinsicArrangements += delta.layout.intrinsicArrangements;
                    layout.measureCacheMisses += delta.layout.measureCacheMisses;
                    // The landing frame of a collapse hides the content, which invalidates the layout of the hidden content once (no
                    // measure runs): counted apart.
                    (view.TickRequested() ? layout.measureInvalidations : landingInvalidations) += delta.layout.measureInvalidations;
                    // The one frame that draws the chevron's end glyph again re-creates its text layout: the region paints of the
                    // previous toggle painted over its place without drawing it, so the host released it (W9.5). Counted apart, and
                    // only that: one text layout cache miss and at most kGlyphFrameAllocations allocations (4 in Debug and Release).
                    if (made != 0u && delta.text.textLayoutCacheMisses == 1u && made <= kGlyphFrameAllocations)
                    {
                        glyphAllocations += made;
                        ++glyphFrames;
                    }
                    else
                        frameAllocations += made;
                    ++frames;
                    for (size_t index = 0u; index < view.siblings.size(); ++index)
                    {
                        const D2D1_RECT_F now = view.siblings[index]->GetBounds();
                        boundsChanged += std::memcmp(&now, &bounds[index], sizeof(now)) != 0 ? 1u : 0u;
                    }
                    const D2D1_RECT_F place = view.content->GetBounds();
                    boundsChanged += std::memcmp(&place, &bounds.back(), sizeof(place)) != 0 ? 1u : 0u;
                    if (! view.TickRequested())
                        landed = true;
                    continue;
                }
                ticksAfter += asked ? 1u : 0u;
                frameTicksAfter += delta.frame.tickCalls;
                if (frames + 20u <= step)
                    break;
            }
            std::cout << "W5.15 gate: " << (expand ? "expand" : "collapse") << " at " << rate << " Hz: " << starts << " Expander start(s), " << gliding
                      << " of " << kSiblings << " siblings gliding, " << frames << " animated frames, layout arranged " << layout.arrangedChildren
                      << ", intrinsic " << layout.intrinsicArrangements << ", measure misses " << layout.measureCacheMisses << ", invalidations "
                      << layout.measureInvalidations << " (at the landing " << landingInvalidations << "), bounds changed " << boundsChanged << ", "
                      << frameAllocations << " allocations (" << glyphAllocations << " more in " << glyphFrames << " frame re-creating the chevron's glyph), "
                      << ticksAfter << " ticks asked and " << frameTicksAfter << " Tick calls over 20 frames after the landing; content visible "
                      << view.content->IsVisible() << "\n";
            Check(starts == 1u && gliding == kSiblings, "W5.15 gate: one toggle starts one motion per moved item (the reveal, ten glides)");
            Check(view.relayouts > 0u, "W5.15 gate: the application's callback laid the stack out");
            Check(landed && frames > 2u, "W5.15 gate: the toggle moves over frames and lands");
            Check(layout.arrangedChildren == 0u && layout.intrinsicArrangements == 0u && layout.measureCacheMisses == 0u && layout.measureInvalidations == 0u &&
                      boundsChanged == 0u,
                  "W5.15 gate: no measure or arrange runs and no bounds change during the motion");
            Check(frameAllocations == 0u && glyphFrames <= 1u,
                  "W5.15 gate: no frame of the motion allocates but the one that draws the chevron's end glyph again");
            Check(expand ? landingInvalidations == 0u : landingInvalidations <= 1u,
                  "W5.15 gate: the landing invalidates the hidden content's layout at most once for a collapse, never for an expand");
            Check(ticksAfter == 0u && frameTicksAfter == 0u, "W5.15 gate: nothing ticks after the landing");
            Check(view.content->IsVisible() == expand, "W5.15 gate: a collapse that landed hides the content, an expand shows it");
        }
    }
}

// ---- 2. Collapsed content costs nothing ---------------------------------------------------------------------------------
// A collapsed Expander whose content holds a looping progress bar that ticked while expanded (it has the host): over twenty
// frames the content is painted 0 times, nothing asks for a tick and no Tick runs; the content has no node in the UI
// Automation snapshot (the Expander's element has no child), and has one once expanded.
inline void TestExpanderCollapsedContentCostsNothing(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    // The application gives the collapsed section a slot of 200 DIP, so its content's place lies inside its bounds: only the
    // Expander keeps it from painting and ticking.
    view.stack->SetChildExtent(view.expander, 200.0f);
    view.stack->ApplyLayout();
    view.Frame();
    view.Settle();
    // Expanded first: the progress bar loops (it asks for ticks in every frame), then the section collapses and its hide lands.
    view.expander->SetExpanded(true);
    view.stack->SetChildExtent(view.expander, 200.0f);
    view.stack->ApplyLayout();
    view.PlaceContentChildren(); // the progress bar gets its place: an empty bar does not loop
    view.Frame();
    size_t expandedAsked = 0u;
    for (size_t frame = 0u; frame < 60u; ++frame)
    {
        view.Advance(16u);
        expandedAsked += view.TickRequested() && ! view.expander->DebugIsRevealMoving() ? 1u : 0u;
    }
    Check(DxUi::AssignAccess::Host(*view.progress) == &view.view.Controls() && expandedAsked > 0u, "W5.15 test 2: the expanded content's progress bar ticks");
    view.expander->SetExpanded(false);
    view.stack->SetChildExtent(view.expander, 200.0f);
    view.stack->ApplyLayout();
    view.Frame();
    view.Settle();
    ContentPaints paints{view.content, 0u, view.expander, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    size_t asked = 0u, tickCalls = 0u;
    for (size_t frame = 0u; frame < 20u; ++frame)
    {
        const DxUi::Detail::WorkCounterScope scope;
        asked += view.TickRequested() ? 1u : 0u;
        view.view.MarkDirty();
        view.Advance(16u);
        tickCalls += scope.Delta().frame.tickCalls;
    }
    const size_t collapsedPaints       = paints.paints;
    const size_t collapsedHeaderPaints = paints.headerPaints;
    AccessibilityBuildCost::Client client(view.view, 0x5C2B15u, view.width, view.height);
    static_cast<void>(client.Publish());
    // The library's tree is flat below the root: the content's elements (the swatch and the progress bar) follow the header's
    // element among the root's children while the section is expanded.
    const auto childOfExpander = [&]() -> bool
    {
        size_t elements = 0u;
        wil::com_ptr_nothrow<IRawElementProviderFragment> root, child;
        Hr(client.Provider()->QueryInterface(IID_PPV_ARGS(root.put())), "W5.15 test 2: the root fragment");
        Hr(root->Navigate(NavigateDirection_FirstChild, child.put()), "W5.15 test 2: the root's first child");
        while (child)
        {
            ++elements;
            wil::com_ptr_nothrow<IRawElementProviderFragment> next;
            Hr(child->Navigate(NavigateDirection_NextSibling, next.put()), "W5.15 test 2: the next child");
            child = std::move(next);
        }
        std::cout << "W5.15 test 2: " << elements << " elements below the root\n";
        return elements > 1u + kSiblings;
    };
    const bool collapsedChild = childOfExpander();
    Check(view.expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 2: expand");
    view.Settle();
    view.view.MarkDirty();
    view.Advance(16u);
    static_cast<void>(client.Publish());
    const bool expandedChild    = childOfExpander();
    const size_t expandedPaints = paints.paints - collapsedPaints;
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    std::cout << "W5.15 test 2: collapsed over 20 frames: " << collapsedPaints << " content paints (header " << collapsedHeaderPaints << "), " << asked
              << " ticks asked, " << tickCalls << " Tick calls; content node collapsed " << collapsedChild << ", expanded " << expandedChild
              << "; expanded paints " << expandedPaints << "\n";
    Check(collapsedPaints == 0u && asked == 0u && tickCalls == 0u, "W5.15 test 2: collapsed content shows 0 ticks and 0 paints");
    Check(! collapsedChild && expandedChild, "W5.15 test 2: collapsed content has no node in the snapshot; expanded content has");
    Check(expandedPaints > 0u, "W5.15 test 2: expanded content paints");
}

// ---- 3. Reduced motion ----------------------------------------------------------------------------------------------------
// Under reduced motion a toggle makes no start and lands at once: the reveal is at its target, nothing asks for a tick and a
// collapse hides the content in the call.
inline void TestExpanderReducedMotionLandsAtOnce(GraphicsFixture& gpu)
{
    ExpanderView view(gpu, true, true);
    ProbeScope probe;
    view.expander->SetExpanded(true);
    view.Frame();
    const size_t starts    = probe.probe.CountFor(*view.expander);
    const float revealOpen = view.expander->DebugGetRevealProgress(view.view.Controls());
    const bool askedOpen   = view.TickRequested();
    view.expander->SetExpanded(false);
    const bool hiddenAtOnce = ! view.content->IsVisible();
    view.Frame();
    const float revealClosed = view.expander->DebugGetRevealProgress(view.view.Controls());
    const bool askedClosed   = view.TickRequested();
    const size_t landings    = probe.probe.CountFor(*view.expander, true);
    std::cout << "W5.15 test 3 (reduced motion): " << starts << " starts, " << landings << " landings, reveal " << revealOpen << " then " << revealClosed
              << ", ticks asked " << askedOpen << "/" << askedClosed << ", hidden at once " << hiddenAtOnce << "\n";
    Check(starts == 0u && landings >= 2u && revealOpen == 1.0f && revealClosed == 0.0f && ! askedOpen && ! askedClosed && hiddenAtOnce,
          "W5.15 test 3: reduced motion lands at once");
}

// ---- 4. Focus -------------------------------------------------------------------------------------------------------------
// Focus in the content moves to the header when the content collapses, at the toggle.
inline void TestExpanderCollapseMovesFocusToTheHeader(GraphicsFixture& gpu)
{
    ExpanderView view(gpu, true, false, true);
    view.PlaceContentChildren();
    view.view.Controls().SetFocusControl(view.swatch, false);
    const bool inContent = view.view.Controls().GetFocusControl() == view.swatch;
    view.expander->SetExpanded(false);
    const DxUi::Control* focused = view.view.Controls().GetFocusControl();
    std::cout << "W5.15 test 4: focus in the content " << inContent << ", after the collapse on the header " << (focused == view.expander) << "\n";
    Check(inContent && focused == view.expander, "W5.15 test 4: focused content collapsing moves the focus to the header");
    view.Settle();
}

// ---- 5. Reversal ----------------------------------------------------------------------------------------------------------
// A collapse while the expand moves continues from what is shown, in the same instant: no jump, one more start.
inline void TestExpanderReversalContinuesFromWhatIsShown(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    ProbeScope probe;
    view.expander->SetExpanded(true);
    view.Frame();
    for (size_t frame = 0u; frame < 4u; ++frame)
        view.Advance(16u);
    const float before = view.expander->DebugGetRevealProgress(view.view.Controls());
    view.expander->SetExpanded(false);
    const float after   = view.expander->DebugGetRevealProgress(view.view.Controls());
    const size_t starts = probe.probe.CountFor(*view.expander);
    std::cout << "W5.15 test 5: shown " << before << " before the reversal, " << after << " after it, " << starts << " starts, moving "
              << view.expander->DebugIsRevealMoving() << "\n";
    Check(before > 0.0f && before < 1.0f && std::fabs(after - before) < 1e-4f && starts == 2u && view.expander->DebugIsRevealMoving(),
          "W5.15 test 5: a reversal continues from what is shown");
    view.Settle();
    Check(! view.content->IsVisible(), "W5.15 test 5: the reversed hide lands hidden");
}

// ---- 6. Caller-acknowledged mode ------------------------------------------------------------------------------------------
// In the caller-acknowledged mode a toggle asks the application and changes nothing: refused, it leaves no start and asks for
// no frame; accepted (SetExpanded from the callback), it moves.
inline void TestExpanderAcknowledgedRefusalLeavesNoStart(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    view.expander->SetCallerAcknowledged(true);
    bool accept  = false;
    size_t asked = 0u;
    view.expander->SetOnExpandedChanged([&](bool expanded)
    {
        ++asked;
        if (accept)
            view.expander->SetExpanded(expanded);
    });
    ProbeScope probe;
    Check(view.expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 6: the request is delivered");
    view.Frame();
    const bool refusedMoves = view.TickRequested() || probe.probe.CountFor(*view.expander) != 0u || view.expander->IsExpanded();
    accept                  = true;
    Check(view.expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 6: the second request is delivered");
    view.Frame();
    const bool acceptedMoves = view.TickRequested() && probe.probe.CountFor(*view.expander) == 1u && view.expander->IsExpanded();
    std::cout << "W5.15 test 6: " << asked << " requests; refused moved " << refusedMoves << ", accepted moved " << acceptedMoves << "\n";
    Check(asked == 2u && ! refusedMoves && acceptedMoves, "W5.15 test 6: a refused toggle leaves no start; an accepted one moves");
    view.Settle();
}

// ---- 7. A content height changed during the reveal ------------------------------------------------------------------------
// The reveal is a progress of the content's height: a height changed while it moves lands on the new height, with no layout
// of the Expander's own during the motion.
inline void TestExpanderContentHeightChangeLandsOnTheNewHeight(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    view.expander->SetExpanded(true);
    view.Frame();
    view.Advance(16u);
    view.Advance(16u);
    Hr(view.expander->SetContentHeight(200.0f), "W5.15 test 7: a new content height");
    const bool moving = view.expander->DebugIsRevealMoving();
    view.Settle();
    const D2D1_RECT_F place = view.content->GetBounds();
    std::cout << "W5.15 test 7: moving at the change " << moving << "; landed reveal " << view.expander->DebugGetRevealProgress(view.view.Controls())
              << ", content height " << (place.bottom - place.top) << ", layout height " << view.expander->GetLayoutHeight() << "\n";
    Check(moving && view.expander->DebugGetRevealProgress(view.view.Controls()) == 1.0f && place.bottom - place.top == 200.0f &&
              view.expander->GetLayoutHeight() == DxUi::Expander::kHeaderHeightDip + 200.0f,
          "W5.15 test 7: the reveal lands on the new height");
}

// ---- 8. UI Automation on the embedded host --------------------------------------------------------------------------------
// The header is a group named from its title with ExpandCollapse and no Invoke; Expand changes the state through the request
// path and the published state follows; a disabled Expander refuses.
inline void TestExpanderEmbeddedExpandCollapse(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    AccessibilityBuildCost::Client client(view.view, 0x5C2B16u, view.width, view.height);
    static_cast<void>(client.Publish());
    wil::com_ptr_nothrow<IRawElementProviderFragment> header;
    Hr(client.Provider()->ElementProviderFromPoint(40.0, 20.0, header.put()), "W5.15 test 8: the header's element");
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    Check(header && SUCCEEDED(header.query_to(simple.put())), "W5.15 test 8: the header has a simple provider");
    wil::unique_variant type, name;
    Hr(simple->GetPropertyValue(UIA_ControlTypePropertyId, type.addressof()), "W5.15 test 8: control type");
    Hr(simple->GetPropertyValue(UIA_NamePropertyId, name.addressof()), "W5.15 test 8: name");
    wil::com_ptr_nothrow<IUnknown> expandPattern, invokePattern;
    Hr(simple->GetPatternProvider(UIA_ExpandCollapsePatternId, expandPattern.put()), "W5.15 test 8: ExpandCollapse lookup");
    Hr(simple->GetPatternProvider(UIA_InvokePatternId, invokePattern.put()), "W5.15 test 8: Invoke lookup");
    wil::com_ptr_nothrow<IExpandCollapseProvider> expand;
    Check(expandPattern && SUCCEEDED(expandPattern.query_to(expand.put())), "W5.15 test 8: the header exposes ExpandCollapse");
    ExpandCollapseState state{};
    Hr(expand->get_ExpandCollapseState(&state), "W5.15 test 8: collapsed state");
    const bool collapsed = state == ExpandCollapseState_Collapsed;
    Hr(expand->Expand(), "W5.15 test 8: Expand");
    view.Frame();
    static_cast<void>(client.Publish());
    Hr(expand->get_ExpandCollapseState(&state), "W5.15 test 8: expanded state");
    const bool expanded = state == ExpandCollapseState_Expanded && view.expander->IsExpanded();
    view.expander->SetEnabled(false);
    view.Frame();
    static_cast<void>(client.Publish());
    const HRESULT disabled = expand->Collapse();
    view.expander->SetEnabled(true);
    std::cout << "W5.15 test 8: control type " << (type.vt == VT_I4 ? type.lVal : 0) << ", invoke " << (invokePattern != nullptr) << ", collapsed " << collapsed
              << ", expanded " << expanded << ", disabled collapse " << std::hex << disabled << std::dec << "\n";
    Check(type.vt == VT_I4 && type.lVal == UIA_GroupControlTypeId && name.vt == VT_BSTR && std::wstring_view(name.bstrVal) == L"Advanced settings",
          "W5.15 test 8: the header is a group named from its title");
    Check(! invokePattern, "W5.15 test 8: the header exposes ExpandCollapse only (no Invoke)");
    Check(collapsed && expanded && disabled == UIA_E_ELEMENTNOTENABLED, "W5.15 test 8: Expand changes the state, a disabled Expander refuses");
    view.Settle();
}

// ---- 9. A content given while collapsed and off-host joins the host ------------------------------------------------------
// The usual way to build a window: the tree is made, the content set on a collapsed Expander, then the tree is attached. The
// content and everything in it have the host from the attach; once expanded, a looping progress bar in it asks for ticks and
// repaints, and a motion of a control in it moves instead of landing at once.
inline void TestExpanderContentSetWhileCollapsedJoinsTheHost(GraphicsFixture& gpu)
{
    ExpanderView view(gpu); // content set off-host on a collapsed Expander, then attached
    const DxUi::ControlHost* const host = &view.view.Controls();
    const bool hostAtAttach             = DxUi::AssignAccess::Host(*view.content) == host && DxUi::AssignAccess::Host(*view.progress) == host;
    // A control added to the content later inherits the content's host.
    auto* const inner = view.content->AddChild<DxUi::Expander>(L"Inner section");
    Check(view.expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 9: expand");
    view.PlaceContentChildren();
    const D2D1_RECT_F place = view.content->GetBounds();
    inner->SetBounds(D2D1::RectF(place.left, place.top + 76.0f, place.right, place.top + 116.0f));
    view.Frame();
    for (size_t frame = 0u; frame < 60u && view.expander->DebugIsRevealMoving(); ++frame)
        view.Advance(16u);
    const bool landed = ! view.expander->DebugIsRevealMoving();
    ContentPaints paints{view.progress, 0u, nullptr, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    size_t asked = 0u;
    for (size_t frame = 0u; frame < 10u; ++frame)
    {
        asked += view.TickRequested() ? 1u : 0u;
        view.Advance(16u);
    }
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    inner->SetExpanded(true);
    const bool innerMoves = inner->DebugIsRevealMoving();
    std::cout << "W5.15 test 9: host at attach " << hostAtAttach << ", inner host " << (DxUi::AssignAccess::Host(*inner) == host) << ", reveal landed "
              << landed << ", progress ticks asked in " << asked << " of 10 frames, progress paints " << paints.paints << ", inner reveal moves " << innerMoves
              << "\n";
    Check(hostAtAttach && DxUi::AssignAccess::Host(*inner) == host, "W5.15 test 9: a content set while collapsed has the host the Expander joins");
    Check(landed && asked == 10u && paints.paints >= 5u, "W5.15 test 9: a looping progress bar in the expanded content ticks and repaints");
    Check(innerMoves, "W5.15 test 9: a motion of a control in the content moves");
    view.progress->SetIndeterminate(false);
    view.Settle();
}

// ---- 10. The content follows its Expander to another host -----------------------------------------------------------------
// An Expander expanded on one host, collapsed, taken out of it; that host is destroyed; the Expander joins a second host and is
// expanded. The content leaves the first host with its Expander and joins the second one: nothing in it keeps the destroyed
// host (the content's SetVisible and destructor write through the host it holds).
inline void TestExpanderContentFollowsItsExpanderToASecondHost(GraphicsFixture& gpu)
{
    const auto attach = [&](DxUi::EmbeddedHost& host)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.15 test 10: graphics");
        Hr(host.Attach(std::move(graphics), StoppedTestClock()), "W5.15 test 10: attach");
    };
    auto first = std::make_unique<DxUi::EmbeddedHost>();
    attach(*first);
    auto root                    = std::make_unique<DxUi::Panel>();
    DxUi::Panel* const firstRoot = root.get();
    auto* const expander         = root->AddChild<DxUi::Expander>(L"Moved section");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    Hr(expander->SetContentHeight(120.0f), "W5.15 test 10: content height");
    auto* const content = expander->SetContent<DxUi::Panel>();
    auto* const button  = content->AddChild<DxUi::Button>(L"Inside");
    button->SetBounds(D2D1::RectF(12.0f, 48.0f, 200.0f, 80.0f));
    expander->SetExpanded(true);
    first->Controls().SetRoot(std::move(root));
    Hr(first->Prepare(320u, 200u, 96.0f), "W5.15 test 10: first frame");
    const bool firstHost = DxUi::AssignAccess::Host(*content) == &first->Controls() && DxUi::AssignAccess::Host(*button) == &first->Controls();
    expander->SetExpanded(false);
    Hr(first->Prepare(320u, 200u, 96.0f), "W5.15 test 10: the collapse's frame");
    std::unique_ptr<DxUi::Control> moved = firstRoot->TakeChild(0u);
    const bool detached                  = DxUi::AssignAccess::Host(*content) == nullptr && DxUi::AssignAccess::Host(*button) == nullptr;
    first->Controls().SetRoot({});
    first.reset();
    DxUi::EmbeddedHost second;
    attach(second);
    second.Controls().SetRoot(std::move(moved));
    Hr(second.Prepare(320u, 200u, 96.0f), "W5.15 test 10: the second host's frame");
    expander->SetExpanded(true);
    Hr(second.Prepare(320u, 200u, 96.0f), "W5.15 test 10: the expand's frame");
    const bool secondHost = DxUi::AssignAccess::Host(*content) == &second.Controls() && DxUi::AssignAccess::Host(*button) == &second.Controls();
    second.Controls().SetRoot({});
    std::cout << "W5.15 test 10: on the first host " << firstHost << ", no host once taken out " << detached << ", on the second host " << secondHost << "\n";
    Check(firstHost && detached && secondHost, "W5.15 test 10: the content follows its collapsed Expander out of a host and into the next");
}

// ---- 11. A collapse paints the content until it lands ---------------------------------------------------------------------
// While the hide moves, the content is painted (clipped and fading) in every frame that shows some of it; once it lands, never.
inline void TestExpanderCollapsePaintsTheContentUntilItLands(GraphicsFixture& gpu)
{
    ExpanderView view(gpu, true, false, true);
    view.progress->SetIndeterminate(false);
    view.Settle();
    ContentPaints paints{view.content, 0u, view.expander, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    view.expander->SetExpanded(false);
    view.Frame();
    size_t movingFrames = 0u, paintedFrames = 0u;
    for (size_t frame = 0u; frame < 120u && view.expander->DebugIsRevealMoving(); ++frame)
    {
        const size_t before = paints.paints;
        view.Advance(16u);
        // A frame that shows some of the content (the spring passes below 0 near its landing: those frames show none).
        if (view.expander->DebugIsRevealMoving() && view.expander->DebugGetRevealProgress(view.view.Controls()) > 0.0f)
        {
            ++movingFrames;
            paintedFrames += paints.paints > before ? 1u : 0u;
        }
    }
    const size_t landedAt = paints.paints;
    for (size_t frame = 0u; frame < 10u; ++frame)
    {
        view.view.MarkDirty();
        view.Advance(16u);
    }
    const size_t afterLanding = paints.paints - landedAt;
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    std::cout << "W5.15 test 11: " << movingFrames << " frames of the hide, " << paintedFrames << " of them painted the content; " << afterLanding
              << " content paints over 10 frames after the landing; content visible " << view.content->IsVisible() << "\n";
    Check(movingFrames > 2u && paintedFrames == movingFrames, "W5.15 test 11: the content is painted in every frame of the hide that shows it");
    Check(afterLanding == 0u && ! view.content->IsVisible(), "W5.15 test 11: a landed collapse paints no content");
}

// ---- 12. A collapsed content hears DPI, flow direction and density --------------------------------------------------------
// A control in the content records the changes it hears: a flow direction, a density and a DPI changed while the Expander is
// collapsed reach it (its measure cache and its look depend on each), and it sees them once expanded.
// Controls derived from library controls delete their copy and move members, as their bases do.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class HearingProbe final : public DxUi::Control
{
public:
    size_t flowHeard    = 0u;
    size_t densityHeard = 0u;
    size_t dpiHeard     = 0u;
    void OnFlowDirectionChanged() noexcept override
    {
        ++flowHeard;
        DxUi::Control::OnFlowDirectionChanged();
    }
    void OnDensityChanged() noexcept override
    {
        ++densityHeard;
        DxUi::Control::OnDensityChanged();
    }
    void OnHostDpiChanged(DxUi::ControlHost& host) noexcept override
    {
        ++dpiHeard;
        DxUi::Control::OnHostDpiChanged(host);
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }
};
#pragma warning(pop)

inline void TestExpanderCollapsedContentHearsDpiFlowAndDensity(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    auto* const probe = view.content->AddChild<HearingProbe>();
    view.Settle();
    const size_t flowBefore = probe->flowHeard, densityBefore = probe->densityHeard, dpiBefore = probe->dpiHeard;
    view.expander->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
    view.expander->SetDensity(DxUi::Density::Compact);
    Hr(view.view.Prepare(view.width, view.height, 144.0f), "W5.15 test 12: a DPI change");
    const size_t flow = probe->flowHeard - flowBefore, density = probe->densityHeard - densityBefore, dpi = probe->dpiHeard - dpiBefore;
    Check(view.expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 12: expand");
    Hr(view.view.Prepare(view.width, view.height, 144.0f), "W5.15 test 12: the expand's frame");
    std::cout << "W5.15 test 12: heard while collapsed: flow " << flow << ", density " << density << ", DPI " << dpi << "; sees right-to-left "
              << (probe->GetFlowDirection() == DxUi::FlowDirection::RightToLeft) << ", compact " << (probe->GetDensity() == DxUi::Density::Compact) << "\n";
    Check(flow == 1u && density == 1u && dpi == 1u, "W5.15 test 12: a collapsed content hears a flow direction, density and DPI change");
    Check(probe->GetFlowDirection() == DxUi::FlowDirection::RightToLeft && probe->GetDensity() == DxUi::Density::Compact,
          "W5.15 test 12: the expanded content sees them");
    view.progress->SetIndeterminate(false);
    view.Settle();
}

// ---- Group: behaviour corrections -------------------------------------------------------------------------------------------
// A small scene of its own: a Panel root on an embedded host (320 x 400 DIP), the Expander at its top.
struct SimpleView
{
    DxUi::EmbeddedHost view;
    DxUi::Panel* root = nullptr;
    uint64_t clockMs  = 1'000'000u;

    explicit SimpleView(GraphicsFixture& gpu)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.15 simple view: graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W5.15 simple view: attach");
        auto theme          = view.Controls().GetTheme();
        theme.reducedMotion = false;
        view.Controls().SetTheme(theme);
    }
    SimpleView(const SimpleView&)            = delete;
    SimpleView& operator=(const SimpleView&) = delete;
    SimpleView(SimpleView&&)                 = delete;
    SimpleView& operator=(SimpleView&&)      = delete;
    ~SimpleView()
    {
        view.Controls().SetRoot({});
    }
    template <typename TRoot = DxUi::Panel> TRoot* SetRoot(std::unique_ptr<TRoot> next)
    {
        TRoot* const raw = next.get();
        root             = raw;
        view.Controls().SetRoot(std::move(next));
        return raw;
    }
    HRESULT Frame()
    {
        return view.Prepare(320u, 400u, 96.0f);
    }
    void Settle()
    {
        for (size_t frame = 0u; frame < 300u && AnimationRequested(view.GetAnimationRequest()); ++frame)
        {
            clockMs += 16u;
            static_cast<void>(view.AdvanceAnimation(clockMs));
            Hr(Frame(), "W5.15 simple view: frame");
        }
    }
};

// ---- 13. A measured content height ----------------------------------------------------------------------------------------
// An Expander with no content height set, in a StackPanel (which measures no child), expanded by the user: its changed
// callback reads the header plus the content's measured height, and the content is arranged that high.
inline void TestExpanderMeasuredContentHeightInAStackPanel(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto* const stack = view.SetRoot(std::make_unique<DxUi::StackPanel>());
    stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 400.0f));
    auto* const expander = stack->AddChild<DxUi::Expander>(L"Measured section");
    auto* const content  = expander->SetContent<DxUi::Label>(L"A label whose height the Expander measures");
    stack->SetChildExtent(expander, expander->GetLayoutHeight());
    float heard = 0.0f;
    expander->SetOnExpandedChanged([&](bool)
    {
        heard = expander->GetLayoutHeight();
        stack->SetChildExtent(expander, heard);
        stack->ApplyLayout();
    });
    stack->ApplyLayout();
    Hr(view.Frame(), "W5.15 test 13: first frame");
    Check(expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 13: expand");
    view.Settle();
    DxUi::DesiredSize desired{};
    Hr(content->Measure(DxUi::MeasureContext{view.view.Controls()}, DxUi::LayoutConstraints::AtMost(320.0f), desired), "W5.15 test 13: measure");
    const D2D1_RECT_F place = content->GetBounds();
    std::cout << "W5.15 test 13: measured content " << desired.sizeDip.height << " DIP, layout height in the callback " << heard << ", content arranged "
              << (place.bottom - place.top) << " DIP high\n";
    Check(desired.sizeDip.height > 0.0f && heard == DxUi::Expander::kHeaderHeightDip + desired.sizeDip.height,
          "W5.15 test 13: the callback reads the header plus the content's measured height");
    Check(place.bottom - place.top == desired.sizeDip.height, "W5.15 test 13: the content is arranged at its measured height");
}

// ---- 14. The changed callback tells the state the Expander has --------------------------------------------------------------
// Focus in the content; a user collapse moves it to the header, and the content's focus loss takes the Expander out of its
// host: the collapse does not happen, and the default mode calls back with no state that did not happen.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FocusLossProbe final : public DxUi::Control
{
public:
    std::function<void()> onBlur;
    FocusLossProbe()
    {
        SetFocusable(true);
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void OnFocusChanged(DxUi::ControlHost& host, bool focused) override
    {
        DxUi::Control::OnFocusChanged(host, focused);
        if (! focused && onBlur)
            std::exchange(onBlur, nullptr)();
    }
};
#pragma warning(pop)

inline void TestExpanderCallbackTellsTheStateItHas(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
    auto* const expander = root->AddChild<DxUi::Expander>(L"Moving section");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    Hr(expander->SetContentHeight(120.0f), "W5.15 test 14: content height");
    auto* const probe = expander->SetContent<FocusLossProbe>();
    expander->SetExpanded(true);
    Hr(view.Frame(), "W5.15 test 14: first frame");
    view.view.Controls().SetFocusControl(probe, false);
    std::unique_ptr<DxUi::Control> taken;
    probe->onBlur = [&] { taken = root->TakeChild(0u); };
    std::vector<std::pair<bool, bool>> heard; // (state told, state the Expander has)
    expander->SetOnExpandedChanged([&](bool expanded) { heard.emplace_back(expanded, expander->IsExpanded()); });
    const bool accepted = expander->RequestExpanded(view.view.Controls(), false);
    std::cout << "W5.15 test 14: taken out " << (taken != nullptr) << ", expanded " << expander->IsExpanded() << ", accepted " << accepted << ", "
              << heard.size() << " callback(s)";
    for (const auto& [told, has] : heard)
        std::cout << " (told " << told << ", has " << has << ")";
    std::cout << "\n";
    Check(taken != nullptr && expander->IsExpanded(), "W5.15 test 14: the focus move took the Expander out before the collapse");
    Check(std::ranges::all_of(heard, [](const auto& entry) { return entry.first == entry.second; }) && ! accepted,
          "W5.15 test 14: the callback tells only a state the Expander has; the request that did not happen is refused");
}

// ---- 15. A collapse whose header cannot take the focus ------------------------------------------------------------------
// The application made the header not focusable; the focus is in the content when it collapses: the focus leaves the content
// at the toggle (the host's rule for a focus whose control leaves the tree: no control keeps it), not at the next message.
inline void TestExpanderCollapseClearsAFocusTheHeaderCannotTake(GraphicsFixture& gpu)
{
    ExpanderView view(gpu, true, false, true);
    view.PlaceContentChildren();
    view.expander->SetFocusable(false);
    view.view.Controls().SetFocusControl(view.swatch, false);
    const bool inContent = view.view.Controls().GetFocusControl() == view.swatch;
    view.expander->SetExpanded(false);
    const DxUi::Control* focused = view.view.Controls().GetFocusControl();
    std::cout << "W5.15 test 15: focus in the content " << inContent << "; after the collapse on the swatch " << (focused == view.swatch) << ", none "
              << (focused == nullptr) << "\n";
    Check(inContent && focused == nullptr, "W5.15 test 15: a collapse clears a focus the header cannot take");
    view.progress->SetIndeterminate(false);
    view.Settle();
}

// ---- 16. A request through another host -----------------------------------------------------------------------------------
// RequestExpanded takes the host the user's request came through: a request through a host the Expander is not in is refused.
inline void TestExpanderRequestThroughAnotherHostIsRefused(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    SimpleView other(gpu);
    const bool foreign = view.expander->RequestExpanded(other.view.Controls(), true);
    const bool own     = view.expander->RequestExpanded(view.view.Controls(), true);
    std::cout << "W5.15 test 16: through another host " << foreign << ", through its own " << own << ", expanded " << view.expander->IsExpanded() << "\n";
    Check(! foreign && own && view.expander->IsExpanded(), "W5.15 test 16: a request through another host is refused");
    view.progress->SetIndeterminate(false);
    view.Settle();
}

// ---- 17. A second child added through the Panel base ------------------------------------------------------------------------
// The content is the first child. Another child added through a Panel& is owned and follows the Expander's host, and is
// otherwise inert: not painted and not hit, even while expanded.
inline void TestExpanderSecondChildIsInert(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
    auto* const expander = root->AddChild<DxUi::Expander>(L"One content");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 300.0f));
    Hr(expander->SetContentHeight(120.0f), "W5.15 test 17: content height");
    static_cast<void>(expander->SetContent<DxUi::Panel>());
    DxUi::Panel& asPanel = *expander;
    auto* const extra    = asPanel.AddChild<DxUi::ColorSwatch>(0xFFC03030u);
    extra->SetBounds(D2D1::RectF(10.0f, 200.0f, 200.0f, 260.0f));
    expander->SetExpanded(true);
    ContentPaints paints{extra, 0u, nullptr, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    view.view.MarkDirty();
    Hr(view.Frame(), "W5.15 test 17: frame");
    view.Settle();
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    const DxUi::Control* hit             = view.view.Controls().DebugHitTestControl(D2D1::Point2F(50.0f, 230.0f));
    std::unique_ptr<DxUi::Control> taken = root->TakeChild(0u);
    const bool noHost                    = DxUi::AssignAccess::Host(*extra) == nullptr;
    std::cout << "W5.15 test 17: second child painted " << paints.paints << " times, hit " << (hit == extra) << ", no host once taken out " << noHost << "\n";
    Check(paints.paints == 0u && hit != extra, "W5.15 test 17: a second child is neither painted nor hit");
    Check(noHost, "W5.15 test 17: a second child follows the Expander out of its host");
}

// ---- 18. Callbacks and states that end a toggle -------------------------------------------------------------------------------
// A changed callback that destroys the Expander, one that replaces its content; a toggle of a hidden and of a disabled Expander
// lands at once and asks for no tick.
inline void TestExpanderCallbacksAndLandingStates(GraphicsFixture& gpu)
{
    {
        SimpleView view(gpu);
        auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
        auto* const expander = root->AddChild<DxUi::Expander>(L"Destroyed section");
        expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
        static_cast<void>(expander->SetContent<DxUi::Panel>());
        Hr(view.Frame(), "W5.15 test 18: frame");
        expander->SetOnExpandedChanged([&](bool) { root->ClearChildren(); });
        const bool accepted = expander->RequestExpanded(view.view.Controls(), true);
        Hr(view.Frame(), "W5.15 test 18: the frame after the destroying callback");
        Check(accepted && root->DebugChildCount() == 0u, "W5.15 test 18: a callback may destroy the Expander");
    }
    {
        SimpleView view(gpu);
        auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
        auto* const expander = root->AddChild<DxUi::Expander>(L"Replaced content");
        expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
        Hr(expander->SetContentHeight(120.0f), "W5.15 test 18: content height");
        static_cast<void>(expander->SetContent<DxUi::Panel>());
        Hr(view.Frame(), "W5.15 test 18: frame");
        DxUi::Panel* replaced = nullptr;
        expander->SetOnExpandedChanged([&](bool) { replaced = expander->SetContent<DxUi::Panel>(); });
        Check(expander->RequestExpanded(view.view.Controls(), true), "W5.15 test 18: expand");
        view.Settle();
        Check(replaced && replaced == expander->GetContent() && replaced->IsVisible() && DxUi::AssignAccess::Host(*replaced) == &view.view.Controls(),
              "W5.15 test 18: a content replaced in the callback is shown and has the host");
        Check(expander->RequestExpanded(view.view.Controls(), false), "W5.15 test 18: collapse");
        view.Settle();
        Check(! expander->GetContent()->IsVisible(), "W5.15 test 18: the replaced content hides when it collapses");
    }
    for (const bool hidden : {true, false})
    {
        SimpleView view(gpu);
        auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
        auto* const expander = root->AddChild<DxUi::Expander>(L"Resting section");
        expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
        static_cast<void>(expander->SetContent<DxUi::Panel>());
        Hr(view.Frame(), "W5.15 test 18: frame");
        view.Settle();
        if (hidden)
            expander->SetVisible(false);
        else
            expander->SetEnabled(false);
        expander->SetExpanded(true);
        Hr(view.Frame(), "W5.15 test 18: the toggle's frame");
        const bool moving = expander->DebugIsRevealMoving();
        const bool asked  = AnimationRequested(view.view.GetAnimationRequest());
        std::cout << "W5.15 test 18: " << (hidden ? "hidden" : "disabled") << " toggle: moving " << moving << ", tick asked " << asked << ", reveal "
                  << expander->DebugGetRevealProgress(view.view.Controls()) << "\n";
        Check(! moving && ! asked && expander->DebugGetRevealProgress(view.view.Controls()) == 1.0f,
              "W5.15 test 18: a toggle of a hidden or disabled Expander lands at once");
    }
}

// ---- 19. Held keys, as a Toggle -------------------------------------------------------------------------------------------
// The Expander toggles as a Toggle (the control whose state flips) does: at each key press of Enter or Space, a repeat of a
// held key included; the release toggles nothing. A disabled header is not hit, as a disabled Control: the point reaches the
// control beneath it.
inline void TestExpanderKeysAsAToggleAndDisabledHit(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto* const root   = view.SetRoot(std::make_unique<DxUi::Panel>());
    auto* const behind = root->AddChild<DxUi::Button>(L"Beneath");
    behind->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 40.0f));
    auto* const expander = root->AddChild<DxUi::Expander>(L"Keyed section");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    auto* const toggle = root->AddChild<DxUi::Toggle>(L"Reference");
    toggle->SetBounds(D2D1::RectF(0.0f, 200.0f, 200.0f, 240.0f));
    Hr(view.Frame(), "W5.15 test 19: frame");
    auto& host           = view.view.Controls();
    size_t expanderFlips = 0u, toggleFlips = 0u;
    const auto press = [&](DxUi::Control& control, UINT key, size_t repeats, size_t& flips, auto state)
    {
        host.SetFocusControl(&control, false);
        for (size_t index = 0u; index < repeats; ++index)
        {
            const bool before = state();
            static_cast<void>(control.OnKeyDown(host, key, 0u));
            flips += state() != before ? 1u : 0u;
        }
        const bool before = state();
        static_cast<void>(control.OnKeyUp(host, key, 0u));
        flips += state() != before ? 1u : 0u;
    };
    for (const UINT key : {static_cast<UINT>(VK_RETURN), static_cast<UINT>(VK_SPACE)})
    {
        press(*expander, key, 3u, expanderFlips, [&] { return expander->IsExpanded(); });
        press(*toggle, key, 3u, toggleFlips, [&] { return toggle->IsChecked(); });
    }
    expander->SetEnabled(false);
    const DxUi::Control* hit = host.DebugHitTestControl(D2D1::Point2F(40.0f, 20.0f));
    std::cout << "W5.15 test 19: flips over Enter and Space held for three presses: Expander " << expanderFlips << ", Toggle " << toggleFlips
              << "; at a disabled header the host finds the Expander " << (hit == expander) << ", the control beneath " << (hit == behind) << "\n";
    Check(expanderFlips == toggleFlips, "W5.15 test 19: held keys toggle the Expander as they toggle a Toggle");
    // What this proves: the host's hit test passes a disabled control by (the parent's walk skips it, as any disabled control),
    // so the point reaches the control beneath; Expander::HitTest itself does not look at the enabled state.
    Check(hit == behind, "W5.15 test 19: the host's hit test passes a disabled Expander by, as any disabled control; the point reaches the control beneath");
    view.Settle();
}

// ---- Group: the header's picture -------------------------------------------------------------------------------------------
// The view's surface read back (320 x 400 at 96 DPI, so a DIP is a pixel) and compared with the same frame without the
// Expander: a pixel that differs is the Expander's ink. The theme draws the header's text in pure blue and the subdued text
// in pure red, so the title (and chevron) and the summary are told apart by colour.
struct HeaderPicture
{
    std::vector<uint8_t> drawn;
    std::vector<uint8_t> without;

    [[nodiscard]] bool Ink(UINT x, UINT y) const noexcept
    {
        const size_t at = (static_cast<size_t>(y) * 320u + x) * 4u;
        for (size_t channel = 0u; channel < 4u; ++channel)
        {
            if (std::abs(static_cast<int>(drawn[at + channel]) - static_cast<int>(without[at + channel])) > 8)
                return true;
        }
        return false;
    }
    [[nodiscard]] bool Red(UINT x, UINT y) const noexcept // BGRA
    {
        const size_t at = (static_cast<size_t>(y) * 320u + x) * 4u;
        return Ink(x, y) && drawn[at + 2u] > drawn[at] + 40u && drawn[at + 2u] > drawn[at + 1u] + 40u;
    }
    [[nodiscard]] bool Blue(UINT x, UINT y) const noexcept
    {
        const size_t at = (static_cast<size_t>(y) * 320u + x) * 4u;
        return Ink(x, y) && drawn[at] > drawn[at + 2u] + 40u && drawn[at] > drawn[at + 1u] + 40u;
    }
};

inline DxUi::ThemePalette PictureTheme(bool highContrast)
{
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.text               = D2D1::ColorF(0.0f, 0.0f, 1.0f, 1.0f);
    theme.subduedText        = D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f);
    theme.highContrast       = highContrast;
    theme.reducedMotion      = true;
    return theme;
}

// One Expander header painted at `bounds` on a Panel root, the given flow direction and theme.
inline HeaderPicture PaintHeader(GraphicsFixture& gpu,
                                 const D2D1_RECT_F& bounds,
                                 std::wstring_view title,
                                 std::wstring_view summary,
                                 std::wstring_view icon,
                                 DxUi::FlowDirection flow,
                                 bool highContrast)
{
    SimpleView view(gpu);
    view.view.Controls().SetTheme(PictureTheme(highContrast));
    auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
    auto* const expander = root->AddChild<DxUi::Expander>(std::wstring(title));
    expander->SetSummary(std::wstring(summary));
    expander->SetLeadingIcon(std::wstring(icon));
    expander->SetFlowDirection(flow);
    expander->SetBounds(bounds);
    const auto read = [&]
    {
        view.view.MarkDirty();
        Hr(view.Frame(), "W5.15 header picture: frame");
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.view.DebugReadSurfaceForTest(surface), "W5.15 header picture: surface read");
        Check(surface.widthPx == 320u && surface.heightPx == 400u, "W5.15 header picture: the surface has the view's size");
        return std::move(surface.bgraPixels);
    };
    HeaderPicture picture;
    picture.drawn = read();
    expander->SetVisible(false);
    picture.without = read();
    return picture;
}

// ---- 20. A header in bounds smaller than its parts --------------------------------------------------------------------------
// Bounds of 20 x 8 and 300 x 6 DIP, every part set: no pixel outside the bounds.
inline void TestExpanderHeaderStaysInsideSmallBounds(GraphicsFixture& gpu)
{
    for (const D2D1_RECT_F bounds : {D2D1::RectF(40.0f, 40.0f, 60.0f, 48.0f), D2D1::RectF(10.0f, 100.0f, 310.0f, 106.0f)})
    {
        const HeaderPicture picture = PaintHeader(gpu, bounds, L"A section title", L"3 items", L"\xE713", DxUi::FlowDirection::LeftToRight, false);
        size_t outside = 0u, inside = 0u;
        for (UINT y = 0u; y < 400u; ++y)
        {
            for (UINT x = 0u; x < 320u; ++x)
            {
                if (! picture.Ink(x, y))
                    continue;
                const float px = static_cast<float>(x), py = static_cast<float>(y);
                const bool in = px >= bounds.left && px < bounds.right && py >= bounds.top && py < bounds.bottom;
                ++(in ? inside : outside);
            }
        }
        std::cout << "W5.15 test 20: bounds " << (bounds.right - bounds.left) << " x " << (bounds.bottom - bounds.top) << " DIP: " << inside
                  << " pixels drawn inside, " << outside << " outside\n";
        Check(outside == 0u, "W5.15 test 20: the header draws nothing outside its bounds");
    }
}

// ---- 21. The header in right-to-left flow ------------------------------------------------------------------------------------
// The spec: the chevron at the trailing end (right in left-to-right flow, left in right-to-left), 12 DIP from the edge in a
// 16 DIP box; the title from the leading edge.
inline void TestExpanderHeaderMirrorsInRightToLeft(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 200.0f, 320.0f, 240.0f);
    for (const DxUi::FlowDirection flow : {DxUi::FlowDirection::LeftToRight, DxUi::FlowDirection::RightToLeft})
    {
        const bool rtl                  = flow == DxUi::FlowDirection::RightToLeft;
        const HeaderPicture chevronOnly = PaintHeader(gpu, bounds, L"", L"", L"", flow, false);
        const HeaderPicture withTitle   = PaintHeader(gpu, bounds, L"Section title", L"", L"", flow, false);
        const UINT chevronLeft          = rtl ? 12u : 292u;
        size_t chevronIn = 0u, chevronOut = 0u;
        UINT titleMin = 320u, titleMax = 0u;
        for (UINT y = 200u; y < 240u; ++y)
        {
            for (UINT x = 0u; x < 320u; ++x)
            {
                if (chevronOnly.Ink(x, y))
                    ++(x >= chevronLeft && x < chevronLeft + 16u ? chevronIn : chevronOut);
                if (withTitle.Ink(x, y) && ! chevronOnly.Ink(x, y))
                {
                    titleMin = (std::min)(titleMin, x);
                    titleMax = (std::max)(titleMax, x);
                }
            }
        }
        std::cout << "W5.15 test 21: " << (rtl ? "right to left" : "left to right") << ": chevron pixels in its column " << chevronIn << ", elsewhere "
                  << chevronOut << "; title ink from x " << titleMin << " to " << titleMax << "\n";
        Check(chevronIn > 0u && chevronOut == 0u, "W5.15 test 21: the chevron sits at the trailing end, 12 DIP from the edge");
        Check(rtl ? (titleMax <= 308u && titleMax >= 296u && titleMin > 40u) : (titleMin >= 12u && titleMin <= 24u && titleMax < 280u),
              "W5.15 test 21: the title starts 12 DIP from the leading edge");
    }
}

// ---- 22. The summary's colour --------------------------------------------------------------------------------------------
// The summary is subdued (the theme's subdued text) and, in High Contrast, in the header's text colour.
inline void TestExpanderSummaryColourInHighContrast(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds = D2D1::RectF(0.0f, 200.0f, 320.0f, 240.0f);
    for (const bool highContrast : {false, true})
    {
        const HeaderPicture picture = PaintHeader(gpu, bounds, L"", L"Summary", L"", DxUi::FlowDirection::LeftToRight, highContrast);
        size_t red = 0u, ink = 0u;
        for (UINT y = 200u; y < 240u; ++y)
        {
            for (UINT x = 0u; x < 284u; ++x) // the text room, before the chevron's column
            {
                ink += picture.Ink(x, y) ? 1u : 0u;
                red += picture.Red(x, y) ? 1u : 0u;
            }
        }
        std::cout << "W5.15 test 22: " << (highContrast ? "High Contrast" : "default") << ": summary ink " << ink << " pixels, " << red
                  << " in the subdued colour\n";
        Check(ink > 0u && (highContrast ? red == 0u : red > 0u), "W5.15 test 22: the summary is subdued, and in the header's text colour in High Contrast");
    }
}

// ---- 23. The title and the summary share the row ----------------------------------------------------------------------------
// A short summary takes its own width (not 40 % of the row); a long title takes the rest and is trimmed where its box ends,
// never drawn over the summary.
inline void TestExpanderTitleAndSummaryShareTheRow(GraphicsFixture& gpu)
{
    const D2D1_RECT_F bounds    = D2D1::RectF(0.0f, 200.0f, 320.0f, 240.0f);
    const HeaderPicture picture = PaintHeader(
        gpu, bounds, L"A long section title that needs much more room than this header row has to give it", L"3", L"", DxUi::FlowDirection::LeftToRight, false);
    UINT titleMax = 0u, summaryMin = 320u;
    for (UINT y = 200u; y < 240u; ++y)
    {
        for (UINT x = 0u; x < 284u; ++x)
        {
            if (picture.Red(x, y))
                summaryMin = (std::min)(summaryMin, x);
            else if (picture.Blue(x, y))
                titleMax = (std::max)(titleMax, x);
        }
    }
    std::cout << "W5.15 test 23: the title's ink ends at x " << titleMax << ", the summary's starts at x " << summaryMin << "\n";
    Check(summaryMin < 284u && titleMax < summaryMin, "W5.15 test 23: the title is trimmed before the summary");
    Check(static_cast<float>(titleMax) > 12.0f + 272.0f * 0.6f, "W5.15 test 23: a short summary leaves the title more than 60 % of the row");
}

// ---- 24. The header's motion repaints the header alone ------------------------------------------------------------------------
// An expanded Expander (320 x 160 DIP at the view's top, region paints on) whose content (120 DIP below the header) fills its
// bounds and counts its paints, a focusable control with no motion below it. A hover in and out by the pointer, a focus in and
// out by Tab: in every frame the header's motion ticks, the region is the header (a hover) or the header with the focus ring's reach, 3 DIP (the ring's
// outer stroke, PaintFocusRing), and the content is painted only where that reach meets it: never in a hover's frames. The
// frame of the input itself is the host's (its hover and focus changes add the whole control) and is counted apart.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class CountedFill final : public DxUi::Control
{
public:
    explicit CountedFill(uint32_t rgb = 0x30A040u) noexcept : _rgb(rgb)
    {
        DeclarePaintOverhang(); // its extent is its bounds: what it draws
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        if (auto* const dc = host.GetDeviceContext())
        {
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(_rgb)))
                dc->FillRectangle(GetBounds(), brush);
        }
    }

private:
    uint32_t _rgb = 0u;
};
#pragma warning(pop)

inline void TestExpanderHeaderMotionRepaintsTheHeaderAlone(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto* const root     = view.SetRoot(std::make_unique<DxUi::Panel>());
    auto* const expander = root->AddChild<DxUi::Expander>(L"Painted section");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    Hr(expander->SetContentHeight(120.0f), "W5.15 test 24: content height");
    auto* const content = expander->SetContent<CountedFill>();
    expander->SetExpanded(true);
    auto* const after = root->AddChild<FocusLossProbe>(); // takes the focus with no motion of its own
    after->SetBounds(D2D1::RectF(0.0f, 200.0f, 200.0f, 232.0f));
    Hr(view.Frame(), "W5.15 test 24: first frame");
    view.Settle();
    auto& host = view.view.Controls();
    ContentPaints paints{content, 0u, nullptr, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    const auto restore = wil::scope_exit([] { DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr); });
    bool held          = true;
    // One input, then its frames until nothing ticks: the region and the content's paints of each.
    const auto phase = [&](const char* name, bool ring, auto&& input)
    {
        input();
        const DxUi::PaintExtentAccess::PendingRegion first = DxUi::PaintExtentAccess::PendingRegionForTest(host);
        size_t before                                      = paints.paints;
        Hr(view.Frame(), "W5.15 test 24: the input's frame");
        const size_t inputPaints = paints.paints - before;
        size_t frames = 0u, contentPaints = 0u, outside = 0u;
        uint64_t mostPixels = 0u;
        const LONG reach    = ring ? 3 : 0;
        for (; frames < 120u && AnimationRequested(view.view.GetAnimationRequest()); ++frames)
        {
            view.clockMs += 16u;
            static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            const DxUi::PaintExtentAccess::PendingRegion region = DxUi::PaintExtentAccess::PendingRegionForTest(host);
            mostPixels                                          = (std::max)(mostPixels, region.full ? 320u * 400u : region.pixels);
            outside += region.full || (region.pixels != 0u && (region.box.left < -reach || region.box.top < -reach || region.box.right > 320 + reach ||
                                                               region.box.bottom > 40 + reach))
                           ? 1u
                           : 0u;
            before = paints.paints;
            Hr(view.Frame(), "W5.15 test 24: a frame of the motion");
            contentPaints += paints.paints - before;
        }
        std::cout << "W5.15 test 24: " << name << ": the input's frame " << (first.full ? 320u * 400u : first.pixels) << " pixels and " << inputPaints
                  << " content paint(s); " << frames << " frames of the motion, at most " << mostPixels << " pixels each (the header " << 320u * 40u
                  << ", with the ring's reach " << 320u * 43u << "), " << outside << " beyond the header" << (ring ? " and its ring" : "") << ", "
                  << contentPaints << " content paint(s)\n";
        held = held && frames > 2u && outside == 0u && (ring || contentPaints == 0u);
    };
    phase("hover in", false, [&] { static_cast<void>(view.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Move, 40.0f, 20.0f})); });
    phase("hover out", false, [&] { static_cast<void>(view.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Leave, 40.0f, 20.0f})); });
    phase("focus in by Tab", true, [&] { static_cast<void>(view.view.DispatchKey(VK_TAB, true)); });
    const bool headerFocused = host.GetFocusControl() == expander;
    phase("focus out by Tab", true, [&] { static_cast<void>(view.view.DispatchKey(VK_TAB, true)); });
    Check(headerFocused && host.GetFocusControl() == after, "W5.15 test 24: Tab moves the focus onto the header, then past it");
    Check(held, "W5.15 test 24: a frame of the header's motion repaints the header (with the ring's reach for the ring), the content never in a hover");
}

// ---- 25. A collapse where the siblings do not glide ---------------------------------------------------------------------------
// Three Expanders (content 80 DIP each) in a StackPanel and in a FlexPanel whose layout transition is off, laid out again by the
// application from the changed callback; the first is expanded, its content magenta. The first collapses: the siblings below move
// up at once, so the content's place now holds the second Expander. Over the frames that follow, no magenta pixel lies in the
// second Expander's new bounds and nothing asks for a frame: the collapse lands at the toggle. The same first Expander then
// expands, and moves (the place below the header is its own then). In a StackPanel that glides, a collapse moves until the
// application turns the transition off; it lands then.
inline void TestExpanderCollapseLandsWhereSiblingsDoNotGlide(GraphicsFixture& gpu)
{
    bool lands = true;
    for (const bool flex : {false, true})
    {
        SimpleView view(gpu);
        auto& host                 = view.view.Controls();
        DxUi::Panel* parent        = nullptr;
        DxUi::StackPanel* stack    = nullptr;
        DxUi::FlexPanel* flexPanel = nullptr;
        if (flex)
        {
            flexPanel = view.SetRoot(std::make_unique<DxUi::FlexPanel>());
            Hr(flexPanel->SetOrientation(DxUi::StackOrientation::Vertical), "W5.15 test 25: flex orientation");
            parent = flexPanel;
        }
        else
        {
            stack  = view.SetRoot(std::make_unique<DxUi::StackPanel>());
            parent = stack;
        }
        parent->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 400.0f));
        std::array<DxUi::Expander*, 3u> expanders{};
        for (size_t index = 0u; index < expanders.size(); ++index)
        {
            auto* const expander = parent->AddChild<DxUi::Expander>(L"Section " + std::to_wstring(index + 1u));
            Hr(expander->SetContentHeight(80.0f), "W5.15 test 25: content height");
            static_cast<void>(expander->SetContent<CountedFill>(index == 0u ? 0xFF00FFu : 0x30A040u));
            expanders[index] = expander;
        }
        expanders[0]->SetExpanded(true);
        const auto layout = [&]
        {
            if (flexPanel)
            {
                Hr(flexPanel->ApplyLayout(host), "W5.15 test 25: flex layout");
                return;
            }
            for (DxUi::Expander* const expander : expanders)
                stack->SetChildExtent(expander, expander->GetLayoutHeight());
            stack->ApplyLayout();
        };
        for (DxUi::Expander* const expander : expanders)
            expander->SetOnExpandedChanged([&](bool) { layout(); });
        layout();
        Hr(view.Frame(), "W5.15 test 25: first frame");
        view.Settle();
        const bool transitionOff = flex ? ! flexPanel->IsLayoutTransitionEnabled() : ! stack->IsLayoutTransitionEnabled();
        Check(expanders[0]->RequestExpanded(host, false), "W5.15 test 25: collapse");
        const D2D1_RECT_F second = expanders[1]->GetBounds();
        size_t magenta = 0u, frames = 0u, asked = 0u;
        for (; frames < 120u; ++frames)
        {
            const bool tick = AnimationRequested(view.view.GetAnimationRequest());
            asked += tick ? 1u : 0u;
            if (tick)
            {
                view.clockMs += 16u;
                static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
            }
            view.view.MarkDirty();
            Hr(view.Frame(), "W5.15 test 25: a frame of the collapse");
            DxUi::WindowHostBitmapCapture surface;
            Hr(view.view.DebugReadSurfaceForTest(surface), "W5.15 test 25: surface read");
            for (UINT y = static_cast<UINT>(second.top); y < static_cast<UINT>(second.bottom) && y < surface.heightPx; ++y)
            {
                for (UINT x = static_cast<UINT>(second.left); x < static_cast<UINT>(second.right) && x < surface.widthPx; ++x)
                {
                    const size_t at = (static_cast<size_t>(y) * surface.widthPx + x) * 4u; // BGRA
                    const int blue = surface.bgraPixels[at], green = surface.bgraPixels[at + 1u], red = surface.bgraPixels[at + 2u];
                    magenta += red > green + 40 && blue > green + 40 ? 1u : 0u;
                }
            }
            if (! tick)
                break;
        }
        const bool collapsedHidden = ! expanders[0]->GetContent()->IsVisible();
        Check(expanders[0]->RequestExpanded(host, true), "W5.15 test 25: expand");
        const bool expandMoves = expanders[0]->DebugIsRevealMoving();
        std::cout << "W5.15 test 25: " << (flex ? "FlexPanel" : "StackPanel") << ", transition off " << transitionOff << ": the second Expander now at "
                  << second.top << " to " << second.bottom << " DIP; " << magenta << " magenta pixels of the first content there over " << frames + 1u
                  << " frame(s), " << asked << " frame(s) asked after the collapse; content hidden " << collapsedHidden << "; the expand moves " << expandMoves
                  << "\n";
        Check(transitionOff && second.top < 41.0f, "W5.15 test 25: the second Expander moves up into the first one's content place at once");
        Check(expandMoves, "W5.15 test 25: an expand moves in any parent");
        lands = lands && magenta == 0u && asked == 0u && collapsedHidden;
        view.Settle();
    }
    Check(lands, "W5.15 test 25: a collapse where the siblings do not glide lands at the toggle");
    // A parent whose transition turns off while a collapse moves: the collapse lands at the next tick, as the parent's glide.
    ExpanderView glide(gpu, true, false, true);
    glide.expander->SetExpanded(false);
    glide.Frame();
    glide.Advance(16u);
    const bool moving = glide.expander->DebugIsRevealMoving();
    glide.stack->SetLayoutTransitionEnabled(false);
    glide.Advance(16u);
    std::cout << "W5.15 test 25: the collapse moves in a gliding StackPanel " << moving << "; once its transition is off, moving "
              << glide.expander->DebugIsRevealMoving() << ", content visible " << glide.content->IsVisible() << "\n";
    Check(moving && ! glide.expander->DebugIsRevealMoving() && ! glide.content->IsVisible(),
          "W5.15 test 25: a transition turned off while a collapse moves lands it");
    glide.progress->SetIndeterminate(false);
    glide.Settle();
}

// ---- 26. A toggle that application code re-enters ---------------------------------------------------------------------------
// (a) The view's invalidation callback (requestPreparation) takes the Expander out of its host during an expand: once the call
// returns, the reveal rests where the state is, and the Expander, placed on a second view, paints its content. (b) The content
// holds the focus; the content's focus-loss handler, run by the collapse's focus move, makes a second toggle (a collapse): one
// coherent state (collapsed, the reveal moving to 0 or resting there, the content out of the tree and, once landed, hidden). The
// state event such a toggle raises is counted on the window host (TestExpanderUiaStateAndEvents).

inline void TestExpanderReentryEndsInOneState(GraphicsFixture& gpu)
{
    bool restsWithState = false;
    {
        struct Reentry
        {
            std::function<void()> action;
            static void Request(void* context) noexcept
            {
                auto& self = *static_cast<Reentry*>(context);
                if (self.action)
                    std::exchange(self.action, nullptr)();
            }
        } reentry;
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.15 test 26: graphics");
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.context            = &reentry;
        callbacks.requestPreparation = &Reentry::Request;
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "W5.15 test 26: attach");
        auto root            = std::make_unique<DxUi::Panel>();
        DxUi::Panel* const r = root.get();
        auto* const expander = root->AddChild<DxUi::Expander>(L"Re-entered section");
        expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
        Hr(expander->SetContentHeight(120.0f), "W5.15 test 26: content height");
        auto* const content = expander->SetContent<CountedFill>();
        view.Controls().SetRoot(std::move(root));
        uint64_t clockMs = 1'000'000u;
        for (size_t frame = 0u; frame < 4u; ++frame)
        {
            clockMs += 16u;
            static_cast<void>(view.AdvanceAnimation(clockMs));
            Hr(view.Prepare(320u, 400u, 96.0f), "W5.15 test 26: frame");
        }
        std::unique_ptr<DxUi::Control> taken;
        reentry.action = [&] { taken = r->TakeChild(0u); };
        expander->SetExpanded(true);
        const bool tookOut  = taken != nullptr;
        const float reveal  = expander->DebugGetRevealProgress(view.Controls());
        const bool coherent = ! expander->DebugIsRevealMoving() && reveal == (expander->IsExpanded() ? 1.0f : 0.0f);
        SimpleView second(gpu);
        if (taken)
            second.view.Controls().SetRoot(std::move(taken));
        Hr(second.Frame(), "W5.15 test 26: the second view's frame");
        second.Settle();
        ContentPaints paints{content, 0u, nullptr, 0u};
        DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
        second.view.MarkDirty();
        Hr(second.Frame(), "W5.15 test 26: a frame on the second view");
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
        std::cout << "W5.15 test 26 (a): taken out during the expand " << tookOut << "; expanded " << expander->IsExpanded() << ", reveal " << reveal
                  << ", content visible " << content->IsVisible() << "; on the second view the content paints " << paints.paints << " time(s)\n";
        restsWithState = tookOut && coherent && (! expander->IsExpanded() || paints.paints > 0u);
    }
    {
        SimpleView view(gpu);
        auto* const stack = view.SetRoot(std::make_unique<DxUi::StackPanel>());
        stack->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 400.0f));
        stack->SetLayoutTransitionEnabled(true);
        auto* const expander = stack->AddChild<DxUi::Expander>(L"Re-entered section");
        expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
        Hr(expander->SetContentHeight(120.0f), "W5.15 test 26: content height");
        auto* const probe = expander->SetContent<FocusLossProbe>();
        expander->SetExpanded(true);
        Hr(view.Frame(), "W5.15 test 26: first frame");
        view.Settle();
        auto& host = view.view.Controls();
        host.SetFocusControl(probe, false);
        bool nested   = false;
        probe->onBlur = [&] { nested = expander->RequestExpanded(host, ! expander->IsExpanded()); };
        size_t calls  = 0u;
        expander->SetOnExpandedChanged([&](bool) { ++calls; });
        const bool accepted = expander->RequestExpanded(host, false);
        Hr(view.Frame(), "W5.15 test 26: the toggle's frame");
        const bool collapsed = ! expander->IsExpanded() && expander->GetLogicalChildCount() == 0u && host.GetFocusControl() == expander;
        view.Settle();
        const bool landed = expander->DebugGetRevealProgress(host) == 0.0f && ! probe->IsVisible();
        std::cout << "W5.15 test 26 (b): nested toggle accepted " << nested << ", outer accepted " << accepted << ", " << calls << " callback(s); collapsed "
                  << collapsed << ", landed hidden " << landed << "\n";
        Check(collapsed && landed, "W5.15 test 26: a toggle made from inside the first ends in one coherent state");
    }
    Check(restsWithState, "W5.15 test 26: the reveal rests where the state is after a re-entered toggle, and an expanded content is painted");
}

// ---- 27. A second child added through the Panel base ------------------------------------------------------------------------
// An indeterminate ProgressBar added through a Panel& beside the content, below the Expander's bounds: hidden by the Expander when
// the tree joins its host (it is never ticked and the Expander's painted extent does not reach it), and one added on the host is
// hidden at the next toggle or content.
inline void TestExpanderSecondChildIsNeverTickedOrInTheExtent(GraphicsFixture& gpu)
{
    SimpleView view(gpu);
    auto root            = std::make_unique<DxUi::Panel>();
    auto* const expander = root->AddChild<DxUi::Expander>(L"One content");
    expander->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 160.0f));
    Hr(expander->SetContentHeight(120.0f), "W5.15 test 27: content height");
    static_cast<void>(expander->SetContent<DxUi::Panel>());
    DxUi::Panel& asPanel = *expander;
    auto* const extra    = asPanel.AddChild<DxUi::ProgressBar>();
    extra->SetBounds(D2D1::RectF(10.0f, 300.0f, 300.0f, 308.0f));
    extra->SetIndeterminate(true);
    expander->SetExpanded(true);
    view.SetRoot(std::move(root));
    Hr(view.Frame(), "W5.15 test 27: first frame");
    size_t asked       = 0u;
    uint64_t tickCalls = 0u;
    for (size_t frame = 0u; frame < 20u; ++frame)
    {
        const DxUi::Detail::WorkCounterScope scope;
        // The first frame's request is the attach's own (it asks one frame, which ticks nothing): counted from the second.
        asked += frame != 0u && AnimationRequested(view.view.GetAnimationRequest()) ? 1u : 0u;
        view.clockMs += 16u;
        static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
        Hr(view.Frame(), "W5.15 test 27: frame");
        tickCalls += scope.Delta().frame.tickCalls;
    }
    D2D1_RECT_F extent{};
    const bool bounded = DxUi::PaintExtentAccess::LocalExtent(view.view.Controls(), *expander, extent);
    // One added while the Expander is on its host is hidden at the next toggle.
    auto* const later = asPanel.AddChild<DxUi::ColorSwatch>(0xFFC03030u);
    later->SetBounds(D2D1::RectF(10.0f, 320.0f, 200.0f, 340.0f));
    expander->SetExpanded(false);
    std::cout << "W5.15 test 27: second child visible " << extra->IsVisible() << ", ticks asked in " << asked << " of the 19 frames after the first, "
              << tickCalls << " Tick calls; the Expander's extent reaches " << extent.bottom << " DIP (bounded " << bounded
              << "); a child added on the host is visible " << later->IsVisible() << " after a toggle\n";
    Check(! extra->IsVisible() && asked == 0u && tickCalls == 0u, "W5.15 test 27: a second child is never ticked");
    Check(bounded && extent.bottom <= 160.0f + DxUi::kLibraryPaintReachDip, "W5.15 test 27: a second child does not widen the painted extent");
    Check(! later->IsVisible(), "W5.15 test 27: a second child added on the host is hidden at the next toggle");
}

// ---- 28. A content set while a collapse moves ----------------------------------------------------------------------------------
// The collapse of an expanded section moves (its StackPanel glides); a new content is set in its second frame: the new content,
// never expanded, is never shown or painted, and the reveal lands at the replacement.
inline void TestExpanderContentSetWhileCollapsingIsNeverShown(GraphicsFixture& gpu)
{
    ExpanderView view(gpu, true, false, true);
    view.progress->SetIndeterminate(false);
    view.Settle();
    view.expander->SetExpanded(false);
    view.Frame();
    view.Advance(16u);
    const bool moving = view.expander->DebugIsRevealMoving();
    auto* const fresh = view.expander->SetContent<CountedFill>(0xFF00FFu);
    ContentPaints paints{fresh, 0u, nullptr, 0u};
    DxUi::Detail::SetPaintObserverForTest(&ContentPaints::Observe, &paints);
    size_t shownFrames = 0u;
    for (size_t frame = 0u; frame < 60u; ++frame)
    {
        view.view.MarkDirty();
        view.Advance(16u);
        shownFrames += fresh->IsVisible() ? 1u : 0u;
    }
    DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    std::cout << "W5.15 test 28: the collapse moved at the replacement " << moving << "; the new content shown in " << shownFrames << " of 60 frames, painted "
              << paints.paints << " time(s); reveal moving after " << view.expander->DebugIsRevealMoving() << "\n";
    Check(moving && shownFrames == 0u && paints.paints == 0u, "W5.15 test 28: a content set while a collapse moves is never shown");
}

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestExpanderToggleGateOnFx11", &TestExpanderToggleGateOnFx11},
    {L"TestExpanderCollapsedContentCostsNothing", &TestExpanderCollapsedContentCostsNothing},
    {L"TestExpanderReducedMotionLandsAtOnce", &TestExpanderReducedMotionLandsAtOnce},
    {L"TestExpanderCollapseMovesFocusToTheHeader", &TestExpanderCollapseMovesFocusToTheHeader},
    {L"TestExpanderReversalContinuesFromWhatIsShown", &TestExpanderReversalContinuesFromWhatIsShown},
    {L"TestExpanderAcknowledgedRefusalLeavesNoStart", &TestExpanderAcknowledgedRefusalLeavesNoStart},
    {L"TestExpanderContentHeightChangeLandsOnTheNewHeight", &TestExpanderContentHeightChangeLandsOnTheNewHeight},
    {L"TestExpanderEmbeddedExpandCollapse", &TestExpanderEmbeddedExpandCollapse},
    {L"TestExpanderContentSetWhileCollapsedJoinsTheHost", &TestExpanderContentSetWhileCollapsedJoinsTheHost},
    {L"TestExpanderContentFollowsItsExpanderToASecondHost", &TestExpanderContentFollowsItsExpanderToASecondHost},
    {L"TestExpanderCollapsePaintsTheContentUntilItLands", &TestExpanderCollapsePaintsTheContentUntilItLands},
    {L"TestExpanderCollapsedContentHearsDpiFlowAndDensity", &TestExpanderCollapsedContentHearsDpiFlowAndDensity},
    {L"TestExpanderMeasuredContentHeightInAStackPanel", &TestExpanderMeasuredContentHeightInAStackPanel},
    {L"TestExpanderCallbackTellsTheStateItHas", &TestExpanderCallbackTellsTheStateItHas},
    {L"TestExpanderCollapseClearsAFocusTheHeaderCannotTake", &TestExpanderCollapseClearsAFocusTheHeaderCannotTake},
    {L"TestExpanderRequestThroughAnotherHostIsRefused", &TestExpanderRequestThroughAnotherHostIsRefused},
    {L"TestExpanderSecondChildIsInert", &TestExpanderSecondChildIsInert},
    {L"TestExpanderCallbacksAndLandingStates", &TestExpanderCallbacksAndLandingStates},
    {L"TestExpanderKeysAsAToggleAndDisabledHit", &TestExpanderKeysAsAToggleAndDisabledHit},
    {L"TestExpanderHeaderStaysInsideSmallBounds", &TestExpanderHeaderStaysInsideSmallBounds},
    {L"TestExpanderHeaderMirrorsInRightToLeft", &TestExpanderHeaderMirrorsInRightToLeft},
    {L"TestExpanderSummaryColourInHighContrast", &TestExpanderSummaryColourInHighContrast},
    {L"TestExpanderTitleAndSummaryShareTheRow", &TestExpanderTitleAndSummaryShareTheRow},
    {L"TestExpanderHeaderMotionRepaintsTheHeaderAlone", &TestExpanderHeaderMotionRepaintsTheHeaderAlone},
    {L"TestExpanderCollapseLandsWhereSiblingsDoNotGlide", &TestExpanderCollapseLandsWhereSiblingsDoNotGlide},
    {L"TestExpanderReentryEndsInOneState", &TestExpanderReentryEndsInOneState},
    {L"TestExpanderSecondChildIsNeverTickedOrInTheExtent", &TestExpanderSecondChildIsNeverTickedOrInTheExtent},
    {L"TestExpanderContentSetWhileCollapsingIsNeverShown", &TestExpanderContentSetWhileCollapsingIsNeverShown},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-expander <name|all>: returns 1 for an unknown name.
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
        std::wcerr << L"unknown expander test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace ExpanderTests
