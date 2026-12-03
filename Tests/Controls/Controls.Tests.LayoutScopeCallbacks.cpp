#include "Controls.Tests.LayoutScopeCallbacks.h"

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
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Layout invalidation scopes (W6.3) around application callbacks (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation
// scopes"): an assignment made from a callback during a preparation pass or between passes is laid out as the eager pass lays it
// out; an owner whose layout keeps failing costs what the eager pass costs and lets its host go idle; the Debug verification
// excludes only what a failed owner places. Each scene runs with layout scopes on and off (the eager invalidation and whole-tree
// walk of the base, Detail::SetLayoutScopePruningForTest(false)).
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

constexpr const wchar_t* kLonger = L"A caption much longer than the first one";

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
    void Prepare()
    {
        RequireSucceeded(view.Prepare(width, height, 96.0f), "W6.3 prepare");
    }
    // Prepares until the view asks for nothing more, at most eight turns; returns the turns taken.
    int Settle()
    {
        for (int turn = 0; turn < 8; ++turn)
        {
            Prepare();
            if (! view.NeedsPreparation())
                return turn + 1;
        }
        return 8;
    }
};

// Height: `value` x 10 below 200 DIP of width, 20 at 200 and above.
class NarrowStep final : public Control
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

// Height: `value` x 10 at 650 DIP of width and above, 20 below: an edit shows only at a wide constraint.
class WideStep final : public Control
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
        result.sizeDip    = D2D1::SizeF((std::min)(width, 120.0f), width >= 650.0f ? 10.0f * static_cast<float>(_value) : 20.0f);
        return S_OK;
    }

private:
    int _value = 1;
};

// A child whose measurement, once armed, measures its parent at `width` (an application control that sizes itself from its
// container's natural size): the parent's cache is reordered while the parent's own measurement runs.
class ParentMeasurer final : public Control
{
public:
    mutable bool armed = false;
    float width        = 333.0f;
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints&, DesiredSize& result) const override
    {
        if (armed)
        {
            armed = false;
            DesiredSize ignored;
            static_cast<void>(GetParent()->Measure(MeasureContext{context.host}, LayoutConstraints::AtMost(width, std::nullopt), ignored));
        }
        result.sizeDip = D2D1::SizeF(10.0f, 10.0f);
        return S_OK;
    }
};

// An application measurement with one callback, which can run while a sibling's cached result is being read.
class MeasureCallback final : public Control
{
public:
    mutable std::function<void()> onMeasure;
    void Touch() noexcept
    {
        Assign(_stamp, _stamp + 1u, Affects::Layout);
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        auto action = std::exchange(onMeasure, {});
        if (action)
            action();
        result.sizeDip = D2D1::SizeF(10.0f, 10.0f);
        return S_OK;
    }

private:
    unsigned _stamp = 0u;
};

// The application callbacks an assignment is made from.
enum class Callback : uint8_t
{
    ContentPreparation, // PrepareContent, during the pass
    SizeCallback,       // OnBoundsChanged, during an arrangement of the pass
    LayoutCallback,     // an application owner's PrepareIntrinsicLayout, during the pass
    Measure,            // MeasureOverride, during a resolution or an arrangement
    Paint,              // Paint, after the pass, in the same preparation
    AnimationTick,      // Tick, between passes
    AccessibilityInvoke // a UI Automation Invoke, between passes (window host)
};
[[nodiscard]] const char* CallbackName(Callback callback) noexcept
{
    switch (callback)
    {
        case Callback::ContentPreparation: return "content preparation";
        case Callback::SizeCallback: return "size callback";
        case Callback::LayoutCallback: return "layout callback";
        case Callback::Measure: return "MeasureOverride";
        case Callback::Paint: return "paint";
        case Callback::AnimationTick: return "animation tick";
        case Callback::AccessibilityInvoke: return "accessibility invoke";
    }
    return "?";
}

// A control that, once armed, sets `target`'s text from the callback `kind` names, once.
class Assigner final : public Control
{
public:
    Callback kind           = Callback::ContentPreparation;
    Label* target           = nullptr;
    mutable bool armed      = false;
    mutable uint64_t called = 0u;
    void Init(Callback callback, Label* label) noexcept
    {
        kind   = callback;
        target = label;
        if (kind == Callback::ContentPreparation)
            EnableContentPreparation();
    }
    // Arms the callback and asks for what calls it.
    void Arm(ControlHost& host) noexcept
    {
        armed = true;
        switch (kind)
        {
            case Callback::ContentPreparation: RequestContentPreparation(true); break;
            case Callback::SizeCallback:
            case Callback::Measure: Assign(_value, _value + 2, Affects::Layout); break;
            case Callback::Paint: RequestInvalidate(); break;
            case Callback::AnimationTick: host.RequestAnimation(*this); break;
            case Callback::LayoutCallback:
            case Callback::AccessibilityInvoke: break; // other controls assign from these
        }
    }
    void Paint(ControlHost&) const override
    {
        if (kind == Callback::Paint)
            Fire();
    }
    bool Tick(ControlHost&, uint64_t) override
    {
        if (kind == Callback::AnimationTick)
            Fire();
        return false;
    }

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost&) noexcept override
    {
        if (kind == Callback::ContentPreparation)
            Fire();
        return S_OK;
    }
    void OnBoundsChanged() noexcept override
    {
        Control::OnBoundsChanged();
        if (kind == Callback::SizeCallback)
            Fire();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints&, DesiredSize& result) const override
    {
        if (kind == Callback::Measure)
            Fire();
        result.sizeDip = D2D1::SizeF(50.0f, 10.0f * static_cast<float>(_value));
        return S_OK;
    }

private:
    void Fire() const noexcept
    {
        if (! armed || ! target)
            return;
        armed = false;
        ++called;
        target->SetText(kLonger);
    }
    int _value = 1;
};

// An application intrinsic owner whose layout, once armed, sets `target`'s text.
class AssigningOwner final : public Panel
{
public:
    Label* target   = nullptr;
    bool armed      = false;
    uint64_t called = 0u;
    AssigningOwner()
    {
        EnableIntrinsicLayout();
    }
    void Arm() noexcept
    {
        armed = true;
        RequestIntrinsicLayout();
    }

protected:
    HRESULT PrepareIntrinsicLayout(const MeasureContext&) noexcept override
    {
        if (armed && target)
        {
            armed = false;
            ++called;
            target->SetText(kLonger);
        }
        return S_OK;
    }
};

