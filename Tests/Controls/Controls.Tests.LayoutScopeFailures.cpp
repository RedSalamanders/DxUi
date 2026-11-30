#include "Controls.Tests.LayoutScopeFailures.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "GraphicsFixture.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <DxUi/Diagnostics.h>
#include <DxUi/Embedded.h>
#include <wil/resource.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Layout invalidation scopes (W6.3) where a computation ends without its result. Records of who read a measure-cache slot are
// erased before the computation that replaces them runs; a measurement or an arrangement that then stores nothing must leave
// nothing servable that rested on them (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation scopes"). Each scene runs with
// layout scopes on, off (the eager invalidation and whole-tree walk of the base) and, where it applies, as a fresh tree.
namespace
{
using namespace DxUi;

void PrintLine(const std::string& text)
{
    std::cerr << text;
}

[[nodiscard]] std::string RectText(const D2D1_RECT_F& r)
{
    return std::format("({}, {}, {}, {})", r.left, r.top, r.right, r.bottom);
}

[[nodiscard]] bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

template <typename Body> void WithScopes(bool scoped, Body&& body)
{
    Detail::SetLayoutScopePruningForTest(scoped);
    const auto restore = wil::scope_exit([] { Detail::SetLayoutScopePruningForTest(true); });
    body();
}

// Runs `body` with the Debug layout verification set as asked (a no-op where the build has none); restores it after.
template <typename Body> void WithVerification(bool verify, Body&& body)
{
    const bool previous = Detail::LayoutScopeVerificationEnabled();
    static_cast<void>(Detail::SetLayoutScopeVerificationForTest(verify));
    const auto restore = wil::scope_exit([previous] { static_cast<void>(Detail::SetLayoutScopeVerificationForTest(previous)); });
    body();
}

// An embedded view on WARP, on the heap. Moved, never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct View
{
    GraphicsFixture graphics;
    std::shared_ptr<GraphicsDevice> device;
    EmbeddedHost view;
    UINT width  = 800u;
    UINT height = 600u;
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
    [[nodiscard]] ControlHost& Host() noexcept
    {
        return view.Controls();
    }
    void Prepare(const char* what)
    {
        RequireSucceeded(view.Prepare(width, height, 96.0f), what);
    }
    // Prepares until the view asks for nothing more (a pass a callback superseded asks for another), at most eight turns.
    void Settle(const char* what)
    {
        for (int turn = 0; turn < 8; ++turn)
        {
            Prepare(what);
            if (! view.NeedsPreparation())
                return;
        }
    }
};

// Its height is `value` lines of 10 DIP below 200 DIP of width, one line of 20 DIP at 200 and above: two values agree at a wide
// width and differ at a narrow one. Assigning it defers like any library property (Affects::Layout).
class StepControl final : public Control
{
public:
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
        result.sizeDip    = D2D1::SizeF((std::min)(width, 120.0f), width < 200.0f ? 10.0f * static_cast<float>(_value) : 20.0f);
        return S_OK;
    }

private:
    int _value = 1;
};

// A control whose measurement fails with `failure` while `fail` is set (an application control whose data is briefly
// unavailable). The flag is not a layout input: what a failed measurement leaves behind is the subject, not an invalidation.
class FlakyControl final : public Control
{
public:
    bool fail       = false;
    HRESULT failure = E_FAIL;
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        if (fail)
            return failure;
        result.sizeDip = D2D1::SizeF(10.0f, 10.0f);
        return S_OK;
    }
};

// A control whose measurement, once armed, moves another control: the measurement around it is superseded (the host's
// geometry changed while it ran) and stores nothing.
class MovingControl final : public Control
{
public:
    Control* target = nullptr;
    bool armed      = false;
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        if (armed && target)
        {
            const D2D1_RECT_F at = target->GetBounds();
            target->SetBounds(D2D1::RectF(at.left + 1.0f, at.top, at.right + 1.0f, at.bottom));
        }
        result.sizeDip = D2D1::SizeF(10.0f, 10.0f);
        return S_OK;
    }
};
#pragma warning(pop)

[[nodiscard]] DesiredSize MeasureOrZero(const Control& control, ControlHost& host, const LayoutConstraints& constraints, HRESULT* hr = nullptr)
{
    DesiredSize size;
    const HRESULT result = control.Measure(MeasureContext{host}, constraints, size);
    if (hr)
        *hr = result;
    return size;
}

