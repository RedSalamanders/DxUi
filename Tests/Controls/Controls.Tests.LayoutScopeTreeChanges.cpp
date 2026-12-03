#include "Controls.Tests.LayoutScopeTreeChanges.h"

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
#include <vector>

// Layout invalidation scopes (W6.3) and application code that changes the tree (Specs/UI/UI_ControlsAndLayout.md, "Layout
// invalidation scopes"). The preparation walk and the resolution of deferred assignments run application code: a content or
// visual preparation, an owner's layout, a size callback, and a MeasureOverride the cutoff check runs. From each of them the
// application removes the control itself, a sibling before or after it, a branch before or after it, its parent, clears the
// root, moves a subtree into another host or elsewhere in the tree, or adds children. Nothing is read after it is freed (the
// scenes run under ASan) and the result equals the eager pass's. Each scene runs with layout scopes on and off
// (Detail::SetLayoutScopePruningForTest(false): the eager invalidation and whole-tree walk of the base).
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
    // Prepares until the view asks for nothing more, at most `limit` turns; returns the turns taken.
    int Settle(int limit = 8)
    {
        for (int turn = 0; turn < limit; ++turn)
        {
            // A pass a callback superseded (the tree changed under it) reports E_ABORT and asks for another.
            const HRESULT hr = view.Prepare(width, height, 96.0f);
            if (hr != E_ABORT)
                RequireSucceeded(hr, "W6.3 prepare");
            if (! view.NeedsPreparation())
                return turn + 1;
        }
        return limit;
    }
};

// Where the application code runs.
enum class Path : uint8_t
{
    ContentPreparation,      // the control's PrepareContent, in the walk
    VisualPreparation,       // the control's PrepareVisualContent, in the walk
    OwnerLayout,             // the control's PrepareIntrinsicLayout (an application owner), in the walk
    SizeCallback,            // the control's OnBoundsChanged, in its parent FlexPanel's arrangement
    OpeningResolution,       // its MeasureOverride, run by the check of the resolution that opens the pass
    WalkResolution,          // its MeasureOverride, run by the check of the resolution the walk makes before entering a child
    ArrangementResolution,   // its MeasureOverride, run by a resolution inside an earlier branch's arrangement
    ResolutionOfAResolution, // its MeasureOverride, queued by another control's MeasureOverride that a check runs
    ApplicationMeasure,      // its MeasureOverride, run by the resolution of an application's Measure of the root
    Count
};
constexpr std::array<const char*, static_cast<size_t>(Path::Count)> kPathNames{"content preparation",
                                                                               "visual preparation",
                                                                               "owner layout",
                                                                               "size callback",
                                                                               "check of the opening resolution",
                                                                               "check of the walk's resolution",
                                                                               "check of a resolution inside an arrangement",
                                                                               "check of an entry queued by a check",
                                                                               "check of an application measure's resolution"};

// What the application changes there.
enum class Change : uint8_t
{
    RemoveItself,
    RemovePreviousSibling,
    RemoveNextSibling,
    RemoveEarlierBranch,
    RemoveLaterBranch,
    RemoveParent,
    ClearRoot,
    MoveParentToAnotherHost,
    MoveParentInTheTree,
    AddChildren,
    Count
};
constexpr std::array<const char*, static_cast<size_t>(Change::Count)> kChangeNames{"removes itself",
                                                                                   "removes its previous sibling",
                                                                                   "removes its next sibling",
                                                                                   "removes an earlier branch",
                                                                                   "removes a later branch",
                                                                                   "removes its parent",
                                                                                   "clears the root",
                                                                                   "moves its parent into another host",
                                                                                   "moves its parent elsewhere in the tree",
                                                                                   "adds children"};

[[nodiscard]] bool IsMeasurePath(Path path) noexcept
{
    return path == Path::OpeningResolution || path == Path::WalkResolution || path == Path::ArrangementResolution || path == Path::ResolutionOfAResolution ||
           path == Path::ApplicationMeasure;
}