class Flaky final : public Control
{
public:
    bool fail                 = false;
    HRESULT failure           = E_FAIL;
    mutable uint64_t failures = 0u;
    int generation            = 0;
    // A layout input that changes nothing in the size (the application's data changed): the control is measured again.
    void Touch() noexcept
    {
        Assign(generation, generation + 1, Affects::Layout);
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (fail)
        {
            ++failures;
            return failure;
        }
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(40.0f), 40.0f), 10.0f);
        return S_OK;
    }
};

// An application intrinsic owner whose layout always fails while `fail` is set (a corner of a form whose data is unavailable).
class BrokenOwner final : public Panel
{
public:
    bool fail      = true;
    uint64_t calls = 0u;
    BrokenOwner()
    {
        EnableIntrinsicLayout();
    }

protected:
    HRESULT PrepareIntrinsicLayout(const MeasureContext&) noexcept override
    {
        ++calls;
        return fail ? E_FAIL : S_OK;
    }
};
#pragma warning(pop)

[[nodiscard]] DesiredSize MeasureAt(const Control& control, ControlHost& host, float width)
{
    DesiredSize size;
    static_cast<void>(control.Measure(MeasureContext{host}, LayoutConstraints::AtMost(width, std::nullopt), size));
    return size;
}

// The first element below `fragment` (depth first, at most `budget` elements) that exposes the Invoke pattern and is named `name`.
[[nodiscard]] wil::com_ptr_nothrow<IInvokeProvider> FindInvoke(IRawElementProviderFragment& fragment, std::wstring_view name, int& budget)
{
    if (--budget < 0)
        return nullptr;
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    if (SUCCEEDED(fragment.QueryInterface(IID_PPV_ARGS(simple.put()))) && simple)
    {
        wil::com_ptr_nothrow<IUnknown> pattern;
        if (SUCCEEDED(simple->GetPatternProvider(UIA_InvokePatternId, pattern.put())) && pattern &&
            ReadProviderStringProperty(*simple.get(), UIA_NamePropertyId, "W6.3 accessibility name") == name)
        {
            wil::com_ptr_nothrow<IInvokeProvider> invoke;
            if (SUCCEEDED(pattern.query_to(invoke.put())))
                return invoke;
        }
    }
    wil::com_ptr_nothrow<IRawElementProviderFragment> child;
    if (FAILED(fragment.Navigate(NavigateDirection_FirstChild, child.put())))
        return nullptr;
    while (child)
    {
        if (auto found = FindInvoke(*child.get(), name, budget))
            return found;
        wil::com_ptr_nothrow<IRawElementProviderFragment> next;
        if (FAILED(child->Navigate(NavigateDirection_NextSibling, next.put())))
            return nullptr;
        child = std::move(next);
    }
    return nullptr;
}

