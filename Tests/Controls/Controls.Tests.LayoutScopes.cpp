#include "Controls.Tests.LayoutScopes.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
// Scenarios are never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Embedded.Tests.PerformanceFixtureFx11.h"
#include "Embedded.Tests.PerformanceFixtureFx12.h"
#pragma warning(pop)
#include "GraphicsFixture.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/MeasureCache.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <DxUi/Diagnostics.h>
#include <DxUi/Embedded.h>
#include <wil/resource.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>
#include <format>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The W6.3 gate on its fixtures, window host, WARP (Tests/README.md, "A gate assertion"):
// - FX12 form-layout "value": one Label's text changes, its size unchanged. A preparation pass enters at most the Label's
//   ancestor chain (the Label, its row, its section, the column, the ScrollPanel and the root: 6 controls) and arranges no
//   intrinsic owner (the row, section and column FlexPanels).
// - FX12 typography-120 "move": 500 typed Labels move 1 DIP and back, 1,000 position-only moves: 0 text layouts created.
// - FX11 "tree-expand-*": a folder of 6 rows opens: its first frame creates text layouts for those 6 newly shown rows at most.
//   The animation frames that follow are an open clause (see the test).
namespace
{
using namespace PerformanceFixtures;

// The value Label of FX12's form-layout variants and its ancestors (Fx12::Scene::BuildFormLayout).
constexpr uint64_t kValueLabelChain = 6u;

void PrintLine(const std::string& text)
{
    std::cerr << text;
}

[[nodiscard]] CounterSummary PhaseSummary(const RunRecord& run, std::string_view phase, std::string_view counter)
{
    return Summarize(run.Phase(phase), counter);
}

void TestFx12SameSizeLabelTextStaysInItsAncestorChain()
{
#if defined(_DEBUG)
    constexpr std::array kVariants{"form-layout"};
#else
    constexpr std::array kVariants{"form-layout", "form-layout-10k"};
#endif
    for (const char* name : kVariants)
    {
        const Variant* variant = Fx12::kDefinition.FindVariant(name);
        Require(variant != nullptr, "FX12 declares its form-layout variants");
        // Debug builds compare every pruned pass of the run with a whole layout (invisible to the counters read below).
        const bool previous  = DxUi::Detail::LayoutScopeVerificationEnabled();
        const bool verifying = DxUi::Detail::SetLayoutScopeVerificationForTest(true);
        const RunRecord run  = RunWindowFixture(Fx12::kDefinition, *variant);
        static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(previous));
        uint64_t mismatches = 0u;
        for (const auto& phase : Fx12::kPhases)
            mismatches += PhaseSummary(run, phase.name, "layout.scopeVerifyMismatches").total;
        PrintLine(std::format("    [W6.3] FX12 {} layout verification {}: {} mismatches\n", name, verifying ? "on" : "not in this build", mismatches));
        Require(mismatches == 0u, "W6.3 FX12: every pruned pass equals a whole layout");
        const auto visits   = PhaseSummary(run, "value", "frame.treeVisitsPreparation");
        const auto arranged = PhaseSummary(run, "value", "layout.intrinsicArrangements");
        const auto children = PhaseSummary(run, "value", "layout.arrangedChildren");
        const auto measures = PhaseSummary(run, "value", "layout.measureOverrideExecutions");
        PrintLine(std::format("    [W6.3] FX12 {} value (window), per step: preparation visits {}-{}, intrinsic arrangements {}-{}, arranged children "
                              "{}-{}, measure executions {}-{}\n",
                              name,
                              visits.minimum,
                              visits.maximum,
                              arranged.minimum,
                              arranged.maximum,
                              children.minimum,
                              children.maximum,
                              measures.minimum,
                              measures.maximum));
        // The same run with layout scopes off (the whole-tree walk and the eager invalidation of the base), for the record: the
        // level-by-level check must not measure more than the eager pass when a size does change ("size", "width").
        DxUi::Detail::SetLayoutScopePruningForTest(false);
        const RunRecord eager = RunWindowFixture(Fx12::kDefinition, *variant);
        DxUi::Detail::SetLayoutScopePruningForTest(true);
        for (const char* phase : {"value", "size", "width"})
        {
            const auto scoped = PhaseSummary(run, phase, "layout.measureOverrideExecutions").total;
            const auto whole  = PhaseSummary(eager, phase, "layout.measureOverrideExecutions").total;
            PrintLine(std::format("    [W6.3] FX12 {} {}: measure executions {} (scopes off {}), intrinsic arrangements {} ({}), arranged children {} ({}), "
                                  "preparation visits {} ({})\n",
                                  name,
                                  phase,
                                  scoped,
                                  whole,
                                  PhaseSummary(run, phase, "layout.intrinsicArrangements").total,
                                  PhaseSummary(eager, phase, "layout.intrinsicArrangements").total,
                                  PhaseSummary(run, phase, "layout.arrangedChildren").total,
                                  PhaseSummary(eager, phase, "layout.arrangedChildren").total,
                                  PhaseSummary(run, phase, "frame.treeVisitsPreparation").total,
                                  PhaseSummary(eager, phase, "frame.treeVisitsPreparation").total));
            Require(scoped <= whole, "W6.3 FX12: layout scopes measure no more than the whole-tree pass");
        }
        Require(visits.maximum <= kValueLabelChain, "W6.3 FX12: a same-size Label text change visits at most its ancestor chain");
        Require(arranged.total == 0u && children.total == 0u, "W6.3 FX12: a same-size Label text change arranges no ancestor");
        // The size phase (the Label grows and shrinks) must still lay its row out again.
        Require(PhaseSummary(run, "size", "layout.intrinsicArrangements").minimum > 0u, "W6.3 FX12: a Label whose size changes lays its ancestors out");
    }
}

void TestFx12PositionOnlyMovesCreateNoTextLayout()
{
    for (const char* name : {"default", "typography-120"})
    {
        const Variant* variant = Fx12::kDefinition.FindVariant(name);
        Require(variant != nullptr, "FX12 declares its dense-screen variants");
        const RunRecord run = RunWindowFixture(Fx12::kDefinition, *variant);
        const auto created  = PhaseSummary(run, "move", "resources.textLayout.created");
        const auto implicit = PhaseSummary(run, "move", "resources.implicitTextLayout.created");
        const auto paints   = PhaseSummary(run, "move", "frame.paintExecutions");
        const auto prepared = PhaseSummary(run, "move", "frame.treeVisitsPreparation");
        PrintLine(std::format("    [W6.3] FX12 {} move (window), {} steps: text layouts created {} (per step {}-{}), implicit {}, paints {}, preparation "
                              "visits {}\n",
                              name,
                              run.Phase("move").steps.size(),
                              created.total,
                              created.minimum,
                              created.maximum,
                              implicit.total,
                              paints.total,
                              prepared.total));
        // typography-120's typed Trees draw their rows through DrawText on every frame (W2.8), moved or not: a move step may add
        // no implicit layout beyond what an unchanged full frame draws.
        const auto still = PhaseSummary(run, "full", "resources.implicitTextLayout.created");
        Require(paints.minimum > 0u, "W6.3 FX12: every move step repaints the moved Labels");
        Require(created.total == 0u && implicit.maximum <= still.maximum, "W6.3 FX12: position-only moves create no text layout");
    }
}

void TestFx11TreeExpandCreatesLayoutsOnlyForNewRows()
{
    // A sliding row draws its strings at its nominal box size (the stable layout box), so it hits its one layout in every frame:
    // over the whole window an expand creates layouts for its 6 newly shown rows and nothing else, and a collapse only for the
    // strings that come into view and were not still retained: the rows below that slide up into the 6 places the removed rows
    // leave, and the chevron's other glyph (which of them the table still held from earlier phases differs with the rate). With
    // W9.5's region release on (as shipped) and off.
    constexpr uint64_t kNewRows = Fx11::MotionTreeModel::kChildren;
    for (const bool regionRelease : {true, false})
    {
        DxUi::Detail::SetTextLayoutRegionReleaseForTest(regionRelease);
        const RunRecord run = RunWindowFixture(Fx11::kDefinition, Fx11::kVariants[0]);
        DxUi::Detail::SetTextLayoutRegionReleaseForTest(true);
        for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
            for (const Fx11::Transition transition : {Fx11::Transition::TreeExpand, Fx11::Transition::TreeCollapse})
            {
                const size_t phase   = Fx11::PhaseIndex(rate, transition);
                const auto& record   = run.phases[phase];
                const auto created   = Summarize(record, "resources.textLayout.created");
                const auto implicit  = Summarize(record, "resources.implicitTextLayout.created");
                const auto hits      = Summarize(record, "text.textLayoutCacheHits");
                const auto misses    = Summarize(record, "text.textLayoutCacheMisses");
                const uint64_t first = record.steps.empty() ? 0u : CounterValue(record.steps.front(), "resources.textLayout.created").value_or(0u);
                // W6.5: the expander glyph, held as glyph runs, rotates over the transition: its layout is rebuilt once and kept.
                const uint64_t rebuilt = Summarize(record, "text.textGlyphRunRebuilds").total;
                PrintLine(std::format("    [W6.3] FX11 {} (window, region release {}): text layouts created {} (first step {}, {} rebuilt from glyph runs), "
                                      "table hits {}, misses {}, implicit {}\n",
                                      Fx11::kPhases[phase].name,
                                      regionRelease ? "on" : "off",
                                      created.total,
                                      first,
                                      rebuilt,
                                      hits.total,
                                      misses.total,
                                      implicit.total));
                Require(implicit.total == 0u, "W6.3 FX11: the Tree transitions draw no text through DrawText");
                Require(rebuilt <= 1u, "W6.5 FX11: at most the rotating expander glyph rebuilds its layout from glyph runs, once");
                // W5.5: the new rows slide out from under their parent, so each is laid out in the frame it first shows (the
                // toggle's frame shows none of them yet): over the window, its newly shown rows' layouts and nothing else.
                if (transition == Fx11::Transition::TreeExpand)
                    Require(created.total == kNewRows + rebuilt && first <= kNewRows,
                            "W6.3 FX11: a Tree expand creates text layouts for its newly shown rows only, over the animation");
                else
                    Require(created.total <= kNewRows + 1u + rebuilt && first == 0u,
                            "W6.3 FX11: a Tree collapse creates layouts only for the strings that come into view");
            }
    }
}
} // namespace