// The control whose callback changes the tree: a fixed size (the check measures and finds it unchanged, so it runs the
// MeasureOverride), and the callback the path names. Once armed it runs `change` once.
class Actor final : public Panel
{
public:
    Path path = Path::ContentPreparation;
    std::function<void()> change;
    mutable bool armed = false;
    uint64_t* fired    = nullptr;
    explicit Actor(Path kind) noexcept : path(kind)
    {
        if (path == Path::ContentPreparation)
            EnableContentPreparation();
        else if (path == Path::VisualPreparation)
            EnableVisualContentPreparation();
        else if (path == Path::OwnerLayout)
            EnableIntrinsicLayout();
    }
    // A layout input that does not change the size.
    void Touch() noexcept
    {
        Assign(_value, _value + 1, Affects::Layout);
    }
    // Asks for the callback the path names.
    void Request() noexcept
    {
        if (path == Path::ContentPreparation)
            RequestContentPreparation(true);
        else if (path == Path::VisualPreparation)
            RequestVisualContentPreparation(true);
        else if (path == Path::OwnerLayout)
            RequestIntrinsicLayout();
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost&) noexcept override
    {
        if (path == Path::ContentPreparation)
            Fire();
        return S_OK;
    }
    void PrepareVisualContent(ControlHost&) noexcept override
    {
        if (path == Path::VisualPreparation)
            Fire();
    }
    [[nodiscard]] HRESULT PrepareIntrinsicLayout(const MeasureContext&) noexcept override
    {
        if (path == Path::OwnerLayout)
            Fire();
        return S_OK;
    }
    void OnBoundsChanged() noexcept override
    {
        Panel::OnBoundsChanged();
        if (path == Path::SizeCallback)
            Fire();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (IsMeasurePath(path))
            Fire();
        // Nothing of this control is read after the change: it may have destroyed it.
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(50.0f), 50.0f), 12.0f);
        return S_OK;
    }

private:
    void Fire() const noexcept
    {
        if (! armed || ! change)
            return;
        armed = false;
        if (fired)
            ++*fired;
        const auto call = change; // the change may destroy this control and its member
        call();
    }
    int _value = 1;
};

// A control earlier in the walk that, once armed, assigns the actor from one callback (`onFire`).
enum class TriggerKind : uint8_t
{
    Content, // PrepareContent: the walk resolves the assignment before it enters the actor's branch
    Size,    // OnBoundsChanged: the assignment is resolved inside this branch's arrangement
    Measure  // MeasureOverride: the assignment is queued during the resolution that checks this control
};
class Trigger final : public Control
{
public:
    TriggerKind kind = TriggerKind::Content;
    std::function<void()> onFire;
    mutable bool armed = false;
    explicit Trigger(TriggerKind which) noexcept : kind(which)
    {
        if (kind == TriggerKind::Content)
            EnableContentPreparation();
    }
    void Touch() noexcept
    {
        Assign(_value, _value + 1, Affects::Layout);
    }
    void Request() noexcept
    {
        RequestContentPreparation(true);
    }
    void Paint(ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost&) noexcept override
    {
        if (kind == TriggerKind::Content)
            Fire();
        return S_OK;
    }
    void OnBoundsChanged() noexcept override
    {
        Control::OnBoundsChanged();
        if (kind == TriggerKind::Size)
            Fire();
    }
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext&, const LayoutConstraints& constraints, DesiredSize& result) const override
    {
        if (kind == TriggerKind::Measure)
            Fire();
        result.sizeDip = D2D1::SizeF((std::min)(constraints.maximumWidthDip.value_or(40.0f), 40.0f), 10.0f);
        return S_OK;
    }

private:
    void Fire() const noexcept
    {
        if (! armed || ! onFire)
            return;
        armed           = false;
        const auto call = onFire;
        call();
    }
    int _value = 1;
};
#pragma warning(pop)

// Every control of a tree, depth first over logical children (a PageHost's page included), with its bounds; an empty slot is
// recorded as such.
void CollectTree(const Control* control, std::vector<D2D1_RECT_F>& bounds)
{
    if (! control)
    {
        bounds.push_back(D2D1::RectF(-1.0f, -1.0f, -1.0f, -1.0f));
        return;
    }
    bounds.push_back(control->GetBounds());
    for (size_t index = 0u, count = control->GetLogicalChildCount(); index < count; ++index)
        CollectTree(control->GetLogicalChild(index), bounds);
}