// A parent measurement that fails after the records of the slot it replaces were erased. FlexPanel P (the root: every valid
// slot is live) holds four slots; its oldest (width 150) read the StepControl at 150. The application measures P at a fifth width
// while a sibling fails: before the fix the failed measurement stored nothing and left the 150 slot valid, while the StepControl
// no longer recorded that the slot read it. A value that agrees at 600 and differs at 150 was then checked at 600 only, cut
// off, and P's 150 slot, computed from the old value, answered: 20 high against 60.
void TestFailedParentMeasureLeavesNoStaleSlot()
{
    std::array<float, 3> heights{};
    std::array<HRESULT, 3> failed{};
    for (const int run : {0, 1, 2}) // scoped, eager, fresh
        WithScopes(run != 1,
                   [&]
        {
            ControlHost host;
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* p = root.get();
            auto* flaky  = p->AddChild<FlakyControl>();
            auto* step   = p->AddChild<StepControl>();
            host.SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)));
            if (run != 2)
            {
                for (const float h : {1000.0f, 1001.0f, 1002.0f})
                    static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, h)));
                flaky->fail = true;
                static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(700.0f, std::nullopt), &failed[static_cast<size_t>(run)]));
                flaky->fail = false;
                step->SetValue(5);
                static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, 1000.0f)));
            }
            heights[static_cast<size_t>(run)] = MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)).sizeDip.height;
        });
    PrintLine(std::format("    [W6.3] failed parent measure: P at 150 is {} high (eager {}, fresh {}); the failing measure returned {:#x}\n",
                          heights[0],
                          heights[1],
                          heights[2],
                          static_cast<uint32_t>(failed[0])));
    Require(FAILED(failed[0]) && FAILED(failed[1]), "W6.3: the fifth measure fails");
    Require(heights[1] == heights[2], "W6.3: the eager pass equals a fresh tree");
    Require(heights[0] == heights[2], "W6.3: no slot computed from the old value answers after a failed parent measure");
}

// The same with library controls only: the failure is the application's own text budget (MeasureContext::remainingTextUnits)
// that the first child, a multiline Label, exceeds. Before the fix P at 150 was 44.6 high against 84.6.
void TestParentMeasureOverItsTextBudgetLeavesNoStaleSlot()
{
    std::array<float, 3> heights{};
    std::array<HRESULT, 3> failed{};
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            ControlHost host;
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* p = root.get();
            p->AddChild<Label>(L"A label whose text is longer than the budget")->SetMultiline(true);
            auto* step = p->AddChild<StepControl>();
            host.SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)));
            if (run != 2)
            {
                for (const float h : {1000.0f, 1001.0f, 1002.0f})
                    static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, h)));
                size_t budget = 4u;
                DesiredSize ignored;
                failed[static_cast<size_t>(run)] = p->Measure(MeasureContext{host, &budget}, LayoutConstraints::AtMost(700.0f, std::nullopt), ignored);
                step->SetValue(5);
                static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, 1000.0f)));
            }
            heights[static_cast<size_t>(run)] = MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)).sizeDip.height;
        });
    PrintLine(std::format("    [W6.3] parent measure over the application's text budget: P at 150 is {} high (eager {}, fresh {}); budgeted measure {:#x}\n",
                          heights[0],
                          heights[1],
                          heights[2],
                          static_cast<uint32_t>(failed[0])));
    Require(FAILED(failed[0]), "W6.3: the budgeted measure fails");
    Require(heights[1] == heights[2], "W6.3: the eager pass equals a fresh tree");
    Require(heights[0] == heights[2], "W6.3: no slot computed from the old value answers after a parent measure over its budget");
}

// The superseded exit: the parent measurement completes, but a child's measurement moved another control meanwhile (the
// host's geometry changed), so the result is not stored. P is a FlexPanel in a plain Panel (every valid slot is live).
void TestSupersededParentMeasureLeavesNoStaleSlot()
{
    std::array<float, 3> heights{};
    std::array<HRESULT, 3> superseded{};
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            ControlHost host;
            auto root   = std::make_unique<Panel>();
            auto* other = root->AddChild<Label>(L"Elsewhere");
            other->SetBounds(D2D1::RectF(0.0f, 300.0f, 80.0f, 320.0f));
            FlexPanel* p  = root->AddChild<FlexPanel>();
            auto* mover   = p->AddChild<MovingControl>();
            mover->target = other;
            auto* step    = p->AddChild<StepControl>();
            host.SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)));
            if (run != 2)
            {
                for (const float h : {1000.0f, 1001.0f, 1002.0f})
                    static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, h)));
                mover->armed = true;
                static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(700.0f, std::nullopt), &superseded[static_cast<size_t>(run)]));
                mover->armed = false;
                step->SetValue(5);
                static_cast<void>(MeasureOrZero(*p, host, LayoutConstraints::AtMost(600.0f, 1000.0f)));
            }
            heights[static_cast<size_t>(run)] = MeasureOrZero(*p, host, LayoutConstraints::AtMost(150.0f, std::nullopt)).sizeDip.height;
        });
    PrintLine(std::format("    [W6.3] superseded parent measure: P at 150 is {} high (eager {}, fresh {}); the superseded measure returned {:#x}\n",
                          heights[0],
                          heights[1],
                          heights[2],
                          static_cast<uint32_t>(superseded[0])));
    Require(superseded[0] == E_ABORT && superseded[1] == E_ABORT, "W6.3: the fifth measure is superseded");
    Require(heights[1] == heights[2], "W6.3: the eager pass equals a fresh tree");
    Require(heights[0] == heights[2], "W6.3: no slot computed from the old value answers after a superseded parent measure");
}