namespace
{
using namespace DxUi;

// outer (vertical FlexPanel) > middle (vertical FlexPanel) > row (horizontal FlexPanel) > the Label and a Button. The Label
// keeps a 160 DIP minimum width unless `options` says otherwise. Owns its tree: moved, never copied.
// Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct Chain
{
    std::unique_ptr<FlexPanel> owned;
    FlexPanel* outer  = nullptr;
    FlexPanel* middle = nullptr;
    FlexPanel* row    = nullptr;
    Label* label      = nullptr;
};
#pragma warning(pop)
[[nodiscard]] Chain BuildChain(std::wstring text, const FlexChildOptions& options)
{
    Chain chain;
    chain.owned  = std::make_unique<FlexPanel>();
    chain.outer  = chain.owned.get();
    chain.middle = chain.outer->AddChild<FlexPanel>();
    chain.row    = chain.middle->AddChild<FlexPanel>();
    static_cast<void>(chain.row->SetOrientation(StackOrientation::Horizontal));
    static_cast<void>(chain.row->SetGap(6.0f));
    chain.label = chain.row->AddChild<Label>(std::move(text));
    chain.label->SetMultiline(true);
    RequireSucceeded(chain.row->SetChildOptions(chain.label, options), "the Label's options");
    chain.row->AddChild<Button>(L"After");
    return chain;
}
[[nodiscard]] DesiredSize MeasureAt(const Control& control, ControlHost& host, float width)
{
    DesiredSize size;
    RequireSucceeded(control.Measure(MeasureContext{host}, LayoutConstraints::AtMost(width, std::nullopt), size), "measure");
    return size;
}
[[nodiscard]] bool Same(const DesiredSize& a, const DesiredSize& b) noexcept
{
    return a.sizeDip.width == b.sizeDip.width && a.sizeDip.height == b.sizeDip.height && a.overflow == b.overflow && a.baselineDip == b.baselineDip;
}

// Addition A of W6.3: an assignment's effect reaches its ancestors before any measurement reads them. The parent and the
// control two levels up, measured in the same call stack as the assignment, answer what a fresh tree with the new text
// answers: for a size that changed, one that did not, a Label arranged at a declared size (a layout root: the row never reads
// its measure), a Label whose width alone is fixed by its constraints (not a root: its height comes from its measure), and a
// tree that is not attached to a host (eager, as before).
void TestAssignmentReachesAncestorsBeforeAnyMeasureReadsThem()
{
    constexpr float kWidth = 420.0f;
    const FlexChildOptions minimum{.constraints = {.minimumDip = D2D1::SizeF(160.0f, 0.0f)}};
    const FlexChildOptions declared{.explicitSizeDip = D2D1::SizeF(110.0f, 24.0f)};
    const FlexChildOptions fixedWidth{.constraints = {.minimumDip = D2D1::SizeF(110.0f, 0.0f), .maximumWidthDip = 110.0f}};
    struct Case
    {
        const char* name;
        FlexChildOptions options;
        const wchar_t* before;
        const wchar_t* after;
        bool attached;
        bool cutoff; // the queued invalidation stops at the Label
    };
    const std::array cases{
        Case{"same size", minimum, L"Value 1", L"Value 2", true, true},
        Case{"different size", minimum, L"Value", L"A caption long enough to need more than the minimum width of the label", true, false},
        Case{"declared size", declared, L"Short", L"A caption long enough to wrap inside a declared width, twice over at least", true, true},
        Case{"fixed width only", fixedWidth, L"Short", L"A caption long enough to wrap inside a fixed width, twice over at least", true, false},
        Case{"detached", minimum, L"Value", L"A caption long enough to need more than the minimum width of the label", false, false},
    };
    for (const Case& test : cases)
    {
        ControlHost host;
        Chain chain            = BuildChain(test.before, test.options);
        FlexPanel* const outer = chain.outer;
        if (test.attached)
            host.SetRoot(std::move(chain.owned));
        const DesiredSize outerBefore  = MeasureAt(*outer, host, kWidth);
        const DesiredSize middleBefore = MeasureAt(*chain.middle, host, kWidth);
        const Detail::WorkCounterScope scope;
        chain.label->SetText(test.after);
        const DesiredSize middleAfter = MeasureAt(*chain.middle, host, kWidth);
        const DesiredSize outerAfter  = MeasureAt(*outer, host, kWidth);
        const auto cutoffs            = scope.Delta().layout.measureCutoffs;
        ControlHost freshHost;
        Chain fresh = BuildChain(test.after, test.options);
        freshHost.SetRoot(std::move(fresh.owned));
        const DesiredSize middleFresh = MeasureAt(*fresh.middle, freshHost, kWidth);
        const DesiredSize outerFresh  = MeasureAt(*fresh.outer, freshHost, kWidth);
        PrintLine(std::format("    [W6.3] {}: outer {}x{} -> {}x{} (fresh {}x{}), {} cutoffs\n",
                              test.name,
                              outerBefore.sizeDip.width,
                              outerBefore.sizeDip.height,
                              outerAfter.sizeDip.width,
                              outerAfter.sizeDip.height,
                              outerFresh.sizeDip.width,
                              outerFresh.sizeDip.height,
                              cutoffs));
        Require(Same(middleAfter, middleFresh) && Same(outerAfter, outerFresh), "W6.3: a measurement right after an assignment sees the new size");
        if (test.cutoff)
            Require(cutoffs >= 1u && Same(outerBefore, outerAfter) && Same(middleBefore, middleAfter),
                    "W6.3: a size that held stops the invalidation at the Label and leaves the ancestors' sizes");
        else
            Require(! Same(outerBefore, outerAfter), "W6.3: the case changes the ancestors' size");
        if (! test.attached)
            Require(cutoffs == 0u, "W6.3: a control without a host invalidates its ancestors at once");
    }
}

// The verification seam (Debug and ASan Debug): a pruned pass's bounds equal a whole layout's, and its negative control, a
// cutoff taken without its check, is caught as a mismatch.
void TestLayoutScopeVerificationCatchesAWrongCutoff()
{
    const bool previous = Detail::LayoutScopeVerificationEnabled();
    if (! Detail::SetLayoutScopeVerificationForTest(true))
    {
        PrintLine("    [W6.3] layout scope verification: not in this build\n");
        return;
    }
    const auto restore = wil::scope_exit([previous]
    {
        static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previous));
        Detail::SetLayoutCutoffUncheckedForTest(false);
    });
    GraphicsFixture graphics;
    RequireSucceeded(graphics.Create(), "W6.3 WARP fixture");
    std::shared_ptr<GraphicsDevice> device;
    RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "W6.3 graphics pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(device, StoppedTestClock()), "W6.3 embedded attach");
    Chain chain        = BuildChain(L"Value 1", FlexChildOptions{.constraints = {.minimumDip = D2D1::SizeF(160.0f, 0.0f)}});
    FlexPanel* outer   = chain.outer;
    Label* const label = chain.label;
    view.Controls().SetRoot(std::move(chain.owned));
    outer->SetBounds(D2D1::RectF(0.0f, 0.0f, 420.0f, 300.0f));
    const auto prepare = [&] { RequireSucceeded(view.Prepare(420u, 300u, 96.0f), "W6.3 preparation"); };
    prepare();
    const Detail::WorkCounterScope scope;
    for (const wchar_t* text : {L"Value 2", L"A caption long enough to need more than the minimum width of the label", L"Value 3"})
    {
        label->SetText(text);
        prepare();
    }
    const auto clean = scope.Delta().layout.scopeVerifyMismatches;
    Detail::SetLayoutCutoffUncheckedForTest(true);
    label->SetText(L"Another caption long enough to need more than the minimum width, and longer still than the first");
    prepare();
    const auto wrong = scope.Delta().layout.scopeVerifyMismatches - clean;
    PrintLine(std::format("    [W6.3] layout scope verification: {} mismatches on the script, {} with the unchecked cutoff\n", clean, wrong));
    Require(clean == 0u, "W6.3: every pruned pass equals a whole layout");
    Require(wrong > 0u, "W6.3: the verification sees a cutoff taken without its check");
    view.Controls().SetRoot(nullptr);
}

// An embedded view on WARP, on the heap: several hosts at once, sized through Prepare (the host sets its root's bounds).
// Moved, never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct View
{
    GraphicsFixture graphics;
    std::shared_ptr<GraphicsDevice> device;
    EmbeddedHost view;
    UINT width  = 800u;
    UINT height = 600u;
    float dpi   = 96.0f;
    View()
    {
        RequireSucceeded(graphics.Create(), "W6.3 WARP fixture");
        RequireSucceeded(GraphicsDevice::Create(graphics.device.get(), device), "W6.3 graphics pool");
        RequireSucceeded(view.Attach(device, StoppedTestClock()), "W6.3 embedded attach");
    }
    ~View()
    {
        view.Controls().SetRoot(nullptr);
    }
    void Prepare()
    {
        RequireSucceeded(view.Prepare(width, height, dpi), "W6.3 preparation");
    }
    // Prepares until the view asks for nothing more (a pass a callback superseded, or one allocation retry), at most 8 turns.
    void Settle()
    {
        for (int turn = 0; turn < 8; ++turn)
        {
            Prepare();
            if (! view.NeedsPreparation())
                return;
        }
    }
};
#pragma warning(pop)

[[nodiscard]] std::string RectText(const D2D1_RECT_F& r)
{
    return std::format("({}, {}, {}, {})", r.left, r.top, r.right, r.bottom);
}

[[nodiscard]] bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// Runs `body` with layout scopes on or off (off: the whole-tree walk and the eager invalidation of the base).
template <typename Body> void WithScopes(bool scoped, Body&& body)
{
    Detail::SetLayoutScopePruningForTest(scoped);
    const auto restore = wil::scope_exit([] { Detail::SetLayoutScopePruningForTest(true); });
    body();
}

constexpr const wchar_t* kWrappingText = L"A caption long enough to wrap at a narrow width, twice over at the very least";

