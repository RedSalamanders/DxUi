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
            size_t frames = 0u, frameAllocations = 0u, boundsChanged = 0u, ticksAfter = 0u, frameTicksAfter = 0u;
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
                      << frameAllocations << " allocations, " << ticksAfter << " ticks asked and " << frameTicksAfter
                      << " Tick calls over 20 frames after the landing; content visible " << view.content->IsVisible() << "\n";
            Check(starts == 1u && gliding == kSiblings, "W5.15 gate: one toggle starts one motion per moved item (the reveal, ten glides)");
            Check(view.relayouts > 0u, "W5.15 gate: the application's callback laid the stack out");
            Check(landed && frames > 2u, "W5.15 gate: the toggle moves over frames and lands");
            Check(layout.arrangedChildren == 0u && layout.intrinsicArrangements == 0u && layout.measureCacheMisses == 0u && layout.measureInvalidations == 0u &&
                      boundsChanged == 0u,
                  "W5.15 gate: no measure or arrange runs and no bounds change during the motion");
            Check(frameAllocations == 0u, "W5.15 gate: no frame of the motion allocates");
            Check(ticksAfter == 0u && frameTicksAfter == 0u, "W5.15 gate: nothing ticks after the landing");
            Check(view.content->IsVisible() == expand, "W5.15 gate: a collapse that landed hides the content, an expand shows it");
        }
    }
}

// ---- 2. Collapsed content costs nothing ---------------------------------------------------------------------------------
// A collapsed Expander whose content holds a looping progress bar: over twenty frames the content is painted 0 times, nothing
// asks for a tick and no Tick runs; the content has no node in the UI Automation snapshot (the Expander's element has no
// child), and has one once expanded.
inline void TestExpanderCollapsedContentCostsNothing(GraphicsFixture& gpu)
{
    ExpanderView view(gpu);
    // The application gives the collapsed section a slot of 200 DIP, so its content's place lies inside its bounds: only the
    // Expander keeps it from painting and ticking.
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

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestExpanderToggleGateOnFx11", &TestExpanderToggleGateOnFx11},
    {L"TestExpanderCollapsedContentCostsNothing", &TestExpanderCollapsedContentCostsNothing},
    {L"TestExpanderReducedMotionLandsAtOnce", &TestExpanderReducedMotionLandsAtOnce},
    {L"TestExpanderCollapseMovesFocusToTheHeader", &TestExpanderCollapseMovesFocusToTheHeader},
    {L"TestExpanderReversalContinuesFromWhatIsShown", &TestExpanderReversalContinuesFromWhatIsShown},
    {L"TestExpanderAcknowledgedRefusalLeavesNoStart", &TestExpanderAcknowledgedRefusalLeavesNoStart},
    {L"TestExpanderContentHeightChangeLandsOnTheNewHeight", &TestExpanderContentHeightChangeLandsOnTheNewHeight},
    {L"TestExpanderEmbeddedExpandCollapse", &TestExpanderEmbeddedExpandCollapse},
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