// A failed arrangement, then an edit of a child AFTER the failure point. The root FlexPanel's arrangement at a new width fails
// on a sibling (its geometry is kept, as the contract says, "and is laid out again once its content, constraints or bounds
// change"); a later text change of the Label after it must lay the root out again at the new width. Before the fix the
// Label, never read by the failed arrangement, had no record left, and a check with nothing to check cut off: the Label kept
// (0, 10, 800, 27.3) against (0, 10, 700, 27.3).
void TestFailedArrangementLaysItsOwnerOutAgainOnAnEditAfterTheFailure()
{
    std::array<D2D1_RECT_F, 3> label{};
    const wchar_t* const kLonger = L"A caption much longer than the first one";
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            auto view    = std::make_unique<View>();
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* p = root.get();
            auto* flaky  = p->AddChild<FlakyControl>();
            auto* text   = p->AddChild<Label>(run == 2 ? kLonger : L"Short");
            view->Host().SetRoot(std::move(root));
            if (run == 2)
                view->width = 700u;
            view->Prepare("W6.3 prepare");
            if (run != 2)
            {
                flaky->fail = true;
                view->width = 700u;
                view->Prepare("W6.3 failing arrangement");
                flaky->fail = false;
                text->SetText(kLonger);
                view->Prepare("W6.3 edit");
            }
            label[static_cast<size_t>(run)] = text->GetBounds();
        });
    PrintLine(std::format("    [W6.3] edit after the failure point of a failed arrangement: Label {} (eager {}, fresh {})\n",
                          RectText(label[0]),
                          RectText(label[1]),
                          RectText(label[2])));
    Require(SameRect(label[1], label[2]), "W6.3: the eager pass lays the root out again like a fresh tree");
    Require(SameRect(label[0], label[1]), "W6.3: an edit after a failed arrangement lays its owner out again");
}

// A failed arrangement, then an edit of a child read BEFORE the failure point. The StepControl's result at the new width was
// read (and recorded) by the arrangement that then failed on its sibling; its new value agrees at that width. Its record comes
// from a pass whose geometry was not applied: it must not cut off against it, and the root is laid out again at 700.
void TestFailedArrangementLaysItsOwnerOutAgainOnAnEditBeforeTheFailure()
{
    std::array<D2D1_RECT_F, 3> bounds{};
    std::array<uint64_t, 3> cutoffs{};
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            auto view    = std::make_unique<View>();
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* p = root.get();
            auto* step   = p->AddChild<StepControl>();
            auto* flaky  = p->AddChild<FlakyControl>();
            view->Host().SetRoot(std::move(root));
            if (run == 2)
            {
                step->SetValue(2);
                view->width = 700u;
            }
            view->Prepare("W6.3 prepare");
            if (run != 2)
            {
                flaky->fail = true;
                view->width = 700u;
                view->Prepare("W6.3 failing arrangement");
                flaky->fail = false;
                const Detail::WorkCounterScope scope;
                step->SetValue(2);
                view->Prepare("W6.3 edit");
                cutoffs[static_cast<size_t>(run)] = scope.Delta().layout.measureCutoffs;
            }
            bounds[static_cast<size_t>(run)] = step->GetBounds();
        });
    PrintLine(std::format("    [W6.3] edit before the failure point of a failed arrangement: StepControl {} ({} cutoffs; eager {}, fresh {})\n",
                          RectText(bounds[0]),
                          cutoffs[0],
                          RectText(bounds[1]),
                          RectText(bounds[2])));
    Require(SameRect(bounds[1], bounds[2]), "W6.3: the eager pass lays the root out again like a fresh tree");
    Require(cutoffs[0] == 0u && SameRect(bounds[0], bounds[1]), "W6.3: a child read before the failure point is no cutoff point");
}

// Library controls only: the root's arrangement fails on its shared text budget (65,536 units per BuildLayout, charged by misses
// only): two multiline Labels of 40,000 characters both miss at a new width. The first one's result is stored, so the next
// arrangement at that width hits it and fits. A third Label after them changes its text: before the fix it stayed at
// (0, 11550.4, 800, 11567.7) against the eager pass's (0, 13175.8, 700, 13193.0).
// With the Debug verification on, the scene also shows that the verification reports what it did not verify: its whole layout
// from empty caches overflows the budget too, so it counts the pass as not verified (it found 0 mismatches before), and it adds
// no failure warning of its own (the diagnostic warnings are counted with the verification on and off).
thread_local uint64_t t_layoutFailureWarnings = 0u;
void CountLayoutFailureWarnings(std::wstring_view level, std::wstring_view message) noexcept
{
    if (level == L"warning" && message.find(L"intrinsic layout failed") != std::wstring_view::npos)
        ++t_layoutFailureWarnings;
}