// One scene: a root FlexPanel holding a horizontal FlexPanel with a Label, and the control that assigns the Label's text from
// `callback`, before or after the Label's branch in the walk. After the scene settles the callback is armed; then four turns
// (an embedded Prepare, or a window host's frame), the Label's bounds recorded after each.
struct CallbackOutcome
{
    std::array<D2D1_RECT_F, 4> label{};
    std::array<bool, 4> needsMore{}; // embedded only: NeedsPreparation after the turn
    D2D1_RECT_F before{};
    uint64_t called = 0u;
};
[[nodiscard]] CallbackOutcome RunCallbackScene(Callback callback, bool windowHost, bool assignerFirst, bool scoped)
{
    CallbackOutcome outcome;
    WithScopes(scoped,
               [&]
    {
        std::unique_ptr<View> view;
        std::unique_ptr<AttachedHostWindow> window;
        if (windowHost)
            window = std::make_unique<AttachedHostWindow>(WindowHost::PresentationMode::HwndSwapChain, true);
        else
            view = std::make_unique<View>();
        ControlHost& host      = windowHost ? static_cast<ControlHost&>(window->Host()) : view->Host();
        auto root              = std::make_unique<FlexPanel>();
        Assigner* assigner     = nullptr;
        AssigningOwner* owner  = nullptr;
        Button* button         = nullptr;
        Label* label           = nullptr;
        uint64_t invoked       = 0u;
        const auto addAssigner = [&]
        {
            if (callback == Callback::LayoutCallback)
            {
                owner = root->AddChild<AssigningOwner>();
                RequireSucceeded(root->SetChildOptions(owner, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(100.0f, 20.0f)}), "W6.3 owner size");
            }
            else if (callback == Callback::AccessibilityInvoke)
            {
                button = root->AddChild<Button>(L"Publish");
                button->SetAccessibleInvokeResult([&](ControlHost&)
                {
                    ++invoked;
                    label->SetText(kLonger);
                    return S_OK;
                });
            }
            else
                assigner = root->AddChild<Assigner>();
        };
        if (assignerFirst)
            addAssigner();
        auto* branch = root->AddChild<FlexPanel>();
        static_cast<void>(branch->SetOrientation(StackOrientation::Horizontal));
        label = branch->AddChild<Label>(L"Short");
        if (! assignerFirst)
            addAssigner();
        if (assigner)
            assigner->Init(callback, label);
        if (owner)
            owner->target = label;
        host.SetRoot(std::move(root));
        const auto turn = [&]
        {
            if (windowHost)
                Require(window->Host().RenderInitialFrameForShow(), "W6.3 window frame");
            else
                view->Prepare();
        };
        if (windowHost)
        {
            Require(PrepareNativeContentForTests(window->Host()), "W6.3 window first preparation");
            for (int settle = 0; settle < 3; ++settle)
                turn();
        }
        else
            view->Settle();
        outcome.before = label->GetBounds();
        if (assigner)
            assigner->Arm(host);
        if (owner)
            owner->Arm();
        if (callback == Callback::AnimationTick)
        {
            // The first supplied tick of an embedded view sets its clock's baseline; the second ticks.
            if (windowHost)
                static_cast<void>(window->Host().DebugAnimationTickForTest(window->Host().GetAnimationTickMs() + 16u));
            else
            {
                static_cast<void>(view->view.AdvanceAnimation(1'000u));
                static_cast<void>(view->view.AdvanceAnimation(1'016u));
            }
        }
        if (button)
        {
            wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> rootProvider;
            rootProvider.attach(CreateWindowHostAccessibilityProvider(window->Hwnd()));
            Require(rootProvider != nullptr, "W6.3 window accessibility provider");
            wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
            RequireSucceeded(rootProvider.query_to(fragment.put()), "W6.3 root fragment");
            int budget        = 64;
            const auto invoke = FindInvoke(*fragment.get(), L"Publish", budget);
            Require(invoke != nullptr, "W6.3 the button exposes Invoke");
            RequireSucceeded(invoke->Invoke(), "W6.3 accessibility invoke");
        }
        for (size_t index = 0u; index < outcome.label.size(); ++index)
        {
            turn();
            outcome.label[index]     = label->GetBounds();
            outcome.needsMore[index] = ! windowHost && view->view.NeedsPreparation();
        }
        outcome.called = assigner ? assigner->called : (owner ? owner->called : invoked);
    });
    return outcome;
}

// The table of callbacks and hosts: the scoped pass gives the Label the eager pass's final bounds no later than the eager pass and
// keeps them, and an embedded view asks for more preparation only after a turn after which the eager view asks too, for the
// assigning control before and after the Label's branch in the walk.
void TestAssignmentFromACallbackIsLaidOutAsTheEagerPass()
{
    constexpr std::array<Callback, 7> kCallbacks{Callback::ContentPreparation,
                                                 Callback::SizeCallback,
                                                 Callback::LayoutCallback,
                                                 Callback::Measure,
                                                 Callback::Paint,
                                                 Callback::AnimationTick,
                                                 Callback::AccessibilityInvoke};
    uint64_t differ = 0u;
    for (const Callback callback : kCallbacks)
        for (const bool windowHost : {false, true})
            for (const bool assignerFirst : {true, false})
            {
                // The accessibility tree of a window host only; the walk order does not matter between passes. A hidden test
                // window's schedule holds its animation requests until the window is shown, which this test never does.
                if ((callback == Callback::AccessibilityInvoke && (! windowHost || ! assignerFirst)) || (callback == Callback::AnimationTick && windowHost))
                    continue;
                const CallbackOutcome scoped = RunCallbackScene(callback, windowHost, assignerFirst, true);
                const CallbackOutcome eager  = RunCallbackScene(callback, windowHost, assignerFirst, false);
                // The turn after which the Label holds its final bounds (1-based).
                const auto settledAt = [](const CallbackOutcome& outcome)
                {
                    size_t at = outcome.label.size();
                    while (at > 1u && SameRect(outcome.label[at - 2u], outcome.label.back()))
                        --at;
                    return at;
                };
                // Turn by turn as the eager pass, or sooner: an assignment from a MeasureOverride is made during the resolution
                // that starts the pass, which lays it out in that pass, where the eager pass meets it during the arrangement and
                // lays it out in the next.
                bool same = SameRect(scoped.label.back(), eager.label.back()) && settledAt(scoped) <= settledAt(eager) && ! scoped.needsMore.back();
                for (size_t index = settledAt(eager) - 1u; index < scoped.label.size(); ++index)
                    same = same && SameRect(scoped.label[index], eager.label[index]);
                for (size_t index = 0u; index < scoped.needsMore.size(); ++index)
                    same = same && (! scoped.needsMore[index] || eager.needsMore[index]);
                PrintLine(std::format("    [W6.3] assignment from a {} ({} host, assigning control {} the Label's branch): Label {} from turn {} "
                                      "(eager {} from turn {}), needs more after turn 1: {} (eager {}), callback ran {} (eager {}){}\n",
                                      CallbackName(callback),
                                      windowHost ? "window" : "embedded",
                                      assignerFirst ? "before" : "after",
                                      RectText(scoped.label.back()),
                                      settledAt(scoped),
                                      RectText(eager.label.back()),
                                      settledAt(eager),
                                      scoped.needsMore[0],
                                      eager.needsMore[0],
                                      scoped.called,
                                      eager.called,
                                      same ? "" : " DIFFERS"));
                Require(scoped.called == 1u && eager.called == 1u, "W6.3: the callback ran and assigned once");
                Require(! SameRect(eager.label.back(), eager.before), "W6.3: the assignment changes the Label's bounds");
                differ += same ? 0u : 1u;
            }
    Require(differ == 0u, "W6.3: an assignment from a callback is laid out as the eager pass lays it out, turn by turn");
}

// The scene of the content-preparation row alone, by the turns an embedded view takes to settle: the pass during which the
// assignment was made asks for another preparation, as the eager pass does (it reported none, and the Label kept (0, 0, 30.8,
// 17.3) against (0, 0, 232.8, 17.3)).
void TestAssignmentFromAContentPreparationIsLaidOut()
{
    for (const bool assignerFirst : {false, true})
    {
        std::array<int, 2> turns{};
        std::array<D2D1_RECT_F, 2> label{};
        for (const bool scoped : {true, false})
            WithScopes(scoped,
                       [&]
            {
                auto view   = std::make_unique<View>();
                auto root   = std::make_unique<FlexPanel>();
                auto* first = assignerFirst ? root->AddChild<Assigner>() : nullptr;
                auto* f     = root->AddChild<FlexPanel>();
                static_cast<void>(f->SetOrientation(StackOrientation::Horizontal));
                auto* target             = f->AddChild<Label>(L"Short");
                Assigner* const assigner = first ? first : root->AddChild<Assigner>();
                assigner->Init(Callback::ContentPreparation, target);
                view->Host().SetRoot(std::move(root));
                view->Settle();
                assigner->Arm(view->Host());
                turns[scoped ? 0u : 1u] = view->Settle();
                label[scoped ? 0u : 1u] = target->GetBounds();
            });
        PrintLine(std::format("    [W6.3] content preparation assigns a Label (assigning control {} its branch): Label {} after {} turns (eager {} after {})\n",
                              assignerFirst ? "before" : "after",
                              RectText(label[0]),
                              turns[0],
                              RectText(label[1]),
                              turns[1]));
        Require(SameRect(label[0], label[1]), "W6.3: an assignment from a content preparation is laid out as the eager pass lays it out");
        Require(turns[0] == turns[1], "W6.3: in as many turns as the eager pass");
    }
}

// A size callback during one branch's arrangement assigns a Label in another branch, a declared-size FlexPanel before it.
void TestAssignmentFromASizeCallbackIntoAnotherBranchIsLaidOut()
{
    std::array<D2D1_RECT_F, 3> label{};
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            const bool fresh = run == 2;
            auto view        = std::make_unique<View>();
            auto root        = std::make_unique<FlexPanel>();
            auto* f          = root->AddChild<FlexPanel>();
            RequireSucceeded(root->SetChildOptions(f, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(600.0f, 100.0f)}), "W6.3 F size");
            static_cast<void>(f->SetOrientation(StackOrientation::Horizontal));
            auto* target = f->AddChild<Label>(fresh ? kLonger : L"Short");
            auto* c      = root->AddChild<FlexPanel>();
            auto* q      = c->AddChild<Assigner>();
            q->Init(Callback::SizeCallback, fresh ? nullptr : target);
            view->Host().SetRoot(std::move(root));
            view->Settle();
            q->Arm(view->Host());
            view->Settle();
            label[static_cast<size_t>(run)] = target->GetBounds();
        });
    PrintLine(std::format("    [W6.3] size callback assigns a Label in another branch: Label {} (eager {}, fresh {})\n",
                          RectText(label[0]),
                          RectText(label[1]),
                          RectText(label[2])));
    Require(SameRect(label[1], label[2]), "W6.3: the eager pass lays the Label out like a fresh tree");
    Require(SameRect(label[0], label[1]), "W6.3: an assignment resolved inside another branch's arrangement is laid out");
}