// Finding 1 of W6.3 (class: a slot answering queries it does not store). A control whose result does not depend on
// the maximum (single-line text) fills a slot that answers every maximum but stores the first one. Laid out at 1000, then at
// 150 (answered by that slot), an assignment that makes it depend on the maximum was checked at 1000 only, held there, and
// stopped: the control kept its single-line bounds at 150. For each control type that declares MeasureDependsOnMaximum()
// false in some state, and each setter that flips it: the bounds equal a fresh tree's and the eager pass's.
void TestMaximumIndependentSlotNeverStopsAFlipToWrapping()
{
    struct Case
    {
        const char* name;
        Control* (*add)(FlexPanel& parent, bool flipped);
        void (*flip)(Control& control);
    };
    const std::array cases{
        Case{"Label multiline",
             [](FlexPanel& parent, bool flipped) -> Control*
    {
        auto* label = parent.AddChild<Label>(kWrappingText);
        label->SetMultiline(flipped);
        return label;
    },
             [](Control& control) { static_cast<Label&>(control).SetMultiline(true); }},
        Case{"Button multiline",
             [](FlexPanel& parent, bool flipped) -> Control*
    {
        auto* button = parent.AddChild<Button>(kWrappingText);
        button->SetMultiline(flipped);
        return button;
    },
             [](Control& control) { static_cast<Button&>(control).SetMultiline(true); }},
        Case{"Button variant",
             [](FlexPanel& parent, bool flipped) -> Control*
    {
        auto* button = parent.AddChild<Button>(kWrappingText);
        button->SetMultiline(true);
        button->SetVariant(flipped ? ButtonVariant::Standard : ButtonVariant::DropDown);
        return button;
    },
             [](Control& control) { static_cast<Button&>(control).SetVariant(ButtonVariant::Standard); }},
        Case{"Checkbox multiline",
             [](FlexPanel& parent, bool flipped) -> Control*
    {
        auto* box = parent.AddChild<Checkbox>(kWrappingText);
        box->SetMultiline(flipped);
        return box;
    },
             [](Control& control) { static_cast<Checkbox&>(control).SetMultiline(true); }},
        Case{"TextField multiline",
             [](FlexPanel& parent, bool flipped) -> Control*
    {
        auto* field = parent.AddChild<TextField>(kWrappingText);
        field->SetMultiline(flipped);
        return field;
    },
             [](Control& control) { static_cast<TextField&>(control).SetMultiline(true); }},
    };
    const bool previous = Detail::LayoutScopeVerificationEnabled();
    const auto restore  = wil::scope_exit([previous] { static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previous)); });
    // The trace of the scoped run: each measurement of the control while the flip resolves (maximum width; "hit" when the
    // cache answered).
    static const Control* s_traced = nullptr;
    static std::string s_trace;
    void* previousContext       = nullptr;
    const auto previousObserver = Detail::SetMeasureProbeObserverForTest(
        [](const Detail::MeasureProbe& probe, void*) noexcept
    {
        if (probe.control == s_traced)
            s_trace += std::format(" {}{}", probe.constraints.maximumWidthDip.value_or(-1.0f), probe.executed ? "" : "(hit)");
    },
        nullptr,
        &previousContext);
    const auto restoreObserver = wil::scope_exit([&]
    {
        s_traced = nullptr;
        static_cast<void>(Detail::SetMeasureProbeObserverForTest(previousObserver, previousContext, nullptr));
    });
    for (const Case& test : cases)
    {
        std::array<D2D1_RECT_F, 2> flippedBounds{};
        uint64_t mismatches = 0u;
        for (const bool scoped : {true, false})
            WithScopes(scoped,
                       [&]
            {
                static_cast<void>(Detail::SetLayoutScopeVerificationForTest(scoped));
                auto view     = std::make_unique<View>();
                auto root     = std::make_unique<FlexPanel>();
                Control* item = test.add(*root, false);
                view->view.Controls().SetRoot(std::move(root));
                view->width = 1000u;
                view->Prepare();
                view->width = 150u;
                view->Prepare();
                const Detail::WorkCounterScope scope;
                if (scoped)
                    s_trace.clear();
                s_traced = scoped ? item : nullptr;
                test.flip(*item);
                view->Prepare();
                s_traced                        = nullptr;
                flippedBounds[scoped ? 0u : 1u] = item->GetBounds();
                if (scoped)
                    mismatches = scope.Delta().layout.scopeVerifyMismatches;
                static_cast<void>(Detail::SetLayoutScopeVerificationForTest(false));
            });
        const std::string trace = s_trace;
        D2D1_RECT_F fresh{};
        {
            auto view     = std::make_unique<View>();
            auto root     = std::make_unique<FlexPanel>();
            Control* item = test.add(*root, true);
            view->view.Controls().SetRoot(std::move(root));
            view->width = 150u;
            view->Prepare();
            fresh = item->GetBounds();
        }
        PrintLine(std::format("    [W6.3] {} after a resize from 1000 to 150: {} (eager {}, fresh {}); verification mismatches {}; measures while the flip "
                              "resolved and laid out:{}\n",
                              test.name,
                              RectText(flippedBounds[0]),
                              RectText(flippedBounds[1]),
                              RectText(fresh),
                              mismatches,
                              trace));
        Require(SameRect(flippedBounds[1], fresh), "W6.3: with layout scopes off the flipped control is laid out like a fresh tree");
        Require(SameRect(flippedBounds[0], fresh), "W6.3: a flip to wrapping after a resize lays the control out like a fresh tree");
        Require(mismatches == 0u, "W6.3: the verification finds the flip's pruned pass equal to a whole layout");
    }
}

// A control whose measure the test sets: its height is `value` lines of 10 DIP below 200 DIP of width, one line of 20 DIP at
// 200 and above. Two values thus agree at a wide width and differ at a narrow one. Assigning it defers like any library
// property (Affects::Layout). Identity type, never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class StepControl final : public Control
{
public:
    // `threshold`: the width from which it is one line (200 DIP unless a test says otherwise).
    explicit StepControl(float threshold = 200.0f) noexcept : _threshold(threshold)
    {
    }
    void SetValue(int value) noexcept
    {
        Assign(_value, value, Affects::Layout);
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        const float width = constraints.maximumWidthDip.value_or(1000.0f);
        result.sizeDip    = D2D1::SizeF((std::min)(width, 120.0f), width < _threshold ? 10.0f * static_cast<float>(_value) : 20.0f);
        return S_OK;
    }

private:
    float _threshold = 200.0f;
    int _value       = 1;
};
#pragma warning(pop)

// The soundness rule of the cutoff check (finding 4): it checks only the slots the current layout consumed. A slot it does
// not check must not stay servable, nor any ancestor slot computed from it. Here the control is laid out at 150 (its parent's
// measure and arrangement store slots at 150, and the root's measure of the parent too), then at 600, and its value changes
// to one that agrees at 600 and differs at 150: the check sees no change at 600 and stops. When the width returns to 150, the
// parent's slot at 150, computed from the old value, must not answer: the control and its parent are laid out like a fresh
// tree.
void TestUncheckedSlotsDoNotStayServable()
{
    std::array<D2D1_RECT_F, 3> control{};
    std::array<D2D1_RECT_F, 3> parent{};
    std::array<uint64_t, 3> cutoffs{};
    for (const int run : {0, 1, 2}) // scoped, eager, fresh
        WithScopes(run != 1,
                   [&]
        {
            auto view   = std::make_unique<View>();
            auto root   = std::make_unique<FlexPanel>();
            auto* panel = root->AddChild<FlexPanel>();
            auto* step  = panel->AddChild<StepControl>();
            panel->AddChild<Label>(L"Below");
            view->view.Controls().SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            view->width = 150u;
            view->Prepare();
            if (run != 2)
            {
                view->width = 600u;
                view->Prepare();
                const Detail::WorkCounterScope scope;
                step->SetValue(5);
                view->Prepare();
                cutoffs[static_cast<size_t>(run)] = scope.Delta().layout.measureCutoffs;
                view->width                       = 150u;
                view->Prepare();
            }
            control[static_cast<size_t>(run)] = step->GetBounds();
            parent[static_cast<size_t>(run)]  = panel->GetBounds();
        });
    PrintLine(std::format("    [W6.3] value changed at 600, width back to 150: control {} parent {} ({} cutoffs); eager {} {}; fresh {} {}\n",
                          RectText(control[0]),
                          RectText(parent[0]),
                          cutoffs[0],
                          RectText(control[1]),
                          RectText(parent[1]),
                          RectText(control[2]),
                          RectText(parent[2])));
    Require(cutoffs[0] >= 1u, "W6.3: the value change holds at 600 and stops at the control");
    Require(SameRect(control[1], control[2]) && SameRect(parent[1], parent[2]), "W6.3: the eager pass equals a fresh tree");
    Require(SameRect(control[0], control[2]) && SameRect(parent[0], parent[2]), "W6.3: no slot computed from the old value answers once the width returns");
}

// Finding 4 (cost): a resolution re-measures no more than the eager pass would for the same edit. A plain Panel root holds a
// FlexPanel whose bounds the application sets through one to four widths (a window resize forwarded to its content), with a
// multiline Label; ten text changes of the same size follow. The check measured every recorded width (40 against 10).
void TestCutoffCheckMeasuresNoMoreThanTheEagerPass()
{
    std::wstring words;
    for (int index = 0; index < 60; ++index)
        words += L"word ";
    constexpr std::array<float, 4> widths{300.0f, 400.0f, 500.0f, 600.0f};
    for (size_t widthCount = 1u; widthCount <= widths.size(); ++widthCount)
    {
        std::array<uint64_t, 2> executions{};
        std::array<D2D1_RECT_F, 2> bounds{};
        for (const bool scoped : {true, false})
            WithScopes(scoped,
                       [&]
            {
                auto view   = std::make_unique<View>();
                auto root   = std::make_unique<Panel>();
                auto* flex  = root->AddChild<FlexPanel>();
                auto* label = flex->AddChild<Label>(L"Value 2 " + words);
                label->SetMultiline(true);
                view->view.Controls().SetRoot(std::move(root));
                for (size_t index = 0u; index < widthCount; ++index)
                {
                    flex->SetBounds(D2D1::RectF(0.0f, 0.0f, widths[index], 590.0f));
                    view->Prepare();
                }
                uint64_t total = 0u;
                for (int step = 0; step < 10; ++step)
                {
                    const Detail::WorkCounterScope scope;
                    label->SetText(std::format(L"Value {} ", 3 + (step % 6)) + words);
                    view->Prepare();
                    total += scope.Delta().layout.measureOverrideExecutions;
                }
                executions[scoped ? 0u : 1u] = total;
                bounds[scoped ? 0u : 1u]     = label->GetBounds();
            });
        PrintLine(std::format("    [W6.3] {} widths, ten same-size text changes: {} MeasureOverride runs (eager {}); Label {} (eager {})\n",
                              widthCount,
                              executions[0],
                              executions[1],
                              RectText(bounds[0]),
                              RectText(bounds[1])));
        Require(SameRect(bounds[0], bounds[1]), "W6.3: the scoped and eager passes agree");
        Require(executions[0] <= executions[1], "W6.3: the cutoff check measures no more than the eager pass");
    }
}