void TestArrangementOverTheTextBudgetLaysItsOwnerOutAgain()
{
    std::wstring words;
    for (size_t index = 0u; index < 8'000u; ++index)
        words += L"word ";
    const wchar_t* const kLonger = L"A caption much longer than the first one";
    struct Outcome
    {
        D2D1_RECT_F label{};
        uint64_t warnings    = 0u;
        uint64_t notVerified = 0u;
        uint64_t mismatches  = 0u;
    };
    const auto run = [&](bool scoped, bool verify, bool fresh)
    {
        Outcome outcome;
        WithScopes(scoped,
                   [&]
        {
            WithVerification(verify,
                             [&]
            {
                const auto previousSink = Diagnostics::sink;
                Diagnostics::sink       = CountLayoutFailureWarnings;
                const auto restoreSink  = wil::scope_exit([previousSink] { Diagnostics::sink = previousSink; });
                t_layoutFailureWarnings = 0u;
                const auto totalsBefore = Detail::ReadLayoutScopeVerificationTotals();
                auto view               = std::make_unique<View>();
                auto root               = std::make_unique<FlexPanel>();
                FlexPanel* p            = root.get();
                auto* first             = p->AddChild<Label>(words);
                first->SetMultiline(true);
                auto* second = p->AddChild<Label>(L"b");
                second->SetMultiline(true);
                auto* text = p->AddChild<Label>(fresh ? kLonger : L"Short");
                view->Host().SetRoot(std::move(root));
                view->Prepare("W6.3 prepare");
                second->SetText(words);
                view->Prepare("W6.3 second text");
                view->width = 700u;
                view->Prepare("W6.3 arrangement over the budget");
                if (! fresh)
                {
                    text->SetText(kLonger);
                    view->Prepare("W6.3 edit");
                }
                outcome.label       = text->GetBounds();
                outcome.warnings    = t_layoutFailureWarnings;
                const auto totals   = Detail::ReadLayoutScopeVerificationTotals();
                outcome.notVerified = totals.notVerified - totalsBefore.notVerified;
                outcome.mismatches  = totals.mismatches - totalsBefore.mismatches;
            });
        });
        return outcome;
    };
    const Outcome scoped   = run(true, false, false);
    const Outcome eager    = run(false, false, false);
    const Outcome verified = run(true, true, false);
    PrintLine(std::format("    [W6.3] edit after an arrangement over the text budget: Label {} (eager {}); failure warnings {} (eager {}, with the "
                          "verification {}); verification: {} not verified, {} mismatches\n",
                          RectText(scoped.label),
                          RectText(eager.label),
                          scoped.warnings,
                          eager.warnings,
                          verified.warnings,
                          verified.notVerified,
                          verified.mismatches));
    Require(scoped.warnings > 0u, "W6.3: the arrangement fails over its budget");
    Require(SameRect(scoped.label, eager.label), "W6.3: an edit after an arrangement over the budget lays its owner out again");
    Require(SameRect(verified.label, scoped.label), "W6.3: the verification leaves the bounds as the pass without it");
    Require(verified.warnings == scoped.warnings, "W6.3: the verification's whole layout adds no layout failure warning");
    if (Detail::SetLayoutScopeVerificationForTest(Detail::LayoutScopeVerificationEnabled()))
        Require(verified.notVerified > 0u && verified.mismatches == 0u, "W6.3: a whole layout that fails counts as not verified, not as 0 mismatches");
}

// An intrinsic owner outside the library (it reads its child through Control::Measure in its own PrepareIntrinsicLayout) holds a
// FlexPanel. Its layout fails while the FlexPanel's content grows, so the FlexPanel keeps its old height; then a child edit that
// holds its size. The eager invalidation lays the owner out again; a cutoff below it must not keep the stale height.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FailingOwner final : public Panel
{
public:
    bool fail          = false;
    FlexPanel* content = nullptr;
    FailingOwner()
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
            return E_FAIL;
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

void TestFailedLayoutOfAnOwnerAboveAFlexPanelIsRetriedOnAnEditBelowIt()
{
    std::array<D2D1_RECT_F, 3> bounds{};
    const wchar_t* const kTall = L"Three lines\nof text\nin the owner";
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            auto view   = std::make_unique<View>();
            auto root   = std::make_unique<FlexPanel>();
            auto* owner = root->AddChild<FailingOwner>();
            RequireSucceeded(root->SetChildOptions(owner, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(400.0f, 300.0f)}), "W6.3 owner size");
            auto* step  = owner->content->AddChild<StepControl>();
            auto* label = owner->content->AddChild<Label>(run == 2 ? kTall : L"Short");
            label->SetMultiline(true);
            view->Host().SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            view->Prepare("W6.3 prepare");
            if (run != 2)
            {
                owner->fail = true;
                label->SetText(kTall);
                view->Prepare("W6.3 failing owner");
                owner->fail = false;
                step->SetValue(5); // holds at 400 DIP of width
                view->Prepare("W6.3 edit below the owner");
            }
            bounds[static_cast<size_t>(run)] = owner->content->GetBounds();
        });
    PrintLine(std::format("    [W6.3] edit below an owner whose layout failed: its FlexPanel {} (eager {}, fresh {})\n",
                          RectText(bounds[0]),
                          RectText(bounds[1]),
                          RectText(bounds[2])));
    Require(SameRect(bounds[1], bounds[2]), "W6.3: the eager pass lays the owner out again like a fresh tree");
    Require(SameRect(bounds[0], bounds[1]), "W6.3: below an owner whose layout failed nothing is a cutoff point");
}