// The exit "stored in another slot": P, the root FlexPanel, measured by the application at 600, then at 700 while its first
// child measures P at 333 during that measurement (the outer result lands in another slot); a WideStep edit that shows only at
// 700, then P at 600 and at 700. P at 700 answers as the eager pass and a fresh tree.
void TestResultStoredInAnotherSlotLeavesNoStaleAnswer()
{
    std::array<float, 3> heights{};
    for (const int run : {0, 1, 2})
        WithScopes(run != 1,
                   [&]
        {
            ControlHost host;
            auto root    = std::make_unique<FlexPanel>();
            FlexPanel* p = root.get();
            auto* nested = p->AddChild<ParentMeasurer>();
            auto* step   = p->AddChild<WideStep>();
            host.SetRoot(std::move(root));
            if (run == 2)
                step->SetValue(5);
            static_cast<void>(MeasureAt(*p, host, 600.0f));
            if (run != 2)
            {
                nested->armed = true;
                static_cast<void>(MeasureAt(*p, host, 700.0f));
                step->SetValue(5);
                static_cast<void>(MeasureAt(*p, host, 600.0f));
            }
            else
                static_cast<void>(MeasureAt(*p, host, 700.0f));
            heights[static_cast<size_t>(run)] = MeasureAt(*p, host, 700.0f).sizeDip.height;
        });
    PrintLine(std::format("    [W6.3] result stored in another slot: P at 700 is {} high (eager {}, fresh {})\n", heights[0], heights[1], heights[2]));
    Require(heights[1] == heights[2], "W6.3: the eager pass equals a fresh tree");
    Require(heights[0] == heights[1], "W6.3: a result stored in another slot leaves no stale answer after a child's edit");
}

// An owner that fails for ever: M, a declared-size FlexPanel holding a child that always fails, a NarrowStep and a Label. The
// host goes idle while M fails, each edit below M tries M again and costs no more than the eager pass, and once the child
// recovers an edit that holds is cut off again (the mark does not outlive a success).
struct OwnerOutcome
{
    uint64_t failedOnce           = 0u;
    uint64_t idleArrangements     = 0u;
    uint64_t editArrangements     = 0u;
    uint64_t editMeasures         = 0u;
    uint64_t afterEditIdleArrange = 0u;
    D2D1_RECT_F label{};
    uint64_t cutoffsAfterRecovery = 0u;
    D2D1_RECT_F labelAfterRecovery{};
};
[[nodiscard]] OwnerOutcome RunFailingOwner(bool scoped)
{
    OwnerOutcome outcome;
    WithScopes(scoped,
               [&]
    {
        auto view    = std::make_unique<View>();
        auto root    = std::make_unique<FlexPanel>();
        FlexPanel* r = root.get();
        auto* m      = root->AddChild<FlexPanel>();
        RequireSucceeded(root->SetChildOptions(m, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(400.0f, 200.0f)}), "W6.3 M size");
        auto* flaky = m->AddChild<Flaky>();
        auto* step  = m->AddChild<NarrowStep>();
        auto* label = m->AddChild<Label>(L"Short");
        for (int index = 0; index < 4; ++index)
            r->AddChild<Label>(L"Filler");
        view->Host().SetRoot(std::move(root));
        view->Settle();
        flaky->fail = true;
        flaky->Touch();
        view->Settle();
        outcome.failedOnce = flaky->failures;
        {
            const Detail::WorkCounterScope scope;
            for (int pass = 0; pass < 3; ++pass)
                view->Settle();
            outcome.idleArrangements = scope.Delta().layout.intrinsicArrangements;
        }
        for (int edit = 0; edit < 6; ++edit)
        {
            const Detail::WorkCounterScope scope;
            step->SetValue(2 + edit % 2);
            view->Settle();
            outcome.editArrangements += scope.Delta().layout.intrinsicArrangements;
            outcome.editMeasures += scope.Delta().layout.measureOverrideExecutions;
        }
        {
            const Detail::WorkCounterScope scope;
            view->Settle();
            view->Settle();
            outcome.afterEditIdleArrange = scope.Delta().layout.intrinsicArrangements;
        }
        outcome.label = label->GetBounds();
        flaky->fail   = false; // silently, as an application's data that becomes available again
        step->SetValue(5);
        view->Settle();
        {
            const Detail::WorkCounterScope scope;
            step->SetValue(4); // holds at 400 DIP of width
            view->Settle();
            outcome.cutoffsAfterRecovery = scope.Delta().layout.measureCutoffs;
        }
        outcome.labelAfterRecovery = label->GetBounds();
    });
    return outcome;
}