// Finding 2 of W6.3 (class: a per-host queue entry against a per-control flag). A Label's text is assigned in host A
// (queued there); its section moves into a PageHost of host B, and its text is assigned again (queued in B). A's stale entry
// consumed the deferral that belonged to B's entry, so B never laid the section out again. Cases: moved and assigned again,
// moved only, moved back to A, destroyed while queued, and host A destroyed with its stale entry; the same-host reattachment
// stays as it was. Each ends like a fresh tree in the host that holds the Label.
void TestQueuedControlMovedBetweenHostsKeepsItsDeferral()
{
    const wchar_t* const kFinal = L"A much longer caption that needs a lot more width than before";
    enum class Move
    {
        AssignedAgainInB,
        MovedOnly,
        HostADestroyed,
        DestroyedWhileQueued,
        ReattachedToA,
    };
    for (const Move move : {Move::AssignedAgainInB, Move::MovedOnly, Move::HostADestroyed, Move::DestroyedWhileQueued, Move::ReattachedToA})
    {
        D2D1_RECT_F moved{};
        D2D1_RECT_F fresh{};
        const wchar_t* expected = move == Move::MovedOnly || move == Move::HostADestroyed ? L"Short 2" : kFinal;
        {
            auto viewA    = std::make_unique<View>();
            auto viewB    = std::make_unique<View>();
            auto rootA    = std::make_unique<FlexPanel>();
            FlexPanel* fa = rootA.get();
            auto* section = fa->AddChild<FlexPanel>();
            static_cast<void>(section->SetOrientation(StackOrientation::Horizontal));
            auto* label = section->AddChild<Label>(L"Short");
            section->AddChild<Button>(L"After");
            auto* pagesA = fa->AddChild<PageHost>();
            RequireSucceeded(fa->SetChildOptions(pagesA, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 60.0f)}), "page options");
            viewA->view.Controls().SetRoot(std::move(rootA));
            viewA->Prepare();
            auto rootB    = std::make_unique<FlexPanel>();
            FlexPanel* fb = rootB.get();
            auto* pagesB  = fb->AddChild<PageHost>();
            RequireSucceeded(fb->SetChildOptions(pagesB, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 60.0f)}), "page options");
            viewB->view.Controls().SetRoot(std::move(rootB));
            viewB->Prepare();
            label->SetText(L"Short 2"); // queued in A
            std::unique_ptr<Control> taken = fa->TakeChild(0u);
            static_cast<void>(fa->CompactChildren());
            if (move == Move::DestroyedWhileQueued)
            {
                taken.reset();
                viewA->Prepare(); // the Label is gone: host A resolves a dead entry
                auto* replacement = fb->AddChild<FlexPanel>();
                static_cast<void>(replacement->SetOrientation(StackOrientation::Horizontal));
                label = replacement->AddChild<Label>(kFinal);
                replacement->AddChild<Button>(L"After");
                std::unique_ptr<Control> again = fb->TakeChild(1u);
                static_cast<void>(fb->CompactChildren());
                pagesB->SetPage(std::move(again));
                viewB->Prepare();
            }
            else if (move == Move::ReattachedToA)
            {
                pagesB->SetPage(std::move(taken));
                viewB->Prepare();
                label->SetText(L"Short 3"); // queued in B
                pagesB->SetPage(nullptr);   // destroyed with B's entry queued
                // A new section in A, queued, moved within A and queued again before A prepares.
                auto* section2 = fa->AddChild<FlexPanel>();
                static_cast<void>(section2->SetOrientation(StackOrientation::Horizontal));
                label = section2->AddChild<Label>(L"Short");
                section2->AddChild<Button>(L"After");
                viewA->Prepare();
                label->SetText(L"Short 2");
                std::unique_ptr<Control> again = fa->TakeChild(fa->GetChildren().size() - 1u);
                static_cast<void>(fa->CompactChildren());
                pagesA->SetPage(std::move(again));
                label->SetText(kFinal);
                viewB->Prepare();
                viewA->Prepare();
            }
            else
            {
                pagesB->SetPage(std::move(taken));
                viewB->Prepare();
                if (move == Move::AssignedAgainInB)
                    label->SetText(kFinal); // queued in B
                if (move == Move::HostADestroyed)
                    viewA.reset(); // its stale entry goes with it
                else
                    viewA->Prepare();
                viewB->Prepare();
            }
            moved = label->GetBounds();
        }
        {
            auto view    = std::make_unique<View>();
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* f = root.get();
            auto* pages  = f->AddChild<PageHost>();
            RequireSucceeded(f->SetChildOptions(pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 60.0f)}), "page options");
            auto* section = f->AddChild<FlexPanel>();
            static_cast<void>(section->SetOrientation(StackOrientation::Horizontal));
            auto* label = section->AddChild<Label>(expected);
            section->AddChild<Button>(L"After");
            view->view.Controls().SetRoot(std::move(root));
            view->Prepare();
            std::unique_ptr<Control> taken = f->TakeChild(1u);
            static_cast<void>(f->CompactChildren());
            pages->SetPage(std::move(taken));
            view->Prepare();
            fresh = label->GetBounds();
        }
        PrintLine(
            std::format("    [W6.3] queued Label moved between hosts (case {}): {} (fresh {})\n", static_cast<int>(move), RectText(moved), RectText(fresh)));
        Require(SameRect(moved, fresh), "W6.3: a control moved between hosts with a queued invalidation is laid out like a fresh tree");
    }
}

// The same-host control of finding 2: queued, moved to a PageHost of the same host and assigned again.
void TestQueuedControlReattachedToItsHostKeepsItsDeferral()
{
    auto view     = std::make_unique<View>();
    auto root     = std::make_unique<FlexPanel>();
    FlexPanel* fa = root.get();
    auto* section = fa->AddChild<FlexPanel>();
    static_cast<void>(section->SetOrientation(StackOrientation::Horizontal));
    auto* label = section->AddChild<Label>(L"Short");
    section->AddChild<Button>(L"After");
    auto* pages = fa->AddChild<PageHost>();
    RequireSucceeded(fa->SetChildOptions(pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 60.0f)}), "page options");
    view->view.Controls().SetRoot(std::move(root));
    view->Prepare();
    label->SetText(L"Short 2");
    std::unique_ptr<Control> taken = fa->TakeChild(0u);
    pages->SetPage(std::move(taken));
    label->SetText(L"A much longer caption that needs a lot more width than before");
    view->Prepare();
    DesiredSize desired;
    RequireSucceeded(label->Measure(MeasureContext{view->view.Controls()}, LayoutConstraints::AtMost(700.0f, std::nullopt), desired), "measure");
    const auto bounds = label->GetBounds();
    PrintLine(std::format("    [W6.3] queued Label reattached to its host: {} (desired width {})\n", RectText(bounds), desired.sizeDip.width));
    Require(bounds.right - bounds.left >= desired.sizeDip.width, "W6.3: the Label is arranged at its new width");
}

// Finding 3 of W6.3 (class: a container that reads a child other than through Control::Measure). FormPanel reads
// its fields through FormField::MeasureForLayout and StageLayout, so a field's own cache holds only what the application
// asked. After the application measured a field, an assignment to its label climbed to the field, found the application's
// query unchanged and stopped: the FormPanel's shared label column kept its old width. The trace counts the field's own
// Control::Measure calls during the FormPanel's preparation (none: the cache never sees its parent's reads).
void TestFormFieldMeasuredByApplicationLaysItsFormOutAgain()
{
    const wchar_t* const kLonger = L"A considerably longer label";
    struct Result
    {
        D2D1_RECT_F label{};
        D2D1_RECT_F editor{};
        D2D1_RECT_F other{};
    };
    static const Control* s_field   = nullptr;
    static uint64_t s_fieldMeasures = 0u;
    void* previousContext           = nullptr;
    const auto previousObserver     = Detail::SetMeasureProbeObserverForTest(
        [](const Detail::MeasureProbe& probe, void*) noexcept
    {
        if (probe.control == s_field)
            ++s_fieldMeasures;
    },
        nullptr,
        &previousContext);
    const auto restoreObserver = wil::scope_exit([&]
    {
        s_field = nullptr;
        static_cast<void>(Detail::SetMeasureProbeObserverForTest(previousObserver, previousContext, nullptr));
    });
    const auto run             = [&](bool applicationMeasures, bool fresh, uint64_t* preparationMeasures)
    {
        auto view   = std::make_unique<View>();
        auto root   = std::make_unique<FormPanel>();
        auto* panel = root.get();
        RequireSucceeded(panel->SetLabelPlacement(LabelPlacement::Beside), "beside");
        FormField* first  = panel->AddField(L"a", fresh ? kLonger : L"Name");
        FormField* second = panel->AddField(L"b", L"Address");
        first->AddEditor<TextField>(L"x");
        second->AddEditor<TextField>(L"y");
        view->view.Controls().SetRoot(std::move(root));
        view->Prepare();
        if (! fresh)
        {
            if (applicationMeasures)
            {
                DesiredSize desired;
                RequireSucceeded(first->Measure(MeasureContext{view->view.Controls()}, LayoutConstraints::AtMost(400.0f, std::nullopt), desired),
                                 "app measure");
            }
            first->GetLabelControl()->SetText(kLonger);
            s_field         = first;
            s_fieldMeasures = 0u;
            view->Prepare();
            s_field = nullptr;
            if (preparationMeasures)
                *preparationMeasures = s_fieldMeasures;
        }
        return Result{first->GetLabelControl()->GetBounds(), first->GetEditor()->GetBounds(), second->GetEditor()->GetBounds()};
    };
    const Result fresh   = run(false, true, nullptr);
    uint64_t measures    = 0u;
    const Result after   = run(true, false, &measures);
    const Result without = run(false, false, nullptr);
    PrintLine(std::format("    [W6.3] FormField measured by the application, then its label longer: label {} editor {} other editor {} (fresh {} {} {}); "
                          "the field's own measures during the form's preparation: {}\n",
                          RectText(after.label),
                          RectText(after.editor),
                          RectText(after.other),
                          RectText(fresh.label),
                          RectText(fresh.editor),
                          RectText(fresh.other),
                          measures));
    Require(SameRect(without.label, fresh.label) && SameRect(without.other, fresh.other), "W6.3: without the application's measure the form is laid out again");
    Require(SameRect(after.label, fresh.label) && SameRect(after.editor, fresh.editor) && SameRect(after.other, fresh.other),
            "W6.3: a label assignment after the application measured its FormField lays the form out like a fresh tree");
}

// The content-failure point of W6.3, on a hidden, non-activating native window host (WARP). A native host keeps
// healthy siblings when one control's content preparation fails (Failed), and every later pass that visits that control sees
// it is not ready and cancels a gesture captured under it (PreparePendingPageLayout, pendingOnPath). The pruned walk dropped
// the failed control's mark, so a later pass for a sibling's text did not visit it and the capture stayed. The scoped run
// must do what the whole-tree walk (scopes off, as before caeb1b36d) does: cancel the capture.
// The probe: content preparation always fails, a press captures the pointer as library controls do. Not focusable, so the
// press never moves the native focus. Identity type, never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FailedContentCaptureProbe final : public Control
{
public:
    FailedContentCaptureProbe()
    {
        EnableContentPreparation();
    }
    uint64_t preparations = 0u;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F, bool, UINT) override
    {
        host.CaptureMouse(this);
        return true;
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    HRESULT PrepareContent(ControlHost&) noexcept override
    {
        ++preparations;
        return E_FAIL;
    }
};
#pragma warning(pop)