[[nodiscard]] size_t IndexOf(Panel& parent, const Control* child) noexcept
{
    const auto children = parent.GetChildren();
    for (size_t index = 0u; index < children.size(); ++index)
        if (children[index].get() == child)
            return index;
    return SIZE_MAX;
}

// One scene in one world. Host A: root R (a FlexPanel, or a plain Panel whose branches the application places) holding B0
// (a Label and the trigger), B1 (a Label, the actor, a Label), B2 (a Label) and a declared-size PageHost. Host B: a FlexPanel
// holding a PageHost. After the scene settles, the path is armed, both hosts settle, then a Label that survives every change
// gets a longer text and both settle again.
struct SceneOutcome
{
    uint64_t fired = 0u;
    std::array<bool, 6> alive{}; // R, B0, B1, B2, the actor, the Label after it
    std::vector<D2D1_RECT_F> treeA;
    std::vector<D2D1_RECT_F> treeB;
    bool idleA = false;
    bool idleB = false;
};
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct HostPair
{
    std::unique_ptr<View> a;
    std::unique_ptr<View> b;
};
#pragma warning(pop)
[[nodiscard]] SceneOutcome RunScene(HostPair& hosts, Path path, Change change, bool plainRoot)
{
    SceneOutcome outcome;
    View& viewA = *hosts.a;
    View& viewB = *hosts.b;
    viewA.Host().SetRoot(nullptr);
    viewB.Host().SetRoot(nullptr);
    auto rootB   = std::make_unique<FlexPanel>();
    auto* pagesB = rootB->AddChild<PageHost>();
    RequireSucceeded(rootB->SetChildOptions(pagesB, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(300.0f, 200.0f)}), "W6.3 pages B");
    viewB.Host().SetRoot(std::move(rootB));
    std::unique_ptr<Panel> root;
    if (plainRoot)
        root = std::make_unique<Panel>();
    else
        root = std::make_unique<FlexPanel>();
    Panel* r                = root.get();
    auto* b0                = r->AddChild<FlexPanel>();
    auto* b1                = r->AddChild<FlexPanel>();
    auto* b2                = r->AddChild<FlexPanel>();
    PageHost* pagesA        = r->AddChild<PageHost>();
    const bool needsTrigger = path == Path::WalkResolution || path == Path::ArrangementResolution || path == Path::ResolutionOfAResolution;
    for (FlexPanel* branch : {b0, b1, b2})
        static_cast<void>(branch->SetOrientation(StackOrientation::Horizontal));
    if (plainRoot)
    {
        b0->SetBounds(D2D1::RectF(0.0f, 0.0f, 800.0f, 100.0f));
        b1->SetBounds(D2D1::RectF(0.0f, 100.0f, 800.0f, 200.0f));
        b2->SetBounds(D2D1::RectF(0.0f, 200.0f, 800.0f, 300.0f));
        pagesA->SetBounds(D2D1::RectF(0.0f, 300.0f, 300.0f, 400.0f));
    }
    else
        RequireSucceeded(static_cast<FlexPanel*>(r)->SetChildOptions(pagesA, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(300.0f, 100.0f)}), "W6.3 pages A");
    auto* beforeLabel = b0->AddChild<Label>(L"Before");
    Trigger* trigger  = nullptr;
    if (needsTrigger)
        trigger = b0->AddChild<Trigger>(path == Path::WalkResolution ? TriggerKind::Content
                                                                     : (path == Path::ArrangementResolution ? TriggerKind::Size : TriggerKind::Measure));
    auto* previous   = b1->AddChild<Label>(L"Previous");
    auto* actor      = b1->AddChild<Actor>(path);
    auto* next       = b1->AddChild<Label>(L"Next");
    auto* afterLabel = b2->AddChild<Label>(L"After");
    actor->fired     = &outcome.fired;
    const std::array<std::weak_ptr<int>, 6> lifetimes{GetControlLifetimeToken(*r),
                                                      GetControlLifetimeToken(*b0),
                                                      GetControlLifetimeToken(*b1),
                                                      GetControlLifetimeToken(*b2),
                                                      GetControlLifetimeToken(*actor),
                                                      GetControlLifetimeToken(*next)};
    ControlHost& hostA = viewA.Host();
    actor->change      = [&, change, r, b0, b1, b2, previous, actor, next, pagesA, pagesB]
    {
        const auto destroy = [](Panel& parent, const Control* child)
        {
            if (const size_t index = IndexOf(parent, child); index != SIZE_MAX)
                std::unique_ptr<Control> taken = parent.TakeChild(index);
        };
        switch (change)
        {
            case Change::RemoveItself: destroy(*b1, actor); break;
            case Change::RemovePreviousSibling: destroy(*b1, previous); break;
            case Change::RemoveNextSibling: destroy(*b1, next); break;
            case Change::RemoveEarlierBranch: destroy(*r, b0); break;
            case Change::RemoveLaterBranch: destroy(*r, b2); break;
            case Change::RemoveParent: destroy(*r, b1); break;
            case Change::ClearRoot: hostA.SetRoot(nullptr); break;
            case Change::MoveParentToAnotherHost:
                if (const size_t index = IndexOf(*r, b1); index != SIZE_MAX)
                    pagesB->SetPage(r->TakeChild(index));
                break;
            case Change::MoveParentInTheTree:
                if (const size_t index = IndexOf(*r, b1); index != SIZE_MAX)
                    pagesA->SetPage(r->TakeChild(index));
                break;
            case Change::AddChildren:
                for (int added = 0; added < 12; ++added)
                {
                    b1->AddChild<Label>(L"Added to the parent");
                    r->AddChild<Label>(L"Added to the root");
                }
                break;
            case Change::Count: break;
        }
    };
    if (trigger)
        trigger->onFire = [actor] { actor->Touch(); };
    hostA.SetRoot(std::move(root));
    static_cast<void>(viewA.Settle());
    static_cast<void>(viewB.Settle());
    // Arm the path.
    actor->armed = true;
    switch (path)
    {
        case Path::ContentPreparation:
        case Path::VisualPreparation:
        case Path::OwnerLayout: actor->Request(); break;
        case Path::SizeCallback: previous->SetText(kLonger); break; // the actor moves
        case Path::OpeningResolution:
        case Path::ApplicationMeasure: actor->Touch(); break;
        case Path::WalkResolution:
            trigger->armed = true;
            trigger->Request();
            break;
        case Path::ArrangementResolution:
            trigger->armed = true;
            beforeLabel->SetText(kLonger); // the trigger moves in B0's arrangement
            break;
        case Path::ResolutionOfAResolution:
            trigger->armed = true;
            trigger->Touch();
            break;
        case Path::Count: break;
    }
    if (path == Path::ApplicationMeasure)
    {
        // The application measures its root, which may be gone afterwards: nothing of it is read again.
        DesiredSize size;
        static_cast<void>(r->Measure(MeasureContext{hostA}, LayoutConstraints::AtMost(600.0f, std::nullopt), size));
    }
    static_cast<void>(viewA.Settle());
    static_cast<void>(viewB.Settle());
    if (! lifetimes[3].expired() && hostA.GetRoot() == r)
        afterLabel->SetText(L"After the change, a caption longer than before");
    static_cast<void>(viewA.Settle());
    static_cast<void>(viewB.Settle());
    for (size_t index = 0u; index < lifetimes.size(); ++index)
        outcome.alive[index] = ! lifetimes[index].expired();
    CollectTree(hostA.GetRoot(), outcome.treeA);
    CollectTree(viewB.Host().GetRoot(), outcome.treeB);
    outcome.idleA = ! viewA.view.NeedsPreparation();
    outcome.idleB = ! viewB.view.NeedsPreparation();
    viewA.Host().SetRoot(nullptr);
    viewB.Host().SetRoot(nullptr);
    return outcome;
}