void TestOwnerThatAlwaysFailsGoesIdleAndCostsNoMoreThanTheEagerPass()
{
    // The verification's whole layout runs every measurement again: the costs are those of the passes alone.
    WithVerification(false,
                     [&]
    {
        const OwnerOutcome scoped = RunFailingOwner(true);
        const OwnerOutcome eager  = RunFailingOwner(false);
        PrintLine(
            std::format("    [W6.3] owner that always fails: idle arrangements {} (eager {}); six edits below it: {} arrangements, {} measures (eager {}, "
                        "{}); idle after them {} (eager {}); Label {} (eager {}); after recovery {} (eager {}), cutoffs of an edit that holds {}\n",
                        scoped.idleArrangements,
                        eager.idleArrangements,
                        scoped.editArrangements,
                        scoped.editMeasures,
                        eager.editArrangements,
                        eager.editMeasures,
                        scoped.afterEditIdleArrange,
                        eager.afterEditIdleArrange,
                        RectText(scoped.label),
                        RectText(eager.label),
                        RectText(scoped.labelAfterRecovery),
                        RectText(eager.labelAfterRecovery),
                        scoped.cutoffsAfterRecovery));
        Require(scoped.failedOnce != 0u && eager.failedOnce != 0u, "W6.3: the owner's layout met the failure");
        Require(scoped.idleArrangements == 0u && scoped.afterEditIdleArrange == 0u, "W6.3: a host with an owner that always fails goes idle");
        Require(scoped.editArrangements >= 6u, "W6.3: the failed owner is tried again on every edit below it");
        Require(scoped.editArrangements <= eager.editArrangements && scoped.editMeasures <= eager.editMeasures,
                "W6.3: an edit below an owner that always fails costs no more than the eager pass");
        Require(SameRect(scoped.label, eager.label) && SameRect(scoped.labelAfterRecovery, eager.labelAfterRecovery), "W6.3: bounds as the eager pass");
        Require(scoped.cutoffsAfterRecovery != 0u, "W6.3: once the owner succeeds its mark is cleared");
    });
}

// A failed owner moved to another host while marked: M fails in host A, moves into host B's PageHost while its child still
// fails (B goes idle), then the child recovers silently and a child of M is edited in B: M is laid out in B as the eager pass
// lays it out, and an edit that then holds is cut off.
void TestFailedOwnerMovedToAnotherHostIsLaidOutThere()
{
    std::array<D2D1_RECT_F, 2> labels{};
    std::array<uint64_t, 2> cutoffs{};
    std::array<uint64_t, 2> idle{};
    for (const int run : {0, 1})
        WithScopes(run == 0,
                   [&]
        {
            auto viewA   = std::make_unique<View>();
            auto viewB   = std::make_unique<View>();
            auto rootA   = std::make_unique<FlexPanel>();
            FlexPanel* a = rootA.get();
            auto* m      = rootA->AddChild<FlexPanel>();
            RequireSucceeded(a->SetChildOptions(m, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(400.0f, 200.0f)}), "W6.3 M size");
            auto* flaky = m->AddChild<Flaky>();
            auto* step  = m->AddChild<NarrowStep>();
            auto* label = m->AddChild<Label>(L"Short");
            viewA->Host().SetRoot(std::move(rootA));
            auto rootB  = std::make_unique<FlexPanel>();
            auto* pages = rootB->AddChild<PageHost>();
            RequireSucceeded(rootB->SetChildOptions(pages, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(250.0f, 200.0f)}), "W6.3 pages");
            viewB->Host().SetRoot(std::move(rootB));
            viewA->Settle();
            viewB->Settle();
            flaky->fail = true;
            flaky->Touch();
            viewA->Settle();
            Require(flaky->failures != 0u, "W6.3: M's layout met the failure in A");
            std::unique_ptr<Control> taken = a->TakeChild(0u);
            static_cast<void>(a->CompactChildren());
            pages->SetPage(std::move(taken));
            viewA->Settle();
            viewB->Settle();
            {
                const Detail::WorkCounterScope scope;
                viewB->Settle();
                viewB->Settle();
                idle[static_cast<size_t>(run)] = scope.Delta().layout.intrinsicArrangements;
            }
            flaky->fail = false;
            step->SetValue(5);
            viewB->Settle();
            const Detail::WorkCounterScope scope;
            step->SetValue(4);
            viewB->Settle();
            cutoffs[static_cast<size_t>(run)] = scope.Delta().layout.measureCutoffs;
            labels[static_cast<size_t>(run)]  = label->GetBounds();
        });
    PrintLine(std::format("    [W6.3] failed owner moved to another host: Label {} (eager {}), idle arrangements {} (eager {}), cutoffs {}\n",
                          RectText(labels[0]),
                          RectText(labels[1]),
                          idle[0],
                          idle[1],
                          cutoffs[0]));
    Require(SameRect(labels[0], labels[1]), "W6.3: bounds as the eager pass");
    Require(idle[0] == 0u, "W6.3: host B goes idle while M fails");
    Require(cutoffs[0] != 0u, "W6.3: after M succeeds in B an edit that holds cuts off");
}

// The Debug verification with an owner that always fails in a corner of the tree (a declared-size child of the root, unrelated
// to the Label's branch). A stale Label (the negative control: a cutoff taken without its check) is still reported, and a
// healthy edit is verified with the failed owner excluded; only what the failed owner places is left out (it reported nothing
// for the whole tree: 0 verified, every pass not verified).
struct VerifyOutcome
{
    uint64_t mismatches     = 0u; // layout.scopeVerifyMismatches: the negative control stays out of the process totals
    uint64_t verified       = 0u;
    uint64_t notVerified    = 0u;
    uint64_t excludedOwners = 0u;
    D2D1_RECT_F ownerBounds{};
};
[[nodiscard]] VerifyOutcome RunVerificationWithACorner(bool corner, bool stale)
{
    VerifyOutcome outcome;
    WithVerification(true,
                     [&]
    {
        auto view    = std::make_unique<View>();
        auto root    = std::make_unique<FlexPanel>();
        auto* branch = root->AddChild<FlexPanel>();
        static_cast<void>(branch->SetOrientation(StackOrientation::Horizontal));
        auto* label         = branch->AddChild<Label>(L"Short");
        BrokenOwner* broken = nullptr;
        if (corner)
        {
            broken = root->AddChild<BrokenOwner>();
            RequireSucceeded(root->SetChildOptions(broken, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(50.0f, 50.0f)}), "W6.3 corner");
            broken->AddChild<Label>(L"Below the failed owner");
        }
        view->Host().SetRoot(std::move(root));
        view->Settle();
        const auto before = Detail::ReadLayoutScopeVerificationTotals();
        const Detail::WorkCounterScope scope;
        Detail::SetLayoutCutoffUncheckedForTest(stale);
        const auto restore = wil::scope_exit([] { Detail::SetLayoutCutoffUncheckedForTest(false); });
        label->SetText(kLonger);
        view->Settle();
        const auto after       = Detail::ReadLayoutScopeVerificationTotals();
        outcome.mismatches     = scope.Delta().layout.scopeVerifyMismatches;
        outcome.verified       = after.verified - before.verified;
        outcome.notVerified    = after.notVerified - before.notVerified;
        outcome.excludedOwners = after.excludedOwners - before.excludedOwners;
        if (broken)
            outcome.ownerBounds = broken->GetBounds();
    });
    return outcome;
}