// The Debug verification is not input. A press captures on a control inside a plain Panel; the application moves that control
// itself; a pass then prepares content only and arranges no intrinsic owner, so it does not compare the captured bounds and
// keeps the capture, as every pass did before W6.3 (layout scopes off). The verification's whole layout arranges every owner;
// before the fix it compared the captured bounds there and cancelled the capture. Hidden window host, non-activating; the
// press is a message handed to the host, not desktop input.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class CaptureProbe final : public Control
{
public:
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F, bool, UINT) override
    {
        host.CaptureMouse(this);
        return true;
    }
    void Paint(ControlHost&) const override
    {
    }
};
class ContentProbe final : public Control
{
public:
    ContentProbe()
    {
        EnableContentPreparation();
    }
    void Request() noexcept
    {
        RequestContentPreparation();
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    HRESULT PrepareContent(ControlHost&) noexcept override
    {
        return S_OK;
    }
};
#pragma warning(pop)

void TestLayoutVerificationKeepsACaptureAsThePassWithoutIt()
{
    const auto run = [](bool scoped, bool verify)
    {
        bool held = false;
        bool kept = false;
        WithScopes(scoped,
                   [&]
        {
            WithVerification(verify,
                             [&]
            {
                AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
                WindowHost& host = window.Host();
                auto root        = std::make_unique<Panel>();
                auto* probe      = root->AddChild<CaptureProbe>();
                probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 80.0f, 30.0f));
                auto* content = root->AddChild<ContentProbe>();
                content->SetBounds(D2D1::RectF(0.0f, 100.0f, 50.0f, 120.0f));
                auto* column = root->AddChild<FlexPanel>();
                column->SetBounds(D2D1::RectF(0.0f, 40.0f, 200.0f, 90.0f));
                column->AddChild<Label>(L"Value");
                host.SetRoot(std::move(root));
                Require(PrepareNativeContentForTests(host), "W6.3 capture: first preparation");
                bool handled = false;
                static_cast<void>(host.HandleMessage(window.Hwnd(),
                                                     WM_LBUTTONDOWN,
                                                     MK_LBUTTON,
                                                     MAKELPARAM(static_cast<int>(host.DipsToPixels(40.0f)), static_cast<int>(host.DipsToPixels(15.0f))),
                                                     handled));
                held = host.GetCapturedControl() == probe;
                probe->SetBounds(D2D1::RectF(4.0f, 0.0f, 84.0f, 30.0f)); // the application moves it (no intrinsic owner above it)
                content->Request();
                Require(PrepareNativeContentForTests(host), "W6.3 capture: content pass");
                kept = host.GetCapturedControl() == probe;
                if (host.GetCapturedControl() != nullptr)
                    host.ReleaseMouseCapture();
            });
        });
        return std::pair{held, kept};
    };
    const auto before   = run(false, false);
    const auto pruned   = run(true, false);
    const bool verifies = Detail::SetLayoutScopeVerificationForTest(Detail::LayoutScopeVerificationEnabled());
    const auto verified = verifies ? run(true, true) : pruned;
    PrintLine(std::format("    [W6.3] capture on a moved control across a content-only pass: kept {} with layout scopes off, {} on, {} with the "
                          "verification{}\n",
                          before.second,
                          pruned.second,
                          verified.second,
                          verifies ? "" : " (not in this build)"));
    Require(before.first && pruned.first && verified.first, "W6.3: the press captures");
    Require(pruned.second == before.second, "W6.3: layout scopes keep or cancel a capture as the eager pass does");
    Require(verified.second == pruned.second, "W6.3: the verification keeps or cancels a capture as the pass without it does");
}

// The cost of a check that finds a change: a chain of `depth` nested vertical FlexPanels with a multiline Label at the bottom
// whose height alternates (one line against two), ten edits, MeasureOverride runs scoped against eager; at the root and under a
// plain Panel with application-set bounds. Before the check started with its least recently used slot, a chain of four
// measured 110 against 100: a two-line-to-one edit first re-measured the Label and its parent at the old layout's height
// (69.2), which the new layout never asks.
void TestCutoffCheckThatFindsAChangeMeasuresNoMoreThanTheEagerPass()
{
    const wchar_t* const kOne = L"short";
    const wchar_t* const kTwo = L"short\nsecond line";
    for (const bool appBounds : {false, true})
        for (const size_t depth : {1u, 2u, 4u, 8u, 16u})
        {
            std::array<uint64_t, 2> executions{};
            std::array<D2D1_RECT_F, 2> bounds{};
            for (const bool scoped : {true, false})
                WithScopes(scoped,
                           [&]
                {
                    auto view = std::make_unique<View>();
                    std::unique_ptr<Control> owned;
                    FlexPanel* top = nullptr;
                    if (appBounds)
                    {
                        auto root = std::make_unique<Panel>();
                        top       = root->AddChild<FlexPanel>();
                        owned     = std::move(root);
                    }
                    else
                    {
                        auto root = std::make_unique<FlexPanel>();
                        top       = root.get();
                        owned     = std::move(root);
                    }
                    FlexPanel* level = top;
                    for (size_t index = 1u; index < depth; ++index)
                    {
                        level->AddChild<Label>(L"sibling");
                        level = level->AddChild<FlexPanel>();
                    }
                    auto* label = level->AddChild<Label>(kOne);
                    label->SetMultiline(true);
                    view->Host().SetRoot(std::move(owned));
                    for (const float width : {300.0f, 400.0f, 500.0f})
                    {
                        if (appBounds)
                            top->SetBounds(D2D1::RectF(0.0f, 0.0f, width, 590.0f));
                        else
                            view->width = static_cast<UINT>(width);
                        view->Prepare("W6.3 cost prepare");
                    }
                    uint64_t total = 0u;
                    for (int step = 0; step < 10; ++step)
                    {
                        const Detail::WorkCounterScope scope;
                        label->SetText(step % 2 ? kOne : kTwo);
                        view->Prepare("W6.3 cost edit");
                        total += scope.Delta().layout.measureOverrideExecutions;
                    }
                    executions[scoped ? 0u : 1u] = total;
                    bounds[scoped ? 0u : 1u]     = label->GetBounds();
                });
            PrintLine(std::format("    [W6.3] {} depth {}: ten size changes, {} MeasureOverride runs (eager {})\n",
                                  appBounds ? "application-set bounds" : "root",
                                  depth,
                                  executions[0],
                                  executions[1]));
            Require(SameRect(bounds[0], bounds[1]), "W6.3: the scoped and eager passes agree");
            Require(executions[0] <= executions[1], "W6.3: the check measures no more than the eager pass on these chains");
        }
}