void TestTreeChangeFromAnyCallbackOfAPassAgreesWithTheEagerPass()
{
    // Two host pairs, one per world, reused by every scene (a WARP device per view).
    std::array<HostPair, 2> pairs;
    for (const bool scoped : {true, false})
        WithScopes(scoped,
                   [&]
        {
            pairs[scoped ? 0u : 1u].a = std::make_unique<View>();
            pairs[scoped ? 0u : 1u].b = std::make_unique<View>();
        });
    uint64_t scenes = 0u;
    uint64_t differ = 0u;
    for (size_t p = 0u; p < static_cast<size_t>(Path::Count); ++p)
        for (size_t c = 0u; c < static_cast<size_t>(Change::Count); ++c)
            for (const bool plainRoot : {false, true})
            {
                const auto path   = static_cast<Path>(p);
                const auto change = static_cast<Change>(c);
                std::array<SceneOutcome, 2> outcomes;
                for (const bool scoped : {true, false})
                    WithScopes(scoped, [&] { outcomes[scoped ? 0u : 1u] = RunScene(pairs[scoped ? 0u : 1u], path, change, plainRoot); });
                const SceneOutcome& s = outcomes[0];
                const SceneOutcome& e = outcomes[1];
                bool same = s.fired == 1u && e.fired == 1u && s.alive == e.alive && s.treeA.size() == e.treeA.size() && s.treeB.size() == e.treeB.size() &&
                            s.idleA && s.idleB;
                std::string detail;
                for (size_t index = 0u; same && index < s.treeA.size(); ++index)
                    if (! SameRect(s.treeA[index], e.treeA[index]))
                    {
                        same   = false;
                        detail = std::format(", host A control {}: {} against {}", index, RectText(s.treeA[index]), RectText(e.treeA[index]));
                    }
                for (size_t index = 0u; same && index < s.treeB.size(); ++index)
                    if (! SameRect(s.treeB[index], e.treeB[index]))
                    {
                        same   = false;
                        detail = std::format(", host B control {}: {} against {}", index, RectText(s.treeB[index]), RectText(e.treeB[index]));
                    }
                ++scenes;
                if (! same)
                {
                    ++differ;
                    PrintLine(std::format("    [W6.3] {} {} ({} root): fired {} (eager {}), controls {}+{} (eager {}+{}), idle {}/{}{} DIFFERS\n",
                                          kPathNames[p],
                                          kChangeNames[c],
                                          plainRoot ? "plain" : "FlexPanel",
                                          s.fired,
                                          e.fired,
                                          s.treeA.size(),
                                          s.treeB.size(),
                                          e.treeA.size(),
                                          e.treeB.size(),
                                          s.idleA,
                                          s.idleB,
                                          detail));
                }
            }
    PrintLine(std::format("    [W6.3] tree changed from the callbacks of a pass: {} scenes, {} differ from the eager pass\n", scenes, differ));
    for (const bool scoped : {true, false})
        WithScopes(scoped,
                   [&]
        {
            pairs[scoped ? 0u : 1u].b.reset();
            pairs[scoped ? 0u : 1u].a.reset();
        });
    Require(differ == 0u, "W6.3: a tree changed from any callback of a pass is laid out as the eager pass lays it out");
}