void TestFailedOwnerExcludesOnlyWhatItPlacesFromTheVerification()
{
    if (! Detail::SetLayoutScopeVerificationForTest(Detail::LayoutScopeVerificationEnabled()))
    {
        SkipDxUiTest("W6.3: the layout verification exists in Debug builds only");
        return;
    }
    const VerifyOutcome stalePlain  = RunVerificationWithACorner(false, true);
    const VerifyOutcome staleCorner = RunVerificationWithACorner(true, true);
    const VerifyOutcome healthy     = RunVerificationWithACorner(true, false);
    PrintLine(std::format("    [W6.3] verification of a stale Label: {} mismatches without a failed owner, {} with one in a corner; a healthy edit with "
                          "it: {} verified, {} mismatches, {} not verified, {} excluded owners\n",
                          stalePlain.mismatches,
                          staleCorner.mismatches,
                          healthy.verified,
                          healthy.mismatches,
                          healthy.notVerified,
                          healthy.excludedOwners));
    Require(stalePlain.mismatches != 0u, "W6.3: the negative control's stale Label is reported");
    Require(staleCorner.mismatches == stalePlain.mismatches, "W6.3: a failed owner elsewhere hides nothing from the verification");
    Require(healthy.verified != 0u && healthy.notVerified == 0u && healthy.mismatches == 0u, "W6.3: the rest of the tree is verified");
    Require(healthy.excludedOwners >= healthy.verified, "W6.3: each verified pass names the failed owner it excluded");
}

// What the Debug verification can check below an owner whose whole layout fails. M, a FlexPanel the root arranges at a declared
// size, holds two multiline Labels of 40,000 characters, laid out one pass at a time (each pass measures one), and the Label S:
// the verification's whole layout measures both big Labels in M's one arrangement, over its text budget, so M's layout fails
// there and it has no reference for what M places. S changes from one line to two; the negative control (a cutoff taken without
// its check) leaves it stale. S inside a row (a FlexPanel M places): the row is laid out again by the whole layout from the
// same bounds, so S is compared and reported (it was hidden: 0 mismatches, S 30.8 DIP wide against 420.8). S placed by M
// directly: no reference, 0 mismatches, the limit the contract states; the comparison with the eager pass (the randomized
// twin scenes' check) sees it. With short texts, S is reported in both.
struct FailedOwnerScene
{
    uint64_t mismatches = 0u;
    D2D1_RECT_F label{};
};
[[nodiscard]] FailedOwnerScene RunFailedOwnerScene(bool bigTexts, bool inRow, bool stale, bool scoped)
{
    static const std::wstring big = []
    {
        std::wstring words;
        for (size_t index = 0u; index < 8'000u; ++index)
            words += L"word ";
        return words;
    }();
    FailedOwnerScene outcome;
    WithScopes(scoped,
               [&]
    {
        WithVerification(scoped,
                         [&]
        {
            auto view = std::make_unique<View>();
            auto root = std::make_unique<FlexPanel>();
            auto* m   = root->AddChild<FlexPanel>();
            RequireSucceeded(root->SetChildOptions(m, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(700.0f, 500.0f)}), "W6.3 M size");
            auto* first  = m->AddChild<Label>(L"b");
            auto* second = m->AddChild<Label>(L"b");
            first->SetMultiline(true);
            second->SetMultiline(true);
            Label* s = nullptr;
            if (inRow)
            {
                auto* row = m->AddChild<FlexPanel>();
                static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
                s = row->AddChild<Label>(L"Short");
                row->AddChild<Button>(L"After");
            }
            else
                s = m->AddChild<Label>(L"Short");
            s->SetMultiline(true);
            view->Host().SetRoot(std::move(root));
            view->Settle();
            if (bigTexts)
            {
                first->SetText(big);
                view->Settle();
                second->SetText(big);
                view->Settle();
            }
            const Detail::WorkCounterScope scope;
            Detail::SetLayoutCutoffUncheckedForTest(stale);
            const auto restore = wil::scope_exit([] { Detail::SetLayoutCutoffUncheckedForTest(false); });
            s->SetText(inRow ? L"A caption much longer than the first one, long enough to change the row" : L"A caption\nover two lines");
            view->Settle();
            outcome.mismatches = scope.Delta().layout.scopeVerifyMismatches;
            outcome.label      = s->GetBounds();
        });
    });
    return outcome;
}

void TestVerificationChecksWhatAFailedOwnerPlacesThroughAnOwnerBelowIt()
{
    if (! Detail::SetLayoutScopeVerificationForTest(Detail::LayoutScopeVerificationEnabled()))
    {
        SkipDxUiTest("W6.3: the layout verification exists in Debug builds only");
        return;
    }
    bool holds = true;
    for (const bool inRow : {true, false})
    {
        const FailedOwnerScene shortStale = RunFailedOwnerScene(false, inRow, true, true);
        const FailedOwnerScene bigStale   = RunFailedOwnerScene(true, inRow, true, true);
        const FailedOwnerScene bigHealthy = RunFailedOwnerScene(true, inRow, false, true);
        const FailedOwnerScene bigEager   = RunFailedOwnerScene(true, inRow, false, false);
        PrintLine(std::format("    [W6.3] stale Label {} below an owner whose whole layout fails: {} mismatches (short texts {}); Label {} (healthy {}, "
                              "eager {})\n",
                              inRow ? "in a row" : "placed by the owner",
                              bigStale.mismatches,
                              shortStale.mismatches,
                              RectText(bigStale.label),
                              RectText(bigHealthy.label),
                              RectText(bigEager.label)));
        holds = holds && shortStale.mismatches != 0u && bigHealthy.mismatches == 0u && SameRect(bigHealthy.label, bigEager.label) &&
                ! SameRect(bigStale.label, bigEager.label);
        // In a row the verification reports it; placed by the failed owner itself it cannot (the limit), and the eager pass differs.
        holds = holds && (inRow ? bigStale.mismatches != 0u : bigStale.mismatches == 0u);
    }
    Require(holds,
            "W6.3: the verification reports a stale control below an owner below a failed one, and only the eager comparison sees one the failed owner places");
}