void TestFailedContentPreparationStaysVisitedByEveryPass()
{
    struct Outcome
    {
        uint64_t visits    = 0u;    // controls the sibling's preparation entered
        uint64_t prepares  = 0u;    // PrepareContent calls on the probe, whole run
        bool held          = false; // the probe held the capture after the press
        bool cancelled     = false; // the sibling's pass cancelled it
        bool failedSettled = false; // the first preparation left no pending content
    };
    // The debug verification runs a second, whole pass after each pruned one: off, so the counts are the pruned pass's own.
    const bool previousVerification = Detail::LayoutScopeVerificationEnabled();
    static_cast<void>(Detail::SetLayoutScopeVerificationForTest(false));
    const auto restoreVerification =
        wil::scope_exit([previousVerification] { static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previousVerification)); });
    const auto run = [](bool scoped)
    {
        Outcome outcome;
        WithScopes(scoped,
                   [&]
        {
            AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true); // never shown: no activation, no focus
            WindowHost& host = window.Host();
            auto root        = std::make_unique<Panel>();
            auto* probe      = root->AddChild<FailedContentCaptureProbe>();
            probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 30.0f));
            auto* column = root->AddChild<FlexPanel>();
            column->SetBounds(D2D1::RectF(0.0f, 40.0f, 200.0f, 90.0f));
            auto* label = column->AddChild<Label>(L"Value");
            host.SetRoot(std::move(root));
            Require(PrepareNativeContentForTests(host), "W6.3: the first native preparation completes");
            outcome.failedSettled = probe->preparations == 1u && ! host.HasPendingContentPreparation();
            bool handled          = false;
            const int x           = static_cast<int>(host.DipsToPixels(40.0f));
            const int y           = static_cast<int>(host.DipsToPixels(15.0f));
            static_cast<void>(host.HandleMessage(window.Hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y), handled));
            outcome.held = host.GetCapturedControl() == probe;
            const Detail::WorkCounterScope scope;
            label->SetText(L"A sibling caption long enough to change the label's size");
            Require(PrepareNativeContentForTests(host), "W6.3: the sibling's native preparation completes");
            outcome.visits    = scope.Delta().frame.treeVisitsPreparation;
            outcome.cancelled = outcome.held && host.GetCapturedControl() != probe;
            outcome.prepares  = probe->preparations;
            if (host.GetCapturedControl() != nullptr)
                host.ReleaseMouseCapture();
        });
        return outcome;
    };
    const Outcome whole  = run(false);
    const Outcome scoped = run(true);
    PrintLine(std::format("    [W6.3] capture under failed content, sibling text pass: scopes off held {} cancelled {} visits {} prepares {} "
                          "settled {}; scopes on held {} cancelled {} visits {} prepares {} settled {}\n",
                          whole.held,
                          whole.cancelled,
                          whole.visits,
                          whole.prepares,
                          whole.failedSettled,
                          scoped.held,
                          scoped.cancelled,
                          scoped.visits,
                          scoped.prepares,
                          scoped.failedSettled));
    Require(whole.failedSettled && scoped.failedSettled, "W6.3: the probe's content failed once and is not retried as pending work");
    Require(whole.held && scoped.held, "W6.3: a press on the failed probe captures the pointer");
    Require(whole.cancelled, "W6.3: the whole-tree walk cancels a capture under failed content");
    Require(scoped.cancelled == whole.cancelled, "W6.3: a pruned pass cancels a capture under failed content as the whole-tree walk does");
    Require(scoped.prepares == whole.prepares, "W6.3: neither walk retries an unchanged failed control");
}

// Randomized twin scenes (W6.3). Two identical worlds run the same seeded script, one with layout scopes on, one off (the
// eager invalidation and whole-tree walk of the base); after every step each control's bounds must agree, and, in Debug, the
// scoped world's verification (a whole layout from fresh caches, every servable slot measured again) must find nothing.
// Each world has two hosts: A holds nested FlexPanels of Labels, Buttons and Checkboxes, a FormPanel the application also
// measures, and a plain Panel holding a FlexPanel whose bounds the application sets; B holds a PageHost. Besides property
// changes, the script resizes and flips text to wrapping after a resize (finding 1), moves a section with assignments queued
// from A into B (finding 2), measures a FormField from the application and edits its label (finding 3), and sets the
// application-arranged FlexPanel through several widths (finding 4). Failure paths get the same oracle: application measures
// that fail on a child or overflow their text budget, arrangements that fail once on a child, an application owner whose layout
// fails (E_FAIL, or E_OUTOFMEMORY with its retry), and an arrangement over the text budget, each followed by edits. After every
// step every FlexPanel of host A is also measured at four constraints in both worlds and the answers compared: a stale servable
// slot shows there even when no bound differs. An arrangement failure met in one world only is the one expected difference
// (the step loop says how both worlds are made comparable again). DXUI_LAYOUT_FUZZ_STEPS (default 150) and
// DXUI_LAYOUT_FUZZ_SEED (one seed alone) widen or replay a run.
// A leaf whose measurement fails with `failure` while `fail` is set; the script sets and clears it around one operation.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FuzzFlaky final : public Control
{
public:
    bool fail       = false;
    HRESULT failure = E_FAIL;
    // The failure is set and ends without an invalidation (an application control whose data is briefly unavailable, which a
    // layout input cannot express): an owner whose layout met it keeps its previous geometry until a change below it reaches it.
    void Recover() noexcept
    {
        fail = false;
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (fail)
            return failure;
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(40.0f), 40.0f), 14.0f);
        return S_OK;
    }
};
// An application intrinsic owner (a plain Panel underneath, so no cutoff point) that arranges one FlexPanel at its own width and
// the FlexPanel's measured height, and fails with `failure` while `fail` is set.
class FuzzOwner final : public Panel
{
public:
    bool fail          = false;
    HRESULT failure    = E_FAIL;
    FlexPanel* content = nullptr;
    FuzzOwner()
    {
        EnableIntrinsicLayout();
        content = AddChild<FlexPanel>();
    }

protected:
    void OnBoundsChanged() noexcept override
    {
        RequestIntrinsicLayout();
    }
    HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept override
    {
        if (fail)
            return failure;
        const D2D1_RECT_F at = GetBounds();
        DesiredSize size;
        const HRESULT hr = content->Measure(context, LayoutConstraints::AtMost(at.right - at.left, std::nullopt), size);
        if (FAILED(hr))
            return hr;
        content->SetBounds(D2D1::RectF(at.left, at.top, at.right, at.top + size.sizeDip.height));
        return S_OK;
    }
};
#pragma warning(pop)

struct FuzzRng
{
    uint64_t state = 1u;
    uint32_t Next() noexcept
    {
        state ^= state << 13u;
        state ^= state >> 7u;
        state ^= state << 17u;
        return static_cast<uint32_t>(state >> 11u);
    }
    uint32_t Below(uint32_t n) noexcept
    {
        return n ? Next() % n : 0u;
    }
};

constexpr std::array<const wchar_t*, 8> kFuzzTexts{L"A",
                                                   L"Ok",
                                                   L"Value 1",
                                                   L"Value 2",
                                                   L"A longer caption for this control",
                                                   L"A caption long enough to wrap at a narrow width, twice over at the very least",
                                                   L"Two lines\nof text",
                                                   L""};
constexpr std::array<const char*, 30> kFuzzOps{"label text",
                                               "label multiline",
                                               "button text",
                                               "button multiline",
                                               "checkbox text",
                                               "visibility",
                                               "view width",
                                               "child options",
                                               "gap/padding",
                                               "orientation/wrap",
                                               "flow direction",
                                               "density",
                                               "add label",
                                               "remove leaf",
                                               "burst texts",
                                               "font role",
                                               "dpi",
                                               "multiline text",
                                               "flip after resize",
                                               "move to host B",
                                               "form measured and edited",
                                               "application bounds",
                                               "button variant",
                                               "step value",
                                               "application measure",
                                               "failing application measure",
                                               "budgeted application measure",
                                               "failing arrangement then edit",
                                               "failing owner then edit",
                                               "arrangement over the budget then edit"};

// One script step: its kind and three random words, drawn once and applied to both worlds.
struct FuzzOp
{
    uint32_t kind = 0u;
    uint32_t a    = 0u;
    uint32_t b    = 0u;
    uint32_t c    = 0u;
};

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct FuzzLeaf
{
    Control* control  = nullptr;
    FlexPanel* parent = nullptr;
};
// After the failing preparation of "failing arrangement then edit": the owners of host A whose latest arrangement did not succeed
// and the leaf the operation then edits, as indices in host A's tree (logical children, depth first; the twin worlds' trees
// have the same shape).
struct FuzzFailedArrangement
{
    std::vector<size_t> owners;
    size_t edited = SIZE_MAX;
};
struct FuzzWorld
{
    std::unique_ptr<View> a;
    std::unique_ptr<View> b;
    FlexPanel* rootA = nullptr;
    FlexPanel* rootB = nullptr;
    PageHost* pagesB = nullptr;
    std::vector<FlexPanel*> panels;
    std::vector<FlexPanel*> parents; // parallel to panels; nullptr for the root
    std::vector<FuzzLeaf> leaves;
    FormPanel* form = nullptr;
    std::array<FormField*, 2> fields{};
    Panel* holder             = nullptr;
    FlexPanel* appFlex        = nullptr;
    Label* appLabel           = nullptr;
    FuzzOwner* owner          = nullptr;
    FuzzFlaky* appFlaky       = nullptr;
    StepControl* appStep      = nullptr;
    FlexPanel* measured       = nullptr;
    FuzzFlaky* measuredFlaky  = nullptr;
    StepControl* measuredStep = nullptr;
    StepControl* ownerStep    = nullptr;
    Label* ownerLabel         = nullptr;
    FlexPanel* budgetPanel    = nullptr;
    std::array<Label*, 3> budgetLabels{};
    bool budgetBig = false;
    bool scoped    = true;
    std::vector<FuzzFailedArrangement> failedArrangements; // this step's, in operation order
};
#pragma warning(pop)

// Host A's tree, depth first over logical children: each control and one past its last descendant.
void IndexFuzzTree(Control& control, std::vector<Control*>& nodes, std::vector<size_t>& ends)
{
    const size_t self = nodes.size();
    nodes.push_back(&control);
    ends.push_back(0u);
    for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count; ++index)
        if (Control* const child = control.GetLogicalChild(index))
            IndexFuzzTree(*child, nodes, ends);
    ends[self] = nodes.size();
}

void AddFuzzLeaf(FuzzWorld& world, FlexPanel& panel, uint32_t pick, uint32_t text)
{
    Control* leaf = nullptr;
    constexpr std::array<float, 3> thresholds{150.0f, 200.0f, 400.0f};
    switch (pick % 7u)
    {
        case 0u:
        case 1u: leaf = panel.AddChild<Label>(kFuzzTexts[text % kFuzzTexts.size()]); break;
        case 2u: leaf = panel.AddChild<Button>(L"Go"); break;
        case 3u: leaf = panel.AddChild<Checkbox>(L"Check"); break;
        case 4u:
        case 5u: leaf = panel.AddChild<StepControl>(thresholds[(pick / 8u) % thresholds.size()]); break;
        default: leaf = panel.AddChild<FuzzFlaky>(); break;
    }
    if (leaf)
        world.leaves.push_back({leaf, &panel});
}