// The three worlds an assignment scene runs in: layout scopes on, off (the eager pass), and a fresh tree built with the
// assignment already made (the reference both must reach).
enum class World : uint8_t
{
    Scoped,
    Eager,
    Fresh
};
struct TurnOutcome
{
    int turns = 0;
    std::vector<D2D1_RECT_F> bounds; // every control of host A, then of host B
};
[[nodiscard]] bool SameBounds(const std::vector<D2D1_RECT_F>& a, const std::vector<D2D1_RECT_F>& b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (size_t index = 0u; index < a.size(); ++index)
        if (! SameRect(a[index], b[index]))
            return false;
    return true;
}
// Runs `build(hostA, hostB, fresh)` (it returns the action that makes the assignments happen, or nothing for a fresh tree),
// settles both views, runs the action, counts host A's turns to idle, settles host B, and records every bound.
template <typename Build> [[nodiscard]] TurnOutcome RunInWorld(World world, Build&& build)
{
    TurnOutcome outcome;
    WithScopes(world != World::Eager,
               [&]
    {
        View a;
        View b;
        std::function<void()> act = build(a, b, world == World::Fresh);
        static_cast<void>(a.Settle());
        static_cast<void>(b.Settle());
        if (act)
            act();
        outcome.turns = a.Settle(16);
        static_cast<void>(b.Settle(16));
        static_cast<void>(a.Settle(16));
        CollectTree(a.Host().GetRoot(), outcome.bounds);
        CollectTree(b.Host().GetRoot(), outcome.bounds);
        a.Host().SetRoot(nullptr);
        b.Host().SetRoot(nullptr);
    });
    return outcome;
}
// One row of a turn table: the scoped pass reaches the fresh tree's bounds, and takes no more turns than the eager pass unless
// the eager pass is left stale (its bounds differ from the fresh tree's: no number of turns is enough for it).
struct TurnRow
{
    const char* name = "";
    TurnOutcome scoped;
    TurnOutcome eager;
    TurnOutcome fresh;
    [[nodiscard]] bool ScopedRight() const noexcept
    {
        return SameBounds(scoped.bounds, fresh.bounds);
    }
    [[nodiscard]] bool EagerRight() const noexcept
    {
        return SameBounds(eager.bounds, fresh.bounds);
    }
    [[nodiscard]] bool Holds() const noexcept
    {
        return ScopedRight() && (scoped.turns <= eager.turns || ! EagerRight());
    }
};
template <typename Build> [[nodiscard]] TurnRow RunTurnRow(const char* name, Build&& build)
{
    TurnRow row;
    row.name   = name;
    row.scoped = RunInWorld(World::Scoped, build);
    row.eager  = RunInWorld(World::Eager, build);
    row.fresh  = RunInWorld(World::Fresh, build);
    PrintLine(std::format("    [W6.3] {}: turns {} (eager {}); bounds {} the fresh tree's (eager {}){}\n",
                          name,
                          row.scoped.turns,
                          row.eager.turns,
                          row.ScopedRight() ? "equal" : "DIFFER from",
                          row.EagerRight() ? "equal" : "stale",
                          row.Holds() ? "" : " FAILS"));
    return row;
}