// The Debug verification changes no counter and no bound: a scripted scene (edits that hold, that grow, a resize, a visibility
// change, a wrapping flip) run with the verification on and off gives identical per-step work counters and bounds.
void TestLayoutVerificationChangesNoCounterOrBound()
{
    if (! Detail::SetLayoutScopeVerificationForTest(Detail::LayoutScopeVerificationEnabled()))
    {
        PrintLine("    [W6.3] verification neutrality: not in this build\n");
        return;
    }
    struct Step
    {
        uint64_t measures = 0u;
        uint64_t hits     = 0u;
        uint64_t arranged = 0u;
        uint64_t visits   = 0u;
        uint64_t cutoffs  = 0u;
        std::vector<D2D1_RECT_F> bounds;
    };
    const auto run = [](bool verify)
    {
        std::vector<Step> steps;
        WithVerification(verify,
                         [&]
        {
            auto view   = std::make_unique<View>();
            auto root   = std::make_unique<FlexPanel>();
            auto* outer = root.get();
            std::vector<Control*> all;
            std::vector<Label*> labels;
            for (int s = 0; s < 3; ++s)
            {
                auto* section = outer->AddChild<FlexPanel>();
                all.push_back(section);
                auto* row = section->AddChild<FlexPanel>();
                static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
                all.push_back(row);
                for (int l = 0; l < 3; ++l)
                {
                    auto* label = row->AddChild<Label>(std::format(L"Value {}", l));
                    label->SetMultiline(l == 2);
                    labels.push_back(label);
                    all.push_back(label);
                }
                all.push_back(section->AddChild<Button>(L"Go"));
            }
            view->Host().SetRoot(std::move(root));
            view->Prepare("W6.3 neutrality prepare");
            for (int step = 0; step < 24; ++step)
            {
                const Detail::WorkCounterScope scope;
                Label* label = labels[static_cast<size_t>(step) % labels.size()];
                switch (step % 6)
                {
                    case 0: label->SetText(std::format(L"Value {}", step)); break;
                    case 1: label->SetText(L"A caption long enough to wrap at a narrow width"); break;
                    case 2: view->width = view->width == 800u ? 260u : 800u; break;
                    case 3: label->SetVisible(! label->IsVisible()); break;
                    case 4: label->SetMultiline(step % 12 < 6); break;
                    default: label->SetText(L"Ok"); break;
                }
                view->Prepare("W6.3 neutrality step");
                const auto delta = scope.Delta();
                Step record{delta.layout.measureOverrideExecutions,
                            delta.layout.measureCacheHits,
                            delta.layout.intrinsicArrangements,
                            delta.frame.treeVisitsPreparation,
                            delta.layout.measureCutoffs,
                            {}};
                for (const Control* control : all)
                    record.bounds.push_back(control->GetBounds());
                steps.push_back(std::move(record));
            }
        });
        return steps;
    };
    const auto off = run(false);
    const auto on  = run(true);
    size_t differ  = 0u;
    for (size_t index = 0u; index < off.size(); ++index)
    {
        const Step& a = off[index];
        const Step& b = on[index];
        bool same     = a.measures == b.measures && a.hits == b.hits && a.arranged == b.arranged && a.visits == b.visits && a.cutoffs == b.cutoffs &&
                        a.bounds.size() == b.bounds.size();
        for (size_t c = 0u; same && c < a.bounds.size(); ++c)
            same = SameRect(a.bounds[c], b.bounds[c]);
        differ += same ? 0u : 1u;
    }
    PrintLine(std::format("    [W6.3] verification on against off: {} of {} steps differ\n", differ, off.size()));
    Require(differ == 0u, "W6.3: the verification changes no counter and no bound");
}

// A queued assignment on a control in a popup host (a hidden, non-activating WS_POPUP window owned by the owner host's window)
// belongs to that host: the owner host's preparation does not resolve it, a measurement through the owner host is refused
// without resolving it, and the popup's own preparation lays the popup out like the eager pass and a fresh tree. Then a section
// with an assignment queued in the owner host moves into the popup's PageHost and is assigned again there.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct PopupPair
{
    AttachedHostWindow owner{WindowHost::PresentationMode::HwndSwapChain, true};
    wil::unique_hwnd popupWindow;
    WindowHost popup;
    PopupPair()
    {
        popupWindow.reset(CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                          L"STATIC",
                                          L"W6.3 popup host",
                                          WS_POPUP,
                                          -32000,
                                          -32000,
                                          300,
                                          200,
                                          owner.Hwnd(),
                                          nullptr,
                                          GetModuleHandleW(nullptr),
                                          nullptr));
        Require(popupWindow != nullptr, "W6.3 popup window created");
        Require(popup.Attach(popupWindow.get(), WindowHost::AttachOptions{.forceWarp = true}), "W6.3 popup host attached");
    }
    ~PopupPair()
    {
        popup.SetRoot(nullptr);
        popup.Detach();
        owner.Host().SetRoot(nullptr);
    }
};
#pragma warning(pop)