void BuildFuzzWorld(FuzzWorld& world, uint64_t seed)
{
    FuzzRng rng{seed * 0x9E3779B97F4A7C15ull};
    world.a     = std::make_unique<View>();
    world.b     = std::make_unique<View>();
    auto root   = std::make_unique<FlexPanel>();
    world.rootA = root.get();
    world.panels.push_back(world.rootA);
    world.parents.push_back(nullptr);
    static_cast<void>(world.rootA->SetGap(4.0f));
    const uint32_t sections = 2u + rng.Below(3u);
    for (uint32_t s = 0u; s < sections; ++s)
    {
        auto* section = world.rootA->AddChild<FlexPanel>();
        world.panels.push_back(section);
        world.parents.push_back(world.rootA);
        static_cast<void>(section->SetOrientation(rng.Below(2u) ? StackOrientation::Horizontal : StackOrientation::Vertical));
        static_cast<void>(section->SetWrap(rng.Below(3u) == 0u));
        const uint32_t rows = 1u + rng.Below(3u);
        for (uint32_t r = 0u; r < rows; ++r)
        {
            auto* row = section->AddChild<FlexPanel>();
            world.panels.push_back(row);
            world.parents.push_back(section);
            static_cast<void>(row->SetOrientation(rng.Below(2u) ? StackOrientation::Horizontal : StackOrientation::Vertical));
            const uint32_t leaves = 1u + rng.Below(4u);
            for (uint32_t l = 0u; l < leaves; ++l)
                AddFuzzLeaf(world, *row, rng.Next(), rng.Next());
        }
        AddFuzzLeaf(world, *section, rng.Next(), rng.Next());
    }
    world.form = world.rootA->AddChild<FormPanel>();
    RequireSucceeded(world.form->SetLabelPlacement(LabelPlacement::Beside), "W6.3 fuzz form");
    world.fields[0] = world.form->AddField(L"a", L"Name");
    world.fields[1] = world.form->AddField(L"b", L"Address");
    world.fields[0]->AddEditor<TextField>(L"x");
    world.fields[1]->AddEditor<TextField>(L"y");
    world.holder = world.rootA->AddChild<Panel>();
    RequireSucceeded(world.rootA->SetChildOptions(world.holder, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(320.0f, 160.0f)}), "W6.3 fuzz holder");
    world.appFlex  = world.holder->AddChild<FlexPanel>();
    world.appLabel = world.appFlex->AddChild<Label>(kFuzzTexts[5]);
    world.appLabel->SetMultiline(true);
    world.appStep = world.appFlex->AddChild<StepControl>(150.0f);
    world.leaves.push_back({world.appStep, world.appFlex});
    world.appFlaky = world.appFlex->AddChild<FuzzFlaky>();
    // A FlexPanel only the application measures (its holder is hidden, so it is never arranged): its cache holds the probes' four
    // constraints, the oldest of them narrow, and so do its StepControl's; a failing application measure, its failing child
    // first, replaces that oldest slot, the shape of a parent slot left without its records.
    auto* measuredHolder = world.rootA->AddChild<Panel>();
    world.measured       = measuredHolder->AddChild<FlexPanel>();
    world.measuredFlaky  = world.measured->AddChild<FuzzFlaky>();
    world.measuredStep   = world.measured->AddChild<StepControl>(150.0f);
    measuredHolder->SetVisible(false);
    world.panels.push_back(world.measured);
    world.parents.push_back(nullptr);
    world.owner = world.rootA->AddChild<FuzzOwner>();
    RequireSucceeded(world.rootA->SetChildOptions(world.owner, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(300.0f, 120.0f)}), "W6.3 fuzz owner");
    world.panels.push_back(world.owner->content);
    world.parents.push_back(nullptr);
    world.ownerStep  = world.owner->content->AddChild<StepControl>(150.0f);
    world.ownerLabel = world.owner->content->AddChild<Label>(L"Owned");
    world.ownerLabel->SetMultiline(true);
    world.owner->content->AddChild<FuzzFlaky>();
    world.leaves.push_back({world.ownerStep, world.owner->content});
    world.leaves.push_back({world.ownerLabel, world.owner->content});
    world.budgetPanel = world.rootA->AddChild<FlexPanel>();
    world.panels.push_back(world.budgetPanel);
    world.parents.push_back(world.rootA);
    for (size_t index = 0u; index < world.budgetLabels.size(); ++index)
    {
        world.budgetLabels[index] = world.budgetPanel->AddChild<Label>(index == 2u ? L"Short" : L"b");
        world.budgetLabels[index]->SetMultiline(true);
        world.leaves.push_back({world.budgetLabels[index], world.budgetPanel});
    }
    world.a->view.Controls().SetRoot(std::move(root));
    auto rootB   = std::make_unique<FlexPanel>();
    world.rootB  = rootB.get();
    world.pagesB = world.rootB->AddChild<PageHost>();
    RequireSucceeded(world.rootB->SetChildOptions(world.pagesB, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 120.0f)}), "W6.3 fuzz pages");
    world.b->view.Controls().SetRoot(std::move(rootB));
}

// The first FuzzFlaky leaf from index `from` on, or nullptr.
[[nodiscard]] FuzzFlaky* FindFuzzFlaky(FuzzWorld& world, uint32_t from) noexcept
{
    for (size_t step = 0u; step < world.leaves.size(); ++step)
        if (auto* flaky = dynamic_cast<FuzzFlaky*>(world.leaves[(from + step) % world.leaves.size()].control))
            return flaky;
    return nullptr;
}