// Where a content preparation assigns a Label's text, relative to the assigning control, in the walk of one pass. A plain Panel
// root places its FlexPanels itself, so no owner sits above both the assigning control and the Label. Each Label sits in a
// horizontal row beside a Button, so its new width shows.
enum class Place : uint8_t
{
    PlainLater,           // a later branch
    PlainEarlier,         // an earlier branch, a branch after the assigning one (the walk resolves before entering it)
    PlainEarlierLast,     // an earlier branch, the assigning branch last (the queue holds the assignment when the walk ends)
    PlainHidden,          // a hidden branch
    FlexLater,            // a later branch, below a FlexPanel root
    FlexEarlier,          // an earlier branch, below a FlexPanel root
    FlexEarlierDeclared,  // an earlier branch the FlexPanel root arranges at a declared size (the propagation stops there)
    FlexSameBranchBefore, // the assigning control's own branch, the Label before it
    AnotherHost,          // a Label of another view
    Count
};
constexpr std::array<const char*, static_cast<size_t>(Place::Count)> kPlaceNames{"plain root, later branch",
                                                                                 "plain root, earlier branch, a branch after",
                                                                                 "plain root, earlier branch, nothing after",
                                                                                 "plain root, hidden branch",
                                                                                 "FlexPanel root, later branch",
                                                                                 "FlexPanel root, earlier branch",
                                                                                 "FlexPanel root, earlier declared-size branch",
                                                                                 "FlexPanel root, the assigning control's branch",
                                                                                 "another view"};