// The cost of the check after an application's own measure of the root at another width (300, sizing a window to its content):
// the root's 300 slot is live, so the Label's 300 result is a measure-read slot, which the check takes first at every level; a
// text edit that changes the Label at 300 and at 800 measures each level at 300, which the new layout never asks, then the
// layout measures 800. A chain of 1, 2, 4 and 8 FlexPanels (plain and wrapping rows) over a multiline Label and a Button, ten
// alternating edits, MeasureOverride calls scoped against eager. Measured, not guaranteed: one more per level of the chain (11,
// 32, 74 and 158 against 10, 30, 70 and 150; wrapping rows 11, 32, 94 and 218 against 10, 30, 90 and 210); the bound held here is
// that measured one, and the bounds equal the eager pass's.
void TestCheckAfterAnApplicationMeasureOfTheRootMeasuresOneMorePerLevel()
{
    WithVerification(false,
                     [&]
    {
        uint64_t over = 0u;
        for (const int depth : {1, 2, 4, 8})
            for (const bool wrap : {false, true})
            {
                std::array<uint64_t, 2> measures{};
                std::array<D2D1_RECT_F, 2> bounds{};
                for (const int run : {0, 1})
                    WithScopes(run == 0,
                               [&]
                    {
                        auto view         = std::make_unique<View>();
                        auto root         = std::make_unique<FlexPanel>();
                        FlexPanel* r      = root.get();
                        FlexPanel* parent = r;
                        for (int level = 1; level < depth; ++level)
                        {
                            parent = parent->AddChild<FlexPanel>();
                            if (wrap)
                            {
                                static_cast<void>(parent->SetOrientation(StackOrientation::Horizontal));
                                static_cast<void>(parent->SetWrap(true));
                            }
                        }
                        auto* label = parent->AddChild<Label>(L"Short");
                        label->SetMultiline(true);
                        parent->AddChild<Button>(L"Neighbour");
                        view->Host().SetRoot(std::move(root));
                        static_cast<void>(MeasureAt(*r, view->Host(), 300.0f));
                        view->Settle();
                        const Detail::WorkCounterScope scope;
                        for (int edit = 0; edit < 10; ++edit)
                        {
                            label->SetText(edit % 2 ? L"Short" : L"A caption much longer than the first one, long enough to wrap at 300");
                            view->Settle();
                        }
                        measures[static_cast<size_t>(run)] = scope.Delta().layout.measureOverrideExecutions;
                        bounds[static_cast<size_t>(run)]   = label->GetBounds();
                    });
                PrintLine(std::format("    [W6.3] check after an application measure of the root, chain of {}{}: {} MeasureOverride calls over ten edits "
                                      "(eager {}); Label {} (eager {})\n",
                                      depth,
                                      wrap ? " (wrapping rows)" : "",
                                      measures[0],
                                      measures[1],
                                      RectText(bounds[0]),
                                      RectText(bounds[1])));
                Require(SameRect(bounds[0], bounds[1]), "W6.3: bounds as the eager pass");
                over += measures[0] > measures[1] + static_cast<uint64_t>(depth) ? 1u : 0u;
            }
        Require(over == 0u, "W6.3: as measured, at most one measurement more than the eager pass per level of the chain");
    });
}

void TestMeasureRevisionReadDoesNotRequestAPreparation()
{
    WithScopes(true,
               []
    {
        auto view         = std::make_unique<View>();
        auto root         = std::make_unique<FlexPanel>();
        auto* const owner = root.get();
        auto* const panel = owner->AddChild<Panel>();
        auto* const label = panel->AddChild<Label>(L"Short");
        // The layout owner arranges the Panel without measuring it, so the Panel has no snapshot when the Label changes.
        RequireSucceeded(owner->SetChildOptions(panel, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(240.0f, 120.0f)}), "use an unmeasured Panel");
        view->Host().SetRoot(std::move(root));
        view->Settle();
        const uint64_t before = owner->GetMeasureRevision();
        label->SetText(kLonger);
        Require(view->view.NeedsPreparation(), "the assignment requests preparation");
        const auto invalidations = Detail::Work().frame.invalidations;
        Require(owner->GetMeasureRevision() != before, "the revision read propagates the queued change to its layout owner");
        Require(Detail::Work().frame.invalidations == invalidations, "the revision read requests no second frame or preparation callback");
        view->Settle();
        Require(! view->view.NeedsPreparation(), "the assignment's preparation settles the layout");
    });
}

void TestDeferredCallbackInvalidatesTheArrangeEvenOnAChildCacheHit()
{
    WithScopes(true,
               []
    {
        ControlHost host;
        auto root           = std::make_unique<Panel>();
        auto* const drawing = root->AddChild<FlexPanel>();
        auto* const pending = root->AddChild<FlexPanel>();
        drawing->SetBounds(D2D1::RectF(0, 0, 200, 80));
        pending->SetBounds(D2D1::RectF(0, 90, 200, 170));
        drawing->AddChild<NarrowStep>();
        auto* const callback = pending->AddChild<MeasureCallback>();
        host.SetRoot(std::move(root));
        RequireSucceeded(drawing->ApplyLayout(host), "populate the arranged child's measure cache");
        RequireSucceeded(pending->ApplyLayout(host), "record the other branch's consumed measure");

        callback->onMeasure = [drawing] { RequireSucceeded(drawing->SetGap(7.0f), "replace an input of the interrupted arrangement"); };
        callback->Touch();
        const Detail::WorkCounterScope scope;
        Require(drawing->ApplyLayout(host) == E_ABORT, "the arrangement rejects a deferred callback's mutation despite the child cache hit");
        Require(drawing->GetGap() == 7.0f && scope.Delta().layout.measureCacheHits != 0u, "the deferred callback ran and the arrange read its cached child");
        RequireSucceeded(drawing->ApplyLayout(host), "a new arrangement uses the callback's change");
    });
}