void TestQueuedAssignmentInAPopupHostBelongsToThatHost()
{
    const wchar_t* const kLong  = L"A popup caption long enough to need more width than before";
    const wchar_t* const kMoved = L"A moved caption that needs a lot more width than the first";
    struct Outcome
    {
        D2D1_RECT_F popupLabel{};
        D2D1_RECT_F popupRow{};
        D2D1_RECT_F movedLabel{};
        D2D1_RECT_F rowBeforePopupPass{};
        HRESULT ownerMeasure = S_OK;
    };
    const auto run = [&](bool scoped, bool fresh)
    {
        Outcome outcome;
        WithScopes(scoped,
                   [&]
        {
            PopupPair pair;
            auto ownerRoot      = std::make_unique<FlexPanel>();
            FlexPanel* ownerTop = ownerRoot.get();
            ownerRoot->AddChild<Label>(L"Owner");
            auto* section = ownerRoot->AddChild<FlexPanel>();
            static_cast<void>(section->SetOrientation(StackOrientation::Horizontal));
            auto* moved = section->AddChild<Label>(fresh ? kMoved : L"Short");
            section->AddChild<Button>(L"After");
            auto popupRoot = std::make_unique<FlexPanel>();
            auto* row      = popupRoot->AddChild<FlexPanel>();
            static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
            auto* label = row->AddChild<Label>(fresh ? kLong : L"Short");
            row->AddChild<Button>(L"After");
            auto* pages = popupRoot->AddChild<PageHost>();
            RequireSucceeded(popupRoot->SetChildOptions(pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(290.0f, 60.0f)}), "W6.3 popup pages");
            pair.owner.Host().SetRoot(std::move(ownerRoot));
            pair.popup.SetRoot(std::move(popupRoot));
            Require(PrepareNativeContentForTests(pair.owner.Host()) && PrepareNativeContentForTests(pair.popup), "W6.3 popup first preparation");
            if (! fresh)
            {
                label->SetText(kLong);
                Require(PrepareNativeContentForTests(pair.owner.Host()), "W6.3 owner preparation with the popup's assignment queued");
                DesiredSize ignored;
                outcome.ownerMeasure       = row->Measure(MeasureContext{pair.owner.Host()}, LayoutConstraints::AtMost(300.0f, std::nullopt), ignored);
                outcome.rowBeforePopupPass = row->GetBounds();
                Require(PrepareNativeContentForTests(pair.popup), "W6.3 popup preparation");
                moved->SetText(L"Queued in the owner host");
                std::unique_ptr<Control> taken = ownerTop->TakeChild(1u);
                Require(taken != nullptr, "W6.3 section taken from the owner host");
                pages->SetPage(std::move(taken));
                moved->SetText(kMoved);
                Require(PrepareNativeContentForTests(pair.owner.Host()) && PrepareNativeContentForTests(pair.popup), "W6.3 after the move");
            }
            else
            {
                std::unique_ptr<Control> taken = ownerTop->TakeChild(1u);
                pages->SetPage(std::move(taken));
                Require(PrepareNativeContentForTests(pair.owner.Host()) && PrepareNativeContentForTests(pair.popup), "W6.3 fresh after the move");
            }
            outcome.popupLabel = label->GetBounds();
            outcome.popupRow   = row->GetBounds();
            outcome.movedLabel = moved->GetBounds();
        });
        return outcome;
    };
    const Outcome scoped = run(true, false);
    const Outcome eager  = run(false, false);
    const Outcome fresh  = run(true, true);
    PrintLine(std::format("    [W6.3] popup host: label {} row {} moved {} (eager {} {} {}, fresh {} {} {}); measure through the owner host {:#x}\n",
                          RectText(scoped.popupLabel),
                          RectText(scoped.popupRow),
                          RectText(scoped.movedLabel),
                          RectText(eager.popupLabel),
                          RectText(eager.popupRow),
                          RectText(eager.movedLabel),
                          RectText(fresh.popupLabel),
                          RectText(fresh.popupRow),
                          RectText(fresh.movedLabel),
                          static_cast<uint32_t>(scoped.ownerMeasure)));
    Require(scoped.ownerMeasure == E_INVALIDARG && eager.ownerMeasure == E_INVALIDARG, "W6.3: a popup control is not measured through its owner host");
    Require(SameRect(scoped.rowBeforePopupPass, eager.rowBeforePopupPass), "W6.3: the owner host's preparation leaves the popup as the eager pass does");
    Require(SameRect(eager.popupLabel, fresh.popupLabel) && SameRect(eager.popupRow, fresh.popupRow) && SameRect(eager.movedLabel, fresh.movedLabel),
            "W6.3: the eager pass equals a fresh tree");
    Require(SameRect(scoped.popupLabel, eager.popupLabel) && SameRect(scoped.popupRow, eager.popupRow) && SameRect(scoped.movedLabel, eager.movedLabel),
            "W6.3: the popup host lays its queued assignments out as the eager pass does");
}