[[nodiscard]] std::function<void()> BuildPlacement(View& a, View& b, bool fresh, Place place)
{
    const bool plain = place == Place::PlainLater || place == Place::PlainEarlier || place == Place::PlainEarlierLast || place == Place::PlainHidden;
    std::unique_ptr<Panel> root;
    if (plain)
        root = std::make_unique<Panel>();
    else
        root = std::make_unique<FlexPanel>();
    const bool last   = place == Place::PlainEarlierLast;
    const auto addRow = [&](float top)
    {
        auto* row = root->AddChild<FlexPanel>();
        static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
        if (plain)
            row->SetBounds(D2D1::RectF(0.0f, top, 800.0f, top + 60.0f));
        return row;
    };
    FlexPanel* first   = addRow(0.0f);
    FlexPanel* second  = addRow(70.0f);
    FlexPanel* third   = last ? nullptr : addRow(140.0f);
    const bool earlier = place == Place::PlainEarlier || place == Place::PlainEarlierLast || place == Place::FlexEarlier || place == Place::FlexEarlierDeclared;
    FlexPanel* assigning = earlier ? second : first;
    FlexPanel* holding   = place == Place::FlexSameBranchBefore ? first : (earlier ? first : second);
    Label* target        = nullptr;
    const wchar_t* text  = fresh ? kLonger : L"Short";
    if (place == Place::AnotherHost)
    {
        auto other = std::make_unique<FlexPanel>();
        auto* row  = other->AddChild<FlexPanel>();
        static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
        target = row->AddChild<Label>(text);
        row->AddChild<Button>(L"Beside");
        b.Host().SetRoot(std::move(other));
    }
    else
    {
        target = holding->AddChild<Label>(text);
        holding->AddChild<Button>(L"Beside");
    }
    auto* trigger = assigning->AddChild<Trigger>(TriggerKind::Content);
    if (third)
        third->AddChild<Label>(L"Below");
    if (place == Place::PlainHidden)
        second->SetVisible(false);
    if (place == Place::FlexEarlierDeclared)
        RequireSucceeded(static_cast<FlexPanel*>(root.get())->SetChildOptions(first, FlexChildOptions{.explicitSizeDip = D2D1::SizeF(600.0f, 60.0f)}),
                         "W6.3 declared size");
    trigger->onFire = [target] { target->SetText(kLonger); };
    a.Host().SetRoot(std::move(root));
    if (fresh)
        return {};
    return [trigger]
    {
        trigger->armed = true;
        trigger->Request();
    };
}

// An assignment from a content preparation during a pass: the scoped pass lays it out in no more turns than the eager pass
// (it took one more where no owner sits above both controls: 2 against 1), and in a scene where the walk resolves it into a
// branch it has passed, it still lays it out (the eager pass leaves that Label stale: see the contract).
void TestAssignmentDuringAPassTakesNoMoreTurnsThanTheEagerPass()
{
    uint64_t failing = 0u;
    for (size_t index = 0u; index < static_cast<size_t>(Place::Count); ++index)
    {
        const auto place  = static_cast<Place>(index);
        const TurnRow row = RunTurnRow(kPlaceNames[index], [place](View& a, View& b, bool fresh) { return BuildPlacement(a, b, fresh, place); });
        failing += row.Holds() ? 0u : 1u;
    }
    Require(failing == 0u, "W6.3: an assignment during a pass is laid out, in no more turns than the eager pass");
}

// A preparation started from a callback of a pass: a content preparation of host A prepares host B (another view), whose
// content preparation assigns a Label of host A, and prepares host A again from inside its own pass (a nested preparation, which
// the host refuses or runs). Host A ends as the fresh tree in no more turns than the eager pass.
void TestNestedPreparationFromACallbackAgreesWithTheEagerPass()
{
    uint64_t failing = 0u;
    for (const bool reenterA : {false, true})
    {
        const TurnRow row = RunTurnRow(reenterA ? "nested preparation of the same view from a callback" : "preparation of another view from a callback",
                                       [reenterA](View& a, View& b, bool fresh) -> std::function<void()>
        {
            auto rootA = std::make_unique<FlexPanel>();
            auto* rowA = rootA->AddChild<FlexPanel>();
            static_cast<void>(rowA->SetOrientation(StackOrientation::Horizontal));
            Label* target = rowA->AddChild<Label>(fresh ? kLonger : L"Short");
            rowA->AddChild<Button>(L"Beside");
            auto* triggerA   = rootA->AddChild<Trigger>(TriggerKind::Content);
            auto rootB       = std::make_unique<FlexPanel>();
            auto* triggerB   = rootB->AddChild<Trigger>(TriggerKind::Content);
            triggerB->onFire = [target] { target->SetText(kLonger); };
            triggerA->onFire = [&a, &b, triggerB, reenterA]
            {
                triggerB->armed = true;
                triggerB->Request();
                static_cast<void>(b.view.Prepare(b.width, b.height, 96.0f));
                if (reenterA)
                    static_cast<void>(a.view.Prepare(a.width, a.height, 96.0f));
            };
            a.Host().SetRoot(std::move(rootA));
            b.Host().SetRoot(std::move(rootB));
            if (fresh)
                return {};
            return [triggerA]
            {
                triggerA->armed = true;
                triggerA->Request();
            };
        });
        failing += row.Holds() ? 0u : 1u;
    }
    Require(failing == 0u, "W6.3: a preparation started from a callback leaves the views as the eager pass does");
}