void TestDeferredCutoffChecksAnInProgressMeasureReader()
{
    WithScopes(true,
               []
    {
        ControlHost host;
        auto root          = std::make_unique<Panel>();
        auto* const owner  = root->AddChild<FlexPanel>();
        auto* const probe  = root->AddChild<NarrowStep>();
        auto* const step   = owner->AddChild<WideStep>();
        auto* const action = owner->AddChild<MeasureCallback>();
        owner->SetBounds(D2D1::RectF(0, 0, 600, 100));
        host.SetRoot(std::move(root));
        RequireSucceeded(owner->ApplyLayout(host), "record the child's narrow arranged size");

        // The wider measurement reads the step first. The next child edits the step and measures another control to
        // resolve the change before the owner can store its wide result. The narrow size is still unchanged.
        action->onMeasure = [step, probe, &host]
        {
            step->SetValue(5);
            static_cast<void>(MeasureAt(*probe, host, 100.0f));
        };
        DesiredSize result;
        const auto constraints = LayoutConstraints::AtMost(700.0f, std::nullopt);
        Require(owner->Measure(MeasureContext{host}, constraints, result) == E_ABORT,
                "the deferred check detects a change to the width read by the in-progress measurement");
        Require(MeasureAt(*owner, host, 700.0f).sizeDip.height >= 50.0f, "the retry measures the step's new height");
    });
}

void TestMeasureRejectsADeferredEditBelowAnApplicationContainer()
{
    class ApplicationPanel final : public Panel
    {
    public:
        ApplicationPanel()                                   = default;
        ApplicationPanel(const ApplicationPanel&)            = delete;
        ApplicationPanel& operator=(const ApplicationPanel&) = delete;
        ApplicationPanel(ApplicationPanel&&)                 = delete;
        ApplicationPanel& operator=(ApplicationPanel&&)      = delete;
        ~ApplicationPanel() override                         = default;

        NarrowStep* step   = nullptr;
        mutable bool armed = false;

    protected:
        [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override
        {
            const HRESULT hr = step->Measure(context, constraints, result);
            if (std::exchange(armed, false))
                step->SetValue(3);
            return hr;
        }
    };
    WithScopes(true,
               []
    {
        ControlHost host;
        auto root       = std::make_unique<FlexPanel>();
        auto* const app = root->AddChild<ApplicationPanel>();
        app->step       = app->AddChild<NarrowStep>();
        host.SetRoot(std::move(root));
        app->armed = true;
        DesiredSize result;
        const auto constraints = LayoutConstraints::AtMost(150.0f, std::nullopt);
        Require(app->Measure(MeasureContext{host}, constraints, result) == E_ABORT,
                "the application container cannot publish a result for a child it changed during measurement");
        Require(MeasureAt(*app, host, 150.0f).sizeDip.height == 30.0f, "the next measure reports the child's updated content");
    });
}

// An unattached FlexPanel has no host interaction revision to reveal a sibling move. The first child's bounds
// callback moves the second; the outer pass must preserve that newer geometry and abort instead of overwriting it.
void TestUnattachedFlexPanelPreservesSiblingBoundsChangedDuringArrange()
{
    class MovingChild final : public Control
    {
    public:
        MovingChild()                              = default;
        MovingChild(const MovingChild&)            = delete;
        MovingChild& operator=(const MovingChild&) = delete;
        MovingChild(MovingChild&&)                 = delete;
        MovingChild& operator=(MovingChild&&)      = delete;
        ~MovingChild() override                    = default;
        void Paint(ControlHost&) const override
        {
        }

        Control* sibling = nullptr;
        bool armed       = false;

    protected:
        void OnBoundsChanged() noexcept override
        {
            Control::OnBoundsChanged();
            if (armed && sibling)
            {
                armed = false;
                sibling->SetBounds(D2D1::RectF(40.0f, 50.0f, 90.0f, 80.0f));
            }
        }
    };

    ControlHost host;
    FlexPanel panel;
    panel.SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 100.0f));
    auto* first  = panel.AddChild<MovingChild>();
    auto* second = panel.AddChild<Label>();
    RequireSucceeded(panel.SetChildOptions(first, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(60.0f, 20.0f)}), "first Flex child options");
    RequireSucceeded(panel.SetChildOptions(second, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(60.0f, 20.0f)}), "second Flex child options");
    first->sibling = second;
    first->armed   = true;

    Require(panel.ApplyLayout(host) == E_ABORT, "unattached Flex layout aborts when an earlier child moves its sibling");
    Require(SameRect(second->GetBounds(), D2D1::RectF(40.0f, 50.0f, 90.0f, 80.0f)), "the outer Flex pass preserves the sibling callback's bounds");
}
} // namespace

void RunLayoutScopeCallbackTests()
{
    DXUI_RUN_TEST(TestAssignmentFromACallbackIsLaidOutAsTheEagerPass);
    DXUI_RUN_TEST(TestAssignmentFromAContentPreparationIsLaidOut);
    DXUI_RUN_TEST(TestAssignmentFromASizeCallbackIntoAnotherBranchIsLaidOut);
    DXUI_RUN_TEST(TestResultStoredInAnotherSlotLeavesNoStaleAnswer);
    DXUI_RUN_TEST(TestOwnerThatAlwaysFailsGoesIdleAndCostsNoMoreThanTheEagerPass);
    DXUI_RUN_TEST(TestFailedOwnerMovedToAnotherHostIsLaidOutThere);
    DXUI_RUN_TEST(TestFailedOwnerExcludesOnlyWhatItPlacesFromTheVerification);
    DXUI_RUN_TEST(TestVerificationChecksWhatAFailedOwnerPlacesThroughAnOwnerBelowIt);
    DXUI_RUN_TEST(TestCheckAfterAnApplicationMeasureOfTheRootMeasuresOneMorePerLevel);
    DXUI_RUN_TEST(TestUnattachedFlexPanelPreservesSiblingBoundsChangedDuringArrange);
    DXUI_RUN_TEST(TestMeasureRevisionReadDoesNotRequestAPreparation);
    DXUI_RUN_TEST(TestDeferredCallbackInvalidatesTheArrangeEvenOnAChildCacheHit);
    DXUI_RUN_TEST(TestDeferredCutoffChecksAnInProgressMeasureReader);
    DXUI_RUN_TEST(TestMeasureRejectsADeferredEditBelowAnApplicationContainer);
}