// 40,000 characters: two such multiline Labels missing in one arrangement exceed its 65,536-unit text budget.
[[nodiscard]] const std::wstring& FuzzBudgetText()
{
    static const std::wstring text = []
    {
        std::wstring words;
        for (size_t index = 0u; index < 8'000u; ++index)
            words += L"word ";
        return words;
    }();
    return text;
}

// An edit of a leaf: a Label's or Button's text, a StepControl's value.
void EditFuzzLeaf(Control* leaf, uint32_t value)
{
    if (auto* label = dynamic_cast<Label*>(leaf))
        label->SetText(kFuzzTexts[value % kFuzzTexts.size()]);
    else if (auto* button = dynamic_cast<Button*>(leaf))
        button->SetText(kFuzzTexts[value % kFuzzTexts.size()]);
    else if (auto* step = dynamic_cast<StepControl*>(leaf))
        step->SetValue(1 + static_cast<int>(value % 6u));
}

void ApplyFuzzOp(FuzzWorld& world, const FuzzOp& op)
{
    const auto text   = [&](uint32_t value) { return kFuzzTexts[value % kFuzzTexts.size()]; };
    Control* leaf     = world.leaves.empty() ? nullptr : world.leaves[op.a % world.leaves.size()].control;
    FlexPanel* parent = world.leaves.empty() ? nullptr : world.leaves[op.a % world.leaves.size()].parent;
    const size_t pick = op.b % world.panels.size();
    FlexPanel* any    = world.panels[pick];
    switch (op.kind)
    {
        case 0u:
            if (auto* label = dynamic_cast<Label*>(leaf))
                label->SetText(text(op.b));
            break;
        case 1u:
            if (auto* label = dynamic_cast<Label*>(leaf))
                label->SetMultiline(op.c % 2u == 0u);
            break;
        case 2u:
            if (auto* button = dynamic_cast<Button*>(leaf))
                button->SetText(text(op.b));
            break;
        case 3u:
            if (auto* button = dynamic_cast<Button*>(leaf))
                button->SetMultiline(op.c % 2u == 0u);
            break;
        case 4u:
            if (auto* box = dynamic_cast<Checkbox*>(leaf))
                box->SetText(text(op.b));
            break;
        case 5u:
        {
            Control* target = op.c % 2u ? leaf : static_cast<Control*>(any);
            if (target && target != world.rootA)
                target->SetVisible(! target->IsVisible());
            break;
        }
        case 6u:
        {
            constexpr std::array<UINT, 6> widths{150u, 220u, 300u, 420u, 600u, 780u};
            world.a->width = widths[op.c % widths.size()];
            break;
        }
        case 7u:
        {
            FlexChildOptions options;
            switch (op.c % 6u)
            {
                case 1u: options.constraints.minimumDip = D2D1::SizeF(static_cast<float>(40u + op.b % 160u), 0.0f); break;
                case 2u: options.explicitSizeDip = D2D1::SizeF(static_cast<float>(40u + op.b % 200u), static_cast<float>(16u + op.b % 40u)); break;
                case 3u: options.grow = 1.0f + static_cast<float>(op.b % 3u); break;
                case 4u: options.alignment = op.b % 2u ? LayoutAlignment::Center : LayoutAlignment::End; break;
                case 5u:
                    options.constraints.minimumDip      = D2D1::SizeF(60.0f, 0.0f);
                    options.constraints.maximumWidthDip = static_cast<float>(60u + op.b % 120u);
                    break;
                default: break;
            }
            if (op.a % 2u && leaf && parent)
                static_cast<void>(parent->SetChildOptions(leaf, options));
            else if (world.parents[pick])
                static_cast<void>(world.parents[pick]->SetChildOptions(any, options));
            break;
        }
        case 8u:
            if (op.c % 2u)
                static_cast<void>(any->SetGap(static_cast<float>(op.a % 12u)));
            else
                static_cast<void>(any->SetPadding(static_cast<float>(op.a % 8u), 0.0f, static_cast<float>(op.c % 8u), static_cast<float>(op.a % 4u)));
            break;
        case 9u:
            if (op.c % 2u)
                static_cast<void>(
                    any->SetOrientation(any->GetOrientation() == StackOrientation::Horizontal ? StackOrientation::Vertical : StackOrientation::Horizontal));
            else
                static_cast<void>(any->SetWrap(! any->IsWrapping()));
            break;
        case 10u: any->SetFlowDirection(any->IsRightToLeft() ? FlowDirection::LeftToRight : FlowDirection::RightToLeft); break;
        case 11u: any->SetDensity(op.c % 2u ? Density::Compact : Density::Standard); break;
        case 12u:
            if (world.leaves.size() < 120u && pick != 0u)
                AddFuzzLeaf(world, *any, op.c, op.a);
            break;
        case 13u:
            // The owner's and the budget panel's Labels and StepControl stay: later operations edit them by name.
            if (leaf && parent && world.leaves.size() > 4u && parent != world.owner->content && parent != world.budgetPanel && parent != world.appFlex)
            {
                const auto children = parent->GetChildren();
                for (size_t index = 0u; index < children.size(); ++index)
                    if (children[index].get() == leaf)
                    {
                        world.leaves.erase(world.leaves.begin() + static_cast<std::ptrdiff_t>(op.a % world.leaves.size()));
                        std::unique_ptr<Control> taken = parent->TakeChild(index);
                        static_cast<void>(parent->CompactChildren());
                        break;
                    }
            }
            break;
        case 14u:
            for (const FuzzLeaf& each : world.leaves)
                if (auto* label = dynamic_cast<Label*>(each.control))
                    label->SetText(op.c % 2u ? L"Value 1" : L"Value 2");
            break;
        case 15u:
            if (auto* label = dynamic_cast<Label*>(leaf))
                label->SetFontRole(op.c % 2u ? FontRole::Small : FontRole::Body);
            break;
        case 16u:
        {
            constexpr std::array<float, 3> dpis{96.0f, 144.0f, 120.0f};
            world.a->dpi = dpis[op.c % dpis.size()];
            break;
        }
        case 17u:
            if (auto* label = dynamic_cast<Label*>(leaf))
            {
                label->SetMultiline(true);
                label->SetText(op.c % 2u ? kFuzzTexts[5] : kFuzzTexts[4]);
            }
            break;
        case 18u:
            // Single-line at a wide width, then narrow (a slot that answers every maximum), then wrapping.
            if (leaf && (dynamic_cast<Label*>(leaf) || dynamic_cast<Button*>(leaf)))
            {
                auto* label  = dynamic_cast<Label*>(leaf);
                auto* button = dynamic_cast<Button*>(leaf);
                if (label)
                {
                    label->SetMultiline(false);
                    label->SetText(kFuzzTexts[5]);
                }
                else
                {
                    button->SetMultiline(false);
                    button->SetText(kFuzzTexts[5]);
                }
                world.a->width = 780u;
                world.a->Prepare();
                world.a->width = 150u + 10u * (op.c % 8u);
                world.a->Prepare();
                if (label)
                    label->SetMultiline(true);
                else
                    button->SetMultiline(true);
            }
            break;
        case 19u:
        {
            // A section assigned in A, moved into B's PageHost (replacing its page), assigned again; A prepares first.
            auto* section = world.rootA->AddChild<FlexPanel>();
            static_cast<void>(section->SetOrientation(StackOrientation::Horizontal));
            auto* label = section->AddChild<Label>(L"Short");
            section->AddChild<Button>(L"After");
            world.a->Prepare();
            world.b->Prepare();
            label->SetText(text(op.b));
            const size_t last              = world.rootA->GetChildren().size() - 1u;
            std::unique_ptr<Control> taken = world.rootA->TakeChild(last);
            static_cast<void>(world.rootA->CompactChildren());
            world.pagesB->SetPage(std::move(taken));
            if (op.c % 2u)
                world.b->Prepare();
            label->SetText(text(op.a));
            world.a->Prepare();
            break;
        }
        case 20u:
        {
            // The application measures a field; then the field's label changes.
            FormField* field = world.fields[op.c % 2u];
            DesiredSize desired;
            static_cast<void>(field->Measure(
                MeasureContext{world.a->view.Controls()}, LayoutConstraints::AtMost(static_cast<float>(200u + op.b % 400u), std::nullopt), desired));
            field->GetLabelControl()->SetText(op.a % 2u ? L"A considerably longer label" : (op.a % 3u ? L"Name" : L"N"));
            break;
        }
        case 21u:
        {
            // The application sets the FlexPanel's bounds (a window resize forwarded to its content), and its text changes.
            constexpr std::array<float, 4> widths{120.0f, 180.0f, 240.0f, 300.0f};
            const D2D1_RECT_F at = world.holder->GetBounds();
            world.appFlex->SetBounds(D2D1::RectF(at.left, at.top, at.left + widths[op.c % widths.size()], at.top + 150.0f));
            if (op.a % 2u)
                world.appLabel->SetText(op.b % 2u ? kFuzzTexts[5] : kFuzzTexts[4]);
            break;
        }
        case 22u:
            if (auto* button = dynamic_cast<Button*>(leaf))
                button->SetVariant(op.c % 2u ? ButtonVariant::DropDown : ButtonVariant::Standard);
            break;
        case 23u:
            // Two thirds edit the StepControl of a FlexPanel only the application measures or arranges, whose parent slot a
            // failing application measure may have left without its records.
            if (auto* step = op.b % 3u == 0u ? world.measuredStep : (op.b % 3u == 1u ? world.appStep : dynamic_cast<StepControl*>(leaf)))
                step->SetValue(1 + static_cast<int>(op.c % 6u));
            break;
        case 24u:
        case 25u:
        case 26u:
        {
            // The application measures a panel (the root, the application-arranged FlexPanel or any): plainly, while a child fails,
            // or with a small text budget of its own.
            ControlHost& host = world.a->view.Controls();
            FlexPanel* target = op.kind == 24u ? any : (op.c % 3u == 0u ? world.rootA : (op.c % 3u == 1u ? world.measured : world.appFlex));
            FuzzFlaky* const fail =
                op.kind != 25u ? nullptr
                               : (target == world.measured ? world.measuredFlaky : (target == world.appFlex ? world.appFlaky : FindFuzzFlaky(world, op.a)));
            if (fail)
            {
                fail->fail    = true;
                fail->failure = op.b % 2u ? E_FAIL : E_ABORT;
            }
            constexpr std::array<float, 7> widths{100.0f, 140.0f, 170.0f, 199.0f, 230.0f, 330.0f, 520.0f};
            for (uint32_t n = 0u, count = op.kind == 24u ? 1u + op.c % 3u : 1u; n < count; ++n)
            {
                LayoutConstraints constraints = LayoutConstraints::AtMost(widths[(op.b / 3u + n) % widths.size()], std::nullopt);
                if ((op.a + n) % 3u == 0u)
                    constraints.maximumHeightDip = 400.0f + static_cast<float>((op.b + n) % 3u);
                size_t budget = op.b % 48u;
                DesiredSize size;
                static_cast<void>(target->Measure(op.kind == 26u ? MeasureContext{host, &budget} : MeasureContext{host}, constraints, size));
            }
            // The application's own measurement: both worlds make the same call, a result that fails is stored nowhere, and the
            // failure ends silently, so a parent slot the failed measurement left without its records stays as it is.
            if (fail)
                fail->fail = false;
            break;
        }
        case 27u:
            // An arrangement at a new width fails once on a child, then a leaf is edited.
            if (FuzzFlaky* const fail = FindFuzzFlaky(world, op.a))
            {
                constexpr std::array<UINT, 6> widths{150u, 220u, 300u, 420u, 600u, 780u};
                fail->fail     = true;
                fail->failure  = op.b % 2u ? E_FAIL : E_ABORT;
                world.a->width = world.a->width == widths[op.c % widths.size()] ? widths[(op.c + 1u) % widths.size()] : widths[op.c % widths.size()];
                world.a->Prepare();
                fail->Recover();
                // What the failing preparation left: compared with the other world after the step's operations
                // (TestRandomizedTwinScenesAgreeWithTheEagerPass).
                FuzzFailedArrangement failed;
                std::vector<Control*> nodes;
                std::vector<size_t> ends;
                IndexFuzzTree(*world.rootA, nodes, ends);
                Control* const edited = world.leaves.empty() ? nullptr : world.leaves[op.b % world.leaves.size()].control;
                for (size_t index = 0u; index < nodes.size(); ++index)
                {
                    if (Detail::LayoutArrangementIncompleteForTest(*nodes[index]))
                        failed.owners.push_back(index);
                    if (nodes[index] == edited)
                        failed.edited = index;
                }
                world.failedArrangements.push_back(std::move(failed));
                if (edited)
                    EditFuzzLeaf(edited, op.c);
            }
            break;
        case 28u:
            // The application owner fails while its content grows, then an edit below it that holds its size.
            world.owner->fail    = true;
            world.owner->failure = op.c % 2u ? E_FAIL : E_OUTOFMEMORY;
            world.ownerLabel->SetText(kFuzzTexts[op.b % kFuzzTexts.size()]);
            world.a->Settle();
            world.owner->fail = false;
            world.ownerStep->SetValue(1 + static_cast<int>(op.a % 6u));
            break;
        default:
            // An arrangement over the text budget: two 40,000-character Labels, the first stored at the current width, both
            // missing at a new one; then the third Label changes (the next step puts the short texts back).
            world.budgetLabels[0]->SetText(FuzzBudgetText());
            world.a->Prepare();
            world.budgetLabels[1]->SetText(FuzzBudgetText());
            world.a->Prepare();
            world.a->width = world.a->width == 700u ? 640u : 700u;
            world.a->Prepare();
            world.budgetLabels[2]->SetText(kFuzzTexts[op.b % kFuzzTexts.size()]);
            world.budgetBig = true;
            break;
    }
}

// Every FlexPanel of host A measured at four constraints through host A: a slot that may not answer shows here even when no bound
// differs (a panel moved out of host A is refused in both worlds alike).
void ProbeFuzzMeasures(FuzzWorld& world, std::vector<float>& answers)
{
    ControlHost& host = world.a->view.Controls();
    for (FlexPanel* panel : world.panels)
        // Four constraints fill a cache that depends on the maximum: the next miss replaces the oldest, 120, whose records it erases.
        for (const float width : {120.0f, 199.0f, 400.0f, 650.0f})
        {
            DesiredSize size;
            const HRESULT hr =
                panel->Measure(MeasureContext{host}, LayoutConstraints::AtMost(width, width == 400.0f ? std::optional<float>(900.0f) : std::nullopt), size);
            answers.push_back(SUCCEEDED(hr) ? size.sizeDip.width : -1.0f);
            answers.push_back(SUCCEEDED(hr) ? size.sizeDip.height : -1.0f);
            answers.push_back(SUCCEEDED(hr) && size.overflow ? 1.0f : 0.0f);
        }
}

// controls and parents (when given) record each control and the index of its parent, for the report of a failing step.
void CollectFuzzBounds(const Control& control,
                       std::vector<D2D1_RECT_F>& bounds,
                       std::vector<const Control*>* controls = nullptr,
                       std::vector<size_t>* parents          = nullptr,
                       size_t parent                         = SIZE_MAX)
{
    const size_t self = bounds.size();
    bounds.push_back(control.GetBounds());
    if (controls && parents)
    {
        controls->push_back(&control);
        parents->push_back(parent);
    }
    for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count; ++index)
        if (const Control* const child = control.GetLogicalChild(index))
            CollectFuzzBounds(*child, bounds, controls, parents, self);
}