// An assignment deferred on host A while host B's pass runs (B's content preparation sets a Label of A): A's queue holds it, and
// A's next preparation lays it out as the eager pass does, in no more turns.
void TestAssignmentDeferredOnAnotherHostDuringAPassIsLaidOut()
{
    const TurnRow row = RunTurnRow("assignment on view A from view B's pass",
                                   [](View& a, View& b, bool fresh) -> std::function<void()>
    {
        auto rootA = std::make_unique<FlexPanel>();
        auto* rowA = rootA->AddChild<FlexPanel>();
        static_cast<void>(rowA->SetOrientation(StackOrientation::Horizontal));
        Label* target = rowA->AddChild<Label>(fresh ? kLonger : L"Short");
        rowA->AddChild<Button>(L"Beside");
        auto rootB       = std::make_unique<FlexPanel>();
        auto* triggerB   = rootB->AddChild<Trigger>(TriggerKind::Content);
        triggerB->onFire = [target] { target->SetText(kLonger); };
        a.Host().SetRoot(std::move(rootA));
        b.Host().SetRoot(std::move(rootB));
        if (fresh)
            return {};
        return [triggerB, &b]
        {
            triggerB->armed = true;
            triggerB->Request();
            static_cast<void>(b.Settle());
        };
    });
    Require(row.Holds(), "W6.3: an assignment deferred on one host during another host's pass is laid out");
}

// The queue's limit reached during a pass: a content preparation in the middle branch assigns 80 Labels, in rows before and
// after it (64 are queued, the rest invalidate at once). Every Label ends as in the fresh tree, in no more turns than the eager
// pass, below a FlexPanel root and a plain one.
void TestQueueLimitReachedDuringAPassIsLaidOut()
{
    uint64_t failing = 0u;
    for (const bool plain : {false, true})
    {
        const TurnRow row = RunTurnRow(plain ? "80 assignments during a pass, plain root" : "80 assignments during a pass, FlexPanel root",
                                       [plain](View& a, View&, bool fresh) -> std::function<void()>
        {
            a.height = 4000u;
            std::unique_ptr<Panel> root;
            if (plain)
                root = std::make_unique<Panel>();
            else
                root = std::make_unique<FlexPanel>();
            std::vector<Label*> labels;
            Trigger* trigger = nullptr;
            for (int index = 0; index < 81; ++index)
            {
                auto* row = root->AddChild<FlexPanel>();
                static_cast<void>(row->SetOrientation(StackOrientation::Horizontal));
                if (plain)
                    row->SetBounds(D2D1::RectF(0.0f, 40.0f * static_cast<float>(index), 800.0f, 40.0f * static_cast<float>(index) + 36.0f));
                if (index == 40)
                    trigger = row->AddChild<Trigger>(TriggerKind::Content);
                else
                {
                    labels.push_back(row->AddChild<Label>(fresh ? kLonger : L"Short"));
                    row->AddChild<Button>(L"Beside");
                }
            }
            trigger->onFire = [labels]
            {
                for (Label* label : labels)
                    label->SetText(kLonger);
            };
            a.Host().SetRoot(std::move(root));
            if (fresh)
                return {};
            return [trigger]
            {
                trigger->armed = true;
                trigger->Request();
            };
        });
        failing += row.Holds() ? 0u : 1u;
    }
    Require(failing == 0u, "W6.3: assignments beyond the queue's limit during a pass are laid out");
}
} // namespace

void RunLayoutScopeTreeChangeTests()
{
    DXUI_RUN_TEST(TestTreeChangeFromAnyCallbackOfAPassAgreesWithTheEagerPass);
    DXUI_RUN_TEST(TestAssignmentDuringAPassTakesNoMoreTurnsThanTheEagerPass);
    DXUI_RUN_TEST(TestNestedPreparationFromACallbackAgreesWithTheEagerPass);
    DXUI_RUN_TEST(TestAssignmentDeferredOnAnotherHostDuringAPassIsLaidOut);
    DXUI_RUN_TEST(TestQueueLimitReachedDuringAPassIsLaidOut);
}