// An assignment made from inside a layout: a control's MeasureOverride, or a control's size callback (OnBoundsChanged) during
// its FlexPanel's arrangement, sets a sibling Label's text once. The resolution that follows runs inside the parent's
// computation (the next measurement reads the revision): its check must not record its measurements as that computation's
// reads. After the view settles, the scoped pass equals the eager pass and a fresh tree, for a text of the same size and a longer
// one, with the Debug verification on in the scoped world.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class AssigningMeasure final : public Control
{
public:
    mutable Label* target = nullptr;
    const wchar_t* text   = nullptr;
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (target && text)
        {
            Label* const assigned = std::exchange(target, nullptr);
            assigned->SetText(text);
        }
        result.sizeDip = D2D1::SizeF(0.1f * constraints.maximumWidthDip.value_or(600.0f), 12.0f); // moves with the width
        return S_OK;
    }
};
class AssigningBounds final : public Control
{
public:
    Label* target       = nullptr;
    const wchar_t* text = nullptr;
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        result.sizeDip = D2D1::SizeF(0.1f * constraints.maximumWidthDip.value_or(600.0f), 12.0f); // moves with the width
        return S_OK;
    }
    void OnBoundsChanged() noexcept override
    {
        if (target && text)
            std::exchange(target, nullptr)->SetText(text);
    }
};
#pragma warning(pop)

void TestAssignmentFromInsideALayoutAgreesWithTheEagerPass()
{
    const std::array<const wchar_t*, 2> texts{L"Value 2", L"A caption long enough to need much more width than the label had"};
    for (const bool fromBounds : {false, true})
        for (const wchar_t* const text : texts)
        {
            std::array<D2D1_RECT_F, 3> label{};
            std::array<D2D1_RECT_F, 3> row{};
            uint64_t mismatches = 0u;
            for (const int run : {0, 1, 2})
                WithScopes(run != 1,
                           [&]
                {
                    WithVerification(run == 0,
                                     [&]
                    {
                        auto view  = std::make_unique<View>();
                        auto root  = std::make_unique<FlexPanel>();
                        auto* line = root->AddChild<FlexPanel>();
                        static_cast<void>(line->SetOrientation(StackOrientation::Horizontal));
                        AssigningMeasure* measure = nullptr;
                        AssigningBounds* bounds   = nullptr;
                        if (fromBounds)
                            bounds = line->AddChild<AssigningBounds>();
                        else
                            measure = line->AddChild<AssigningMeasure>();
                        auto* target = line->AddChild<Label>(run == 2 ? text : L"Value 1");
                        RequireSucceeded(line->SetChildOptions(target, FlexChildOptions{.constraints = {.minimumDip = D2D1::SizeF(120.0f, 0.0f)}}),
                                         "W6.3 target minimum");
                        line->AddChild<Button>(L"After");
                        view->Host().SetRoot(std::move(root));
                        view->Settle("W6.3 prepare");
                        const Detail::WorkCounterScope scope;
                        if (run != 2)
                        {
                            if (measure)
                            {
                                measure->target = target;
                                measure->text   = text;
                            }
                            else
                            {
                                bounds->target = target;
                                bounds->text   = text;
                            }
                        }
                        view->width = 700u; // the measurement and the arrangement run again
                        view->Settle("W6.3 assignment inside the layout");
                        label[static_cast<size_t>(run)] = target->GetBounds();
                        row[static_cast<size_t>(run)]   = line->GetBounds();
                        if (run == 0)
                            mismatches = scope.Delta().layout.scopeVerifyMismatches;
                    });
                });
            PrintLine(std::format("    [W6.3] assignment from inside {} ({}): Label {} row {} (eager {} {}, fresh {} {}); {} verification mismatches\n",
                                  fromBounds ? "a size callback" : "a MeasureOverride",
                                  text == texts[0] ? "same size" : "longer",
                                  RectText(label[0]),
                                  RectText(row[0]),
                                  RectText(label[1]),
                                  RectText(row[1]),
                                  RectText(label[2]),
                                  RectText(row[2]),
                                  mismatches));
            Require(SameRect(label[1], label[2]) && SameRect(row[1], row[2]), "W6.3: the eager pass settles like a fresh tree");
            Require(SameRect(label[0], label[1]) && SameRect(row[0], row[1]), "W6.3: an assignment from inside a layout settles as the eager pass does");
            Require(mismatches == 0u, "W6.3: every pruned pass equals a whole layout");
        }
}
} // namespace

void RunLayoutScopeFailureTests()
{
    DXUI_RUN_TEST(TestFailedParentMeasureLeavesNoStaleSlot);
    DXUI_RUN_TEST(TestParentMeasureOverItsTextBudgetLeavesNoStaleSlot);
    DXUI_RUN_TEST(TestSupersededParentMeasureLeavesNoStaleSlot);
    DXUI_RUN_TEST(TestFailedArrangementLaysItsOwnerOutAgainOnAnEditAfterTheFailure);
    DXUI_RUN_TEST(TestFailedArrangementLaysItsOwnerOutAgainOnAnEditBeforeTheFailure);
    DXUI_RUN_TEST(TestArrangementOverTheTextBudgetLaysItsOwnerOutAgain);
    DXUI_RUN_TEST(TestFailedLayoutOfAnOwnerAboveAFlexPanelIsRetriedOnAnEditBelowIt);
    DXUI_RUN_TEST(TestLayoutVerificationKeepsACaptureAsThePassWithoutIt);
    DXUI_RUN_TEST(TestCutoffCheckThatFindsAChangeMeasuresNoMoreThanTheEagerPass);
    DXUI_RUN_TEST(TestLayoutVerificationChangesNoCounterOrBound);
    DXUI_RUN_TEST(TestQueuedAssignmentInAPopupHostBelongsToThatHost);
    DXUI_RUN_TEST(TestAssignmentFromInsideALayoutAgreesWithTheEagerPass);
}