void TestRandomizedTwinScenesAgreeWithTheEagerPass()
{
    uint64_t steps = 150u;
    wchar_t value[32]{};
    if (GetEnvironmentVariableW(L"DXUI_LAYOUT_FUZZ_STEPS", value, static_cast<DWORD>(std::size(value))) > 0u)
        steps = std::wcstoull(value, nullptr, 10);
    std::vector<uint64_t> seeds{0x5eed0001u, 0x5eed0002u, 0x5eed0003u, 0x5eed0004u, 0x5eed0005u};
    if (GetEnvironmentVariableW(L"DXUI_LAYOUT_FUZZ_SEED", value, static_cast<DWORD>(std::size(value))) > 0u)
        seeds = {std::wcstoull(value, nullptr, 0)};
    // DXUI_LAYOUT_FUZZ_OPS=<index>,<index>... limits the script to those operations (kFuzzOps), to show one finding alone.
    std::vector<uint32_t> allowed;
    if (const DWORD length = GetEnvironmentVariableW(L"DXUI_LAYOUT_FUZZ_OPS", value, static_cast<DWORD>(std::size(value)));
        length > 0u && length < std::size(value))
        for (const wchar_t* cursor = value; *cursor;)
        {
            wchar_t* end = nullptr;
            if (const auto kind = std::wcstoul(cursor, &end, 10); end != cursor && kind < kFuzzOps.size())
                allowed.push_back(static_cast<uint32_t>(kind));
            cursor = end != cursor && *end ? end + 1 : (end != cursor ? end : cursor + 1);
        }
    // DXUI_LAYOUT_FUZZ_NO_PROBES=1 leaves out the probe measures after each step (bounds and the verification only);
    // DXUI_LAYOUT_FUZZ_TRACE=1 prints the library's diagnostic warnings (the verification's say what differed).
    const bool probes = GetEnvironmentVariableW(L"DXUI_LAYOUT_FUZZ_NO_PROBES", value, static_cast<DWORD>(std::size(value))) == 0u;
    const auto sink   = Diagnostics::sink;
    if (GetEnvironmentVariableW(L"DXUI_LAYOUT_FUZZ_TRACE", value, static_cast<DWORD>(std::size(value))) > 0u)
        Diagnostics::sink = [](std::wstring_view level, std::wstring_view message) noexcept
        { std::wcerr << L"      [" << (Detail::LayoutScopePruningEnabled() ? L"scoped " : L"eager ") << level << L"] " << message << L'\n'; };
    const auto restoreSink   = wil::scope_exit([sink] { Diagnostics::sink = sink; });
    const bool previous      = Detail::LayoutScopeVerificationEnabled();
    const auto restore       = wil::scope_exit([previous]
    {
        static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previous));
        Detail::SetLayoutScopePruningForTest(true);
    });
    uint64_t failures        = 0u;
    uint64_t total           = 0u;
    uint64_t oneSidedStimuli = 0u;
    std::array<uint64_t, kFuzzOps.size()> byOp{};
    for (const uint64_t seed : seeds)
    {
        FuzzWorld scopedWorld;
        FuzzWorld eagerWorld;
        eagerWorld.scoped  = false;
        const auto inWorld = [](FuzzWorld& world, auto&& body)
        {
            Detail::SetLayoutScopePruningForTest(world.scoped);
            static_cast<void>(Detail::SetLayoutScopeVerificationForTest(world.scoped));
            body();
            Detail::SetLayoutScopePruningForTest(true);
            static_cast<void>(Detail::SetLayoutScopeVerificationForTest(false));
        };
        for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
            inWorld(*world,
                    [&]
            {
                BuildFuzzWorld(*world, seed);
                world->a->Prepare();
                world->b->Prepare();
            });
        FuzzRng script{seed};
        uint64_t seedFailures = 0u;
        for (uint64_t step = 0u; step < steps; ++step)
        {
            const uint32_t count = 1u + script.Below(3u);
            std::array<FuzzOp, 3> ops{};
            std::string names;
            for (uint32_t index = 0u; index < count; ++index)
            {
                const uint32_t kind =
                    allowed.empty() ? script.Below(static_cast<uint32_t>(kFuzzOps.size())) : allowed[script.Below(static_cast<uint32_t>(allowed.size()))];
                ops[index] = {kind, script.Next(), script.Next(), script.Next()};
                names += std::format("{}{}", index ? "+" : "", kFuzzOps[ops[index].kind]);
            }
            uint64_t verifyMismatches = 0u;
            std::array<std::vector<float>, 2> answers;
            for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
                inWorld(*world,
                        [&]
                {
                    const Detail::WorkCounterScope scope;
                    world->failedArrangements.clear();
                    if (std::exchange(world->budgetBig, false))
                        for (size_t index = 0u; index < 2u; ++index)
                            world->budgetLabels[index]->SetText(L"b");
                    for (uint32_t index = 0u; index < count; ++index)
                        ApplyFuzzOp(*world, ops[index]);
                    if (world->scoped)
                        verifyMismatches += scope.Delta().layout.scopeVerifyMismatches;
                });
            // The failing test control is no layout input, and the worlds' caches differ (the eager pass re-measures more), so
            // one world's preparation may meet the failure where the other's serves a cached result. An owner whose arrangement
            // failed in exactly one world keeps its previous geometry there, by contract, until a change below it reaches it:
            // when the operation's edit is below that owner, both worlds must lay it out again (the eager invalidation in one,
            // the owner mark in the other) and are compared as they are. Otherwise the difference is expected, and both worlds
            // get the same stimulus, the eager invalidation of that owner (Detail::InvalidateMeasureForTest). An owner that failed
            // in both worlds gets nothing, so an edit of a sibling below it stays the test of the owner mark.
            uint64_t oneSided = 0u;
            if (scopedWorld.failedArrangements.size() == eagerWorld.failedArrangements.size())
                for (size_t occurrence = 0u; occurrence < scopedWorld.failedArrangements.size(); ++occurrence)
                {
                    const FuzzFailedArrangement& scopedFailed = scopedWorld.failedArrangements[occurrence];
                    const FuzzFailedArrangement& eagerFailed  = eagerWorld.failedArrangements[occurrence];
                    std::vector<size_t> owners;
                    std::ranges::set_symmetric_difference(scopedFailed.owners, eagerFailed.owners, std::back_inserter(owners));
                    for (const size_t owner : owners)
                        for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
                            inWorld(*world,
                                    [&]
                            {
                                std::vector<Control*> nodes;
                                std::vector<size_t> ends;
                                IndexFuzzTree(*world->rootA, nodes, ends);
                                const size_t edited = world->scoped ? scopedFailed.edited : eagerFailed.edited;
                                if (owner < nodes.size() && ! (edited > owner && edited < ends[owner]))
                                {
                                    const Detail::WorkCounterScope scope;
                                    Detail::InvalidateMeasureForTest(*nodes[owner]);
                                    oneSided += world->scoped ? 1u : 0u;
                                    if (world->scoped)
                                        verifyMismatches += scope.Delta().layout.scopeVerifyMismatches;
                                }
                            });
                }
            oneSidedStimuli += oneSided;
            for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
                inWorld(*world,
                        [&]
                {
                    const Detail::WorkCounterScope scope;
                    world->a->Settle();
                    world->b->Settle();
                    if (probes)
                        ProbeFuzzMeasures(*world, answers[world->scoped ? 0u : 1u]);
                    if (world->scoped)
                        verifyMismatches += scope.Delta().layout.scopeVerifyMismatches;
                });
            std::vector<D2D1_RECT_F> scopedBounds;
            std::vector<D2D1_RECT_F> eagerBounds;
            std::vector<const Control*> scopedControls;
            std::vector<const Control*> eagerControls;
            std::vector<size_t> scopedParents;
            std::vector<size_t> eagerParents;
            CollectFuzzBounds(*scopedWorld.rootA, scopedBounds, &scopedControls, &scopedParents);
            CollectFuzzBounds(*scopedWorld.rootB, scopedBounds);
            CollectFuzzBounds(*eagerWorld.rootA, eagerBounds, &eagerControls, &eagerParents);
            CollectFuzzBounds(*eagerWorld.rootB, eagerBounds);
            size_t differ = scopedBounds.size() == eagerBounds.size() ? 0u : 1u;
            for (size_t index = 0u; index < (std::min)(scopedBounds.size(), eagerBounds.size()); ++index)
                if (! SameRect(scopedBounds[index], eagerBounds[index]))
                {
                    if (differ < 4u && seedFailures < 8u)
                        PrintLine(std::format(
                            "    [W6.3] fuzz control {}: {} against eager {}\n", index, RectText(scopedBounds[index]), RectText(eagerBounds[index])));
                    if (differ == 0u && seedFailures < 8u && index < scopedControls.size() && index < eagerControls.size())
                        for (size_t at = index; at < scopedControls.size() && at < eagerControls.size(); at = scopedParents[at])
                            PrintLine(std::format("      {} {}: {} against eager {}\n",
                                                  at,
                                                  typeid(*scopedControls[at]).name(),
                                                  RectText(scopedBounds[at]),
                                                  RectText(eagerBounds[at])));
                    ++differ;
                }
            const bool answersDiffer = answers[0] != answers[1];
            ++total;
            if (differ != 0u || answersDiffer || verifyMismatches != 0u)
            {
                if (seedFailures < 8u)
                    PrintLine(std::format("    [W6.3] fuzz seed {:#x} step {}: {} controls differ from the eager pass, measure answers {}, {} verification "
                                          "mismatches, after {}\n",
                                          seed,
                                          step,
                                          differ,
                                          answersDiffer ? "DIFFER" : "agree",
                                          verifyMismatches,
                                          names));
                ++seedFailures;
                for (uint32_t index = 0u; index < count; ++index)
                    ++byOp[ops[index].kind];
                // The worlds no longer agree: both start again from a new scene, so later steps report findings of their own.
                for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
                    inWorld(*world,
                            [&]
                    {
                        world->b.reset();
                        world->a.reset();
                        const bool scoped = world->scoped;
                        *world            = FuzzWorld{};
                        world->scoped     = scoped;
                        BuildFuzzWorld(*world, seed ^ (step + 1u));
                        world->a->Prepare();
                        world->b->Prepare();
                    });
            }
        }
        PrintLine(std::format("    [W6.3] fuzz seed {:#x}: {} steps, {}\n", seed, steps, seedFailures ? "DIFFERS" : "agrees"));
        failures += seedFailures;
        for (FuzzWorld* world : {&scopedWorld, &eagerWorld})
            inWorld(*world,
                    [&]
            {
                world->b.reset();
                world->a.reset();
            });
    }
    for (size_t index = 0u; index < kFuzzOps.size(); ++index)
        if (byOp[index])
            PrintLine(std::format("    [W6.3] fuzz op '{}' took part in {} failing steps\n", kFuzzOps[index], byOp[index]));
    PrintLine(std::format("    [W6.3] fuzz: {} steps over {} seeds, {} failing; {} owners failed in one world only and were invalidated in both\n",
                          total,
                          seeds.size(),
                          failures,
                          oneSidedStimuli));
    Require(failures == 0u, "W6.3: the scoped world lays out and measures like the eager world after every step of every seed");
}
} // namespace

void RunLayoutScopeTests()
{
    DXUI_RUN_TEST(TestAssignmentReachesAncestorsBeforeAnyMeasureReadsThem);
    DXUI_RUN_TEST(TestLayoutScopeVerificationCatchesAWrongCutoff);
    DXUI_RUN_TEST(TestFx12SameSizeLabelTextStaysInItsAncestorChain);
    DXUI_RUN_TEST(TestFx12PositionOnlyMovesCreateNoTextLayout);
    DXUI_RUN_TEST(TestFx11TreeExpandCreatesLayoutsOnlyForNewRows);
    DXUI_RUN_TEST(TestMaximumIndependentSlotNeverStopsAFlipToWrapping);
    DXUI_RUN_TEST(TestUncheckedSlotsDoNotStayServable);
    DXUI_RUN_TEST(TestCutoffCheckMeasuresNoMoreThanTheEagerPass);
    DXUI_RUN_TEST(TestQueuedControlMovedBetweenHostsKeepsItsDeferral);
    DXUI_RUN_TEST(TestQueuedControlReattachedToItsHostKeepsItsDeferral);
    DXUI_RUN_TEST(TestFormFieldMeasuredByApplicationLaysItsFormOutAgain);
    DXUI_RUN_TEST(TestFailedContentPreparationStaysVisitedByEveryPass);
    DXUI_RUN_TEST(TestRandomizedTwinScenesAgreeWithTheEagerPass);
}
